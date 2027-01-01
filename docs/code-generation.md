# Code Generation

Code generation is the job of the **self-hosted compiler**
(`selfhost/compiler.mang`): it translates Manglish source into a standalone
C++ translation unit, which MSVC then compiles to a native executable. The
interpreter has no codegen phase — it executes the AST directly.

## Strategy: syntax-directed, single pass, type-free

The compiler parses and emits in one pass with **no AST and no symbol table
beyond a declared-variables list**. Two ideas make that possible:

### 1. Everything is an `MValue`

Manglish is dynamically typed; C++ is not. Rather than inferring types, the
generated code gives every variable and every expression the same type —
`MValue`, a small tagged union (number/string/`illa`) defined in
`selfhost/preamble.h`. Every operator becomes a call into that runtime:

| Manglish | Generated C++ |
|---|---|
| `a + b` | `m_add(v_a, v_b)` (adds numbers, concatenates if either is a string) |
| `a < b` | `m_lt(v_a, v_b)` |
| `a && b` | `MValue(m_truthy(v_a) && m_truthy(v_b) ? 1 : 0)` |
| `!a`, `-a` | `m_not(v_a)`, `m_neg(v_a)` |
| condition | `m_truthy(expr)` |
| `kanikkuka e` | `m_print(e);` |
| `neelam(s)` | `m_len(v_s)` — builtins map to preamble functions |
| user call `f(x)` | `f_f(v_x)` |

Expression parser functions simply **return these C++ fragments as strings**,
composed bottom-up: `fibonacci(n - 1) + fibonacci(n - 2)` becomes
`m_add(f_fibonacci(m_sub(v_n, MValue(1))), f_fibonacci(m_sub(v_n, MValue(2))))`.

### 2. Name mangling avoids every collision

User variables are emitted as `v_name` and user functions as `f_name`, so no
Manglish identifier can ever collide with a C++ keyword (`int`, `while`) or a
preamble symbol.

## Declaration tracking

C++ requires declarations; Manglish doesn't have them. The compiler keeps a
list of names already declared in the current context (`DECLMAIN` for
top-level code, `DECLFN` reset for each function, parameters pre-seeded):

- first assignment → `MValue v_x = …;`
- later assignments → `v_x = …;`

Because the list is per-function and flat, a variable first assigned inside a
loop body is declared there — matching the interpreter's function-level
scoping closely enough for the subset.

## Output assembly

Statements are appended to one of two string buffers as they are parsed —
`FOUT` (function bodies) and `MOUT` (top-level statements) — and every
function header also appends a prototype line to `PROTO`. The final file is:

```cpp
#include "preamble.h"

<PROTO>   // all prototypes — mutual recursion works regardless of order
<FOUT>    // all function definitions
int main() {
<MOUT>    // top-level statements, in source order
    return 0;
}
```

Every function body ends with an implicit `return MValue();` so C++ never
falls off a value-returning function, mirroring the interpreter's
"no thirichu returns `illa`" rule.

String literals pass through **in raw escaped form**: the lexer keeps
`\n`/`\"` as-is and codegen wraps the text in quotes — valid because Manglish
and C++ share the same escape syntax.

## Supported subset

The bootstrap subset is the part of Manglish needed to write the compiler
itself (minus what it uses only at the top level):

| Included | Not yet included |
|---|---|
| numbers, strings, booleans | arrays (`shreni`, indexing, `koottuka`, …) |
| all operators | file I/O (`vayikkuka` / `ezhuthuka`) |
| `ithu`, `kanikkuka` | time travel (`pandu` / `orma` / `madakkuka`) |
| `engil` / `illengil` (incl. chains) | `ARGS` |
| `vare`, `thodaruka`, `avasanipikkuka` | element assignment |
| `cheyyuka` / `thirichu`, recursion | |
| `neelam`, `vakku`, `akkam`, `kandupidikka`, `parayuka` | |

`&&` and `||` become C++ `&&` and `||` on `m_truthy(...)`, so the right side is
skipped when the left side decides, as in the interpreter. Booleans are plain
1 and 0 in compiled programs and print that way.

To turn a program that uses the full language into an executable, use
`manglish build` instead.

Compile errors are reported with `pratheekshichathu … kittiyathu …`
("expected … got …"), counted in `ERRORS`, and any error suppresses output.

## The preamble (`selfhost/preamble.h`)

~90 lines of inline C++: the `MValue` struct plus the `m_*` functions above,
including integer-aware number formatting (`5` not `5.000000`) so native
output matches the interpreter byte for byte. It is header-only; the generated
`.cpp` is compiled with `/I selfhost` and no other dependencies.

## Driving the pipeline

`mangc.bat input.mang output.exe` runs:

```
manglish.exe selfhost\compiler.mang input.mang selfhost\gen.cpp
cl /nologo /EHsc /std:c++17 /O2 selfhost\gen.cpp /I selfhost /Fe:output.exe
```
