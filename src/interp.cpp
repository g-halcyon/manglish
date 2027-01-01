// The evaluator: walks the resolved AST. See interp.h for the threading model.
#include "interp.h"
#include "syntax.h"
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <mutex>
#include <sstream>
#include <thread>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <io.h>
#include <intrin.h>
#include <process.h>
#else
#include <pthread.h>
#include <unistd.h>
#endif

namespace fs = std::filesystem;

// ---------------------------------------------------------------------------
// Threads, lock, output
// ---------------------------------------------------------------------------
thread_local ThreadState tl;
static std::mutex gLock;
static std::condition_variable gCond;
static int gLive = 0;
int gTestsRun = 0, gTestsFailed = 0;
static std::string gMainFile;
Bundle* gBundle = nullptr;

static std::mutex gOutLock;
static std::string gOutBuf;
static bool isTerminal() {
#ifdef _WIN32
    static bool t = _isatty(_fileno(stdout)) != 0;
#else
    static bool t = isatty(fileno(stdout)) != 0;
#endif
    return t;
}
static void flushLocked() {
    if (!gOutBuf.empty()) { std::fwrite(gOutBuf.data(), 1, gOutBuf.size(), stdout); gOutBuf.clear(); }
    std::fflush(stdout);
}
void writeOut(const std::string& s) {
    std::lock_guard<std::mutex> g(gOutLock);
    gOutBuf += s;
    if (isTerminal() || gOutBuf.size() > 1 << 16) flushLocked();
}
void flushOut() { std::lock_guard<std::mutex> g(gOutLock); if (!gOutBuf.empty()) flushLocked(); }
void writeErr(const std::string& s) {
    std::lock_guard<std::mutex> g(gOutLock);
    flushLocked();
    std::fwrite(s.data(), 1, s.size(), stderr);
    std::fflush(stderr);
}
void quit(int code) {
    { std::lock_guard<std::mutex> g(gOutLock); flushLocked(); }
    std::_Exit(code);
}

static std::atomic<int> gWaiting{0};                          // threads that want the lock
static void takeLock() {
    if (!gLock.try_lock()) { ++gWaiting; gLock.lock(); --gWaiting; }
    tl.holdsLock = true;
}
void offerLock() {
    int n = gWaiting;
    if (!n) return;
    tl.holdsLock = false;
    gLock.unlock();                                           // the mutex is not fair: wait until somebody has it
    for (int i = 0; i < 1000 && gWaiting >= n; ++i) std::this_thread::yield();
    takeLock();
}
LockHeld::LockHeld() : took(!tl.holdsLock) { if (took) takeLock(); }
LockHeld::~LockHeld() { if (took) { tl.holdsLock = false; gLock.unlock(); } }
LockReleased::LockReleased() { flushOut(); if (tl.onBlock) tl.onBlock(true); tl.holdsLock = false; gLock.unlock(); }
LockReleased::~LockReleased() { takeLock(); if (tl.onBlock) tl.onBlock(false); }

void waitUntil(const std::function<bool()>& ready) {
    flushOut();
    if (tl.onBlock) tl.onBlock(true);
    std::unique_lock<std::mutex> l(gLock, std::adopt_lock);
    while (!ready()) { tl.holdsLock = false; gCond.wait(l); tl.holdsLock = true; }
    l.release();
    if (tl.onBlock) tl.onBlock(false);
}
bool waitFor(const std::function<bool()>& ready, double ms) {
    flushOut();
    if (tl.onBlock) tl.onBlock(true);
    auto until = std::chrono::steady_clock::now() + std::chrono::microseconds((long long)(ms * 1000));
    std::unique_lock<std::mutex> l(gLock, std::adopt_lock);
    bool ok;
    while (!(ok = ready())) {
        tl.holdsLock = false;
        auto r = gCond.wait_until(l, until);
        tl.holdsLock = true;
        if (r == std::cv_status::timeout) { ok = ready(); break; }
    }
    l.release();
    if (tl.onBlock) tl.onBlock(false);
    return ok;
}
void notifyAll() { gCond.notify_all(); }
void addLive(int d) { gLive += d; notifyAll(); }
void waitForLive() { waitUntil([] { return gLive == 0; }); }

// Where the stack is now. A local's address would do in most builds, but the
// address sanitizer moves locals to the heap.
#ifdef _MSC_VER
#define STACK_HERE ((const char*)_AddressOfReturnAddress())
#else
#define STACK_HERE ((const char*)__builtin_frame_address(0))
#endif

static void threadBody(std::function<void()>& fn, size_t stackBytes) {
    tl.stackLimit = STACK_HERE - stackBytes + 256 * 1024;
    fn();
}
struct ThreadStart { std::function<void()> fn; size_t stack; };
#ifdef _WIN32
static unsigned __stdcall threadMain(void* p) {
    std::unique_ptr<ThreadStart> s((ThreadStart*)p);
    threadBody(s->fn, s->stack);
    return 0;
}
void spawnThread(std::function<void()> fn, size_t stack, bool join) {
    auto* s = new ThreadStart{std::move(fn), stack};
    HANDLE h = (HANDLE)_beginthreadex(nullptr, (unsigned)stack, threadMain, s, STACK_SIZE_PARAM_IS_A_RESERVATION, nullptr);
    if (!h) { delete s; throw std::runtime_error("thread thudangaan pattilla (cannot start thread)"); }
    if (join) WaitForSingleObject(h, INFINITE);
    CloseHandle(h);
}
#else
static void* threadMain(void* p) {
    std::unique_ptr<ThreadStart> s((ThreadStart*)p);
    threadBody(s->fn, s->stack);
    return nullptr;
}
void spawnThread(std::function<void()> fn, size_t stack, bool join) {
    auto* s = new ThreadStart{std::move(fn), stack};
    pthread_attr_t a;
    pthread_attr_init(&a);
    pthread_attr_setstacksize(&a, stack);
    pthread_t t;
    int rc = pthread_create(&t, &a, threadMain, s);
    pthread_attr_destroy(&a);
    if (rc) { delete s; throw std::runtime_error("thread thudangaan pattilla (cannot start thread)"); }
    if (join) pthread_join(t, nullptr); else pthread_detach(t);
}
#endif

void checkStack() {
    if (STACK_HERE < tl.stackLimit) fail("recursion valare aazham (stack overflow)");
}

// ---------------------------------------------------------------------------
// Errors
// ---------------------------------------------------------------------------
static std::string shortFile(const std::string& f) { return fs::path(f).filename().string(); }

