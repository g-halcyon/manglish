// Lexer: source text -> tokens.
#include "syntax.h"
#include "interp.h"
#include <cctype>
#include <cstdlib>
#include <unordered_set>

static const std::unordered_set<std::string> KEYWORDS = {
    "ithu", "kanikkuka", "engil", "illengil", "vare",
    "cheyyuka", "thirichu", "sheri", "thetu", "shreni",
    "thodaruka", "avasanipikkuka",
    "pandu", "orma", "madakkuka",
    // added in 3.0
    "illa", "oro", "ithil", "puthiya", "sthiram", "vargam",
    "shramikkuka", "pidikkuka", "avasanam", "eriyuka", "ulpeduthuka"
};

namespace {
struct Lexer {
    const std::string& s;
    size_t pos = 0;
    int line;
    std::vector<Token> toks;
    std::vector<char> open;                   // newlines are ignored directly inside ( and [

    Lexer(const std::string& src, int l) : s(src), line(l) {}

    char at(size_t i) const { return i < s.size() ? s[i] : '\0'; }
    void add(Tok t, std::string text, int l) { toks.push_back({t, std::move(text), 0, l, {}}); }

    void newline(int l) {
        bool inside = !open.empty() && open.back() != '{';
        if (!inside && !toks.empty() && toks.back().type != Tok::Newline) add(Tok::Newline, "\\n", l);
    }
    void close(char want) { if (!open.empty() && open.back() == want) open.pop_back(); }

    static void utf8(std::string& out, unsigned cp) {
        if (cp < 0x80) out += (char)cp;
        else if (cp < 0x800) { out += (char)(0xC0 | cp >> 6); out += (char)(0x80 | (cp & 63)); }
        else if (cp < 0x10000) { out += (char)(0xE0 | cp >> 12); out += (char)(0x80 | (cp >> 6 & 63)); out += (char)(0x80 | (cp & 63)); }
        else { out += (char)(0xF0 | cp >> 18); out += (char)(0x80 | (cp >> 12 & 63)); out += (char)(0x80 | (cp >> 6 & 63)); out += (char)(0x80 | (cp & 63)); }
    }

    // Index just past the quote closing the string that starts at i.
    size_t skipString(size_t i) {
        char q = s[i++];
        while (i < s.size() && s[i] != q) {
            if (q == '"' && s[i] == '\\') i += 2;
            else if (s[i] == '$' && at(i + 1) == '{') i = skipInterp(i + 2);
            else ++i;
        }
        return i + 1;
    }
    // Index just past the } closing an interpolation whose body starts at i.
    size_t skipInterp(size_t i) {
        int depth = 1;
        while (i < s.size()) {
            if (s[i] == '"' || s[i] == '`') { i = skipString(i); continue; }
            if (s[i] == '{') ++depth;
            if (s[i] == '}' && --depth == 0) return i + 1;
            ++i;
        }
        throw ScriptError(line, "'${' adachittilla (unterminated ${...} in string)");
    }

    // "..." understands escapes; `...` is raw, which suits HTML, SQL and regexes.
    void string(char quote) {
        int startLine = line;
        std::vector<TemplatePart> parts;
        std::string out;
        ++pos;
        while (pos < s.size() && s[pos] != quote) {
            char c = s[pos];
            if (quote == '"' && c == '\\' && pos + 1 < s.size()) {
                char e = s[pos + 1];
                pos += 2;
                switch (e) {
                    case 'n': out += '\n'; break;
                    case 't': out += '\t'; break;
                    case 'r': out += '\r'; break;
                    case 'u': {
                        if (at(pos) != '{') { out += 'u'; break; }
                        size_t end = s.find('}', pos);
                        if (end == std::string::npos) throw ScriptError(line, "\\u{...} sheriyalla (bad unicode escape)");
                        unsigned long cp = std::strtoul(s.substr(pos + 1, end - pos - 1).c_str(), nullptr, 16);
                        if (cp > 0x10FFFF) throw ScriptError(line, "\\u{...} sheriyalla (bad unicode escape)");
                        utf8(out, (unsigned)cp);
                        pos = end + 1;
                        break;
                    }
                    case '\n': ++line; out += '\n'; break;
                    default: out += e; break;
                }
            } else if (c == '$' && at(pos + 1) == '{') {
                if (!out.empty()) { parts.push_back({false, out, line}); out.clear(); }
                size_t end = skipInterp(pos + 2);
                std::string code = s.substr(pos + 2, end - pos - 3);
                parts.push_back({true, code, line});
                for (char x : code) if (x == '\n') ++line;
                pos = end;
            } else {
                if (c == '\n') ++line;
                if (!(c == '\r' && at(pos + 1) == '\n')) out += c;   // same text on every platform
                ++pos;
            }
        }
        if (pos >= s.size()) throw ScriptError(startLine, "string literal theerunnilla (unterminated string)");
        ++pos;
        if (parts.empty()) { add(Tok::Str, out, startLine); return; }
        if (!out.empty()) parts.push_back({false, out, line});
        Token t{Tok::Template, "\"...\"", 0, startLine, std::move(parts)};
        toks.push_back(std::move(t));
    }

