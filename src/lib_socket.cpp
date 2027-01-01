// ============================================================================
//  WebSockets, and the threads behind the server.
//
//  Watchers: up to four threads that do all waiting. Each polls its share of the
//  connections: idle HTTP connections and open WebSockets. They never run
//  Manglish code and never take the interpreter lock.
//  Workers: a pool of threads that run Manglish code. A connection only needs one
//  while there is something to do, so ten thousand quiet users cost memory, not
//  threads. Messages of one socket are handled one after another, in order.
// ============================================================================
#include "net.h"
#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <random>
#include <thread>
#ifndef _WIN32
#include <cerrno>
#include <fcntl.h>
#endif

typedef std::chrono::steady_clock Clock;
typedef Clock::time_point Time;
static std::chrono::milliseconds ms(int n) { return std::chrono::milliseconds(n); }

static const size_t WORKER_STACK = 8 << 20, MAX_WORKERS = 1000, EAGER_WORKERS = 32;
static const size_t MAX_HEAD = 64 * 1024;
static const size_t MAX_MESSAGE = 1 << 20;                    // one received message
static const size_t MAX_QUEUED = 4 << 20;                     // not yet taken by a slow client
static const size_t MAX_INBOX = 256;                          // messages waiting for the program
static const int HTTP_IDLE = 15000, PING_EVERY = 25000, PEER_DEAD = 75000, CLOSE_WAIT_MS = 5000;

// ---------------------------------------------------------------------------
// Workers
// ---------------------------------------------------------------------------
struct Pool {
    std::mutex m;
    std::condition_variable cv;
    std::deque<std::function<void()>> jobs;
    size_t threads = 0, idle = 0;
    Time lastTaken = Clock::now();

    void work() {
        std::unique_lock<std::mutex> l(m);
        while (true) {
            ++idle;
            bool got = cv.wait_for(l, ms(10000), [&] { return !jobs.empty(); });
            --idle;
            if (!got) break;
            auto f = std::move(jobs.front());
            jobs.pop_front();
            lastTaken = Clock::now();
            l.unlock();
            try { f(); } catch (std::exception& e) { writeErr(std::string("[http] ") + e.what() + "\n"); }
            f = nullptr;
            l.lock();
        }
        --threads;
    }
    void grow() {                                             // m held
        ++threads;
        try { spawnThread([this] { work(); }, WORKER_STACK); } catch (std::exception&) { --threads; }
    }
    bool post(std::function<void()> f) {                      // true if nobody can take it right now
        std::lock_guard<std::mutex> l(m);
        if (jobs.empty()) lastTaken = Clock::now();
        jobs.push_back(std::move(f));
        if (idle >= jobs.size()) { cv.notify_one(); return false; }
        if (threads >= EAGER_WORKERS) return true;
        grow();
        return false;
    }
    // Beyond a few threads, more only help if the present ones are all waiting
    // for something (a database, another service) instead of for the lock.
    bool checkStalled() {                                     // true while there is a backlog
        std::lock_guard<std::mutex> l(m);
        if (jobs.empty()) return false;
        if (Clock::now() - lastTaken > ms(5))
            for (size_t n = std::min(jobs.size(), 1 + threads / 4); n-- && threads < MAX_WORKERS;) grow();
        return true;
    }
};
static Pool& pool() { static Pool* p = new Pool(); return *p; }

// ---------------------------------------------------------------------------
// Socket helpers
// ---------------------------------------------------------------------------
#ifdef _WIN32
typedef WSAPOLLFD PollFd;
static const int DONT_WAIT = 0;                               // these sockets block, but are only read when readable
static int pollAll(PollFd* f, size_t n, int wait) { return WSAPoll(f, (ULONG)n, wait); }
static bool wouldBlock() { return WSAGetLastError() == WSAEWOULDBLOCK; }
static void setNonBlocking(Sock s) { u_long on = 1; ioctlsocket(s, FIONBIO, &on); }
#else
typedef pollfd PollFd;
static const int DONT_WAIT = MSG_DONTWAIT;
static int pollAll(PollFd* f, size_t n, int wait) { return poll(f, (nfds_t)n, wait); }
static bool wouldBlock() { return errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR; }
static void setNonBlocking(Sock s) { fcntl(s, F_SETFL, fcntl(s, F_GETFL, 0) | O_NONBLOCK); }
#endif

void setTimeout(Sock s, int wait) {
#ifdef _WIN32
    DWORD t = (DWORD)wait;
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, (const char*)&t, sizeof t);
    t = 30000;
    setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, (const char*)&t, sizeof t);
#else
    timeval t{wait / 1000, (wait % 1000) * 1000};
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &t, sizeof t);
    t = {30, 0};
    setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, &t, sizeof t);
