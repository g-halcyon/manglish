# Lexical Analysis

The lexer turns raw source text into a flat stream of tokens. Manglish has two
lexers — the C++ one in `src/lexer.cpp` and the Manglish
one in `selfhost/compiler.mang` (function `lex`). The C++ lexer covers the full
language, the Manglish one the bootstrap subset.

## Token categories

The C++ lexer produces these token types (`enum class Tok`):

| Token | Examples | Notes |
|---|---|---|
| `Num` | `5`, `3.14`, `1e6`, `0xFF` | value stored as a double alongside the text |
| `Str` | `"hello\n"`, `` `raw` `` | escapes are *decoded* during lexing |
| `Template` | `"Hi ${name}"` | a list of text and expression parts; the parser parses each expression |
| `Ident` | `x`, `total_2` | letters, digits, `_` and any non-ASCII character, so Malayalam script works |
| `Kw` | `ithu`, `vare`, `pandu` | any identifier found in the keyword set |
| `Op` | `+`, `==`, `??`, `...` | one- to three-character operators |
| `LParen` … `Comma` | `( ) { } [ ] ,` | punctuation, one token type each |
| `Newline` | end of line | statement separator (see below) |
| `Eof` | — | always the final token |

Every token records the **line number** it started on; that number is threaded
through the AST so runtime errors can say `Ayyo! Line 12: …`.

## Longest-match scanning

The lexer is a single left-to-right pass with maximal munch:

1. Skip spaces, tabs, `\r`.
2. `//` starts a comment that runs to end of line; `/* */` can span lines.
3. A digit (or `.` followed by a digit) starts a number.
4. `"` starts a string; escape sequences `\n \t \r \" \\ \u{...}` are translated
   immediately, so the parser only ever sees the decoded text. Unknown escapes
   keep the escaped character. An unterminated string is a lexical error.
5. A letter or `_` starts an identifier; after scanning the whole word, the
   lexer checks the keyword table — keywords are just reserved identifiers.
6. Longer operators (`...`, `==`, `?.`, `+=`, …) are tried **before**
   one-character operators, so `<=` never lexes as `<`, `=`.
7. Anything else is a lexical error: `ariyatha character (unknown character)`.

## Newline handling (significant, but forgiving)

Manglish statements end at end-of-line, but braces delimit blocks. The lexer
implements this with two rules:

- A `Newline` token is emitted at each line break, but **consecutive newlines
  collapse** into one and leading newlines are dropped.
- The lexer keeps a **stack of open brackets**. Directly inside `(` or `[`,
  newlines are suppressed, so arguments and long expressions can span lines.
  Inside `{` they count again, which is what makes a multi-line function work
  as an argument: `list.map(cheyyuka(x) { ... })`.
- `;` produces the same token as a line break.

The parser then treats newlines as soft separators: it skips them freely
between statements and uses them only to know where a `thirichu` expression
ends.

## The Manglish lexer (self-hosted)

`lex()` in `selfhost/compiler.mang` follows the same structure using only
language features Manglish itself provides — string indexing (`SRC[i]`),
string comparison (`ch >= "0" && ch <= "9"`), and array appends
(`koottuka(TT, …)`). Differences from the C++ lexer:

- Tokens go into two **parallel arrays**: `TT` (type strings: `"num"`, `"str"`,
  `"id"`, `"kw"`, `"op"`, `"eof"`) and `TV` (the token text).
- Punctuation and operators share the `"op"` type; the parser matches on text.
- Newlines are simply skipped — the self-hosted parser is fully
  newline-insensitive, which is safe for the bootstrap subset.
- **String literals are kept in raw escaped form** (`\n` stays as backslash-n).
  This is deliberate: the compiler re-emits the text inside C++ string quotes,
  and Manglish escape syntax is identical to C++ escape syntax, so no
  re-encoding is needed.

## A war story: why `\r` matters

During bootstrapping, the self-hosted compiler failed with a phantom empty
token. Root cause: the C++ lexer originally decoded only `\n \t \" \\`, so the
`"\r"` literal in `compiler.mang` became the letter `r` — the self-hosted
lexer was testing "is this character the letter r" instead of "is this a
carriage return", and real `\r` bytes in Windows files fell through to the
operator branch as invisible junk tokens. The fix was one line (decode `\r`),
but the lesson generalizes: **a compiler that compiles compilers exercises
corners ordinary programs never touch.**
