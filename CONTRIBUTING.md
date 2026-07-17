# Contributing to Manglish

Nanni (thanks) for your interest! Contributions of every size are welcome —
typo fixes, docs, example programs, new builtins, or compiler passes.

## Getting set up

1. Windows + [VS 2022 Build Tools](https://visualstudio.microsoft.com/downloads/)
   (C++ workload). If yours is not at the default path, edit the `VCVARS` line
   in `build.bat` and `mangc.bat`.
2. `build.bat` — builds `manglish.exe` from `src/manglish.cpp` (single file,
   no dependencies).
3. Sanity check: `manglish examples\timetravel.mang`

## Testing your changes

There is no formal test harness yet (contributing one is very welcome!). The
current checklist before opening a PR:

```bat
manglish examples\hello.mang
manglish examples\fibonacci.mang
manglish examples\timetravel.mang
manglish examples\arrays_strings.mang

:: the bootstrap check — interpreter and self-hosted-compiled output must match
manglish selfhost\test_input.mang > a.txt
mangc selfhost\test_input.mang t.exe && t.exe > b.txt
fc a.txt b.txt
```

If you touch the GUI builtins, also run `apps\calculator_gui.mang` and
`apps\greeter_gui.mang` and click around.

## Where things live

- `src/manglish.cpp` — lexer, parser, runtime, builtins (in pipeline order;
  see [docs/architecture.md](docs/architecture.md))
- `selfhost/compiler.mang` — the Manglish-in-Manglish compiler
- `docs/` — one document per compiler phase; please update the relevant one
  when behaviour changes

## Good first contributions

Ordered roughly by impact (details in [docs/optimization.md](docs/optimization.md)
and [docs/self-hosting.md](docs/self-hosting.md)):

1. **A real test harness** — a script that runs every example and diffs
   expected output.
2. **Self-hosted compiler gaps** — arrays, file I/O, `ARGS`, and short-circuit
   `&&`/`||` in generated C++. Finishing these unlocks the fixed-point
   milestone: `compiler.mang` compiling itself.
3. **History elision pass** — skip history tracking for variables that never
   use `pandu`/`orma`/`madakkuka`.
4. **New builtins** — `marakkuka x` (forget history), `janala_canvas`
   (drawing), checkboxes/dropdowns, math functions.
5. **Constant folding** in the parser.
6. **Docs & examples** — especially Malayalam-first tutorials.

## Conventions

- Language keywords and builtin names are Malayalam (romanized); error
  messages are bilingual: `Ayyo! <Malayalam> (<English>)`.
- The C++ stays single-file and dependency-free until there's a strong reason
  not to.
- New language features need: implementation, an example program, and a
  section in the appropriate `docs/` page.

## Reporting bugs

Open an issue with the `.mang` source that reproduces it and the full `Ayyo!`
message. Compiler-on-compiler bugs (self-host path) are the most interesting
kind — include the generated C++ if you can.
