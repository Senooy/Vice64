#include "render/d3d12_hook.h"

#include <immintrin.h>
#include <intrin.h>
#include <wrl/client.h>
#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <memory>
#include <mutex>
#include <unordered_map>

#include "core/config.h"
#include "core/log.h"
#include "render/scene_renderer.h"

namespace v64::render {

using Microsoft::WRL::ComPtr;

namespace {

constexpr UINT MAX_ROOT_SLOTS = 32;
constexpr UINT MAX_ROOT_CONSTS = 64;
constexpr size_t NUM_STRIPES = 64;
constexpr size_t CACHE_SLOTS = 16384; // power of two

enum PassKind : uint8_t {
    PASS_NONE = 0,
    PASS_OM6 = 1,
    PASS_HDR = 2,
    PASS_DEPTH = 3,
};

struct RtvInfo {
    UINT format = 0;
    uintptr_t resource = 0;
};

struct DsvInfo {
    UINT format = 0;
    UINT flags = 0;
    uintptr_t resource = 0;
};

inline uint64_t packRtv(UINT fmt, uintptr_t res) noexcept {
    return (static_cast<uint64_t>(fmt & 0xFFFFu) << 48) |
           (static_cast<uint64_t>(res) & 0x0000FFFFFFFFFFFFULL);
}

inline RtvInfo unpackRtv(uint64_t v) noexcept {
    return {static_cast<UINT>((v >> 48) & 0xFFFFu), static_cast<uintptr_t>(v & 0x0000FFFFFFFFFFFFULL)};
}

inline uint64_t packDsv(UINT fmt, UINT flags, uintptr_t res) noexcept {
    return (static_cast<uint64_t>(fmt & 0xFFu) << 56) |
           (static_cast<uint64_t>(flags & 0xFFu) << 48) |
           (static_cast<uint64_t>(res) & 0x0000FFFFFFFFFFFFULL);
}

inline DsvInfo unpackDsv(uint64_t v) noexcept {
    return {
        static_cast<UINT>((v >> 56) & 0xFFu),
        static_cast<UINT>((v >> 48) & 0xFFu),
        static_cast<uintptr_t>(v & 0x0000FFFFFFFFFFFFULL)
    };
}

template <typename K, typename Val>
struct StripedMap {
    struct Stripe {
        SRWLOCK lock = SRWLOCK_INIT;
        std::unordered_map<K, Val> map;
    };
    Stripe stripes[NUM_STRIPES];

    static size_t idx(K key) noexcept {
        uint64_t x = static_cast<uint64_t>(key);
        x ^= x >> 17;
        x *= 0xed5ad4bbULL;
        return static_cast<size_t>((x >> 11) & (NUM_STRIPES - 1));
    }

    void put(K key, Val val) {
        auto& s = stripes[idx(key)];
        AcquireSRWLockExclusive(&s.lock);
        s.map[key] = val;
        ReleaseSRWLockExclusive(&s.lock);
    }

    bool get(K key, Val& out) {
        auto& s = stripes[idx(key)];
        AcquireSRWLockShared(&s.lock);
        auto it = s.map.find(key);
        const bool ok = (it != s.map.end());
        if (ok) out = it->second;
        ReleaseSRWLockShared(&s.lock);
        return ok;
    }
};

// Lock-free 16,384-slot direct-mapped descriptor cache with StripedMap collision fallback.
// Zero locks and zero torn reads on the 99.9%+ non-colliding fast path.
struct DescriptorCache {
    struct Slot {
        std::atomic<SIZE_T> key{0};
        std::atomic<uint64_t> packed{0};
    };
    Slot slots[CACHE_SLOTS];
    StripedMap<SIZE_T, uint64_t> fallback;

    static constexpr SIZE_T kInitSentinel = 1;

    static size_t hashIndex(SIZE_T ptr) noexcept {
        return static_cast<size_t>((ptr >> 5) & (CACHE_SLOTS - 1));
    }

    void put(SIZE_T ptr, uint64_t val) {
        if (ptr <= kInitSentinel) {
            fallback.put(ptr, val);
            return;
        }
        Slot& sl = slots[hashIndex(ptr)];
        SIZE_T k = sl.key.load(std::memory_order_acquire);
        if (k == ptr) {
            sl.packed.store(val, std::memory_order_release);
            return;
        }
        if (k == 0) {
            SIZE_T expected = 0;
            if (sl.key.compare_exchange_strong(expected, kInitSentinel,
                                               std::memory_order_acq_rel,
                                               std::memory_order_acquire)) {
                sl.packed.store(val, std::memory_order_relaxed);
                sl.key.store(ptr, std::memory_order_release);
                return;
            }
            k = expected;
        }
        while (k == kInitSentinel) {
            _mm_pause();
            k = sl.key.load(std::memory_order_acquire);
        }
        if (k == ptr) {
            sl.packed.store(val, std::memory_order_release);
            return;
        }
        fallback.put(ptr, val);
    }

    __forceinline bool get(SIZE_T ptr, uint64_t& out) {
        if (ptr <= kInitSentinel) return fallback.get(ptr, out);
        Slot& sl = slots[hashIndex(ptr)];
        SIZE_T k = sl.key.load(std::memory_order_acquire);
        if (k == ptr) {
            out = sl.packed.load(std::memory_order_relaxed);
            return true;
        }
        if (k == 0) return false;
        while (k == kInitSentinel) {
            _mm_pause();
            k = sl.key.load(std::memory_order_acquire);
        }
        if (k == ptr) {
            out = sl.packed.load(std::memory_order_relaxed);
            return true;
        }
        return fallback.get(ptr, out);
    }
};

// Compact ~800-byte per-command-list state (11x smaller than legacy 8.9 KB; hot fields in cache line 0).
struct CmdListState {
    enum RootKind : uint8_t {
        RK_None = 0,
        RK_Table = 1,
        RK_Cbv = 2,
        RK_Srv = 3,
        RK_Uav = 4,
        RK_Constants = 5,
    };

    // Hot flags & pass classification (cache line 0)
    PassKind passKind = PASS_NONE;
    bool eligible = false;
    bool drewInPass = false;
    bool shadowPending = false;
    bool hasVp = false;
    bool hasScissor = false;
    bool hasTopology = false;
    bool trackingActive = false;

    UINT numRTVs = 0;
    UINT dsvFormat = 0;
    UINT dsvFlags = 0;
    D3D_PRIMITIVE_TOPOLOGY topology = D3D_PRIMITIVE_TOPOLOGY_UNDEFINED;
    uintptr_t rtv0Resource = 0;
    uintptr_t dsvResource = 0;
    uint64_t shadowFrame = 0;
    ID3D12PipelineState* pso = nullptr;
    ID3D12RootSignature* rootSig = nullptr;

    D3D12_VIEWPORT vp{};
    RECT scissor{};
    UINT rtvFormats[6]{};

    // Compact root argument tracking (O(1) reset, bit-scan restore)
    uint32_t rootMask = 0;
    uint8_t rootKind[MAX_ROOT_SLOTS]{};
    uint64_t rootVal[MAX_ROOT_SLOTS]{};

    // D3D12 architectural hard cap: 64 DWORDs total across the entire root signature.
    // Fast single-slot mode: constOwner == slot index => constData[off] directly.
    // Multi-slot fallback mode: constOwner == 0xFE => constSlot[k] + constOff[k] per bit k.
    uint64_t constMask = 0;
    uint32_t constData[MAX_ROOT_CONSTS]{};
    uint8_t constSlot[MAX_ROOT_CONSTS]{};
    uint8_t constOff[MAX_ROOT_CONSTS]{};
    uint8_t constOwner = 0xFF;

    __forceinline void clearRootArgs() noexcept {
        rootMask = 0;
        constMask = 0;
        constOwner = 0xFF;
    }

    void setConstantMulti(UINT idx, UINT val, UINT off) noexcept {
        if (constOwner != 0xFE) {
            uint64_t rem = constMask;
            while (rem) {
                unsigned long bit = 0;
                _BitScanForward64(&bit, rem);
                rem &= rem - 1;
                constSlot[bit] = constOwner;
                constOff[bit] = static_cast<uint8_t>(bit);
            }
            constOwner = 0xFE;
        }
        // Check if (idx, off) is already present
        uint64_t rem = constMask;
        while (rem) {
            unsigned long bit = 0;
            _BitScanForward64(&bit, rem);
            rem &= rem - 1;
            if (constSlot[bit] == static_cast<uint8_t>(idx) &&
                constOff[bit] == static_cast<uint8_t>(off)) {
                constData[bit] = val;
                return;
            }
        }
        // Allocate first free DWORD slot in 0..63
        const uint64_t freeBits = ~constMask;
        if (freeBits) {
            unsigned long bit = 0;
            _BitScanForward64(&bit, freeBits);
            constData[bit] = val;
            constSlot[bit] = static_cast<uint8_t>(idx);
            constOff[bit] = static_cast<uint8_t>(off);
            constMask |= (1ULL << bit);
        }
    }

    __forceinline void setConstant(UINT idx, UINT val, UINT off) noexcept {
        if (idx >= MAX_ROOT_SLOTS || off >= MAX_ROOT_CONSTS) return;
        rootKind[idx] = RK_Constants;
        rootMask |= (1u << idx);
        if (constOwner == 0xFF || constOwner == static_cast<uint8_t>(idx)) {
            constOwner = static_cast<uint8_t>(idx);
            constData[off] = val;
            constMask |= (1ULL << off);
        } else {
            setConstantMulti(idx, val, off);
        }
    }

    __forceinline void setConstants(UINT idx, UINT n, const void* src, UINT off) noexcept {
        if (idx >= MAX_ROOT_SLOTS || !src || n == 0 || off >= MAX_ROOT_CONSTS) return;
        const UINT count = std::min<UINT>(n, MAX_ROOT_CONSTS - off);
        const auto* u = static_cast<const uint32_t*>(src);
        rootKind[idx] = RK_Constants;
        rootMask |= (1u << idx);
        if (constOwner == 0xFF || constOwner == static_cast<uint8_t>(idx)) {
            constOwner = static_cast<uint8_t>(idx);
            std::memcpy(&constData[off], u, count * sizeof(uint32_t));
            const uint64_t bits = (count == 64) ? ~0ULL : (((1ULL << count) - 1ULL) << off);
            constMask |= bits;
        } else {
            for (UINT k = 0; k < count; ++k) {
                setConstantMulti(idx, u[k], off + k);
            }
        }
    }

