// ============================================================================
//  http module: server and client.
//
//  Server: idle connections are watched by lib_socket.cpp. A request gets a
//  pooled thread. Reading it and writing the response happen outside the
//  interpreter lock, so slow clients never hold up other requests; only the
//  handler itself runs under the lock.
//  Client: WinHTTP on Windows, libcurl (loaded at run time) elsewhere.
// ============================================================================
#include "net.h"
#include "web.h"
#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <thread>
#ifdef _WIN32
#include <winhttp.h>
#else
#include <csignal>
#include <dlfcn.h>
#include <sys/resource.h>
#endif

namespace fs = std::filesystem;
static Value S(std::string s) { return Value::str(std::move(s)); }
static Value N(double d) { return Value::num(d); }

// ---------------------------------------------------------------------------
// URL helpers
// ---------------------------------------------------------------------------
static int hexDigit(char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1; }
std::string urlDecode(std::string_view s, bool plus) {
    std::string o;
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '%' && i + 2 < s.size() && hexDigit(s[i + 1]) >= 0 && hexDigit(s[i + 2]) >= 0) {
            o += (char)(hexDigit(s[i + 1]) * 16 + hexDigit(s[i + 2]));
            i += 2;
        } else o += plus && s[i] == '+' ? ' ' : s[i];
    }
    return o;
}
std::string urlEncode(const std::string& s) {
    std::string o;
    char b[4];
    for (unsigned char c : s) {
        if (std::isalnum(c) || std::strchr("-_.~", c)) { if (c) { o += (char)c; continue; } }
        std::snprintf(b, sizeof b, "%%%02X", c);
        o += b;
    }
    return o;
}
static Value parseForm(std::string_view s) {                  // a=1&b=2
    Value r = Value::map();
    while (!s.empty()) {
        size_t amp = s.find('&');
        std::string_view pair = s.substr(0, amp);
        s = amp == std::string_view::npos ? std::string_view() : s.substr(amp + 1);
        if (pair.empty()) continue;
        size_t eq = pair.find('=');
        r.asMap()->m.set(urlDecode(pair.substr(0, eq), true), S(eq == std::string_view::npos ? "" : urlDecode(pair.substr(eq + 1), true)));
    }
    return r;
}
static std::string trim(const std::string& s) {
    size_t a = s.find_first_not_of(" \t"), b = s.find_last_not_of(" \t");
    return a == std::string::npos ? "" : s.substr(a, b - a + 1);
}

// ---------------------------------------------------------------------------
// Server state
// ---------------------------------------------------------------------------
typedef std::vector<std::pair<std::string, std::string>> Headers;
struct Reply { int status = 200; Headers headers; std::string body; };
struct Route { std::string method; std::vector<std::string> parts; Value fn; };
struct Server {
    std::vector<Route> routes;
    std::vector<Value> before;
    std::vector<std::pair<std::vector<std::string>, std::string>> statics;   // url prefix, folder
    Value onError, onMissing;
    std::string cors;
    double maxBody = 10.0 * 1024 * 1024;
    std::atomic<bool> stopping{false};
    std::atomic<int> connections{0};
    bool running = false;
    int port = 0;
};
typedef std::shared_ptr<Server> ServerP;
static Class *gServerClass, *gResponseClass;
static const int MAX_CONNECTIONS = 50000;
static const size_t MAX_HEADER = 64 * 1024;

static ServerP& serverOf(Args& a) {
    return *reinterpret_cast<ServerP*>(a.self.asInst()->native.get());
}
static std::vector<std::string> splitPath(const std::string& p) {
    std::vector<std::string> out;
    size_t i = 0;
    while (i < p.size()) {
        size_t e = p.find('/', i);
        if (e == std::string::npos) e = p.size();
        if (e > i) out.push_back(p.substr(i, e - i));
        i = e + 1;
    }
    return out;
}

static const char* statusText(int s) {
    switch (s) {
        case 200: return "OK"; case 201: return "Created"; case 202: return "Accepted"; case 204: return "No Content";
        case 301: return "Moved Permanently"; case 302: return "Found"; case 303: return "See Other"; case 304: return "Not Modified";
        case 307: return "Temporary Redirect"; case 308: return "Permanent Redirect";
        case 400: return "Bad Request"; case 401: return "Unauthorized"; case 403: return "Forbidden"; case 404: return "Not Found";
        case 405: return "Method Not Allowed"; case 408: return "Request Timeout"; case 409: return "Conflict"; case 411: return "Length Required";
        case 413: return "Content Too Large"; case 415: return "Unsupported Media Type"; case 422: return "Unprocessable Content";
        case 429: return "Too Many Requests"; case 431: return "Request Header Fields Too Large";
        case 500: return "Internal Server Error"; case 501: return "Not Implemented"; case 502: return "Bad Gateway"; case 503: return "Service Unavailable";
        default: return "Status";
    }
}
static std::string mimeType(const std::string& ext) {
    static const std::unordered_map<std::string, std::string> t = {
        {".html", "text/html; charset=utf-8"}, {".htm", "text/html; charset=utf-8"}, {".css", "text/css; charset=utf-8"},
        {".js", "text/javascript; charset=utf-8"}, {".mjs", "text/javascript; charset=utf-8"}, {".json", "application/json"},
        {".txt", "text/plain; charset=utf-8"}, {".md", "text/plain; charset=utf-8"}, {".svg", "image/svg+xml"}, {".png", "image/png"},
        {".jpg", "image/jpeg"}, {".jpeg", "image/jpeg"}, {".gif", "image/gif"}, {".webp", "image/webp"}, {".ico", "image/x-icon"},
        {".woff", "font/woff"}, {".woff2", "font/woff2"}, {".pdf", "application/pdf"}, {".mp4", "video/mp4"}, {".mp3", "audio/mpeg"},
        {".wasm", "application/wasm"}, {".xml", "application/xml"}, {".csv", "text/csv; charset=utf-8"}, {".zip", "application/zip"}};
    auto it = t.find(toLower(ext));
    return it == t.end() ? "application/octet-stream" : it->second;
}
static bool hasHeader(const Headers& h, const char* name) {
    for (auto& x : h) if (iequals(x.first, name)) return true;
    return false;
}
static Reply errorReply(int status, const std::string& msg) {
    Reply r;
    r.status = status;
    r.headers.push_back({"Content-Type", "application/json"});
    std::string esc;
    for (char c : msg) { if (c == '"' || c == '\\') esc += '\\'; if ((unsigned char)c >= 0x20) esc += c; }
    r.body = "{\"error\":\"" + esc + "\"}";
    return r;
}

