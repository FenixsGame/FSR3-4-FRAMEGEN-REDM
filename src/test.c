// Usage: test.exe <bridge.dll> <original.dll>  - same inputs must give same outputs.
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static int bad, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { bad++; printf("FAIL " __VA_ARGS__); puts(""); } } while (0)

static const char *names[] = {
    "ffxAssertReport", "ffxAssertSetPrintingCallback", "ffxFsr2ContextCreate", "ffxFsr2ContextDestroy",
    "ffxFsr2ContextDispatch", "ffxFsr2ContextGenerateReactiveMask", "ffxFsr2GetJitterOffset",
    "ffxFsr2GetJitterPhaseCount", "ffxFsr2GetRenderResolutionFromQualityMode",
    "ffxFsr2GetUpscaleRatioFromQualityMode", "ffxFsr2ResourceIsNull"};

int main(int argc, char **argv) {
    if (argc != 3) return 2;
    setvbuf(stdout, NULL, _IONBF, 0);
    HMODULE m[2] = {LoadLibraryA(argv[1]), LoadLibraryA(argv[2])};
    if (!m[0] || !m[1]) { printf("load failed %lu\n", GetLastError()); return 2; }
    for (int i = 0; i < 11; i++)
        for (int k = 0; k < 2; k++) CHECK(GetProcAddress(m[k], names[i]), "missing %s in %d", names[i], k);
    if (bad) return 1;
#define FN(k, i) GetProcAddress(m[k], names[i])
    for (int q = 0; q <= 5; q++) {
        float r[2]; uint32_t w[2] = {0}, h[2] = {0}; int32_t e[2];
        for (int k = 0; k < 2; k++) {
            r[k] = ((float (*)(int32_t))FN(k, 9))(q);
            e[k] = ((int32_t(*)(uint32_t *, uint32_t *, uint32_t, uint32_t, int32_t))FN(k, 8))(&w[k], &h[k], 2560, 1440, q);
        }
        CHECK(r[0] == r[1], "ratio q%d %f %f", q, r[0], r[1]);
        CHECK(e[0] == e[1] && w[0] == w[1] && h[0] == h[1], "resolution q%d", q);
        printf("q%d ratio %.2f -> %ux%u (0x%x)\n", q, r[0], w[0], h[0], (unsigned)e[0]);
    }
    int32_t n[2];
    for (int k = 0; k < 2; k++) n[k] = ((int32_t(*)(int32_t, int32_t))FN(k, 7))(1706, 2560);
    CHECK(n[0] == n[1] && n[0] > 0, "phase count %d %d", n[0], n[1]);
    for (int i = 0; i < n[1]; i++) {
        float x[2] = {0}, y[2] = {0}; int32_t e[2];
        for (int k = 0; k < 2; k++) e[k] = ((int32_t(*)(float *, float *, int32_t, int32_t))FN(k, 6))(&x[k], &y[k], i, n[1]);
        CHECK(e[0] == e[1] && x[0] == x[1] && y[0] == y[1], "jitter %d", i);
    }
    // Oversized buffers: FfxResource's exact layout does not matter for all-zero input.
    char res[512]; uint8_t z[2];
    memset(res, 0, sizeof res);
    for (int k = 0; k < 2; k++) z[k] = ((uint8_t(*)(void *))FN(k, 10))(res);
    CHECK(z[0] == z[1], "ResourceIsNull %d %d", z[0], z[1]);
    // Valid context memory, null description: must give AMD's own error codes.
    // (A null context is not testable: AMD's ContextCreate clears it before checking.)
    static uint64_t ctx[2][1 << 17];
    for (int i = 2; i <= 5; i++) {
        if (i == 3) continue; // Destroy on a context that was never created is undefined
        int32_t e[2];
        for (int k = 0; k < 2; k++) e[k] = ((int32_t(*)(void *, void *))FN(k, i))(ctx[k], NULL);
        CHECK(e[0] == e[1] && e[0] != 0, "%s(ctx, NULL) 0x%x 0x%x", names[i], (unsigned)e[0], (unsigned)e[1]);
    }
    int32_t d[2];
    for (int k = 0; k < 2; k++) d[k] = ((int32_t(*)(void *))FN(k, 3))(NULL);
    CHECK(d[0] == d[1] && d[0] != 0, "Destroy(NULL) 0x%x 0x%x", (unsigned)d[0], (unsigned)d[1]);
    printf("%d checks, %d failed\n", checks, bad);
    return bad != 0;
}
