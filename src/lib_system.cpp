// System modules: file, os, task, test.
#include "interp.h"
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <thread>
#ifndef _WIN32
#include <sys/wait.h>
#endif

namespace fs = std::filesystem;
static Value S(std::string s) { return Value::str(std::move(s)); }
static Value N(double d) { return Value::num(d); }
static Value B(bool b) { return Value::boolean(b); }
static const size_t TASK_STACK = 16 << 20;

static void fileFail(const std::string& path, const std::error_code& ec) { fail("'" + path + "': " + ec.message()); }

// ---------------------------------------------------------------------------
// task — background work
// ---------------------------------------------------------------------------
struct TaskState {
    bool done = false, seen = false, stop = false;
    Value result;
    std::unique_ptr<ScriptError> err;
    ~TaskState() { if (err && !seen) writeErr("[task] " + err->report()); }
};
static Class* gTaskClass;
static std::vector<std::weak_ptr<TaskState>>* gFailed = new std::vector<std::weak_ptr<TaskState>>();

static TaskState& taskOf(const Value& v) {
    if (v.t != T::Inst || v.asInst()->cls.p != gTaskClass) fail("ithu oru Task alla (this is not a Task)");
    return *static_cast<TaskState*>(v.asInst()->native.get());
}
static Value waitTask(const Value& v) {
    Value keep = v;
    TaskState& t = taskOf(v);
    waitUntil([&] { return t.done; });
    t.seen = true;
    if (t.err) throw ScriptError(*t.err);
    return t.result;
}
static Value startTask(std::function<Value(TaskState&)> work) {
    auto st = std::make_shared<TaskState>();
    Ref<Inst> inst(new Inst(gTaskClass));
    inst->native = st;
    auto* job = new std::function<Value(TaskState&)>(std::move(work));
    addLive(1);
    try {
        spawnThread([st, job]() mutable {
            LockHeld lock;                                    // everything below, including cleanup, holds it
            try { st->result = (*job)(*st); }
            catch (ScriptError& e) { st->err.reset(new ScriptError(e)); gFailed->push_back(st); }
            catch (std::exception& e) { st->err.reset(new ScriptError(0, e.what())); gFailed->push_back(st); }
            delete job;
            st->done = true;
            st.reset();
            addLive(-1);
        }, TASK_STACK);
    } catch (std::exception& e) { delete job; addLive(-1); fail(e.what()); }
    return Value(static_cast<Obj*>(inst.p));
}
// Failures nobody waited for must not disappear silently when the program ends.
bool reportFailedTasks() {
    bool any = false;
    for (auto& w : *gFailed)
        if (auto t = w.lock()) if (t->err && !t->seen) { t->seen = true; any = true; writeErr("[task] " + t->err->report()); }
    return any;
}

static void initTask() {
    gTaskClass = nativeClass("Task", {
        {"wait", 0, 0, [](Args& a) { return waitTask(a.self); }},
        {"done", 0, 0, [](Args& a) { return B(taskOf(a.self).done); }},
        {"stop", 0, 0, [](Args& a) { taskOf(a.self).stop = true; notifyAll(); return Value(); }},
    });
    ModuleBuilder("task")
        .fn("run", 1, -1, [](Args& a) {                       // task.run(fn, args...)
            Value fn = a.fn(0);
            std::vector<Value> args(a.v + 1, a.v + a.n);
            return startTask([fn, args](TaskState&) mutable { return callValue(fn, args); });
        })
        .fn("wait", 1, 1, [](Args& a) { return waitTask(a.v[0]); })
        .fn("all", 1, 1, [](Args& a) {                        // run functions side by side, collect results
            Value ts = Value::arr(), out = Value::arr();
            for (auto& x : a.arr(0)->v) {
                if (x.isCallable()) { Value fn = x; ts.asArr()->v.push_back(startTask([fn](TaskState&) { return callValue(fn, {}); })); }
                else { taskOf(x); ts.asArr()->v.push_back(x); }
            }
            for (auto& t : ts.asArr()->v) out.asArr()->v.push_back(waitTask(t));
            return out;
        })
        .fn("sleep", 1, 1, [](Args& a) {
            double ms = a.num(0);
            if (ms > 0) { LockReleased r; std::this_thread::sleep_for(std::chrono::microseconds((long long)(ms < 1e12 ? ms * 1000 : 1e15))); }
            return Value();
        })
        .fn("every", 2, 2, [](Args& a) {                      // repeat until .stop()
            double ms = a.num(0);
            if (!(ms >= 1)) fail("'task.every' 1 ms enkilum venam (interval must be at least 1 ms)");
            Value fn = a.fn(1);
            return startTask([fn, ms](TaskState& t) {
                while (!waitFor([&] { return t.stop; }, ms)) {
                    try { callValue(fn, {}); }
                    catch (ScriptError& e) { writeErr("[task.every] " + e.report()); }   // one bad run does not end the schedule
                }
                return Value();
            });
        });
}

