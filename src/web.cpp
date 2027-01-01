// ============================================================================
//  Manglish to JavaScript.
//
//  Works on the same resolved AST as the interpreter. Every slot of an Env
//  becomes a JavaScript variable, so closures need no help at run time. Names
//  such as $add and $M are in web_runtime.cpp.
//
//  A function that may wait for something becomes a generator (see the runtime).
//  Which ones may is found by compiling repeatedly: everything starts as a plain
//  function, and each round marks the functions that turned out to make a call
//  that can wait, until nothing changes.
// ============================================================================
#include "web.h"
#include "syntax.h"
#include <cctype>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <map>
#include <set>

namespace fs = std::filesystem;

namespace {
// Builtins that exist only outside the browser.
bool onlyNative(const std::string& n) {
    static const std::set<std::string> names = {"file", "db", "vayikkuka", "ezhuthuka"};
    return names.count(n) || n.compare(0, 6, "janala") == 0;
}
// module.function calls that never wait and never call back into the program
bool neverWaits(const std::string& mod, const std::string& fn) {
    static const std::set<std::string> mods = {"math", "json", "time", "html", "storage", "os", "page", "crypto"};
    return mods.count(mod) || (mod == "regex" && fn != "replace") || (mod == "http" && (fn == "encode" || fn == "decode"));
}

std::string quote(const std::string& s) {
    std::string o = "\"";
    for (unsigned char c : s) {
        if (c == '"' || c == '\\') { o += '\\'; o += (char)c; }
        else if (c == '\n') o += "\\n";
        else if (c < 0x20 || c >= 0x7f || c == '<') { char b[8]; std::snprintf(b, sizeof b, "\\x%02x", c); o += b; }   // '<': no </script> in a page
        else o += (char)c;
    }
    return o + "\"";
}
std::string number(double d) {
    if (std::isinf(d)) return d < 0 ? "(-Infinity)" : "Infinity";
    if (std::isnan(d)) return "NaN";
    std::string s = d == 0 && std::signbit(d) ? "-0" : numToString(d);
    return s[0] == '-' ? "(" + s + ")" : s;
}
std::string str(int n) { return std::to_string(n); }

struct Module {
    std::string path, name;
    FuncDef* def;
    ModuleScope scope;
};

class Compiler {
public:
    WebProgram out;

    void load(const std::string& path) {
        std::string src = loadSource(path);
        auto* m = new Module();                               // the AST is never freed
        m->path = path;
        m->name = fs::path(path).filename().string();
        modules.push_back(m);
        out.files.push_back(path);
        index[path] = (int)modules.size() - 1;
        const std::string* before = tl.file;
        tl.file = &intern(path)->s;
        m->def = parseProgram(src, path);
        for (auto& p : resolveProgram(m->def, m->scope, prelude())) warn(*m, p.first, "'" + p.second + "' evideyum undakkiyittilla (never defined)");
        for (auto& i : findImports(src)) {
            std::string q = resolveImport(path, i);
            std::error_code ec;
            if (index.count(q)) continue;
            if (!gBundle && !fs::is_regular_file(q, ec)) { warn(*m, 0, "'" + i + "' file kandilla (file not found)"); continue; }
            load(q);
        }
        tl.file = before;
    }

    void compile() {
        std::string code;
        do {
            changed = false;
            code.clear();
            defs.clear();
            nextId = nextFn = 0;
            for (size_t i = 0; i < modules.size(); ++i) code += module((int)i);
        } while (changed);
        out.script = "(() => {\n\"use strict\";\nconst $version = " + quote(MANGLISH_VERSION) + ", $tags = " + quote(HTML_TAGS) + ";";
        for (const char* part : webRuntime()) out.script += part;
        for (size_t i = 0; i < modules.size(); ++i)
            out.script += "const $m" + str((int)i) + " = {s: " + quote(modules[i]->name) + ", main: " + (i ? "false" : "true") + "};\n";
        out.script += defs + code + "$start();\n})();\n";
    }

private:
    struct Var { std::string js; bool hist; };
    struct Scope {                                            // one Env of the interpreter
        int id;
        std::map<int, Var> used;
        std::set<int> sure;                                   // always assigned: parameters, loop variables
        std::map<int, FuncDef*> funcs;                        // cheyyuka name() {...}
    };
    struct Function { FuncDef* def; std::string cls; bool temp = false; };