ScriptError::ScriptError(int l, std::string m) : msg(std::move(m)), file(tl.file ? *tl.file : ""), line(l) {
    int shown = 0;
    for (size_t i = tl.frames.size(); i-- > 0 && shown < 12; ++shown) {
        const Frame& f = tl.frames[i];
        std::string nm = f.fn->name.empty() ? "<cheyyuka>" : f.fn->name;
        trace.push_back(nm + "()" + (f.callFile ? " — " + shortFile(*f.callFile) + ":" + std::to_string(f.callLine) : ""));
    }
    if (tl.frames.size() > 12) trace.push_back("... " + std::to_string(tl.frames.size() - 12) + " more");
}
std::string ScriptError::report() const {
    std::string out = "Ayyo! ";
    if (!file.empty() && file != gMainFile) out += shortFile(file) + " ";
    if (line > 0) out += "Line " + std::to_string(line) + ": ";
    out += msg + "\n";
    for (auto& t : trace) out += "    vilichathu (called from) " + t + "\n";
    return out;
}
void failAt(int line, const std::string& msg) { throw ScriptError(line, msg); }
void fail(const std::string& msg) { throw ScriptError(tl.line, msg); }

// What a pidikkuka (catch) variable holds.
static Value caughtValue(const ScriptError& e) {
    if (e.val.t != T::Undef) return e.val;
    Value v = Value::map();
    Table& m = v.asMap()->m;
    m.set("message", Value::str(e.msg));
    m.set("line", Value::num(e.line));
    m.set("file", Value::str(shortFile(e.file)));
    Value tr = Value::arr();
    for (auto& t : e.trace) tr.asArr()->v.push_back(Value::str(t));
    m.set("trace", tr);
    return v;
}
static ScriptError thrownError(const Value& v, int line) {
    if (v.isStr()) return ScriptError(line, v.s());
    std::string text;
    Value* m = v.isMap() ? v.asMap()->m.find("message") : v.t == T::Inst ? v.asInst()->f.find("message") : nullptr;
    text = m ? toString(*m) : toString(v);
    if (v.t == T::Inst) text = v.asInst()->cls->name + ": " + text;
    ScriptError e(line, text);
    e.val = v;
    return e;
}

// ---------------------------------------------------------------------------
// Operators
// ---------------------------------------------------------------------------
static const char* opText(Op op) {
    static const char* t[] = {"+", "-", "*", "/", "%", "==", "!=", "<", ">", "<=", ">=", "&&", "||", "??", "-", "!"};
    return t[(int)op];
}

static Value applyOp(Op op, Value a, const Value& b, int line) {
    if (a.isNum() && b.isNum()) {
        double x = a.n, y = b.n;
        switch (op) {
            case Op::Add: return Value::num(x + y);
            case Op::Sub: return Value::num(x - y);
            case Op::Mul: return Value::num(x * y);
            case Op::Div: if (y == 0) failAt(line, "poojyam kondu harikkaruth (division by zero)"); return Value::num(x / y);
            case Op::Mod: if (y == 0) failAt(line, "poojyam kondu harikkaruth (modulo by zero)"); return Value::num(std::fmod(x, y));
            case Op::Eq: return Value::boolean(x == y);
            case Op::Ne: return Value::boolean(x != y);
            case Op::Lt: return Value::boolean(x < y);
            case Op::Gt: return Value::boolean(x > y);
            case Op::Le: return Value::boolean(x <= y);
            case Op::Ge: return Value::boolean(x >= y);
            default: break;
        }
    }
    switch (op) {
        case Op::Eq: return Value::boolean(valueEquals(a, b));
        case Op::Ne: return Value::boolean(!valueEquals(a, b));
        case Op::Add:
            if (a.isStr() || b.isStr()) {
                if (a.isStr() && a.o->rc == 1) {              // a temporary: extend it in place
                    a.asStr()->hash = 0;
                    if (b.isStr()) a.asStr()->s += b.s(); else a.asStr()->s += toString(b);
                    return a;
                }
                std::string l = toString(a), r = toString(b);
                l.reserve(l.size() + r.size());
                l += r;
                return Value::str(std::move(l));
            }
            if (a.isArr() && b.isArr()) {
                Value r = Value::arr();
                auto& v = r.asArr()->v;
                v = a.asArr()->v;
                v.insert(v.end(), b.asArr()->v.begin(), b.asArr()->v.end());
                return r;
            }
            failAt(line, "'+' ivide pattilla: " + typeName(a) + " + " + typeName(b) + " (cannot add these values)");
        case Op::Lt: case Op::Gt: case Op::Le: case Op::Ge:
            if (a.isStr() && b.isStr()) {
                int c = a.s().compare(b.s());
                return Value::boolean(op == Op::Lt ? c < 0 : op == Op::Gt ? c > 0 : op == Op::Le ? c <= 0 : c >= 0);
            }
            failAt(line, std::string("'") + opText(op) + "' comparison pattilla: " + typeName(a) + ", " + typeName(b) + " (cannot compare these values)");
        default:
            failAt(line, std::string("'") + opText(op) + "' number-il mathram: " + typeName(a) + ", " + typeName(b) + " (numeric operands required)");
    }
}

// ---------------------------------------------------------------------------
// Variables
// ---------------------------------------------------------------------------
static inline Env* envAt(Env* env, int hops) { while (hops-- > 0) env = env->parent.p; return env; }

static inline Value* findVar(const Expr* e, Env* env, const Cand** which = nullptr, Env** where = nullptr) {
    for (int i = 0; i < e->ncands; ++i) {
        const Cand& c = e->cands[i];
        Env* x = envAt(env, c.hops);
        if (c.slot < x->n && x->slots[c.slot].t != T::Undef) {
            if (which) *which = &c;
            if (where) *where = x;
            return &x->slots[c.slot];
        }
    }
    return nullptr;
}

[[noreturn]] static void undefinedVar(const Expr* e) {
    failAt(e->line, "'" + e->name + "' enna variable kandilla (undefined variable)");
}

