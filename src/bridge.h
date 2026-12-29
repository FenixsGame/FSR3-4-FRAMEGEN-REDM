// Each bridge_* returns 1 if it handled the call, 0 to fall back to AMD's original FSR2.
#pragma once
#include <wchar.h>
#ifdef __cplusplus
extern "C" {
#endif
void bridge_log(const char *fmt, ...);
int bridge_create(void *ctx, const void *desc, const wchar_t *dir);
int bridge_dispatch(void *ctx, const void *desc, int *result);
int bridge_reactive(void *ctx, const void *desc, int *result);
int bridge_destroy(void *ctx, int *result);
void present_start(void *device, const wchar_t *dir);
void present_upscaled(void *list);
#ifdef __cplusplus
}
#endif