// ---------------------------------------------------------------------------
// Handler result -> reply (interpreter lock held)
// ---------------------------------------------------------------------------
static Value makeResponse(int status, Value body, Value headers) {
    Ref<Inst> r(new Inst(gResponseClass));
    r->f.set("status", N(status));
    r->f.set("body", std::move(body));
    r->f.set("headers", headers.isMap() ? std::move(headers) : Value::map());
    return Value(static_cast<Obj*>(r.p));
}
static void addHeader(Headers& h, const std::string& k, const std::string& v) {
    bool ok = !k.empty();
    for (unsigned char c : k) if (c <= 0x20 || c == ':' || c >= 0x7f) ok = false;
    for (char c : v) if (c == '\r' || c == '\n' || c == '\0') ok = false;
    if (!ok) fail("header sheriyalla (invalid header): " + k);
    h.push_back({k, v});
}
static Reply toReply(const Value& v) {
    Reply r;
    Value body = v;
    if (v.t == T::Inst && v.asInst()->cls.p == gResponseClass) {
        Table& f = v.asInst()->f;
        r.status = (int)f.find("status")->n;
        body = *f.find("body");
        for (auto& e : f.find("headers")->asMap()->m.e) {
            if (!e.key) continue;
            if (e.val.isArr()) for (auto& x : e.val.asArr()->v) addHeader(r.headers, e.key->s, toString(x));   // e.g. several Set-Cookie
            else addHeader(r.headers, e.key->s, toString(e.val));
        }
    } else if (v.isNil()) r.status = 204;
    bool typed = hasHeader(r.headers, "Content-Type");
    if (isHtmlNode(body)) {
        r.body = renderHtml(body);
        if (r.body.compare(0, 5, "<html") == 0) r.body = "<!doctype html>" + r.body;
        if (!typed) r.headers.push_back({"Content-Type", "text/html; charset=utf-8"});
    } else if (body.isStr()) {
        r.body = body.s();
        if (!typed) r.headers.push_back({"Content-Type", "text/plain; charset=utf-8"});
    } else if (!body.isNil()) {
        r.body = jsonStringify(body);
        if (!typed) r.headers.push_back({"Content-Type", "application/json"});
    }
    return r;
}

// ---------------------------------------------------------------------------
// Requests
// ---------------------------------------------------------------------------
struct RawRequest {
    std::string method, target, path, query, body, ip;
    Headers headers;                                          // names lower-cased
    bool http11 = true;
    std::string header(const char* n) const { for (auto& h : headers) if (h.first == n) return h.second; return ""; }
};

// multipart/form-data: plain fields go to form, uploads to files
static void parseMultipart(const std::string& type, const std::string& body, Table& form, std::vector<Value>& files) {
    size_t b = type.find("boundary=");
    if (b == std::string::npos) return;
    std::string bound = type.substr(b + 9);
    bound = bound.substr(0, bound.find(';'));
    if (bound.size() > 1 && bound[0] == '"') bound = bound.substr(1, bound.find('"', 1) - 1);
    bound = "--" + trim(bound);
    size_t at = body.find(bound);
    while (at != std::string::npos) {
        at += bound.size();
        if (body.compare(at, 2, "--") == 0) return;
        size_t headEnd = body.find("\r\n\r\n", at), next = body.find("\r\n" + bound, at);
        if (headEnd == std::string::npos || next == std::string::npos || headEnd > next) return;
        std::string head = body.substr(at, headEnd - at), data = next >= headEnd + 4 ? body.substr(headEnd + 4, next - headEnd - 4) : "";
        auto attr = [&](const std::string& k) -> std::pair<bool, std::string> {
            size_t p = head.find("; " + k + "=\"");
            if (p == std::string::npos) return {false, ""};
            p += k.size() + 4;
            return {true, head.substr(p, head.find('"', p) - p)};
        };
        auto name = attr("name"), fname = attr("filename");
        if (fname.first) {
            Value f = Value::map();
            size_t ct = toLower(head).find("content-type:");
            std::string t = ct == std::string::npos ? "application/octet-stream" : trim(head.substr(ct + 13, head.find("\r\n", ct + 2) - ct - 13));
            f.asMap()->m.set("name", S(name.second));
            f.asMap()->m.set("filename", S(fname.second));
            f.asMap()->m.set("type", S(t));
            f.asMap()->m.set("data", S(data));
            files.push_back(f);
        } else if (name.first) form.set(name.second, S(data));
        at = next + 2;
    }
}

static Value requestValue(const RawRequest& q) {
    Value r = Value::map();
    Table& m = r.asMap()->m;
    m.set("method", S(q.method));
    m.set("path", S(q.path));
    m.set("query", parseForm(q.query));
    m.set("params", Value::map());
    Value h = Value::map(), c = Value::map();
    for (auto& x : q.headers) {
        Value* had = h.asMap()->m.find(x.first);
        h.asMap()->m.set(x.first, S(had ? had->s() + (x.first == "cookie" ? "; " : ", ") + x.second : x.second));
    }
    std::stringstream cs(q.header("cookie"));
    for (std::string item; std::getline(cs, item, ';');) {
        size_t eq = item.find('=');
        if (eq != std::string::npos) c.asMap()->m.set(trim(item.substr(0, eq)), S(urlDecode(trim(item.substr(eq + 1)), false)));
    }
    m.set("headers", h);
    m.set("cookies", c);
    m.set("ip", S(q.ip));
    m.set("body", S(q.body));
    Value json, form = Value::map(), files = Value::arr();
    std::string type = q.header("content-type"), lt = toLower(type);
    if (!q.body.empty()) {
        if (lt.compare(0, 16, "application/json") == 0) json = jsonParse(q.body);
        else if (lt.compare(0, 33, "application/x-www-form-urlencoded") == 0) form = parseForm(q.body);
        else if (lt.compare(0, 19, "multipart/form-data") == 0) parseMultipart(type, q.body, form.asMap()->m, files.asArr()->v);
    }
    m.set("json", json);
    m.set("form", form);
    m.set("files", files);
    return r;
}

// /todos/:id matches one segment, a final * matches the rest
static bool matchRoute(const std::vector<std::string>& pat, const std::vector<std::string>& path, Table* params) {
    for (size_t i = 0; i < pat.size(); ++i) {
        if (pat[i] == "*" && i + 1 == pat.size()) {
            std::string rest;
            for (size_t k = i; k < path.size(); ++k) rest += (k > i ? "/" : "") + path[k];
            if (params) params->set("*", S(rest));
            return true;
        }
        if (i >= path.size()) return false;
        if (pat[i][0] == ':') { if (params) params->set(pat[i].substr(1), S(path[i])); }
        else if (pat[i] != path[i]) return false;
    }
    return pat.size() == path.size();
}