static std::vector<Value>& history(Env* env, int slot) {
    if (!env->hist) env->hist.reset(new std::unordered_map<int, std::vector<Value>>());
    return (*env->hist)[slot];
}
static inline void store(Env* env, const Cand& c, Value v) {
    if (c.info->tracked) {
        auto& h = history(env, c.slot);
        if (h.empty() && env->slots[c.slot].t != T::Undef) h.push_back(env->slots[c.slot]);   // e.g. a loop variable
        h.push_back(v);
    }
    env->slots[c.slot] = std::move(v);
}
static std::vector<Value>& historyOf(const Expr* e, Env* env, Env** where = nullptr, int* slot = nullptr) {
    const Cand* c = nullptr; Env* x = nullptr;
    Value* v = findVar(e, env, &c, &x);
    if (!v) undefinedVar(e);
    auto& h = history(x, c->slot);
    if (h.empty()) h.push_back(*v);
    if (where) *where = x;
    if (slot) *slot = c->slot;
    return h;
}

// ---------------------------------------------------------------------------
// Members and indexes
// ---------------------------------------------------------------------------
static Value bindMethod(const Value& self, const Value& fn) {
    return Value(static_cast<Obj*>(new Bound(self, fn)));
}

static Value getMember(const Value& base, const Expr* e) {
    switch (base.t) {
        case T::Map: { Value* v = base.asMap()->m.find(e->key.p); return v ? *v : Value(); }
        case T::Inst: {
            Inst* i = base.asInst();
            if (Value* v = i->f.find(e->key.p)) return *v;
            if (Value* m = i->cls->findMethod(e->key.p)) return bindMethod(base, *m);
            failAt(e->line, i->cls->name + "-il '" + e->name + "' kandilla (no such field or method)");
        }
        case T::Super: {
            Super* s = static_cast<Super*>(base.o);
            Value* m = s->from ? s->from->findMethod(e->key.p) : nullptr;
            if (!m) failAt(e->line, "amma-yil '" + e->name + "' kandilla (parent class has no such method)");
            return bindMethod(Value(static_cast<Obj*>(s->self.p)), *m);
        }
        case T::Str: if (e->name == "length") return Value::num((double)base.s().size()); break;
        case T::Arr: if (e->name == "length") return Value::num((double)base.asArr()->v.size()); break;
        case T::Class: if (e->name == "name") return Value::str(base.asClass()->name); break;
        case T::Nil: case T::Undef:
            failAt(e->line, "illa-yil ninnu '" + e->name + "' edukkaan pattilla (cannot read a member of illa/null)");
        default: break;
    }
    if (findValueMethod(base.t, e->name))
        failAt(e->line, "'" + e->name + "' oru method aanu: ." + e->name + "(...) (this is a method, call it)");
    failAt(e->line, typeName(base) + "-il '" + e->name + "' kandilla (no such member)");
}

static size_t arrayIndex(const Value& idx, size_t size, int line, const char* what) {
    if (!idx.isNum()) failAt(line, "index oru number aayirikkanam (index must be a number)");
    if (!(idx.n >= 0 && idx.n < (double)size))
        failAt(line, std::string(what) + " index purathu (index out of range): " + numToString(idx.n) + ", neelam " + std::to_string(size));
    return (size_t)idx.n;
}
static Ref<Str> mapKey(const Value& k, int line) {
    if (k.isStr()) return Ref<Str>(k.asStr());
    if (k.isNum() || k.t == T::Bool) return Ref<Str>(new Str(toString(k)));
    failAt(line, "map key vakku allenkil akkam aayirikkanam (map keys must be strings or numbers), kittiyathu " + typeName(k));
}

static Value getIndex(const Value& base, const Value& idx, int line) {
    switch (base.t) {
        case T::Arr: { auto& a = base.asArr()->v; return a[arrayIndex(idx, a.size(), line, "array")]; }
        case T::Str: return charString((unsigned char)base.s()[arrayIndex(idx, base.s().size(), line, "string")]);
        case T::Map: { Value* v = base.asMap()->m.find(mapKey(idx, line).p); return v ? *v : Value(); }
        case T::Inst: {
            Value* v = base.asInst()->f.find(mapKey(idx, line).p);
            return v ? *v : Value();
        }
        case T::Nil: case T::Undef: failAt(line, "illa index cheyyaan pattilla (cannot index illa/null)");
        default: failAt(line, "index cheyyaan pattilla: " + typeName(base) + " (value is not indexable)");
    }
}
static void setIndex(const Value& base, const Value& idx, Value v, int line) {
    switch (base.t) {
        case T::Arr: { auto& a = base.asArr()->v; a[arrayIndex(idx, a.size(), line, "array")] = std::move(v); return; }
        case T::Map: base.asMap()->m.set(mapKey(idx, line), std::move(v)); return;
        case T::Inst: base.asInst()->f.set(mapKey(idx, line), std::move(v)); return;
        default: failAt(line, typeName(base) + " oru array allenkil map alla (cannot assign to an index of this value)");
    }
}
static void setMember(const Value& base, const Expr* e, Value v) {
    if (base.isMap()) { base.asMap()->m.set(e->key, std::move(v)); return; }
    if (base.t == T::Inst && !base.asInst()->cls->builtin) { base.asInst()->f.set(e->key, std::move(v)); return; }
    failAt(e->line, typeName(base) + "-il '." + e->name + "' set cheyyaan pattilla (cannot set a member on this value)");
}

// ---------------------------------------------------------------------------
// Evaluator
// ---------------------------------------------------------------------------
enum class Flow : uint8_t { Normal, Break, Continue, Return };

static Value eval(Expr* e, Env* env);
static Flow exec(Stmt* s, Env* env, Value& ret);
static Flow execBlock(Block* b, Env* env, Value& ret);

static Value makeFunc(FuncDef* d, Env* env) { return Value(static_cast<Obj*>(new Func(d, env))); }

static inline Flow execStmts(Block* b, Env* env, Value& ret) {
    for (Stmt* s : b->stmts) {
        Flow f = exec(s, env, ret);
        if (f != Flow::Normal) return f;
    }
    return Flow::Normal;
}

// Prepares block variables. Returns the Env the block runs in.
static Ref<Env> enterBlock(Block* b, Env* env) {
    Ref<Env> in(env);
    if (b->ownEnv) in = Ref<Env>(new Env(env, b->nslots));
    else for (int i = b->clearFrom; i < b->clearFrom + b->clearN; ++i) {
        env->slots[i] = Value::undef();
        if (env->hist) env->hist->erase(i);
    }
    for (auto& h : b->hoisted) in->slots[h.first] = makeFunc(h.second, in.p);
    return in;
}
static Flow execBlock(Block* b, Env* env, Value& ret) {
    if (!b->ownEnv && !b->clearN) return execStmts(b, env, ret);
    Ref<Env> in = enterBlock(b, env);
    return execStmts(b, in.p, ret);
}

