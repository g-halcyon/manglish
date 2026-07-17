// ============================================================================
//  Manglish 2.0 — a Malayalam-flavoured programming language
//
//  Single-file C++17 implementation: lexer -> parser -> tree-walking runtime.
//
//  Unique feature: "Kaala Sanchari" (time-travelling variables).
//  Every variable automatically remembers its full assignment history:
//      pandu x        -> value of x one assignment ago
//      pandu x 3      -> value of x three assignments ago
//      orma x         -> the whole timeline of x as an array (oldest first)
//      madakkuka x 2  -> rewind x by two assignments (history is truncated)
//
//  Usage:  manglish program.mang
// ============================================================================

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <commctrl.h>
#pragma comment(lib, "comctl32.lib")
// comctl32 v6 manifest -> themed (modern) buttons and edit controls
#pragma comment(linker, "\"/manifestdependency:type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")

#include <cstdio>
#include <cstdlib>
#include <cmath>
#include <string>
#include <vector>
#include <unordered_map>
#include <unordered_set>
#include <memory>
#include <fstream>
#include <sstream>
#include <iostream>
#include <stdexcept>

// ---------------------------------------------------------------------------
// Values
// ---------------------------------------------------------------------------
struct Value;
using Array = std::shared_ptr<std::vector<Value>>;

struct Value {
    enum Type { NUM, STR, BOOL, ARR } type = NUM;
    double num = 0;
    std::string str;
    bool b = false;
    Array arr;

    Value() {}
    static Value number(double d)            { Value v; v.type = NUM; v.num = d; return v; }
    static Value string(std::string s)       { Value v; v.type = STR; v.str = std::move(s); return v; }
    static Value boolean(bool x)             { Value v; v.type = BOOL; v.b = x; return v; }
    static Value array(Array a)              { Value v; v.type = ARR; v.arr = std::move(a); return v; }
    static Value emptyArray()                { return array(std::make_shared<std::vector<Value>>()); }
};

static std::string numToString(double d) {
    if (std::isfinite(d) && d == std::floor(d) && std::fabs(d) < 1e15) {
        char buf[32];
        std::snprintf(buf, sizeof(buf), "%lld", (long long)d);
        return buf;
    }
    std::ostringstream os;
    os << d;
    return os.str();
}

static std::string toString(const Value& v);

static std::string arrToString(const Array& a) {
    std::string out = "shreni[";
    for (size_t i = 0; i < a->size(); ++i) {
        if (i) out += ", ";
        const Value& e = (*a)[i];
        if (e.type == Value::STR) out += "\"" + e.str + "\"";
        else out += toString(e);
    }
    return out + "]";
}

static std::string toString(const Value& v) {
    switch (v.type) {
        case Value::NUM:  return numToString(v.num);
        case Value::STR:  return v.str;
        case Value::BOOL: return v.b ? "sheri" : "thetu";
        case Value::ARR:  return arrToString(v.arr);
    }
    return "";
}

static bool truthy(const Value& v) {
    switch (v.type) {
        case Value::NUM:  return v.num != 0;
        case Value::STR:  return !v.str.empty();
        case Value::BOOL: return v.b;
        case Value::ARR:  return !v.arr->empty();
    }
    return false;
}

static bool valueEquals(const Value& a, const Value& b) {
    if (a.type != b.type) {
        // allow number/bool cross comparison
        if ((a.type == Value::NUM && b.type == Value::BOOL) ||
            (a.type == Value::BOOL && b.type == Value::NUM))
            return (a.type == Value::NUM ? a.num : (a.b ? 1 : 0)) ==
                   (b.type == Value::NUM ? b.num : (b.b ? 1 : 0));
        return false;
    }
    switch (a.type) {
        case Value::NUM:  return a.num == b.num;
        case Value::STR:  return a.str == b.str;
        case Value::BOOL: return a.b == b.b;
        case Value::ARR: {
            if (a.arr->size() != b.arr->size()) return false;
            for (size_t i = 0; i < a.arr->size(); ++i)
                if (!valueEquals((*a.arr)[i], (*b.arr)[i])) return false;
            return true;
        }
    }
    return false;
}

// ---------------------------------------------------------------------------
// Errors
// ---------------------------------------------------------------------------
struct ManglishError : std::runtime_error {
    ManglishError(int line, const std::string& msg)
        : std::runtime_error("Ayyo! Line " + std::to_string(line) + ": " + msg) {}
    explicit ManglishError(const std::string& msg) : std::runtime_error("Ayyo! " + msg) {}
};

// ---------------------------------------------------------------------------
// Lexer
// ---------------------------------------------------------------------------
enum class Tok {
    Num, Str, Ident, Kw, Op,
    LParen, RParen, LBrace, RBrace, LBracket, RBracket, Comma,
    Newline, Eof
};

struct Token {
    Tok type;
    std::string text;
    double num = 0;
    int line = 1;
};

static const std::unordered_set<std::string> KEYWORDS = {
    "ithu", "kanikkuka", "engil", "illengil", "vare",
    "cheyyuka", "thirichu", "sheri", "thetu", "shreni",
    "thodaruka", "avasanipikkuka",
    "pandu", "orma", "madakkuka"
};

class Lexer {
public:
    explicit Lexer(std::string src) : s(std::move(src)) {}

