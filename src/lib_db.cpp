// ============================================================================
//  db module: SQLite.
//
//  The library is loaded at run time (winsqlite3.dll ships with Windows 10+,
//  libsqlite3 with practically every Linux and macOS), so nothing is vendored
//  and nothing extra is needed to build.
// ============================================================================
#include "interp.h"
#include <cmath>
#include <thread>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#define SQLITE_CALL __stdcall
#else
#include <dlfcn.h>
#define SQLITE_CALL
#endif

static Value S(std::string s) { return Value::str(std::move(s)); }
static Value N(double d) { return Value::num(d); }

struct sqlite3; struct sqlite3_stmt;
namespace {
struct Api {
    int (SQLITE_CALL *open_v2)(const char*, sqlite3**, int, const char*);
    int (SQLITE_CALL *close_v2)(sqlite3*);
    const char* (SQLITE_CALL *errmsg)(sqlite3*);
    int (SQLITE_CALL *prepare_v2)(sqlite3*, const char*, int, sqlite3_stmt**, const char**);
    int (SQLITE_CALL *step)(sqlite3_stmt*);
    int (SQLITE_CALL *finalize)(sqlite3_stmt*);
    int (SQLITE_CALL *bind_null)(sqlite3_stmt*, int);
    int (SQLITE_CALL *bind_double)(sqlite3_stmt*, int, double);
    int (SQLITE_CALL *bind_int64)(sqlite3_stmt*, int, long long);
    int (SQLITE_CALL *bind_text)(sqlite3_stmt*, int, const char*, int, void (*)(void*));
    int (SQLITE_CALL *bind_parameter_count)(sqlite3_stmt*);
    const char* (SQLITE_CALL *bind_parameter_name)(sqlite3_stmt*, int);
    int (SQLITE_CALL *column_count)(sqlite3_stmt*);
    const char* (SQLITE_CALL *column_name)(sqlite3_stmt*, int);
    int (SQLITE_CALL *column_type)(sqlite3_stmt*, int);
    double (SQLITE_CALL *column_double)(sqlite3_stmt*, int);
    const void* (SQLITE_CALL *column_blob)(sqlite3_stmt*, int);
    int (SQLITE_CALL *column_bytes)(sqlite3_stmt*, int);
    int (SQLITE_CALL *changes)(sqlite3*);
    long long (SQLITE_CALL *last_insert_rowid)(sqlite3*);
    int (SQLITE_CALL *busy_timeout)(sqlite3*, int);
    int (SQLITE_CALL *get_autocommit)(sqlite3*);
    bool ok = false;

