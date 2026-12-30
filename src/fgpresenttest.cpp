#include <d3d11_4.h>
#include <algorithm>
// Usage: fgpresenttest.exe <folder with the FSR2 dlls and fsr4_bridge\frame_gen.ini, contatore=0> [width height]
// Plays a fake game (panning scene + still HUD) at 60 fps in a real window and records every image the
// frame generation layer presents: content, order and timing. Then: menu, fast phase, context rebuild.
#include <windows.h>
#include <d3d12.h>
#include <dxgi1_6.h>
#include <math.h>
#include <stdio.h>
#include <functional>
#include <string>
#include <thread>
#include <vector>
#include "fsr22.h"
#include "presentation.h"
#define OK(e) do { HRESULT h_ = (e); if (FAILED(h_)) { printf("FAIL %s 0x%lx\n", #e, (long)h_); exit(1); } } while (0)
static UINT DW = 960, DH = 540, RW = 640, RH = 360;
static const UINT LOOP = 24, CAPS = 60;
static float VX = 1.37f, VY = 0.61f; // pan, render pixels per frame
typedef std::vector<uint8_t> Img; // BGRA

static void scene(float x, float y, float *c) {
    float d = hypotf(fmodf(x + 4000, 80) - 40, fmodf(y + 4000, 80) - 40);
    float line = fabsf(fmodf(x * 0.31f + y + 4000, 14) - 7) < 0.45f ? 0.8f : 0;
    c[0] = (d < 22 ? 0.7f : 0.1f) + 0.15f * sinf(x * 0.05f); c[1] = 0.25f + line * 0.6f; c[2] = 0.3f + 0.25f * sinf(y * 0.9f) * sinf(x * 0.7f);
    for (int i = 0; i < 3; i++) c[i] = c[i] < 0 ? 0 : c[i] > 1 ? 1 : c[i];
}
// 1 solid bar, 2 text drawn straight over the world, 3 see-through turning minimap, 4 player character (still on
// screen, zero motion), 5 aiming dot, 6 world around the character, 7 world around the dot, -1 margins, 0 world.
static bool box(int x, int y, int x0, int y0, int x1, int y1, int m) { return x >= x0 - m && x < x1 + m && y >= y0 - m && y < y1 + m; }
static int region_at(UINT X, UINT Y) {
    int x = X, y = Y, w = DW, h = DH; float r = hypotf(x - w * .85f, y - h * .75f), R = h * .16f;
    if (box(x, y, w / 16, h * 8 / 10, w / 3, h * 9 / 10, 0)) return 1;
    if (box(x, y, w * 4 / 10, h / 10, w * 7 / 10, h / 10 + 40, 0)) return 2;
    if (r < R) return 3;
    float d = hypotf(x + .5f - w * .62f, y + .5f - h * .42f), b = hypotf((x - w * .45f) / (h * .1f), (y - h * .6f) / (h * .22f)) - 1;
    if (d < 3) return 5;
    if (d < 20) return 7;
    if (b < 0) return 4;
    if (b < .25f) return 6;
    return box(x, y, w / 16, h * 8 / 10, w / 3, h * 9 / 10, 24) || box(x, y, w * 4 / 10, h / 10, w * 7 / 10, h / 10 + 40, 24) || r < R + 24 ? -1 : 0;
}
static std::vector<signed char> regions; // region_at for every pixel
static int hud(UINT x, UINT y) { return regions[(size_t)y * DW + x]; }
static bool ink(UINT x, UINT y) { UINT cx = x % 14, cy = y % 20, k = (x / 14 * 7 + y / 20 * 3) % 4; // fake letters, 2 px strokes
    return cy < 14 && cx < 10 && ((k != 1 && cx < 2) || (k != 2 && cy < 2) || (k > 0 && cx >= 8) || (k != 3 && cy >= 6 && cy < 8)); }
