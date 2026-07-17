# Features

A tour of what Manglish offers, each with a runnable snippet. Full syntax in
[language-reference.md](language-reference.md).

## Malayalam-first syntax

Keywords follow Malayalam words so programs read naturally to Malayalam
speakers — `ithu x = 5` ("this x is 5"), `kanikkuka` ("show"), `engil` ("if"),
`vare` ("until"). Even error messages are bilingual:
`Ayyo! Line 3: poojyam kondu harikkaruth (division by zero)`.

## Time-travelling variables (unique to Manglish)

```mang
ithu x = 1
ithu x = 5
kanikkuka pandu x          // 1
madakkuka x                // x is 1 again
```

The headline feature — see [time-travel.md](time-travel.md).

## Dynamic typing with four types

Numbers, strings, booleans, arrays — checked at runtime, converted only
explicitly (`akkam`, `vakku`) except for `+` string concatenation.

```mang
kanikkuka tharam(3.14)         // akkam
kanikkuka "score: " + 42       // strings concatenate anything
```

## First-class control flow

If/else-if chains, while loops, break/continue:

```mang
vare (sheri) {
    ithu n = parayuka("number thannalum (0 to stop): ")
    engil (n == 0) { avasanipikkuka }
    illengil engil (n % 2 == 0) { kanikkuka "iratta (even)" }
    illengil { kanikkuka "otta (odd)" }
}
```

## Functions with recursion and hoisting

Define anywhere at top level, call from anywhere — mutual recursion included:

```mang
kanikkuka fib(10)                 // called before its definition

cheyyuka fib(n) {
    engil (n < 2) { thirichu n }
    thirichu fib(n - 1) + fib(n - 2)
}
```

## Arrays

Heterogeneous, reference-semantics, growable:

```mang
ithu a = shreni[1, "two", sheri]
koottuka(a, shreni[3, 4])         // arrays nest
ithu a[0] = 99
kanikkuka a[3][1]                 // 4
```

## String toolkit

Indexing, slicing, splitting, joining, lexicographic comparison:

```mang
ithu s = "kerala,goa"
kanikkuka s[0]                        // k
kanikkuka kandupidikka(s, 0, 6)       // kerala
kanikkuka vakku(vidarthuka(s, ","))   // shreni["kerala", "goa"]
```

## File I/O and command-line arguments

Enough to write real tools — including the self-hosted compiler itself:

```mang
ithu src = vayikkuka(ARGS[0])
ezhuthuka("copy.txt", src)
```

## Console I/O

`parayuka` reads a line (auto-converting numeric input to numbers),
`kanikkuka` prints:

```mang
ithu name = parayuka("perenthaanu? ")
kanikkuka "Namaskaram, " + name
```

## Two execution modes

- **Interpreted** (`manglish x.mang`) — full language, instant start.
- **Compiled to native** (`mangc x.mang x.exe`) — via the self-hosted
  compiler and MSVC `/O2`; bootstrap subset, native speed.

## Self-hosted compiler

The native compiler is written in Manglish — the language compiles itself.
See [self-hosting.md](self-hosting.md).

## Friendly errors everywhere

Every lexer, parser, and runtime error carries a line number and a
Manglish-English message; the process exits nonzero so scripts can detect
failure.
