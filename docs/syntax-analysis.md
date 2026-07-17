# Syntax Analysis

The parser turns the token stream into an abstract syntax tree (AST). Both
parsers — C++ (`class Parser` in `src/manglish.cpp`) and Manglish
(`parseStmt`/`parseExpr` family in `selfhost/compiler.mang`) — are
**hand-written recursive descent** parsers over the same grammar. The full
EBNF is in [language-reference.md](language-reference.md#grammar-ebnf).

## Why recursive descent

- The grammar is LL(1) almost everywhere — one token of lookahead decides
  every statement form, because each statement begins with a distinct keyword
  (`ithu`, `kanikkuka`, `engil`, …) and anything else is a bare call.
- Hand-written parsers give precise, human error messages
  (`pratheekshichathu '{', kittiyathu 'engil'` — "expected …, got …").
- The self-hosted compiler must be written in Manglish, which has no parser
  generator — so the reference parser uses the same technique the bootstrap
  parser will need.

## AST shape (C++ implementation)

Two node families, both plain structs with an enum discriminator:

```
Expr: Num Str Bool Var Bin Un Call Index ArrayLit Pandu Orma
Stmt: Assign IndexAssign Print If While Return Break Continue ExprStmt Rewind
```

- `Expr::Bin` holds the operator text and two children; `Expr::Call` holds a
  callee name and argument list.
- `Stmt::If` holds a condition, a `body`, and an `elseBody`; an
  `illengil engil` chain is represented as an `If` whose `elseBody` contains a
  single nested `If` — no special else-if node.
- Every node carries its source line for error reporting.
- Ownership is `std::unique_ptr` throughout; the tree is immutable after
  parsing.

A parsed program is:

```cpp
struct Program {
    std::unordered_map<std::string, Func> funcs;  // hoisted definitions
    std::vector<StmtP> main;                      // top-level statements
};
```

Function definitions are **hoisted at parse time**: the top-level loop routes
`cheyyuka …` into `funcs` and everything else into `main`. That is the entire
mechanism behind call-before-definition and mutual recursion.

## Statement dispatch

`parseStatement()` switches on the current token:

| Leading token | Production |
|---|---|
| `ithu` | assignment — with lookahead for `name[expr] =` (element assignment) |
| `kanikkuka` | print |
| `engil` | conditional; after the block, an optional `illengil` takes either a block or (if followed by `engil`) one nested statement — that recursion builds else-if chains |
| `vare` | while loop |
| `thirichu` | return; the expression is optional and ends at newline, `}`, or EOF |
| `avasanipikkuka` / `thodaruka` | break / continue |
| `madakkuka` | rewind — an identifier plus an optional literal count |
| anything else | bare expression statement (function calls) |

## Expression parsing: precedence climbing

Eight mutually recursive levels, one function per precedence tier:

```
parseExpr → parseOr → parseAnd → parseCmp → parseAdd → parseMul
          → parseUnary → parsePostfix → parsePrimary
```

Each binary level loops (`while (atOp("+") || atOp("-")) …`), producing
left-associative trees. `parsePostfix` wraps any primary in `[index]` nodes,
so `matrix[i][j]` and `"abc"[0]` parse naturally. `parsePrimary` handles
literals, `shreni[…]` array literals, parenthesized expressions, identifiers,
calls, and the time-travel forms.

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

- The C++ parser throws `ManglishError` on the first syntax error (with line
  number); parsing is all-or-nothing.
- The self-hosted parser prints the error, increments a global `ERRORS`
  counter, and keeps going; it refuses to write the output file if any errors
  occurred. This "count and continue" style reports several errors per run.