    void resetCore(ID3D12PipelineState* initialPso, bool track) noexcept {
        passKind = PASS_NONE;
        eligible = false;
        drewInPass = false;
        shadowPending = false;
        hasVp = false;
        hasScissor = false;
        hasTopology = false;
        trackingActive = track;
        numRTVs = 0;
        dsvFormat = 0;
        dsvFlags = 0;
        topology = D3D_PRIMITIVE_TOPOLOGY_UNDEFINED;
        rtv0Resource = 0;
        dsvResource = 0;
        shadowFrame = 0;
        pso = initialPso;
        rootSig = nullptr;
        vp = {};
        scissor = {};
        std::memset(rtvFormats, 0, sizeof(rtvFormats));
        clearRootArgs();
    }
};

struct CmdListTable {
    struct Stripe {
        SRWLOCK lock = SRWLOCK_INIT;
        std::unordered_map<ID3D12GraphicsCommandList*, std::unique_ptr<CmdListState>> map;
    };
    Stripe stripes[NUM_STRIPES];

    struct Mru4 {
        ID3D12GraphicsCommandList* keys[4]{};
        CmdListState* vals[4]{};

        __forceinline CmdListState* find(ID3D12GraphicsCommandList* l) const noexcept {
            if (keys[0] == l) return vals[0];
            if (keys[1] == l) return vals[1];
            if (keys[2] == l) return vals[2];
            if (keys[3] == l) return vals[3];
            return nullptr;
        }

        __forceinline void insert(ID3D12GraphicsCommandList* l, CmdListState* s) noexcept {
            keys[3] = keys[2]; vals[3] = vals[2];
            keys[2] = keys[1]; vals[2] = vals[1];
            keys[1] = keys[0]; vals[1] = vals[0];
            keys[0] = l;       vals[0] = s;
        }
    };

    static Mru4& threadCache() noexcept {
        thread_local Mru4 cache{};
        return cache;
    }

    static size_t idx(ID3D12GraphicsCommandList* l) noexcept {
        const uintptr_t x = reinterpret_cast<uintptr_t>(l);
        return static_cast<size_t>(((x >> 4) ^ (x >> 11)) & (NUM_STRIPES - 1));
    }

    __forceinline CmdListState* tryGetFast(ID3D12GraphicsCommandList* l) {
        Mru4& mru = threadCache();
        if (CmdListState* hit = mru.find(l)) return hit;
        auto& s = stripes[idx(l)];
        AcquireSRWLockShared(&s.lock);
        auto it = s.map.find(l);
        CmdListState* ptr = (it != s.map.end()) ? it->second.get() : nullptr;
        ReleaseSRWLockShared(&s.lock);
        if (ptr) mru.insert(l, ptr);
        return ptr;
    }

