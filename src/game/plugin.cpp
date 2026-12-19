#include "game/plugin.h"

#include <algorithm>
#include <cmath>
#include <memory>

#include "audio/audio_engine.h"
#include "core/config.h"
#include "core/log.h"

namespace v64::game {

namespace {
std::unique_ptr<Vice64Runtime> gRuntime;

void VISE_CALL tickThunk(void*, double dt) {
    if (gRuntime) gRuntime->onTick(dt);
}
} // namespace

std::wstring Vice64Runtime::resolveSelfAsiPath() {
    wchar_t path[32768]{};
    HMODULE selfMod = nullptr;
    if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                               GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           reinterpret_cast<LPCWSTR>(&Vice64Runtime::resolveSelfAsiPath),
                           &selfMod) &&
        selfMod && GetModuleFileNameW(selfMod, path, 32768) > 0) {
        return std::wstring(path);
    }
    return {};
}

std::wstring Vice64Runtime::resolvePluginDataDir() {
    wchar_t path[32768]{};
    HMODULE selfMod = nullptr;
    if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                               GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           reinterpret_cast<LPCWSTR>(&Vice64Runtime::resolvePluginDataDir),
                           &selfMod) &&
        selfMod && GetModuleFileNameW(selfMod, path, 32768) > 0) {
        std::wstring d(path);
        const size_t sep = d.find_last_of(L"\\/");
        if (sep != std::wstring::npos) {
            d.resize(sep);
            return d + L"\\Vice64";
        }
    }
    GetModuleFileNameW(nullptr, path, 32768);
    std::wstring d(path);
    const size_t sep = d.find_last_of(L"\\/");
    if (sep != std::wstring::npos) d.resize(sep);
    return d + L"\\plugins\\Vice64";
}

void Vice64Runtime::refreshPlayerIdentity(const Inv& inv, H h) {
    if (!h.valid() || G::handles_equal(h, cachedIdentityPed)) return;
    cachedIdentityPed = h;
    playerIsMale = inv.call<bool>(N::PED::IS_PED_MALE, h);
    playerModelHash = G::Entity(inv, h).model_hash();
    partner.learnPlayerModel(playerIsMale, playerModelHash);
}

bool Vice64Runtime::startSession(const Inv& inv, G::World& world, H h, G::Entity& e,
                                 H vehUsing, V actual, bool isCutscene, bool gameCamLive,
                                 bool edge, bool autoWant, ULONGLONG now) {
    const bool startInCutscene = isCutscene || !gameCamLive;
    auto z = floorAt(world, actual + V{0, 0, 0.4f}, h);
    auto wz = queryWaterZ(inv, actual + V{0, 0, 1.0f});
    if (!startInCutscene && !vehUsing.valid() && !z && !wz) {
        if (edge) v64::logf("F3 ignored: no ground/water");
        return false;
    }
    if (!startInCutscene && !vehUsing.valid() && z && !wz && fabsf(z->z - actual.z) > 2.5f) {
        if (edge) v64::logf("F3 ignored: no ground");
        return false;
    }
    if (!sim.init(dataDir, /*openAudio=*/true)) {
        v64::logf("sm64 initialization failed");
        return false;
    }

    renderer.resetSession();

    const float startZ = z ? z->z : (wz ? *wz - 0.4f : actual.z - 0.95f);
    baseOffset = z ? std::clamp(actual.z - z->z, 0.0f, 1.35f) : 0.95f;
    lastSafe = foot = sim.prevFoot = {actual.x, actual.y, startZ};
    active = true;
    player = h;
    serial++;
    accum = 1.0 / 30.0;
    prevSec = qpcSeconds();
    sentMs = now;
    graceMs = now;
    oldGameTimer = -1;

    combat.reset();
    voice.reset();
    veh.reset();
    rigMode.reset();
    onFoot.cancelBowserGrab(inv);
    onFoot.reset();
    playerVis.reset();
    cachedIdentityPed = {};

    veh.inVeh = vehUsing.valid();
    veh.curVeh = vehUsing;
    veh.vehEnterMs = veh.inVeh ? now : 0;
    partner.lastScanMs = 0;

    prevEnterBtn = (input.enterBtn != 0);
    prevCoverBtn = (input.coverBtn != 0);
    prevCamResetBtn = (input.camResetBtn != 0);
    prevCrouchBtn = (input.crouchBtn != 0);
    prevZBtn = (input.z != 0);

    refreshPlayerIdentity(inv, h);
    auto& cfg = v64::config();
    const int chm0 = cfg.charMode.load(std::memory_order_relaxed);
    curUsePeach = (chm0 == 2) || (chm0 == 0 && !playerIsMale);
    hasCharInit = true;

    if (!startInCutscene && inv.call<bool>(N::CAMERA::IS_CINEMATIC_IDLE_CAM_RENDERING)) {
        inv.call<bool>(N::PAD::SET_CONTROL_VALUE_NEXT_FRAME, 0, INPUT_LOOK_LR_HASH, 0.002f);
    }
    G::Ped(inv, h).set_config_flag(G::PedConfigFlag::kDrownsInWater, false);
    inv.call<void>(N::AUDIO::DISABLE_PED_PAIN_AUDIO, h, !curUsePeach);
    if (startInCutscene) {
        hidden = true;
        playerVis.hide(inv, h, false, true);
        e.set_invincible(true);
    }

    updateSunFromClock(world, sunDirX, sunDirY, dayFactor);
    sim.audio.setMuted(curUsePeach);
    sim.audio.setActive(!startInCutscene);
    if (!startInCutscene && !curUsePeach) {
        sim.audio.playGlobal(audio::SOUND_MARIO_HERE_WE_GO);
        voice.lastVoiceSwapMs = now;
    }

    v64::logf("ON run=%d char=%s(male=%d) baseOffset=%.3f camBias=%.2f inVeh=%d cut=%d auto=%d duo=%d",
              serial, curUsePeach ? "Peach" : "Mario", (int)playerIsMale, baseOffset,
              cfg.camBias.load(std::memory_order_relaxed), (int)veh.inVeh, (int)startInCutscene,
              (int)(autoWant && !edge), cfg.duoMode.load(std::memory_order_relaxed));
    d3dHook.dumpHookDiag();
    return true;
}

