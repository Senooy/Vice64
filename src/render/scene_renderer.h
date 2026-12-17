#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <d3d12.h>
#include <atomic>
#include <climits>
#include <cstddef>
#include <cstdint>
#include <mutex>

#include "render/depth_probe.h"
#include "render/gpu_pipeline.h"
#include "render/scene_types.h"

namespace v64::sim {
struct SimFrame;
struct Sm64Sim;
} // namespace v64::sim

namespace v64::render {

struct SceneRenderer {
    std::atomic<bool> ready{false};
    std::atomic<ULONGLONG> lastDraw{0};
    std::atomic<unsigned> draws{0};
    std::atomic<unsigned> depthDraws{0};
    std::atomic<unsigned> shadowDraws{0};
    std::atomic<uint64_t> lastSceneFrame{UINT64_MAX};
    std::atomic<uint64_t> lastDepthFrame{UINT64_MAX};
    std::atomic<uintptr_t> lastDepthRes{0};
    std::atomic<bool> patchedHostActive{false};
    std::atomic<bool> hdrForwardSeen{false};

    RejectStats rejectStats{};
    Gpu64 gpu{};
    UploadRing64 uploadRing{};
    Prewarm warm{};
    DepthProbe depthProbe{};
    History64 history64{};
    FrameSnapshot64 frameSnap{};
    CmdOps64 directCmdOps{};

    bool publish(const sim::Sm64Sim& sim, const sim::SimFrame& q, float zn, float zf,
                 float alpha = 1.0f, float sunDirX = 0.45f, float sunDirY = 0.35f,
                 float dayFactor = 1.0f, const PoseOverride64* ov = nullptr,
                 UINT interpVertLimit = UINT_MAX, UINT partnerStartVert = 0,
                 UINT partnerVertCount = 0);

    ID3D12Resource* renderDepthCore(ID3D12GraphicsCommandList* l, const CmdOps64& ops,
                                    uint64_t frame, UINT df, UINT flags,
                                    const D3D12_VIEWPORT* vp, const RECT* rect,
                                    uint64_t factors, size_t depthRes, UINT sameRes,
                                    UINT rtCount, UINT rt0Fmt);

    bool renderShadowCore(ID3D12GraphicsCommandList* l, const CmdOps64& ops,
                          uint64_t frame, UINT df, const D3D12_VIEWPORT& vp,
                          const RECT& rect, UINT targetFmt = 0, uintptr_t rtvRes = 0);

    ID3D12Resource* renderSceneCore(ID3D12GraphicsCommandList* l, const CmdOps64& ops,
                                    uint64_t frame, const UINT* fmt, UINT df, UINT flags,
                                    const D3D12_VIEWPORT* vp, const RECT* rect,
                                    uint64_t factors, bool drawShadowInline,
                                    bool allowMultiPass = false);

    const Scene64& activeScene() const {
        return scenes_[publishedIdx_.load(std::memory_order_acquire)];
    }

    Scene64& activeScene() {
        return scenes_[publishedIdx_.load(std::memory_order_acquire)];
    }

    void resetSession();
    void shutdown();

private:
    bool ensureFrameSnapshot(uint64_t frame, const D3D12_VIEWPORT& vp,
                             uint64_t factors, int mvMode, int gbMode);

    // Double-buffered Scene64: publish() builds into back buffer lock-free and swaps publishedIdx_.
    Scene64 scenes_[2]{};
    std::atomic<int> publishedIdx_{0};
    std::atomic<int> readerSlot_{-1};

    // Serializes GPU snapshot / upload ring / dedup across VODKA's 8 D3D12 worker threads (never held by publish()).
    std::mutex renderLock_;

    // Cached simulation atlas pointer/size (populated on first publish()).
    std::atomic<const uint8_t*> atlasSrc_{nullptr};
    std::atomic<size_t> atlasBytes_{0};

    // Per-session diagnostic & dedup state (zero hidden function-local statics).
    std::atomic<int> dprobeLogCount_{0};
    std::atomic<int> passLogCount_{0};
    std::atomic<bool> sceneAvailableLogged_{false};

    uint64_t prevSceneFrame_ = UINT64_MAX;
    bool broken_ = false;

    uint64_t lastDepthSeenFrame_ = UINT64_MAX;
    size_t seenDepthRes_[2]{};
    int seenDepthCount_ = 0;

    uint64_t lastShadowFrame_ = UINT64_MAX;
    uintptr_t seenShadowRtv_[8]{};
    int seenShadowCount_ = 0;
};

void setActiveExportRenderer(SceneRenderer* r);
SceneRenderer* getActiveExportRenderer();

} // namespace v64::render
