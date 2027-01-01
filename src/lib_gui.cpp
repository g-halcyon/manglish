// janala_* builtins: Win32 windows with Manglish callbacks. On other systems
// the names exist but report that a GUI is not available.
#include "interp.h"

#ifndef _WIN32
void initGui() {
    for (const char* n : {"janala", "janala_button", "janala_label", "janala_display", "janala_input", "janala_area",
                          "janala_get", "janala_text", "janala_message", "janala_run"}) {
        std::string name = n;
        defineNative(n, 0, -1, [name](Args&) -> Value { fail("'" + name + "' Windows-il mathram (GUI windows are only available on Windows)"); });
    }
}
#else
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <commctrl.h>
#include <cstdlib>
#include <unordered_set>

static LRESULT CALLBACK MangWndProc(HWND, UINT, WPARAM, LPARAM);

struct Handler { Value fn; std::string label; };
struct GuiState {
    HWND main = nullptr;
    bool classReg = false;
    HFONT font = nullptr;                     // normal controls
    HFONT bigFont = nullptr;                  // display control (janala_display)
    int nextId = 1000;
    int designW = 0, designH = 0;             // layout coordinates are in design units
    double dpi = 1.0;                         // system scale factor at startup
    std::unordered_map<int, HWND> hwnds;      // control id -> handle
    std::unordered_map<int, RECT> design;     // control id -> design rect
    std::unordered_set<int> bigIds;           // controls using bigFont
    std::unordered_map<int, Handler> handlers;
};
static GuiState& gui = *new GuiState();

// Rescale every control (position + font) to the current client size, so the
// window is freely resizable and DPI-correct.
static void GuiRelayout() {
    if (!gui.main || gui.designW <= 0 || gui.designH <= 0) return;
    RECT c;
    GetClientRect(gui.main, &c);
    if (c.right <= 0 || c.bottom <= 0) return;
    double sx = (double)c.right / gui.designW;
    double sy = (double)c.bottom / gui.designH;
    double f = sx < sy ? sx : sy;
    HFONT nf = CreateFontA((int)(-17 * f), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, "Segoe UI");
    HFONT nbf = CreateFontA((int)(-30 * f), 0, 0, 0, FW_SEMIBOLD, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, "Segoe UI");
    for (auto& kv : gui.hwnds) {
        auto d = gui.design.find(kv.first);
        if (d == gui.design.end()) continue;
        const RECT& r = d->second;
        MoveWindow(kv.second, (int)(r.left * sx), (int)(r.top * sy), (int)((r.right - r.left) * sx), (int)((r.bottom - r.top) * sy), TRUE);
        SendMessageA(kv.second, WM_SETFONT, (WPARAM)(gui.bigIds.count(kv.first) ? nbf : nf), TRUE);
    }
    if (gui.font) DeleteObject(gui.font);
    if (gui.bigFont) DeleteObject(gui.bigFont);
    gui.font = nf;
    gui.bigFont = nbf;
    InvalidateRect(gui.main, nullptr, TRUE);
}

static void needWindow() { if (!gui.main) fail("aadyam janala(...) undakkuka (create the window first)"); }
static HWND control(Args& a) {
    auto it = gui.hwnds.find((int)a.num(0));
    if (it == gui.hwnds.end()) fail("aa control id kandilla (unknown control id)");
    return it->second;
}
// args: x, y, w, h, text
static int addControl(Args& a, const char* cls, DWORD style, bool big) {
    needWindow();
    int id = gui.nextId++;
    int x = (int)a.num(0), y = (int)a.num(1), w = (int)a.num(2), h = (int)a.num(3);
    HWND c = CreateWindowA(cls, toString(a.v[4]).c_str(), WS_CHILD | WS_VISIBLE | style,
                           (int)(x * gui.dpi), (int)(y * gui.dpi), (int)(w * gui.dpi), (int)(h * gui.dpi),
                           gui.main, (HMENU)(INT_PTR)id, GetModuleHandleA(nullptr), nullptr);
    if (!c) fail("control undakkan pattilla (cannot create control)");
    SendMessageA(c, WM_SETFONT, (WPARAM)(big ? gui.bigFont : gui.font), TRUE);
    gui.hwnds[id] = c;
    gui.design[id] = {x, y, x + w, y + h};
    if (big) gui.bigIds.insert(id);
    return id;
}