void Vice64Runtime::stop(const Inv& inv, const char* why) {
    cam.end(inv, false, 0);
    cam.reset();
    partner.reset(inv, player);
    playerWeps.restoreAll(inv);
    doors.reset(inv);
    renderer.resetSession();
    sim.audio.setMuted(false);
    sim.audio.setActive(false);

    combat.reset();
    voice.reset();
    veh.reset();
    rigMode.reset();
    onFoot.cancelBowserGrab(inv);
    onFoot.reset();

    if (hidden) {
        G::Entity e(inv, player);
        if (e.exists()) {
            inv.call<void>(N::TASK::TASK_SET_CROUCH_MOVEMENT, player, 0, true);
            playerVis.show(inv, player);
            e.set_has_gravity(true);
            e.set_frozen(false);
            e.set_invincible(false);
            G::Ped(inv, player).set_config_flag(G::PedConfigFlag::kDrownsInWater, true);
            inv.call<void>(N::AUDIO::DISABLE_PED_PAIN_AUDIO, player, false);
        }
    }

    playerVis.reset();
    cachedIdentityPed = {};
    curUsePeach = false;
    hasCharInit = false;
    oldGameTimer = -1;
    prevEnterBtn = prevCoverBtn = prevCamResetBtn = prevCrouchBtn = prevZBtn = false;
    hidden = false;
    active = false;
    v64::logf("OFF %s", why);
}