    std::vector<Module*> modules;
    std::unordered_map<std::string, int> index;
    std::vector<Scope> scopes;
    std::vector<Function> functions;
    std::set<const FuncDef*> waits;
    std::set<std::string> warned;
    std::string defs;
    Module* mod = nullptr;
    bool changed = false;
    int nextId = 0, nextFn = 0;

    void warn(const Module& m, int line, const std::string& text) {
        std::string w = m.name + (line ? " Line " + str(line) : "") + ": " + text;
        if (warned.insert(w).second) out.warnings.push_back(w);
    }

    // ---------------- variables ----------------
    Var& var(Scope& s, int slot, const std::string& name) {
        auto it = s.used.find(slot);
        if (it != s.used.end()) return it->second;
        std::string js;
        for (char c : name) js += std::isalnum((unsigned char)c) ? c : '_';
        return s.used[slot] = {js + "_" + str(s.id) + "_" + str(slot), false};
    }
    Scope& at(const Cand& c) { return scopes[scopes.size() - 1 - (size_t)c.hops]; }
    std::string js(const Cand& c, const std::string& name) { return var(at(c), c.slot, name).js; }
    std::string hist(const Cand& c, const std::string& name) {       // its history, started on first use
        Var& v = var(at(c), c.slot, name);
        v.hist = true;
        return "(" + v.js + "$ ??= " + v.js + " === undefined ? [] : [" + v.js + "])";
    }
    bool sure(const Cand& c) { return at(c).sure.count(c.slot) > 0; }

    std::string declare(Scope& s, int from, int to) {
        std::string o;
        for (auto it = s.used.begin(); it != s.used.end();) {
            if (it->first < from || it->first >= to) { ++it; continue; }
            o += (o.empty() ? "let " : ", ") + it->second.js;
            if (it->second.hist) o += ", " + it->second.js + "$";
            it = s.used.erase(it);
        }
        return o.empty() ? o : o + ";\n";
    }

    // f(candidate) for the first one that is assigned, or else `none`
    template <class F> std::string choose(const Expr* e, const std::string& none, F f) {
        std::string o;
        for (int i = 0; i < e->ncands; ++i) {
            const Cand& c = e->cands[i];
            if (sure(c)) return "(" + o + f(c) + ")";
            o += js(c, e->name) + " !== undefined ? " + f(c) + " : ";
        }
        return "(" + o + none + ")";
    }
    std::string undefined(const Expr* e) { return "$undef(" + quote(e->name) + ", " + str(e->line) + ")"; }
    std::string builtin(const Expr* e) {
        if (!onlyNative(e->name)) return "$P." + e->name;
        warn(*mod, e->line, "'" + e->name + "' browser-il illa (not available in the browser)");
        return "$no(" + quote(e->name) + ", " + str(e->line) + ")";
    }
    std::string read(const Expr* e) {
        return choose(e, e->hasPrelude ? builtin(e) : undefined(e), [&](const Cand& c) { return js(c, e->name); });
    }
    std::string store(const Cand& c, const std::string& name, const std::string& value) {
        if (c.info->tracked) { std::string h = hist(c, name); return h + ".push(" + js(c, name) + " = " + value + ");"; }
        return js(c, name) + " = " + value + ";";
    }

    // ---------------- expressions ----------------
    std::string temp() { functions.back().temp = true; return "$"; }

