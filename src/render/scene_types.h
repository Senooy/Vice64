#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <d3d12.h>
#include <wrl/client.h>
#include <atomic>
#include <cfloat>
#include <climits>
#include <cstdint>

#include "core/math.h"

namespace v64::render {

struct Vertex64 {
    V relative;
    V normal;
    V color;
    float u = 0.0f;
    float v = 0.0f;
    float dx = 0.0f;
    float dy = 0.0f;
};

struct ShadowVert64 {
    V relative;
    float u = 0.0f;
    float v = 0.0f;
    float opacity = 0.0f;
};

static_assert(sizeof(Vertex64) == 52 && sizeof(ShadowVert64) == 24);

inline constexpr UINT SHADOW_GRID = 6;
inline constexpr UINT SHADOW_MAX_VERTS = SHADOW_GRID * SHADOW_GRID * 6; // 216 verts = 72 tris

inline constexpr UINT MAX_TRIS_64 = 3072;
inline constexpr UINT MAX_VERTS_64 = MAX_TRIS_64 * 3; // 9216 verts

inline constexpr UINT materialFormats[6] = {29, 28, 28, 28, 34, 28};

struct Scene64 {
    V right{}, up{}, fwd{};
    float scale = 1.0f;
    float nearZ = 0.1f;
    float farZ = 10000.0f;
    UINT count = 0;
    int generation = 0;
    UINT partnerStart = 0;
    UINT partnerCount = 0;
    Vertex64 data[MAX_VERTS_64]{};
    UINT shadowCount = 0;
    ShadowVert64 shadow[SHADOW_MAX_VERTS]{};
};

struct PoseOverride64 {
    bool active = false;
    bool hideShadow = false;
    V anchor{};
    V right{1.0f, 0.0f, 0.0f};
    V fwd{0.0f, 1.0f, 0.0f};
    V up{0.0f, 0.0f, 1.0f};
    float scale = 1.0f;
};

struct CameraConst64 {
    V x;
    float sx;
    V y;
    float sy;
    V z;
    float pad;
    float clip[4];
};
static_assert(sizeof(CameraConst64) == 64);

struct CmdOps64 {
    void (STDMETHODCALLTYPE* setPipelineState)(ID3D12GraphicsCommandList*, ID3D12PipelineState*) = nullptr;
    void (STDMETHODCALLTYPE* setGraphicsRootSignature)(ID3D12GraphicsCommandList*, ID3D12RootSignature*) = nullptr;
    void (STDMETHODCALLTYPE* setGraphicsRootSRV)(ID3D12GraphicsCommandList*, UINT, D3D12_GPU_VIRTUAL_ADDRESS) = nullptr;
    void (STDMETHODCALLTYPE* setGraphicsRoot32BitConstants)(ID3D12GraphicsCommandList*, UINT, UINT, const void*, UINT) = nullptr;
    void (STDMETHODCALLTYPE* iaSetPrimitiveTopology)(ID3D12GraphicsCommandList*, D3D_PRIMITIVE_TOPOLOGY) = nullptr;
    void (STDMETHODCALLTYPE* drawInstanced)(ID3D12GraphicsCommandList*, UINT, UINT, UINT, UINT) = nullptr;

    void setPSO(ID3D12GraphicsCommandList* l, ID3D12PipelineState* p) const {
        if (setPipelineState) setPipelineState(l, p);
        else l->SetPipelineState(p);
    }
    void setRS(ID3D12GraphicsCommandList* l, ID3D12RootSignature* r) const {
        if (setGraphicsRootSignature) setGraphicsRootSignature(l, r);
        else l->SetGraphicsRootSignature(r);
    }
    void setSRV(ID3D12GraphicsCommandList* l, UINT slot, D3D12_GPU_VIRTUAL_ADDRESS va) const {
        if (setGraphicsRootSRV) setGraphicsRootSRV(l, slot, va);
        else l->SetGraphicsRootShaderResourceView(slot, va);
    }
    void setConsts(ID3D12GraphicsCommandList* l, UINT slot, UINT n, const void* d, UINT off) const {
        if (setGraphicsRoot32BitConstants) setGraphicsRoot32BitConstants(l, slot, n, d, off);
        else l->SetGraphicsRoot32BitConstants(slot, n, d, off);
    }
    void setTopo(ID3D12GraphicsCommandList* l, D3D_PRIMITIVE_TOPOLOGY t) const {
        if (iaSetPrimitiveTopology) iaSetPrimitiveTopology(l, t);
        else l->IASetPrimitiveTopology(t);
    }
    void draw(ID3D12GraphicsCommandList* l, UINT v, UINT inst, UINT sv, UINT si) const {
        if (drawInstanced) drawInstanced(l, v, inst, sv, si);
        else l->DrawInstanced(v, inst, sv, si);
    }
};

struct RejectStats {
    std::atomic<unsigned> fmt{0};
    std::atomic<unsigned> flags{0};
    std::atomic<unsigned> vp{0};
    std::atomic<unsigned> warm{0};
    std::atomic<unsigned> notReady{0};
    std::atomic<unsigned> lockBusy{0};
    std::atomic<unsigned> dupFrame{0};
    std::atomic<unsigned> depthFmt{0};

    void dumpAndReset(const char* tag);
};

// Keep the *last rendered* screen-space projection for RT4 motion vectors.
// Compact 8-byte Projection (FLT_MAX sentinel for invalid) + single division per vertex.
struct History64 {
    struct Projection {
        float x = FLT_MAX;
        float y = 0.0f;
    };
    static_assert(sizeof(Projection) == 8);

    Projection prior[MAX_VERTS_64]{};
    Projection priorPartner[MAX_VERTS_64]{};
    UINT count = 0;
    UINT partnerCount = 0;
    int generation = 0;
    uint64_t token = UINT64_MAX;
    float width = 0.0f;
    float height = 0.0f;

    void update(Scene64& mesh, const D3D12_VIEWPORT& view, uint64_t frame, float mx, float my, int mvMode = 0);

    void reset() {
        count = 0;
        partnerCount = 0;
        generation = 0;
        token = UINT64_MAX;
        width = 0.0f;
        height = 0.0f;
    }
};

// Shared per-frame GPU snapshot so Z-prepass, G-buffer pass, and shadow pass share bit-identical transforms.
struct FrameSnapshot64 {
    uint64_t frame = UINT64_MAX;
    float w = 0.0f;
    float h = 0.0f;
    UINT count = 0;
    UINT shadowCount = 0;
    CameraConst64 cam{};
    Microsoft::WRL::ComPtr<ID3D12Resource> upload;
    D3D12_GPU_VIRTUAL_ADDRESS marioVA = 0;
    D3D12_GPU_VIRTUAL_ADDRESS shadowVA = 0;

    void clear() {
        frame = UINT64_MAX;
        w = 0.0f;
        h = 0.0f;
        count = 0;
        shadowCount = 0;
        marioVA = 0;
        shadowVA = 0;
        upload.Reset();
    }
};

} // namespace v64::render
