// Recursive-descent parser: tokens -> AST. The grammar is in
// docs/language-reference.md.
#include "syntax.h"
#include "interp.h"

namespace {
class Parser {
public:
    Parser(std::vector<Token> t, std::string f) : toks(std::move(t)), file(std::move(f)) {}

    Block* program() {
        auto* b = new Block();
        skipNl();
        while (!at(Tok::Eof)) { b->stmts.push_back(statement()); skipNl(); }
        b->hasLambda = lambdas > 0;
        return b;
    }
    Expr* soleExpression() {                  // body of ${...}
        skipNl();
        Expr* e = expr();
        skipNl();
        if (!at(Tok::Eof)) unexpected();
        return e;
    }
    int lambdas = 0, loopDepth = 0;

private:
    std::vector<Token> toks;
    std::string file;
    size_t p = 0;

    const Token& cur() const { return toks[p]; }
    bool at(Tok t) const { return cur().type == t; }
    bool atKw(const char* k) const { return cur().type == Tok::Kw && cur().text == k; }
    bool atOp(const char* o) const { return cur().type == Tok::Op && cur().text == o; }
    Token advance() { Token t = toks[p]; if (p + 1 < toks.size()) ++p; return t; }
    void skipNl() { while (at(Tok::Newline)) ++p; }
    bool acceptOp(const char* o) { if (atOp(o)) { advance(); return true; } return false; }

    std::string found() const { return at(Tok::Eof) ? "file-inte avasanam (end of file)" : "'" + cur().text + "'"; }
    [[noreturn]] void unexpected() { throw ScriptError(cur().line, "manasilakatha token: " + found()); }
    Token expect(Tok t, const std::string& what) {
        if (!at(t)) throw ScriptError(cur().line, "pratheekshichathu " + what + ", kittiyathu " + found());
        return advance();
    }
    void expectOp(const char* o) {
        if (!atOp(o)) throw ScriptError(cur().line, std::string("pratheekshichathu '") + o + "', kittiyathu " + found());
        advance();
    }
    std::string ident(const char* what) { return expect(Tok::Ident, what).text; }
    // After a '.', keywords are ordinary names too (db.orma, row.ithu).
    std::string memberName() {
        if (at(Tok::Kw)) return advance().text;
        return ident("member name");
    }

    // ---------------- functions ----------------
    FuncDef* function(const std::string& name, int line) {
        ++lambdas;
        auto* fn = new FuncDef();
        fn->name = name; fn->line = line; fn->file = file;
        expect(Tok::LParen, "'('");
        fn->simple = true;
        bool sawDefault = false;
        while (!at(Tok::RParen)) {
            Param prm;
            if (acceptOp("...")) { fn->rest = true; fn->simple = false; }
            int l = cur().line;
            prm.name = ident("parameter name");
            for (auto& q : fn->params)
                if (q.name == prm.name) throw ScriptError(l, "'" + prm.name + "' parameter randu thavana (duplicate parameter)");
            if (!fn->rest && acceptOp("=")) { prm.dflt = expr(); sawDefault = true; fn->simple = false; }
            else if (sawDefault && !fn->rest) throw ScriptError(l, "default illatha parameter default ullathinu munpu venam (required parameter after an optional one)");
            if (!prm.dflt && !fn->rest) ++fn->required;
            fn->params.push_back(prm);
            if (fn->rest || !at(Tok::Comma)) break;
            advance();
        }
        expect(Tok::RParen, "')'");
        int savedLoop = loopDepth;
        loopDepth = 0;
        fn->body = block();
        loopDepth = savedLoop;
        return fn;
    }

    Block* block() {
        skipNl();
        expect(Tok::LBrace, "'{'");
        auto* b = new Block();
        int before = lambdas;
        skipNl();
        while (!at(Tok::RBrace)) {
            if (at(Tok::Eof)) throw ScriptError(cur().line, "'}' kanunnilla (missing closing brace)");
            b->stmts.push_back(statement());
            skipNl();
        }
        advance();
        b->hasLambda = lambdas != before;
        return b;
    }
    Block* loopBody() { ++loopDepth; Block* b = block(); --loopDepth; return b; }

