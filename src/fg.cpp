// Frame generation (AMD FSR 3.1). Active only if fsr4_bridge\frame_gen.ini exists.
// The game's swapchain is never altered: generated and real frames are shown in our own opaque layer
// above the window, by our own thread and queue. It does not use a DXGI swapchain: overlays (RivaTuner, AMD's
// statistics) hook its Present and draw into it from the wrong queue, which makes Windows remove the GPU device.
// Any failure just hides that layer.
#include <windows.h>
#include <d3d11_4.h>
#include <d3d12.h>
#include <d3dcompiler.h>
#include <dcomp.h>
#include <dxgi1_6.h>
#include <string.h>
#include "sdk/api/include/dx12/ffx_api_dx12.h"
#include "sdk/framegeneration/include/ffx_framegeneration.h"
#include "bridge.h"
#include "fsr22.h"
#include "fg.h"
#include "menu.h"
#include "presentation.h"

static const int SLOTS = 4, HOLD = 60, BUFFERS = 5;          // HOLD: frames with (or without) the upscaler before switching

template <class T> static void drop(T *&p) { if (p) p->Release(); p = nullptr; }
static double now_ms() {
    static LARGE_INTEGER f;
    LARGE_INTEGER t;
    if (!f.QuadPart) QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&t);
    return t.QuadPart * 1000.0 / f.QuadPart;
}

static PfnFfxCreateContext create_;
static PfnFfxDestroyContext destroy_;
static PfnFfxConfigure configure_;
static PfnFfxDispatch dispatch_;
static FgExecute execute_;
static bool loaded;

// The interface is found by how it moves: when the view turns, the world follows the game's motion vectors
// and the interface does not. Evidence is collected over time on 8x8 tiles; where it is strong, the
// generated frame shows the real frame's pixels, so the interface cannot wobble.
static const char SHADER[] = R"X(
#define ROOT "DescriptorTable(SRV(t0,numDescriptors=5),UAV(u0)),RootConstants(num32BitConstants=5,b0),StaticSampler(s0,filter=FILTER_MIN_MAG_MIP_LINEAR,addressU=TEXTURE_ADDRESS_CLAMP,addressV=TEXTURE_ADDRESS_CLAMP)"
Texture2D<float4> cur : register(t0); Texture2D<float4> prev : register(t1);
SamplerState lin : register(s0);
cbuffer C : register(b0) { float2 size; float2 arg; float tint; } // size of the output or of the screen
#ifdef MOTION // the game's motion vectors, valid only while its list runs, kept as screen fractions
RWTexture2D<float2> o : register(u0);
[RootSignature(ROOT)] [numthreads(8, 8, 1)] void main(uint2 p : SV_DispatchThreadID) { o[p] = cur[p].xy * arg; }
#else
float diff(float3 a, float3 b) { a = abs(a - b); return max(a.x, max(a.y, a.z)); }
Texture2D<float2> motion : register(t2); Texture2D<float2> old : register(t3); Texture2D<float4> made : register(t4);
#ifdef TILES // x: something here ignores the motion of the world; y: all of the tile does (minimap, panels)
RWTexture2D<float2> o : register(u0);
[RootSignature(ROOT)] [numthreads(8, 8, 1)] void main(uint2 t : SV_DispatchThreadID) {
    int still = 0, world = 0, odd = 0, moving = 0;
    for (uint i = 0; i < 64; i++) {
        uint2 p = t * 8 + uint2(i & 7, i >> 3);
        float2 uv = (p + 0.5) / size, m = motion.SampleLevel(lin, uv, 0);
        float len = length(m * size);
        if (any(p >= (uint2)size) || len < 0.75) continue; // no motion, nothing to learn
        moving++;
        float3 c = cur[p].rgb;
        float a = diff(c, prev[p].rgb), b = diff(c, prev.SampleLevel(lin, uv + m, 0).rgb); // stayed put / moved with the world
        if (max(a, b) < 0.08) continue;
        // The outline of a character that stays still on screen looks like interface: skip where motion breaks.
        bool edge = false;
        [unroll] for (int k = 0; k < 4; k++) {
            float2 n = motion.SampleLevel(lin, uv + (float2(k & 1, k >> 1) * 2 - 1) * 7 / size, 0);
            edge = edge || length((n - m) * size) > 0.5 + 0.2 * len;
        }
        edge = edge || length((motion.SampleLevel(lin, uv + m, 0) - m) * size) > 0.5 + 0.2 * len; // was hidden behind it
        if (edge) continue;
        if (a < 0.4 * b) still++; else if (b < 0.4 * a) world++; else odd++;
    }
    float2 e = old[t];
    float near = 0;
    int around = 0, dense = 0;
    for (int y = -1; y < 2; y++) for (int x = -1; x < 2; x++) {
        float2 v = old[max(int2(t) + int2(x, y), 0)];
        near = max(near, v.x);
        around += v.y > 0.5 && (x || y);
        dense += v.x > 0.5;
    }
    if (still >= 3 && still * 12 > world) e.x += 0.12;
    else if (odd >= 6 && odd > world && near > 0.5) e.x += 0.25; // a turning minimap: spreads inwards from its frame
    else if (around >= 5 && moving) e.x += 0.25;    // plain area enclosed by it
    else if (moving > 16 && still + world + odd >= 4) e.x -= 0.04;
    if (e.x > 0.5 && ((odd >= 4 && odd * 2 > world) || (around >= 5 && moving) || dense == 9)) e.y += 0.25;
    else if (moving > 16 && world > odd * 3) e.y -= 0.04;
    o[t] = saturate(e);
}
#else
RWTexture2D<unorm float4> o : register(u0);
bool same(int2 p) { return diff(cur[p].rgb, prev[p].rgb) < 1.5 / 255; }
bool stuck(float2 uv, float2 m) { // does any pixel read by a filtered fetch at uv stay put while the world moves?
    int2 q = int2(floor(uv * size - 0.5));
    bool r = false;
    [unroll] for (int k = 0; k < 4; k++) {
        int2 t = clamp(q + int2(k & 1, k >> 1), 0, int2(size) - 1);
        float a = diff(cur[t].rgb, prev[t].rgb);
        r = r || (a < 0.4 * diff(cur[t].rgb, prev.SampleLevel(lin, (t + 0.5) / size + m, 0).rgb) + 0.02);
    }
    return r;
}
[RootSignature(ROOT)] [numthreads(8, 8, 1)] void main(uint2 p : SV_DispatchThreadID) {
    int n = 0;
    float2 e = 0, tile = (p + 0.5) / 8 / arg, uv = (p + 0.5) / size;
    [unroll] for (int y = -1; y < 2; y++) [unroll] for (int x = -1; x < 2; x++) {
        n += same(p + int2(x, y));
        e = max(e, old.SampleLevel(lin, tile + int2(x, y) * 0.75 / arg, 0));
    }
    float3 now = cur[p].rgb, c = made[p].rgb;
    e = smoothstep(0.35, 0.65, e);
    if (same(p) && n >= 4) { c = now; e = e.x; }
    else if (e.x > 0) {
        // Interface pixels stay; the world seen between them is rebuilt half way, never from interface pixels,
        // or a ghost of the text would sit next to it.
        float2 m = motion.SampleLevel(lin, uv, 0);
        float3 w = now;
        float a = diff(now, prev[p].rgb), b = diff(now, prev.SampleLevel(lin, uv + m, 0).rgb);
        if (a > 0.1 && b < 0.5 * a) { // this pixel did move with the world
            bool h1 = stuck(uv - m / 2, m), h2 = stuck(uv + m / 2, m);
            float3 w1 = cur.SampleLevel(lin, uv - m / 2, 0).rgb, w2 = prev.SampleLevel(lin, uv + m / 2, 0).rgb;
            w = h1 && h2 ? now : h1 ? w2 : h2 ? w1 : (w1 + w2) / 2;
        }
        c = lerp(lerp(c, w, e.x), now, e.y);
    }
    o[p] = float4(c + float3(tint * e.x, 0, tint * e.y), 1);
}
#endif
#endif
)X";
enum { MOTION, TILES, COMPOSE, PASSES };
static const char *const PASS[PASSES] = {"MOTION", "TILES", "COMPOSE"};