    // Runs the call if it gave a generator. `plain` calls never do.
    std::string call(const std::string& code, bool plain) {
        if (plain) return code;
        if (waits.insert(functions.back().def).second) changed = true;
        return "((" + temp() + " = " + code + ") instanceof $G ? yield* $ : $)";
    }
    std::string args(const Expr* e) {
        std::string o;
        for (Expr* a : e->args) o += ", " + expr(a);
        return o;
    }
    std::string callVar(const Expr* e) {
        const Expr* f = e->a;
        std::string line = str(e->line), cands;
        if (!f->ncands && f->hasPrelude) return call("$C(" + builtin(f) + ", " + line + args(e) + ")", true);
        bool known = f->ncands > 0, done = false;              // known: only ever one of these functions
        for (int i = 0; i < f->ncands && !done; ++i) {
            const Cand& c = f->cands[i];
            cands += ", " + js(c, f->name);
            auto fn = at(c).funcs.find(c.slot);
            if (fn == at(c).funcs.end()) known = false;
            else { if (waits.count(fn->second)) known = false; done = true; if (!i) return call("$C(" + js(c, f->name) + ", " + line + args(e) + ")", known); }
        }
        if (!done && f->hasPrelude) cands += ", " + builtin(f);
        return call("$C($pick(" + quote(f->name) + ", " + line + cands + "), " + line + args(e) + ")", known && done);
    }
    std::string method(const Expr* e) {
        bool lib = e->a->kind == Expr::Var && !e->a->ncands && e->a->hasPrelude;
        std::string tail = ", " + quote(e->name) + ", " + str(e->line) + args(e) + ")", base = expr(e->a);
        bool plain = lib && neverWaits(e->a->name, e->name);
        if (!e->optional) return call("$M(" + base + tail, plain);
        return "((" + temp() + " = " + base + ") == null ? null : " + call("$M($" + tail, plain) + ")";
    }
    static bool isBool(const Expr* e) {
        if (e->kind == Expr::Un) return e->op == Op::Not;
        if (e->kind != Expr::Bin) return e->kind == Expr::Const && e->val.t == T::Bool;
        switch (e->op) {
            case Op::Eq: case Op::Ne: case Op::Lt: case Op::Gt: case Op::Le: case Op::Ge: case Op::And: case Op::Or: return true;
            default: return false;
        }
    }
    static bool isNum(const Expr* e) {
        if (e->kind == Expr::Const) return e->val.isNum();
        if (e->kind == Expr::Un) return e->op == Op::Neg;
        if (e->kind != Expr::Bin) return false;
        if (e->op == Op::Add) return isNum(e->a) && isNum(e->b);
        return e->op == Op::Sub || e->op == Op::Mul || e->op == Op::Div || e->op == Op::Mod;
    }
    std::string cond(const Expr* e) { return isBool(e) ? expr(e) : "$tr(" + expr(e) + ")"; }

    std::string binary(const Expr* e) {
        if (e->op == Op::And) return "(" + cond(e->a) + " && " + cond(e->b) + ")";
        if (e->op == Op::Or) return "(" + cond(e->a) + " || " + cond(e->b) + ")";
        if (e->op == Op::Coalesce) return "(" + expr(e->a) + " ?? " + expr(e->b) + ")";
        std::string a = expr(e->a), b = expr(e->b);
        if (e->op == Op::Eq) return "$eq(" + a + ", " + b + ")";
        if (e->op == Op::Ne) return "!$eq(" + a + ", " + b + ")";
        if (isNum(e->a) && isNum(e->b)) switch (e->op) {
            case Op::Add: return "(" + a + " + " + b + ")";
            case Op::Sub: return "(" + a + " - " + b + ")";
            case Op::Mul: return "(" + a + " * " + b + ")";
            default: break;
        }
        return operation(e->op, a, b, e->line);
    }
    static std::string operation(Op op, const std::string& a, const std::string& b, int line) {
        static const std::map<Op, const char*> fn = {{Op::Add, "$add"}, {Op::Sub, "$sub"}, {Op::Mul, "$mul"}, {Op::Div, "$div"}, {Op::Mod, "$mod"},
                                                     {Op::Lt, "$lt"}, {Op::Gt, "$gt"}, {Op::Le, "$le"}, {Op::Ge, "$ge"}};
        return std::string(fn.at(op)) + "(" + a + ", " + b + ", " + str(line) + ")";
    }