// Maps a URL to a file inside `root`, refusing anything that could leave it.
static bool staticFile(const std::string& root, const std::vector<std::string>& segs, size_t from, fs::path& out) {
    out = root;
    for (size_t i = from; i < segs.size(); ++i) {
        const std::string& s = segs[i];
        if (s[0] == '.' || s.back() == '.' || s.back() == ' ') return false;      // "..", dotfiles, Windows aliases
        for (unsigned char c : s) if (c < 0x20 || std::strchr("\\/:*?\"<>|", c)) return false;
        out /= s;
    }
    std::error_code ec;
    if (fs::is_directory(out, ec)) out /= "index.html";
    return fs::is_regular_file(out, ec);
}

// For a WebSocket, `socket` is set if the connection is to become one.
static Reply route(Server& sv, const RawRequest& q, std::string& filePath, WsP* socket) {
    std::vector<std::string> path;
    for (auto& s : splitPath(q.path)) path.push_back(urlDecode(s, false));
    Value req;
    try { req = requestValue(q); }
    catch (ScriptError& e) { return errorReply(400, e.msg); }
    try {
        for (size_t i = 0; i < sv.before.size(); ++i) {
            Value fn = sv.before[i], r = callValue(fn, {req});
            if (!r.isNil()) return toReply(r);
        }
        bool otherMethod = false;
        std::string want = socket ? "SOCKET" : q.method;
        for (int pass = 0; pass < (q.method == "HEAD" ? 2 : 1); ++pass) {
            if (pass == 1) want = "GET";
            for (size_t i = 0; i < sv.routes.size(); ++i) {
                Value params = Value::map();
                if (!matchRoute(sv.routes[i].parts, path, &params.asMap()->m)) continue;
                if (sv.routes[i].method != want && (socket || sv.routes[i].method != "*")) { otherMethod = true; continue; }
                req.asMap()->m.set("params", params);
                Value fn = sv.routes[i].fn;
                if (socket) {                                 // fn(ws, req); returning a response refuses it
                    WsP w;
                    Value args[2] = {newSocket(w), req}, v;
                    int n = funcArity(fn);
                    try { v = callValue(fn, args, n < 0 || n > 2 ? 2 : n); } catch (ScriptError&) { abandonSocket(w); throw; }
                    if (v.t == T::Inst && v.asInst()->cls.p == gResponseClass) { abandonSocket(w); return toReply(v); }
                    *socket = w;
                    return Reply();
                }
                Value args[1] = {req};
                return toReply(callValue(fn, args, funcArity(fn) == 0 ? 0 : 1));
            }
        }
        if (q.method == "GET" || q.method == "HEAD")
            for (auto& st : sv.statics) {
                fs::path p;
                if (path.size() >= st.first.size() && std::equal(st.first.begin(), st.first.end(), path.begin()) &&
                    staticFile(st.second, path, st.first.size(), p)) { filePath = p.string(); return Reply(); }
            }
        if (otherMethod) return errorReply(405, "method not allowed");
        if (sv.onMissing.isCallable()) { Reply r = toReply(callValue(sv.onMissing, {req})); if (r.status == 200 || r.status == 204) r.status = 404; return r; }
        return errorReply(404, "not found");
    } catch (ScriptError& e) {
        // Details go to the log; clients only learn that something failed.
        writeErr("[http] " + q.method + " " + q.path + "\n" + e.report());
        if (sv.onError.isCallable()) {
            try {
                Value info = e.val.t == T::Undef ? Value::map() : e.val;
                if (e.val.t == T::Undef) { info.asMap()->m.set("message", S(e.msg)); info.asMap()->m.set("line", N(e.line)); }
                Value args[2] = {info, req};
                Reply r = toReply(callValue(sv.onError, args, funcArity(sv.onError) == 1 ? 1 : 2));
                if (r.status == 200 || r.status == 204) r.status = 500;
                return r;
            } catch (ScriptError& e2) { writeErr("[http] onError: " + e2.report()); }
        }
        return errorReply(500, "internal server error");
    }
}

// ---------------------------------------------------------------------------
// Connections (interpreter lock not held)
// ---------------------------------------------------------------------------
struct Conn {
    Sock s;
    std::string buf;
    bool fill() {
        char tmp[16384];
        int n = (int)recv(s, tmp, sizeof tmp, 0);
        if (n <= 0) return false;
        buf.append(tmp, (size_t)n);
        return true;
    }
    bool line(std::string& out) {                             // for chunked bodies
        size_t e;
        while ((e = buf.find("\r\n")) == std::string::npos) if (buf.size() > MAX_HEADER || !fill()) return false;
        out = buf.substr(0, e);
        buf.erase(0, e + 2);
        return true;
    }
};

static std::string serialize(const Reply& r, bool head, bool keep, const Server& sv) {
    std::string o = "HTTP/1.1 " + std::to_string(r.status) + " " + statusText(r.status) + "\r\n";
    for (auto& h : r.headers) {
        if (iequals(h.first, "Content-Length") || iequals(h.first, "Connection") || iequals(h.first, "Transfer-Encoding")) continue;
        o += h.first + ": " + h.second + "\r\n";
    }
    if (!sv.cors.empty() && !hasHeader(r.headers, "Access-Control-Allow-Origin")) {
        o += "Access-Control-Allow-Origin: " + sv.cors + "\r\n";
        if (sv.cors != "*") o += "Vary: Origin\r\n";
    }
    if (!hasHeader(r.headers, "X-Content-Type-Options")) o += "X-Content-Type-Options: nosniff\r\n";
    bool bodyless = r.status == 204 || r.status == 304;
    if (!bodyless) o += "Content-Length: " + std::to_string(r.body.size()) + "\r\n";
    o += keep ? "Connection: keep-alive\r\n\r\n" : "Connection: close\r\n\r\n";
    if (!head && !bodyless) o += r.body;
    return o;
}

