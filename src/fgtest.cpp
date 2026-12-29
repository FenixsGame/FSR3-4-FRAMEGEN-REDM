// Usage: fgtest.exe <amd_fidelityfx_framegeneration_dx12.dll> [version]
// Feeds panning frames to AMD frame generation with no swapchain and compares the generated frame
// with the true half-way frame. A static "HUD" bar measures the damage done to the interface.
#include <windows.h>
#include <d3d12.h>
#include <dxgi1_6.h>
#include <d3d12sdklayers.h>
#include <math.h>
#include <stdio.h>
#include <string>
#include <vector>
#include "sdk/api/include/dx12/ffx_api_dx12.h"
#include "sdk/framegeneration/include/ffx_framegeneration.h"
#define OK(e) do { HRESULT h_ = (e); if (FAILED(h_)) { printf("FAIL %s 0x%lx\n", #e, (long)h_); return 1; } } while (0)
static const UINT RW = 640, RH = 360, DW = 960, DH = 540, FRAMES = 24;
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


static bool hud(UINT x, UINT y) { return x >= 60 && x < 300 && y >= 440 && y < 500; }
static void pixel(UINT x, UINT y, float T, float *c) { // one display pixel, 2x2 supersampled
    if (hud(x, y)) { c[0] = c[1] = c[2] = ((x / 6 + y / 10) & 1) ? 0.95f : 0.05f; return; }
    float s = (float)RW / DW, t[3]; c[0] = c[1] = c[2] = 0;
    for (int k = 0; k < 4; k++) { scene((x + .25f + .5f * (k % 2)) * s + VX * T, (y + .25f + .5f * (k / 2)) * s + VY * T, t); for (int i = 0; i < 3; i++) c[i] += (t[i] > 1 ? 1 : t[i]) / 4; }
}
static void msg(uint32_t t, const wchar_t *m) { static int n; if (n++ < 10) printf("AMD msg%u %ls\n", t, m); }
int main(int argc, char **argv) {
    setvbuf(stdout, nullptr, _IONBF, 0);
    if (argc < 2) return 2;
    IDXGIFactory4 *fac; OK(CreateDXGIFactory1(IID_PPV_ARGS(&fac)));
    IDXGIAdapter1 *ad = nullptr;
    for (UINT i = 0; fac->EnumAdapters1(i, &ad) == S_OK; i++) { DXGI_ADAPTER_DESC1 d; ad->GetDesc1(&d); if (d.VendorId == 0x1002) break; }
    OK(D3D12CreateDevice(ad, D3D_FEATURE_LEVEL_12_0, IID_PPV_ARGS(&dev)));
    ID3D12CommandQueue *q; D3D12_COMMAND_QUEUE_DESC qd = {}; OK(dev->CreateCommandQueue(&qd, IID_PPV_ARGS(&q)));
    ID3D12CommandAllocator *al; OK(dev->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&al)));
    ID3D12GraphicsCommandList *l; OK(dev->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, al, nullptr, IID_PPV_ARGS(&l)));
    ID3D12Fence *fe; OK(dev->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fe)));
    HANDLE ev = CreateEventA(nullptr, FALSE, FALSE, nullptr);
    ID3D12QueryHeap *qh; D3D12_QUERY_HEAP_DESC qhd = {D3D12_QUERY_HEAP_TYPE_TIMESTAMP, 2, 0}; OK(dev->CreateQueryHeap(&qhd, IID_PPV_ARGS(&qh)));
    ID3D12Resource *tb = buf(16, false); UINT64 freq; q->GetTimestampFrequency(&freq);

    HMODULE m = LoadLibraryA(argv[1]); if (!m) { puts("FAIL load"); return 1; }
    auto Q = fn<PfnFfxQuery>(m, "ffxQuery"); auto C = fn<PfnFfxCreateContext>(m, "ffxCreateContext");
    auto X = fn<PfnFfxDispatch>(m, "ffxDispatch"); auto G = fn<PfnFfxConfigure>(m, "ffxConfigure"); auto D = fn<PfnFfxDestroyContext>(m, "ffxDestroyContext");
    uint64_t n = 16, ids[16]; const char *nm[16]; ffxQueryDescGetVersions v = {};
    v.header.type = FFX_API_QUERY_DESC_TYPE_GET_VERSIONS; v.createDescType = FFX_API_CREATE_CONTEXT_DESC_TYPE_FRAMEGENERATION; v.device = dev; v.outputCount = &n; v.versionIds = ids; v.versionNames = nm;
    printf("query %u:", Q(nullptr, &v.header)); ffxOverrideVersion ov = {};
    for (uint64_t i = 0; i < n; i++) { printf(" %s", nm[i]); if (argc > 2 && !strcmp(nm[i], argv[2])) { ov.header.type = FFX_API_DESC_TYPE_OVERRIDE_VERSION; ov.versionId = ids[i]; } } puts("");
    ffxCreateBackendDX12Desc be = {}; be.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_BACKEND_DX12; be.device = dev; if (ov.versionId) be.header.pNext = &ov.header;
    ffxCreateContextDescFrameGeneration cd = {}; cd.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_FRAMEGENERATION; cd.header.pNext = &be.header;
    cd.flags = FFX_FRAMEGENERATION_ENABLE_DEPTH_INVERTED; cd.displaySize = {DW, DH}; cd.maxRenderSize = {RW, RH}; cd.backBufferFormat = FFX_API_SURFACE_FORMAT_R8G8B8A8_UNORM;
    ffxContext ctx = nullptr; ffxReturnCode_t r = C(&ctx, &cd.header, nullptr); if (r) { printf("FAIL create %u\n", r); return 1; }
    ffxQueryGetProviderVersion pv = {}; pv.header.type = FFX_API_QUERY_DESC_TYPE_GET_PROVIDER_VERSION; Q(&ctx, &pv.header); printf("provider %s\n", pv.versionName ? pv.versionName : "?");

    auto SRV = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE; auto DST = D3D12_RESOURCE_STATE_COPY_DEST; auto UAV = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
    DXGI_FORMAT fmt[3] = {DXGI_FORMAT_R8G8B8A8_UNORM, DXGI_FORMAT_R32_FLOAT, DXGI_FORMAT_R32G32_FLOAT};
    UINT W[3] = {DW, RW, RW}, H[3] = {DH, RH, RH}, bpp[3] = {4, 4, 8}, pitch[3]; UINT64 off[3], total = 0; ID3D12Resource *in[3];
    for (int i = 0; i < 3; i++) { in[i] = tex(fmt[i], W[i], H[i], false, SRV); pitch[i] = (W[i] * bpp[i] + 255) & ~255u; off[i] = total; total = (total + (UINT64)pitch[i] * H[i] + 511) & ~511ull; }
    ID3D12Resource *up = buf(total, true), *out = tex(fmt[0], DW, DH, true, UAV), *rb = buf((UINT64)pitch[0] * DH, false);
    char *p; OK(up->Map(0, nullptr, (void **)&p)); int bad = 0; double gpu = 0;
    for (UINT t = 0; t < FRAMES; t++) {
        for (UINT y = 0; y < DH; y++) for (UINT x = 0; x < DW; x++) { float c[3]; pixel(x, y, (float)t, c); uint8_t *o = (uint8_t *)p + off[0] + y * pitch[0] + x * 4; for (int i = 0; i < 3; i++) o[i] = (uint8_t)(c[i] * 255 + .5f); o[3] = 255; }
        for (UINT y = 0; y < RH; y++) for (UINT x = 0; x < RW; x++) { ((float *)(p + off[1] + y * pitch[1]))[x] = 0.02f; float *mv = (float *)(p + off[2] + y * pitch[2]) + x * 2; mv[0] = VX; mv[1] = VY; }
        for (int i = 0; i < 3; i++) { barrier(l, in[i], SRV, DST); copy(l, up, off[i], in[i], fmt[i], W[i], H[i], pitch[i], true); barrier(l, in[i], DST, SRV); }
        ffxConfigureDescFrameGeneration g = {}; g.header.type = FFX_API_CONFIGURE_DESC_TYPE_FRAMEGENERATION; g.frameGenerationEnabled = true;
        g.flags = FFX_FRAMEGENERATION_FLAG_NO_SWAPCHAIN_CONTEXT_NOTIFY; g.generationRect = {0, 0, (int)DW, (int)DH}; g.frameID = t;
        if ((r = G(&ctx, &g.header)) && bad++ < 3) printf("FAIL configure %u\n", r);
        l->EndQuery(qh, D3D12_QUERY_TYPE_TIMESTAMP, 0);
        ffxDispatchDescFrameGenerationPrepareV2 pr = {}; pr.header.type = FFX_API_DISPATCH_DESC_TYPE_FRAMEGENERATION_PREPARE_V2; pr.frameID = t; pr.commandList = l;
        pr.renderSize = {RW, RH}; pr.motionVectorScale = {1, 1}; pr.frameTimeDelta = 16.6f; pr.reset = t == 0; pr.cameraNear = 0.05f; pr.cameraFar = 10000; pr.cameraFovAngleVertical = 1; pr.viewSpaceToMetersFactor = 1;
        pr.depth = ffxApiGetResourceDX12(in[1], FFX_API_RESOURCE_STATE_COMPUTE_READ); pr.motionVectors = ffxApiGetResourceDX12(in[2], FFX_API_RESOURCE_STATE_COMPUTE_READ);
        pr.cameraUp[1] = pr.cameraRight[0] = pr.cameraForward[2] = 1;
        if ((r = X(&ctx, &pr.header)) && bad++ < 3) printf("FAIL prepare %u\n", r);
        ffxDispatchDescFrameGeneration fg = {}; fg.header.type = FFX_API_DISPATCH_DESC_TYPE_FRAMEGENERATION; fg.commandList = l; fg.numGeneratedFrames = 1; fg.reset = t == 0; fg.frameID = t;
        fg.presentColor = ffxApiGetResourceDX12(in[0], FFX_API_RESOURCE_STATE_COMPUTE_READ); fg.outputs[0] = ffxApiGetResourceDX12(out, FFX_API_RESOURCE_STATE_UNORDERED_ACCESS);
        fg.minMaxLuminance[1] = 200; fg.generationRect = {0, 0, (int)DW, (int)DH};
        if ((r = X(&ctx, &fg.header)) && bad++ < 3) printf("FAIL generate %u\n", r);
        l->EndQuery(qh, D3D12_QUERY_TYPE_TIMESTAMP, 1); l->ResolveQueryData(qh, D3D12_QUERY_TYPE_TIMESTAMP, 0, 2, tb, 0);
        if (t == FRAMES - 1) { barrier(l, out, UAV, D3D12_RESOURCE_STATE_COPY_SOURCE); copy(l, rb, 0, out, fmt[0], DW, DH, pitch[0], false); }
        OK(l->Close()); ID3D12CommandList *ls[] = {l}; q->ExecuteCommandLists(1, ls); q->Signal(fe, t + 1); fe->SetEventOnCompletion(t + 1, ev);
        if (WaitForSingleObject(ev, 10000)) { puts("FAIL gpu timeout"); return 1; }
        OK(dev->GetDeviceRemovedReason()); OK(al->Reset()); OK(l->Reset(al, nullptr));
        UINT64 *ts; tb->Map(0, nullptr, (void **)&ts); if (t >= FRAMES / 2) gpu += (ts[1] - ts[0]) * 1000.0 / freq / (FRAMES - FRAMES / 2); tb->Unmap(0, nullptr);
    }
    uint8_t *o; OK(rb->Map(0, nullptr, (void **)&o)); double e[2] = {}, b[2] = {}; int c[2] = {};
    for (UINT y = 24; y < DH - 24; y++) for (UINT x = 24; x < DW - 24; x++) {
        float ref[3], cur[3], pre[3]; pixel(x, y, FRAMES - 1.5f, ref); pixel(x, y, FRAMES - 1.f, cur); pixel(x, y, FRAMES - 2.f, pre); int h = hud(x, y);
        for (int i = 0; i < 3; i++) { double a = o[y * pitch[0] + x * 4 + i] / 255. - ref[i], f = (cur[i] + pre[i]) / 2 - ref[i]; e[h] += a * a; b[h] += f * f; c[h]++; }
    }
    int de = D(&ctx, nullptr); double w = -10 * log10(e[0] / c[0]), wb = -10 * log10(b[0] / c[0]), hh = -10 * log10(e[1] / c[1] + 1e-10);
    printf("RESULT world %.2f dB (blend of the two frames %.2f) | HUD %.2f dB | gpu %.2f ms at %ux%u | errors %d | destroy %d\n", w, wb, hh, gpu, DW, DH, bad, de);
    return bad || de || !(w > wb);
}