    std::string expr(const Expr* e) {
        std::string line = str(e->line);
        switch (e->kind) {
            case Expr::Const:
                if (e->val.isNum()) return number(e->val.n);
                if (e->val.isStr()) return quote(e->val.s());
                return e->val.t == T::Bool ? (e->val.b ? "true" : "false") : "null";
            case Expr::Var: return read(e);
            case Expr::Bin: return binary(e);
            case Expr::Un: return e->op == Op::Not ? "!" + cond(e->a) : "$neg(" + expr(e->a) + ", " + line + ")";
            case Expr::Ternary: return "(" + cond(e->a) + " ? " + expr(e->b) + " : " + expr(e->c) + ")";
            case Expr::Call:
                if (e->a->kind == Expr::Var) return callVar(e);
                return call("$C(" + expr(e->a) + ", " + line + args(e) + ")", false);
            case Expr::Method: return method(e);
            case Expr::Index:
                if (e->optional) return "((" + temp() + " = " + expr(e->a) + ") == null ? null : $idx($, " + expr(e->b) + ", " + line + "))";
                return "$idx(" + expr(e->a) + ", " + expr(e->b) + ", " + line + ")";
            case Expr::Member:
                if (e->optional) return "((" + temp() + " = " + expr(e->a) + ") == null ? null : $get($, " + quote(e->name) + ", " + line + "))";
                return "$get(" + expr(e->a) + ", " + quote(e->name) + ", " + line + ")";
            case Expr::ArrayLit: {
                std::string o = args(e);
                return "[" + (o.empty() ? o : o.substr(2)) + "]";
            }
            case Expr::MapLit: {
                std::string o = "$map(" + line;
                for (size_t i = 0; i < e->args.size(); ++i) o += ", " + (e->keys[i] ? expr(e->keys[i]) : std::string("undefined")) + ", " + expr(e->args[i]);
                return o + ")";
            }
            case Expr::Template: {
                std::string o = "(\"\"";
                for (Expr* x : e->args) o += " + " + (x->kind == Expr::Const && x->val.isStr() ? quote(x->val.s()) : "$s(" + expr(x) + ")");
                return o + ")";
            }
            case Expr::Lambda: return function(e->fn);
            case Expr::Pandu:
                return choose(e, undefined(e), [&](const Cand& c) { return "$pandu(" + hist(c, e->name) + ", " + str(e->back) + ", " + quote(e->name) + ", " + line + ")"; });
            case Expr::Orma: return choose(e, undefined(e), [&](const Cand& c) { return hist(c, e->name) + ".slice()"; });
            case Expr::Import: {
                auto it = index.find(resolveImport(mod->path, e->name));
                return call("$import(" + (it == index.end() ? "-1" : str(it->second)) + ", " + quote(e->name) + ", " + line + ")", false);
            }
        }
        return "null";
    }

    // ---------------- functions ----------------
    std::string function(FuncDef* f, const std::string& cls = "") {
        scopes.push_back({++nextId, {}, {}, {}});
        functions.push_back({f, cls});
        Scope& s = scopes.back();
        std::string params = "$self", head, me = "$d" + str(++nextFn);
        if (f->isMethod) s.sure.insert(0);
        for (size_t i = 0; i < f->params.size(); ++i) s.sure.insert(f->firstParam + (int)i);
        std::string body = code(*f->body), dflts;
        for (size_t i = 0; i < f->params.size(); ++i) {
            int slot = f->firstParam + (int)i;
            std::string p = var(scopes.back(), slot, f->params[i].name).js;
            params += ", " + p;
            if (f->params[i].dflt) dflts += "if (" + p + " === undefined) " + p + " = " + expr(f->params[i].dflt) + ";\n";
        }
        Scope& sc = scopes.back();                            // expr() above may have moved it
        for (size_t i = 0; i < f->params.size(); ++i) {       // JavaScript declares the parameters
            auto it = sc.used.find(f->firstParam + (int)i);
            if (it->second.hist) head += "let " + it->second.js + "$;\n";
            sc.used.erase(it);
        }
        std::string self;
        if (f->isMethod) {
            if (sc.used.count(0)) self += sc.used[0].js + " = $self;\n";
            if (sc.used.count(1)) self += sc.used[1].js + " = $super($self, " + cls + ");\n";
        }
        if (functions.back().temp) head += "let $;\n";
        head += declare(sc, 0, 1 << 30) + self + dflts;
        bool gen = waits.count(f) > 0;
        scopes.pop_back();
        functions.pop_back();
        defs += "const " + me + " = {n: " + quote(f->name) + ", p: " + str((int)f->params.size()) + ", r: " + str(f->required) + ", v: " + (f->rest ? "true" : "false") +
                ", method: " + (f->isMethod ? "true" : "false") + ", m: $m" + str(index[mod->path]) + "};\n";
        return "new $F(" + me + ", function" + (gen ? "*" : "") + " (" + params + ") {\n" + head + "const $f = $in(" + me + ");\ntry {\n" + body +
               "return null;\n} finally { $out($f); }\n})";
    }

    std::string module(int i) {
        mod = modules[(size_t)i];
        scopes.push_back({++nextId, {}, {}, {}});
        functions.push_back({mod->def, ""});
        std::string body = code(*mod->def->body), exports;
        for (auto& kv : mod->scope.names) {
            std::string n = kv.first;
            bool fn = n.size() > 2 && n.compare(n.size() - 2, 2, "()") == 0;
            if (fn) n.resize(n.size() - 2);
            auto it = scopes.back().used.find(kv.second);
            if (n[0] == '_' || it == scopes.back().used.end()) continue;      // _name is private
            std::string v = it->second.js;
            if (fn && mod->scope.names.count(n)) continue;                    // written with the variable, below
            auto both = fn ? mod->scope.names.end() : mod->scope.names.find(n + "()");
            if (both != mod->scope.names.end()) v += " ?? " + var(scopes.back(), both->second, n).js;
            exports += (exports.empty() ? "" : ", ") + quote(n) + ": " + v;
        }
        std::string head = functions.back().temp ? "let $;\n" : "";
        head += declare(scopes.back(), 0, 1 << 30);
        scopes.pop_back();
        functions.pop_back();
        return "\n// " + mod->name + "\n$mods.push({file: $m" + str(i) + ", run: function* () {\n" + head + body + "return $exports({" + exports + "});\n}});\n";
    }

