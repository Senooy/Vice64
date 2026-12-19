#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include "config.h"
#include "log.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace v64 {

TuneConfig& config() {
    static TuneConfig instance;
    return instance;
}

int parseKeyName(const char* name) {
    if (!name || !name[0]) return -2;
    if (!_stricmp(name, "none") || !_stricmp(name, "off") || !_stricmp(name, "0")) return 0;
    if (!_stricmp(name, "auto")) return -1;

    // Single ASCII letter or digit ('A'-'Z', '0'-'9')
    if (name[1] == '\0') {
        const unsigned char c = static_cast<unsigned char>(name[0]);
        if (c >= 'a' && c <= 'z') return static_cast<int>(c - 'a' + 'A');
        if ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')) return static_cast<int>(c);
    }

    // Function keys F1..F24
    if ((name[0] == 'f' || name[0] == 'F') && name[1] >= '1' && name[1] <= '9') {
        char* end = nullptr;
        const long fn = std::strtol(name + 1, &end, 10);
        if (end && *end == '\0' && fn >= 1 && fn <= 24) {
            return VK_F1 + static_cast<int>(fn - 1);
        }
    }

    // Named keys & mouse buttons
    if (!_stricmp(name, "space") || !_stricmp(name, "spacebar")) return VK_SPACE;
    if (!_stricmp(name, "tab")) return VK_TAB;
    if (!_stricmp(name, "enter") || !_stricmp(name, "return")) return VK_RETURN;
    if (!_stricmp(name, "esc") || !_stricmp(name, "escape")) return VK_ESCAPE;
    if (!_stricmp(name, "backspace") || !_stricmp(name, "back")) return VK_BACK;
    if (!_stricmp(name, "lctrl") || !_stricmp(name, "lcontrol") || !_stricmp(name, "leftctrl")) return VK_LCONTROL;
    if (!_stricmp(name, "rctrl") || !_stricmp(name, "rcontrol") || !_stricmp(name, "rightctrl")) return VK_RCONTROL;
    if (!_stricmp(name, "ctrl") || !_stricmp(name, "control")) return VK_CONTROL;
    if (!_stricmp(name, "lshift") || !_stricmp(name, "leftshift")) return VK_LSHIFT;
    if (!_stricmp(name, "rshift") || !_stricmp(name, "rightshift")) return VK_RSHIFT;
    if (!_stricmp(name, "shift")) return VK_SHIFT;
    if (!_stricmp(name, "lalt") || !_stricmp(name, "leftalt") || !_stricmp(name, "lmenu")) return VK_LMENU;
    if (!_stricmp(name, "ralt") || !_stricmp(name, "rightalt") || !_stricmp(name, "rmenu")) return VK_RMENU;
    if (!_stricmp(name, "alt") || !_stricmp(name, "menu")) return VK_MENU;
    if (!_stricmp(name, "capslock") || !_stricmp(name, "caps")) return VK_CAPITAL;
    if (!_stricmp(name, "up")) return VK_UP;
    if (!_stricmp(name, "down")) return VK_DOWN;
    if (!_stricmp(name, "left")) return VK_LEFT;
    if (!_stricmp(name, "right")) return VK_RIGHT;
    if (!_stricmp(name, "insert") || !_stricmp(name, "ins")) return VK_INSERT;
    if (!_stricmp(name, "delete") || !_stricmp(name, "del")) return VK_DELETE;
    if (!_stricmp(name, "home")) return VK_HOME;
    if (!_stricmp(name, "end")) return VK_END;
    if (!_stricmp(name, "pgup") || !_stricmp(name, "pageup")) return VK_PRIOR;
    if (!_stricmp(name, "pgdn") || !_stricmp(name, "pagedown")) return VK_NEXT;

    if (!_stricmp(name, "lmb") || !_stricmp(name, "mouse1") || !_stricmp(name, "lbutton")) return VK_LBUTTON;
    if (!_stricmp(name, "rmb") || !_stricmp(name, "mouse2") || !_stricmp(name, "rbutton")) return VK_RBUTTON;
    if (!_stricmp(name, "mmb") || !_stricmp(name, "mouse3") || !_stricmp(name, "mbutton")) return VK_MBUTTON;
    if (!_stricmp(name, "mouse4") || !_stricmp(name, "xbutton1") || !_stricmp(name, "mb4")) return VK_XBUTTON1;
    if (!_stricmp(name, "mouse5") || !_stricmp(name, "xbutton2") || !_stricmp(name, "mb5")) return VK_XBUTTON2;

    // Optional hex VK literal (e.g. 0x72)
    if (name[0] == '0' && (name[1] == 'x' || name[1] == 'X')) {
        char* end = nullptr;
        const long vk = std::strtol(name, &end, 16);
        if (end && *end == '\0' && vk >= 1 && vk <= 254) {
            return static_cast<int>(vk);
        }
    }
    return -2;
}

