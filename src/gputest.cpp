// Usage: gputest.exe <folder with the FSR2 dlls> [flipjitter]
// Renders a panning procedural scene, upscales it through ffx_fsr2_api_x64.dll exactly as a game
// would, and compares the last frame with a supersampled reference.
#include <windows.h>
#include <d3d12.h>
#include <dxgi1_6.h>
#include <d3d12sdklayers.h>
#include <math.h>
#include <stdio.h>
#include <string>
#include <vector>
#include "fsr22.h"
#define OK(e) do { HRESULT h_ = (e); if (FAILED(h_)) { printf("FAIL %s 0x%lx\n", #e, (long)h_); return 1; } } while (0)
static const UINT RW = 640, RH = 360, DW = 960, DH = 540, FRAMES = 40;
static const float VX = 1.37f, VY = 0.61f; // pan, render pixels per frame

static void scene(float x, float y, float *c) { // x,y in render pixels
    float d = hypotf(fmodf(x + 4000, 80) - 40, fmodf(y + 4000, 80) - 40);
    float line = fabsf(fmodf(x * 0.31f + y + 4000, 14) - 7) < 0.45f ? 0.8f : 0;
    float disc = d < 22 ? 0.7f : 0.1f;
    c[0] = disc + 0.15f * sinf(x * 0.05f); c[1] = 0.25f + line * 0.6f; c[2] = 0.3f + 0.25f * sinf(y * 0.9f) * sinf(x * 0.7f);
    for (int i = 0; i < 3; i++) c[i] = c[i] < 0 ? 0 : c[i];
}
static float half(uint16_t h) {
    int e = h >> 10 & 31, m = h & 1023;
    float v = e == 0 ? ldexpf((float)m, -24) : e == 31 ? NAN : ldexpf((float)(m + 1024), e - 25);
    return h >> 15 ? -v : v;
}
static ID3D12Device *dev;
static ID3D12Resource *tex(DXGI_FORMAT f, UINT w, UINT h, bool uav, D3D12_RESOURCE_STATES st) {
    D3D12_HEAP_PROPERTIES hp = {D3D12_HEAP_TYPE_DEFAULT};
    D3D12_RESOURCE_DESC d = {D3D12_RESOURCE_DIMENSION_TEXTURE2D, 0, w, h, 1, 1, f, {1, 0}, D3D12_TEXTURE_LAYOUT_UNKNOWN,
                             uav ? D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS : D3D12_RESOURCE_FLAG_NONE};
    ID3D12Resource *r = nullptr;
    dev->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &d, st, nullptr, IID_PPV_ARGS(&r));
    return r;
}
static ID3D12Resource *buf(UINT64 n, bool up) {
    D3D12_HEAP_PROPERTIES hp = {up ? D3D12_HEAP_TYPE_UPLOAD : D3D12_HEAP_TYPE_READBACK};
    D3D12_RESOURCE_DESC d = {D3D12_RESOURCE_DIMENSION_BUFFER, 0, n, 1, 1, 1, DXGI_FORMAT_UNKNOWN, {1, 0}, D3D12_TEXTURE_LAYOUT_ROW_MAJOR, D3D12_RESOURCE_FLAG_NONE};
    ID3D12Resource *r = nullptr;
    dev->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &d, up ? D3D12_RESOURCE_STATE_GENERIC_READ : D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&r));
    return r;
}
static void barrier(ID3D12GraphicsCommandList *l, ID3D12Resource *r, D3D12_RESOURCE_STATES a, D3D12_RESOURCE_STATES b) {
    D3D12_RESOURCE_BARRIER x = {};
    x.Transition.pResource = r; x.Transition.Subresource = 0; x.Transition.StateBefore = a; x.Transition.StateAfter = b;
    l->ResourceBarrier(1, &x);
}
static void copy(ID3D12GraphicsCommandList *l, ID3D12Resource *b, UINT64 off, ID3D12Resource *t, DXGI_FORMAT f, UINT w, UINT h, UINT pitch, bool up) {
    D3D12_TEXTURE_COPY_LOCATION B = {}, T = {};
    B.pResource = b; B.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT; B.PlacedFootprint = {off, {f, w, h, 1, pitch}};
    T.pResource = t; T.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    l->CopyTextureRegion(up ? &T : &B, 0, 0, 0, up ? &B : &T, nullptr);
}
template <class F> static F fn(HMODULE m, const char *n) { return (F)GetProcAddress(m, n); }

