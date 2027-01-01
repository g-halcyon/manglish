// Tiny runtime for C++ code emitted by the self-hosted Manglish compiler.
#pragma once
#include <string>
#include <iostream>
#include <cstdlib>
#include <cmath>
#include <cstdio>

struct MValue {
    int t;              // 0 = number, 1 = string, 2 = illa (null)
    double n;
    std::string s;
    MValue() : t(2), n(0) {}
    MValue(double d) : t(0), n(d) {}
    MValue(int i) : t(0), n(i) {}
    MValue(const char* c) : t(1), n(0), s(c) {}
    MValue(const std::string& x) : t(1), n(0), s(x) {}
};

inline std::string m_str(const MValue& v) {
    if (v.t == 1) return v.s;
    if (v.t == 2) return "illa";
    double d = v.n;
    if (std::isfinite(d) && d == std::floor(d) && std::fabs(d) < 1e15) {
        char b[32]; std::snprintf(b, sizeof(b), "%lld", (long long)d); return b;
    }
    char b[40];                 // shortest text that reads back as the same number
    for (int p = 15; p <= 17; ++p) { std::snprintf(b, sizeof(b), "%.*g", p, d); if (std::strtod(b, nullptr) == d) break; }
    return b;
}

inline bool m_truthy(const MValue& v) { return v.t == 1 ? !v.s.empty() : v.t == 0 && v.n != 0; }

inline MValue m_add(const MValue& a, const MValue& b) {
    if (a.t == 0 && b.t == 0) return MValue(a.n + b.n);
    return MValue(m_str(a) + m_str(b));
}
inline MValue m_sub(const MValue& a, const MValue& b) { return MValue(a.n - b.n); }
inline MValue m_mul(const MValue& a, const MValue& b) { return MValue(a.n * b.n); }
inline MValue m_div(const MValue& a, const MValue& b) { return MValue(a.n / b.n); }
inline MValue m_mod(const MValue& a, const MValue& b) { return MValue(std::fmod(a.n, b.n)); }
inline MValue m_neg(const MValue& a) { return MValue(-a.n); }

inline int m_cmp(const MValue& a, const MValue& b) {
    if (a.t == 1 && b.t == 1) { int c = a.s.compare(b.s); return c < 0 ? -1 : (c > 0 ? 1 : 0); }
    double x = a.n, y = b.n;
    return x < y ? -1 : (x > y ? 1 : 0);
}
inline MValue m_eq(const MValue& a, const MValue& b) {
    if (a.t != b.t) return MValue(0);
    return MValue(a.t == 1 ? (a.s == b.s ? 1 : 0) : (a.n == b.n ? 1 : 0));
}
inline MValue m_ne(const MValue& a, const MValue& b) { return MValue(m_truthy(m_eq(a, b)) ? 0 : 1); }
inline MValue m_lt(const MValue& a, const MValue& b) { return MValue(m_cmp(a, b) < 0 ? 1 : 0); }
inline MValue m_gt(const MValue& a, const MValue& b) { return MValue(m_cmp(a, b) > 0 ? 1 : 0); }
inline MValue m_le(const MValue& a, const MValue& b) { return MValue(m_cmp(a, b) <= 0 ? 1 : 0); }
inline MValue m_ge(const MValue& a, const MValue& b) { return MValue(m_cmp(a, b) >= 0 ? 1 : 0); }
inline MValue m_not(const MValue& a) { return MValue(m_truthy(a) ? 0 : 1); }

inline void m_print(const MValue& v) { std::cout << m_str(v) << "\n"; }
inline MValue m_len(const MValue& v) { return MValue((double)m_str(v).size()); }
inline MValue m_tostr(const MValue& v) { return MValue(m_str(v)); }
inline MValue m_tonum(const MValue& v) {
    if (v.t == 0) return v;
    try { return MValue(std::stod(v.s)); } catch (...) { return MValue(0); }
}
inline MValue m_substr(const MValue& v, const MValue& start, const MValue& len) {
    std::string s = m_str(v);
    long long a = (long long)start.n, l = (long long)len.n;
    if (a < 0 || l < 0 || (size_t)a > s.size()) return MValue(std::string(""));
    return MValue(s.substr((size_t)a, (size_t)l));
}
inline MValue m_input() {
    std::string line;
    if (!std::getline(std::cin, line)) line = "";
    try {
        size_t idx = 0;
        double d = std::stod(line, &idx);
        while (idx < line.size() && std::isspace((unsigned char)line[idx])) idx++;
        if (idx == line.size() && !line.empty()) return MValue(d);
    } catch (...) {}
    return MValue(line);
}