#endif
}
bool sendAll(Sock s, const std::string& d) {
    size_t at = 0;
    while (at < d.size()) {
        int n = (int)send(s, d.data() + at, (int)std::min(d.size() - at, (size_t)1 << 20), MSG_NOSIGNAL);
        if (n <= 0) return false;
        at += (size_t)n;
    }
    return true;
}
bool waitReadable(const Sock* socks, int n, int wait, bool* ready) {
    std::vector<PollFd> f((size_t)n);
    for (int i = 0; i < n; ++i) { f[i].fd = socks[i]; f[i].events = POLLIN; f[i].revents = 0; }
    bool any = pollAll(f.data(), f.size(), wait) > 0;
    for (int i = 0; i < n; ++i) ready[i] = any && f[i].revents;
    return any;
}

// ---------------------------------------------------------------------------
// WebSocket messages
// ---------------------------------------------------------------------------
typedef std::shared_ptr<const std::string> Bytes;             // one encoded frame, shared by all receivers
struct Room;
struct Watcher;
struct Ws {
    std::mutex m;                                             // guards this block
    std::vector<Bytes> out;
    size_t queued = 0;                                        // bytes in out and sending
    bool open = true, started = false, dirty = false;         // open: may still send; started: watched
    bool leaving = false;                                     // our close frame is in out
    bool tooSlow = false;                                     // gave up on it
    std::deque<std::string> inbox;
    bool paused = false, ended = false, scheduled = false;    // ended: the connection is gone
    int code = 1006;
    std::string reason;

    Watcher* watcher = nullptr;                               // set once, at start
    bool client = false;
    const std::atomic<bool>* stopping = nullptr;
    std::function<void()> gone;

    Sock s = NOSOCK;                                          // from here on: the watcher's thread only
    size_t at = 0;                                            // position in the watcher's list
    std::string in, part, sending;
    size_t sent = 0;
    int partOp = 0;
    bool peerClosed = false;
    Time heard, pinged, closeBy = Time::max();

    Value onMessage, onClose;                                 // interpreter lock
    std::vector<std::weak_ptr<Room>> rooms;
    bool live = false, finished = false;                      // live: keeps the program running
};

static Bytes frame(int op, const std::string& text, bool mask) {
    auto o = std::make_shared<std::string>();
    o->reserve(text.size() + 14);
    *o += (char)(0x80 | op);
    int m = mask ? 0x80 : 0;
    if (text.size() < 126) *o += (char)(m | (int)text.size());
    else if (text.size() < 65536) { *o += (char)(m | 126); *o += (char)(text.size() >> 8); *o += (char)text.size(); }
    else { *o += (char)(m | 127); for (int i = 7; i >= 0; --i) *o += (char)((uint64_t)text.size() >> (8 * i)); }
    if (!mask) { *o += text; return o; }
    static thread_local std::mt19937 rng{std::random_device{}()};   // masking is not for secrecy
    uint32_t r = (uint32_t)rng();
    char key[4];
    std::memcpy(key, &r, 4);
    o->append(key, 4);
    for (size_t i = 0; i < text.size(); ++i) *o += (char)(text[i] ^ key[i & 3]);
    return o;
}
static bool validUtf8(const std::string& s) {
    for (size_t i = 0; i < s.size();) {
        unsigned char c = (unsigned char)s[i++];
        if (c < 0x80) continue;
        int more = c >= 0xC2 && c < 0xE0 ? 1 : (c & 0xF0) == 0xE0 ? 2 : c >= 0xF0 && c < 0xF5 ? 3 : 0;
        if (!more || i + (size_t)more > s.size()) return false;
        unsigned char d = (unsigned char)s[i];
        if ((c == 0xE0 && d < 0xA0) || (c == 0xED && d > 0x9F) || (c == 0xF0 && d < 0x90) || (c == 0xF4 && d > 0x8F)) return false;
        while (more--) if (((unsigned char)s[i++] & 0xC0) != 0x80) return false;
    }
    return true;
}
static std::string closeText(int code, const std::string& reason) {
    return std::string{(char)(code >> 8), (char)code} + reason;
}

// Sockets whose handlers should run take turns. One worker does all of them, so
// that threads do not fight for the interpreter lock; while a handler waits for
// something, another worker carries on with the rest.
static bool dispatch(const WsP& w);                           // true if it needs another turn
struct Turns {
    std::mutex m;
    std::deque<WsP> q;
    int running = 0;

