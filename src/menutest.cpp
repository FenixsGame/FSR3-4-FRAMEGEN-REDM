// Usage: menutest.exe <folder with fsr4_bridge\frame_gen.ini, ending in \> <shot1.bmp> <shot2.bmp> [window height: just a picture]; set LOCALAPPDATA to an empty folder.
// Presses real keys in a real window that reads the keyboard as a game does (raw input): 6 seconds, needs the focus.
#include <windows.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <initializer_list>
#include "bridge.h"
#include "menu.h"
static bool on = true; static int raw[256], rawUp[256], msgs[256], fail;
extern "C" void bridge_log(const char *f, ...) { va_list a; va_start(a, f); vprintf(f, a); va_end(a); }
extern "C" FgStatus fg_status(void) { return {on, false, 92, on ? 184 : 0, 1.96}; }
extern "C" void fg_set(bool y) { on = y; }
#define CHECK(c) do { if (!(c)) { printf("FAILED line %d: %s\n", __LINE__, #c); fail++; } } while (0)
static LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_INPUT) { RAWINPUT r; UINT n = sizeof r; GetRawInputData((HRAWINPUT)l, RID_INPUT, &r, &n, sizeof(RAWINPUTHEADER)); if (r.header.dwType == RIM_TYPEKEYBOARD) (r.data.keyboard.Flags & RI_KEY_BREAK ? rawUp : raw)[r.data.keyboard.VKey & 255]++; }
    if (m == WM_KEYDOWN) msgs[w & 255]++;
    if (m == WM_PAINT) { PAINTSTRUCT p; HDC d = BeginPaint(h, &p); RECT r; GetClientRect(h, &r); for (int i = 0; i < 32; i++) { RECT b = {0, r.bottom * i / 32, r.right, r.bottom * (i + 1) / 32}; HBRUSH u = CreateSolidBrush(RGB(90 + i * 5, 130 + i * 2, 190 - i * 4)); FillRect(d, &b, u); DeleteObject(u); } EndPaint(h, &p); }
    return DefWindowProcA(h, m, w, l);
}
static HWND win;
static void pump(int ms) { DWORD e = GetTickCount() + ms; MSG m; while ((int)(e - GetTickCount()) > 0) { while (PeekMessageA(&m, nullptr, 0, 0, PM_REMOVE)) DispatchMessageA(&m); Sleep(1); } }
static void key(int k, bool up) {
    if (GetForegroundWindow() != win) { puts("FAIL focus lost, no key sent"); exit(1); } // never type into somebody else's window
    INPUT i = {}; i.type = INPUT_KEYBOARD; i.ki.wVk = k; i.ki.wScan = MapVirtualKeyA(k, 0);
    i.ki.dwFlags = (up ? KEYEVENTF_KEYUP : 0) | ((k >= VK_LEFT && k <= VK_DOWN) || k == VK_INSERT ? KEYEVENTF_EXTENDEDKEY : 0); SendInput(1, &i, sizeof i);
}
static void tap(int k) { key(k, false); pump(60); key(k, true); pump(60); }
static bool visible() { HWND h = FindWindowA("fsr4_bridge_menu", nullptr); return h && IsWindowVisible(h); }
static void shot(const char *f) {
    const int W = 900, H = 720; HDC s = GetDC(nullptr), m = CreateCompatibleDC(s); BITMAPINFO bi = {{sizeof(BITMAPINFOHEADER), W, -H, 1, 32}}; void *px; HBITMAP b = CreateDIBSection(m, &bi, 0, &px, nullptr, 0); SelectObject(m, b); BitBlt(m, 0, 0, W, H, s, 0, 60, SRCCOPY);
    FILE *o = fopen(f, "wb"); BITMAPFILEHEADER h = {0x4d42, 54 + W * H * 4, 0, 0, 54}; fwrite(&h, 14, 1, o); fwrite(&bi, 40, 1, o); fwrite(px, W * H * 4, 1, o); fclose(o);
}
int main(int argc, char **argv) {
    setvbuf(stdout, nullptr, _IONBF, 0);
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    wchar_t dir[MAX_PATH]; MultiByteToWideChar(CP_ACP, 0, argv[1], -1, dir, MAX_PATH);
    const int tall = argc > 4 ? atoi(argv[4]) : 1440;
    menu_load(dir); on = cfg.fg; strcpy(fsrVersion, "4.1.2"); menu_start();
    WNDCLASSA c = {}; c.lpfnWndProc = proc; c.lpszClassName = "menutest"; RegisterClassA(&c);
    win = CreateWindowExA(WS_EX_TOPMOST, "menutest", "", WS_POPUP | WS_VISIBLE, 0, 0, tall * 16 / 9, tall, nullptr, nullptr, nullptr, nullptr);
    RAWINPUTDEVICE rd = {1, 6, 0, win}; RegisterRawInputDevices(&rd, 1, sizeof rd);
    for (int i = 0; i < 20 && GetForegroundWindow() != win; i++) { DWORD t = GetWindowThreadProcessId(GetForegroundWindow(), nullptr); AttachThreadInput(GetCurrentThreadId(), t, TRUE); SetForegroundWindow(win); BringWindowToTop(win); AttachThreadInput(GetCurrentThreadId(), t, FALSE); pump(50); }
    pump(200); tap(VK_DOWN); CHECK(raw[VK_DOWN] == 1); CHECK(!visible()); // closed: the game gets everything
    key(VK_UP, false); pump(60); tap(VK_INSERT); CHECK(visible()); key(VK_UP, true); pump(60); CHECK(rawUp[VK_UP] == 1); // held since before: must be released
    pump(100);
    shot(argv[2]);
    if (argc > 4) return fail; // only a picture
    memset(raw, 0, sizeof raw); memset(msgs, 0, sizeof msgs);
    tap(VK_RIGHT); CHECK(!on && !cfg.fg); key(VK_LEFT, false); pump(60); key(VK_LEFT, false); pump(60); key(VK_LEFT, true); pump(60); CHECK(on && cfg.fg); // auto-repeat counts once
    tap(VK_DOWN); tap(VK_RIGHT); CHECK(cfg.limit == 1); CHECK(displayHz >= 50); shot(argv[3]);
    tap(VK_DOWN); tap(VK_RIGHT); CHECK(cfg.counter == COUNTER_OFF);
    tap(VK_DOWN); tap(VK_LEFT); CHECK(cfg.corner == 3);
    tap(VK_DOWN); tap(VK_RIGHT); CHECK(cfg.sharp == 0); tap(VK_RIGHT); tap(VK_RIGHT); CHECK(cfg.sharp == 20); tap(VK_LEFT); CHECK(cfg.sharp == 10);
    tap(VK_DOWN); tap(VK_RETURN); CHECK(cfg.fsr == 3); tap(VK_DOWN); int was = cfg.lang; tap(VK_RIGHT); CHECK(cfg.lang != was && cfg.lang); tap(VK_LEFT); tap(VK_DOWN); tap(VK_UP); tap('W');
    for (int k : {VK_UP, VK_DOWN, VK_LEFT, VK_RIGHT, VK_RETURN}) { CHECK(raw[k] == 0); CHECK(msgs[k] == 0); }
    CHECK(raw['W'] == 1); // the game still plays
    key(VK_ESCAPE, false); pump(100); key(VK_ESCAPE, false); pump(60); key(VK_ESCAPE, true); pump(60); CHECK(!visible()); CHECK(raw[VK_ESCAPE] == 0); CHECK(msgs[VK_ESCAPE] == 0); /* held a while */ tap(VK_DOWN); CHECK(raw[VK_DOWN] == 1);
    tap(VK_INSERT); CHECK(visible()); tap(VK_INSERT); CHECK(!visible()); tap(VK_INSERT); CHECK(visible());
    ShowWindow(win, SW_HIDE); SetForegroundWindow(GetShellWindow()); pump(200); CHECK(!visible()); // Alt+Tab
    printf("RESULT %d failed\n", fail); return fail;
}
