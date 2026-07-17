# Language Reference

Manglish is a dynamically typed, imperative language with Malayalam-derived
keywords. Blocks are brace-delimited; statements normally end at the end of a
line. `//` starts a comment. Source files use the `.mang` extension.

## Keywords

| Keyword | Malayalam meaning | Role |
|---|---|---|
| `ithu` | "this" | starts an assignment statement |
| `kanikkuka` | "show" | print statement |
| `engil` | "if" | conditional |
| `illengil` | "otherwise" | else / else-if |
| `vare` | "until" | while loop |
| `cheyyuka` | "do/perform" | function definition |
| `thirichu` | "return/back" | return statement |
| `sheri` | "correct" | boolean true literal |
| `thetu` | "wrong" | boolean false literal |
| `shreni` | "series" | array literal |
| `thodaruka` | "continue" | continue statement |
| `avasanipikkuka` | "to end" | break statement |
| `pandu` | "in the past" | past value of a variable (expression) |
| `orma` | "memory" | full history of a variable (expression) |
| `madakkuka` | "send back" | rewind a variable |

Keywords are reserved and cannot be used as identifiers.

## Literals and types

Manglish has four runtime types (see `tharam()` below):

| Type | `tharam` name | Literals |
|---|---|---|
| number | `akkam` | `5`, `3.14` (64-bit float internally; whole numbers print without a decimal point) |
| string | `vakku` | `"hello"` with escapes `\n` `\t` `\r` `\"` `\\` |
| boolean | `sathyam` | `sheri` (true), `thetu` (false) |
| array | `shreni` | `shreni[1, "two", sheri]`, `shreni[]` |

Identifiers: letters, digits, `_`; may not start with a digit; case-sensitive.

## Statements

### Assignment — `ithu`

```mang
ithu x = 5
ithu name = "Manglish"
ithu arr = shreni[1, 2, 3]
ithu arr[0] = 99          // element assignment
```

Assignment targets an existing variable if one is visible (local first, then
global); otherwise it creates one in the current scope. Every assignment also
appends to the variable's history — see [time-travel.md](time-travel.md).

### Print — `kanikkuka`

```mang
kanikkuka "Namaskaram!"
kanikkuka "x = " + x        // + stringifies when either side is a string
```

Prints the value followed by a newline.

### Conditionals — `engil` / `illengil`

```mang
engil (x > 0) {
    kanikkuka "positive"
} illengil engil (x == 0) {
    kanikkuka "zero"
} illengil {
    kanikkuka "negative"
}
```

The condition uses truthiness: `0`, `""`, `thetu`, and empty arrays are false;
everything else is true.

### Loops — `vare`

```mang
ithu i = 0
vare (i < 10) {
    engil (i == 3) { ithu i = i + 1  thodaruka }   // continue
    engil (i == 8) { avasanipikkuka }              // break
    kanikkuka i
    ithu i = i + 1
}
```

### Functions — `cheyyuka` / `thirichu`

```mang
cheyyuka add(a, b) {
    thirichu a + b
}

ithu s = add(3, 4)
add(1, 2)                 // a bare call is a valid statement
```

- Functions are defined at the top level and may be called before their
  definition (they are collected before execution starts).
- Parameters are passed by value; arrays are reference-like (element mutations
  are visible to the caller).
- A function with no `thirichu`, or a bare `thirichu`, returns the number `0`.
- Recursion is supported (depth-limited to ~4000 frames).

### Time travel — `pandu` / `orma` / `madakkuka`

```mang
ithu x = 1
ithu x = 2
ithu x = 3
kanikkuka pandu x          // 2 (one assignment ago)
kanikkuka pandu x 2        // 1 (two assignments ago)
kanikkuka vakku(orma x)    // shreni[1, 2, 3]
madakkuka x 2              // x is 1 again
```

Full semantics in [time-travel.md](time-travel.md).

## Operators (highest precedence first)

| Precedence | Operators | Notes |
|---|---|---|
| 1 | `x[i]` indexing | arrays and strings (strings yield 1-char strings) |
| 2 | unary `-`, `!` | negation, logical not |
| 3 | `*` `/` `%` | numbers only; division/modulo by zero is an error |
| 4 | `+` `-` | `+` adds numbers, concatenates if either side is a string, concatenates arrays |
| 5 | `<` `>` `<=` `>=` | numbers, or string-to-string (lexicographic) |
| 6 | `==` `!=` | any types; deep comparison for arrays |
| 7 | `&&` | short-circuit and |
| 8 | `\|\|` | short-circuit or |

