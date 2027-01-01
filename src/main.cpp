// Command line: run, test, check, build, repl.
#include "interp.h"
#include "web.h"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <set>
#include <sstream>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#elif defined(__APPLE__)
#include <mach-o/dyld.h>
#endif

namespace fs = std::filesystem;
bool reportFailedTasks();
static std::string gExe;

static const char* USAGE =
    "Manglish " MANGLISH_VERSION "\n\n"
    "  manglish app.mang [args]          program odikkuka (run a program)\n"
    "  manglish                          interactive prompt\n"
    "  manglish test [file|folder]       *_test.mang files odikkuka (run tests)\n"
    "  manglish check app.mang           odikkathe parishodhikkuka (syntax and undefined names)\n"
    "  manglish web app.mang [-o out]    browser-il odikkuka; -o app.html oru file aakkum (run in the browser; -o writes one page)\n"
    "  manglish build app.mang [-o out]  oru ottha executable undakkuka (standalone executable)\n"
    "  manglish --version | --help\n";

static std::string selfPath(const char* argv0) {
#ifdef _WIN32
    char buf[4096];
    DWORD n = GetModuleFileNameA(nullptr, buf, sizeof buf);
    if (n && n < sizeof buf) return std::string(buf, n);
#elif defined(__APPLE__)
    char buf[4096]; uint32_t n = sizeof buf;
    if (_NSGetExecutablePath(buf, &n) == 0) return buf;
#else
    std::error_code ec;
    fs::path p = fs::read_symlink("/proc/self/exe", ec);
    if (!ec) return p.string();
#endif
    return argv0;
}

// ---------------------------------------------------------------------------
// Standalone executables: a copy of this program followed by the sources,
//   {count, (name length, name, data length, data)...} payload size, MAGIC
// ---------------------------------------------------------------------------
static const std::string MAGIC = "MANGLISH-BUNDLE1";
static void put(std::string& out, uint64_t n) { for (int i = 0; i < 8; ++i) out += (char)(n >> (8 * i) & 255); }
static uint64_t take(const std::string& s, size_t& p) {
    if (p + 8 > s.size()) throw std::runtime_error("bundle sheriyalla (corrupt bundle)");
    uint64_t n = 0;
    for (int i = 0; i < 8; ++i) n |= (uint64_t)(unsigned char)s[p + i] << (8 * i);
    p += 8;
    return n;
}
static bool loadBundle(const std::string& exe) {
    std::ifstream f(exe, std::ios::binary);
    f.seekg(0, std::ios::end);
    long long size = (long long)f.tellg();
    if (!f || size < 24) return false;
    std::string foot(24, '\0');
    f.seekg(size - 24);
    f.read(&foot[0], 24);
    if (foot.compare(8, 16, MAGIC)) return false;
    size_t p = 0;
    uint64_t len = take(foot, p);
    if (len > (uint64_t)size - 24) return false;
    std::string data((size_t)len, '\0');
    f.seekg(size - 24 - (long long)len);
    f.read(&data[0], (std::streamsize)len);
    gBundle = new Bundle();
    p = 0;
    auto text = [&] {
        uint64_t n = take(data, p);
        if (n > data.size() - p) throw std::runtime_error("bundle sheriyalla (corrupt bundle)");
        std::string s = data.substr(p, (size_t)n);
        p += (size_t)n;
        return s;
    };
    uint64_t count = take(data, p);
    for (uint64_t i = 0; i < count; ++i) {
        std::string name = text();
        if (i == 0) gBundle->entry = name;
        gBundle->files[name] = text();
    }
    return true;
}

