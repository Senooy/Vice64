#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <d3d12.h>
#include <wrl/client.h>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <mutex>

#include "render/scene_types.h"

namespace v64::render {

struct Gpu64 {
    Microsoft::WRL::ComPtr<ID3D12Device> device;
    Microsoft::WRL::ComPtr<ID3D12RootSignature> root;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> pipeline;          // RT0..4 enabled, RT5 masked off, stencil=ZERO
    Microsoft::WRL::ComPtr<ID3D12PipelineState> pipelineKeepSt;    // RT0..4 enabled, RT5 masked off, stencil=KEEP
    Microsoft::WRL::ComPtr<ID3D12PipelineState> pipelineReplSt;    // RT0..4 enabled, RT5 masked off, stencil=REPLACE
    Microsoft::WRL::ComPtr<ID3D12PipelineState> pipelineMaskMV;    // RT0..3 enabled, RT4 & RT5 masked off
    Microsoft::WRL::ComPtr<ID3D12PipelineState> pipelineAll;       // RT0..5 enabled (for dry5 / legacy A/B tests)
    Microsoft::WRL::ComPtr<ID3D12PipelineState> pipelineDepth;     // Depth-only Z-prepass (PS=null, NumRenderTargets=0)
    Microsoft::WRL::ComPtr<ID3D12PipelineState> pipelineDepthKeep; // Depth-only Z-prepass (stencil=KEEP)
    Microsoft::WRL::ComPtr<ID3D12PipelineState> pipelineShadow;    // Multiplicative RT0.rgb ground shadow on 6-RT G-buffer
    Microsoft::WRL::ComPtr<ID3D12PipelineState> pipelineShadowHdr10; // Multiplicative HDR shadow on 1-RT R16G16B16A16_FLOAT (10)
    Microsoft::WRL::ComPtr<ID3D12PipelineState> pipelineShadowHdr26; // Multiplicative HDR shadow on 1-RT R11G11B10_FLOAT (26)
    Microsoft::WRL::ComPtr<ID3D12Resource> atlas;
    D3D12_GPU_VIRTUAL_ADDRESS atlasVA = 0;
    UINT depth = 0;

    HRESULT upload(const void* src, size_t size, Microsoft::WRL::ComPtr<ID3D12Resource>& buffer);
    HRESULT ensureAtlas(const void* src, size_t size);
    HRESULT init(const UINT* formats, UINT df);
};

// Persistent 32-slot upload ring with cached GPU virtual addresses: keeps vertex & shadow buffers alive
// across 31+ in-flight frames with zero per-frame CreateCommittedResource or GetGPUVirtualAddress calls.
struct UploadRing64 {
    static constexpr UINT SLOTS = 32;
    static constexpr size_t MARIO_BYTES = sizeof(Vertex64) * MAX_VERTS_64;
    static constexpr size_t SHADOW_OFFSET = (MARIO_BYTES + 255) & ~size_t(255);
    static constexpr size_t SHADOW_BYTES = sizeof(ShadowVert64) * SHADOW_MAX_VERTS;
    static constexpr size_t TOTAL_BYTES = SHADOW_OFFSET + ((SHADOW_BYTES + 255) & ~size_t(255));

    Microsoft::WRL::ComPtr<ID3D12Resource> bufs[SLOTS];
    uint8_t* mapped[SLOTS]{};
    D3D12_GPU_VIRTUAL_ADDRESS gpuVA[SLOTS]{};
    UINT cursor = 0;

    bool allocSlot(ID3D12Device* device, UINT idx);
    bool write(ID3D12Device* device,
               const Vertex64* marioVerts, UINT marioCount,
               const ShadowVert64* shadowVerts, UINT shadowCount,
               Microsoft::WRL::ComPtr<ID3D12Resource>& outBuf,
               D3D12_GPU_VIRTUAL_ADDRESS& outMarioVA,
               D3D12_GPU_VIRTUAL_ADDRESS& outShadowVA);
    void clear();
};

// Move driver PSO creation off the list-recording thread. Never give the
// worker a command list or game-owned view pointers.
struct Prewarm {
    std::atomic<int> state{0}; // 0 idle, 1 running, 2 ready, -1 unavailable
    UINT depth = 0;
    Gpu64* targetGpu = nullptr;
    PTP_WORK work = nullptr;
    std::mutex guard;
    bool closed = false;

    static void CALLBACK compile(PTP_CALLBACK_INSTANCE, void* arg, PTP_WORK);
    void start(Gpu64* gpu, ID3D12GraphicsCommandList* l, UINT df);
    void close();
};

} // namespace v64::render