struct Slot {
    ID3D12Resource *cur, *gen;
    ID3D12CommandAllocator *alloc;
    volatile LONG busy;   // 0 free, 1 owned by the show thread, 2 free once showFence reaches doneAt
    UINT64 doneAt, readyAt;
    bool hasGen, timed;
};
struct Job { int slot; }; // -1 = hide

// Everything that lives as long as the game's upscaler context.
static struct State {
    ID3D12Device *dev;
    Fsr2Size render, display;
    uint32_t flags;
    bool wanted;                 // an upscaler context exists
    bool ready, broken;
    HWND hwnd;
    DXGI_FORMAT format;
    ffxContext ffx;
    Slot slot[SLOTS];
    int last;                    // slot of the previous frame
    ID3D12GraphicsCommandList *list, *showList;
    ID3D12DescriptorHeap *heap, *rtvs;
    ID3D12RootSignature *root;
    ID3D12PipelineState *pso[PASSES];
    ID3D12Resource *made, *motion, *hud[2]; // raw generated frame, motion copy, interface evidence (new, old)
    int hudNow, motionUse;
    Fsr2Size motionSize;
    ID3D12QueryHeap *times;
    ID3D12Resource *timeBuf;
    ID3D12Fence *gameFence, *showFence;
    UINT64 gameValue, showValue;
    ID3D12CommandQueue *gameQueue, *showQueue;
    ID3D12CommandAllocator *showAlloc[8];
    UINT64 showAllocAt[8];
    ID3D11Device *d11;           // owns the layer's buffers, nothing else
    IPresentationManager *manager;
    IPresentationSurface *surface;
    IUnknown *content;
    struct { ID3D12Resource *tex; IPresentationBuffer *p; bool staged; } buf[BUFFERS];
    IDCompositionDevice *dcomp;
    IDCompositionTarget *target;
    IDCompositionVisual *visual;
    ID3D12Resource *boxBuf; // last step finished by the GPU, readable even after it hangs
    volatile UINT *box;
    HANDLE thread, sem, evt, showEvt, timer, gone, watch, handle;
    Job jobs[16];
    volatile LONG head, tail, quit, failed;
} S;

static SRWLOCK lock = SRWLOCK_INIT;      // guards S and every ffx call
static volatile LONG recorded, executed; // id of the last prepare recorded / submitted
static LONG lastShown = -1, nextId;
static bool active, on = true, tint, keyWas, tintWas, resetNext;
static double lastPresent, ema;
static int keyCode = VK_F10, debugKey;             // frame_gen.ini
static volatile LONG want = -1;                    // on or off, asked by the menu
static double gpuMs;
static IDXGISwapChain *gameChain;                  // the one the upscaler draws for, identity only
static int fpsReal, fpsShown;                      // show thread only
static int streak;
struct Stats { long real, gen, dropped, overlap, late, skipped; double gpu; long gpuN; };
static Stats st;



static void barrier(ID3D12GraphicsCommandList *l, ID3D12Resource *r, D3D12_RESOURCE_STATES a, D3D12_RESOURCE_STATES b) {
    D3D12_RESOURCE_BARRIER x = {};
    x.Transition.pResource = r;
    x.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    x.Transition.StateBefore = a;
    x.Transition.StateAfter = b;
    l->ResourceBarrier(1, &x);
}

static void on_message(uint32_t type, const wchar_t *m) {
    static volatile LONG n;
    if (InterlockedIncrement(&n) <= 20) bridge_log("  FG %s: %ls\n", type ? "warning" : "error", m);
}

enum { B_PREPARE, B_PREPARED, B_MOTION, B_COPIED, B_GENERATED, B_COMPOSED, B_SHOWING, B_SHOWN, B_COUNT };
static void mark(ID3D12GraphicsCommandList *l, int step, UINT id) {
    ID3D12GraphicsCommandList2 *l2 = nullptr;
    if (FAILED(l->QueryInterface(IID_PPV_ARGS(&l2)))) return;
    D3D12_WRITEBUFFERIMMEDIATE_PARAMETER p = {S.boxBuf->GetGPUVirtualAddress() + step * 4, id};
    D3D12_WRITEBUFFERIMMEDIATE_MODE m = D3D12_WRITEBUFFERIMMEDIATE_MODE_MARKER_OUT;
    l2->WriteBufferImmediate(1, &p, &m);
    l2->Release();
}
// On a hang, tells which step the GPU never finished: a step with an older number than the one before it.
static void autopsy(const char *why) {
    static bool done;
    if (done) return;
    done = true;
    bridge_log("FG BLACK BOX (%s): recorded %ld executed %ld | GPU finished: prepare start %u end %u motion %u | copy %u generate %u "
               "compose %u | show start %u end %u | game fence %llu/%llu show fence %llu/%llu | device 0x%lx\n",
               why, recorded, executed, S.box[B_PREPARE], S.box[B_PREPARED], S.box[B_MOTION], S.box[B_COPIED], S.box[B_GENERATED],
               S.box[B_COMPOSED], S.box[B_SHOWING], S.box[B_SHOWN], S.gameFence->GetCompletedValue(), S.gameValue,
               S.showFence->GetCompletedValue(), S.showValue, (unsigned long)S.dev->GetDeviceRemovedReason());
}

static void CALLBACK on_removed(void *, BOOLEAN) { autopsy("the GPU device was removed"); }

// ---------------------------------------------------------------- show thread

static bool finished(UINT64 value) { // waits until our queue has done this much
    if (S.showFence->GetCompletedValue() >= value) return true;
    S.showFence->SetEventOnCompletion(value, S.showEvt);
    if (WaitForSingleObject(S.showEvt, 1000) == WAIT_OBJECT_0) return true;
    autopsy("our queue is stuck");
    return false;
}

