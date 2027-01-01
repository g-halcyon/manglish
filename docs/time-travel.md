# Kaala Sanchari — Time-Travelling Variables

Manglish's signature feature: **every variable automatically remembers its
entire assignment history**, and the language gives you first-class syntax to
read, inspect, and rewind that history. Rust made ownership a language
concept; Manglish makes *time* one. No mainstream language has built-in
variable history — you'd normally hand-roll undo stacks, `prev_x` temporaries,
or reach for a time-travel debugger.

## The three constructs

### `pandu x [n]` — read the past (expression)

The value `x` had *n* assignments ago (default 1). O(1).

```mang
ithu score = 10
ithu score = 40
ithu score = 90
kanikkuka pandu score      // 40
kanikkuka pandu score 2    // 10
```

The count is a literal number (not an expression) — `pandu x + 1` therefore
unambiguously means `(pandu x) + 1`.

### `orma x` — the full timeline (expression)

Every value `x` has ever held, oldest first, as a regular array (a snapshot —
mutating it does not affect the variable).

```mang
kanikkuka vakku(orma score)   // shreni[10, 40, 90]
kanikkuka neelam(orma score)  // 3 — how many times was score assigned?
```

### `madakkuka x [n]` — rewind (statement)

Undo the last *n* assignments (default 1). The history is truncated — this is
real time travel, not just reading: after rewinding, `pandu` sees the older
past, and re-assignment builds a new future.

```mang
madakkuka score 2
kanikkuka score               // 10
```

Rewinding past the first value is an error (`ithra pinnilekku pokan
pattilla`) — a variable always has a present.

## Rules

- History records **assignments to the variable itself**. Mutating an array
  in place (`ithu arr[0] = 5`, `koottuka(arr, x)`) does *not* create a history
  entry — only `ithu arr = …` does.
- Function parameters start with history length 1 (their argument).
- Locals and globals each have their own histories; `pandu x` sees whichever
  `x` is in scope.
- Reading history further back than it exists is an error, not a default —
  check `neelam(orma x)` first if unsure.

## What it's good for

**Deltas without temporaries** — the classic `prev = x` dance disappears:

```mang
ithu temp = read_sensor()
kanikkuka "change: " + (temp - pandu temp)
```

**Convergence checks** in numeric loops:

```mang
vare (x - pandu x > 0.001 || pandu x - x > 0.001) {
    ithu x = (x + n / x) / 2       // Newton's method, stop when stable
}
```

**Undo for free** — any "try it, revert if worse" logic:

```mang
ithu layout = mutate(layout)
engil (cost(layout) > cost(pandu layout)) {
    madakkuka layout               // reject the mutation
}
```

**Debugging without a debugger** — when a value is wrong at the end, print its
whole life instead of re-running with print statements:

```mang
kanikkuka "how did total get here: " + vakku(orma total)
```

**Auditing / provenance** — `orma` is a built-in change log for any value.

## How it's implemented

Before the program runs, the resolver finds every variable that is named in a
`pandu`, `orma` or `madakkuka`. Those variables record each assignment in a
history array; all others are ordinary slots and cost nothing extra. Details
are in [semantic-analysis-runtime.md](semantic-analysis-runtime.md).

`pandu` and `madakkuka` take constant time, `orma` copies the history.

## Current limits

- Not available in the self-hosted native compiler.
- No `pandu` with a computed count; use `orma x` and index it:
  `(orma x)[neelam(orma x) - 1 - k]`.
- A tracked variable keeps its whole history as long as it exists. In a
  long-running server, avoid tracking a global that changes on every request;
  use a `puthiya` variable inside the handler.
- A module's variables are tracked inside that module only.

Demo program: `examples\timetravel.mang`.