    CmdListState* getOrCreate(ID3D12GraphicsCommandList* l) {
        Mru4& mru = threadCache();
        if (CmdListState* hit = mru.find(l)) return hit;
        auto& s = stripes[idx(l)];
        AcquireSRWLockShared(&s.lock);
        auto it = s.map.find(l);
        CmdListState* ptr = (it != s.map.end()) ? it->second.get() : nullptr;
        ReleaseSRWLockShared(&s.lock);
        if (!ptr) {
            AcquireSRWLockExclusive(&s.lock);
            auto& slot = s.map[l];
            if (!slot) slot = std::make_unique<CmdListState>();
            ptr = slot.get();
            ReleaseSRWLockExclusive(&s.lock);
        }
        mru.insert(l, ptr);
        return ptr;
    }
};

// Process-wide D3D12 hook state
DescriptorCache rtvCache;
DescriptorCache dsvCache;
CmdListTable cmdTable;

std::atomic<SceneRenderer*> gHookRenderer{nullptr};

// Scene tracking shared across all 8 VODKA recording threads
std::atomic<uintptr_t> sceneDepthRes{0};
std::atomic<ULONGLONG> lastSceneDepthSeenMs{0};
std::atomic<UINT> sceneW{0};
std::atomic<UINT> sceneH{0};

std::atomic<uint64_t> standaloneFrame{100};
std::atomic<bool> hdrPassedSinceGbuf{true};
std::atomic<bool> clearDepthNewFrame{false};
std::atomic<uint32_t> clearDepthLogCount{0};
std::atomic<uint32_t> om6LogCount{0};
std::atomic<ULONGLONG> lastGbufFrameMs{0};
std::mutex gbufFrameLock;

std::atomic<int> anyShadowPending{0};
std::atomic<UINT> rtvIncrementSize{32};
std::atomic<bool> deviceHooked{false};
std::atomic<uint32_t> openVtablesPatched{0};
std::atomic<uint32_t> closedVtablesPatched{0};
std::mutex hookInstallLock;

// Cached already-RW heap vtable page bases (protected by hookInstallLock) to skip redundant VirtualProtect calls.
constexpr uint32_t kMaxRwPages = 64;
uintptr_t rwPages[kMaxRwPages]{};
uint32_t rwPageCount = 0;

bool isPageKnownRW(const void* addr, size_t len) {
    const uintptr_t p0 = reinterpret_cast<uintptr_t>(addr) & ~uintptr_t(0xFFF);
    const uintptr_t p1 = (reinterpret_cast<uintptr_t>(addr) + len - 1) & ~uintptr_t(0xFFF);
    auto checkOne = [](uintptr_t page) -> bool {
        for (uint32_t i = 0; i < rwPageCount; ++i) {
            if (rwPages[i] == page) return true;
        }
        MEMORY_BASIC_INFORMATION mbi{};
        if (VirtualQuery(reinterpret_cast<LPCVOID>(page), &mbi, sizeof(mbi)) == sizeof(mbi)) {
            const DWORD prot = mbi.Protect & 0xFFu;
            if (prot == PAGE_READWRITE || prot == PAGE_EXECUTE_READWRITE) {
                if (rwPageCount < kMaxRwPages) rwPages[rwPageCount++] = page;
                return true;
            }
        }
        return false;
    };
    return checkOne(p0) && (p1 == p0 || checkOne(p1));
}

__forceinline SceneRenderer* activeRenderer() noexcept {
    if (SceneRenderer* r = gHookRenderer.load(std::memory_order_acquire)) return r;
    return getActiveExportRenderer();
}

__forceinline bool hookWorkNeeded(const SceneRenderer* r) noexcept {
    return r && !r->patchedHostActive.load(std::memory_order_relaxed) &&
           (r->ready.load(std::memory_order_relaxed) ||
            r->warm.state.load(std::memory_order_relaxed) == 0);
}

__forceinline bool isTrackingEnabled() noexcept {
    const SceneRenderer* r = activeRenderer();
    return r && r->ready.load(std::memory_order_relaxed) &&
           !r->patchedHostActive.load(std::memory_order_relaxed);
}

__forceinline void setShadowPending(CmdListState* s, uint64_t frame) noexcept {
    if (!s->shadowPending) {
        s->shadowPending = true;
        anyShadowPending.fetch_add(1, std::memory_order_relaxed);
    }
    s->shadowFrame = frame;
}

__forceinline void clearShadowPending(CmdListState* s) noexcept {
    if (s->shadowPending) {
        s->shadowPending = false;
        anyShadowPending.fetch_sub(1, std::memory_order_relaxed);
    }
}

__forceinline void resetCmdState(CmdListState* s, ID3D12PipelineState* initPso, bool track) noexcept {
    if (s->shadowPending) {
        anyShadowPending.fetch_sub(1, std::memory_order_relaxed);
    }
    s->resetCore(initPso, track);
}

__forceinline void updateEligibility(CmdListState* s) noexcept {
    s->eligible = (s->passKind != PASS_NONE) && !s->drewInPass &&
                  s->hasVp && s->hasScissor &&
                  s->vp.Width >= 640.0f && s->vp.Height >= 360.0f &&
                  s->vp.TopLeftX == 0.0f && s->vp.TopLeftY == 0.0f &&
                  s->scissor.left <= 0 && s->scissor.top <= 0 &&
                  s->scissor.right >= static_cast<LONG>(s->vp.Width - 1.0f) &&
                  s->scissor.bottom >= static_cast<LONG>(s->vp.Height - 1.0f);
}

inline uint64_t currentHookFrame() noexcept {
    return standaloneFrame.load(std::memory_order_acquire);
}

// Definitive Princess Peach duplication fix:
// Advance GPU frame ID strictly ONCE per real GPU frame, NEVER from ClearDSV during concurrent OM6 passes:
//  1. hdrPassedSinceGbuf == true (set strictly on the READ_ONLY_DEPTH HDR forward pass), OR
//  2. clearDepthNewFrame == true ONLY when hdrForwardSeen == false (offline test-native.exe path), OR
//  3. >=100 ms failsafe (so a 33ms 30 FPS frame or 80ms hitch NEVER splits mid-G-buffer).
uint64_t currentGbufHookFrame(const SceneRenderer* r) {
    auto shouldAdvance = [&]() -> bool {
        if (hdrPassedSinceGbuf.load(std::memory_order_acquire)) return true;
        if (!r->hdrForwardSeen.load(std::memory_order_acquire) &&
            clearDepthNewFrame.load(std::memory_order_acquire)) {
            return true;
        }
        const ULONGLONG last = lastGbufFrameMs.load(std::memory_order_relaxed);
        return (last == 0) || (GetTickCount64() - last >= 100);
    };

    if (shouldAdvance()) {
        std::lock_guard g(gbufFrameLock);
        if (shouldAdvance()) {
            hdrPassedSinceGbuf.store(false, std::memory_order_relaxed);
            clearDepthNewFrame.store(false, std::memory_order_relaxed);
            lastGbufFrameMs.store(GetTickCount64(), std::memory_order_relaxed);
            return standaloneFrame.fetch_add(1, std::memory_order_acq_rel) + 1;
        }
    }
    return standaloneFrame.load(std::memory_order_acquire);
}

inline uint64_t defaultMotionFactors() noexcept {
    const float f[2] = {1.0f, 1.0f};
    uint64_t bits = 0;
    std::memcpy(&bits, f, sizeof(bits));
    return bits;
}

// Saved original COM method pointers
using PFN_D3D12CreateDevice = HRESULT(WINAPI*)(IUnknown*, D3D_FEATURE_LEVEL, REFIID, void**);
using PFN_CreateCommandList = HRESULT(STDMETHODCALLTYPE*)(ID3D12Device*, UINT, D3D12_COMMAND_LIST_TYPE, ID3D12CommandAllocator*, ID3D12PipelineState*, REFIID, void**);
using PFN_CreateCommandList1 = HRESULT(STDMETHODCALLTYPE*)(ID3D12Device4*, UINT, D3D12_COMMAND_LIST_TYPE, D3D12_COMMAND_LIST_FLAGS, REFIID, void**);
using PFN_CreateRTV = void(STDMETHODCALLTYPE*)(ID3D12Device*, ID3D12Resource*, const D3D12_RENDER_TARGET_VIEW_DESC*, D3D12_CPU_DESCRIPTOR_HANDLE);
using PFN_CreateDSV = void(STDMETHODCALLTYPE*)(ID3D12Device*, ID3D12Resource*, const D3D12_DEPTH_STENCIL_VIEW_DESC*, D3D12_CPU_DESCRIPTOR_HANDLE);

using PFN_Close = HRESULT(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*);
using PFN_Reset = HRESULT(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*, ID3D12CommandAllocator*, ID3D12PipelineState*);
using PFN_DrawInstanced = void(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*, UINT, UINT, UINT, UINT);
using PFN_DrawIndexedInstanced = void(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*, UINT, UINT, UINT, INT, UINT);
using PFN_Dispatch = void(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*, UINT, UINT, UINT);
using PFN_IASetPrimitiveTopology = void(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*, D3D_PRIMITIVE_TOPOLOGY);
using PFN_RSSetViewports = void(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*, UINT, const D3D12_VIEWPORT*);
using PFN_RSSetScissorRects = void(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*, UINT, const D3D12_RECT*);
using PFN_SetPipelineState = void(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*, ID3D12PipelineState*);
using PFN_ResourceBarrier = void(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*, UINT, const D3D12_RESOURCE_BARRIER*);
using PFN_SetGraphicsRootSignature = void(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*, ID3D12RootSignature*);
using PFN_SetGraphicsRootDescriptorTable = void(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*, UINT, D3D12_GPU_DESCRIPTOR_HANDLE);
using PFN_SetGraphicsRoot32BitConstant = void(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*, UINT, UINT, UINT);
using PFN_SetGraphicsRoot32BitConstants = void(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*, UINT, UINT, const void*, UINT);
using PFN_SetGraphicsRootCBV = void(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*, UINT, D3D12_GPU_VIRTUAL_ADDRESS);
using PFN_SetGraphicsRootSRV = void(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*, UINT, D3D12_GPU_VIRTUAL_ADDRESS);
using PFN_SetGraphicsRootUAV = void(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*, UINT, D3D12_GPU_VIRTUAL_ADDRESS);
using PFN_OMSetRenderTargets = void(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*, UINT, const D3D12_CPU_DESCRIPTOR_HANDLE*, BOOL, const D3D12_CPU_DESCRIPTOR_HANDLE*);
using PFN_ClearDSV = void(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*, D3D12_CPU_DESCRIPTOR_HANDLE, D3D12_CLEAR_FLAGS, FLOAT, UINT8, UINT, const D3D12_RECT*);
using PFN_ExecuteIndirect = void(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*, ID3D12CommandSignature*, UINT, ID3D12Resource*, UINT64, ID3D12Resource*, UINT64);
using PFN_DispatchMesh = void(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList6*, UINT, UINT, UINT);
using PFN_Barrier = void(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList7*, UINT32, const D3D12_BARRIER_GROUP*);

void** iatCreateDeviceSlot = nullptr;
PFN_D3D12CreateDevice origD3D12CreateDevice = nullptr;

PFN_CreateCommandList origCreateCommandList = nullptr;
PFN_CreateCommandList1 origCreateCommandList1 = nullptr;
PFN_CreateRTV origCreateRTV = nullptr;
PFN_CreateDSV origCreateDSV = nullptr;

PFN_Close origClose = nullptr;
PFN_Reset origResetOpen = nullptr;
PFN_Reset origResetClosed = nullptr;
PFN_DrawInstanced origDrawInstanced = nullptr;
PFN_DrawIndexedInstanced origDrawIndexedInstanced = nullptr;
PFN_Dispatch origDispatch = nullptr;
PFN_IASetPrimitiveTopology origIASetPrimitiveTopology = nullptr;
PFN_RSSetViewports origRSSetViewports = nullptr;
PFN_RSSetScissorRects origRSSetScissorRects = nullptr;
PFN_SetPipelineState origSetPipelineState = nullptr;
PFN_ResourceBarrier origResourceBarrier = nullptr;
PFN_SetGraphicsRootSignature origSetGraphicsRootSignature = nullptr;
PFN_SetGraphicsRootDescriptorTable origSetGraphicsRootDescriptorTable = nullptr;
PFN_SetGraphicsRoot32BitConstant origSetGraphicsRoot32BitConstant = nullptr;
PFN_SetGraphicsRoot32BitConstants origSetGraphicsRoot32BitConstants = nullptr;
PFN_SetGraphicsRootCBV origSetGraphicsRootCBV = nullptr;
PFN_SetGraphicsRootSRV origSetGraphicsRootSRV = nullptr;
PFN_SetGraphicsRootUAV origSetGraphicsRootUAV = nullptr;
PFN_OMSetRenderTargets origOMSetRenderTargets = nullptr;
PFN_ClearDSV origClearDSV = nullptr;
PFN_ExecuteIndirect origExecuteIndirect = nullptr;
PFN_DispatchMesh origDispatchMesh = nullptr;
PFN_Barrier origBarrier = nullptr;

void syncDirectCmdOps(SceneRenderer* r) {
    if (!r) return;
    if (origSetPipelineState) r->directCmdOps.setPipelineState = origSetPipelineState;
    if (origSetGraphicsRootSignature) r->directCmdOps.setGraphicsRootSignature = origSetGraphicsRootSignature;
    if (origSetGraphicsRootSRV) r->directCmdOps.setGraphicsRootSRV = origSetGraphicsRootSRV;
    if (origSetGraphicsRoot32BitConstants) r->directCmdOps.setGraphicsRoot32BitConstants = origSetGraphicsRoot32BitConstants;
    if (origIASetPrimitiveTopology) r->directCmdOps.iaSetPrimitiveTopology = origIASetPrimitiveTopology;
    if (origDrawInstanced) r->directCmdOps.drawInstanced = origDrawInstanced;
}

void restoreGraphicsState(ID3D12GraphicsCommandList* l, const CmdListState& s) {
    if (s.rootSig && origSetGraphicsRootSignature) {
        origSetGraphicsRootSignature(l, s.rootSig);
        uint32_t rem = s.rootMask;
        while (rem) {
            unsigned long idx = 0;
            _BitScanForward(&idx, rem);
            rem &= rem - 1;
            switch (s.rootKind[idx]) {
            case CmdListState::RK_Table:
                if (origSetGraphicsRootDescriptorTable) {
                    origSetGraphicsRootDescriptorTable(l, idx, D3D12_GPU_DESCRIPTOR_HANDLE{s.rootVal[idx]});
                }
                break;
            case CmdListState::RK_Cbv:
                if (origSetGraphicsRootCBV) origSetGraphicsRootCBV(l, idx, s.rootVal[idx]);
                break;
            case CmdListState::RK_Srv:
                if (origSetGraphicsRootSRV) origSetGraphicsRootSRV(l, idx, s.rootVal[idx]);
                break;
            case CmdListState::RK_Uav:
                if (origSetGraphicsRootUAV) origSetGraphicsRootUAV(l, idx, s.rootVal[idx]);
                break;
            case CmdListState::RK_Constants:
                if (s.constMask) {
                    if (s.constOwner == static_cast<uint8_t>(idx) && origSetGraphicsRoot32BitConstants) {
                        uint64_t cm = s.constMask;
                        while (cm) {
                            unsigned long start = 0;
                            _BitScanForward64(&start, cm);
                            const uint64_t shifted = cm >> start;
                            unsigned long runLen = 0;
                            if (_BitScanForward64(&runLen, ~shifted)) {
                                // runLen consecutive 1-bits
                            } else {
                                runLen = 64u - start;
                            }
                            origSetGraphicsRoot32BitConstants(l, idx, runLen, &s.constData[start], start);
                            const uint64_t clearMask = (runLen == 64u) ? ~0ULL : (((1ULL << runLen) - 1ULL) << start);
                            cm &= ~clearMask;
                        }
                    } else if (s.constOwner == 0xFE && origSetGraphicsRoot32BitConstant) {
                        uint64_t cm = s.constMask;
                        while (cm) {
                            unsigned long bit = 0;
                            _BitScanForward64(&bit, cm);
                            cm &= cm - 1;
                            if (s.constSlot[bit] == static_cast<uint8_t>(idx)) {
                                origSetGraphicsRoot32BitConstant(l, idx, s.constData[bit], s.constOff[bit]);
                            }
                        }
                    }
                }
                break;
            default:
                break;
            }
        }
    }
    if (s.pso && origSetPipelineState) origSetPipelineState(l, s.pso);
    if (s.hasTopology && s.topology != D3D_PRIMITIVE_TOPOLOGY_UNDEFINED && origIASetPrimitiveTopology) {
        origIASetPrimitiveTopology(l, s.topology);
    }
}

void flushShadowIfPending(ID3D12GraphicsCommandList* l, CmdListState* s, bool restoreAfter) {
    if (!s || !s->shadowPending) return;
    const uint64_t shFrame = s->shadowFrame;
    clearShadowPending(s);
    SceneRenderer* r = activeRenderer();
    if (!r || r->patchedHostActive.load(std::memory_order_relaxed)) return;
    if (!s->hasVp || !s->hasScissor) return;
    if (r->renderShadowCore(l, r->directCmdOps, shFrame, s->dsvFormat, s->vp, s->scissor, 0, s->rtv0Resource)) {
        if (restoreAfter) restoreGraphicsState(l, *s);
    }
}

void logDistinctFullPass(UINT numRTVs, const UINT* fmts, UINT df, UINT flags, bool sameDepth) {
    static std::mutex logLock;
    static uint64_t seen[16]{};
    static int seenN = 0;
    if (seenN >= 14) return;
    const uint64_t key =
        (static_cast<uint64_t>(numRTVs) << 56) |
        (static_cast<uint64_t>(fmts[0] & 0xFFu) << 48) |
        (static_cast<uint64_t>(fmts[1] & 0xFFu) << 40) |
        (static_cast<uint64_t>(df & 0xFFu) << 32) |
        (static_cast<uint64_t>(flags & 0xFu) << 28) |
        (static_cast<uint64_t>(sameDepth ? 1u : 0u) << 24);
    for (int i = 0; i < seenN; ++i) {
        if (seen[i] == key) return;
    }
    std::lock_guard g(logLock);
    for (int i = 0; i < seenN; ++i) {
        if (seen[i] == key) return;
    }
    if (seenN < 14) {
        seen[seenN++] = key;
        v64::logf("d3d12 pass: rts=%u rt0=%u rt1=%u df=%u flags=%u sameDepth=%d",
                  numRTVs, fmts[0], fmts[1], df, flags, static_cast<int>(sameDepth));
    }
}

void maybeInjectOnDraw(SceneRenderer* r, ID3D12GraphicsCommandList* l, CmdListState* s) {
    if (!s || s->drewInPass) {
        if (s) s->eligible = false;
        return;
    }
    if (r->patchedHostActive.load(std::memory_order_relaxed)) {
        s->eligible = false;
        return;
    }

    const uint64_t factors = defaultMotionFactors();
    const uintptr_t wantDepth = sceneDepthRes.load(std::memory_order_relaxed);
    const UINT ww = sceneW.load(std::memory_order_relaxed);
    const UINT wh = sceneH.load(std::memory_order_relaxed);
    const bool matchSize = (ww != 0 && static_cast<UINT>(s->vp.Width) == ww && static_cast<UINT>(s->vp.Height) == wh);
    const bool sameDepth = (wantDepth != 0 && s->dsvResource == wantDepth);

    if (matchSize && s->dsvResource != 0) {
        logDistinctFullPass(s->numRTVs, s->rtvFormats, s->dsvFormat, s->dsvFlags, sameDepth);
    }

    // 1) Post-lighting HDR forward pass: STRICTLY READ_ONLY_DEPTH ((dsvFlags & 1) != 0)
    //    with 1 RT (R16G16B16A16_FLOAT=10 or R11G11B10_FLOAT=26) matching main scene size & depth.
    if (s->passKind == PASS_HDR) {
        if ((s->dsvFlags & 1u) != 0 && matchSize && sameDepth &&
            s->numRTVs == 1 && (s->rtvFormats[0] == 10 || s->rtvFormats[0] == 26)) {
            hdrPassedSinceGbuf.store(true, std::memory_order_release);
            if (!r->hdrForwardSeen.load(std::memory_order_relaxed)) {
                r->hdrForwardSeen.store(true, std::memory_order_release);
                v64::logf("d3d12 hook: HDR forward shadow pass locked (rt0=%u df=%u flags=%u rtv0=0x%llx)",
                          s->rtvFormats[0], s->dsvFormat, s->dsvFlags,
                          static_cast<unsigned long long>(s->rtv0Resource));
            }
            if (s->trackingActive && r->ready.load(std::memory_order_relaxed)) {
                const uint64_t frame = currentHookFrame();
                if (r->renderShadowCore(l, r->directCmdOps, frame, s->dsvFormat, s->vp, s->scissor,
                                        s->rtvFormats[0], s->rtv0Resource)) {
                    restoreGraphicsState(l, *s);
                }
            }
        }
        s->drewInPass = true;
        s->eligible = false;
        return;
    }

    // 2) Main 6-RT G-buffer pass (writable depth, matching GTA VI materialFormats).
    if (s->passKind == PASS_OM6) {
        const ULONGLONG nowMs = GetTickCount64();
        // Reject secondary OM6 passes with a different DSV resource once sceneDepthRes is locked
        // (with automatic unlock if locked depth hasn't been seen for >250ms, e.g., resolution change).
        if (wantDepth != 0 && s->dsvResource != 0 && s->dsvResource != wantDepth) {
            const ULONGLONG lastSeen = lastSceneDepthSeenMs.load(std::memory_order_relaxed);
            if (lastSeen != 0 && (nowMs - lastSeen) <= 250) {
                s->drewInPass = true;
                s->eligible = false;
                return;
            }
        }

        if (s->vp.TopLeftX == 0.0f && s->vp.TopLeftY == 0.0f &&
            s->vp.Width >= 1024.0f && s->vp.Height >= 576.0f) {
            if (s->dsvResource != 0) {
                sceneDepthRes.store(s->dsvResource, std::memory_order_relaxed);
                lastSceneDepthSeenMs.store(nowMs, std::memory_order_relaxed);
            }
            sceneW.store(static_cast<UINT>(s->vp.Width), std::memory_order_relaxed);
            sceneH.store(static_cast<UINT>(s->vp.Height), std::memory_order_relaxed);
        }

        // Allow PSO prewarm on the very first OM6 pass even before ready == true or trackingActive == true.
        if (r->warm.state.load(std::memory_order_acquire) == 0) {
            r->warm.start(&r->gpu, l, s->dsvFormat);
            s->drewInPass = true;
            s->eligible = false;
            return;
        }

        if (!r->ready.load(std::memory_order_relaxed) || !s->trackingActive) {
            s->drewInPass = true;
            s->eligible = false;
            return;
        }

        const uint64_t gbufFrame = currentGbufHookFrame(r);
        const bool allowMultiPass = (v64::config().multiPass.load(std::memory_order_relaxed) != 0);
        ID3D12Resource* keep = r->renderSceneCore(
            l, r->directCmdOps, gbufFrame, s->rtvFormats, s->dsvFormat, s->dsvFlags,
            &s->vp, &s->scissor, factors, false, allowMultiPass);
        if (keep) {
            keep->Release();
            restoreGraphicsState(l, *s);
            if (!r->hdrForwardSeen.load(std::memory_order_relaxed)) {
                setShadowPending(s, gbufFrame);
            }
        }
        s->drewInPass = true;
        s->eligible = false;
        return;
    }

    // 3) Depth-only Z-prepass (numRTVs == 0, writable depth, matching main scene depth & size).
    if (s->passKind == PASS_DEPTH) {
        if (sameDepth && matchSize && s->trackingActive && r->ready.load(std::memory_order_relaxed)) {
            const uint64_t frame = currentHookFrame();
            if (r->lastDepthFrame.load(std::memory_order_relaxed) == frame &&
                r->lastDepthRes.load(std::memory_order_relaxed) == s->dsvResource) {
                s->drewInPass = true;
                s->eligible = false;
                return;
            }
            ID3D12Resource* keep = r->renderDepthCore(
                l, r->directCmdOps, frame, s->dsvFormat, s->dsvFlags,
                &s->vp, &s->scissor, factors, s->dsvResource, 1, 0, 0);
            if (keep) {
                keep->Release();
                restoreGraphicsState(l, *s);
            }
        }
        s->drewInPass = true;
        s->eligible = false;
    }
}

void patchOpenCmdListVtable(ID3D12GraphicsCommandList* cl);
void patchClosedCmdListVtable(ID3D12GraphicsCommandList* cl);

HRESULT STDMETHODCALLTYPE hookClose(ID3D12GraphicsCommandList* l) {
    CmdListState* s = nullptr;
    if (anyShadowPending.load(std::memory_order_relaxed) != 0) {
        s = cmdTable.tryGetFast(l);
        if (s && s->shadowPending) flushShadowIfPending(l, s, false);
    }
    const HRESULT hr = origClose(l);
    if (SUCCEEDED(hr)) {
        if (!s) s = cmdTable.tryGetFast(l);
        if (s) resetCmdState(s, nullptr, false);
        if (l->GetType() == D3D12_COMMAND_LIST_TYPE_DIRECT) patchClosedCmdListVtable(l);
    }
    return hr;
}

HRESULT STDMETHODCALLTYPE hookResetOpen(ID3D12GraphicsCommandList* l, ID3D12CommandAllocator* alloc, ID3D12PipelineState* initPso) {
    const HRESULT hr = origResetOpen(l, alloc, initPso);
    if (SUCCEEDED(hr)) {
        if (l->GetType() == D3D12_COMMAND_LIST_TYPE_DIRECT) patchOpenCmdListVtable(l);
        const bool track = isTrackingEnabled();
        if (track || hookWorkNeeded(activeRenderer())) {
            resetCmdState(cmdTable.getOrCreate(l), initPso, track);
        } else if (auto* s = cmdTable.tryGetFast(l)) {
            resetCmdState(s, initPso, false);
        }
    }
    return hr;
}

HRESULT STDMETHODCALLTYPE hookResetClosed(ID3D12GraphicsCommandList* l, ID3D12CommandAllocator* alloc, ID3D12PipelineState* initPso) {
    const HRESULT hr = origResetClosed(l, alloc, initPso);
    if (SUCCEEDED(hr)) {
        if (l->GetType() == D3D12_COMMAND_LIST_TYPE_DIRECT) patchOpenCmdListVtable(l);
        const bool track = isTrackingEnabled();
        if (track || hookWorkNeeded(activeRenderer())) {
            resetCmdState(cmdTable.getOrCreate(l), initPso, track);
        } else if (auto* s = cmdTable.tryGetFast(l)) {
            resetCmdState(s, initPso, false);
        }
    }
    return hr;
}

void STDMETHODCALLTYPE hookDrawInstanced(ID3D12GraphicsCommandList* l, UINT vc, UINT ic, UINT sv, UINT si) {
    if (auto* r = activeRenderer(); hookWorkNeeded(r)) {
        if (auto* s = cmdTable.tryGetFast(l); s && s->eligible) {
            maybeInjectOnDraw(r, l, s);
        }
    }
    origDrawInstanced(l, vc, ic, sv, si);
}

void STDMETHODCALLTYPE hookDrawIndexedInstanced(ID3D12GraphicsCommandList* l, UINT idxC, UINT instC, UINT startIdx, INT baseV, UINT startInst) {
    if (auto* r = activeRenderer(); hookWorkNeeded(r)) {
        if (auto* s = cmdTable.tryGetFast(l); s && s->eligible) {
            maybeInjectOnDraw(r, l, s);
        }
    }
    origDrawIndexedInstanced(l, idxC, instC, startIdx, baseV, startInst);
}

void STDMETHODCALLTYPE hookExecuteIndirect(ID3D12GraphicsCommandList* l, ID3D12CommandSignature* sig, UINT maxCount,
                                           ID3D12Resource* argBuf, UINT64 argOff, ID3D12Resource* countBuf, UINT64 countOff) {
    if (auto* r = activeRenderer(); hookWorkNeeded(r)) {
        if (auto* s = cmdTable.tryGetFast(l); s && s->eligible) {
            if ((s->rootSig && s->pso) || r->warm.state.load(std::memory_order_relaxed) == 0) {
                maybeInjectOnDraw(r, l, s);
            }
        }
    }
    origExecuteIndirect(l, sig, maxCount, argBuf, argOff, countBuf, countOff);
}

void STDMETHODCALLTYPE hookDispatchMesh(ID3D12GraphicsCommandList6* l, UINT x, UINT y, UINT z) {
    if (auto* r = activeRenderer(); hookWorkNeeded(r)) {
        if (auto* s = cmdTable.tryGetFast(l); s && s->eligible) {
            maybeInjectOnDraw(r, l, s);
        }
    }
    origDispatchMesh(l, x, y, z);
}

void STDMETHODCALLTYPE hookDispatch(ID3D12GraphicsCommandList* l, UINT x, UINT y, UINT z) {
    if (anyShadowPending.load(std::memory_order_relaxed) != 0) {
        if (auto* s = cmdTable.tryGetFast(l); s && s->shadowPending) {
            flushShadowIfPending(l, s, true);
        }
    }
    origDispatch(l, x, y, z);
}

void STDMETHODCALLTYPE hookResourceBarrier(ID3D12GraphicsCommandList* l, UINT n, const D3D12_RESOURCE_BARRIER* b) {
    if (anyShadowPending.load(std::memory_order_relaxed) != 0) {
        if (auto* s = cmdTable.tryGetFast(l); s && s->shadowPending) {
            flushShadowIfPending(l, s, true);
        }
    }
    origResourceBarrier(l, n, b);
}

void STDMETHODCALLTYPE hookBarrier(ID3D12GraphicsCommandList7* l, UINT32 numGroups, const D3D12_BARRIER_GROUP* groups) {
    if (anyShadowPending.load(std::memory_order_relaxed) != 0) {
        if (auto* s = cmdTable.tryGetFast(l); s && s->shadowPending) {
            flushShadowIfPending(l, s, true);
        }
    }
    origBarrier(l, numGroups, groups);
}

void STDMETHODCALLTYPE hookIASetPrimitiveTopology(ID3D12GraphicsCommandList* l, D3D_PRIMITIVE_TOPOLOGY topo) {
    if (isTrackingEnabled()) {
        auto* s = cmdTable.getOrCreate(l);
        s->topology = topo;
        s->hasTopology = true;
    }
    origIASetPrimitiveTopology(l, topo);
}

void STDMETHODCALLTYPE hookRSSetViewports(ID3D12GraphicsCommandList* l, UINT n, const D3D12_VIEWPORT* vps) {
    if (n > 0 && vps && hookWorkNeeded(activeRenderer())) {
        auto* s = cmdTable.getOrCreate(l);
        s->vp = vps[0];
        s->hasVp = true;
        if (s->passKind != PASS_NONE) updateEligibility(s);
    }
    origRSSetViewports(l, n, vps);
}

void STDMETHODCALLTYPE hookRSSetScissorRects(ID3D12GraphicsCommandList* l, UINT n, const D3D12_RECT* rects) {
    if (n > 0 && rects && hookWorkNeeded(activeRenderer())) {
        auto* s = cmdTable.getOrCreate(l);
        s->scissor = rects[0];
        s->hasScissor = true;
        if (s->passKind != PASS_NONE) updateEligibility(s);
    }
    origRSSetScissorRects(l, n, rects);
}

void STDMETHODCALLTYPE hookSetPipelineState(ID3D12GraphicsCommandList* l, ID3D12PipelineState* pso) {
    if (isTrackingEnabled()) {
        auto* s = cmdTable.getOrCreate(l);
        s->pso = pso;
        if (s->rootSig) s->trackingActive = true;
    }
    origSetPipelineState(l, pso);
}

void STDMETHODCALLTYPE hookSetGraphicsRootSignature(ID3D12GraphicsCommandList* l, ID3D12RootSignature* rs) {
    if (isTrackingEnabled()) {
        auto* s = cmdTable.getOrCreate(l);
        if (s->rootSig != rs) {
            s->clearRootArgs();
            s->rootSig = rs;
        }
        if (s->pso) s->trackingActive = true;
    }
    origSetGraphicsRootSignature(l, rs);
}

void STDMETHODCALLTYPE hookSetGraphicsRootDescriptorTable(ID3D12GraphicsCommandList* l, UINT idx, D3D12_GPU_DESCRIPTOR_HANDLE h) {
    if (isTrackingEnabled() && idx < MAX_ROOT_SLOTS) {
        auto* s = cmdTable.getOrCreate(l);
        s->rootKind[idx] = CmdListState::RK_Table;
        s->rootVal[idx] = h.ptr;
        s->rootMask |= (1u << idx);
    }
    origSetGraphicsRootDescriptorTable(l, idx, h);
}

void STDMETHODCALLTYPE hookSetGraphicsRoot32BitConstant(ID3D12GraphicsCommandList* l, UINT idx, UINT val, UINT off) {
    if (isTrackingEnabled()) {
        cmdTable.getOrCreate(l)->setConstant(idx, val, off);
    }
    origSetGraphicsRoot32BitConstant(l, idx, val, off);
}

void STDMETHODCALLTYPE hookSetGraphicsRoot32BitConstants(ID3D12GraphicsCommandList* l, UINT idx, UINT n, const void* src, UINT off) {
    if (isTrackingEnabled()) {
        cmdTable.getOrCreate(l)->setConstants(idx, n, src, off);
    }
    origSetGraphicsRoot32BitConstants(l, idx, n, src, off);
}

void STDMETHODCALLTYPE hookSetGraphicsRootCBV(ID3D12GraphicsCommandList* l, UINT idx, D3D12_GPU_VIRTUAL_ADDRESS va) {
    if (isTrackingEnabled() && idx < MAX_ROOT_SLOTS) {
        auto* s = cmdTable.getOrCreate(l);
        s->rootKind[idx] = CmdListState::RK_Cbv;
        s->rootVal[idx] = va;
        s->rootMask |= (1u << idx);
    }
    origSetGraphicsRootCBV(l, idx, va);
}

void STDMETHODCALLTYPE hookSetGraphicsRootSRV(ID3D12GraphicsCommandList* l, UINT idx, D3D12_GPU_VIRTUAL_ADDRESS va) {
    if (isTrackingEnabled() && idx < MAX_ROOT_SLOTS) {
        auto* s = cmdTable.getOrCreate(l);
        s->rootKind[idx] = CmdListState::RK_Srv;
        s->rootVal[idx] = va;
        s->rootMask |= (1u << idx);
    }
    origSetGraphicsRootSRV(l, idx, va);
}

void STDMETHODCALLTYPE hookSetGraphicsRootUAV(ID3D12GraphicsCommandList* l, UINT idx, D3D12_GPU_VIRTUAL_ADDRESS va) {
    if (isTrackingEnabled() && idx < MAX_ROOT_SLOTS) {
        auto* s = cmdTable.getOrCreate(l);
        s->rootKind[idx] = CmdListState::RK_Uav;
        s->rootVal[idx] = va;
        s->rootMask |= (1u << idx);
    }
    origSetGraphicsRootUAV(l, idx, va);
}

void STDMETHODCALLTYPE hookOMSetRenderTargets(ID3D12GraphicsCommandList* l, UINT n,
                                              const D3D12_CPU_DESCRIPTOR_HANDLE* rtvs,
                                              BOOL singleRange,
                                              const D3D12_CPU_DESCRIPTOR_HANDLE* dsv) {
    SceneRenderer* r = activeRenderer();
    if (!hookWorkNeeded(r) && anyShadowPending.load(std::memory_order_relaxed) == 0) {
        origOMSetRenderTargets(l, n, rtvs, singleRange, dsv);
        return;
    }

    auto* s = cmdTable.getOrCreate(l);
    const UINT count = (rtvs && n > 0) ? std::min<UINT>(n, 8u) : 0u;

    PassKind newKind = PASS_NONE;
    UINT newFmts[6]{};
    uintptr_t newRtv0Res = 0;
    DsvInfo dinfo{};

    // Early-skip RTV/DSV lookups unless count is 6 (G-buffer), 1 (HDR forward), or 0 (depth prepass).
    if (count == 6 && dsv) {
        uint64_t packed0 = 0;
        if (rtvCache.get(rtvs[0].ptr, packed0)) {
            const RtvInfo info0 = unpackRtv(packed0);
            newFmts[0] = info0.format;
            newRtv0Res = info0.resource;
            // Bail immediately if RT0 is not R8G8B8A8_UNORM_SRGB (29)!
            if (info0.format == 29) {
                const UINT inc = rtvIncrementSize.load(std::memory_order_relaxed);
                bool allMatch = true;
                for (UINT i = 1; i < 6; ++i) {
                    const SIZE_T ptr = singleRange ? (rtvs[0].ptr + static_cast<SIZE_T>(i) * inc) : rtvs[i].ptr;
                    uint64_t packed = 0;
                    if (rtvCache.get(ptr, packed)) {
                        newFmts[i] = unpackRtv(packed).format;
                    }
                    if (newFmts[i] != materialFormats[i]) {
                        allMatch = false;
                    }
                }
                uint64_t dpacked = 0;
                if (dsvCache.get(dsv->ptr, dpacked)) {
                    dinfo = unpackDsv(dpacked);
                }
                if (om6LogCount.load(std::memory_order_relaxed) < 3) {
                    const uint32_t k = om6LogCount.fetch_add(1, std::memory_order_relaxed);
                    if (k < 3) {
                        v64::logf("d3d12 hook: OM6 %u/%u/%u/%u/%u/%u df=%u flags=%u res=0x%llx",
                                  newFmts[0], newFmts[1], newFmts[2], newFmts[3], newFmts[4], newFmts[5],
                                  dinfo.format, dinfo.flags, static_cast<unsigned long long>(dinfo.resource));
                    }
                }
                if (allMatch && dinfo.format != 0 && (dinfo.flags & 1u) == 0) {
                    newKind = PASS_OM6;
                }
            }
        }
    } else if (count == 1 && dsv) {
        uint64_t packed0 = 0;
        if (rtvCache.get(rtvs[0].ptr, packed0)) {
            const RtvInfo info0 = unpackRtv(packed0);
            if (info0.format == 10 || info0.format == 26) {
                uint64_t dpacked = 0;
                if (dsvCache.get(dsv->ptr, dpacked)) {
                    dinfo = unpackDsv(dpacked);
                    if ((dinfo.flags & 1u) != 0 && dinfo.format != 0) {
                        newFmts[0] = info0.format;
                        newRtv0Res = info0.resource;
                        newKind = PASS_HDR;
                    }
                }
            }
        }
    } else if (count == 0 && dsv) {
        if (v64::config().depthMode.load(std::memory_order_relaxed) != 2) {
            uint64_t dpacked = 0;
            if (dsvCache.get(dsv->ptr, dpacked)) {
                dinfo = unpackDsv(dpacked);
                if (dinfo.format != 0 && (dinfo.flags & 1u) == 0) {
                    const uintptr_t want = sceneDepthRes.load(std::memory_order_relaxed);
                    if (want != 0 && dinfo.resource == want) {
                        newKind = PASS_DEPTH;
                    }
                }
            }
        }
    }

    if (newKind == PASS_NONE && s->passKind == PASS_NONE) {
        // Non-eligible -> non-eligible: flush only if shadow somehow pending (won't be) and exit fast!
        if (s->shadowPending) flushShadowIfPending(l, s, true);
        origOMSetRenderTargets(l, n, rtvs, singleRange, dsv);
        return;
    }

    const bool same =
        (newKind == s->passKind) &&
        (count == s->numRTVs) &&
        (newRtv0Res == s->rtv0Resource) &&
        (dinfo.format == s->dsvFormat) &&
        (dinfo.flags == s->dsvFlags) &&
        (dinfo.resource == s->dsvResource) &&
        (newKind != PASS_OM6 || std::memcmp(newFmts, s->rtvFormats, sizeof(newFmts)) == 0);

    if (!same) {
        if (s->shadowPending) flushShadowIfPending(l, s, true);
        s->passKind = newKind;
        s->numRTVs = count;
        std::memcpy(s->rtvFormats, newFmts, sizeof(newFmts));
        s->rtv0Resource = newRtv0Res;
        s->dsvFormat = dinfo.format;
        s->dsvFlags = dinfo.flags;
        s->dsvResource = dinfo.resource;
        s->drewInPass = false;
        updateEligibility(s);
    }

    origOMSetRenderTargets(l, n, rtvs, singleRange, dsv);
}

void STDMETHODCALLTYPE hookClearDSV(ID3D12GraphicsCommandList* l, D3D12_CPU_DESCRIPTOR_HANDLE dsv,
                                    D3D12_CLEAR_FLAGS flags, FLOAT depth, UINT8 stencil,
                                    UINT numRects, const D3D12_RECT* rects) {
    // NEVER advance standaloneFrame here! Only flag clearDepthNewFrame for offline/non-HDR hosts.
    if (flags & D3D12_CLEAR_FLAG_DEPTH) {
        SceneRenderer* r = activeRenderer();
        if (r && !r->hdrForwardSeen.load(std::memory_order_relaxed)) {
            const UINT ww = sceneW.load(std::memory_order_relaxed);
            const UINT wh = sceneH.load(std::memory_order_relaxed);
            const bool fullClear =
                (numRects == 0) ||
                (numRects == 1 && rects && ww && wh &&
                 rects[0].left <= 0 && rects[0].top <= 0 &&
                 rects[0].right >= static_cast<LONG>(ww) - 1 &&
                 rects[0].bottom >= static_cast<LONG>(wh) - 1);
            if (fullClear) {
                uint64_t dpacked = 0;
                if (dsvCache.get(dsv.ptr, dpacked)) {
                    const DsvInfo info = unpackDsv(dpacked);
                    const uintptr_t want = sceneDepthRes.load(std::memory_order_relaxed);
                    if (want != 0 && info.resource == want) {
                        clearDepthNewFrame.store(true, std::memory_order_release);
                        if (clearDepthLogCount.load(std::memory_order_relaxed) < 3) {
                            const uint32_t hits = clearDepthLogCount.fetch_add(1, std::memory_order_relaxed);
                            if (hits < 3) {
                                v64::logf("d3d12 hook: scene depth clear #%u res=0x%llx",
                                          hits + 1, static_cast<unsigned long long>(info.resource));
                            }
                        }
                    }
                }
            }
        }
    }
    origClearDSV(l, dsv, flags, depth, stencil, numRects, rects);
}

void patchOpenCmdListVtable(ID3D12GraphicsCommandList* cl) {
    void** vt = *reinterpret_cast<void***>(cl);
    if (!vt || vt[46] == reinterpret_cast<void*>(&hookOMSetRenderTargets)) return;
    std::lock_guard lock(hookInstallLock);
    vt = *reinterpret_cast<void***>(cl);
    if (!vt || vt[46] == reinterpret_cast<void*>(&hookOMSetRenderTargets)) return;

    ComPtr<ID3D12GraphicsCommandList6> cl6;
    ComPtr<ID3D12GraphicsCommandList7> cl7;
    const bool has6 = SUCCEEDED(cl->QueryInterface(IID_PPV_ARGS(&cl6))) && static_cast<void*>(cl6.Get()) == static_cast<void*>(cl);
    const bool has7 = SUCCEEDED(cl->QueryInterface(IID_PPV_ARGS(&cl7))) && static_cast<void*>(cl7.Get()) == static_cast<void*>(cl);

    if (!origClose && vt[9] != reinterpret_cast<void*>(&hookClose)) origClose = reinterpret_cast<PFN_Close>(vt[9]);
    if (!origResetOpen && vt[10] != reinterpret_cast<void*>(&hookResetOpen) && vt[10] != reinterpret_cast<void*>(&hookResetClosed)) origResetOpen = reinterpret_cast<PFN_Reset>(vt[10]);
    if (!origDrawInstanced && vt[12] != reinterpret_cast<void*>(&hookDrawInstanced)) origDrawInstanced = reinterpret_cast<PFN_DrawInstanced>(vt[12]);
    if (!origDrawIndexedInstanced && vt[13] != reinterpret_cast<void*>(&hookDrawIndexedInstanced)) origDrawIndexedInstanced = reinterpret_cast<PFN_DrawIndexedInstanced>(vt[13]);
    if (!origDispatch && vt[14] != reinterpret_cast<void*>(&hookDispatch)) origDispatch = reinterpret_cast<PFN_Dispatch>(vt[14]);
    if (!origIASetPrimitiveTopology && vt[20] != reinterpret_cast<void*>(&hookIASetPrimitiveTopology)) origIASetPrimitiveTopology = reinterpret_cast<PFN_IASetPrimitiveTopology>(vt[20]);
    if (!origRSSetViewports && vt[21] != reinterpret_cast<void*>(&hookRSSetViewports)) origRSSetViewports = reinterpret_cast<PFN_RSSetViewports>(vt[21]);
    if (!origRSSetScissorRects && vt[22] != reinterpret_cast<void*>(&hookRSSetScissorRects)) origRSSetScissorRects = reinterpret_cast<PFN_RSSetScissorRects>(vt[22]);
    // Note: vt[24] (OMSetStencilRef) is intentionally NOT hooked!
    if (!origSetPipelineState && vt[25] != reinterpret_cast<void*>(&hookSetPipelineState)) origSetPipelineState = reinterpret_cast<PFN_SetPipelineState>(vt[25]);
    if (!origResourceBarrier && vt[26] != reinterpret_cast<void*>(&hookResourceBarrier)) origResourceBarrier = reinterpret_cast<PFN_ResourceBarrier>(vt[26]);
    if (!origSetGraphicsRootSignature && vt[30] != reinterpret_cast<void*>(&hookSetGraphicsRootSignature)) origSetGraphicsRootSignature = reinterpret_cast<PFN_SetGraphicsRootSignature>(vt[30]);
    if (!origSetGraphicsRootDescriptorTable && vt[32] != reinterpret_cast<void*>(&hookSetGraphicsRootDescriptorTable)) origSetGraphicsRootDescriptorTable = reinterpret_cast<PFN_SetGraphicsRootDescriptorTable>(vt[32]);
    if (!origSetGraphicsRoot32BitConstant && vt[34] != reinterpret_cast<void*>(&hookSetGraphicsRoot32BitConstant)) origSetGraphicsRoot32BitConstant = reinterpret_cast<PFN_SetGraphicsRoot32BitConstant>(vt[34]);
    if (!origSetGraphicsRoot32BitConstants && vt[36] != reinterpret_cast<void*>(&hookSetGraphicsRoot32BitConstants)) origSetGraphicsRoot32BitConstants = reinterpret_cast<PFN_SetGraphicsRoot32BitConstants>(vt[36]);
    if (!origSetGraphicsRootCBV && vt[38] != reinterpret_cast<void*>(&hookSetGraphicsRootCBV)) origSetGraphicsRootCBV = reinterpret_cast<PFN_SetGraphicsRootCBV>(vt[38]);
    if (!origSetGraphicsRootSRV && vt[40] != reinterpret_cast<void*>(&hookSetGraphicsRootSRV)) origSetGraphicsRootSRV = reinterpret_cast<PFN_SetGraphicsRootSRV>(vt[40]);
    if (!origSetGraphicsRootUAV && vt[42] != reinterpret_cast<void*>(&hookSetGraphicsRootUAV)) origSetGraphicsRootUAV = reinterpret_cast<PFN_SetGraphicsRootUAV>(vt[42]);
    if (!origOMSetRenderTargets && vt[46] != reinterpret_cast<void*>(&hookOMSetRenderTargets)) origOMSetRenderTargets = reinterpret_cast<PFN_OMSetRenderTargets>(vt[46]);
    if (!origClearDSV && vt[47] != reinterpret_cast<void*>(&hookClearDSV)) origClearDSV = reinterpret_cast<PFN_ClearDSV>(vt[47]);
    if (!origExecuteIndirect && vt[59] != reinterpret_cast<void*>(&hookExecuteIndirect)) origExecuteIndirect = reinterpret_cast<PFN_ExecuteIndirect>(vt[59]);
    if (has6 && !origDispatchMesh && vt[79] != reinterpret_cast<void*>(&hookDispatchMesh)) origDispatchMesh = reinterpret_cast<PFN_DispatchMesh>(vt[79]);
    if (has7 && !origBarrier && vt[80] != reinterpret_cast<void*>(&hookBarrier)) origBarrier = reinterpret_cast<PFN_Barrier>(vt[80]);

    syncDirectCmdOps(activeRenderer());

    const size_t entries = has7 ? 81 : (has6 ? 80 : 60);
    const size_t byteLen = entries * sizeof(void*);
    const bool alreadyRW = isPageKnownRW(vt, byteLen);
    DWORD oldProt = 0;
    if (!alreadyRW && !VirtualProtect(vt, byteLen, PAGE_READWRITE, &oldProt)) {
        v64::logf("d3d12 hook: VirtualProtect open cmdlist failed err=%lu", GetLastError());
        return;
    }

    vt[9] = reinterpret_cast<void*>(&hookClose);
    if (origResetOpen) vt[10] = reinterpret_cast<void*>(&hookResetOpen);
    vt[12] = reinterpret_cast<void*>(&hookDrawInstanced);
    vt[13] = reinterpret_cast<void*>(&hookDrawIndexedInstanced);
    vt[14] = reinterpret_cast<void*>(&hookDispatch);
    vt[20] = reinterpret_cast<void*>(&hookIASetPrimitiveTopology);
    vt[21] = reinterpret_cast<void*>(&hookRSSetViewports);
    vt[22] = reinterpret_cast<void*>(&hookRSSetScissorRects);
    vt[25] = reinterpret_cast<void*>(&hookSetPipelineState);
    vt[26] = reinterpret_cast<void*>(&hookResourceBarrier);
    vt[30] = reinterpret_cast<void*>(&hookSetGraphicsRootSignature);
    vt[32] = reinterpret_cast<void*>(&hookSetGraphicsRootDescriptorTable);
    vt[34] = reinterpret_cast<void*>(&hookSetGraphicsRoot32BitConstant);
    vt[36] = reinterpret_cast<void*>(&hookSetGraphicsRoot32BitConstants);
    vt[38] = reinterpret_cast<void*>(&hookSetGraphicsRootCBV);
    vt[40] = reinterpret_cast<void*>(&hookSetGraphicsRootSRV);
    vt[42] = reinterpret_cast<void*>(&hookSetGraphicsRootUAV);
    vt[46] = reinterpret_cast<void*>(&hookOMSetRenderTargets);
    vt[47] = reinterpret_cast<void*>(&hookClearDSV);
    vt[59] = reinterpret_cast<void*>(&hookExecuteIndirect);
    if (has6 && origDispatchMesh) vt[79] = reinterpret_cast<void*>(&hookDispatchMesh);
    if (has7 && origBarrier) vt[80] = reinterpret_cast<void*>(&hookBarrier);

    if (!alreadyRW) {
        VirtualProtect(vt, byteLen, oldProt, &oldProt);
    }

    const uint32_t n = openVtablesPatched.fetch_add(1, std::memory_order_release) + 1;
    if (n <= 4) {
        v64::logf("d3d12 hook: open cmdlist vtable #%u hooked (vt=0x%llx cl6=%d cl7=%d)",
                  n, static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(vt)),
                  static_cast<int>(has6), static_cast<int>(has7));
    }
}

void patchClosedCmdListVtable(ID3D12GraphicsCommandList* cl) {
    void** vt = *reinterpret_cast<void***>(cl);
    if (!vt || vt[10] == reinterpret_cast<void*>(&hookResetClosed) || vt[10] == reinterpret_cast<void*>(&hookResetOpen)) return;
    std::lock_guard lock(hookInstallLock);
    vt = *reinterpret_cast<void***>(cl);
    if (!vt || vt[10] == reinterpret_cast<void*>(&hookResetClosed) || vt[10] == reinterpret_cast<void*>(&hookResetOpen)) return;

    if (!origResetClosed) origResetClosed = reinterpret_cast<PFN_Reset>(vt[10]);

    const bool alreadyRW = isPageKnownRW(&vt[10], sizeof(void*));
    DWORD oldProt = 0;
    if (!alreadyRW && !VirtualProtect(&vt[10], sizeof(void*), PAGE_READWRITE, &oldProt)) return;

    vt[10] = reinterpret_cast<void*>(&hookResetClosed);

    if (!alreadyRW) {
        VirtualProtect(&vt[10], sizeof(void*), oldProt, &oldProt);
    }

    const uint32_t n = closedVtablesPatched.fetch_add(1, std::memory_order_release) + 1;
    if (n <= 4) {
        v64::logf("d3d12 hook: closed cmdlist Reset #%u hooked (vt=0x%llx)",
                  n, static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(vt)));
    }
}