static void sleep_until(double t, HANDLE timer) {
    double left = t - now_ms();
    if (left <= 0) return;
    if (left > 1.2 && timer) {
        LARGE_INTEGER due;
        due.QuadPart = -(LONGLONG)((left - 0.7) * 10000);
        if (SetWaitableTimer(timer, &due, 0, nullptr, nullptr, FALSE)) WaitForSingleObject(timer, 100);
    }
    while (now_ms() < t) YieldProcessor();
}

// "85 -> 170": real and shown frames per second, kept as horizontal runs of pixels to clear. A clear cannot blend,
// so the text has a thin black outline and its soft edges fade into that.
static const int INKS = 5, RUNS = 1500; // black, then four strengths
static D3D12_RECT ink[INKS][RUNS];      // show thread only
static int inkN[INKS];
static void write_counter() {
    const int H = S.display.h / 48 < 16 ? 16 : S.display.h / 48, W = H * 8, corner = cfg.corner;
    BITMAPINFO bi = {{sizeof(BITMAPINFOHEADER), W, -H, 1, 32, BI_RGB}};
    UINT32 *px = nullptr;
    HBITMAP bmp = CreateDIBSection(nullptr, &bi, DIB_RGB_COLORS, (void **)&px, nullptr, 0);
    memset(inkN, 0, sizeof inkN);
    if (!px) return;
    int wide = counter_image(px, W, H, H * 23 / 30.f, fpsReal, fpsShown);
    const int X = corner & 1 ? S.display.w - wide - 10 : 10, Y = corner & 2 ? S.display.h - H - 8 : 8;
    auto level = [&](int x, int y) { return x < 0 || y < 0 || x >= W || y >= H ? 0 : (int)((px[y * W + x] & 255) + 32) / 64; };
    auto kind = [&](int x, int y) { // -1: the game shows through
        int v = level(x, y);
        for (int k = 0; !v && k < 9; k++) if (level(x + k % 3 - 1, y + k / 3 - 1) > 1) return 0;
        return v ? v : -1;
    };
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W;) {
            int k = kind(x, y), a = x;
            while (++x < W && kind(x, y) == k) {}
            if (k >= 0 && inkN[k] < RUNS) ink[k][inkN[k]++] = {X + a, Y + y, X + x, Y + y + 1};
        }
    DeleteObject(bmp);
}

// Copies an image into a free buffer of the layer. -1: none is free, -2: error.
static int stage(ID3D12Resource *tex) {
    int i = -1;
    for (int wait = 0; wait < 9 && i < 0; wait++) {
        if (wait) Sleep(1);
        for (int k = 0; k < BUFFERS && i < 0; k++) {
            boolean yes = FALSE;
            if (!S.buf[k].staged && SUCCEEDED(S.buf[k].p->IsAvailable(&yes)) && yes) i = k;
        }
    }
    if (i < 0) { InterlockedIncrement(&st.skipped); return -1; }
    int a = S.showValue % 8;
    if (!finished(S.showAllocAt[a])) return -2;
    if (FAILED(S.showAlloc[a]->Reset()) || FAILED(S.showList->Reset(S.showAlloc[a], nullptr))) return -2;
    ID3D12GraphicsCommandList *l = S.showList;
    ID3D12Resource *to = S.buf[i].tex;
    mark(l, B_SHOWING, (UINT)S.showValue + 1);
    barrier(l, to, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_COPY_DEST);
    l->CopyResource(to, tex); // tex is promoted from COMMON to COPY_SOURCE
    barrier(l, to, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_RENDER_TARGET);
    D3D12_CPU_DESCRIPTOR_HANDLE rtv = S.rtvs->GetCPUDescriptorHandleForHeapStart();
    rtv.ptr += i * S.dev->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
    const float green[4] = {0, 1, 0, 1};
    const int mode = cfg.counter, corner = cfg.corner, sx = corner & 1 ? S.display.w - 18 : 8, sy = corner & 2 ? S.display.h - 18 : 8;
    D3D12_RECT square = {sx, sy, sx + 10, sy + 10}; // tells the player that frame generation is on
    if (mode == COUNTER_FPS) {
        for (int k = 0; k < INKS; k++) {
            const float f = k / (255.f * (INKS - 1)), col[4] = {(COUNTER_COLOUR >> 16) * f, (COUNTER_COLOUR >> 8 & 255) * f, (COUNTER_COLOUR & 255) * f, 1};
            if (inkN[k]) l->ClearRenderTargetView(rtv, col, inkN[k], ink[k]);
        }
    } else if (mode == COUNTER_SQUARE) l->ClearRenderTargetView(rtv, green, 1, &square);
    barrier(l, to, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_COMMON);
    mark(l, B_SHOWN, (UINT)S.showValue + 1);
    if (FAILED(l->Close())) return -2;
    ID3D12CommandList *ls[] = {l};
    execute_(S.showQueue, 1, ls);
    S.showQueue->Signal(S.showFence, ++S.showValue);
    S.showAllocAt[a] = S.showValue;
    S.buf[i].staged = true;
    return i;
}

static bool flip(int i) {
    if (i < 0) return i == -1;
    S.buf[i].staged = false;
    HRESULT hr = S.surface->SetBuffer(S.buf[i].p);
    if (SUCCEEDED(hr)) hr = S.manager->Present();
    if (FAILED(hr)) bridge_log("FG present failed 0x%lx\n", (unsigned long)hr);
    return SUCCEEDED(hr);
}

// Is the next frame already finished? The game submits frames ahead of the GPU, so a queued one alone means nothing.
static bool behind() {
    if (S.head == S.tail) return false;
    int next = S.jobs[S.tail % 16].slot;
    return next < 0 || S.gameFence->GetCompletedValue() >= S.slot[next].readyAt;
}