    // ---------------- statements ----------------
    static bool assignOp(const Token& t, bool& compound, Op& op) {
        if (t.type != Tok::Op) return false;
        if (t.text == "=") { compound = false; return true; }
        compound = true;
        if (t.text == "+=") op = Op::Add;
        else if (t.text == "-=") op = Op::Sub;
        else if (t.text == "*=") op = Op::Mul;
        else if (t.text == "/=") op = Op::Div;
        else if (t.text == "%=") op = Op::Mod;
        else return false;
        return true;
    }

    Stmt* assignment(Expr* target, Decl decl, int line) {
        auto* st = new Stmt(Stmt::Assign, line);
        st->decl = decl;
        st->target = target;
        if (!assignOp(cur(), st->compound, st->op)) throw ScriptError(cur().line, "'=' venam, kittiyathu " + found());
        if (st->compound && (decl == Decl::New || decl == Decl::Const)) throw ScriptError(cur().line, "'=' venam, kittiyathu " + found());
        advance();
        skipNl();
        st->expr = expr();
        if (st->expr->kind == Expr::Lambda && st->expr->fn->name.empty())
            st->expr->fn->name = target->name;       // nicer traces
        return st;
    }

    Stmt* statement() {
        int line = cur().line;
        if (at(Tok::Kw)) {
            const std::string kw = cur().text;
            if (kw == "ithu") {
                advance();
                int l = cur().line;
                auto* t = new Expr(Expr::Var, l);
                t->name = ident("variable name");
                Expr* target = t;
                while (true) {
                    if (at(Tok::LBracket)) target = indexSuffix(target);
                    else if (atOp(".")) { advance(); target = member(target, cur().line); }
                    else break;
                }
                return assignment(target, Decl::Ithu, line);
            }
            if (kw == "puthiya" || kw == "sthiram") {
                advance();
                auto* t = new Expr(Expr::Var, cur().line);
                t->name = ident("variable name");
                return assignment(t, kw == "puthiya" ? Decl::New : Decl::Const, line);
            }
            if (kw == "kanikkuka") { advance(); auto* st = new Stmt(Stmt::Print, line); st->expr = expr(); return st; }
            if (kw == "engil") return ifStatement();
            if (kw == "vare") {
                advance();
                auto* st = new Stmt(Stmt::While, line);
                st->expr = condition();
                st->body = loopBody();
                return st;
            }
            if (kw == "oro") {                        // oro (x ithil list) { } / oro (k, v ithil map) { }
                advance();
                auto* st = new Stmt(Stmt::ForEach, line);
                expect(Tok::LParen, "'('");
                st->name = ident("variable name");
                if (at(Tok::Comma)) { advance(); st->name2 = ident("variable name"); }
                if (!atKw("ithil")) throw ScriptError(cur().line, "pratheekshichathu 'ithil', kittiyathu " + found());
                advance();
                st->expr = expr();
                expect(Tok::RParen, "')'");
                st->body = loopBody();
                return st;
            }
            if (kw == "thirichu") {
                advance();
                auto* st = new Stmt(Stmt::Return, line);
                if (!at(Tok::Newline) && !at(Tok::RBrace) && !at(Tok::Eof)) st->expr = expr();
                return st;
            }
            if (kw == "avasanipikkuka" || kw == "thodaruka") {
                if (!loopDepth) throw ScriptError(line, "'" + kw + "' loop-inte ullil mathram (only allowed inside a loop)");
                advance();
                return new Stmt(kw == "thodaruka" ? Stmt::Continue : Stmt::Break, line);
            }
            if (kw == "madakkuka") {
                advance();
                auto* st = new Stmt(Stmt::Rewind, line);
                st->target = new Expr(Expr::Var, cur().line);
                st->target->name = ident("variable name");
                if (at(Tok::Num)) st->back = (int)advance().num;
                return st;
            }
            if (kw == "shramikkuka") {
                advance();
                auto* st = new Stmt(Stmt::Try, line);
                st->body = block();
                size_t save = p;
                skipNl();
                if (atKw("pidikkuka")) {
                    advance();
                    if (at(Tok::LParen)) { advance(); st->name = ident("variable name"); expect(Tok::RParen, "')'"); }
                    st->elseBody = block();
                    save = p;
                    skipNl();
                }
                if (atKw("avasanam")) { advance(); st->finallyBody = block(); }
                else p = save;
                if (!st->elseBody && !st->finallyBody)
                    throw ScriptError(cur().line, "shramikkuka-kku shesham 'pidikkuka' allenkil 'avasanam' venam (expected a catch or finally block)");
                return st;
            }
            if (kw == "eriyuka") { advance(); auto* st = new Stmt(Stmt::Throw, line); st->expr = expr(); return st; }
            if (kw == "vargam") return classDecl();
            if (kw == "cheyyuka" && toks[p + 1].type == Tok::Ident) {
                advance();
                auto* st = new Stmt(Stmt::Nop, line);     // hoisted by the resolver
                std::string nm = ident("function name");
                st->name = nm;
                st->methods.push_back(function(nm, line));
                return st;
            }
        }
        Expr* e = expr();
        bool compound; Op op;
        if (assignOp(cur(), compound, op)) {
            if (e->optional || (e->kind != Expr::Var && e->kind != Expr::Index && e->kind != Expr::Member))
                throw ScriptError(line, "ithilekku assign cheyyaan pattilla (cannot assign to this)");
            return assignment(e, Decl::Bare, line);
        }
        auto* st = new Stmt(Stmt::ExprStmt, line);
        st->expr = e;
        return st;
    }

