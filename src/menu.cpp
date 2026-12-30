// In-game menu. It is a small window of its own above the game: it never touches the game's or our rendering.
// While it is open, the keys it uses are removed from the messages the game receives.
#include <windows.h>
#include <objidl.h>
#include <gdiplus.h>
#include <math.h>
#include "bridge.h"
#include "menu.h"

volatile Settings cfg = {1, COUNTER_FPS, 0, -1, 0, 0, 0};
volatile int displayHz;
char fsrVersion[32] = "?";
static wchar_t file[MAX_PATH]; // the game folder is read-only for the game: choices go to %LOCALAPPDATA%
static int key = VK_INSERT;
static HWND wnd;
static HHOOK hook[2];
static int row;
static volatile bool open_;
static bool it;

enum { FG, LIMIT, COUNTER, CORNER, SHARP, FSR, LANG, ROWS };
static const wchar_t *const NAME[2][ROWS] = {{L"Frame generation", L"FPS limit", L"FPS counter", L"Counter position", L"Sharpness", L"FSR version", L"Language"},
                                             {L"Frame generation", L"Limite FPS", L"Contatore FPS", L"Posizione contatore", L"Nitidezza", L"Versione FSR", L"Lingua"}};

int menu_key(const wchar_t *s) {
    int f = (s[0] | 32) == 'f' ? _wtoi(s + 1) : 0;
    if (f >= 1 && f <= 24) return VK_F1 + f - 1;
    return !_wcsicmp(s, L"INS") ? VK_INSERT : !_wcsicmp(s, L"HOME") ? VK_HOME : !_wcsicmp(s, L"END") ? VK_END : 0;
}

static int read(const wchar_t *name, int lo, int hi, int def) {
    int v = (int)GetPrivateProfileIntW(L"menu", name, def, file);
    return v < lo || v > hi ? def : v;
}

void menu_load(const wchar_t *dir) {
    static bool done;
    if (done) return;
    done = true;
    wchar_t ini[MAX_PATH], k[16];
    if (wcslen(dir) + 40 > MAX_PATH) return;
    wcscpy(ini, dir);
    wcscat(ini, L"fsr4_bridge\\frame_gen.ini");
    if (GetFileAttributesW(ini) == INVALID_FILE_ATTRIBUTES) return; // no menu, so no choices of the menu either
    GetPrivateProfileStringW(L"frame_gen", L"menu", L"INS", k, 16, ini);
    if (int v = menu_key(k)) key = v;
    else bridge_log("frame_gen.ini: menu key \"%ls\" not valid, using INS\n", k);
    cfg.counter = GetPrivateProfileIntW(L"frame_gen", L"contatore", 1, ini);
    if (cfg.counter < 0 || cfg.counter >= COUNTER_MODES) cfg.counter = COUNTER_FPS;
    DWORD n = GetEnvironmentVariableW(L"LOCALAPPDATA", file, MAX_PATH);
    if (!n || n + 40 > MAX_PATH) { file[0] = 0; return; }
    wcscat(file, L"\\FSR3-4-FRAMEGEN-REDM");
    CreateDirectoryW(file, nullptr);
    wcscat(file, L"\\menu.ini");
    cfg.fg = read(L"frame_gen", 0, 1, cfg.fg);
    cfg.counter = read(L"contatore", 0, COUNTER_MODES - 1, cfg.counter);
    cfg.corner = read(L"posizione", 0, 3, cfg.corner);
    cfg.sharp = read(L"nitidezza", 0, 100, -1);
    cfg.fsr = read(L"fsr", 3, 4, 0);
    cfg.limit = read(L"limite", 0, 1, 0);
    cfg.lang = read(L"lingua", 1, 2, 0);
    bridge_log("menu: fg %d counter %d corner %d sharpness %d fsr %d\n", cfg.fg, cfg.counter, cfg.corner, cfg.sharp, cfg.fsr);
}

static void save(const wchar_t *name, int v) {
    wchar_t t[16];
    wsprintfW(t, L"%d", v);
    if (!file[0] || !WritePrivateProfileStringW(L"menu", name, t, file)) bridge_log("menu: choice not saved (error %lu)\n", GetLastError());
}