struct CallGuard {                            // keeps traces and positions right, also on errors
    int line; const std::string* file;
    CallGuard(const FuncDef* d) : line(tl.line), file(tl.file) {
        tl.frames.push_back({d, line, file});
        tl.file = &d->file;
    }
    ~CallGuard() { tl.frames.pop_back(); tl.line = line; tl.file = file; }
};

static void startTracking(const FuncDef* d, Env* env) {
    for (size_t i = 0; i < d->params.size(); ++i)
        if (d->params[i].info->tracked) history(env, d->firstParam + (int)i).push_back(env->slots[d->firstParam + i]);
}

static Value runBody(Func* f, Env* env) {
    const FuncDef* d = f->def;
    checkStack();
    maybeCollect();
    CallGuard guard(d);
    startTracking(d, env);
    for (auto& h : d->body->hoisted) env->slots[h.first] = makeFunc(h.second, env);
    Value ret;
    execStmts(d->body, env, ret);
    return ret;
}

static void badArity(const std::string& name, int mn, int mx, int got) {
    std::string want = std::to_string(mn);
    if (mx < 0) want += "+"; else if (mx != mn) want += "-" + std::to_string(mx);
    fail("'" + (name.empty() ? std::string("cheyyuka") : name) + "' inu " + want + " arguments venam, kittiyathu " + std::to_string(got) +
         " (wrong number of arguments)");
}

static void setSelf(Func* f, Env* env, const Value& self) {
    env->slots[0] = self;
    if (f->home && f->home->parent && self.t == T::Inst)
        env->slots[1] = Value(static_cast<Obj*>(new Super(self.asInst(), f->home->parent.p)));
}

// args are moved from
static Value callFunc(Func* f, Value* args, int n, const Value* self) {
    Ref<Func> keep(f);
    const FuncDef* d = f->def;
    int np = (int)d->params.size();
    if (n < d->required || (!d->rest && n > np)) badArity(d->name, d->required, d->rest ? -1 : np, n);
    Ref<Env> env(new Env(f->env.p, d->nslots));
    if (d->isMethod) { if (!self) fail("'" + d->name + "' method-inu object venam (method called without an object)"); setSelf(f, env.p, *self); }
    Value* slots = env->slots + d->firstParam;
    int fixed = d->rest ? np - 1 : np;
    for (int i = 0; i < fixed && i < n; ++i) slots[i] = std::move(args[i]);
    if (d->rest) {
        slots[fixed] = Value::arr();
        for (int i = fixed; i < n; ++i) slots[fixed].asArr()->v.push_back(std::move(args[i]));
    }
    for (int i = n; i < fixed; ++i) slots[i] = eval(d->params[i].dflt, env.p);
    return runBody(f, env.p);
}

static Value callNative(Native* nf, Value* args, int n, const Value* self) {
    Ref<Native> keep(nf);
    if (n < nf->minArgs || (nf->maxArgs >= 0 && n > nf->maxArgs)) badArity(nf->name, nf->minArgs, nf->maxArgs, n);
    Args a{args, n, self ? *self : Value(), nf->name.c_str()};
    return nf->fn(a);
}

Value instantiate(Class* c, Value* args, int n) {
    static Str* ctor = intern("thudakkam");
    if (c->builtin) fail("'" + c->name + "' nerittu undakkaan pattilla (this class cannot be created directly)");
    Ref<Inst> inst(new Inst(c));
    Value self(static_cast<Obj*>(inst.p));
    if (Value* m = c->findMethod(ctor)) callFunc(static_cast<Func*>(m->o), args, n, &self);
    else if (n) badArity(c->name, 0, 0, n);
    return self;
}

Value callValue(const Value& fn, Value* args, int n, const Value* self) {
    switch (fn.t) {
        case T::Func:   return callFunc(static_cast<Func*>(fn.o), args, n, self);
        case T::Native: return callNative(static_cast<Native*>(fn.o), args, n, self);
        case T::Bound: { Ref<Bound> b(static_cast<Bound*>(fn.o)); return callValue(b->fn, args, n, &b->self); }
        case T::Class: { Ref<Class> c(fn.asClass()); return instantiate(c.p, args, n); }
        default: fail(typeName(fn) + " vilikkaan pattilla (value is not a function)");
    }
}
Value callValue(const Value& fn, std::vector<Value> args) { return callValue(fn, args.data(), (int)args.size()); }

const std::string& funcName(const Func* f) { return f->def->name; }
int funcArity(const Value& fn) {
    if (fn.t == T::Func) { auto* d = static_cast<Func*>(fn.o)->def; return d->rest ? 99 : (int)d->params.size(); }
    if (fn.t == T::Bound) return funcArity(static_cast<Bound*>(fn.o)->fn);
    return -1;
}

// A call site evaluates arguments straight into the callee's Env when it can.
static Value callExpr(const Value& fn, const std::vector<Expr*>& argx, Env* env, const Value* self, int line) {
    if (fn.t == T::Func) {
        Func* f = static_cast<Func*>(fn.o);
        const FuncDef* d = f->def;
        if (d->simple && argx.size() == d->params.size() && (!d->isMethod || self)) {
            Ref<Func> keep(f);
            Ref<Env> callee(new Env(f->env.p, d->nslots));
            if (d->isMethod) setSelf(f, callee.p, *self);
            for (size_t i = 0; i < argx.size(); ++i) callee->slots[d->firstParam + i] = eval(argx[i], env);
            tl.line = line;
            return runBody(f, callee.p);
        }
    }
    Value small[4];
    std::vector<Value> big;
    Value* args = small;
    int n = (int)argx.size();
    if (n > 4) { big.resize(n); args = big.data(); }
    for (int i = 0; i < n; ++i) args[i] = eval(argx[i], env);
    tl.line = line;
    return callValue(fn, args, n, self);
}