    Expr* condition() {
        expect(Tok::LParen, "'('");
        Expr* e = expr();
        expect(Tok::RParen, "')'");
        return e;
    }

    Stmt* ifStatement() {
        auto* st = new Stmt(Stmt::If, cur().line);
        advance();
        st->expr = condition();
        st->body = block();
        size_t save = p;
        skipNl();
        if (!atKw("illengil")) { p = save; return st; }
        advance();
        skipNl();
        if (atKw("engil")) {                          // illengil engil (...) — else-if chain
            int before = lambdas;
            st->elseBody = new Block();
            st->elseBody->stmts.push_back(ifStatement());
            st->elseBody->hasLambda = lambdas != before;
        } else st->elseBody = block();
        return st;
    }

    Stmt* classDecl() {
        auto* st = new Stmt(Stmt::ClassDecl, cur().line);
        advance();
        ++lambdas;
        st->name = ident("class name");
        if (acceptOp(":")) st->expr = expr();
        skipNl();
        expect(Tok::LBrace, "'{'");
        skipNl();
        while (!at(Tok::RBrace)) {
            int l = cur().line;
            if (!atKw("cheyyuka")) throw ScriptError(l, "vargam-inte ullil 'cheyyuka' mathram (only methods are allowed in a class), kittiyathu " + found());
            advance();
            std::string nm = memberName();
            FuncDef* f = function(nm, l);
            f->isMethod = true;
            f->firstParam = 2;
            st->methods.push_back(f);
            skipNl();
        }
        advance();
        return st;
    }

    // ---------------- expressions, loosest binding first ----------------
    Expr* expr() {
        checkStack();
        Expr* cond = coalesce();
        if (!atOp("?")) return cond;
        auto* e = new Expr(Expr::Ternary, cur().line);
        advance(); skipNl();
        e->a = cond;
        e->b = expr();
        skipNl();
        expectOp(":");
        skipNl();
        e->c = expr();
        return e;
    }

    Expr* bin(Op op, Expr* a, Expr* b, int line) {
        // Fold arithmetic on literals: 60 * 60 * 24
        if (a->kind == Expr::Const && b->kind == Expr::Const && a->val.isNum() && b->val.isNum()) {
            double x = a->val.n, y = b->val.n;
            if (op == Op::Add) return constant(Value::num(x + y), line);
            if (op == Op::Sub) return constant(Value::num(x - y), line);
            if (op == Op::Mul) return constant(Value::num(x * y), line);
            if (op == Op::Div && y != 0) return constant(Value::num(x / y), line);
        }
        auto* e = new Expr(Expr::Bin, line);
        e->op = op; e->a = a; e->b = b;
        return e;
    }
    static Expr* constant(Value v, int line) { auto* e = new Expr(Expr::Const, line); e->val = std::move(v); return e; }