// Device hooks
HRESULT STDMETHODCALLTYPE hookCreateCommandList(ID3D12Device* dev, UINT nodeMask, D3D12_COMMAND_LIST_TYPE type,
                                                ID3D12CommandAllocator* alloc, ID3D12PipelineState* initPso,
                                                REFIID riid, void** ppList) {
    const HRESULT hr = origCreateCommandList(dev, nodeMask, type, alloc, initPso, riid, ppList);
    if (SUCCEEDED(hr) && type == D3D12_COMMAND_LIST_TYPE_DIRECT && ppList && *ppList) {
        ComPtr<ID3D12GraphicsCommandList> cl;
        if (SUCCEEDED(static_cast<IUnknown*>(*ppList)->QueryInterface(IID_PPV_ARGS(&cl)))) {
            patchOpenCmdListVtable(cl.Get());
            resetCmdState(cmdTable.getOrCreate(cl.Get()), initPso, isTrackingEnabled());
        }
    }
    return hr;
}

HRESULT STDMETHODCALLTYPE hookCreateCommandList1(ID3D12Device4* dev, UINT nodeMask, D3D12_COMMAND_LIST_TYPE type,
                                                 D3D12_COMMAND_LIST_FLAGS flags, REFIID riid, void** ppList) {
    const HRESULT hr = origCreateCommandList1(dev, nodeMask, type, flags, riid, ppList);
    if (SUCCEEDED(hr) && type == D3D12_COMMAND_LIST_TYPE_DIRECT && ppList && *ppList) {
        ComPtr<ID3D12GraphicsCommandList> cl;
        if (SUCCEEDED(static_cast<IUnknown*>(*ppList)->QueryInterface(IID_PPV_ARGS(&cl)))) {
            patchClosedCmdListVtable(cl.Get());
            resetCmdState(cmdTable.getOrCreate(cl.Get()), nullptr, false);
        }
    }
    return hr;
}