static void overlay(UINT x, UINT y, float T, float *c) {
    int h = hud(x, y); float v = 1, a = 0;
    if (h == 2 && ink(x, y)) a = .9f;
    if (h == 5) a = 1;
    if (h == 4) { a = 1; v = 0.35f + 0.2f * sinf(x * .11f) * sinf(y * .07f) + (x % 23 < 3 ? .15f : 0); }
    if (h == 3) {
        float dx = x - DW * .85f, dy = y - DH * .75f, r = hypotf(dx, dy), R = DH * .16f, t = T * .03f;
        float mx = dx * cosf(t) - dy * sinf(t), my = dx * sinf(t) + dy * cosf(t);
        a = .8f; v = fmodf(mx + 4000, 34) < 5 || fmodf(my + 4000, 47) < 5 ? .85f : .25f;
        if (r > R - 4 || (fabsf(dx) < 5 && fabsf(dy) < 7)) a = v = 1;
    }
    for (int i = 0; i < 3; i++) c[i] += (v - c[i]) * a;
}
static Img picture(float T) {
    Img o((size_t)DW * DH * 4);
    float s = (float)RW / DW;
    for (UINT y = 0; y < DH; y++) for (UINT x = 0; x < DW; x++) {
        float c[3] = {}, t[3];
        if (hud(x, y) == 1) c[0] = c[1] = c[2] = ((x / 6 + y / 10) & 1) ? 0.95f : 0.05f;
        else for (int k = 0; k < 4; k++) { scene((x + .25f + .5f * (k % 2)) * s + VX * T, (y + .25f + .5f * (k / 2)) * s + VY * T, t); for (int i = 0; i < 3; i++) c[i] += t[i] / 4; }
        overlay(x, y, T, c);
        uint8_t *p = &o[((size_t)y * DW + x) * 4];
        for (int i = 0; i < 3; i++) p[2 - i] = (uint8_t)(c[i] * 255 + .5f);
        p[3] = 255;
    }
    return o;
}
// PSNR over one region of the picture. Skips the borders and the green marker.
static double psnr(const uint8_t *a, UINT pitch, const Img &b, int region, UINT step, bool behind = false) {
    double e = 0; long n = 0;
    for (UINT y = 24; y < DH - 24; y += step) for (UINT x = 24; x < DW - 24; x += step) if (hud(x, y) == region && (region != 2 || ink(x, y) != behind))
        for (int i = 0; i < 3; i++) { double d = (a[(size_t)y * pitch + x * 4 + i] - (int)b[((size_t)y * DW + x) * 4 + i]) / 255.; e += d * d; n++; }
    return -10 * log10(e / n + 1e-10);
}
static double now() { LARGE_INTEGER t, f; QueryPerformanceCounter(&t); QueryPerformanceFrequency(&f); return t.QuadPart * 1000.0 / f.QuadPart; }

// F10 and the focused window, faked by patching the bridge's imports: no real key is sent to the desktop.
static bool f10, f11, ins; static HWND win; static int patched;
static SHORT WINAPI fakeKey(int k) { return (k == VK_F10 && f10) || (k == VK_F11 && f11) || (k == VK_INSERT && ins) ? (SHORT)0x8000 : 0; }
static HWND WINAPI fakeFocus() { return win; }
static void patchImports(HMODULE m) {
    char *b = (char *)m; auto nt = (IMAGE_NT_HEADERS *)(b + ((IMAGE_DOS_HEADER *)b)->e_lfanew);
    for (auto d = (IMAGE_IMPORT_DESCRIPTOR *)(b + nt->OptionalHeader.DataDirectory[1].VirtualAddress); d->Name; d++) {
        auto n = (IMAGE_THUNK_DATA *)(b + d->OriginalFirstThunk), a = (IMAGE_THUNK_DATA *)(b + d->FirstThunk);
        for (; n->u1.AddressOfData; n++, a++) { if (n->u1.Ordinal >> 63) continue; const char *s = b + n->u1.AddressOfData + 2;
            void *f = !strcmp(s, "GetAsyncKeyState") ? (void *)fakeKey : !strcmp(s, "GetForegroundWindow") ? (void *)fakeFocus : nullptr;
            if (f) { DWORD o; VirtualProtect(a, 8, PAGE_READWRITE, &o); a->u1.Function = (ULONGLONG)f; VirtualProtect(a, 8, o, &o); patched++; } }
    }
}
static ID3D12Device *dev;
static IDXGISwapChain3 *gameChain;
// ---- spy installed before the bridge, so the bridge calls it as "the original"
typedef void(STDMETHODCALLTYPE *ExecFn)(ID3D12CommandQueue *, UINT, ID3D12CommandList *const *);
static ExecFn realExec;
static std::vector<double> times;
static struct { ID3D12Resource *buf; ID3D12CommandAllocator *al; ID3D12GraphicsCommandList *l; } cap[CAPS];
static volatile LONG capturing; static UINT caps, pitch;
static void barrier(ID3D12GraphicsCommandList *l, ID3D12Resource *r, D3D12_RESOURCE_STATES a, D3D12_RESOURCE_STATES b) {
    D3D12_RESOURCE_BARRIER x = {}; x.Transition.pResource = r; x.Transition.StateBefore = a; x.Transition.StateAfter = b; l->ResourceBarrier(1, &x);
}
static void copy(ID3D12GraphicsCommandList *l, ID3D12Resource *b, UINT64 off, ID3D12Resource *t, DXGI_FORMAT f, UINT w, UINT h, UINT p, bool up) {
    D3D12_TEXTURE_COPY_LOCATION B = {}, T = {};
    B.pResource = b; B.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT; B.PlacedFootprint = {off, {f, w, h, 1, p}};
    T.pResource = t; T.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    l->CopyTextureRegion(up ? &T : &B, 0, 0, 0, up ? &B : &T, nullptr);
}
// The layer is spied through the presentation API: which buffer is set, and when it is presented.
typedef HRESULT(STDMETHODCALLTYPE *AddFn)(IPresentationManager *, IUnknown *, IPresentationBuffer **); typedef HRESULT(STDMETHODCALLTYPE *SetFn)(IPresentationSurface *, IPresentationBuffer *);
typedef HRESULT(STDMETHODCALLTYPE *ShowFn)(IPresentationManager *); static AddFn realAdd; static SetFn realSet; static ShowFn realShow;
static struct { IPresentationBuffer *p; ID3D12Resource *t; } made[64]; static int nMade; static ID3D12Resource *current; static ID3D12CommandQueue *spyQ; static ID3D12Fence *spyF; static UINT64 spyV;
static HRESULT STDMETHODCALLTYPE spyAdd(IPresentationManager *m, IUnknown *r, IPresentationBuffer **b) {
    HRESULT hr = realAdd(m, r, b); IDXGIResource1 *x; HANDLE h; OK(r->QueryInterface(IID_PPV_ARGS(&x))); OK(x->CreateSharedHandle(nullptr, GENERIC_ALL, nullptr, &h)); x->Release();
    made[nMade % 64].p = *b; OK(dev->OpenSharedHandle(h, IID_PPV_ARGS(&made[nMade % 64].t))); nMade++; CloseHandle(h); return hr;
}
static HRESULT STDMETHODCALLTYPE spySet(IPresentationSurface *s, IPresentationBuffer *b) { for (int k = 0; k < 64 && k < nMade; k++) if (made[k].p == b) current = made[k].t; return realSet(s, b); }
static HRESULT STDMETHODCALLTYPE spyShow(IPresentationManager *m) {
    times.push_back(now());
    if (capturing && caps < CAPS) {
        auto &c = cap[caps++]; auto CO = D3D12_RESOURCE_STATE_COMMON, SRC = D3D12_RESOURCE_STATE_COPY_SOURCE;
        barrier(c.l, current, CO, SRC); copy(c.l, c.buf, 0, current, DXGI_FORMAT_B8G8R8A8_UNORM, DW, DH, pitch, false); barrier(c.l, current, SRC, CO);
        OK(c.l->Close()); ID3D12CommandList *ls[] = {c.l}; realExec(spyQ, 1, ls); spyQ->Signal(spyF, ++spyV); spyF->SetEventOnCompletion(spyV, nullptr);
    }
    return realShow(m);
}
static void patch(void **slot, void *fn) { DWORD o; VirtualProtect(slot, 8, PAGE_READWRITE, &o); *slot = fn; VirtualProtect(slot, 8, o, &o); }

