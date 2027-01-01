# Language Reference

Manglish is a dynamically typed language with Malayalam-derived keywords.
Blocks use braces; a statement ends at the end of its line or at `;`. Comments
are `// ...` and `/* ... */`. Source files are UTF-8 and use the `.mang`
extension. Built-in functions and modules are in the
[standard library](standard-library.md).

## Keywords

| Keyword | Malayalam meaning | Role |
|---|---|---|
| `ithu` | "this" | assign a variable, creating it if needed |
| `puthiya` | "new" | always create a local variable |
| `sthiram` | "constant" | create a constant |
| `kanikkuka` | "show" | print |
| `engil` / `illengil` | "if" / "otherwise" | if / else |
| `vare` | "until" | while loop |
| `oro` … `ithil` | "each … in this" | for-each loop |
| `avasanipikkuka` / `thodaruka` | "end" / "continue" | break / continue |
| `cheyyuka` / `thirichu` | "do" / "return" | function / return |
| `vargam` | "class" | class |
| `shramikkuka` / `pidikkuka` / `avasanam` | "try" / "catch" / "finally" | error handling |
| `eriyuka` | "throw" | raise an error |
| `ulpeduthuka` | "include" | import a module |
| `sheri` / `thetu` / `illa` | "correct" / "wrong" / "none" | true / false / null |
| `shreni` | "series" | array literal (optional) |
| `pandu` / `orma` / `madakkuka` | "long ago" / "memory" / "send back" | [time travel](time-travel.md) |

Keywords cannot be variable names, but they can be map keys and member names
(`row.ithu`). `njan` ("I") and `amma` ("mother") have a meaning only inside
classes.

## Types and literals

| Type | `tharam` name | Literals |
|---|---|---|
| null | `illa` | `illa` |
| number | `akkam` | `5` `3.14` `1e6` `0xFF` |
| boolean | `sathyam` | `sheri` `thetu` |
| string | `vakku` | `"text"`, `` `raw text` `` |
| array | `shreni` | `[1, "two"]` or `shreni[1, "two"]` |
| map | `nighandu` | `{peru: "Anu", "full name": "Anu K", [expr]: 1}` |
| function | `cheyyuka` | `cheyyuka(x) { thirichu x * 2 }` |
| class | `vargam` | declared with `vargam` |
| instance | the class name | `Patti("Tommy")` |

`illa`, `thetu`, `0`, `""`, `[]` and `{}` count as false in conditions;
everything else counts as true.

**Strings.** `"..."` understands `\n \t \r \" \\ \$ \u{0D05}`. Both kinds
accept `${expression}`, and both may span lines. Backtick strings take
backslashes literally, which suits regular expressions, HTML and SQL.

**Maps.** `{peru}` is short for `{peru: peru}`, and `{...other, x: 1}` copies
another map first. A missing key reads as `illa`.

Arrays, maps and instances are references: passing one to a function lets the
function change it. Use `copy(x)` for a shallow copy.

## Variables

```mang
ithu x = 5            // updates x where it already exists, else creates it here
x = 6                 // updates only; an error if x does not exist
x += 1                // also -= *= /= %=
puthiya x = 0         // a new local x, even if an outer one exists
sthiram MAX = 10      // cannot be reassigned
ithu list[0] = 9      // elements and members; `ithu` is optional here
user.address.city = "Kochi"
```

`ithu` inside a function **writes to a global of the same name if there is
one**. Use `puthiya` for a function's own variables in anything larger than a
script, so that functions cannot disturb each other.

A variable made with `ithu` belongs to the whole function (or file). One made
with `puthiya` or `sthiram`, a loop variable and a caught error belong to the
surrounding block.

## Control flow

```mang
engil (x > 0) {
    kanikkuka "positive"
} illengil engil (x == 0) {
    kanikkuka "zero"
} illengil {
    kanikkuka "negative"
}

vare (x < 10) { x += 1 }

oro (item ithil [1, 2, 3]) { kanikkuka item }
oro (i, item ithil list) { kanikkuka "${i}: ${item}" }   // index and item
oro (key, value ithil map) { kanikkuka key }             // or just (key ithil map)
oro (n ithil range(5)) { kanikkuka n }                   // 0 1 2 3 4
```

`oro` over a string visits characters. `avasanipikkuka` leaves the innermost
loop, `thodaruka` goes on to its next round.

## Functions

```mang
cheyyuka greet(name, greeting = "Namaskaram", ...others) {
    thirichu "${greeting}, ${name}! (+${others.length})"
}
ithu double = cheyyuka(x) { thirichu x * 2 }
```

Named functions can be called before their definition and can be declared
inside other functions. Functions remember the variables around them
(closures), and every loop round has its own loop variable. Calling with the
wrong number of arguments is an error. Without `thirichu`, the result is `illa`.

