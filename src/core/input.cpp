#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <mmsystem.h>

#include "input.h"
#include "log.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace v64 {

bool InputPoller::keyDown(int vk) {
    return (GetAsyncKeyState(vk) & 0x8000) != 0;
}

void InputPoller::clear() {
    x = y = rx = ry = 0.0f;
    a = b = z = 0;
    enterBtn = coverBtn = l1Btn = l2Btn = r2Btn = camResetBtn = crouchBtn = bljBtn = 0;
    toggle = false;
}

void InputPoller::ensureXInput() {
    if (xiInit_) return;
    xiInit_ = true;
    for (const wchar_t* name : {L"xinput1_4.dll", L"xinput9_1_0.dll", L"xinput1_3.dll"}) {
        if (HMODULE m = LoadLibraryW(name)) {
            pfnXiGetState_ = reinterpret_cast<FnXiGetState>(GetProcAddress(m, "XInputGetState"));
            if (pfnXiGetState_) break;
        }
    }
}

void InputPoller::scanPads() {
    ensureXInput();
    slotCount_ = 0;
    uint32_t sig = 0;
    const unsigned maxDevs = std::min(static_cast<unsigned>(joyGetNumDevs()), 16u);
    for (unsigned i = 0; i < maxDevs; ++i) {
        JOYCAPSW caps{};
        if (joyGetDevCapsW(i, &caps, sizeof(caps)) != 0) continue;
        JOYINFOEX j{sizeof(j), JOY_RETURNALL};
        if (joyGetPosEx(i, &j) != JOYERR_NOERROR) continue;
        const bool isSony = (caps.wMid == 0x054c);
        slots_[slotCount_++] = {i, caps.wMid, caps.wPid, isSony};
        sig ^= (static_cast<uint32_t>(caps.wMid) << 16u) ^ static_cast<uint32_t>(caps.wPid) ^ (i * 0x9e3779b1u);
    }

    uint32_t newXiMask = 0;
    if (pfnXiGetState_) {
        for (uint32_t u = 0; u < 4; ++u) {
            XiState st{};
            if (pfnXiGetState_(u, &st) == 0) {
                newXiMask |= (1u << u);
            }
        }
    }
    xiMask_ = newXiMask;
    sig ^= (xiMask_ << 28u);

    if (sig != lastSlotSig_) {
        lastSlotSig_ = sig;
        char buf[256]{};
        int off = std::snprintf(buf, sizeof(buf), "Controllers detected: winmm=%d (", slotCount_);
        for (int k = 0; k < slotCount_ && off < static_cast<int>(sizeof(buf)) - 32; ++k) {
            off += std::snprintf(buf + off, sizeof(buf) - static_cast<size_t>(off),
                                 "%s#%u:%04x:%04x", k ? " " : "", slots_[k].id, slots_[k].mid, slots_[k].pid);
        }
        std::snprintf(buf + off, sizeof(buf) - static_cast<size_t>(off), ") xinputMask=0x%x", xiMask_);
        logf("%s", buf);
    }
}

