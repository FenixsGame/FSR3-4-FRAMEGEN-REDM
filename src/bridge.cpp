// Runs the game's FSR 2.2 calls through AMD's signed FidelityFX upscaler (FSR 4 / 3.1).
#include <windows.h>
#include <d3d12.h>
#include <stdlib.h>
#include <string.h>
#include "sdk/api/include/dx12/ffx_api_dx12.h"
#include "sdk/upscalers/include/ffx_upscale.h"
#include "bridge.h"
#include "fsr22.h"
#include "fg.h"
#include "menu.h"

static const uint64_t MAGIC[2] = {0x3452534647445242ull, 0x9e3779b97f4a7c15ull};

struct Ctx { // stored inside the game's FfxFsr2Context (66 KB)
    uint64_t magic[2];
    ffxContext ffx;
    Fsr2Size display;
    long frames, failures;
};

static PfnFfxCreateContext create_;
static PfnFfxDestroyContext destroy_;
static PfnFfxDispatch dispatch_;
static PfnFfxQuery query_;

static bool load(const wchar_t *dir) {
    if (create_) return true;
    wchar_t path[MAX_PATH];
    if (wcslen(dir) + 60 > MAX_PATH) return false;
    wcscpy(path, dir);
    wcscat(path, L"fsr4_bridge\\amd_fidelityfx_upscaler_dx12.dll");
    HMODULE m = LoadLibraryW(path);
    if (!m) { bridge_log("FSR 4 dll not loaded (error %lu)\n", GetLastError()); return false; }
    destroy_ = (PfnFfxDestroyContext)GetProcAddress(m, "ffxDestroyContext");
    dispatch_ = (PfnFfxDispatch)GetProcAddress(m, "ffxDispatch");
    query_ = (PfnFfxQuery)GetProcAddress(m, "ffxQuery");
    if (destroy_ && dispatch_ && query_) create_ = (PfnFfxCreateContext)GetProcAddress(m, "ffxCreateContext");
    return create_ != nullptr;
}

// The same FSR2 dll also serves Vulkan: only take over when the backend is the DX12 one.
static bool is_dx12(const Fsr2CreateDesc *d) {
    HMODULE m = nullptr;
    return GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                              (LPCWSTR)d->callbacks[0], &m) &&
           m && m == GetModuleHandleW(L"ffx_fsr2_api_dx12_x64.dll");
}

static Ctx *mine(void *p) {
    Ctx *c = (Ctx *)p;
    return c && !memcmp(c->magic, MAGIC, sizeof MAGIC) ? c : nullptr;
}

static void on_message(uint32_t type, const wchar_t *m) {
    static volatile LONG n;
    if (InterlockedIncrement(&n) <= 40) bridge_log("  AMD %s: %ls\n", type ? "warning" : "error", m);
}

extern "C" int bridge_create(void *ctx, const void *desc, const wchar_t *dir) {
    const Fsr2CreateDesc *d = (const Fsr2CreateDesc *)desc;
    if (!ctx || !d || !d->device || !is_dx12(d) || !load(dir)) return 0;

    menu_load(dir);
    ffxOverrideVersion ver = {};
    char want[32] = "";
    GetEnvironmentVariableA("FSR2_BRIDGE_VERSION", want, sizeof want); // e.g. 3.1.6
    if (cfg.fsr) strcpy(want, cfg.fsr == 3 ? "3.1.6" : ""); // the menu wins; empty: AMD's default, FSR 4 where it runs
    if (want[0]) {
        uint64_t ids[16], n = 16;
        const char *names[16];
        ffxQueryDescGetVersions q = {};
        q.header.type = FFX_API_QUERY_DESC_TYPE_GET_VERSIONS;
        q.createDescType = FFX_API_CREATE_CONTEXT_DESC_TYPE_UPSCALE;
        q.device = d->device;
        q.outputCount = &n;
        q.versionIds = ids;
        q.versionNames = names;
        if (query_(nullptr, &q.header) == FFX_API_RETURN_OK)
            for (uint64_t i = 0; i < n && i < 16; i++)
                if (!strcmp(names[i], want)) {
                    ver.header.type = FFX_API_DESC_TYPE_OVERRIDE_VERSION;
                    ver.versionId = ids[i];
                }
    }
    ffxCreateBackendDX12Desc be = {};
    be.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_BACKEND_DX12;
    be.header.pNext = ver.versionId ? &ver.header : nullptr;
    be.device = (ID3D12Device *)d->device;
    ffxCreateContextDescUpscale c = {};
    c.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_UPSCALE;
    c.header.pNext = &be.header;
    c.flags = d->flags & 0x7f; // bits 0-6 mean the same in both APIs
    c.maxRenderSize = {d->maxRender.w, d->maxRender.h};
    c.maxUpscaleSize = {d->display.w, d->display.h};
    c.fpMessage = on_message;
    ffxContext ffx = nullptr;
    ffxReturnCode_t r = create_(&ffx, &c.header, nullptr);
    bridge_log("create %ux%u -> %ux%u flags 0x%x: %u\n", d->maxRender.w, d->maxRender.h, d->display.w,
               d->display.h, d->flags, r);
    if (r != FFX_API_RETURN_OK) return 0;
    ffxQueryGetProviderVersion pv = {};
    pv.header.type = FFX_API_QUERY_DESC_TYPE_GET_PROVIDER_VERSION;
    query_(&ffx, &pv.header);
    lstrcpynA(fsrVersion, pv.versionName ? pv.versionName : "?", sizeof fsrVersion);
    bridge_log("using FSR %s\n", fsrVersion);
    Ctx *s = (Ctx *)ctx;
    memset(s, 0, sizeof *s);
    memcpy(s->magic, MAGIC, sizeof MAGIC);
    s->ffx = ffx;
    s->display = d->display;
    present_start(d->device, dir);
    fg_context(d);
    return 1;
}