// Reads one request. Returns 0 on success, -1 to drop the connection, or an
// HTTP status to answer with before closing.
static int readRequest(Conn& c, const Server& sv, RawRequest& q) {
    size_t end;
    while ((end = c.buf.find("\r\n\r\n")) == std::string::npos) {
        if (c.buf.size() > MAX_HEADER) return 431;
        if (!c.fill()) return -1;
        setTimeout(c.s, 20000);
    }
    if (end > MAX_HEADER) return 431;
    std::string head = c.buf.substr(0, end);
    c.buf.erase(0, end + 4);
    size_t eol = head.find("\r\n");
    std::string first = head.substr(0, eol);
    size_t s1 = first.find(' '), s2 = first.rfind(' ');
    if (s1 == std::string::npos || s2 == s1) return 400;
    q.method = first.substr(0, s1);
    q.target = first.substr(s1 + 1, s2 - s1 - 1);
    std::string ver = first.substr(s2 + 1);
    if (ver != "HTTP/1.1" && ver != "HTTP/1.0") return 400;
    q.http11 = ver == "HTTP/1.1";
    if (q.target.empty() || q.target[0] != '/') { if (q.target != "*") return 400; }
    size_t qm = q.target.find('?');
    q.path = q.target.substr(0, qm);
    q.query = qm == std::string::npos ? "" : q.target.substr(qm + 1);

    long long length = -1;
    bool chunked = false;
    while (eol != std::string::npos) {
        size_t st = eol + 2;
        eol = head.find("\r\n", st);
        std::string l = head.substr(st, eol == std::string::npos ? eol : eol - st);
        size_t colon = l.find(':');
        if (colon == std::string::npos || colon == 0 || l[0] == ' ' || l[0] == '\t' || l[colon - 1] == ' ') return 400;
        std::string k = toLower(l.substr(0, colon)), v = trim(l.substr(colon + 1));
        if (k == "content-length") {
            if (v.empty() || v.size() > 15 || v.find_first_not_of("0123456789") != std::string::npos) return 400;
            long long n = std::atoll(v.c_str());
            if (length >= 0 && n != length) return 400;
            length = n;
        }
        if (k == "transfer-encoding") { if (!iequals(v, "chunked")) return 501; chunked = true; }
        q.headers.push_back({k, v});
    }
    if (chunked && length >= 0) return 400;                   // ambiguous framing
    if (length > sv.maxBody) return 413;
    if ((length > 0 || chunked) && iequals(q.header("expect"), "100-continue") && !sendAll(c.s, "HTTP/1.1 100 Continue\r\n\r\n")) return -1;
    if (chunked) {
        std::string l;
        while (true) {
            if (!c.line(l)) return -1;
            l = trim(l.substr(0, l.find(';')));
            if (l.empty() || l.size() > 8 || l.find_first_not_of("0123456789abcdefABCDEF") != std::string::npos) return 400;
            size_t n = std::strtoul(l.c_str(), nullptr, 16);
            if (n == 0) break;
            if ((double)q.body.size() + (double)n > sv.maxBody) return 413;
            while (c.buf.size() < n + 2) if (!c.fill()) return -1;
            if (c.buf.compare(n, 2, "\r\n")) return 400;
            q.body.append(c.buf, 0, n);
            c.buf.erase(0, n + 2);
        }
        do { if (!c.line(l)) return -1; } while (!l.empty());  // trailers
    } else if (length > 0) {
        while (c.buf.size() < (size_t)length) if (!c.fill()) return -1;
        q.body = c.buf.substr(0, (size_t)length);
        c.buf.erase(0, (size_t)length);
    }
    return 0;
}

// A page on another site must not open a socket with the visitor's cookies.
static bool sameSite(const Server& sv, const RawRequest& q) {
    std::string from = q.header("origin");
    if (from.empty() || sv.cors == "*" || from == sv.cors) return true;
    size_t at = from.find("://");
    std::string host = at == std::string::npos ? "" : from.substr(at + 3), proxied = q.header("x-forwarded-host");
    return iequals(host, q.header("host")) || iequals(host, trim(proxied.substr(0, proxied.find(','))));
}

// Runs on a pooled thread, with at least the head of a request in `buf`.
static void serveConnection(Server& sv, Sock sock, const std::string& ip, std::string buf) {
    Conn c{sock, std::move(buf)};
    auto done = [&sv, sock] { closeSock(sock); --sv.connections; };
    while (true) {
        setTimeout(sock, 15000);
        RawRequest q;
        q.ip = ip;
        int st = readRequest(c, sv, q);
        if (st < 0) return done();
        bool upgrade = iequals(q.header("upgrade"), "websocket");
        std::string key = q.header("sec-websocket-key");
        if (upgrade && st == 0 && (q.method != "GET" || key.size() != 24 || q.header("sec-websocket-version") != "13")) st = 400;
        if (st > 0) {
            sendAll(sock, serialize(errorReply(st, statusText(st)), false, false, sv));
#ifdef _WIN32
            shutdown(sock, SD_SEND);
#else
            shutdown(sock, SHUT_WR);
#endif
            setTimeout(sock, 1000);                           // let the client read the answer first
            char drop[4096];
            for (int i = 0; i < 64 && recv(sock, drop, sizeof drop, 0) > 0; ++i) {}
            return done();
        }
        Reply r;
        std::string file;
        WsP socket;
        if (!sv.cors.empty() && q.method == "OPTIONS" && !q.header("access-control-request-method").empty()) {
            r.status = 204;
            r.headers = {{"Access-Control-Allow-Methods", "GET, POST, PUT, PATCH, DELETE, OPTIONS"}, {"Access-Control-Max-Age", "600"}};
            std::string want = q.header("access-control-request-headers");
            if (!want.empty()) r.headers.push_back({"Access-Control-Allow-Headers", want});
        } else if (upgrade && !sameSite(sv, q)) r = errorReply(403, "this origin is not allowed");
        else {
            LockHeld lock;
            r = route(sv, q, file, upgrade ? &socket : nullptr);
        }
        flushOut();
        if (socket) {
            setTimeout(sock, 30000);
            sendAll(sock, "HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Accept: " + socketAcceptKey(key) + "\r\n\r\n");
            startSocket(socket, sock, std::move(c.buf), false, &sv.stopping, [&sv] { --sv.connections; });
            return;
        }
        if (!file.empty()) {
            std::ifstream f(file, std::ios::binary);
            std::ostringstream ss;
            ss << f.rdbuf();
            r.body = ss.str();
            r.headers.push_back({"Content-Type", mimeType(fs::path(file).extension().string())});
        }
        std::string con = toLower(q.header("connection"));
        bool keep = (q.http11 ? con.find("close") == std::string::npos : con == "keep-alive") && !sv.stopping, ready = false;
        if (!sendAll(sock, serialize(r, q.method == "HEAD", keep, sv)) || !keep) return done();
        // A busy client sends the next request at once. Any other waits without a thread.
        if (c.buf.empty()) { waitReadable(&sock, 1, 1, &ready); if (ready && !c.fill()) return done(); }
        if (c.buf.find("\r\n\r\n") == std::string::npos) {
            awaitRequest(sock, std::move(c.buf), &sv.stopping, [&sv, sock, ip](std::string b) { serveConnection(sv, sock, ip, std::move(b)); }, [&sv] { --sv.connections; });
            return;
        }
    }
}

