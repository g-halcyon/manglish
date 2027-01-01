# Semantic Analysis & Runtime

Types are checked while the program runs. Before that, one static pass, the
**resolver**, decides where every variable lives.

## Values and memory

A `Value` is 16 bytes: a type tag plus a number, a boolean or a pointer. Heap
objects are reference counted, so memory is released immediately. Reference
counting alone cannot free cycles (a closure stored in a variable it
captures), so a **cycle collector** runs when the number of objects has
doubled. It subtracts the references that come from other objects; whatever
has none left from outside is garbage.

Strings are changed in place when nobody else holds them, which makes building
text with `s += x` linear. Maps are insertion-ordered hash tables; those with
fewer than nine entries are simply scanned.

## The resolver

Each function call has an activation record (`Env`), an array of slots linked
to the enclosing one. The resolver turns each name into *(hops outward, slot)*.

`ithu x` inside a function updates an outer `x` if that exists **at that
moment** and creates a local one otherwise. That cannot be decided in advance,
so a reference holds a short list of candidate slots, innermost first, and the
first one already assigned is used. Usually there is only one.

A block gets its own `Env` only when it declares variables *and* contains a
function that could capture them. That is what gives each round of an `oro`
loop its own variable without slowing down other loops.

### History elision

Every variable *may* time-travel, but storing every value of every variable
would make a server grow forever. The resolver marks the variables named in a
`pandu`, `orma` or `madakkuka`; only those keep history. In the interactive
prompt all top-level variables do, as the question may still come.

## Execution

`exec` runs statements and returns how they ended (normally, break, continue
or return); `eval` computes expressions. C++ exceptions are used only for
Manglish errors. Recursion is limited by the real stack size, and running out
is an ordinary error.

## Errors

`ScriptError` carries the message, file, line, thrown value and call trace.
Common checks:

| Check | Message |
|---|---|
| undefined variable / function | `… kandilla` |
| operand types | `… number-il mathram`, `'+' ivide pattilla` |
| division by zero | `poojyam kondu harikkaruth` |
| index out of range | `… index purathu` |
| member of `illa` | `illa-yil ninnu … edukkaan pattilla` |
| wrong number of arguments | `… arguments venam` |
| assigning to a constant | `… sthiram aanu` |
| too little history | `charithram athra neelamilla` |
| too deep recursion | `recursion valare aazham` |

`manglish check file.mang` reports syntax errors and names that are never
defined, without running the program.

## Conversions

- `+` with a string on either side converts the other side.
- `==` compares a boolean with a number numerically; other values of different
  types are never equal.
- Nothing else is converted implicitly. Use `akkam` and `vakku`.