## Classes

```mang
vargam Mrugam {
    cheyyuka thudakkam(peru) { njan.peru = peru }      // constructor
    cheyyuka shabdam() { thirichu "..." }
    cheyyuka show() { thirichu "${njan.peru}: ${njan.shabdam()}" }
}

vargam Patti : Mrugam {
    cheyyuka shabdam() { thirichu "Bow" }
    cheyyuka show() { thirichu amma.show() + "!" }     // parent's version
}

kanikkuka Patti("Tommy").show()                        // Tommy: Bow!
```

Fields are created by assigning to `njan`. Reading one that does not exist is
an error, which catches typing mistakes. `aano(x, Mrugam)` tests the class.

## Errors

```mang
shramikkuka {
    eriyuka "text"                       // or: eriyuka {message: "...", code: 42}
} pidikkuka (e) {
    kanikkuka e.message
} avasanam {
    kanikkuka "always runs"
}
```

Runtime errors and thrown strings arrive as `{message, line, file, trace}`.
A thrown map or instance arrives unchanged. An uncaught error is printed with
its line and call trace, and the program exits with code 1.

## Modules

```mang
ithu shapes = ulpeduthuka "lib/shapes.mang"
kanikkuka shapes.area(2, 3)
```

The path is relative to the importing file and must be a literal string. A
module runs once, however often it is imported. Everything at its top level is
exported except names starting with `_`. Exports are copied when the module
finishes, so share changing state through functions. Circular imports are an
error.

## Time travel

`pandu x`, `pandu x 3`, `orma x`, `madakkuka x 2`: see
[time-travel.md](time-travel.md).

## Operators, tightest first

| Operators | Notes |
|---|---|
| `f(x)` `a[i]` `a.b` `a?.b` `a?.[i]` | `?.` gives `illa` when `a` is `illa`. A line may start with `.` to continue a chain |
| `-x` `!x` | |
| `*` `/` `%` | dividing by zero is an error |
| `+` `-` | `+` also joins strings (converting the other side) and arrays |
| `<` `>` `<=` `>=` | two numbers or two strings |
| `==` `!=` | any values; arrays and maps compare by content |
| `&&` | gives `sheri` or `thetu`; stops early |
| `\|\|` | gives `sheri` or `thetu`; stops early |
| `??` | the right side if the left is `illa` |
| `c ? a : b` | |

## Grammar (EBNF)

```ebnf
program     = { statement } ;
block       = "{" { statement } "}" ;
statement   = "ithu" IDENT { suffix } assign expr
            | ( "puthiya" | "sthiram" ) IDENT "=" expr
            | target assign expr
            | "kanikkuka" expr
            | "engil" "(" expr ")" block [ "illengil" ( block | if-statement ) ]
            | "vare" "(" expr ")" block
            | "oro" "(" IDENT [ "," IDENT ] "ithil" expr ")" block
            | "cheyyuka" IDENT params block
            | "vargam" IDENT [ ":" expr ] "{" { "cheyyuka" name params block } "}"
            | "shramikkuka" block [ "pidikkuka" [ "(" IDENT ")" ] block ] [ "avasanam" block ]
            | "eriyuka" expr | "thirichu" [ expr ]
            | "avasanipikkuka" | "thodaruka"
            | "madakkuka" IDENT [ NUMBER ]
            | expr ;
assign      = "=" | "+=" | "-=" | "*=" | "/=" | "%=" ;
params      = "(" [ param { "," param } ] ")" ;
param       = IDENT [ "=" expr ] | "..." IDENT ;      (* ... only as the last one *)

expr        = coalesce [ "?" expr ":" expr ] ;
coalesce    = or { "??" or } ;
or          = and { "||" and } ;
and         = cmp { "&&" cmp } ;
cmp         = add { ( "==" | "!=" | "<" | ">" | "<=" | ">=" ) add } ;
add         = mul { ( "+" | "-" ) mul } ;
mul         = unary { ( "*" | "/" | "%" ) unary } ;
unary       = ( "-" | "!" ) unary | primary { suffix | call } ;
suffix      = "[" expr "]" | "." name | "?." name | "?." "[" expr "]" ;
call        = "(" [ expr { "," expr } ] ")" ;
primary     = NUMBER | STRING | "sheri" | "thetu" | "illa" | IDENT
            | [ "shreni" ] "[" [ expr { "," expr } ] "]"
            | "{" [ entry { "," entry } ] "}"
            | "cheyyuka" params block
            | "ulpeduthuka" ( STRING | "(" STRING ")" )
            | "pandu" IDENT [ NUMBER ] | "orma" IDENT
            | "(" expr ")" ;
entry       = ( name | STRING | NUMBER | "[" expr "]" ) ":" expr | IDENT | "..." expr ;
```
