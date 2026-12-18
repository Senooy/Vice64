#pragma once
#include <optional>

#include "game/game_types.h"

namespace v64::game {

struct FloorHit {
    float z = 0.0f;
    H entity{};
};

bool inGame(HWND win);

std::optional<FloorHit> floorAtMask(G::World& world, V from, H ped, int mask);
std::optional<FloorHit> floorAt(G::World& world, V from, H ped);
std::optional<float> queryWaterZ(const Inv& inv, V probePos);

void updateSunFromClock(G::World& world, float& sunDirX, float& sunDirY, float& dayFactor);

enum class DoorState : uint8_t {
    NotDoor = 0,
    Unlocked,   // Normal unlocked door: SM64 swings it open smoothly
    Breachable, // Breachable / stuck / barred door: hand off to native GTA VI Rig so player can breach/kick it
    Locked,     // Locked door: keep SM64 collision unless player tries to breach/interact with it
};

struct DoorTracker {
    struct PushedDoor {
        uint64_t door = 0;
        V pos{};
        ULONGLONG lastSeenMs = 0;
    };

    PushedDoor doors[4]{};

    bool isAnyDoorEntity(const Inv& inv, H hitEnt) const;
    DoorState classifyDoor(const Inv& inv, H hitEnt, uint64_t& outDoorH) const;
    bool tryPushUnlockedDoor(const Inv& inv, H hitEnt, V hitPos, V foot, bool allowOpen, ULONGLONG now);
    void releasePassedDoors(const Inv& inv, V foot, ULONGLONG now);
    void reset(const Inv& inv);
};

void ensurePedBoneCache(const Inv& inv, H h, PedPoseCache& cache);

bool queryGtaPoseForPed(const Inv& inv, H h, V pedCoords, PedPoseCache& cache,
                        const char* tag, rig::GtaPose& out);

// 2-bone fast path for Armed mode: queries ONLY GB_HEAD & GB_PELVIS (saves 16 natives/tick!).
bool queryPedCrouchHeights(const Inv& inv, H h, V pedCoords, PedPoseCache& cache,
                           float& outHeadZ, float& outPelvisZ);

// Binary-verified GTA VI 1.0.2.1 phone & first-person camera detection:
// - MOBILE::_IS_PED_MOBILE_PHONE_ACTIVE(H) -> bool
// - PED::IS_PED_RUNNING_MOBILE_PHONE_TASK(H, bool) -> bool
// - MOBILE::_GET_MOBILE_PHONE_STATE_FOR_PED(H) -> int32_t (-1/0 = inactive, >0 = active)
inline bool queryPhoneActive(const Inv& inv, H h) {
    if (!h.valid()) return false;
    return inv.call<bool>(N::MOBILE::_IS_PED_MOBILE_PHONE_ACTIVE, h) ||
           inv.call<bool>(N::PED::IS_PED_RUNNING_MOBILE_PHONE_TASK, h, false) ||
           (inv.call<int32_t>(N::MOBILE::_GET_MOBILE_PHONE_STATE_FOR_PED, h) > 0);
}

// True in genuine first-person camera mode OR when a close-up/phone camera sits inside Mario's head.
inline bool queryFirstPersonActive(const Inv& inv, V camEye, V pedCoords) {
    if (inv.call<bool>(N::CAMERA::_IS_IN_FULL_FIRST_PERSON_MODE) ||
        inv.call<bool>(N::CAMERA::IS_FIRST_PERSON_CAMERA_ACTIVE, true, true, true)) {
        return true;
    }
    const V approxHead = pedCoords + V{0.0f, 0.0f, 0.62f};
    return camEye.ok() && pedCoords.ok() && (camEye - approxHead).len() < 0.58f;
}

} // namespace v64::game