void STDMETHODCALLTYPE hookCreateRTV(ID3D12Device* dev, ID3D12Resource* res,
                                     const D3D12_RENDER_TARGET_VIEW_DESC* desc,
                                     D3D12_CPU_DESCRIPTOR_HANDLE handle) {
    origCreateRTV(dev, res, desc, handle);
    const UINT fmt = (desc && desc->Format != DXGI_FORMAT_UNKNOWN)
        ? static_cast<UINT>(desc->Format)
        : (res ? static_cast<UINT>(res->GetDesc().Format) : 0u);
    rtvCache.put(handle.ptr, packRtv(fmt, reinterpret_cast<uintptr_t>(res)));
}

void STDMETHODCALLTYPE hookCreateDSV(ID3D12Device* dev, ID3D12Resource* res,
                                     const D3D12_DEPTH_STENCIL_VIEW_DESC* desc,
                                     D3D12_CPU_DESCRIPTOR_HANDLE handle) {
    origCreateDSV(dev, res, desc, handle);
    const UINT fmt = (desc && desc->Format != DXGI_FORMAT_UNKNOWN)
        ? static_cast<UINT>(desc->Format)
        : (res ? static_cast<UINT>(res->GetDesc().Format) : 0u);
    const UINT flg = desc ? static_cast<UINT>(desc->Flags) : 0u;
    dsvCache.put(handle.ptr, packDsv(fmt, flg, reinterpret_cast<uintptr_t>(res)));
}