    void add(const WsP& w) {
        std::lock_guard<std::mutex> l(m);
        q.push_back(w);
        if (!running) another();
    }
    void another() { ++running; postWork([this] { work(); }); }   // m held
    static void blocked(bool start);
    void work() {
        LockHeld lock;
        tl.onBlock = blocked;
        for (WsP w, again; ; offerLock()) {
            {
                std::lock_guard<std::mutex> l(m);
                if (again) q.push_back(std::move(again));
                again = nullptr;
                if (q.empty() || running > 1) { --running; break; }
                w = std::move(q.front());
                q.pop_front();
            }
            if (dispatch(w)) again = w;
            w = nullptr;
        }
        tl.onBlock = nullptr;
        flushOut();
    }
};
static Turns& turns() { static Turns* t = new Turns(); return *t; }
void Turns::blocked(bool start) {
    Turns& t = turns();
    std::lock_guard<std::mutex> l(t.m);
    if (!start) ++t.running;
    else if (--t.running == 0 && !t.q.empty()) t.another();
}
static void schedule(const WsP& w) {                          // w->m held
    if (w->scheduled) return;
    w->scheduled = true;
    turns().add(w);
}

// ---------------------------------------------------------------------------
// Watchers
// ---------------------------------------------------------------------------
struct Parked {                                               // an HTTP connection between requests
    Sock s;
    std::string buf;
    Time until;
    const std::atomic<bool>* stopping;
    std::function<void(std::string)> ready;
    std::function<void()> gone;
};
struct Item { WsP ws; std::unique_ptr<Parked> http; };

struct Watcher {
    std::mutex m;
    std::vector<Item> incoming;
    std::vector<WsP> dirty;                                   // have something to send, or may read again
    std::atomic<bool> woken{false};
    Sock bell = NOSOCK;                                       // a socket connected to itself, to end a poll

    std::vector<PollFd> fds;                                  // the rest belongs to the thread; [0] is the bell
    std::vector<Item> items;
    std::string tmp;
    bool first = false;

    explicit Watcher(bool isFirst) : tmp(65536, '\0'), first(isFirst) {
        bell = socket(AF_INET, SOCK_DGRAM, 0);
        sockaddr_in a{};
        a.sin_family = AF_INET;
        a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        socklen_t n = sizeof a;
        if (bell == NOSOCK || bind(bell, (sockaddr*)&a, sizeof a) || getsockname(bell, (sockaddr*)&a, &n) || connect(bell, (sockaddr*)&a, sizeof a))
            fail("network thudangaan pattilla (cannot start networking)");
        setNonBlocking(bell);
        add(bell, Item());
        spawnThread([this] { run(); }, 1 << 20);
    }
    void wake() { if (!woken.exchange(true)) send(bell, "x", 1, MSG_NOSIGNAL); }
    void give(Item i) { { std::lock_guard<std::mutex> l(m); incoming.push_back(std::move(i)); } wake(); }

    size_t add(Sock s, Item i) {
        PollFd f{};
        f.fd = s;
        f.events = POLLIN;
        fds.push_back(f);
        items.push_back(std::move(i));
        return fds.size() - 1;
    }
    void forget(size_t i) {                                   // the last one takes its place
        fds[i] = fds.back(); fds.pop_back();
        if (i + 1 < items.size()) items[i] = std::move(items.back());
        items.pop_back();
        if (i < items.size() && items[i].ws) items[i].ws->at = i;
    }

    void run() {
        Time sweep = Clock::now() + ms(1000);
        std::vector<Item> fresh;
        std::vector<WsP> todo;
        while (true) {
            woken = false;
            { std::lock_guard<std::mutex> l(m); fresh.swap(incoming); todo.swap(dirty); }
            for (auto& i : fresh) {
                WsP w = i.ws;
                Sock s = w ? w->s : i.http->s;
                size_t at = add(s, std::move(i));
                if (w) { w->at = at; { std::lock_guard<std::mutex> l(w->m); w->started = true; } if (!w->in.empty() && !parse(w)) { drop(w); continue; } flush(w); }
                else if (headComplete(items[at].http->buf)) hand(at);
            }
            fresh.clear();
            for (auto& w : todo) {
                bool more;
                { std::lock_guard<std::mutex> l(w->m); w->dirty = false; if (w->ended) continue; more = !w->paused; }
                if (more) fds[w->at].events |= POLLIN;
                flush(w);
            }
            todo.clear();
            bool backlog = first && pool().checkStalled();
            bool any = pollAll(fds.data(), fds.size(), backlog ? 5 : 1000) > 0;   // else revents means nothing
            if (any && fds[0].revents) while (recv(bell, &tmp[0], 16, 0) > 0) {}
            for (size_t i = any ? fds.size() : 1; i-- > 1;) { // downwards: forget() moves only handled ones
                if (!fds[i].revents) continue;
                short ev = fds[i].revents;
                if (items[i].http) { readHttp(i); continue; }
                WsP w = items[i].ws;
                bool ok = !(ev & POLLNVAL);
                if (ok && (ev & POLLOUT)) { if (!flush(w)) continue; }
                if (ok && (ev & POLLIN)) ok = readWs(w);
                else if (ev & (POLLERR | POLLHUP)) ok = false;
                if (!ok) drop(w);
            }
            Time now = Clock::now();
            if (now >= sweep) { sweep = now + ms(1000); look(now); }
        }
    }

