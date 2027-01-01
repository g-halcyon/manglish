// ============================================================================
//  Resolver: turns variable names into (hops, slot) pairs.
//
//  It also performs history elision: only variables that are actually used with
//  pandu / orma / madakkuka are marked `tracked`, so everything else is a plain
//  slot and long-running programs do not accumulate history.
// ============================================================================
#include "syntax.h"
#include "interp.h"
#include <algorithm>

namespace {
struct Frame { int n = 0; };                  // one Env at run time

struct Scope {
    Scope* parent;
    Frame* frame;
    bool isFunc;
    std::unordered_map<std::string, int>* names;
    std::unordered_map<std::string, int> own;
    std::unordered_map<int, SlotInfo*> infos;
    Scope(Scope* p, Frame* f, bool fn) : parent(p), frame(f), isFunc(fn), names(&own) {}
};

class Resolver {
public:
    Resolver(ModuleScope& m, Table& pre) : module(m), prelude(pre) {}
    std::vector<std::pair<int, std::string>> problems;

    void program(FuncDef* f) {
        Frame frame;
        frame.n = (int)module.infos.size();
        Scope sc(nullptr, &frame, true);
        sc.names = &module.names;
        for (size_t i = 0; i < module.infos.size(); ++i) sc.infos[(int)i] = module.infos[i];
        scope = &sc;
        declareBlockNames(*f->body);
        collectIthu(*f->body);
        statements(*f->body);
        for (int i = (int)module.infos.size(); i < frame.n; ++i) {
            SlotInfo* si = sc.infos.count(i) ? sc.infos[i] : new SlotInfo();
            if (module.trackAll) si->tracked = true;
            module.infos.push_back(si);
        }
        f->nslots = frame.n;
        scope = nullptr;
    }

private:
    ModuleScope& module;
    Table& prelude;
    Scope* scope = nullptr;

    int declare(const std::string& name) {
        auto it = scope->names->find(name);
        if (it != scope->names->end()) return it->second;
        int slot = scope->frame->n++;
        (*scope->names)[name] = slot;
        scope->infos[slot] = new SlotInfo();
        return slot;
    }

    // Names whose home is this block: puthiya, sthiram, classes, local functions.
    void declareBlockNames(Block& b) {
        for (Stmt* s : b.stmts) {
            if (s->kind == Stmt::Assign && (s->decl == Decl::New || s->decl == Decl::Const)) {
                int slot = declare(s->target->name);
                if (s->decl == Decl::Const) scope->infos[slot]->isConst = true;
            } else if (s->kind == Stmt::ClassDecl) s->slot = declare(s->name);
            else if (s->kind == Stmt::Nop && !s->methods.empty())
                b.hoisted.push_back({declare(s->name + "()"), s->methods[0]});
        }
    }
    bool declaresNames(const Block& b) {
        for (Stmt* s : b.stmts)
            if ((s->kind == Stmt::Assign && (s->decl == Decl::New || s->decl == Decl::Const)) ||
                s->kind == Stmt::ClassDecl || (s->kind == Stmt::Nop && !s->methods.empty())) return true;
        return false;
    }

    // `ithu x` belongs to the whole function, however deeply it is nested.
    void collectIthu(Block& b) {
        for (Stmt* s : b.stmts) {
            if (s->kind == Stmt::Assign && s->decl == Decl::Ithu && s->target->kind == Expr::Var) declare(s->target->name);
            if (s->body) collectIthu(*s->body);
            if (s->elseBody) collectIthu(*s->elseBody);
            if (s->finallyBody) collectIthu(*s->finallyBody);
        }
    }

