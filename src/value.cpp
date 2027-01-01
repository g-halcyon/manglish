// Values, hash tables and the cycle collector. See value.h.
#include "value.h"
#include "interp.h"
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>

// ---------------------------------------------------------------------------
// Object lifetime
// ---------------------------------------------------------------------------
static GcObj gHead(T::Undef);                    // circular list sentinel
static size_t gCount = 0;
static size_t gThreshold = 200000;

GcObj::GcObj(T t) : Obj(t) {
    if (t == T::Undef) { prev = next = this; return; }
    next = &gHead; prev = gHead.prev;
    prev->next = this; gHead.prev = this;
    ++gCount;
}
GcObj::~GcObj() {
    if (type == T::Undef) return;
    prev->next = next; next->prev = prev;
    --gCount;
}
size_t liveObjects() { return gCount; }

static void deleteObj(Obj* o) {
    switch (o->type) {
        case T::Str:    delete static_cast<Str*>(o); break;
        case T::Arr:    delete static_cast<Arr*>(o); break;
        case T::Map:    delete static_cast<Map*>(o); break;
        case T::Func:   delete static_cast<Func*>(o); break;
        case T::Native: delete static_cast<Native*>(o); break;
        case T::Bound:  delete static_cast<Bound*>(o); break;
        case T::Class:  delete static_cast<Class*>(o); break;
        case T::Inst:   delete static_cast<Inst*>(o); break;
        case T::Super:  delete static_cast<Super*>(o); break;
        case T::Env:    delete static_cast<Env*>(o); break;
        default: break;
    }
}

// Releasing a long linked structure would recurse once per node, so past a
// fixed depth objects are queued and freed iteratively by the outermost call.
void destroyObj(Obj* o) {
    static int depth = 0;
    static std::vector<Obj*> pending;
    if (o->type == T::Str) { delete static_cast<Str*>(o); return; }
    if (depth >= 64) { pending.push_back(o); return; }
    ++depth;
    deleteObj(o);
    if (depth == 1)
        while (!pending.empty()) {
            Obj* p = pending.back(); pending.pop_back();
            deleteObj(p);
        }
    --depth;
}

Env::Env(Env* p, int count) : GcObj(T::Env), parent(p), slots(inl), n(count) {
    if (count > INLINE) slots = new Value[count];
    for (int i = 0; i < count; ++i) slots[i].t = T::Undef;
}
Env::~Env() { if (slots != inl) delete[] slots; }
void Env::grow(int count) {
    if (count <= n) return;
    if (count > INLINE) {
        Value* ns = new Value[count];
        for (int i = 0; i < n; ++i) ns[i] = std::move(slots[i]);
        for (int i = n; i < count; ++i) ns[i].t = T::Undef;
        if (slots != inl) delete[] slots;
        slots = ns;
    } else {
        for (int i = n; i < count; ++i) slots[i].t = T::Undef;
    }
    n = count;
}

// ---------------------------------------------------------------------------
// Cycle collector (trial deletion, as in CPython): subtract the references that
// come from other tracked objects; whatever still has references left is held
// from outside (C++ locals, the running program) and is a root.
// ---------------------------------------------------------------------------
static bool isTracked(const Value& v) {
    return v.isObj() && v.t != T::Str && v.t != T::Native;
}

template <class F> static void visitTable(Table& t, F&& f) {
    for (auto& en : t.e) if (en.key && isTracked(en.val)) f(static_cast<GcObj*>(en.val.o));
}

template <class F> static void visitChildren(GcObj* o, F&& f) {
    auto val = [&](const Value& v) { if (isTracked(v)) f(static_cast<GcObj*>(v.o)); };
    switch (o->type) {
        case T::Arr:  for (auto& v : static_cast<Arr*>(o)->v) val(v); break;
        case T::Map:  visitTable(static_cast<Map*>(o)->m, f); break;
        case T::Func: if (static_cast<Func*>(o)->env) f(static_cast<Func*>(o)->env.p); break;
        case T::Bound: val(static_cast<Bound*>(o)->self); val(static_cast<Bound*>(o)->fn); break;
        case T::Class: {
            Class* c = static_cast<Class*>(o);
            if (c->parent) f(c->parent.p);
            visitTable(c->methods, f);
            break;
        }
        case T::Inst: {
            Inst* i = static_cast<Inst*>(o);
            if (i->cls) f(i->cls.p);
            visitTable(i->f, f);
            break;
        }
        case T::Super: {
            Super* s = static_cast<Super*>(o);
            if (s->self) f(s->self.p);
            if (s->from) f(s->from.p);
            break;
        }
        case T::Env: {
            Env* e = static_cast<Env*>(o);
            if (e->parent) f(e->parent.p);
            for (int i = 0; i < e->n; ++i) val(e->slots[i]);
            if (e->hist) for (auto& kv : *e->hist) for (auto& v : kv.second) val(v);
            break;
        }
        default: break;
    }
}