    Api() {
#ifdef _WIN32
        HMODULE h = LoadLibraryExA("winsqlite3.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        auto sym = [&](const char* n) { return (void*)GetProcAddress(h, n); };
#else
        void* h = nullptr;
        for (const char* n : {"libsqlite3.so.0", "libsqlite3.so", "libsqlite3.dylib", "/usr/lib/libsqlite3.dylib"})
            if ((h = dlopen(n, RTLD_NOW))) break;
        auto sym = [&](const char* n) { return dlsym(h, n); };
#endif
        if (!h) return;
        ok = true;
        auto get = [&](auto& f, const char* n) {
            f = reinterpret_cast<std::decay_t<decltype(f)>>(sym((std::string("sqlite3_") + n).c_str()));
            if (!f) ok = false;
        };
#define GET(x) get(x, #x)
        GET(open_v2); GET(close_v2); GET(errmsg); GET(prepare_v2); GET(step); GET(finalize); GET(bind_null); GET(bind_double);
        GET(bind_int64); GET(bind_text); GET(bind_parameter_count); GET(bind_parameter_name); GET(column_count); GET(column_name);
        GET(column_type); GET(column_double); GET(column_blob); GET(column_bytes); GET(changes); GET(last_insert_rowid);
        GET(busy_timeout); GET(get_autocommit);
#undef GET
    }
};
Api& api() {
    static Api* a = new Api();
    if (!a->ok) fail("SQLite kandilla (SQLite library not found; on Linux install libsqlite3-0)");
    return *a;
}
enum { ROW = 100, DONE = 101, C_INT = 1, C_FLOAT = 2, C_NULL = 5 };

struct Database {
    sqlite3* h = nullptr;
    std::thread::id txOwner;                                  // thread inside transaction()
    bool inTx = false;
    ~Database() { if (h) api().close_v2(h); }
};
struct Statement {
    sqlite3_stmt* s = nullptr;
    ~Statement() { if (s) api().finalize(s); }
};
Class* gDbClass;

Database& dbOf(Args& a) {
    auto* d = static_cast<Database*>(a.self.asInst()->native.get());
    if (!d->h) fail("database adachu kazhinju (database is closed)");
    // Another request's transaction may be paused on I/O; do not join it.
    if (d->inTx && d->txOwner != std::this_thread::get_id()) {
        waitUntil([&] { return !d->inTx; });
        if (!d->h) fail("database adachu kazhinju (database is closed)");
    }
    return *d;
}
[[noreturn]] void dbFail(Database& d, const std::string& sql) {
    std::string q = sql.size() > 120 ? sql.substr(0, 120) + "..." : sql;
    fail("database: " + std::string(api().errmsg(d.h)) + " — " + q);
}

void bindOne(Database& d, sqlite3_stmt* st, int i, const Value& v, const std::string& sql) {
    Api& q = api();
    int rc;
    switch (v.t) {
        case T::Undef: case T::Nil: rc = q.bind_null(st, i); break;
        case T::Bool: rc = q.bind_int64(st, i, v.b ? 1 : 0); break;
        case T::Num:
            if (v.n == std::floor(v.n) && std::fabs(v.n) < 9007199254740993.0) rc = q.bind_int64(st, i, (long long)v.n);
            else rc = q.bind_double(st, i, v.n);
            break;
        case T::Str: rc = q.bind_text(st, i, v.s().data(), (int)v.s().size(), (void (*)(void*))-1); break;   // -1: SQLite copies it
        default: fail("database-il " + typeName(v) + " vekkaan pattilla; json.stringify upayogikku (store this as text with json.stringify)");
    }
    if (rc) dbFail(d, sql);
}
void bindAll(Database& d, sqlite3_stmt* st, const Value& params, const std::string& sql) {
    Api& q = api();
    int want = q.bind_parameter_count(st);
    if (params.isMap()) {                                     // :name parameters
        for (int i = 1; i <= want; ++i) {
            const char* nm = q.bind_parameter_name(st, i);
            Value* v = nm ? params.asMap()->m.find(std::string_view(nm + 1)) : nullptr;
            if (!v) fail("SQL parameter '" + std::string(nm ? nm : "?") + "' kittiyilla (missing parameter)");
            bindOne(d, st, i, *v, sql);
        }
        return;
    }
    if (!params.isNil() && !params.isArr()) fail("SQL parameters array allenkil map aayirikkanam (parameters must be an array or a map)");
    size_t got = params.isArr() ? params.asArr()->v.size() : 0;
    if ((int)got != want) fail("SQL-il " + std::to_string(want) + " parameters venam, kittiyathu " + std::to_string(got) + " (wrong number of parameters)");
    for (int i = 0; i < want; ++i) bindOne(d, st, i + 1, params.asArr()->v[(size_t)i], sql);
}

// Runs every statement in `sql`; rows of the last one are returned.
Value execute(Database& d, const std::string& sql, const Value& params, bool rows, bool one) {
    Api& q = api();
    Value out = Value::arr();
    const char *p = sql.c_str(), *end = p + sql.size();
    bool first = true;
    while (p < end) {
        Statement st;
        const char* tail = nullptr;
        if (q.prepare_v2(d.h, p, (int)(end - p), &st.s, &tail)) dbFail(d, sql);
        p = tail;
        if (!st.s) continue;                                  // whitespace or a comment
        if (!first && !params.isNil()) fail("parameters ulla SQL-il oru statement mathram (only one statement is allowed with parameters)");
        first = false;
        bindAll(d, st.s, params, sql);
        out.asArr()->v.clear();
        int cols = q.column_count(st.s), rc;
        std::vector<Ref<Str>> names;
        for (int i = 0; i < cols; ++i) names.push_back(Ref<Str>(new Str(q.column_name(st.s, i))));
        while ((rc = q.step(st.s)) == ROW) {
            if (!rows) continue;
            Value r = Value::map();
            for (int i = 0; i < cols; ++i) {
                Value v;
                int t = q.column_type(st.s, i);
                if (t == C_INT || t == C_FLOAT) v = N(q.column_double(st.s, i));
                else if (t != C_NULL) {
                    const void* data = q.column_blob(st.s, i);
                    int n = q.column_bytes(st.s, i);
                    v = S(data ? std::string((const char*)data, (size_t)n) : "");
                }
                r.asMap()->m.set(names[(size_t)i], v);
            }
            out.asArr()->v.push_back(r);
            if (one) return out;
        }
        if (rc != DONE) dbFail(d, sql);
    }
    return out;
}
}

void initDb() {
    gDbClass = nativeClass("Database", {
        {"run", 1, 2, [](Args& a) {                           // INSERT / UPDATE / DELETE / CREATE ...
            Database& d = dbOf(a);
            execute(d, a.str(0), a.any(1), false, false);
            Value r = Value::map();
            r.asMap()->m.set("changes", N(api().changes(d.h)));
            r.asMap()->m.set("lastId", N((double)api().last_insert_rowid(d.h)));
            return r;
        }},
        {"query", 1, 2, [](Args& a) { return execute(dbOf(a), a.str(0), a.any(1), true, false); }},
        {"one", 1, 2, [](Args& a) {                           // first row, or illa
            Value r = execute(dbOf(a), a.str(0), a.any(1), true, true);
            return r.asArr()->v.empty() ? Value() : r.asArr()->v[0];
        }},
        {"transaction", 1, 1, [](Args& a) {                   // commit on return, roll back on error
            Database& d = dbOf(a);
            if (d.inTx) fail("transaction-inte ullil transaction pattilla (transactions cannot be nested)");
            Value fn = a.fn(0), self = a.self;
            execute(d, "BEGIN IMMEDIATE", Value(), false, false);
            d.inTx = true;
            d.txOwner = std::this_thread::get_id();
            struct End { Database& d; ~End() { d.inTx = false; notifyAll(); } } end{d};
            try {
                Value r = callValue(fn, {});
                execute(d, "COMMIT", Value(), false, false);
                return r;
            } catch (...) {
                if (d.h && !api().get_autocommit(d.h)) { try { execute(d, "ROLLBACK", Value(), false, false); } catch (ScriptError&) {} }
                throw;
            }
        }},
        {"close", 0, 0, [](Args& a) {
            Database& d = dbOf(a);
            if (d.inTx) fail("transaction-inte ullil close pattilla (cannot close inside a transaction)");
            api().close_v2(d.h);
            d.h = nullptr;
            return Value();
        }},
    });
    ModuleBuilder("db").fn("open", 1, 1, [](Args& a) {        // a file path, or ":memory:"
        auto d = std::make_shared<Database>();
        const int READWRITE = 2, CREATE = 4, FULLMUTEX = 0x10000;
        if (api().open_v2(a.str(0).c_str(), &d->h, READWRITE | CREATE | FULLMUTEX, nullptr))
            fail("'" + a.str(0) + "' database thurakkan pattilla (cannot open database): " + (d->h ? api().errmsg(d->h) : "no memory"));
        api().busy_timeout(d->h, 5000);
        execute(*d, "PRAGMA foreign_keys = ON", Value(), false, false);
        Ref<Inst> i(new Inst(gDbClass));
        i->native = d;
        return Value(static_cast<Obj*>(i.p));
    });
}
