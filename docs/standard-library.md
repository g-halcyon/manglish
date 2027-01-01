# Standard Library

Keywords are Malayalam; library names are the short English technical terms
Malayalam-speaking programmers already use (`json.parse`, `http.get`).

Everything here is available without an import. A variable of yours with the
same name takes priority, so `ithu time = time.now()` is fine.

- [Global functions](#global-functions) · [Strings](#strings) · [Arrays](#arrays) · [Numbers](#numbers) · [Maps](#maps)
- [http](#http) · [db](#db) · [json](#json) · [file](#file) · [os](#os) · [task](#task)
- [crypto](#crypto) · [regex](#regex) · [math](#math) · [time](#time) · [test](#test)
- [html](#html) · [page](#page) · [storage](#storage) · [js](#js) · [GUI](#gui-janala)

`[x]` marks an optional argument.

## Global functions

| Function | Meaning |
|---|---|
| `parayuka([prompt])` | read a line; numeric input becomes a number |
| `neelam(x)` | length of a string (bytes), array or map |
| `vakku(x)` / `akkam(x [, fallback])` | to string / to number. `akkam` fails on non-numbers unless a fallback is given |
| `tharam(x)` | type name: `akkam vakku sathyam shreni nighandu cheyyuka vargam illa`, or the class name |
| `aano(x, Class)` | is `x` an instance of the class or a subclass? |
| `urappaakkuka(cond [, message])` | assert: fail with the message when `cond` is false |
| `range(end)` / `range(start, end [, step])` | array of numbers; `end` is not included |
| `copy(x)` | shallow copy of an array or map |
| `chr(n)` | one-byte string |
| `vayikkuka(path)` / `ezhuthuka(path, text)` | read / write a file |
| `vidarthuka(s, sep)` / `cherukka(arr, sep)` | split / join |
| `kandupidikka(s, start, len)` | substring |
| `koottuka(arr, x)` | append |

## Strings

Strings are immutable bytes holding UTF-8. `length`, indexing and positions
count **bytes**; use `chars()` or `oro` to work with whole characters.

`s.length`, `upper() lower() trim()`, `split(sep)`, `lines()`, `chars()`,
`replace(from, to)` (every occurrence), `indexOf(x [, from])`, `lastIndexOf(x)`
(−1 when missing), `contains(x) startsWith(x) endsWith(x)`,
`slice(start [, end])` (negative counts from the end), `repeat(n)`,
`padStart(width [, fill]) padEnd(width [, fill])`, `code([i])` (byte value),
`toNumber([fallback])` (`illa` when not numeric), `escapeHtml()`.

`upper` and `lower` change A–Z only.

## Arrays

| | |
|---|---|
| change the array | `push(x, ...) pop() shift() insert(i, x) removeAt(i)` |
| return something new | `slice([start [, end]]) reverse() sort([compare]) map(f) filter(f)` |
| search | `indexOf(x) contains(x) find(f) findIndex(f) some(f) every(f)` |
| combine | `join([sep]) sum() reduce(f, start) each(f)` |

`arr.length` is the size. Callbacks receive the item, and its index if they
declare a second parameter. `sort` is stable; `compare(a, b)` returns a
negative, zero or positive number.

```mang
ithu names = users.filter(cheyyuka(u) { thirichu u.active }).map(cheyyuka(u) { thirichu u.name })
ithu byAge = users.sort(cheyyuka(a, b) { thirichu a.age - b.age })
```

## Numbers

`x.fixed(2)` gives text with exactly two decimals. All numbers are 64-bit
floats, so whole numbers are exact up to 9,007,199,254,740,992.

## Maps

Maps keep insertion order, and keys are strings (number keys are converted).
Maps have no methods, so a key such as `"keys"` arriving in user data can
never get in the way. Use these functions; they work on instances too:

`keys(m)`, `values(m)`, `has(m, key)`, `remove(m, key)`, `neelam(m)`, `copy(m)`.

A missing key reads as `illa`: `m.port ?? 8080`.

## http

### Server

See the [backend guide](backend-guide.md) for a walkthrough.

| `ithu app = http.server()` | |
|---|---|
| `app.get(path, f)` `post put patch delete any` | add a route. `:name` matches one segment, a final `*` the rest. The first matching route wins |
| `app.use(f)` | run before every request; returning anything but `illa` answers it |
| `app.static(urlPrefix, folder)` | serve files; dotfiles and paths outside the folder are refused |
| `app.socket(path, f(ws, req))` | accept [WebSockets](#websockets); returning a response refuses |
| `app.page(path, file)` | serve a Manglish program as a page for the browser; `file` is relative to the calling file. See the [web app guide](web-guide.md) |
| `app.onError(f(error, req))` / `app.onMissing(f(req))` | custom 500 / 404 answers |
| `app.cors([origin])` | allow browser requests from another origin (default `*`) |
| `app.maxBody(bytes)` | largest accepted body (default 10 MB) |
| `app.listen(port [, host])` | serve until stopped. The default host is `127.0.0.1`; use `"0.0.0.0"` to accept outside traffic |
| `app.start(port [, host])` | serve in the background; returns the port (0 picks a free one) |
| `app.stop()` | stop accepting requests |

A request is a map: `method path params query headers cookies body json form
files ip`. Header names are lower-case. `json` is the parsed body for
`application/json`; invalid JSON is answered with a 400. `files` holds uploads
as `{name, filename, type, data}`.

| Handler returns | Client gets |
|---|---|
| a map, array, number or boolean | 200 with JSON |
| a string | 200 with plain text |
| nothing / `illa` | 204 |
| an `html` element | 200 with that page |
| `http.html(text or element [, status])` | HTML. In text, escape values from users: `name.escapeHtml()` |
| `http.response(status [, body [, headers]])` | exactly that; an array header value is sent as several headers |
| `http.redirect(url [, status])` | a redirect |
| *(an error)* | 500 without details; the details go to stderr |

`http.cookie(name, value [, options])` builds a `Set-Cookie` value. Options:
`maxAge path domain secure httpOnly sameSite`. It is `HttpOnly` and
`SameSite=Lax` unless you say otherwise.

### Client

`http.get(url [, options])`, `http.delete(url [, options])`,
`http.post(url, body [, options])`, `put`, `patch`, and
`http.request(method, url [, body [, options]])`.

Options are `{headers: {...}, timeout: ms}` (30 seconds by default). A map or
array body is sent as JSON. The result is `{status, ok, headers, body, json}`.
Error statuses do not throw; failing to get an answer does.

`http.encode(s)` / `http.decode(s)` escape text for use in a URL.

On Linux and macOS the client uses the system's libcurl.

### WebSockets

`http.socket(url [, {headers}])` connects and returns a socket, or fails. Outside the
browser the address starts with `ws://`; in the browser it may also be `wss://` or
relative. `app.socket` gives the same kind of socket to the server.

| Socket | |
|---|---|
| `ws.send(value)` | send text; anything else is sent as JSON. `thetu` if the connection is closed |
| `ws.onMessage(f(text))` | called for each message, in order |
| `ws.onClose(f(code, reason))` | called once at the end, whoever closed it |
| `ws.close([code [, reason]])` | say goodbye; codes of your own are 3000 to 4999 |
| `ws.open()` | can it still send? |

| `ithu room = http.room()` | only outside the browser |
|---|---|
| `room.add(ws)` / `room.remove(ws)` | closed sockets leave by themselves |
| `room.send(value [, except])` | to all, or all but one; returns how many |
| `room.count()` | number of sockets |

A message has at most 1 MB and is always text (use `crypto.base64` for other data).
A client that does not take its messages is disconnected after 4 MB.

## db

SQLite, using the copy that comes with the operating system.

```mang
ithu d = db.open("app.db")                       // or ":memory:"
d.run("CREATE TABLE IF NOT EXISTS notes (id INTEGER PRIMARY KEY, text TEXT)")
ithu r = d.run("INSERT INTO notes (text) VALUES (?)", ["namaskaram"])
kanikkuka r.lastId                               // also r.changes
kanikkuka d.query("SELECT * FROM notes WHERE id > :min", {min: 0})   // array of maps
kanikkuka d.one("SELECT * FROM notes WHERE id = ?", [1])             // first row or illa
```

**Always pass values as parameters**, never with `${...}` inside the SQL.
Booleans are stored as 0 and 1.

`d.transaction(f)` commits when `f` returns and rolls back when it throws.
Other requests using the same connection wait until it ends. `d.close()`
closes the database. Foreign keys are enforced.

## json

`json.parse(text)`, `json.stringify(value [, indent])`. `illa` is `null`.

## file

`read(path) write(path, text) append(path, text) exists isDir size list(folder)
mkdir(path) remove(path) rename(from, to) copy(from, to)`, and for paths
`join(a, b, ...) name(p) ext(p) dir(p)`. `remove` deletes a file or an *empty*
folder.

## os

`os.env(name [, fallback])`, `os.exit([code])`, `os.error(text)` (print to
stderr), `os.exec(command)` → `{code, output}`, `os.cwd()`, `os.dir` (folder
of the main program), `os.platform` (`windows linux macos`), `os.version`,
`os.exe`. Command-line arguments are in `ARGS`.

Never build an `os.exec` command from user input: it runs in the shell.

## task

| | |
|---|---|
| `task.run(f, args...)` | start `f` in the background; returns a task |
| `t.wait()` | its result, or its error thrown here |
| `task.all([f, g, ...])` | run side by side, return all results |
| `task.sleep(ms)` | pause this task only |
| `task.every(ms, f)` | repeat until `.stop()` |

Tasks overlap while they **wait** (network, sleep, processes). Manglish code
itself runs one piece at a time and only switches at such waits, so
`count += 1` needs no lock, but heavy calculation does not get faster. The
program ends once every task has finished.

## crypto

| | |
|---|---|
| `hashPassword(p)` / `verifyPassword(p, hash)` | salted PBKDF2-SHA256; deliberately slow |
| `signToken(map, secret [, seconds])` / `verifyToken(token, secret)` | JWT (HS256). `verifyToken` gives `illa` when forged or expired. The content is signed, not hidden |
| `sha256(s)` `hmac(key, s)` | hex text |
| `randomHex(bytes)` `uuid()` | secure random values |
| `base64(s)` `unbase64(s)` | |
| `equal(a, b)` | constant-time comparison for secrets |

## regex

JavaScript-style patterns; backtick strings avoid double backslashes. The
last argument may be `"i"` to ignore case.

`regex.test(pattern, text)`, `match(pattern, text)` → `{text, index, groups}`
or `illa`, `matchAll(pattern, text)`, and `replace(pattern, text, with)` where
`with` is text (`$1` for groups) or a function of the match.

## math

`pi e floor ceil round(x [, digits]) abs sqrt pow min max sin cos tan atan2 exp
log log10 random() randomInt(low, high)`. Not for secrets; use `crypto`.

## time

Times are milliseconds since 1970. `now()`, `iso([ms])` (UTC text),
`parse(iso)`, `format(ms, "YYYY-MM-DD HH:mm:ss")` and `parts([ms])` (both local
time), and `clock()` for measuring durations.

## test

Put tests in files ending in `_test.mang` and run `manglish test [folder]`.

```mang
test.run("addition", cheyyuka() {
    test.equal(1 + 1, 2)
    test.ok(3 > 2)
    test.throws(cheyyuka() { thirichu 1 / 0 }, "division by zero")
})
```

## html

Elements for pages, in the browser and on the server. The
[web app guide](web-guide.md) explains them.

| Function | Meaning |
|---|---|
| `html.div([attributes,] content...)` | an element; the same for every HTML tag and the common SVG ones |
| `html.tag(name [, attributes], content...)` | an element with any other name |
| `html.raw(text)` | HTML you trust, not escaped |
| `html.render(content)` | the HTML as text |

Text and attribute values are escaped. Events must be functions, and
`javascript:` addresses are refused.

## page

Only in the browser.

| Function | Meaning |
|---|---|
| `page.show([selector,] f)` | show what `f()` returns in the page, or in one element of it, and again after every event |
| `page.refresh()` | draw again now |
| `page.title([text])` | read or set the title |
| `page.css(text)` | add a style sheet |
| `page.find(selector)` | the first matching element, as a [JavaScript object](#js), or `illa` |
| `page.on(event, f(e))` | an event of the whole window, such as `"keydown"` or `"resize"` |
| `page.path()` / `page.query()` | the path, and the query as a map |
| `page.go(url)` | change the address and draw again; another site is opened normally |

## storage

Only in the browser: `storage.set(key, value)`, `storage.get(key [, fallback])`,
`storage.remove(key)`. Values are kept as JSON in the browser's local storage.

## js

Only in the browser: `js.get("window.innerWidth")`, `js.set(path, value)`,
`js.call("navigator.clipboard.writeText", text)` and `js.new("Date", 0)`. Numbers, text,
arrays and maps are converted. Other objects keep `get(path)`, `set(path, value)`
and `call(path, ...)`. A promise is waited for.

## GUI (janala)

Windows only, one window per program. Coordinates are design units: the window
is DPI-aware and every control scales as it is resized.

| Function | Meaning |
|---|---|
| `janala(title, w, h)` | create the window |
| `janala_button(x, y, w, h, label, f)` | `f` (a function or its name) receives the label |
| `janala_label(x, y, w, h, text)` | static text |
| `janala_input(...)` / `janala_area(...)` | one-line / multi-line text box |
| `janala_display(...)` | large right-aligned read-only box |
| `janala_get(id)` / `janala_text(id, text)` | read / replace a control's text |
| `janala_message(title, text)` | message box |
| `janala_run()` | handle events until the window is closed |

Set `MANGLISH_GUI_DEBUG` to trace events.
