#pragma once
#include <cstdint>

namespace v64 {

struct InputPoller {
    float x = 0.0f;
    float y = 0.0f;
    float rx = 0.0f;
    float ry = 0.0f;
    int a = 0;
    int b = 0;
    int z = 0;
    int enterBtn = 0;
    int coverBtn = 0;
    int l1Btn = 0;
    int l2Btn = 0;
    int r2Btn = 0;
    int camResetBtn = 0;
    int crouchBtn = 0;
    int bljBtn = 0;
    bool toggle = false;
    bool helpToggle = false;
    bool usingKeyboard = false;

    void poll();
    void clear();
    static bool keyDown(int vk);
    static int scanCodeToVk(uint32_t scanCode);

private:
    struct PadSlot {
        uint32_t id = 0;
        uint16_t mid = 0;
        uint16_t pid = 0;
        bool isSony = false;
    };
    struct XiGamepad {
        uint16_t wButtons;
        uint8_t bLeftTrigger;
        uint8_t bRightTrigger;
        int16_t sThumbLX;
        int16_t sThumbLY;
        int16_t sThumbRX;
        int16_t sThumbRY;
    };
    struct XiState {
        uint32_t dwPacketNumber;
        XiGamepad Gamepad;
    };
    using FnXiGetState = uint32_t(__stdcall*)(uint32_t, XiState*);

    PadSlot slots_[16]{};
    int slotCount_ = 0;
    uint32_t xiMask_ = 0;
    uint32_t lastSlotSig_ = 0;
    uint64_t nextScanMs_ = 0;
    FnXiGetState pfnXiGetState_ = nullptr;
    bool xiInit_ = false;

    void ensureXInput();
    void scanPads();
};

} // namespace v64