    std::vector<Token> lex() {
        std::vector<Token> toks;
        while (pos < s.size()) {
            char c = s[pos];
            if (c == '\r') { pos++; continue; }
            if (c == '\n') {
                pos++; line++;
                if (depth == 0 && !toks.empty() && toks.back().type != Tok::Newline)
                    toks.push_back({Tok::Newline, "\\n", 0, line - 1});
                continue;
            }
            if (c == ' ' || c == '\t') { pos++; continue; }
            if (c == '/' && pos + 1 < s.size() && s[pos + 1] == '/') {
                while (pos < s.size() && s[pos] != '\n') pos++;
                continue;
            }
            if (std::isdigit((unsigned char)c) ||
                (c == '.' && pos + 1 < s.size() && std::isdigit((unsigned char)s[pos + 1]))) {
                size_t start = pos;
                while (pos < s.size() && (std::isdigit((unsigned char)s[pos]) || s[pos] == '.')) pos++;
                Token t{Tok::Num, s.substr(start, pos - start), 0, line};
                t.num = std::stod(t.text);
                toks.push_back(t);
                continue;
            }
            if (c == '"') {
                pos++;
                std::string out;
                while (pos < s.size() && s[pos] != '"') {
                    if (s[pos] == '\\' && pos + 1 < s.size()) {
                        char e = s[pos + 1];
                        switch (e) {
                            case 'n': out += '\n'; break;
                            case 't': out += '\t'; break;
                            case 'r': out += '\r'; break;
                            case '"': out += '"'; break;
                            case '\\': out += '\\'; break;
                            default: out += e; break;
                        }
                        pos += 2;
                    } else {
                        if (s[pos] == '\n') line++;
                        out += s[pos++];
                    }
                }
                if (pos >= s.size()) throw ManglishError(line, "string literal theerunnilla (unterminated string)");
                pos++; // closing quote
                toks.push_back({Tok::Str, out, 0, line});
                continue;
            }
            if (std::isalpha((unsigned char)c) || c == '_') {
                size_t start = pos;
                while (pos < s.size() && (std::isalnum((unsigned char)s[pos]) || s[pos] == '_')) pos++;
                std::string word = s.substr(start, pos - start);
                toks.push_back({KEYWORDS.count(word) ? Tok::Kw : Tok::Ident, word, 0, line});
                continue;
            }
            switch (c) {
                case '(': depth++; toks.push_back({Tok::LParen, "(", 0, line}); pos++; continue;
                case ')': depth--; toks.push_back({Tok::RParen, ")", 0, line}); pos++; continue;
                case '[': depth++; toks.push_back({Tok::LBracket, "[", 0, line}); pos++; continue;
                case ']': depth--; toks.push_back({Tok::RBracket, "]", 0, line}); pos++; continue;
                case '{': toks.push_back({Tok::LBrace, "{", 0, line}); pos++; continue;
                case '}': toks.push_back({Tok::RBrace, "}", 0, line}); pos++; continue;
                case ',': toks.push_back({Tok::Comma, ",", 0, line}); pos++; continue;
            }
            // operators
            static const char* two[] = {"==", "!=", "<=", ">=", "&&", "||"};
            bool matched = false;
            for (const char* op : two) {
                if (s.compare(pos, 2, op) == 0) {
                    toks.push_back({Tok::Op, op, 0, line});
                    pos += 2; matched = true; break;
                }
            }
            if (matched) continue;
            if (std::string("+-*/%<>=!").find(c) != std::string::npos) {
                toks.push_back({Tok::Op, std::string(1, c), 0, line});
                pos++;
                continue;
            }
            throw ManglishError(line, std::string("ariyatha character (unknown character): '") + c + "'");
        }
        toks.push_back({Tok::Eof, "", 0, line});
        return toks;
    }

private:
    std::string s;
    size_t pos = 0;
    int line = 1;
    int depth = 0; // inside (…) or […] newlines are ignored
};

// ---------------------------------------------------------------------------
// AST
// ---------------------------------------------------------------------------
struct Expr;
using ExprP = std::unique_ptr<Expr>;

struct Expr {
    enum Kind { Num, Str, Bool, Var, Bin, Un, Call, Index, ArrayLit, Pandu, Orma } kind;
    int line = 1;
    double num = 0;
    std::string str;   // literal / variable / function name / operator
    ExprP a, b;
    std::vector<ExprP> args;
    int back = 1;      // for pandu
};

struct Stmt;
using StmtP = std::unique_ptr<Stmt>;

struct Stmt {
    enum Kind { Assign, IndexAssign, Print, If, While, Return, Break, Continue, ExprStmt, Rewind } kind;
    int line = 1;
    std::string name;              // variable name for Assign / Rewind
    ExprP expr, index;             // value / index / condition / return value
    std::vector<StmtP> body, elseBody;
    int back = 1;                  // for madakkuka
};

struct Func {
    std::vector<std::string> params;
    std::vector<StmtP> body;
    int line = 1;
};

struct Program {
    std::unordered_map<std::string, Func> funcs;
    std::vector<StmtP> main;
};

// ---------------------------------------------------------------------------
// Parser
// ---------------------------------------------------------------------------
class Parser {
public:
    explicit Parser(std::vector<Token> t) : toks(std::move(t)) {}

    Program parse() {
        Program prog;
        skipNewlines();
        while (!at(Tok::Eof)) {
            if (atKw("cheyyuka")) {
                parseFunc(prog);
            } else {
                prog.main.push_back(parseStatement());
            }
            skipNewlines();
        }
        return prog;
    }

private:
    std::vector<Token> toks;
    size_t p = 0;

    const Token& cur() const { return toks[p]; }
    bool at(Tok t) const { return cur().type == t; }
    bool atKw(const char* k) const { return cur().type == Tok::Kw && cur().text == k; }
    bool atOp(const char* o) const { return cur().type == Tok::Op && cur().text == o; }
    Token advance() { return toks[p++]; }
    void skipNewlines() { while (at(Tok::Newline)) p++; }

    Token expect(Tok t, const std::string& what) {
        if (!at(t)) throw ManglishError(cur().line, "pratheekshichathu " + what + ", kittiyathu '" + cur().text + "'");
        return advance();
    }
    void expectKw(const char* k) {
        if (!atKw(k)) throw ManglishError(cur().line, std::string("pratheekshichathu '") + k + "', kittiyathu '" + cur().text + "'");
        advance();
    }

    void parseFunc(Program& prog) {
        int line = cur().line;
        expectKw("cheyyuka");
        std::string name = expect(Tok::Ident, "function name").text;
        expect(Tok::LParen, "'('");
        Func fn;
        fn.line = line;
        if (!at(Tok::RParen)) {
            fn.params.push_back(expect(Tok::Ident, "parameter name").text);
            while (at(Tok::Comma)) { advance(); fn.params.push_back(expect(Tok::Ident, "parameter name").text); }
        }
        expect(Tok::RParen, "')'");
        fn.body = parseBlock();
        prog.funcs[name] = std::move(fn);
    }

