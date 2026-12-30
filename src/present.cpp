// Hooks Present and ExecuteCommandLists: logs timings and drives frame generation (fg.cpp).
// Active only if fsr4_bridge\observe_present.txt or frame_gen.ini exists.
#include <windows.h>
#include <d3d12.h>
#include <dxgi1_6.h>
#include <string.h>
#include "bridge.h"
#include "fg.h"

typedef HRESULT(STDMETHODCALLTYPE *PresentFn)(IDXGISwapChain *, UINT, UINT);
typedef HRESULT(STDMETHODCALLTYPE *Present1Fn)(IDXGISwapChain1 *, UINT, UINT, const DXGI_PRESENT_PARAMETERS *);
typedef void(STDMETHODCALLTYPE *ExecuteFn)(ID3D12CommandQueue *, UINT, ID3D12CommandList *const *);
static ExecuteFn execute_;
static PresentFn present_;
static Present1Fn present1_;
static SRWLOCK lock = SRWLOCK_INIT;
static volatile LONG upscales;

struct Chain {
    IDXGISwapChain *ptr; // identity only, never dereferenced later
    long presents, slow;
    LONG lastUpscales;
    LONGLONG last;
    double sum, lo, hi;
};
static Chain chains[4];

struct Queue {
    ID3D12CommandQueue *ptr; // identity only
    long calls, upscaler, beforePresent;
};
static Queue queues[8];
static int lastDirect = -1;          // last direct queue used, on any thread
static ID3D12CommandQueue *upscalerQueue;
static void *volatile upscalerList; // list the upscaler was last recorded into

static void STDMETHODCALLTYPE on_execute(ID3D12CommandQueue *q, UINT n, ID3D12CommandList *const *lists) {
    if (fg_owns(q)) return execute_(q, n, lists);
    int type = (int)q->GetDesc().Type;
    bool mineList = false, first = false, found = false;
    void *u = upscalerList;
    for (UINT i = 0; u && i < n; i++) mineList |= lists[i] == u;
    AcquireSRWLockExclusive(&lock);
    int id = 0;
    while (id < 8 && queues[id].ptr && queues[id].ptr != q) id++;
    if (id < 8) {
        first = !queues[id].ptr;
        queues[id].ptr = q;
        queues[id].calls++;
        if (mineList) { found = ++queues[id].upscaler == 1; upscalerQueue = q; upscalerList = nullptr; fg_executed(); }
        if (type == D3D12_COMMAND_LIST_TYPE_DIRECT) lastDirect = id;
    }
    ReleaseSRWLockExclusive(&lock);
    if (first) bridge_log("queue %d: type %d thread %lu\n", id, type, GetCurrentThreadId());
    if (found) bridge_log("queue %d runs the upscaler\n", id);
    execute_(q, n, lists);
}

static void describe(IDXGISwapChain *sc, int id) {
    DXGI_SWAP_CHAIN_DESC d = {};
    sc->GetDesc(&d);
    BOOL full = FALSE;
    sc->GetFullscreenState(&full, nullptr);
    ID3D12CommandQueue *q = nullptr;
    HRESULT hq = sc->GetDevice(IID_PPV_ARGS(&q));
    int type = q ? (int)q->GetDesc().Type : -1;
    if (q) q->Release();
    bridge_log("chain %d: %ux%u format %d buffers %u effect %d flags 0x%x windowed %d exclusive %d | queue 0x%lx type %d\n",
               id, d.BufferDesc.Width, d.BufferDesc.Height, d.BufferDesc.Format, d.BufferCount, d.SwapEffect, d.Flags,
               d.Windowed, full, (unsigned long)hq, type);
}

static void observe(IDXGISwapChain *sc, UINT sync, UINT flags, const char *how) {
    if (flags & DXGI_PRESENT_TEST) return;
    LARGE_INTEGER now, freq;
    QueryPerformanceCounter(&now);
    QueryPerformanceFrequency(&freq);
    AcquireSRWLockExclusive(&lock);
    int id = 0;
    while (id < 4 && chains[id].ptr && chains[id].ptr != sc) id++;
    if (id == 4) { ReleaseSRWLockExclusive(&lock); return; }
    Chain &c = chains[id];
    bool first = !c.ptr;
    c.ptr = sc;
    long n = ++c.presents;
    LONG u = upscales, du = u - c.lastUpscales;
    c.lastUpscales = u;
    double ms = c.last ? (now.QuadPart - c.last) * 1000.0 / freq.QuadPart : 0;
    c.last = now.QuadPart;
    if (lastDirect >= 0) queues[lastDirect].beforePresent++;
    // Our work is only in order if the upscaler ran on the queue used last before Present.
    ID3D12CommandQueue *q = lastDirect >= 0 && queues[lastDirect].ptr == upscalerQueue ? upscalerQueue : nullptr;
    bool report = false;
    Queue qs[8];
    Chain r = {};
    if (ms > 0) {
        c.sum += ms;
        if (!c.lo || ms < c.lo) c.lo = ms;
        if (ms > c.hi) c.hi = ms;
        if (ms > 25) c.slow++;
        if (n % 1800 == 0) { report = true; r = c; memcpy(qs, queues, sizeof qs); c.sum = c.lo = c.hi = 0; c.slow = 0; }
    }
    ReleaseSRWLockExclusive(&lock);
    if (first) describe(sc, id);
    if (n <= 8 || report) {
        IDXGISwapChain3 *s3 = nullptr;
        UINT idx = 99;
        if (SUCCEEDED(sc->QueryInterface(IID_PPV_ARGS(&s3)))) { idx = s3->GetCurrentBackBufferIndex(); s3->Release(); }
        bridge_log("chain %d %s #%ld buffer %u sync %u flags 0x%x thread %lu upscales since last %ld\n", id, how, n, idx,
                   sync, flags, GetCurrentThreadId(), du);
    }
    if (report) {
        int k = n == 1800 ? 1799 : 1800;
        bridge_log("chain %d last %d frames: avg %.2f ms (%.0f fps) min %.2f max %.2f, over 25 ms: %ld\n", id, k, r.sum / k,
                   1000 * k / r.sum, r.lo, r.hi, r.slow);
        for (int i = 0; i < 8 && qs[i].ptr; i++)
            bridge_log("  queue %d totals: calls %ld, ran the upscaler %ld, last direct before Present %ld\n", i, qs[i].calls,
                       qs[i].upscaler, qs[i].beforePresent);
    }
    fg_present(sc, q, du);
}