std::string formatKeyName(int vk) {
    if (vk <= 0) return "Off";
    if ((vk >= 'A' && vk <= 'Z') || (vk >= '0' && vk <= '9')) {
        return std::string(1, static_cast<char>(vk));
    }
    if (vk >= VK_F1 && vk <= VK_F24) {
        return "F" + std::to_string(vk - VK_F1 + 1);
    }
    switch (vk) {
        case VK_LBUTTON:  return "LMB";
        case VK_RBUTTON:  return "RMB";
        case VK_MBUTTON:  return "MMB";
        case VK_XBUTTON1: return "Mouse4";
        case VK_XBUTTON2: return "Mouse5";
        case VK_SPACE:    return "Space";
        case VK_TAB:      return "Tab";
        case VK_RETURN:   return "Enter";
        case VK_ESCAPE:   return "Esc";
        case VK_BACK:     return "Bksp";
        case VK_LCONTROL: return "LCtrl";
        case VK_RCONTROL: return "RCtrl";
        case VK_CONTROL:  return "Ctrl";
        case VK_LSHIFT:   return "LShift";
        case VK_RSHIFT:   return "RShift";
        case VK_SHIFT:    return "Shift";
        case VK_LMENU:    return "LAlt";
        case VK_RMENU:    return "RAlt";
        case VK_MENU:     return "Alt";
        case VK_CAPITAL:  return "Caps";
        case VK_UP:       return "Up";
        case VK_DOWN:     return "Down";
        case VK_LEFT:     return "Left";
        case VK_RIGHT:    return "Right";
        case VK_INSERT:   return "Ins";
        case VK_DELETE:   return "Del";
        case VK_HOME:     return "Home";
        case VK_END:      return "End";
        case VK_PRIOR:    return "PgUp";
        case VK_NEXT:     return "PgDn";
        default: {
            char buf[16]{};
            std::snprintf(buf, sizeof(buf), "0x%02X", vk & 0xFF);
            return buf;
        }
    }
}

