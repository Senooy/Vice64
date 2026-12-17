#include "render/gpu_pipeline.h"

#include <d3dcompiler.h>
#include <cstring>

#include "core/log.h"

namespace v64::render {

using Microsoft::WRL::ComPtr;

namespace {

// G-buffer layout verified against GTA VI PS_DeferredTextured (43e24028d4a1faef)
// and CS_GenerateMaterialMasks (f0c91b4d2578f5bf):
//   RT0 (R8G8B8A8_UNORM_SRGB): rgb = linear diffuse albedo, a = outMatId / 255.0 (0 = standard opaque PBR)
//   RT1 (R8G8B8A8_UNORM):      r = 1 - roughness (gloss), gba = 24-bit octahedral world normal
//   RT2 (R8G8B8A8_UNORM):      rgb = f0Enc (~0.142 dielectric), a = outMatParam (0.5 for matId 0)
//   RT3 (R8G8B8A8_UNORM):      r = encCurv (0.5 neutral), g = wetness (0 dry), ba = obj20 (0xFFFF none)
//   RT4 (R16G16_FLOAT):        prevScreenPos.xy - currScreenPos.xy in pixels
//   RT5 (R8G8B8A8_UNORM):      not written by PS_DeferredTextured (masked off by default; if written, w=1.0 dry)
constexpr char kMaterialHlsl[] = R"HLSL(
struct Vertex{float3 rel,n,col;float2 uv;float2 velocity;};
StructuredBuffer<Vertex> mesh:register(t0);
ByteAddressBuffer atlas:register(t1);
cbuffer Camera:register(b0){float4 right,up,forward,clipZ;};
struct Pixel{float4 pos:SV_Position;float3 n:NORMAL;float3 col:COLOR;float2 uv:TEXCOORD0;noperspective float2 velocity:TEXCOORD1;};
Pixel vs(uint idx:SV_VertexID){
 Vertex v=mesh[idx]; Pixel o;
 float z=dot(forward.xyz,v.rel);
 o.pos=float4(dot(right.xyz,v.rel)*right.w,dot(up.xyz,v.rel)*up.w,clipZ.x+clipZ.y*z,z);
 o.n=v.n;o.col=v.col;o.uv=v.uv;o.velocity=v.velocity;return o;
}
struct Surface{float4 albedo:SV_Target0;float4 normal:SV_Target1;float4 spec:SV_Target2;
 float4 extra:SV_Target3;float2 velocity:SV_Target4;float4 other:SV_Target5;};
Surface ps(Pixel i){
 Surface o;
 float3 rgb;
 if(i.uv.y>50.){
  uint slot=(uint)floor((i.uv.y+50.)/100.)-1u;
  float lv=saturate(i.uv.y-float(slot+1u)*100.);
  float lu=(slot==5u)?frac(i.uv.x):saturate(i.uv.x);
  float sz=(slot==0u||slot==3u||slot==5u)?32.:16.;
  uint tx=min((uint)(lu*sz),(uint)sz-1u);
  uint ty=min((uint)(lv*sz),(uint)sz-1u);
  uint t=atlas.Load(((64u+ty)*704u+slot*64u+tx)*4u);
  float3 trgb=float3(t&255,(t>>8)&255,(t>>16)&255)/255.;
  rgb=trgb*saturate(i.col);
 }else{
  uint2 xy=(uint2)clamp(i.uv*float2(704,64),0,float2(703,63));
  uint t=atlas.Load((xy.y*704+xy.x)*4);
  rgb=float3(t&255,(t>>8)&255,(t>>16)&255)/255.;
  rgb=lerp(saturate(i.col),rgb,(t>>24)/255.);
 }
 float3 nw=normalize(i.n);
 float invL1=rcp(max(.0001,abs(nw.x)+abs(nw.y)+abs(nw.z)));
 float2 oct=nw.xy*invL1;
 float negZ=saturate(-nw.z*invL1);
 oct.x+=(oct.x>=0.)?negZ:-negZ;
 oct.y+=(oct.y>=0.)?negZ:-negZ;
 uint2 b=(uint2)round(saturate(oct*.5+.5)*4095.);
 uint bits=b.x|(b.y<<12);
 float3 oct3=float3(bits&255,(bits>>8)&255,(bits>>16)&255)/255.;
 bool legacy=(clipZ.z>1.5);
 o.albedo=float4(pow(rgb,2.2)*.82,legacy?1.:0.);
 o.normal=float4(.20,oct3);
 o.spec=legacy?float4(.16,.16,.16,1.):float4(.142,.142,.142,.5);
 o.extra=legacy?float4(0,0,0,0):float4(.5,0.,1.,1.);
 o.velocity=(clipZ.w>.5)?float2(0,0):i.velocity;
 o.other=legacy?float4(0,0,0,0):float4(oct3,1.);
 return o;
}
)HLSL";

constexpr char kShadowMaterialHlsl[] = R"HLSL(
struct ShadowVert{float3 rel;float2 uv;float opacity;};
StructuredBuffer<ShadowVert> smesh:register(t0);
cbuffer Camera:register(b0){float4 right,up,forward,clipZ;};
struct ShadowPx{float4 pos:SV_Position;float2 uv:TEXCOORD0;float opacity:TEXCOORD1;};
ShadowPx vs(uint idx:SV_VertexID){
 ShadowVert v=smesh[idx]; ShadowPx o;
 float z=dot(forward.xyz,v.rel);
 o.pos=float4(dot(right.xyz,v.rel)*right.w,dot(up.xyz,v.rel)*up.w,clipZ.x+clipZ.y*z,z);
 o.uv=v.uv;o.opacity=v.opacity;return o;
}
float4 ps(ShadowPx i):SV_Target0{
 float r2=dot(i.uv,i.uv);
 if(r2>=1.0)discard;
 float edge=smoothstep(1.0,0.12,r2);
 float core=exp(-2.8*r2);
 float a=saturate(edge*(0.45+0.55*core)*i.opacity);
 return float4(0,0,0,a);
}
)HLSL";

} // namespace

