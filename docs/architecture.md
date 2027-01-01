# Architecture

Manglish has two implementations:

1. **The runtime** (`src/`): C++17, no third-party code. It runs the full
   language and is the reference.
2. **The self-hosted compiler** (`selfhost/compiler.mang`): written in
   Manglish, it translates a subset of the language to C++. See
   [self-hosting.md](self-hosting.md) and [code-generation.md](code-generation.md).

## From source to running program

```mermaid
graph LR
    A[app.mang] --> B[lexer.cpp<br/>tokens]
    B --> C[parser.cpp<br/>AST]
    C --> D[resolver.cpp<br/>names become slots]
    D --> E[interp.cpp<br/>runs the AST]
    E <--> F[lib_*.cpp<br/>http, db, json, ...]
```

| File | Job |
|---|---|
| `value.h` `value.cpp` | values, strings, hash tables, reference counting, cycle collector |
| `syntax.h` | tokens and AST |
| `lexer.cpp` `parser.cpp` | [lexing](lexical-analysis.md) and [parsing](syntax-analysis.md) |
| `resolver.cpp` | variable slots and history elision ([details](semantic-analysis-runtime.md)) |
| `interp.h` `interp.cpp` | evaluator, threads and the lock, errors, modules, prompt |
| `lib_core.cpp` | global functions; string, array and number methods |
| `lib_data.cpp` | `json` `math` `regex` `crypto` `time` |
| `lib_system.cpp` | `file` `os` `task` `test` |
| `lib_http.cpp` `lib_db.cpp` `lib_gui.cpp` | server and client, SQLite, Win32 windows |
| `main.cpp` | command line, test runner, standalone executables |

## No dependencies to install

The operating system already provides what a backend needs:

| | Windows | Linux / macOS |
|---|---|---|
| SQLite | `winsqlite3.dll` | `libsqlite3`, loaded at run time |
| HTTPS client | WinHTTP | `libcurl`, loaded at run time |

Loading at run time means no headers are needed to build, and programs that
use neither work without them.

## Concurrency

One interpreter lock protects all Manglish values. It is released only while a
builtin *blocks*: network, sleep, a child process, waiting for a task or a
slow password hash. So:

- Manglish code is never interrupted between two statements, which makes
  ordinary code safe without locks.
- The HTTP server gives each connection a thread. Reading the request and
  writing the response happen without the lock, so a slow client only holds up
  itself.
- CPU-bound Manglish code uses one core.

In C++ code, `LockReleased` marks a blocking region. Nothing inside it may
touch a `Value`.

## Standalone executables

`manglish build` copies its own executable and appends the sources of the
program and every module it imports, followed by a size and a marker. At
startup the runtime looks for that marker in its own file.
