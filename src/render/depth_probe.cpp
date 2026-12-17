#include "render/depth_probe.h"

#include <cstring>
#include <new>

#include "core/log.h"

namespace v64::render {

HRESULT STDMETHODCALLTYPE DepthProbe::Marker::QueryInterface(REFIID id, void** out) {
    if (!out) return E_POINTER;
    *out = nullptr;
    if (id != __uuidof(IUnknown)) return E_NOINTERFACE;
    *out = static_cast<IUnknown*>(this);
    AddRef();
    return S_OK;
}

ULONG STDMETHODCALLTYPE DepthProbe::Marker::AddRef() {
    return ++refs;
}

ULONG STDMETHODCALLTYPE DepthProbe::Marker::Release() {
    ULONG r = --refs;
    if (!r) {
        flag->store(true, std::memory_order_release);
        delete this;
    }
    return r;
}

bool DepthProbe::begin(ID3D12Device* device, ID3D12GraphicsCommandList* l, ID3D12Resource* holder,
                       uint64_t frame, bool ageMode) {
    if (disabled) return false;
    if (pending) {
        if (useAge) {
            if (frame < startedFrame + 6) return false;
        } else if (!retired.load(std::memory_order_acquire)) {
            return false;
        }
        pending = false;
        void* data = nullptr;
        D3D12_RANGE read{0, 8};
        if (SUCCEEDED(result->Map(0, &read, &data))) {
            uint64_t samples = 0;
            std::memcpy(&samples, data, 8);
            D3D12_RANGE empty{};
            result->Unmap(0, &empty);
            v64::logf("GPU depth samples passed=%llu", static_cast<unsigned long long>(samples));
        }
    }
    if (frame < next) return false;
    if (!query) {
        D3D12_QUERY_HEAP_DESC q{D3D12_QUERY_HEAP_TYPE_OCCLUSION, 1, 0};
        D3D12_HEAP_PROPERTIES heap{};
        heap.Type = D3D12_HEAP_TYPE_READBACK;
        heap.CreationNodeMask = heap.VisibleNodeMask = 1;
        D3D12_RESOURCE_DESC d{};
        d.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        d.Width = 8;
        d.Height = 1;
        d.DepthOrArraySize = 1;
        d.MipLevels = 1;
        d.SampleDesc.Count = 1;
        d.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        if (FAILED(device->CreateQueryHeap(&q, IID_PPV_ARGS(&query))) ||
            FAILED(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &d,
                                                   D3D12_RESOURCE_STATE_COPY_DEST, nullptr,
                                                   IID_PPV_ARGS(&result)))) {
            disabled = true;
            return false;
        }
    }
    useAge = ageMode;
    startedFrame = frame;
    if (!ageMode) {
        static const GUID tag = {
            0x95717624, 0x297e, 0x41fd,
            {0x8e, 0xb7, 0x11, 0xf3, 0xdc, 0x45, 0x97, 0xd1}
        };
        retired.store(false, std::memory_order_release);
        auto* m = new (std::nothrow) Marker(&retired);
        if (!m) return false;
        HRESULT hr = holder->SetPrivateDataInterface(tag, m);
        m->Release();
        if (FAILED(hr)) {
            disabled = true;
            return false;
        }
    }
    l->BeginQuery(query.Get(), D3D12_QUERY_TYPE_OCCLUSION, 0);
    next = frame + 60;
    pending = true;
    return true;
}

void DepthProbe::end(ID3D12GraphicsCommandList* l) {
    l->EndQuery(query.Get(), D3D12_QUERY_TYPE_OCCLUSION, 0);
    l->ResolveQueryData(query.Get(), D3D12_QUERY_TYPE_OCCLUSION, 0, 1, result.Get(), 0);
}

void DepthProbe::reset() {
    pending = false;
    next = 0;
    startedFrame = 0;
    retired.store(false, std::memory_order_relaxed);
}

} // namespace v64::render