#ifdef SOMAXCONN_HINT
static const int BACKLOG = SOMAXCONN_HINT(4096);              // Windows
#else
static const int BACKLOG = 4096;
#endif
static Sock openListener(int family, const std::string& host, int& port, std::string& err) {
    Sock s = socket(family, SOCK_STREAM, 0);
    if (s == NOSOCK) { err = "socket"; return NOSOCK; }
    int one = 1;
#ifdef _WIN32
    setsockopt(s, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, (const char*)&one, sizeof one);
#else
    setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
#endif
    sockaddr_storage ss{};
    socklen_t len;
    if (family == AF_INET6) {
        setsockopt(s, IPPROTO_IPV6, IPV6_V6ONLY, (const char*)&one, sizeof one);
        auto* a = (sockaddr_in6*)&ss;
        a->sin6_family = AF_INET6; a->sin6_port = htons((unsigned short)port);
        len = sizeof *a;
        if (inet_pton(AF_INET6, host.c_str(), &a->sin6_addr) != 1) { err = "host sheriyalla (bad address)"; closeSock(s); return NOSOCK; }
    } else {
        auto* a = (sockaddr_in*)&ss;
        a->sin_family = AF_INET; a->sin_port = htons((unsigned short)port);
        len = sizeof *a;
        if (inet_pton(AF_INET, host.c_str(), &a->sin_addr) != 1) { err = "host sheriyalla (bad address)"; closeSock(s); return NOSOCK; }
    }
    if (bind(s, (sockaddr*)&ss, len) || listen(s, BACKLOG)) { err = "port upayogathilaanu (port is in use or not allowed)"; closeSock(s); return NOSOCK; }
    if (port == 0) {
        getsockname(s, (sockaddr*)&ss, &len);
        port = ntohs(family == AF_INET6 ? ((sockaddr_in6*)&ss)->sin6_port : ((sockaddr_in*)&ss)->sin_port);
    }
    return s;
}

static void acceptLoop(Server& sv, std::vector<Sock> socks) {
    while (!sv.stopping) {
        bool ready[2] = {false, false};
        if (!waitReadable(socks.data(), (int)socks.size(), 200, ready)) continue;
        for (size_t i = 0; i < socks.size(); ++i) {
            if (!ready[i]) continue;
            sockaddr_storage from{};
            socklen_t len = sizeof from;
            Sock c = accept(socks[i], (sockaddr*)&from, &len);
            if (c == NOSOCK) {                                // perhaps out of file descriptors: do not spin
                std::this_thread::sleep_for(std::chrono::milliseconds(10));
                continue;
            }
            if (sv.connections >= MAX_CONNECTIONS) {
                sendAll(c, serialize(errorReply(503, "server busy"), false, false, sv));
                closeSock(c);
                continue;
            }
            char ip[64] = "";
            if (from.ss_family == AF_INET6) inet_ntop(AF_INET6, &((sockaddr_in6*)&from)->sin6_addr, ip, sizeof ip);
            else inet_ntop(AF_INET, &((sockaddr_in*)&from)->sin_addr, ip, sizeof ip);
            int one = 1;
            setsockopt(c, IPPROTO_TCP, TCP_NODELAY, (const char*)&one, sizeof one);
            ++sv.connections;
            std::string peer = ip;
            awaitRequest(c, "", &sv.stopping, [&sv, c, peer](std::string b) { serveConnection(sv, c, peer, std::move(b)); }, [&sv] { --sv.connections; });
        }
    }
    for (Sock s : socks) closeSock(s);
}

// Each connection is a file, and the usual limit is only 1024 (macOS: 256).
void allowManyFiles() {
#ifndef _WIN32
    rlimit r{};
    if (getrlimit(RLIMIT_NOFILE, &r)) return;
    for (rlim_t want : {(rlim_t)MAX_CONNECTIONS + 100, (rlim_t)10240}) {   // macOS refuses more than 10240 by default
        rlim_t n = r.rlim_max == RLIM_INFINITY ? want : std::min(want, r.rlim_max);
        if (n <= r.rlim_cur) return;
        rlimit up = r;
        up.rlim_cur = n;
        if (!setrlimit(RLIMIT_NOFILE, &up)) return;
    }
#endif
}

static std::vector<Sock> beginListening(Server& sv, Args& a) {
    if (sv.running) fail("server already odunnu (server is already running)");
    long long port = a.integer(0);
    if (port < 0 || port > 65535) fail("port 0 muthal 65535 vare (port must be 0-65535)");
    std::string host = a.str(1, "127.0.0.1"), err;
    if (host == "localhost") host = "127.0.0.1";
    sv.port = (int)port;
    std::vector<Sock> socks;
    Sock s = openListener(host.find(':') != std::string::npos ? AF_INET6 : AF_INET, host, sv.port, err);
    if (s == NOSOCK) fail("port " + std::to_string(port) + "-il thudangaan pattilla: " + err);
    socks.push_back(s);
    if (host == "127.0.0.1") {                                // "localhost" often means ::1 first
        int p = sv.port; std::string ignore;
        Sock s6 = openListener(AF_INET6, "::1", p, ignore);
        if (s6 != NOSOCK) socks.push_back(s6);
    }
    allowManyFiles();
    sv.stopping = false;
    sv.running = true;
    // Connections may outlive the program's own reference to its server.
    static auto* started = new std::vector<ServerP>();
    started->push_back(serverOf(a));
    return socks;
}

template <int M> static Value routeMethod(Args& a) {
    static const char* names[] = {"GET", "POST", "PUT", "PATCH", "DELETE", "*", "SOCKET"};
    const std::string& p = a.str(0);
    if (p.empty() || p[0] != '/') fail("route '/' il thudanganam (a route must start with '/'): " + p);
    serverOf(a)->routes.push_back({names[M], splitPath(p), a.fn(1)});
    return a.self;
}

// app.page("/", "client.mang"): a page whose program runs in the browser. It is
// compiled again when one of its files has changed.
static Value webPageRoute(Args& a) {
    struct Compiled { std::string path, html; std::vector<std::pair<std::string, fs::file_time_type>> files; };
    auto c = std::make_shared<Compiled>();
    c->path = resolveImport(tl.file ? *tl.file : "", a.str(1));
    auto build = [c] {
        WebProgram w = compileWeb(c->path);
        for (auto& t : w.warnings) writeErr("[page] " + t + "\n");
        c->html = webPage(c->path, w.script);
        c->files.clear();
        std::error_code ec;
        for (auto& f : w.files) c->files.push_back({f, fs::last_write_time(f, ec)});
    };
    build();                                                  // mistakes stop the server from starting
    Value handler(static_cast<Obj*>(new Native("page", 0, 1, [c, build](Args&) {
        bool stale = false;
        std::error_code ec;
        if (!gBundle) for (auto& f : c->files) stale = stale || fs::last_write_time(f.first, ec) != f.second;
        Value h = Value::map();
        h.asMap()->m.set("Content-Type", S("text/html; charset=utf-8"));
        if (stale) try { build(); } catch (ScriptError& e) {
            writeErr("[page] " + e.report());
            return makeResponse(500, S("<!doctype html><meta charset=\"utf-8\"><pre>" + htmlEscape(e.report()) + "</pre>"), h);
        }
        return makeResponse(200, S(c->html), h);
    })));
    Value args[2] = {a.v[0], handler};
    Args r{args, 2, a.self, a.name};
    return routeMethod<0>(r);
}