static void dropChildren(GcObj* o) {
    switch (o->type) {
        case T::Arr:   { std::vector<Value> old; old.swap(static_cast<Arr*>(o)->v); break; }
        case T::Map:   static_cast<Map*>(o)->m.clear(); break;
        case T::Func:  static_cast<Func*>(o)->env = Ref<Env>(); break;
        case T::Bound: static_cast<Bound*>(o)->self = Value(); static_cast<Bound*>(o)->fn = Value(); break;
        case T::Class: static_cast<Class*>(o)->methods.clear(); static_cast<Class*>(o)->parent = Ref<Class>(); break;
        case T::Inst:  static_cast<Inst*>(o)->f.clear(); break;
        case T::Super: static_cast<Super*>(o)->self = Ref<Inst>(); break;
        case T::Env: {
            Env* e = static_cast<Env*>(o);
            e->hist.reset();
            for (int i = 0; i < e->n; ++i) e->slots[i] = Value();
            e->parent = Ref<Env>();
            break;
        }
        default: break;
    }
}

size_t collectCycles() {
    for (GcObj* o = gHead.next; o != &gHead; o = o->next) o->gcref = o->rc;
    for (GcObj* o = gHead.next; o != &gHead; o = o->next)
        visitChildren(o, [](GcObj* c) { --c->gcref; });

    const int64_t REACHED = INT64_MAX;
    std::vector<GcObj*> work;
    for (GcObj* o = gHead.next; o != &gHead; o = o->next)
        if (o->gcref > 0) { o->gcref = REACHED; work.push_back(o); }
    while (!work.empty()) {
        GcObj* o = work.back(); work.pop_back();
        visitChildren(o, [&](GcObj* c) {
            if (c->gcref != REACHED) { c->gcref = REACHED; work.push_back(c); }
        });
    }

    std::vector<GcObj*> dead;
    for (GcObj* o = gHead.next; o != &gHead; o = o->next)
        if (o->gcref != REACHED) { ++o->rc; dead.push_back(o); }   // keep alive while unlinking
    for (GcObj* o : dead) dropChildren(o);
    for (GcObj* o : dead) if (--o->rc == 0) destroyObj(o);
    return dead.size();
}

void maybeCollect() {
    if (gCount < gThreshold) return;
    collectCycles();
    gThreshold = gCount * 2 > 200000 ? gCount * 2 : 200000;
}

// ---------------------------------------------------------------------------
// Table
// ---------------------------------------------------------------------------
// Seeded per process so that request data cannot be crafted to collide.
static size_t hashSeed() {
    static size_t seed = (size_t)std::chrono::high_resolution_clock::now().time_since_epoch().count() ^
                         (size_t)(uintptr_t)&gHead;
    return seed;
}
static size_t hashBytes(std::string_view s) {
    uint64_t h = 1469598103934665603ull ^ hashSeed();
    for (unsigned char c : s) { h ^= c; h *= 1099511628211ull; }
    h ^= h >> 32;
    return h ? (size_t)h : 1;
}
static size_t hashOf(const Str* s) {
    if (!s->hash) const_cast<Str*>(s)->hash = hashBytes(s->s);
    return s->hash;
}

static const size_t LINEAR_MAX = 8;

long Table::locate(std::string_view k, size_t h, const Str* same) const {
    if (idx.empty()) {
        for (size_t i = 0; i < e.size(); ++i) {
            const Str* x = e[i].key.p;
            if (x && (x == same || (x->s.size() == k.size() && std::memcmp(x->s.data(), k.data(), k.size()) == 0)))
                return (long)i;
        }
        return -1;
    }
    size_t mask = idx.size() - 1;
    for (size_t i = h & mask;; i = (i + 1) & mask) {
        int32_t at = idx[i];
        if (at < 0) return -1;
        const Str* x = e[at].key.p;
        if (x && (x == same || (x->hash == h && x->s == k))) return at;
    }
}

