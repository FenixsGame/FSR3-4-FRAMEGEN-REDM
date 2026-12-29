// Usage: presenttest.exe <folder with the FSR2 dlls>
// Presents through a real window and checks that the observer leaves the swapchain working.
#include <windows.h>
#include <d3d12.h>
#include <dxgi1_6.h>
#include <stdio.h>
#include <string>
#include <vector>
#include "fsr22.h"
#define OK(e) do { HRESULT h_ = (e); if (FAILED(h_)) { printf("FAIL %s 0x%lx\n", #e, (long)h_); return 1; } } while (0)
int main(int argc, char **argv) {
    setvbuf(stdout, nullptr, _IONBF, 0);
    if (argc < 2) return 2;
    std::string dir = std::string(argv[1]) + "/";
    WNDCLASSA wc = {}; wc.lpfnWndProc = DefWindowProcA; wc.lpszClassName = "pt"; RegisterClassA(&wc);
    HWND w = CreateWindowExA(WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, "pt", "presenttest", WS_POPUP, 0, 0, 320, 180, nullptr, nullptr, nullptr, nullptr);
    ShowWindow(w, SW_SHOWNOACTIVATE);
    IDXGIFactory4 *fac; OK(CreateDXGIFactory1(IID_PPV_ARGS(&fac)));
    IDXGIAdapter1 *ad = nullptr;
    for (UINT i = 0; fac->EnumAdapters1(i, &ad) == S_OK; i++) { DXGI_ADAPTER_DESC1 d; ad->GetDesc1(&d); if (d.VendorId == 0x1002) break; }
    ID3D12Device *dev; OK(D3D12CreateDevice(ad, D3D_FEATURE_LEVEL_12_0, IID_PPV_ARGS(&dev)));
    ID3D12CommandQueue *q; D3D12_COMMAND_QUEUE_DESC qd = {}; OK(dev->CreateCommandQueue(&qd, IID_PPV_ARGS(&q)));
    DXGI_SWAP_CHAIN_DESC1 d = {}; d.Width = 320; d.Height = 180; d.Format = DXGI_FORMAT_R10G10B10A2_UNORM; d.SampleDesc.Count = 1;
    d.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT; d.BufferCount = 3; d.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    IDXGISwapChain1 *s1; OK(fac->CreateSwapChainForHwnd(q, w, &d, nullptr, nullptr, &s1));
    IDXGISwapChain3 *sc; OK(s1->QueryInterface(IID_PPV_ARGS(&sc)));
    ID3D12Fence *fe; OK(dev->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fe))); ID3D12Fence *fc; OK(dev->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fc))); HANDLE ev = CreateEventA(nullptr, FALSE, FALSE, nullptr);

    ID3D12CommandQueue *cq; qd.Type = D3D12_COMMAND_LIST_TYPE_COMPUTE; OK(dev->CreateCommandQueue(&qd, IID_PPV_ARGS(&cq)));
    ID3D12CommandAllocator *al[2]; ID3D12GraphicsCommandList *cl[2]; D3D12_COMMAND_LIST_TYPE ty[2] = {D3D12_COMMAND_LIST_TYPE_DIRECT, D3D12_COMMAND_LIST_TYPE_COMPUTE};
    for (int k = 0; k < 2; k++) { OK(dev->CreateCommandAllocator(ty[k], IID_PPV_ARGS(&al[k]))); OK(dev->CreateCommandList(0, ty[k], al[k], nullptr, IID_PPV_ARGS(&cl[k]))); OK(cl[k]->Close()); }
    HMODULE mb = LoadLibraryA((dir + "ffx_fsr2_api_dx12_x64.dll").c_str()), ma = LoadLibraryA((dir + "ffx_fsr2_api_x64.dll").c_str());
    if (!ma || !mb) { puts("FAIL load"); return 1; }
    std::vector<uint32_t> ctx(16536);
    std::vector<char> scratch(((size_t(*)())GetProcAddress(mb, "ffxFsr2GetScratchMemorySizeDX12"))());
    Fsr2CreateDesc cd = {}; cd.flags = 0x29; cd.maxRender = {640, 360}; cd.display = {960, 540}; cd.device = dev;
    if (((int (*)(void *, ID3D12Device *, void *, size_t))GetProcAddress(mb, "ffxFsr2GetInterfaceDX12"))(cd.callbacks, dev, scratch.data(), scratch.size())) { puts("FAIL interface"); return 1; }
    if (((int (*)(void *, const void *))GetProcAddress(ma, "ffxFsr2ContextCreate"))(ctx.data(), &cd)) { puts("FAIL create"); return 1; }

    int bad = 0, occluded = 0; UINT prev = sc->GetCurrentBackBufferIndex();
    for (UINT i = 1; i <= 2000; i++) {
        MSG m; while (PeekMessageA(&m, nullptr, 0, 0, PM_REMOVE)) DispatchMessageA(&m);
        ID3D12CommandList *a[] = {cl[0]}, *b[] = {cl[1]}; q->ExecuteCommandLists(1, a); cq->ExecuteCommandLists(1, b);
        DXGI_PRESENT_PARAMETERS pp = {};
        HRESULT h = i == 1000 ? sc->Present1(0, 0, &pp) : sc->Present(0, 0);
        occluded += h == DXGI_STATUS_OCCLUDED;
        if (h != S_OK && h != DXGI_STATUS_OCCLUDED && bad++ < 3) printf("FAIL present %u 0x%lx\n", i, (long)h);
        UINT now = sc->GetCurrentBackBufferIndex();
        if (h == S_OK && now != (prev + 1) % 3) bad++;
        prev = now;
        q->Signal(fe, i); fe->SetEventOnCompletion(i, ev);
        if (WaitForSingleObject(ev, 5000)) { puts("FAIL gpu timeout"); return 1; }
        cq->Signal(fc, i); fc->SetEventOnCompletion(i, ev);
        if (WaitForSingleObject(ev, 5000)) { puts("FAIL compute timeout"); return 1; }
        if (i == 1500) { OK(sc->ResizeBuffers(3, 400, 200, DXGI_FORMAT_UNKNOWN, 0)); prev = sc->GetCurrentBackBufferIndex(); }
    }
    OK(dev->GetDeviceRemovedReason());
    int de = ((int (*)(void *))GetProcAddress(ma, "ffxFsr2ContextDestroy"))(ctx.data());
    sc->Release(); ULONG refs = s1->Release(); // compare with a run without observe_present.txt: must be equal
    printf("RESULT presents 2000 (occluded %d) | errors %d | destroy %d | swapchain refs left %lu\n", occluded, bad, de, refs);
    return bad || de;
}