    // ---------------- statements ----------------
    std::string code(const Block& b) {
        std::string o;
        for (auto& h : b.hoisted) { scopes.back().funcs[h.first] = h.second; scopes.back().sure.insert(h.first); }
        for (auto& h : b.hoisted) {
            std::string f = function(h.second);
            o += var(scopes.back(), h.first, h.second->name).js + " = " + f + ";\n";
        }
        for (Stmt* s : b.stmts) o += statement(s);
        return o;
    }
    // `bind` names a slot of the block (loop or catch variable) and its first value.
    struct Bind { int slot; std::string name, value; };
    std::string block(const Block& b, const std::vector<Bind>& binds = {}) {
        if (!b.ownEnv && !b.clearN) return "{\n" + code(b) + "}";
        if (b.ownEnv) scopes.push_back({++nextId, {}, {}, {}});
        std::string head;
        for (auto& x : binds) if (x.slot >= 0) { scopes.back().sure.insert(x.slot); head += var(scopes.back(), x.slot, x.name).js + " = " + x.value + ";\n"; }
        std::string body = code(b);
        int from = b.ownEnv ? 0 : b.clearFrom, to = b.ownEnv ? 1 << 30 : b.clearFrom + b.clearN;
        std::string o = "{\n" + declare(scopes.back(), from, to) + head + body + "}";
        if (b.ownEnv) scopes.pop_back();
        return o;
    }

    std::string assign(const Stmt* s) {
        const Expr* t = s->target;
        std::string line = str(s->line);
        if (t->kind != Expr::Var) {
            std::string o = "{ const $o = " + expr(t->a), at = str(t->line), get, set;
            if (t->kind == Expr::Member) {
                get = "$get($o, " + quote(t->name) + ", " + at + ")";
                set = "$set($o, " + quote(t->name) + ", ";
            } else {
                o += ", $i = " + expr(t->b);
                get = "$idx($o, $i, " + at + ")";
                set = "$setIdx($o, $i, ";
            }
            o += ", $v = " + expr(s->expr) + "; ";
            return o + set + (s->compound ? operation(s->op, get, "$v", s->line) : "$v") + ", " + at + "); }\n";
        }
        std::string name = t->name;
        if (s->decl == Decl::New || s->decl == Decl::Const) {
            const Cand& c = t->cands[0];
            if (!c.info->tracked) return js(c, name) + " = " + expr(s->expr) + ";\n";
            std::string v = expr(s->expr);
            hist(c, name);
            return "{ const $v = " + v + "; " + js(c, name) + "$ = [" + js(c, name) + " = $v]; }\n";
        }
        // The variable that is assigned already, or else the place where ithu creates it
        std::string check, pick, write, cur;
        bool closed = false;
        int n = 0;
        const Cand* home = nullptr;
        for (int i = 0; i < t->ncands; ++i) {
            const Cand& c = t->cands[i];
            if (c.isHome && !home) home = &c;
            if (closed) continue;
            std::string v = js(c, name), k = str(n++);
            closed = sure(c);
            std::string test = closed ? "" : v + " !== undefined ? ";
            pick += test + k + (closed ? "" : " : ");
            cur += closed ? v : "$w === " + k + " ? " + v + " : ";
            if (c.info->isConst) check += "if ($w === " + k + ") $const(" + quote(name) + ", " + line + "); ";
            write += "if ($w === " + k + ") { " + store(c, name, "$v") + " } else ";
        }
        if (!closed) { pick += "-1"; cur += undefined(t); }
        if (s->compound) {
            if (t->ncands == 1 && check.empty())
                return t->cands[0].info->tracked ? "{ const $v = " + operation(s->op, read(t), expr(s->expr), s->line) + "; " + store(t->cands[0], name, "$v") + " }\n"
                                                 : js(t->cands[0], name) + " = " + operation(s->op, read(t), expr(s->expr), s->line) + ";\n";
            return "{ const $w = " + pick + "; " + check + "const $v = " + operation(s->op, "(" + cur + ")", expr(s->expr), s->line) + "; " + write + "; }\n";
        }
        std::string v = expr(s->expr);
        bool create = s->decl == Decl::Ithu && home;
        if (t->ncands == 1 && check.empty() && (create || closed))
            return t->cands[0].info->tracked ? "{ const $v = " + v + "; " + store(t->cands[0], name, "$v") + " }\n" : js(t->cands[0], name) + " = " + v + ";\n";
        std::string none = create ? store(*home, name, "$v") : "$undecl(" + quote(name) + ", " + line + ");";
        if (!check.empty()) check = "{ const $w = " + pick + "; " + check + "} ";
        return "{ " + check + "const $v = " + v + "; const $w = " + (pick.empty() ? "-1" : pick) + "; " + write + none + " }\n";
    }

