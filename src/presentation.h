// Windows 11 "Composition Swapchain API" (presentation.h of the Windows SDK), only what we use.
// It shows images without IDXGISwapChain::Present, the call overlays hook to draw themselves.
#pragma once
#include <windows.h>
#include <dxgi1_6.h>
struct IPresentationBuffer : IUnknown {
    virtual HRESULT STDMETHODCALLTYPE GetAvailableEvent(HANDLE *e) = 0;
    virtual HRESULT STDMETHODCALLTYPE IsAvailable(boolean *yes) = 0;
};
struct IPresentationContent : IUnknown {
    virtual void STDMETHODCALLTYPE SetTag(UINT_PTR tag) = 0;
};
struct IPresentationSurface : IPresentationContent {
    virtual HRESULT STDMETHODCALLTYPE SetBuffer(IPresentationBuffer *b) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetColorSpace(DXGI_COLOR_SPACE_TYPE c) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetAlphaMode(DXGI_ALPHA_MODE m) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetSourceRect(const RECT *r) = 0;
    // more methods follow, unused
};
struct SystemInterruptTime { UINT64 value; };
struct IPresentationManager : IUnknown {
    virtual HRESULT STDMETHODCALLTYPE AddBufferFromResource(IUnknown *r, IPresentationBuffer **b) = 0;
    virtual HRESULT STDMETHODCALLTYPE CreatePresentationSurface(HANDLE h, IPresentationSurface **s) = 0;
    virtual UINT64 STDMETHODCALLTYPE GetNextPresentId() = 0;
    virtual HRESULT STDMETHODCALLTYPE SetTargetTime(SystemInterruptTime t) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetPreferredPresentDuration(SystemInterruptTime d, SystemInterruptTime tolerance) = 0;
    virtual HRESULT STDMETHODCALLTYPE ForceVSyncInterrupt(boolean yes) = 0;
    virtual HRESULT STDMETHODCALLTYPE Present() = 0;
    // more methods follow, unused
};
struct IPresentationFactory : IUnknown {
    virtual boolean STDMETHODCALLTYPE IsPresentationSupported() = 0;
    virtual boolean STDMETHODCALLTYPE IsPresentationSupportedWithIndependentFlip() = 0;
    virtual HRESULT STDMETHODCALLTYPE CreatePresentationManager(IPresentationManager **m) = 0;
};
static const GUID IID_PresentationFactory = {0x8fb37b58, 0x1d74, 0x4f64, {0xa4, 0x9c, 0x1f, 0x97, 0xa8, 0x0a, 0x2e, 0xc0}};
