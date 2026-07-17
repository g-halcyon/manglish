# Getting Started

## Prerequisites

- Windows with **Visual Studio 2022 Build Tools** (the MSVC C++ workload).
  `build.bat` and `mangc.bat` expect it at
  `C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools` — edit the
  `VCVARS` line in those scripts if yours lives elsewhere.

## 1. Build the toolchain

```bat
cd d:\manglish
build.bat
```

This compiles `src/manglish.cpp` into `manglish.exe` — the interpreter and the
host for the self-hosted compiler.

## 2. Run a program (interpreted)

```bat
manglish examples\hello.mang
manglish examples\fibonacci.mang
manglish examples\timetravel.mang
manglish examples\arrays_strings.mang
```

This mode supports the **full** language, including arrays, file I/O, and the
time-travel keywords.

## 3. Compile a program to a native .exe (self-hosted)

```bat
mangc examples\hello.mang hello.exe
hello.exe
```

`mangc` runs the bootstrap chain:

1. `manglish.exe` runs `selfhost\compiler.mang` (a compiler written in Manglish),
   which compiles your program to C++ (`selfhost\gen.cpp`).
2. MSVC (`cl`) compiles that C++ against `selfhost\preamble.h` into your `.exe`.

This mode supports the **bootstrap subset** of the language — see
[code-generation.md](code-generation.md#supported-subset) for what's included.

## 4. Write your first program

Create `first.mang`:

```mang
// ente aadya program (my first program)
cheyyuka square(n) {
    thirichu n * n
}

ithu i = 1
vare (i <= 5) {
    kanikkuka i + " squared = " + square(i)
    ithu i = i + 1
}
```

Run it: `manglish first.mang`

## Command-line arguments

Anything after the script name is exposed to the program as the global array
`ARGS`:

```bat
manglish myprog.mang one two
```

```mang
kanikkuka neelam(ARGS)   // 2
kanikkuka ARGS[0]        // one
```

## Errors

All errors are reported with a line number and an `Ayyo!` prefix:

```
Ayyo! Line 7: 'scor' enna variable kandilla (undefined variable)
```

The process exits with code 1 on any error.

## Where to go next

- [language-reference.md](language-reference.md) — the full syntax
- [time-travel.md](time-travel.md) — the feature you won't find anywhere else
- [architecture.md](architecture.md) — how the whole thing works inside