void hookDeviceVtableImpl(ID3D12Device* dev) {
    if (deviceHooked.load(std::memory_order_acquire)) return;
    std::lock_guard lock(hookInstallLock);
    if (deviceHooked.load(std::memory_order_relaxed)) return;

    rtvIncrementSize.store(dev->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV), std::memory_order_relaxed);
    void** vt = *reinterpret_cast<void***>(dev);
    ComPtr<ID3D12Device4> dev4;
    const bool hasDev4 = SUCCEEDED(dev->QueryInterface(IID_PPV_ARGS(&dev4))) &&
                         static_cast<void*>(dev4.Get()) == static_cast<void*>(dev);

    origCreateCommandList = reinterpret_cast<PFN_CreateCommandList>(vt[12]);
    origCreateRTV = reinterpret_cast<PFN_CreateRTV>(vt[20]);
    origCreateDSV = reinterpret_cast<PFN_CreateDSV>(vt[21]);
    if (hasDev4) origCreateCommandList1 = reinterpret_cast<PFN_CreateCommandList1>(vt[51]);

    const size_t entries = hasDev4 ? 52 : 22;
    DWORD oldProt = 0;
    if (!VirtualProtect(vt, entries * sizeof(void*), PAGE_READWRITE, &oldProt)) {
        v64::logf("d3d12 hook: VirtualProtect device failed err=%lu", GetLastError());
        return;
    }
    vt[12] = reinterpret_cast<void*>(&hookCreateCommandList);
    vt[20] = reinterpret_cast<void*>(&hookCreateRTV);
    vt[21] = reinterpret_cast<void*>(&hookCreateDSV);
    if (hasDev4) vt[51] = reinterpret_cast<void*>(&hookCreateCommandList1);
    VirtualProtect(vt, entries * sizeof(void*), oldProt, &oldProt);

    deviceHooked.store(true, std::memory_order_release);
    v64::logf("d3d12 hook: device vtable hooked (dev4=%d rtvInc=%u)",
              static_cast<int>(hasDev4), rtvIncrementSize.load(std::memory_order_relaxed));
}