    std::vector<StmtP> parseBlock() {
        skipNewlines();
        expect(Tok::LBrace, "'{'");
        std::vector<StmtP> body;
        skipNewlines();
        while (!at(Tok::RBrace)) {
            if (at(Tok::Eof)) throw ManglishError(cur().line, "'}' kanunnilla (missing closing brace)");
            body.push_back(parseStatement());
            skipNewlines();
        }
        advance(); // }
        return body;
    }

    StmtP parseStatement() {
        int line = cur().line;
        auto st = std::make_unique<Stmt>();
        st->line = line;

        if (atKw("ithu")) {
            advance();
            std::string name = expect(Tok::Ident, "variable name").text;
            if (at(Tok::LBracket)) {                 // ithu arr[i] = v
                advance();
                st->kind = Stmt::IndexAssign;
                st->name = name;
                st->index = parseExpr();
                expect(Tok::RBracket, "']'");
                if (!atOp("=")) throw ManglishError(cur().line, "'=' venam");
                advance();
                st->expr = parseExpr();
            } else {
                st->kind = Stmt::Assign;
                st->name = name;
                if (!atOp("=")) throw ManglishError(cur().line, "'=' venam");
                advance();
                st->expr = parseExpr();
            }
            return st;
        }
        if (atKw("kanikkuka")) {
            advance();
            st->kind = Stmt::Print;
            st->expr = parseExpr();
            return st;
        }
        if (atKw("engil")) {
            advance();
            st->kind = Stmt::If;
            expect(Tok::LParen, "'('");
            st->expr = parseExpr();
            expect(Tok::RParen, "')'");
            st->body = parseBlock();
            skipNewlines();
            if (atKw("illengil")) {
                advance();
                skipNewlines();
                if (atKw("engil")) {                // illengil engil (…) — else-if chain
                    st->elseBody.push_back(parseStatement());
                } else {
                    st->elseBody = parseBlock();
                }
            }
            return st;
        }
        if (atKw("vare")) {
            advance();
            st->kind = Stmt::While;
            expect(Tok::LParen, "'('");
            st->expr = parseExpr();
            expect(Tok::RParen, "')'");
            st->body = parseBlock();
            return st;
        }
        if (atKw("thirichu")) {
            advance();
            st->kind = Stmt::Return;
            if (!at(Tok::Newline) && !at(Tok::RBrace) && !at(Tok::Eof))
                st->expr = parseExpr();
            return st;
        }
        if (atKw("avasanipikkuka")) { advance(); st->kind = Stmt::Break; return st; }
        if (atKw("thodaruka"))      { advance(); st->kind = Stmt::Continue; return st; }
        if (atKw("madakkuka")) {
            advance();
            st->kind = Stmt::Rewind;
            st->name = expect(Tok::Ident, "variable name").text;
            st->back = 1;
            if (at(Tok::Num)) st->back = (int)advance().num;
            return st;
        }
        // bare expression statement (function call)
        st->kind = Stmt::ExprStmt;
        st->expr = parseExpr();
        return st;
    }

    // --- expressions (precedence climbing) ---
    ExprP parseExpr() { return parseOr(); }

    ExprP mkBin(std::string op, ExprP a, ExprP b, int line) {
        auto e = std::make_unique<Expr>();
        e->kind = Expr::Bin; e->str = std::move(op);
        e->a = std::move(a); e->b = std::move(b); e->line = line;
        return e;
    }

    ExprP parseOr() {
        auto e = parseAnd();
        while (atOp("||")) { int l = cur().line; advance(); e = mkBin("||", std::move(e), parseAnd(), l); }
        return e;
    }
    ExprP parseAnd() {
        auto e = parseCmp();
        while (atOp("&&")) { int l = cur().line; advance(); e = mkBin("&&", std::move(e), parseCmp(), l); }
        return e;
    }
    ExprP parseCmp() {
        auto e = parseAdd();
        while (atOp("==") || atOp("!=") || atOp("<") || atOp(">") || atOp("<=") || atOp(">=")) {
            std::string op = cur().text; int l = cur().line; advance();
            e = mkBin(op, std::move(e), parseAdd(), l);
        }
        return e;
    }
    ExprP parseAdd() {
        auto e = parseMul();
        while (atOp("+") || atOp("-")) {
            std::string op = cur().text; int l = cur().line; advance();
            e = mkBin(op, std::move(e), parseMul(), l);
        }
        return e;
    }
    ExprP parseMul() {
        auto e = parseUnary();
        while (atOp("*") || atOp("/") || atOp("%")) {
            std::string op = cur().text; int l = cur().line; advance();
            e = mkBin(op, std::move(e), parseUnary(), l);
        }
        return e;
    }
    ExprP parseUnary() {
        if (atOp("-") || atOp("!")) {
            int l = cur().line;
            std::string op = advance().text;
            auto e = std::make_unique<Expr>();
            e->kind = Expr::Un; e->str = op; e->line = l;
            e->a = parseUnary();
            return e;
        }
        return parsePostfix();
    }
    ExprP parsePostfix() {
        auto e = parsePrimary();
        while (at(Tok::LBracket)) {
            int l = cur().line;
            advance();
            auto idx = std::make_unique<Expr>();
            idx->kind = Expr::Index; idx->line = l;
            idx->a = std::move(e);
            idx->b = parseExpr();
            expect(Tok::RBracket, "']'");
            e = std::move(idx);
        }
        return e;
    }
    ExprP parsePrimary() {
        int line = cur().line;
        auto e = std::make_unique<Expr>();
        e->line = line;

        if (at(Tok::Num))  { e->kind = Expr::Num; e->num = advance().num; return e; }
        if (at(Tok::Str))  { e->kind = Expr::Str; e->str = advance().text; return e; }
        if (atKw("sheri")) { advance(); e->kind = Expr::Bool; e->num = 1; return e; }
        if (atKw("thetu")) { advance(); e->kind = Expr::Bool; e->num = 0; return e; }
        if (atKw("shreni")) {
            advance();
            expect(Tok::LBracket, "'['");
            e->kind = Expr::ArrayLit;
            if (!at(Tok::RBracket)) {
                e->args.push_back(parseExpr());
                while (at(Tok::Comma)) { advance(); e->args.push_back(parseExpr()); }
            }
            expect(Tok::RBracket, "']'");
            return e;
        }
        if (atKw("pandu")) {
            advance();
            e->kind = Expr::Pandu;
            e->str = expect(Tok::Ident, "variable name").text;
            e->back = 1;
            if (at(Tok::Num)) e->back = (int)advance().num;
            return e;
        }
        if (atKw("orma")) {
            advance();
            e->kind = Expr::Orma;
            e->str = expect(Tok::Ident, "variable name").text;
            return e;
        }
        if (at(Tok::LParen)) {
            advance();
            auto inner = parseExpr();
            expect(Tok::RParen, "')'");
            return inner;
        }
        if (at(Tok::Ident)) {
            std::string name = advance().text;
            if (at(Tok::LParen)) {
                advance();
                e->kind = Expr::Call;
                e->str = name;
                if (!at(Tok::RParen)) {
                    e->args.push_back(parseExpr());
                    while (at(Tok::Comma)) { advance(); e->args.push_back(parseExpr()); }
                }
                expect(Tok::RParen, "')'");
                return e;
            }
            e->kind = Expr::Var;
            e->str = name;
            return e;
        }
        throw ManglishError(line, "manasilakatha token: '" + cur().text + "'");
    }
};

