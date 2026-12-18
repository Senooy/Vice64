#include "game/rig_mode.h"

#include <algorithm>
#include <cmath>
#include <mutex>

#include "core/config.h"
#include "core/log.h"
#include "game/sm64_mode.h"
#include "rig/weapon_meshes.h"

namespace v64::game {

void RigModeState::reset() {
    inFullRig = false;
    inNpcLockOn = false;
    wasNpcTarget = false;
    inGtaCrouch = false;
    inGtaCover = false;
    inGtaArmed = false;
    pedRigUnlocked = false;
    lastGtaCoverMs = 0;
    lastGtaCrouchMs = 0;
    lastArmedMs = 0;
    lastL2NpcMs = 0;
    interactHoldUntilMs = 0;
    lastShootVoiceMs = 0;
    wallPushStartMs = 0;
    ladderProbeUntilMs = 0;
    ladderCooldownUntilMs = 0;
    doorBreachUntilMs = 0;
    doorCooldownUntilMs = 0;
    doorPushStartMs = 0;
    climbGuardUntilMs = 0;
    preClimbPos = {};
    interactSawGameTask = false;
    hasLadderWall = false;
    hasDoorBreachWall = false;
    wasClimbingLadder = false;
    wasOpeningDoor = false;
    wasHidingForPhone = false;
    phoneHideUntilMs = 0;
    ladderWallNorm = {0, 1, 0};
    doorWallNorm = {0, 1, 0};
    prevL1Down = false;
    l1PressMs = 0;
    l1ForceUnarmedUntilMs = 0;
    lastInstantEquipMs = 0;
    lastDrawnWep = 0;
    holsteredSelWep = 0;
    lastArmedWepKind = rig::WK_PISTOL;
    armedAnim.reset();
    armedAnimLogged = false;
    lastLoggedArmedWep = 0;
    poseCache.reset();
}

L1WeaponResult RigModeState::tickL1QuickSwitch(const Inv& inv, H h, PedWeaponTracker& weps,
                                               const InputPoller& input, bool focus, bool isCutscene,
                                               bool inWaterDeep, ULONGLONG now) {
    auto isRealWeaponHash = [&](uint32_t wh) -> bool {
        if (wh == 0u || wh == WEAPON_UNARMED_HASH) return false;
        return weps.getWeaponGroup(inv, wh) != GROUP_UNARMED_HASH;
    };

    auto curWepOpt = G::Weapon(inv).current_weapon(h);
    uint32_t curWep = curWepOpt.value_or(0u);
    uint32_t selWep = inv.call<uint32_t>(N::WEAPON::GET_SELECTED_PED_WEAPON, h);
    bool curIsWep = isRealWeaponHash(curWep);
    bool selIsWep = isRealWeaponHash(selWep);

    // Track quick L1 / LB / Tab tap (<320ms) via hardware InputPoller + native pad fallback so draw & holster are instant!
    const bool l1Down = focus && !isCutscene && !inWaterDeep &&
                        (input.l1Btn != 0 ||
                         inv.call<bool>(N::PAD::IS_CONTROL_PRESSED, 0, INPUT_SELECT_WEAPON_HASH));
    bool l1QuickTap = false;
    if (l1Down && !prevL1Down) {
        l1PressMs = now;
        holsteredSelWep = 0u; // User explicitly pressed L1 again -> allow re-selecting any weapon
    }
    if (!l1Down && prevL1Down && (now - l1PressMs) < 320) l1QuickTap = true;
    prevL1Down = l1Down;

    // Clear stale holstered-weapon suppression once GTA VI updates selWep or switches to a different weapon
    if (holsteredSelWep != 0u && (selWep == WEAPON_UNARMED_HASH || selWep == 0u || selWep != holsteredSelWep)) {
        holsteredSelWep = 0u;
    }
    if (holsteredSelWep != 0u && selWep == holsteredSelWep) {
        selIsWep = false;
    }

    if (curIsWep) lastDrawnWep = curWep;
    else if (selIsWep) lastDrawnWep = selWep;

    bool wantHolsterNow = false;
    if (!inWaterDeep && !isCutscene) {
        // 1) Instant EXIT: user tapped L1 while armed OR picked Unarmed on the weapon wheel!
        const bool aimHeld = input.l2Btn != 0 || inv.call<bool>(N::PAD::IS_CONTROL_PRESSED, 0, INPUT_AIM_HASH);
        if (!l1Down &&
            ((inGtaArmed && l1QuickTap && !aimHeld) ||
             (inGtaArmed && selWep == WEAPON_UNARMED_HASH && curIsWep))) {
            holsteredSelWep = (selWep != WEAPON_UNARMED_HASH) ? selWep : curWep;
            G::Weapon(inv).equip(h, WEAPON_UNARMED_HASH, true);
            curWep = WEAPON_UNARMED_HASH;
            selWep = WEAPON_UNARMED_HASH;
            curIsWep = false;
            selIsWep = false;
            lastArmedMs = 0;
            l1ForceUnarmedUntilMs = now + 500;
            wantHolsterNow = true;
            v64::logf("instant L1 holster -> SM64 (tap=%d)", (int)l1QuickTap);
        }
        // 2) Instant ENTRY: user selected a weapon via L1 tap or wheel while unarmed
        else if (!l1Down && now >= l1ForceUnarmedUntilMs && now >= lastInstantEquipMs + 350 &&
                 ((!curIsWep && selIsWep) || (!inGtaArmed && !curIsWep && l1QuickTap && lastDrawnWep != 0u))) {
            uint32_t targetWep = selIsWep ? selWep : lastDrawnWep;
            if (isRealWeaponHash(targetWep)) {
                holsteredSelWep = 0u;
                G::Weapon(inv).equip(h, targetWep, true);
                curWep = targetWep;
                curIsWep = true;
                selWep = targetWep;
                selIsWep = true;
                lastArmedMs = now;
                lastInstantEquipMs = now;
                v64::logf("instant L1 draw -> armed wep=0x%08x (tap=%d)", targetWep, (int)l1QuickTap);
            }
        }
        // 3) Instant mid-armed weapon swap (e.g. Pistol -> Rifle on wheel)
        else if (inGtaArmed && selIsWep && curIsWep && selWep != curWep &&
                 !l1Down && now >= lastInstantEquipMs + 350) {
            G::Weapon(inv).equip(h, selWep, true);
            curWep = selWep;
            lastInstantEquipMs = now;
        }
    }

    L1WeaponResult res{};
    res.activeWep = curIsWep ? curWep : (selIsWep ? selWep : 0u);
    res.curGrp = res.activeWep ? weps.getWeaponGroup(inv, res.activeWep) : GROUP_UNARMED_HASH;
    const bool rawArmed = !inWaterDeep && !wantHolsterNow && (now >= l1ForceUnarmedUntilMs) &&
                          (curIsWep || selIsWep);
    if (rawArmed) lastArmedMs = now;
    res.armed = !inWaterDeep && !wantHolsterNow && (now >= l1ForceUnarmedUntilMs) &&
                (rawArmed || (inGtaArmed && selWep != WEAPON_UNARMED_HASH &&
                              selWep != holsteredSelWep && now < lastArmedMs + 120));
    res.unarmed = !res.armed;
    return res;
}

RigTriggerResult RigModeState::evaluateRigTriggers(
    const Inv& inv, G::World& world, H h, G::Entity& e,
    H enteringVeh, V actual, V foot,
    const sim::Sm64Sim& sim, const sim::SimFrame& frame,
    const InputPoller& input, PedWeaponTracker& playerWeps,
    DoorTracker& doors, const VehicleState& veh,
    const OnFootState& onFoot,
    bool hidden, bool focus, bool isCutscene, bool gameCamLive,
    bool coverEdge, bool zEdge, ULONGLONG now) {
    RigTriggerResult r{};

    const bool inWaterDeep = frame.hasWater && (foot.z < frame.waterZ - 0.30f);
    const L1WeaponResult wepRes = tickL1QuickSwitch(inv, h, playerWeps, input, focus, isCutscene, inWaterDeep, now);
    r.activeWep = wepRes.activeWep;
    r.curGrp = wepRes.curGrp;
    r.armed = wepRes.armed;
    r.unarmed = wepRes.unarmed;

    const int rigCfg = v64::config().rigMode.load(std::memory_order_relaxed);
    const bool rigEnabled = (rigCfg != 2) && hidden;
    r.wantFullRig = (rigCfg == 1) && rigEnabled;

    // Check native GTA VI cover trigger near a wall/car when unarmed on foot
    bool nearWallForCover = false;
    for (int i = 0; i < 8; ++i) {
        if (frame.norm[i].len() > 0.5f && (frame.wall[i] - foot).len() < 1.25f) {
            nearWallForCover = true;
            break;
        }
    }

    r.padAim = focus && (inv.call<bool>(N::PAD::IS_CONTROL_PRESSED, 0, INPUT_AIM_HASH) ||
                         inv.call<bool>(N::PAD::IS_CONTROL_PRESSED, 0, INPUT_INTERACT_LOCKON_HASH));
    const bool rawL2Npc = focus && r.unarmed && !onFoot.wasSwimming && !onFoot.inCover &&
                          (r.padAim || input.l2Btn != 0);
    if (rawL2Npc) lastL2NpcMs = now;
    const bool targetActive = r.unarmed && inNpcLockOn &&
                              inv.call<bool>(N::PLAYER::IS_PLAYER_TARGETTING_ANYTHING, (uint8_t)0);
    r.l2NpcMode = rawL2Npc || (r.unarmed && !onFoot.wasSwimming && !onFoot.inCover &&
                               (targetActive || (inNpcLockOn && now < lastL2NpcMs + 650)));

    // Native GTA VI Triangle / Hold-Triangle / Context interactions + Minigames / Scenarios
    const bool padInteract = focus && (inv.call<bool>(N::PAD::IS_CONTROL_PRESSED, 0, INPUT_ENTER_HASH) ||
                                       inv.call<bool>(N::PAD::IS_CONTROL_PRESSED, 0, INPUT_CONTEXT_HASH));
    const bool rawInteract = focus && now >= veh.vehExitCooldownUntil && (input.enterBtn != 0 || padInteract);
    r.inScenario = inv.call<bool>(N::PED::IS_PED_USING_ANY_SCENARIO, h, false) ||
                   inv.call<bool>(N::TASK::IS_PED_ACTIVE_IN_SCENARIO, h, false);
    r.hintCam = inv.call<bool>(N::CAMERA::IS_GAMEPLAY_HINT_ACTIVE);
    const bool itemIntTask = inv.call<bool>(N::ENTITY::_IS_ENTITY_IN_ITEM_INTERACTION, h) ||
                             inv.call<bool>(N::TASK::IS_PED_RUNNING_TASK_ITEM_INTERACTION, h, false) ||
                             inv.call<bool>(N::TASK::_IS_PED_RUNNING_ITEM_USE_TASK, h, false) ||
                             inv.call<bool>(N::TASK::_IS_WORLD_ITEM_INTERACTION_ACTIVE, h) ||
                             (inv.call<int32_t>(N::TASK::GET_ITEM_INTERACTION_STATE, h) != 0);
    r.phoneActive = queryPhoneActive(inv, h);
    r.firstPerson = queryFirstPersonActive(inv, frame.eye, actual);
    if (r.phoneActive) phoneHideUntilMs = std::max(phoneHideUntilMs, now + 220);
    r.hidePlayerModel = r.phoneActive || r.firstPerson || (now < phoneHideUntilMs);
    const bool phoneOrMiniProg = r.phoneActive ||
                                 (inv.call<float>(N::PLAYER::_GET_MINIGAME_INTERACTION_PROGRESS, 0) > 0.001f);

    // Pre-query IS_CINEMATIC_IDLE_CAM_RENDERING once so CenteredCamera::update never duplicates it!
    r.cineIdleActive = inv.call<bool>(N::CAMERA::IS_CINEMATIC_IDLE_CAM_RENDERING);
    const bool anyCineCam = r.cineIdleActive || inv.call<bool>(N::CAMERA::IS_CINEMATIC_CAM_RENDERING);
    r.zoomMinigameCam = (!r.armed && !anyCineCam && frame.fov > 5.0f && frame.fov < 30.0f);
    r.minigameActive = r.inScenario || r.hintCam || r.zoomMinigameCam || phoneOrMiniProg;

    r.climbingNow = inv.call<bool>(N::PED::_IS_PED_CLIMBING_LADDER, h) ||
                    inv.call<bool>(N::PED::IS_PED_CLIMBING, h) ||
                    inv.call<bool>(N::PED::IS_PED_VAULTING, h);
    if (r.climbingNow) {
        if (!wasClimbingLadder) v64::logf("ladder/climb ON z=%.2f", actual.z);
        wasClimbingLadder = true;
        ladderProbeUntilMs = 0;
        interactHoldUntilMs = std::max(interactHoldUntilMs, now + 650);
    } else if (wasClimbingLadder) {
        wasClimbingLadder = false;
        ladderCooldownUntilMs = now + 1200;
        v64::logf("ladder/climb OFF z=%.2f", actual.z);
    }

    r.openingDoor = inv.call<bool>(N::PED::IS_PED_OPENING_DOOR, h);
    if (r.openingDoor) {
        if (!wasOpeningDoor) v64::logf("door breach/open ON z=%.2f", actual.z);
        wasOpeningDoor = true;
        interactHoldUntilMs = std::max(interactHoldUntilMs, now + 800);
        doorBreachUntilMs = std::max(doorBreachUntilMs, now + 800);
    } else if (wasOpeningDoor) {
        wasOpeningDoor = false;
        doorCooldownUntilMs = now + 900;
        v64::logf("door breach/open OFF z=%.2f", actual.z);
    }

    doors.releasePassedDoors(inv, foot, now);

    // Dedicated door-breach & ladder/wall detector (skips raycasts when idle!)
    {
        const float cy = cosf(frame.rot.z), sy = sinf(frame.rot.z);
        const V camR = {cy, sy, 0}, camF = {-sy, cy, 0};
        const V stickW = camR * input.x - camF * input.y;
        const float stickMag = stickW.len();
        const bool doorKickBtn = focus && (input.b != 0 || input.crouchBtn != 0 || input.r2Btn != 0);

        if (!pedRigUnlocked && !onFoot.inCover && !onFoot.bowserGrab.active() && r.unarmed && !input.a &&
            now >= veh.vehExitCooldownUntil &&
            (onFoot.wasSwimming || (sim.mario.action & sim::ACT_FLAG_AIR) == 0)) {
            if (stickMag > 0.18f || rawInteract || doorKickBtn) {
                const V probeDir = (stickMag > 0.35f)
                                       ? (stickW * (1.0f / stickMag))
                                       : V{sinf(sim.mario.faceAngle), -cosf(sim.mario.faceAngle), 0.0f};
                const float zHi = onFoot.wasSwimming ? (frame.waterZ + 0.95f) : (foot.z + 1.35f);
                const float zLo = onFoot.wasSwimming ? (frame.waterZ + 0.42f) : (foot.z + 0.82f);
                auto rLo = world.raycast(w(V{foot.x, foot.y, zLo}),
                                         w(V{foot.x, foot.y, zLo} + probeDir * 1.45f), FLOOR_MASK, h, 4);
                auto rHi = world.raycast(w(V{foot.x, foot.y, zHi}),
                                         w(V{foot.x, foot.y, zHi} + probeDir * 1.45f), FLOOR_MASK, h, 4);

                // Classify any door hit safely via _IS_PROP_A_DOOR:
                // - Unlocked normal door -> swing open smoothly in SM64 mode
                // - Breachable / Stuck / Barred / Locked door -> hand off cleanly to native GTA VI Rig so player can breach/kick it!
                bool hitDoorAhead = false;
                DoorState specialDoor = DoorState::NotDoor;
                V specialDoorNorm{};
                uint64_t specialDoorH = 0ull;

                auto inspectDoorHit = [&](const auto& ray, float probeZ) {
                    if (!(ray && ray->hit)) return;
                    uint64_t dh = 0ull;
                    const DoorState ds = doors.classifyDoor(inv, ray->entity, dh);
                    if (ds == DoorState::NotDoor) return;
                    hitDoorAhead = true;
                    if (ds == DoorState::Unlocked) {
                        doors.tryPushUnlockedDoor(inv, ray->entity, v(ray->coords), foot, stickMag > 0.18f, now);
                        return;
                    }
                    const float dist = (v(ray->coords) - V{foot.x, foot.y, probeZ}).len();
                    if (dist < 1.40f && v(ray->normal).ok() && fabsf(ray->normal.z) < 0.55f) {
                        V nh = {ray->normal.x, ray->normal.y, 0.0f};
                        const float nl = nh.len();
                        if (nl > 0.3f) {
                            nh = nh * (1.0f / nl);
                            if (probeDir.dot(nh * -1.0f) > 0.35f) {
                                if (specialDoor == DoorState::NotDoor || ds == DoorState::Breachable) {
                                    specialDoor = ds;
                                    specialDoorNorm = nh;
                                    specialDoorH = dh;
                                }
                            }
                        }
                    }
                };
                inspectDoorHit(rLo, zLo);
                inspectDoorHit(rHi, zHi);

                if (specialDoor != DoorState::NotDoor && !onFoot.wasSwimming) {
                    wallPushStartMs = 0;
                    const bool wantImmediateBreach =
                        (specialDoor == DoorState::Breachable && (stickMag > 0.18f || rawInteract || doorKickBtn)) ||
                        (specialDoor == DoorState::Locked && (rawInteract || doorKickBtn));
                    if (wantImmediateBreach) {
                        hasDoorBreachWall = true;
                        doorWallNorm = specialDoorNorm;
                        doorBreachUntilMs = std::max(doorBreachUntilMs, now + 2400);
                        doorPushStartMs = 0;
                        v64::logf("door breach rig handoff (%s door=0x%llx kick=%d int=%d)",
                                  specialDoor == DoorState::Breachable ? "breachable" : "locked",
                                  (unsigned long long)specialDoorH, (int)doorKickBtn, (int)rawInteract);
                    } else if (specialDoor == DoorState::Locked && stickMag > 0.50f && now >= doorCooldownUntilMs) {
                        if (doorPushStartMs == 0) doorPushStartMs = now;
                        if (now >= doorPushStartMs + 250) {
                            hasDoorBreachWall = true;
                            doorWallNorm = specialDoorNorm;
                            doorBreachUntilMs = std::max(doorBreachUntilMs, now + 2000);
                            doorPushStartMs = 0;
                            v64::logf("door breach rig handoff (locked push door=0x%llx)",
                                      (unsigned long long)specialDoorH);
                        }
                    } else {
                        doorPushStartMs = 0;
                    }
                } else {
                    doorPushStartMs = 0;
                }

                // Ladder/wall detection ONLY on non-doors (and never while punching/kicking!)
                auto hit = (!hitDoorAhead && !input.b && rLo && rLo->hit && fabsf(rLo->normal.z) < 0.55f &&
                            (v(rLo->coords) - V{foot.x, foot.y, zLo}).len() < 1.15f)
                               ? rLo
                               : ((!hitDoorAhead && !input.b && rHi && rHi->hit && fabsf(rHi->normal.z) < 0.55f &&
                                   (v(rHi->coords) - V{foot.x, foot.y, zHi}).len() < 1.15f)
                                      ? rHi
                                      : decltype(rLo){});
                bool foundWallAhead = false;
                V wallN{};
                if (hit && v(hit->normal).ok()) {
                    V nh = {hit->normal.x, hit->normal.y, 0.0f};
                    float nl = nh.len();
                    if (nl > 0.3f) {
                        nh = nh * (1.0f / nl);
                        if (probeDir.dot(nh * -1.0f) > 0.45f) {
                            foundWallAhead = true;
                            wallN = nh;
                        }
                    }
                }
                if (foundWallAhead && rawInteract) {
                    hasLadderWall = true;
                    ladderWallNorm = wallN;
                    r.wantTryClimbTask = true;
                    ladderProbeUntilMs = std::max(ladderProbeUntilMs, now + 1600);
                    wallPushStartMs = 0;
                } else if (foundWallAhead && stickMag > 0.50f && now >= ladderCooldownUntilMs) {
                    if (wallPushStartMs == 0) wallPushStartMs = now;
                    if (now >= wallPushStartMs + 250) {
                        ladderProbeUntilMs = now + 1600;
                        hasLadderWall = true;
                        ladderWallNorm = wallN;
                        r.wantTryClimbTask = true;
                        wallPushStartMs = 0;
                    }
                } else {
                    wallPushStartMs = 0;
                }
            } else {
                wallPushStartMs = 0;
                doorPushStartMs = 0;
            }
        } else {
            wallPushStartMs = 0;
            doorPushStartMs = 0;
            if (pedRigUnlocked && hasLadderWall && !r.climbingNow && !rawInteract &&
                stickMag > 0.35f && stickW.dot(ladderWallNorm) > 0.35f) {
                ladderProbeUntilMs = 0;
            }
            if (pedRigUnlocked && hasDoorBreachWall) {
                if (!r.openingDoor && !rawInteract && !doorKickBtn &&
                    stickMag > 0.35f && stickW.dot(doorWallNorm) > 0.35f) {
                    doorBreachUntilMs = 0;
                } else if (doorKickBtn || rawInteract ||
                           (stickMag > 0.35f && stickW.dot(doorWallNorm * -1.0f) > 0.45f)) {
                    doorBreachUntilMs = std::max(doorBreachUntilMs, now + 1600);
                }
            }
        }
    }

    const bool ladderProbeActive = (now < ladderProbeUntilMs);
    if (pedRigUnlocked && hasLadderWall && !ladderProbeActive && !r.climbingNow) {
        hasLadderWall = false;
        ladderCooldownUntilMs = now + 2000;
    }
    const bool doorBreachActive = (now < doorBreachUntilMs);
    if (pedRigUnlocked && hasDoorBreachWall && !doorBreachActive && !r.openingDoor) {
        hasDoorBreachWall = false;
        doorCooldownUntilMs = now + 2000;
    }

    const bool entInteracting = inv.call<H>(N::PED::_GET_ENTITY_PED_IS_INTERACTING_WITH, h).valid();
    r.gameInteracting = enteringVeh.valid() || itemIntTask || playerWeps.holdingToolProp ||
                        r.climbingNow || r.openingDoor || entInteracting || r.minigameActive;
    if (r.gameInteracting && !r.climbingNow && !r.openingDoor) interactSawGameTask = true;
    if (r.armed) interactSawGameTask = false;
    if (r.minigameActive) interactHoldUntilMs = std::max(interactHoldUntilMs, now + 1500);
    else if (rawInteract) interactHoldUntilMs = std::max(interactHoldUntilMs, now + 2400);
    else if (r.gameInteracting) interactHoldUntilMs = std::max(interactHoldUntilMs, now + (r.climbingNow ? 600 : 1200));

    if (pedRigUnlocked && interactSawGameTask && !r.gameInteracting && !rawInteract && now >= interactHoldUntilMs) {
        V pv = v(e.get_velocity());
        float hSpd = pv.ok() ? sqrtf(pv.x * pv.x + pv.y * pv.y) : 0.0f;
        if (hSpd > 0.25f || (!r.minigameActive && now >= interactHoldUntilMs + 1500)) {
            interactSawGameTask = false;
        }
    }

    // Do NOT cancel doorBreachUntilMs on Cross/A (input.a is GTA VI Sprint for shoulder-barging doors!)
    if (!interactSawGameTask && !r.gameInteracting && !rawInteract && !r.minigameActive &&
        !r.climbingNow && !doorBreachActive && frame.fov >= 36.0f && input.a != 0) {
        interactHoldUntilMs = 0;
        ladderProbeUntilMs = 0;
    }

    r.interactMask = (rawInteract ? 1u : 0u) |
                     (itemIntTask ? 2u : 0u) |
                     (playerWeps.holdingToolProp ? 4u : 0u) |
                     (entInteracting ? 8u : 0u) |
                     (interactSawGameTask ? 16u : 0u) |
                     (doorBreachActive ? 32u : 0u) |
                     (ladderProbeActive ? 64u : 0u) |
                     ((now < interactHoldUntilMs) ? 128u : 0u);
    r.interactMode = rawInteract || r.gameInteracting || ladderProbeActive || doorBreachActive ||
                     now < interactHoldUntilMs || (pedRigUnlocked && interactSawGameTask);

    if (rigEnabled && !onFoot.wasSwimming) {
        // Crouch belongs strictly to GTA VI armed mode (native Circle/B button!) — keep unarmed Mario 100% pure SM64!
        if (inGtaCrouch) {
            inGtaCrouch = false;
            inv.call<void>(N::TASK::TASK_SET_CROUCH_MOVEMENT, h, 0, true);
        }
        const bool enterCoverBtn = coverEdge;
        if (!inGtaCover && r.unarmed && enterCoverBtn && nearWallForCover &&
            (sim.mario.action & sim::ACT_FLAG_AIR) == 0) {
            inGtaCover = true;
            inGtaCrouch = false;
            lastGtaCoverMs = now;
            if (pedRigUnlocked) {
                inv.call<void>(N::TASK::TASK_SET_CROUCH_MOVEMENT, h, 0, true);
                inv.call<void>(N::TASK::TASK_PUT_PED_DIRECTLY_INTO_COVER, h, w(actual), -1,
                               false, 0.0f, false, false, 0, false, false);
            }
            v64::logf("rig cover ON (native GTA VI cover)");
        } else if (inGtaCover && r.unarmed) {
            if (((coverEdge || zEdge) && now > lastGtaCoverMs + 350) || input.a != 0) {
                inGtaCover = false;
                G::Task(inv).clear_ped_tasks_immediately(h, true, true);
                v64::logf("rig cover OFF");
            }
        }
    } else {
        if (inGtaCrouch) {
            inGtaCrouch = false;
            inv.call<void>(N::TASK::TASK_SET_CROUCH_MOVEMENT, h, 0, true);
        }
        if (inGtaCover) {
            inGtaCover = false;
            G::Task(inv).clear_ped_tasks_immediately(h, true, true);
        }
    }

    r.cinematicMode = !gameCamLive || r.minigameActive || isCutscene;
    r.wantUnifiedRig = rigEnabled && (r.wantFullRig || r.armed || r.l2NpcMode || r.interactMode ||
                                      inGtaCrouch || inGtaCover || r.cinematicMode || r.hidePlayerModel);
    return r;
}

bool RigModeState::tickUnifiedRig(
    const Inv& inv, G::World& world, H h, G::Entity& e, H vehUsing,
    V& actual, V& foot, V& lastSafe, double& accum,
    sim::Sm64Sim& sim, sim::SimFrame& frame, render::SceneRenderer& renderer,
    const InputPoller& input, PedVisualState& playerVis, PedWeaponTracker& playerWeps,
    CenteredCamera& cam, VoiceSwap& voice, PartnerDuo& partner,
    OnFootState& onFoot, const RigTriggerResult& trig,
    int serial, float baseOffset, bool isCutscene, bool isMaleNow, bool usePeach,
    float zn, float zf, double dtSec,
    float& sunDirX, float& sunDirY, float& dayFactor,
    ULONGLONG now, bool& outPublishFailed) {
    outPublishFailed = false;
    auto& cfg = v64::config();

    if (trig.wantUnifiedRig && !pedRigUnlocked) {
        pedRigUnlocked = true;
        onFoot.inCover = false;
        onFoot.cancelBowserGrab(inv);
        sim.hasPrevPose = false;
        if (!trig.cinematicMode && !trig.gameInteracting) {
            V pedStandPos = onFoot.wasSwimming
                                ? V{foot.x, foot.y, std::min(foot.z + 0.65f, frame.waterZ - 0.12f)}
                                : V{foot.x, foot.y, foot.z + baseOffset};
            float wantHeading = hasDoorBreachWall
                                    ? atan2f(doorWallNorm.x, -doorWallNorm.y)
                                    : (hasLadderWall
                                           ? atan2f(ladderWallNorm.x, -ladderWallNorm.y)
                                           : (onFoot.wasSwimming ? (sim.mario.faceAngle + kPi) : frame.rot.z));
            e.set_coords(w(pedStandPos));
            e.set_heading_rad(wantHeading);
            e.set_velocity({0, 0, 0});
            actual = pedStandPos;
        }
        e.set_has_gravity(true);
        e.set_frozen(false);
        playerVis.hide(inv, h, false, true);
        if (inGtaCrouch) inv.call<void>(N::TASK::TASK_SET_CROUCH_MOVEMENT, h, 1, true);
        if (inGtaCover) {
            inv.call<void>(N::TASK::TASK_PUT_PED_DIRECTLY_INTO_COVER, h, w(actual), -1,
                           false, 0.0f, false, false, 0, false, false);
        }
        // On land: NEVER call TASK_CLIMB_LADDER (teleports to distant ladder).
        // In water (dock ladders): allow TASK_CLIMB_LADDER with a strict 2.2m anti-teleport guard!
        if (trig.wantTryClimbTask && onFoot.wasSwimming && !trig.armed &&
            !VehicleState::findNearbyVehicle(inv, world, foot, h).valid()) {
            preClimbPos = actual;
            climbGuardUntilMs = now + 450;
            inv.call<void>(N::TASK::TASK_CLIMB_LADDER, h, 1.0f, false, false, 0.0f, false, H{});
            v64::logf("dock ladder climb requested (swim=1 z=%.2f)", actual.z);
        }
        v64::logf("rig mode ON: full=%d armed=%d l2=%d int=%d crouch=%d cover=%d cine=%d (scen=%d hint=%d zoom=%d)",
                  (int)trig.wantFullRig, (int)trig.armed, (int)trig.l2NpcMode, (int)trig.interactMode,
                  (int)inGtaCrouch, (int)inGtaCover, (int)trig.cinematicMode,
                  (int)trig.inScenario, (int)trig.hintCam, (int)trig.zoomMinigameCam);
    } else if (!trig.wantUnifiedRig && pedRigUnlocked) {
        armedAnim.reset();
        armedAnimLogged = false;
        pedRigUnlocked = false;
        inFullRig = false;
        inNpcLockOn = false;
        inGtaArmed = false;
        wasNpcTarget = false;
        sim.hasPrevPose = false;
        accum = 1.0 / 30.0;
        inv.call<void>(N::TASK::TASK_SET_CROUCH_MOVEMENT, h, 0, true);
        auto gRel = floorAt(world, actual + V{0, 0, 0.45f}, h);
        auto wzRel = queryWaterZ(inv, actual + V{0, 0, 1.2f});
        float relZ = gRel ? gRel->z : (wzRel ? (*wzRel - 0.45f) : (actual.z - baseOffset));
        if (wzRel && (!gRel || *wzRel > gRel->z + 0.65f)) {
            relZ = std::min(actual.z - 0.50f, *wzRel - 0.40f);
        }
        float relHead = e.heading_rad();
        foot = sim.prevFoot = lastSafe = {actual.x, actual.y, relZ};
        sim.origin = sim.pos = sim.prevOrigin = foot;
        onFoot.noGround = 0;
        onFoot.hasProbeCache = false;
        hasLadderWall = false;
        hasDoorBreachWall = false;
        doorBreachUntilMs = 0;
        playerVis.hide(inv, h, false, true);
        e.set_has_gravity(true);
        e.set_frozen(true);
        const float effOff = std::clamp(baseOffset + cfg.camBias.load(std::memory_order_relaxed),
                                        0.20f, 1.35f);
        const V relTarget = foot + V{0, 0, effOff};
        e.set_coords(w(relTarget));
        actual = relTarget;
        {
            std::lock_guard lock(sim.lock);
            if (sim.id >= 0) {
                sm64_set_mario_action(sim.id, sim::ACT_IDLE);
                sm64_set_mario_position(sim.id, 0, 0, 0);
                if (sim.setMarioFaceAngle && std::isfinite(relHead)) {
                    sim.setMarioFaceAngle(sim.id, relHead + kPi);
                }
            }
        }
        v64::logf("rig mode OFF -> SM64 z=%.2f", relZ);
    }

    if (!pedRigUnlocked) return false;

    if (climbGuardUntilMs > 0 && now < climbGuardUntilMs) {
        const float dx = actual.x - preClimbPos.x;
        const float dy = actual.y - preClimbPos.y;
        if (sqrtf(dx * dx + dy * dy) > 2.2f) {
            G::Task(inv).clear_ped_tasks_immediately(h, true, true);
            e.set_coords(w(preClimbPos));
            e.set_velocity({0, 0, 0});
            actual = preClimbPos;
            climbGuardUntilMs = 0;
            ladderProbeUntilMs = 0;
            hasLadderWall = false;
            ladderCooldownUntilMs = now + 2500;
            v64::logf("blocked distant ladder warp (>2.2m) -> snapped back cleanly");
        }
    } else if (climbGuardUntilMs > 0 && now >= climbGuardUntilMs) {
        climbGuardUntilMs = 0;
    }

    inFullRig = trig.wantFullRig;
    inNpcLockOn = trig.l2NpcMode;
    inGtaArmed = trig.armed;
    frame.run = serial;
    sim.ensureInstance(frame, actual);
    const bool skipHandProps = trig.phoneActive || (now < phoneHideUntilMs);
    playerVis.hide(inv, h, (trig.l2NpcMode && !trig.armed) || skipHandProps,
                   trig.hidePlayerModel != wasHidingForPhone, skipHandProps);
    playerWeps.syncAndHide(inv, h, /*trackBags=*/true, skipHandProps);

    if (trig.hidePlayerModel != wasHidingForPhone) {
        wasHidingForPhone = trig.hidePlayerModel;
        v64::logf("phone/FP hide player model %s (phone=%d fp=%d)",
                  trig.hidePlayerModel ? "ON" : "OFF", (int)trig.phoneActive, (int)trig.firstPerson);
    }

    if (((trig.l2NpcMode && !trig.armed) || trig.cinematicMode || trig.minigameActive || trig.hidePlayerModel) &&
        cam.active()) {
        cam.end(inv, false, 0);
    }

    const bool shootingNow = trig.armed && inv.call<bool>(N::PED::IS_PED_SHOOTING, h);
    if (!usePeach && !isCutscene && !trig.phoneActive && shootingNow && now > lastShootVoiceMs + 12000) {
        sim.audio.playCombatVoice((uint32_t)now);
        lastShootVoiceMs = now;
    }
    if (!usePeach && !isCutscene && !trig.phoneActive) {
        voice.update(inv, h, sim.audio, sim.hasPrevPose, now, false);
    }

    auto gRig = floorAt(world, actual + V{0, 0, 0.55f}, h);
    float mz = gRig ? gRig->z : (actual.z - baseOffset);

    bool isCrouchedNow = false;
    bool rigBuilt = false;
    rig::GtaPose gp{};
    bool hasPose = false;

    // Armed mode fast path: 2-bone queryPedCrouchHeights saves 16 natives/tick!
    if (trig.hidePlayerModel) {
        // Smartphone / first-person view: hide the player's own N64 mesh so Mario's head/nose/gloves
        // never occlude the phone screen, while keeping the Duo partner (Peach/Mario) visible!
        armedAnim.reset();
        armedAnimLogged = false;
        {
            std::lock_guard lock(sim.lock);
            sim.origin = sim.pos = foot;
            sim.hasPrevPose = false;
            sim.geo.numTrianglesUsed = 0;
            frame.triangles = 0;
            partner.appendPartnerMesh(inv, sim, frame, h, actual, vehUsing,
                                      isMaleNow, usePeach, false, now);
        }
        if (frame.seq % 30 == 0) updateSunFromClock(world, sunDirX, sunDirY, dayFactor);
        if (sim.geo.numTrianglesUsed > 0) {
            render::PoseOverride64 hideSh{};
            hideSh.hideShadow = true;
            if (!renderer.publish(sim, frame, zn, zf, 1.0f, sunDirX, sunDirY, dayFactor,
                                  &hideSh, UINT_MAX, partner.curPartnerStartVert, partner.curPartnerVertCount)) {
                outPublishFailed = true;
                return true;
            }
        } else {
            renderer.ready.store(false, std::memory_order_release);
        }
        if (cam.active()) cam.end(inv, false, 0);
        return true;
    }

    if (trig.armed && (sim.marioRig.ready || usePeach)) {
        float headZ = 0.0f, pelvisZ = 0.0f;
        if (queryPedCrouchHeights(inv, h, actual, poseCache, headZ, pelvisZ)) {
            isCrouchedNow = ((headZ - mz) < 1.38f || (pelvisZ - mz) < 0.72f);
        }
    } else if (sim.marioRig.ready || usePeach) {
        hasPose = queryGtaPoseForPed(inv, h, actual, poseCache, "rig", gp);
        if (hasPose) {
            mz = rig::MarioRig::resolveFootGround(gp, mz);
            isCrouchedNow = ((gp.b[rig::GB_HEAD].z - mz) < 1.38f || (gp.b[rig::GB_PELVIS].z - mz) < 0.72f);
        }
    }

    foot = sim.prevFoot = lastSafe = {actual.x, actual.y, mz};
    frame.ticks = 1;
    frame.seq++;
    frame.run = serial;
    frame.foot = foot;
    frame.result = foot;
    auto wz = queryWaterZ(inv, foot + V{0, 0, 1.2f});
    frame.hasWater = wz.has_value();
    frame.waterZ = wz.value_or(-100.0f);

    // Fill ground[0..8] = mz directly instead of 8 wasted floorAt raycasts in Rig mode!
    for (int i = 0; i < 9; ++i) frame.ground[i] = mz;

    const bool aimingNow = trig.armed && (trig.padAim || input.l2Btn != 0);
    const float wepObjScale = cfg.wepObjScale.load(std::memory_order_relaxed);

    if (trig.hidePlayerModel) {
        // Smartphone / first-person view: hide the player's own N64 mesh so Mario's head/nose/gloves
        // never occlude the phone screen, while keeping the Duo partner (Peach/Mario) visible!
        armedAnim.reset();
        armedAnimLogged = false;
        {
            std::lock_guard lock(sim.lock);
            sim.origin = sim.pos = foot;
            sim.hasPrevPose = false;
            sim.geo.numTrianglesUsed = 0;
            frame.triangles = 0;
            partner.appendPartnerMesh(inv, sim, frame, h, actual, vehUsing,
                                      isMaleNow, usePeach, false, now);
        }
        if (frame.seq % 30 == 0) updateSunFromClock(world, sunDirX, sunDirY, dayFactor);
        if (sim.geo.numTrianglesUsed > 0) {
            render::PoseOverride64 hideSh{};
            hideSh.hideShadow = true;
            if (!renderer.publish(sim, frame, zn, zf, 1.0f, sunDirX, sunDirY, dayFactor,
                                  &hideSh, UINT_MAX, partner.curPartnerStartVert, partner.curPartnerVertCount)) {
                outPublishFailed = true;
                return true;
            }
        } else {
            renderer.ready.store(false, std::memory_order_release);
        }
        if (cam.active()) cam.end(inv, false, 0);
        return true;
    }

    if (trig.armed && (sim.marioRig.ready || usePeach)) {
        bool isThr = false, isMel = false, isGun = true;
        auto wk = (trig.activeWep != 0u)
                      ? playerWeps.classifyWeapon(inv, trig.activeWep, trig.curGrp, false, &isThr, &isMel, &isGun)
                      : lastArmedWepKind;
        if (trig.activeWep != 0u) lastArmedWepKind = wk;
        V velW = v(e.get_velocity());
        if (!velW.ok()) velW = {0, 0, 0};
        float pedH = e.heading_rad();
        if (!std::isfinite(pedH)) pedH = frame.rot.z;
        V gpCamRot = v(inv.call<Vec>(N::CAMERA::GET_GAMEPLAY_CAM_ROT, 2));
        if (!gpCamRot.ok()) gpCamRot = frame.rot;
        if (fabsf(gpCamRot.z) > 6.4f || fabsf(gpCamRot.x) > 3.2f) gpCamRot = gpCamRot * 0.0174532925f;

        uint32_t outTris = 0;
        {
            std::lock_guard lock(sim.lock);
            sim.origin = sim.pos = foot;
            sim.hasPrevPose = false;
            if (rig::buildArmedPose(sim.marioRig, &sim.peachRom, armedAnim, wk, foot, pedH, velW,
                                    gpCamRot.z, gpCamRot.x, aimingNow, shootingNow, isCrouchedNow,
                                    inGtaCover, (float)dtSec,
                                    cfg.wepScale.load(std::memory_order_relaxed), wepObjScale,
                                    cfg.wepZ.load(std::memory_order_relaxed),
                                    cfg.wepFwd.load(std::memory_order_relaxed),
                                    cfg.wepLat.load(std::memory_order_relaxed),
                                    sim.origin, sim.curPos(), sim.curNorm(), sim.colors, sim.uv,
                                    kSm64Scale, outTris, &playerWeps.carried, usePeach)) {
                sim.geo.numTrianglesUsed = (uint16_t)outTris;
                frame.triangles = (int)outTris;
                rigBuilt = true;
                if (!armedAnimLogged || trig.activeWep != lastLoggedArmedWep) {
                    armedAnimLogged = true;
                    lastLoggedArmedWep = trig.activeWep;
                    v64::logf("%s armed anim ON: wep=0x%08x grp=0x%08x thr=%d mel=%d gun=%d kind=%d tris=%u",
                              usePeach ? "peach" : "mario", trig.activeWep, trig.curGrp,
                              (int)isThr, (int)isMel, (int)isGun, (int)wk, outTris);
                }
            }
        }
    } else {
        armedAnim.reset();
        armedAnimLogged = false;
        lastLoggedArmedWep = 0;
        if (hasPose) {
            const float sc = cfg.rigScale.load(std::memory_order_relaxed);
            std::lock_guard lock(sim.lock);
            sim.origin = sim.pos = foot;
            sim.hasPrevPose = false;
            rig::AttachFrame af{};
            uint32_t outTris = 0;
            if (sim.marioRig.buildPose(gp, &sim.peachRom, sim.origin, sc, false,
                                       trig.climbingNow, trig.climbingNow, 0, 0, 0, mz,
                                       sim.curPos(), sim.curNorm(), sim.colors, sim.uv, kSm64Scale,
                                       trig.climbingNow ? 1.32f : 1.12f,
                                       nullptr, nullptr, nullptr, &af, usePeach, &outTris)) {
                uint32_t triCursor = outTris;
                if (playerWeps.carried.any()) {
                    rig::emitCarriedWeapons(playerWeps.carried, af, sc, wepObjScale, true, true,
                                            sim.origin, sim.curPos(), sim.curNorm(), sim.colors, sim.uv,
                                            kSm64Scale, triCursor);
                }
                sim.geo.numTrianglesUsed = (uint16_t)std::min<uint32_t>(triCursor, rig::MAX_TRIS_CAP);
                frame.triangles = (int)sim.geo.numTrianglesUsed;
                rigBuilt = true;
            }
        }
    }

    if (!rigBuilt) {
        float pHead = e.heading_rad();
        if (!std::isfinite(pHead)) pHead = frame.rot.z;
        std::lock_guard lock(sim.lock);
        if (sim.id >= 0) {
            sim.savePrevPose();
            sim.origin = sim.pos = foot;
            if (sim.mario.action != sim::ACT_CUSTOM_POSE) {
                sm64_set_mario_action(sim.id, sim::ACT_CUSTOM_POSE);
            }
            sm64_set_mario_position(sim.id, 0, 0, 0);
            if (sim.setMarioFaceAngle) sim.setMarioFaceAngle(sim.id, pHead + kPi);
            if (sim.setMarioAnimation) sim.setMarioAnimation(sim.id, sim::MARIO_ANIM_IDLE_HEAD_CENTER);
            SM64MarioInputs zeroIn{};
            sm64_mario_tick(sim.id, &zeroIn, &sim.mario, &sim.geo);
            frame.triangles = (int)sim.geo.numTrianglesUsed;
            sim.finalizeSM64Mesh(frame, playerWeps.carried, wepObjScale, usePeach);
        }
    }

    {
        std::lock_guard lock(sim.lock);
        partner.appendPartnerMesh(inv, sim, frame, h, actual, vehUsing,
                                  isMaleNow, usePeach, trig.l2NpcMode && !trig.armed, now);
    }

    if (frame.seq % 30 == 0) updateSunFromClock(world, sunDirX, sunDirY, dayFactor);

    if (!renderer.publish(sim, frame, zn, zf, 1.0f, sunDirX, sunDirY, dayFactor,
                          nullptr, UINT_MAX, partner.curPartnerStartVert, partner.curPartnerVertCount)) {
        outPublishFailed = true;
        return true;
    }

    if ((trig.l2NpcMode && !trig.armed) || trig.cinematicMode || trig.minigameActive) {
        if (cam.active()) cam.end(inv, false, 0);
    } else {
        cam.update(inv, world, h, foot, (float)dtSec, aimingNow, isCrouchedNow,
                   trig.cineIdleActive, frame.fov, onFoot.bljGraceUntilMs, now);
    }

    if (frame.seq % 30 == 2) {
        v64::logf("rig tick=%d gpu=%u depth=%u shadow=%u armed=%d aim=%d cr=%d cov=%d mini=%d im=0x%x tris=%d fov=%.2f dist=%.2f",
                  frame.seq, renderer.draws.load(std::memory_order_relaxed),
                  renderer.depthDraws.load(std::memory_order_relaxed),
                  renderer.shadowDraws.load(std::memory_order_relaxed),
                  (int)trig.armed, (int)aimingNow, (int)isCrouchedNow, (int)inGtaCover,
                  (int)trig.minigameActive, trig.interactMask, frame.triangles, frame.fov, (foot - frame.eye).len());
    }
    return true;
}

} // namespace v64::game