HRESULT WINAPI hookedD3D12CreateDevice(IUnknown* pAdapter, D3D_FEATURE_LEVEL minLevel, REFIID riid, void** ppDevice) {
    const HRESULT hr = origD3D12CreateDevice(pAdapter, minLevel, riid, ppDevice);
    if (SUCCEEDED(hr) && ppDevice && *ppDevice) {
        ComPtr<ID3D12Device> dev;
        if (SUCCEEDED(static_cast<IUnknown*>(*ppDevice)->QueryInterface(IID_PPV_ARGS(&dev)))) {
            hookDeviceVtableImpl(dev.Get());
        }
    }
    return hr;
}

std::atomic<bool> stopWatcher{false};
HANDLE watcherThread = nullptr;

bool attachViaTempDevice() {
    if (deviceHooked.load(std::memory_order_acquire) &&
        closedVtablesPatched.load(std::memory_order_acquire) > 0) {
        return true;
    }
    ComPtr<ID3D12Device> tmpDev;
    HRESULT hr = D3D12CreateDevice(nullptr, D3D_FEATURE_LEVEL_12_0, IID_PPV_ARGS(&tmpDev));
    if (FAILED(hr) || !tmpDev) {
        hr = D3D12CreateDevice(nullptr, D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&tmpDev));
    }
    if (FAILED(hr) || !tmpDev) {
        v64::logf("d3d12 hook: temp D3D12CreateDevice failed hr=0x%08lx", hr);
        return false;
    }
    hookDeviceVtableImpl(tmpDev.Get());

    ComPtr<ID3D12Device4> tmpDev4;
    ComPtr<ID3D12GraphicsCommandList> tmpClosed;
    if (SUCCEEDED(tmpDev.As(&tmpDev4))) {
        hr = tmpDev4->CreateCommandList1(0, D3D12_COMMAND_LIST_TYPE_DIRECT,
                                         D3D12_COMMAND_LIST_FLAG_NONE, IID_PPV_ARGS(&tmpClosed));
    }
    if (!tmpClosed) {
        ComPtr<ID3D12CommandAllocator> tmpAlloc;
        if (SUCCEEDED(tmpDev->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&tmpAlloc)))) {
            if (SUCCEEDED(tmpDev->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT,
                                                    tmpAlloc.Get(), nullptr, IID_PPV_ARGS(&tmpClosed))) &&
                tmpClosed) {
                tmpClosed->Close();
            }
        }
    }
    if (tmpClosed) {
        patchClosedCmdListVtable(tmpClosed.Get());
    } else {
        v64::logf("d3d12 hook: temp closed cmdlist failed hr=0x%08lx", hr);
    }
    return deviceHooked.load(std::memory_order_acquire) &&
           closedVtablesPatched.load(std::memory_order_acquire) > 0;
}

