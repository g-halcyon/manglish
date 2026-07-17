# Architecture

Manglish ships **two compilers for one language**:

1. **The C++ implementation** (`src/manglish.cpp`) — a complete lexer, parser,
   and tree-walking runtime in one C++17 file. This is the reference
   implementation and supports the full language.
2. **The self-hosted compiler** (`selfhost/compiler.mang`) — a lexer, parser,
   and C++ code generator *written in Manglish*, which runs on top of the C++
   implementation and compiles Manglish source to native code via MSVC.

## Pipeline overview

```mermaid
graph TD
    subgraph "Interpreted path (full language)"
        A[program.mang] --> B[Lexer<br/>src/manglish.cpp]
        B --> C[Parser -> AST]
        C --> D[Tree-walking runtime<br/>time-travel scopes, builtins]
        D --> E[Program output]
    end

    subgraph "Self-hosted native path (bootstrap subset)"
        A2[program.mang] --> F[compiler.mang<br/>written in Manglish,<br/>runs on manglish.exe]
        F --> G[Generated C++<br/>selfhost/gen.cpp]
        G --> H[MSVC cl /O2<br/>+ selfhost/preamble.h]
        H --> I[Native program.exe]
    end
```

## The C++ implementation (`src/manglish.cpp`)

One translation unit, organized top-to-bottom in pipeline order:

| Section | Key types | Job |
|---|---|---|
| Values | `Value`, `Array` | tagged union: number / string / bool / array (arrays are `shared_ptr`, so they behave reference-like) |
| Errors | `ManglishError` | all errors carry a line number and an `Ayyo!`-prefixed bilingual message |
| Lexer | `Lexer`, `Token`, `Tok` | text → token stream ([lexical-analysis.md](lexical-analysis.md)) |
| AST | `Expr`, `Stmt`, `Func`, `Program` | tree built by the parser |
| Parser | `Parser` | recursive descent ([syntax-analysis.md](syntax-analysis.md)) |
| Runtime | `Interp`, `Var`, `Scope` | executes the AST directly ([semantic-analysis-runtime.md](semantic-analysis-runtime.md)) |

Design choices worth knowing:

- **Tree-walking, not bytecode.** The AST is executed directly. Simple, easy to
  extend, fast enough for the compiler workload (compiling the test suite takes
  milliseconds). A bytecode VM is the natural next step if speed matters.
- **Time travel is the variable model.** A variable is not a slot — it is a
  history vector (`struct Var { std::vector<Value> hist; }`) whose last element
  is the current value. `pandu`/`orma`/`madakkuka` are O(1)/O(n)/O(1) reads and
  truncations of that vector. This is why the feature costs one `push_back` per
  assignment and nothing else.
- **Control flow via exceptions.** `thirichu`, `avasanipikkuka`, and
  `thodaruka` are implemented as C++ exceptions (`ReturnEx`, `BreakEx`,
  `ContinueEx`) caught at function-call and loop boundaries.
- **Functions are hoisted.** The parser collects all `cheyyuka` definitions
  into `Program::funcs` before the top-level statements run, so call-before-
  definition and mutual recursion work.

## The self-hosted compiler (`selfhost/compiler.mang`)

A ~450-line Manglish program with the same three-phase shape:

1. **Lexer** — walks the source string character by character (using string
   indexing and comparison), producing two parallel global arrays: `TT` (token
   types) and `TV` (token texts).
2. **Parser + code generator** — single-pass recursive descent. Expression
   functions *return C++ code strings*; statement functions *emit* lines into
   one of two output buffers (`FOUT` for functions, `MOUT` for main-level
   code). There is no explicit AST — codegen is syntax-directed.
3. **Assembly** — prototypes (for mutual recursion) + function bodies + a
   `main()` wrapping the top-level statements, written with `ezhuthuka`.

The generated C++ is type-free: every variable is an `MValue` (a small
number/string tagged union defined in `selfhost/preamble.h`), and every
operator becomes a runtime call (`m_add`, `m_lt`, …). This keeps the code
generator simple — it never needs type inference. Details in
[code-generation.md](code-generation.md).

## The bootstrap chain

```
C++ compiler (cl)  builds  manglish.exe          (stage 0: host)
manglish.exe       runs    compiler.mang          (stage 1: compiler in its own language)
compiler.mang      emits   C++  --cl-->  your.exe (stage 2: native output)
```

Stage 1 is the self-hosting claim: the compiler that produces native
executables is written in the language it compiles. Verification of the chain
is described in [self-hosting.md](self-hosting.md).

## Directory layout

```
d:\manglish
├── src\manglish.cpp        C++ implementation (single file)
├── manglish.exe            built interpreter
├── build.bat               builds manglish.exe with MSVC
├── mangc.bat               .mang -> C++ -> .exe pipeline driver
├── selfhost\
│   ├── compiler.mang       the Manglish-in-Manglish compiler
│   ├── preamble.h          runtime for generated C++
│   └── test_input.mang     bootstrap verification program
├── examples\               sample programs
└── docs\                   this documentation
```