static DWORD WINAPI show_thread(void *) {
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST);
    bool visible = false;
    double lastReal = 0, lastReady = 0, iv = 1000.0 / 60, since = 0;
    int reals = 0, shown = 0;
    auto hide = [&] {
        if (visible) { S.visual->SetContent(nullptr); S.dcomp->Commit(); }
        visible = false;
        lastReady = since = 0;
        memset(inkN, 0, sizeof inkN);
    };
    while (!S.quit) {
        // A game that stops presenting (loading, pause) must not leave an old frame on top.
        if (WaitForSingleObject(S.sem, visible ? 250 : INFINITE) == WAIT_TIMEOUT) {
            if (S.gameFence->GetCompletedValue() < S.gameValue || S.showFence->GetCompletedValue() < S.showValue) {
                Sleep(500); // a slow frame is over by now, a hung GPU is not
                if (S.gameFence->GetCompletedValue() < S.gameValue || S.showFence->GetCompletedValue() < S.showValue ||
                    S.dev->GetDeviceRemovedReason()) autopsy("no new frames");
            }
            hide();
            continue;
        }
        if (S.quit) break;
        Job j = S.jobs[S.tail % 16];
        InterlockedIncrement(&S.tail);
        if (j.slot < 0) { hide(); continue; }
        Slot &s = S.slot[j.slot];
        bool ok = !S.failed;
        if (ok && S.gameFence->GetCompletedValue() < s.readyAt) {
            S.gameFence->SetEventOnCompletion(s.readyAt, S.evt);
            ok = WaitForSingleObject(S.evt, 1000) == WAIT_OBJECT_0;
            if (!ok || S.dev->GetDeviceRemovedReason()) autopsy("a frame never finished");
        }
        double ready = now_ms();
        if (lastReady && ready - lastReady < 60) iv += (ready - lastReady - iv) * 0.1;
        lastReady = ready;
        // Both images are copied ahead: showing one is then immediate, however busy the GPU is.
        int gen = -1, real = -1;
        if (ok && s.hasGen && behind()) InterlockedIncrement(&st.late); // behind: real frame only
        else if (ok && s.hasGen) gen = stage(s.gen);
        if (ok) real = stage(s.cur);
        ok = ok && gen != -2 && real != -2 && finished(S.showValue);
        s.doneAt = S.showValue;
        InterlockedExchange(&s.busy, 2);
        if (ok && gen >= 0) {
            double t = lastReal + iv * 0.45, cap = ready + iv * 0.5;
            sleep_until(t < cap ? t : cap, S.timer);
            ok = flip(gen);
            double at = now_ms();
            shown += ok;
            if (ok && !behind()) sleep_until(at + iv * 0.5, S.timer);
        }
        if (ok) ok = flip(real);
        lastReal = now_ms();
        if (ok && real >= 0) { reals++; shown++; }
        if (!since || lastReal - since > 2000) { since = lastReal; reals = shown = 0; } // just switched on
        else if (lastReal - since >= 500) {
            fpsReal = (int)(reals * 1000 / (lastReal - since) + 0.5);
            fpsShown = (int)(shown * 1000 / (lastReal - since) + 0.5);
            since = lastReal;
            reals = shown = 0;
            if (cfg.counter == COUNTER_FPS) write_counter();
        }
        if (!ok) { InterlockedExchange(&S.failed, 1); hide(); }
        else if (!visible) { visible = SUCCEEDED(S.visual->SetContent(S.content)) && SUCCEEDED(S.dcomp->Commit()); }
    }
    hide();
    return 0;
}

static void post(int slot) {
    if (S.head - S.tail >= 15) return; // cannot happen with 4 slots, except for repeated hides
    S.jobs[S.head % 16].slot = slot;
    InterlockedIncrement(&S.head);
    ReleaseSemaphore(S.sem, 1, nullptr);
}

// ---------------------------------------------------------------- setup

static void teardown() {
    if (S.watch) UnregisterWaitEx(S.watch, INVALID_HANDLE_VALUE);
    S.watch = nullptr;
    if (S.thread) {
        InterlockedExchange(&S.quit, 1);
        ReleaseSemaphore(S.sem, 1, nullptr);
        bool stopped = WaitForSingleObject(S.thread, 3000) == WAIT_OBJECT_0;
        HANDLE e = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        bool idle = stopped;
        if (idle && S.gameFence->GetCompletedValue() < S.gameValue) {
            S.gameFence->SetEventOnCompletion(S.gameValue, e);
            idle = WaitForSingleObject(e, 2000) == WAIT_OBJECT_0;
        }
        if (idle && S.showFence->GetCompletedValue() < S.showValue) {
            S.showFence->SetEventOnCompletion(S.showValue, e);
            idle = WaitForSingleObject(e, 2000) == WAIT_OBJECT_0;
        }
        CloseHandle(e);
        if (!idle) { // leaking is safer than freeing memory the GPU may still use
            bridge_log("FG stop timed out, turned off\n");
            memset((void *)&S, 0, sizeof S);
            S.broken = true;
            return;
        }
        CloseHandle(S.thread);
    }
    if (S.ffx) destroy_(&S.ffx, nullptr);
    drop(S.visual); drop(S.target);
    if (S.dcomp) S.dcomp->Commit();
    drop(S.dcomp);
    drop(S.content); drop(S.surface);
    for (auto &b : S.buf) { drop(b.p); drop(b.tex); }
    drop(S.manager); drop(S.d11);
    for (auto &s : S.slot) { drop(s.cur); drop(s.gen); drop(s.alloc); }
    for (auto &a : S.showAlloc) drop(a);
    drop(S.list); drop(S.showList); drop(S.heap); drop(S.rtvs); drop(S.root); drop(S.made); drop(S.motion); drop(S.hud[0]); drop(S.hud[1]);
    for (auto &p : S.pso) drop(p);
    drop(S.times); drop(S.timeBuf); drop(S.boxBuf);
    drop(S.gameFence); drop(S.showFence); drop(S.showQueue);
    HANDLE hs[] = {S.sem, S.evt, S.showEvt, S.timer, S.gone, S.handle};
    for (HANDLE h : hs) if (h) CloseHandle(h);
    State keep = {};
    keep.dev = S.dev; keep.render = S.render; keep.display = S.display;
    keep.flags = S.flags; keep.wanted = S.wanted; keep.broken = S.broken;
    memcpy((void *)&S, &keep, sizeof S);
    active = false;
    streak = 0;
    lastShown = -1;
}