static int in_use() { return fsrVersion[0] == '3' ? 3 : 4; }

static void change(int dir) {
    if (row == FG) {
        FgStatus s = fg_status();
        if (s.broken) return;
        fg_set(!s.on);
        save(L"frame_gen", cfg.fg = !s.on);
    } else if (row == COUNTER) save(L"contatore", cfg.counter = (cfg.counter + dir + COUNTER_MODES) % COUNTER_MODES);
    else if (row == CORNER) save(L"posizione", cfg.corner = (cfg.corner + dir + 4) % 4);
    else if (row == SHARP) {
        int v = cfg.sharp < 0 ? (dir > 0 ? 0 : -1) : cfg.sharp + dir * 10; // "game" sits below 0%
        save(L"nitidezza", cfg.sharp = v > 100 ? 100 : v < 0 ? -1 : v);
    } else if (row == LIMIT) save(L"limite", cfg.limit = !cfg.limit);
    else if (row == LANG) {
        it = !it;
        save(L"lingua", cfg.lang = it ? 1 : 2);
    } else save(L"fsr", cfg.fsr = (cfg.fsr ? cfg.fsr : in_use()) == 4 ? 3 : 4);
}

static void value(int r, wchar_t *t) { // up to 40 characters
    static const wchar_t *const CORNER_[2][4] = {{L"Top left", L"Top right", L"Bottom left", L"Bottom right"},
                                                {L"Alto a sinistra", L"Alto a destra", L"Basso a sinistra", L"Basso a destra"}};
    static const wchar_t *const COUNTER_[2][COUNTER_MODES] = {{L"Green dot", L"On", L"Off"}, {L"Punto verde", L"Acceso", L"Spento"}};
    FgStatus s = fg_status();
    if (r == FG) wcscpy(t, s.broken ? (it ? L"Non disponibile" : L"Not available") : s.on ? (it ? L"Accesa" : L"On") : (it ? L"Spenta" : L"Off"));
    else if (r == COUNTER) wcscpy(t, COUNTER_[it][cfg.counter]);
    else if (r == CORNER) wcscpy(t, CORNER_[it][cfg.corner]);
    else if (r == SHARP) { if (cfg.sharp < 0) wcscpy(t, it ? L"Del gioco" : L"Game's own"); else wsprintfW(t, L"%d%%", cfg.sharp); }
    else if (r == LIMIT) { if (cfg.limit) wsprintfW(t, L"%s (%d Hz)", it ? L"Monitor" : L"Display", displayHz); else wcscpy(t, it ? L"Spento" : L"Off"); }
    else if (r == LANG) wcscpy(t, it ? L"IT" : L"EN");
    else {
        int v = cfg.fsr ? cfg.fsr : in_use();
        wsprintfW(t, L"%s%s", v == 4 ? L"FSR 4" : L"FSR 3", v == in_use() ? L"" : it ? L" (al riavvio)" : L" (after restart)");
    }
}

static bool ours(HWND w) {
    DWORD pid = 0;
    return w && w != wnd && GetWindowThreadProcessId(w, &pid) && pid == GetCurrentProcessId();
}

static const Gdiplus::ARGB FPS_COLOUR = 0xff000000 | COUNTER_COLOUR;

// Text centred on height y; from: 0 starts at x, 1 centred on x, 2 ends at x. Returns its width.
static float write_text(Gdiplus::Graphics &c, const wchar_t *s, float x, float y, float size, const Gdiplus::Color &col, int from = 0, int style = 0) {
    using namespace Gdiplus;
    FontFamily bahn(L"Bahnschrift"), segoe(L"Segoe UI");
    Font f(bahn.IsAvailable() ? &bahn : &segoe, size, style, UnitPixel);
    StringFormat sf(StringFormat::GenericTypographic());
    sf.SetFormatFlags(sf.GetFormatFlags() | StringFormatFlagsMeasureTrailingSpaces);
    sf.SetLineAlignment(StringAlignmentCenter);
    RectF box;
    c.MeasureString(s, -1, &f, PointF(0, 0), &sf, &box);
    SolidBrush b(col);
    c.DrawString(s, -1, &f, PointF(x - box.Width * from / 2, y + size * 0.06f), &sf, &b);
    return box.Width;
}

