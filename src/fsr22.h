// Binary layout of the FSR 2.2 API used by RDR2 (from AMD's FidelityFX-FSR2 v2.2.1, MIT).
#pragma once
#include <stddef.h>
#include <stdint.h>
struct Fsr2Size { uint32_t w, h; };
struct Fsr2Vec { float x, y; };
struct Fsr2Resource {
    void *resource;
    wchar_t name[64];
    uint32_t type, format, width, height, depth, mips, flags;
    uint32_t state; // 1 UAV, 2 compute read, 4 copy src, 8 copy dst
    bool isDepth;
    uint64_t descriptorData;
};
struct Fsr2CreateDesc {
    uint32_t flags;
    Fsr2Size maxRender, display;
    void *callbacks[12];
    void *scratch;
    size_t scratchSize;
    void *device;
    void *message;
};
struct Fsr2DispatchDesc {
    void *cmd;
    Fsr2Resource color, depth, motion, exposure, reactive, transparency, output;
    Fsr2Vec jitter, motionScale;
    Fsr2Size render;
    bool sharpen;
    float sharpness, frameTimeMs, preExposure;
    bool reset;
    float camNear, camFar, fovY, viewToMeters;
    bool autoReactive;
    Fsr2Resource opaqueOnly;
    float autoTcThreshold, autoTcScale, autoReactiveScale, autoReactiveMax;
};
struct Fsr2ReactiveDesc {
    void *cmd;
    Fsr2Resource opaqueOnly, preUpscale, outReactive;
    Fsr2Size render;
    float scale, cutoff, binary;
    uint32_t flags;
};
static_assert(sizeof(wchar_t) == 2 && sizeof(Fsr2Resource) == 184, "FfxResource ABI");
static_assert(offsetof(Fsr2CreateDesc, device) == 136 && sizeof(Fsr2CreateDesc) == 152, "create ABI");
static_assert(offsetof(Fsr2DispatchDesc, jitter) == 8 + 7 * 184, "dispatch ABI");