static HRESULT compile_shader() {
    HMODULE m = LoadLibraryExW(L"d3dcompiler_47.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    auto comp = m ? (pD3DCompile)GetProcAddress(m, "D3DCompile") : nullptr;
    if (!comp) return E_NOINTERFACE;
    HRESULT hr = S_OK;
    for (int k = 0; k < PASSES && SUCCEEDED(hr); k++) {
        ID3DBlob *code = nullptr, *err = nullptr;
        D3D_SHADER_MACRO def[] = {{PASS[k], "1"}, {nullptr, nullptr}};
        hr = comp(SHADER, sizeof SHADER - 1, nullptr, def, nullptr, "main", "cs_5_1", 0, 0, &code, &err);
        if (FAILED(hr) && err) bridge_log("FG shader %s: %s\n", PASS[k], (char *)err->GetBufferPointer());
        drop(err);
        if (SUCCEEDED(hr) && !S.root) hr = S.dev->CreateRootSignature(0, code->GetBufferPointer(), code->GetBufferSize(), IID_PPV_ARGS(&S.root));
        D3D12_COMPUTE_PIPELINE_STATE_DESC p = {};
        p.pRootSignature = S.root;
        if (code) p.CS = {code->GetBufferPointer(), code->GetBufferSize()};
        if (SUCCEEDED(hr)) hr = S.dev->CreateComputePipelineState(&p, IID_PPV_ARGS(&S.pso[k]));
        drop(code);
    }
    return hr;
}

// Descriptor tables: 2 per slot for our list, then 8 in rotation for the game's list.
static void run(ID3D12GraphicsCommandList *l, int pass, int table, ID3D12Resource *const *in, int n, ID3D12Resource *out,
                float w, float h, float a, float b, UINT gx, UINT gy) {
    UINT step = S.dev->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    D3D12_CPU_DESCRIPTOR_HANDLE c = S.heap->GetCPUDescriptorHandleForHeapStart();
    D3D12_GPU_DESCRIPTOR_HANDLE g = S.heap->GetGPUDescriptorHandleForHeapStart();
    c.ptr += table * 6 * step;
    g.ptr += table * 6 * step;
    for (int i = 0; i < 5; i++, c.ptr += step) S.dev->CreateShaderResourceView(in[i < n ? i : 0], nullptr, c);
    S.dev->CreateUnorderedAccessView(out, nullptr, nullptr, c);
    const float k[5] = {w, h, a, b, tint ? 0.5f : 0};
    l->SetDescriptorHeaps(1, &S.heap);
    l->SetComputeRootSignature(S.root);
    l->SetPipelineState(S.pso[pass]);
    l->SetComputeRootDescriptorTable(0, g);
    l->SetComputeRoot32BitConstants(1, 5, k, 0);
    l->Dispatch((gx + 7) / 8, (gy + 7) / 8, 1);
}

static HRESULT build_layer(HMODULE dc) {
    auto factory = (HRESULT(WINAPI *)(IUnknown *, REFIID, void **))GetProcAddress(dc, "CreatePresentationFactory");
    auto handle = (HRESULT(WINAPI *)(DWORD, SECURITY_ATTRIBUTES *, HANDLE *))GetProcAddress(dc, "DCompositionCreateSurfaceHandle");
    HMODULE m = LoadLibraryExW(L"d3d11.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32), x = GetModuleHandleW(L"dxgi.dll");
    auto device = m ? (PFN_D3D11_CREATE_DEVICE)GetProcAddress(m, "D3D11CreateDevice") : nullptr;
    auto dxgi = x ? (HRESULT(WINAPI *)(UINT, REFIID, void **))GetProcAddress(x, "CreateDXGIFactory2") : nullptr;
    if (!factory || !handle || !device || !dxgi) return E_NOINTERFACE; // Windows 10
    HRESULT hr;
    IDXGIFactory4 *f = nullptr;
    IDXGIAdapter *ad = nullptr;
    IPresentationFactory *pf = nullptr;
    // The layer's buffers must belong to a D3D11 device; D3D12 opens them by handle.
    if (SUCCEEDED(hr = dxgi(0, IID_PPV_ARGS(&f)))) hr = f->EnumAdapterByLuid(S.dev->GetAdapterLuid(), IID_PPV_ARGS(&ad));
    if (SUCCEEDED(hr)) hr = device(ad, D3D_DRIVER_TYPE_UNKNOWN, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT | D3D11_CREATE_DEVICE_SINGLETHREADED |
                                   D3D11_CREATE_DEVICE_PREVENT_INTERNAL_THREADING_OPTIMIZATIONS, nullptr, 0, D3D11_SDK_VERSION, &S.d11, nullptr, nullptr);
    if (SUCCEEDED(hr)) hr = factory(S.d11, IID_PresentationFactory, (void **)&pf);
    if (SUCCEEDED(hr) && !pf->IsPresentationSupported()) hr = DXGI_ERROR_UNSUPPORTED;
    if (SUCCEEDED(hr)) hr = pf->CreatePresentationManager(&S.manager);
    if (SUCCEEDED(hr)) hr = handle(3 /* COMPOSITIONOBJECT_ALL_ACCESS */, nullptr, &S.handle);
    if (SUCCEEDED(hr)) hr = S.manager->CreatePresentationSurface(S.handle, &S.surface);
    if (SUCCEEDED(hr)) hr = S.dcomp->CreateSurfaceFromHandle(S.handle, &S.content);
    drop(pf); drop(ad); drop(f);
    RECT all = {0, 0, (LONG)S.display.w, (LONG)S.display.h};
    if (SUCCEEDED(hr)) hr = S.surface->SetSourceRect(&all);
    if (SUCCEEDED(hr)) hr = S.surface->SetAlphaMode(DXGI_ALPHA_MODE_IGNORE);
    if (SUCCEEDED(hr)) hr = S.surface->SetColorSpace(DXGI_COLOR_SPACE_RGB_FULL_G22_NONE_P709);
    D3D12_DESCRIPTOR_HEAP_DESC rd = {D3D12_DESCRIPTOR_HEAP_TYPE_RTV, BUFFERS, D3D12_DESCRIPTOR_HEAP_FLAG_NONE, 0};
    if (SUCCEEDED(hr)) hr = S.dev->CreateDescriptorHeap(&rd, IID_PPV_ARGS(&S.rtvs));
    if (FAILED(hr)) return hr;
    D3D11_TEXTURE2D_DESC t = {};
    t.Width = S.display.w; t.Height = S.display.h;
    t.MipLevels = t.ArraySize = t.SampleDesc.Count = 1;
    t.Format = S.format;
    t.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
    t.MiscFlags = D3D11_RESOURCE_MISC_SHARED | D3D11_RESOURCE_MISC_SHARED_NTHANDLE;
    D3D12_CPU_DESCRIPTOR_HANDLE h = S.rtvs->GetCPUDescriptorHandleForHeapStart();
    for (auto &b : S.buf) {
        ID3D11Texture2D *tex = nullptr;
        IDXGIResource1 *r = nullptr;
        HANDLE shared = nullptr;
        hr = S.d11->CreateTexture2D(&t, nullptr, &tex);
        if (SUCCEEDED(hr)) hr = S.manager->AddBufferFromResource(tex, &b.p);
        if (SUCCEEDED(hr)) hr = tex->QueryInterface(IID_PPV_ARGS(&r));
        if (SUCCEEDED(hr)) hr = r->CreateSharedHandle(nullptr, GENERIC_ALL, nullptr, &shared);
        if (SUCCEEDED(hr)) hr = S.dev->OpenSharedHandle(shared, IID_PPV_ARGS(&b.tex));
        if (shared) CloseHandle(shared);
        drop(r); drop(tex);
        if (FAILED(hr)) return hr;
        S.dev->CreateRenderTargetView(b.tex, nullptr, h);
        h.ptr += S.dev->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
    }
    return hr;
}

#define TRY(e) do { if (FAILED(hr = (e))) { bridge_log("FG setup: %s -> 0x%lx\n", #e, (unsigned long)hr); return false; } } while (0)
static bool build(const DXGI_SWAP_CHAIN_DESC &d) {
    HRESULT hr;
    S.format = d.BufferDesc.Format;
    S.hwnd = d.OutputWindow;
    ffxCreateBackendDX12Desc be = {};
    be.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_BACKEND_DX12;
    be.device = S.dev;
    ffxCreateContextDescFrameGeneration c = {};
    c.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_FRAMEGENERATION;
    c.header.pNext = &be.header;
    c.flags = S.flags & 0x1e; // bits 1-4 mean the same as in FSR2
    c.displaySize = {S.display.w, S.display.h};
    c.maxRenderSize = {S.render.w, S.render.h};
    c.backBufferFormat = ffxApiGetSurfaceFormatDX12(S.format);
    ffxReturnCode_t r = create_(&S.ffx, &c.header, nullptr);
    if (r) { bridge_log("FG setup: context -> %u\n", r); return false; }
    ffxConfigureDescGlobalDebug dbg = {};
    dbg.header.type = FFX_API_CONFIGURE_DESC_TYPE_GLOBALDEBUG;
    dbg.debugLevel = FFX_API_CONFIGURE_GLOBALDEBUG_LEVEL_WARNINGS;
    dbg.fpMessage = on_message;
    configure_(&S.ffx, &dbg.header);
    TRY(compile_shader());

    D3D12_HEAP_PROPERTIES hp = {};
    hp.Type = D3D12_HEAP_TYPE_DEFAULT;
    D3D12_RESOURCE_DESC t = {};
    t.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    t.Width = S.display.w; t.Height = S.display.h;
    t.DepthOrArraySize = t.MipLevels = 1;
    t.Format = S.format;
    t.SampleDesc.Count = 1;
    // Read by our queue while the game's queue reads it too.
    t.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS | D3D12_RESOURCE_FLAG_ALLOW_SIMULTANEOUS_ACCESS;
    for (auto &s : S.slot) {
        TRY(S.dev->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &t, D3D12_RESOURCE_STATE_COMMON, nullptr, IID_PPV_ARGS(&s.cur)));
        TRY(S.dev->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &t, D3D12_RESOURCE_STATE_COMMON, nullptr, IID_PPV_ARGS(&s.gen)));
        TRY(S.dev->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&s.alloc)));
    }
    t.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
    const auto RW = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
    TRY(S.dev->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &t, RW, nullptr, IID_PPV_ARGS(&S.made)));
    t.Width = S.render.w; t.Height = S.render.h; t.Format = DXGI_FORMAT_R16G16_FLOAT;
    TRY(S.dev->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &t, RW, nullptr, IID_PPV_ARGS(&S.motion)));
    t.Width = (S.display.w + 7) / 8; t.Height = (S.display.h + 7) / 8; t.Format = DXGI_FORMAT_R16G16_FLOAT;
    for (auto &x : S.hud) TRY(S.dev->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &t, RW, nullptr, IID_PPV_ARGS(&x)));
    D3D12_DESCRIPTOR_HEAP_DESC hd = {D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, (SLOTS * 2 + 8) * 6, D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE, 0};
    TRY(S.dev->CreateDescriptorHeap(&hd, IID_PPV_ARGS(&S.heap)));
    D3D12_QUERY_HEAP_DESC qh = {D3D12_QUERY_HEAP_TYPE_TIMESTAMP, SLOTS * 2, 0};
    TRY(S.dev->CreateQueryHeap(&qh, IID_PPV_ARGS(&S.times)));
    hp.Type = D3D12_HEAP_TYPE_READBACK;
    D3D12_RESOURCE_DESC b = {};
    b.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    b.Width = SLOTS * 16;
    b.Height = b.DepthOrArraySize = b.MipLevels = 1;
    b.SampleDesc.Count = 1;
    b.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    TRY(S.dev->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &b, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&S.timeBuf)));
    TRY(S.dev->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &b, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&S.boxBuf)));
    TRY(S.boxBuf->Map(0, nullptr, (void **)&S.box));
    for (auto &a : S.showAlloc) TRY(S.dev->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&a)));
    TRY(S.dev->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, S.slot[0].alloc, nullptr, IID_PPV_ARGS(&S.list)));
    TRY(S.dev->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, S.showAlloc[0], nullptr, IID_PPV_ARGS(&S.showList)));
    S.list->Close();
    S.showList->Close();
    TRY(S.dev->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&S.gameFence)));
    TRY(S.dev->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&S.showFence)));
    D3D12_COMMAND_QUEUE_DESC qd = {};
    TRY(S.dev->CreateCommandQueue(&qd, IID_PPV_ARGS(&S.showQueue)));

    HMODULE dc = LoadLibraryExW(L"dcomp.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    auto mk = dc ? (HRESULT(WINAPI *)(IDXGIDevice *, REFIID, void **))GetProcAddress(dc, "DCompositionCreateDevice") : nullptr;
    TRY(mk ? mk(nullptr, IID_PPV_ARGS(&S.dcomp)) : E_NOINTERFACE);
    TRY(S.dcomp->CreateTargetForHwnd(S.hwnd, TRUE, &S.target));
    TRY(S.dcomp->CreateVisual(&S.visual));
    TRY(S.target->SetRoot(S.visual));
    TRY(S.dcomp->Commit());

    TRY(build_layer(dc));

    S.gone = CreateEventW(nullptr, FALSE, FALSE, nullptr); // a removed device completes every fence value
    if (S.gone && SUCCEEDED(S.gameFence->SetEventOnCompletion(UINT64_MAX, S.gone)))
        RegisterWaitForSingleObject(&S.watch, S.gone, on_removed, nullptr, INFINITE, WT_EXECUTEONLYONCE);
    S.sem = CreateSemaphoreW(nullptr, 0, 64, nullptr);
    S.evt = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    S.showEvt = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    S.timer = CreateWaitableTimerExW(nullptr, nullptr, 2 /* high resolution */, TIMER_ALL_ACCESS);
    if (!S.sem || !S.evt || !S.showEvt || !(S.thread = CreateThread(nullptr, 0, show_thread, nullptr, 0, nullptr))) return false;
    bridge_log("FG ready %ux%u -> %ux%u format %d\n", S.render.w, S.render.h, S.display.w, S.display.h, S.format);
    return true;
}