static ID3D12Resource *tex(DXGI_FORMAT f, UINT w, UINT h, bool uav, D3D12_RESOURCE_STATES st) {
    D3D12_HEAP_PROPERTIES hp = {D3D12_HEAP_TYPE_DEFAULT};
    D3D12_RESOURCE_DESC d = {D3D12_RESOURCE_DIMENSION_TEXTURE2D, 0, w, h, 1, 1, f, {1, 0}, D3D12_TEXTURE_LAYOUT_UNKNOWN, uav ? D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS : D3D12_RESOURCE_FLAG_NONE};
    ID3D12Resource *r = nullptr; OK(dev->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &d, st, nullptr, IID_PPV_ARGS(&r))); return r;
}
static ID3D12Resource *buf(UINT64 n, bool up) {
    D3D12_HEAP_PROPERTIES hp = {up ? D3D12_HEAP_TYPE_UPLOAD : D3D12_HEAP_TYPE_READBACK};
    D3D12_RESOURCE_DESC d = {D3D12_RESOURCE_DIMENSION_BUFFER, 0, n, 1, 1, 1, DXGI_FORMAT_UNKNOWN, {1, 0}, D3D12_TEXTURE_LAYOUT_ROW_MAJOR, D3D12_RESOURCE_FLAG_NONE};
    ID3D12Resource *r = nullptr; OK(dev->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &d, up ? D3D12_RESOURCE_STATE_GENERIC_READ : D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&r))); return r;
}

