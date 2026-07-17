# Optimization

Honest summary: **Manglish itself performs no optimization passes today.**
Speed in the native path comes from delegating to MSVC's optimizer; the
interpreter path prioritizes simplicity and debuggability. This page documents
what actually happens, the costs of the current design, and the optimization
roadmap in the order it would pay off.

## What happens today

### Native path (`mangc`)

The self-hosted compiler emits naive, unoptimized C++ — but that C++ is then
compiled with **`cl /O2`**, so MSVC does the heavy lifting:

- All `m_*` runtime functions in `preamble.h` are `inline` and small, so calls
  like `m_add(v_i, MValue(1))` typically compile down to a tag check and an
  add — the "function call per operator" style largely disappears at -O2.
- Constant subexpressions of `MValue` arithmetic are folded where MSVC can
  prove the tags (e.g. literal-only math).
- Standard backend work — register allocation, loop-invariant code motion,
  inlining of small user functions — applies to the generated code like any
  other C++.

Result: compiled Manglish runs orders of magnitude faster than interpreted
Manglish (the fib/loop test suite is effectively instant as native code).

### Interpreted path (`manglish.exe`)

Deliberately unoptimized tree-walking:

- Every variable access is a hash-map lookup by name.
- Every assignment pushes to the history vector (the price of time travel —
  one `push_back` of a `Value` per assignment; `Value` is small, and array
  values share their storage via `shared_ptr`, so histories of arrays are
  cheap references, not deep copies).
- AST nodes are heap-allocated `unique_ptr` trees walked with virtual-free
  switch dispatch (cheap, but pointer-chasing).
- No caching, no constant folding, no dead-code elimination.

The interpreter's job in this project is to be **the correct reference
implementation and the host for the bootstrap** — for that workload
(compiling a few-KB source file) it is milliseconds-fast, and clarity wins.

## Costs unique to Manglish's design

Time travel is the interesting trade-off:

- **Time cost**: near zero — `pandu`/`madakkuka` are O(1); assignment is an
  amortized O(1) vector push.
- **Memory cost**: histories grow without bound. A loop counter assigned a
  million times holds a million doubles (~8 MB). This is the honest price of
  "every variable remembers everything."

Mitigations on the roadmap: a per-variable history cap with ring-buffer
semantics, a `marakkuka x` ("forget") statement to drop history explicitly,
and a static "history never observed" analysis (see below).

## Optimization roadmap (highest value first)

1. **History elision (the big one).** A single pass over the AST can prove,
   per variable, that `pandu`/`orma`/`madakkuka` are never applied to it —
   then its history vector can be a plain value slot. Because most variables
   never time-travel, this recovers ~all of the memory cost while keeping the
   feature. This is the Manglish analogue of escape analysis.
2. **Slot-based variable access.** Resolve names to integer indices at parse
   time (a classic "resolver" pass), replacing hash lookups with array
   indexing. Biggest interpreter speedup available.
3. **Constant folding** in the parser (`2 * 3 + x` → `6 + x`) — trivial to add
   at `mkBin`, benefits both paths.
4. **Short-circuit codegen.** Emit `?:`-based C++ for `&&`/`||` in the
   self-hosted compiler; fixes a semantic gap *and* skips needless evaluation.
5. **Bytecode VM.** Replace tree-walking with a compact bytecode + dispatch
   loop; typically 5–20× on interpreter-bound workloads. Only worth it if the
   interpreter becomes a bottleneck for real programs.
6. **Typed unboxing in generated C++.** Local type inference (a variable only
   ever holding numbers becomes a raw `double`), eliminating `MValue` tag
   checks in hot loops. The hardest item and the closest to a "real" optimizing
   compiler.

## Measuring

No benchmark harness ships yet. When adding one, compare three ways on the
same `.mang` file: interpreted (`manglish x.mang`), native (`mangc x.mang`),
and native with `/Od` — the gap between the last two isolates how much work
MSVC's optimizer is doing on our behalf, which is the number the roadmap items
above would move into our own codegen.
