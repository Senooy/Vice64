#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <d3d12.h>
#include <wrl/client.h>
#include <atomic>
#include <cstdint>

namespace v64::render {

// Occasional native depth-test sample. VODKA retains the upload per list.
// Only read the result after that list has retired. No GPU wait.
struct DepthProbe {
    Microsoft::WRL::ComPtr<ID3D12QueryHeap> query;
    Microsoft::WRL::ComPtr<ID3D12Resource> result;
    std::atomic<bool> retired{false};
    bool pending = false;
    bool disabled = false;
    bool useAge = false;
    uint64_t next = 0;
    uint64_t startedFrame = 0;

    struct Marker final : IUnknown {
        std::atomic<ULONG> refs{1};
        std::atomic<bool>* flag;

        explicit Marker(std::atomic<bool>* v) : flag(v) {}

        HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** out) override;
        ULONG STDMETHODCALLTYPE AddRef() override;
        ULONG STDMETHODCALLTYPE Release() override;
    };

    bool begin(ID3D12Device* device, ID3D12GraphicsCommandList* l, ID3D12Resource* holder,
               uint64_t frame, bool ageMode = false);
    void end(ID3D12GraphicsCommandList* l);
    void reset();
};

} // namespace v64::render