static int build(const std::string& exe, const std::vector<std::string>& args) {
    std::string in, out;
    for (size_t i = 0; i < args.size(); ++i) {
        if (args[i] == "-o" && i + 1 < args.size()) out = args[++i];
        else in = args[i];
    }
    if (in.empty()) { writeErr(USAGE); return 2; }
    if (out.empty()) out = fs::path(in).stem().string();
#ifdef _WIN32
    if (fs::path(out).extension() != ".exe") out += ".exe";
#endif
    // Every module reachable from the entry file, named relative to its folder.
    fs::path root = absolutePath(in);
    fs::path base = root.parent_path();
    std::vector<fs::path> todo = {root};
    std::set<std::string> seen = {root.string()};
    std::string body;
    uint64_t count = 0;
    while (!todo.empty()) {
        fs::path p = todo.front();
        todo.erase(todo.begin());
        std::string src = loadSource(p.string());
        int before = checkFile(p.string());                   // report mistakes now, not at the customer's
        if (before) return 1;
        std::string name = p.lexically_relative(base).generic_string();
        if (name.empty()) name = p.generic_string();
        put(body, name.size()); body += name;
        put(body, src.size()); body += src;
        ++count;
        std::vector<std::string> pages, uses = findImports(src, &pages);
        uses.insert(uses.end(), pages.begin(), pages.end());
        for (auto& i : uses) {
            std::string q = resolveImport(p.string(), i);
            if (seen.insert(q).second) todo.push_back(q);
        }
    }
    std::string head;
    put(head, count);
    body = head + body;
    std::string foot;
    put(foot, body.size());
    std::error_code ec;
    fs::copy_file(exe, out, fs::copy_options::overwrite_existing, ec);
    if (ec) { writeErr("Ayyo! '" + out + "': " + ec.message() + "\n"); return 1; }
    std::ofstream f(out, std::ios::binary | std::ios::app);
    f << body << foot << MAGIC;
    f.close();
    if (!f) { writeErr("Ayyo! '" + out + "' ezhuthaan pattilla (cannot write)\n"); return 1; }
    writeOut("Undakki (built): " + out + " — " + std::to_string(count) + " source file(s)\n");
    return 0;
}

// manglish web: serve a browser program while it is being written, or save it.
static int web(const std::vector<std::string>& args) {
    std::string in, out, port = "8080";
    for (size_t i = 0; i < args.size(); ++i) {
        if (args[i] == "-o" && i + 1 < args.size()) out = args[++i];
        else if (args[i] == "-p" && i + 1 < args.size()) port = args[++i];
        else in = args[i];
    }
    if (in.empty()) { writeErr(USAGE); return 2; }
    std::string path = absolutePath(in);
    if (!out.empty()) {
        WebProgram w = compileWeb(path);
        for (auto& t : w.warnings) writeErr(t + "\n");
        bool script = fs::path(out).extension() == ".js";     // for a page of your own
        std::ofstream f(out, std::ios::binary);
        f << (script ? w.script : webPage(path, w.script));
        f.close();
        if (!f) { writeErr("Ayyo! '" + out + "' ezhuthaan pattilla (cannot write)\n"); return 1; }
        writeOut("Undakki (built): " + out + " — " + std::to_string(w.files.size()) + " source file(s)\n");
        return 0;
    }
    auto call = [](const Value& o, const char* name, std::vector<Value> v) {
        Table& t = o.isMap() ? o.asMap()->m : o.asInst()->cls->methods;
        return callValue(*t.find(name), v.data(), (int)v.size(), &o);
    };
    Value* p = prelude().find("akkam");
    Value n = callValue(*p, {Value::str(port)}), app = call(*prelude().find("http"), "server", {});
    call(app, "page", {Value::str("/*"), Value::str(path)});
    writeOut("http://localhost:" + port + " — nirthaan Ctrl+C (press Ctrl+C to stop)\n");
    call(app, "listen", {n});
    return 0;
}

