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
        (mp != multiPass.exchange(mp));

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
        logf("tune.cfg applied mv=%d gb=%d dp=%d sh=%d mp=%d rig=%d(s=%.2f ws=%.2f wz=%.2f wf=%.2f wl=%.2f wos=%.2f) cam=%d(d=%.2f h=%.2f aim=%.2f/%.2f/%.2f) char=%d duo=%d vc=%d auto=%d vol=%.2f",
             mv, gb, dp, sh, mp, rm, rs, ws, wz, wf, wl, wos, cm, cd, ch, cad, cah, car, chm, duo, vc, as, vol);
    }
}

} // namespace v64
