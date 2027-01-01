# Web App Guide

Manglish also runs in the browser. You write the page, its behaviour and the
server in one language, without HTML files and without JavaScript.

## A first page

```mang
ithu n = 0

page.title("Counter")
page.show(cheyyuka() {
    thirichu html.main(
        html.h1("Ennam: ", n),
        html.button({onClick: cheyyuka() { n += 1 }}, "+1"))
})
```

Save it as `counter.mang` and start it:

```sh
manglish web counter.mang                  # open http://localhost:8080
manglish web counter.mang -o counter.html  # or write one file that works anywhere
```

Reload the page to see your changes. Mistakes are shown on the page while you
work on `localhost`; visitors of a published site never see them.

`page.show` takes a function that returns what the page should look like *now*.
After every event the function runs again and only the differences are applied,
so you change variables and never have to update the page yourself. Focus,
scrolling and typed text survive.

## Elements

Every HTML tag is a function: `html.div(...)`, `html.h1(...)`, `html.svg(...)`.

```mang
ithu names = ["Anu", "Binu"]
ithu busy = thetu
ithu view = html.section({class: "people", hidden: busy},
    html.h2("People"),
    html.ul(names.map(cheyyuka(name) { thirichu html.li({key: name}, name) })),
    busy ? html.p("Loading...") : illa)
```

- If the first argument is a map, it holds the attributes. Everything after it
  is content: elements, text, numbers, or arrays of them.
- `illa`, `sheri` and `thetu` as content show nothing. Choose with `? :`; the
  result of `a && b` is always true or false, never an element.
- An attribute that is `illa` or `thetu` is left out. `style` may be a map.
- Text is always escaped. `<b>` typed by a user appears as those characters.
  `html.raw(text)` switches that off for HTML you trust.
- Give items of a changing list a `key`, so each keeps its own element.
- `html.tag("my-tag", ...)` makes any other element.

If a value from outside could be a map, for example part of a JSON answer, put
`{}` before it: `html.p({}, value)`. Otherwise it would be taken for attributes.

## Events

An attribute starting with `on` takes a function: `onClick`, `onInput`,
`onChange`, `onKeydown`, `onSubmit` and every other browser event. It may accept
one argument, a map:

| Key | Meaning |
|---|---|
| `value` `checked` | the state of the input it happened on |
| `key` `ctrl` `shift` `alt` | keyboard; `ctrl` is also Cmd on a Mac |
| `x` `y` | position inside the element |
| `data` | the fields of a submitted form, by `name` |
| `target` | the element, see [below](#everything-else-a-browser-can-do) |
| `prevent()` | do not do what the browser would do by itself |

```mang
ithu name = ""
ithu greeting = ""

page.show(cheyyuka() {
    thirichu html.form({onSubmit: cheyyuka(e) { greeting = "Namaskaram, " + e.data.name }},
        html.input({name: "name", required: sheri}),
        html.button("OK"),
        html.p(greeting))
})
```

Forms never reload the page. If you set an input's `value`, also store what the
user types (`onInput: cheyyuka(e) { name = e.value }`), or the next redraw puts
the old text back. Without `value`, the input looks after itself.

## Talking to a server

`http` works as on the server. Addresses may be relative, and cookies for your
own site are sent along.

```mang
ithu notes = []

cheyyuka load() { notes = http.get("/notes").json }

cheyyuka add(e) {
    http.post("/notes", {text: e.data.text})
    e.target.call("reset")
    load()
}

page.show(cheyyuka() {
    thirichu html.main(
        html.form({onSubmit: add}, html.input({name: "text"}), html.button("Add")),
        html.ul(notes.map(cheyyuka(n) { thirichu html.li({key: n.id}, n.text) })))
})
load()
```

There are no promises or callbacks: the function simply waits, and the page
keeps working meanwhile. `task.sleep`, `task.run` and `task.all` work too. Only
the function given to `page.show` cannot wait, so load data before it or in an
event.

The server needs one line for the page:

```mang
ithu app = http.server()
app.page("/", "client.mang")        // next to this file
app.get("/notes", cheyyuka() { thirichu [{id: 1, text: "Hello"}] })
app.listen(8080)
```

`app.page` compiles the program, and again when you change it. `manglish build`
puts it into the executable. Modules imported with `ulpeduthuka` work in both
places, so the two sides can share code, such as validation.

**Everything in a page is public.** Visitors can read it and can send the server
any request they like. Keep secrets on the server and check all input there.

To hear from the server at any moment, for a chat or live numbers, open a
WebSocket. The [backend guide](backend-guide.md#live-connections) shows the other side.

```mang
ithu lines = []
page.show(cheyyuka() { thirichu html.ul(lines.map(cheyyuka(l) { thirichu html.li(l) })) })

ithu ws = http.socket("/chat")
ws.onMessage(cheyyuka(text) { lines.push(text) })
ws.onClose(cheyyuka() { lines.push("The connection is gone") })
ws.send("Namaskaram")
```

Connections do break, so a real page connects again after a while. The
[chat](../apps/chat/client.mang) shows how.

## More than one view

```mang
cheyyuka link(path, text) {
    thirichu html.a({href: path, onClick: cheyyuka(e) { e.prevent(); page.go(path) }}, text)
}
page.show(cheyyuka() {
    thirichu html.main(link("/", "Home"), link("/about", "About"),
        page.path() == "/about" ? html.h1("About") : html.h1("Home"))
})
```

`page.go` changes the address and redraws; the back button works. Serve the same
program for every address with `app.page("/*", "client.mang")`, as the last route.

## Remembering things

`storage.set(key, value)`, `storage.get(key [, fallback])` and
`storage.remove(key)` keep values in this browser, also after it is closed.

## Everything else a browser can do

`page.find("#box")` returns an element, and `js` reaches whatever the browser
offers. Elements and other JavaScript objects have `get`, `set` and `call`:

```mang
page.find("#name").call("focus")
ithu width = js.get("window.innerWidth")
js.call("navigator.clipboard.writeText", "copied")
js.call("setInterval", cheyyuka() { kanikkuka time.now() }, 1000)
```

If a call returns a promise, Manglish waits for its result.

## Pages made on the server

`html` also works on the server. A handler can return an element, or
`html.render(element)` gives the text. This suits pages without behaviour; event
functions are left out.

```mang
app.get("/hello/:name", cheyyuka(req) { thirichu html.h1("Hello ", req.params.name) })
```

## What is different in the browser

- `file`, `db`, `janala_*`, `http.server`, `os.exec` and most of `crypto` are not
  available, and using them is an error. `manglish web` warns about `file` and
  `db` when compiling.
- `kanikkuka` writes to the browser's console; `parayuka` asks in a small dialog.
- The last digit of `math.pow`, `math.sin` and the like can differ a little between
  browsers.
- Recursion is limited to a few thousand calls, less than outside the browser.
- The page contains its script, about 70 KB for the runtime plus your program. A strict
  `Content-Security-Policy` without inline scripts therefore blocks it.
  `manglish web app.mang -o app.js` writes only the script, to use from a page
  of your own.

Complete examples: the [graph calculator](../apps/graph_calculator/client.mang)
and the page of the [todo app](../apps/todo_server/client.mang).
