// Core library: global functions, and methods on strings, arrays and numbers.
#include "interp.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <sstream>

// ---------------------------------------------------------------------------
// Argument access
// ---------------------------------------------------------------------------
[[noreturn]] static void badArg(const Args& a, int i, const char* want) {
    fail(std::string("'") + a.name + "' inte argument " + std::to_string(i + 1) + " " + want + " aayirikkanam, kittiyathu " +
         (i < a.n ? typeName(a.v[i]) : std::string("onnumilla")) + " (wrong argument type)");
}
const Value& Args::any(int i) const { static Value* nil = new Value(); return i < n ? v[i] : *nil; }
double Args::num(int i) const {
    if (i >= n || !v[i].isNum()) badArg(*this, i, "akkam (number)");
    return v[i].n;
}
long long Args::integer(int i) const {
    double d = num(i);
    if (!(std::fabs(d) < 9.2e18)) badArg(*this, i, "sadharana akkam (finite number)");
    return (long long)d;
}
const std::string& Args::str(int i) const { if (i >= n || !v[i].isStr()) badArg(*this, i, "vakku (string)"); return v[i].s(); }
Arr* Args::arr(int i) const { if (i >= n || !v[i].isArr()) badArg(*this, i, "shreni (array)"); return v[i].asArr(); }
Map* Args::map(int i) const { if (i >= n || !v[i].isMap()) badArg(*this, i, "nighandu (map)"); return v[i].asMap(); }
const Value& Args::fn(int i) const { if (i >= n || !v[i].isCallable()) badArg(*this, i, "cheyyuka (function)"); return v[i]; }

static Value S(std::string s) { return Value::str(std::move(s)); }
static Value N(double d) { return Value::num(d); }
static Value B(bool b) { return Value::boolean(b); }

std::string toLower(std::string s) { for (char& c : s) if (c >= 'A' && c <= 'Z') c += 32; return s; }
static std::string toUpper(std::string s) { for (char& c : s) if (c >= 'a' && c <= 'z') c -= 32; return s; }
bool iequals(const std::string& a, const std::string& b) { return toLower(a) == toLower(b); }
std::string htmlEscape(const std::string& s) {
    std::string o;
    o.reserve(s.size());
    for (char c : s) switch (c) {
        case '&': o += "&amp;"; break;
        case '<': o += "&lt;"; break;
        case '>': o += "&gt;"; break;
        case '"': o += "&quot;"; break;
        case '\'': o += "&#39;"; break;
        default: o += c;
    }
    return o;
}