static HRESULT STDMETHODCALLTYPE on_present(IDXGISwapChain *sc, UINT sync, UINT flags) {
    observe(sc, sync, flags, "Present");
    HRESULT hr = present_(sc, sync, flags);
    if (!(flags & DXGI_PRESENT_TEST)) fg_limit(sc);
    return hr;
}
static HRESULT STDMETHODCALLTYPE on_present1(IDXGISwapChain1 *sc, UINT sync, UINT flags, const DXGI_PRESENT_PARAMETERS *p) {
    observe(sc, sync, flags, "Present1");
    HRESULT hr = present1_(sc, sync, flags, p);
    if (!(flags & DXGI_PRESENT_TEST)) fg_limit(sc);
    return hr;
}

static bool swap_slot(void **slot, void *fn) {
    DWORD old;
    if (!VirtualProtect(slot, sizeof(void *), PAGE_READWRITE, &old)) return false;
    InterlockedExchangePointer(slot, fn);
    VirtualProtect(slot, sizeof(void *), old, &old);
    return true;
}

extern "C" void present_upscaled(void *list) {
    InterlockedIncrement(&upscales);
    upscalerList = list;
}

extern "C" void present_start(void *device, const wchar_t *dir) {
    static bool done;
    if (done) return;
    done = true;
    wchar_t flag[MAX_PATH];
    if (wcslen(dir) + 40 > MAX_PATH) return;
    wcscpy(flag, dir);
    wcscat(flag, L"fsr4_bridge\\frame_gen.ini");
    bool gen = GetFileAttributesW(flag) != INVALID_FILE_ATTRIBUTES;
    wcscpy(flag, dir);
    wcscat(flag, L"fsr4_bridge\\observe_present.txt");
    if (!gen && GetFileAttributesW(flag) == INVALID_FILE_ATTRIBUTES) return;

    // A windowless swapchain is enough to find DXGI's method table.
    HMODULE dxgi = GetModuleHandleW(L"dxgi.dll"), pin;
    auto make = dxgi ? (HRESULT(WINAPI *)(UINT, REFIID, void **))GetProcAddress(dxgi, "CreateDXGIFactory2") : nullptr;
    IDXGIFactory2 *f = nullptr;
    ID3D12CommandQueue *q = nullptr;
    IDXGISwapChain1 *sc = nullptr;
    D3D12_COMMAND_QUEUE_DESC qd = {};
    DXGI_SWAP_CHAIN_DESC1 d = {};
    d.Width = d.Height = 16;
    d.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    d.SampleDesc.Count = 1;
    d.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    d.BufferCount = 2;
    d.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
    HRESULT hr = E_FAIL;
    if (make && SUCCEEDED(hr = make(0, IID_PPV_ARGS(&f))) &&
        SUCCEEDED(hr = ((ID3D12Device *)device)->CreateCommandQueue(&qd, IID_PPV_ARGS(&q))) &&
        SUCCEEDED(hr = f->CreateSwapChainForComposition(q, &d, nullptr, &sc))) {
        void **vt = *(void ***)sc, **qt = *(void ***)q;
        execute_ = (ExecuteFn)qt[10];
        present_ = (PresentFn)vt[8];
        present1_ = (Present1Fn)vt[22];
        // The hooks point into this dll: it must never unload.
        bool ok = GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN,
                                     (LPCWSTR)present_start, &pin) &&
                  swap_slot(&vt[8], (void *)on_present) && swap_slot(&vt[22], (void *)on_present1);
        bool okq = ok && swap_slot(&qt[10], (void *)on_execute);
        bridge_log("present observer: %s, queue observer: %s\n", ok ? "on" : "FAILED", okq ? "on" : "FAILED");
        if (gen && okq) bridge_log("frame generation: %s\n", fg_load(dir, execute_) ? "loaded" : "FAILED");
    } else
        bridge_log("present observer: not started (0x%lx)\n", (unsigned long)hr);
    if (sc) sc->Release();
    if (q) q->Release();
    if (f) f->Release();
}