static FfxApiResource convert(const Fsr2Resource &r) {
    // FSR2 states 1,2,4,8 -> UAV, compute read, copy src, copy dst
    uint32_t s = (r.state & 3) << 1 | (r.state & 12) << 2;
    return ffxApiGetResourceDX12((ID3D12Resource *)r.resource, s);
}

extern "C" int bridge_dispatch(void *ctx, const void *desc, int *result) {
    Ctx *c = mine(ctx);
    if (!c) return 0;
    const Fsr2DispatchDesc *d = (const Fsr2DispatchDesc *)desc;
    if (!d) { *result = (int)0x80000000; return 1; }
    ffxDispatchDescUpscale u = {};
    u.header.type = FFX_API_DISPATCH_DESC_TYPE_UPSCALE;
    u.commandList = d->cmd;
    u.color = convert(d->color);
    u.depth = convert(d->depth);
    u.motionVectors = convert(d->motion);
    u.exposure = convert(d->exposure);
    u.reactive = convert(d->reactive);
    u.transparencyAndComposition = convert(d->transparency);
    u.output = convert(d->output);
    u.jitterOffset = {d->jitter.x, d->jitter.y};
    u.motionVectorScale = {d->motionScale.x, d->motionScale.y};
    u.renderSize = {d->render.w, d->render.h};
    u.upscaleSize = {c->display.w, c->display.h};
    u.enableSharpening = d->sharpen;
    u.sharpness = d->sharpness;
    if (int s = cfg.sharp; s >= 0) { u.enableSharpening = s > 0; u.sharpness = s / 100.0f; }
    u.frameTimeDelta = d->frameTimeMs;
    u.preExposure = d->preExposure;
    u.reset = d->reset;
    u.cameraNear = d->camNear;
    u.cameraFar = d->camFar;
    u.cameraFovAngleVertical = d->fovY;
    u.viewSpaceToMetersFactor = d->viewToMeters;
    ffxReturnCode_t r = dispatch_(&c->ffx, &u.header);
    c->frames++;
    if (!r) fg_prepare(d);
    present_upscaled(d->cmd);
    if (c->frames == 1 || c->frames % 3600 == 0 || (r && ++c->failures <= 10))
        bridge_log("frame %ld -> %u | render %ux%u jitter %.3f,%.3f mvscale %.2f,%.2f sharp %d/%.2f dt %.2f preexp %.3f "
                   "near %g far %g fov %.3f v2m %g reset %d | fmt c%u d%u m%u o%u | states %u %u %u %u | "
                   "exposure %d reactive %d tc %d auto %d\n",
                   c->frames, r, d->render.w, d->render.h, d->jitter.x, d->jitter.y, d->motionScale.x, d->motionScale.y,
                   d->sharpen, d->sharpness, d->frameTimeMs, d->preExposure, d->camNear, d->camFar, d->fovY,
                   d->viewToMeters, d->reset, u.color.description.format, u.depth.description.format,
                   u.motionVectors.description.format, u.output.description.format, d->color.state, d->depth.state,
                   d->motion.state, d->output.state, !!d->exposure.resource, !!d->reactive.resource,
                   !!d->transparency.resource, d->autoReactive);
    *result = r ? (int)0x80000000 : 0;
    return 1;
}

extern "C" int bridge_reactive(void *ctx, const void *desc, int *result) {
    Ctx *c = mine(ctx);
    if (!c) return 0;
    const Fsr2ReactiveDesc *d = (const Fsr2ReactiveDesc *)desc;
    if (!d) { *result = (int)0x80000000; return 1; }
    ffxDispatchDescUpscaleGenerateReactiveMask g = {};
    g.header.type = FFX_API_DISPATCH_DESC_TYPE_UPSCALE_GENERATEREACTIVEMASK;
    g.commandList = d->cmd;
    g.colorOpaqueOnly = convert(d->opaqueOnly);
    g.colorPreUpscale = convert(d->preUpscale);
    g.outReactive = convert(d->outReactive);
    g.renderSize = {d->render.w, d->render.h};
    g.scale = d->scale;
    g.cutoffThreshold = d->cutoff;
    g.binaryValue = d->binary;
    g.flags = d->flags;
    ffxReturnCode_t r = dispatch_(&c->ffx, &g.header);
    static volatile LONG n;
    if (InterlockedIncrement(&n) == 1) bridge_log("reactive mask -> %u\n", r);
    *result = r ? (int)0x80000000 : 0;
    return 1;
}

extern "C" int bridge_destroy(void *ctx, int *result) {
    Ctx *c = mine(ctx);
    if (!c) return 0;
    fg_context(nullptr);
    ffxReturnCode_t r = destroy_(&c->ffx, nullptr);
    bridge_log("destroy after %ld frames -> %u\n", c->frames, r);
    memset(c, 0, sizeof *c);
    *result = r ? (int)0x80000000 : 0;
    return 1;
}