// ---------------------------------------------------------------------------
// Interpreter
// ---------------------------------------------------------------------------
struct Var {
    std::vector<Value> hist;                  // full timeline; back() is current
    Value& cur() { return hist.back(); }
};
using Scope = std::unordered_map<std::string, Var>;

struct BreakEx {};
struct ContinueEx {};
struct ReturnEx { Value v; };

// ---------------------------------------------------------------------------
// GUI support (janala_* builtins) — Win32 windows with Manglish callbacks
// ---------------------------------------------------------------------------
class Interp;
static Interp* gInterp = nullptr;
static LRESULT CALLBACK MangWndProc(HWND, UINT, WPARAM, LPARAM);

struct GuiState {
    HWND main = nullptr;
    bool classReg = false;
    HFONT font = nullptr;      // normal controls
    HFONT bigFont = nullptr;   // display control (janala_display)
    int nextId = 1000;
    int designW = 0, designH = 0;   // layout coordinates are in design units
    double dpi = 1.0;               // system scale factor at startup
    std::unordered_map<int, HWND> hwnds;                                  // control id -> handle
    std::unordered_map<int, RECT> design;                                 // control id -> design rect
    std::unordered_set<int> bigIds;                                       // controls using bigFont
    std::unordered_map<int, std::pair<std::string, std::string>> handlers; // button id -> (function, label)
};
static GuiState gui;

// Rescale every control (position + font) to the current client size, so the
// window is freely resizable and DPI-correct.
static void GuiRelayout() {
    if (!gui.main || gui.designW <= 0 || gui.designH <= 0) return;
    RECT c;
    GetClientRect(gui.main, &c);
    if (c.right <= 0 || c.bottom <= 0) return;
    double sx = (double)c.right / gui.designW;
    double sy = (double)c.bottom / gui.designH;
    double f = sx < sy ? sx : sy;

    HFONT nf = CreateFontA((int)(-17 * f), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET,
                           0, 0, CLEARTYPE_QUALITY, 0, "Segoe UI");
    HFONT nbf = CreateFontA((int)(-30 * f), 0, 0, 0, FW_SEMIBOLD, 0, 0, 0, DEFAULT_CHARSET,
                            0, 0, CLEARTYPE_QUALITY, 0, "Segoe UI");
    for (auto& kv : gui.hwnds) {
        auto d = gui.design.find(kv.first);
        if (d == gui.design.end()) continue;
        const RECT& r = d->second;
        MoveWindow(kv.second, (int)(r.left * sx), (int)(r.top * sy),
                   (int)((r.right - r.left) * sx), (int)((r.bottom - r.top) * sy), TRUE);
        SendMessageA(kv.second, WM_SETFONT,
                     (WPARAM)(gui.bigIds.count(kv.first) ? nbf : nf), TRUE);
    }
    if (gui.font) DeleteObject(gui.font);
    if (gui.bigFont) DeleteObject(gui.bigFont);
    gui.font = nf;
    gui.bigFont = nbf;
    InvalidateRect(gui.main, nullptr, TRUE);
}

class Interp {
public:
    Interp(Program& p, const std::vector<std::string>& args) : prog(p) {
        auto a = std::make_shared<std::vector<Value>>();
        for (auto& s : args) a->push_back(Value::string(s));
        globals["ARGS"].hist.push_back(Value::array(a));
    }

    void run() {
        for (auto& st : prog.main) exec(*st);
    }

private:
    Program& prog;
    Scope globals;
    std::vector<Scope> locals;                // call stack

    Var* find(const std::string& name) {
        if (!locals.empty()) {
            auto it = locals.back().find(name);
            if (it != locals.back().end()) return &it->second;
        }
        auto it = globals.find(name);
        if (it != globals.end()) return &it->second;
        return nullptr;
    }

    Var& findOrThrow(const std::string& name, int line) {
        Var* v = find(name);
        if (!v) throw ManglishError(line, "'" + name + "' enna variable kandilla (undefined variable)");
        return *v;
    }

    void assign(const std::string& name, Value v) {
        Var* existing = find(name);
        if (existing) { existing->hist.push_back(std::move(v)); return; }
        Scope& target = locals.empty() ? globals : locals.back();
        target[name].hist.push_back(std::move(v));
    }