static void draw_chevron(Gdiplus::Graphics &c, float x, float y, float s, float t, const Gdiplus::Color &col) { // s < 0 points left
    using namespace Gdiplus;
    Pen p(col, t);
    PointF v[3] = {PointF(x - s / 2, y - fabsf(s)), PointF(x + s / 2, y), PointF(x - s / 2, y + fabsf(s))};
    c.DrawLines(&p, v, 3);
}

// "85 ->" and the space after it. The arrow is drawn: the font has none, and a borrowed one shifts the line.
static float write_arrow(Gdiplus::Graphics &c, float x, float y, float size, int real, const Gdiplus::Color &col) {
    const float u = size / 23, x0 = x;
    wchar_t t[16];
    wsprintfW(t, L"%d", real);
    x += write_text(c, t, x, y, size, col) + 8 * u;
    Gdiplus::Pen p(col, 2 * u);
    c.DrawLine(&p, x, y, x + 19 * u, y);
    draw_chevron(c, x + 17 * u, y, 5 * u, 2 * u, col);
    return x + 29 * u - x0;
}

int counter_image(unsigned *px, int w, int h, float size, int real, int shown) {
    using namespace Gdiplus;
    Bitmap image(w, h, w * 4, PixelFormat32bppRGB, (BYTE *)px);
    Graphics c(&image);
    c.SetSmoothingMode(SmoothingModeAntiAlias);
    c.SetPixelOffsetMode(PixelOffsetModeHalf);
    c.SetTextRenderingHint(TextRenderingHintAntiAlias);
    const Color white(255, 255, 255, 255);
    wchar_t t[16];
    wsprintfW(t, L"%d", shown);
    float x = 2 + write_arrow(c, 2, h / 2.f, size, real, white);
    x += write_text(c, t, x, h / 2.f, size, white);
    c.Flush(FlushIntentionSync);
    return (int)(x + 2);
}

