#include "game/world_probe.h"

#include <algorithm>
#include <cmath>

#include "core/log.h"

namespace v64::game {

bool inGame(HWND win) {
    DWORD owner = 0;
    GetWindowThreadProcessId(win, &owner);
    return owner == GetCurrentProcessId() && IsWindowVisible(win) && !IsIconic(win);
}

std::optional<FloorHit> floorAtMask(G::World& world, V from, H ped, int mask) {
    auto r = world.raycast(w(from), w(from - V{0, 0, 140}), mask, ped, 4);
    if (r && r->hit && std::isfinite(r->coords.z) && r->normal.z > 0.25f) {
        return FloorHit{r->coords.z, r->entity};
    }
    auto z = world.get_ground_z(w(from));
    if (z && std::isfinite(*z) && *z <= from.z + 0.1f && *z > from.z - 140.0f) {
        return FloorHit{*z, H{}};
    }
    return {};
}

std::optional<FloorHit> floorAt(G::World& world, V from, H ped) {
    return floorAtMask(world, from, ped, FLOOR_MASK);
}

std::optional<float> queryWaterZ(const Inv& inv, V probePos) {
    G::Water water(inv);
    auto wh = water.get_water_height(w(probePos));
    if (!wh) {
        float outH = 0.0f;
        int32_t res = inv.call<int32_t>(N::WATER::TEST_VERTICAL_PROBE_AGAINST_ALL_WATER,
                                        w(probePos + V{0, 0, 0.4f}), 0, &outH);
        if (res != 0 && std::isfinite(outH)) wh = outH;
    }
    if (wh && std::isfinite(*wh) && *wh > probePos.z - 3.5f && *wh < probePos.z + 22.0f) {
        return wh;
    }
    return {};
}

void updateSunFromClock(G::World& world, float& sunDirX, float& sunDirY, float& dayFactor) {
    auto clk = world.clock_time();
    float hour = (float)clk.hours + (float)clk.minutes / 60.0f;
    if (hour >= 6.0f && hour <= 19.5f) {
        float t = (hour - 6.0f) / 13.5f;
        float ang = t * kPi;
        sunDirX = -cosf(ang);
        sunDirY = 0.35f + 0.25f * sinf(ang);
        dayFactor = std::clamp(sinf(ang) * 1.4f, 0.25f, 1.0f);
    } else {
        sunDirX = 0.0f;
        sunDirY = 0.0f;
        dayFactor = 0.0f;
    }
}

bool DoorTracker::isAnyDoorEntity(const Inv& inv, H hitEnt) const {
    // 100% null-safe ECS CDoor component check (never calls _GET_DOOR_FROM_ENTITY on non-doors!)
    return hitEnt.valid() &&
           inv.call<bool>(N::ENTITY::IS_ENTITY_AN_OBJECT, hitEnt) &&
           inv.call<bool>(N::OBJECT::_IS_PROP_A_DOOR, hitEnt);
}

DoorState DoorTracker::classifyDoor(const Inv& inv, H hitEnt, uint64_t& outDoorH) const {
    outDoorH = 0ull;
    // CRITICAL: GTA VI 1.0.2.1 OBJECT::_GET_DOOR_FROM_ENTITY crashes (null-deref at +0x22)
    // and leaks global native mutex 0x14AAD44E0 if called on non-door dynamic CObjects,
    // and pollutes DoorSystem with non-door map props. ALWAYS guard with _IS_PROP_A_DOOR first!
    if (!isAnyDoorEntity(inv, hitEnt)) return DoorState::NotDoor;
    const uint64_t doorH = inv.call<uint64_t>(N::OBJECT::_GET_DOOR_FROM_ENTITY, hitEnt);
    outDoorH = doorH;
    if (doorH == 0ull) return DoorState::Locked;
    if (inv.call<bool>(N::OBJECT::_IS_BREACHABLE_DOOR, doorH) ||
        inv.call<bool>(N::OBJECT::_IS_STUCK_DOOR, doorH) ||
        inv.call<bool>(N::OBJECT::_IS_BARRED_DOOR, doorH)) {
        return DoorState::Breachable;
    }
    if (inv.call<bool>(N::OBJECT::_IS_LOCKED_DOOR, doorH)) return DoorState::Locked;
    return DoorState::Unlocked;
}

bool DoorTracker::tryPushUnlockedDoor(const Inv& inv, H hitEnt, V hitPos, V foot, bool allowOpen, ULONGLONG now) {
    uint64_t doorH = 0ull;
    if (classifyDoor(inv, hitEnt, doorH) != DoorState::Unlocked || doorH == 0ull) return false;
    if (allowOpen) {
        int slot = -1;
        int oldest = 0;
        for (int k = 0; k < 4; ++k) {
            if (doors[k].door == doorH) {
                slot = k;
                break;
            }
            if (doors[k].door == 0ull && slot < 0) slot = k;
            if (doors[k].lastSeenMs < doors[oldest].lastSeenMs) oldest = k;
        }
        bool isNew = (slot < 0 || doors[slot].door != doorH);
        if (slot < 0) slot = oldest;
        if (isNew) {
            // Apply a natural physics swing away from Mario (hold=false) instead of _SET_DOOR_RATIO / _SET_DOOR_OPEN_RATIO(0)
            // which set [door+0x100]=2 (script-pinned shut!) and trapped the native GTA VI ped inside buildings!
            inv.call<void>(N::OBJECT::_START_DOOR_SWING_AWAY_FROM_POSITION, doorH, 1.0f, false, w(foot));
            doors[slot] = {doorH, hitPos.ok() ? hitPos : foot, now};
            v64::logf("SM64 door pushed open: door=0x%llx", (unsigned long long)doorH);
        } else {
            doors[slot].lastSeenMs = now;
        }
    }
    return true;
}

void DoorTracker::releasePassedDoors(const Inv& /*inv*/, V foot, ULONGLONG now) {
    for (int k = 0; k < 4; ++k) {
        if (doors[k].door != 0ull) {
            float dd = (foot - doors[k].pos).len();
            if (dd > 2.2f || now > doors[k].lastSeenMs + 2200) {
                // Never call _SET_DOOR_OPEN_RATIO(0.0f) — let hinge physics close it naturally so it stays pushable!
                doors[k] = {};
            }
        }
    }
}

void DoorTracker::reset(const Inv& /*inv*/) {
    for (auto& d : doors) {
        d = {};
    }
}

void ensurePedBoneCache(const Inv& inv, H h, PedPoseCache& cache) {
    if (G::handles_equal(h, cache.cachedPed)) return;
    cache.cachedPed = h;
    cache.logged = false;
    cache.headAxis = 0;
    for (int i = 0; i < rig::GB_COUNT; ++i) {
        int32_t idx = inv.call<int32_t>(N::PED::GET_PED_BONE_INDEX, h, rig::GTA_BONE_TAGS[i]);
        if (idx < 0) {
            idx = inv.call<int32_t>(N::ENTITY::GET_ENTITY_BONE_INDEX_BY_NAME, h, kGtaBoneNameHashes[i]);
        }
        cache.boneIdx[i] = idx;
    }
}

static V querySingleBone(const Inv& inv, H h, const PedPoseCache& cache, int boneSlot) {
    if (cache.boneIdx[boneSlot] >= 0) {
        return v(inv.call<Vec>(N::ENTITY::GET_WORLD_POSITION_OF_ENTITY_BONE, h, cache.boneIdx[boneSlot]));
    }
    return v(inv.call<Vec>(N::PED::GET_PED_BONE_COORDS, h, rig::GTA_BONE_TAGS[boneSlot], Vec{0, 0, 0}));
}

bool queryGtaPoseForPed(const Inv& inv, H h, V pedCoords, PedPoseCache& cache,
                        const char* tag, rig::GtaPose& out) {
    out = {};
    ensurePedBoneCache(inv, h, cache);

    int good = 0;
    for (int i = 0; i < rig::GB_COUNT; ++i) {
        V p = querySingleBone(inv, h, cache, i);
        if (p.ok() && (p - pedCoords).len() < 2.6f &&
            (fabsf(p.x) > 1e-3f || fabsf(p.y) > 1e-3f || fabsf(p.z) > 1e-3f)) {
            out.b[i] = p;
            ++good;
        }
    }

    // Verify core skeleton bones resolved and are distinct from pelvis
    const V pel = out.b[rig::GB_PELVIS];
    const bool coreOk = (good >= 14) && pel.ok() &&
                        (out.b[rig::GB_HEAD] - pel).len() > 0.20f &&
                        (out.b[rig::GB_R_SH] - out.b[rig::GB_L_SH]).len() > 0.12f &&
                        (out.b[rig::GB_L_HD] - pel).len() > 0.08f &&
                        (out.b[rig::GB_R_HD] - pel).len() > 0.08f;

    if (coreOk) {
        const V shR = vNorm(out.b[rig::GB_R_SH] - out.b[rig::GB_L_SH], {1, 0, 0});
        const V spU = vNorm(out.b[rig::GB_SPINE3] - pel, {0, 0, 1});
        const V tFwd = vNorm(vCross(spU, shR), {0, 1, 0});

        if (cache.headAxis == 1) {
            V hOffY = v(inv.call<Vec>(N::PED::GET_PED_BONE_COORDS, h,
                                      rig::GTA_BONE_TAGS[rig::GB_HEAD], Vec{0.0f, 0.20f, 0.0f})) -
                      out.b[rig::GB_HEAD];
            if (hOffY.ok() && hOffY.len() > 0.08f && hOffY.dot(tFwd) > 0.06f) {
                out.headFwd = hOffY;
                out.hasHeadFwd = true;
            }
        } else if (cache.headAxis == 2) {
            V hOffZ = v(inv.call<Vec>(N::PED::GET_PED_BONE_COORDS, h,
                                      rig::GTA_BONE_TAGS[rig::GB_HEAD], Vec{0.0f, 0.0f, 0.20f})) -
                      out.b[rig::GB_HEAD];
            if (hOffZ.ok() && hOffZ.len() > 0.08f && hOffZ.dot(tFwd) > 0.06f) {
                out.headFwd = hOffZ;
                out.hasHeadFwd = true;
            }
        } else {
            // Learn which local head bone axis (+Y or +Z) points forward on this ped once!
            V hOffY = v(inv.call<Vec>(N::PED::GET_PED_BONE_COORDS, h,
                                      rig::GTA_BONE_TAGS[rig::GB_HEAD], Vec{0.0f, 0.20f, 0.0f})) -
                      out.b[rig::GB_HEAD];
            if (hOffY.ok() && hOffY.len() > 0.08f && hOffY.dot(tFwd) > 0.06f) {
                cache.headAxis = 1;
                out.headFwd = hOffY;
                out.hasHeadFwd = true;
            } else {
                V hOffZ = v(inv.call<Vec>(N::PED::GET_PED_BONE_COORDS, h,
                                          rig::GTA_BONE_TAGS[rig::GB_HEAD], Vec{0.0f, 0.0f, 0.20f})) -
                          out.b[rig::GB_HEAD];
                if (hOffZ.ok() && hOffZ.len() > 0.08f && hOffZ.dot(tFwd) > 0.06f) {
                    cache.headAxis = 2;
                    out.headFwd = hOffZ;
                    out.hasHeadFwd = true;
                }
            }
        }
    }

    out.valid = coreOk;
    if (!cache.logged) {
        cache.logged = true;
        v64::logf("%s bones: good=%d/16 core=%d headH=%.2f shW=%.2f pelIdx=%d hdIdx=%d lHdIdx=%d rHdIdx=%d headAx=%d",
                  tag, good, (int)coreOk,
                  (out.b[rig::GB_HEAD] - pel).len(),
                  (out.b[rig::GB_R_SH] - out.b[rig::GB_L_SH]).len(),
                  cache.boneIdx[rig::GB_PELVIS], cache.boneIdx[rig::GB_HEAD],
                  cache.boneIdx[rig::GB_L_HD], cache.boneIdx[rig::GB_R_HD],
                  (int)cache.headAxis);
    }
    return coreOk;
}

bool queryPedCrouchHeights(const Inv& inv, H h, V pedCoords, PedPoseCache& cache,
                           float& outHeadZ, float& outPelvisZ) {
    ensurePedBoneCache(inv, h, cache);
    const V pel = querySingleBone(inv, h, cache, rig::GB_PELVIS);
    const V head = querySingleBone(inv, h, cache, rig::GB_HEAD);
    const bool pelOk = pel.ok() && (pel - pedCoords).len() < 2.6f &&
                       (fabsf(pel.x) > 1e-3f || fabsf(pel.y) > 1e-3f || fabsf(pel.z) > 1e-3f);
    const bool headOk = head.ok() && (head - pedCoords).len() < 2.6f &&
                        (fabsf(head.x) > 1e-3f || fabsf(head.y) > 1e-3f || fabsf(head.z) > 1e-3f);
    if (!pelOk || !headOk || (head - pel).len() <= 0.20f) return false;
    outHeadZ = head.z;
    outPelvisZ = pel.z;
    return true;
}

} // namespace v64::game
