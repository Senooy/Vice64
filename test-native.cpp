#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <d3d12.h>
#include <wrl/client.h>
#include <DirectXPackedVector.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <mutex>

#include "audio/audio_engine.h"
#include "core/config.h"
#include "core/input.h"
#include "core/log.h"
#include "core/math.h"
#include "core/updater.h"
#include "render/d3d12_hook.h"
#include "render/scene_renderer.h"
#include "rig/peach_rom.h"
#include "rig/rig_types.h"
#include "rig/skeleton_rig.h"
#include "rig/weapon_meshes.h"
#include "sim/sim_types.h"
#include "sim/sm64_sim.h"

extern "C" ID3D12Resource* WINAPI Vice64DepthV1(
    ID3D12GraphicsCommandList* l, uint64_t frame, UINT df, UINT flags,
    const D3D12_VIEWPORT* vp, const RECT* rect, uint64_t factors,
    size_t depthRes, UINT sameRes, UINT rtCount, UINT rt0Fmt);

extern "C" ID3D12Resource* WINAPI Vice64SceneV2(
    ID3D12GraphicsCommandList* l, uint64_t frame, const UINT* fmt, UINT df, UINT flags,
    const D3D12_VIEWPORT* vp, const RECT* rect, uint64_t factors);

using Microsoft::WRL::ComPtr;
using v64::V;

#define CHECK(x) if (FAILED(x)) { printf("failed line %d\n", __LINE__); return 1; }

