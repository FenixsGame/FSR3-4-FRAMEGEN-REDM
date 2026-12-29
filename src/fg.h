#pragma once
#include <d3d12.h>
#include <dxgi1_6.h>
struct Fsr2CreateDesc;
struct Fsr2DispatchDesc;
typedef void(STDMETHODCALLTYPE *FgExecute)(ID3D12CommandQueue *, UINT, ID3D12CommandList *const *);
typedef HRESULT(STDMETHODCALLTYPE *FgPresent)(IDXGISwapChain *, UINT, UINT);
extern "C" {
bool fg_load(const wchar_t *dir, FgExecute execute, FgPresent present); // unhooked functions
void fg_context(const Fsr2CreateDesc *d);
void fg_prepare(const Fsr2DispatchDesc *d);
void fg_executed(void);
bool fg_owns(ID3D12CommandQueue *q); // DXGI runs hidden work on our queue too
void fg_present(IDXGISwapChain *sc, ID3D12CommandQueue *q, int upscaled);
}