    std::string statement(const Stmt* s) {
        std::string line = str(s->line);
        switch (s->kind) {
            case Stmt::Assign: return assign(s);
            case Stmt::ExprStmt: return expr(s->expr) + ";\n";
            case Stmt::Print: return "print($s(" + expr(s->expr) + "));\n";
            case Stmt::Return: return "return " + (s->expr ? expr(s->expr) : std::string("null")) + ";\n";
            case Stmt::Break: return "break;\n";
            case Stmt::Continue: return "continue;\n";
            case Stmt::Throw: return "$throw(" + expr(s->expr) + ", " + line + ");\n";
            case Stmt::If: {
                std::string c = cond(s->expr), a = block(*s->body);
                return "if (" + c + ") " + a + (s->elseBody ? " else " + block(*s->elseBody) : "") + "\n";
            }
            case Stmt::While: { std::string c = cond(s->expr); return "while (" + c + ") " + block(*s->body) + "\n"; }
            case Stmt::ForEach: {
                std::string it = "$i" + str(++nextId), seq = expr(s->expr);
                return "{ const " + it + " = $it(" + seq + ", " + (s->slot2 >= 0 ? "true" : "false") + ", " + line + ");\nwhile (" + it + ".next()) " +
                       block(*s->body, {{s->slot, s->name, it + ".a"}, {s->slot2, s->name2, it + ".b"}}) + " }\n";
            }
            case Stmt::Rewind: {
                const Expr* t = s->target;
                std::string o;
                for (int i = 0; i < t->ncands; ++i) {
                    const Cand& c = t->cands[i];
                    o += "if (" + js(c, t->name) + " !== undefined) " + js(c, t->name) + " = $rewind(" + hist(c, t->name) + ", " + str(s->back) + ", " + quote(t->name) + ", " + line + "); else ";
                }
                return o + undefined(t) + ";\n";
            }
            case Stmt::Try: {
                std::string n = "$n" + str(++nextId), o = "{ const " + n + " = $x.frames.length;\ntry " + block(*s->body);
                if (s->elseBody) o += " catch ($e) {\n$e = $caught($e, " + n + ");\n" + block(*s->elseBody, {{s->slot, s->name, "$e"}}) + "\n}";
                if (s->finallyBody) o += " finally " + block(*s->finallyBody);
                return o + " }\n";
            }
            case Stmt::ClassDecl: {
                std::string k = "$k" + str(++nextId), o = "{ const " + k + " = $class(" + quote(s->name) + ", " + (s->expr ? expr(s->expr) : "null") + ", " + line + ");\n";
                for (FuncDef* m : s->methods) o += k + ".methods.set(" + quote(m->name) + ", " + function(m, k) + ");\n";
                return o + var(scopes.back(), s->slot, s->name).js + " = " + k + "; }\n";
            }
            case Stmt::Nop: return "";
        }
        return "";
    }
};
}

WebProgram compileWeb(const std::string& path) {
    if (!prelude().find("ARGS")) prelude().set("ARGS", Value::arr());
    Compiler c;
    c.load(path);
    c.compile();
    return std::move(c.out);
}

std::string webPage(const std::string& path, const std::string& script) {
    return "<!doctype html>\n<html><head><meta charset=\"utf-8\"><meta name=\"viewport\" content=\"width=device-width, initial-scale=1\"><title>" +
           htmlEscape(fs::path(path).stem().string()) + "</title></head><body>\n<noscript>JavaScript venam (this page needs JavaScript)</noscript>\n<script>\n" +
           script + "</script></body></html>\n";
}
