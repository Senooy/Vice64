#pragma once
#include <atomic>
#include <cstdint>
#include <string>

namespace v64 {

// Runtime tuning loaded lazily from Vice64\tune.cfg via timestamp-checked reload.
struct TuneConfig {
    std::atomic<int> mvMode{0};
    std::atomic<int> gbufMode{0};
    std::atomic<int> depthMode{2};
    std::atomic<int> shadowMode{0};
    std::atomic<int> stencilMode{0};
    std::atomic<int> hitTag{52};

    std::atomic<int> voiceCut{0};
    std::atomic<int> voiceDelayMs{220};
    std::atomic<int> hideMode{2};
    std::atomic<int> vehAnim{0x45};
    std::atomic<int> rigMode{0};

    std::atomic<int> vehIK{1};
    std::atomic<int> wepIK{1};
    std::atomic<int> camMode{0};
    std::atomic<int> autoStart{0};
    std::atomic<int> charMode{0};
    std::atomic<int> duoMode{1};

    // 0 = single clean G-buffer draw per frame (zero Peach duplication + 9.5x fewer GPU draws); 1 = multi-pass
    std::atomic<int> multiPass{0};

    std::atomic<float> camBias{-0.22f};
    std::atomic<float> camDist{5.60f};
    std::atomic<float> camH{1.15f};
    std::atomic<float> camAimDist{4.15f};
    std::atomic<float> camAimH{1.36f};
    std::atomic<float> camAimRight{0.68f};

    std::atomic<float> vehZ{0.02f};
    std::atomic<float> vehFwd{0.04f};
    std::atomic<float> vehLat{0.00f};
    std::atomic<float> vehPitch{6.0f};
    std::atomic<float> vehScale{0.86f};
    std::atomic<float> vehLag{1.00f};

    std::atomic<float> rigScale{1.00f};
    std::atomic<float> wepScale{1.00f};
    std::atomic<float> wepZ{0.00f};
    std::atomic<float> wepFwd{0.00f};
    std::atomic<float> wepLat{0.00f};
    std::atomic<float> wepObjScale{1.00f};

    std::atomic<float> audioVol{0.75f};

    void reloadIfChanged(const std::wstring& dataDir);

private:
    uint64_t nextCheckMs_{0};
    uint64_t lastWriteTime_{0};
    uint64_t lastFileSize_{0};
    bool hasLastWriteTime_{false};
    std::wstring lastPath_;
};

TuneConfig& config();

} // namespace v64
