# Manglish Documentation

Documentation for the Manglish 2.0 language and its two compilers (the C++
implementation and the self-hosted Manglish-in-Manglish compiler).

## Start here

| Document | What it covers |
|---|---|
| [getting-started.md](getting-started.md) | Building the toolchain, running and compiling programs |
| [language-reference.md](language-reference.md) | Every keyword, operator, builtin, and syntax rule |
| [features.md](features.md) | Language features overview, with examples |
| [time-travel.md](time-travel.md) | Kaala Sanchari — time-travelling variables (the unique feature) |

## Compiler internals

The pipeline, one document per phase:

| Document | Phase |
|---|---|
| [architecture.md](architecture.md) | The big picture: interpreter, self-hosted compiler, bootstrap chain |
| [lexical-analysis.md](lexical-analysis.md) | Source text → token stream |
| [syntax-analysis.md](syntax-analysis.md) | Token stream → AST (grammar, parser design) |
| [semantic-analysis-runtime.md](semantic-analysis-runtime.md) | Values, scoping, dynamic checks, execution model |
| [code-generation.md](code-generation.md) | How the self-hosted compiler emits C++ |
| [optimization.md](optimization.md) | What is (and isn't) optimized, and how output gets fast |
| [self-hosting.md](self-hosting.md) | The bootstrap chain and how it was verified |

## Source map

| File | Role |
|---|---|
| `src/manglish.cpp` | Complete C++17 implementation (lexer, parser, runtime) |
| `selfhost/compiler.mang` | Manglish compiler written in Manglish, emits C++ |
| `selfhost/preamble.h` | Runtime library for generated C++ |
| `build.bat` | Builds `manglish.exe` |
| `mangc.bat` | `.mang` → native `.exe` via the self-hosted compiler |
| `examples/` | Sample programs |
| `apps/calculator.mang` | Kanakku Yanthram — a full calculator app written in Manglish |
| `apps/calculator_gui.mang` | The GUI version — a real window with buttons, still 100% Manglish logic |