// ---------------------------------------------------------------- calls from the bridge and the hooks

extern "C" bool fg_load(const wchar_t *dir, FgExecute execute) {
    wchar_t p[MAX_PATH];
    if (wcslen(dir) + 60 > MAX_PATH) return false;
    wcscpy(p, dir);
    wcscat(p, L"fsr4_bridge\\amd_fidelityfx_framegeneration_dx12.dll");
    HMODULE m = LoadLibraryW(p);
    if (!m) { bridge_log("FG dll not loaded (error %lu)\n", GetLastError()); return false; }
    create_ = (PfnFfxCreateContext)GetProcAddress(m, "ffxCreateContext");
    destroy_ = (PfnFfxDestroyContext)GetProcAddress(m, "ffxDestroyContext");
    configure_ = (PfnFfxConfigure)GetProcAddress(m, "ffxConfigure");
    dispatch_ = (PfnFfxDispatch)GetProcAddress(m, "ffxDispatch");
    execute_ = execute;
    wcscpy(p, dir);
    wcscat(p, L"fsr4_bridge\\frame_gen.ini");
    wchar_t k[16];
    GetPrivateProfileStringW(L"frame_gen", L"tasto", L"F10", k, 16, p);
    if (int v = menu_key(k)) keyCode = v;
    else bridge_log("frame_gen.ini: key \"%ls\" not valid, using F10\n", k);
    debugKey = GetPrivateProfileIntW(L"frame_gen", L"prova_hud", 0, p) != 0;
    bridge_log("frame_gen.ini: key 0x%x\n", keyCode);
    on = cfg.fg;
    menu_start();
    return loaded = create_ && destroy_ && configure_ && dispatch_;
}