static Value evalCall(Expr* e, Env* env) {
    Expr* callee = e->a;
    if (callee->kind != Expr::Var) {
        Value fn = eval(callee, env);
        if (!fn.isCallable()) failAt(e->line, typeName(fn) + " vilikkaan pattilla (value is not a function)");
        return callExpr(fn, e->args, env, nullptr, e->line);
    }
    // Variables and functions may share a name (ithu total = total(x)), so skip
    // candidates that cannot be called while a callable one exists further out.
    Value fn;
    bool defined = false;
    for (int i = 0; i < callee->ncands; ++i) {
        const Cand& c = callee->cands[i];
        Env* x = envAt(env, c.hops);
        if (c.slot >= x->n || x->slots[c.slot].t == T::Undef) continue;
        defined = true;
        if (x->slots[c.slot].isCallable()) { fn = x->slots[c.slot]; break; }
    }
    if (!fn.isCallable() && callee->hasPrelude) { fn = callee->val; defined = true; }
    if (!fn.isCallable()) {
        if (defined) failAt(e->line, "'" + callee->name + "' oru cheyyuka alla (this is not a function)");
        failAt(e->line, "'" + callee->name + "' enna function kandilla (undefined function)");
    }
    return callExpr(fn, e->args, env, nullptr, e->line);
}

static Value evalMethod(Expr* e, Env* env) {
    Value base = eval(e->a, env);
    switch (base.t) {
        case T::Map: {
            Value* v = base.asMap()->m.find(e->key.p);
            if (!v || v->isNil()) {
                if (e->optional) return Value();
                failAt(e->line, "'" + e->name + "' enna function map-il kandilla (the map has no such function)");
            }
            if (!v->isCallable()) failAt(e->line, "'" + e->name + "' oru cheyyuka alla (this is not a function)");
            Value fn = *v;
            return callExpr(fn, e->args, env, nullptr, e->line);
        }
        case T::Inst: {
            Inst* i = base.asInst();
            if (Value* v = i->f.find(e->key.p)) {
                if (!v->isCallable()) failAt(e->line, "'" + e->name + "' oru cheyyuka alla (this is not a function)");
                Value fn = *v;
                return callExpr(fn, e->args, env, nullptr, e->line);
            }
            Value* m = i->cls->findMethod(e->key.p);
            if (!m) failAt(e->line, i->cls->name + "-il '" + e->name + "' enna method kandilla (no such method)");
            Value fn = *m;
            return callExpr(fn, e->args, env, &base, e->line);
        }
        case T::Nil: case T::Undef:
            if (e->optional) return Value();
            failAt(e->line, "illa-yil '" + e->name + "' vilikkaan pattilla (cannot call a method on illa/null)");
        case T::Str: case T::Arr: case T::Num: {
            const void*& cached = e->cache[base.t == T::Str ? 0 : base.t == T::Arr ? 1 : 2];
            if (!cached) cached = findValueMethod(base.t, e->name);
            auto* md = static_cast<const MethodDef*>(cached);
            if (!md) failAt(e->line, typeName(base) + "-inu '" + e->name + "' enna method illa (no such method)");
            Value small[4];
            std::vector<Value> big;
            Value* args = small;
            int n = (int)e->args.size();
            if (n > 4) { big.resize(n); args = big.data(); }
            for (int i = 0; i < n; ++i) args[i] = eval(e->args[i], env);
            tl.line = e->line;
            if (n < md->min || (md->max >= 0 && n > md->max)) badArity(md->name, md->min, md->max, n);
            Args a{args, n, std::move(base), md->name};
            return md->fn(a);
        }
        default: {
            Value fn = getMember(base, e);
            return callExpr(fn, e->args, env, nullptr, e->line);
        }
    }
}

static Value importModule(const std::string& name, int line);

static Value eval(Expr* e, Env* env) {
    switch (e->kind) {
        case Expr::Const: return e->val;
        case Expr::Var: {
            if (Value* v = findVar(e, env)) return *v;
            if (e->hasPrelude) return e->val;
            undefinedVar(e);
        }
        case Expr::Bin: {
            if (e->op == Op::And) { if (!truthy(eval(e->a, env))) return Value::boolean(false); return Value::boolean(truthy(eval(e->b, env))); }
            if (e->op == Op::Or)  { if (truthy(eval(e->a, env))) return Value::boolean(true); return Value::boolean(truthy(eval(e->b, env))); }
            Value a = eval(e->a, env);
            if (e->op == Op::Coalesce) return a.isNil() ? eval(e->b, env) : a;
            Value b = eval(e->b, env);
            return applyOp(e->op, std::move(a), b, e->line);
        }
        case Expr::Un: {
            Value v = eval(e->a, env);
            if (e->op == Op::Not) return Value::boolean(!truthy(v));
            if (!v.isNum()) failAt(e->line, "'-' number-il mathram (numeric operand required)");
            return Value::num(-v.n);
        }
        case Expr::Ternary: return eval(truthy(eval(e->a, env)) ? e->b : e->c, env);
        case Expr::Call: return evalCall(e, env);
        case Expr::Method: return evalMethod(e, env);
        case Expr::Index: {
            Value base = eval(e->a, env);
            if (e->optional && base.isNil()) return Value();
            Value idx = eval(e->b, env);
            return getIndex(base, idx, e->line);
        }
        case Expr::Member: {
            Value base = eval(e->a, env);
            if (e->optional && base.isNil()) return Value();
            return getMember(base, e);
        }
        case Expr::ArrayLit: {
            Value r = Value::arr();
            auto& v = r.asArr()->v;
            v.reserve(e->args.size());
            for (Expr* x : e->args) v.push_back(eval(x, env));
            return r;
        }
        case Expr::MapLit: {
            Value r = Value::map();
            Table& m = r.asMap()->m;
            for (size_t i = 0; i < e->args.size(); ++i) {
                if (!e->keys[i]) {
                    Value o = eval(e->args[i], env);
                    if (o.isNil()) continue;
                    if (!o.isMap()) failAt(e->line, "'...' map-il mathram (only maps can be spread here)");
                    for (size_t k = 0; k < o.asMap()->m.e.size(); ++k) {
                        auto& en = o.asMap()->m.e[k];
                        if (en.key) m.set(en.key, en.val);
                    }
                    continue;
                }
                Value k = eval(e->keys[i], env);
                m.set(mapKey(k, e->line), eval(e->args[i], env));
            }
            return r;
        }
        case Expr::Template: {
            std::string out;
            for (Expr* x : e->args) {
                if (x->kind == Expr::Const && x->val.isStr()) out += x->val.s();
                else out += toString(eval(x, env));
            }
            return Value::str(std::move(out));
        }
        case Expr::Lambda: return makeFunc(e->fn, env);
        case Expr::Pandu: {
            auto& h = historyOf(e, env);
            if ((int)h.size() <= e->back)
                failAt(e->line, "'" + e->name + "' inte charithram athra neelamilla (history too short: " + std::to_string(h.size()) +
                                " entries, asked " + std::to_string(e->back) + " back)");
            return h[h.size() - 1 - e->back];
        }
        case Expr::Orma: {
            Value r = Value::arr();
            r.asArr()->v = historyOf(e, env);
            return r;
        }
        case Expr::Import: return importModule(e->name, e->line);
    }
    failAt(e->line, "internal error");
}