// ---------------------------------------------------------------------------
// Client
// ---------------------------------------------------------------------------
struct ClientRequest { std::string method, url, body; Headers headers; int timeoutMs = 30000; double maxSize = 100.0 * 1024 * 1024; };
struct ClientReply { int status = 0; Headers headers; std::string body, error; };

static void parseHeaderBlock(const std::string& raw, Headers& out) {
    std::istringstream in(raw);
    for (std::string l; std::getline(in, l);) {
        if (!l.empty() && l.back() == '\r') l.pop_back();
        size_t c = l.find(':');
        if (c != std::string::npos) out.push_back({toLower(l.substr(0, c)), trim(l.substr(c + 1))});
    }
}

#ifdef _WIN32
static std::wstring wide(const std::string& s) {
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
    std::wstring w((size_t)n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), &w[0], n);
    return w;
}
struct WinHandle { HINTERNET h; WinHandle(HINTERNET x) : h(x) {} ~WinHandle() { if (h) WinHttpCloseHandle(h); } operator HINTERNET() const { return h; } };
// Asynchronous mode, because only there can the timeout cover the whole request.
struct AsyncCall {
    HANDLE step = CreateEventA(nullptr, FALSE, FALSE, nullptr), closed = CreateEventA(nullptr, TRUE, FALSE, nullptr);
    DWORD error = 0, read = 0;
    ~AsyncCall() { CloseHandle(step); CloseHandle(closed); }
};
static void CALLBACK onHttpEvent(HINTERNET, DWORD_PTR ctx, DWORD status, LPVOID info, DWORD len) {
    auto* c = (AsyncCall*)ctx;
    if (!c) return;
    switch (status) {
        case WINHTTP_CALLBACK_STATUS_READ_COMPLETE: c->read = len; SetEvent(c->step); break;
        case WINHTTP_CALLBACK_STATUS_SENDREQUEST_COMPLETE:
        case WINHTTP_CALLBACK_STATUS_HEADERS_AVAILABLE: SetEvent(c->step); break;
        case WINHTTP_CALLBACK_STATUS_REQUEST_ERROR: c->error = ((WINHTTP_ASYNC_RESULT*)info)->dwError; SetEvent(c->step); break;
        case WINHTTP_CALLBACK_STATUS_HANDLE_CLOSING: SetEvent(c->closed); break;
    }
}
static ClientReply sendRequest(const ClientRequest& q) {
    ClientReply r;
    ULONGLONG deadline = GetTickCount64() + (ULONGLONG)q.timeoutMs;
    AsyncCall call;
    char buf[16384];                                          // WinHTTP writes here until the handle is closed
    auto oops = [&](const char* what) {
        DWORD e = GetLastError();
        r.error = e == ERROR_WINHTTP_TIMEOUT ? "samayam kazhinju (timed out)" :
                  e == ERROR_WINHTTP_NAME_NOT_RESOLVED ? "host kandilla (host not found)" :
                  e == ERROR_WINHTTP_CANNOT_CONNECT || e == ERROR_WINHTTP_CONNECTION_ERROR ? "connect cheyyaan pattilla (cannot connect)" :
                  e == ERROR_WINHTTP_SECURE_FAILURE ? "TLS certificate sheriyalla (certificate error)" :
                  std::string(what) + " failed, code " + std::to_string(e);
        return r;
    };
    std::wstring url = wide(q.url);
    URL_COMPONENTS u{};
    u.dwStructSize = sizeof u;
    u.dwHostNameLength = u.dwUrlPathLength = u.dwExtraInfoLength = (DWORD)-1;
    if (!WinHttpCrackUrl(url.c_str(), 0, 0, &u)) { r.error = "URL sheriyalla (invalid URL)"; return r; }
    std::wstring host(u.lpszHostName, u.dwHostNameLength), path(u.lpszUrlPath, u.dwUrlPathLength + u.dwExtraInfoLength);
    path = path.substr(0, path.find(L'#'));
    WinHandle ses(WinHttpOpen(L"manglish/" MANGLISH_VERSION, WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, nullptr, nullptr, WINHTTP_FLAG_ASYNC));
    if (!ses.h) return oops("WinHttpOpen");
    WinHttpSetTimeouts(ses, q.timeoutMs, q.timeoutMs, q.timeoutMs, q.timeoutMs);
    WinHandle con(WinHttpConnect(ses, host.c_str(), u.nPort, 0));
    if (!con.h) return oops("WinHttpConnect");
    WinHandle req(WinHttpOpenRequest(con, wide(q.method).c_str(), path.empty() ? L"/" : path.c_str(), nullptr, nullptr, nullptr,
                                     u.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0));
    if (!req.h) return oops("WinHttpOpenRequest");
    struct Closer {                                           // no callback may outlive `call`, `buf` or `q`
        WinHandle& h; AsyncCall& c; bool armed = false;
        ~Closer() { WinHttpCloseHandle(h.h); h.h = nullptr; if (armed) WaitForSingleObject(c.closed, INFINITE); }
    } closer{req, call};
    DWORD_PTR ctx = (DWORD_PTR)&call;
    if (!WinHttpSetOption(req, WINHTTP_OPTION_CONTEXT_VALUE, &ctx, sizeof ctx) ||
        WinHttpSetStatusCallback(req, onHttpEvent, WINHTTP_CALLBACK_FLAG_ALL_COMPLETIONS | WINHTTP_CALLBACK_FLAG_HANDLES, 0) == WINHTTP_INVALID_STATUS_CALLBACK)
        return oops("callback");
    closer.armed = true;
    // Starts one step and waits for it to finish, fail, or run out of time.
    auto finish = [&](BOOL started) {
        if (!started) return false;
        ULONGLONG now = GetTickCount64();
        if (now >= deadline || WaitForSingleObject(call.step, (DWORD)(deadline - now)) != WAIT_OBJECT_0) { SetLastError(ERROR_WINHTTP_TIMEOUT); return false; }
        if (call.error) { SetLastError(call.error); return false; }
        return true;
    };
    DWORD off = WINHTTP_DISABLE_COOKIES;
    WinHttpSetOption(req, WINHTTP_OPTION_DISABLE_FEATURE, &off, sizeof off);
    DWORD dec = WINHTTP_DECOMPRESSION_FLAG_ALL;
    WinHttpSetOption(req, WINHTTP_OPTION_DECOMPRESSION, &dec, sizeof dec);
    std::string hs;
    for (auto& h : q.headers) hs += h.first + ": " + h.second + "\r\n";
    std::wstring wh = wide(hs);
    if (!finish(WinHttpSendRequest(req, wh.empty() ? nullptr : wh.c_str(), (DWORD)wh.size(), q.body.empty() ? nullptr : (void*)q.body.data(),
                            (DWORD)q.body.size(), (DWORD)q.body.size(), ctx))) return oops("send");
    if (!finish(WinHttpReceiveResponse(req, nullptr))) return oops("receive");
    DWORD st = 0, n = sizeof st;
    WinHttpQueryHeaders(req, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, nullptr, &st, &n, nullptr);
    r.status = (int)st;
    n = 0;
    WinHttpQueryHeaders(req, WINHTTP_QUERY_RAW_HEADERS_CRLF, nullptr, nullptr, &n, nullptr);
    std::wstring raw(n / 2, L'\0');
    if (n && WinHttpQueryHeaders(req, WINHTTP_QUERY_RAW_HEADERS_CRLF, nullptr, &raw[0], &n, nullptr)) {
        int k = WideCharToMultiByte(CP_UTF8, 0, raw.data(), (int)(n / 2), nullptr, 0, nullptr, nullptr);
        std::string u8((size_t)k, '\0');
        WideCharToMultiByte(CP_UTF8, 0, raw.data(), (int)(n / 2), &u8[0], k, nullptr, nullptr);
        parseHeaderBlock(u8, r.headers);
    }
    while (true) {
        if (!finish(WinHttpReadData(req, buf, sizeof buf, nullptr))) return oops("read");
        if (!call.read) break;
        r.body.append(buf, call.read);
        if ((double)r.body.size() > q.maxSize) { r.error = "response valare valuthaanu (response too large)"; return r; }
    }
    return r;
}
#else
// The few libcurl entry points we need, resolved at run time so that building
// Manglish does not require curl's headers.
struct Curl {
    void* (*init)(); int (*setopt)(void*, int, ...); int (*perform)(void*); void (*cleanup)(void*);
    int (*getinfo)(void*, int, ...); void* (*slist)(void*, const char*); void (*slistFree)(void*); const char* (*strerr)(int);
    bool ok = false;
    Curl() {
        void* h = nullptr;
        for (const char* n : {"libcurl.so.4", "libcurl-gnutls.so.4", "libcurl.so", "libcurl.4.dylib", "/usr/lib/libcurl.4.dylib"})
            if ((h = dlopen(n, RTLD_NOW | RTLD_GLOBAL))) break;
        if (!h) return;
        auto get = [&](auto& f, const char* n) { f = reinterpret_cast<std::decay_t<decltype(f)>>(dlsym(h, n)); return f != nullptr; };
        int (*globalInit)(long) = nullptr;
        ok = get(init, "curl_easy_init") && get(setopt, "curl_easy_setopt") && get(perform, "curl_easy_perform") && get(cleanup, "curl_easy_cleanup") &&
             get(getinfo, "curl_easy_getinfo") && get(slist, "curl_slist_append") && get(slistFree, "curl_slist_free_all") && get(strerr, "curl_easy_strerror") &&
             get(globalInit, "curl_global_init") && globalInit(3) == 0;
    }
};
struct Sink { std::string* out; double max; };
static size_t curlWrite(char* p, size_t a, size_t b, void* u) {
    auto* s = (Sink*)u;
    if ((double)s->out->size() + (double)(a * b) > s->max) return 0;
    s->out->append(p, a * b);
    return a * b;
}
static ClientReply sendRequest(const ClientRequest& q) {
    static Curl c;
    ClientReply r;
    if (!c.ok) { r.error = "libcurl kandilla (install libcurl to use the HTTP client)"; return r; }
    void* h = c.init();
    if (!h) { r.error = "curl init failed"; return r; }
    std::string raw;
    Sink body{&r.body, q.maxSize}, head{&raw, 1 << 20};
    void* list = nullptr;
    for (auto& x : q.headers) list = c.slist(list, (x.first + ": " + x.second).c_str());
    list = c.slist(list, "Expect:");
    size_t (*wr)(char*, size_t, size_t, void*) = curlWrite;
    c.setopt(h, 10002, q.url.c_str());                        // URL
    c.setopt(h, 10036, q.method.c_str());                     // CUSTOMREQUEST
    if (q.method == "HEAD") c.setopt(h, 44, 1L);              // NOBODY
    if (!q.body.empty() || q.method == "POST") { c.setopt(h, 30120, (long long)q.body.size()); c.setopt(h, 10015, q.body.data()); }  // POSTFIELDSIZE_LARGE, POSTFIELDS
    c.setopt(h, 10023, list);                                 // HTTPHEADER
    c.setopt(h, 10018, "manglish/" MANGLISH_VERSION);         // USERAGENT
    c.setopt(h, 20011, wr); c.setopt(h, 10001, (void*)&body); // WRITEFUNCTION, WRITEDATA
    c.setopt(h, 20079, wr); c.setopt(h, 10029, (void*)&head); // HEADERFUNCTION, HEADERDATA
    c.setopt(h, 52, 1L); c.setopt(h, 68, 10L);                // FOLLOWLOCATION, MAXREDIRS
    c.setopt(h, 181, 3L); c.setopt(h, 182, 3L);               // PROTOCOLS, REDIR_PROTOCOLS: http and https only
    c.setopt(h, 155, (long)q.timeoutMs);                      // TIMEOUT_MS
    c.setopt(h, 99, 1L);                                      // NOSIGNAL
    c.setopt(h, 10102, "");                                   // ACCEPT_ENCODING: everything supported
    int rc = c.perform(h);
    if (rc) r.error = rc == 28 ? "samayam kazhinju (timed out)" : rc == 6 ? "host kandilla (host not found)" : rc == 7 ? "connect cheyyaan pattilla (cannot connect)" : c.strerr(rc);
    long st = 0;
    c.getinfo(h, 0x200002, &st);                              // RESPONSE_CODE
    r.status = (int)st;
    size_t last = raw.rfind("HTTP/");                         // headers of the final response only
    parseHeaderBlock(last == std::string::npos ? raw : raw.substr(last), r.headers);
    c.slistFree(list);
    c.cleanup(h);
    return r;
}
#endif

