#include "render/scene_renderer.h"

#include <atomic>

namespace v64::render {

namespace {
std::atomic<SceneRenderer*> gExportRenderer{nullptr};
} // namespace

void setActiveExportRenderer(SceneRenderer* r) {
    gExportRenderer.store(r, std::memory_order_release);
}

SceneRenderer* getActiveExportRenderer() {
    return gExportRenderer.load(std::memory_order_acquire);
}

} // namespace v64::render

extern "C" __declspec(dllexport) ID3D12Resource* WINAPI Vice64DepthV1(
    ID3D12GraphicsCommandList* l, uint64_t frame, UINT df, UINT flags,
    const D3D12_VIEWPORT* vp, const RECT* rect, uint64_t factors,
    size_t depthRes, UINT sameRes, UINT rtCount, UINT rt0Fmt) {
    auto* r = v64::render::getActiveExportRenderer();
    if (!r) return nullptr;
    r->patchedHostActive.store(true, std::memory_order_relaxed);
    return r->renderDepthCore(l, r->directCmdOps, frame, df, flags, vp, rect,
                              factors, depthRes, sameRes, rtCount, rt0Fmt);
}

extern "C" __declspec(dllexport) ID3D12Resource* WINAPI Vice64SceneV2(
    ID3D12GraphicsCommandList* l, uint64_t frame, const UINT* fmt, UINT df, UINT flags,
    const D3D12_VIEWPORT* vp, const RECT* rect, uint64_t factors) {
    auto* r = v64::render::getActiveExportRenderer();
    if (!r) return nullptr;
    r->patchedHostActive.store(true, std::memory_order_relaxed);
    return r->renderSceneCore(l, r->directCmdOps, frame, fmt, df, flags, vp, rect,
                              factors, /*drawShadowInline=*/true, /*allowMultiPass=*/false);
}
