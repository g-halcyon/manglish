# Building a Backend

This guide builds a small JSON API, then covers what you need before putting
one on the internet. For a complete application with accounts, sessions, tests
and a web page, read [apps/todo_server](../apps/todo_server/main.mang).

## A first server

```mang
ithu app = http.server()

app.get("/", cheyyuka() { thirichu "Namaskaram!" })
app.get("/users/:id", cheyyuka(req) { thirichu {id: req.params.id} })

app.listen(8080)
```

`manglish server.mang`, then open <http://localhost:8080/users/7>. Maps and
arrays become JSON, strings become plain text.

## Storing data

```mang
ithu d = db.open(file.join(os.dir, "notes.db"))
d.run("CREATE TABLE IF NOT EXISTS notes (id INTEGER PRIMARY KEY, text TEXT NOT NULL)")

ithu app = http.server()

app.get("/notes", cheyyuka() { thirichu d.query("SELECT * FROM notes ORDER BY id") })

app.post("/notes", cheyyuka(req) {
    ithu text = tharam(req.json) == "nighandu" ? req.json.text : illa
    engil (tharam(text) != "vakku" || text.trim() == "") {
        thirichu http.response(400, {error: "text is required"})
    }
    ithu r = d.run("INSERT INTO notes (text) VALUES (?)", [text.trim()])
    thirichu http.response(201, {id: r.lastId, text: text.trim()})
})

app.delete("/notes/:id", cheyyuka(req) {
    ithu gone = d.run("DELETE FROM notes WHERE id = ?", [req.params.id]).changes
    thirichu gone ? illa : http.response(404, {error: "no such note"})
})

app.listen(8080)
```

Two habits matter here. Check the *type* of everything in `req.json`, because a
client can send anything. And pass values as `?` parameters, which makes SQL
injection impossible.

## Checks that run before every request

```mang
app.use(cheyyuka(req) {
    os.error("${req.method} ${req.path}")                       // a log line
    engil (req.path.startsWith("/admin") && !isAdmin(req)) {
        thirichu http.response(403, {error: "not allowed"})     // stops here
    }
})
```

## Signing in

Store `crypto.hashPassword(password)`, never the password. After
`crypto.verifyPassword` succeeds, hand out a signed token in a cookie:

```mang
ithu token = crypto.signToken({user: user.id}, secret, 86400)
thirichu http.response(200, {ok: sheri}, {"Set-Cookie": http.cookie("session", token, {maxAge: 86400, secure: sheri})})
```

On later requests, `crypto.verifyToken(req.cookies.session ?? "", secret)`
returns the map, or `illa` if it was forged or has expired.

## The page

`app.page("/", "client.mang")` serves a page written in Manglish, see the
[web app guide](web-guide.md). `app.static("/", file.join(os.dir, "public"))`
serves files made with anything else.

## Calling other services

```mang
app.get("/weather/:city", cheyyuka(req) {
    ithu r = http.get("https://example.com/weather?q=" + http.encode(req.params.city), {timeout: 5000})
    engil (!r.ok) { thirichu http.response(502, {error: "weather service failed"}) }
    thirichu r.json
})
```

Other requests keep being served while this one waits. `task.all` makes several
calls at the same time.

## Live connections

With a WebSocket the server can speak first. The handler gets the socket and the
request. A room sends one message to everybody in it, however many they are; who
leaves is removed by itself.

```mang
ithu everybody = http.room()

app.socket("/chat", cheyyuka(ws, req) {
    engil (!req.query.name) { thirichu http.response(400, {error: "name is required"}) }
    everybody.add(ws)
    ws.onMessage(cheyyuka(text) { everybody.send("${req.query.name}: ${text}") })
    ws.onClose(cheyyuka() { everybody.send("${req.query.name} poyi") })
})
```

- Returning `http.response(...)` refuses the connection. `app.use` runs first, so
  sign-in checks work as for any request.
- Pages of other sites are refused, unless allowed with `app.cors(...)`.
- Check what arrives like any other input, and limit how often one person may send.
- Messages of one socket are handled in order, one at a time.

The [chat](../apps/chat/app.mang) is a complete example, tested with 10,000 people.

## Testing

Build the server in a function in its own module, then start it on a free port:

```mang
ithu app = ulpeduthuka("app.mang").create(db.open(":memory:"))
ithu base = "http://127.0.0.1:${app.start(0)}"

test.run("notes start empty", cheyyuka() {
    test.equal(http.get(base + "/notes").json, [])
})

app.stop()
```

## Deploying

1. `manglish build main.mang -o myapp` packs the program and its modules into
   one executable, including pages served with `app.page("/", "client.mang")`.
   Files served with `app.static` are not included; keep them next to
   it and refer to them through `os.dir`. Build on the system you deploy to.
2. Read settings from the environment: `akkam(os.env("PORT", "8080"))`.
3. Put a reverse proxy such as Caddy or nginx in front for **HTTPS**, which the
   server does not do itself. Then keep listening on `127.0.0.1` and use
   `secure: sheri` cookies. Behind a proxy `req.ip` is the proxy's address.

## What to expect

- Waiting connections cost a little memory but no thread; the limit is 50,000.
  Handlers run one at a time but step aside whenever they wait, so I/O-heavy
  services do well and CPU-heavy ones use a single core.
- Every connection is an open file. On Linux, raise the limit for the server if you
  expect many (`ulimit -n 65536`).
- HTTP/2, streaming responses and drivers for databases other than
  SQLite are not available yet.