void Vice64Runtime::onTick(double /*dt*/) {
    const HWND win = GetForegroundWindow();
    const bool focus = inGame(win);
    const ULONGLONG now = GetTickCount64();
    if (!active && now < nextIdlePollMs) return;
    nextIdlePollMs = now + 35;

    if (focus) input.poll();
    else input.clear();

    const bool edge = focus && input.toggle && !heldToggle;
    heldToggle = focus && input.toggle;
    const bool helpEdge = focus && input.helpToggle && !heldHelpToggle;
    heldHelpToggle = focus && input.helpToggle;
    auto& cfg = v64::config();
    cfg.reloadIfChanged(dataDir);

    if (helpEdge) overlay.toggleVisible();
    overlay.syncState(focus ? win : nullptr, focus, active, curUsePeach, updater.statusText());

    const bool autoWant = (!active && cfg.autoStart.load(std::memory_order_relaxed) != 0 && !userStoppedAuto);
    if (!active && !edge && !autoWant) return;

    Inv inv(host);
    G::World world(inv);
    if (active && edge) { userStoppedAuto = true; stop(inv, "toggle"); return; }
    if (!active && edge) userStoppedAuto = false;
    if (!focus) graceMs = now;

    const H h = inv.call<H>(N::PLAYER::PLAYER_PED_ID);
    G::Entity e(inv, h);
    const bool pedAlive = h.valid() && e.exists() && !inv.call<bool>(N::ENTITY::IS_ENTITY_DEAD, h, false);
    const bool isCutscene = inv.call<bool>(N::ANIMSCENE::_IS_CUTSCENE_PLAYING);
    const bool gameCamLive = cam.active() || cam.withinGrace(now) ||
                             inv.call<bool>(N::CAMERA::IS_GAMEPLAY_CAM_RENDERING);

    if (!active) {
        if (!pedAlive) { if (edge) v64::logf("F3 ignored: no live ped"); return; }
        if (!gameCamLive && !isCutscene) {
            V cEye = v(inv.call<Vec>(N::CAMERA::GET_FINAL_RENDERED_CAM_COORD));
            V pPos = v(e.coords());
            if (!(cEye.ok() && pPos.ok() && (cEye - pPos).len() < 120.0f)) {
                if (edge) v64::logf("F3 ignored: requires gameplay/cutscene");
                return;
            }
        }
    } else if (!pedAlive) {
        cam.end(inv, false, 0);
        partner.releasePartner(inv, player, false);
        playerWeps.restoreAll(inv);
        renderer.ready.store(false, std::memory_order_release);
        graceMs = now;
        prevSec = qpcSeconds();
        return;
    } else if (!G::handles_equal(h, player)) {
        // Seamless story-mode character switch (Jason <-> Lucia)
        partner.releasePartner(inv, player, false);
        playerWeps.restoreAll(inv);
        playerVis.show(inv, player);
        G::Entity oldE(inv, player);
        if (oldE.exists()) {
            oldE.set_frozen(false);
            oldE.set_invincible(false);
            inv.call<void>(N::AUDIO::DISABLE_PED_PAIN_AUDIO, player, false);
        }
        player = h;
        rigMode.poseCache.reset();
        sim.hasPrevPose = false;
        partner.lastScanMs = 0;
        refreshPlayerIdentity(inv, h);
        G::Ped(inv, h).set_config_flag(G::PedConfigFlag::kDrownsInWater, false);
        const int chSw = cfg.charMode.load(std::memory_order_relaxed);
        const bool swPeach = (chSw == 2) || (chSw == 0 && !playerIsMale);
        inv.call<void>(N::AUDIO::DISABLE_PED_PAIN_AUDIO, h, !swPeach);
        sim.audio.setMuted(swPeach);
        e.set_invincible(true);
        playerVis.hide(inv, h, false, true);
        v64::logf("character switched -> re-linked %s seamlessly", swPeach ? "Peach" : "Mario");
    }

    H vehUsing = inv.call<H>(N::PED::GET_VEHICLE_PED_IS_USING, h, false);
    V actual = v(e.coords());
    if (!actual.ok()) {
        if (active) { renderer.ready.store(false, std::memory_order_release); graceMs = now; prevSec = qpcSeconds(); }
        return;
    }

    if (!active && !startSession(inv, world, h, e, vehUsing, actual, isCutscene, gameCamLive, edge, autoWant, now)) {
        return;
    }

    refreshPlayerIdentity(inv, h);
    const int chmNow = cfg.charMode.load(std::memory_order_relaxed);
    const bool usePeach = (chmNow == 2) || (chmNow == 0 && !playerIsMale);
    if (!hasCharInit || usePeach != curUsePeach) {
        curUsePeach = usePeach;
        hasCharInit = true;
        sim.hasPrevPose = false;
        inv.call<void>(N::AUDIO::DISABLE_PED_PAIN_AUDIO, h, !usePeach);
        v64::logf("character -> %s (isMale=%d cfgChar=%d)",
                  usePeach ? "Princess Peach (Lucia)" : "Mario (Jason)", (int)playerIsMale, chmNow);
    }

    const int timer = inv.call<int>(N::MISC::GET_GAME_TIMER);
    const bool paused = (timer == oldGameTimer);
    oldGameTimer = timer;
    sim.audio.setMuted(usePeach);
    sim.audio.setActive(active && !paused && focus && !isCutscene);
    if (paused) {
        // Keep Mario/Peach visible & orbitable in Pause -> Photo Mode!
        prevSec = qpcSeconds();
        graceMs = now;
        V pe = v(inv.call<Vec>(N::CAMERA::GET_FINAL_RENDERED_CAM_COORD));
        V pr = v(inv.call<Vec>(N::CAMERA::GET_FINAL_RENDERED_CAM_ROT, 2));
        float pf = inv.call<float>(N::CAMERA::GET_FINAL_RENDERED_CAM_FOV);
        if (pe.ok() && pr.ok() && std::isfinite(pf) && pf > 1.0f && (pe - actual).len() < 120.0f) {
            if (fabsf(pr.z) > 6.4f || fabsf(pr.x) > 3.2f) pr = pr * 0.0174532925f;
            frame.eye = pe; frame.rot = pr; frame.fov = pf;
            float pzn = inv.call<float>(N::CAMERA::GET_FINAL_RENDERED_CAM_NEAR_CLIP);
            float pzf = inv.call<float>(N::CAMERA::GET_FINAL_RENDERED_CAM_FAR_CLIP);
            render::PoseOverride64 hideSh{};
            hideSh.hideShadow = veh.inVeh;
            renderer.publish(sim, frame, pzn, pzf, 1.0f, sunDirX, sunDirY, dayFactor,
                             &hideSh, UINT_MAX, partner.curPartnerStartVert, partner.curPartnerVertCount);
        }
        return;
    }

    const ULONGLONG latest = renderer.lastDraw.load(std::memory_order_relaxed);
    if (now > std::max(latest ? latest : sentMs, graceMs) + 5000) {
        renderer.rejectStats.dumpAndReset("timeout");
        d3dHook.dumpHookDiag();
        graceMs = now;
    }

    frame.eye = v(inv.call<Vec>(N::CAMERA::GET_FINAL_RENDERED_CAM_COORD));
    frame.rot = v(inv.call<Vec>(N::CAMERA::GET_FINAL_RENDERED_CAM_ROT, 2));
    frame.fov = inv.call<float>(N::CAMERA::GET_FINAL_RENDERED_CAM_FOV);
    const float maxCamLag = (now < onFoot.bljGraceUntilMs || !gameCamLive) ? 280.0f : 120.0f;
    if (!frame.eye.ok() || !frame.rot.ok() || !std::isfinite(frame.fov) || frame.fov <= 0.0f ||
        (frame.eye - actual).len() > maxCamLag) {
        renderer.ready.store(false, std::memory_order_release);
        graceMs = now;
        prevSec = qpcSeconds();
        return;
    }
    if (fabsf(frame.rot.z) > 6.4f || fabsf(frame.rot.x) > 3.2f) frame.rot = frame.rot * 0.0174532925f;
    const float zn = inv.call<float>(N::CAMERA::GET_FINAL_RENDERED_CAM_NEAR_CLIP);
    const float zf = inv.call<float>(N::CAMERA::GET_FINAL_RENDERED_CAM_FAR_CLIP);

    const double nowSec = qpcSeconds();
    const double dtSec = std::clamp(nowSec - prevSec, 0.0, 0.05);
    prevSec = nowSec;

    const bool rawEnterEdge = focus && (input.enterBtn != 0 && !prevEnterBtn);
    const bool coverEdge = focus && (input.coverBtn != 0 && !prevCoverBtn);
    const bool camResetEdge = focus && (input.camResetBtn != 0 && !prevCamResetBtn);
    const bool zEdge = focus && (input.z != 0 && !prevZBtn);
    prevEnterBtn = (input.enterBtn != 0);
    prevCoverBtn = (input.coverBtn != 0);
    prevCamResetBtn = (input.camResetBtn != 0);
    prevCrouchBtn = (input.crouchBtn != 0);
    prevZBtn = (input.z != 0);

    // Recenter gameplay camera behind Mario on R (keyboard) or short R3 tap (controller)
    if (camResetEdge && !isCutscene && !vehUsing.valid()) {
        if (!rigMode.pedRigUnlocked && sim.id >= 0 && std::isfinite(sim.mario.faceAngle)) {
            e.set_heading_rad(sim.mario.faceAngle + kPi);
        }
        inv.call<void>(N::CAMERA::_RESET_GAMEPLAY_CAM_HEADING);
    }

    // 1. Vehicle mode (driving & clean exit transition)
    H enteringVeh = inv.call<H>(N::PED::GET_VEHICLE_PED_IS_ENTERING, h, false);
    bool seatedInVeh = vehUsing.valid() && !enteringVeh.valid();
    bool cleanVehExit = false;
    if (seatedInVeh) {
        onFoot.cancelBowserGrab(inv);
        bool pubFail = false;
        if (veh.tickVehicleSeated(inv, h, e, vehUsing, actual, sim, frame, renderer, input,
                                  playerVis, playerWeps, cam, voice, partner, rigMode, onFoot,
                                  hidden, serial, focus, isCutscene, playerIsMale, usePeach, rawEnterEdge,
                                  zn, zf, dtSec, sunDirX, sunDirY, dayFactor, foot, lastSafe, accum, now,
                                  cleanVehExit, pubFail)) {
            if (pubFail) stop(inv, "publish");
            return;
        }
        seatedInVeh = false;
    }
    if (veh.inVeh && !seatedInVeh) {
        veh.handleVehicleExit(inv, world, h, e, actual, sim, frame, playerVis, onFoot,
                              baseOffset, isCutscene, usePeach, cleanVehExit, foot, lastSafe, accum, now);
    }

    // 2. Unified GTA VI 15-part Rig mode (Armed, Cover, L2 NPC, Interact/Minigame, Cutscene, rig=always)
    const RigTriggerResult trig = rigMode.evaluateRigTriggers(
        inv, world, h, e, enteringVeh, actual, foot, sim, frame, input, playerWeps, doors,
        veh, onFoot, hidden, focus, isCutscene, gameCamLive, coverEdge, zEdge, now);
    bool rigPubFail = false;
    if (rigMode.tickUnifiedRig(inv, world, h, e, vehUsing, actual, foot, lastSafe, accum,
                               sim, frame, renderer, input, playerVis, playerWeps, cam, voice, partner,
                               onFoot, trig, serial, baseOffset, isCutscene, playerIsMale, usePeach,
                               zn, zf, dtSec, sunDirX, sunDirY, dayFactor, now, rigPubFail)) {
        if (rigPubFail) stop(inv, "publish");
        return;
    }

    // 3. Pure SM64 On-Foot / Swimming / Cover mode
    if (const char* stopWhy = onFoot.tickSm64OnFoot(
            inv, world, h, e, vehUsing, actual, foot, lastSafe, accum, sim, frame, renderer,
            input, playerVis, playerWeps, cam, combat, voice, partner, doors,
            hidden, serial, baseOffset, focus, isCutscene, trig.unarmed, coverEdge,
            trig.cineIdleActive, playerIsMale, usePeach, latest, zn, zf, dtSec,
            sunDirX, sunDirY, dayFactor, now)) {
        stop(inv, stopWhy);
    }
}

} // namespace v64::game