int main(int argc, char **argv) {
    setvbuf(stdout, nullptr, _IONBF, 0);
    if (argc < 2) return 2;
    bool flip = argc > 2;
    std::string dir = std::string(argv[1]) + "/";
    ID3D12Debug *dbg = nullptr;
    bool debug = SUCCEEDED(D3D12GetDebugInterface(IID_PPV_ARGS(&dbg)));
    if (debug) dbg->EnableDebugLayer();
    IDXGIFactory4 *fac; OK(CreateDXGIFactory1(IID_PPV_ARGS(&fac)));
    IDXGIAdapter1 *ad = nullptr;
    for (UINT i = 0; fac->EnumAdapters1(i, &ad) == S_OK; i++) { DXGI_ADAPTER_DESC1 d; ad->GetDesc1(&d); if (d.VendorId == 0x1002) break; }
    OK(D3D12CreateDevice(ad, D3D_FEATURE_LEVEL_12_0, IID_PPV_ARGS(&dev)));
    ID3D12InfoQueue *iq = nullptr; if (debug) dev->QueryInterface(IID_PPV_ARGS(&iq));
    ID3D12CommandQueue *q; D3D12_COMMAND_QUEUE_DESC qd = {}; OK(dev->CreateCommandQueue(&qd, IID_PPV_ARGS(&q)));
    ID3D12CommandAllocator *al; OK(dev->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&al)));
    ID3D12GraphicsCommandList *l; OK(dev->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, al, nullptr, IID_PPV_ARGS(&l)));
    ID3D12Fence *fe; OK(dev->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fe)));
    HANDLE ev = CreateEventA(nullptr, FALSE, FALSE, nullptr);

    HMODULE mb = LoadLibraryA((dir + "ffx_fsr2_api_dx12_x64.dll").c_str()), ma = LoadLibraryA((dir + "ffx_fsr2_api_x64.dll").c_str());
    if (!ma || !mb) { puts("FAIL load dll"); return 1; }
    auto scratchSize = fn<size_t (*)()>(mb, "ffxFsr2GetScratchMemorySizeDX12");
    auto getInterface = fn<int (*)(void *, ID3D12Device *, void *, size_t)>(mb, "ffxFsr2GetInterfaceDX12");
    auto getResource = fn<Fsr2Resource *(*)(Fsr2Resource *, void *, ID3D12Resource *, const wchar_t *, uint32_t, UINT)>(mb, "ffxGetResourceDX12");
    auto create = fn<int (*)(void *, const void *)>(ma, "ffxFsr2ContextCreate");
    auto dispatch = fn<int (*)(void *, const void *)>(ma, "ffxFsr2ContextDispatch");
    auto destroy = fn<int (*)(void *)>(ma, "ffxFsr2ContextDestroy");
    auto phases = fn<int (*)(int, int)>(ma, "ffxFsr2GetJitterPhaseCount");
    auto jitter = fn<int (*)(float *, float *, int, int)>(ma, "ffxFsr2GetJitterOffset");

    std::vector<uint32_t> ctx(16536);
    std::vector<char> scratch(scratchSize());
    Fsr2CreateDesc cd = {};
    cd.flags = 1 | 1 << 3 | 1 << 5; // HDR, inverted depth, auto exposure
    cd.maxRender = {RW, RH}; cd.display = {DW, DH}; cd.device = dev;
    if (int e = getInterface(cd.callbacks, dev, scratch.data(), scratch.size())) { printf("FAIL interface 0x%x\n", e); return 1; }
    if (int e = create(ctx.data(), &cd)) { printf("FAIL create 0x%x\n", e); return 1; }

    auto SRV = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE; auto DST = D3D12_RESOURCE_STATE_COPY_DEST; auto UAV = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
    ID3D12Resource *in[3] = {tex(DXGI_FORMAT_R32G32B32A32_FLOAT, RW, RH, false, SRV), tex(DXGI_FORMAT_R32_FLOAT, RW, RH, false, SRV), tex(DXGI_FORMAT_R32G32_FLOAT, RW, RH, false, SRV)};
    DXGI_FORMAT fmt[3] = {DXGI_FORMAT_R32G32B32A32_FLOAT, DXGI_FORMAT_R32_FLOAT, DXGI_FORMAT_R32G32_FLOAT};
    UINT ch[3] = {4, 1, 2}, pitch[3]; UINT64 off[3], total = 0;
    for (int i = 0; i < 3; i++) { pitch[i] = (RW * ch[i] * 4 + 255) & ~255u; off[i] = total; total += (UINT64)pitch[i] * RH; total = (total + 511) & ~511ull; }
    ID3D12Resource *up = buf(total, true), *out = tex(DXGI_FORMAT_R16G16B16A16_FLOAT, DW, DH, true, UAV);
    UINT op = (DW * 8 + 255) & ~255u; ID3D12Resource *rb = buf((UINT64)op * DH, false);
    char *p; OK(up->Map(0, nullptr, (void **)&p));
    int n = phases(RW, DW), bad = 0; float jx = 0, jy = 0;
    for (UINT t = 0; t < FRAMES; t++) {
        jitter(&jx, &jy, t, n);
        for (UINT y = 0; y < RH; y++) for (UINT x = 0; x < RW; x++) {
            float *c = (float *)(p + off[0] + y * pitch[0]) + x * 4;
            scene(x + .5f - jx + VX * t, y + .5f - jy + VY * t, c); c[3] = 1;
            ((float *)(p + off[1] + y * pitch[1]))[x] = 0.02f;
            float *m = (float *)(p + off[2] + y * pitch[2]) + x * 2; m[0] = VX / RW; m[1] = VY / RH; // UV space, as most games
        }
        for (int i = 0; i < 3; i++) { barrier(l, in[i], SRV, DST); copy(l, up, off[i], in[i], fmt[i], RW, RH, pitch[i], true); barrier(l, in[i], DST, SRV); }
        Fsr2DispatchDesc d = {};
        d.cmd = l;
        getResource(&d.color, ctx.data(), in[0], L"color", 2, 0x1688); getResource(&d.depth, ctx.data(), in[1], L"depth", 2, 0x1688);
        getResource(&d.motion, ctx.data(), in[2], L"mv", 2, 0x1688); getResource(&d.output, ctx.data(), out, L"out", 1, 0x1688);
        d.jitter = flip ? Fsr2Vec{-jx, -jy} : Fsr2Vec{jx, jy};
        d.motionScale = {(float)RW, (float)RH}; d.render = {RW, RH}; d.frameTimeMs = 16.6f; d.preExposure = 1; d.reset = t == 0;
        d.camNear = 1000; d.camFar = 0.1f; d.fovY = 1; d.viewToMeters = 1;
        if (int e = dispatch(ctx.data(), &d)) { bad++; if (bad < 4) printf("FAIL dispatch %u 0x%x\n", t, e); }
        if (t == FRAMES - 1) { barrier(l, out, UAV, D3D12_RESOURCE_STATE_COPY_SOURCE); copy(l, rb, 0, out, DXGI_FORMAT_R16G16B16A16_FLOAT, DW, DH, op, false); }
        OK(l->Close()); ID3D12CommandList *ls[] = {l}; q->ExecuteCommandLists(1, ls);
        q->Signal(fe, t + 1); fe->SetEventOnCompletion(t + 1, ev);
        if (WaitForSingleObject(ev, 10000)) { puts("FAIL gpu timeout"); return 1; }
        OK(dev->GetDeviceRemovedReason()); OK(al->Reset()); OK(l->Reset(al, nullptr));
    }
    char *o; OK(rb->Map(0, nullptr, (void **)&o));
    double se = 0, sb = 0; int nan = 0, cnt = 0; float s = (float)RW / DW, T = FRAMES - 1;
    for (UINT y = 24; y < DH - 24; y++) for (UINT x = 24; x < DW - 24; x++) {
        float ref[3] = {}, c[3], b[3] = {};
        for (int k = 0; k < 16; k++) { scene((x + (k % 4 + .5f) / 4) * s + VX * T, (y + (k / 4 + .5f) / 4) * s + VY * T, c); for (int i = 0; i < 3; i++) ref[i] += c[i] / 16; }
        float fx = (x + .5f) * s - .5f, fy = (y + .5f) * s - .5f; int ix = (int)fx, iy = (int)fy; fx -= ix; fy -= iy; // bilinear baseline
        for (int k = 0; k < 4; k++) { float *px = (float *)(p + off[0] + (iy + k / 2) * pitch[0]) + (ix + k % 2) * 4, w = (k % 2 ? fx : 1 - fx) * (k / 2 ? fy : 1 - fy); for (int i = 0; i < 3; i++) b[i] += px[i] * w; }
        uint16_t *h = (uint16_t *)(o + y * op) + x * 4;
        for (int i = 0; i < 3; i++) { float v = half(h[i]); if (v != v) { nan++; continue; } se += (v - ref[i]) * (v - ref[i]); sb += (b[i] - ref[i]) * (b[i] - ref[i]); cnt++; }
    }
    int de = destroy(ctx.data()), msgs = 0;
    if (iq) for (UINT64 i = 0; i < iq->GetNumStoredMessages(); i++) {
        SIZE_T z = 0; iq->GetMessage(i, nullptr, &z); std::vector<char> v(z); auto *m = (D3D12_MESSAGE *)v.data(); iq->GetMessage(i, m, &z);
        if (m->Severity <= D3D12_MESSAGE_SEVERITY_ERROR && msgs++ < 5) printf("D3D12: %s\n", m->pDescription);
    }
    double psnr = -10 * log10(se / cnt), base = -10 * log10(sb / cnt);
    printf("RESULT psnr %.2f dB | bilinear %.2f dB | dispatch errors %d | NaN %d | destroy 0x%x | d3d12 errors %s%d\n", psnr, base, bad, nan, de, debug ? "" : "(no debug layer) ", msgs);
    return bad || nan || de || msgs || !(psnr > base);
}
