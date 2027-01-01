// ============================================================================
//  Manglish 3 — tokens, AST, and the front end's entry point
//
//  source text --(lexer.cpp)--> tokens --(parser.cpp)--> AST --(resolver.cpp)-->
//  AST whose variable references are slot numbers instead of names.
//
//  AST nodes live for the whole run (closures keep pointing at them), so they
//  are plain pointers that are never freed.
// ============================================================================
#pragma once
#include "value.h"

enum class Tok { Num, Str, Template, Ident, Kw, Op, LParen, RParen, LBrace, RBrace, LBracket, RBracket, Comma, Newline, Eof };

struct TemplatePart { bool isExpr; std::string text; int line; };

struct Token {
    Tok type;
    std::string text;
    double num = 0;
    int line = 1;
    std::vector<TemplatePart> parts;          // for Template: "Hi ${name}"
};

std::vector<Token> lex(const std::string& src, int firstLine = 1);

// ---------------------------------------------------------------------------
struct SlotInfo {
    bool tracked = false;                     // pandu/orma/madakkuka is used on it
    bool isConst = false;                     // declared with sthiram
};

// Where a name may live. Manglish decides at run time whether `ithu x` updates
// an outer variable or creates a local one, so a reference can have several
// candidates; the first one that has been assigned wins.
struct Cand {
    int hops, slot;
    SlotInfo* info;
    bool isFunc;                              // slot of a `cheyyuka name()` declaration
    bool isHome;                              // where `ithu` creates the variable
};

enum class Op : uint8_t { Add, Sub, Mul, Div, Mod, Eq, Ne, Lt, Gt, Le, Ge, And, Or, Coalesce, Neg, Not };

struct Stmt; struct FuncDef;

struct Expr {
    enum Kind : uint8_t {
        Const, Var, Bin, Un, Ternary, Call, Method, Index, Member, ArrayLit, MapLit,
        Template, Lambda, Pandu, Orma, Import
    } kind;
    Op op = Op::Add;
    bool optional = false;                    // a?.b
    bool hasPrelude = false;                  // name is also a builtin
    int line = 1;
    int back = 1;                             // pandu x 3
    Expr *a = nullptr, *b = nullptr, *c = nullptr;
    std::vector<Expr*> args;
    std::vector<Expr*> keys;                  // MapLit keys (null = spread: ...m)
    std::string name;
    Ref<Str> key;                             // interned member name
    Value val;                                // constant / builtin value
    Cand* cands = nullptr; int ncands = 0;
    FuncDef* fn = nullptr;
    const void* cache[3] = {};                // builtin method lookups (str/arr/num)
    Expr(Kind k, int l) : kind(k), line(l) {}
};

struct Block {
    std::vector<Stmt*> stmts;
    bool hasLambda = false;
    bool ownEnv = false;                      // needs a fresh Env each time it runs
    int nslots = 0;                           // slots in that Env
    int clearFrom = 0, clearN = 0;            // else: block variables inside the current Env
    std::vector<std::pair<int, FuncDef*>> hoisted;   // local functions, ready on entry
};

enum class Decl : uint8_t { Ithu, New, Const, Bare };   // ithu / puthiya / sthiram / x = ...

struct Stmt {
    enum Kind : uint8_t {
        Assign, Print, If, While, ForEach, Return, Break, Continue, ExprStmt, Rewind,
        Try, Throw, ClassDecl, Nop
    } kind;
    Decl decl = Decl::Ithu;
    bool compound = false;                    // += and friends
    Op op = Op::Add;
    int line = 1;
    int back = 1;                             // madakkuka x 2
    Expr *target = nullptr, *expr = nullptr;
    Block *body = nullptr, *elseBody = nullptr, *finallyBody = nullptr;
    std::string name, name2;                  // loop / catch variables, class name
    int slot = -1, slot2 = -1;                // their slots
    std::vector<FuncDef*> methods;
    Stmt(Kind k, int l) : kind(k), line(l) {}
};

struct Param { std::string name; Expr* dflt = nullptr; SlotInfo* info = nullptr; };

struct FuncDef {
    std::string name;
    std::string file;
    std::vector<Param> params;
    bool rest = false;                        // last parameter collects the remainder
    bool isMethod = false;
    bool simple = false;                      // no defaults, no rest
    int required = 0;
    int firstParam = 0;                       // methods: slot 0 = njan, slot 1 = amma
    int nslots = 0;
    int line = 1;
    Block* body = nullptr;
};

// The persistent top-level scope of one file (or of a REPL session).
struct ModuleScope {
    std::unordered_map<std::string, int> names;
    std::vector<SlotInfo*> infos;
    bool trackAll = false;                    // REPL: history is always available
};

FuncDef* parseProgram(const std::string& src, const std::string& file);
// Returns "line: name" problems for names that can never be defined.
std::vector<std::pair<int, std::string>> resolveProgram(FuncDef* prog, ModuleScope& scope, Table& prelude);