void initGui() {
    defineNative("janala", 3, 3, [](Args& a) {                // janala(title, w, h)
        if (gui.main) fail("janala already undu (window already created)");
        // Per-monitor DPI awareness (v2) when available, so text renders crisp
        // on scaled displays; system DPI awareness on older Windows.
        typedef BOOL(WINAPI * SetCtxFn)(HANDLE);
        HMODULE u32 = GetModuleHandleA("user32.dll");
        SetCtxFn setCtx = u32 ? (SetCtxFn)GetProcAddress(u32, "SetProcessDpiAwarenessContext") : nullptr;
        if (!setCtx || !setCtx((HANDLE)-4 /*PER_MONITOR_AWARE_V2*/)) SetProcessDPIAware();
        INITCOMMONCONTROLSEX icc{sizeof(icc), ICC_STANDARD_CLASSES};
        InitCommonControlsEx(&icc);
        HDC screen = GetDC(nullptr);
        gui.dpi = GetDeviceCaps(screen, LOGPIXELSX) / 96.0;
        ReleaseDC(nullptr, screen);
        if (!gui.classReg) {
            WNDCLASSA wc{};
            wc.lpfnWndProc = MangWndProc;
            wc.hInstance = GetModuleHandleA(nullptr);
            wc.lpszClassName = "ManglishWindow";
            wc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
            wc.hCursor = LoadCursorA(nullptr, MAKEINTRESOURCEA(32512));   // IDC_ARROW
            RegisterClassA(&wc);
            gui.classReg = true;
        }
        gui.designW = (int)a.num(1);
        gui.designH = (int)a.num(2);
        DWORD style = WS_OVERLAPPEDWINDOW;                    // resizable, maximizable
        RECT r{0, 0, (LONG)(gui.designW * gui.dpi), (LONG)(gui.designH * gui.dpi)};
        AdjustWindowRect(&r, style, FALSE);
        gui.main = CreateWindowA("ManglishWindow", toString(a.v[0]).c_str(), style, CW_USEDEFAULT, CW_USEDEFAULT,
                                 r.right - r.left, r.bottom - r.top, nullptr, nullptr, GetModuleHandleA(nullptr), nullptr);
        if (!gui.main) fail("janala undakkan pattilla (cannot create window)");
        ShowWindow(gui.main, SW_SHOW);
        GuiRelayout();                                        // creates the fonts at the right scale
        return Value::boolean(true);
    });
    defineNative("janala_button", 6, 6, [](Args& a) {         // x, y, w, h, label, function (or its name)
        Value fn = a.v[5];
        if (!fn.isCallable() && !fn.isStr()) fail("button-inu cheyyuka venam (a button needs a function)");
        int id = addControl(a, "BUTTON", BS_PUSHBUTTON, false);
        gui.handlers[id] = {fn, toString(a.v[4])};
        return Value::num(id);
    });
    defineNative("janala_label", 5, 5, [](Args& a) { return Value::num(addControl(a, "STATIC", 0, false)); });
    defineNative("janala_display", 5, 5, [](Args& a) {        // big right-aligned read-only box
        return Value::num(addControl(a, "EDIT", WS_BORDER | ES_RIGHT | ES_READONLY, true));
    });
    defineNative("janala_input", 5, 5, [](Args& a) { return Value::num(addControl(a, "EDIT", WS_BORDER | WS_TABSTOP | ES_AUTOHSCROLL, false)); });
    defineNative("janala_area", 5, 5, [](Args& a) {           // multi-line text box
        int id = addControl(a, "EDIT", WS_BORDER | WS_TABSTOP | WS_VSCROLL | ES_MULTILINE | ES_WANTRETURN | ES_AUTOVSCROLL, false);
        SendMessageA(gui.hwnds[id], EM_SETLIMITTEXT, 0, 0);
        return Value::num(id);
    });
    // The lock is released while talking to the window thread, which may itself
    // be waiting for the lock to run a click handler.
    defineNative("janala_get", 1, 1, [](Args& a) {
        HWND h = control(a);
        std::string out;
        {
            LockReleased r;
            int n = GetWindowTextLengthA(h);
            out.resize((size_t)n + 1);
            out.resize((size_t)GetWindowTextA(h, &out[0], n + 1));
        }
        std::string text;                                     // text boxes use \r\n
        for (char c : out) if (c != '\r') text += c;
        return Value::str(text);
    });
    defineNative("janala_text", 2, 2, [](Args& a) {
        HWND h = control(a);
        std::string text;
        for (char c : toString(a.v[1])) { if (c == '\n') text += '\r'; text += c; }
        LockReleased r;
        SetWindowTextA(h, text.c_str());
        return Value::boolean(true);
    });
    defineNative("janala_message", 2, 2, [](Args& a) {        // title, text
        std::string t = toString(a.v[0]), x = toString(a.v[1]);
        LockReleased r;
        MessageBoxA(gui.main, x.c_str(), t.c_str(), MB_OK);
        return Value();
    });
    defineNative("janala_run", 0, 0, [](Args&) {              // event loop until the window closes
        needWindow();
        MSG msg;
        while (true) {
            BOOL got;
            { LockReleased r; got = GetMessageA(&msg, nullptr, 0, 0); }
            if (got <= 0) break;
            TranslateMessage(&msg);
            DispatchMessageA(&msg);
        }
        gui.main = nullptr;
        return Value::boolean(true);
    });
}