static void paint(HWND game) {
    using namespace Gdiplus;
    RECT g;
    POINT at = {0, 0};
    if (!GetClientRect(game, &g) || g.bottom < 200 || !ClientToScreen(game, &at)) return;
    const float k = g.bottom < 840 ? 840 / 1440.f : g.bottom / 1440.f; // drawn for 1440 lines, scaled to the others
    const float W = 576, HEAD = 58, INFO = 47, LINE = 49, FOOT = 51, H = HEAD + INFO + LINE * ROWS + FOOT, L = 29, R = W - 29;
    const int w = (int)(W * k + 1), h = (int)(H * k + 1);
    BITMAPINFO bi = {{sizeof(BITMAPINFOHEADER), w, -h, 1, 32, BI_RGB}};
    void *px = nullptr;
    HDC dc = CreateCompatibleDC(nullptr);
    HBITMAP bmp = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &px, nullptr, 0);
    if (px) {
        Bitmap image(w, h, w * 4, PixelFormat32bppPARGB, (BYTE *)px);
        Graphics c(&image);
        c.SetSmoothingMode(SmoothingModeAntiAlias);
        c.SetPixelOffsetMode(PixelOffsetModeHalf);
        c.SetTextRenderingHint(TextRenderingHintAntiAlias);
        c.ScaleTransform(k, k);
        const Color red(255, 214, 24, 32), white(255, 245, 245, 245), grey(FPS_COLOUR), faint(255, 78, 80, 84);
        auto rounded = [](GraphicsPath &p, float x, float y, float w, float h, float r) {
            p.AddArc(x, y, 2 * r, 2 * r, 180, 90); p.AddArc(x + w - 2 * r, y, 2 * r, 2 * r, 270, 90);
            p.AddArc(x + w - 2 * r, y + h - 2 * r, 2 * r, 2 * r, 0, 90); p.AddArc(x, y + h - 2 * r, 2 * r, 2 * r, 90, 90);
            p.CloseFigure();
        };
        auto line = [&](const Color &col, float t, float x0, float y0, float x1, float y1) { Pen p(col, t); c.DrawLine(&p, x0, y0, x1, y1); };
        auto write = [&](const wchar_t *s, float x, float y, float size, const Color &col, int from = 0, int style = FontStyleRegular) {
            return write_text(c, s, x, y, size, col, from, style);
        };
        auto chevron = [&](float x, float y, float s, float t, const Color &col) { draw_chevron(c, x, y, s, t, col); };

        GraphicsPath panel;
        rounded(panel, 0.5f, 0.5f, W - 1, H - 1, 14);
        LinearGradientBrush back(PointF(0, 0), PointF(W, H), Color(242, 15, 18, 23), Color(242, 33, 36, 41));
        c.FillPath(&back, &panel);
        Pen edge(Color(110, 90, 94, 100), 1);
        c.DrawPath(&edge, &panel);

        c.ScaleTransform(1.32f, 1);
        write(L"FSR", (L - 3) / 1.32f, HEAD / 2, 35, red, 0, FontStyleBoldItalic);
        c.ScaleTransform(1 / 1.32f, 1);
        line(red, 3.5f, 132, HEAD / 2 + 19, 141, HEAD / 2 - 19);
        write(L"Frame Generation", 164, HEAD / 2, 28, white, 0, FontStyleBold);
        chevron(R - 1, HEAD / 2, 10, 3.5f, Color(255, 200, 202, 205));
        LinearGradientBrush fade(PointF(0, 0), PointF(W, 0), red, Color(0, 214, 24, 32));
        const REAL amount[3] = {0, 0.1f, 1}, where[3] = {0, 0.7f, 1};
        fade.SetBlend(amount, where, 3);
        c.FillRectangle(&fade, 1.f, HEAD - 1.5f, W - 2, 3.f);

        FgStatus s = fg_status();
        wchar_t t[3][40];
        int n = 0;
        wsprintfW(t[n++], L"%d FPS", s.shown ? s.shown : s.real);
        if (s.shown) wsprintfW(t[n++], L"FG %d.%d ms", (int)(s.gpu * 10 + 0.5) / 10, (int)(s.gpu * 10 + 0.5) % 10);
        wsprintfW(t[n++], L"FSR %S", fsrVersion);
        float x = L;
        if (s.shown) x += write_arrow(c, x, HEAD + INFO / 2, 23, s.real, grey);
        for (int i = 0; i < n; i++) {
            if (i) { SolidBrush b(red); c.FillEllipse(&b, x + 19, HEAD + INFO / 2 - 2.5f, 5.f, 5.f); x += 43; }
            x += write(t[i], x, HEAD + INFO / 2, 23, grey);
        }

        for (int r = 0; r < ROWS; r++) {
            const float top = HEAD + INFO + LINE * r, y = top + LINE / 2;
            if (r == row) {
                SolidBrush lift(Color(255, 40, 43, 48)), mark(red);
                c.FillRectangle(&lift, 1.f, top, W - 2, LINE);
                c.FillRectangle(&mark, 1.f, top, 8.f, LINE);
            }
            write(NAME[it][r], L, y, 23, r == row ? white : grey, 0, FontStyleBold);
            wchar_t v[48];
            value(r, v);
            if (r == FG && !s.broken) {
                GraphicsPath pill;
                rounded(pill, R - 57, y - 14, 57, 28, 14);
                SolidBrush b(s.on ? red : faint), knob(white);
                Pen rim(Color(255, 225, 190, 190), 1.5f), off(grey, 1.5f);
                c.FillPath(&b, &pill);
                c.DrawPath(s.on ? &rim : &off, &pill);
                c.FillEllipse(&knob, s.on ? R - 26 : R - 52, y - 10.5f, 21.f, 21.f);
            } else if (r == FG) write(v, R, y, 23, grey, 2);
            else {
                const float w = write(v, 0, -99, 23, white) + 44, wide = w < 169 ? 169 : w; // measured off the panel
                write(v, R - 4 - wide / 2, y, 23, white, 1);
                chevron(R - 4 - wide, y, -7, 2.8f, white);
                chevron(R - 4, y, 7, 2.8f, white);
            }
        }

        const float y = H - FOOT / 2;
        line(faint, 1.5f, L, H - FOOT, R, H - FOOT);
        GraphicsPath cap;
        rounded(cap, L, y - 12, 36, 24, 4);
        Pen rim(Color(255, 215, 217, 220), 1.5f);
        c.DrawPath(&rim, &cap);
        write(L"ESC", L + 18, y, 14, white, 1, FontStyleBold);
        float end = L + 50 + write(it ? L"Chiudi" : L"Close", L + 50, y, 20, grey);
        line(red, 3, end + 37, y + 16, end + 45, y - 16);
        write(it ? L"Frecce: scegli e cambia" : L"Arrows: select and change", end + 81, y, 20, grey);
        c.Flush(FlushIntentionSync);

        HGDIOBJ oldB = SelectObject(dc, bmp);
        POINT from = {0, 0}, to = {at.x + g.right / 40, at.y + g.bottom / 10};
        SIZE size = {w, h};
        BLENDFUNCTION b = {AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
        UpdateLayeredWindow(wnd, nullptr, &to, &size, dc, &from, 0, &b, ULW_ALPHA);
        SelectObject(dc, oldB);
    }
    if (bmp) DeleteObject(bmp);
    DeleteDC(dc);
}