Parentheses group as usual. Inside `(…)` and `[…]`, line breaks are ignored, so
long expressions can span lines.

## Built-in functions

| Builtin | Meaning | Signature |
|---|---|---|
| `parayuka` | input | `parayuka()` or `parayuka(prompt)` — reads a line; returns a number if the input is numeric, else a string |
| `neelam` | length | `neelam(string_or_array)` |
| `kandupidikka` | substring | `kandupidikka(s, start, len)` — 0-based |
| `vidarthuka` | split | `vidarthuka(s, sep)` → array (empty `sep` splits into characters) |
| `cherukka` | join | `cherukka(arr, sep)` → string |
| `koottuka` | append | `koottuka(arr, value)` → the same array, mutated |
| `vayikkuka` | read file | `vayikkuka(path)` → string |
| `ezhuthuka` | write file | `ezhuthuka(path, value)` |
| `akkam` | to number | `akkam("42")` → `42` (error if not numeric) |
| `vakku` | to string | `vakku(anything)` |
| `tharam` | type name | `tharam(5)` → `"akkam"` |

## GUI builtins (janala = window)

Win32-backed windowing, enough for form/button apps. One window per program.
Coordinates are pixels inside the client area.

| Builtin | Meaning |
|---|---|
| `janala(title, w, h)` | create and show the main window |
| `janala_button(x, y, w, h, label, fnName)` | push button; clicking it calls the named Manglish function with the label as its one argument. Returns a control id |
| `janala_label(x, y, w, h, text)` | static text; returns a control id |
| `janala_display(x, y, w, h, text)` | large right-aligned read-only text box (calculator-display style); returns a control id |
| `janala_input(x, y, w, h, text)` | editable single-line text box; returns a control id |
| `janala_get(id)` | read a control's current text (use `akkam()` to convert numeric input) |
| `janala_text(id, text)` | replace a control's text |
| `janala_run()` | run the event loop; blocks until the window is closed, dispatching clicks to handlers |

The window opens DPI-scaled and fully resizable: control positions are design
units, and the runtime rescales every control and font live as the window is
resized or moved across monitors. Handler errors are printed to stderr and do
not close the window. Set the `MANGLISH_GUI_DEBUG` environment variable to
trace event dispatch. Demo apps: `apps\calculator_gui.mang` (buttons/display),
`apps\greeter_gui.mang` (input/labels/counter).

## Predefined globals

| Name | Value |
|---|---|
| `ARGS` | array of command-line arguments after the script name |

## Grammar (EBNF)

```ebnf
program     = { funcdef | statement } ;
funcdef     = "cheyyuka" IDENT "(" [ IDENT { "," IDENT } ] ")" block ;
block       = "{" { statement } "}" ;

statement   = "ithu" IDENT [ "[" expr "]" ] "=" expr
            | "kanikkuka" expr
            | "engil" "(" expr ")" block [ "illengil" ( statement | block ) ]
            | "vare" "(" expr ")" block
            | "thirichu" [ expr ]
            | "avasanipikkuka"
            | "thodaruka"
            | "madakkuka" IDENT [ NUMBER ]
            | expr ;                        (* bare call *)

expr        = or ;
or          = and { "||" and } ;
and         = cmp { "&&" cmp } ;
cmp         = add { ( "==" | "!=" | "<" | ">" | "<=" | ">=" ) add } ;
add         = mul { ( "+" | "-" ) mul } ;
mul         = unary { ( "*" | "/" | "%" ) unary } ;
unary       = ( "-" | "!" ) unary | postfix ;
postfix     = primary { "[" expr "]" } ;
primary     = NUMBER | STRING | "sheri" | "thetu"
            | "shreni" "[" [ expr { "," expr } ] "]"
            | "pandu" IDENT [ NUMBER ]
            | "orma" IDENT
            | "(" expr ")"
            | IDENT [ "(" [ expr { "," expr } ] ")" ] ;
```
