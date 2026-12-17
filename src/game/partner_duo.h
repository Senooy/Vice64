#pragma once
#include "game/game_types.h"
#include "game/ped_visual.h"
#include "sim/sim_types.h"
#include "sim/sm64_sim.h"

namespace v64::game {

// Simultaneous Duo Protagonist Rendering (Mario + Original 1996 N64 Princess Peach together in 1 draw call).
struct PartnerDuo {
    H partnerPed{};
    bool cachedIsMale = false;
    uint64_t cachedModelHash = 0;

    H cachedVeh{};
    bool cachedVehIsBike = false;
    bool cachedVehIsBoat = false;

    PedPoseCache poseCache{};
    PedVisualState visual{};
    PedWeaponTracker weapons{};

    ULONGLONG lastScanMs = 0;
    uint64_t learnedMaleModel = 0;
    uint64_t learnedFemaleModel = 0;

    UINT curPartnerStartVert = 0;
    UINT curPartnerVertCount = 0;

    void learnPlayerModel(bool isMale, uint64_t modelHash);

    H findPartnerPed(const Inv& inv, H playerPed, V actual, H vehUsing,
                     bool playerIsMale, ULONGLONG now);

    // Appends the partner protagonist directly into sim's vertex buffer (caller holds sim.lock!).
    bool appendPartnerMesh(const Inv& inv, sim::Sm64Sim& sim, sim::SimFrame& frame,
                           H playerPed, V actual, H vehUsing, bool playerIsMale,
                           bool playerUsePeach, bool allowTargetVis, ULONGLONG now);

    void releasePartner(const Inv& inv, H playerPed, bool skipShowIfPlayer = true);
    void reset(const Inv& inv, H playerPed);
};

} // namespace v64::game
