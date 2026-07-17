# Self-Hosting

"Self-hosted" means the compiler that turns Manglish into native code is
**written in Manglish**. This page explains the bootstrap chain, how it was
verified, and the path to full self-compilation.

## The chicken-and-egg problem

A compiler written in language X needs something that already runs X. Every
self-hosted language (C, Rust, Go, …) solves this with a **bootstrap chain**:
a host implementation in another language runs the first self-hosted compiler.
Manglish's chain:

| Stage | Artifact | Written in | Runs on |
|---|---|---|---|
| 0 | `manglish.exe` | C++17 | Windows (built by MSVC) |
| 1 | `selfhost/compiler.mang` | **Manglish** | `manglish.exe` |
| 2 | `selfhost/gen.cpp` → `your.exe` | C++ (generated) | native, via MSVC |

Stage 1 is the self-hosting claim: a real lexer, parser, and code generator in
the language itself (~450 lines of Manglish). Interesting implementation
details of writing a compiler *in* Manglish:

- The token stream lives in two global arrays (`TT`/`TV`) that lexer functions
  mutate via `koottuka` — exploiting Manglish's write-through-to-global
  scoping instead of return values.
- The parser threads its cursor `POS` and output buffers `FOUT`/`MOUT`/`PROTO`
  through globals the same way.
- Expression parsing returns generated C++ fragments as strings — the
  "AST" is the output program itself.

## Verification

The chain is only meaningful if both implementations agree. The check, kept in
the repo:

1. Run `selfhost/test_input.mang` (recursion, loops, conditionals, strings,
   modulo, builtins) directly on the interpreter → capture output.
2. Compile the same file with the self-hosted compiler
   (`manglish.exe selfhost\compiler.mang selfhost\test_input.mang selfhost\out.cpp`),
   build with `cl`, run the native exe → capture output.
3. Diff. Result: **byte-identical output** on both paths.

Re-run the check any time with:

```bat
manglish selfhost\test_input.mang > a.txt
mangc selfhost\test_input.mang t.exe && t.exe > b.txt
fc a.txt b.txt
```

This also pins down subtle contracts, e.g. number formatting (`5` not `5.0`)
is implemented identically in `src/manglish.cpp` and `selfhost/preamble.h`.

## What full self-compilation would take

The classic milestone beyond this is `compiler.mang` compiling **itself**
(stage-2 compiler compiling stage-1 source, then comparing stage-2 and stage-3
outputs — the "fixed point" test GCC uses). The current subset can't yet,
because `compiler.mang` uses features it doesn't compile:

1. **Arrays** — token streams (`TT`/`TV`) and declared-name lists need
   `shreni`, indexing, and `koottuka` in generated C++ (add a vector payload
   to `MValue`).
2. **File I/O** — `vayikkuka`/`ezhuthuka` in the preamble (straightforward).
3. **`ARGS`** — pass `argc/argv` into generated `main`.
4. **Short-circuit `&&`/`||`** — the self-hosted lexer relies on
   `i < n && SRC[i] == …` guards; generated code must not evaluate the right
   side when the left fails. Emit `?:` C++ instead of `m_and` calls.

All four are preamble/codegen work — no new parsing. That is the designed next
step for this project.

## Historical note

The bootstrap surfaced two real bugs, both worth reading as case studies:
a missing `\r` escape in the host lexer
([lexical-analysis.md](lexical-analysis.md#a-war-story-why-r-matters)) and
operator matching against string-literal *content* in the self-hosted parser
([syntax-analysis.md](syntax-analysis.md#the-self-hosted-parser)). Both were
invisible to ordinary programs and fatal to the compiler-compiling-compiler
case — which is precisely why self-hosting is the strongest test a language
implementation can run on itself.