// `s = s + a + b` and `s += a` append in place when the string is not shared,
// so building output piece by piece is linear instead of quadratic.
static bool appendInPlace(Value* slot, const Expr* target, Expr* rhs, bool compound, Env* env) {
    if (!slot->isStr()) return false;
    std::vector<Expr*> parts;
    if (compound) parts.push_back(rhs);
    else {
        Expr* x = rhs;
        while (x->kind == Expr::Bin && x->op == Op::Add) { parts.push_back(x->b); x = x->a; }
        if (parts.empty() || x->kind != Expr::Var || x->name != target->name) return false;
    }
    Value cur = *slot;
    std::string tail;
    for (size_t i = parts.size(); i-- > 0;) tail += toString(eval(parts[i], env));
    slot = findVar(target, env);                          // the operands may have run code
    if (slot && slot->isStr() && slot->o == cur.o && cur.o->rc == 2) {
        cur.asStr()->s += tail;
        cur.asStr()->hash = 0;
    } else {
        *slot = Value::str(cur.s() + tail);
    }
    return true;
}

static void assign(Stmt* s, Env* env) {
    Expr* t = s->target;
    if (t->kind == Expr::Var) {
        if (s->decl == Decl::New || s->decl == Decl::Const) {
            Value v = eval(s->expr, env);
            const Cand& c = t->cands[0];
            Env* x = envAt(env, c.hops);
            if (c.info->tracked) { history(x, c.slot).clear(); x->slots[c.slot] = Value::undef(); }
            store(x, c, std::move(v));
            return;
        }
        const Cand* c = nullptr; Env* x = nullptr;
        Value* slot = findVar(t, env, &c, &x);
        if (slot && c->info->isConst) failAt(s->line, "'" + t->name + "' sthiram aanu, maattaan pattilla (cannot assign to a constant)");
        if (slot && !c->info->tracked && (s->compound ? s->op == Op::Add : s->expr->kind == Expr::Bin && s->expr->op == Op::Add) &&
            appendInPlace(slot, t, s->expr, s->compound, env)) return;
        if (s->compound) {
            if (!slot) undefinedVar(t);
            Value cur = *slot;
            Value rhs = eval(s->expr, env);
            store(x, *c, applyOp(s->op, std::move(cur), rhs, s->line));
            return;
        }
        Value v = eval(s->expr, env);
        slot = findVar(t, env, &c, &x);                   // evaluating may have created it
        if (!slot) {
            if (s->decl == Decl::Bare)
                failAt(s->line, "'" + t->name + "' enna variable kandilla; aadyam 'ithu " + t->name + " = ...' (undefined variable; declare it with ithu)");
            for (int i = 0; i < t->ncands; ++i) if (t->cands[i].isHome) { c = &t->cands[i]; break; }
            if (!c) failAt(s->line, "internal error: no home for " + t->name);
            x = envAt(env, c->hops);
        }
        store(x, *c, std::move(v));
        return;
    }
    Value base = eval(t->a, env);
    if (t->kind == Expr::Member) {
        Value v = eval(s->expr, env);
        if (s->compound) v = applyOp(s->op, getMember(base, t), v, s->line);
        setMember(base, t, std::move(v));
    } else {
        Value idx = eval(t->b, env);
        Value v = eval(s->expr, env);
        if (s->compound) v = applyOp(s->op, getIndex(base, idx, t->line), v, s->line);
        setIndex(base, idx, std::move(v), t->line);
    }
}

static Flow forEach(Stmt* s, Env* env, Value& ret) {
    Value seq = eval(s->expr, env);
    Block* b = s->body;
    auto step = [&](Value first, Value second) -> Flow {
        Ref<Env> in = enterBlock(b, env);
        in->slots[s->slot] = std::move(first);
        if (s->slot2 >= 0) in->slots[s->slot2] = std::move(second);
        return execStmts(b, in.p, ret);
    };
    bool pair = s->slot2 >= 0;
    // one name: the element (or key, for maps); two names: index/key and value
    if (seq.isArr()) {
        auto& v = seq.asArr()->v;
        for (size_t i = 0; i < v.size(); ++i) {
            Flow f = pair ? step(Value::num((double)i), v[i]) : step(v[i], Value());
            if (f == Flow::Break) break;
            if (f == Flow::Return) return f;
        }
    } else if (seq.isMap() || seq.t == T::Inst) {
        Table& m = seq.isMap() ? seq.asMap()->m : seq.asInst()->f;
        std::vector<Ref<Str>> ks;                         // snapshot: the body may edit the map
        for (auto& en : m.e) if (en.key) ks.push_back(en.key);
        for (auto& k : ks) {
            Value* at = m.find(k.p);
            if (!at) continue;
            Flow f = step(Value(static_cast<Obj*>(k.p)), pair ? *at : Value());
            if (f == Flow::Break) break;
            if (f == Flow::Return) return f;
        }
    } else if (seq.isStr()) {
        for (size_t i = 0; i < seq.s().size();) {         // whole UTF-8 characters
            size_t n = 1;
            unsigned char c = (unsigned char)seq.s()[i];
            if (c >= 0xC0) while (i + n < seq.s().size() && ((unsigned char)seq.s()[i + n] & 0xC0) == 0x80) ++n;
            Value ch = Value::str(seq.s().substr(i, n));
            Flow f = pair ? step(Value::num((double)i), ch) : step(ch, Value());
            i += n;
            if (f == Flow::Break) break;
            if (f == Flow::Return) return f;
        }
    } else failAt(s->line, "'oro' " + typeName(seq) + "-il pattilla (can only loop over arrays, maps and strings)");
    return Flow::Normal;
}

