# Contributing to Manglish

Nanni (thanks) for your interest! Contributions of every size are welcome —
typo fixes, docs, example programs, new builtins, or compiler passes.

## Getting set up

Build with `build.bat` (Windows, Visual Studio Build Tools) or `./build.sh`
(Linux and macOS, any C++17 compiler). There are no other dependencies.

## Testing your changes

```sh
manglish test .
```

This runs the language, library, HTTP, WebSocket, browser, example and app tests. They are
written in Manglish; add yours next to them in `tests/`. On Windows, also check
the self-hosted compiler:

```bat
manglish selfhost\test_input.mang > a.txt
mangc selfhost\test_input.mang t.exe && t.exe > b.txt
fc a.txt b.txt
```

The browser tests need Node.js and Chrome, Chromium or Edge (set `BROWSER_PATH`
if yours is not found) and are skipped without them.

CI does all of this on Windows, Linux and macOS, plus a run with the address
and undefined-behaviour sanitizers. If you touch the GUI builtins, run
`apps\calculator_gui.mang` and `apps\greeter_gui.mang` and click around, since
CI cannot.

## Where things live

[docs/architecture.md](docs/architecture.md) has the source map. Please update
the matching page in `docs/` when behaviour changes.

The language has two runtimes that must agree: `src/interp.cpp` with `lib_*.cpp`,
and `src/web.cpp` with `web_runtime.cpp` for the browser. Change both together,
and add a case to `tests/web/same.mang`, which has to print the same in both.

## Good first contributions

1. **Self-hosted compiler gaps**: arrays, file I/O and `ARGS`. Finishing them
   lets `compiler.mang` compile itself.
2. **`marakkuka x`**: forget a variable's history.
3. **Library**: `wss://` in `http.socket`, streaming responses, a PostgreSQL client, CSV.
4. **GUI**: `janala_canvas`, checkboxes, dropdowns, a Linux/macOS backend.
5. **Editor support**: syntax highlighting for VS Code.
6. **Docs and examples**, especially Malayalam-first tutorials.

## Conventions

- Keywords and the original builtins are romanized Malayalam. Library modules
  use short English technical terms (`json.parse`, `http.get`).
- Error messages are bilingual: `<Malayalam> (<English>)`. The `Ayyo!` and the
  line number are added automatically.
- No third-party code. Use what the operating system provides.
- In C++, never touch a `Value` inside a `LockReleased` region.
- New language features need an implementation, a test and documentation.

## Reporting bugs

Open an issue with the `.mang` source that reproduces it and the full `Ayyo!`
message. Compiler-on-compiler bugs (self-host path) are the most interesting
kind — include the generated C++ if you can.
