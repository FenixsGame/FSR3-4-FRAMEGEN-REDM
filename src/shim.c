// ffx_fsr2_api_x64.dll replacement. DX12 upscaling goes to FSR 4 (bridge.cpp); everything else,
// and any failure to start it, goes to AMD's original ffx_fsr2_api_x64_orig.dll. Hooks nothing.
#include <windows.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include "bridge.h"

#define API __declspec(dllexport)
#define FFX_FAIL ((int32_t)0x80000000)

static HMODULE self, orig;
static wchar_t log_path[MAX_PATH], dir[MAX_PATH];
static INIT_ONCE once = INIT_ONCE_STATIC_INIT;

void bridge_log(const char *fmt, ...) {
    FILE *f = _wfopen(log_path, L"a");
    if (!f) return;
    va_list a;
    va_start(a, fmt);
    vfprintf(f, fmt, a);
    va_end(a);
    fclose(f);
}

static BOOL CALLBACK load_orig(PINIT_ONCE o, PVOID p, PVOID *c) {
    (void)o; (void)p; (void)c;
    wchar_t path[MAX_PATH];
    DWORD n = GetModuleFileNameW(self, dir, MAX_PATH);
    wchar_t *slash = n && n < MAX_PATH ? wcsrchr(dir, L'\\') : NULL;
    if (!slash) { dir[0] = 0; return TRUE; }
    slash[1] = 0;
    // Log to %TEMP%: the game folder is usually read-only for the game process.
    wchar_t tmp[MAX_PATH];
    DWORD t = GetTempPathW(MAX_PATH, tmp);
    if (!t || t >= MAX_PATH || _snwprintf(log_path, MAX_PATH, L"%lsfsr2_bridge.log", tmp) < 0) log_path[0] = 0;
    log_path[MAX_PATH - 1] = 0;
    if (_snwprintf(path, MAX_PATH, L"%lsffx_fsr2_api_x64_orig.dll", dir) < 0) return TRUE;
    path[MAX_PATH - 1] = 0;
    orig = LoadLibraryW(path);
    DWORD err = orig ? 0 : GetLastError();
    bridge_log("bridge loaded, pid %lu, original %s (error %lu)\n", GetCurrentProcessId(), orig ? "ok" : "MISSING", err);
    return TRUE;
}

static FARPROC get(const char *name) {
    InitOnceExecuteOnce(&once, load_orig, NULL, NULL);
    return orig ? GetProcAddress(orig, name) : NULL;
}

#define FORWARD(ret, name, params, args, fail)      \
    API ret name params {                           \
        ret(*f) params = (ret(*) params)get(#name); \
        return f ? f args : (fail);                 \
    }

FORWARD(float, ffxFsr2GetUpscaleRatioFromQualityMode, (int32_t q), (q), 0.0f)
FORWARD(int32_t, ffxFsr2GetRenderResolutionFromQualityMode,
        (uint32_t *rw, uint32_t *rh, uint32_t dw, uint32_t dh, int32_t q), (rw, rh, dw, dh, q), FFX_FAIL)
FORWARD(int32_t, ffxFsr2GetJitterPhaseCount, (int32_t rw, int32_t dw), (rw, dw), 0)
FORWARD(int32_t, ffxFsr2GetJitterOffset, (float *x, float *y, int32_t i, int32_t n), (x, y, i, n), FFX_FAIL)
// FfxResource is passed by value: on x64 that is a pointer to the caller's copy.
FORWARD(uint8_t, ffxFsr2ResourceIsNull, (void *res), (res), 1)
FORWARD(uint8_t, ffxAssertReport, (const char *file, int32_t line, const char *cond, const char *msg),
        (file, line, cond, msg), 0)

API void ffxAssertSetPrintingCallback(void *cb) {
    void (*f)(void *) = (void (*)(void *))get("ffxAssertSetPrintingCallback");
    if (f) f(cb);
}

API int32_t ffxFsr2ContextCreate(void *ctx, const void *desc) {
    int32_t (*f)(void *, const void *) = (int32_t(*)(void *, const void *))get("ffxFsr2ContextCreate");
    if (bridge_create(ctx, desc, dir)) return 0;
    int32_t r = f ? f(ctx, desc) : FFX_FAIL;
    bridge_log("original ContextCreate -> 0x%08x\n", (unsigned)r);
    return r;
}

API int32_t ffxFsr2ContextDestroy(void *ctx) {
    int32_t (*f)(void *) = (int32_t(*)(void *))get("ffxFsr2ContextDestroy");
    int r;
    if (bridge_destroy(ctx, &r)) return r;
    r = f ? f(ctx) : FFX_FAIL;
    bridge_log("original ContextDestroy -> 0x%08x\n", (unsigned)r);
    return r;
}

API int32_t ffxFsr2ContextDispatch(void *ctx, const void *desc) {
    static volatile LONG count;
    static volatile LONG failures;
    int32_t (*f)(void *, const void *) = (int32_t(*)(void *, const void *))get("ffxFsr2ContextDispatch");
    int r;
    if (bridge_dispatch(ctx, desc, &r)) return r;
    r = f ? f(ctx, desc) : FFX_FAIL;
    LONG n = InterlockedIncrement(&count);
    // Proof of life at frame 1, then every 3600 frames; at most 10 failures.
    if (n == 1 || n % 3600 == 0 || (r && InterlockedIncrement(&failures) <= 10))
        bridge_log("original Dispatch #%ld -> 0x%08x\n", n, (unsigned)r);
    return r;
}

API int32_t ffxFsr2ContextGenerateReactiveMask(void *ctx, const void *desc) {
    int32_t (*f)(void *, const void *) =
        (int32_t(*)(void *, const void *))get("ffxFsr2ContextGenerateReactiveMask");
    int r;
    if (bridge_reactive(ctx, desc, &r)) return r;
    return f ? f(ctx, desc) : FFX_FAIL;
}

BOOL WINAPI DllMain(HINSTANCE h, DWORD reason, LPVOID reserved) {
    (void)reserved;
    if (reason == DLL_PROCESS_ATTACH) {
        self = h;
        DisableThreadLibraryCalls(h);
    }
    return TRUE;
}