    void lookup(Expr* e, bool assigning = false) {
        std::vector<Cand> found;
        int hops = 0;
        bool homeSeen = false;
        for (Scope* s = scope; s; s = s->parent) {
            auto add = [&](const std::string& nm, bool isFunc) {
                auto it = s->names->find(nm);
                if (it == s->names->end()) return;
                bool home = s->isFunc && !homeSeen && !isFunc;
                found.push_back({hops, it->second, s->infos[it->second], isFunc, home});
            };
            add(e->name, false);
            if (!assigning) add(e->name + "()", true);
            if (s->isFunc) homeSeen = true;
            if (s->parent && s->parent->frame != s->frame) ++hops;
        }
        e->ncands = (int)found.size();
        e->cands = new Cand[found.size() + 1];
        std::copy(found.begin(), found.end(), e->cands);
        if (Value* v = prelude.find(e->name)) { e->val = *v; e->hasPrelude = true; }
        if (!e->ncands && (!e->hasPrelude || assigning)) problems.push_back({e->line, e->name});
    }
    void track(Expr* e) { for (int i = 0; i < e->ncands; ++i) e->cands[i].info->tracked = true; }

    // ---------------- blocks and functions ----------------
    void block(Block& b, std::initializer_list<std::pair<std::string, int*>> extra = {}) {
        bool any = declaresNames(b);
        for (auto& x : extra) if (!x.first.empty()) any = true;
        if (!any) { statements(b); return; }
        Frame own;
        b.ownEnv = b.hasLambda;
        Scope sc(scope, b.ownEnv ? &own : scope->frame, false);
        scope = &sc;
        b.clearFrom = sc.frame->n;
        for (auto& x : extra) if (!x.first.empty()) *x.second = declare(x.first);
        declareBlockNames(b);
        b.clearN = sc.frame->n - b.clearFrom;
        statements(b);
        b.nslots = own.n;
        scope = sc.parent;
    }

    void function(FuncDef* f) {
        Frame frame;
        Scope sc(scope, &frame, true);
        scope = &sc;
        if (f->isMethod) { declare("njan"); declare("amma"); }
        for (auto& p : f->params) { int s = declare(p.name); p.info = sc.infos[s]; }
        declareBlockNames(*f->body);
        collectIthu(*f->body);
        for (auto& p : f->params) if (p.dflt) expr(p.dflt);
        statements(*f->body);
        f->nslots = frame.n;
        scope = sc.parent;
    }

    void statements(Block& b) { for (Stmt* s : b.stmts) statement(s); }

    void statement(Stmt* s) {
        switch (s->kind) {
            case Stmt::Assign:
                expr(s->expr);
                if (s->target->kind != Expr::Var) { expr(s->target); break; }
                lookup(s->target, true);
                if (s->decl == Decl::New || s->decl == Decl::Const) s->target->ncands = 1;   // always the innermost
                break;
            case Stmt::If: expr(s->expr); block(*s->body); if (s->elseBody) block(*s->elseBody); break;
            case Stmt::While: expr(s->expr); block(*s->body); break;
            case Stmt::ForEach: expr(s->expr); block(*s->body, {{s->name, &s->slot}, {s->name2, &s->slot2}}); break;
            case Stmt::Rewind: lookup(s->target, true); track(s->target); break;
            case Stmt::Try:
                block(*s->body);
                if (s->elseBody) block(*s->elseBody, {{s->name, &s->slot}});
                if (s->finallyBody) block(*s->finallyBody);
                break;
            case Stmt::ClassDecl:
                if (s->expr) expr(s->expr);
                for (FuncDef* m : s->methods) function(m);
                break;
            case Stmt::Nop: for (FuncDef* m : s->methods) function(m); break;
            default: if (s->expr) expr(s->expr); break;
        }
    }

    void expr(Expr* e) {
        switch (e->kind) {
            case Expr::Const: case Expr::Import: return;
            case Expr::Var: lookup(e); return;
            case Expr::Pandu: case Expr::Orma: lookup(e, true); track(e); return;
            case Expr::Lambda: function(e->fn); return;
            default: break;
        }
        if (e->a) expr(e->a);
        if (e->b) expr(e->b);
        if (e->c) expr(e->c);
        for (Expr* k : e->keys) if (k) expr(k);
        for (Expr* x : e->args) expr(x);
    }
};
}

std::vector<std::pair<int, std::string>> resolveProgram(FuncDef* prog, ModuleScope& scope, Table& prelude) {
    Resolver r(scope, prelude);
    r.program(prog);
    return std::move(r.problems);
}