static Flow tryStatement(Stmt* s, Env* env, Value& ret) {
    Flow f = Flow::Normal;
    std::unique_ptr<ScriptError> pending;
    try { f = execBlock(s->body, env, ret); }
    catch (ScriptError& e) { pending.reset(new ScriptError(e)); }
    catch (std::bad_alloc&) { pending.reset(new ScriptError(s->line, "memory theernnu (out of memory)")); }
    if (pending && s->elseBody) {
        Value caught = caughtValue(*pending);
        pending.reset();
        try {
            Ref<Env> in = (s->elseBody->ownEnv || s->elseBody->clearN) ? enterBlock(s->elseBody, env) : Ref<Env>(env);
            if (s->slot >= 0) in->slots[s->slot] = caught;
            f = execStmts(s->elseBody, in.p, ret);
        } catch (ScriptError& e) {
            if (!s->finallyBody) throw;
            pending.reset(new ScriptError(e));
        }
    }
    if (s->finallyBody) {
        Value ret2;
        Flow f2 = execBlock(s->finallyBody, env, ret2);
        if (f2 != Flow::Normal) { ret = ret2; return f2; }
    }
    if (pending) throw *pending;
    return f;
}

static void classDecl(Stmt* s, Env* env) {
    Ref<Class> c(new Class(s->name));
    if (s->expr) {
        Value p = eval(s->expr, env);
        if (p.t != T::Class || p.asClass()->builtin) failAt(s->line, "'" + s->name + "' inte parent oru vargam alla (the parent is not a class)");
        c->parent = Ref<Class>(p.asClass());
    }
    for (FuncDef* m : s->methods) {
        Func* f = new Func(m, env);
        Value v(static_cast<Obj*>(f));
        f->home = c.p;
        c->methods.set(Ref<Str>(intern(m->name)), v);
    }
    env->slots[s->slot] = Value(static_cast<Obj*>(c.p));
}

static Flow exec(Stmt* s, Env* env, Value& ret) {
    switch (s->kind) {
        case Stmt::Assign: assign(s, env); return Flow::Normal;
        case Stmt::ExprStmt: eval(s->expr, env); return Flow::Normal;
        case Stmt::If:
            if (truthy(eval(s->expr, env))) return execBlock(s->body, env, ret);
            return s->elseBody ? execBlock(s->elseBody, env, ret) : Flow::Normal;
        case Stmt::While:
            while (truthy(eval(s->expr, env))) {
                Flow f = execBlock(s->body, env, ret);
                if (f == Flow::Break) break;
                if (f == Flow::Return) return f;
            }
            return Flow::Normal;
        case Stmt::ForEach: return forEach(s, env, ret);
        case Stmt::Return: ret = s->expr ? eval(s->expr, env) : Value(); return Flow::Return;
        case Stmt::Break: return Flow::Break;
        case Stmt::Continue: return Flow::Continue;
        case Stmt::Print: writeOut(toString(eval(s->expr, env)) + "\n"); return Flow::Normal;
        case Stmt::Rewind: {
            Env* x; int slot;
            auto& h = historyOf(s->target, env, &x, &slot);
            if ((int)h.size() <= s->back)
                failAt(s->line, "'" + s->target->name + "' ithra pinnilekku pokan pattilla (cannot rewind that far: history has " +
                                std::to_string(h.size()) + " entries)");
            h.resize(h.size() - s->back);
            x->slots[slot] = h.back();
            return Flow::Normal;
        }
        case Stmt::Try: return tryStatement(s, env, ret);
        case Stmt::Throw: { Value v = eval(s->expr, env); throw thrownError(v, s->line); }
        case Stmt::ClassDecl: classDecl(s, env); return Flow::Normal;
        case Stmt::Nop: return Flow::Normal;
    }
    return Flow::Normal;
}

// ---------------------------------------------------------------------------
// Builtin registration
// ---------------------------------------------------------------------------
Table& prelude() { static Table* t = new Table(); return *t; }
void defineNative(const char* name, int mn, int mx, NativeFn fn) {
    prelude().set(name, Value(static_cast<Obj*>(new Native(name, mn, mx, std::move(fn)))));
}
ModuleBuilder::ModuleBuilder(const char* nm) : map(new Map()), name(nm) { prelude().set(nm, Value(static_cast<Obj*>(map.p))); }
ModuleBuilder& ModuleBuilder::fn(const char* n, int mn, int mx, NativeFn f) {
    map->m.set(n, Value(static_cast<Obj*>(new Native(name + "." + n, mn, mx, std::move(f)))));
    return *this;
}
ModuleBuilder& ModuleBuilder::value(const char* n, Value v) { map->m.set(n, std::move(v)); return *this; }
Class* nativeClass(const char* name, std::initializer_list<MethodDef> methods) {
    Class* c = new Class(name);
    ++c->rc;
    c->builtin = true;
    for (auto& m : methods)
        c->methods.set(Ref<Str>(intern(m.name)), Value(static_cast<Obj*>(new Native(m.name, m.min, m.max, m.fn))));
    return c;
}

// ---------------------------------------------------------------------------
// Modules and programs
// ---------------------------------------------------------------------------
std::string absolutePath(const std::string& p) {
    std::error_code ec;
    fs::path c = fs::weakly_canonical(fs::path(p), ec);
    return ec ? fs::absolute(fs::path(p)).string() : c.string();
}
std::string dirName(const std::string& p) { return fs::path(p).parent_path().string(); }
std::string resolveImport(const std::string& from, const std::string& name) {
    if (gBundle) return (fs::path(from).parent_path() / name).lexically_normal().generic_string();
    return absolutePath((fs::path(dirName(from)) / name).string());
}
std::string loadSource(const std::string& path) {
    if (gBundle) {
        auto it = gBundle->files.find(path);
        if (it != gBundle->files.end()) return it->second;
    }
    std::ifstream f(path, std::ios::binary);
    std::error_code ec;
    if (!f || fs::is_directory(path, ec)) fail("'" + path + "' file thurakkan pattilla (cannot open file)");
    std::ostringstream ss;
    ss << f.rdbuf();
    return ss.str();
}
std::vector<std::string> findImports(const std::string& src, std::vector<std::string>* webPages) {
    std::vector<std::string> out, pages;
    auto toks = lex(src);
    for (size_t i = 0; i + 1 < toks.size(); ++i) {
        // app.page("/", "client.mang") needs its file too
        if (i + 5 < toks.size() && toks[i].type == Tok::Op && toks[i].text == "." && toks[i + 1].text == "page" && toks[i + 2].type == Tok::LParen &&
            toks[i + 3].type == Tok::Str && toks[i + 4].type == Tok::Comma && toks[i + 5].type == Tok::Str) pages.push_back(toks[i + 5].text);
        if (toks[i].type != Tok::Kw || toks[i].text != "ulpeduthuka") continue;
        size_t k = toks[i + 1].type == Tok::LParen ? i + 2 : i + 1;
        if (k < toks.size() && toks[k].type == Tok::Str) out.push_back(toks[k].text);
    }
    if (webPages) *webPages = pages;
    return out;
}

