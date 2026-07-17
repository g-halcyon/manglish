# Semantic Analysis & Runtime

Manglish is dynamically typed, so there is no separate static semantic-analysis
pass — semantic rules are enforced **at runtime** by the interpreter
(`class Interp` in `src/manglish.cpp`). This page describes the execution
model and every dynamic check.

## Values

```cpp
struct Value {
    enum Type { NUM, STR, BOOL, ARR } type;
    double num; std::string str; bool b;
    std::shared_ptr<std::vector<Value>> arr;
};
```

- **Numbers** are IEEE doubles. Printing is integer-aware: `5.0` prints as
  `5`, `3.14` as `3.14`.
- **Arrays** hold a shared pointer, so copying a `Value` copies a *reference*:
  passing an array to a function and calling `koottuka` or assigning an
  element mutates the caller's array. Assigning a whole new array to a
  variable rebinds it.
- **Strings and numbers** are value types — copies are independent.

## Variables are histories

The core runtime idea (and the implementation of the time-travel feature):

```cpp
struct Var { std::vector<Value> hist; };   // hist.back() is the current value
using Scope = std::unordered_map<std::string, Var>;
```

Every assignment is `hist.push_back(value)`. Reading a variable reads
`hist.back()`. The time-travel operations are then trivial:

| Operation | Implementation | Cost |
|---|---|---|
| `pandu x k` | `hist[hist.size() - 1 - k]` (error if out of range) | O(1) |
| `orma x` | copy `hist` into a fresh array | O(n) |
| `madakkuka x k` | `hist.resize(hist.size() - k)` (error if it would empty) | O(1) |

See [time-travel.md](time-travel.md) for the language-level view.

## Scoping and name resolution

Two levels: one **global scope** and one **local scope per active function
call** (a `std::vector<Scope>` used as a call stack).

Name lookup, in order:
1. the current function's local scope (if inside a call),
2. the global scope,
3. otherwise: `Ayyo! Line N: 'x' enna variable kandilla (undefined variable)`.

Assignment follows the same lookup: it **updates the variable where it finds
it**, and only creates a new one (in the innermost scope) if the name is
unbound. Consequences:

- Functions can read *and write* globals without any `global` declaration —
  the self-hosted compiler leans on this for its `POS`/`OUT` state.
- A function parameter always shadows a global of the same name (parameters
  are seeded into the local scope at call time).
- There is no block scoping: a variable created inside a loop or `engil` block
  lives for the rest of the function (or program).

## Execution model

The interpreter walks the AST directly:

- `exec(Stmt&)` — a switch over statement kinds.
- `eval(Expr&)` — a switch over expression kinds, returning a `Value`.

**Non-local control flow uses C++ exceptions:**

| Manglish | Exception | Caught at |
|---|---|---|
| `thirichu v` | `ReturnEx{v}` | the function-call site |
| `avasanipikkuka` | `BreakEx` | the innermost `vare` loop |
| `thodaruka` | `ContinueEx` | the innermost `vare` loop |

This gives correct behavior for deeply nested blocks for free — a `thirichu`
inside three nested `engil` blocks unwinds straight to the call site.

**Function calls**: arguments are evaluated left to right, a fresh local scope
is pushed with parameters bound (each as a one-entry history), the body runs,
and the scope is popped. Arity is checked (`'add' inu 2 arguments venam,
kittiyathu 3`). Call depth is capped at ~4000 frames to turn runaway recursion
into a clean `Ayyo!` instead of a real stack overflow.

**Builtins** are tried before user functions, so builtin names are effectively
reserved (a user `cheyyuka neelam(x)` would be unreachable).

## Dynamic semantic checks

All of these raise `ManglishError` with a line number:

| Check | Message flavour |
|---|---|
| undefined variable / function | `… kandilla` |
| wrong operand types (`-` on strings, `<` on mixed types, …) | `… number-il mathram` |
| division / modulo by zero | `poojyam kondu harikkaruth` |
| array/string index out of range or non-numeric | `… purathu (index out of range)` |
| indexing a non-indexable value | `index cheyyaan pattilla` |
| wrong arity (user functions and builtins) | `… arguments venam` |
| `pandu` further back than the history | `charithram athra neelamilla` |
| `madakkuka` that would empty the history | `ithra pinnilekku pokan pattilla` |
| `akkam` on a non-numeric string | `… number alla` |
| recursion deeper than ~4000 | `recursion valare aazham` |

## Type coercion rules

Kept deliberately small:

- `+` with a string on either side stringifies the other side (`"x = " + 5`).
- `==` compares numbers with booleans numerically; all other cross-type
  comparisons are simply `thetu` (never an error).
- Truthiness: `0`, `""`, `thetu`, `shreni[]` are false; everything else true.
- **No implicit string→number coercion** — use `akkam()` explicitly.