int wmain(int argc, wchar_t** argv) {
    if (argc < 2) return 2;
    UINT depthFormat = argc > 2 ? (UINT)_wtoi(argv[2]) : 40u;

    wchar_t fullDir[MAX_PATH]{};
    DWORD nDir = GetFullPathNameW(argv[1], MAX_PATH, fullDir, nullptr);
    const std::wstring dataDir = (nDir > 0 && nDir < MAX_PATH) ? std::wstring(fullDir) : std::wstring(argv[1]);

    v64::setLogFile(stdout);
    v64::setDataDir(dataDir);
    v64::config().multiPass.store(0);
    v64::config().depthMode.store(0);

    auto simPtr = std::make_unique<v64::sim::Sm64Sim>();
    auto renPtr = std::make_unique<v64::render::SceneRenderer>();
    auto& sim = *simPtr;
    auto& renderer = *renPtr;
    v64::render::setActiveExportRenderer(&renderer);

    if (!sim.init(dataDir, /*openAudio=*/false)) return 3;

    v64::sim::SimFrame q{};
    q.run = q.ticks = 1;
    q.eye = {0, -4, 0.8f};
    q.fov = 49.55f;

    float peak = 0.0f;
    int64_t audioEnergy = 0;
    int16_t audioBuf[544 * 2 * 2]{};
    for (int k = 0; k < 90; ++k) {
        q.jump = (k >= 10 && k < 20) ? 1 : 0;
        if (!sim.simulate(q) || !renderer.publish(sim, q, 0.1f, 10000.0f)) return 4;
        if (sim.audio.pfnTick()) {
            uint32_t ns = sim.audio.tickAudio(0, 2200, audioBuf);
            for (uint32_t j = 0; j < ns * 4; ++j) audioEnergy += abs((int)audioBuf[j]);
        }
        q.foot = q.result;
        peak = std::max(peak, q.result.z);
    }
    printf("triangles=%d jump=%.2f landed=%.2f audioEnergy=%lld\n",
           q.triangles, peak, q.result.z, (long long)audioEnergy);
    if (peak < 0.5f || fabsf(q.result.z) > 0.1f) return 5;
    if (audioEnergy < 10000) return 42;

    // Exercise 0.4.x-0.8.17 gameplay coverage: swimming, seated vehicle pose, cover, rig, weapons, Peach ROM, Duo!
    {
        v64::sim::SimFrame sw = q;
        sw.hasWater = true;
        sw.waterZ = 2.0f;
        sw.jump = 0;
        bool enteredSwim = false;
        for (int k = 0; k < 20; ++k) {
            if (!sim.simulate(sw)) return 43;
            sw.foot = sw.result;
            if ((sim.mario.action & v64::sim::ACT_FLAG_SWIMMING) != 0) enteredSwim = true;
        }
        if (!enteredSwim) return 44;

        // Test seated vehicle custom pose & bounds
        {
            std::lock_guard lock(sim.lock);
            sm64_set_mario_action(sim.id, v64::sim::ACT_CUSTOM_POSE);
            sm64_set_mario_position(sim.id, 0, 0, 0);
            if (sim.setMarioFaceAngle) sim.setMarioFaceAngle(sim.id, v64::kPi);
            if (sim.setMarioWaterLevel) sim.setMarioWaterLevel(sim.id, -11000);
            if (sim.setMarioAnimation) sim.setMarioAnimation(sim.id, v64::sim::MARIO_ANIM_SLIDING_ON_BOTTOM_WITH_LIGHT_OBJ);
            if (sim.setMarioAnimFrame) sim.setMarioAnimFrame(sim.id, 0);
            SM64MarioInputs z{};
            sm64_mario_tick(sim.id, &z, &sim.mario, &sim.geo);
            // Verify recursive_mutex never deadlocks even if playGlobal is called under lock
            sim.audio.playGlobal(v64::audio::SOUND_MARIO_WAAAOOOW);
        }

        float minZ = 99, maxZ = -99, minY = 99, maxY = -99, gloveY = -99, gloveZ = 0;
        const float* posPtr = sim.curPos();
        for (uint32_t vi = 0; vi < sim.geo.numTrianglesUsed * 3u; ++vi) {
            float ly = -(posPtr[3 * vi + 2] - sim.mario.position[2]) / v64::kSm64Scale;
            float lz = (posPtr[3 * vi + 1] - sim.mario.position[1]) / v64::kSm64Scale;
            minY = std::min(minY, ly); maxY = std::max(maxY, ly);
            minZ = std::min(minZ, lz); maxZ = std::max(maxZ, lz);
            if (sim.colors[3 * vi] > 0.85f && sim.colors[3 * vi + 1] > 0.85f &&
                sim.colors[3 * vi + 2] > 0.85f && ly > gloveY) {
                gloveY = ly;
                gloveZ = lz;
            }
        }
        v64::render::PoseOverride64 ov{};
        ov.active = true;
        ov.hideShadow = true;
        ov.anchor = {0, 0, 0};
        ov.scale = 0.86f;
        if (!renderer.publish(sim, q, 0.1f, 10000.0f, 1.0f, 0.45f, 0.35f, 1.0f, &ov)) return 45;

        // Test wall cover sidestep animation & verify zero vertex collapse / deformation with zero-copy savePrevPose!
        sim.hasPrevPose = false;
        float covMinH = 99.0f, covMaxH = 0.0f;
        for (int cf = 0; cf < 20; ++cf) {
            std::lock_guard lock(sim.lock);
            sim.savePrevPose();
            sim.origin = sim.pos = {0.07f * cf, 0, 0};
            sm64_set_mario_position(sim.id, 0, 0, 0);
            if (sim.setMarioFaceAngle) sim.setMarioFaceAngle(sim.id, 0.0f);
            if (sim.setMarioAnimation) {
                sim.setMarioAnimation(sim.id, cf < 5 ? v64::sim::MARIO_ANIM_STAND_AGAINST_WALL
                                                     : v64::sim::MARIO_ANIM_SIDESTEP_LEFT);
            }
            SM64MarioInputs z{};
            sm64_mario_tick(sim.id, &z, &sim.mario, &sim.geo);
            if (cf > 0 && !renderer.publish(sim, q, 0.1f, 10000.0f, 0.5f)) return 47;
            const auto& sc = renderer.activeScene();
            float lo = 99.0f, hi = -99.0f;
            for (UINT vi = 0; vi < sc.count; ++vi) {
                lo = std::min(lo, sc.data[vi].relative.z);
                hi = std::max(hi, sc.data[vi].relative.z);
            }
            covMinH = std::min(covMinH, hi - lo);
            covMaxH = std::max(covMaxH, hi - lo);
        }
        if (covMinH < 0.95f || covMaxH > 2.10f) return 48;

        sim.audio.playDialogueVoice(0x12345678u);

        // Test 15-part GTA VI skeleton retargeter + 2-bone steering-wheel Hand IK!
        if (!sim.marioRig.ready) return 49;
        {
            v64::rig::GtaPose drv{}; drv.valid = true;
            drv.b[v64::rig::GB_PELVIS] = { 0.00f, 0.00f, 0.00f};
            drv.b[v64::rig::GB_SPINE3] = { 0.00f,-0.04f, 0.45f};
            drv.b[v64::rig::GB_NECK]   = { 0.00f,-0.02f, 0.58f};
            drv.b[v64::rig::GB_HEAD]   = { 0.00f, 0.02f, 0.72f};
            drv.b[v64::rig::GB_L_SH]   = {-0.19f,-0.03f, 0.48f};
            drv.b[v64::rig::GB_L_EL]   = {-0.25f, 0.16f, 0.28f};
            drv.b[v64::rig::GB_L_HD]   = {-0.18f, 0.42f, 0.28f};
            drv.b[v64::rig::GB_R_SH]   = {+0.19f,-0.03f, 0.48f};
            drv.b[v64::rig::GB_R_EL]   = {+0.25f, 0.16f, 0.28f};
            drv.b[v64::rig::GB_R_HD]   = {+0.18f, 0.42f, 0.28f};
            drv.b[v64::rig::GB_L_HIP]  = {-0.10f, 0.00f,-0.02f};
            drv.b[v64::rig::GB_L_KN]   = {-0.12f, 0.40f, 0.02f};
            drv.b[v64::rig::GB_L_FT]   = {-0.12f, 0.50f,-0.38f};
            drv.b[v64::rig::GB_R_HIP]  = {+0.10f, 0.00f,-0.02f};
            drv.b[v64::rig::GB_R_KN]   = {+0.12f, 0.40f, 0.02f};
            drv.b[v64::rig::GB_R_FT]   = {+0.12f, 0.50f,-0.38f};

            V mPel{}, mLH{}, mRH{};
            sim.origin = sim.pos = {0, 0, 0};
            if (!sim.marioRig.buildPose(drv, &sim.peachRom, {0, 0, 0}, 0.86f, true, true, true,
                                        0.0f, 0.04f, 0.02f, -1.0f,
                                        sim.curPos(), sim.curNorm(), sim.colors, sim.uv,
                                        v64::kSm64Scale, 1.15f, &mPel, &mLH, &mRH)) return 50;
            float lErr = (mLH - drv.b[v64::rig::GB_L_HD]).len();
            float rErr = (mRH - drv.b[v64::rig::GB_R_HD]).len();
            if (lErr > 0.18f || rErr > 0.18f) return 51;

            // Standing skeleton grounding & proportional height
            v64::rig::GtaPose stdP{}; stdP.valid = true;
            stdP.b[v64::rig::GB_PELVIS] = { 0.00f, 0.00f, 0.95f};
            stdP.b[v64::rig::GB_SPINE3] = { 0.00f, 0.00f, 1.40f};
            stdP.b[v64::rig::GB_NECK]   = { 0.00f, 0.00f, 1.54f};
            stdP.b[v64::rig::GB_HEAD]   = { 0.00f, 0.02f, 1.70f};
            stdP.b[v64::rig::GB_L_SH]   = {-0.20f, 0.00f, 1.44f};
            stdP.b[v64::rig::GB_L_EL]   = {-0.24f,-0.02f, 1.15f};
            stdP.b[v64::rig::GB_L_HD]   = {-0.22f, 0.05f, 0.88f};
            stdP.b[v64::rig::GB_R_SH]   = {+0.20f, 0.00f, 1.44f};
            stdP.b[v64::rig::GB_R_EL]   = {+0.24f,-0.02f, 1.15f};
            stdP.b[v64::rig::GB_R_HD]   = {+0.22f, 0.05f, 0.88f};
            stdP.b[v64::rig::GB_L_HIP]  = {-0.10f, 0.00f, 0.92f};
            stdP.b[v64::rig::GB_L_KN]   = {-0.10f, 0.04f, 0.48f};
            stdP.b[v64::rig::GB_L_FT]   = {-0.10f, 0.00f, 0.08f};
            stdP.b[v64::rig::GB_R_HIP]  = {+0.10f, 0.00f, 0.92f};
            stdP.b[v64::rig::GB_R_KN]   = {+0.10f, 0.04f, 0.48f};
            stdP.b[v64::rig::GB_R_FT]   = {+0.10f, 0.00f, 0.08f};

            if (!sim.marioRig.buildPose(stdP, &sim.peachRom, {0, 0, 0}, 1.00f, false, false, false,
                                        0, 0, 0, 0.0f,
                                        sim.curPos(), sim.curNorm(), sim.colors, sim.uv,
                                        v64::kSm64Scale)) return 52;
            float rMinZ = 99, rMaxZ = -99;
            for (int vi = 0; vi < v64::rig::TOTAL_TRIS * 3; ++vi) {
                float gz = sim.curPos()[3 * vi + 1] / v64::kSm64Scale;
                if (!std::isfinite(gz)) return 53;
                rMinZ = std::min(rMinZ, gz); rMaxZ = std::max(rMaxZ, gz);
            }
            if (fabsf(rMinZ) > 0.06f || rMaxZ < 1.30f || rMaxZ > 1.70f) return 54;

            // Crouched rifle aiming pose (2-handed Gun Hand IK)
            v64::rig::GtaPose gunP = stdP;
            gunP.b[v64::rig::GB_PELVIS] = { 0.00f,-0.06f, 0.62f};
            gunP.b[v64::rig::GB_SPINE3] = { 0.00f, 0.04f, 1.00f};
            gunP.b[v64::rig::GB_NECK]   = { 0.00f, 0.08f, 1.12f};
            gunP.b[v64::rig::GB_HEAD]   = { 0.00f, 0.12f, 1.24f};
            gunP.b[v64::rig::GB_L_SH]   = {-0.18f, 0.06f, 1.02f};
            gunP.b[v64::rig::GB_L_EL]   = {-0.15f, 0.28f, 0.88f};
            gunP.b[v64::rig::GB_L_HD]   = { 0.02f, 0.50f, 0.96f};
            gunP.b[v64::rig::GB_R_SH]   = {+0.18f, 0.04f, 1.02f};
            gunP.b[v64::rig::GB_R_EL]   = {+0.24f, 0.16f, 0.88f};
            gunP.b[v64::rig::GB_R_HD]   = {+0.08f, 0.30f, 0.94f};
            V gPel{}, gLH{}, gRH{};
            if (!sim.marioRig.buildPose(gunP, &sim.peachRom, {0, 0, 0}, 1.05f, false, true, true,
                                        0, 0, 0, 0.0f,
                                        sim.curPos(), sim.curNorm(), sim.colors, sim.uv,
                                        v64::kSm64Scale, 1.40f, &gPel, &gLH, &gRH)) return 55;
            float gLErr = (gLH - gunP.b[v64::rig::GB_L_HD]).len();
            float gRErr = (gRH - gunP.b[v64::rig::GB_R_HD]).len();
            if (gLErr > 0.18f || gRErr > 0.18f) return 56;

            // Procedural Mario armed animations + N64 3D weapons + 2 back-slung + 2 N64 heist duffel bags
            v64::rig::ArmedAnimState ast{};
            v64::rig::CarriedWeapons cwAll{};
            cwAll.hasBackRight = true; cwAll.backRightKind = v64::rig::WK_SNIPER;
            cwAll.hasBackLeft  = true; cwAll.backLeftKind  = v64::rig::WK_RIFLE;
            cwAll.hasLeftHand  = true; cwAll.leftHandKind  = v64::rig::WK_SHOTGUN;
            cwAll.backBagCount = 1;    cwAll.hasBagLeftHand = true;
            uint32_t armedTris = 0;
            for (int af = 0; af < 15; ++af) {
                if (!v64::rig::buildArmedPose(sim.marioRig, &sim.peachRom, ast, v64::rig::WK_PISTOL,
                                              {0, 0, 0}, 0.0f, {0.0f, 2.2f, 0.0f}, 0.0f, 0.05f,
                                              false, (af == 14), true, false, 1.0f / 30.0f,
                                              1.0f, 1.0f, 0, 0, 0, {0, 0, 0},
                                              sim.curPos(), sim.curNorm(), sim.colors, sim.uv,
                                              v64::kSm64Scale, armedTris, &cwAll)) return 57;
            }
            if (armedTris <= (uint32_t)v64::rig::TOTAL_TRIS + 300 || armedTris > v64::rig::MAX_TRIS_CAP) return 58;
            float aMinZ = 99, aMaxZ = -99;
            for (uint32_t vi = 0; vi < armedTris * 3u; ++vi) {
                float gz = sim.curPos()[3 * vi + 1] / v64::kSm64Scale;
                if (!std::isfinite(gz)) return 59;
                aMinZ = std::min(aMinZ, gz); aMaxZ = std::max(aMaxZ, gz);
            }
            if (aMinZ < -0.12f || aMaxZ < 1.05f || aMaxZ > 1.75f) return 60;

            // SM64 live torso + gloves extraction + 2 back rifles + 2 N64 heist duffel bags
            v64::rig::AttachFrame smAf{};
            {
                std::lock_guard lock(sim.lock);
                sm64_set_mario_action(sim.id, v64::sim::ACT_IDLE);
                sm64_set_mario_position(sim.id, 0, 0, 0);
                SM64MarioInputs z0{};
                sm64_mario_tick(sim.id, &z0, &sim.mario, &sim.geo);
                if (!v64::rig::MarioRig::extractSM64AttachFrame(
                        sim.curPos(), sim.geo.numTrianglesUsed, sim.origin,
                        v64::kSm64Scale, sim.mario.faceAngle, smAf)) return 61;
                v64::rig::CarriedWeapons cw2Bags = cwAll;
                cw2Bags.backBagCount = 2; cw2Bags.hasBagLeftHand = false; cw2Bags.hasBagRightHand = false;
                uint32_t tc = sim.geo.numTrianglesUsed;
                v64::rig::emitCarriedWeapons(cw2Bags, smAf, 1.0f, 1.0f, true, true, sim.origin,
                                             sim.curPos(), sim.curNorm(), sim.colors, sim.uv,
                                             v64::kSm64Scale, tc);
                if (tc <= (uint32_t)v64::rig::TOTAL_TRIS + 320 || tc > v64::rig::MAX_TRIS_CAP) return 62;
                sim.geo.numTrianglesUsed = (uint16_t)tc;
            }
            printf("0.8.7 rig+armed+carried+2bags OK: wheelIK=(%.3f,%.3f)m gunIK=(%.3f,%.3f)m standZ=[%.2f..%.2f]m crouchArmedZ=[%.2f..%.2f]m armedAllTris=%u sm64AllTris=%u\n",
                   lErr, rErr, gLErr, gRErr, rMinZ, rMaxZ, aMinZ, aMaxZ, armedTris, (unsigned)sim.geo.numTrianglesUsed);

            // Original 1996 N64 Princess Peach ROM tests
            {
                if (!sim.peachRom.ready || sim.peachRom.totalTris != 776) return 63;
                uint32_t pStandTris = 0, pArmedTris = 0;
                if (!sim.marioRig.buildPose(stdP, &sim.peachRom, {0, 0, 0}, 1.00f, false, false, false,
                                            0, 0, 0, 0.0f,
                                            sim.curPos(), sim.curNorm(), sim.colors, sim.uv,
                                            v64::kSm64Scale, 1.12f, nullptr, nullptr, nullptr, nullptr,
                                            true, &pStandTris)) return 64;
                if (pStandTris != 776) return 64;
                float pMinZ = 99, pMaxZ = -99;
                for (uint32_t vi = 0; vi < pStandTris * 3u; ++vi) {
                    float gz = sim.curPos()[3 * vi + 1] / v64::kSm64Scale;
                    if (!std::isfinite(gz) || !std::isfinite(sim.curPos()[3 * vi]) || !std::isfinite(sim.curPos()[3 * vi + 2])) return 65;
                    pMinZ = std::min(pMinZ, gz); pMaxZ = std::max(pMaxZ, gz);
                }
                if (fabsf(pMinZ) > 0.08f || pMaxZ < 1.35f || pMaxZ > 1.72f) return 66;
                v64::rig::ArmedAnimState pAst{};
                if (!v64::rig::buildArmedPose(sim.marioRig, &sim.peachRom, pAst, v64::rig::WK_RIFLE,
                                              {0, 0, 0}, 0.0f, {0, 1.5f, 0}, 0.0f, 0.02f,
                                              true, true, false, false, 1.0f / 30.0f,
                                              1.0f, 1.0f, 0, 0, 0, {0, 0, 0},
                                              sim.curPos(), sim.curNorm(), sim.colors, sim.uv,
                                              v64::kSm64Scale, pArmedTris, &cwAll, true)) return 67;
                if (pArmedTris <= 776u + 300u || pArmedTris > v64::rig::MAX_TRIS_CAP) return 68;

                uint32_t pSmTris = 0;
                {
                    std::lock_guard lock(sim.lock);
                    sm64_set_mario_action(sim.id, v64::sim::ACT_IDLE);
                    sm64_set_mario_position(sim.id, 0, 0, 0);
                    SM64MarioInputs z0{};
                    sm64_mario_tick(sim.id, &z0, &sim.mario, &sim.geo);
                    if (!v64::rig::MarioRig::replaceSM64WithPeach(
                            sim.peachRom, sim.curPos(), sim.curNorm(), sim.colors, sim.uv,
                            sim.geo.numTrianglesUsed, sim.origin, v64::kSm64Scale, sim.mario.faceAngle)) return 69;
                    pSmTris = sim.geo.numTrianglesUsed;
                }
                if (pSmTris != 776) return 70;
                if (!renderer.publish(sim, q, 0.1f, 10000.0f)) return 71;
                printf("0.8.12 Original N64 Peach ROM OK: standTris=%u Z=[%.2f..%.2f]m armedAllTris=%u sm64PeachTris=%u\n",
                       pStandTris, pMinZ, pMaxZ, pArmedTris, pSmTris);

                // N64 throwables & melee weapons
                for (auto tk : {v64::rig::WK_MOLOTOV, v64::rig::WK_GRENADE, v64::rig::WK_STICKY,
                                v64::rig::WK_KNIFE, v64::rig::WK_MELEE}) {
                    uint32_t tTris = 0;
                    if (!v64::rig::buildArmedPose(sim.marioRig, &sim.peachRom, pAst, tk,
                                                  {0, 0, 0}, 0.0f, {0, 1.0f, 0}, 0.0f, 0.05f,
                                                  true, true, false, false, 1.0f / 30.0f,
                                                  1.0f, 1.0f, 0, 0, 0, {0, 0, 0},
                                                  sim.curPos(), sim.curNorm(), sim.colors, sim.uv,
                                                  v64::kSm64Scale, tTris, nullptr, false)) return 72;
                    if (tTris <= (uint32_t)v64::rig::TOTAL_TRIS + 30u || tTris > v64::rig::MAX_TRIS_CAP) return 73;
                }
                printf("0.8.14 N64 throwables+melee OK (Molotov, Grenade, Sticky, Knife, Bat)\n");

                // Simultaneous Duo Rendering (Mario + 1996 N64 Peach = 1528 tris) + Shuffle-bag + Peach Mute
                {
                    v64::rig::GtaPose peachP = stdP;
                    for (int bi = 0; bi < v64::rig::GB_COUNT; ++bi) peachP.b[bi].x += 1.20f;
                    uint32_t duoTris = 0;
                    if (!sim.marioRig.buildPose(stdP, &sim.peachRom, {0, 0, 0}, 1.00f, false, false, false,
                                                0, 0, 0, 0.0f, sim.curPos(), sim.curNorm(), sim.colors, sim.uv,
                                                v64::kSm64Scale, 1.12f, nullptr, nullptr, nullptr, nullptr,
                                                false, &duoTris, false)) return 74;
                    if (duoTris != (uint32_t)v64::rig::TOTAL_TRIS) return 74;
                    if (!sim.marioRig.buildPose(peachP, &sim.peachRom, {0, 0, 0}, 1.00f, false, false, false,
                                                0, 0, 0, 0.0f, sim.curPos(), sim.curNorm(), sim.colors, sim.uv,
                                                v64::kSm64Scale, 1.12f, nullptr, nullptr, nullptr, nullptr,
                                                true, &duoTris, true)) return 75;
                    if (duoTris != (uint32_t)v64::rig::TOTAL_TRIS + 776u) return 75;
                    sim.geo.numTrianglesUsed = (uint16_t)duoTris;
                    if (!renderer.publish(sim, q, 0.1f, 10000.0f, 0.5f, 0.45f, 0.35f, 1.0f, nullptr,
                                          (UINT)v64::rig::TOTAL_TRIS * 3u,
                                          (UINT)v64::rig::TOTAL_TRIS * 3u, 776u * 3u)) return 76;
                    if (renderer.activeScene().count != duoTris * 3u) return 76;

                    // 0.9.0 Performance Microbenchmark on 1,528-tri Duo frame!
                    {
                        constexpr int kBenchIters = 1000;
                        D3D12_VIEWPORT bvp{0, 0, 1280, 720, 0, 1};
                        v64::render::History64 benchHist{};
                        // Build rest joint array for direct emitPeachParts benchmark
                        V bPos[v64::rig::P_COUNT]{};
                        v64::Basis bBas[v64::rig::P_COUNT]{};
                        for (int pi = 0; pi < v64::rig::P_COUNT; ++pi) {
                            bPos[pi] = sim.marioRig.restJoint[pi];
                            bBas[pi] = sim.marioRig.restBasis[pi];
                        }

                        // Warmup
                        uint32_t tcWarm = 0;
                        v64::rig::MarioRig::emitPeachParts(
                            sim.peachRom, bPos, bBas, 1.0f, 1.0f, 1.0f, false, 0.0f, 0.0f,
                            {0, 0, 0}, sim.curPos(), sim.curNorm(), sim.colors, sim.uv,
                            v64::kSm64Scale, tcWarm);

                        const double t0 = v64::qpcSeconds();
                        for (int it = 0; it < kBenchIters; ++it) {
                            uint32_t tc = 0;
                            v64::rig::MarioRig::emitPeachParts(
                                sim.peachRom, bPos, bBas, 1.0f, 1.0f, 1.0f, false, 0.0f, 0.0f,
                                {0, 0, 0}, sim.curPos(), sim.curNorm(), sim.colors, sim.uv,
                                v64::kSm64Scale, tc);
                        }
                        const double t1 = v64::qpcSeconds();

                        // Rebuild 1528-tri Duo mesh in sim buffer before benchmarking publish + History64
                        duoTris = 0;
                        sim.marioRig.buildPose(stdP, &sim.peachRom, {0, 0, 0}, 1.00f, false, false, false,
                                               0, 0, 0, 0.0f, sim.curPos(), sim.curNorm(), sim.colors, sim.uv,
                                               v64::kSm64Scale, 1.12f, nullptr, nullptr, nullptr, nullptr,
                                               false, &duoTris, false);
                        sim.marioRig.buildPose(peachP, &sim.peachRom, {0, 0, 0}, 1.00f, false, false, false,
                                               0, 0, 0, 0.0f, sim.curPos(), sim.curNorm(), sim.colors, sim.uv,
                                               v64::kSm64Scale, 1.12f, nullptr, nullptr, nullptr, nullptr,
                                               true, &duoTris, true);
                        sim.geo.numTrianglesUsed = (uint16_t)duoTris;

                        const double t2 = v64::qpcSeconds();
                        for (int it = 0; it < kBenchIters; ++it) {
                            renderer.publish(sim, q, 0.1f, 10000.0f, 0.5f, 0.45f, 0.35f, 1.0f, nullptr,
                                             (UINT)v64::rig::TOTAL_TRIS * 3u,
                                             (UINT)v64::rig::TOTAL_TRIS * 3u, 776u * 3u);
                        }
                        const double t3 = v64::qpcSeconds();

                        auto& benchScene = renderer.activeScene();
                        benchHist.update(benchScene, bvp, 1, -640.0f, 360.0f);
                        const double t4 = v64::qpcSeconds();
                        for (int it = 0; it < kBenchIters; ++it) {
                            benchHist.update(benchScene, bvp, (uint64_t)(it + 2), -640.0f, 360.0f);
                        }
                        const double t5 = v64::qpcSeconds();

                        const double peachUs = (t1 - t0) * 1e6 / kBenchIters;
                        const double publishUs = (t3 - t2) * 1e6 / kBenchIters;
                        const double histUs = (t5 - t4) * 1e6 / kBenchIters;
                        printf("0.9.0 Perf Microbench (1528-tri Duo, %d iters): emitPeachParts=%.2f us, publish=%.2f us, History64::update=%.2f us (total=%.2f us/frame)\n",
                               kBenchIters, peachUs, publishUs, histUs, peachUs + publishUs + histUs);
                    }

                    // Reverse Duo: Player Peach (776) + Partner Mario (752) = 1528 tris
                    uint32_t revTris = 0;
                    if (!sim.marioRig.buildPose(stdP, &sim.peachRom, {0, 0, 0}, 1.00f, false, false, false,
                                                0, 0, 0, 0.0f, sim.curPos(), sim.curNorm(), sim.colors, sim.uv,
                                                v64::kSm64Scale, 1.12f, nullptr, nullptr, nullptr, nullptr,
                                                true, &revTris, false)) return 77;
                    if (!sim.marioRig.buildPose(peachP, &sim.peachRom, {0, 0, 0}, 1.00f, false, false, false,
                                                0, 0, 0, 0.0f, sim.curPos(), sim.curNorm(), sim.colors, sim.uv,
                                                v64::kSm64Scale, 1.12f, nullptr, nullptr, nullptr, nullptr,
                                                false, &revTris, true)) return 78;
                    if (revTris != (uint32_t)v64::rig::TOTAL_TRIS + 776u) return 78;

                    // Verify shuffle-bag plays 9 unique dialogue clips without repeating & Peach mute silences Mario voices
                    sim.audio.setMuted(true);
                    if (sim.audio.playDialogueVoice(0x1111u) != 0u) return 79;
                    sim.audio.setMuted(false);
                    uint32_t prevSnd = 0u;
                    for (int vi = 0; vi < 8; ++vi) {
                        uint32_t s = sim.audio.playDialogueVoice(0x2100u + (uint32_t)vi * 13u);
                        if (s == 0u || s == prevSnd) return 80;
                        prevSnd = s;
                    }
                    uint32_t seen[9]{};
                    for (int vi = 0; vi < 9; ++vi) {
                        uint32_t s = sim.audio.playDialogueVoice(0x2222u + (uint32_t)vi * 17u);
                        if (s == 0u || s == prevSnd) return 80;
                        for (int prev = 0; prev < vi; ++prev) if (seen[prev] == s) return 81;
                        seen[vi] = s;
                        prevSnd = s;
                    }
                    printf("0.8.16 Duo Mario+Peach OK: duoTris=%u revTris=%u shuffleBag=9/9 unique peachMute=OK\n",
                           duoTris, revTris);

                    // Verify keyboard binding parser, physical scan-code mapping, and auto-updater helpers
                    if (v64::parseKeyName("F3") != VK_F3 || v64::parseKeyName("F4") != VK_F4) return 82;
                    if (v64::parseKeyName("SPACE") != VK_SPACE || v64::formatKeyName(VK_F4) != "F4") return 82;
                    if (v64::parseKeyName("LMB") != VK_LBUTTON || v64::parseKeyName("mouse1") != VK_LBUTTON) return 82;
                    if (v64::parseKeyName("RMB") != VK_RBUTTON || v64::parseKeyName("MMB") != VK_MBUTTON) return 82;
                    if (v64::parseKeyName("LCTRL") != VK_LCONTROL || v64::parseKeyName("LALT") != VK_LMENU) return 82;
                    if (v64::parseKeyName("g") != 'G' || v64::parseKeyName("AUTO") != -1 || v64::parseKeyName("NONE") != 0) return 82;
                    if (v64::parseKeyName("not_a_key") != -2) return 82;
                    if (v64::InputPoller::scanCodeToVk(0x11) <= 0 || v64::InputPoller::scanCodeToVk(0x1E) <= 0) return 83;
                    if (v64::compareSemver("v0.9.1", "0.9.0") <= 0 || v64::compareSemver("v0.10.0", "v0.9.9") <= 0) return 84;
                    if (v64::compareSemver("v0.9.0", "0.9.0") != 0 || v64::compareSemver("v0.8.9", "0.9.0") >= 0) return 84;
                    const std::string fakeSums =
                        "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef  Vice64.asi\n"
                        "fedcba9876543210fedcba9876543210fedcba9876543210fedcba9876543210  sm64.dll\n";
                    if (v64::findSha256InSums(fakeSums, "Vice64.asi") !=
                        "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef") return 85;
                    printf("0.9.0 Keyboard/Mouse + Updater OK: parseKeyName=OK scanCodes=(fwd=0x%X left=0x%X cov=0x%X) semver=OK shaSums=OK\n",
                           v64::InputPoller::scanCodeToVk(0x11),
                           v64::InputPoller::scanCodeToVk(0x1E),
                           v64::InputPoller::scanCodeToVk(0x10));
                }
            }
        }
        printf("0.4.4 coverage OK: swim=%d wheelTris=%u Y=[%.2f..%.2f] Z=[%.2f..%.2f] glove=(y=%.2f,z=%.2f) coverH=[%.2f..%.2f]\n",
               (int)enteredSwim, (unsigned)sim.geo.numTrianglesUsed, minY, maxY, minZ, maxZ, gloveY, gloveZ, covMinH, covMaxH);

        // Restore clean standing pose for subsequent D3D12 G-buffer & shadow verification
        {
            std::lock_guard lock(sim.lock);
            sm64_set_mario_action(sim.id, v64::sim::ACT_IDLE);
            sm64_set_mario_position(sim.id, 0, 0, 0);
            if (sim.setMarioWaterLevel) sim.setMarioWaterLevel(sim.id, -11000);
        }
        q.hasWater = false; q.foot = {0, 0, 0}; q.jump = 0;
        for (int k = 0; k < 5; ++k) {
            if (!sim.simulate(q) || !renderer.publish(sim, q, 0.1f, 10000.0f)) return 46;
            q.foot = q.result;
        }
    }

    ComPtr<ID3D12Device> dev;
    v64::config().depthMode.store(0); // exercise Z-prepass + G-buffer offline verification!
    CHECK(D3D12CreateDevice(nullptr, D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&dev)))
    ComPtr<ID3D12CommandQueue> queue;
    D3D12_COMMAND_QUEUE_DESC cd{};
    CHECK(dev->CreateCommandQueue(&cd, IID_PPV_ARGS(&queue)))
    ComPtr<ID3D12CommandAllocator> alloc;
    CHECK(dev->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&alloc)))
    ComPtr<ID3D12GraphicsCommandList> list;
    CHECK(dev->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, alloc.Get(), nullptr, IID_PPV_ARGS(&list)))

    UINT fmt[] = {29, 28, 28, 28, 34, 28, depthFormat};
    D3D12_HEAP_PROPERTIES heap{};
    heap.Type = D3D12_HEAP_TYPE_DEFAULT;
    heap.CreationNodeMask = heap.VisibleNodeMask = 1;
    ComPtr<ID3D12DescriptorHeap> colorsHeap, depthHeap;
    D3D12_DESCRIPTOR_HEAP_DESC hd{D3D12_DESCRIPTOR_HEAP_TYPE_RTV, 6};
    CHECK(dev->CreateDescriptorHeap(&hd, IID_PPV_ARGS(&colorsHeap)))
    hd.Type = D3D12_DESCRIPTOR_HEAP_TYPE_DSV;
    hd.NumDescriptors = 1;
    CHECK(dev->CreateDescriptorHeap(&hd, IID_PPV_ARGS(&depthHeap)))
    auto color = colorsHeap->GetCPUDescriptorHandleForHeapStart();
    auto depth = depthHeap->GetCPUDescriptorHandleForHeapStart();

    ComPtr<ID3D12Resource> resources[7], keep[3], result;
    for (int i = 0; i < 7; ++i) {
        D3D12_RESOURCE_DESC d{};
        d.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        d.Width = 1280; d.Height = 720;
        d.MipLevels = d.DepthOrArraySize = d.SampleDesc.Count = 1;
        d.Format = (DXGI_FORMAT)fmt[i];
        d.Flags = i == 6 ? D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL : D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
        CHECK(dev->CreateCommittedResource(
            &heap, D3D12_HEAP_FLAG_NONE, &d,
            i == 6 ? D3D12_RESOURCE_STATE_DEPTH_WRITE : D3D12_RESOURCE_STATE_RENDER_TARGET,
            nullptr, IID_PPV_ARGS(&resources[i])))
        if (i == 6) dev->CreateDepthStencilView(resources[i].Get(), nullptr, depth);
        else dev->CreateRenderTargetView(resources[i].Get(), nullptr,
            {color.ptr + i * dev->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV)});
    }

    ComPtr<ID3D12QueryHeap> queries;
    D3D12_QUERY_HEAP_DESC query{D3D12_QUERY_HEAP_TYPE_OCCLUSION, 2};
    CHECK(dev->CreateQueryHeap(&query, IID_PPV_ARGS(&queries)))

    D3D12_RESOURCE_DESC d{};
    d.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    d.Width = 16; d.Height = d.MipLevels = d.DepthOrArraySize = d.SampleDesc.Count = 1;
    d.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    heap.Type = D3D12_HEAP_TYPE_READBACK;
    CHECK(dev->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &d,
                                       D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&result)))

    D3D12_VIEWPORT vp{0, 0, 1280, 720, 0, 1};
    RECT r{0, 0, 1280, 720};
    float scale[2] = {-640, 360};
    uint64_t scaleBits;
    memcpy(&scaleBits, scale, 8);

    // MV reprojection unit tests
    static v64::render::Scene64 simSc{};
    static v64::render::History64 hist{};
    simSc.count = 1; simSc.generation = 1;
    simSc.fwd = {0, 1, 0}; simSc.right = {1, 0, 0}; simSc.up = {0, 0, 1};
    simSc.scale = 1; simSc.nearZ = 0.05f;
    auto& vertex = simSc.data[0];
    vertex.relative = {0, 4, 0};
    hist.update(simSc, vp, 1, -640, 360);
    if (vertex.dx || vertex.dy) return 25;
    vertex.relative = {0.2f, 4, 0.1f};
    hist.update(simSc, vp, 2, -640, 360);
    printf("MV reprojection: %.2f %.2f pixels\n", vertex.dx * -640, vertex.dy * 360);
    if (fabsf(vertex.dx * -640 + 18) > 0.001f || fabsf(vertex.dy * 360 - 9) > 0.001f) return 26;
    hist.update(simSc, vp, 3, -640, 360);
    if (vertex.dx || vertex.dy) return 27;
    vertex.relative = {1, 4, 0};
    simSc.generation = 2;
    hist.update(simSc, vp, 4, -640, 360);
    if (vertex.dx || vertex.dy) return 28;

    list->OMSetRenderTargets(6, &color, TRUE, &depth);
    list->RSSetViewports(1, &vp);
    list->RSSetScissorRects(1, &r);
    if (Vice64SceneV2(list.Get(), 0, fmt, depthFormat, 1, &vp, &r, scaleBits)) return 20;
    renderer.ready.store(false);
    if (Vice64SceneV2(list.Get(), 0, fmt, depthFormat, 0, &vp, &r, scaleBits)) return 21;
    for (int spin = 0; spin < 500 && renderer.warm.state.load() == 1; ++spin) Sleep(10);
    if (renderer.warm.state.load() != 2) return 29;
    renderer.warm.close();
    renderer.ready.store(true);

    for (int i = 0; i < 2; ++i) {
        list->ClearDepthStencilView(depth, D3D12_CLEAR_FLAG_DEPTH, i ? 0.08f : 0.0f, 0, 0, nullptr);
        if (i) list->BeginQuery(queries.Get(), D3D12_QUERY_TYPE_OCCLUSION, i);
        keep[i].Attach(Vice64SceneV2(list.Get(), i, fmt, depthFormat, 0, &vp, &r, scaleBits));
        if (!keep[i]) return 6;
        if (Vice64SceneV2(list.Get(), i, fmt, depthFormat, 0, &vp, &r, scaleBits)) return 7;
        if (i) list->EndQuery(queries.Get(), D3D12_QUERY_TYPE_OCCLUSION, i);
    }
    list->ResolveQueryData(queries.Get(), D3D12_QUERY_TYPE_OCCLUSION, 1, 1, result.Get(), 8);

    // Exercise the real pixel shader and read its G-buffer targets (RT0, RT3, RT4, RT5).
    ComPtr<ID3D12Resource> velocities, rb0, rb3, rb5;
    d.Width = 1280 * 720 * 4;
    CHECK(dev->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &d, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&velocities)))
    CHECK(dev->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &d, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&rb0)))
    CHECK(dev->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &d, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&rb3)))
    CHECK(dev->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &d, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&rb5)))

    const float zero[4] = {}, sentinel0[4] = {0, 0, 0, 1}, sentinel5[4] = {0.25f, 0.5f, 0.75f, 1.0f};
    UINT rtvInc = dev->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
    auto rtvAt = [&](int idx) { D3D12_CPU_DESCRIPTOR_HANDLE h = color; h.ptr += idx * rtvInc; return h; };
    list->ClearRenderTargetView(rtvAt(0), sentinel0, 0, nullptr);
    list->ClearRenderTargetView(rtvAt(3), zero, 0, nullptr);
    list->ClearRenderTargetView(rtvAt(4), zero, 0, nullptr);
    list->ClearRenderTargetView(rtvAt(5), sentinel5, 0, nullptr);
    list->ClearDepthStencilView(depth, D3D12_CLEAR_FLAG_DEPTH, 0, 0, 0, nullptr);

    auto& activeSc = renderer.activeScene();
    for (UINT j = 0; j < activeSc.count; ++j) {
        activeSc.data[j].relative.x += 0.2f;
        activeSc.data[j].relative.z += 0.1f;
    }

    // Test Z-prepass depth-only draw followed by bit-identical G-buffer draw on the same frame!
    ComPtr<ID3D12Resource> keepDepth;
    list->OMSetRenderTargets(0, nullptr, FALSE, &depth);
    keepDepth.Attach(Vice64DepthV1(list.Get(), 2, depthFormat, 0, &vp, &r, scaleBits, 0x1234, 1, 0, 0));
    if (!keepDepth) return 36;
    if (Vice64DepthV1(list.Get(), 2, depthFormat, 0, &vp, &r, scaleBits, 0x1234, 1, 0, 0)) return 37;
    list->OMSetRenderTargets(6, &color, TRUE, &depth);
    keep[2].Attach(Vice64SceneV2(list.Get(), 2, fmt, depthFormat, 0, &vp, &r, scaleBits));
    if (!keep[2]) return 30;
    if (keepDepth.Get() != keep[2].Get()) return 38;

    auto copyRT = [&](int idx, DXGI_FORMAT f, ID3D12Resource* dstBuf) {
        D3D12_RESOURCE_BARRIER barrier{};
        barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        barrier.Transition = {resources[idx].Get(), 0, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_COPY_SOURCE};
        list->ResourceBarrier(1, &barrier);
        D3D12_TEXTURE_COPY_LOCATION src{}, dst{};
        src.pResource = resources[idx].Get(); src.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        dst.pResource = dstBuf; dst.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        dst.PlacedFootprint.Footprint = {f, 1280, 720, 1, 1280 * 4};
        list->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
    };
    copyRT(0, DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, rb0.Get());
    copyRT(3, DXGI_FORMAT_R8G8B8A8_UNORM, rb3.Get());
    copyRT(4, DXGI_FORMAT_R16G16_FLOAT, velocities.Get());
    copyRT(5, DXGI_FORMAT_R8G8B8A8_UNORM, rb5.Get());
    CHECK(list->Close())

    ID3D12CommandList* batch[] = {list.Get()};
    queue->ExecuteCommandLists(1, batch);
    ComPtr<ID3D12Fence> fence;
    CHECK(dev->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence)))
    CHECK(queue->Signal(fence.Get(), 1))
    HANDLE event = CreateEventW(nullptr, false, false, nullptr);
    CHECK(fence->SetEventOnCompletion(1, event))
    if (WaitForSingleObject(event, 8000) != WAIT_OBJECT_0) return 9;
    CHECK(dev->GetDeviceRemovedReason())

    uint16_t* data{};
    CHECK(velocities->Map(0, nullptr, (void**)&data))
    uint8_t *p0{}, *p3{}, *p5{};
    CHECK(rb0->Map(0, nullptr, (void**)&p0))
    CHECK(rb3->Map(0, nullptr, (void**)&p3))
    CHECK(rb5->Map(0, nullptr, (void**)&p5))

    int moving = 0, gbufChecked = 0;
    double sumX = 0, sumY = 0;
    for (int k = 0; k < 1280 * 720; ++k) {
        float dx = DirectX::PackedVector::XMConvertHalfToFloat(data[2 * k]) * scale[0];
        float dy = DirectX::PackedVector::XMConvertHalfToFloat(data[2 * k + 1]) * scale[1];
        if (dx || dy) {
            if (!(dx < -25 && dx > -60 && dy > 12 && dy < 30)) return 31;
            if (p0[4 * k + 3] != 0) return 33;
            if (abs((int)p3[4 * k] - 128) > 1 || p3[4 * k + 1] != 0 || p3[4 * k + 2] != 255 || p3[4 * k + 3] != 255) return 34;
            if (abs((int)p5[4 * k] - 64) > 1 || abs((int)p5[4 * k + 1] - 128) > 1 || abs((int)p5[4 * k + 2] - 191) > 1 || p5[4 * k + 3] != 255) return 35;
            gbufChecked++;
            moving++;
            sumX += dx;
            sumY += dy;
        }
    }
    rb0->Unmap(0, nullptr); rb3->Unmap(0, nullptr); rb5->Unmap(0, nullptr);
    velocities->Unmap(0, nullptr);
    if (moving < 100 || gbufChecked != moving) return 32;
    printf("GPU velocity: %d moving pixels, mean %.2f %.2f px, G-buffer verified=%d\n",
           moving, sumX / moving, sumY / moving, gbufChecked);

    UINT64* counts;
    CHECK(result->Map(0, nullptr, (void**)&counts))
    renderer.frameSnap.clear();
    keep[0].Reset();
    if (!renderer.depthProbe.retired.load()) return 11;
    UINT64* measured;
    CHECK(renderer.depthProbe.result->Map(0, nullptr, (void**)&measured))
    UINT64 values[] = {measured[0], counts[1]};
    counts = values;
    renderer.depthProbe.result->Unmap(0, nullptr);
    printf("D3D12 visible=%llu behind wall=%llu\n", counts[0], counts[1]);
    bool ok = counts[0] > 100 && counts[1] == 0;
    result->Unmap(0, nullptr);
    if (!ok) { CloseHandle(event); return 10; }

    // Test standalone D3D12 COM vtable hook + ground shadow on unmodified host path!
    renderer.patchedHostActive.store(false);
    renderer.draws.store(0);
    renderer.depthDraws.store(0);
    renderer.shadowDraws.store(0);
    renderer.frameSnap.clear();

    v64::render::D3D12Hook hook;
    hook.hookDeviceVtable(dev.Get());

    for (int i = 0; i < 7; ++i) {
        if (i == 6) dev->CreateDepthStencilView(resources[i].Get(), nullptr, depth);
        else dev->CreateRenderTargetView(resources[i].Get(), nullptr, {color.ptr + i * rtvInc});
    }
    ComPtr<ID3D12CommandAllocator> alloc2;
    CHECK(dev->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&alloc2)))
    ComPtr<ID3D12GraphicsCommandList> list2;
    CHECK(dev->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, alloc2.Get(), nullptr, IID_PPV_ARGS(&list2)))
    const float road[4] = {0.8f, 0.8f, 0.8f, 1.0f};
    {
        D3D12_RESOURCE_BARRIER back[4]{};
        int idxs[4] = {0, 3, 4, 5};
        for (int i = 0; i < 4; ++i) {
            back[i].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
            back[i].Transition = {resources[idxs[i]].Get(), 0, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET};
        }
        list2->ResourceBarrier(4, back);
    }
    for (int f = 0; f < 2; ++f) {
        list2->ClearDepthStencilView(depth, D3D12_CLEAR_FLAG_DEPTH, 0.0f, 0, 0, nullptr);
        list2->ClearRenderTargetView(rtvAt(0), road, 0, nullptr);
        list2->RSSetViewports(1, &vp);
        list2->RSSetScissorRects(1, &r);
        list2->OMSetRenderTargets(0, nullptr, FALSE, &depth);
        list2->SetGraphicsRootSignature(renderer.gpu.root.Get());
        list2->SetPipelineState(renderer.gpu.pipelineDepth.Get());
        list2->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        list2->DrawInstanced(0, 0, 0, 0);
        list2->OMSetRenderTargets(6, &color, TRUE, &depth);
        list2->SetPipelineState(renderer.gpu.pipeline.Get());
        list2->DrawInstanced(0, 0, 0, 0);
        list2->OMSetRenderTargets(0, nullptr, FALSE, nullptr);
    }
    {
        D3D12_RESOURCE_BARRIER toCopy{};
        toCopy.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        toCopy.Transition = {resources[0].Get(), 0, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_COPY_SOURCE};
        list2->ResourceBarrier(1, &toCopy);
        D3D12_TEXTURE_COPY_LOCATION src{}, dst{};
        src.pResource = resources[0].Get(); src.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        dst.pResource = rb0.Get(); dst.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        dst.PlacedFootprint.Footprint = {DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, 1280, 720, 1, 1280 * 4};
        list2->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
    }
    CHECK(list2->Close())
    ID3D12CommandList* batch2[] = {list2.Get()};
    queue->ExecuteCommandLists(1, batch2);
    CHECK(queue->Signal(fence.Get(), 2))
    CHECK(fence->SetEventOnCompletion(2, event))
    if (WaitForSingleObject(event, 8000) != WAIT_OBJECT_0) { CloseHandle(event); return 40; }
    CHECK(dev->GetDeviceRemovedReason())

    uint8_t* sp0{};
    CHECK(rb0->Map(0, nullptr, (void**)&sp0))
    int marioPx = 0, shadowPx = 0;
    for (int k = 0; k < 1280 * 720; ++k) {
        if (sp0[4 * k + 3] == 0) marioPx++;
        else if (sp0[4 * k + 3] == 255 && sp0[4 * k] < 225 && sp0[4 * k] > 10) shadowPx++;
    }
    rb0->Unmap(0, nullptr);
    const unsigned finalDraws = renderer.draws.load();
    const unsigned finalDepth = renderer.depthDraws.load();
    const unsigned finalShadow = renderer.shadowDraws.load();
    printf("Standalone hook: draws=%u depth=%u shadow=%u marioPx=%d shadowPx=%d\n",
           finalDraws, finalDepth, finalShadow, marioPx, shadowPx);

    v64::render::setActiveExportRenderer(nullptr);
    renderer.shutdown();
    sim.shutdown();
    CloseHandle(event);

    return (finalDraws >= 2 && finalDepth >= 1 && finalShadow >= 2 &&
            marioPx > 100 && shadowPx > 50) ? 0 : 41;
}
