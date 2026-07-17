# Manglish 🌴

**A Malayalam-flavoured programming language with time-travelling variables,
implemented in C++17, with a self-hosted compiler written in Manglish itself.**

```mang
cheyyuka fibonacci(n) {
    engil (n < 2) { thirichu n }
    thirichu fibonacci(n - 1) + fibonacci(n - 2)
}

ithu x = fibonacci(10)
ithu x = x * 2
kanikkuka "Ippol: " + x            // 110
kanikkuka "Pandu: " + pandu x      // 55  — every variable remembers its past
```

Manglish keywords follow Malayalam words — `ithu` ("this") declares, `kanikkuka`
("show") prints, `engil` ("if") branches, `vare` ("until") loops — so programs
read naturally to Malayalam speakers. Even the error messages are bilingual:
`Ayyo! poojyam kondu harikkaruth (division by zero)`.

## ✨ What makes it different

**Kaala Sanchari — time-travelling variables.** Every variable automatically
remembers its entire assignment history, with first-class syntax to use it:

| | |
|---|---|
| `pandu x` / `pandu x 3` | the value x had 1 / 3 assignments ago |
| `orma x` | x's full timeline as an array |
| `madakkuka x 2` | rewind x by two assignments — real undo, built into the language |

Deltas without temp variables, undo logic for free, debugging by printing a
variable's whole life. No mainstream language has this as a built-in.
[Read more →](docs/time-travel.md)

**Self-hosted.** The compiler that produces native Windows executables is
written in Manglish ([selfhost/compiler.mang](selfhost/compiler.mang)) and
verified to produce byte-identical output to the C++ reference interpreter.
[How the bootstrap works →](docs/self-hosting.md)

**Real apps, including GUI.** The `janala_*` builtins give any Manglish program
windows, buttons, and text inputs — see the bundled
[GUI calculator](apps/calculator_gui.mang) and [greeter app](apps/greeter_gui.mang).

## 🚀 Quick start

Requirements: Windows, [Visual Studio 2022 Build Tools](https://visualstudio.microsoft.com/downloads/)
(C++ workload).

```bat
git clone https://github.com/g-halcyon/manglish.git
cd manglish
build.bat                                :: build the interpreter (manglish.exe)

manglish examples\hello.mang             :: run a program
manglish examples\timetravel.mang        :: see time travel
manglish apps\calculator_gui.mang        :: a GUI app written in Manglish
mangc examples\hello.mang hello.exe      :: compile to native via the SELF-HOSTED compiler
```

New to the language? Start with the
[getting-started guide](docs/getting-started.md) and the
[language reference](docs/language-reference.md).

## 📁 Project layout

| Path | What it is |
|---|---|
| [`src/manglish.cpp`](src/manglish.cpp) | The whole C++ implementation: lexer → parser → runtime (incl. GUI builtins) |
| [`selfhost/compiler.mang`](selfhost/compiler.mang) | The Manglish compiler **written in Manglish** — emits C++ |
| [`selfhost/preamble.h`](selfhost/preamble.h) | Tiny runtime the generated C++ links against |
| [`apps/`](apps/) | Real programs: CLI calculator, GUI calculator, greeter |
| [`examples/`](examples/) | Small sample programs |
| [`docs/`](docs/README.md) | Full documentation: every compiler phase, architecture, reference |
| `build.bat` / `mangc.bat` | Build the toolchain / compile `.mang` → native `.exe` |

## 📚 Documentation

Everything lives in [docs/](docs/README.md): compiler internals
([lexing](docs/lexical-analysis.md), [parsing](docs/syntax-analysis.md),
[runtime](docs/semantic-analysis-runtime.md), [code generation](docs/code-generation.md),
[optimization](docs/optimization.md)), [architecture](docs/architecture.md),
[features](docs/features.md), and the [language reference](docs/language-reference.md).

## 🤝 Contributing

Manglish is an open-source project and contributions are very welcome — from
fixing a typo in the docs to writing compiler passes. See
[CONTRIBUTING.md](CONTRIBUTING.md) for the build/test workflow and a list of
good first issues, including:

- **Extend the self-hosted compiler** (arrays, file I/O, short-circuit `&&`/`||`)
  until `compiler.mang` can compile itself — the classic bootstrap milestone
- **History elision** — a static pass that removes time-travel memory cost for
  variables that never use it
- New GUI builtins (`janala_canvas`, checkboxes, dropdowns)
- More example programs and Malayalam-first documentation

## 📄 License

[MIT](LICENSE) — use it, fork it, teach with it.
