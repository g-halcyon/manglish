# Manglish 🌴

[![CI](https://github.com/g-halcyon/manglish/actions/workflows/ci.yml/badge.svg)](https://github.com/g-halcyon/manglish/actions/workflows/ci.yml)

**A Malayalam-flavoured programming language for real programs: whole web apps,
command-line tools and desktop apps. With time-travelling variables.**

```mang
ithu d = db.open("notes.db")
d.run("CREATE TABLE IF NOT EXISTS notes (id INTEGER PRIMARY KEY, text TEXT)")

ithu app = http.server()

app.get("/notes", cheyyuka() { thirichu d.query("SELECT * FROM notes") })

app.post("/notes", cheyyuka(req) {
    ithu text = tharam(req.json) == "nighandu" ? req.json.text : illa
    engil (tharam(text) != "vakku") { thirichu http.response(400, {error: "text is required"}) }
    ithu r = d.run("INSERT INTO notes (text) VALUES (?)", [text])
    thirichu http.response(201, {id: r.lastId})
})

kanikkuka "http://localhost:8080"
app.listen(8080)
```

That is a complete JSON API with a database. Nothing to install, no packages
to download: the HTTP server, SQLite, JSON, password hashing, tests and a
bundler that produces one executable are all part of the language.

The page is written in Manglish too, without HTML files or JavaScript. The
server sends it with `app.page("/", "client.mang")`:

```mang
ithu notes = http.get("/notes").json

cheyyuka add(e) {
    http.post("/notes", {text: e.data.text})
    notes = http.get("/notes").json
}

page.show(cheyyuka() {
    thirichu html.main(
        html.form({onSubmit: add}, html.input({name: "text"}), html.button("Add")),
        html.ul(notes.map(cheyyuka(n) { thirichu html.li({key: n.id}, n.text) })))
})
```

Keywords follow Malayalam words: `ithu` ("this") assigns, `kanikkuka` ("show")
prints, `engil` ("if") branches, `thirichu` ("return") returns. Even the error
messages are bilingual: `Ayyo! Line 3: poojyam kondu harikkaruth (division by zero)`.

**Try it in your browser:** a [chat](https://g-halcyon.github.io/manglish/) (preview without a server)
and a [graph calculator](https://g-halcyon.github.io/manglish/calculator.html), both written in Manglish.

## ✨ What makes it different

**Kaala Sanchari — time-travelling variables.** Every variable automatically
remembers its entire assignment history, with first-class syntax to use it:

| | |
|---|---|
| `pandu x` / `pandu x 3` | the value x had 1 / 3 assignments ago |
| `orma x` | x's full timeline as an array |
| `madakkuka x 2` | rewind x by two assignments — real undo, built into the language |

Deltas without temp variables, undo logic for free, debugging by printing a
variable's whole life. No mainstream language has this as a built-in.
Only variables that use it store their past, so everything else costs nothing.
[Read more →](docs/time-travel.md)

**Self-hosted.** There is also a compiler written in Manglish itself
([selfhost/compiler.mang](selfhost/compiler.mang)). It translates a subset of
the language to C++, and CI checks that its output matches the interpreter's.
[How the bootstrap works →](docs/self-hosting.md)

## 🧰 What you can build

| | |
|---|---|
| **Backends** | routing, JSON, WebSockets, cookies, uploads, static files, CORS, signed sessions, SQLite with transactions. Start with the [backend guide](docs/backend-guide.md) |
| **Web pages** | interactive pages that run in the browser, from a small counter to a full app, also as one HTML file. Start with the [web app guide](docs/web-guide.md) |
| **Tools** | files, processes, HTTP client, regular expressions, background tasks. `manglish build` turns a program into one executable |
| **Desktop apps** | `janala_*` windows, buttons and text boxes (Windows), as in the [GUI calculator](apps/calculator_gui.mang) |

A full example is the [todo server](apps/todo_server/main.mang): accounts,
sessions, a database, the page in the browser and end-to-end tests, all in
Manglish. The [graph calculator](apps/graph_calculator/client.mang) is a page that
needs no server.

The [chat](apps/chat/README.md) holds 10,000 people at once. A load test, also in
Manglish, proves it on GitHub's computers for every change.

```mang
vargam Mrugam {
    cheyyuka thudakkam(peru) { njan.peru = peru }
    cheyyuka show() { thirichu "${njan.peru}: ${njan.shabdam()}" }
}
vargam Patti : Mrugam { cheyyuka shabdam() { thirichu "Bow!" } }

oro (m ithil [Patti("Tommy"), Patti("Kuttan")]) { kanikkuka m.show() }

shramikkuka { eriyuka "pani kitti" } pidikkuka (e) { kanikkuka "Pidichu: " + e.message }
```

## 🚀 Quick start

**Windows** needs the [Visual Studio Build Tools](https://visualstudio.microsoft.com/downloads/)
(C++ workload):

```bat
git clone https://github.com/g-halcyon/manglish.git
cd manglish
build.bat
manglish examples\hello.mang
```

**Linux and macOS** need a C++17 compiler:

```sh
git clone https://github.com/g-halcyon/manglish.git
cd manglish
./build.sh
./manglish examples/hello.mang
```

Then try:

```sh
manglish                                  # interactive prompt
manglish examples/timetravel.mang         # time travel
manglish apps/todo_server/main.mang       # the todo server, on localhost:8080
manglish web apps/graph_calculator/client.mang   # a page, on localhost:8080
manglish test .                           # run all tests
manglish build app.mang -o app            # make a standalone executable
```

## 📚 Documentation

| | |
|---|---|
| [Getting started](docs/getting-started.md) | build it and write a first program |
| [Language reference](docs/language-reference.md) | every keyword, operator and rule |
| [Standard library](docs/standard-library.md) | every function and module |
| [Backend guide](docs/backend-guide.md) | from a first route to deployment |
| [Web app guide](docs/web-guide.md) | pages in the browser without JavaScript |
| [Time travel](docs/time-travel.md) | the feature no other language has |
| [Internals](docs/architecture.md) | how the runtime works |
| [Changelog](CHANGELOG.md) | what is new, and what may affect older programs |

## ⚠️ Know the limits

Manglish is young. The server has no HTTPS of its own (put it behind a proxy),
and no database driver besides SQLite. Manglish code runs on one
core at a time, GUI windows are Windows-only, and there is no package manager.

## 🤝 Contributing

Contributions of every size are welcome, from fixing a typo to writing a
library. See [CONTRIBUTING.md](CONTRIBUTING.md).

## 📄 License

[MIT](LICENSE) — use it, fork it, teach with it.