HRESULT Gpu64::upload(const void* src, size_t size, ComPtr<ID3D12Resource>& buffer) {
    D3D12_HEAP_PROPERTIES heap{};
    heap.Type = D3D12_HEAP_TYPE_UPLOAD;
    heap.CreationNodeMask = heap.VisibleNodeMask = 1;
    D3D12_RESOURCE_DESC desc{};
    desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    desc.Width = size;
    desc.Height = 1;
    desc.DepthOrArraySize = 1;
    desc.MipLevels = 1;
    desc.SampleDesc.Count = 1;
    desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    HRESULT hr = device->CreateCommittedResource(
        &heap, D3D12_HEAP_FLAG_NONE, &desc,
        D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&buffer));
    if (FAILED(hr)) return hr;
    void* dst = nullptr;
    D3D12_RANGE empty{};
    hr = buffer->Map(0, &empty, &dst);
    if (FAILED(hr)) return hr;
    std::memcpy(dst, src, size);
    buffer->Unmap(0, nullptr);
    return S_OK;
}

HRESULT Gpu64::ensureAtlas(const void* src, size_t size) {
    if (atlas && atlasVA != 0) return S_OK;
    if (!src || size == 0) return E_INVALIDARG;
    HRESULT hr = upload(src, size, atlas);
    if (FAILED(hr)) return hr;
    atlasVA = atlas->GetGPUVirtualAddress();
    return S_OK;
}