static Value request(const std::string& method, const std::string& url, const Value& body, const Value& opts) {
    ClientRequest q;
    q.method = method;
    q.url = url;
    std::string low = toLower(url);
    if (low.compare(0, 7, "http://") && low.compare(0, 8, "https://")) fail("URL http:// allenkil https:// il thudanganam (URL must start with http:// or https://)");
    for (char c : url) if ((unsigned char)c <= 0x20) fail("URL-il space pattilla; http.encode upayogikku (URL contains spaces; use http.encode)");
    for (char c : method) if (c < 'A' || c > 'Z') fail("method sheriyalla (invalid HTTP method): " + method);
    if (opts.isMap()) {
        Table& o = opts.asMap()->m;
        if (Value* h = o.find("headers")) {
            if (!h->isMap()) fail("headers oru map aayirikkanam (headers must be a map)");
            for (auto& e : h->asMap()->m.e) if (e.key) addHeader(q.headers, e.key->s, toString(e.val));
        }
        if (Value* t = o.find("timeout")) { if (!t->isNum() || !(t->n >= 1 && t->n <= 3600000)) fail("timeout 1 muthal 3600000 ms vare"); q.timeoutMs = (int)t->n; }
    }
    if (body.isStr()) q.body = body.s();
    else if (!body.isNil()) {
        q.body = jsonStringify(body);
        if (!hasHeader(q.headers, "Content-Type")) q.headers.push_back({"Content-Type", "application/json"});
    }
    ClientReply r;
    { LockReleased free; r = sendRequest(q); }
    if (!r.error.empty()) fail(method + " " + url + ": " + r.error);
    Value out = Value::map(), h = Value::map(), json;
    std::string type;
    for (auto& x : r.headers) {
        Value* had = h.asMap()->m.find(x.first);
        h.asMap()->m.set(x.first, S(had ? had->s() + ", " + x.second : x.second));
        if (x.first == "content-type") type = toLower(x.second);
    }
    if (type.find("json") != std::string::npos && !r.body.empty()) { try { json = jsonParse(r.body); } catch (ScriptError&) {} }
    Table& m = out.asMap()->m;
    m.set("status", N(r.status));
    m.set("ok", Value::boolean(r.status >= 200 && r.status < 300));
    m.set("headers", h);
    m.set("body", S(r.body));
    m.set("json", json);
    return out;
}