    // --- statements ---
    void exec(Stmt& st) {
        switch (st.kind) {
            case Stmt::Assign:
                assign(st.name, eval(*st.expr));
                break;
            case Stmt::IndexAssign: {
                Var& var = findOrThrow(st.name, st.line);
                Value& target = var.cur();
                Value idx = eval(*st.index);
                Value val = eval(*st.expr);
                if (target.type == Value::ARR) {
                    long long i = (long long)idx.num;
                    if (idx.type != Value::NUM || i < 0 || (size_t)i >= target.arr->size())
                        throw ManglishError(st.line, "array index sheriyalla (bad array index)");
                    (*target.arr)[(size_t)i] = std::move(val);
                } else {
                    throw ManglishError(st.line, "'" + st.name + "' oru array alla");
                }
                break;
            }
            case Stmt::Print:
                std::cout << toString(eval(*st.expr)) << "\n";
                break;
            case Stmt::If:
                if (truthy(eval(*st.expr))) execBlock(st.body);
                else execBlock(st.elseBody);
                break;
            case Stmt::While:
                while (truthy(eval(*st.expr))) {
                    try { execBlock(st.body); }
                    catch (BreakEx&) { break; }
                    catch (ContinueEx&) { continue; }
                }
                break;
            case Stmt::Return: {
                ReturnEx r;
                if (st.expr) r.v = eval(*st.expr);
                throw r;
            }
            case Stmt::Break:    throw BreakEx{};
            case Stmt::Continue: throw ContinueEx{};
            case Stmt::ExprStmt: eval(*st.expr); break;
            case Stmt::Rewind: {
                Var& var = findOrThrow(st.name, st.line);
                if ((int)var.hist.size() <= st.back)
                    throw ManglishError(st.line, "'" + st.name + "' ithra pinnilekku pokan pattilla (cannot rewind that far: history has " +
                                        std::to_string(var.hist.size()) + " entries)");
                var.hist.resize(var.hist.size() - st.back);
                break;
            }
        }
    }

    void execBlock(std::vector<StmtP>& body) {
        for (auto& st : body) exec(*st);
    }

    // --- expressions ---
    Value eval(Expr& e) {
        switch (e.kind) {
            case Expr::Num:  return Value::number(e.num);
            case Expr::Str:  return Value::string(e.str);
            case Expr::Bool: return Value::boolean(e.num != 0);
            case Expr::Var:  return findOrThrow(e.str, e.line).cur();
            case Expr::ArrayLit: {
                auto a = std::make_shared<std::vector<Value>>();
                for (auto& arg : e.args) a->push_back(eval(*arg));
                return Value::array(a);
            }
            case Expr::Index: {
                Value base = eval(*e.a);
                Value idx = eval(*e.b);
                if (idx.type != Value::NUM)
                    throw ManglishError(e.line, "index oru number aayirikkanam");
                long long i = (long long)idx.num;
                if (base.type == Value::ARR) {
                    if (i < 0 || (size_t)i >= base.arr->size())
                        throw ManglishError(e.line, "array index purathu (index out of range): " + numToString((double)i));
                    return (*base.arr)[(size_t)i];
                }
                if (base.type == Value::STR) {
                    if (i < 0 || (size_t)i >= base.str.size())
                        throw ManglishError(e.line, "string index purathu (index out of range): " + numToString((double)i));
                    return Value::string(std::string(1, base.str[(size_t)i]));
                }
                throw ManglishError(e.line, "index cheyyaan pattilla (value is not indexable)");
            }
            case Expr::Un: {
                Value v = eval(*e.a);
                if (e.str == "-") {
                    if (v.type != Value::NUM) throw ManglishError(e.line, "'-' number-il mathram");
                    return Value::number(-v.num);
                }
                return Value::boolean(!truthy(v));
            }
            case Expr::Bin: return evalBin(e);
            case Expr::Call: return call(e);
            case Expr::Pandu: {
                Var& var = findOrThrow(e.str, e.line);
                if ((int)var.hist.size() <= e.back)
                    throw ManglishError(e.line, "'" + e.str + "' inte charithram athra neelamilla (history too short: " +
                                        std::to_string(var.hist.size()) + " entries, asked " + std::to_string(e.back) + " back)");
                return var.hist[var.hist.size() - 1 - e.back];
            }
            case Expr::Orma: {
                Var& var = findOrThrow(e.str, e.line);
                auto a = std::make_shared<std::vector<Value>>(var.hist);
                return Value::array(a);
            }
        }
        throw ManglishError(e.line, "internal error");
    }

    Value evalBin(Expr& e) {
        const std::string& op = e.str;
        if (op == "&&") return Value::boolean(truthy(eval(*e.a)) && truthy(eval(*e.b)));
        if (op == "||") return Value::boolean(truthy(eval(*e.a)) || truthy(eval(*e.b)));

        Value a = eval(*e.a);
        Value b = eval(*e.b);

        if (op == "==") return Value::boolean(valueEquals(a, b));
        if (op == "!=") return Value::boolean(!valueEquals(a, b));

        if (op == "+") {
            if (a.type == Value::NUM && b.type == Value::NUM) return Value::number(a.num + b.num);
            if (a.type == Value::STR || b.type == Value::STR) return Value::string(toString(a) + toString(b));
            if (a.type == Value::ARR && b.type == Value::ARR) {
                auto r = std::make_shared<std::vector<Value>>(*a.arr);
                r->insert(r->end(), b.arr->begin(), b.arr->end());
                return Value::array(r);
            }
            throw ManglishError(e.line, "'+' ivide pattilla (cannot add these values)");
        }

        if (op == "<" || op == ">" || op == "<=" || op == ">=") {
            double x, y;
            if (a.type == Value::STR && b.type == Value::STR) {
                int c = a.str.compare(b.str);
                x = c; y = 0;
            } else if (a.type == Value::NUM && b.type == Value::NUM) {
                x = a.num; y = b.num;
            } else {
                throw ManglishError(e.line, "'" + op + "' comparison pattilla (cannot compare these values)");
            }
            if (op == "<")  return Value::boolean(x < y);
            if (op == ">")  return Value::boolean(x > y);
            if (op == "<=") return Value::boolean(x <= y);
            return Value::boolean(x >= y);
        }

        if (a.type != Value::NUM || b.type != Value::NUM)
            throw ManglishError(e.line, "'" + op + "' number-il mathram (numeric operands required)");
        if (op == "-") return Value::number(a.num - b.num);
        if (op == "*") return Value::number(a.num * b.num);
        if (op == "/") {
            if (b.num == 0) throw ManglishError(e.line, "poojyam kondu harikkaruth (division by zero)");
            return Value::number(a.num / b.num);
        }
        if (op == "%") {
            if (b.num == 0) throw ManglishError(e.line, "poojyam kondu harikkaruth (modulo by zero)");
            return Value::number(std::fmod(a.num, b.num));
        }
        throw ManglishError(e.line, "ariyatha operator: " + op);
    }