static int runTests(const std::string& exe, const std::string& where) {
    std::vector<std::string> files;
    std::error_code ec;
    if (fs::is_regular_file(where, ec)) files.push_back(where);
    else for (fs::recursive_directory_iterator it(where, ec), end; !ec && it != end; it.increment(ec)) {
        std::string n = it->path().filename().string();
        if (n.size() > 10 && n.compare(n.size() - 10, 10, "_test.mang") == 0) files.push_back(it->path().string());
    }
    std::sort(files.begin(), files.end());
    if (files.empty()) { writeErr("Ayyo! *_test.mang files kandilla (no tests found): " + where + "\n"); return 1; }
    int bad = 0;
    for (auto& f : files) {                                   // each file in a fresh process
        writeOut(f + "\n");
        flushOut();
        std::string cmd = "\"" + exe + "\" \"" + f + "\"";
#ifdef _WIN32
        cmd = "\"" + cmd + "\"";                              // cmd.exe strips the outer pair
#endif
        if (std::system(cmd.c_str()) != 0) ++bad;
    }
    writeOut(bad ? "\nAyyo! " + std::to_string(bad) + " / " + std::to_string(files.size()) + " files paraajayappettu (failed)\n"
                 : "\nEllaam sheri! " + std::to_string(files.size()) + " files vijayichu (all passed)\n");
    return bad ? 1 : 0;
}

static int runProgram(const std::string& path, const std::vector<std::string>& args, const std::string& dir) {
    static_cast<Map*>(prelude().find("os")->o)->m.set("dir", Value::str(dir.empty() ? "." : dir));
    static_cast<Map*>(prelude().find("os")->o)->m.set("exe", Value::str(gExe));
    try { runMain(path, args); }
    catch (ScriptError& e) { writeErr(e.report()); return 1; }
    waitForLive();                                            // servers and tasks keep the program alive
    int code = reportFailedTasks() ? 1 : 0;
    if (gTestsFailed) { writeOut("  " + std::to_string(gTestsFailed) + " / " + std::to_string(gTestsRun) + " tests paraajayappettu (failed)\n"); code = 1; }
    return code;
}

static int start(int argc, char** argv) {
    LockHeld lock;
    initCore(); initData(); initSystem(); initHttp(); initDb(); initGui(); initHtml();
    std::string exe = gExe = selfPath(argv[0]);
    std::vector<std::string> args(argv + 1, argv + argc);
    if (loadBundle(exe)) return runProgram(gBundle->entry, args, dirName(exe));
    if (args.empty()) { repl(); return 0; }
    std::string cmd = args[0];
    std::vector<std::string> rest(args.begin() + 1, args.end());
    if (cmd == "--version" || cmd == "-v") { writeOut("manglish " MANGLISH_VERSION "\n"); return 0; }
    if (cmd == "--help" || cmd == "-h" || cmd == "help") { writeOut(USAGE); return 0; }
    std::error_code ec;
    bool isFile = fs::is_regular_file(cmd, ec);
    if (!isFile && cmd == "repl") { repl(); return 0; }
    if (!isFile && cmd == "test") return runTests(exe, rest.empty() ? "." : rest[0]);
    if (!isFile && cmd == "build") return build(exe, rest);
    if (!isFile && cmd == "web") return web(rest);
    if (!isFile && cmd == "check") { if (rest.empty()) { writeErr(USAGE); return 2; } return checkFile(rest[0]); }
    if (!isFile && cmd == "run") { if (rest.empty()) { writeErr(USAGE); return 2; } cmd = rest[0]; rest.erase(rest.begin()); }
    return runProgram(cmd, rest, dirName(absolutePath(cmd)));
}

// The address sanitizer cannot unwind more than 64 MB of stack: it then reports
// errors that are not there (github.com/google/sanitizers/issues/189).
#ifdef __SANITIZE_ADDRESS__
static const size_t MAIN_STACK = 60u << 20;
#else
static const size_t MAIN_STACK = 256u << 20;
#endif

int main(int argc, char** argv) {
#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8);
    SetConsoleCP(CP_UTF8);
#endif
    int code = 1;
    // A large stack lets scripts recurse deeply before "stack overflow".
    spawnThread([&] {
        try { code = start(argc, argv); }
        catch (ScriptError& e) { writeErr(e.report()); }
        catch (std::exception& e) { writeErr(std::string("Ayyo! ") + e.what() + "\n"); }
    }, MAIN_STACK, true);
    quit(code);
}
