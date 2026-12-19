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
    std::atomic<int> autoUpdate{1};        // 1 = background GitHub Releases check + next-launch auto-apply

    // Keyboard & Mouse bindings (0 = auto physical scan codes, 1 = QWERTY WASD, 2 = AZERTY ZQSD)
    std::atomic<int> kbLayout{0};
    std::atomic<int> keyToggle{0x72};      // VK_F3
    std::atomic<int> keyHelp{0x73};        // VK_F4 (In-game controls overlay)
    std::atomic<int> keyJump{0x20};        // VK_SPACE
    std::atomic<int> keyPunch{0x01};       // VK_LBUTTON (Left Click)
    std::atomic<int> keyPunchAlt{'J'};     // 'J' (legacy alt)
    std::atomic<int> keyCrouchSm64{0xA2};  // VK_LCONTROL
    std::atomic<int> keyBowser{'G'};       // 'G' (Grab / Bowser-Spin)
    std::atomic<int> keyBowserAlt{0x04};   // VK_MBUTTON (Middle Click)
    std::atomic<int> keyWalk{0xA4};        // VK_LMENU (Left Alt = SM64 precision slow walk)
    std::atomic<int> keyBlj{'B'};          // 'B' (Instant BLJ Turbo)
    std::atomic<int> keyWeapon{0x09};      // VK_TAB
    std::atomic<int> keyAim{0x02};         // VK_RBUTTON (Right Click)
    std::atomic<int> keyEnter{'F'};        // 'F' (Enter Vehicle / Interact)
    std::atomic<int> keyCover{-1};         // -1 = AUTO physical scan code 0x10 (Q on QWERTY, A on AZERTY)
    std::atomic<int> keyCrouchGta{'C'};    // 'C' (Native GTA VI armed crouch)
    std::atomic<int> keyCamReset{'R'};     // 'R' (Recenter camera behind Mario)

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

// Parse a human-friendly key name from tune.cfg into a Windows VK code (0 = disabled, -1 = AUTO, -2 = invalid).
int parseKeyName(const char* name);

// Format a Windows VK code (or -1 AUTO) back into a concise display label for the F4 HUD overlay.
std::string formatKeyName(int vk);

} // namespace v64