static void find_hz(HWND game) {
    MONITORINFOEXW m = {};
    m.cbSize = sizeof m;
    DEVMODEW d = {};
    d.dmSize = sizeof d;
    if (GetMonitorInfoW(MonitorFromWindow(game, MONITOR_DEFAULTTONEAREST), &m) && EnumDisplaySettingsW(m.szDevice, ENUM_CURRENT_SETTINGS, &d))
        displayHz = d.dmDisplayFrequency > 1 ? d.dmDisplayFrequency : 0; // 0 and 1 mean "the default one"
}

static bool menu_uses(UINT v) { return v == VK_UP || v == VK_DOWN || v == VK_LEFT || v == VK_RIGHT || v == VK_RETURN || v == VK_ESCAPE; }

// Runs in the game's threads as they fetch messages. A low-level keyboard hook is not enough:
// Windows does not call it when its own process reads raw input, as the game does.
static LRESULT CALLBACK on_fetch(int code, WPARAM w, LPARAM l) {
    MSG *m = (MSG *)l;
    if (code == HC_ACTION) {
        static bool held[2][256]; // raw input, window messages
        int kind = -1;
        UINT v = 0;
        bool up = false;
        if (m->message == WM_INPUT) {
            RAWINPUT r;
            UINT n = sizeof r;
            if (GetRawInputData((HRAWINPUT)m->lParam, RID_INPUT, &r, &n, sizeof(RAWINPUTHEADER)) != (UINT)-1 && r.header.dwType == RIM_TYPEKEYBOARD) {
                kind = 0;
                v = r.data.keyboard.VKey;
                up = r.data.keyboard.Flags & RI_KEY_BREAK;
            }
        } else if (m->message == WM_KEYDOWN || m->message == WM_KEYUP) {
            kind = 1;
            v = (UINT)m->wParam;
            up = m->message == WM_KEYUP;
        }
        if (kind >= 0 && menu_uses(v)) {
            bool &h = held[kind][v], eat = up ? h : open_ || h; // a key held since before the menu must be released normally
            if (w == PM_REMOVE) h = eat && !up;
            if (eat) {
                if (kind == 0 && w == PM_REMOVE) DefWindowProcW(m->hwnd, m->message, m->wParam, m->lParam); // frees it
                m->message = WM_NULL;
            }
        }
    }
    return CallNextHookEx(nullptr, code, w, l);
}

static void unhook() {
    for (HHOOK &h : hook) { if (h) UnhookWindowsHookEx(h); h = nullptr; }
}

