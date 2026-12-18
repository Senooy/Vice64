#include "game/vehicle_mode.h"

#include <algorithm>
#include <cmath>
#include <mutex>

#include "audio/audio_engine.h"
#include "core/config.h"
#include "core/log.h"
#include "game/rig_mode.h"
#include "game/sm64_mode.h"
#include "game/world_probe.h"

namespace v64::game {

void VehicleState::reset() {
    inVeh = false;
    wasVehAir = false;
    curVeh = {};
    cachedModelVeh = {};
    cachedModelHash = 0;
    cachedIsBike = false;
    cachedIsBoat = false;
    hopStartPos = {};
    lastVehPos = {};
    prevVehPos = {};
    lastVehRight = {1, 0, 0};
    lastVehFwd = {0, 1, 0};
    lastVehVel = {};
    hasPrevVehPos = false;
    lastVehSpeed = 0.0f;
    steerSmooth = 0.0f;
    hopStartMs = 0;
    vehEnterMs = 0;
    vehExitCooldownUntil = 0;
    lastVehAirVoiceMs = 0;
    lastHornVoiceMs = 0;
}

void VehicleState::cacheVehicleType(const Inv& inv, H vehH) {
    if (!vehH.valid() || G::handles_equal(vehH, cachedModelVeh)) return;
    cachedModelVeh = vehH;
    cachedModelHash = G::Vehicle(inv, vehH).model_hash();
    cachedIsBike = inv.call<bool>(N::VEHICLE::IS_THIS_MODEL_A_BIKE, cachedModelHash) ||
                   inv.call<bool>(N::VEHICLE::IS_THIS_MODEL_A_BICYCLE, cachedModelHash);
    cachedIsBoat = inv.call<bool>(N::VEHICLE::IS_THIS_MODEL_A_BOAT, cachedModelHash);
}

H VehicleState::findNearbyVehicle(const Inv& inv, G::World& world, V pos, H ped) {
    H v0 = inv.call<H>(N::VEHICLE::GET_CLOSEST_VEHICLE, w(pos), 4.8f, uint64_t(0), 70);
    if (v0.valid() && G::Entity(inv, v0).exists()) return v0;
    H v1 = inv.call<H>(N::VEHICLE::GET_CLOSEST_VEHICLE, w(pos), 4.8f, uint64_t(0), 127);
    if (v1.valid() && G::Entity(inv, v1).exists()) return v1;
    for (int i = 0; i < 8; ++i) {
        V from = pos + V{0, 0, 0.65f};
        V dir = {kDir8[i][0], kDir8[i][1], 0.0f};
        auto r = world.raycast(w(from), w(from + dir * 4.2f), 2, ped, 4);
        if (r && r->hit && r->entity.valid() &&
            inv.call<bool>(N::ENTITY::IS_ENTITY_A_VEHICLE, r->entity)) {
            return r->entity;
        }
    }
    return {};
}

void VehicleState::computeVehicleBasis(V rotRad, float steerLean,
                                       V& outRight, V& outFwd, V& outUp, float extraPitch) {
    const float rx = rotRad.x, ry = rotRad.y, rz = rotRad.z;
    const float cp = cosf(rx), sp = sinf(rx);
    const float cr = cosf(ry), sr = sinf(ry);
    const float cy = cosf(rz), sy = sinf(rz);
    const V r = {cy * cr - sy * sp * sr, sy * cr + cy * sp * sr, -cp * sr};
    const V f = {-sy * cp, cy * cp, sp};
    const V u = {cy * sr + sy * sp * cr, sy * sr - cy * sp * cr, cp * cr};
    const float cl = cosf(steerLean), sl = sinf(steerLean);
    const V r1 = r * cl - u * sl;
    const V u1 = r * sl + u * cl;
    // Positive extraPitch leans Mario forward toward the steering wheel!
    const float ep = cosf(extraPitch), es = sinf(extraPitch);
    outRight = r1;
    outFwd = f * ep - u1 * es;
    outUp = f * es + u1 * ep;
}

bool VehicleState::tickVehicleSeated(
    const Inv& inv, H h, G::Entity& e, H& vehUsing, V actual,
    sim::Sm64Sim& sim, sim::SimFrame& frame, render::SceneRenderer& renderer,
    const InputPoller& input, PedVisualState& playerVis, PedWeaponTracker& playerWeps,
    CenteredCamera& cam, VoiceSwap& voice, PartnerDuo& partner,
    RigModeState& rigMode, OnFootState& onFoot,
    bool& hidden, int serial, bool focus, bool isCutscene,
    bool isMaleNow, bool usePeach, bool rawEnterEdge,
    float zn, float zf, double dtSec,
    float sunDirX, float sunDirY, float dayFactor,
    V& foot, V& lastSafe, double& accum, ULONGLONG now,
    bool& outCleanExit, bool& outPublishFailed) {
    outCleanExit = false;
    outPublishFailed = false;

    rigMode.interactHoldUntilMs = 0;
    rigMode.interactSawGameTask = false;
    playerWeps.holdingToolProp = false;
    rigMode.wallPushStartMs = 0;
    rigMode.ladderProbeUntilMs = 0;
    rigMode.hasLadderWall = false;
    rigMode.wasClimbingLadder = false;

    if (cam.active()) cam.end(inv, true, 220);

    if (rigMode.inNpcLockOn || rigMode.pedRigUnlocked) {
        rigMode.armedAnim.reset();
        rigMode.armedAnimLogged = false;
        rigMode.inNpcLockOn = false;
        rigMode.wasNpcTarget = false;
        rigMode.inGtaCrouch = false;
        rigMode.inGtaCover = false;
        rigMode.inGtaArmed = false;
        rigMode.pedRigUnlocked = false;
        playerVis.hide(inv, h, false, true);
        e.set_has_gravity(true);
    }

    cacheVehicleType(inv, vehUsing);

    if (!inVeh) {
        inVeh = true;
        curVeh = vehUsing;
        hopStartMs = 0;
        vehEnterMs = now;
        onFoot.inCover = false;
        hasPrevVehPos = false;
        e.set_frozen(false);
        playerVis.hide(inv, h, false, true);
        if (!usePeach && !isCutscene && now > voice.lastVoiceSwapMs + 15000) {
            sim.audio.playGlobal(audio::SOUND_MARIO_HERE_WE_GO);
            voice.lastVoiceSwapMs = now;
        }
        v64::logf("vehicle seated: char=%s model=0x%llx",
                  usePeach ? "Peach" : "Mario", (unsigned long long)cachedModelHash);
    }

    curVeh = vehUsing;
    G::Vehicle veh(inv, vehUsing);

    // Suppress GTA VI's native invisible-ped door/ragdoll exit so Mario handles exit cleanly with zero teleporting!
    if (!isCutscene) inv.call<void>(N::PAD::DISABLE_CONTROL_ACTION, 0, INPUT_VEH_EXIT_HASH, true);

    V vehDelta{0, 0, 0};
    V curVehPos = v(veh.coords());
    if (hasPrevVehPos && curVehPos.ok() && (curVehPos - prevVehPos).len() < 4.5f) {
        vehDelta = curVehPos - prevVehPos;
    }
    if (curVehPos.ok()) {
        prevVehPos = curVehPos;
        hasPrevVehPos = true;
        lastVehPos = curVehPos;
    }

    V vehRot = v(veh.rotation_rad(2));
    V rNoLean{}, fNoLean{}, uNoLean{};
    computeVehicleBasis(vehRot, 0.0f, rNoLean, fNoLean, uNoLean);
    lastVehRight = rNoLean;
    lastVehFwd = fNoLean;
    lastVehSpeed = veh.speed();
    lastVehVel = v(veh.get_velocity());
    if (!lastVehVel.ok()) lastVehVel = {};

    if (!isCutscene && rawEnterEdge && now > vehEnterMs + 500) {
        outCleanExit = true;
        G::Task(inv).clear_ped_tasks_immediately(h, true, true);
        vehUsing = {};
        rigMode.interactHoldUntilMs = 0;
        return false;
    }

    const bool phoneActive = queryPhoneActive(inv, h);
    const bool firstPerson = queryFirstPersonActive(inv, frame.eye, actual);
    if (phoneActive) rigMode.phoneHideUntilMs = std::max(rigMode.phoneHideUntilMs, now + 220);
    const bool hidePlayerModel = phoneActive || firstPerson || (now < rigMode.phoneHideUntilMs);

    if (!usePeach && !isCutscene && !phoneActive) {
        voice.update(inv, h, sim.audio, sim.hasPrevPose, now, false);
    }

    if (!hidden) {
        hidden = true;
        playerVis.hide(inv, h, false, true);
        e.set_invincible(true);
        v64::logf("player linked (vehicle) near=%.4f far=%.1f", zn, zf);
    }
    const bool phoneSkip = phoneActive || (now < rigMode.phoneHideUntilMs);
    playerVis.hide(inv, h, phoneSkip, hidePlayerModel != rigMode.wasHidingForPhone, phoneSkip);
    playerWeps.syncAndHide(inv, h, /*trackBags=*/true, phoneSkip);

    if (hidePlayerModel != rigMode.wasHidingForPhone) {
        rigMode.wasHidingForPhone = hidePlayerModel;
        v64::logf("vehicle phone/FP hide player model %s (phone=%d fp=%d)",
                  hidePlayerModel ? "ON" : "OFF", (int)phoneActive, (int)firstPerson);
    }

    auto& cfg = v64::config();
    steerSmooth += (input.x - steerSmooth) * std::min(1.0f, (float)dtSec * 10.0f);
    const int32_t driveAnim = cfg.vehAnim.load(std::memory_order_relaxed);
    frame.ticks = 1;
    frame.seq++;
    frame.run = serial;
    frame.foot = actual;
    frame.hasWater = false;
    frame.waterZ = -100.0f;
    sim.ensureInstance(frame, actual);

    const bool isBike = cachedIsBike;
    const bool isBoat = cachedIsBoat;
    const float vehSc = (isBike || isBoat) ? 0.94f : cfg.vehScale.load(std::memory_order_relaxed);
    bool usedRig = false;

    if (hidePlayerModel) {
        // Smartphone / first-person inside vehicle: hide driver's N64 mesh so phone & cockpit stay 100% clear!
        {
            std::lock_guard lock(sim.lock);
            sim.origin = sim.pos = actual;
            sim.hasPrevPose = false;
            sim.geo.numTrianglesUsed = 0;
            frame.triangles = 0;
            partner.appendPartnerMesh(inv, sim, frame, h, actual, vehUsing,
                                      isMaleNow, usePeach, false, now);
        }
        sim::SimFrame vp = frame;
        V vComp = vehDelta;
        if (vComp.len() < 1e-4f && lastVehVel.ok()) vComp = lastVehVel * (float)dtSec;
        const float lagComp = cfg.vehLag.load(std::memory_order_relaxed);
        if (lagComp > 0.001f && vComp.ok() && vComp.len() < 4.5f) {
            vp.eye = vp.eye + vComp * lagComp;
        }
        if (sim.geo.numTrianglesUsed > 0) {
            render::PoseOverride64 hideSh{};
            hideSh.hideShadow = true;
            if (!renderer.publish(sim, vp, zn, zf, 1.0f, sunDirX, sunDirY, dayFactor,
                                  &hideSh, UINT_MAX, partner.curPartnerStartVert, partner.curPartnerVertCount)) {
                outPublishFailed = true;
                return true;
            }
        } else {
            renderer.ready.store(false, std::memory_order_release);
        }
        foot = sim.prevFoot = lastSafe = actual;
        accum = 0.0;
        return true;
    }

    if (cfg.rigMode.load(std::memory_order_relaxed) != 2 && (sim.marioRig.ready || usePeach)) {
        rig::GtaPose gp{};
        if (queryGtaPoseForPed(inv, h, actual, rigMode.poseCache, "rig", gp)) {
            std::lock_guard lock(sim.lock);
            sim.origin = sim.pos = actual;
            sim.hasPrevPose = false;
            const float rUp = cfg.vehZ.load(std::memory_order_relaxed);
            const float rFwd = cfg.vehFwd.load(std::memory_order_relaxed);
            const float rLat = cfg.vehLat.load(std::memory_order_relaxed);
            if (hopStartMs > 0 && now < hopStartMs + 260) {
                float t = (float)(now - hopStartMs) / 260.0f;
                V hopDelta = (hopStartPos - actual) * (1.0f - t) + V{0, 0, 0.65f * sinf(t * kPi)};
                sim.origin = sim.pos = actual + hopDelta;
            }
            const bool vIk = (cfg.vehIK.load(std::memory_order_relaxed) != 0);
            uint32_t outTris = 0;
            if (sim.marioRig.buildPose(gp, &sim.peachRom, sim.origin, vehSc, true, vIk, vIk,
                                       rLat, rFwd, rUp, actual.z - 1.0f,
                                       sim.curPos(), sim.curNorm(), sim.colors, sim.uv, kSm64Scale,
                                       1.15f, nullptr, nullptr, nullptr, nullptr,
                                       usePeach, &outTris)) {
                sim.geo.numTrianglesUsed = (uint16_t)outTris;
                frame.triangles = (int)outTris;
                usedRig = true;
            }
        }
    }

    // Compensate exact 1-frame camera-vs-physics offset (GET_FINAL_RENDERED_CAM_COORD is T-1 while bones are T)
    sim::SimFrame vp = frame;
    V vComp = vehDelta;
    if (vComp.len() < 1e-4f && lastVehVel.ok()) vComp = lastVehVel * (float)dtSec;
    const float lagComp = cfg.vehLag.load(std::memory_order_relaxed);
    if (lagComp > 0.001f && vComp.ok() && vComp.len() < 4.5f) {
        vp.eye = vp.eye + vComp * lagComp;
    }

    if (usedRig) {
        {
            std::lock_guard lock(sim.lock);
            partner.appendPartnerMesh(inv, sim, frame, h, actual, vehUsing,
                                      isMaleNow, usePeach, false, now);
        }
        render::PoseOverride64 hideSh{};
        hideSh.active = false;
        hideSh.hideShadow = true;
        if (!renderer.publish(sim, vp, zn, zf, 1.0f, sunDirX, sunDirY, dayFactor,
                              &hideSh, UINT_MAX, partner.curPartnerStartVert, partner.curPartnerVertCount)) {
            outPublishFailed = true;
            return true;
        }
    } else {
        // Fallback SM64 driving pose if GTA VI bones are unavailable on this frame
        {
            std::lock_guard lock(sim.lock);
            if (sim.id >= 0) {
                sim.origin = actual;
                if (sim.mario.action != sim::ACT_CUSTOM_POSE) {
                    sm64_set_mario_action(sim.id, sim::ACT_CUSTOM_POSE);
                }
                sm64_set_mario_position(sim.id, 0, 0, 0);
                if (sim.setMarioFaceAngle) sim.setMarioFaceAngle(sim.id, kPi - steerSmooth * 0.24f);
                if (sim.setMarioWaterLevel) sim.setMarioWaterLevel(sim.id, -11000);
                if (sim.setMarioAnimation) sim.setMarioAnimation(sim.id, driveAnim);
                if (sim.setMarioAnimFrame) sim.setMarioAnimFrame(sim.id, 0);
                SM64MarioInputs zeroIn{};
                sm64_mario_tick(sim.id, &zeroIn, &sim.mario, &sim.geo);
                if (usePeach) {
                    rig::MarioRig::replaceSM64WithPeach(sim.peachRom, sim.curPos(), sim.curNorm(),
                                                        sim.colors, sim.uv, sim.geo.numTrianglesUsed,
                                                        sim.origin, kSm64Scale, sim.mario.faceAngle);
                }
                frame.triangles = (int)sim.geo.numTrianglesUsed;
            }
        }
        const float lean = steerSmooth * (isBike ? 0.24f : 0.07f);
        const float extraPitchRad = (isBike ? 14.0f : cfg.vehPitch.load(std::memory_order_relaxed)) * (kPi / 180.0f);
        render::PoseOverride64 ov{};
        ov.active = true;
        ov.hideShadow = true;
        computeVehicleBasis(vehRot, lean, ov.right, ov.fwd, ov.up, extraPitchRad);
        const float seatUpOff = (isBike ? -0.18f : -0.22f) + cfg.vehZ.load(std::memory_order_relaxed);
        const float seatFwdOff = (isBike ? 0.02f : 0.12f) + cfg.vehFwd.load(std::memory_order_relaxed);
        const float seatLatOff = isBike ? 0.00f : cfg.vehLat.load(std::memory_order_relaxed);
        V seatAnchor = actual + ov.up * seatUpOff + ov.fwd * seatFwdOff + ov.right * seatLatOff;
        if (hopStartMs > 0 && now < hopStartMs + 260) {
            float t = (float)(now - hopStartMs) / 260.0f;
            seatAnchor = hopStartPos + (seatAnchor - hopStartPos) * t + V{0, 0, 0.65f * sinf(t * kPi)};
        }
        ov.anchor = seatAnchor;
        ov.scale = vehSc;
        if (!renderer.publish(sim, vp, zn, zf, 1.0f, sunDirX, sunDirY, dayFactor, &ov)) {
            outPublishFailed = true;
            return true;
        }
    }

    foot = sim.prevFoot = lastSafe = actual;
    accum = 0.0;

    // Fun Mario driving voice reactions (big airtime / horn, relaxed cooldowns so never repetitive!)
    const bool vehAir = !isBoat && !veh.is_on_all_wheels() && lastVehSpeed > 14.0f;
    if (!usePeach && !isCutscene && vehAir && !wasVehAir && now > lastVehAirVoiceMs + 9000) {
        sim.audio.playGlobal(audio::SOUND_MARIO_YAHOO);
        lastVehAirVoiceMs = now;
    }
    wasVehAir = vehAir;
    if (!usePeach && !isCutscene && focus && now > lastHornVoiceMs + 6000 &&
        inv.call<bool>(N::PAD::IS_CONTROL_JUST_PRESSED, 0, INPUT_VEH_HORN_HASH)) {
        sim.audio.playGlobal(audio::SOUND_MARIO_HOOHOO);
        lastHornVoiceMs = now;
    }

    if (frame.seq % 30 == 2) {
        v64::logf("veh tick=%d gpu=%u depth=%u speed=%.1f bike=%d boat=%d rig=%d",
                  frame.seq, renderer.draws.load(std::memory_order_relaxed),
                  renderer.depthDraws.load(std::memory_order_relaxed),
                  lastVehSpeed, (int)isBike, (int)isBoat, (int)usedRig);
    }
    return true;
}

void VehicleState::handleVehicleExit(
    const Inv& inv, G::World& world, H h, G::Entity& e, V& actual,
    sim::Sm64Sim& sim, const sim::SimFrame& frame,
    PedVisualState& playerVis, OnFootState& onFoot,
    float baseOffset, bool isCutscene, bool usePeach, bool cleanVehExit,
    V& foot, V& lastSafe, double& accum, ULONGLONG now) {
    if (!cleanVehExit) G::Task(inv).clear_ped_tasks_immediately(h, true, true);
    inVeh = false;
    wasVehAir = false;
    hopStartMs = 0;
    vehExitCooldownUntil = now + 700;

    const V vc = lastVehPos.ok() ? lastVehPos : actual;
    V horizR = {lastVehRight.x, lastVehRight.y, 0.0f};
    const float rLen = horizR.len();
    horizR = rLen > 0.1f ? (horizR * (1.0f / rLen)) : V{1, 0, 0};
    V horizF = {lastVehFwd.x, lastVehFwd.y, 0.0f};
    const float fLen = horizF.len();
    horizF = fLen > 0.1f ? (horizF * (1.0f / fLen)) : V{0, 1, 0};

    const V cands[4] = {
        vc - horizR * 2.05f,
        vc + horizR * 2.05f,
        vc - horizF * 2.55f,
        vc + V{0, 0, 1.75f}
    };
    V exitXY = cands[0];
    bool foundClear = false;
    for (int ci = 0; ci < 3; ++ci) {
        auto blk = world.raycast(w(vc + V{0, 0, 0.85f}), w(cands[ci] + V{0, 0, 0.85f}), 1, h, 4);
        if (!(blk && blk->hit)) {
            exitXY = cands[ci];
            foundClear = true;
            break;
        }
    }
    if (!foundClear) exitXY = cands[3];
    curVeh = {};
    cachedModelVeh = {};

    // Use world-only floor probe so we land on asphalt/sidewalk, NEVER on the car roof or door!
    auto gz = floorAtMask(world, V{exitXY.x, exitXY.y, vc.z + 1.15f}, h, 1);
    auto wz = queryWaterZ(inv, V{exitXY.x, exitXY.y, vc.z + 1.2f});
    float exitZ = gz ? gz->z : (wz ? *wz - 0.35f : vc.z - 0.35f);
    if (wz && (!gz || *wz > gz->z + 0.5f)) exitZ = *wz - 0.35f;

    foot = sim.prevFoot = lastSafe = {exitXY.x, exitXY.y, exitZ};
    sim.origin = sim.pos = sim.prevOrigin = foot;
    sim.hasPrevPose = false;
    onFoot.noGround = 0;
    onFoot.hasProbeCache = false;
    accum = 1.0 / 30.0;

    const float effOff = std::clamp(baseOffset + v64::config().camBias.load(std::memory_order_relaxed),
                                    0.20f, 1.35f);
    const V pedExitPos = foot + V{0, 0, effOff};
    e.set_velocity({0, 0, 0});
    e.set_coords(w(pedExitPos));
    e.set_frozen(true);
    playerVis.hide(inv, h, false, true);
    actual = pedExitPos;

    bool fastBail = false;
    {
        std::lock_guard lock(sim.lock);
        if (sim.id >= 0) {
            sm64_set_mario_position(sim.id, 0, 0, 0);
            if (sim.setMarioFaceAngle) sim.setMarioFaceAngle(sim.id, frame.rot.z + kPi);
            if (lastVehSpeed > 8.0f && sim.setMarioVelocity) {
                sm64_set_mario_action(sim.id, sim::ACT_DIVE);
                float vx = std::clamp(lastVehVel.x * 2.2f, -45.0f, 45.0f);
                float vz = std::clamp(-lastVehVel.y * 2.2f, -45.0f, 45.0f);
                sim.setMarioVelocity(sim.id, vx, 22.0f, vz);
                fastBail = true;
            } else {
                sm64_set_mario_action(sim.id, sim::ACT_JUMP);
                if (sim.setMarioVelocity) sim.setMarioVelocity(sim.id, 0, 18.0f, 0);
            }
        }
    }

    if (!usePeach && !isCutscene) {
        sim.audio.playGlobal(fastBail ? audio::SOUND_MARIO_WAAAOOOW : audio::SOUND_MARIO_HOOHOO);
    }
    v64::logf("vehicle exit: speed=%.1f z=%.2f bail=%d clean=%d clear=%d",
              lastVehSpeed, exitZ, (int)fastBail, (int)cleanVehExit, (int)foundClear);
}

} // namespace v64::game