VISE_PLUGIN_ENTRY(const vise_host_api_v1* api, vise_plugin_info_v1* info) {
    auto rt = std::make_unique<v64::game::Vice64Runtime>();
    rt->host = vise::Host(api);
    if (auto r = rt->host.check(); r != VISE_OK) return r;
    if (auto r = vise::fill_info(
            info, "Vice64", "0.9.0",
            "Vice64 0.9.0 Modular Architecture (Zero-copy SM64, lock-free double-buffered D3D12, AVX2 Peach/rig, 10x raycast reduction, Duo Mario+Peach)");
        r != VISE_OK) {
        return r;
    }

    rt->asiPath = v64::game::Vice64Runtime::resolveSelfAsiPath();
    rt->dataDir = v64::game::Vice64Runtime::resolvePluginDataDir();
    v64::setDataDir(rt->dataDir);
    rt->logFile = _wfopen((rt->dataDir + L"\\native.log").c_str(), L"w");
    v64::setLogFile(rt->logFile);

    rt->overlay.start();
    rt->updater.start(rt->dataDir, rt->asiPath);

    v64::render::setActiveExportRenderer(&rt->renderer);
    rt->d3dHook.install(&rt->renderer);

    if (!rt->host.has_natives() || !rt->host.has_capability("script_tick")) {
        rt->updater.shutdown();
        rt->overlay.shutdown();
        rt->d3dHook.shutdown();
        v64::render::setActiveExportRenderer(nullptr);
        v64::setLogFile(nullptr);
        if (rt->logFile) fclose(rt->logFile);
        return VISE_ERR_NOT_SUPPORTED;
    }

    v64::game::gRuntime = std::move(rt);
    auto r = v64::game::gRuntime->host.register_tick(&v64::game::tickThunk, nullptr,
                                                     &v64::game::gRuntime->tickHandle);
    v64::logf("Vice64 0.9.0 F3/F4 ready status=%d", r);
    return r;
}

VISE_PLUGIN_SHUTDOWN(const vise_host_api_v1* api) {
    auto& rt = v64::game::gRuntime;
    if (!rt || rt->host.get() != api) return;
    rt->host.unregister_tick(rt->tickHandle);
    // Stop active gameplay BEFORE tearing down hook/sim/renderer so native ped/cam/door restore is 100% clean!
    if (rt->active) rt->stop(v64::game::Inv(rt->host), "shutdown");
    rt->updater.shutdown();
    rt->overlay.shutdown();
    rt->d3dHook.shutdown();
    v64::render::setActiveExportRenderer(nullptr);
    rt->renderer.shutdown();
    rt->sim.shutdown();
    v64::setLogFile(nullptr);
    if (rt->logFile) {
        fclose(rt->logFile);
        rt->logFile = nullptr;
    }
    rt.reset();
}