// ---------------------------------------------------------------------------
void initHttp() {
#ifdef _WIN32
    WSADATA wsa;
    WSAStartup(MAKEWORD(2, 2), &wsa);
#else
    std::signal(SIGPIPE, SIG_IGN);
#endif
    gResponseClass = nativeClass("Response", {});
    gServerClass = nativeClass("Server", {
        {"get", 2, 2, routeMethod<0>}, {"post", 2, 2, routeMethod<1>}, {"put", 2, 2, routeMethod<2>},
        {"patch", 2, 2, routeMethod<3>}, {"delete", 2, 2, routeMethod<4>}, {"any", 2, 2, routeMethod<5>}, {"socket", 2, 2, routeMethod<6>},
        {"page", 2, 2, webPageRoute},
        {"use", 1, 1, [](Args& a) { serverOf(a)->before.push_back(a.fn(0)); return a.self; }},
        {"static", 2, 2, [](Args& a) { serverOf(a)->statics.push_back({splitPath(a.str(0)), a.str(1)}); return a.self; }},
        {"cors", 0, 1, [](Args& a) { Headers h; addHeader(h, "Origin", a.str(0, "*")); serverOf(a)->cors = h[0].second; return a.self; }},
        {"maxBody", 1, 1, [](Args& a) { serverOf(a)->maxBody = a.num(0); return a.self; }},
        {"onError", 1, 1, [](Args& a) { serverOf(a)->onError = a.fn(0); return a.self; }},
        {"onMissing", 1, 1, [](Args& a) { serverOf(a)->onMissing = a.fn(0); return a.self; }},
        {"listen", 1, 2, [](Args& a) {                        // blocks until stop()
            ServerP sv = serverOf(a);
            auto socks = beginListening(*sv, a);
            { LockReleased r; acceptLoop(*sv, socks); }
            sv->running = false;
            return Value();
        }},
        {"start", 1, 2, [](Args& a) {                         // runs in the background, returns the port
            ServerP sv = serverOf(a);
            auto socks = beginListening(*sv, a);
            addLive(1);
            spawnThread([sv, socks]() mutable {
                acceptLoop(*sv, socks);
                LockHeld lock;
                sv->running = false;
                sv.reset();
                addLive(-1);
            }, 1 << 20);
            return N(sv->port);
        }},
        {"stop", 0, 0, [](Args& a) { serverOf(a)->stopping = true; wakeWatchers(); return Value(); }},
    });

    ModuleBuilder http("http");
    initSocket(http);
    http.fn("server", 0, 0, [](Args&) {
            Ref<Inst> i(new Inst(gServerClass));
            i->native = std::shared_ptr<void>(new ServerP(new Server()), [](void* p) { delete (ServerP*)p; });
            return Value(static_cast<Obj*>(i.p));
        })
        .fn("response", 1, 3, [](Args& a) {                   // status, body, headers
            long long st = a.integer(0);
            if (st < 200 || st > 599) fail("status 200 muthal 599 vare (status must be 200-599)");
            return makeResponse((int)st, a.any(1), a.has(2) ? Value(static_cast<Obj*>(a.map(2))) : Value());
        })
        .fn("html", 1, 2, [](Args& a) {
            Value h = Value::map();
            h.asMap()->m.set("Content-Type", S("text/html; charset=utf-8"));
            return makeResponse((int)a.integer(1, 200), isHtmlNode(a.v[0]) ? a.v[0] : S(a.str(0)), h);
        })
        .fn("redirect", 1, 2, [](Args& a) {
            Value h = Value::map();
            h.asMap()->m.set("Location", S(a.str(0)));
            return makeResponse((int)a.integer(1, 302), Value(), h);
        })
        .fn("cookie", 2, 3, [](Args& a) {                     // value for a Set-Cookie header
            std::string c = a.str(0) + "=" + urlEncode(toString(a.v[1]));
            Table none, &o = a.has(2) ? a.map(2)->m : none;
            auto opt = [&](const char* k) { Value* v = o.find(k); return v ? *v : Value(); };
            c += "; Path=" + (opt("path").isNil() ? std::string("/") : toString(opt("path")));
            if (!opt("maxAge").isNil()) c += "; Max-Age=" + toString(opt("maxAge"));
            if (!opt("domain").isNil()) c += "; Domain=" + toString(opt("domain"));
            if (opt("httpOnly").isNil() || truthy(opt("httpOnly"))) c += "; HttpOnly";
            if (truthy(opt("secure"))) c += "; Secure";
            c += "; SameSite=" + (opt("sameSite").isNil() ? std::string("Lax") : toString(opt("sameSite")));
            return S(c);
        })
        .fn("encode", 1, 1, [](Args& a) { return S(urlEncode(toString(a.v[0]))); })
        .fn("decode", 1, 1, [](Args& a) { return S(urlDecode(a.str(0), false)); })
        .fn("get", 1, 2, [](Args& a) { return request("GET", a.str(0), Value(), a.any(1)); })
        .fn("delete", 1, 2, [](Args& a) { return request("DELETE", a.str(0), Value(), a.any(1)); })
        .fn("post", 1, 3, [](Args& a) { return request("POST", a.str(0), a.any(1), a.any(2)); })
        .fn("put", 1, 3, [](Args& a) { return request("PUT", a.str(0), a.any(1), a.any(2)); })
        .fn("patch", 1, 3, [](Args& a) { return request("PATCH", a.str(0), a.any(1), a.any(2)); })
        .fn("request", 2, 4, [](Args& a) { return request(a.str(0), a.str(1), a.any(2), a.any(3)); });
}
