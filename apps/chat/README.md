# Samsaram, a chat in Manglish

Rooms, live messages, recent history and automatic reconnecting. The
[server](app.mang) and the [page](client.mang) are both written in Manglish.

```sh
manglish apps/chat/main.mang                        # open http://localhost:8080
manglish test apps/chat
manglish apps/chat/load.mang 10000             # while the server is running
```

## 10,000 people

[load.mang](load.mang) connects 10,000 people, lets some of them talk and
fails if anybody misses a message. The "Chat" workflow repeats it on GitHub's
computers for every push to `main` and shows the result on the run's page.

Measured on one 16-thread Windows PC that ran the server and all 10,000 people:

| 20 messages a second | Deliveries a second | 99% arrive within | Lost |
|---|---|---|---|
| 5 rooms of 2,000 | 40,000 | 30 ms | 0 |
| 1 room of 10,000 | 200,000 | 96 ms | 0 |

The server used about 75 MB of memory. These are connections from the same
computer, so the delay of the internet comes on top.

## Putting it online

The page can live on GitHub Pages; the workflow puts it there. GitHub Pages only
serves files. Without a server the page is a preview in which visitors only see their
own messages. The server needs a computer of its own:

- **To try it:** open the repository in
  [GitHub Codespaces](https://codespaces.new/g-halcyon/manglish). The chat starts by
  itself on port 8080. To let others in, make the port public in the "Ports" tab.
  A codespace goes to sleep when you stop using it.
- **To keep it running:** any host that runs containers and allows WebSockets, with
  the [Dockerfile](Dockerfile), or a small Linux machine with a proxy for HTTPS as in
  the [backend guide](../../docs/backend-guide.md#deploying). Allow enough open files
  (`ulimit -n 65536`), one for each person.

To connect the page on GitHub Pages with your server, start the server with
`ORIGIN=https://<your name>.github.io`, and set the repository variable
`CHAT_SERVER` to its address, such as `wss://chat.example.com`.

Messages are kept in memory only: 50 per room, gone after a restart. There are no
accounts, so anybody can use any name. Each person can send five messages at once
and then one per second.