    // ---- HTTP connections
    static bool headComplete(const std::string& b) { return b.size() > MAX_HEAD || b.find("\r\n\r\n") != std::string::npos; }
    void hand(size_t i) {
        std::shared_ptr<Parked> p(std::move(items[i].http));
        forget(i);
        postWork([p] { p->ready(std::move(p->buf)); });
    }
    void leave(size_t i) {
        std::unique_ptr<Parked> p = std::move(items[i].http);
        forget(i);
        closeSock(p->s);
        p->gone();
    }
    void readHttp(size_t i) {
        Parked& p = *items[i].http;
        int n = (int)recv(p.s, &tmp[0], (int)tmp.size(), DONT_WAIT);
        if (n < 0 && wouldBlock()) return;
        if (n <= 0) { leave(i); return; }
        if (p.buf.empty()) p.until = Clock::now() + ms(HTTP_IDLE);
        p.buf.append(tmp, 0, (size_t)n);
        if (headComplete(p.buf)) hand(i);
    }

    // ---- WebSockets
    bool flush(const WsP& w) {                                // false if the connection is gone
        while (true) {
            if (w->sent == w->sending.size()) {
                std::vector<Bytes> take;
                bool leaving;
                {
                    std::lock_guard<std::mutex> l(w->m);
                    w->queued -= w->sending.size();
                    take.swap(w->out);
                    leaving = w->leaving;
                }
                w->sending.clear();
                w->sent = 0;
                for (auto& b : take) w->sending += *b;        // several small messages become one packet
                if (take.empty()) {
                    fds[w->at].events = POLLIN & (w->peerClosed ? 0 : fds[w->at].events);
                    if (w->sending.capacity() > 4096) std::string().swap(w->sending);
                    if (leaving && w->peerClosed) { drop(w); return false; }
                    if (leaving && w->closeBy == Time::max()) w->closeBy = Clock::now() + ms(CLOSE_WAIT_MS);
                    return true;
                }
            }
            int n = (int)send(w->s, w->sending.data() + w->sent, (int)std::min(w->sending.size() - w->sent, (size_t)1 << 20), MSG_NOSIGNAL);
            if (n < 0 && wouldBlock()) { fds[w->at].events |= POLLOUT; return true; }
            if (n <= 0) { drop(w); return false; }
            w->sent += (size_t)n;
        }
    }
    bool readWs(const WsP& w) {
        int n = (int)recv(w->s, &tmp[0], (int)tmp.size(), 0);
        if (n < 0 && wouldBlock()) return true;
        if (n <= 0) return false;
        w->heard = Clock::now();
        if (w->peerClosed) return true;                       // nothing may follow a close frame
        w->in.append(tmp, 0, (size_t)n);
        return parse(w);
    }
    bool wrong(const WsP& w, int code) {                      // the peer broke the rules
        std::lock_guard<std::mutex> l(w->m);
        w->code = code;
        Bytes b = frame(8, closeText(code, ""), w->client);
        send(w->s, b->data(), (int)b->size(), MSG_NOSIGNAL);
        return false;
    }
    bool parse(const WsP& w) {                                // false: close the connection
        std::string& in = w->in;
        size_t p = 0;
        bool more = true;
        while (more && in.size() - p >= 2) {
            int b0 = (unsigned char)in[p], b1 = (unsigned char)in[p + 1], op = b0 & 15;
            bool fin = b0 & 0x80, masked = b1 & 0x80;
            uint64_t len = b1 & 127;
            size_t head = 2;
            if ((b0 & 0x70) || masked == w->client || (op > 2 && op < 8) || op > 10 || (op >= 8 && (!fin || len > 125))) return wrong(w, 1002);
            int wide = len == 126 ? 2 : len == 127 ? 8 : 0;
            if (in.size() - p < head + (size_t)wide + (masked ? 4 : 0)) break;
            if (wide) { len = 0; for (int i = 0; i < wide; ++i) len = len << 8 | (unsigned char)in[p + head++]; }
            if (len > MAX_MESSAGE || w->part.size() + len > MAX_MESSAGE) return wrong(w, 1009);
            size_t key = p + head;
            if (masked) head += 4;
            if (in.size() - p < head + len) break;
            std::string data = in.substr(p + head, (size_t)len);
            if (masked) for (size_t i = 0; i < data.size(); ++i) data[i] = (char)(data[i] ^ in[key + (i & 3)]);
            p += head + (size_t)len;
            if (op == 8) {                                    // close
                w->peerClosed = true;
                std::lock_guard<std::mutex> l(w->m);
                if (w->leaving) touch(w);                     // the answer to ours: done once all is sent
                else {
                    data.resize(data.size() == 1 ? 0 : data.size());
                    w->code = data.empty() ? 1005 : (unsigned char)data[0] << 8 | (unsigned char)data[1];
                    if (data.size() > 2 && validUtf8(data.substr(2))) w->reason = data.substr(2);
                    w->leaving = true;
                    w->open = false;
                    push(w, frame(8, data.substr(0, 2), w->client));
                }
                more = false;
            } else if (op == 9) {
                std::lock_guard<std::mutex> l(w->m);
                if (w->out.size() < 64) push(w, frame(10, data, w->client));
            } else if (op != 10) {
                if ((op == 0) != (w->partOp != 0)) return wrong(w, 1002);
                if (op) w->partOp = op;
                if (w->part.empty()) w->part = std::move(data); else w->part += data;
                if (!fin) continue;
                if (w->partOp == 1 && !validUtf8(w->part)) return wrong(w, 1007);
                w->partOp = 0;
                std::lock_guard<std::mutex> l(w->m);
                w->inbox.push_back(std::move(w->part));
                w->part.clear();
                schedule(w);
                if (w->inbox.size() >= MAX_INBOX && !w->paused) { w->paused = true; fds[w->at].events &= ~POLLIN; }
            }
        }
        if (!more) in.clear(); else if (p) in.erase(0, p);
        if (in.empty() && in.capacity() > 4096) std::string().swap(in);
        return true;
    }
    // w->m held. Adds a frame, and the watcher to those with work if needed.
    static void push(const WsP& w, Bytes b, std::vector<WsP>* later = nullptr) {
        w->queued += b->size();
        w->out.push_back(std::move(b));
        if (!later) touch(w);
        else if (w->started && !w->dirty) { w->dirty = true; later->push_back(w); }   // the caller passes them on
    }
    static void touch(const WsP& w) {
        if (!w->started || w->dirty) return;
        w->dirty = true;
        { std::lock_guard<std::mutex> l(w->watcher->m); w->watcher->dirty.push_back(w); }
        w->watcher->wake();
    }
    void drop(WsP w) {
        closeSock(w->s);
        forget(w->at);
        std::string().swap(w->in); std::string().swap(w->sending); std::string().swap(w->part);
        w->sent = 0;
        {
            std::lock_guard<std::mutex> l(w->m);
            w->open = false;
            w->ended = true;
            w->out.clear();
            w->queued = 0;
            schedule(w);
        }
        if (w->gone) w->gone();
        w->gone = nullptr;
    }