extern "C" void fg_context(const Fsr2CreateDesc *d) { // null: the game destroyed its upscaler
    if (!loaded) return;
    AcquireSRWLockExclusive(&lock);
    S.wanted = false;
    teardown();
    if (d) {
        S.dev = (ID3D12Device *)d->device;
        S.render = d->maxRender;
        S.display = d->display;
        S.flags = d->flags;
        S.wanted = true;
    }
    ReleaseSRWLockExclusive(&lock);
}

extern "C" void fg_prepare(const Fsr2DispatchDesc *d) { // recorded right after the upscaler, in the game's list
    if (!loaded) return;
    AcquireSRWLockExclusive(&lock);
    if (d->reset) resetNext = true;
    if (active && S.ready) {
        LONG id = ++nextId;
        ffxConfigureDescFrameGeneration g = {};
        g.header.type = FFX_API_CONFIGURE_DESC_TYPE_FRAMEGENERATION;
        g.frameGenerationEnabled = true;
        g.flags = FFX_FRAMEGENERATION_FLAG_NO_SWAPCHAIN_CONTEXT_NOTIFY;
        g.generationRect = {0, 0, (int)S.display.w, (int)S.display.h};
        g.frameID = id;
        ffxDispatchDescFrameGenerationPrepareV2 p = {};
        p.header.type = FFX_API_DISPATCH_DESC_TYPE_FRAMEGENERATION_PREPARE_V2;
        p.frameID = id;
        p.commandList = d->cmd;
        p.renderSize = {d->render.w, d->render.h};
        p.jitterOffset = {d->jitter.x, d->jitter.y};
        p.motionVectorScale = {d->motionScale.x, d->motionScale.y};
        p.frameTimeDelta = d->frameTimeMs;
        p.reset = d->reset;
        p.cameraNear = d->camNear;
        p.cameraFar = d->camFar;
        p.cameraFovAngleVertical = d->fovY;
        p.viewSpaceToMetersFactor = d->viewToMeters > 0 ? d->viewToMeters : 1;
        p.depth = ffxApiGetResourceDX12((ID3D12Resource *)d->depth.resource, FFX_API_RESOURCE_STATE_COMPUTE_READ);
        p.motionVectors = ffxApiGetResourceDX12((ID3D12Resource *)d->motion.resource, FFX_API_RESOURCE_STATE_COMPUTE_READ);
        // FSR2 never receives the camera pose: a fixed one, motion comes from the motion vectors.
        p.cameraUp[1] = p.cameraRight[0] = p.cameraForward[2] = 1;
        mark((ID3D12GraphicsCommandList *)d->cmd, B_PREPARE, id);
        ffxReturnCode_t a = configure_(&S.ffx, &g.header), b = a ? a : dispatch_(&S.ffx, &p.header);
        if (b) { bridge_log("FG prepare failed %u (configure %u), turned off\n", b, a); S.broken = true; active = false; }
        ID3D12Resource *mv = (ID3D12Resource *)d->motion.resource;
        if (!b) {
            mark((ID3D12GraphicsCommandList *)d->cmd, B_PREPARED, id);
            // shortcut: assumes render-size vectors at full resolution of S.render, as RDR2 sends them.
            run((ID3D12GraphicsCommandList *)d->cmd, MOTION, SLOTS * 2 + S.motionUse++ % 8, &mv, 1, S.motion, 0, 0,
                d->motionScale.x / d->render.w, d->motionScale.y / d->render.h, d->render.w, d->render.h);
            mark((ID3D12GraphicsCommandList *)d->cmd, B_MOTION, id);
            S.motionSize = d->render;
        }
        InterlockedExchange(&recorded, id);
    }
    ReleaseSRWLockExclusive(&lock);
}

extern "C" bool fg_owns(ID3D12CommandQueue *q) { return q == S.showQueue; }
extern "C" void fg_executed(void) { InterlockedExchange(&executed, recorded); }

static bool generate(IDXGISwapChain *sc, ID3D12CommandQueue *q, LONG id) {
    int i = (S.last + 1) % SLOTS;
    Slot &s = S.slot[i];
    if (s.busy == 1 || (s.busy == 2 && S.showFence->GetCompletedValue() < s.doneAt) || S.gameFence->GetCompletedValue() < s.readyAt) {
        st.dropped++;
        return true;
    }
    if (s.timed) {
        UINT64 *t, freq = 0;
        D3D12_RANGE rg = {(SIZE_T)i * 16, (SIZE_T)i * 16 + 16}, none = {};
        if (SUCCEEDED(q->GetTimestampFrequency(&freq)) && SUCCEEDED(S.timeBuf->Map(0, &rg, (void **)&t))) {
            double ms = (t[i * 2 + 1] - t[i * 2]) * 1000.0 / freq;
            st.gpu += ms;
            gpuMs += (ms - gpuMs) * 0.05;
            st.gpuN++;
            S.timeBuf->Unmap(0, &none);
        }
    }
    bool cont = lastShown == id - 1 && !resetNext; // the previous frame is in S.last
    resetNext = false;
    ID3D12Resource *back = nullptr;
    IDXGISwapChain3 *s3 = nullptr;
    if (FAILED(sc->QueryInterface(IID_PPV_ARGS(&s3)))) return false;
    HRESULT hr = s3->GetBuffer(s3->GetCurrentBackBufferIndex(), IID_PPV_ARGS(&back));
    s3->Release();
    if (FAILED(hr)) return false;
    ID3D12GraphicsCommandList *l = S.list;
    if (FAILED(s.alloc->Reset()) || FAILED(l->Reset(s.alloc, nullptr))) { back->Release(); return false; }
    const auto COMMON = D3D12_RESOURCE_STATE_COMMON, SRV = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE,
               UAV = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
    l->EndQuery(S.times, D3D12_QUERY_TYPE_TIMESTAMP, i * 2);
    barrier(l, back, D3D12_RESOURCE_STATE_PRESENT, D3D12_RESOURCE_STATE_COPY_SOURCE);
    barrier(l, s.cur, COMMON, D3D12_RESOURCE_STATE_COPY_DEST);
    l->CopyResource(s.cur, back);
    barrier(l, back, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_PRESENT);
    barrier(l, s.cur, D3D12_RESOURCE_STATE_COPY_DEST, SRV);
    barrier(l, s.gen, COMMON, UAV);
    mark(l, B_COPIED, id);
    ffxDispatchDescFrameGeneration g = {};
    g.header.type = FFX_API_DISPATCH_DESC_TYPE_FRAMEGENERATION;
    g.commandList = l;
    g.presentColor = ffxApiGetResourceDX12(s.cur, FFX_API_RESOURCE_STATE_COMPUTE_READ);
    g.outputs[0] = ffxApiGetResourceDX12(S.made, FFX_API_RESOURCE_STATE_UNORDERED_ACCESS);
    g.numGeneratedFrames = 1;
    g.reset = !cont;
    g.minMaxLuminance[1] = 200;
    g.generationRect = {0, 0, (int)S.display.w, (int)S.display.h};
    g.frameID = id;
    ffxReturnCode_t r = dispatch_(&S.ffx, &g.header);
    mark(l, B_GENERATED, id);
    if (!r && cont) {
        ID3D12Resource *prev = S.slot[S.last].cur, *now = S.hud[S.hudNow], *old = S.hud[S.hudNow ^ 1];
        float w = S.display.w, h = S.display.h;
        UINT tw = (S.display.w + 7) / 8, th = (S.display.h + 7) / 8;
        barrier(l, S.made, UAV, SRV);
        barrier(l, old, UAV, SRV);
        barrier(l, S.motion, UAV, SRV);
        if (S.motionSize.w == S.render.w && S.motionSize.h == S.render.h) {
            ID3D12Resource *in[] = {s.cur, prev, S.motion, old};
            run(l, TILES, i * 2, in, 4, now, w, h, 0, 0, tw, th);
            S.hudNow ^= 1;
        }
        barrier(l, old, SRV, UAV);
        // The newest evidence is always the one not about to be written.
        ID3D12Resource *mask = S.hud[S.hudNow ^ 1];
        barrier(l, mask, UAV, SRV);
        ID3D12Resource *in[] = {s.cur, prev, S.motion, mask, S.made};
        run(l, COMPOSE, i * 2 + 1, in, 5, s.gen, w, h, tw, th, S.display.w, S.display.h);
        barrier(l, mask, SRV, UAV);
        barrier(l, S.motion, SRV, UAV);
        barrier(l, S.made, SRV, UAV);
    }
    mark(l, B_COMPOSED, id);
    barrier(l, s.gen, UAV, COMMON);
    barrier(l, s.cur, SRV, COMMON);
    l->EndQuery(S.times, D3D12_QUERY_TYPE_TIMESTAMP, i * 2 + 1);
    l->ResolveQueryData(S.times, D3D12_QUERY_TYPE_TIMESTAMP, i * 2, 2, S.timeBuf, i * 16);
    hr = l->Close();
    if (r || FAILED(hr)) { bridge_log("FG generate failed %u 0x%lx\n", r, (unsigned long)hr); back->Release(); return false; }
    ID3D12CommandList *ls[] = {l};
    execute_(q, 1, ls);
    q->Signal(S.gameFence, ++S.gameValue);
    back->Release(); // the swapchain keeps it alive; ResizeBuffers needs our reference gone
    s.readyAt = S.gameValue;
    s.hasGen = cont;
    s.timed = true;
    InterlockedExchange(&s.busy, 1);
    S.last = i;
    lastShown = id;
    st.real++;
    st.gen += cont;
    post(i);
    return true;
}