HRESULT Gpu64::init(const UINT* formats, UINT df) {
    HRESULT hr = S_OK;
    D3D12_ROOT_PARAMETER args[3]{};
    args[0].ParameterType = args[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;
    args[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_VERTEX;
    args[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    args[1].Descriptor.ShaderRegister = 1;
    args[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    args[2].Constants.Num32BitValues = 16;
    D3D12_ROOT_SIGNATURE_DESC rd{3, args, 0, nullptr, D3D12_ROOT_SIGNATURE_FLAG_NONE};

    ComPtr<ID3DBlob> sig, err, vs, ps, svs, sps;
    hr = D3D12SerializeRootSignature(&rd, D3D_ROOT_SIGNATURE_VERSION_1, &sig, &err);
    if (FAILED(hr)) return hr;
    hr = device->CreateRootSignature(0, sig->GetBufferPointer(), sig->GetBufferSize(), IID_PPV_ARGS(&root));
    if (FAILED(hr)) return hr;

    for (int k = 0; k < 2; ++k) {
        hr = D3DCompile(kMaterialHlsl, sizeof(kMaterialHlsl) - 1, "Vice64", nullptr, nullptr,
                        k ? "ps" : "vs", k ? "ps_5_1" : "vs_5_1",
                        D3DCOMPILE_OPTIMIZATION_LEVEL3, 0,
                        k ? ps.GetAddressOf() : vs.GetAddressOf(),
                        err.ReleaseAndGetAddressOf());
        if (FAILED(hr)) {
            if (err) v64::logf("%s", static_cast<const char*>(err->GetBufferPointer()));
            return hr;
        }
    }
    for (int k = 0; k < 2; ++k) {
        hr = D3DCompile(kShadowMaterialHlsl, sizeof(kShadowMaterialHlsl) - 1, "Vice64Shadow", nullptr, nullptr,
                        k ? "ps" : "vs", k ? "ps_5_1" : "vs_5_1",
                        D3DCOMPILE_OPTIMIZATION_LEVEL3, 0,
                        k ? sps.GetAddressOf() : svs.GetAddressOf(),
                        err.ReleaseAndGetAddressOf());
        if (FAILED(hr)) {
            if (err) v64::logf("%s", static_cast<const char*>(err->GetBufferPointer()));
            return hr;
        }
    }

    D3D12_GRAPHICS_PIPELINE_STATE_DESC pso{};
    pso.pRootSignature = root.Get();
    pso.VS = {vs->GetBufferPointer(), vs->GetBufferSize()};
    pso.PS = {ps->GetBufferPointer(), ps->GetBufferSize()};
    pso.SampleMask = UINT_MAX;
    pso.SampleDesc.Count = 1;
    pso.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    pso.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    pso.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
    pso.RasterizerState.DepthClipEnable = TRUE;

    auto& ds = pso.DepthStencilState;
    ds.DepthEnable = TRUE;
    ds.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ALL;
    ds.DepthFunc = D3D12_COMPARISON_FUNC_GREATER_EQUAL;
    const bool hasStencil = (df == DXGI_FORMAT_D32_FLOAT_S8X24_UINT || df == DXGI_FORMAT_D24_UNORM_S8_UINT);
    ds.StencilEnable = hasStencil ? TRUE : FALSE;
    ds.StencilReadMask = 0xFF;
    ds.StencilWriteMask = 0xFF;
    ds.FrontFace = ds.BackFace = {
        D3D12_STENCIL_OP_KEEP,
        D3D12_STENCIL_OP_KEEP,
        hasStencil ? D3D12_STENCIL_OP_ZERO : D3D12_STENCIL_OP_KEEP,
        D3D12_COMPARISON_FUNC_ALWAYS
    };

    pso.NumRenderTargets = 6;
    for (UINT i = 0; i < 6; ++i) pso.RTVFormats[i] = static_cast<DXGI_FORMAT>(formats[i]);
    pso.DSVFormat = static_cast<DXGI_FORMAT>(df);
    pso.BlendState.IndependentBlendEnable = TRUE;
    for (UINT i = 0; i < 6; ++i) {
        auto& b = pso.BlendState.RenderTarget[i];
        b.SrcBlend = b.SrcBlendAlpha = D3D12_BLEND_ONE;
        b.DestBlend = b.DestBlendAlpha = D3D12_BLEND_ZERO;
        b.BlendOp = b.BlendOpAlpha = D3D12_BLEND_OP_ADD;
        b.LogicOp = D3D12_LOGIC_OP_NOOP;
        b.RenderTargetWriteMask = (i == 5) ? 0 : D3D12_COLOR_WRITE_ENABLE_ALL;
    }

    hr = device->CreateGraphicsPipelineState(&pso, IID_PPV_ARGS(&pipeline));
    if (FAILED(hr)) return hr;

    D3D12_GRAPHICS_PIPELINE_STATE_DESC kpso = pso;
    kpso.DepthStencilState.StencilEnable = FALSE;
    hr = device->CreateGraphicsPipelineState(&kpso, IID_PPV_ARGS(&pipelineKeepSt));
    if (FAILED(hr)) return hr;

    D3D12_GRAPHICS_PIPELINE_STATE_DESC rpso = pso;
    rpso.DepthStencilState.FrontFace = rpso.DepthStencilState.BackFace = {
        D3D12_STENCIL_OP_KEEP,
        D3D12_STENCIL_OP_KEEP,
        hasStencil ? D3D12_STENCIL_OP_REPLACE : D3D12_STENCIL_OP_KEEP,
        D3D12_COMPARISON_FUNC_ALWAYS
    };
    hr = device->CreateGraphicsPipelineState(&rpso, IID_PPV_ARGS(&pipelineReplSt));
    if (FAILED(hr)) return hr;

    pso.BlendState.RenderTarget[4].RenderTargetWriteMask = 0;
    hr = device->CreateGraphicsPipelineState(&pso, IID_PPV_ARGS(&pipelineMaskMV));
    if (FAILED(hr)) return hr;

    pso.BlendState.RenderTarget[4].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
    pso.BlendState.RenderTarget[5].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
    hr = device->CreateGraphicsPipelineState(&pso, IID_PPV_ARGS(&pipelineAll));
    if (FAILED(hr)) return hr;

    // Ground shadow PSOs: multiplicative darken on RT0.rgb ONLY, reversed-Z positive depth bias
    // so the shadow never clips into rough asphalt/curbs while still failing depth against Mario's body.
    D3D12_GRAPHICS_PIPELINE_STATE_DESC spso = pso;
    spso.VS = {svs->GetBufferPointer(), svs->GetBufferSize()};
    spso.PS = {sps->GetBufferPointer(), sps->GetBufferSize()};
    spso.RasterizerState.DepthBias = 400;
    spso.RasterizerState.SlopeScaledDepthBias = 3.0f;
    spso.RasterizerState.DepthBiasClamp = 0.004f;
    spso.DepthStencilState.DepthEnable = TRUE;
    spso.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ZERO;
    spso.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_GREATER_EQUAL;
    spso.DepthStencilState.StencilEnable = FALSE;
    for (UINT i = 0; i < 6; ++i) {
        auto& b = spso.BlendState.RenderTarget[i];
        b.BlendEnable = (i == 0) ? TRUE : FALSE;
        b.SrcBlend = D3D12_BLEND_ZERO;
        b.DestBlend = D3D12_BLEND_INV_SRC_ALPHA;
        b.BlendOp = D3D12_BLEND_OP_ADD;
        b.SrcBlendAlpha = D3D12_BLEND_ZERO;
        b.DestBlendAlpha = D3D12_BLEND_ONE;
        b.BlendOpAlpha = D3D12_BLEND_OP_ADD;
        b.RenderTargetWriteMask = (i == 0)
            ? (D3D12_COLOR_WRITE_ENABLE_RED | D3D12_COLOR_WRITE_ENABLE_GREEN | D3D12_COLOR_WRITE_ENABLE_BLUE)
            : 0;
    }
    hr = device->CreateGraphicsPipelineState(&spso, IID_PPV_ARGS(&pipelineShadow));
    if (FAILED(hr)) return hr;

    D3D12_GRAPHICS_PIPELINE_STATE_DESC hpso = spso;
    hpso.NumRenderTargets = 1;
    for (UINT i = 1; i < 6; ++i) hpso.RTVFormats[i] = DXGI_FORMAT_UNKNOWN;
    hpso.RTVFormats[0] = DXGI_FORMAT_R16G16B16A16_FLOAT;
    hr = device->CreateGraphicsPipelineState(&hpso, IID_PPV_ARGS(&pipelineShadowHdr10));
    if (FAILED(hr)) return hr;

    hpso.RTVFormats[0] = DXGI_FORMAT_R11G11B10_FLOAT;
    hr = device->CreateGraphicsPipelineState(&hpso, IID_PPV_ARGS(&pipelineShadowHdr26));
    if (FAILED(hr)) return hr;

    D3D12_GRAPHICS_PIPELINE_STATE_DESC dpso = pso;
    dpso.PS = {nullptr, 0};
    dpso.NumRenderTargets = 0;
    for (UINT i = 0; i < 6; ++i) dpso.RTVFormats[i] = DXGI_FORMAT_UNKNOWN;
    hr = device->CreateGraphicsPipelineState(&dpso, IID_PPV_ARGS(&pipelineDepth));
    if (FAILED(hr)) return hr;

    dpso.DepthStencilState.StencilEnable = FALSE;
    hr = device->CreateGraphicsPipelineState(&dpso, IID_PPV_ARGS(&pipelineDepthKeep));
    if (FAILED(hr)) return hr;

    depth = df;
    return S_OK;
}

bool UploadRing64::allocSlot(ID3D12Device* device, UINT idx) {
    if (bufs[idx] && mapped[idx]) return true;
    if (!device) return false;
    D3D12_HEAP_PROPERTIES heap{};
    heap.Type = D3D12_HEAP_TYPE_UPLOAD;
    heap.CreationNodeMask = heap.VisibleNodeMask = 1;
    D3D12_RESOURCE_DESC desc{};
    desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    desc.Width = TOTAL_BYTES;
    desc.Height = 1;
    desc.DepthOrArraySize = 1;
    desc.MipLevels = 1;
    desc.SampleDesc.Count = 1;
    desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    ComPtr<ID3D12Resource> buf;
    if (FAILED(device->CreateCommittedResource(
            &heap, D3D12_HEAP_FLAG_NONE, &desc,
            D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&buf)))) {
        return false;
    }
    void* ptr = nullptr;
    D3D12_RANGE empty{};
    if (FAILED(buf->Map(0, &empty, &ptr))) return false;
    gpuVA[idx] = buf->GetGPUVirtualAddress();
    bufs[idx] = std::move(buf);
    mapped[idx] = static_cast<uint8_t*>(ptr);
    return true;
}

bool UploadRing64::write(ID3D12Device* device,
                         const Vertex64* marioVerts, UINT marioCount,
                         const ShadowVert64* shadowVerts, UINT shadowCount,
                         ComPtr<ID3D12Resource>& outBuf,
                         D3D12_GPU_VIRTUAL_ADDRESS& outMarioVA,
                         D3D12_GPU_VIRTUAL_ADDRESS& outShadowVA) {
    const UINT idx = (cursor++) & (SLOTS - 1);
    if (!allocSlot(device, idx)) return false;
    std::memcpy(mapped[idx], marioVerts, sizeof(Vertex64) * marioCount);
    if (shadowCount > 0) {
        std::memcpy(mapped[idx] + SHADOW_OFFSET, shadowVerts, sizeof(ShadowVert64) * shadowCount);
    }
    outBuf = bufs[idx];
    outMarioVA = gpuVA[idx];
    outShadowVA = gpuVA[idx] + SHADOW_OFFSET;
    return true;
}

void UploadRing64::clear() {
    for (UINT i = 0; i < SLOTS; ++i) {
        if (bufs[i] && mapped[i]) {
            bufs[i]->Unmap(0, nullptr);
            mapped[i] = nullptr;
        }
        gpuVA[i] = 0;
        bufs[i].Reset();
    }
    cursor = 0;
}

void CALLBACK Prewarm::compile(PTP_CALLBACK_INSTANCE, void* arg, PTP_WORK) {
    auto* job = static_cast<Prewarm*>(arg);
    const ULONGLONG start = GetTickCount64();
    const HRESULT hr = job->targetGpu->init(materialFormats, job->depth);
    v64::logf("native pipeline hr=0x%08lx depth=%u prewarm_ms=%llu",
              hr, job->depth, static_cast<unsigned long long>(GetTickCount64() - start));
    job->state.store(SUCCEEDED(hr) ? 2 : -1, std::memory_order_release);
}

void Prewarm::start(Gpu64* gpu, ID3D12GraphicsCommandList* l, UINT df) {
    if (state.load(std::memory_order_acquire) != 0) return;
    std::lock_guard lock(guard);
    if (closed || state.load(std::memory_order_relaxed) != 0) return;
    targetGpu = gpu;
    depth = df;
    if (FAILED(l->GetDevice(IID_PPV_ARGS(&gpu->device)))) {
        state.store(-1, std::memory_order_release);
        return;
    }
    work = CreateThreadpoolWork(compile, this, nullptr);
    if (!work) {
        state.store(-1, std::memory_order_release);
        return;
    }
    state.store(1, std::memory_order_release);
    SubmitThreadpoolWork(work);
}

void Prewarm::close() {
    std::lock_guard lock(guard);
    closed = true;
    if (work) {
        WaitForThreadpoolWorkCallbacks(work, FALSE);
        CloseThreadpoolWork(work);
        work = nullptr;
    }
}

} // namespace v64::render