void TuneConfig::reloadIfChanged(const std::wstring& dataDir) {
    const uint64_t now = GetTickCount64();
    std::wstring path = dataDir;
    if (!path.empty() && path.back() != L'\\' && path.back() != L'/') {
        path.push_back(L'\\');
    }
    path += L"tune.cfg";

    if (now < nextCheckMs_ && path == lastPath_) {
        return;
    }
    nextCheckMs_ = now + 500u;

    WIN32_FILE_ATTRIBUTE_DATA fad{};
    if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &fad)) {
        return;
    }

    const uint64_t wt =
        (static_cast<uint64_t>(fad.ftLastWriteTime.dwHighDateTime) << 32u) |
        static_cast<uint64_t>(fad.ftLastWriteTime.dwLowDateTime);
    const uint64_t sz =
        (static_cast<uint64_t>(fad.nFileSizeHigh) << 32u) |
        static_cast<uint64_t>(fad.nFileSizeLow);

    if (hasLastWriteTime_ && path == lastPath_ && wt == lastWriteTime_ && sz == lastFileSize_) {
        return;
    }

    FILE* f = nullptr;
    if (_wfopen_s(&f, path.c_str(), L"r") != 0 || !f) {
        return;
    }

    lastWriteTime_ = wt;
    lastFileSize_ = sz;
    lastPath_ = path;
    hasLastWriteTime_ = true;

    int mv = mvMode.load(std::memory_order_relaxed);
    int gb = gbufMode.load(std::memory_order_relaxed);
    int dp = depthMode.load(std::memory_order_relaxed);
    int sh = shadowMode.load(std::memory_order_relaxed);
    int stM = stencilMode.load(std::memory_order_relaxed);
    int ht = hitTag.load(std::memory_order_relaxed);

    int vc = voiceCut.load(std::memory_order_relaxed);
    int vd = voiceDelayMs.load(std::memory_order_relaxed);
    int hm = hideMode.load(std::memory_order_relaxed);
    int va = vehAnim.load(std::memory_order_relaxed);
    int rm = rigMode.load(std::memory_order_relaxed);

    int vik = vehIK.load(std::memory_order_relaxed);
    int wik = wepIK.load(std::memory_order_relaxed);
    int cm = camMode.load(std::memory_order_relaxed);
    int as = autoStart.load(std::memory_order_relaxed);
    int chm = charMode.load(std::memory_order_relaxed);
    int duo = duoMode.load(std::memory_order_relaxed);
    int mp = multiPass.load(std::memory_order_relaxed);
    int au = autoUpdate.load(std::memory_order_relaxed);

    int kbl = kbLayout.load(std::memory_order_relaxed);
    int kToggle = keyToggle.load(std::memory_order_relaxed);
    int kHelp = keyHelp.load(std::memory_order_relaxed);
    int kJump = keyJump.load(std::memory_order_relaxed);
    int kPunch = keyPunch.load(std::memory_order_relaxed);
    int kPunchAlt = keyPunchAlt.load(std::memory_order_relaxed);
    int kCrouchSm64 = keyCrouchSm64.load(std::memory_order_relaxed);
    int kBowser = keyBowser.load(std::memory_order_relaxed);
    int kBowserAlt = keyBowserAlt.load(std::memory_order_relaxed);
    int kWalk = keyWalk.load(std::memory_order_relaxed);
    int kBlj = keyBlj.load(std::memory_order_relaxed);
    int kWeapon = keyWeapon.load(std::memory_order_relaxed);
    int kAim = keyAim.load(std::memory_order_relaxed);
    int kEnter = keyEnter.load(std::memory_order_relaxed);
    int kCover = keyCover.load(std::memory_order_relaxed);
    int kCrouchGta = keyCrouchGta.load(std::memory_order_relaxed);
    int kCamReset = keyCamReset.load(std::memory_order_relaxed);

    float cb = camBias.load(std::memory_order_relaxed);
    float cd = camDist.load(std::memory_order_relaxed);
    float ch = camH.load(std::memory_order_relaxed);
    float cad = camAimDist.load(std::memory_order_relaxed);
    float cah = camAimH.load(std::memory_order_relaxed);
    float car = camAimRight.load(std::memory_order_relaxed);

    float vz = vehZ.load(std::memory_order_relaxed);
    float vf = vehFwd.load(std::memory_order_relaxed);
    float vl = vehLat.load(std::memory_order_relaxed);
    float vp = vehPitch.load(std::memory_order_relaxed);
    float vs = vehScale.load(std::memory_order_relaxed);
    float vlg = vehLag.load(std::memory_order_relaxed);

    float rs = rigScale.load(std::memory_order_relaxed);
    float ws = wepScale.load(std::memory_order_relaxed);
    float wz = wepZ.load(std::memory_order_relaxed);
    float wf = wepFwd.load(std::memory_order_relaxed);
    float wl = wepLat.load(std::memory_order_relaxed);
    float wos = wepObjScale.load(std::memory_order_relaxed);
    float vol = audioVol.load(std::memory_order_relaxed);

    char line[128];
    while (std::fgets(line, sizeof(line), f)) {
        char key[64]{};
        char val[64]{};
        if (sscanf_s(line, " %63[^= \t\r\n] = %63s", key, static_cast<unsigned>(sizeof(key)), val, static_cast<unsigned>(sizeof(val))) != 2) {
            continue;
        }
        if (key[0] == '#' || key[0] == ';') {
            continue;
        }

        if (!_stricmp(key, "mv")) {
            if (!_stricmp(val, "pixels") || !_stricmp(val, "0")) mv = 0;
            else if (!_stricmp(val, "zero") || !_stricmp(val, "1")) mv = 1;
            else if (!_stricmp(val, "neg") || !_stricmp(val, "2")) mv = 2;
            else if (!_stricmp(val, "uv") || !_stricmp(val, "3")) mv = 3;
            else if (!_stricmp(val, "mask") || !_stricmp(val, "4")) mv = 4;
        } else if (!_stricmp(key, "gbuf")) {
            if (!_stricmp(val, "fixed") || !_stricmp(val, "0")) gb = 0;
            else if (!_stricmp(val, "dry5") || !_stricmp(val, "1")) gb = 1;
            else if (!_stricmp(val, "legacy") || !_stricmp(val, "2")) gb = 2;
        } else if (!_stricmp(key, "depth")) {
            if (!_stricmp(val, "on") || !_stricmp(val, "0")) dp = 0;
            else if (!_stricmp(val, "same") || !_stricmp(val, "1")) dp = 1;
            else if (!_stricmp(val, "off") || !_stricmp(val, "2")) dp = 2;
        } else if (!_stricmp(key, "shadow")) {
            if (!_stricmp(val, "on") || !_stricmp(val, "0") || !_stricmp(val, "hdr")) sh = 0;
            else if (!_stricmp(val, "off") || !_stricmp(val, "1")) sh = 1;
            else if (!_stricmp(val, "gbuf") || !_stricmp(val, "2")) sh = 2;
        } else if (!_stricmp(key, "stencil")) {
            if (!_stricmp(val, "zero") || !_stricmp(val, "0")) stM = 0;
            else if (!_stricmp(val, "keep") || !_stricmp(val, "1")) stM = 1;
            else if (!_stricmp(val, "replace") || !_stricmp(val, "2")) stM = 2;
        } else if (!_stricmp(key, "multipass") || !_stricmp(key, "multi_pass")) {
            if (!_stricmp(val, "on") || !_stricmp(val, "1") || !_stricmp(val, "true")) mp = 1;
            else if (!_stricmp(val, "off") || !_stricmp(val, "0") || !_stricmp(val, "false")) mp = 0;
        } else if (!_stricmp(key, "hit_tag")) {
            const int v = std::atoi(val);
            if (v >= -1 && v <= 67) ht = v;
        } else if (!_stricmp(key, "voice_cut")) {
            if (!_stricmp(val, "off") || !_stricmp(val, "0")) vc = 0;
            else if (!_stricmp(val, "ambient") || !_stricmp(val, "on") || !_stricmp(val, "1")) vc = 1;
            else if (!_stricmp(val, "all") || !_stricmp(val, "2")) vc = 2;
        } else if (!_stricmp(key, "voice_delay")) {
            const int v = std::atoi(val);
            if (v >= 0 && v <= 1000) vd = v;
        } else if (!_stricmp(key, "hide_mode")) {
            if (!_stricmp(val, "hidden") || !_stricmp(val, "appearance") || !_stricmp(val, "0")) hm = 0;
            else if (!_stricmp(val, "alpha") || !_stricmp(val, "1")) hm = 1;
            else if (!_stricmp(val, "smart") || !_stricmp(val, "2")) hm = 2;
        } else if (!_stricmp(key, "cam")) {
            if (!_stricmp(val, "centered") || !_stricmp(val, "center") || !_stricmp(val, "sm64") || !_stricmp(val, "0")) cm = 0;
            else if (!_stricmp(val, "gta") || !_stricmp(val, "native") || !_stricmp(val, "1")) cm = 1;
        } else if (!_stricmp(key, "auto_start")) {
            if (!_stricmp(val, "on") || !_stricmp(val, "1") || !_stricmp(val, "true")) as = 1;
            else if (!_stricmp(val, "off") || !_stricmp(val, "0") || !_stricmp(val, "false")) as = 0;
        } else if (!_stricmp(key, "char")) {
            if (!_stricmp(val, "auto") || !_stricmp(val, "0")) chm = 0;
            else if (!_stricmp(val, "mario") || !_stricmp(val, "1")) chm = 1;
            else if (!_stricmp(val, "peach") || !_stricmp(val, "lucia") || !_stricmp(val, "2")) chm = 2;
        } else if (!_stricmp(key, "duo")) {
            if (!_stricmp(val, "on") || !_stricmp(val, "1") || !_stricmp(val, "true")) duo = 1;
            else if (!_stricmp(val, "off") || !_stricmp(val, "0") || !_stricmp(val, "false")) duo = 0;
        } else if (!_stricmp(key, "cam_z")) {
            const float v = static_cast<float>(std::atof(val));
            if (std::isfinite(v)) cb = std::clamp(v, -0.60f, 0.40f);
        } else if (!_stricmp(key, "cam_dist")) {
            const float v = static_cast<float>(std::atof(val));
            if (std::isfinite(v)) cd = std::clamp(v, 2.2f, 10.0f);
        } else if (!_stricmp(key, "cam_h")) {
            const float v = static_cast<float>(std::atof(val));
            if (std::isfinite(v)) ch = std::clamp(v, 0.40f, 2.80f);
        } else if (!_stricmp(key, "cam_aim_dist")) {
            const float v = static_cast<float>(std::atof(val));
            if (std::isfinite(v)) cad = std::clamp(v, 1.6f, 6.5f);
        } else if (!_stricmp(key, "cam_aim_h")) {
            const float v = static_cast<float>(std::atof(val));
            if (std::isfinite(v)) cah = std::clamp(v, 0.60f, 2.40f);
        } else if (!_stricmp(key, "cam_aim_right")) {
            const float v = static_cast<float>(std::atof(val));
            if (std::isfinite(v)) car = std::clamp(v, -1.20f, 1.20f);
        } else if (!_stricmp(key, "veh_z")) {
            const float v = static_cast<float>(std::atof(val));
            if (std::isfinite(v)) vz = std::clamp(v, -0.90f, 0.40f);
        } else if (!_stricmp(key, "veh_fwd")) {
            const float v = static_cast<float>(std::atof(val));
            if (std::isfinite(v)) vf = std::clamp(v, -0.60f, 0.60f);
        } else if (!_stricmp(key, "veh_lat")) {
            const float v = static_cast<float>(std::atof(val));
            if (std::isfinite(v)) vl = std::clamp(v, -0.60f, 0.60f);
        } else if (!_stricmp(key, "veh_pitch")) {
            const float v = static_cast<float>(std::atof(val));
            if (std::isfinite(v)) vp = std::clamp(v, -35.0f, 35.0f);
        } else if (!_stricmp(key, "veh_scale")) {
            const float v = static_cast<float>(std::atof(val));
            if (std::isfinite(v)) vs = std::clamp(v, 0.50f, 1.25f);
        } else if (!_stricmp(key, "veh_lag")) {
            const float v = static_cast<float>(std::atof(val));
            if (std::isfinite(v)) vlg = std::clamp(v, 0.00f, 2.50f);
        } else if (!_stricmp(key, "veh_anim")) {
            const int v = static_cast<int>(std::strtol(val, nullptr, 0));
            if (v >= 0 && v <= 208) va = v;
        } else if (!_stricmp(key, "rig")) {
            if (!_stricmp(val, "auto") || !_stricmp(val, "0")) rm = 0;
            else if (!_stricmp(val, "always") || !_stricmp(val, "full") || !_stricmp(val, "1")) rm = 1;
            else if (!_stricmp(val, "off") || !_stricmp(val, "2")) rm = 2;
        } else if (!_stricmp(key, "rig_scale")) {
            const float v = static_cast<float>(std::atof(val));
            if (std::isfinite(v)) rs = std::clamp(v, 0.50f, 1.35f);
        } else if (!_stricmp(key, "wep_scale")) {
            const float v = static_cast<float>(std::atof(val));
            if (std::isfinite(v)) ws = std::clamp(v, 0.65f, 1.35f);
        } else if (!_stricmp(key, "wep_z")) {
            const float v = static_cast<float>(std::atof(val));
            if (std::isfinite(v)) wz = std::clamp(v, -0.50f, 0.50f);
        } else if (!_stricmp(key, "wep_fwd")) {
            const float v = static_cast<float>(std::atof(val));
            if (std::isfinite(v)) wf = std::clamp(v, -0.30f, 0.40f);
        } else if (!_stricmp(key, "wep_lat")) {
            const float v = static_cast<float>(std::atof(val));
            if (std::isfinite(v)) wl = std::clamp(v, -0.30f, 0.30f);
        } else if (!_stricmp(key, "wep_obj_scale")) {
            const float v = static_cast<float>(std::atof(val));
            if (std::isfinite(v)) wos = std::clamp(v, 0.55f, 1.25f);
        } else if (!_stricmp(key, "wep_ik")) {
            if (!_stricmp(val, "on") || !_stricmp(val, "1")) wik = 1;
            else if (!_stricmp(val, "off") || !_stricmp(val, "0")) wik = 0;
        } else if (!_stricmp(key, "veh_ik")) {
            if (!_stricmp(val, "on") || !_stricmp(val, "1")) vik = 1;
            else if (!_stricmp(val, "off") || !_stricmp(val, "0")) vik = 0;
        } else if (!_stricmp(key, "vol")) {
            const float v = static_cast<float>(std::atof(val));
            if (std::isfinite(v)) vol = std::clamp(v, 0.0f, 1.0f);
        } else if (!_stricmp(key, "kb_layout")) {
            if (!_stricmp(val, "auto") || !_stricmp(val, "0")) kbl = 0;
            else if (!_stricmp(val, "qwerty") || !_stricmp(val, "wasd") || !_stricmp(val, "1")) kbl = 1;
            else if (!_stricmp(val, "azerty") || !_stricmp(val, "zqsd") || !_stricmp(val, "2")) kbl = 2;
        } else if (!_stricmp(key, "auto_update")) {
            if (!_stricmp(val, "on") || !_stricmp(val, "1") || !_stricmp(val, "true")) au = 1;
            else if (!_stricmp(val, "off") || !_stricmp(val, "0") || !_stricmp(val, "false")) au = 0;
        } else if (!_stricmp(key, "key_toggle")) {
            const int vk = parseKeyName(val);
            if (vk >= 0) kToggle = vk;
        } else if (!_stricmp(key, "key_help")) {
            const int vk = parseKeyName(val);
            if (vk >= 0) kHelp = vk;
        } else if (!_stricmp(key, "key_jump")) {
            const int vk = parseKeyName(val);
            if (vk >= 0) kJump = vk;
        } else if (!_stricmp(key, "key_punch")) {
            const int vk = parseKeyName(val);
            if (vk >= 0) kPunch = vk;
        } else if (!_stricmp(key, "key_punch_alt")) {
            const int vk = parseKeyName(val);
            if (vk >= 0) kPunchAlt = vk;
        } else if (!_stricmp(key, "key_crouch_sm64")) {
            const int vk = parseKeyName(val);
            if (vk >= 0) kCrouchSm64 = vk;
        } else if (!_stricmp(key, "key_bowser")) {
            const int vk = parseKeyName(val);
            if (vk >= 0) kBowser = vk;
        } else if (!_stricmp(key, "key_bowser_alt")) {
            const int vk = parseKeyName(val);
            if (vk >= 0) kBowserAlt = vk;
        } else if (!_stricmp(key, "key_walk")) {
            const int vk = parseKeyName(val);
            if (vk >= 0) kWalk = vk;
        } else if (!_stricmp(key, "key_blj")) {
            const int vk = parseKeyName(val);
            if (vk >= 0) kBlj = vk;
        } else if (!_stricmp(key, "key_weapon")) {
            const int vk = parseKeyName(val);
            if (vk >= 0) kWeapon = vk;
        } else if (!_stricmp(key, "key_aim")) {
            const int vk = parseKeyName(val);
            if (vk >= 0) kAim = vk;
        } else if (!_stricmp(key, "key_enter")) {
            const int vk = parseKeyName(val);
            if (vk >= 0) kEnter = vk;
        } else if (!_stricmp(key, "key_cover")) {
            const int vk = parseKeyName(val);
            if (vk >= -1) kCover = vk;
        } else if (!_stricmp(key, "key_crouch_gta")) {
            const int vk = parseKeyName(val);
            if (vk >= 0) kCrouchGta = vk;
        } else if (!_stricmp(key, "key_cam_reset")) {
            const int vk = parseKeyName(val);
            if (vk >= 0) kCamReset = vk;
        }
    }
    std::fclose(f);

    bool chg =
        (mv != mvMode.exchange(mv)) |
        (gb != gbufMode.exchange(gb)) |
        (dp != depthMode.exchange(dp)) |
        (sh != shadowMode.exchange(sh)) |
        (stM != stencilMode.exchange(stM)) |
        (ht != hitTag.exchange(ht)) |
        (vc != voiceCut.exchange(vc)) |
        (vd != voiceDelayMs.exchange(vd)) |
        (hm != hideMode.exchange(hm)) |
        (va != vehAnim.exchange(va)) |
        (rm != rigMode.exchange(rm)) |
        (vik != vehIK.exchange(vik)) |
        (wik != wepIK.exchange(wik)) |
        (cm != camMode.exchange(cm)) |
        (as != autoStart.exchange(as)) |
        (chm != charMode.exchange(chm)) |
        (duo != duoMode.exchange(duo)) |
        (mp != multiPass.exchange(mp)) |
        (au != autoUpdate.exchange(au)) |
        (kbl != kbLayout.exchange(kbl)) |
        (kToggle != keyToggle.exchange(kToggle)) |
        (kHelp != keyHelp.exchange(kHelp)) |
        (kJump != keyJump.exchange(kJump)) |
        (kPunch != keyPunch.exchange(kPunch)) |
        (kPunchAlt != keyPunchAlt.exchange(kPunchAlt)) |
        (kCrouchSm64 != keyCrouchSm64.exchange(kCrouchSm64)) |
        (kBowser != keyBowser.exchange(kBowser)) |
        (kBowserAlt != keyBowserAlt.exchange(kBowserAlt)) |
        (kWalk != keyWalk.exchange(kWalk)) |
        (kBlj != keyBlj.exchange(kBlj)) |
        (kWeapon != keyWeapon.exchange(kWeapon)) |
        (kAim != keyAim.exchange(kAim)) |
        (kEnter != keyEnter.exchange(kEnter)) |
        (kCover != keyCover.exchange(kCover)) |
        (kCrouchGta != keyCrouchGta.exchange(kCrouchGta)) |
        (kCamReset != keyCamReset.exchange(kCamReset));

    if (std::fabs(cb - camBias.exchange(cb)) > 0.001f) chg = true;
    if (std::fabs(cd - camDist.exchange(cd)) > 0.01f) chg = true;
    if (std::fabs(ch - camH.exchange(ch)) > 0.01f) chg = true;
    if (std::fabs(cad - camAimDist.exchange(cad)) > 0.01f) chg = true;
    if (std::fabs(cah - camAimH.exchange(cah)) > 0.01f) chg = true;
    if (std::fabs(car - camAimRight.exchange(car)) > 0.01f) chg = true;
    if (std::fabs(vz - vehZ.exchange(vz)) > 0.001f) chg = true;
    if (std::fabs(vf - vehFwd.exchange(vf)) > 0.001f) chg = true;
    if (std::fabs(vl - vehLat.exchange(vl)) > 0.001f) chg = true;
    if (std::fabs(vp - vehPitch.exchange(vp)) > 0.05f) chg = true;
    if (std::fabs(vs - vehScale.exchange(vs)) > 0.001f) chg = true;
    if (std::fabs(vlg - vehLag.exchange(vlg)) > 0.01f) chg = true;
    if (std::fabs(rs - rigScale.exchange(rs)) > 0.001f) chg = true;
    if (std::fabs(ws - wepScale.exchange(ws)) > 0.001f) chg = true;
    if (std::fabs(wz - wepZ.exchange(wz)) > 0.001f) chg = true;
    if (std::fabs(wf - wepFwd.exchange(wf)) > 0.001f) chg = true;
    if (std::fabs(wl - wepLat.exchange(wl)) > 0.001f) chg = true;
    if (std::fabs(wos - wepObjScale.exchange(wos)) > 0.005f) chg = true;
    if (std::fabs(vol - audioVol.exchange(vol)) > 0.005f) chg = true;

    if (chg) {
        logf("tune.cfg applied mv=%d gb=%d dp=%d sh=%d mp=%d rig=%d(s=%.2f ws=%.2f wz=%.2f wf=%.2f wl=%.2f wos=%.2f) cam=%d(d=%.2f h=%.2f aim=%.2f/%.2f/%.2f) char=%d duo=%d vc=%d auto=%d vol=%.2f kb=%d",
             mv, gb, dp, sh, mp, rm, rs, ws, wz, wf, wl, wos, cm, cd, ch, cad, cah, car, chm, duo, vc, as, vol, kbl);
    }
}

} // namespace v64