static bool isSpace(char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\v' || c == '\f'; }
static std::string trimmed(const std::string& s) {
    size_t a = 0, b = s.size();
    while (a < b && isSpace(s[a])) ++a;
    while (b > a && isSpace(s[b - 1])) --b;
    return s.substr(a, b - a);
}
// The whole string must be a number ("12abc" is not).
static bool parseNumber(const std::string& text, double& out) {
    std::string s = trimmed(text);
    if (s.empty()) return false;
    size_t i = (s[0] == '-' || s[0] == '+') ? 1 : 0;
    if (i >= s.size() || !(std::isdigit((unsigned char)s[i]) || s[i] == '.')) return false;   // rejects "inf", "nan"
    char* end;
    out = std::strtod(s.c_str(), &end);
    return end == s.c_str() + s.size();
}

static Value splitText(const std::string& s, const std::string& sep) {
    Value r = Value::arr();
    auto& v = r.asArr()->v;
    if (sep.empty()) { for (char c : s) v.push_back(charString((unsigned char)c)); return r; }
    size_t start = 0, at;
    while ((at = s.find(sep, start)) != std::string::npos) { v.push_back(S(s.substr(start, at - start))); start = at + sep.size(); }
    v.push_back(S(s.substr(start)));
    return r;
}
static Value joinArray(const std::vector<Value>& v, const std::string& sep) {
    std::string out;
    for (size_t i = 0; i < v.size(); ++i) { if (i) out += sep; out += toString(v[i]); }
    return S(std::move(out));
}
static size_t clampIndex(long long i, size_t size) {          // negative = from the end
    if (i < 0) i += (long long)size;
    return i < 0 ? 0 : (size_t)i > size ? size : (size_t)i;
}
static void limitSize(double bytes) { if (bytes > 1e9) fail("valare valiya vakku (resulting string is too large)"); }

// ---------------------------------------------------------------------------
// String methods. Lengths and positions are in bytes; chars() gives characters.
// ---------------------------------------------------------------------------
static Value pad(Args& a, bool left) {
    const std::string& s = a.self.s();
    long long want = a.integer(0);
    std::string fill = a.str(1, " ");
    limitSize((double)want);
    std::string p;
    if (want > (long long)s.size() && !fill.empty()) {
        size_t need = (size_t)want - s.size();
        while (p.size() < need) p += fill;
        p.resize(need);
    }
    return S(left ? p + s : s + p);
}
static const std::vector<MethodDef> STR_METHODS = {
    {"upper", 0, 0, [](Args& a) { return S(toUpper(a.self.s())); }},
    {"lower", 0, 0, [](Args& a) { return S(toLower(a.self.s())); }},
    {"trim", 0, 0, [](Args& a) { return S(trimmed(a.self.s())); }},
    {"split", 1, 1, [](Args& a) { return splitText(a.self.s(), a.str(0)); }},
    {"lines", 0, 0, [](Args& a) {
        Value r = splitText(a.self.s(), "\n");
        auto& v = r.asArr()->v;
        for (auto& l : v) if (!l.s().empty() && l.s().back() == '\r') l = S(l.s().substr(0, l.s().size() - 1));
        if (!v.empty() && v.back().s().empty()) v.pop_back();
        return r;
    }},
    {"chars", 0, 0, [](Args& a) {
        Value r = Value::arr();
        const std::string& s = a.self.s();
        for (size_t i = 0; i < s.size();) {
            size_t n = 1;
            if ((unsigned char)s[i] >= 0xC0) while (i + n < s.size() && ((unsigned char)s[i + n] & 0xC0) == 0x80) ++n;
            r.asArr()->v.push_back(S(s.substr(i, n)));
            i += n;
        }
        return r;
    }},
    {"replace", 2, 2, [](Args& a) {                           // every occurrence
        const std::string &s = a.self.s(), &from = a.str(0), &to = a.str(1);
        if (from.empty()) return a.self;
        std::string out;
        size_t start = 0, at;
        while ((at = s.find(from, start)) != std::string::npos) { out.append(s, start, at - start); out += to; start = at + from.size(); }
        out.append(s, start, std::string::npos);
        return S(std::move(out));
    }},
    {"indexOf", 1, 2, [](Args& a) {
        size_t at = a.self.s().find(a.str(0), clampIndex(a.integer(1, 0), a.self.s().size()));
        return N(at == std::string::npos ? -1 : (double)at);
    }},
    {"lastIndexOf", 1, 1, [](Args& a) { size_t at = a.self.s().rfind(a.str(0)); return N(at == std::string::npos ? -1 : (double)at); }},
    {"contains", 1, 1, [](Args& a) { return B(a.self.s().find(a.str(0)) != std::string::npos); }},
    {"startsWith", 1, 1, [](Args& a) { return B(a.self.s().compare(0, a.str(0).size(), a.str(0)) == 0); }},
    {"endsWith", 1, 1, [](Args& a) {
        const std::string &s = a.self.s(), &x = a.str(0);
        return B(s.size() >= x.size() && s.compare(s.size() - x.size(), x.size(), x) == 0);
    }},
    {"slice", 1, 2, [](Args& a) {
        const std::string& s = a.self.s();
        size_t from = clampIndex(a.integer(0), s.size()), to = clampIndex(a.integer(1, (long long)s.size()), s.size());
        return S(from < to ? s.substr(from, to - from) : "");
    }},
    {"repeat", 1, 1, [](Args& a) {
        long long n = a.integer(0);
        if (n < 0) fail("'repeat' inu negative pattilla (count cannot be negative)");
        limitSize((double)n * (double)a.self.s().size());
        std::string out;
        if (!a.self.s().empty()) for (long long i = 0; i < n; ++i) out += a.self.s();
        return S(std::move(out));
    }},
    {"padStart", 1, 2, [](Args& a) { return pad(a, true); }},
    {"padEnd", 1, 2, [](Args& a) { return pad(a, false); }},
    {"code", 0, 1, [](Args& a) {                              // byte value at a position
        size_t i = clampIndex(a.integer(0, 0), a.self.s().size());
        if (i >= a.self.s().size()) fail("string index purathu (index out of range)");
        return N((unsigned char)a.self.s()[i]);
    }},
    {"escapeHtml", 0, 0, [](Args& a) { return S(htmlEscape(a.self.s())); }},
    {"toNumber", 0, 1, [](Args& a) { double d; return parseNumber(a.self.s(), d) ? N(d) : a.any(0); }},
};

// ---------------------------------------------------------------------------
// Array methods
// ---------------------------------------------------------------------------
// Calls back with as many of (item, index) as the function declares.
static Value callItem(const Value& fn, const Value& item, size_t i) {
    Value args[2] = {item, N((double)i)};
    return callValue(fn, args, funcArity(fn) == 2 ? 2 : 1);
}
static int defaultCompare(const Value& a, const Value& b) {
    if (a.isNum() && b.isNum()) return a.n < b.n ? -1 : a.n > b.n;
    if (a.isStr() && b.isStr()) { int c = a.s().compare(b.s()); return c < 0 ? -1 : c > 0; }
    if (a.t == T::Bool && b.t == T::Bool) return (int)a.b - (int)b.b;
    fail("'sort' " + typeName(a) + "-um " + typeName(b) + "-um tharathamyam cheyyaan pattilla (cannot compare these values)");
}
// Merge sort: stable, and safe even when a script's comparison is inconsistent.
template <class C> static void mergeSort(std::vector<Value>& v, C&& cmp) {
    std::vector<Value> from = v, to(v.size());
    size_t n = v.size();
    for (size_t w = 1; w < n; w *= 2) {
        for (size_t lo = 0; lo < n; lo += 2 * w) {
            size_t mid = std::min(lo + w, n), hi = std::min(lo + 2 * w, n), i = lo, j = mid, k = lo;
            while (i < mid && j < hi) to[k++] = cmp(from[i], from[j]) <= 0 ? from[i++] : from[j++];
            while (i < mid) to[k++] = from[i++];
            while (j < hi) to[k++] = from[j++];
        }
        from.swap(to);
    }
    v.swap(from);
}
static std::vector<Value>& items(Args& a) { return a.self.asArr()->v; }

static const std::vector<MethodDef> ARR_METHODS = {
    {"push", 1, -1, [](Args& a) { for (int i = 0; i < a.n; ++i) items(a).push_back(a.v[i]); return a.self; }},
    {"pop", 0, 0, [](Args& a) {
        auto& v = items(a);
        if (v.empty()) return Value();
        Value x = std::move(v.back()); v.pop_back(); return x;
    }},
    {"shift", 0, 0, [](Args& a) {
        auto& v = items(a);
        if (v.empty()) return Value();
        Value x = v.front(); v.erase(v.begin()); return x;
    }},
    {"insert", 2, 2, [](Args& a) { auto& v = items(a); v.insert(v.begin() + clampIndex(a.integer(0), v.size()), a.v[1]); return a.self; }},
    {"removeAt", 1, 1, [](Args& a) {
        auto& v = items(a);
        long long i = a.integer(0);
        if (i < 0 || (size_t)i >= v.size()) fail("array index purathu (index out of range): " + std::to_string(i));
        Value x = v[(size_t)i]; v.erase(v.begin() + i); return x;
    }},
    {"slice", 0, 2, [](Args& a) {
        auto& v = items(a);
        size_t from = clampIndex(a.integer(0, 0), v.size()), to = clampIndex(a.integer(1, (long long)v.size()), v.size());
        Value r = Value::arr();
        if (from < to) r.asArr()->v.assign(v.begin() + from, v.begin() + to);
        return r;
    }},
    {"indexOf", 1, 1, [](Args& a) {
        auto& v = items(a);
        for (size_t i = 0; i < v.size(); ++i) if (valueEquals(v[i], a.v[0])) return N((double)i);
        return N(-1);
    }},
    {"contains", 1, 1, [](Args& a) { for (auto& x : items(a)) if (valueEquals(x, a.v[0])) return B(true); return B(false); }},
    {"join", 0, 1, [](Args& a) { return joinArray(items(a), a.str(0, "")); }},
    {"reverse", 0, 0, [](Args& a) { Value r = Value::arr(); auto& v = items(a); r.asArr()->v.assign(v.rbegin(), v.rend()); return r; }},
    {"map", 1, 1, [](Args& a) {
        Value r = Value::arr(), fn = a.fn(0);
        for (size_t i = 0; i < items(a).size(); ++i) { Value x = callItem(fn, items(a)[i], i); r.asArr()->v.push_back(std::move(x)); }
        return r;
    }},
    {"each", 1, 1, [](Args& a) { Value fn = a.fn(0); for (size_t i = 0; i < items(a).size(); ++i) callItem(fn, items(a)[i], i); return Value(); }},
    {"filter", 1, 1, [](Args& a) {
        Value r = Value::arr(), fn = a.fn(0);
        for (size_t i = 0; i < items(a).size(); ++i) { Value x = items(a)[i]; if (truthy(callItem(fn, x, i))) r.asArr()->v.push_back(x); }
        return r;
    }},
    {"reduce", 2, 2, [](Args& a) {
        Value fn = a.fn(0), acc = a.v[1];
        for (size_t i = 0; i < items(a).size(); ++i) { Value args[2] = {acc, items(a)[i]}; acc = callValue(fn, args, 2); }
        return acc;
    }},
    {"find", 1, 1, [](Args& a) {
        Value fn = a.fn(0);
        for (size_t i = 0; i < items(a).size(); ++i) { Value x = items(a)[i]; if (truthy(callItem(fn, x, i))) return x; }
        return Value();
    }},
    {"findIndex", 1, 1, [](Args& a) {
        Value fn = a.fn(0);
        for (size_t i = 0; i < items(a).size(); ++i) if (truthy(callItem(fn, items(a)[i], i))) return N((double)i);
        return N(-1);
    }},
    {"some", 1, 1, [](Args& a) { Value fn = a.fn(0); for (size_t i = 0; i < items(a).size(); ++i) if (truthy(callItem(fn, items(a)[i], i))) return B(true); return B(false); }},
    {"every", 1, 1, [](Args& a) { Value fn = a.fn(0); for (size_t i = 0; i < items(a).size(); ++i) if (!truthy(callItem(fn, items(a)[i], i))) return B(false); return B(true); }},
    {"sort", 0, 1, [](Args& a) {                              // returns a new, sorted array
        Value r = Value::arr();
        std::vector<Value> v = items(a);
        if (a.has(0)) {
            Value fn = a.fn(0);
            mergeSort(v, [&](const Value& x, const Value& y) {
                Value args[2] = {x, y};
                Value c = callValue(fn, args, 2);
                if (!c.isNum()) fail("'sort' function akkam thirichu tharanam: a - b (the comparison must return a number)");
                return c.n < 0 ? -1 : c.n > 0 ? 1 : 0;
            });
        } else mergeSort(v, defaultCompare);
        r.asArr()->v = std::move(v);
        return r;
    }},
    {"sum", 0, 0, [](Args& a) {
        double t = 0;
        for (auto& x : items(a)) { if (!x.isNum()) fail("'sum' akkangal mathram (numbers only)"); t += x.n; }
        return N(t);
    }},
};

static const std::vector<MethodDef> NUM_METHODS = {
    {"fixed", 1, 1, [](Args& a) {                             // 3.14159.fixed(2) -> "3.14"
        long long d = a.integer(0);
        if (d < 0 || d > 20) fail("'fixed' 0 muthal 20 vare (digits must be 0-20)");
        char buf[400];
        std::snprintf(buf, sizeof buf, "%.*f", (int)d, a.self.n);
        return S(buf);
    }},
};

const MethodDef* findValueMethod(T type, const std::string& name) {
    const std::vector<MethodDef>* t = type == T::Str ? &STR_METHODS : type == T::Arr ? &ARR_METHODS : type == T::Num ? &NUM_METHODS : nullptr;
    if (t) for (auto& m : *t) if (name == m.name) return &m;
    return nullptr;
}

// ---------------------------------------------------------------------------
// Global functions
// ---------------------------------------------------------------------------
static Table& tableOf(Args& a, int i) {
    if (a.any(i).t == T::Inst) return a.v[i].asInst()->f;
    return a.map(i)->m;
}
static Ref<Str> keyArg(Args& a, int i) {
    if (a.any(i).isNum()) return Ref<Str>(new Str(toString(a.v[i])));
    a.str(i);
    return Ref<Str>(a.v[i].asStr());
}

void initCore() {
    defineNative("parayuka", 0, 1, [](Args& a) {              // input
        if (a.n) writeOut(toString(a.v[0]));
        std::string line;
        { LockReleased r; if (!std::getline(std::cin, line)) line = ""; }
        if (!line.empty() && line.back() == '\r') line.pop_back();
        double d;
        return parseNumber(line, d) ? N(d) : S(line);
    });
    defineNative("neelam", 1, 1, [](Args& a) {                // length
        const Value& v = a.v[0];
        if (v.isStr()) return N((double)v.s().size());
        if (v.isArr()) return N((double)v.asArr()->v.size());
        if (v.isMap()) return N((double)v.asMap()->m.size());
        fail("'neelam' string/array/map-il mathram, kittiyathu " + typeName(v));
    });
    defineNative("kandupidikka", 3, 3, [](Args& a) {          // substring(s, start, len)
        const std::string& s = a.str(0);
        long long start = a.integer(1), len = a.integer(2);
        if (start < 0 || len < 0 || (size_t)start > s.size()) return S("");
        return S(s.substr((size_t)start, (size_t)len));
    });
    defineNative("vidarthuka", 2, 2, [](Args& a) { return splitText(a.str(0), a.str(1)); });
    defineNative("cherukka", 2, 2, [](Args& a) { return joinArray(a.arr(0)->v, a.str(1)); });
    defineNative("koottuka", 2, 2, [](Args& a) { a.arr(0)->v.push_back(a.v[1]); return a.v[0]; });
    defineNative("vayikkuka", 1, 1, [](Args& a) {
        std::ifstream f(a.str(0), std::ios::binary);
        if (!f) fail("'" + a.str(0) + "' file thurakkan pattilla (cannot open file)");
        std::ostringstream ss;
        ss << f.rdbuf();
        return S(ss.str());
    });
    defineNative("ezhuthuka", 2, 2, [](Args& a) {
        std::ofstream f(a.str(0), std::ios::binary);
        if (!f) fail("'" + a.str(0) + "' file ezhuthaan pattilla (cannot write file)");
        f << toString(a.v[1]);
        return B(true);
    });
    defineNative("akkam", 1, 2, [](Args& a) {                 // to number, with optional fallback
        const Value& v = a.v[0];
        if (v.isNum()) return v;
        if (v.isStr()) {
            double d;
            if (parseNumber(v.s(), d)) return N(d);
            if (a.n == 2) return a.v[1];
            fail("'" + v.s() + "' number alla (not a number)");
        }
        if (v.t == T::Bool) return N(v.b);
        if (a.n == 2) return a.v[1];
        fail(typeName(v) + " number aakkaan pattilla (cannot convert to a number)");
    });
    defineNative("vakku", 1, 1, [](Args& a) { return S(toString(a.v[0])); });
    defineNative("tharam", 1, 1, [](Args& a) { return S(typeName(a.v[0])); });

    // maps: functions rather than methods, so data keys can never hide them
    defineNative("keys", 1, 1, [](Args& a) {
        Value r = Value::arr();
        for (auto& e : tableOf(a, 0).e) if (e.key) r.asArr()->v.push_back(Value(static_cast<Obj*>(e.key.p)));
        return r;
    });
    defineNative("values", 1, 1, [](Args& a) {
        Value r = Value::arr();
        for (auto& e : tableOf(a, 0).e) if (e.key) r.asArr()->v.push_back(e.val);
        return r;
    });
    defineNative("has", 2, 2, [](Args& a) { return B(tableOf(a, 0).find(keyArg(a, 1).p) != nullptr); });
    defineNative("remove", 2, 2, [](Args& a) { return B(tableOf(a, 0).erase(keyArg(a, 1).p)); });
    defineNative("copy", 1, 1, [](Args& a) {                  // shallow copy
        if (a.v[0].isArr()) { Value r = Value::arr(); r.asArr()->v = a.v[0].asArr()->v; return r; }
        Value r = Value::map();
        for (auto& e : a.map(0)->m.e) if (e.key) r.asMap()->m.set(e.key, e.val);
        return r;
    });
    defineNative("range", 1, 3, [](Args& a) {                 // range(5), range(1, 5), range(10, 0, -2)
        double from = a.n > 1 ? a.num(0) : 0, to = a.n > 1 ? a.num(1) : a.num(0), step = a.num(2, 1);
        if (step == 0) fail("range step poojyam aakaruth (step cannot be zero)");
        if (!(std::fabs((to - from) / step) < 1e8)) fail("range valare valuthaanu (range is too large)");
        Value r = Value::arr();
        for (double i = 0;; ++i) {
            double x = from + i * step;
            if (step > 0 ? x >= to : x <= to) break;
            r.asArr()->v.push_back(N(x));
        }
        return r;
    });
    defineNative("aano", 2, 2, [](Args& a) {                  // is x an instance of Class?
        if (a.v[1].t != T::Class) fail("'aano' inte randamathe argument vargam aayirikkanam (second argument must be a class)");
        if (a.v[0].t != T::Inst) return B(false);
        for (Class* c = a.v[0].asInst()->cls.p; c; c = c->parent.p) if (c == a.v[1].asClass()) return B(true);
        return B(false);
    });
    defineNative("urappaakkuka", 1, 2, [](Args& a) {          // assert
        if (!truthy(a.v[0])) fail(a.n > 1 ? toString(a.v[1]) : std::string("urappaakkuka paraajayappettu (assertion failed)"));
        return Value();
    });
    defineNative("chr", 1, 1, [](Args& a) {
        long long c = a.integer(0);
        if (c < 0 || c > 255) fail("'chr' 0 muthal 255 vare (byte value must be 0-255)");
        return charString((unsigned char)c);
    });
}