    struct OpRow { const char* text; Op op; };
    bool matchOp(std::initializer_list<OpRow> rows, Op& op, int& line) {
        for (auto& r : rows)
            if (atOp(r.text)) { op = r.op; line = cur().line; advance(); skipNl(); return true; }
        return false;
    }
    Expr* coalesce() {
        Expr* e = orExpr(); Op op; int l;
        while (matchOp({{"??", Op::Coalesce}}, op, l)) e = bin(op, e, orExpr(), l);
        return e;
    }
    Expr* orExpr() {
        Expr* e = andExpr(); Op op; int l;
        while (matchOp({{"||", Op::Or}}, op, l)) e = bin(op, e, andExpr(), l);
        return e;
    }
    Expr* andExpr() {
        Expr* e = cmp(); Op op; int l;
        while (matchOp({{"&&", Op::And}}, op, l)) e = bin(op, e, cmp(), l);
        return e;
    }
    Expr* cmp() {
        Expr* e = add(); Op op; int l;
        while (matchOp({{"==", Op::Eq}, {"!=", Op::Ne}, {"<=", Op::Le}, {">=", Op::Ge}, {"<", Op::Lt}, {">", Op::Gt}}, op, l))
            e = bin(op, e, add(), l);
        return e;
    }
    Expr* add() {
        Expr* e = mul(); Op op; int l;
        while (matchOp({{"+", Op::Add}, {"-", Op::Sub}}, op, l)) e = bin(op, e, mul(), l);
        return e;
    }
    Expr* mul() {
        Expr* e = unary(); Op op; int l;
        while (matchOp({{"*", Op::Mul}, {"/", Op::Div}, {"%", Op::Mod}}, op, l)) e = bin(op, e, unary(), l);
        return e;
    }
    Expr* unary() {
        if (atOp("-") || atOp("!")) {
            checkStack();
            int l = cur().line;
            Op op = advance().text == "-" ? Op::Neg : Op::Not;
            Expr* a = unary();
            if (op == Op::Neg && a->kind == Expr::Const && a->val.isNum()) return constant(Value::num(-a->val.n), l);
            auto* e = new Expr(Expr::Un, l);
            e->op = op; e->a = a;
            return e;
        }
        return postfix();
    }

    Expr* indexSuffix(Expr* base) {
        auto* e = new Expr(Expr::Index, cur().line);
        advance();
        e->a = base;
        e->b = expr();
        expect(Tok::RBracket, "']'");
        return e;
    }
    Expr* member(Expr* base, int line) {
        auto* e = new Expr(Expr::Member, line);
        e->a = base;
        e->name = memberName();
        e->key = Ref<Str>(intern(e->name));
        return e;
    }
    void arguments(Expr* call) {
        expect(Tok::LParen, "'('");
        while (!at(Tok::RParen)) {
            call->args.push_back(expr());
            if (!at(Tok::Comma)) break;
            advance();
        }
        expect(Tok::RParen, "')'");
    }

    Expr* postfix() {
        Expr* e = primary();
        while (true) {
            if (at(Tok::Newline)) {                   // a line starting with '.' continues the chain
                size_t q = p;
                while (toks[q].type == Tok::Newline) ++q;
                if (toks[q].type == Tok::Op && (toks[q].text == "." || toks[q].text == "?.")) p = q;
                else return e;
            }
            if (at(Tok::LBracket)) { e = indexSuffix(e); continue; }
            if (atOp(".") || atOp("?.")) {
                int l = cur().line;
                bool opt = advance().text == "?.";
                if (opt && at(Tok::LBracket)) { e = indexSuffix(e); e->optional = true; continue; }
                e = member(e, l);
                e->optional = opt;
                if (at(Tok::LParen)) { e->kind = Expr::Method; arguments(e); }
                continue;
            }
            if (at(Tok::LParen)) {
                auto* c = new Expr(Expr::Call, cur().line);
                c->a = e;
                arguments(c);
                e = c;
                continue;
            }
            return e;
        }
    }

    Expr* listLiteral(int line) {
        auto* e = new Expr(Expr::ArrayLit, line);
        expect(Tok::LBracket, "'['");
        while (!at(Tok::RBracket)) {
            e->args.push_back(expr());
            if (!at(Tok::Comma)) break;
            advance();
        }
        expect(Tok::RBracket, "']'");
        return e;
    }

