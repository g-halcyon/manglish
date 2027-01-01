// ============================================================================
//  Manglish 3 — values, heap objects and memory management
//
//  A Value is a 16-byte tagged union. Heap objects are intrusively reference
//  counted, so memory is released as soon as it is unreachable; a backup cycle
//  collector (collectCycles) reclaims reference cycles such as closures that
//  capture themselves. Everything here is protected by the interpreter lock
//  (see interp.h), so the counters do not need to be atomic.
// ============================================================================
#pragma once
#include <cstdint>
#include <cstring>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

enum class T : uint8_t {
    Undef,                      // internal: variable slot that was never assigned
    Nil, Num, Bool,
    Str, Arr, Map, Func, Native, Bound, Class, Inst, Super,
    Env                         // internal: activation record
};

struct Obj {
    uint32_t rc = 0;
    T type;
    explicit Obj(T t) : type(t) {}
};

void destroyObj(Obj* o);

struct Str; struct Arr; struct Map; struct Func; struct Native; struct Bound;
struct Class; struct Inst; struct Super; struct Env;

struct Value {
    T t;
    union { double n; bool b; Obj* o; };

    Value() : t(T::Nil), n(0) {}
    Value(const Value& v) : t(v.t), n(0) { copyBits(v); if (isObj()) ++o->rc; }
    Value(Value&& v) noexcept : t(v.t), n(0) { copyBits(v); v.t = T::Nil; }
    Value& operator=(const Value& v) {
        if (this != &v) { Value tmp(v); swap(tmp); }
        return *this;
    }
    Value& operator=(Value&& v) noexcept {
        if (this != &v) { Value tmp(std::move(v)); swap(tmp); }
        return *this;
    }
    ~Value() { if (isObj() && --o->rc == 0) destroyObj(o); }

    explicit Value(Obj* obj) : t(obj->type), o(obj) { ++o->rc; }
    static Value num(double d)  { Value v; v.t = T::Num; v.n = d; return v; }
    static Value boolean(bool x){ Value v; v.t = T::Bool; v.n = 0; v.b = x; return v; }
    static Value undef()        { Value v; v.t = T::Undef; return v; }
    static Value str(std::string s);
    static Value arr();
    static Value map();

    void swap(Value& v) noexcept {
        unsigned char tmp[sizeof(Value)];
        std::memcpy(tmp, (void*)this, sizeof(Value));
        std::memcpy((void*)this, (void*)&v, sizeof(Value));
        std::memcpy((void*)&v, tmp, sizeof(Value));
    }

    bool isObj()  const { return t >= T::Str; }
    bool isNil()  const { return t == T::Nil || t == T::Undef; }
    bool isNum()  const { return t == T::Num; }
    bool isStr()  const { return t == T::Str; }
    bool isArr()  const { return t == T::Arr; }
    bool isMap()  const { return t == T::Map; }
    bool isCallable() const { return t >= T::Func && t <= T::Class; }

    inline Str*    asStr() const;
    inline Arr*    asArr() const;
    inline Map*    asMap() const;
    inline Inst*   asInst() const;
    inline Class*  asClass() const;
    const std::string& s() const;            // string contents (must be a Str)

private:
    void copyBits(const Value& v) { std::memcpy((void*)&n, (const void*)&v.n, sizeof(n)); }
};
static_assert(sizeof(Value) == 16, "Value should stay two words");

// Owning pointer to a heap object.
template <class X> struct Ref {
    X* p = nullptr;
    Ref() {}
    Ref(X* x) : p(x) { if (p) ++p->rc; }
    Ref(const Ref& r) : p(r.p) { if (p) ++p->rc; }
    Ref(Ref&& r) noexcept : p(r.p) { r.p = nullptr; }
    Ref& operator=(Ref r) noexcept { std::swap(p, r.p); return *this; }
    ~Ref() { if (p && --p->rc == 0) destroyObj(p); }
    X* operator->() const { return p; }
    X& operator*() const { return *p; }
    explicit operator bool() const { return p != nullptr; }
};

// ---------------------------------------------------------------------------
// Objects
// ---------------------------------------------------------------------------
struct Str : Obj {
    std::string s;
    size_t hash = 0;                          // 0 = not computed yet
    explicit Str(std::string x) : Obj(T::Str), s(std::move(x)) {}
};

// Objects that can take part in reference cycles live on the collector's list.
struct GcObj : Obj {
    GcObj *prev = nullptr, *next = nullptr;
    int64_t gcref = 0;
    explicit GcObj(T t);
    ~GcObj();
    GcObj(const GcObj&) = delete;
    GcObj& operator=(const GcObj&) = delete;
};

struct Arr : GcObj {
    std::vector<Value> v;
    Arr() : GcObj(T::Arr) {}
};

