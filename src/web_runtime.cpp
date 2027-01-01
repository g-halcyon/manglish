// The part of Manglish that runs in the browser, in JavaScript. web.cpp puts it
// in front of every compiled program. It mirrors value.cpp, interp.cpp and the
// libraries; tests/web_test.mang runs the same tests through both.
//
// Strings hold UTF-8 bytes, one per JavaScript character, so that lengths and
// positions agree with the interpreter; enc() and dec() convert at the border.
//
// A function that may wait (http.get, task.sleep) is compiled to a generator.
// Calling one gives a generator object, which the caller runs with yield*;
// waiting is yielding a promise all the way up to step().
#include "web.h"

// Pieces, because MSVC limits a string literal to 16 KB.
const std::vector<const char*>& webRuntime() {
    static const std::vector<const char*> parts = {
R"JS(
const $G = function () {};
$G.prototype = Object.getPrototypeOf(function* () {}).prototype;
const enc = s => /^[\x00-\x7f]*$/.test(s) ? s : fromBytes(new TextEncoder().encode(s));
const dec = s => /^[\x00-\x7f]*$/.test(s) ? s : new TextDecoder("utf-8", { ignoreBOM: true }).decode(toBytes(s));
const toBytes = s => { const b = new Uint8Array(s.length); for (let i = 0; i < s.length; i++) b[i] = s.charCodeAt(i); return b; };
function fromBytes(b) {
  let s = "";
  for (let i = 0; i < b.length; i += 8192) s += String.fromCharCode.apply(null, b.subarray(i, i + 8192));
  return s;
}

// ---------------------------------------------------------------- values
// illa = null, an unassigned variable = undefined; numbers, booleans, strings,
// Array and Map (shreni, nighandu) are JavaScript's own.
class $F { constructor(d, f) { this.d = d; this.f = f; } }                  // cheyyuka; d describes it
class Nat { constructor(n, a, b, f) { this.n = n; this.a = a; this.b = b; this.f = f; } }   // f(args, self)
class Bound { constructor(self, fn) { this.self = self; this.fn = fn; } }
class Cls {
  constructor(name, parent, builtin) { this.name = name; this.parent = parent; this.methods = new Map(); this.builtin = !!builtin; }
  find(k) { for (let c = this; c; c = c.parent) { const m = c.methods.get(k); if (m) return m; } }
}
class Inst { constructor(cls) { this.cls = cls; this.f = new Map(); } }
class Super { constructor(self, from) { this.self = self; this.from = from; } }
const callable = v => v instanceof $F || v instanceof Nat || v instanceof Bound || v instanceof Cls;

function typeName(v) {
  if (v == null) return "illa";
  switch (typeof v) { case "number": return "akkam"; case "boolean": return "sathyam"; case "string": return "vakku"; }
  return Array.isArray(v) ? "shreni" : v instanceof Map ? "nighandu" : v instanceof Cls ? "vargam" : v instanceof Inst ? v.cls.name : "cheyyuka";
}
function $tr(v) {                                   // truthy
  if (v === true) return true;
  if (v == null || v === false || v === 0 || v === "") return false;
  return Array.isArray(v) ? v.length > 0 : v instanceof Map ? v.size > 0 : true;
}
function digits(a, p) {                             // like toExponential(p - 1), but exact ties go to the even digit, as in C
  const t = a.toExponential(p - 1), all = a.toExponential(100).split("e"), m = all[0].replace(/0+$/, "");
  return m.length === p + 2 && m.endsWith("5") && "02468".includes(m[p]) ? m.slice(0, -1) + "e" + all[1] : t;
}
function numText(d) {                               // like C's %.15g, with more digits only if needed
  if (Number.isInteger(d) && Math.abs(d) < 1e15) return String(d);
  if (d !== d) return "nan";
  if (!Number.isFinite(d)) return d < 0 ? "-inf" : "inf";
  let p = 15, t;
  for (; ; p++) { t = digits(Math.abs(d), p); if (p === 17 || Number(t) === Math.abs(d)) break; }
  let [m, e] = t.split("e");
  const sign = d < 0 ? "-" : "";
  e = Number(e);
  if (e < -4 || e >= p) {
    if (m.includes(".")) m = m.replace(/\.?0+$/, "");
    return sign + m + "e" + (e < 0 ? "-" : "+") + String(Math.abs(e)).padStart(2, "0");
  }
  m = m.replace(".", "");
  if (e < 0) m = "0." + "0".repeat(-e - 1) + m;
  else if (e < p - 1) m = m.slice(0, e + 1) + "." + m.slice(e + 1);
  return sign + (m.includes(".") ? m.replace(/\.?0+$/, "") : m);
}
function fixed(x, d) {                              // C's %.*f: exact ties go to the even digit
  if (x !== x) return "nan";
  if (!Number.isFinite(x)) return x < 0 ? "-inf" : "inf";
  const neg = x < 0 || Object.is(x, -0), a = Math.abs(x);
  let s;
  if (a >= 1e21) s = BigInt(a).toString() + (d ? "." + "0".repeat(d) : "");
  else {
    s = a.toFixed(d);
    const all = a.toFixed(100).replace(/0+$/, "");
    if (all.length - all.indexOf(".") - 1 === d + 1 && all.endsWith("5")) {
      const down = all.slice(0, -1).replace(/\.$/, "");
      if (Number(down[down.length - 1]) % 2 === 0) s = down;
    }
  }
  return (neg ? "-" : "") + s;
}
const tableText = (m, depth) => "{" + Array.from(m, ([k, v]) => '"' + k + '": ' + repr(v, depth + 1)).join(", ") + "}";
function repr(v, depth = 0) {
  if (depth > 40) return "...";
  if (typeof v === "string") return '"' + v + '"';
  if (Array.isArray(v)) return "shreni[" + v.map(x => repr(x, depth + 1)).join(", ") + "]";
  if (v instanceof Map) return tableText(v, depth);
  if (v instanceof Inst) return v.cls.name + tableText(v.f, depth);
  return $s(v);
}
function $s(v) {                                    // text, as kanikkuka prints it
  if (typeof v === "string") return v;
  if (typeof v === "number") return numText(v);
  if (v == null) return "illa";
  if (v === true) return "sheri";
  if (v === false) return "thetu";
  if (v instanceof $F) return "<cheyyuka" + (v.d.n ? " " + v.d.n : "") + ">";
  if (v instanceof Nat) return "<cheyyuka " + v.n + ">";
  if (v instanceof Bound) return $s(v.fn);
  if (v instanceof Cls) return "<vargam " + v.name + ">";
  if (v instanceof Super) return "<amma>";
  return repr(v);
}
function $eq(a, b, depth = 0) {
  if (a === b) return true;
  if (a == null || b == null) return a == null && b == null;
  const t = typeof a, u = typeof b;
  if (t !== u) return (t === "number" && u === "boolean") || (t === "boolean" && u === "number") ? Number(a) === Number(b) : false;
  if (t !== "object") return false;
  if (depth > 500) fail("valare aazhathil ulla data (structure too deeply nested to compare)");
  if (Array.isArray(a)) return Array.isArray(b) && a.length === b.length && a.every((x, i) => $eq(x, b[i], depth + 1));
  if (a instanceof Map) {
    if (!(b instanceof Map) || a.size !== b.size) return false;
    for (const [k, v] of a) if (!b.has(k) || !$eq(v, b.get(k), depth + 1)) return false;
    return true;
  }
  return false;
}

// ---------------------------------------------------------------- errors
// $x: where the running task is. Tasks swap it in and out (see step).
let $x = { line: 0, file: null, frames: [] };
class Err {
  constructor(line, msg, val) {
    this.line = line; this.msg = msg; this.val = val; this.file = $x.file; this.trace = [];
    const fs = $x.frames;
    for (let i = fs.length - 1; i >= 0 && this.trace.length < 12; i--)
      this.trace.push((fs[i].d.n || "<cheyyuka>") + "()" + (fs[i].file ? enc(" — ") + fs[i].file.s + ":" + fs[i].line : ""));
    if (fs.length > 12) this.trace.push("... " + (fs.length - 12) + " more");
  }
  report() {
    return "Ayyo! " + (this.file && !this.file.main ? this.file.s + " " : "") + (this.line > 0 ? "Line " + this.line + ": " : "") + this.msg + "\n" +
      this.trace.map(t => "    vilichathu (called from) " + t + "\n").join("");
  }
}
function $at(line, msg) { throw new Err(line, msg); }
function fail(msg) { throw new Err($x.line, msg); }
function asErr(e) {                                 // JavaScript's own errors: the stack limit, a browser API, ...
  if (e instanceof Err) return e;
  const deep = e instanceof RangeError || (e && e.name === "InternalError");
  return new Err($x.line, deep ? "recursion valare aazham (stack overflow)" : enc(String(e && e.message || e)));
}
function $in(d) {
  const f = { d, line: $x.line, file: $x.file };
  $x.frames.push(f);
  $x.file = d.m;
  return f;
}
function $out(f) { $x.frames.pop(); $x.line = f.line; $x.file = f.file; }
function $caught(e, depth) {
  const f = $x.frames[depth];                       // left behind if the stack ran out
  if (f) { $x.frames.length = depth; $x.file = f.file; }
  e = asErr(e);
  if (e.val !== undefined) return e.val;
  return new Map([["message", e.msg], ["line", e.line], ["file", e.file ? e.file.s : ""], ["trace", e.trace]]);
}
function $throw(v, line) {
  if (typeof v === "string") $at(line, v);
  const m = v instanceof Map ? v.get("message") : v instanceof Inst ? v.f.get("message") : undefined;
  const text = m === undefined ? $s(v) : $s(m);
  throw new Err(line, v instanceof Inst ? v.cls.name + ": " + text : text, v);
}
const $undef = (n, line) => $at(line, "'" + n + "' enna variable kandilla (undefined variable)");
const $undecl = (n, line) => $at(line, "'" + n + "' enna variable kandilla; aadyam 'ithu " + n + " = ...' (undefined variable; declare it with ithu)");
const $const = (n, line) => $at(line, "'" + n + "' sthiram aanu, maattaan pattilla (cannot assign to a constant)");
const $no = (n, line) => $at(line, "'" + n + "' browser-il illa (not available in the browser)");
)JS",
R"JS(
// ---------------------------------------------------------------- operators
const numOnly = (op, a, b, line) => $at(line, "'" + op + "' number-il mathram: " + typeName(a) + ", " + typeName(b) + " (numeric operands required)");
function $add(a, b, line) {
  if (typeof a === "number" && typeof b === "number") return a + b;
  if (typeof a === "string" || typeof b === "string") return $s(a) + $s(b);
  if (Array.isArray(a) && Array.isArray(b)) return a.concat(b);
  $at(line, "'+' ivide pattilla: " + typeName(a) + " + " + typeName(b) + " (cannot add these values)");
}
const $sub = (a, b, line) => typeof a === "number" && typeof b === "number" ? a - b : numOnly("-", a, b, line);
const $mul = (a, b, line) => typeof a === "number" && typeof b === "number" ? a * b : numOnly("*", a, b, line);
function $div(a, b, line) {
  if (typeof a !== "number" || typeof b !== "number") numOnly("/", a, b, line);
  if (b === 0) $at(line, "poojyam kondu harikkaruth (division by zero)");
  return a / b;
}
function $mod(a, b, line) {
  if (typeof a !== "number" || typeof b !== "number") numOnly("%", a, b, line);
  if (b === 0) $at(line, "poojyam kondu harikkaruth (modulo by zero)");
  return a % b;
}
function comparable(op, a, b, line) {
  if ((typeof a !== "number" || typeof b !== "number") && (typeof a !== "string" || typeof b !== "string"))
    $at(line, "'" + op + "' comparison pattilla: " + typeName(a) + ", " + typeName(b) + " (cannot compare these values)");
}
function $lt(a, b, line) { comparable("<", a, b, line); return a < b; }
function $gt(a, b, line) { comparable(">", a, b, line); return a > b; }
function $le(a, b, line) { comparable("<=", a, b, line); return a <= b; }
function $ge(a, b, line) { comparable(">=", a, b, line); return a >= b; }
const $neg = (a, line) => typeof a === "number" ? -a : $at(line, "'-' number-il mathram (numeric operand required)");

// ---------------------------------------------------------------- time travel
function $pandu(h, back, n, line) {
  if (h.length <= back) $at(line, "'" + n + "' inte charithram athra neelamilla (history too short: " + h.length + " entries, asked " + back + " back)");
  return h[h.length - 1 - back];
}
function $rewind(h, back, n, line) {
  if (h.length <= back) $at(line, "'" + n + "' ithra pinnilekku pokan pattilla (cannot rewind that far: history has " + h.length + " entries)");
  h.length -= back;
  return h[h.length - 1];
}

// ---------------------------------------------------------------- members
function $get(o, k, line) {
  if (o instanceof Map) { const v = o.get(k); return v === undefined ? null : v; }
  if (o instanceof Inst) {
    const v = o.f.get(k);
    if (v !== undefined) return v;
    const m = o.cls.find(k);
    if (m) return new Bound(o, m);
    $at(line, o.cls.name + "-il '" + k + "' kandilla (no such field or method)");
  }
  if (o instanceof Super) {
    const m = o.from && o.from.find(k);
    if (!m) $at(line, "amma-yil '" + k + "' kandilla (parent class has no such method)");
    return new Bound(o.self, m);
  }
  if (k === "length" && (typeof o === "string" || Array.isArray(o))) return o.length;
  if (k === "name" && o instanceof Cls) return o.name;
  if (o == null) $at(line, "illa-yil ninnu '" + k + "' edukkaan pattilla (cannot read a member of illa/null)");
  if (methodsOf(o)?.[k]) $at(line, "'" + k + "' oru method aanu: ." + k + "(...) (this is a method, call it)");
  $at(line, typeName(o) + "-il '" + k + "' kandilla (no such member)");
}
function position(i, size, line, what) {
  if (typeof i !== "number") $at(line, "index oru number aayirikkanam (index must be a number)");
  if (!(i >= 0 && i < size)) $at(line, what + " index purathu (index out of range): " + numText(i) + ", neelam " + size);
  return Math.trunc(i);
}
function mapKey(k, line) {
  if (typeof k === "string") return k;
  if (typeof k === "number" || typeof k === "boolean") return $s(k);
  $at(line, "map key vakku allenkil akkam aayirikkanam (map keys must be strings or numbers), kittiyathu " + typeName(k));
}
function $idx(o, i, line) {
  if (Array.isArray(o)) return o[position(i, o.length, line, "array")];
  if (typeof o === "string") return o[position(i, o.length, line, "string")];
  if (o instanceof Map || o instanceof Inst) { const v = (o instanceof Map ? o : o.f).get(mapKey(i, line)); return v === undefined ? null : v; }
  if (o == null) $at(line, "illa index cheyyaan pattilla (cannot index illa/null)");
  $at(line, "index cheyyaan pattilla: " + typeName(o) + " (value is not indexable)");
}
function $setIdx(o, i, v, line) {
  if (Array.isArray(o)) o[position(i, o.length, line, "array")] = v;
  else if (o instanceof Map || o instanceof Inst) (o instanceof Map ? o : o.f).set(mapKey(i, line), v);
  else $at(line, typeName(o) + " oru array allenkil map alla (cannot assign to an index of this value)");
}
function $set(o, k, v, line) {
  if (o instanceof Map) o.set(k, v);
  else if (o instanceof Inst && !o.cls.builtin) o.f.set(k, v);
  else $at(line, typeName(o) + "-il '." + k + "' set cheyyaan pattilla (cannot set a member on this value)");
}
function $map(line, ...kv) {                        // {a: 1, ...other}; a spread has the key undefined
  const m = new Map();
  for (let i = 0; i < kv.length; i += 2) {
    if (kv[i] !== undefined) { m.set(mapKey(kv[i], line), kv[i + 1]); continue; }
    if (kv[i + 1] == null) continue;
    if (!(kv[i + 1] instanceof Map)) $at(line, "'...' map-il mathram (only maps can be spread here)");
    for (const [k, v] of kv[i + 1]) m.set(k, v);
  }
  return m;
}
const charLen = (s, i) => { let n = 1; if (s.charCodeAt(i) >= 0xc0) while (i + n < s.length && (s.charCodeAt(i + n) & 0xc0) === 0x80) n++; return n; };
class Each {                                        // what oro walks over: a = first name, b = second
  constructor(q, pair, line) {
    this.q = q; this.pair = pair; this.i = 0; this.a = this.b = null;
    this.keys = q instanceof Map ? [...q.keys()] : q instanceof Inst ? [...q.f.keys()] : null;
    if (q instanceof Inst) this.q = q.f;
    if (!this.keys && !Array.isArray(q) && typeof q !== "string") $at(line, "'oro' " + typeName(q) + "-il pattilla (can only loop over arrays, maps and strings)");
  }
  next() {
    const q = this.q;
    if (this.keys) {
      while (this.i < this.keys.length) {
        const k = this.keys[this.i++], v = q.get(k);
        if (v !== undefined) { this.a = k; this.b = v; return true; }
      }
      return false;
    }
    if (this.i >= q.length) return false;
    let v, at = this.i;
    if (typeof q === "string") { const n = charLen(q, at); v = q.substr(at, n); this.i += n; }
    else v = q[this.i++];
    if (this.pair) { this.a = at; this.b = v; } else this.a = v;
    return true;
  }
}
const $it = (q, pair, line) => new Each(q, pair, line);

// ---------------------------------------------------------------- calls
function badArity(n, a, b, got) {
  fail("'" + (n || "cheyyuka") + "' inu " + a + (b < 0 ? "+" : b !== a ? "-" + b : "") + " arguments venam, kittiyathu " + got + " (wrong number of arguments)");
}
// The result may be a generator that still has to be run.
function invoke(fn, args, self) {
  if (fn instanceof $F) {
    const d = fn.d, n = args.length;
    if (n < d.r || (!d.v && n > d.p)) badArity(d.n, d.r, d.v ? -1 : d.p, n);
    if (d.method && self === undefined) fail("'" + d.n + "' method-inu object venam (method called without an object)");
    if (!d.v) switch (n) {
      case 0: return fn.f(self);
      case 1: return fn.f(self, args[0]);
      case 2: return fn.f(self, args[0], args[1]);
      default: return fn.f(self, ...args);
    }
    const head = args.slice(0, d.p - 1);
    while (head.length < d.p - 1) head.push(undefined);
    return fn.f(self, ...head, args.slice(d.p - 1));
  }
  if (fn instanceof Nat) {
    if (args.length < fn.a || (fn.b >= 0 && args.length > fn.b)) badArity(fn.n, fn.a, fn.b, args.length);
    current = fn.n;
    const r = fn.f(args, self);
    return r === undefined ? null : r;
  }
  if (fn instanceof Bound) return invoke(fn.fn, args, fn.self);
  if (fn instanceof Cls) return construct(fn, args);
  fail(typeName(fn) + " vilikkaan pattilla (value is not a function)");
}
let current = "";                                   // builtin being called, for argument errors
function construct(c, args) {
  if (c.builtin) fail("'" + c.name + "' nerittu undakkaan pattilla (this class cannot be created directly)");
  const o = new Inst(c), m = c.find("thudakkam");
  if (!m) { if (args.length) badArity(c.name, 0, 0, args.length); return o; }
  const r = invoke(m, args, o);
  return r instanceof $G ? (function* () { yield* r; return o; })() : o;
}
function $C(fn, line, ...args) {
  if (fn instanceof $F && plain(fn.d, args.length)) { // no invoke(): one stack frame less for each level of recursion
    $x.line = line;
    return fn.f(undefined, ...args);
  }
  return callOther(fn, line, args);
}
const plain = (d, n) => !d.v && !d.method && n >= d.r && n <= d.p;
function callOther(fn, line, args) {
  if (!callable(fn)) $at(line, typeName(fn) + " vilikkaan pattilla (value is not a function)");
  $x.line = line;
  return invoke(fn, args);
}
// f(...) where f may be several variables: the first one that can be called
function $pick(n, line, ...cands) {
  let seen = false;
  for (const c of cands) if (c !== undefined) { if (callable(c)) return c; seen = true; }
  $at(line, "'" + n + (seen ? "' oru cheyyuka alla (this is not a function)" : "' enna function kandilla (undefined function)"));
}
function $M(o, k, line, ...args) {                  // o.k(args)
  const ms = methodsOf(o);
  let fn, self;
  if (ms) {
    fn = ms[k]; self = o;
    if (!fn) $at(line, typeName(o) + "-inu '" + k + "' enna method illa (no such method)");
  } else if (o instanceof Map) {
    fn = o.get(k);
    if (fn == null) $at(line, "'" + k + "' enna function map-il kandilla (the map has no such function)");
  } else if (o instanceof Inst) {
    fn = o.f.get(k);
    if (fn === undefined) { fn = o.cls.find(k); self = o; }
    if (fn === undefined) $at(line, o.cls.name + "-il '" + k + "' enna method kandilla (no such method)");
  } else if (o == null) $at(line, "illa-yil '" + k + "' vilikkaan pattilla (cannot call a method on illa/null)");
  else fn = $get(o, k, line);
  if (!callable(fn)) $at(line, "'" + k + "' oru cheyyuka alla (this is not a function)");
  $x.line = line;
  return invoke(fn, args, self);
}
const arity = fn => fn instanceof $F ? (fn.d.v ? 99 : fn.d.p) : fn instanceof Bound ? arity(fn.fn) : -1;
function $class(name, parent, line) {
  if (parent !== null && (!(parent instanceof Cls) || parent.builtin)) $at(line, "'" + name + "' inte parent oru vargam alla (the parent is not a class)");
  return new Cls(name, parent);
}
const $super = (self, c) => c.parent && self instanceof Inst ? new Super(self, c.parent) : undefined;
)JS",
R"JS(
// ---------------------------------------------------------------- arguments
const has = (a, i) => i < a.length && a[i] != null;
function bad(a, i, want) {
  fail("'" + current + "' inte argument " + (i + 1) + " " + want + " aayirikkanam, kittiyathu " + (i < a.length ? typeName(a[i]) : "onnumilla") + " (wrong argument type)");
}
const num = (a, i, d) => d !== undefined && !has(a, i) ? d : typeof a[i] === "number" ? a[i] : bad(a, i, "akkam (number)");
function int(a, i, d) { const n = num(a, i, d); return Math.abs(n) < 9.2e18 ? Math.trunc(n) : bad(a, i, "sadharana akkam (finite number)"); }
const str = (a, i, d) => d !== undefined && !has(a, i) ? d : typeof a[i] === "string" ? a[i] : bad(a, i, "vakku (string)");
const arr = (a, i) => Array.isArray(a[i]) ? a[i] : bad(a, i, "shreni (array)");
const map = (a, i) => a[i] instanceof Map ? a[i] : bad(a, i, "nighandu (map)");
const fun = (a, i) => callable(a[i]) ? a[i] : bad(a, i, "cheyyuka (function)");
const nats = (prefix, t) => { for (const k in t) t[k] = new Nat(prefix + k, ...t[k]); return t; };
const module = (name, t) => new Map(Object.entries(t).map(([k, v]) => [k, Array.isArray(v) ? new Nat(name + "." + k, ...v) : v]));