    // Once a second: silent, dead and stopped connections.
    void look(Time now) {
        for (size_t i = items.size(); i-- > 1;) {
            if (items[i].http) {
                Parked& p = *items[i].http;
                if (now > p.until || *p.stopping) leave(i);
                continue;
            }
            WsP w = items[i].ws;
            bool choked, tooSlow;
            {
                std::lock_guard<std::mutex> l(w->m);
                choked = w->paused;
                tooSlow = w->tooSlow;
                if (w->stopping && *w->stopping && !w->leaving) { w->open = false; w->leaving = true; w->code = 1001; push(w, frame(8, closeText(1001, ""), w->client)); }
                else if (now - std::max(w->heard, w->pinged) > ms(PING_EVERY) && !w->leaving) { w->pinged = now; push(w, frame(9, "", w->client)); }
            }
            if (tooSlow || now > w->closeBy || (!choked && now - w->heard > ms(PEER_DEAD))) drop(w);
        }
    }
};

static std::vector<Watcher*>& watchers() {
    static std::vector<Watcher*>* all = [] {
        auto* v = new std::vector<Watcher*>();
        unsigned n = std::max(1u, std::min(4u, std::thread::hardware_concurrency()));
        for (unsigned i = 0; i < n; ++i) v->push_back(new Watcher(i == 0));
        return v;
    }();
    return *all;
}
static Watcher* nextWatcher() {
    static std::atomic<unsigned> turn{0};
    auto& all = watchers();
    return all[turn++ % all.size()];
}
void wakeWatchers() { for (Watcher* w : watchers()) w->wake(); }
void postWork(std::function<void()> f) { if (pool().post(std::move(f))) watchers()[0]->wake(); }
void awaitRequest(Sock s, std::string buf, const std::atomic<bool>* stopping, std::function<void(std::string)> ready, std::function<void()> gone) {
    Item i;
    i.http.reset(new Parked{s, std::move(buf), Clock::now() + ms(HTTP_IDLE), stopping, std::move(ready), std::move(gone)});
    nextWatcher()->give(std::move(i));
}

// ---------------------------------------------------------------------------
// The program's side (interpreter lock held)
// ---------------------------------------------------------------------------
static Class *gSocketClass, *gRoomClass;
struct Room {
    std::vector<WsP> members;
    std::unordered_map<Ws*, size_t> at;
    bool remove(Ws* w) {
        auto it = at.find(w);
        if (it == at.end()) return false;
        size_t i = it->second;
        at.erase(it);
        if (i + 1 < members.size()) { members[i] = std::move(members.back()); at[members[i].get()] = i; }
        members.pop_back();
        return true;
    }
};
typedef std::shared_ptr<Room> RoomP;