static const std::string* keepName(const std::string& s) { return &intern(s)->s; }

static Value importModule(const std::string& name, int line) {
    static std::unordered_map<std::string, Value>* loaded = new std::unordered_map<std::string, Value>();
    static std::unordered_map<std::string, std::thread::id>* loading = new std::unordered_map<std::string, std::thread::id>();
    tl.line = line;
    std::string path = resolveImport(tl.file ? *tl.file : gMainFile, name);
    auto busy = loading->find(path);
    if (busy != loading->end()) {
        if (busy->second == std::this_thread::get_id())
            fail("'" + name + "' vattathil ulpeduthunnu (circular import)");
        waitUntil([&] { return !loading->count(path); });  // another thread is loading it
    }
    auto it = loaded->find(path);
    if (it != loaded->end()) return it->second;

    std::string src = loadSource(path);
    (*loading)[path] = std::this_thread::get_id();
    struct Done {
        std::string p;
        decltype(loading) l;
        ~Done() { l->erase(p); notifyAll(); }
    } done{path, loading};

    const std::string* file = keepName(path);
    auto* scope = new ModuleScope();
    FuncDef* def;
    {
        struct FileGuard { const std::string* f = tl.file; ~FileGuard() { tl.file = f; } } g;
        tl.file = file;
        def = parseProgram(src, *file);
        def->name = "ulpeduthuka " + name;
        resolveProgram(def, *scope, prelude());
    }
    Ref<Env> env(new Env(nullptr, def->nslots));
    Ref<Func> fn(new Func(def, nullptr));
    runBody(fn.p, env.p);

    Value exports = Value::map();
    for (auto& kv : scope->names) {
        std::string nm = kv.first;
        bool isFn = nm.size() > 2 && nm.compare(nm.size() - 2, 2, "()") == 0;
        if (isFn) nm.resize(nm.size() - 2);
        if (nm[0] == '_' || env->slots[kv.second].t == T::Undef) continue;      // _name is private
        if (isFn && exports.asMap()->m.find(nm)) continue;
        exports.asMap()->m.set(nm, env->slots[kv.second]);
    }
    (*loaded)[path] = exports;
    return exports;
}

static ModuleScope* gMainScope;
static Env* gMainEnv;
Value findGlobalFunction(const std::string& name) {
    for (const std::string& k : {name, name + "()"}) {
        auto it = gMainScope->names.find(k);
        if (it != gMainScope->names.end() && gMainEnv->slots[it->second].isCallable()) return gMainEnv->slots[it->second];
    }
    fail("'" + name + "' enna function kandilla (undefined function)");
}

void runMain(const std::string& path, const std::vector<std::string>& args) {
    gMainFile = gBundle ? path : absolutePath(path);
    const std::string* file = keepName(gMainFile);
    tl.file = file;
    std::string src = loadSource(gMainFile);
    FuncDef* def = parseProgram(src, *file);
    Value av = Value::arr();
    for (auto& a : args) av.asArr()->v.push_back(Value::str(a));
    prelude().set("ARGS", av);
    auto* scope = new ModuleScope();
    resolveProgram(def, *scope, prelude());
    Env* env = new Env(nullptr, def->nslots);
    ++env->rc;                                            // globals live until the process ends
    gMainScope = scope;
    gMainEnv = env;
    for (auto& h : def->body->hoisted) env->slots[h.first] = makeFunc(h.second, env);
    Value ret;
    execStmts(def->body, env, ret);
}

int checkFile(const std::string& path) {
    gMainFile = absolutePath(path);
    tl.file = keepName(gMainFile);
    FuncDef* def = parseProgram(loadSource(gMainFile), gMainFile);
    prelude().set("ARGS", Value::arr());
    ModuleScope scope;
    auto problems = resolveProgram(def, scope, prelude());
    for (auto& p : problems)
        writeOut("Line " + std::to_string(p.first) + ": '" + p.second + "' evideyum undakkiyittilla (never defined)\n");
    if (problems.empty()) writeOut("Sheri! Thettukal onnumilla (no problems found)\n");
    return problems.empty() ? 0 : 1;
}

void repl() {
    writeOut("Manglish " MANGLISH_VERSION " — purathu (exit) ennu ezhuthi nirthuka\n");
    gMainFile = absolutePath("<repl>");
    const std::string* file = keepName(gMainFile);
    prelude().set("ARGS", Value::arr());
    auto* scope = gMainScope = new ModuleScope();
    scope->trackAll = true;
    Env* env = gMainEnv = new Env(nullptr, 0);
    ++env->rc;
    std::string code, line;
    while (true) {
        writeOut(code.empty() ? ">>> " : "... ");
        flushOut();
        { LockReleased r; if (!std::getline(std::cin, line)) break; }
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (code.empty() && (line == "purathu" || line == "exit")) break;
        bool blank = line.empty();
        code += line + "\n";
        tl.file = file; tl.frames.clear(); tl.line = 0;
        try {
            int depth = 0;                                // wait for closing brackets
            try {
                for (auto& t : lex(code)) {
                    if (t.type == Tok::LBrace || t.type == Tok::LParen || t.type == Tok::LBracket) ++depth;
                    if (t.type == Tok::RBrace || t.type == Tok::RParen || t.type == Tok::RBracket) --depth;
                }
            } catch (ScriptError&) { if (!blank) continue; throw; }
            if (depth > 0 && !blank) continue;
            FuncDef* def = parseProgram(code, *file);
            code.clear();
            resolveProgram(def, *scope, prelude());
            env->grow(def->nslots);
            for (auto& h : def->body->hoisted) env->slots[h.first] = makeFunc(h.second, env);
            auto& st = def->body->stmts;
            for (size_t i = 0; i < st.size(); ++i) {
                if (st[i]->kind == Stmt::ExprStmt) {
                    Value v = eval(st[i]->expr, env);
                    if (!v.isNil()) writeOut(toRepr(v) + "\n");
                } else { Value ret; exec(st[i], env, ret); }
            }
        } catch (ScriptError& e) {
            code.clear();
            writeErr(e.report());
        }
    }
    writeOut("\n");
}
