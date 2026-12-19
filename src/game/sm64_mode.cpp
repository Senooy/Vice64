#include "game/sm64_mode.h"

#include <algorithm>
#include <cmath>
#include <mutex>

#include "audio/audio_engine.h"
#include "core/config.h"
#include "core/log.h"

namespace v64::game {

namespace {
float wrapPi(float a) {
    while (a > kPi) a -= 2.0f * kPi;
    while (a < -kPi) a += 2.0f * kPi;
    return a;
}

void triggerLiveEuphoriaRagdoll(const Inv& inv, H player, H ped, V pos, V pushDir) {
    G::Ragdoll rag(inv);
    rag.set_disabled(ped, false);
    rag.clear_blocking_flags(ped, G::Ragdoll::kBlockingFlagsMask);
    rag.set_on_collision(ped, true);
    G::Ped tp(inv, ped);
    tp.set_can_ragdoll(true);
    tp.set_can_ragdoll_from_player_impact(true);
    // Soft-clear active running/fleeing/scenario animations without T-posing
    G::Task(inv).clear_ped_tasks(ped, true);
    // Silent invisible horizontal DirAir (52) impulse (NOT vertical DirWaterHydrantLow 63!)
    G::Entity te(inv, ped);
    const int hpBefore = te.health();
    const V dirN = vNorm(pushDir, {1.0f, 0.0f, 0.0f});
    const V blastPos = pos - dirN * 0.30f + V{0.0f, 0.0f, 0.45f};
    G::Fire(inv).add_owned_explosion(player, w(blastPos), G::ExplosionTag::DirAir,
                                     1.0f, false, true, 0.0f);
    if (hpBefore > 0 && te.health() < hpBefore) {
        te.set_health(hpBefore, {}, false, false);
    }
}

bool findBowserGrabTarget(const Inv& inv, G::World& world, H player, H partnerPed,
                          const DoorTracker& doors, V foot, float faceAngle,
                          H& outEnt, GrabKind& outKind, V& outPos, float& outDist) {
    outEnt = {};
    outKind = GrabKind::Ped;
    outPos = {};
    outDist = 1e9f;

    const V fwd = {sinf(faceAngle), -cosf(faceAngle), 0.0f};
    const V right = {-fwd.y, fwd.x, 0.0f};
    float bestScore = 1e9f;

    auto consider = [&](H cand, bool allowFarVeh) {
        if (!cand.valid() || G::handles_equal(cand, player)) return;
        if (partnerPed.valid() && G::handles_equal(cand, partnerPed)) return;
        G::Entity ce(inv, cand);
        if (!ce.exists()) return;
        const bool isPed = inv.call<bool>(N::ENTITY::IS_ENTITY_A_PED, cand);
        const bool isVeh = !isPed && inv.call<bool>(N::ENTITY::IS_ENTITY_A_VEHICLE, cand);
        const bool isObj = !isPed && !isVeh && inv.call<bool>(N::ENTITY::IS_ENTITY_AN_OBJECT, cand);
        if (!isPed && !isVeh && !isObj) return;
        if (isObj) {
            if (doors.isAnyDoorEntity(inv, cand)) return;
            if (inv.call<bool>(N::ENTITY::IS_ENTITY_STATIC, cand)) return;
        }
        const V cp = v(ce.coords());
        if (!cp.ok()) return;
        const V delta = cp - foot;
        const float dist = sqrtf(delta.x * delta.x + delta.y * delta.y);
        const float maxDist = isVeh ? (allowFarVeh ? 4.2f : 3.6f) : 3.2f;
        if (dist > maxDist || fabsf(delta.z) > 2.4f) return;

        const V dirH = (dist > 0.05f) ? V{delta.x / dist, delta.y / dist, 0.0f} : fwd;
        const float align = dirH.dot(fwd); // +1 straight ahead, -1 behind
        float score = dist - align * 0.85f + (isObj ? 0.45f : 0.0f);
        if (score < bestScore) {
            bestScore = score;
            outEnt = cand;
            outKind = isPed ? GrabKind::Ped : (isVeh ? GrabKind::Vehicle : GrabKind::Object);
            outPos = cp;
            outDist = dist;
        }
    };

    // 1. Front fan (5 rays x 2 heights, 3.3m) for instant responsive targeting
    static constexpr float kFanAngles[5] = {0.0f, -0.42f, 0.42f, -0.88f, 0.88f};
    for (float ang : kFanAngles) {
        const float c = cosf(ang), s = sinf(ang);
        const V d = fwd * c + right * s;
        for (float hz : {0.65f, 1.08f}) {
            const V from = foot + V{0, 0, hz};
            auto r = world.raycast(w(from), w(from + d * 3.35f), 2 | 4 | 16, player, 4);
            if (r && r->hit && r->entity.valid()) {
                consider(r->entity, false);
            }
        }
    }

    // 2. 360-degree fallback ring (2.4m) so nearby entities right next to Mario always grab cleanly
    if (!outEnt.valid()) {
        for (int i = 0; i < 8; ++i) {
            const V d = {kDir8[i][0], kDir8[i][1], 0.0f};
            const V from = foot + V{0, 0, 0.80f};
            auto r = world.raycast(w(from), w(from + d * 2.45f), 2 | 4 | 16, player, 4);
            if (r && r->hit && r->entity.valid()) {
                consider(r->entity, false);
            }
        }
    }

    // 3. Closest vehicle fallback (handles bikes/low cars whose hitbox sits below/above rays)
    H nearVeh = inv.call<H>(N::VEHICLE::GET_CLOSEST_VEHICLE, w(foot), 3.8f, uint64_t(0), 127);
    if (nearVeh.valid()) consider(nearVeh, true);

    return outEnt.valid();
}
} // namespace

void OnFootState::cancelBowserGrab(const Inv& inv) {
    if (bowserGrab.target.valid() &&
        (bowserGrab.phase == GrabPhase::Grabbing || bowserGrab.phase == GrabPhase::Holding)) {
        G::Entity te(inv, bowserGrab.target);
        if (te.exists()) {
            te.set_has_gravity(true);
            te.set_frozen(false);
        }
    }
    bowserGrab.resetFields();
}

void OnFootState::reset() {
    wasSwimming = false;
    hasSmoothWater = false;
    smoothWaterZ = 0.0f;
    inCover = false;
    coverNorm = {};
    coverWallPos = {};
    bowserGrab.resetFields();
    bljGraceUntilMs = 0;
    bljTurboVel = 0.0f;
    bljTurboTick = 0;
    noGround = 0;
    playerMeshTris = 0;
    hasProbeCache = false;
    idleVerifyTick = 0;
    wallStaggerTick = 0;
    for (float& g : cachedGround) g = 0.0f;
    for (V& wallV : cachedWall) wallV = {};
    for (V& normV : cachedNorm) normV = {};
    lastFloorEntity = {};
}

const char* OnFootState::tickSm64OnFoot(
    const Inv& inv, G::World& world, H h, G::Entity& e, H vehUsing,
    V actual, V& foot, V& lastSafe, double& accum,
    sim::Sm64Sim& sim, sim::SimFrame& frame, render::SceneRenderer& renderer,
    const InputPoller& input, PedVisualState& playerVis, PedWeaponTracker& playerWeps,
    CenteredCamera& cam, CombatSystem& combat, VoiceSwap& voice,
    PartnerDuo& partner, DoorTracker& doors,
    bool& hidden, int serial, float baseOffset,
    bool focus, bool isCutscene, bool unarmed, bool coverEdge,
    bool cineIdleActive, bool isMaleNow, bool usePeach,
    ULONGLONG latestDraw, float zn, float zf, double dtSec,
    float& sunDirX, float& sunDirY, float& dayFactor,
    ULONGLONG now) {
    auto& cfg = v64::config();
    const float wepObjScale = cfg.wepObjScale.load(std::memory_order_relaxed);

    playerWeps.syncAndHide(inv, h, /*trackBags=*/true);

    // Keep INPUT_ENTER (Triangle/Y) and INPUT_CONTEXT enabled so GTA VI prompts work natively!
    for (uint32_t hInp : kOnFootDisabledInputs) {
        inv.call<void>(N::PAD::DISABLE_CONTROL_ACTION, 0, hInp, true);
    }
    if (!unarmed) inv.call<void>(N::PAD::DISABLE_CONTROL_ACTION, 0, INPUT_AIM_HASH, true);

    // NPC interaction voice swap (Mario N64 voiceline + real GTA VI subtitles!)
    const bool idleForWave = !inCover && !wasSwimming && (foot - sim.prevFoot).len() < 0.03f;
    if (!usePeach && !isCutscene) {
        voice.update(inv, h, sim.audio, sim.hasPrevPose, now, idleForWave);
    }

    // Vehicle Surfing: reuse FloorHit.entity from center floorAt (FLOOR_MASK already includes vehicles -> saves 1 raycast/tick!)
    if (!inCover && !wasSwimming && (sim.mario.action & sim::ACT_FLAG_AIR) == 0 && lastFloorEntity.valid()) {
        if (inv.call<bool>(N::ENTITY::IS_ENTITY_A_VEHICLE, lastFloorEntity)) {
            V vv = v(G::Entity(inv, lastFloorEntity).get_velocity());
            if (vv.ok() && vv.len() > 0.25f && vv.len() < 45.0f) {
                V delta = vv * (float)dtSec;
                foot = foot + delta;
                sim.prevFoot = sim.prevFoot + delta;
                sim.origin = sim.origin + delta;
                sim.prevOrigin = sim.prevOrigin + delta;
                hasProbeCache = false;
            }
        }
    }

    // 1-tick post-release velocity check ONLY if physics damped tick 0 (never overrides a wall impact!)
    if (bowserGrab.launchBoostTicks > 0 && bowserGrab.launchedEnt.valid()) {
        --bowserGrab.launchBoostTicks;
        G::Entity le(inv, bowserGrab.launchedEnt);
        if (le.exists()) {
            V curV = v(le.get_velocity());
            if (!curV.ok() || curV.len() < bowserGrab.launchVel.len() * 0.45f) {
                le.set_velocity(w(bowserGrab.launchVel));
            }
        } else {
            bowserGrab.launchBoostTicks = 0;
            bowserGrab.launchedEnt = {};
        }
    }

    // R2 / RT / LMB Bowser-Spin Grab initiation (pure SM64 gameplay, grounded & unarmed!)
    const bool r2Down = focus && (input.r2Btn != 0);
    bool stepR2Edge = r2Down && !bowserGrab.prevR2;
    const bool bDown = focus && (input.b != 0);
    bool stepBEdge = bDown && !bowserGrab.prevB;
    bowserGrab.prevR2 = r2Down;
    bowserGrab.prevB = bDown;

    if (stepR2Edge && !bowserGrab.active() && !inCover && !wasSwimming && unarmed && !isCutscene &&
        (sim.mario.action & sim::ACT_FLAG_AIR) == 0 && sim.id >= 0) {
        stepR2Edge = false;
        H grabEnt{};
        GrabKind grabKind = GrabKind::Ped;
        V grabPos{};
        float grabDist = 0.0f;
        if (findBowserGrabTarget(inv, world, h, partner.partnerPed, doors, foot,
                                 sim.mario.faceAngle, grabEnt, grabKind, grabPos, grabDist)) {
            G::Entity te(inv, grabEnt);
            te.set_frozen(false);
            te.set_has_gravity(false);
            // Keep FULL world collision ON (so ragdolls & cars splatter/smash realistically!)
            // and only suppress collision against Mario's ped this frame.
            inv.call<void>(N::ENTITY::SET_ENTITY_NO_COLLISION_ENTITY, grabEnt, h, true);

            if (grabKind == GrabKind::Ped) {
                // Trigger 100% REAL Euphoria ragdoll even on sprinting/scenario/animated peds!
                const V pushFromMario = vNorm(grabPos - foot, {1.0f, 0.0f, 0.0f});
                triggerLiveEuphoriaRagdoll(inv, h, grabEnt, grabPos, pushFromMario);
            } else if (grabKind == GrabKind::Object) {
                inv.call<void>(N::ENTITY::SET_ENTITY_DYNAMIC, grabEnt, true);
                inv.call<void>(N::PHYSICS::ACTIVATE_PHYSICS, grabEnt);
            }

            const V toEnt = grabPos - foot;
            const float startYaw = (toEnt.x * toEnt.x + toEnt.y * toEnt.y > 0.01f)
                                       ? atan2f(toEnt.x, -toEnt.y)
                                       : sim.mario.faceAngle;
            bowserGrab.phase = GrabPhase::Grabbing;
            bowserGrab.kind = grabKind;
            bowserGrab.target = grabEnt;
            bowserGrab.startPos = grabPos;
            bowserGrab.orbitRadius = (grabKind == GrabKind::Vehicle)
                                         ? std::clamp(grabDist, 2.35f, 3.35f)
                                         : (grabKind == GrabKind::Object ? 1.50f : 1.45f);
            bowserGrab.liftHeight = (grabKind == GrabKind::Vehicle) ? 1.60f : 1.10f;
            bowserGrab.spinYaw = bowserGrab.prevSpinYaw = startYaw;
            bowserGrab.angleVel = 0.0f;
            bowserGrab.stickPrevYaw = 0.0f;
            bowserGrab.hasStickPrev = false;
            bowserGrab.prevCamYaw = frame.rot.z;
            bowserGrab.hasPrevCamYaw = true;
            bowserGrab.spinAccumSound = 0.0f;
            bowserGrab.phaseTicks = 0;
            bowserGrab.idleTicks = 0;
            bowserGrab.grabStartMs = now;
            bowserGrab.lastRagdollPulseMs = now;
            bowserGrab.heldMode = true;
            sim.hasPrevPose = false;
            if (!usePeach) sim.audio.playGlobal(audio::SOUND_MARIO_HRMM);
            v64::logf("bowser grab ON: kind=%d dist=%.2f radius=%.2f (live euphoria)",
                      (int)grabKind, grabDist, bowserGrab.orbitRadius);
        }
    }

    // Wall Cover toggle (E key when grounded near a wall or car!)
    if (coverEdge && !bowserGrab.active() && !wasSwimming && (sim.mario.action & sim::ACT_FLAG_AIR) == 0) {
        if (inCover) {
            inCover = false;
            sim.hasPrevPose = false;
            {
                std::lock_guard lock(sim.lock);
                if (sim.id >= 0) sm64_set_mario_action(sim.id, sim::ACT_IDLE);
            }
            v64::logf("cover OFF (toggle)");
        } else {
            float bestD = 0.98f;
            int bestI = -1;
            for (int i = 0; i < 8; ++i) {
                if (frame.norm[i].len() > 0.5f) {
                    float d = (frame.wall[i] - foot).len();
                    if (d < bestD) {
                        bestD = d;
                        bestI = i;
                    }
                }
            }
            if (bestI >= 0) {
                inCover = true;
                sim.hasPrevPose = false;
                coverNorm = frame.norm[bestI];
                coverWallPos = frame.wall[bestI];
                v64::logf("cover ON wallDist=%.2f norm=(%.2f,%.2f)", bestD, coverNorm.x, coverNorm.y);
            }
        }
    }

    accum += dtSec;
    bool stepped = false;
    int substeps = 0;
    if (accum >= (1.0 / 30.0) && playerMeshTris > 0) {
        std::lock_guard lock(sim.lock);
        if (sim.geo.numTrianglesUsed > playerMeshTris) sim.geo.numTrianglesUsed = playerMeshTris;
    }

    while (accum >= (1.0 / 30.0) && substeps < 2) {
        accum -= (1.0 / 30.0);
        frame.ticks = 1;
        frame.seq++;
        frame.run = serial;
        frame.foot = foot;
        frame.result = foot;
        frame.sx = inCover ? 0.0f : input.x;
        frame.sy = inCover ? 0.0f : input.y;
        frame.jump = inCover ? 0 : input.a;
        frame.punch = inCover ? 0 : input.b;
        frame.crouch = inCover ? 0 : input.z;

        auto wz = queryWaterZ(inv, foot + V{0, 0, 1.2f});
        frame.hasWater = wz.has_value();
        if (wz) {
            if (!hasSmoothWater || fabsf(*wz - smoothWaterZ) > 1.5f) {
                smoothWaterZ = *wz;
                hasSmoothWater = true;
            } else {
                smoothWaterZ += (*wz - smoothWaterZ) * 0.25f;
            }
            frame.waterZ = smoothWaterZ;
        } else {
            hasSmoothWater = false;
            frame.waterZ = -100.0f;
        }

        const float stickMag = sqrtf(input.x * input.x + input.y * input.y);
        const bool isGrounded = (sim.mario.action & sim::ACT_FLAG_AIR) == 0;
        const bool canTryIdleReuse = hasProbeCache && isGrounded && !wasSwimming && !inCover &&
                                     !frame.hasWater && (foot - sim.prevFoot).len() < 0.02f &&
                                     stickMag < 0.05f && !input.a && !input.b && !input.z;

        std::optional<float> ground;
        bool reusedIdle = false;

        if (canTryIdleReuse) {
            // Re-verify center floor every 4 ticks when idle -> 0–1 raycasts/tick idle!
            if ((idleVerifyTick++ & 3u) != 0u) {
                ground = cachedGround[4];
                reusedIdle = true;
            } else {
                auto verifyHit = floorAt(world, foot + V{0, 0, 0.55f}, h);
                if (verifyHit && fabsf(verifyHit->z - cachedGround[4]) < 0.05f) {
                    lastFloorEntity = verifyHit->entity;
                    ground = verifyHit->z;
                    reusedIdle = true;
                } else {
                    hasProbeCache = false;
                }
            }
        }

        if (reusedIdle) {
            noGround = 0;
            lastSafe = {foot.x, foot.y, cachedGround[4]};
            for (int i = 0; i < 9; ++i) frame.ground[i] = cachedGround[i];
            for (int i = 0; i < 8; ++i) {
                frame.wall[i] = cachedWall[i];
                frame.norm[i] = cachedNorm[i];
            }
        } else {
            // Moving / airborne / water probe path:
            // 1) Center floor + 4 cardinals (5 rays instead of 9!), bilinear/avg-clamped corners!
            auto centerHit = floorAt(world, foot + V{0, 0, 0.55f}, h);
            if (centerHit) {
                ground = centerHit->z;
                lastFloorEntity = centerHit->entity;
                noGround = 0;
                lastSafe = {foot.x, foot.y, centerHit->z};
            } else {
                lastFloorEntity = {};
                if (frame.hasWater) {
                    noGround = 0;
                    float virtBed = std::min(foot.z - 6.0f, frame.waterZ - 6.0f);
                    ground = virtBed;
                    lastSafe = {foot.x, foot.y, virtBed};
                } else {
                    noGround++;
                    ground = foot.z - 60.0f;
                }
            }

            const float g4 = ground ? *ground : lastSafe.z;
            frame.ground[4] = g4;

            auto clampLocalGround = [&](float rawZ) -> float {
                const float dz = rawZ - g4;
                if (dz > 0.38f || dz < -0.48f) return g4;
                if (fabsf(dz) < 0.035f) return g4 + dz * 0.45f;
                return g4 + std::clamp(dz, -0.20f, 0.22f);
            };

            // 4 cardinals: 1 (0,-1), 3 (-1,0), 5 (+1,0), 7 (0,+1)
            static constexpr int kCardinals[4] = {1, 3, 5, 7};
            for (int ci : kCardinals) {
                auto f = floorAt(world,
                                 foot + V{kFloorStep * (float)(ci % 3 - 1),
                                          kFloorStep * (float)(ci / 3 - 1), 0.62f},
                                 h);
                frame.ground[ci] = clampLocalGround(f ? f->z : g4);
            }
            // Bilinear / average-clamped 4 diagonal corners from adjacent cardinals (saves 4 rays!)
            frame.ground[0] = clampLocalGround(0.5f * (frame.ground[1] + frame.ground[3]));
            frame.ground[2] = clampLocalGround(0.5f * (frame.ground[1] + frame.ground[5]));
            frame.ground[6] = clampLocalGround(0.5f * (frame.ground[7] + frame.ground[3]));
            frame.ground[8] = clampLocalGround(0.5f * (frame.ground[7] + frame.ground[5]));

            // 2) Moving wall 8-dir: wLow ONLY in the 3 forward compass dirs, stagger 3 rear dirs every other tick!
            const float cy = cosf(frame.rot.z), sy = sinf(frame.rot.z);
            const V camR = {cy, sy, 0.0f}, camF = {-sy, cy, 0.0f};
            V moveDir = camR * input.x - camF * input.y;
            if (moveDir.len() < 0.15f) {
                V velStep = {foot.x - sim.prevFoot.x, foot.y - sim.prevFoot.y, 0.0f};
                if (velStep.len() > 0.01f) moveDir = velStep;
                else moveDir = {sinf(sim.mario.faceAngle), -cosf(sim.mario.faceAngle), 0.0f};
            }
            moveDir = vNorm(moveDir, {0.0f, 1.0f, 0.0f});

            int fwdIdx = 0;
            float bestDot = -2.0f;
            for (int i = 0; i < 8; ++i) {
                const float d = kDir8[i][0] * moveDir.x + kDir8[i][1] * moveDir.y;
                if (d > bestDot) {
                    bestDot = d;
                    fwdIdx = i;
                }
            }

            const bool staggerRearNow = hasProbeCache && !wasSwimming && !frame.hasWater &&
                                        ((wallStaggerTick & 1u) != 0u);
            ++wallStaggerTick;
            const bool movingNow = (fabsf(input.x) > 0.15f || fabsf(input.y) > 0.15f ||
                                    (foot - sim.prevFoot).len() > 0.03f);

            for (int i = 0; i < 8; ++i) {
                const int rel = (i - fwdIdx + 8) & 7;
                const bool isFwd3 = (rel == 0 || rel == 1 || rel == 7);
                const bool isRear3 = (rel == 3 || rel == 4 || rel == 5);

                if (isRear3 && staggerRearNow) {
                    if (cachedNorm[i].len() > 0.5f && (cachedWall[i] - foot).len() < 1.15f) {
                        frame.norm[i] = cachedNorm[i];
                        frame.wall[i] = cachedWall[i];
                    } else {
                        frame.norm[i] = {};
                        frame.wall[i] = {};
                    }
                    continue;
                }

                const V d = {kDir8[i][0], kDir8[i][1], 0.0f};
                const V a = foot + V{0, 0, 0.82f};
                auto wall = world.raycast(w(a), w(a + d * 0.85f), FLOOR_MASK, h, 4);
                const bool hitHigh = (wall && wall->hit && fabsf(wall->normal.z) < 0.55f);

                // Cast low knee ray ONLY in the 3 forward compass directions along velocity/stick!
                if (!hitHigh && isFwd3) {
                    const V aLow = foot + V{0, 0, 0.56f};
                    auto wLow = world.raycast(w(aLow), w(aLow + d * 0.80f), FLOOR_MASK, h, 4);
                    if (wLow && wLow->hit && fabsf(wLow->normal.z) < 0.55f) {
                        auto beyond = floorAt(world, v(wLow->coords) + d * 0.25f + V{0, 0, 0.45f}, h);
                        if (!(beyond && (beyond->z - foot.z) < 0.46f && (beyond->z - foot.z) > -0.15f)) {
                            wall = wLow;
                        }
                    }
                }

                frame.norm[i] = {};
                frame.wall[i] = {};
                if (wall && wall->hit && fabsf(wall->normal.z) < 0.55f &&
                    v(wall->coords).ok() && v(wall->normal).ok()) {
                    if (doors.tryPushUnlockedDoor(inv, wall->entity, v(wall->coords), foot, movingNow, now)) {
                        frame.norm[i] = {};
                        frame.wall[i] = {};
                    } else {
                        frame.norm[i] = v(wall->normal);
                        frame.wall[i] = v(wall->coords);
                    }
                }
            }

            // Update probe cache for idle reuse and rear-wall staggering
            for (int i = 0; i < 9; ++i) cachedGround[i] = frame.ground[i];
            for (int i = 0; i < 8; ++i) {
                cachedWall[i] = frame.wall[i];
                cachedNorm[i] = frame.norm[i];
            }
            hasProbeCache = true;
        }

        // Swimming anti-wedge protection on corrugated/ribbed seawalls
        if (frame.hasWater || wasSwimming) {
            const float cy = cosf(frame.rot.z), sy = sinf(frame.rot.z);
            const V camR = {cy, sy, 0}, camF = {-sy, cy, 0};
            const V stickW = camR * input.x - camF * input.y;
            V pushOut{};
            for (int i = 0; i < 8; ++i) {
                if (frame.norm[i].len() > 0.5f) {
                    V nh = {frame.norm[i].x, frame.norm[i].y, 0.0f};
                    float nl = nh.len();
                    if (nl > 0.3f) {
                        nh = nh * (1.0f / nl);
                        float dx = frame.wall[i].x - foot.x;
                        float dy = frame.wall[i].y - foot.y;
                        float dh = sqrtf(dx * dx + dy * dy);
                        if (dh < 0.55f) pushOut = pushOut + nh * (0.55f - dh);
                        if (dh < 0.68f && stickW.dot(nh) > 0.15f) {
                            frame.norm[i] = {};
                            frame.wall[i] = {};
                        }
                    }
                }
            }
            const float pLen = pushOut.len();
            if (pLen > 0.01f) {
                const V pDir = pushOut * (1.0f / pLen);
                const float step = std::min(pLen * 0.65f, 0.14f);
                auto clr = world.raycast(w(foot + V{0, 0, 0.45f}),
                                         w(foot + V{0, 0, 0.45f} + pDir * (step + 0.40f)),
                                         COLL_MASK, h, 4);
                if (!(clr && clr->hit)) {
                    foot.x += pDir.x * step;
                    foot.y += pDir.y * step;
                    frame.foot = foot;
                    std::lock_guard lock(sim.lock);
                    if (sim.id >= 0) {
                        sim.origin = sim.pos = foot;
                        sm64_set_mario_position(sim.id, 0, 0, 0);
                    }
                }
            }
        }

        // Wall Cover sidestep / exit logic
        if (inCover) {
            const float cy = cosf(frame.rot.z), sy = sinf(frame.rot.z);
            const V camRight = {cy, sy, 0}, camFwd = {-sy, cy, 0};
            const V stickWorld = camRight * input.x - camFwd * input.y;
            const float away = stickWorld.dot(coverNorm);
            const V tanRight = {-coverNorm.y, coverNorm.x, 0};
            const float lat = stickWorld.dot(tanRight);
            auto backCheck = world.raycast(w(foot + V{0, 0, 0.60f}),
                                           w(foot + V{0, 0, 0.60f} - coverNorm * 1.15f),
                                           COLL_MASK, h, 4);
            const bool hasWallBehind = (backCheck && backCheck->hit && fabsf(backCheck->normal.z) < 0.55f);
            if (input.a || away > 0.65f || !hasWallBehind || frame.hasWater) {
                inCover = false;
                sim.hasPrevPose = false;
                {
                    std::lock_guard lock(sim.lock);
                    if (sim.id >= 0 && sim.mario.action == sim::ACT_CUSTOM_POSE) {
                        sm64_set_mario_action(sim.id, sim::ACT_IDLE);
                    }
                }
                frame.sx = input.x;
                frame.sy = input.y;
                frame.jump = input.a;
                v64::logf("cover OFF");
            } else {
                const V rawN = v(backCheck->normal);
                const float nLen = rawN.len();
                if (nLen > 0.5f) {
                    V nUnit = rawN * (1.0f / nLen);
                    V blended = coverNorm * 0.70f + nUnit * 0.30f;
                    float bLen = blended.len();
                    if (bLen > 0.5f) coverNorm = blended * (1.0f / bLen);
                }
                const V desired = v(backCheck->coords) + coverNorm * 0.38f;
                foot.x += (desired.x - foot.x) * 0.35f;
                foot.y += (desired.y - foot.y) * 0.35f;
                if (ground) foot.z = *ground;
                if (fabsf(lat) > 0.22f) {
                    const V stepPos = foot + tanRight * (lat * 0.070f);
                    auto stepWall = world.raycast(w(stepPos + V{0, 0, 0.60f}),
                                                  w(stepPos + V{0, 0, 0.60f} - coverNorm * 1.15f),
                                                  COLL_MASK, h, 4);
                    auto stepFloor = floorAt(world, stepPos + V{0, 0, 0.55f}, h);
                    if (stepWall && stepWall->hit && stepFloor && fabsf(stepFloor->z - foot.z) < 0.45f) {
                        foot = {stepPos.x, stepPos.y, stepFloor->z};
                    }
                }
                std::lock_guard lock(sim.lock);
                if (sim.id >= 0) {
                    sim.savePrevPose();
                    sim.origin = sim.pos = foot;
                    if (sim.mario.action != sim::ACT_CUSTOM_POSE) {
                        sm64_set_mario_action(sim.id, sim::ACT_CUSTOM_POSE);
                    }
                    sm64_set_mario_position(sim.id, 0, 0, 0);
                    if (sim.setMarioFaceAngle) sim.setMarioFaceAngle(sim.id, atan2f(coverNorm.x, -coverNorm.y));
                    const int32_t cAnim = fabsf(lat) > 0.22f
                                              ? (lat > 0 ? sim::MARIO_ANIM_SIDESTEP_LEFT : sim::MARIO_ANIM_SIDESTEP_RIGHT)
                                              : sim::MARIO_ANIM_STAND_AGAINST_WALL;
                    if (sim.setMarioAnimation) sim.setMarioAnimation(sim.id, cAnim);
                    SM64MarioInputs zeroIn{};
                    sm64_mario_tick(sim.id, &zeroIn, &sim.mario, &sim.geo);
                    frame.result = foot;
                    frame.triangles = (int)sim.geo.numTrianglesUsed;
                    sim.finalizeSM64Mesh(frame, playerWeps.carried, wepObjScale, usePeach);
                    playerMeshTris = sim.geo.numTrianglesUsed;
                }
            }
        }

        if (bowserGrab.active()) {
            // Authentic Super Mario 64 Bowser-Spin Grab / Hold / Swing / Hyper-Launch!
            auto launchBowserEntity = [&](bool gentleDrop) {
                H tgt = bowserGrab.target;
                const GrabKind kind = bowserGrab.kind;
                const float spinAbs = gentleDrop ? 0.0f : fabsf(bowserGrab.angleVel);
                const float spinNorm = std::clamp(spinAbs / 0.42f, 0.0f, 1.30f);

                const V fwd = {sinf(bowserGrab.spinYaw), -cosf(bowserGrab.spinYaw), 0.0f};
                const V tang = {cosf(bowserGrab.spinYaw), sinf(bowserGrab.spinYaw), 0.0f};
                const float sgn = (bowserGrab.angleVel >= 0.0f) ? 1.0f : -1.0f;
                const V launchDir = (spinAbs > 0.06f)
                                        ? vNorm(fwd * 0.72f + tang * (0.28f * sgn), fwd)
                                        : fwd;

                const float hSpd = gentleDrop
                                       ? 4.0f
                                       : (7.0f + 34.0f * (spinNorm * spinNorm * 0.55f + spinNorm * 0.45f));
                const float vSpd = gentleDrop ? 1.5f : (3.5f + 11.5f * spinNorm);
                const V launchVel = launchDir * hSpd + V{0, 0, vSpd};

                bool launchedRag = false;
                if (tgt.valid()) {
                    G::Entity te(inv, tgt);
                    if (te.exists()) {
                        te.set_has_gravity(true);
                        te.set_frozen(false);
                        if (kind == GrabKind::Ped) {
                            launchedRag = G::Ragdoll(inv).is_ragdoll(tgt);
                            if (!gentleDrop && !launchedRag) {
                                V tpPos = v(te.coords());
                                if (tpPos.ok()) {
                                    triggerLiveEuphoriaRagdoll(inv, h, tgt, tpPos, launchDir);
                                }
                                launchedRag = G::Ragdoll(inv).is_ragdoll(tgt);
                            }
                        } else if (kind == GrabKind::Object) {
                            inv.call<void>(N::ENTITY::SET_ENTITY_DYNAMIC, tgt, true);
                            inv.call<void>(N::PHYSICS::ACTIVATE_PHYSICS, tgt);
                        }
                        te.set_velocity(w(launchVel));
                        bowserGrab.launchedEnt = tgt;
                        bowserGrab.launchVel = launchVel;
                        bowserGrab.launchBoostTicks = 1;
                    }
                }

                if (!usePeach && !gentleDrop) {
                    if (spinAbs >= 0.20f) {
                        sim.audio.playGlobal(audio::SOUND_MARIO_SO_LONGA_BOWSER);
                    } else {
                        sim.audio.playGlobal(audio::SOUND_MARIO_HERE_WE_GO);
                    }
                }
                v64::logf("bowser throw! kind=%d rag=%d drop=%d spin=%.2f hSpd=%.1f vSpd=%.1f",
                          (int)kind, (int)launchedRag, (int)gentleDrop, spinAbs, hSpd, vSpd);
                bowserGrab.target = {};
                bowserGrab.angleVel = 0.0f;
                bowserGrab.phase = GrabPhase::Releasing;
                bowserGrab.phaseTicks = 0;
            };

            // Abort cleanly if grabbed entity disappeared mid-spin
            if ((bowserGrab.phase == GrabPhase::Grabbing || bowserGrab.phase == GrabPhase::Holding) &&
                (!bowserGrab.target.valid() || !G::Entity(inv, bowserGrab.target).exists())) {
                bowserGrab.resetFields();
                std::lock_guard lock(sim.lock);
                if (sim.id >= 0) sm64_set_mario_action(sim.id, sim::ACT_IDLE);
                sim.hasPrevPose = false;
            } else {
                int32_t grabAnim = sim::MARIO_ANIM_HOLDING_BOWSER;
                bowserGrab.prevSpinYaw = bowserGrab.spinYaw;

                if (bowserGrab.phase == GrabPhase::Grabbing) {
                    grabAnim = sim::MARIO_ANIM_GRAB_BOWSER;
                    ++bowserGrab.phaseTicks;
                    if (bowserGrab.phaseTicks >= 7) {
                        bowserGrab.phase = GrabPhase::Holding;
                        bowserGrab.phaseTicks = 0;
                        bowserGrab.idleTicks = 0;
                    }
                } else if (bowserGrab.phase == GrabPhase::Holding) {
                    // Dual-mode release:
                    // - Hold R2 -> spin -> Release R2 = LAUNCH!
                    // - Quick tap R2 (<280ms) -> toggle hold -> spin -> Press R2 or Square = LAUNCH!
                    bool wantLaunch = false;
                    bool wantDrop = false;
                    if (bowserGrab.heldMode && !r2Down) {
                        if (now < bowserGrab.grabStartMs + 280) {
                            bowserGrab.heldMode = false;
                        } else {
                            wantLaunch = true;
                        }
                    } else if (!bowserGrab.heldMode && (stepR2Edge || stepBEdge)) {
                        wantLaunch = true;
                    } else if (input.a != 0) {
                        wantDrop = true;
                    }
                    stepR2Edge = false;
                    stepBEdge = false;

                    // Exact SM64 act_holding_bowser circular stick tracking + PC Mouse swipe & A/D keyboard spin!
                    bool spunThisTick = false;
                    const float sMag = sqrtf(input.x * input.x + input.y * input.y);
                    if (sMag > 0.45f) {
                        const float sYaw = atan2f(input.x, input.y);
                        if (!bowserGrab.hasStickPrev) {
                            bowserGrab.hasStickPrev = true;
                            bowserGrab.stickPrevYaw = sYaw;
                        } else {
                            const float dYaw = wrapPi(sYaw - bowserGrab.stickPrevYaw);
                            bowserGrab.stickPrevYaw = sYaw;
                            if (fabsf(dYaw) > 0.01f) {
                                const float spinAccel = std::clamp(dYaw * 0.055f, -0.065f, 0.065f);
                                bowserGrab.angleVel = std::clamp(bowserGrab.angleVel + spinAccel, -0.52f, 0.52f);
                                spunThisTick = true;
                            } else if (input.usingKeyboard && fabsf(input.x) > 0.5f && fabsf(input.y) < 0.25f) {
                                // Holding A/D (or Q/D on AZERTY) smoothly ramps spin on keyboard!
                                bowserGrab.angleVel = std::clamp(bowserGrab.angleVel - input.x * 0.022f, -0.52f, 0.52f);
                                spunThisTick = true;
                            }
                        }
                    } else {
                        bowserGrab.hasStickPrev = false;
                    }

                    // PC Mouse horizontal whip (camera yaw delta) also drives Bowser-Spin smoothly!
                    if (bowserGrab.hasPrevCamYaw) {
                        const float dCamYaw = wrapPi(frame.rot.z - bowserGrab.prevCamYaw);
                        if (!spunThisTick && fabsf(dCamYaw) > 0.008f) {
                            const float mouseAccel = std::clamp(dCamYaw * 0.48f, -0.085f, 0.085f);
                            bowserGrab.angleVel = std::clamp(bowserGrab.angleVel + mouseAccel, -0.52f, 0.52f);
                            spunThisTick = true;
                        }
                    }
                    bowserGrab.prevCamYaw = frame.rot.z;
                    bowserGrab.hasPrevCamYaw = true;

                    if (!spunThisTick && sMag <= 0.45f) {
                        if (bowserGrab.angleVel > 0.010f) bowserGrab.angleVel -= 0.010f;
                        else if (bowserGrab.angleVel < -0.010f) bowserGrab.angleVel += 0.010f;
                        else bowserGrab.angleVel = 0.0f;
                    }

                    bowserGrab.spinYaw = wrapPi(bowserGrab.spinYaw + bowserGrab.angleVel);

                    if (fabsf(bowserGrab.angleVel) < 0.035f) {
                        grabAnim = sim::MARIO_ANIM_HOLDING_BOWSER;
                        if (++bowserGrab.idleTicks > 120) wantDrop = true;
                    } else {
                        bowserGrab.idleTicks = 0;
                        grabAnim = sim::MARIO_ANIM_SWINGING_BOWSER;
                        if (fabsf(bowserGrab.angleVel) >= 0.08f) {
                            bowserGrab.spinAccumSound += fabsf(bowserGrab.angleVel);
                            if (bowserGrab.spinAccumSound >= 2.0f * kPi) {
                                bowserGrab.spinAccumSound -= 2.0f * kPi;
                                sim.audio.playGlobal(audio::SOUND_OBJ_BOWSER_SPINNING);
                            }
                        }
                    }

                    if (wantLaunch) {
                        launchBowserEntity(false);
                        grabAnim = sim::MARIO_ANIM_RELEASE_BOWSER;
                    } else if (wantDrop) {
                        launchBowserEntity(true);
                        grabAnim = sim::MARIO_ANIM_RELEASE_BOWSER;
                    }
                } else if (bowserGrab.phase == GrabPhase::Releasing) {
                    grabAnim = sim::MARIO_ANIM_RELEASE_BOWSER;
                    if (++bowserGrab.phaseTicks >= 14) {
                        bowserGrab.phase = GrabPhase::None;
                        bowserGrab.phaseTicks = 0;
                        sim.hasPrevPose = false;
                        std::lock_guard lock(sim.lock);
                        if (sim.id >= 0) sm64_set_mario_action(sim.id, sim::ACT_IDLE);
                    }
                }

                if (bowserGrab.active() && sim.id >= 0) {
                    if (ground) foot.z = *ground;
                    std::lock_guard lock(sim.lock);
                    sim.savePrevPose();
                    sim.origin = sim.pos = foot;
                    if (sim.mario.action != sim::ACT_CUSTOM_POSE) {
                        sm64_set_mario_action(sim.id, sim::ACT_CUSTOM_POSE);
                    }
                    sm64_set_mario_position(sim.id, 0, 0, 0);
                    if (sim.setMarioFaceAngle) sim.setMarioFaceAngle(sim.id, bowserGrab.spinYaw);
                    if (sim.setMarioAnimation) sim.setMarioAnimation(sim.id, grabAnim);
                    SM64MarioInputs zeroIn{};
                    sm64_mario_tick(sim.id, &zeroIn, &sim.mario, &sim.geo);
                    frame.result = foot;
                    frame.triangles = (int)sim.geo.numTrianglesUsed;
                    sim.finalizeSM64Mesh(frame, playerWeps.carried, wepObjScale, usePeach);
                    playerMeshTris = sim.geo.numTrianglesUsed;
                }
            }
        } else if (!inCover) {
            const bool waving = (now < voice.waveUntilMs && !frame.hasWater &&
                                 fabsf(input.x) < 0.15f && fabsf(input.y) < 0.15f &&
                                 !input.a && !input.b && !input.z);
            if (waving && sim.id >= 0 && sim.setMarioAnimation) {
                std::lock_guard lock(sim.lock);
                sim.savePrevPose();
                sim.origin = sim.pos = foot;
                if (sim.mario.action != sim::ACT_CUSTOM_POSE) {
                    sm64_set_mario_action(sim.id, sim::ACT_CUSTOM_POSE);
                }
                sm64_set_mario_position(sim.id, 0, 0, 0);
                sim.setMarioAnimation(sim.id, sim::MARIO_ANIM_CREDITS_WAVING);
                SM64MarioInputs zeroIn{};
                sm64_mario_tick(sim.id, &zeroIn, &sim.mario, &sim.geo);
                frame.result = foot;
                frame.triangles = (int)sim.geo.numTrianglesUsed;
                sim.finalizeSM64Mesh(frame, playerWeps.carried, wepObjScale, usePeach);
                playerMeshTris = sim.geo.numTrianglesUsed;
            } else {
                if (sim.id >= 0 && sim.mario.action == sim::ACT_CUSTOM_POSE) {
                    std::lock_guard lock(sim.lock);
                    sm64_set_mario_action(sim.id, sim::ACT_IDLE);
                    sim.hasPrevPose = false;
                }
                // Instant BLJ Turbo Test button (L3 on controller / B on keyboard)
                if (focus && input.bljBtn && !frame.hasWater && sim.id >= 0) {
                    bljGraceUntilMs = now + 4500;
                    if ((bljTurboTick++ % 2) == 0) {
                        if (bljTurboVel > -45.0f) bljTurboVel = -55.0f;
                        else bljTurboVel = std::max(bljTurboVel * 1.36f, -520.0f);
                        {
                            std::lock_guard lock(sim.lock);
                            sm64_set_mario_action(sim.id, sim::ACT_LONG_JUMP);
                            if (sim.setMarioForwardVelocity) sim.setMarioForwardVelocity(sim.id, bljTurboVel);
                            if (sim.setMarioVelocity) {
                                float vx = sinf(sim.mario.faceAngle) * bljTurboVel;
                                float vz = cosf(sim.mario.faceAngle) * bljTurboVel;
                                sim.setMarioVelocity(sim.id, vx, 14.0f, vz);
                            }
                        }
                        if (!usePeach && (bljTurboTick % 4) == 1) {
                            sim.audio.playGlobal(audio::SOUND_MARIO_YAHOO);
                        }
                    }
                    frame.crouch = 1;
                    frame.jump = (bljTurboTick & 1);
                } else {
                    bljTurboVel = 0.0f;
                    bljTurboTick = 0;
                }

                if (!sim.simulate(frame)) return "simulation";
                {
                    std::lock_guard lock(sim.lock);
                    sim.finalizeSM64Mesh(frame, playerWeps.carried, wepObjScale, usePeach);
                    playerMeshTris = sim.geo.numTrianglesUsed;
                }
                if (sim.mario.action == sim::ACT_LONG_JUMP ||
                    sim.mario.action == sim::ACT_LONG_JUMP_LAND ||
                    sim.mario.action == sim::ACT_LONG_JUMP_LAND_STOP) {
                    bljGraceUntilMs = now + 4500;
                }
                foot = frame.result;
                combat.applyMarioCombat(inv, world, sim, h, foot, now);
            }
        }

        const bool swimmingNow = (sim.mario.action & sim::ACT_FLAG_SWIMMING) != 0;
        if (swimmingNow && !wasSwimming) {
            v64::logf("water: swimming z=%.2f waterZ=%.2f", foot.z, frame.waterZ);
        }
        wasSwimming = swimmingNow;
        if (frame.seq % 30 == 0) updateSunFromClock(world, sunDirX, sunDirY, dayFactor);
        stepped = true;
        substeps++;
    }

    if (accum >= (1.0 / 30.0)) accum = fmod(accum, 1.0 / 30.0);
    const float alpha = std::clamp((float)(accum * 30.0), 0.0f, 1.0f);

    // 60+ FPS silky-smooth live-physics velocity-spring orbit around Mario (preserves 100% real Euphoria ragdoll!)
    if ((bowserGrab.phase == GrabPhase::Grabbing || bowserGrab.phase == GrabPhase::Holding) &&
        bowserGrab.target.valid()) {
        G::Entity te(inv, bowserGrab.target);
        if (te.exists()) {
            // Suppress collision ONLY against Mario's ped this frame; keep full world/wall/car collision active!
            inv.call<void>(N::ENTITY::SET_ENTITY_NO_COLLISION_ENTITY, bowserGrab.target, h, true);
            te.set_has_gravity(false);

            const float renderYaw = bowserGrab.prevSpinYaw +
                                    wrapPi(bowserGrab.spinYaw - bowserGrab.prevSpinYaw) * alpha;
            const V fwd = {sinf(renderYaw), -cosf(renderYaw), 0.0f};
            const V tang = {cosf(renderYaw), sinf(renderYaw), 0.0f};
            const float spinRatio = std::clamp(fabsf(bowserGrab.angleVel) / 0.45f, 0.0f, 1.15f);
            const V orbitPos = foot + fwd * bowserGrab.orbitRadius +
                               V{0, 0, bowserGrab.liftHeight + spinRatio * 0.75f};

            if (bowserGrab.kind == GrabKind::Ped) {
                // Keep NPC in lively Euphoria ragdoll throughout the hold/spin (NEVER set_coords/set_rotation once ragdolled!)
                const V curPos = v(te.coords());
                const bool isRagNow = G::Ragdoll(inv).is_ragdoll(bowserGrab.target);
                if (!isRagNow && now >= bowserGrab.lastRagdollPulseMs + 120) {
                    bowserGrab.lastRagdollPulseMs = now;
                    if (curPos.ok()) {
                        triggerLiveEuphoriaRagdoll(inv, h, bowserGrab.target, curPos, fwd);
                    }
                }
                if (curPos.ok()) {
                    const V err = orbitPos - curPos;
                    // If a sprinting/animated ped hasn't entered ragdoll yet on tick 0-1 and tries to flee,
                    // tether them back so they can NEVER run out of Mario's grasp!
                    if (!isRagNow && err.len() > 1.80f) {
                        te.set_coords(w(orbitPos));
                    }
                    const V tangVel = tang * (bowserGrab.angleVel * 30.0f * bowserGrab.orbitRadius);
                    V pullVel = err * 22.0f + tangVel * 0.85f + V{0.0f, 0.0f, 0.35f};
                    const float pMag = pullVel.len();
                    if (pMag > 48.0f) pullVel = pullVel * (48.0f / pMag);
                    te.set_velocity(w(pullVel));
                }
            } else {
                // Vehicles & dynamic objects (rigid bodies, cannot T-pose):
                // Position cleanly along Mario's orbit while keeping FULL world collision active,
                // then apply tangential velocity LAST so set_rotation_rad never wipes velocity!
                V vehPos = orbitPos;
                if (bowserGrab.phase == GrabPhase::Grabbing) {
                    const float t = std::clamp(((float)bowserGrab.phaseTicks + alpha) / 7.0f, 0.0f, 1.0f);
                    vehPos = bowserGrab.startPos + (orbitPos - bowserGrab.startPos) * t;
                }
                const float bankPitch = spinRatio * 0.65f;
                const float bankRoll = ((bowserGrab.angleVel >= 0.0f) ? -1.0f : 1.0f) * spinRatio * 0.40f;
                te.set_rotation_rad(w(V{bankPitch, bankRoll, wrapPi(renderYaw + kPi)}), 2, false);
                te.set_coords(w(vehPos));
                const V tangVel = tang * (bowserGrab.angleVel * 30.0f * bowserGrab.orbitRadius);
                te.set_velocity(w(tangVel));
            }
        }
    }

    {
        std::lock_guard lock(sim.lock);
        if (playerMeshTris > 0) sim.geo.numTrianglesUsed = playerMeshTris;
        partner.appendPartnerMesh(inv, sim, frame, h, actual, vehUsing,
                                  isMaleNow, usePeach, false, now);
    }

    const UINT interpLimit = playerMeshTris ? ((UINT)playerMeshTris * 3u) : UINT_MAX;
    if (!renderer.publish(sim, frame, zn, zf, alpha, sunDirX, sunDirY, dayFactor,
                          nullptr, interpLimit, partner.curPartnerStartVert, partner.curPartnerVertCount)) {
        return "publish";
    }
    if (!latestDraw) return nullptr;

    if (!hidden) {
        if (!e.set_frozen(true)) return "freeze denied";
        hidden = true;
        playerVis.hide(inv, h, false, true);
        e.set_invincible(true);
        v64::logf("player linked near=%.4f far=%.1f", zn, zf);
    }
    playerVis.hide(inv, h);

    const V smoothFoot = (sim.hasPrevPose && (foot - sim.prevFoot).len() < 1.5f)
                             ? (sim.prevFoot + (foot - sim.prevFoot) * alpha)
                             : foot;
    const float effOffset = std::clamp(baseOffset + cfg.camBias.load(std::memory_order_relaxed),
                                       0.20f, 1.35f);
    const V target = smoothFoot + V{0, 0, effOffset};
    const float maxStepDist = (now < bljGraceUntilMs) ? 120.0f : 4.5f;
    if ((actual - target).len() > maxStepDist || !e.set_coords(w(target))) {
        return "world changed";
    }

    if (hidden) {
        cam.update(inv, world, h, smoothFoot, (float)dtSec, false, false,
                   cineIdleActive, frame.fov, bljGraceUntilMs, now);
    }

    if (stepped && frame.seq % 30 == 2) {
        v64::logf("tick=%d gpu=%u depth=%u shadow=%u tris=%d h=%.2f fov=%.2f dist=%.2f mot=%.2f swim=%d cov=%d lak=%d",
                  frame.seq, renderer.draws.load(std::memory_order_relaxed),
                  renderer.depthDraws.load(std::memory_order_relaxed),
                  renderer.shadowDraws.load(std::memory_order_relaxed),
                  frame.triangles, foot.z - lastSafe.z, frame.fov,
                  (foot - frame.eye).len(), (foot - sim.prevFoot).len(),
                  (int)wasSwimming, (int)inCover, (int)cam.active());
    }
    return nullptr;
}

} // namespace v64::game