// Insertion-ordered hash table with string keys. Small tables (most objects in
// practice) are scanned linearly; an index is built once they grow past that.
class Table {
public:
    struct Entry { Ref<Str> key; Value val; };   // null key = deleted

    Value* find(const Str* k);
    Value* find(std::string_view k);
    void   set(const Ref<Str>& k, Value v);
    void   set(std::string_view k, Value v);
    bool   erase(const Str* k);
    void   clear() { std::vector<Entry> old; old.swap(e); idx.clear(); live = 0; }
    size_t size() const { return live; }

    std::vector<Entry> e;
private:
    std::vector<int32_t> idx;                    // open addressing; -1 = empty
    size_t live = 0;
    long   locate(std::string_view k, size_t h, const Str* same) const;
    void   rebuild();
    void   insertIndex(size_t h, int32_t at);
};

struct Map : GcObj {
    Table m;
    Map() : GcObj(T::Map) {}
};

// Activation record: one per function call, and one per loop iteration / block
// whose variables are captured by a closure.
struct Env : GcObj {
    static const int INLINE = 6;
    Ref<Env> parent;
    Value* slots;
    int n;
    std::unique_ptr<std::unordered_map<int, std::vector<Value>>> hist;  // time travel
    Value inl[INLINE];
    Env(Env* p, int count);
    ~Env();
    void grow(int count);
};

struct FuncDef;
struct Func : GcObj {
    FuncDef* def;
    Ref<Env> env;
    Class* home = nullptr;                       // class that defined this method
    Func(FuncDef* d, Env* e) : GcObj(T::Func), def(d), env(e) {}
};

// Arguments handed to a native (C++) function.
struct Args {
    Value* v; int n; Value self; const char* name;
    bool has(int i) const { return i < n && !v[i].isNil(); }
    const Value& any(int i) const;
    double num(int i) const;
    double num(int i, double dflt) const { return has(i) ? num(i) : dflt; }
    long long integer(int i) const;
    long long integer(int i, long long dflt) const { return has(i) ? integer(i) : dflt; }
    const std::string& str(int i) const;
    std::string str(int i, const char* dflt) const { return has(i) ? str(i) : std::string(dflt); }
    Arr* arr(int i) const;
    Map* map(int i) const;
    const Value& fn(int i) const;
};
using NativeFn = std::function<Value(Args&)>;

struct Native : Obj {
    std::string name;
    NativeFn fn;
    int minArgs, maxArgs;                        // maxArgs < 0 = variadic
    Native(std::string nm, int mn, int mx, NativeFn f)
        : Obj(T::Native), name(std::move(nm)), fn(std::move(f)), minArgs(mn), maxArgs(mx) {}
};

struct Bound : GcObj {
    Value self, fn;
    Bound(Value s, Value f) : GcObj(T::Bound), self(std::move(s)), fn(std::move(f)) {}
};

struct Class : GcObj {
    std::string name;
    Ref<Class> parent;
    Table methods;
    bool builtin = false;
    explicit Class(std::string n) : GcObj(T::Class), name(std::move(n)) {}
    Value* findMethod(const Str* k);
};

struct Inst : GcObj {
    Ref<Class> cls;
    Table f;
    std::shared_ptr<void> native;                // C++ state behind builtin classes
    explicit Inst(Class* c) : GcObj(T::Inst), cls(c) {}
};

struct Super : GcObj {                           // the value of `amma` in a method
    Ref<Inst> self;
    Ref<Class> from;
    Super(Inst* i, Class* c) : GcObj(T::Super), self(i), from(c) {}
};

inline Str*   Value::asStr()   const { return static_cast<Str*>(o); }
inline Arr*   Value::asArr()   const { return static_cast<Arr*>(o); }
inline Map*   Value::asMap()   const { return static_cast<Map*>(o); }
inline Inst*  Value::asInst()  const { return static_cast<Inst*>(o); }
inline Class* Value::asClass() const { return static_cast<Class*>(o); }
inline const std::string& Value::s() const { return asStr()->s; }

// ---------------------------------------------------------------------------
// Helpers
// ---------------------------------------------------------------------------
std::string numToString(double d);
std::string toString(const Value& v);            // what kanikkuka prints
std::string toRepr(const Value& v, int depth = 0); // strings quoted, for nesting
std::string typeName(const Value& v);            // what tharam() returns
bool  truthy(const Value& v);
bool  valueEquals(const Value& a, const Value& b, int depth = 0);
Value charString(unsigned char c);               // shared one-byte strings
Str*  intern(const std::string& s);              // immortal string (names in the AST)

void   maybeCollect();                           // run the collector if it is due
size_t collectCycles();                          // returns number of objects freed
size_t liveObjects();