static void show(bool yes) {
    if (yes == open_) return;
    if (yes) {
        HWND game = GetForegroundWindow();
        paint(game);
        unhook();
        DWORD tid = GetWindowThreadProcessId(game, nullptr);
        hook[0] = SetWindowsHookExW(WH_GETMESSAGE, on_fetch, nullptr, tid);
        RAWINPUTDEVICE d[16];
        UINT n = 16;
        n = GetRegisteredRawInputDevices(d, &n, sizeof d[0]); // raw keyboard input may go to another thread's window
        for (UINT i = 0; n != (UINT)-1 && i < n; i++) {
            DWORD t = d[i].usUsagePage == 1 && d[i].usUsage == 6 && d[i].hwndTarget ? GetWindowThreadProcessId(d[i].hwndTarget, nullptr) : 0;
            if (t && t != tid) hook[1] = SetWindowsHookExW(WH_GETMESSAGE, on_fetch, nullptr, t);
        }
        bridge_log("menu open, keyboard filter %s%s\n", hook[0] ? "on" : "FAILED", hook[1] ? " (two threads)" : "");
        SetWindowPos(wnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
    } else ShowWindow(wnd, SW_HIDE);
    open_ = yes;
}

static void act(UINT v) {
    if (v == VK_ESCAPE) { show(false); return; }
    if (v == VK_UP || v == VK_DOWN) row = (row + (v == VK_UP ? ROWS - 1 : 1)) % ROWS;
    else change(v == VK_LEFT ? -1 : 1);
    paint(GetForegroundWindow());
}

static LRESULT CALLBACK on_message(HWND h, UINT m, WPARAM w, LPARAM l) {
    static const int KEYS[] = {VK_UP, VK_DOWN, VK_LEFT, VK_RIGHT, VK_RETURN, VK_ESCAPE};
    static int since[6]; // ticks each key has been down
    static bool was;
    static int tick, look;
    if (m != WM_TIMER) return DefWindowProcW(h, m, w, l);
    HWND game = GetForegroundWindow();
    bool front = ours(game), down = front && (GetAsyncKeyState(key) & 0x8000), toggle = down && !was, opened = open_, any = false;
    was = down;
    if (front && look++ % 128 == 0) find_hz(game); // the game may change display or mode
    for (int i = 0; (open_ || hook[0]) && i < 6; i++) {
        bool d = GetAsyncKeyState(KEYS[i]) & 0x8000;
        bool released = !d && since[i];
        since[i] = d ? since[i] + 1 : 0;
        any |= d;
        if (opened && open_ && front &&
            (KEYS[i] == VK_ESCAPE ? released // closing earlier would let the game fetch this very key
                                  : since[i] == 1 || (row == SHARP && since[i] > 25 && since[i] % 5 == 0))) act(KEYS[i]);
    }
    if (toggle) {
        show(!open_);
        for (int i = 0; i < 6; i++) since[i] = GetAsyncKeyState(KEYS[i]) & 0x8000 ? 1 : 0; // already down: not for the menu
    }
    if (open_ && !front) show(false); // Alt+Tab
    if (!open_ && hook[0] && !any) unhook(); // only once released, or a held Esc would open the game's menu
    if (open_ && ++tick % 16 == 0) paint(game);
    return 0;
}

static DWORD WINAPI menu_thread(void *) {
    it = cfg.lang ? cfg.lang == 1 : PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_ITALIAN;
    ULONG_PTR token;
    Gdiplus::GdiplusStartupInput start;
    if (Gdiplus::GdiplusStartup(&token, &start, nullptr) != Gdiplus::Ok) { bridge_log("menu: GDI+ not started\n"); return 0; }
    WNDCLASSW c = {};
    c.lpfnWndProc = on_message;
    c.hInstance = GetModuleHandleW(nullptr);
    c.lpszClassName = L"fsr4_bridge_menu";
    RegisterClassW(&c);
    wnd = CreateWindowExW(WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW | WS_EX_TOPMOST, c.lpszClassName, L"", WS_POPUP,
                          0, 0, 1, 1, nullptr, nullptr, c.hInstance, nullptr);
    if (!wnd || !SetTimer(wnd, 1, 15, nullptr)) { bridge_log("menu: not started (error %lu)\n", GetLastError()); return 0; }
    MSG m;
    while (GetMessageW(&m, nullptr, 0, 0) > 0) DispatchMessageW(&m);
    return 0;
}

void menu_start(void) {
    HANDLE t = CreateThread(nullptr, 0, menu_thread, nullptr, 0, nullptr);
    if (t) CloseHandle(t);
}