Value* Table::find(const Str* k) {
    long i = locate(k->s, idx.empty() ? 0 : hashOf(k), k);
    return i < 0 ? nullptr : &e[i].val;
}
Value* Table::find(std::string_view k) {
    long i = locate(k, idx.empty() ? 0 : hashBytes(k), nullptr);
    return i < 0 ? nullptr : &e[i].val;
}

void Table::insertIndex(size_t h, int32_t at) {
    size_t mask = idx.size() - 1, i = h & mask;
    while (idx[i] >= 0) i = (i + 1) & mask;
    idx[i] = at;
}

void Table::rebuild() {                          // compacts deleted entries too
    size_t w = 0;
    for (size_t r = 0; r < e.size(); ++r)
        if (e[r].key) { if (w != r) e[w] = std::move(e[r]); ++w; }
    e.resize(w);
    if (w < LINEAR_MAX) { idx.clear(); return; }
    size_t cap = 16;
    while (cap < w * 3) cap *= 2;
    idx.assign(cap, -1);
    for (size_t i = 0; i < e.size(); ++i) insertIndex(hashOf(e[i].key.p), (int32_t)i);
}

void Table::set(const Ref<Str>& k, Value v) {
    if (Value* at = find(k.p)) { *at = std::move(v); return; }
    bool full = idx.empty() ? e.size() >= LINEAR_MAX : (e.size() + 1) * 2 > idx.size();
    if (full) rebuild();
    e.push_back({k, std::move(v)});
    ++live;
    if (!idx.empty()) insertIndex(hashOf(k.p), (int32_t)e.size() - 1);
}
void Table::set(std::string_view k, Value v) {
    if (Value* at = find(k)) { *at = std::move(v); return; }
    set(Ref<Str>(new Str(std::string(k))), std::move(v));
}
bool Table::erase(const Str* k) {
    long i = locate(k->s, idx.empty() ? 0 : hashOf(k), k);
    if (i < 0) return false;
    Entry gone = std::move(e[i]);
    e[i].key = Ref<Str>();
    e[i].val = Value();
    --live;
    if (live == 0 || (e.size() > 32 && live < e.size() / 2)) rebuild();
    return true;
}

Value* Class::findMethod(const Str* k) {
    for (Class* c = this; c; c = c->parent.p)
        if (Value* v = c->methods.find(k)) return v;
    return nullptr;
}

// ---------------------------------------------------------------------------
// Value helpers
// ---------------------------------------------------------------------------
Value Value::str(std::string s) { return Value(static_cast<Obj*>(new Str(std::move(s)))); }
Value Value::arr() { return Value(static_cast<Obj*>(new Arr())); }
Value Value::map() { return Value(static_cast<Obj*>(new Map())); }

Value charString(unsigned char c) {
    static Value* cache = [] {
        Value* t = new Value[256];
        for (int i = 0; i < 256; ++i) t[i] = Value::str(std::string(1, (char)i));
        return t;
    }();
    return cache[c];
}

Str* intern(const std::string& s) {
    static std::unordered_map<std::string, Str*>* tab = new std::unordered_map<std::string, Str*>();
    Str*& p = (*tab)[s];
    if (!p) { p = new Str(s); p->rc = 1; }
    return p;
}

// Shortest text that reads back as the same number: 5, 0.1, 12345.67
std::string numToString(double d) {
    char buf[40];
    if (std::isfinite(d) && d == std::floor(d) && std::fabs(d) < 1e15) {
        std::snprintf(buf, sizeof buf, "%lld", (long long)d);
        return buf;
    }
    if (std::isnan(d)) return "nan";
    if (std::isinf(d)) return d < 0 ? "-inf" : "inf";
    for (int p = 15; p <= 17; ++p) {
        std::snprintf(buf, sizeof buf, "%.*g", p, d);
        if (std::strtod(buf, nullptr) == d) break;
    }
    return buf;
}

static const int MAX_PRINT_DEPTH = 40;

