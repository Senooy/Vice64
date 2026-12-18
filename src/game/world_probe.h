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

} // namespace v64::game