static const WsP& wsOf(const Value& v) {
    if (v.t != T::Inst || v.asInst()->cls.p != gSocketClass) fail("ithu oru Socket alla (this is not a Socket)");
    return *static_cast<WsP*>(v.asInst()->native.get());
}
static const RoomP& roomOf(const Value& v) { return *static_cast<RoomP*>(v.asInst()->native.get()); }

static std::string messageText(const Value& v) {
    std::string s = v.isStr() ? v.s() : jsonStringify(v);
    if (!validUtf8(s)) fail("message UTF-8 text aayirikkanam; crypto.base64 upayogikku (a message must be text; use crypto.base64 for other data)");
    return s;
}
static bool sendTo(const WsP& w, const Bytes& b, std::vector<WsP>* later = nullptr) {
    std::lock_guard<std::mutex> l(w->m);
    if (!w->open) return false;
    if (w->queued && w->queued + b->size() > MAX_QUEUED) {    // it cannot keep up: let it go rather than fill the memory
        w->open = false;
        w->tooSlow = true;
        w->code = 1008;
        return false;
    }
    Watcher::push(w, b, later);
    return true;
}

static void handle(const Value& fn, std::vector<Value> args) {
    int n = funcArity(fn);
    if (n >= 0 && (size_t)n < args.size()) args.resize((size_t)n);
    try { callValue(fn, args); } catch (ScriptError& e) { writeErr("[socket] " + e.report()); }
}
static bool dispatch(const WsP& w) {
    for (int i = 0; i < 64; ++i) {
        std::string text;
        bool got = false;
        {
            std::lock_guard<std::mutex> l(w->m);
            if (!w->inbox.empty() && w->onMessage.isCallable()) {
                text = std::move(w->inbox.front());
                w->inbox.pop_front();
                got = true;
                if (w->paused && w->inbox.size() < MAX_INBOX / 4) { w->paused = false; if (!w->ended) Watcher::touch(w); }
            } else if (!w->ended) { w->scheduled = false; return false; }
        }
        if (got) { handle(Value(w->onMessage), {Value::str(std::move(text))}); continue; }
        // the end: nothing can arrive any more
        for (auto& r : w->rooms) if (auto room = r.lock()) room->remove(w.get());
        w->rooms.clear();
        w->finished = true;
        Value f = w->onClose;
        w->onClose = w->onMessage = Value();
        if (f.isCallable()) handle(f, {Value::num(w->code), Value::str(w->reason)});
        if (w->live) { w->live = false; addLive(-1); }
        return false;                                         // stays "scheduled": this was the last event
    }
    return true;
}

Value newSocket(WsP& out) {
    out = std::make_shared<Ws>();
    Ref<Inst> i(new Inst(gSocketClass));
    i->native = std::shared_ptr<void>(new WsP(out), [](void* p) { delete (WsP*)p; });
    return Value(static_cast<Obj*>(i.p));
}
void startSocket(const WsP& w, Sock s, std::string buf, bool client, const std::atomic<bool>* stopping, std::function<void()> gone) {
    setNonBlocking(s);
    w->s = s;
    w->in = std::move(buf);
    w->client = client;
    w->stopping = stopping;
    w->gone = std::move(gone);
    w->heard = w->pinged = Clock::now();
    w->watcher = nextWatcher();
    Item i;
    i.ws = w;
    w->watcher->give(std::move(i));
}
void abandonSocket(const WsP& w) {
    for (auto& r : w->rooms) if (auto room = r.lock()) room->remove(w.get());
    w->rooms.clear();
    w->onMessage = w->onClose = Value();
    w->open = false;
    w->finished = true;
}