static LRESULT CALLBACK MangWndProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_COMMAND) {
        if (std::getenv("MANGLISH_GUI_DEBUG"))
            writeErr("[gui] WM_COMMAND id=" + std::to_string((int)LOWORD(w)) + " code=" + std::to_string((int)HIWORD(w)) +
                     " handler=" + (gui.handlers.count((int)LOWORD(w)) ? "yes" : "no") + "\n");
        if (HIWORD(w) == BN_CLICKED) {
            LockHeld lock;
            auto it = gui.handlers.find((int)LOWORD(w));
            if (it != gui.handlers.end()) {
                Handler hd = it->second;
                try {
                    Value fn = hd.fn.isStr() ? findGlobalFunction(hd.fn.s()) : hd.fn;
                    Value label = Value::str(hd.label);
                    callValue(fn, &label, funcArity(fn) == 0 ? 0 : 1);
                } catch (ScriptError& e) { writeErr(e.report()); }
                flushOut();
                return 0;
            }
        }
    }
    if (m == WM_SIZE) { GuiRelayout(); return 0; }
    if (m == WM_GETMINMAXINFO && gui.designW > 0) {
        MINMAXINFO* mmi = (MINMAXINFO*)l;
        mmi->ptMinTrackSize.x = (LONG)(gui.designW * 0.7 * gui.dpi);
        mmi->ptMinTrackSize.y = (LONG)(gui.designH * 0.7 * gui.dpi);
        return 0;
    }
    if (m == 0x02E0 /*WM_DPICHANGED*/) {                      // moved to a monitor with a different scale
        RECT* r = (RECT*)l;
        gui.dpi = (double)LOWORD(w) / 96.0;
        SetWindowPos(h, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE);
        return 0;
    }
    if (m == WM_CTLCOLORSTATIC) {                             // white background for display panels
        int id = GetDlgCtrlID((HWND)l);
        if (gui.bigIds.count(id)) {
            SetBkColor((HDC)w, RGB(255, 255, 255));
            return (LRESULT)GetStockObject(WHITE_BRUSH);
        }
    }
    if (m == WM_DESTROY) { PostQuitMessage(0); return 0; }
    return DefWindowProcA(h, m, w, l);
}
#endif