// ---------------------------------------------------------------- methods
const SPACE = " \t\n\r\v\f";
function trim(s) {
  let a = 0, b = s.length;
  while (a < b && SPACE.includes(s[a])) a++;
  while (b > a && SPACE.includes(s[b - 1])) b--;
  return s.slice(a, b);
}
function parseNumber(t) {
  const s = trim(t);
  if (/^[+-]?(\d+\.?\d*|\.\d+)(e[+-]?\d+)?$/i.test(s)) return Number(s);
  const h = /^([+-]?)0x([0-9a-f]+)$/i.exec(s);
  return h ? (h[1] === "-" ? -1 : 1) * parseInt(h[2], 16) : undefined;
}
const clamp = (i, size) => i < 0 ? Math.max(0, i + size) : Math.min(i, size);
const limit = n => { if (n > 1e9) fail("valare valiya vakku (resulting string is too large)"); };
const escapeHtml = s => s.replace(/[&<>"']/g, c => ({ "&": "&amp;", "<": "&lt;", ">": "&gt;", '"': "&quot;", "'": "&#39;" })[c]);
function pad(a, s) {
  const want = int(a, 0), fill = str(a, 1, " ");
  limit(want);
  return want > s.length && fill ? fill.repeat(Math.ceil((want - s.length) / fill.length)).slice(0, want - s.length) : "";
}
const STR = nats("", {
  upper: [0, 0, (a, s) => s.replace(/[a-z]+/g, x => x.toUpperCase())],
  lower: [0, 0, (a, s) => s.replace(/[A-Z]+/g, x => x.toLowerCase())],
  trim: [0, 0, (a, s) => trim(s)],
  split: [1, 1, (a, s) => s.split(str(a, 0))],
  lines: [0, 0, (a, s) => { const r = s.split("\n").map(l => l.endsWith("\r") ? l.slice(0, -1) : l); if (r[r.length - 1] === "") r.pop(); return r; }],
  chars: [0, 0, (a, s) => { const r = []; for (let i = 0; i < s.length;) { const n = charLen(s, i); r.push(s.substr(i, n)); i += n; } return r; }],
  replace: [2, 2, (a, s) => { const from = str(a, 0), to = str(a, 1); return from ? s.split(from).join(to) : s; }],
  indexOf: [1, 2, (a, s) => s.indexOf(str(a, 0), clamp(int(a, 1, 0), s.length))],
  lastIndexOf: [1, 1, (a, s) => s.lastIndexOf(str(a, 0))],
  contains: [1, 1, (a, s) => s.includes(str(a, 0))],
  startsWith: [1, 1, (a, s) => s.startsWith(str(a, 0))],
  endsWith: [1, 1, (a, s) => s.endsWith(str(a, 0))],
  slice: [1, 2, (a, s) => { const f = clamp(int(a, 0), s.length), t = clamp(int(a, 1, s.length), s.length); return f < t ? s.slice(f, t) : ""; }],
  repeat: [1, 1, (a, s) => { const n = int(a, 0); if (n < 0) fail("'repeat' inu negative pattilla (count cannot be negative)"); limit(n * s.length); return s ? s.repeat(n) : ""; }],
  padStart: [1, 2, (a, s) => pad(a, s) + s],
  padEnd: [1, 2, (a, s) => s + pad(a, s)],
  code: [0, 1, (a, s) => { const i = clamp(int(a, 0, 0), s.length); if (i >= s.length) fail("string index purathu (index out of range)"); return s.charCodeAt(i); }],
  escapeHtml: [0, 0, (a, s) => escapeHtml(s)],
  toNumber: [0, 1, (a, s) => parseNumber(s) ?? a[0]],
});
function* run(fn, ...args) { const r = invoke(fn, args); return r instanceof $G ? yield* r : r; }
const item = (fn, x, i) => arity(fn) === 2 ? invoke(fn, [x, i]) : invoke(fn, [x]);
// Calls fn for every item; `each` gets (result, item, index) and may return true to stop.
function* walk(v, fn, each) {
  for (let i = 0; i < v.length; i++) {
    const x = v[i];
    let r = item(fn, x, i);
    if (r instanceof $G) r = yield* r;
    if (each(r, x, i)) return;
  }
}
function* sorted(v, cmp) {                          // the interpreter's merge sort: stable
  let from = v.slice(), to = new Array(v.length);
  const n = v.length;
  for (let w = 1; w < n; w *= 2) {
    for (let lo = 0; lo < n; lo += 2 * w) {
      const mid = Math.min(lo + w, n), hi = Math.min(lo + 2 * w, n);
      let i = lo, j = mid, k = lo;
      while (i < mid && j < hi) {
        let c = cmp(from[i], from[j]);
        if (c instanceof $G) c = yield* c;
        to[k++] = c <= 0 ? from[i++] : from[j++];
      }
      while (i < mid) to[k++] = from[i++];
      while (j < hi) to[k++] = from[j++];
    }
    [from, to] = [to, from];
  }
  return from;
}
function order(a, b) {
  if (a != null && typeof a === typeof b && typeof a !== "object") return a < b ? -1 : a > b ? 1 : 0;
  fail("'sort' " + typeName(a) + "-um " + typeName(b) + "-um tharathamyam cheyyaan pattilla (cannot compare these values)");
}
const ARR = nats("", {
  push: [1, -1, (a, v) => { for (const x of a) v.push(x); return v; }],
  pop: [0, 0, (a, v) => v.length ? v.pop() : null],
  shift: [0, 0, (a, v) => v.length ? v.shift() : null],
  insert: [2, 2, (a, v) => { v.splice(clamp(int(a, 0), v.length), 0, a[1]); return v; }],
  removeAt: [1, 1, (a, v) => { const i = int(a, 0); if (i < 0 || i >= v.length) fail("array index purathu (index out of range): " + i); return v.splice(i, 1)[0]; }],
  slice: [0, 2, (a, v) => { const f = clamp(int(a, 0, 0), v.length), t = clamp(int(a, 1, v.length), v.length); return f < t ? v.slice(f, t) : []; }],
  indexOf: [1, 1, (a, v) => v.findIndex(x => $eq(x, a[0]))],
  contains: [1, 1, (a, v) => v.some(x => $eq(x, a[0]))],
  join: [0, 1, (a, v) => v.map($s).join(str(a, 0, ""))],
  reverse: [0, 0, (a, v) => v.slice().reverse()],
  map: [1, 1, function* (a, v) { const r = []; yield* walk(v, fun(a, 0), y => { r.push(y); }); return r; }],
  each: [1, 1, function* (a, v) { yield* walk(v, fun(a, 0), () => {}); return null; }],
  filter: [1, 1, function* (a, v) { const r = []; yield* walk(v, fun(a, 0), (y, x) => { if ($tr(y)) r.push(x); }); return r; }],
  reduce: [2, 2, function* (a, v) { let r = a[1]; const f = fun(a, 0); for (let i = 0; i < v.length; i++) r = yield* run(f, r, v[i]); return r; }],
  find: [1, 1, function* (a, v) { let r = null; yield* walk(v, fun(a, 0), (y, x) => $tr(y) && ((r = x), true)); return r; }],
  findIndex: [1, 1, function* (a, v) { let r = -1; yield* walk(v, fun(a, 0), (y, x, i) => $tr(y) && ((r = i), true)); return r; }],
  some: [1, 1, function* (a, v) { let r = false; yield* walk(v, fun(a, 0), y => (r = $tr(y))); return r; }],
  every: [1, 1, function* (a, v) { let r = true; yield* walk(v, fun(a, 0), y => !(r = $tr(y))); return r; }],
  sort: [0, 1, function* (a, v) {
    if (!has(a, 0)) return yield* sorted(v, order);
    const f = fun(a, 0);
    return yield* sorted(v, function* (x, y) {
      const c = yield* run(f, x, y);
      if (typeof c !== "number") fail("'sort' function akkam thirichu tharanam: a - b (the comparison must return a number)");
      return c < 0 ? -1 : c > 0 ? 1 : 0;
    });
  }],
  sum: [0, 0, (a, v) => { let t = 0; for (const x of v) { if (typeof x !== "number") fail("'sum' akkangal mathram (numbers only)"); t += x; } return t; }],
});
const NUM = nats("", {
  fixed: [1, 1, (a, x) => { const d = int(a, 0); if (d < 0 || d > 20) fail("'fixed' 0 muthal 20 vare (digits must be 0-20)"); return fixed(x, d); }],
});
for (const t of [STR, ARR, NUM]) Object.setPrototypeOf(t, null);
const methodsOf = o => typeof o === "string" ? STR : Array.isArray(o) ? ARR : typeof o === "number" ? NUM : undefined;
)JS",
R"JS(
// ---------------------------------------------------------------- global functions
const tableOf = (a, i) => a[i] instanceof Inst ? a[i].f : map(a, i);
const keyArg = (a, i) => typeof a[i] === "number" ? $s(a[i]) : str(a, i);
const print = s => console.log(dec(s));
const printErr = s => console.error(dec(s).replace(/\n$/, ""));
const $P = Object.assign(Object.create(null), nats("", {
  parayuka: [0, 1, a => { const t = enc(globalThis.prompt?.(a.length ? dec($s(a[0])) : "") ?? ""); return parseNumber(t) ?? t; }],
  neelam: [1, 1, ([v]) => typeof v === "string" || Array.isArray(v) ? v.length : v instanceof Map ? v.size : fail("'neelam' string/array/map-il mathram, kittiyathu " + typeName(v))],
  kandupidikka: [3, 3, a => { const s = str(a, 0), at = int(a, 1), n = int(a, 2); return at < 0 || n < 0 ? "" : s.substr(at, n); }],
  vidarthuka: [2, 2, a => str(a, 0).split(str(a, 1))],
  cherukka: [2, 2, a => arr(a, 0).map($s).join(str(a, 1))],
  koottuka: [2, 2, a => { arr(a, 0).push(a[1]); return a[0]; }],
  akkam: [1, 2, a => {
    const v = a[0];
    if (typeof v === "number") return v;
    const n = typeof v === "string" ? parseNumber(v) : typeof v === "boolean" ? Number(v) : undefined;
    if (n !== undefined) return n;
    if (a.length === 2) return a[1];
    fail(typeof v === "string" ? "'" + v + "' number alla (not a number)" : typeName(v) + " number aakkaan pattilla (cannot convert to a number)");
  }],
  vakku: [1, 1, a => $s(a[0])],
  tharam: [1, 1, a => typeName(a[0])],
  keys: [1, 1, a => [...tableOf(a, 0).keys()]],
  values: [1, 1, a => [...tableOf(a, 0).values()]],
  has: [2, 2, a => tableOf(a, 0).has(keyArg(a, 1))],
  remove: [2, 2, a => tableOf(a, 0).delete(keyArg(a, 1))],
  copy: [1, 1, a => Array.isArray(a[0]) ? a[0].slice() : new Map(map(a, 0))],
  range: [1, 3, a => {
    const from = a.length > 1 ? num(a, 0) : 0, to = a.length > 1 ? num(a, 1) : num(a, 0), step = num(a, 2, 1), r = [];
    if (step === 0) fail("range step poojyam aakaruth (step cannot be zero)");
    if (!(Math.abs((to - from) / step) < 1e8)) fail("range valare valuthaanu (range is too large)");
    for (let i = 0; ; i++) { const x = from + i * step; if (step > 0 ? x >= to : x <= to) return r; r.push(x); }
  }],
  aano: [2, 2, a => {
    if (!(a[1] instanceof Cls)) fail("'aano' inte randamathe argument vargam aayirikkanam (second argument must be a class)");
    if (a[0] instanceof Inst) for (let c = a[0].cls; c; c = c.parent) if (c === a[1]) return true;
    return false;
  }],
  urappaakkuka: [1, 2, a => { if (!$tr(a[0])) fail(a.length > 1 ? $s(a[1]) : "urappaakkuka paraajayappettu (assertion failed)"); }],
  chr: [1, 1, a => { const c = int(a, 0); if (c < 0 || c > 255) fail("'chr' 0 muthal 255 vare (byte value must be 0-255)"); return String.fromCharCode(c); }],
}));
$P.ARGS = [];

// ---------------------------------------------------------------- json
function jsonParse(s) {
  let p = 0, depth = 0;
  const wrong = why => fail("JSON sheriyalla (invalid JSON): " + why + ", position " + p);
  const ws = () => { while (p < s.length && " \n\t\r".includes(s[p])) p++; };
  const lit = w => s.startsWith(w, p) && ((p += w.length), true);
  function hex4() {
    if (p + 4 > s.length) wrong("bad \\u escape");
    for (let i = 0; i < 4; i++) if (!/[0-9a-fA-F]/.test(s[p++])) { p--; wrong("bad \\u escape"); }
    return parseInt(s.slice(p - 4, p), 16);
  }
  function text() {
    let out = "";
    for (p++; ;) {
      const run = /[^"\\\x00-\x1f]*/y;
      run.lastIndex = p;
      const part = run.exec(s)[0];
      out += part; p += part.length;
      if (p >= s.length) wrong("unterminated string");
      if (s[p] === '"') { p++; return out; }
      if (s[p] !== "\\") wrong("control character in string");
      if (++p >= s.length) wrong("unterminated string");
      const c = s[p++];
      if (c === "u") {
        let code = hex4();
        if (code >= 0xd800 && code < 0xdc00 && s.startsWith("\\u", p)) {
          const save = p;
          p += 2;
          const lo = hex4();
          if (lo >= 0xdc00 && lo < 0xe000) code = 0x10000 + (code - 0xd800) * 1024 + lo - 0xdc00; else p = save;
        }
        out += enc(String.fromCodePoint(code >= 0xd800 && code < 0xe000 ? 0xfffd : code));
      } else {
        const at = '"\\/bfnrt'.indexOf(c);
        if (at < 0) wrong("bad escape");
        out += '"\\/\b\f\n\r\t'[at];
      }
    }
  }
  function value() {
    ws();
    if (p >= s.length) wrong("unexpected end");
    const c = s[p];
    if (c === '"') return text();
    if (c === "{" || c === "[") {
      if (++depth > 400) wrong("nested too deeply");
      const r = c === "{" ? new Map() : [], close = c === "{" ? "}" : "]";
      p++; ws();
      if (s[p] === close) { p++; depth--; return r; }
      for (; ;) {
        if (c === "{") {
          ws();
          if (s[p] !== '"') wrong("expected a key");
          const k = text();
          ws();
          if (s[p] !== ":") wrong("expected ':'");
          p++;
          r.set(k, value());
        } else r.push(value());
        ws();
        if (s[p] === ",") { p++; continue; }
        if (s[p] !== close) wrong(c === "{" ? "expected ',' or '}'" : "expected ',' or ']'");
        p++; depth--;
        return r;
      }
    }
    if (lit("true")) return true;
    if (lit("false")) return false;
    if (lit("null")) return null;
    const from = p, digits = () => { const a = p; while (s[p] >= "0" && s[p] <= "9") p++; return p > a; };
    if (s[p] === "-") p++;
    const first = p;
    if (!digits()) { p = from; wrong("unexpected character"); }
    if (s[first] === "0" && p - first > 1) wrong("leading zero");
    if (s[p] === ".") { p++; if (!digits()) wrong("bad number"); }
    if (s[p] === "e" || s[p] === "E") {
      p++;
      if (s[p] === "+" || s[p] === "-") p++;
      if (!digits()) wrong("bad number");
    }
    return Number(s.slice(from, p));
  }
  const v = value();
  ws();
  if (p !== s.length) wrong("extra text after the value");
  return v;
}
const jsonText = s => '"' + s.replace(/["\\\x00-\x1f]/g, c => ({ '"': '\\"', "\\": "\\\\", "\n": "\\n", "\r": "\\r", "\t": "\\t" })[c] ?? "\\u" + c.charCodeAt(0).toString(16).padStart(4, "0")) + '"';
function jsonWrite(v, indent = 0, depth = 0) {
  if (depth > 400) fail("JSON aakkaan pattilla: vattathilulla allenkil valare aazhathilulla data (circular or too deeply nested)");
  const nl = d => indent ? "\n" + " ".repeat(indent * d) : "";
  if (v == null) return "null";
  if (typeof v === "number") return Number.isFinite(v) ? numText(v) : "null";
  if (typeof v === "boolean") return String(v);
  if (typeof v === "string") return jsonText(v);
  const list = (open, parts, close) => parts.length ? open + parts.map(x => nl(depth + 1) + x).join(",") + nl(depth) + close : open + close;
  if (Array.isArray(v)) return list("[", v.map(x => jsonWrite(x, indent, depth + 1)), "]");
  if (callable(v) || v instanceof Super) fail("cheyyuka JSON aakkaan pattilla (functions cannot be turned into JSON)");
  if (v instanceof Inst && v.cls.builtin) fail(v.cls.name + " JSON aakkaan pattilla (cannot be turned into JSON)");
  return list("{", Array.from(v instanceof Map ? v : v.f, ([k, x]) => jsonText(k) + (indent ? ": " : ":") + jsonWrite(x, indent, depth + 1)), "}");
}
$P.json = module("json", {
  parse: [1, 1, a => jsonParse(str(a, 0))],
  stringify: [1, 2, a => jsonWrite(a[0], Math.min(16, Math.max(0, int(a, 1, 0))))],
});

// ---------------------------------------------------------------- math, regex, time
const math1 = f => [1, 1, a => f(num(a, 0))];
const away = x => Math.sign(x) * Math.round(Math.abs(x));
const best = (a, better) => { let m = num(a, 0); for (let i = 1; i < a.length; i++) { const x = num(a, i); if (m !== m || better(x, m)) m = x; } return m; };
const secureRandom = n => crypto.getRandomValues(new Uint8Array(n));
$P.math = module("math", {
  pi: Math.PI, e: Math.E,
  floor: math1(Math.floor), ceil: math1(Math.ceil), abs: math1(Math.abs),
  sqrt: math1(x => x < 0 ? fail("negative akkathinu sqrt illa (square root of a negative number)") : Math.sqrt(x)),
  sin: math1(Math.sin), cos: math1(Math.cos), tan: math1(Math.tan), exp: math1(Math.exp), log: math1(Math.log), log10: math1(Math.log10),
  atan2: [2, 2, a => Math.atan2(num(a, 0), num(a, 1))],
  pow: [2, 2, a => Math.pow(num(a, 0), num(a, 1))],
  round: [1, 2, a => {
    let x = num(a, 0);
    const d = int(a, 1, 0);
    if (d === 0) return away(x);
    if (d < 0 || d > 15) fail("'round' 0 muthal 15 vare (digits must be 0-15)");
    if (!Number.isFinite(x)) return x;
    if (Math.abs(x) * Math.pow(10, d) < 1e13) x += x * 1e-15;
    return Number(fixed(x, d));
  }],
  min: [1, -1, a => best(a, (x, m) => x < m)],
  max: [1, -1, a => best(a, (x, m) => x > m)],
  random: [0, 0, () => Math.random()],
  randomInt: [2, 2, a => {
    const lo = int(a, 0), hi = int(a, 1);
    if (lo > hi) fail("'randomInt' min max-nekkal valuthaanu (min is greater than max)");
    return lo + Math.floor(Math.random() * (hi - lo + 1));
  }],
});
const compiled = new Map();
function pattern(p, flags) {
  for (const c of flags) if (c !== "i") fail("ariyatha regex flag: '" + c + "' (unknown flag)");
  const key = flags + "/" + p;
  let re = compiled.get(key);
  if (!re) {
    // JavaScript's \s includes U+00A0, which here would be one byte of a letter
    let inClass = false;
    const src = p.replace(/\\[^]|[[\]]/g, c => {
      if (c === "[") inClass = true;
      else if (c === "]") inClass = false;
      else if (c === "\\s") return inClass ? "\\t-\\r " : "[\\t-\\r ]";
      else if (c === "\\S") return inClass ? "\\x00-\\x08\\x0e-\\x1f!-\\xff" : "[^\\t-\\r ]";
      return c;
    });
    try { re = new RegExp(src, "g" + flags); } catch (e) { fail("regex sheriyalla (invalid pattern): " + enc(e.message)); }
    if (compiled.size > 500) compiled.clear();
    compiled.set(key, re);
  }
  re.lastIndex = 0;
  return re;
}
const found = m => new Map([["text", m[0]], ["index", m.index], ["groups", m.slice(1).map(g => g === undefined ? null : g)]]);
const first = a => pattern(str(a, 0), str(a, 2, "")).exec(str(a, 1));
$P.regex = module("regex", {
  test: [2, 3, a => first(a) !== null],
  match: [2, 3, a => { const m = first(a); return m && found(m); }],
  matchAll: [2, 3, a => Array.from(str(a, 1).matchAll(pattern(str(a, 0), str(a, 2, ""))), found)],
  replace: [3, 4, function* (a) {
    const re = pattern(str(a, 0), str(a, 3, "")), s = str(a, 1);
    if (typeof a[2] === "string") return s.replace(re, a[2]);
    const f = fun(a, 2);
    let out = "", last = 0;
    for (const m of [...s.matchAll(re)]) { out += s.slice(last, m.index) + $s(yield* run(f, found(m))); last = m.index + m[0].length; }
    return out + s.slice(last);
  }],
});
const date = ms => { const d = new Date(ms); return Number.isNaN(d.getTime()) ? fail("samayam sheriyalla (time value out of range)") : d; };
const two = (n, w = 2) => String(n).padStart(w, "0");
$P.time = module("time", {
  now: [0, 0, () => Date.now()],
  clock: [0, 0, () => performance.now()],
  iso: [0, 1, a => date(num(a, 0, Date.now())).toISOString()],
  format: [2, 2, a => {
    const d = date(num(a, 0)), v = { YYYY: two(d.getFullYear(), 4), SSS: two(d.getMilliseconds(), 3), MM: two(d.getMonth() + 1), DD: two(d.getDate()), HH: two(d.getHours()), mm: two(d.getMinutes()), ss: two(d.getSeconds()) };
    return str(a, 1).replace(/YYYY|SSS|MM|DD|HH|mm|ss/g, k => v[k]);
  }],
  parse: [1, 1, a => {
    const m = /^(\d{4})-(\d\d)-(\d\d)(?:[T ](\d\d):(\d\d)(?::(\d\d)(?:\.(\d+))?)?(?:Z|([+-])(\d\d):?(\d\d)?)?)?$/.exec(str(a, 0));
    const no = () => fail("'" + a[0] + "' theeyathi alla (not an ISO date)");
    if (!m) no();
    const [y, mo, d, h, mi, s] = m.slice(1, 7).map(x => Number(x ?? 0)), t = new Date(0);
    t.setUTCFullYear(y, mo - 1, d);
    if (t.getUTCMonth() !== mo - 1 || t.getUTCDate() !== d || h > 23 || mi > 59 || s > 59) no();
    const off = m[8] ? (m[8] === "-" ? -1 : 1) * (Number(m[9]) * 60 + Number(m[10] ?? 0)) : 0;
    return t.getTime() + (h * 3600 + mi * 60 + s - off * 60) * 1000 + Math.floor(Number("0." + (m[7] ?? "0")) * 1000 + 1e-9);
  }],
  parts: [0, 1, a => {
    const d = date(num(a, 0, Date.now()));
    return new Map([["year", d.getFullYear()], ["month", d.getMonth() + 1], ["day", d.getDate()], ["hour", d.getHours()], ["minute", d.getMinutes()], ["second", d.getSeconds()], ["weekday", d.getDay()]]);
  }],
});
)JS",
R"JS(
// ---------------------------------------------------------------- tasks
const TaskCls = new Cls("Task", null, true);
const taskOf = v => v instanceof Inst && v.cls === TaskCls ? v.t : fail("ithu oru Task alla (this is not a Task)");
function newTask(work) {
  const o = new Inst(TaskCls);
  o.t = { work, gen: null, at: { line: $x.line, file: $x.file, frames: [] }, done: false, seen: false, stop: false, result: null, err: null, then: [] };
  return o;
}
// Runs a task until it waits or ends. Nothing else runs in between, just as in
// the interpreter, so `count += 1` is safe.
function step(t, value, error) {
  const was = $x;
  $x = t.at;
  let r = null;
  try {
    if (error) r = t.gen.throw(error);
    else if (t.gen) r = t.gen.next(value);
    else {
      const v = t.work(t);
      r = v instanceof $G ? (t.gen = v).next() : { done: true, value: v };
    }
  } catch (e) { t.err = asErr(e); }
  $x = was;
  if (r && !r.done) r.value.then(v => step(t, v), e => step(t, null, asErr(e)));
  else {
    t.done = true;
    if (r) t.result = r.value ?? null;
    for (const f of t.then) f();
    if (t.err) setTimeout(() => { if (!t.seen) report(t.err); });
  }
  refresh();
  return t;
}
function start(work) {
  if (rendering) fail("page varaykkumbol task thudangaruth (do not start tasks while drawing the page)");
  const o = newTask(work);
  queueMicrotask(() => step(o.t));
  return o;
}
function* waitTask(o) {
  const t = taskOf(o);
  t.seen = true;
  if (!t.done) yield new Promise(go => t.then.push(go));
  if (t.err) throw t.err;
  return t.result;
}
const pause = ms => new Promise(go => setTimeout(go, ms));
Object.entries(nats("", {
  wait: [0, 0, (a, o) => waitTask(o)],
  done: [0, 0, (a, o) => taskOf(o).done],
  stop: [0, 0, (a, o) => { const t = taskOf(o); t.stop = true; t.wake?.(); }],
})).forEach(([k, v]) => TaskCls.methods.set(k, v));
$P.task = module("task", {
  run: [1, -1, a => { const f = fun(a, 0), args = a.slice(1); return start(() => invoke(f, args)); }],
  wait: [1, 1, a => waitTask(a[0])],
  all: [1, 1, function* (a) {
    const ts = arr(a, 0).map(x => callable(x) ? start(() => invoke(x, [])) : (taskOf(x), x)), out = [];
    for (const t of ts) taskOf(t).seen = true;
    for (const t of ts) out.push(yield* waitTask(t));
    return out;
  }],
  sleep: [1, 1, function* (a) { const ms = num(a, 0); if (ms > 0) yield pause(Math.min(ms, 2147483647)); return null; }],
  every: [2, 2, a => {
    const ms = num(a, 0), f = fun(a, 1);
    if (!(ms >= 1)) fail("'task.every' 1 ms enkilum venam (interval must be at least 1 ms)");
    return start(function* (t) {
      for (; ;) {
        yield new Promise(go => { const id = setTimeout(go, ms); t.wake = () => { clearTimeout(id); go(); }; if (t.stop) t.wake(); });
        if (t.stop) return null;
        const depth = $x.frames.length;
        try { yield* run(f); } catch (e) { report(asErr(e)); $x.frames.length = depth; }
      }
    });
  }],
});

// ---------------------------------------------------------------- http
const hide = (name, list) => Object.fromEntries(list.split(" ").map(k => [k, [0, -1, () => fail("'" + name + "." + k + "' server-il mathram (only available outside the browser)")]]));
function* request(method, url, body, opts) {
  const headers = new Headers(), stop = new AbortController();
  let wait = 30000, data;
  if (!/^[A-Z]+$/.test(method)) fail("method sheriyalla (invalid HTTP method): " + method);
  if (/[\x00-\x20]/.test(url)) fail("URL-il space pattilla; http.encode upayogikku (URL contains spaces; use http.encode)");
  if (opts instanceof Map) {
    const h = opts.get("headers"), t = opts.get("timeout");
    if (h !== undefined) { if (!(h instanceof Map)) fail("headers oru map aayirikkanam (headers must be a map)"); for (const [k, v] of h) headers.append(k, $s(v)); }
    if (t !== undefined) { if (!(t >= 1 && t <= 3600000)) fail("timeout 1 muthal 3600000 ms vare"); wait = t; }
  }
  if (typeof body === "string") data = toBytes(body);
  else if (body != null) { data = toBytes(jsonWrite(body)); if (!headers.has("Content-Type")) headers.set("Content-Type", "application/json"); }
  const timer = setTimeout(() => stop.abort(), wait);
  const got = yield (async () => {
    try {
      const r = await fetch(dec(url), { method, headers, body: data, signal: stop.signal });
      return { r, text: fromBytes(new Uint8Array(await r.arrayBuffer())) };
    } catch (e) { return { error: stop.signal.aborted ? "samayam kazhinju (timed out)" : "connect cheyyaan pattilla (cannot connect)" }; }
    finally { clearTimeout(timer); }
  })();
  if (got.error) fail(method + " " + url + ": " + got.error);
  let json = null;
  if (/json/i.test(got.r.headers.get("content-type") ?? "") && got.text) { try { json = jsonParse(got.text); } catch (e) { if (!(e instanceof Err)) throw e; } }
  return new Map([["status", got.r.status], ["ok", got.r.ok], ["headers", new Map(Array.from(got.r.headers, ([k, v]) => [enc(k), enc(v)]))], ["body", got.text], ["json", json]]);
}
const encodeUrl = s => s.replace(/[^A-Za-z0-9_.~-]/g, c => "%" + c.charCodeAt(0).toString(16).toUpperCase().padStart(2, "0"));
const decodeUrl = s => s.replace(/%([0-9a-fA-F]{2})/g, (all, h) => String.fromCharCode(parseInt(h, 16)));
$P.http = module("http", {
  ...hide("http", "server response html redirect cookie room"),
  encode: [1, 1, a => encodeUrl($s(a[0]))],
  decode: [1, 1, a => decodeUrl(str(a, 0))],
  get: [1, 2, a => request("GET", str(a, 0), null, a[1])],
  delete: [1, 2, a => request("DELETE", str(a, 0), null, a[1])],
  post: [1, 3, a => request("POST", str(a, 0), a[1], a[2])],
  put: [1, 3, a => request("PUT", str(a, 0), a[1], a[2])],
  patch: [1, 3, a => request("PATCH", str(a, 0), a[1], a[2])],
  request: [2, 4, a => request(str(a, 0), str(a, 1), a[2], a[3])],
  socket: [1, 2, a => connect(str(a, 0))],
});

// A WebSocket with the same rules as in lib_socket.cpp: one message at a time, in order
const SocketCls = new Cls("Socket", null, true);
function* connect(url) {
  let u;
  try { u = new URL(dec(url), globalThis.location?.href); } catch { fail("URL sheriyalla (invalid URL): " + url); }
  u.protocol = { "http:": "ws:", "https:": "wss:" }[u.protocol] ?? u.protocol;
  if (!/^wss?:$/.test(u.protocol)) fail("URL ws:// allenkil wss:// il thudanganam (URL must start with ws:// or wss://)");
  u.hash = "";
  let s;
  try { s = new WebSocket(u.href); } catch (e) { fail(url + ": " + enc(String(e.message))); }
  const o = new Inst(SocketCls), w = o.w = { s, inbox: [], end: null, over: false, busy: false, last: 0, timer: 0, onMessage: null, onClose: null };
  s.onmessage = e => { if (typeof e.data === "string") { w.inbox.push(enc(e.data)); later(w); } };
  const ok = yield new Promise(go => {
    s.onopen = () => go(true);
    s.onclose = e => { go(false); w.end = [e.code, enc(e.reason)]; later(w); };
  });
  if (!ok) fail(url + ": connect cheyyaan pattilla (cannot connect)");
  return o;
}
function later(w) {                                 // a flood of messages redraws the page 20 times a second, not for each
  w.timer ||= setTimeout(() => { w.timer = 0; w.last = Date.now(); pump(w); }, Math.max(0, w.last + 50 - Date.now()));
}
function pump(w) {
  if (w.busy) return;
  const call = (f, args) => {
    const n = arity(f), t = fire(f, n < 0 ? args : args.slice(0, n));
    if (!t.done) { w.busy = true; t.then.push(() => { w.busy = false; later(w); }); }
    return t.done;
  };
  quiet++;
  try {
    while (w.onMessage && w.inbox.length) if (!call(w.onMessage, [w.inbox.shift()])) return;
    if (w.end && !w.over) { w.over = true; w.inbox = []; if (w.onClose) call(w.onClose, w.end); }
  } finally { quiet--; refresh(); }
}
const socketOf = o => o instanceof Inst && o.cls === SocketCls ? o.w : fail("ithu oru Socket alla (this is not a Socket)");
Object.entries(nats("", {
  send: [1, 1, (a, o) => { const w = socketOf(o), t = typeof a[0] === "string" ? a[0] : jsonWrite(a[0]); if (w.s.readyState !== 1) return false; w.s.send(dec(t)); return true; }],
  onMessage: [1, 1, (a, o) => { const w = socketOf(o); w.onMessage = fun(a, 0); if (w.inbox.length) later(w); return o; }],
  onClose: [1, 1, (a, o) => { const w = socketOf(o); w.onClose = fun(a, 0); if (w.end) { w.over = false; later(w); } return o; }],
  open: [0, 0, (a, o) => socketOf(o).s.readyState === 1],
  close: [0, 2, (a, o) => {
    const w = socketOf(o), code = num(a, 0, 1000), why = str(a, 1, "");
    if (code !== 1000 && !(code >= 3000 && code <= 4999)) fail("code 1000 allenkil 3000-4999 (close code must be 1000 or 3000-4999)");
    if (why.length > 120) fail("reason 120 bytes vare (reason is at most 120 bytes)");
    w.s.close(code, dec(why));
  }],
})).forEach(([k, v]) => SocketCls.methods.set(k, v));

// ---------------------------------------------------------------- crypto, os, storage, test
const hex = b => Array.from(b, c => c.toString(16).padStart(2, "0")).join("");
$P.crypto = module("crypto", {
  ...hide("crypto", "sha256 hmac equal hashPassword verifyPassword signToken verifyToken"),
  randomHex: [1, 1, a => { const n = int(a, 0); if (n < 1 || n > 65536) fail("'randomHex' 1 muthal 65536 vare"); return hex(secureRandom(n)); }],
  uuid: [0, 0, () => { const b = secureRandom(16); b[6] = b[6] & 15 | 64; b[8] = b[8] & 63 | 128; return hex(b).replace(/^(.{8})(.{4})(.{4})(.{4})/, "$1-$2-$3-$4-"); }],
  base64: [1, 1, a => btoa(str(a, 0))],
  unbase64: [1, 1, a => { try { return atob(str(a, 0).replace(/[\r\n=]/g, "").replace(/-/g, "+").replace(/_/g, "/")); } catch { fail("base64 sheriyalla (invalid base64)"); } }],
});
$P.os = module("os", {
  ...hide("os", "exec exit cwd"),
  platform: "browser", version: $version, dir: "",
  env: [1, 2, a => a[1] ?? null],
  error: [1, 1, a => printErr($s(a[0]))],
  memory: [0, 0, () => 0], collect: [0, 0, () => 0],
});
const store = f => { try { return f(localStorage); } catch (e) { fail("browser storage kittiyilla (storage is full or blocked)"); } };
$P.storage = module("storage", {
  get: [1, 2, a => { const k = dec(str(a, 0)), t = store(s => s.getItem(k)); return t === null ? a[1] : jsonParse(enc(t)); }],
  set: [2, 2, a => { const k = dec(str(a, 0)), t = dec(jsonWrite(a[1])); store(s => s.setItem(k, t)); }],
  remove: [1, 1, a => { const k = dec(str(a, 0)); store(s => s.removeItem(k)); }],
});
const $tests = { run: 0, failed: 0 };
$P.test = module("test", {
  run: [2, 2, function* (a) {
    const name = str(a, 0), depth = $x.frames.length;
    $tests.run++;
    try { yield* run(fun(a, 1)); print("  sheri  " + name); return true; }
    catch (e) { $x.frames.length = depth; $tests.failed++; print("  THETU  " + name + "\n         " + asErr(e).report()); return false; }
  }],
  equal: [2, 2, a => { if (!$eq(a[0], a[1])) fail("thulyamalla (not equal): kittiyathu " + repr(a[0]) + ", pratheekshichathu " + repr(a[1])); }],
  ok: [1, 2, a => { if (!$tr(a[0])) fail(a.length > 1 ? $s(a[1]) : "satyamalla (not truthy): " + repr(a[0])); }],
  throws: [1, 2, function* (a) {
    const depth = $x.frames.length;
    let e;
    try { yield* run(fun(a, 0)); } catch (x) { $x.frames.length = depth; e = asErr(x); }
    if (!e) fail("error pratheekshichu, vannilla (expected an error)");
    if (has(a, 1) && !e.msg.includes(str(a, 1))) fail("vere error kitti (different error): " + e.msg);
    return e.msg;
  }],
});
)JS",
R"JS(
// ---------------------------------------------------------------- html (mirrors lib_html.cpp)
const NodeCls = new Cls("Node", null, true);
const isNode = v => v instanceof Inst && v.cls === NodeCls;
function children(v, out) {
  if (Array.isArray(v)) for (const x of v) children(x, out);
  else if (v != null && typeof v !== "boolean") out.push(isNode(v) ? v : $s(v));
  return out;
}
function element(tag, args) {
  const n = new Inst(NodeCls), own = args[0] instanceof Map;
  if (!/^[a-zA-Z][a-zA-Z0-9-]*$/.test(tag)) fail("tag sheriyalla (invalid tag name): " + tag);
  const attrs = own ? args[0] : new Map();
  for (const [k, v] of attrs) {
    if (!/^[a-zA-Z_:][a-zA-Z0-9_:.-]*$/.test(k)) fail("attribute sheriyalla (invalid attribute name): " + k);
    if (/^on/i.test(k) && v != null && v !== false && !callable(v)) fail("'" + k + "' inu cheyyuka venam (an event needs a function)");
    if (/^(href|src|action|formaction|xlink:href)$/i.test(k) && /^javascript:/i.test($s(v).replace(/[\x00-\x20]/g, ""))) fail("'" + k + "'-il javascript: pattilla (javascript: links are not allowed)");
  }
  n.f.set("tag", tag); n.f.set("attrs", attrs); n.f.set("children", children(own ? args.slice(1) : args, []));
  return n;
}
const styleText = v => v instanceof Map ? Array.from(v, ([k, x]) => k + ": " + $s(x)).join("; ") : $s(v);
const VOID = /^(area|base|br|col|embed|hr|img|input|link|meta|source|track|wbr)$/i;
function htmlText(n) {
  if (typeof n === "string") return escapeHtml(n);
  const tag = n.f.get("tag"), kids = n.f.get("children");
  if (tag === "raw") return kids.join("");
  let out = "<" + tag;
  for (const [k, v] of n.f.get("attrs")) {
    if (v == null || v === false || callable(v) || k === "key") continue;
    out += " " + k + (v === true ? "" : '="' + escapeHtml(k === "style" ? styleText(v) : $s(v)) + '"');
  }
  out += ">";
  if (VOID.test(tag)) return out;
  if (/^(script|style)$/i.test(tag)) {
    const t = kids.join("");
    if (t.includes("</")) fail("<" + tag + ">-il '</' pattilla (not allowed inside this tag)");
    out += t;
  } else for (const k of kids) out += htmlText(k);
  return out + "</" + tag + ">";
}
$P.html = module("html", {
  ...Object.fromEntries($tags.split(" ").map(t => [t, [0, -1, a => element(t, a)]])),
  tag: [1, -1, a => element(str(a, 0), a.slice(1))],
  raw: [1, 1, a => { const n = element("raw", []); n.f.set("children", [str(a, 0)]); return n; }],
  render: [1, 1, a => children(a[0], []).map(htmlText).join("")],
});

// ---------------------------------------------------------------- JavaScript values
const JsCls = new Cls("JsObject", null, true);
const wrap = o => { const i = new Inst(JsCls); i.js = o; return i; };
function fromJs(v) {
  if (v == null) return null;
  switch (typeof v) { case "number": case "boolean": return v; case "string": return enc(v); case "bigint": return Number(v); }
  if (Array.isArray(v)) return v.map(fromJs);
  const p = Object.getPrototypeOf(v);
  return typeof v === "object" && (p === Object.prototype || p === null) ? new Map(Object.entries(v).map(([k, x]) => [enc(k), fromJs(x)])) : wrap(v);
}
function toJs(v) {
  if (typeof v === "string") return dec(v);
  if (Array.isArray(v)) return v.map(toJs);
  if (v instanceof Map) return Object.fromEntries(Array.from(v, ([k, x]) => [dec(k), toJs(x)]));
  if (v instanceof Inst && v.cls === JsCls) return v.js;
  if (callable(v)) return (...a) => { const n = arity(v), t = fire(v, (n < 0 ? a : a.slice(0, n)).map(fromJs)); return t.done ? toJs(t.result) : undefined; };
  return v;
}
function* settle(v) { return fromJs(typeof v?.then === "function" ? yield Promise.resolve(v) : v); }
function reach(root, path) {                        // "a.b.c" -> [a.b, "c"]
  const ks = dec(path).split("."), last = ks.pop();
  for (const k of ks) { root = root?.[k]; }
  return root == null ? fail("'" + path + "' browser-il kandilla (no such thing in the browser)") : [root, last];
}
function callJs(root, path, args) {
  const [o, k] = reach(root, path);
  if (typeof o[k] !== "function") fail("'" + path + "' oru JavaScript function alla (not a JavaScript function)");
  return settle(o[k](...args.map(toJs)));
}
const getJs = (root, path) => { const [o, k] = reach(root, path); return fromJs(o[k]); };
const setJs = (root, path, v) => { const [o, k] = reach(root, path); o[k] = toJs(v); };
Object.entries(nats("", {
  get: [1, 1, (a, o) => getJs(o.js, str(a, 0))],
  set: [2, 2, (a, o) => setJs(o.js, str(a, 0), a[1])],
  call: [1, -1, (a, o) => callJs(o.js, str(a, 0), a.slice(1))],
})).forEach(([k, v]) => JsCls.methods.set(k, v));
$P.js = module("js", {
  get: [1, 1, a => getJs(globalThis, str(a, 0))],
  set: [2, 2, a => setJs(globalThis, str(a, 0), a[1])],
  call: [1, -1, a => callJs(globalThis, str(a, 0), a.slice(1))],
  new: [1, -1, a => { const [o, k] = reach(globalThis, str(a, 0)); return typeof o[k] === "function" ? wrap(new o[k](...a.slice(1).map(toJs))) : fail("'" + a[0] + "' browser-il kandilla (no such thing in the browser)"); }],
});

// ---------------------------------------------------------------- page
const doc = globalThis.document;
const shown = [];                                   // what page.show draws: {el, view}
let rendering = false, quiet = 0;                   // quiet: several things happen before the next drawing
function fire(fn, args) {                           // an event: runs at once, up to its first wait
  const t = newTask(() => invoke(fn, arity(fn) === 0 ? [] : args)).t;
  return step(t);
}
function eventValue(e) {
  const t = e.target, m = new Map([["type", enc(e.type)], ["value", typeof t?.value === "string" ? enc(t.value) : null], ["checked", !!t?.checked], ["key", e.key ? enc(e.key) : null],
    ["x", e.offsetX ?? null], ["y", e.offsetY ?? null], ["ctrl", !!(e.ctrlKey || e.metaKey)], ["shift", !!e.shiftKey], ["alt", !!e.altKey], ["target", t ? wrap(t) : null],
    ["prevent", new Nat("prevent", 0, 0, () => { e.preventDefault(); })]]);
  if (e.type === "submit") {
    e.preventDefault();                             // the program handles the form, not the server
    const data = new Map();
    for (const [k, v] of new FormData(t, e.submitter)) if (typeof v === "string") data.set(enc(k), enc(v));
    m.set("data", data);
  }
  return m;
}
function listen(el, type) {
  el.addEventListener(type, e => { const f = el.$on?.[type]; if (f) fire(f, [eventValue(e)]); });
}
const LIVE = { value: 1, checked: 1, selected: 1, disabled: 1, muted: 1, indeterminate: 1 };   // set as properties
function patchAttrs(el, attrs) {
  const old = el.$attrs ?? new Map();
  el.$on = {};
  for (const k of old.keys()) if (!attrs.has(k) && !/^on/i.test(k)) LIVE[k] && k in el ? (el[k] = k === "value" ? "" : false) : el.removeAttribute(dec(k));
  for (const [k, v] of attrs) {
    if (/^on/i.test(k)) {
      const type = k.slice(2).toLowerCase();
      el.$types ??= new Set();
      if (callable(v)) { el.$on[type] = v; if (!el.$types.has(type)) { el.$types.add(type); listen(el, type); } }
    } else if (k === "key" || (k === "value" && el.localName === "select")) continue;
    else if (LIVE[k] && k in el) {
      const want = k === "value" ? (v == null ? "" : dec($s(v))) : $tr(v);
      if (el[k] !== want) el[k] = want;
    } else if (v == null || v === false) el.removeAttribute(k);
    else {
      const text = v === true ? "" : dec(k === "style" ? styleText(v) : $s(v));
      if (el.getAttribute(k) !== text) el.setAttribute(k, text);
    }
  }
  el.$attrs = new Map(attrs);
}
const keyOf = n => typeof n === "string" ? undefined : n.f.get("attrs").get("key");
function make(n, parent) {
  if (typeof n === "string") return doc.createTextNode("");
  const tag = n.f.get("tag"), svg = tag === "svg" || (parent.namespaceURI === "http://www.w3.org/2000/svg" && parent.localName !== "foreignObject");
  const el = tag === "raw" ? doc.createElement("span") : svg ? doc.createElementNS("http://www.w3.org/2000/svg", tag) : doc.createElement(tag);
  if (tag === "raw") el.style.display = "contents";
  el.$tag = tag;
  return el;
}
function patch(el, n) {
  if (typeof n === "string") { const t = dec(n); if (el.data !== t) el.data = t; return; }
  const kids = n.f.get("children"), attrs = n.f.get("attrs");
  if (n.f.get("tag") === "raw") { if (el.$raw !== kids[0]) { el.$raw = kids[0]; el.innerHTML = dec(kids[0]); } return; }
  patchAttrs(el, attrs);
  if (el.localName !== "textarea" || !attrs.has("value")) patchKids(el, kids);
  if (el.localName === "select" && attrs.has("value")) { const v = dec($s(attrs.get("value"))); if (el.value !== v) el.value = v; }
}
// Reuses elements, so that focus, scrolling and typed text survive a redraw.
// Items with a key are matched by it, the others by tag: first from both ends
// (one thing added or removed in between), then whatever fits.
function patchKids(el, kids) {
  const keyed = new Map(), old = [], fresh = [], use = new Array(kids.length);
  for (const c of el.childNodes) c.$key === undefined ? old.push(c) : keyed.set(c.$key, c);
  const tagOf = n => typeof n === "string" ? "" : n.f.get("tag"), fits = (c, n) => (c.$tag ?? (c.nodeType === 3 ? "" : null)) === tagOf(n);
  const keys = kids.map(n => { const k = keyOf(n); return k == null ? undefined : $s(k); });
  kids.forEach((n, i) => {
    if (keys[i] === undefined) { fresh.push(i); return; }
    const c = keyed.get(keys[i]);
    if (c && fits(c, n)) { use[i] = c; keyed.delete(keys[i]); }
  });
  let a = 0, b = old.length, lo = 0, hi = fresh.length;
  while (a < b && lo < hi && fits(old[a], kids[fresh[lo]])) use[fresh[lo++]] = old[a++];
  while (a < b && lo < hi && fits(old[b - 1], kids[fresh[hi - 1]])) use[fresh[--hi]] = old[--b];
  for (; lo < hi; lo++) { let j = a; while (j < b && !fits(old[j], kids[fresh[lo]])) j++; if (j < b) { use[fresh[lo]] = old[j]; a = j + 1; } }
  const keep = new Set(use);
  for (const c of [...el.childNodes]) if (!keep.has(c)) c.remove();
  let at = el.firstChild;
  kids.forEach((n, i) => {
    let c = use[i];
    if (!c) { c = make(n, el); c.$key = keys[i]; }
    if (c === at) at = at.nextSibling; else el.insertBefore(c, at);
    patch(c, n);
  });
}
function refresh() {
  if (rendering || quiet || !shown.length) return;
  rendering = true;
  const was = $x, focus = doc.activeElement, from = focus?.selectionStart, to = focus?.selectionEnd;
  for (const s of shown) {
    $x = { line: 0, file: null, frames: [] };
    try {
      let v = invoke(s.view, []);
      if (v instanceof $G) {
        const r = v.next();
        if (!r.done) fail("page varaykkumbol kaathirikkaan pattilla (the drawing function cannot wait; load data before or in an event)");
        v = r.value;
      }
      patchKids(s.el, children(v, []));
    } catch (e) { report(asErr(e)); }
  }
  if (focus && focus !== doc.activeElement && focus.isConnected) {      // it was moved
    focus.focus();
    if (from != null) try { focus.setSelectionRange(from, to); } catch { /* not a text box */ }
  }
  $x = was;
  rendering = false;
}
function report(e) {
  const text = e.report();
  printErr(text);
  if (!doc || !/^(localhost|127\.0\.0\.1|\[::1\]|)$/.test(location.hostname)) return;   // visitors should not see this
  let box = doc.getElementById("manglish-error");
  if (!box) {
    box = doc.createElement("pre");
    box.id = "manglish-error";
    box.title = "Click to close";
    box.style.cssText = "position:fixed;left:0;right:0;bottom:0;margin:0;padding:16px;max-height:50vh;overflow:auto;white-space:pre-wrap;background:#7a1c12;color:#fff;font:14px/1.5 monospace;z-index:2147483647";
    box.onclick = () => box.remove();
    (doc.body ?? doc.documentElement).append(box);
  }
  box.textContent = dec(text);
}
const need = () => doc ?? fail("page browser-il mathram (only available in the browser)");
const select = s => { try { return need().querySelector(dec(s)); } catch (e) { if (e instanceof Err) throw e; fail("selector sheriyalla (invalid selector): " + s); } };
$P.page = module("page", {
  show: [1, 2, a => {
    const at = a.length === 2 ? str(a, 0) : null, el = at === null ? need().body : select(at), view = fun(a, a.length - 1);
    if (!el) fail("'" + at + "' page-il kandilla (not found on the page)");
    const had = shown.find(s => s.el === el);
    if (had) had.view = view; else { shown.push({ el, view }); el.replaceChildren(); }
    refresh();
  }],
  refresh: [0, 0, () => refresh()],
  title: [0, 1, a => { if (a.length) need().title = dec($s(a[0])); return enc(need().title); }],
  css: [1, 1, a => { const s = need().createElement("style"); s.textContent = dec(str(a, 0)); doc.head.append(s); }],
  find: [1, 1, a => { const e = select(str(a, 0)); return e && wrap(e); }],
  on: [2, 2, a => { const f = fun(a, 1); need(); globalThis.addEventListener(dec(str(a, 0)), e => fire(f, [eventValue(e)])); }],
  path: [0, 0, () => { need(); return decodeUrl(location.pathname); }],
  query: [0, 0, () => { need(); return new Map(Array.from(new URLSearchParams(location.search), ([k, v]) => [enc(k), enc(v)])); }],
  go: [1, 1, a => {
    need();
    const u = new URL(dec(str(a, 0)), location.href);
    if (!/^https?:$|^file:$/.test(u.protocol)) fail("URL sheriyalla (invalid URL): " + a[0]);
    if (u.origin === location.origin && u.protocol !== "file:") { history.pushState(null, "", u); scrollTo(0, 0); refresh(); } else location.href = u.href;
  }],
});
if (doc) addEventListener("popstate", refresh);

// ---------------------------------------------------------------- modules
const $mods = [];
function* $import(i, name, line) {
  const m = $mods[i];
  $x.line = line;
  if (!m) fail("'" + name + "' file thurakkan pattilla (cannot open file)");
  if (m.busy) {
    if (m.busy === $x) fail("'" + name + "' vattathil ulpeduthunnu (circular import)");
    yield new Promise(go => m.wait.push(go));
  }
  if (m.exports) return m.exports;
  m.busy = $x; m.wait = [];
  const f = $in({ n: "ulpeduthuka " + name, m: m.file });
  try { return m.exports = yield* m.run(); }
  finally { $out(f); m.busy = null; for (const go of m.wait) go(); }
}
const $exports = o => new Map(Object.entries(o).filter(([, v]) => v !== undefined));
function $start() {
  const t = newTask(() => $mods[0].run()).t;
  t.at.file = $mods[0].file;
  t.seen = true;
  const end = () => {
    if (t.err) report(t.err);
    if ($tests.failed) print("  " + $tests.failed + " / " + $tests.run + " tests paraajayappettu (failed)");
    if (globalThis.process && (t.err || $tests.failed)) process.exitCode = 1;
  };
  t.then.push(end);
  step(t);
}
)JS"};
    return parts;
}