// SHA-1, which the WebSocket handshake prescribes (it is not used for security)
static std::string sha1(std::string s) {
    uint32_t h[5] = {0x67452301, 0xEFCDAB89, 0x98BADCFE, 0x10325476, 0xC3D2E1F0};
    uint64_t bits = (uint64_t)s.size() * 8;
    s += (char)0x80;
    while (s.size() % 64 != 56) s += '\0';
    for (int i = 7; i >= 0; --i) s += (char)(bits >> (8 * i));
    auto rol = [](uint32_t x, int n) { return x << n | x >> (32 - n); };
    for (size_t at = 0; at < s.size(); at += 64) {
        uint32_t w[80], a = h[0], b = h[1], c = h[2], d = h[3], e = h[4];
        for (int i = 0; i < 16; ++i) w[i] = (uint32_t)(unsigned char)s[at + i * 4] << 24 | (uint32_t)(unsigned char)s[at + i * 4 + 1] << 16 | (uint32_t)(unsigned char)s[at + i * 4 + 2] << 8 | (unsigned char)s[at + i * 4 + 3];
        for (int i = 16; i < 80; ++i) w[i] = rol(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
        for (int i = 0; i < 80; ++i) {
            uint32_t f = i < 20 ? (b & c) | (~b & d) : i < 40 ? b ^ c ^ d : i < 60 ? (b & c) | (b & d) | (c & d) : b ^ c ^ d;
            uint32_t t = rol(a, 5) + f + e + w[i] + (i < 20 ? 0x5A827999u : i < 40 ? 0x6ED9EBA1u : i < 60 ? 0x8F1BBCDCu : 0xCA62C1D6u);
            e = d; d = c; c = rol(b, 30); b = a; a = t;
        }
        h[0] += a; h[1] += b; h[2] += c; h[3] += d; h[4] += e;
    }
    std::string o;
    for (uint32_t x : h) for (int i = 3; i >= 0; --i) o += (char)(x >> (8 * i));
    return o;
}
std::string socketAcceptKey(const std::string& key) { return base64(sha1(key + "258EAFA5-E914-47DA-95CA-C5AB0DC85B11"), false); }

// http.socket("ws://host/path"): returns a connected Socket
static Value connectSocket(Args& a) {
    const std::string url = a.str(0);
    size_t skip = toLower(url.substr(0, 5)) == "ws://" ? 5 : toLower(url.substr(0, 7)) == "http://" ? 7 : 0;
    if (!skip) fail("URL ws:// il thudanganam (URL must start with ws://; wss:// only works in the browser)");
    for (char c : url) if ((unsigned char)c <= 0x20) fail("URL-il space pattilla; http.encode upayogikku (URL contains spaces; use http.encode)");
    size_t slash = url.find_first_of("/?", skip);
    std::string at = url.substr(skip, slash == std::string::npos ? slash : slash - skip), path = slash == std::string::npos ? "/" : url.substr(slash);
    if (path[0] == '?') path = "/" + path;
    std::string host = at, port = "80";
    size_t colon = at.rfind(':');
    if (colon != std::string::npos && at.find(']', colon) == std::string::npos) { host = at.substr(0, colon); port = at.substr(colon + 1); }
    if (host.size() > 1 && host[0] == '[') host = host.substr(1, host.size() - 2);
    std::string key = base64(randomBytes(16), false);
    std::string ask = "GET " + path + " HTTP/1.1\r\nHost: " + at + "\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Version: 13\r\nSec-WebSocket-Key: " + key + "\r\n";
    if (a.has(1)) if (Value* h = a.map(1)->m.find("headers")) {
        if (!h->isMap()) fail("headers oru map aayirikkanam (headers must be a map)");
        for (auto& e : h->asMap()->m.e) if (e.key) {
            std::string l = e.key->s + ": " + toString(e.val);
            if (l.find_first_of(std::string("\r\n\0", 3)) != std::string::npos) fail("header sheriyalla (invalid header): " + e.key->s);
            ask += l + "\r\n";
        }
    }
    static bool raised = (allowManyFiles(), true);
    (void)raised;
    WsP w;
    Value v = newSocket(w);
    Sock s = NOSOCK;
    std::string err, buf;
    {
        LockReleased r;
        addrinfo want{}, *found = nullptr;
        want.ai_socktype = SOCK_STREAM;
        if (getaddrinfo(host.c_str(), port.c_str(), &want, &found)) err = "host kandilla (host not found)";
        else {
            err = "connect cheyyaan pattilla (cannot connect)";
            for (addrinfo* x = found; x && s == NOSOCK; x = x->ai_next) {
                s = socket(x->ai_family, SOCK_STREAM, 0);
                if (s != NOSOCK && connect(s, x->ai_addr, (socklen_t)x->ai_addrlen)) { closeSock(s); s = NOSOCK; }
            }
            freeaddrinfo(found);
        }
        if (s != NOSOCK) {
            int one = 1;
            setsockopt(s, IPPROTO_TCP, TCP_NODELAY, (const char*)&one, sizeof one);
            setTimeout(s, 30000);
            size_t end = std::string::npos;
            char tmp[2048];
            if (sendAll(s, ask + "\r\n"))
                while ((end = buf.find("\r\n\r\n")) == std::string::npos && buf.size() < MAX_HEAD) {
                    int n = (int)recv(s, tmp, sizeof tmp, 0);
                    if (n <= 0) break;
                    buf.append(tmp, (size_t)n);
                }
            std::string head = end == std::string::npos ? "" : buf.substr(0, end + 2);
            size_t k = toLower(head).find("\r\nsec-websocket-accept:");
            std::string got = k == std::string::npos ? "" : head.substr(k + 23, head.find("\r\n", k + 2) - k - 23);
            got.erase(std::remove(got.begin(), got.end(), ' '), got.end());
            err.clear();
            if (head.compare(0, 12, "HTTP/1.1 101")) err = head.size() > 12 ? "server sammathichilla (refused): " + head.substr(9, 3) : "utharam kittiyilla (no answer)";
            else if (got != socketAcceptKey(key)) err = "WebSocket server alla (not a WebSocket server)";
            else buf.erase(0, end + 4);
            if (!err.empty()) { closeSock(s); s = NOSOCK; }
        }
    }
    if (s == NOSOCK) fail(url + ": " + err);
    w->live = true;
    addLive(1);
    startSocket(w, s, buf, true, nullptr, nullptr);
    return v;
}

void initSocket(ModuleBuilder& http) {
    gSocketClass = nativeClass("Socket", {
        {"send", 1, 1, [](Args& a) { const WsP& w = wsOf(a.self); return Value::boolean(sendTo(w, frame(1, messageText(a.v[0]), w->client))); }},
        {"onMessage", 1, 1, [](Args& a) {
            const WsP& w = wsOf(a.self);
            std::lock_guard<std::mutex> l(w->m);
            if (w->finished) return a.self;
            w->onMessage = a.fn(0);
            if (!w->inbox.empty()) schedule(w);               // arrived before there was a handler
            return a.self;
        }},
        {"onClose", 1, 1, [](Args& a) {
            WsP w = wsOf(a.self);
            w->onClose = a.fn(0);
            if (w->finished) postWork([w] { LockHeld lock; Value f = w->onClose; w->onClose = Value(); handle(f, {Value::num(w->code), Value::str(w->reason)}); });
            return a.self;
        }},
        {"open", 0, 0, [](Args& a) { const WsP& w = wsOf(a.self); std::lock_guard<std::mutex> l(w->m); return Value::boolean(w->open); }},
        {"close", 0, 2, [](Args& a) {
            const WsP& w = wsOf(a.self);
            long long code = a.integer(0, 1000);
            std::string why = a.str(1, "");
            if (code != 1000 && (code < 3000 || code > 4999)) fail("code 1000 allenkil 3000-4999 (close code must be 1000 or 3000-4999)");
            if (why.size() > 120 || !validUtf8(why)) fail("reason 120 bytes vare (reason is at most 120 bytes)");
            std::lock_guard<std::mutex> l(w->m);
            if (!w->open) return Value();
            w->open = false;
            w->leaving = true;
            w->code = (int)code;
            w->reason = why;
            Watcher::push(w, frame(8, closeText((int)code, why), w->client));
            return Value();
        }},
    });
    gRoomClass = nativeClass("Room", {
        {"add", 1, 1, [](Args& a) {
            const RoomP& r = roomOf(a.self);
            const WsP& w = wsOf(a.v[0]);
            { std::lock_guard<std::mutex> l(w->m); if (w->ended || w->finished) return a.self; }
            if (r->at.emplace(w.get(), r->members.size()).second) { r->members.push_back(w); w->rooms.push_back(r); }
            return a.self;
        }},
        {"remove", 1, 1, [](Args& a) {
            const RoomP& r = roomOf(a.self);
            const WsP& w = wsOf(a.v[0]);
            if (r->remove(w.get())) for (size_t i = 0; i < w->rooms.size(); ++i) if (w->rooms[i].lock() == r) { w->rooms.erase(w->rooms.begin() + (long)i); break; }
            return a.self;
        }},
        {"send", 1, 2, [](Args& a) {                          // to everyone, or everyone but one
            Ws* skip = a.has(1) ? wsOf(a.v[1]).get() : nullptr;
            std::string text = messageText(a.v[0]);
            Bytes plain;
            double n = 0;
            std::vector<WsP> later;
            for (auto& w : roomOf(a.self)->members) {
                if (w.get() == skip) continue;
                if (w->client) { n += sendTo(w, frame(1, text, true), &later); continue; }
                if (!plain) plain = frame(1, text, false);    // encoded once, shared by all
                n += sendTo(w, plain, &later);
            }
            if (!later.empty()) for (Watcher* x : watchers()) {   // wakes each watcher once, not for every member
                std::vector<WsP> mine;
                for (auto& w : later) if (w->watcher == x) mine.push_back(w);
                if (mine.empty()) continue;
                { std::lock_guard<std::mutex> l(x->m); x->dirty.insert(x->dirty.end(), mine.begin(), mine.end()); }
                x->wake();
            }
            return Value::num(n);
        }},
        {"count", 0, 0, [](Args& a) { return Value::num((double)roomOf(a.self)->members.size()); }},
    });
    http.fn("room", 0, 0, [](Args&) {
        Ref<Inst> i(new Inst(gRoomClass));
        i->native = std::shared_ptr<void>(new RoomP(new Room()), [](void* p) { delete (RoomP*)p; });
        return Value(static_cast<Obj*>(i.p));
    });
    http.fn("socket", 1, 2, connectSocket);
}
