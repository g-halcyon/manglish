// ============================================================================
//  Manglish 3 — runtime interface shared by the evaluator and the libraries
//
//  Concurrency model: Manglish code runs under one interpreter lock. The lock
//  is released only while a builtin blocks (network, sleep, process, waiting
//  for a task), so requests and tasks overlap on I/O but plain Manglish code is
//  never interrupted half way through.
// ============================================================================
#pragma once
#include "value.h"
#include <stdexcept>
#include <string>
#include <vector>

#define MANGLISH_VERSION "3.0.0"

// ---------------------------------------------------------------------------
// Errors
// ---------------------------------------------------------------------------
struct ScriptError : std::exception {
    std::string msg;                          // without the "Ayyo! Line N" prefix
    std::string file;
    int line = 0;
    Value val = Value::undef();               // set when the program threw its own value
    std::vector<std::string> trace;
    ScriptError(int l, std::string m);
    const char* what() const noexcept override { return msg.c_str(); }
    std::string report() const;               // the text shown for an uncaught error
};
[[noreturn]] void fail(const std::string& msg);              // at the current line
[[noreturn]] void failAt(int line, const std::string& msg);

// ---------------------------------------------------------------------------
// Per-thread interpreter state
// ---------------------------------------------------------------------------
struct FuncDef;
struct Frame { const FuncDef* fn; int callLine; const std::string* callFile; };
struct ThreadState {
    std::vector<Frame> frames;
    int line = 0;
    const std::string* file = nullptr;
    const char* stackLimit = nullptr;
    bool holdsLock = false;
    void (*onBlock)(bool) = nullptr;          // told when this thread starts (true) and stops waiting
};
extern thread_local ThreadState tl;
void checkStack();                            // throws instead of overflowing the stack

// Runs fn on a new thread with a stack big enough for script recursion.
void spawnThread(std::function<void()> fn, size_t stackBytes, bool join = false);

struct LockHeld {                             // acquire the interpreter lock if needed
    bool took;
    LockHeld(); ~LockHeld();
};
struct LockReleased {                         // release it around a blocking call
    LockReleased(); ~LockReleased();
};
void offerLock();                             // in a long run of work: let a waiting thread go first
void waitUntil(const std::function<bool()>& ready);   // lock held; re-tested on notifyAll
bool waitFor(const std::function<bool()>& ready, double ms);
void notifyAll();

// Work that keeps the process alive after the main program ends.
void addLive(int delta);
void waitForLive();

// ---------------------------------------------------------------------------
// Evaluation
// ---------------------------------------------------------------------------
Value callValue(const Value& fn, std::vector<Value> args);
Value callValue(const Value& fn, Value* args, int n, const Value* self = nullptr);
Value instantiate(Class* c, Value* args, int n);
const std::string& funcName(const Func* f);
Value findGlobalFunction(const std::string& name);   // by name, from the main program; throws
int  funcArity(const Value& fn);              // declared parameters, or -1 if unknown

using MethodFn = Value (*)(Args&);
struct MethodDef { const char* name; int min, max; MethodFn fn; };
const MethodDef* findValueMethod(T type, const std::string& name);   // str/arr/num methods

Table& prelude();                      // builtin names
void defineNative(const char* name, int mn, int mx, NativeFn fn);
struct ModuleBuilder {                        // json, http, db, ...
    Ref<Map> map;
    std::string name;
    explicit ModuleBuilder(const char* nm);
    ModuleBuilder& fn(const char* n, int mn, int mx, NativeFn f);
    ModuleBuilder& value(const char* n, Value v);
};
Class* nativeClass(const char* name, std::initializer_list<MethodDef> methods);   // never freed

// ---------------------------------------------------------------------------
// Programs
// ---------------------------------------------------------------------------
struct Bundle { std::string entry; std::unordered_map<std::string, std::string> files; };
extern Bundle* gBundle;                       // set inside executables made by `manglish build`

std::string absolutePath(const std::string& p);
std::string dirName(const std::string& p);
std::string resolveImport(const std::string& fromFile, const std::string& name);
std::string loadSource(const std::string& path);      // file or bundle; throws
std::vector<std::string> findImports(const std::string& src, std::vector<std::string>* webPages = nullptr);

void runMain(const std::string& path, const std::vector<std::string>& args);
int  checkFile(const std::string& path);
void repl();

// ---------------------------------------------------------------------------
// Output. Buffered; flushed whenever the program is about to block.
// ---------------------------------------------------------------------------
void writeOut(const std::string& s);
void writeErr(const std::string& s);
void flushOut();
[[noreturn]] void quit(int code);             // flush and leave without static destructors
extern int gTestsRun, gTestsFailed;

// Library entry points
void initCore(); void initData(); void initSystem(); void initHttp(); void initDb(); void initGui(); void initHtml();

// Shared by several libraries
Value jsonParse(const std::string& s);                 // throws ScriptError
std::string jsonStringify(const Value& v, int indent = 0);
std::string urlDecode(std::string_view s, bool plusIsSpace);
std::string urlEncode(const std::string& s);
std::string htmlEscape(const std::string& s);
std::string renderHtml(const Value& v);                // html.div(...) and friends, as text
bool isHtmlNode(const Value& v);
std::string randomBytes(size_t n);                     // from the system's secure source
std::string base64(const std::string& s, bool url);
std::string toLower(std::string s);
bool iequals(const std::string& a, const std::string& b);
