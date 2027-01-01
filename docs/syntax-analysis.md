# Syntax Analysis

The parser turns the token stream into an abstract syntax tree (AST). Both
parsers — C++ (`src/parser.cpp`) and Manglish
(`parseStmt`/`parseExpr` family in `selfhost/compiler.mang`) — are
**hand-written recursive descent** parsers over the same grammar. The full
EBNF is in [language-reference.md](language-reference.md#grammar-ebnf).

## Why recursive descent

- The grammar is LL(1) almost everywhere — one token of lookahead decides
  every statement form, because each statement begins with a distinct keyword
  (`ithu`, `kanikkuka`, `engil`, …) and anything else is an expression,
  which becomes an assignment if `=` or `+=` follows.
- Hand-written parsers give precise, human error messages
  (`pratheekshichathu '{', kittiyathu 'engil'` — "expected …, got …").
- The self-hosted compiler must be written in Manglish, which has no parser
  generator — so the reference parser uses the same technique the bootstrap
  parser will need.

## AST shape (C++ implementation)

Two node types, `Expr` and `Stmt`, defined in `src/syntax.h`, are plain structs
with a `kind`. Points worth knowing:

- An `illengil engil` chain is an `If` whose `elseBody` contains a single
  nested `If`; there is no special else-if node.
- Every node carries its source line for error reporting.
- Nodes are never freed: closures can refer to them until the program ends.
- Each `Block` records whether it contains a function. The
  [resolver](semantic-analysis-runtime.md) needs that to decide which blocks
  need their own variables.
- Named functions are **hoisted** to the start of their block, which is what
  makes call-before-definition and mutual recursion work.

## Expression parsing

One function per precedence level, loosest first:

```
expr (?:) → coalesce (??) → orExpr → andExpr → cmp → add → mul → unary → postfix → primary
```

Each binary level loops, producing left-associative trees, and allows a line
break after the operator. `postfix` handles calls, `[index]`, `.member` and
`?.member` in any combination. If the next line starts with `.`, it continues
the chain. A `{` where an expression is expected is a map, while blocks only
appear after statement keywords, so the two never clash.

Two deliberate restrictions keep the grammar unambiguous:

- **`pandu x 2` takes a literal number**, not an expression, for the count —
  otherwise `pandu x + 1` would be ambiguous between `(pandu x) + 1` and
  `pandu x (+1)`. Same for `madakkuka`.
- Statements end at newlines (outside brackets), so a call on the next line is
  never swallowed as a continuation of the previous expression.

## The self-hosted parser

Same grammar, same function names — but **no AST**. Because the self-hosted
compiler generates code in a single pass, its expression functions return
strings of C++ code and its statement functions emit directly to the output
buffer (see [code-generation.md](code-generation.md)). Structurally it is the
C++ parser with the tree-building replaced by string-building.

One bug from its development is instructive: operator checks originally
compared only token *text* (`peekV() == "!"`), which also matched a string
literal whose content was `"!"` — so `"Namaskaram, " + name + "!"` parsed the
final string as a negation operator. The fix was the `atOp(x)` helper, which
requires the token *type* to be `op` as well. Moral: in a parser over parallel
token arrays, **every match must check type and text together.**

## Error handling

- The C++ parser throws `ScriptError` on the first syntax error (with line
  number); parsing is all-or-nothing.
- The self-hosted parser prints the error, increments a global `ERRORS`
  counter, and keeps going; it refuses to write the output file if any errors
  occurred. This "count and continue" style reports several errors per run.