// ---------------------------------------------------------------------------
// file
// ---------------------------------------------------------------------------
static std::string readAll(const std::string& path) {
    std::error_code ec;
    if (fs::is_directory(path, ec)) fail("'" + path + "' oru folder aanu (is a directory)");
    std::ifstream f(path, std::ios::binary);
    if (!f) fail("'" + path + "' file thurakkan pattilla (cannot open file)");
    std::ostringstream ss;
    ss << f.rdbuf();
    return ss.str();
}
static void writeAll(const std::string& path, const std::string& data, bool append) {
    std::ofstream f(path, std::ios::binary | (append ? std::ios::app : std::ios::trunc));
    if (f) { f << data; f.flush(); }
    if (!f) fail("'" + path + "' file ezhuthaan pattilla (cannot write file)");
}

static void initFile() {
    ModuleBuilder("file")
        .fn("read", 1, 1, [](Args& a) { return S(readAll(a.str(0))); })
        .fn("write", 2, 2, [](Args& a) { writeAll(a.str(0), toString(a.v[1]), false); return Value(); })
        .fn("append", 2, 2, [](Args& a) { writeAll(a.str(0), toString(a.v[1]), true); return Value(); })
        .fn("exists", 1, 1, [](Args& a) { std::error_code ec; return B(fs::exists(a.str(0), ec)); })
        .fn("isDir", 1, 1, [](Args& a) { std::error_code ec; return B(fs::is_directory(a.str(0), ec)); })
        .fn("size", 1, 1, [](Args& a) { std::error_code ec; auto n = fs::file_size(a.str(0), ec); if (ec) fileFail(a.str(0), ec); return N((double)n); })
        .fn("list", 1, 1, [](Args& a) {                       // names, sorted
            std::error_code ec;
            std::vector<std::string> names;
            for (fs::directory_iterator it(a.str(0), ec), end; !ec && it != end; it.increment(ec)) names.push_back(it->path().filename().string());
            if (ec) fileFail(a.str(0), ec);
            std::sort(names.begin(), names.end());
            Value r = Value::arr();
            for (auto& n : names) r.asArr()->v.push_back(S(n));
            return r;
        })
        .fn("mkdir", 1, 1, [](Args& a) { std::error_code ec; fs::create_directories(a.str(0), ec); if (ec) fileFail(a.str(0), ec); return Value(); })
        .fn("remove", 1, 1, [](Args& a) {                     // a file or an empty folder
            std::error_code ec; bool gone = fs::remove(a.str(0), ec); if (ec) fileFail(a.str(0), ec); return B(gone);
        })
        .fn("rename", 2, 2, [](Args& a) { std::error_code ec; fs::rename(a.str(0), a.str(1), ec); if (ec) fileFail(a.str(0), ec); return Value(); })
        .fn("copy", 2, 2, [](Args& a) { std::error_code ec; fs::copy_file(a.str(0), a.str(1), fs::copy_options::overwrite_existing, ec); if (ec) fileFail(a.str(0), ec); return Value(); })
        .fn("join", 1, -1, [](Args& a) { fs::path p = a.str(0); for (int i = 1; i < a.n; ++i) p /= a.str(i); return S(p.lexically_normal().string()); })
        .fn("name", 1, 1, [](Args& a) { return S(fs::path(a.str(0)).filename().string()); })
        .fn("ext", 1, 1, [](Args& a) { return S(fs::path(a.str(0)).extension().string()); })
        .fn("dir", 1, 1, [](Args& a) { return S(fs::path(a.str(0)).parent_path().string()); });
}

