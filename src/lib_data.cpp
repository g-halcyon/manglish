// Data modules: json, math, regex, crypto, time.
#include "interp.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <random>
#include <regex>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <bcrypt.h>
#endif

static Value S(std::string s) { return Value::str(std::move(s)); }
static Value N(double d) { return Value::num(d); }
static Value B(bool b) { return Value::boolean(b); }

// ---------------------------------------------------------------------------
// json
// ---------------------------------------------------------------------------
namespace {
struct JsonParser {
    const std::string& s;
    size_t p = 0;
    int depth = 0;
    explicit JsonParser(const std::string& t) : s(t) {}

    [[noreturn]] void bad(const char* why) {
        fail("JSON sheriyalla (invalid JSON): " + std::string(why) + ", position " + std::to_string(p));
    }
    void ws() { while (p < s.size() && (s[p] == ' ' || s[p] == '\n' || s[p] == '\t' || s[p] == '\r')) ++p; }
    bool lit(const char* w) { size_t n = std::strlen(w); if (s.compare(p, n, w) == 0) { p += n; return true; } return false; }

    unsigned hex4() {
        if (p + 4 > s.size()) bad("bad \\u escape");
        unsigned v = 0;
        for (int i = 0; i < 4; ++i) {
            char c = s[p++];
            v = v * 16 + (c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : (--p, bad("bad \\u escape"), 0));
        }
        return v;
    }
    std::string string() {
        std::string out;
        ++p;
        while (true) {
            if (p >= s.size()) bad("unterminated string");
            unsigned char c = (unsigned char)s[p];
            if (c == '"') { ++p; return out; }
            if (c < 0x20) bad("control character in string");
            if (c != '\\') {
                size_t st = p;
                while (p < s.size() && s[p] != '"' && s[p] != '\\' && (unsigned char)s[p] >= 0x20) ++p;
                out.append(s, st, p - st);
                continue;
            }
            if (++p >= s.size()) bad("unterminated string");
            switch (s[p++]) {
                case '"': out += '"'; break;
                case '\\': out += '\\'; break;
                case '/': out += '/'; break;
                case 'b': out += '\b'; break;
                case 'f': out += '\f'; break;
                case 'n': out += '\n'; break;
                case 'r': out += '\r'; break;
                case 't': out += '\t'; break;
                case 'u': {
                    unsigned cp = hex4();
                    if (cp >= 0xD800 && cp < 0xDC00 && s.compare(p, 2, "\\u") == 0) {
                        size_t save = p;
                        p += 2;
                        unsigned lo = hex4();
                        if (lo >= 0xDC00 && lo < 0xE000) cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                        else p = save;
                    }
                    if (cp >= 0xD800 && cp < 0xE000) cp = 0xFFFD;
                    if (cp < 0x80) out += (char)cp;
                    else if (cp < 0x800) { out += (char)(0xC0 | cp >> 6); out += (char)(0x80 | (cp & 63)); }
                    else if (cp < 0x10000) { out += (char)(0xE0 | cp >> 12); out += (char)(0x80 | (cp >> 6 & 63)); out += (char)(0x80 | (cp & 63)); }
                    else { out += (char)(0xF0 | cp >> 18); out += (char)(0x80 | (cp >> 12 & 63)); out += (char)(0x80 | (cp >> 6 & 63)); out += (char)(0x80 | (cp & 63)); }
                    break;
                }
                default: bad("bad escape");
            }
        }
    }
    Value value() {
        ws();
        if (p >= s.size()) bad("unexpected end");
        char c = s[p];
        if (c == '"') return S(string());
        if (c == '{' || c == '[') {
            if (++depth > 400) bad("nested too deeply");
            Value r = c == '{' ? Value::map() : Value::arr();
            char close = c == '{' ? '}' : ']';
            ++p; ws();
            if (p < s.size() && s[p] == close) { ++p; --depth; return r; }
            while (true) {
                if (c == '{') {
                    ws();
                    if (p >= s.size() || s[p] != '"') bad("expected a key");
                    Ref<Str> k(new Str(string()));
                    ws();
                    if (p >= s.size() || s[p] != ':') bad("expected ':'");
                    ++p;
                    r.asMap()->m.set(k, value());
                } else r.asArr()->v.push_back(value());
                ws();
                if (p < s.size() && s[p] == ',') { ++p; continue; }
                if (p < s.size() && s[p] == close) { ++p; break; }
                bad(c == '{' ? "expected ',' or '}'" : "expected ',' or ']'");
            }
            --depth;
            return r;
        }
        if (lit("true")) return B(true);
        if (lit("false")) return B(false);
        if (lit("null")) return Value();
        size_t st = p;
        auto digits = [&] { size_t a = p; while (p < s.size() && s[p] >= '0' && s[p] <= '9') ++p; return p > a; };
        if (s[p] == '-') ++p;
        size_t intStart = p;
        if (!digits()) { p = st; bad("unexpected character"); }
        if (s[intStart] == '0' && p - intStart > 1) bad("leading zero");
        if (p < s.size() && s[p] == '.') { ++p; if (!digits()) bad("bad number"); }
        if (p < s.size() && (s[p] == 'e' || s[p] == 'E')) {
            ++p;
            if (p < s.size() && (s[p] == '+' || s[p] == '-')) ++p;
            if (!digits()) bad("bad number");
        }
        return N(std::strtod(s.substr(st, p - st).c_str(), nullptr));
    }
};

void jsonString(const std::string& s, std::string& out) {
    out += '"';
    for (unsigned char c : s) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (c < 0x20) { char b[8]; std::snprintf(b, sizeof b, "\\u%04x", c); out += b; }
                else out += (char)c;
        }
    }
    out += '"';
}
void jsonWrite(const Value& v, int indent, int depth, std::string& out) {
    if (depth > 400) fail("JSON aakkaan pattilla: vattathilulla allenkil valare aazhathilulla data (circular or too deeply nested)");
    auto nl = [&](int d) { if (indent) { out += '\n'; out.append((size_t)(indent * d), ' '); } };
    switch (v.t) {
        case T::Undef: case T::Nil: out += "null"; break;
        case T::Bool: out += v.b ? "true" : "false"; break;
        case T::Num: out += std::isfinite(v.n) ? numToString(v.n) : "null"; break;
        case T::Str: jsonString(v.s(), out); break;
        case T::Arr: {
            auto& a = v.asArr()->v;
            if (a.empty()) { out += "[]"; break; }
            out += '[';
            for (size_t i = 0; i < a.size(); ++i) { if (i) out += ','; nl(depth + 1); jsonWrite(a[i], indent, depth + 1, out); }
            nl(depth);
            out += ']';
            break;
        }
        case T::Map: case T::Inst: {
            if (v.t == T::Inst && v.asInst()->cls->builtin) fail(v.asInst()->cls->name + " JSON aakkaan pattilla (cannot be turned into JSON)");
            Table& m = v.isMap() ? v.asMap()->m : v.asInst()->f;
            bool first = true;
            out += '{';
            for (auto& e : m.e) {
                if (!e.key) continue;
                if (!first) out += ',';
                first = false;
                nl(depth + 1);
                jsonString(e.key->s, out);
                out += indent ? ": " : ":";
                jsonWrite(e.val, indent, depth + 1, out);
            }
            if (!first) nl(depth);
            out += '}';
            break;
        }
        default: fail("cheyyuka JSON aakkaan pattilla (functions cannot be turned into JSON)");
    }
}
}
Value jsonParse(const std::string& s) {
    JsonParser p(s);
    Value v = p.value();
    p.ws();
    if (p.p != s.size()) p.bad("extra text after the value");
    return v;
}
std::string jsonStringify(const Value& v, int indent) { std::string out; jsonWrite(v, indent, 0, out); return out; }

