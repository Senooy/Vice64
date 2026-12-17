#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <d3d12.h>

namespace v64::render {

struct SceneRenderer;

// Standalone D3D12 COM vtable + IAT hook for stock VODKA compatibility.
// Works transparently on unmodified vodka.exe (and steps aside automatically
// if a patched vodka.exe calls Vice64SceneV2 / Vice64DepthV1 directly).
class D3D12Hook {
public:
    bool install(SceneRenderer* renderer);
    void shutdown();
    void hookDeviceVtable(ID3D12Device* dev);
    void dumpHookDiag();
};

} // namespace v64::render