DWORD WINAPI watcherProc(LPVOID) {
    for (int i = 0; i < 600 && !stopWatcher.load(std::memory_order_relaxed); ++i) {
        if (deviceHooked.load(std::memory_order_acquire) &&
            closedVtablesPatched.load(std::memory_order_acquire) > 0) {
            return 0;
        }
        if (GetModuleHandleW(L"D3D12Core.dll") != nullptr) {
            Sleep(60);
            if (stopWatcher.load(std::memory_order_relaxed)) return 0;
            if (attachViaTempDevice()) {
                v64::logf("d3d12 hook: attached via D3D12Core shared vtables");
                return 0;
            }
            Sleep(250);
        } else {
            Sleep(50);
        }
    }
    return 0;
}

} // namespace

bool D3D12Hook::install(SceneRenderer* renderer) {
    gHookRenderer.store(renderer, std::memory_order_release);
    syncDirectCmdOps(renderer);
    stopWatcher.store(false, std::memory_order_relaxed);

    bool iatOk = false;
    HMODULE exe = GetModuleHandleW(nullptr);
    if (exe) {
        auto* base = reinterpret_cast<uint8_t*>(exe);
        const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
        if (dos->e_magic == IMAGE_DOS_SIGNATURE) {
            const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(base + dos->e_lfanew);
            if (nt->Signature == IMAGE_NT_SIGNATURE) {
                const auto& dirEntry = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
                if (dirEntry.VirtualAddress && dirEntry.Size) {
                    const auto* imp = reinterpret_cast<const IMAGE_IMPORT_DESCRIPTOR*>(base + dirEntry.VirtualAddress);
                    for (; imp->Name; ++imp) {
                        const char* dll = reinterpret_cast<const char*>(base + imp->Name);
                        if (_stricmp(dll, "d3d12.dll") != 0) continue;
                        const auto* origThunk = reinterpret_cast<const IMAGE_THUNK_DATA*>(
                            base + (imp->OriginalFirstThunk ? imp->OriginalFirstThunk : imp->FirstThunk));
                        auto* iatThunk = reinterpret_cast<IMAGE_THUNK_DATA*>(base + imp->FirstThunk);
                        for (; origThunk->u1.AddressOfData; ++origThunk, ++iatThunk) {
                            if (IMAGE_SNAP_BY_ORDINAL(origThunk->u1.Ordinal)) continue;
                            const auto* byName = reinterpret_cast<const IMAGE_IMPORT_BY_NAME*>(
                                base + origThunk->u1.AddressOfData);
                            if (std::strcmp(byName->Name, "D3D12CreateDevice") != 0) continue;
                            void** slot = reinterpret_cast<void**>(&iatThunk->u1.Function);
                            DWORD oldProt = 0;
                            if (VirtualProtect(slot, sizeof(void*), PAGE_READWRITE, &oldProt)) {
                                origD3D12CreateDevice = reinterpret_cast<PFN_D3D12CreateDevice>(*slot);
                                *slot = reinterpret_cast<void*>(&hookedD3D12CreateDevice);
                                VirtualProtect(slot, sizeof(void*), oldProt, &oldProt);
                                iatCreateDeviceSlot = slot;
                                iatOk = true;
                                v64::logf("d3d12 hook: IAT D3D12CreateDevice installed");
                            }
                            break;
                        }
                        if (iatOk) break;
                    }
                }
            }
        }
    }

    watcherThread = CreateThread(nullptr, 0, watcherProc, nullptr, 0, nullptr);
    return iatOk || watcherThread != nullptr;
}

void D3D12Hook::shutdown() {
    stopWatcher.store(true, std::memory_order_relaxed);
    if (watcherThread) {
        WaitForSingleObject(watcherThread, 1500);
        CloseHandle(watcherThread);
        watcherThread = nullptr;
    }
    if (iatCreateDeviceSlot && origD3D12CreateDevice) {
        DWORD oldProt = 0;
        if (VirtualProtect(iatCreateDeviceSlot, sizeof(void*), PAGE_READWRITE, &oldProt)) {
            *iatCreateDeviceSlot = reinterpret_cast<void*>(origD3D12CreateDevice);
            VirtualProtect(iatCreateDeviceSlot, sizeof(void*), oldProt, &oldProt);
        }
        iatCreateDeviceSlot = nullptr;
    }
    gHookRenderer.store(nullptr, std::memory_order_release);
}

void D3D12Hook::hookDeviceVtable(ID3D12Device* dev) {
    if (!dev) return;
    if (auto* r = activeRenderer()) {
        syncDirectCmdOps(r);
    }
    hookDeviceVtableImpl(dev);
}

void D3D12Hook::dumpHookDiag() {
    const SceneRenderer* r = activeRenderer();
    const unsigned d = r ? r->draws.load(std::memory_order_relaxed) : 0u;
    const unsigned dp = r ? r->depthDraws.load(std::memory_order_relaxed) : 0u;
    const unsigned sh = r ? r->shadowDraws.load(std::memory_order_relaxed) : 0u;
    v64::logf("d3d12 hook diag: openPatched=%u closedPatched=%u draws=%u depthDraws=%u shadowDraws=%u",
              openVtablesPatched.load(std::memory_order_relaxed),
              closedVtablesPatched.load(std::memory_order_relaxed),
              d, dp, sh);
}

} // namespace v64::render