// ---------------------------------------------------------------------------
// crypto
// ---------------------------------------------------------------------------
namespace {
struct Sha256 {
    uint32_t h[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
    unsigned char buf[64];
    uint64_t len = 0;
    static uint32_t ror(uint32_t x, int n) { return x >> n | x << (32 - n); }
    void block(const unsigned char* p) {
        static const uint32_t K[64] = {
            0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,
            0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,
            0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,
            0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2};
        uint32_t w[64];
        for (int i = 0; i < 16; ++i) w[i] = (uint32_t)p[i*4] << 24 | (uint32_t)p[i*4+1] << 16 | (uint32_t)p[i*4+2] << 8 | p[i*4+3];
        for (int i = 16; i < 64; ++i) {
            uint32_t a = ror(w[i-15], 7) ^ ror(w[i-15], 18) ^ w[i-15] >> 3, b = ror(w[i-2], 17) ^ ror(w[i-2], 19) ^ w[i-2] >> 10;
            w[i] = w[i-16] + a + w[i-7] + b;
        }
        uint32_t v[8];
        std::memcpy(v, h, sizeof v);
        for (int i = 0; i < 64; ++i) {
            uint32_t t1 = v[7] + (ror(v[4], 6) ^ ror(v[4], 11) ^ ror(v[4], 25)) + ((v[4] & v[5]) ^ (~v[4] & v[6])) + K[i] + w[i];
            uint32_t t2 = (ror(v[0], 2) ^ ror(v[0], 13) ^ ror(v[0], 22)) + ((v[0] & v[1]) ^ (v[0] & v[2]) ^ (v[1] & v[2]));
            v[7] = v[6]; v[6] = v[5]; v[5] = v[4]; v[4] = v[3] + t1; v[3] = v[2]; v[2] = v[1]; v[1] = v[0]; v[0] = t1 + t2;
        }
        for (int i = 0; i < 8; ++i) h[i] += v[i];
    }
    void add(const void* data, size_t n) {
        auto* p = (const unsigned char*)data;
        while (n) {
            size_t at = (size_t)(len % 64), k = std::min((size_t)64 - at, n);
            std::memcpy(buf + at, p, k);
            len += k; p += k; n -= k;
            if (len % 64 == 0) block(buf);
        }
    }
    std::string done() {
        uint64_t bits = len * 8;
        unsigned char one = 0x80, zero = 0, tail[8];
        add(&one, 1);
        while (len % 64 != 56) add(&zero, 1);
        for (int i = 0; i < 8; ++i) tail[i] = (unsigned char)(bits >> (56 - 8 * i));
        add(tail, 8);
        std::string out(32, '\0');
        for (int i = 0; i < 32; ++i) out[i] = (char)(h[i / 4] >> (24 - 8 * (i % 4)));
        return out;
    }
};
std::string sha256(const std::string& s) { Sha256 h; h.add(s.data(), s.size()); return h.done(); }

struct Hmac {
    Sha256 in, out;
    explicit Hmac(std::string key) {
        if (key.size() > 64) key = sha256(key);
        key.resize(64, '\0');
        std::string a = key, b = key;
        for (int i = 0; i < 64; ++i) { a[i] ^= 0x36; b[i] ^= 0x5c; }
        in.add(a.data(), 64); out.add(b.data(), 64);
    }
    std::string operator()(const std::string& msg) const {
        Sha256 i = in, o = out;
        i.add(msg.data(), msg.size());
        std::string d = i.done();
        o.add(d.data(), d.size());
        return o.done();
    }
};
std::string pbkdf2(const std::string& pass, const std::string& salt, int rounds) {     // one 32-byte block
    Hmac mac(pass);
    std::string u = mac(salt + std::string("\0\0\0\1", 4)), r = u;
    for (int i = 1; i < rounds; ++i) { u = mac(u); for (int k = 0; k < 32; ++k) r[k] ^= u[k]; }
    return r;
}
std::string hex(const std::string& s) {
    static const char* d = "0123456789abcdef";
    std::string o;
    for (unsigned char c : s) { o += d[c >> 4]; o += d[c & 15]; }
    return o;
}
}
std::string randomBytes(size_t n) {
    std::string out(n, '\0');
#ifdef _WIN32
    if (BCryptGenRandom(nullptr, (PUCHAR)&out[0], (ULONG)n, BCRYPT_USE_SYSTEM_PREFERRED_RNG) != 0) fail("random kittiyilla (system random source failed)");
#else
    FILE* f = std::fopen("/dev/urandom", "rb");
    bool ok = f && std::fread(&out[0], 1, n, f) == n;
    if (f) std::fclose(f);
    if (!ok) fail("random kittiyilla (system random source failed)");
#endif
    return out;
}
std::string base64(const std::string& s, bool url) {
    const char* t = url ? "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_" : "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string o;
    for (size_t i = 0; i < s.size(); i += 3) {
        uint32_t v = (uint32_t)(unsigned char)s[i] << 16;
        if (i + 1 < s.size()) v |= (uint32_t)(unsigned char)s[i + 1] << 8;
        if (i + 2 < s.size()) v |= (unsigned char)s[i + 2];
        o += t[v >> 18]; o += t[v >> 12 & 63];
        if (i + 1 < s.size()) o += t[v >> 6 & 63]; else if (!url) o += '=';
        if (i + 2 < s.size()) o += t[v & 63]; else if (!url) o += '=';
    }
    return o;
}
namespace {
bool unbase64(const std::string& s, std::string& out) {       // accepts both alphabets
    uint32_t v = 0; int bits = 0;
    out.clear();
    for (char c : s) {
        int d = c >= 'A' && c <= 'Z' ? c - 'A' : c >= 'a' && c <= 'z' ? c - 'a' + 26 : c >= '0' && c <= '9' ? c - '0' + 52 :
                c == '+' || c == '-' ? 62 : c == '/' || c == '_' ? 63 : -1;
        if (c == '=' || c == '\n' || c == '\r') continue;
        if (d < 0) return false;
        v = v << 6 | (uint32_t)d; bits += 6;
        if (bits >= 8) { bits -= 8; out += (char)(v >> bits & 255); }
    }
    return true;
}
bool sameSecret(const std::string& a, const std::string& b) {  // constant time for equal lengths
    if (a.size() != b.size()) return false;
    unsigned char d = 0;
    for (size_t i = 0; i < a.size(); ++i) d |= (unsigned char)(a[i] ^ b[i]);
    return d == 0;
}
double nowMs() {
    return (double)std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
}
const int PBKDF2_ROUNDS = 600000;

// ---------------------------------------------------------------------------
// time
// ---------------------------------------------------------------------------
long long daysFromCivil(long long y, int m, int d);
std::tm breakDown(double ms, bool utc) {
    if (!(std::fabs(ms) < 8.6e15)) fail("samayam sheriyalla (time value out of range)");
    double sec = std::floor(ms / 1000);
    std::tm tm{};
    if (utc) {                                                // the C library refuses years before 1970 on Windows
        long long days = (long long)std::floor(sec / 86400), left = (long long)sec - days * 86400;
        long long z = days + 719468, era = (z >= 0 ? z : z - 146096) / 146097;
        int doe = (int)(z - era * 146097), yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
        int doy = doe - (365 * yoe + yoe / 4 - yoe / 100), mp = (5 * doy + 2) / 153;
        tm.tm_mday = doy - (153 * mp + 2) / 5 + 1;
        tm.tm_mon = mp < 10 ? mp + 2 : mp - 10;
        tm.tm_year = (int)(yoe + era * 400 + (tm.tm_mon < 2) - 1900);
        tm.tm_hour = (int)(left / 3600); tm.tm_min = (int)(left / 60 % 60); tm.tm_sec = (int)(left % 60);
        return tm;
    }
#ifdef _WIN32
    ULARGE_INTEGER t;
    SYSTEMTIME u, l;
    double ticks = (sec + 11644473600.0) * 1e7;               // since 1601
    t.QuadPart = ticks < 0 ? ~0ull : (ULONGLONG)ticks;
    FILETIME f{t.LowPart, t.HighPart};
    if (ticks < 0 || !FileTimeToSystemTime(&f, &u) || !SystemTimeToTzSpecificLocalTime(nullptr, &u, &l)) fail("samayam sheriyalla (time value out of range)");
    tm.tm_year = l.wYear - 1900; tm.tm_mon = l.wMonth - 1; tm.tm_mday = l.wDay; tm.tm_wday = l.wDayOfWeek;
    tm.tm_hour = l.wHour; tm.tm_min = l.wMinute; tm.tm_sec = l.wSecond;
#else
    std::time_t t = (std::time_t)sec;
    if (!localtime_r(&t, &tm)) fail("samayam sheriyalla (time value out of range)");
#endif
    return tm;
}
int msPart(double ms) { return (int)(ms - std::floor(ms / 1000) * 1000); }
std::string formatTime(double ms, const std::string& f, bool utc) {
    std::tm t = breakDown(ms, utc);
    std::string out;
    auto two = [&](int v, int w = 2) { char b[16]; std::snprintf(b, sizeof b, "%0*d", w, v); out += b; };
    for (size_t i = 0; i < f.size();) {
        auto is = [&](const char* p) { size_t n = std::strlen(p); if (f.compare(i, n, p)) return false; i += n; return true; };
        if (is("YYYY")) two(t.tm_year + 1900, 4);
        else if (is("SSS")) two(msPart(ms), 3);
        else if (is("MM")) two(t.tm_mon + 1);
        else if (is("DD")) two(t.tm_mday);
        else if (is("HH")) two(t.tm_hour);
        else if (is("mm")) two(t.tm_min);
        else if (is("ss")) two(t.tm_sec);
        else out += f[i++];
    }
    return out;
}
long long daysFromCivil(long long y, int m, int d) {
    y -= m <= 2;
    long long era = (y >= 0 ? y : y - 399) / 400;
    unsigned yoe = (unsigned)(y - era * 400), doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1, doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + (long long)doe - 719468;
}
// 2026-01-31, 2026-01-31T10:20:30.123Z, 2026-01-31T10:20+05:30. No zone = UTC.
bool parseIso(const std::string& s, double& out) {
    size_t p = 0;
    auto num = [&](int w, int& v) {
        v = 0;
        for (int i = 0; i < w; ++i) { if (p >= s.size() || s[p] < '0' || s[p] > '9') return false; v = v * 10 + (s[p++] - '0'); }
        return true;
    };
    auto ch = [&](char c) { if (p < s.size() && s[p] == c) { ++p; return true; } return false; };
    int y, mo, d, h = 0, mi = 0, sec = 0; double frac = 0; int off = 0;
    if (!num(4, y) || !ch('-') || !num(2, mo) || !ch('-') || !num(2, d)) return false;
    static const int DAYS[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    bool leap = (y % 4 == 0 && y % 100 != 0) || y % 400 == 0;
    if (mo < 1 || mo > 12 || d < 1 || d > DAYS[mo - 1] + (mo == 2 && leap)) return false;
    if (ch('T') || ch(' ')) {
        if (!num(2, h) || !ch(':') || !num(2, mi)) return false;
        if (ch(':')) {
            if (!num(2, sec)) return false;
            if (ch('.')) { double scale = 100; size_t st = p; while (p < s.size() && std::isdigit((unsigned char)s[p])) { frac += (s[p++] - '0') * scale; scale /= 10; } if (p == st) return false; }
        }
        if (h > 23 || mi > 59 || sec > 59) return false;
        if (!ch('Z') && p < s.size() && (s[p] == '+' || s[p] == '-')) {
            int sign = s[p++] == '-' ? -1 : 1, oh, om = 0;
            if (!num(2, oh)) return false;
            ch(':');
            if (p < s.size() && !num(2, om)) return false;
            off = sign * (oh * 60 + om);
        }
    }
    if (p != s.size()) return false;
    out = (double)(daysFromCivil(y, mo, d) * 86400 + h * 3600 + mi * 60 + sec - off * 60) * 1000 + std::floor(frac);
    return true;
}

// ---------------------------------------------------------------------------
// regex
// ---------------------------------------------------------------------------
std::regex compiled(const std::string& pat, const std::string& flags) {
    static auto* cache = new std::unordered_map<std::string, std::regex>();   // copies share the compiled form
    std::string key = flags + "/" + pat;
    auto it = cache->find(key);
    if (it != cache->end()) return it->second;
    if (cache->size() > 500) cache->clear();
    auto f = std::regex::ECMAScript | std::regex::optimize;
    for (char c : flags) { if (c == 'i') f |= std::regex::icase; else fail(std::string("ariyatha regex flag: '") + c + "' (unknown flag)"); }
    try { return cache->emplace(key, std::regex(pat, f)).first->second; }
    catch (std::regex_error& e) { fail("regex sheriyalla (invalid pattern): " + std::string(e.what())); }
}
template <class F> auto guarded(F&& f) -> decltype(f()) {
    try { return f(); }
    catch (std::regex_error&) { fail("regex valare sankeernam (pattern too complex for this text)"); }
}
Value matchValue(const std::smatch& m) {
    Value r = Value::map(), g = Value::arr();
    for (size_t i = 1; i < m.size(); ++i) g.asArr()->v.push_back(m[i].matched ? S(m[i].str()) : Value());
    r.asMap()->m.set("text", S(m[0].str()));
    r.asMap()->m.set("index", N((double)m.position(0)));
    r.asMap()->m.set("groups", g);
    return r;
}
std::mt19937_64& rng() {
    static std::mt19937_64* r = [] { std::random_device d; std::seed_seq s{d(), d(), d(), d()}; return new std::mt19937_64(s); }();
    return *r;
}
template <double (*F)(double)> Value math1(Args& a) { return N(F(a.num(0))); }
}

void initData() {
    ModuleBuilder("json")
        .fn("parse", 1, 1, [](Args& a) { return jsonParse(a.str(0)); })
        .fn("stringify", 1, 2, [](Args& a) { long long ind = a.integer(1, 0); return S(jsonStringify(a.v[0], ind < 0 ? 0 : ind > 16 ? 16 : (int)ind)); });

    ModuleBuilder("math")
        .value("pi", N(3.14159265358979323846)).value("e", N(2.71828182845904523536))
        .fn("floor", 1, 1, math1<std::floor>).fn("ceil", 1, 1, math1<std::ceil>).fn("abs", 1, 1, math1<std::fabs>)
        .fn("sqrt", 1, 1, [](Args& a) { if (a.num(0) < 0) fail("negative akkathinu sqrt illa (square root of a negative number)"); return N(std::sqrt(a.num(0))); })
        .fn("sin", 1, 1, math1<std::sin>).fn("cos", 1, 1, math1<std::cos>).fn("tan", 1, 1, math1<std::tan>)
        .fn("atan2", 2, 2, [](Args& a) { return N(std::atan2(a.num(0), a.num(1))); })
        .fn("exp", 1, 1, math1<std::exp>).fn("log", 1, 1, math1<std::log>).fn("log10", 1, 1, math1<std::log10>)
        .fn("pow", 2, 2, [](Args& a) { return N(std::pow(a.num(0), a.num(1))); })
        .fn("round", 1, 2, [](Args& a) {                      // round(2.567, 2) -> 2.57
            double x = a.num(0);
            long long d = a.integer(1, 0);
            if (d == 0) return N(std::round(x));
            if (d < 0 || d > 15) fail("'round' 0 muthal 15 vare (digits must be 0-15)");
            // 1.005 is stored as 1.00499..., so a tiny nudge makes ties round away
            // from zero. Near the limit of a double's digits it would be visible.
            if (std::fabs(x) * std::pow(10.0, (double)d) < 1e13) x += x * 1e-15;
            char buf[400];
            std::snprintf(buf, sizeof buf, "%.*f", (int)d, x);
            return N(std::strtod(buf, nullptr));
        })
        .fn("min", 1, -1, [](Args& a) { double m = a.num(0); for (int i = 1; i < a.n; ++i) m = std::fmin(m, a.num(i)); return N(m); })
        .fn("max", 1, -1, [](Args& a) { double m = a.num(0); for (int i = 1; i < a.n; ++i) m = std::fmax(m, a.num(i)); return N(m); })
        .fn("random", 0, 0, [](Args&) { return N(std::uniform_real_distribution<double>(0, 1)(rng())); })
        .fn("randomInt", 2, 2, [](Args& a) {                  // both ends included
            long long lo = a.integer(0), hi = a.integer(1);
            if (lo > hi) fail("'randomInt' min max-nekkal valuthaanu (min is greater than max)");
            return N((double)std::uniform_int_distribution<long long>(lo, hi)(rng()));
        });

    ModuleBuilder("regex")
        .fn("test", 2, 3, [](Args& a) { auto re = compiled(a.str(0), a.str(2, "")); return guarded([&] { return B(std::regex_search(a.str(1), re)); }); })
        .fn("match", 2, 3, [](Args& a) {
            auto re = compiled(a.str(0), a.str(2, ""));
            return guarded([&] { std::smatch m; return std::regex_search(a.str(1), m, re) ? matchValue(m) : Value(); });
        })
        .fn("matchAll", 2, 3, [](Args& a) {
            auto re = compiled(a.str(0), a.str(2, ""));
            const std::string& s = a.str(1);
            return guarded([&] {
                Value r = Value::arr();
                for (std::sregex_iterator it(s.begin(), s.end(), re), end; it != end; ++it) r.asArr()->v.push_back(matchValue(*it));
                return r;
            });
        })
        .fn("replace", 3, 4, [](Args& a) {                    // replacement text ($1) or function(match)
            auto pat = compiled(a.str(0), a.str(3, ""));
            const std::string& s = a.str(1);
            if (a.v[2].isStr()) return guarded([&] { return S(std::regex_replace(s, pat, a.str(2))); });
            Value fn = a.fn(2);
            const std::regex& re = pat;
            std::string out; size_t last = 0;
            auto next = [&](std::sregex_iterator& it) { guarded([&] { ++it; return 0; }); };
            std::sregex_iterator it = guarded([&] { return std::sregex_iterator(s.begin(), s.end(), re); }), end;
            for (; it != end; next(it)) {
                out.append(s, last, (size_t)it->position(0) - last);
                out += toString(callValue(fn, {matchValue(*it)}));
                last = (size_t)(it->position(0) + it->length(0));
            }
            return S(out + s.substr(last));
        });

    ModuleBuilder("crypto")
        .fn("sha256", 1, 1, [](Args& a) { return S(hex(sha256(a.str(0)))); })
        .fn("hmac", 2, 2, [](Args& a) { return S(hex(Hmac(a.str(0))(a.str(1)))); })            // key, message
        .fn("randomHex", 1, 1, [](Args& a) { long long n = a.integer(0); if (n < 1 || n > 65536) fail("'randomHex' 1 muthal 65536 vare"); return S(hex(randomBytes((size_t)n))); })
        .fn("uuid", 0, 0, [](Args&) {
            std::string b = randomBytes(16);
            b[6] = (char)((b[6] & 0x0f) | 0x40); b[8] = (char)((b[8] & 0x3f) | 0x80);
            std::string h = hex(b);
            return S(h.substr(0, 8) + "-" + h.substr(8, 4) + "-" + h.substr(12, 4) + "-" + h.substr(16, 4) + "-" + h.substr(20));
        })
        .fn("base64", 1, 1, [](Args& a) { return S(base64(a.str(0), false)); })
        .fn("unbase64", 1, 1, [](Args& a) { std::string o; if (!unbase64(a.str(0), o)) fail("base64 sheriyalla (invalid base64)"); return S(o); })
        .fn("equal", 2, 2, [](Args& a) { return B(sameSecret(a.str(0), a.str(1))); })
        .fn("hashPassword", 1, 1, [](Args& a) {               // salted PBKDF2-SHA256
            std::string pass = a.str(0), salt = hex(randomBytes(16)), h;
            { LockReleased r; h = pbkdf2(pass, salt, PBKDF2_ROUNDS); }
            return S("pbkdf2$" + std::to_string(PBKDF2_ROUNDS) + "$" + salt + "$" + hex(h));
        })
        .fn("verifyPassword", 2, 2, [](Args& a) {             // password, stored hash
            std::string pass = a.str(0), st = a.str(1);
            size_t p1 = st.find('$'), p2 = p1 == std::string::npos ? p1 : st.find('$', p1 + 1), p3 = p2 == std::string::npos ? p2 : st.find('$', p2 + 1);
            if (p3 == std::string::npos || st.compare(0, p1, "pbkdf2")) return B(false);
            int rounds = std::atoi(st.substr(p1 + 1, p2 - p1 - 1).c_str());
            if (rounds < 1 || rounds > 10000000) return B(false);
            std::string h;
            { LockReleased r; h = hex(pbkdf2(pass, st.substr(p2 + 1, p3 - p2 - 1), rounds)); }
            return B(sameSecret(h, st.substr(p3 + 1)));
        })
        .fn("signToken", 2, 3, [](Args& a) {                  // JWT (HS256): data, secret, seconds valid
            if (a.str(1).empty()) fail("secret venam (the secret must not be empty)");
            Value claims = Value::map();
            for (auto& e : a.map(0)->m.e) if (e.key) claims.asMap()->m.set(e.key, e.val);
            claims.asMap()->m.set("iat", N(std::floor(nowMs() / 1000)));
            if (a.has(2)) claims.asMap()->m.set("exp", N(std::floor(nowMs() / 1000) + a.num(2)));
            std::string body = base64("{\"alg\":\"HS256\",\"typ\":\"JWT\"}", true) + "." + base64(jsonStringify(claims), true);
            return S(body + "." + base64(Hmac(a.str(1))(body), true));
        })
        .fn("verifyToken", 2, 2, [](Args& a) {                // data, or illa when invalid or expired
            const std::string& t = a.str(0);
            if (a.str(1).empty()) fail("secret venam (the secret must not be empty)");
            size_t d1 = t.find('.'), d2 = d1 == std::string::npos ? d1 : t.find('.', d1 + 1);
            if (d2 == std::string::npos) return Value();
            if (!sameSecret(base64(Hmac(a.str(1))(t.substr(0, d2)), true), t.substr(d2 + 1))) return Value();
            std::string head, body;
            if (!unbase64(t.substr(0, d1), head) || !unbase64(t.substr(d1 + 1, d2 - d1 - 1), body)) return Value();
            try {
                Value h = jsonParse(head), v = jsonParse(body);
                if (!h.isMap() || !v.isMap()) return Value();
                Value* alg = h.asMap()->m.find("alg");
                if (!alg || !alg->isStr() || alg->s() != "HS256") return Value();
                Value* exp = v.asMap()->m.find("exp");
                if (exp && (!exp->isNum() || exp->n * 1000 <= nowMs())) return Value();
                return v;
            } catch (ScriptError&) { return Value(); }
        });

    ModuleBuilder("time")
        .fn("now", 0, 0, [](Args&) { return N(nowMs()); })
        .fn("clock", 0, 0, [](Args&) {                        // for measuring, not for dates
            return N(std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count());
        })
        .fn("iso", 0, 1, [](Args& a) { return S(formatTime(a.num(0, nowMs()), "YYYY-MM-DD", true) + "T" + formatTime(a.num(0, nowMs()), "HH:mm:ss.SSS", true) + "Z"); })
        .fn("format", 2, 2, [](Args& a) { return S(formatTime(a.num(0), a.str(1), false)); })
        .fn("parse", 1, 1, [](Args& a) { double ms; if (!parseIso(a.str(0), ms)) fail("'" + a.str(0) + "' theeyathi alla (not an ISO date)"); return N(ms); })
        .fn("parts", 0, 1, [](Args& a) {                      // local time
            double ms = a.num(0, nowMs());
            std::tm t = breakDown(ms, false);
            Value r = Value::map();
            Table& m = r.asMap()->m;
            m.set("year", N(t.tm_year + 1900)); m.set("month", N(t.tm_mon + 1)); m.set("day", N(t.tm_mday));
            m.set("hour", N(t.tm_hour)); m.set("minute", N(t.tm_min)); m.set("second", N(t.tm_sec)); m.set("weekday", N(t.tm_wday));
            return r;
        });
}