    // --- calls ---
    Value call(Expr& e) {
        std::vector<Value> args;
        for (auto& arg : e.args) args.push_back(eval(*arg));
        return callByName(e.str, std::move(args), e.line);
    }

public:
    Value callByName(const std::string& name, std::vector<Value> args, int line) {
        Value builtinResult;
        if (callBuiltin(name, args, line, builtinResult)) return builtinResult;

        auto it = prog.funcs.find(name);
        if (it == prog.funcs.end())
            throw ManglishError(line, "'" + name + "' enna function kandilla (undefined function)");
        Func& fn = it->second;
        if (args.size() != fn.params.size())
            throw ManglishError(line, "'" + name + "' inu " + std::to_string(fn.params.size()) +
                                " arguments venam, kittiyathu " + std::to_string(args.size()));

        if (locals.size() > 4000)
            throw ManglishError(line, "recursion valare aazham (stack overflow)");

        Scope frame;
        for (size_t i = 0; i < args.size(); ++i)
            frame[fn.params[i]].hist.push_back(std::move(args[i]));
        locals.push_back(std::move(frame));

        Value result;
        try {
            execBlock(fn.body);
        } catch (ReturnEx& r) {
            result = std::move(r.v);
        }
        locals.pop_back();
        return result;
    }

private:

    bool callBuiltin(const std::string& name, std::vector<Value>& args, int line, Value& out) {
        auto need = [&](size_t n) {
            if (args.size() != n)
                throw ManglishError(line, "'" + name + "' inu " + std::to_string(n) + " arguments venam");
        };
        if (name == "parayuka") {                          // input
            if (args.size() > 1) throw ManglishError(line, "'parayuka' inu 0/1 arguments venam");
            if (args.size() == 1) std::cout << toString(args[0]);
            std::string lineIn;
            if (!std::getline(std::cin, lineIn)) lineIn = "";
            try {
                size_t idx = 0;
                double d = std::stod(lineIn, &idx);
                while (idx < lineIn.size() && std::isspace((unsigned char)lineIn[idx])) idx++;
                if (idx == lineIn.size() && !lineIn.empty()) { out = Value::number(d); return true; }
            } catch (...) {}
            out = Value::string(lineIn);
            return true;
        }
        if (name == "neelam") {                            // length
            need(1);
            if (args[0].type == Value::STR) out = Value::number((double)args[0].str.size());
            else if (args[0].type == Value::ARR) out = Value::number((double)args[0].arr->size());
            else throw ManglishError(line, "'neelam' string/array-il mathram");
            return true;
        }
        if (name == "kandupidikka") {                      // substring(s, start, len)
            need(3);
            if (args[0].type != Value::STR) throw ManglishError(line, "'kandupidikka' string venam");
            const std::string& s = args[0].str;
            long long start = (long long)args[1].num, len = (long long)args[2].num;
            if (start < 0 || len < 0 || (size_t)start > s.size()) { out = Value::string(""); return true; }
            out = Value::string(s.substr((size_t)start, (size_t)len));
            return true;
        }
        if (name == "vidarthuka") {                        // split(s, sep)
            need(2);
            if (args[0].type != Value::STR || args[1].type != Value::STR)
                throw ManglishError(line, "'vidarthuka' rendu strings venam");
            auto a = std::make_shared<std::vector<Value>>();
            const std::string& s = args[0].str;
            const std::string& sep = args[1].str;
            if (sep.empty()) {
                for (char c : s) a->push_back(Value::string(std::string(1, c)));
            } else {
                size_t start = 0, found;
                while ((found = s.find(sep, start)) != std::string::npos) {
                    a->push_back(Value::string(s.substr(start, found - start)));
                    start = found + sep.size();
                }
                a->push_back(Value::string(s.substr(start)));
            }
            out = Value::array(a);
            return true;
        }
        if (name == "cherukka") {                          // join(arr, sep)
            need(2);
            if (args[0].type != Value::ARR || args[1].type != Value::STR)
                throw ManglishError(line, "'cherukka' array-um string-um venam");
            std::string s;
            for (size_t i = 0; i < args[0].arr->size(); ++i) {
                if (i) s += args[1].str;
                s += toString((*args[0].arr)[i]);
            }
            out = Value::string(s);
            return true;
        }
        if (name == "koottuka") {                          // append(arr, v) -> arr
            need(2);
            if (args[0].type != Value::ARR) throw ManglishError(line, "'koottuka' array venam");
            args[0].arr->push_back(args[1]);
            out = args[0];
            return true;
        }
        if (name == "vayikkuka") {                         // read file
            need(1);
            if (args[0].type != Value::STR) throw ManglishError(line, "'vayikkuka' file name venam");
            std::ifstream f(args[0].str, std::ios::binary);
            if (!f) throw ManglishError(line, "'" + args[0].str + "' file thurakkan pattilla (cannot open file)");
            std::ostringstream ss;
            ss << f.rdbuf();
            out = Value::string(ss.str());
            return true;
        }
        if (name == "ezhuthuka") {                         // write file
            need(2);
            if (args[0].type != Value::STR) throw ManglishError(line, "'ezhuthuka' file name venam");
            std::ofstream f(args[0].str, std::ios::binary);
            if (!f) throw ManglishError(line, "'" + args[0].str + "' file ezhuthaan pattilla (cannot write file)");
            f << toString(args[1]);
            out = Value::boolean(true);
            return true;
        }
        if (name == "akkam") {                             // to number
            need(1);
            if (args[0].type == Value::NUM) { out = args[0]; return true; }
            if (args[0].type == Value::STR) {
                try { out = Value::number(std::stod(args[0].str)); return true; }
                catch (...) { throw ManglishError(line, "'" + args[0].str + "' number alla"); }
            }
            out = Value::number(truthy(args[0]) ? 1 : 0);
            return true;
        }
        if (name == "vakku") {                             // to string
            need(1);
            out = Value::string(toString(args[0]));
            return true;
        }
        if (name == "tharam") {                            // type name
            need(1);
            switch (args[0].type) {
                case Value::NUM:  out = Value::string("akkam"); break;
                case Value::STR:  out = Value::string("vakku"); break;
                case Value::BOOL: out = Value::string("sathyam"); break;
                case Value::ARR:  out = Value::string("shreni"); break;
            }
            return true;
        }

        // ---- GUI builtins (janala = window) ----
        if (name == "janala") {                            // janala(title, w, h)
            need(3);
            if (gui.main) throw ManglishError(line, "janala already undu (window already created)");
            INITCOMMONCONTROLSEX icc{ sizeof(icc), ICC_STANDARD_CLASSES };
            InitCommonControlsEx(&icc);
            HDC screen = GetDC(nullptr);
            gui.dpi = GetDeviceCaps(screen, LOGPIXELSX) / 96.0;
            ReleaseDC(nullptr, screen);
            if (!gui.classReg) {
                WNDCLASSA wc{};
                wc.lpfnWndProc = MangWndProc;
                wc.hInstance = GetModuleHandleA(nullptr);
                wc.lpszClassName = "ManglishWindow";
                wc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
                wc.hCursor = LoadCursorA(nullptr, MAKEINTRESOURCEA(32512)); // IDC_ARROW
                RegisterClassA(&wc);
                gui.classReg = true;
            }
            gui.designW = (int)args[1].num;
            gui.designH = (int)args[2].num;
            DWORD style = WS_OVERLAPPEDWINDOW;   // resizable, maximizable
            RECT r{0, 0, (LONG)(gui.designW * gui.dpi), (LONG)(gui.designH * gui.dpi)};
            AdjustWindowRect(&r, style, FALSE);
            gui.main = CreateWindowA("ManglishWindow", toString(args[0]).c_str(), style,
                                     CW_USEDEFAULT, CW_USEDEFAULT,
                                     r.right - r.left, r.bottom - r.top,
                                     nullptr, nullptr, GetModuleHandleA(nullptr), nullptr);
            if (!gui.main) throw ManglishError(line, "janala undakkan pattilla (cannot create window)");
            ShowWindow(gui.main, SW_SHOW);
            GuiRelayout();                        // creates the fonts at the right scale
            out = Value::boolean(true);
            return true;
        }
        if (name == "janala_button") {                     // janala_button(x, y, w, h, label, handlerFn)
            need(6);
            if (!gui.main) throw ManglishError(line, "aadyam janala(...) undakkuka (create the window first)");
            int id = gui.nextId++;
            int x = (int)args[0].num, y = (int)args[1].num, w = (int)args[2].num, h = (int)args[3].num;
            HWND b = CreateWindowA("BUTTON", toString(args[4]).c_str(),
                                   WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                                   (int)(x * gui.dpi), (int)(y * gui.dpi), (int)(w * gui.dpi), (int)(h * gui.dpi),
                                   gui.main, (HMENU)(INT_PTR)id, GetModuleHandleA(nullptr), nullptr);
            SendMessageA(b, WM_SETFONT, (WPARAM)gui.font, TRUE);
            gui.hwnds[id] = b;
            gui.design[id] = { x, y, x + w, y + h };
            gui.handlers[id] = { toString(args[5]), toString(args[4]) };
            out = Value::number(id);
            return true;
        }
        if (name == "janala_label") {                      // janala_label(x, y, w, h, text)
            need(5);
            if (!gui.main) throw ManglishError(line, "aadyam janala(...) undakkuka (create the window first)");
            int id = gui.nextId++;
            int x = (int)args[0].num, y = (int)args[1].num, w = (int)args[2].num, h = (int)args[3].num;
            HWND c = CreateWindowA("STATIC", toString(args[4]).c_str(), WS_CHILD | WS_VISIBLE,
                                   (int)(x * gui.dpi), (int)(y * gui.dpi), (int)(w * gui.dpi), (int)(h * gui.dpi),
                                   gui.main, (HMENU)(INT_PTR)id, GetModuleHandleA(nullptr), nullptr);
            SendMessageA(c, WM_SETFONT, (WPARAM)gui.font, TRUE);
            gui.hwnds[id] = c;
            gui.design[id] = { x, y, x + w, y + h };
            out = Value::number(id);
            return true;
        }
        if (name == "janala_display") {                    // janala_display(x, y, w, h, text) — big right-aligned readonly box
            need(5);
            if (!gui.main) throw ManglishError(line, "aadyam janala(...) undakkuka (create the window first)");
            int id = gui.nextId++;
            int x = (int)args[0].num, y = (int)args[1].num, w = (int)args[2].num, h = (int)args[3].num;
            HWND c = CreateWindowA("EDIT", toString(args[4]).c_str(),
                                   WS_CHILD | WS_VISIBLE | WS_BORDER | ES_RIGHT | ES_READONLY,
                                   (int)(x * gui.dpi), (int)(y * gui.dpi), (int)(w * gui.dpi), (int)(h * gui.dpi),
                                   gui.main, (HMENU)(INT_PTR)id, GetModuleHandleA(nullptr), nullptr);
            SendMessageA(c, WM_SETFONT, (WPARAM)gui.bigFont, TRUE);
            gui.hwnds[id] = c;
            gui.design[id] = { x, y, x + w, y + h };
            gui.bigIds.insert(id);
            out = Value::number(id);
            return true;
        }
        if (name == "janala_input") {                      // janala_input(x, y, w, h, text) — editable text box
            need(5);
            if (!gui.main) throw ManglishError(line, "aadyam janala(...) undakkuka (create the window first)");
            int id = gui.nextId++;
            int x = (int)args[0].num, y = (int)args[1].num, w = (int)args[2].num, h = (int)args[3].num;
            HWND c = CreateWindowA("EDIT", toString(args[4]).c_str(),
                                   WS_CHILD | WS_VISIBLE | WS_BORDER | WS_TABSTOP | ES_AUTOHSCROLL,
                                   (int)(x * gui.dpi), (int)(y * gui.dpi), (int)(w * gui.dpi), (int)(h * gui.dpi),
                                   gui.main, (HMENU)(INT_PTR)id, GetModuleHandleA(nullptr), nullptr);
            SendMessageA(c, WM_SETFONT, (WPARAM)gui.font, TRUE);
            gui.hwnds[id] = c;
            gui.design[id] = { x, y, x + w, y + h };
            out = Value::number(id);
            return true;
        }
        if (name == "janala_get") {                        // janala_get(id) — read a control's current text
            need(1);
            auto it = gui.hwnds.find((int)args[0].num);
            if (it == gui.hwnds.end()) throw ManglishError(line, "aa control id kandilla (unknown control id)");
            char buf[4096];
            GetWindowTextA(it->second, buf, sizeof(buf));
            out = Value::string(buf);
            return true;
        }
        if (name == "janala_text") {                       // janala_text(id, text) — update a control's text
            need(2);
            auto it = gui.hwnds.find((int)args[0].num);
            if (it == gui.hwnds.end()) throw ManglishError(line, "aa control id kandilla (unknown control id)");
            SetWindowTextA(it->second, toString(args[1]).c_str());
            out = Value::boolean(true);
            return true;
        }
        if (name == "janala_run") {                        // janala_run() — event loop until the window closes
            need(0);
            if (!gui.main) throw ManglishError(line, "aadyam janala(...) undakkuka (create the window first)");
            MSG msg;
            while (GetMessageA(&msg, nullptr, 0, 0) > 0) {
                TranslateMessage(&msg);
                DispatchMessageA(&msg);
            }
            gui.main = nullptr;
            out = Value::boolean(true);
            return true;
        }
        return false;
    }
};