// ---------------------------------------------------------------------------
// os, test
// ---------------------------------------------------------------------------
static const char* platformName() {
#if defined(_WIN32)
    return "windows";
#elif defined(__APPLE__)
    return "macos";
#else
    return "linux";
#endif
}

void initSystem() {
    initTask();
    initFile();
    ModuleBuilder("os")
        .value("platform", S(platformName())).value("version", S(MANGLISH_VERSION)).value("dir", S("."))
        .fn("env", 1, 2, [](Args& a) { const char* v = std::getenv(a.str(0).c_str()); return v ? S(v) : a.any(1); })
        .fn("cwd", 0, 0, [](Args&) { return S(fs::current_path().string()); })
        .fn("exit", 0, 1, [](Args& a) -> Value { quit((int)a.integer(0, 0)); })
        .fn("exec", 1, 1, [](Args& a) {                       // runs a shell command; never build it from user input
            std::string cmd = a.str(0), out;
            int code = -1;
            {
                LockReleased r;
#ifdef _WIN32
                FILE* p = _popen(("\"" + cmd + "\"").c_str(), "rb");      // cmd.exe strips this outer pair of quotes
#else
                FILE* p = popen(cmd.c_str(), "r");
#endif
                if (p) {
                    char buf[4096]; size_t n;
                    while ((n = std::fread(buf, 1, sizeof buf, p)) > 0) out.append(buf, n);
#ifdef _WIN32
                    code = _pclose(p);
#else
                    int st = pclose(p);
                    code = WIFEXITED(st) ? WEXITSTATUS(st) : 128 + WTERMSIG(st);
#endif
                }
            }
            Value r = Value::map();
            r.asMap()->m.set("code", N(code));
            r.asMap()->m.set("output", S(out));
            return r;
        })
        .fn("error", 1, 1, [](Args& a) { writeErr(toString(a.v[0]) + "\n"); return Value(); })   // print to stderr
        .fn("memory", 0, 0, [](Args&) { return N((double)liveObjects()); })
        .fn("collect", 0, 0, [](Args&) { return N((double)collectCycles()); });

    ModuleBuilder("test")
        .fn("run", 2, 2, [](Args& a) {
            std::string name = a.str(0);
            ++gTestsRun;
            try { callValue(a.fn(1), {}); writeOut("  sheri  " + name + "\n"); return B(true); }
            catch (ScriptError& e) { ++gTestsFailed; writeOut("  THETU  " + name + "\n         " + e.report()); return B(false); }
        })
        .fn("equal", 2, 2, [](Args& a) {
            if (!valueEquals(a.v[0], a.v[1])) fail("thulyamalla (not equal): kittiyathu " + toRepr(a.v[0]) + ", pratheekshichathu " + toRepr(a.v[1]));
            return Value();
        })
        .fn("ok", 1, 2, [](Args& a) { if (!truthy(a.v[0])) fail(a.n > 1 ? toString(a.v[1]) : "satyamalla (not truthy): " + toRepr(a.v[0])); return Value(); })
        .fn("throws", 1, 2, [](Args& a) {                     // optional text the message must contain
            std::string msg;
            try { callValue(a.fn(0), {}); }
            catch (ScriptError& e) {
                if (a.has(1) && e.msg.find(a.str(1)) == std::string::npos) fail("vere error kitti (different error): " + e.msg);
                return S(e.msg);
            }
            fail("error pratheekshichu, vannilla (expected an error)");
        });
}