void InputPoller::poll() {
    clear();
    toggle = keyDown(VK_F3);

    const uint64_t now = GetTickCount64();
    if (now >= nextScanMs_) {
        nextScanMs_ = now + 2000u;
        scanPads();
    }

    float bestLen2 = 0.0f;
    float bestRLen2 = 0.0f;
    bool anyXInput = false;
    bool needRescan = false;

    // 1. Poll only connected XInput slots (avoids 0.5-2.0ms HID driver stall per disconnected slot!)
    if (pfnXiGetState_ && xiMask_ != 0u) {
        for (uint32_t u = 0; u < 4; ++u) {
            if ((xiMask_ & (1u << u)) == 0u) continue;
            XiState st{};
            if (pfnXiGetState_(u, &st) != 0) {
                xiMask_ &= ~(1u << u);
                needRescan = true;
                continue;
            }
            anyXInput = true;
            const float lx = st.Gamepad.sThumbLX / 32768.0f;
            const float ly = -st.Gamepad.sThumbLY / 32768.0f;
            const float l2 = lx * lx + ly * ly;
            if (l2 >= 0.035f && l2 > bestLen2) { x = lx; y = ly; bestLen2 = l2; }

            const float rrx = st.Gamepad.sThumbRX / 32768.0f;
            const float rry = -st.Gamepad.sThumbRY / 32768.0f;
            const float rl2 = rrx * rrx + rry * rry;
            if (rl2 >= 0.035f && rl2 > bestRLen2) { rx = rrx; ry = rry; bestRLen2 = rl2; }

            const uint16_t wb = st.Gamepad.wButtons;
            a |= (wb & 0x1000) != 0;                                // A = Jump
            b |= (wb & 0x4000) != 0;                                // X = Punch / Dive
            z |= (wb & 0x0200) != 0;                                // RB = SM64 Crouch / Long Jump / Ground Pound
            bljBtn |= (wb & 0x0040) != 0;                           // L3 = Instant BLJ Turbo Test
            crouchBtn |= (wb & 0x2000) != 0;                        // B (Circle) = Native GTA VI Crouch (armed)
            l1Btn |= (wb & 0x0100) != 0;                            // LB = Weapon Wheel / Instant Draw & Holster
            l2Btn |= (st.Gamepad.bLeftTrigger > 60);                // LT = NPC Lock-On / Aim
            r2Btn |= (st.Gamepad.bRightTrigger > 60);               // RT = Bowser-Spin Grab / Attack / Door Breach Kick
            camResetBtn |= ((wb & 0x0080) != 0 && (wb & 0x0004) == 0); // R3 tap = Center Lakitu Camera Behind Mario
            enterBtn |= (wb & 0x8000) != 0;                         // Y = Enter Vehicle
            toggle |= (wb & 0x0080) != 0 && (wb & 0x0004) != 0;     // R3 + D-Pad Left
        }
    }

    // 2. Poll all connected winmm slots (handles DualSense USB + Bluetooth simultaneously)
    for (int k = 0; k < slotCount_; ++k) {
        // Avoid double-mapping Xbox winmm aliases when XInput is already reading them
        if (anyXInput && !slots_[k].isSony) continue;
        JOYINFOEX j{sizeof(j), JOY_RETURNALL};
        if (joyGetPosEx(slots_[k].id, &j) != JOYERR_NOERROR) {
            needRescan = true;
            continue;
        }
        const float lx = (static_cast<int>(j.dwXpos) - 32767) / 32768.0f;
        const float ly = (static_cast<int>(j.dwYpos) - 32767) / 32768.0f;
        const float l2 = lx * lx + ly * ly;
        if (l2 >= 0.035f && l2 > bestLen2) { x = lx; y = ly; bestLen2 = l2; }

        const float rrx = (static_cast<int>(j.dwZpos) - 32767) / 32768.0f;
        const float rry = (static_cast<int>(j.dwRpos) - 32767) / 32768.0f;
        const float rl2 = rrx * rrx + rry * rry;
        if (rl2 >= 0.035f && rl2 > bestRLen2) { rx = rrx; ry = rry; bestRLen2 = rl2; }

        if (slots_[k].isSony) {
            a |= (j.dwButtons & 2) != 0;                                   // Cross = Jump
            b |= (j.dwButtons & 1) != 0;                                   // Square = Punch / Dive
            crouchBtn |= (j.dwButtons & 4) != 0;                           // Circle = Native GTA VI Crouch
            enterBtn |= (j.dwButtons & 8) != 0;                            // Triangle = Enter Vehicle
            camResetBtn |= ((j.dwButtons & 2048) != 0 && j.dwPOV != 27000); // R3 tap = Center Lakitu Camera Behind Mario
            z |= (j.dwButtons & 32) != 0;                                  // R1 = SM64 Crouch / Long Jump / Ground Pound (BLJ)
            bljBtn |= (j.dwButtons & 1024) != 0;                           // L3 = Instant BLJ Turbo Test
            l1Btn |= (j.dwButtons & 16) != 0;                              // L1 = Weapon Wheel / Instant Draw & Holster
            l2Btn |= (j.dwButtons & 64) != 0;                              // L2 = NPC Lock-On / Aim
            r2Btn |= (j.dwButtons & 128) != 0;                             // R2 = Bowser-Spin Grab / Attack / Door Breach Kick
            toggle |= (j.dwButtons & 2048) != 0 && j.dwPOV == 27000;       // R3 + D-Pad Left
        } else {
            a |= (j.dwButtons & 1) != 0;                                   // Generic A/Button1 = Jump
            crouchBtn |= (j.dwButtons & 2) != 0;                           // Generic B/Button2 = Native GTA VI Crouch
            b |= (j.dwButtons & 4) != 0;                                   // Generic X/Button3 = Punch / Dive
            enterBtn |= (j.dwButtons & 8) != 0;                            // Generic Y/Button4 = Enter Vehicle
            camResetBtn |= ((j.dwButtons & 512) != 0 && j.dwPOV != 27000); // Generic R3 tap = Center Lakitu Camera
            z |= (j.dwButtons & 32) != 0;                                  // Generic RB/Button6 = SM64 Crouch / Long Jump / Ground Pound
            bljBtn |= (j.dwButtons & 256) != 0;                            // Generic L3 = Instant BLJ Turbo Test
            l1Btn |= (j.dwButtons & 16) != 0;                              // Generic LB/Button5 = Weapon Wheel / Draw & Holster
            l2Btn |= (j.dwButtons & 64) != 0;                              // Generic LT/Button7 = NPC Lock-On / Aim
            r2Btn |= (j.dwButtons & 128) != 0;                             // Generic RT/Button8 = Attack / Door Breach Kick
            toggle |= (j.dwButtons & 512) != 0 && j.dwPOV == 27000;
        }
    }

    if (needRescan) {
        nextScanMs_ = 0;
    }

    // 3. Keyboard bindings (preserved 100% identically)
    const int ax = static_cast<int>(keyDown('D')) - static_cast<int>(keyDown('Q'));
    const int ay = static_cast<int>(keyDown('S')) - static_cast<int>(keyDown('Z'));
    if (ax || ay) {
        x = static_cast<float>(ax);
        y = static_cast<float>(ay);
    }
    const float mag = std::sqrt(x * x + y * y);
    if (mag > 1.0f) {
        x /= mag;
        y /= mag;
    }
    a = a || keyDown(VK_SPACE);
    b = b || keyDown('J');
    z = z || keyDown(VK_LCONTROL);
    enterBtn = enterBtn || keyDown('F');
    coverBtn = coverBtn || keyDown('E');
    crouchBtn = crouchBtn || keyDown('C');
    bljBtn = bljBtn || keyDown('B');
    l1Btn = l1Btn || keyDown(VK_TAB);
    l2Btn = l2Btn || keyDown(VK_RBUTTON);
    r2Btn = r2Btn || keyDown(VK_LBUTTON);
    camResetBtn = camResetBtn || keyDown('R');
}

} // namespace v64