extern "C" FgStatus fg_status(void) { // for the menu, any thread
    LONG w = want;
    bool gen = active && fpsShown;
    return {w >= 0 ? w != 0 : on, S.broken || !loaded, gen ? fpsReal : ema > 0 ? (int)(1000 / ema + 0.5) : 0, gen ? fpsShown : 0, gpuMs};
}
extern "C" void fg_set(bool yes) { InterlockedExchange(&want, yes); }

// Holds the game back when it makes more frames than the display can show. After Present, so that the wait comes
// before the game reads the mouse for its next frame, not between that and the screen as VSync would.
extern "C" void fg_limit(IDXGISwapChain *sc) {
    static HANDLE timer = CreateWaitableTimerExW(nullptr, nullptr, 2 /* high resolution */, TIMER_ALL_ACCESS);
    static double due;
    const int hz = displayHz;
    if (!loaded || !cfg.limit || !hz || sc != gameChain) { due = 0; return; }
    // Half the display's rate when each frame becomes two, but a slow display must not make the game feel slow.
    double fps = active ? hz / 2.0 : hz, now = now_ms();
    if (fps < 60 && hz >= 60) fps = 60;
    double period = 1000 / (fps * 0.995); // just below: above it images pile up
    due += period;
    if (due < now || due > now + period) due = now; // late: a slow frame is not made up for
    else sleep_until(due, timer);
}

// Called on every game Present, before the original. q: the queue that ran the upscaler, null if unknown.
extern "C" void fg_present(IDXGISwapChain *sc, ID3D12CommandQueue *q, int upscaled) {
    if (!loaded) return;
    if (upscaled) gameChain = sc;
    double t = now_ms(), dt = t - lastPresent;
    lastPresent = t;
    if (dt < 100) ema += (dt - ema) * 0.05;
    AcquireSRWLockExclusive(&lock);
    if (S.wanted && !S.broken) {
        DXGI_SWAP_CHAIN_DESC d = {};
        sc->GetDesc(&d);
        bool fits = d.BufferDesc.Width == S.display.w && d.BufferDesc.Height == S.display.h && d.Windowed &&
                    (d.BufferDesc.Format == DXGI_FORMAT_B8G8R8A8_UNORM || d.BufferDesc.Format == DXGI_FORMAT_R8G8B8A8_UNORM);
        if (S.ready && (!fits || d.OutputWindow != S.hwnd || d.BufferDesc.Format != S.format)) teardown();
        if (!S.ready && fits) {
            S.ready = build(d);
            if (!S.ready) { S.broken = true; teardown(); bridge_log("FG turned off\n"); }
        }
        if (S.failed && S.ready) { S.broken = true; bridge_log("FG show thread failed, turned off\n"); teardown(); }
    }
    if (S.ready) {
        bool key = (GetAsyncKeyState(keyCode) & 0x8000) && GetForegroundWindow() == S.hwnd;
        LONG w = InterlockedExchange(&want, -1);
        bool pressed = (key && !keyWas) || (w >= 0 && w != on);
        if (pressed) { on = !on; bridge_log("FG key: %s\n", on ? "on" : "off"); }
        keyWas = key;
        bool look = debugKey && (GetAsyncKeyState(VK_F11) & 0x8000) && GetForegroundWindow() == S.hwnd; // paints what is taken for interface
        if (look && !tintWas) tint = !tint;
        tintWas = look;
        bool should = on && upscaled == 1 && q;
        streak = should == active ? 0 : streak + 1;
        bool was = active;
        if (streak >= HOLD || (pressed && should) || (active && (!on || !q))) { active = should; streak = 0; }
        if (was != active) {
            bridge_log("FG %s at %.1f ms\n", active ? "start" : "stop", ema);
            if (!active) post(-1);
            else { lastShown = nextId; resetNext = true; } // nothing prepared before now may be used
        }
        if (active && upscaled == 1) {
            LONG rec = recorded, exe = executed;
            if (rec == exe && exe > lastShown && exe == nextId && nextId) {
                if (!generate(sc, q, exe)) { S.broken = true; active = false; post(-1); }
            } else if (was) st.overlap++;
        }
    }
    static int n;
    if (S.ready && ++n % 900 == 0) {
        bridge_log("FG totals: real %ld generated %ld dropped %ld overlap %ld late %ld skipped %ld | gpu %.2f ms | game %.1f ms\n", st.real,
                   st.gen, st.dropped, st.overlap, st.late, st.skipped, st.gpuN ? st.gpu / st.gpuN : 0, ema);
        st = {};
    }
    ReleaseSRWLockExclusive(&lock);
}
