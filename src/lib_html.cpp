// html — pages as Manglish values, in programs on the server and in the browser
// (web_runtime.cpp has the same rules). Text is always escaped.
// Also: page, js and storage, which only work in the browser.
#include "interp.h"
#include "web.h"
#include <cctype>
#include <cstring>
#include <sstream>

const char* const HTML_TAGS =
    "a abbr address area article aside audio b bdi bdo blockquote body br button canvas caption cite code col colgroup data datalist dd del details dfn "
    "dialog div dl dt em embed fieldset figcaption figure footer form h1 h2 h3 h4 h5 h6 head header hgroup hr html i iframe img input ins kbd label legend li "
    "link main mark menu meta meter nav noscript object ol optgroup option output p picture pre progress q rp rt ruby s samp script search section select "
    "small source span strong style sub summary sup table tbody td template textarea tfoot th thead time title tr track u ul var video wbr "
    "svg g path circle ellipse rect line polyline polygon text tspan defs linearGradient radialGradient stop clipPath mask pattern use";

static Class* gNodeClass;
static bool isNode(const Value& v) { return v.t == T::Inst && v.asInst()->cls.p == gNodeClass; }
static Value* part(const Value& n, const char* k) { return n.asInst()->f.find(k); }

static void addChildren(const Value& v, std::vector<Value>& out, int depth = 0) {
    if (depth > 200) fail("html valare aazhathil (children nested too deeply)");
    if (v.isArr()) { for (size_t i = 0; i < v.asArr()->v.size(); ++i) addChildren(v.asArr()->v[i], out, depth + 1); }
    else if (!v.isNil() && v.t != T::Bool) out.push_back(isNode(v) ? v : Value::str(toString(v)));
}
static bool validName(const std::string& s, const char* first, const char* rest) {
    auto in = [](char c, const char* extra) { return std::isalnum((unsigned char)c) || std::strchr(extra, c); };
    if (s.empty() || std::isdigit((unsigned char)s[0]) || !in(s[0], first)) return false;
    for (char c : s) if (!c || !in(c, rest)) return false;
    return true;
}
static bool isEvent(const std::string& k) { return toLower(k).compare(0, 2, "on") == 0; }

static Value element(const std::string& tag, const Value* v, int n) {
    if (!validName(tag, "", "-")) fail("tag sheriyalla (invalid tag name): " + tag);
    bool own = n > 0 && v[0].isMap();
    Value attrs = own ? v[0] : Value::map(), kids = Value::arr();
    for (auto& e : attrs.asMap()->m.e) {
        if (!e.key) continue;
        const std::string& k = e.key->s;
        std::string low = toLower(k);
        if (!validName(k, "_:", "_:.-")) fail("attribute sheriyalla (invalid attribute name): " + k);
        if (isEvent(k) && !e.val.isNil() && !(e.val.t == T::Bool && !e.val.b) && !e.val.isCallable()) fail("'" + k + "' inu cheyyuka venam (an event needs a function)");
        if (low == "href" || low == "src" || low == "action" || low == "formaction" || low == "xlink:href") {
            std::string url;
            for (char c : toString(e.val)) if ((unsigned char)c > 0x20) url += c;
            if (toLower(url).compare(0, 11, "javascript:") == 0) fail("'" + k + "'-il javascript: pattilla (javascript: links are not allowed)");
        }
    }
    for (int i = own ? 1 : 0; i < n; ++i) addChildren(v[i], kids.asArr()->v);
    Ref<Inst> node(new Inst(gNodeClass));
    node->f.set("tag", Value::str(tag));
    node->f.set("attrs", attrs);
    node->f.set("children", kids);
    return Value(static_cast<Obj*>(node.p));
}

static void write(const Value& n, std::string& out) {
    if (n.isStr()) { out += htmlEscape(n.s()); return; }
    checkStack();
    const std::string tag = part(n, "tag")->s(), low = toLower(tag);
    auto& kids = part(n, "children")->asArr()->v;
    if (tag == "raw") { for (auto& k : kids) out += k.s(); return; }
    out += "<" + tag;
    for (auto& e : part(n, "attrs")->asMap()->m.e) {
        if (!e.key || e.val.isNil() || e.val.isCallable() || e.key->s == "key" || (e.val.t == T::Bool && !e.val.b)) continue;
        out += " " + e.key->s;
        if (e.val.t == T::Bool) continue;
        std::string text;
        if (e.key->s == "style" && e.val.isMap()) {
            for (auto& s : e.val.asMap()->m.e) if (s.key) text += (text.empty() ? "" : "; ") + s.key->s + ": " + toString(s.val);
        } else text = toString(e.val);
        out += "=\"" + htmlEscape(text) + "\"";
    }
    out += ">";
    for (const char* v : {"area", "base", "br", "col", "embed", "hr", "img", "input", "link", "meta", "source", "track", "wbr"}) if (low == v) return;
    if (low == "script" || low == "style") {                  // browsers do not unescape these
        std::string text;
        for (auto& k : kids) { if (!k.isStr()) fail("<" + tag + ">-il text mathram (only text is allowed inside this tag)"); text += k.s(); }
        if (text.find("</") != std::string::npos) fail("<" + tag + ">-il '</' pattilla (not allowed inside this tag)");
        out += text;
    } else for (size_t i = 0; i < kids.size(); ++i) write(kids[i], out);
    out += "</" + tag + ">";
}
std::string renderHtml(const Value& v) {
    std::vector<Value> nodes;
    addChildren(v, nodes);
    std::string out;
    for (auto& n : nodes) write(n, out);
    return out;
}
bool isHtmlNode(const Value& v) { return isNode(v); }

static void onlyInBrowser(const char* module, const char* names) {
    ModuleBuilder m(module);
    std::istringstream in(names);
    for (std::string n; in >> n;)
        m.fn(n.c_str(), 0, -1, [module, n](Args&) -> Value {
            fail("'" + std::string(module) + "." + n + "' browser-il mathram; 'manglish web' upayogikku (only works in the browser; use 'manglish web')");
        });
}

void initHtml() {
    gNodeClass = nativeClass("Node", {});
    ModuleBuilder m("html");
    std::istringstream in(HTML_TAGS);
    for (std::string tag; in >> tag;) m.fn(tag.c_str(), 0, -1, [tag](Args& a) { return element(tag, a.v, a.n); });
    m.fn("tag", 1, -1, [](Args& a) { return element(a.str(0), a.v + 1, a.n - 1); });
    m.fn("raw", 1, 1, [](Args& a) {                           // HTML from a source you trust, as it is
        a.str(0);
        Value n = element("raw", nullptr, 0);
        part(n, "children")->asArr()->v.push_back(a.v[0]);
        return n;
    });
    m.fn("render", 1, 1, [](Args& a) { return Value::str(renderHtml(a.v[0])); });
    onlyInBrowser("page", "show refresh title css find on path query go");
    onlyInBrowser("storage", "get set remove");
    onlyInBrowser("js", "get set call new");
}