// ---------------------------------------------------------------------------
// GUI window procedure — dispatches button clicks to Manglish functions
// ---------------------------------------------------------------------------
static LRESULT CALLBACK MangWndProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_COMMAND) {
        if (getenv("MANGLISH_GUI_DEBUG"))
            std::cerr << "[gui] WM_COMMAND id=" << (int)LOWORD(w) << " code=" << (int)HIWORD(w)
                      << " handler=" << (gui.handlers.count((int)LOWORD(w)) ? "yes" : "no")
                      << " interp=" << (gInterp ? "yes" : "no") << "\n";
    }
    if (m == WM_COMMAND && HIWORD(w) == BN_CLICKED) {
        auto it = gui.handlers.find((int)LOWORD(w));
        if (it != gui.handlers.end() && gInterp) {
            try {
                gInterp->callByName(it->second.first, { Value::string(it->second.second) }, 0);
            } catch (std::exception& e) {
                std::cerr << e.what() << "\n";
            }
            return 0;
        }
    }
    if (m == WM_SIZE) {
        GuiRelayout();
        return 0;
    }
    if (m == WM_GETMINMAXINFO && gui.designW > 0) {
        MINMAXINFO* mmi = (MINMAXINFO*)l;
        mmi->ptMinTrackSize.x = (LONG)(gui.designW * 0.7 * gui.dpi);
        mmi->ptMinTrackSize.y = (LONG)(gui.designH * 0.7 * gui.dpi);
        return 0;
    }
    if (m == 0x02E0 /*WM_DPICHANGED*/) {                  // moved to a monitor with a different scale
        RECT* r = (RECT*)l;
        gui.dpi = (double)LOWORD(w) / 96.0;
        SetWindowPos(h, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top,
                     SWP_NOZORDER | SWP_NOACTIVATE);
        return 0;
    }
    if (m == WM_CTLCOLORSTATIC) {                         // white background for display panels
        int id = GetDlgCtrlID((HWND)l);
        if (gui.bigIds.count(id)) {
            SetBkColor((HDC)w, RGB(255, 255, 255));
            return (LRESULT)GetStockObject(WHITE_BRUSH);
        }
    }
    if (m == WM_DESTROY) { PostQuitMessage(0); return 0; }
    return DefWindowProcA(h, m, w, l);
}

// ---------------------------------------------------------------------------
// main
// ---------------------------------------------------------------------------
int main(int argc, char** argv) {
    // Per-monitor DPI awareness (v2) when available, so text renders crisp on
    // scaled displays; fall back to system DPI awareness on older Windows.
    typedef BOOL(WINAPI* SetCtxFn)(HANDLE);
    HMODULE u32 = GetModuleHandleA("user32.dll");
    SetCtxFn setCtx = u32 ? (SetCtxFn)GetProcAddress(u32, "SetProcessDpiAwarenessContext") : nullptr;
    if (!setCtx || !setCtx((HANDLE)-4 /*PER_MONITOR_AWARE_V2*/)) SetProcessDPIAware();

    if (argc < 2) {
        std::cerr << "Upayogam (usage): manglish <file.mang>\n";
        return 1;
    }
    std::ifstream f(argv[1], std::ios::binary);
    if (!f) {
        std::cerr << "Ayyo! '" << argv[1] << "' file thurakkan pattilla (cannot open file)\n";
        return 1;
    }
    std::ostringstream ss;
    ss << f.rdbuf();

    try {
        Lexer lexer(ss.str());
        Parser parser(lexer.lex());
        Program prog = parser.parse();
        std::vector<std::string> extraArgs(argv + 2, argv + argc);
        Interp interp(prog, extraArgs);
        gInterp = &interp;
        interp.run();
        gInterp = nullptr;
    } catch (ManglishError& e) {
        std::cerr << e.what() << "\n";
        return 1;
    } catch (std::exception& e) {
        std::cerr << "Ayyo! " << e.what() << "\n";
        return 1;
    }
    return 0;
}