static std::string tableRepr(Table& t, int depth) {
    std::string out = "{";
    bool first = true;
    for (size_t i = 0; i < t.e.size(); ++i) {
        if (!t.e[i].key) continue;
        if (!first) out += ", ";
        first = false;
        out += "\"" + t.e[i].key->s + "\": " + toRepr(t.e[i].val, depth + 1);
    }
    return out + "}";
}

std::string toRepr(const Value& v, int depth) {
    if (depth > MAX_PRINT_DEPTH) return "...";
    switch (v.t) {
        case T::Str: return "\"" + v.s() + "\"";
        case T::Arr: {
            std::string out = "shreni[";
            auto& a = v.asArr()->v;
            for (size_t i = 0; i < a.size(); ++i) {
                if (i) out += ", ";
                out += toRepr(a[i], depth + 1);
            }
            return out + "]";
        }
        case T::Map:  return tableRepr(v.asMap()->m, depth);
        case T::Inst: return v.asInst()->cls->name + tableRepr(v.asInst()->f, depth);
        default: return toString(v);
    }
}

std::string toString(const Value& v) {
    switch (v.t) {
        case T::Undef: case T::Nil: return "illa";
        case T::Num:    return numToString(v.n);
        case T::Bool:   return v.b ? "sheri" : "thetu";
        case T::Str:    return v.s();
        case T::Func: {
            const std::string& n = funcName(static_cast<Func*>(v.o));
            return "<cheyyuka" + (n.empty() ? std::string() : " " + n) + ">";
        }
        case T::Native: return "<cheyyuka " + static_cast<Native*>(v.o)->name + ">";
        case T::Bound:  return toString(static_cast<Bound*>(v.o)->fn);
        case T::Class:  return "<vargam " + v.asClass()->name + ">";
        case T::Super:  return "<amma>";
        default:        return toRepr(v);
    }
}

std::string typeName(const Value& v) {
    switch (v.t) {
        case T::Undef: case T::Nil: return "illa";
        case T::Num:  return "akkam";
        case T::Bool: return "sathyam";
        case T::Str:  return "vakku";
        case T::Arr:  return "shreni";
        case T::Map:  return "nighandu";
        case T::Class: return "vargam";
        case T::Inst: return v.asInst()->cls->name;
        default:      return "cheyyuka";
    }
}

bool truthy(const Value& v) {
    switch (v.t) {
        case T::Undef: case T::Nil: return false;
        case T::Num:  return v.n != 0;
        case T::Bool: return v.b;
        case T::Str:  return !v.s().empty();
        case T::Arr:  return !v.asArr()->v.empty();
        case T::Map:  return v.asMap()->m.size() != 0;
        default:      return true;
    }
}

bool valueEquals(const Value& a, const Value& b, int depth) {
    if (a.isNil() || b.isNil()) return a.isNil() && b.isNil();
    if (a.t != b.t) {
        if (a.t == T::Num && b.t == T::Bool) return a.n == (b.b ? 1 : 0);
        if (a.t == T::Bool && b.t == T::Num) return b.n == (a.b ? 1 : 0);
        return false;
    }
    switch (a.t) {
        case T::Num:  return a.n == b.n;
        case T::Bool: return a.b == b.b;
        case T::Str:  return a.o == b.o || a.s() == b.s();
        case T::Arr: {
            if (a.o == b.o) return true;
            if (depth > 500) fail("valare aazhathil ulla data (structure too deeply nested to compare)");
            auto &x = a.asArr()->v, &y = b.asArr()->v;
            if (x.size() != y.size()) return false;
            for (size_t i = 0; i < x.size(); ++i) if (!valueEquals(x[i], y[i], depth + 1)) return false;
            return true;
        }
        case T::Map: {
            if (a.o == b.o) return true;
            if (depth > 500) fail("valare aazhathil ulla data (structure too deeply nested to compare)");
            Table &x = a.asMap()->m, &y = b.asMap()->m;
            if (x.size() != y.size()) return false;
            for (auto& en : x.e) {
                if (!en.key) continue;
                Value* o = y.find(en.key.p);
                if (!o || !valueEquals(en.val, *o, depth + 1)) return false;
            }
            return true;
        }
        default: return a.o == b.o;
    }
}