    void number() {
        size_t start = pos;
        double v;
        if (s[pos] == '0' && (at(pos + 1) == 'x' || at(pos + 1) == 'X') && std::isxdigit((unsigned char)at(pos + 2))) {
            pos += 2;
            while (std::isxdigit((unsigned char)at(pos))) ++pos;
            v = (double)std::strtoull(s.substr(start, pos - start).c_str(), nullptr, 16);
        } else {
            while (std::isdigit((unsigned char)at(pos))) ++pos;
            if (at(pos) == '.' && std::isdigit((unsigned char)at(pos + 1))) {
                ++pos;
                while (std::isdigit((unsigned char)at(pos))) ++pos;
            }
            size_t e = pos;
            if (at(e) == 'e' || at(e) == 'E') {
                ++e;
                if (at(e) == '+' || at(e) == '-') ++e;
                if (std::isdigit((unsigned char)at(e))) {
                    while (std::isdigit((unsigned char)at(e))) ++e;
                    pos = e;
                }
            }
            v = std::strtod(s.substr(start, pos - start).c_str(), nullptr);
        }
        Token t{Tok::Num, s.substr(start, pos - start), v, line, {}};
        toks.push_back(std::move(t));
    }

    std::vector<Token> run() {
        if (s.compare(0, 3, "\xEF\xBB\xBF") == 0) pos = 3;            // UTF-8 BOM
        if (pos == 0 && s.compare(0, 2, "#!") == 0)                   // #!/usr/bin/env manglish
            while (pos < s.size() && s[pos] != '\n') ++pos;
        while (pos < s.size()) {
            char c = s[pos];
            if (c == '\n') { ++pos; ++line; newline(line - 1); continue; }
            if (c == ' ' || c == '\t' || c == '\r') { ++pos; continue; }
            if (c == ';') { ++pos; newline(line); continue; }
            if (c == '/' && at(pos + 1) == '/') {
                while (pos < s.size() && s[pos] != '\n') ++pos;
                continue;
            }
            if (c == '/' && at(pos + 1) == '*') {
                int l = line;
                pos += 2;
                while (pos < s.size() && !(s[pos] == '*' && at(pos + 1) == '/')) { if (s[pos] == '\n') ++line; ++pos; }
                if (pos >= s.size()) throw ScriptError(l, "comment adachittilla (unterminated /* comment)");
                pos += 2;
                continue;
            }
            if (std::isdigit((unsigned char)c) || (c == '.' && std::isdigit((unsigned char)at(pos + 1)) &&
                (toks.empty() || (toks.back().type != Tok::Ident && toks.back().type != Tok::RParen && toks.back().type != Tok::RBracket)))) {
                number();
                continue;
            }
            if (c == '"' || c == '`') { string(c); continue; }
            // Bytes >= 0x80 are allowed so identifiers can be written in Malayalam script.
            if (std::isalpha((unsigned char)c) || c == '_' || (unsigned char)c >= 0x80) {
                size_t start = pos;
                while (pos < s.size() && (std::isalnum((unsigned char)s[pos]) || s[pos] == '_' || (unsigned char)s[pos] >= 0x80)) ++pos;
                std::string word = s.substr(start, pos - start);
                add(KEYWORDS.count(word) ? Tok::Kw : Tok::Ident, word, line);
                continue;
            }
            switch (c) {
                case '(': open.push_back('('); add(Tok::LParen, "(", line); ++pos; continue;
                case '[': open.push_back('['); add(Tok::LBracket, "[", line); ++pos; continue;
                case '{': open.push_back('{'); add(Tok::LBrace, "{", line); ++pos; continue;
                case ')': close('('); add(Tok::RParen, ")", line); ++pos; continue;
                case ']': close('['); add(Tok::RBracket, "]", line); ++pos; continue;
                case '}': close('{'); add(Tok::RBrace, "}", line); ++pos; continue;
                case ',': add(Tok::Comma, ",", line); ++pos; continue;
            }
            static const char* ops[] = {"...", "==", "!=", "<=", ">=", "&&", "||", "+=", "-=", "*=", "/=", "%=", "??", "?."};
            bool matched = false;
            for (const char* op : ops) {
                size_t n = std::strlen(op);
                if (s.compare(pos, n, op) == 0) { add(Tok::Op, op, line); pos += n; matched = true; break; }
            }
            if (matched) continue;
            if (std::strchr("+-*/%<>=!?:.", c)) { add(Tok::Op, std::string(1, c), line); ++pos; continue; }
            throw ScriptError(line, std::string("ariyatha character (unknown character): '") + c + "'");
        }
        add(Tok::Eof, "", line);
        return std::move(toks);
    }
};
}

std::vector<Token> lex(const std::string& src, int firstLine) { return Lexer(src, firstLine).run(); }
