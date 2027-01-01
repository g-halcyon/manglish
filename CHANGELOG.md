# Changelog

## Unreleased

- **Manglish runs in the browser.** Pages, events, forms and requests to a server
  are written in Manglish, without HTML files or JavaScript. See the
  [web app guide](docs/web-guide.md).
  - `manglish web app.mang` runs a page; `-o app.html` saves it as one file
  - `app.page(path, file)` serves one from a Manglish server
  - new modules `html` (also on the server), `page`, `storage` and `js`
- **WebSockets and many users.** `app.socket(path, handler)`, `http.socket(url)` (also in
  the browser) and `http.room()` for sending to a group.
  - Idle connections no longer use a thread, and the limit went from 1,000 to
    50,000 connections.
  - New app: a [chat](apps/chat/README.md), tested with 10,000 people at once.
- New app: a [graph calculator](apps/graph_calculator/client.mang), and the page of
  the todo app is now Manglish too.
- Fixed: on Windows, `time` functions failed for dates before 1970.
- Fixed: `math.round` with many digits could add noise to exact numbers
  (`math.round(512, 12)` gave 512.000000000001).

## 3.0.0

Manglish grows from a teaching language into one you can build and ship
applications with. Existing programs keep working, apart from the changes
listed at the end.

### Language

- **Maps** `{peru: "Anu", vayassu: 30}` with `m.key` and `m["key"]`, nested
  assignment (`a.b[0].c = 1`), and spread (`{...other, x: 1}`)
- **First-class functions**: closures, anonymous functions, local functions,
  default (`b = 2`) and rest (`...more`) parameters
- **Classes**: `vargam Child : Parent`, with `njan` (this), `amma` (super) and
  the constructor `thudakkam`
- **Error handling**: `shramikkuka` / `pidikkuka` / `avasanam` / `eriyuka`
  (try / catch / finally / throw), and call traces on uncaught errors
- **Modules**: `ithu lib = ulpeduthuka "lib.mang"`
- **`oro (x ithil list)`** loops over arrays, maps and strings
- `puthiya` (local variable), `sthiram` (constant), `illa` (null)
- `+=` and friends, `x = 5` without `ithu` for existing variables, `?:`, `??`, `?.`
- `"Hi ${peru}"` interpolation, raw strings in backticks, `[1, 2]` arrays,
  `/* */` comments, hex and exponent numbers, Malayalam identifiers

### Library

- `http` server and client, `db` (SQLite), `json`, `file`, `os`, `task`
  (background work), `crypto`, `regex`, `math`, `time`, `test`
- Methods on strings, arrays and numbers
- `janala_area` and `janala_message`; button handlers can be functions

### Tools

- `manglish build app.mang` makes a standalone executable
- `manglish test`, `manglish check`, and an interactive prompt
- **Linux and macOS** support (everything except GUI windows)

### Runtime

- About 10 times faster on function calls and loops
- History is stored only for variables that use `pandu`, `orma` or
  `madakkuka`, so long-running programs no longer grow without limit
- The self-hosted compiler now short-circuits `&&` and `||`

### Changes that can affect existing programs

- New reserved words: `illa oro ithil puthiya sthiram vargam shramikkuka
  pidikkuka avasanam eriyuka ulpeduthuka`
- A function without `thirichu` returns `illa` instead of `0`
- Numbers print in full instead of being cut to six digits (`12345.67` used to
  print as `12345.7`). Use `math.round(x, 2)` or `x.fixed(2)` for display
- `${` inside a string starts an interpolation; write `\${` for the plain text
- `akkam("12abc")` is an error instead of `12`
- Your own function now wins over a builtin with the same name
- `manglish` without arguments starts the prompt instead of printing usage