    // { name: v, "any text": v, [computed]: v, short, ...other }
    Expr* mapLiteral() {
        auto* e = new Expr(Expr::MapLit, cur().line);
        advance();
        skipNl();
        while (!at(Tok::RBrace)) {
            int l = cur().line;
            if (acceptOp("...")) { e->keys.push_back(nullptr); e->args.push_back(expr()); }
            else {
                Expr* k;
                if (at(Tok::LBracket)) { advance(); k = expr(); expect(Tok::RBracket, "']'"); }
                else if (at(Tok::Template)) k = primary();
                else {
                    bool word = at(Tok::Ident);
                    if (!word && !at(Tok::Str) && !at(Tok::Kw) && !at(Tok::Num)) unexpected();
                    Token t = advance();
                    k = constant(Value(static_cast<Obj*>(intern(t.type == Tok::Num ? numToString(t.num) : t.text))), l);
                    if (word && (at(Tok::Comma) || at(Tok::RBrace) || at(Tok::Newline))) {   // {name} means {name: name}
                        auto* v = new Expr(Expr::Var, l);
                        v->name = t.text;
                        e->keys.push_back(k); e->args.push_back(v);
                        skipNl();
                        if (at(Tok::Comma)) { advance(); skipNl(); continue; }
                        break;
                    }
                }
                skipNl();
                expectOp(":");
                skipNl();
                e->keys.push_back(k);
                e->args.push_back(expr());
            }
            skipNl();
            if (!at(Tok::Comma)) break;
            advance();
            skipNl();
        }
        expect(Tok::RBrace, "'}'");
        return e;
    }

    Expr* primary() {
        int line = cur().line;
        switch (cur().type) {
            case Tok::Num: return constant(Value::num(advance().num), line);
            case Tok::Str: return constant(Value(static_cast<Obj*>(intern(advance().text))), line);
            case Tok::Template: {
                Token t = advance();
                auto* e = new Expr(Expr::Template, line);
                for (auto& part : t.parts) {
                    if (!part.isExpr) { e->args.push_back(constant(Value::str(part.text), part.line)); continue; }
                    Parser sub(lex(part.text, part.line), file);
                    e->args.push_back(sub.soleExpression());
                    lambdas += sub.lambdas;
                }
                return e;
            }
            case Tok::LParen: {
                advance();
                Expr* e = expr();
                expect(Tok::RParen, "')'");
                // (a?.b) must not become an assignment target or keep a special form
                return e;
            }
            case Tok::LBracket: return listLiteral(line);
            case Tok::LBrace: return mapLiteral();
            case Tok::Ident: {
                auto* e = new Expr(Expr::Var, line);
                e->name = advance().text;
                return e;
            }
            case Tok::Kw: break;
            default: unexpected();
        }
        const std::string kw = cur().text;
        if (kw == "sheri" || kw == "thetu") { advance(); return constant(Value::boolean(kw == "sheri"), line); }
        if (kw == "illa") { advance(); return constant(Value(), line); }
        if (kw == "shreni") { advance(); return listLiteral(line); }
        if (kw == "cheyyuka") {
            advance();
            auto* e = new Expr(Expr::Lambda, line);
            e->fn = function("", line);
            return e;
        }
        if (kw == "pandu" || kw == "orma") {
            advance();
            auto* e = new Expr(kw == "pandu" ? Expr::Pandu : Expr::Orma, line);
            e->name = ident("variable name");
            if (kw == "pandu" && at(Tok::Num)) e->back = (int)advance().num;
            return e;
        }
        if (kw == "ulpeduthuka") {
            advance();
            bool paren = at(Tok::LParen);
            if (paren) advance();
            auto* e = new Expr(Expr::Import, line);
            e->name = expect(Tok::Str, "file name (\"lib.mang\")").text;
            if (paren) expect(Tok::RParen, "')'");
            return e;
        }
        unexpected();
    }
};
}

FuncDef* parseProgram(const std::string& src, const std::string& file) {
    auto* fn = new FuncDef();
    fn->file = file;
    fn->simple = true;
    Parser parser(lex(src), file);
    fn->body = parser.program();
    return fn;
}