int main(int argc, char **argv) {
    setvbuf(stdout, nullptr, _IONBF, 0);
    if (argc < 2) return 2;
    if (argc > 3) { DW = atoi(argv[2]); DH = atoi(argv[3]); RW = DW * 2 / 3; RH = DH * 2 / 3; }
    if (getenv("FGPT_SPEED")) { VX *= atof(getenv("FGPT_SPEED")); VY *= atof(getenv("FGPT_SPEED")); }
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    std::string dir = std::string(argv[1]) + "/";
    regions.resize((size_t)DW * DH); for (UINT y = 0; y < DH; y++) for (UINT x = 0; x < DW; x++) regions[(size_t)y * DW + x] = region_at(x, y);
    std::vector<Img> ref(LOOP * 2); // ref[2t] = frame t, ref[2t+1] = the true frame half way to t+1
    { std::vector<std::thread> th; volatile LONG next = -1; for (int k = 0; k < 12; k++) th.emplace_back([&] { LONG i; while ((i = InterlockedIncrement(&next)) < (LONG)ref.size()) ref[i] = picture(i / 2.f); }); for (auto &t : th) t.join(); }

    WNDCLASSA wc = {}; wc.lpfnWndProc = DefWindowProcA; wc.lpszClassName = "fgpt"; RegisterClassA(&wc);
    HWND w = CreateWindowExA(WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW | WS_EX_TOPMOST, "fgpt", "fgpresenttest", WS_POPUP, 0, 0, DW, DH, nullptr, nullptr, nullptr, nullptr);
    ShowWindow(w, SW_SHOWNOACTIVATE);
    IDXGIFactory4 *fac; OK(CreateDXGIFactory1(IID_PPV_ARGS(&fac))); IDXGIAdapter1 *ad = nullptr;
    for (UINT i = 0; fac->EnumAdapters1(i, &ad) == S_OK; i++) { DXGI_ADAPTER_DESC1 d; ad->GetDesc1(&d); if (d.VendorId == 0x1002) break; }
    OK(D3D12CreateDevice(ad, D3D_FEATURE_LEVEL_12_0, IID_PPV_ARGS(&dev)));
    ID3D12CommandQueue *q; D3D12_COMMAND_QUEUE_DESC qd = {}; OK(dev->CreateCommandQueue(&qd, IID_PPV_ARGS(&q)));
    DXGI_SWAP_CHAIN_DESC1 d = {}; d.Width = DW; d.Height = DH; d.Format = DXGI_FORMAT_B8G8R8A8_UNORM; d.SampleDesc.Count = 1; d.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT; d.BufferCount = 3; d.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    IDXGISwapChain1 *s1; OK(fac->CreateSwapChainForHwnd(q, w, &d, nullptr, nullptr, &s1)); OK(s1->QueryInterface(IID_PPV_ARGS(&gameChain)));
    void **vt = *(void ***)gameChain, **qt = *(void ***)q;
    realExec = (ExecFn)qt[10];
    { D3D12_COMMAND_QUEUE_DESC x = {}; OK(dev->CreateCommandQueue(&x, IID_PPV_ARGS(&spyQ))); OK(dev->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&spyF)));
      ID3D11Device *d11; OK(D3D11CreateDevice(ad, D3D_DRIVER_TYPE_UNKNOWN, 0, D3D11_CREATE_DEVICE_BGRA_SUPPORT | D3D11_CREATE_DEVICE_SINGLETHREADED | D3D11_CREATE_DEVICE_PREVENT_INTERNAL_THREADING_OPTIMIZATIONS, 0, 0, D3D11_SDK_VERSION, &d11, 0, 0));
      HMODULE dc = LoadLibraryA("dcomp.dll"); IPresentationFactory *f; IPresentationManager *m; IPresentationSurface *s; HANDLE h;
      OK(((HRESULT(WINAPI *)(IUnknown *, REFIID, void **))GetProcAddress(dc, "CreatePresentationFactory"))(d11, IID_PresentationFactory, (void **)&f)); OK(f->CreatePresentationManager(&m));
      OK(((HRESULT(WINAPI *)(DWORD, void *, HANDLE *))GetProcAddress(dc, "DCompositionCreateSurfaceHandle"))(3, 0, &h)); OK(m->CreatePresentationSurface(h, &s));
      void **a = *(void ***)m, **b = *(void ***)s; realAdd = (AddFn)a[3]; realShow = (ShowFn)a[9]; realSet = (SetFn)b[4]; patch(&a[3], (void *)spyAdd); patch(&a[9], (void *)spyShow); patch(&b[4], (void *)spySet); }
    pitch = (DW * 4 + 255) & ~255u;
    for (auto &c : cap) { c.buf = buf((UINT64)pitch * DH, false); OK(dev->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&c.al))); OK(dev->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, c.al, nullptr, IID_PPV_ARGS(&c.l))); }

    auto SRV = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE; auto DST = D3D12_RESOURCE_STATE_COPY_DEST;
    UINT dp = (RW * 4 + 255) & ~255u, mp = (RW * 8 + 255) & ~255u, cp = (RW * 8 + 255) & ~255u;
    UINT64 picSize = ((UINT64)pitch * DH + 65535) & ~65535ull, offD = picSize * LOOP, offM = offD + (((UINT64)dp * RH + 511) & ~511ull), offC = offM + (((UINT64)mp * RH + 511) & ~511ull);
    ID3D12Resource *up = buf(offC + (UINT64)cp * RH, true); char *p; OK(up->Map(0, nullptr, (void **)&p)); memset(p + offC, 0, (size_t)cp * RH);
    for (UINT t = 0; t < LOOP; t++) for (UINT y = 0; y < DH; y++) memcpy(p + picSize * t + (size_t)y * pitch, &ref[t * 2][(size_t)y * DW * 4], DW * 4);
    for (UINT y = 0; y < RH; y++) for (UINT x = 0; x < RW; x++) { ((float *)(p + offD + (size_t)y * dp))[x] = hud(x * DW / RW, y * DH / RH) == 4 ? 0.2f : 0.02f; float *m = (float *)(p + offM + (size_t)y * mp) + x * 2; bool still = hud(x * DW / RW, y * DH / RH) == 4; m[0] = still ? 0 : VX; m[1] = still ? 0 : VY; }
    ID3D12Resource *depth = tex(DXGI_FORMAT_R32_FLOAT, RW, RH, false, DST), *mv = tex(DXGI_FORMAT_R32G32_FLOAT, RW, RH, false, DST), *color = tex(DXGI_FORMAT_R16G16B16A16_FLOAT, RW, RH, false, DST), *out = tex(DXGI_FORMAT_R16G16B16A16_FLOAT, DW, DH, true, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    ID3D12CommandAllocator *al[3]; ID3D12GraphicsCommandList *l; for (auto &a : al) OK(dev->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&a)));
    OK(dev->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, al[0], nullptr, IID_PPV_ARGS(&l)));
    copy(l, up, offD, depth, DXGI_FORMAT_R32_FLOAT, RW, RH, dp, true); copy(l, up, offM, mv, DXGI_FORMAT_R32G32_FLOAT, RW, RH, mp, true); copy(l, up, offC, color, DXGI_FORMAT_R16G16B16A16_FLOAT, RW, RH, cp, true);
    barrier(l, depth, DST, SRV); barrier(l, mv, DST, SRV); barrier(l, color, DST, SRV); OK(l->Close());
    { ID3D12CommandList *ls[] = {l}; realExec(q, 1, ls); }
    ID3D12Fence *fe; OK(dev->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fe))); HANDLE ev = CreateEventA(nullptr, FALSE, FALSE, nullptr); UINT64 fv = 0;
    auto idle = [&] { q->Signal(fe, ++fv); fe->SetEventOnCompletion(fv, ev); if (WaitForSingleObject(ev, 5000)) { puts("FAIL gpu timeout"); exit(1); } };
    idle();

    HMODULE mb = LoadLibraryA((dir + "ffx_fsr2_api_dx12_x64.dll").c_str()), ma = LoadLibraryA((dir + "ffx_fsr2_api_x64.dll").c_str());
    if (!ma || !mb) { puts("FAIL load"); return 1; }
    win = w; patchImports(ma);
    auto dispatch = (int (*)(void *, const void *))GetProcAddress(ma, "ffxFsr2ContextDispatch"), create = (int (*)(void *, const void *))GetProcAddress(ma, "ffxFsr2ContextCreate");
    auto destroy = (int (*)(void *))GetProcAddress(ma, "ffxFsr2ContextDestroy");
    std::vector<uint32_t> ctx(16536); std::vector<char> scratch(((size_t(*)())GetProcAddress(mb, "ffxFsr2GetScratchMemorySizeDX12"))());
    Fsr2CreateDesc cd = {}; cd.flags = 0x29; cd.maxRender = {RW, RH}; cd.display = {DW, DH}; cd.device = dev;
    if (((int (*)(void *, ID3D12Device *, void *, size_t))GetProcAddress(mb, "ffxFsr2GetInterfaceDX12"))(cd.callbacks, dev, scratch.data(), scratch.size()) || create(ctx.data(), &cd)) { puts("FAIL create"); return 1; }

    double inPresent = 0, inFence = 0, maxPresent = 0;
    int bad = 0; UINT64 used[3] = {}; UINT frame = 0;
    double due = now(); timeBeginPeriod(1);
    std::function<void()> extraCopies;
    auto play = [&](UINT n, double ms, bool world) { // one phase of the fake game
        size_t t0 = times.size();
        for (UINT i = 0; i < n; i++, frame++) {
            MSG m; while (PeekMessageA(&m, nullptr, 0, 0, PM_REMOVE)) DispatchMessageA(&m);
            due += ms; if (due < now()) due = now(); while (now() < due) if (due - now() > 2) Sleep(1);
            UINT a = frame % 3, t = frame % LOOP;
            if (fe->GetCompletedValue() < used[a]) { double w0 = now(); fe->SetEventOnCompletion(used[a], ev); WaitForSingleObject(ev, 5000); inFence += now() - w0; }
            OK(al[a]->Reset()); OK(l->Reset(al[a], nullptr));
            if (world) {
                Fsr2DispatchDesc x = {}; x.cmd = l; auto res = [](ID3D12Resource *r, uint32_t s) { Fsr2Resource o = {}; o.resource = r; o.state = s; return o; };
                x.color = res(color, 2); x.depth = res(depth, 2); x.motion = res(mv, 2); x.output = res(out, 1); x.motionScale = {1, 1}; x.render = {RW, RH};
                x.frameTimeMs = (float)ms; x.preExposure = 1; x.reset = t == 0; x.camNear = 0.05f; x.camFar = 10000; x.fovY = 1; bad += dispatch(ctx.data(), &x) != 0;
            }
            if (extraCopies) extraCopies();
            UINT b = gameChain->GetCurrentBackBufferIndex(); ID3D12Resource *r; OK(gameChain->GetBuffer(b, IID_PPV_ARGS(&r)));
            barrier(l, r, D3D12_RESOURCE_STATE_PRESENT, DST); copy(l, up, picSize * t, r, d.Format, DW, DH, pitch, true); barrier(l, r, DST, D3D12_RESOURCE_STATE_PRESENT); r->Release();
            OK(l->Close()); ID3D12CommandList *ls[] = {l}; q->ExecuteCommandLists(1, ls);
            double p0 = now(); HRESULT h = gameChain->Present(0, 0); p0 = now() - p0; inPresent += p0; if (p0 > maxPresent) maxPresent = p0; if (FAILED(h)) bad++;
            if (h == S_OK && gameChain->GetCurrentBackBufferIndex() != (b + 1) % 3) bad++;
            q->Signal(fe, used[a] = ++fv);
        }
        return times.size() - t0;
    };
    const double MS = 1000.0 / 60;
    times.reserve(20000);
    if (getenv("FGPT_TINT")) { // needs prova_hud=1
        f11 = true; play(1, MS, true); f11 = false; }
    if (const char *f = getenv("FGPT_SHOT")) { // saves the corner of the screen, to look at the counter
        play(300, 1000.0 / 85, true); HDC s = GetDC(nullptr), m = CreateCompatibleDC(s); BITMAPINFO bi = {{sizeof(BITMAPINFOHEADER), 240, -60, 1, 32}}; void *px; HBITMAP b = CreateDIBSection(m, &bi, 0, &px, nullptr, 0); SelectObject(m, b); BitBlt(m, 0, 0, 240, 60, s, 0, 0, SRCCOPY);
        FILE *o = fopen(f, "wb"); BITMAPFILEHEADER h = {0x4d42, 54 + 240 * 60 * 4, 0, 0, 54}; fwrite(&h, 14, 1, o); fwrite(&bi, 40, 1, o); fwrite(px, 240 * 60 * 4, 1, o); fclose(o); f10 = true; size_t n = play(20, MS, true); f10 = false; n = play(30, MS, true); printf("after the key: %zu shown\n", n); idle(); return destroy(ctx.data());
    }
    if (getenv("FGPT_HANG")) { // a GPU that stops for 2 s: the bridge must write its black box and the game must survive
        play(120, MS, true); ID3D12Fence *g; OK(dev->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&g))); q->Wait(g, 1);
        std::thread([&] { Sleep(2000); g->Signal(1); }).detach(); play(60, MS, true); idle(); int de = destroy(ctx.data());
        printf("hang: errors %d destroy %d removed 0x%lx\n", bad, de, (long)dev->GetDeviceRemovedReason()); return bad || de;
    }
    if (getenv("FGPT_REMOVE")) { // a removed device: the black box must notice at once
        play(120, MS, true); ID3D12Device5 *d5; OK(dev->QueryInterface(IID_PPV_ARGS(&d5))); d5->RemoveDevice(); Sleep(200); puts("removed"); fflush(stdout); TerminateProcess(GetCurrentProcess(), 0);
    }
    if (const char *st = getenv("FGPT_STRESS")) { // F10 at random moments with a busy GPU
        srand(atoi(st)); double t0 = now(), end = t0 + 45000; int keys = 0; ID3D12Resource *heavy = tex(DXGI_FORMAT_R16G16B16A16_FLOAT, DW, DH, false, DST);
        extraCopies = [&] { barrier(l, out, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE); for (int k = rand() % 60; k--;) l->CopyResource(heavy, out); barrier(l, out, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_UNORDERED_ACCESS); };
        size_t n0 = times.size();
        while (now() < end) {
            if (getenv("FGPT_MENU")) ins = rand() % 2; f10 = true; keys++; play(1 + rand() % 3, 6 + rand() % 12, true); f10 = false; play(1 + rand() % (rand() % 3 ? 12 : 200), 6 + rand() % 12, true);
            if (HRESULT rr = dev->GetDeviceRemovedReason()) { printf("FAIL device removed 0x%lx after %.1f s, %d keys\n", (long)rr, (now() - t0) / 1000, keys); return 1; }
        }
        idle(); int de = destroy(ctx.data()); printf("stress: %d keys, %zu shown, errors %d destroy %d\n", keys, times.size() - n0, bad, de); return bad || de;
    }
    if (argc > 4) { // speed: how much game time the layer costs
        ins = getenv("FGPT_MENU"); // the menu stays open
        ID3D12Resource *heavy = tex(DXGI_FORMAT_R16G16B16A16_FLOAT, DW, DH, false, DST); // about as busy as the real game
        if (getenv("FGPT_LOAD")) extraCopies = [&] { barrier(l, out, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE); for (int k = atoi(getenv("FGPT_LOAD")); k--;) l->CopyResource(heavy, out); barrier(l, out, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_UNORDERED_ACCESS); };
        if (getenv("FGPT_LOAD")) { // saturated GPU, like the real game
            double lm = getenv("FGPT_MS") ? atof(getenv("FGPT_MS")) : 1; play(300, lm, true); inPresent = maxPresent = 0; size_t f0 = times.size(); double t0 = now(); play(500, lm, true); double per = (now() - t0) / 500; long n = times.size() - f0;
            if (n < 2) { printf("busy GPU: game %.2f ms | shown %ld | errors %d\n", per, n, bad); destroy(ctx.data()); return bad; } // generation is off
            std::vector<double> d; double m = 0, sq = 0; for (long k = 1; k < n; k++) d.push_back(times[f0 + k] - times[f0 + k - 1]); for (double x : d) m += x / d.size(); for (double x : d) sq += (x - m) * (x - m) / d.size(); std::sort(d.begin(), d.end());
            printf("busy GPU: game %.2f ms | shown %ld | interval avg %.2f sd %.2f, 1%% %.2f 5%% %.2f 95%% %.2f 99%% %.2f | game Present %.2f max %.1f | errors %d removed 0x%lx\n", per, n, m, sqrt(sq), d[d.size() / 100], d[d.size() / 20], d[d.size() * 95 / 100], d[d.size() * 99 / 100], inPresent / 500, maxPresent, bad, (long)dev->GetDeviceRemovedReason());
            destroy(ctx.data()); return bad;
        }
        for (double ms : {MS, 10.0, 7.7, 5.0}) { play(150, ms, true); inPresent = inFence = maxPresent = 0; double t0 = now(); size_t n = play(200, ms, true);
            double sum = 0, sq = 0; size_t c = 0; for (size_t k = times.size() - n + 1; n && k < times.size(); k++, c++) { double v = times[k] - times[k - 1]; sum += v; sq += v * v; }
            printf("interval %.2f sd %.2f | ", c ? sum / c : 0, c ? sqrt(sq / c - sum / c * sum / c) : 0);
            printf("asked %.1f ms -> game %.2f ms | shown %zu | per frame: Present %.2f (max %.1f) GPU wait %.2f\n", ms, (now() - t0) / 200, n, inPresent / 200, maxPresent, inFence / 200); }
        idle(); destroy(ctx.data()); return 0;
    }
    play(getenv("FGPT_WARM") ? atoi(getenv("FGPT_WARM")) : 240, MS, true); // 4 s for the interface map to settle; warm-up: the layer must switch on by itself
    capturing = 1; play(CAPS / 2 + 4, MS, true);
    while (capturing && caps < CAPS && play(1, MS, true)) if (frame > 400) break;
    capturing = 0; size_t from = times.size();
    size_t steady = play(300, MS, true); size_t to = times.size();
    // What the desktop really shows: the layer (green marker) over the game's window.
    HDC scr = GetDC(nullptr); COLORREF mark = GetPixel(scr, 13, 13); play(30, MS, false); size_t menu = play(40, MS, false); COLORREF off = GetPixel(scr, 13, 13);
    play(120, MS, true); play(250, 1000.0 / 130, true); double f0 = now(); size_t fast = play(100, 1000.0 / 130, true); f0 = (now() - f0) / 100; printf("fast phase: %.2f ms per game frame\n", f0);
    auto press = [&] { f10 = true; play(20, MS, true); f10 = false; }; // held: must count once
    press(); size_t keyOff = play(60, MS, true); press(); size_t keyOn = play(60, MS, true); printf("F10: off %zu, on %zu\n", keyOff, keyOn);
    if (HRESULT rr = dev->GetDeviceRemovedReason()) { printf("FAIL device removed 0x%lx, captured %u\n", (long)rr, caps); return 1; }
    idle(); int de = destroy(ctx.data()); size_t gone = play(20, MS, false); int cr = create(ctx.data(), &cd); play(140, MS, true); size_t again = play(60, MS, true);
    idle(); OK(gameChain->ResizeBuffers(3, DW, DH, DXGI_FORMAT_UNKNOWN, 0)); size_t resized = play(60, MS, true);
    idle(); de |= destroy(ctx.data()); OK(dev->GetDeviceRemovedReason());

    // ---- content
    int nr = 0, ng = 0, disorder = 0, unknown = 0; double lowGen = 99, sumGen = 0, sumBlend = 0, hudSum[6] = {}, nearSum[3] = {}, lowReal = 99; int prevIdx = -1; std::string order;
    struct R { int best; double full, blend, hud[6], side[3]; }; std::vector<R> rs(caps);
    { std::vector<std::thread> th; volatile LONG next = -1; for (int k = 0; k < 12; k++) th.emplace_back([&] { LONG i; while ((i = InterlockedIncrement(&next)) < (LONG)caps) {
        uint8_t *o; OK(cap[i].buf->Map(0, nullptr, (void **)&o)); R &r = rs[i]; double bs = -1; std::vector<uint8_t> c(o, o + (size_t)pitch * DH); o = c.data(); // readback memory is slow to read
        for (int k = 0; k < (int)LOOP * 2; k++) { double v = psnr(o, pitch, ref[k], 0, 11); if (v > bs) { bs = v; r.best = k; } }
        r.full = psnr(o, pitch, ref[r.best], 0, 2);
        if (r.best % 2) {
            Img bl = ref[r.best - 1]; const Img &n = ref[(r.best + 1) % (LOOP * 2)]; for (size_t k = 0; k < bl.size(); k++) bl[k] = (bl[k] + n[k]) / 2;
            for (int k = 1; k < 6; k++) r.hud[k] = psnr(o, pitch, n, k, 1); // still interface = same as in the next real frame
            for (int k = 0; k < 3; k++) r.side[k] = psnr(o, pitch, ref[r.best], k == 2 ? 2 : 6 + k, 1, k == 2); // world next to them, true half-way frame
            r.blend = psnr(bl.data(), DW * 4, ref[r.best], 0, 2);
        }
    } }); for (auto &t : th) t.join(); }
    printf("minimap over time:"); for (R &r : rs) if (r.best % 2) printf(" %.0f", r.hud[3]); puts("");
    for (R &r : rs) {
        int best = r.best; double full = r.full;
        if (best % 2) { ng++; for (int k = 1; k < 6; k++) hudSum[k] += r.hud[k]; for (int k = 0; k < 3; k++) nearSum[k] += r.side[k]; sumGen += full; if (full < lowGen) lowGen = full; sumBlend += r.blend; }
        else { nr++; if (full < lowReal) lowReal = full; }
        // Expected: ...,2t-1,2t,2t+1,... ; the loop restarts at 0 without a generated frame.
        if (prevIdx >= 0 && best != prevIdx + 1 && !(best == 0 && prevIdx == (int)LOOP * 2 - 2)) disorder++;
        prevIdx = best; char t[16]; sprintf(t, "%d%s ", best / 2, best % 2 ? ".5" : ""); order += t;
    }
    double mean = 0, sd = 0; std::vector<double> dts; for (size_t i = from + 1; i < to; i++) dts.push_back(times[i] - times[i - 1]);
    for (double v : dts) mean += v / dts.size(); int uneven = 0; for (double v : dts) { sd += (v - mean) * (v - mean) / dts.size(); uneven += fabs(v - mean) > mean * .35; }
    printf("order: %s\n", order.c_str());
    printf("captured %u: real %d (worst %.1f dB) generated %d (avg %.2f, worst %.2f, blend %.2f) | HUD: bar %.1f text %.1f minimap %.1f character %.1f dot %.1f | world around character %.1f, around dot %.1f, behind text %.1f | out of order %d\n", caps, nr, lowReal, ng, sumGen / (ng ? ng : 1), lowGen, sumBlend / (ng ? ng : 1), hudSum[1] / ng, hudSum[2] / ng, hudSum[3] / ng, hudSum[4] / ng, hudSum[5] / ng, nearSum[0] / ng, nearSum[1] / ng, nearSum[2] / ng, disorder);
    printf("steady 300 game frames -> %zu shown | interval avg %.2f ms sd %.2f, uneven %d\n", steady, mean, sqrt(sd), uneven);
    printf("screen marker on %06lx off %06lx | shown: menu %zu fast %zu destroyed %zu recreated(60) %zu resized(60) %zu | create %d destroy %d errors %d\n", mark, off, menu, fast, gone, again, resized, cr, de, bad);
    int fail = 0;
#define CHECK(c) do { if (!(c)) { printf("FAILED: %s\n", #c); fail++; } } while (0)
    CHECK(caps == CAPS); CHECK(disorder == 0); CHECK(lowReal > 60); CHECK(ng >= 25 && sumGen > sumBlend + ng * 2); for (int k = 1; k < 6; k++) CHECK(hudSum[k] / ng > 35);
    CHECK(steady >= 560); CHECK(uneven < 30); CHECK(mark == 0x00ff00); CHECK(off != 0x00ff00); CHECK(menu == 0); CHECK(fast > 100); CHECK(f0 < 7.9); CHECK(patched == 2); CHECK(keyOff == 0); CHECK(keyOn > 105); CHECK(gone == 0);
    CHECK(again > 105); CHECK(resized > 90); CHECK(!bad && !de && !cr);
    printf("RESULT %d failed\n", fail);
    return fail;
}
