# Optimization

## What the runtime does

- **Slots instead of names.** The [resolver](semantic-analysis-runtime.md)
  replaces variable lookups by name with array indexing.
- **History elision.** Only variables used with `pandu`, `orma` or `madakkuka`
  store their past.
- **No exceptions for control flow.** Break, continue and return are plain
  return values.
- **Direct calls.** Arguments are evaluated straight into the callee's slots.
- **Strings in place.** `s += x` and `s = s + x + y` extend an unshared string
  instead of copying it.
- **Constant folding.** `60 * 60 * 24` is computed by the parser.
- **Cached lookups.** Builtin methods are found once per call site;
  one-character strings are shared.

A small benchmark, `fib(27)` plus a million-round loop, went from 3.2 s in 2.0
to 0.29 s in 3.0 on the same machine.

## In the browser

The [browser version](architecture.md#in-the-browser) is compiled to JavaScript,
which browsers turn into machine code. The same benchmark takes about 0.07 s there.

## The self-hosted compiler

`mangc` emits simple C++ in which every operator is a call to a small inline
function, and relies on the C++ compiler's `/O2` to remove the overhead.

## What could come next

1. A bytecode VM in place of walking the AST.
2. Integer fast paths and compact number arrays.
3. Inline caches for instance members.
4. A `marakkuka x` ("forget") statement to drop a variable's history on demand.
