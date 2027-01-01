# Architecture

Manglish has three implementations:

1. **The runtime** (`src/`): C++17, no third-party code. It runs the full
   language and is the reference.
2. **The browser version** (`src/web.cpp`): translates the same resolved AST to
   JavaScript. See [below](#in-the-browser).
3. **The self-hosted compiler** (`selfhost/compiler.mang`): written in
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
| `net.h` `lib_socket.cpp` | waiting for connections, worker threads, WebSockets |
| `lib_http.cpp` `lib_db.cpp` `lib_gui.cpp` | server and client, SQLite, Win32 windows |
| `lib_html.cpp` | the `html` module |
| `web.cpp` `web_runtime.cpp` | compiler to JavaScript, and the library it needs in the browser |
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
- A few *watcher* threads (`lib_socket.cpp`) wait for all connections together, so
  an idle one needs no thread. When a request has arrived, a pooled thread reads
  the rest, runs the handler and writes the answer. Only the handler holds the
  lock, so a slow client only holds up itself.
- Handlers of WebSocket messages take turns on one thread. When one of them
  blocks, another thread carries on with the rest.
- CPU-bound Manglish code uses one core.

In C++ code, `LockReleased` marks a blocking region. Nothing inside it may
touch a `Value`.

## In the browser

`web.cpp` turns every variable slot into a JavaScript variable and every function
into a JavaScript function, so the browser's own compiler makes it fast.

- **Waiting.** JavaScript cannot block. A function that may reach `http.get`,
  `task.sleep` or another waiting call becomes a generator, which pauses there and
  lets the page go on. The compiler finds these functions by compiling
  repeatedly until no new ones turn up. All others stay plain functions.
- **Strings** hold UTF-8 bytes, one per JavaScript character, so lengths and
  positions are the same as in the interpreter. They are converted where they
  meet the browser.
- **Drawing.** `page.show` compares the new elements with those on the page and
  changes only what differs.

`tests/web_test.mang` runs the same programs in both versions and compares what
they print, then tests a page in a real browser.

## Standalone executables

`manglish build` copies its own executable and appends the sources of the
program, every module it imports and its pages, followed by a size and a marker. At
startup the runtime looks for that marker in its own file.
