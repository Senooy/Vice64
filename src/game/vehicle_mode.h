#pragma once
#include "core/input.h"
#include "game/camera.h"
#include "game/game_types.h"
#include "game/partner_duo.h"
#include "game/ped_visual.h"
#include "game/voice_swap.h"
#include "render/scene_renderer.h"
#include "sim/sim_types.h"
#include "sim/sm64_sim.h"

namespace v64::game {

struct RigModeState;
struct OnFootState;

// Vehicle driving state (cars, bikes, boats, helis) with cached vehicle model type per curVeh.
struct VehicleState {
    bool inVeh = false;
    bool wasVehAir = false;
    H curVeh{};

    H cachedModelVeh{};
    uint64_t cachedModelHash = 0;
    bool cachedIsBike = false;
    bool cachedIsBoat = false;

    V hopStartPos{};
    V lastVehPos{};
    V prevVehPos{};
    V lastVehRight{1, 0, 0};
    V lastVehFwd{0, 1, 0};
    V lastVehVel{};
    bool hasPrevVehPos = false;
    float lastVehSpeed = 0.0f;
    float steerSmooth = 0.0f;

    ULONGLONG hopStartMs = 0;
    ULONGLONG vehEnterMs = 0;
    ULONGLONG vehExitCooldownUntil = 0;
    ULONGLONG lastVehAirVoiceMs = 0;
    ULONGLONG lastHornVoiceMs = 0;

    void reset();
    void cacheVehicleType(const Inv& inv, H vehH);

    static H findNearbyVehicle(const Inv& inv, G::World& world, V pos, H ped);
    static void computeVehicleBasis(V rotRad, float steerLean,
                                    V& outRight, V& outFwd, V& outUp, float extraPitch = 0.0f);

    // Returns true if player remains seated in vehicle (frame fully handled and published, or publish failed -> outPublishFailed=true).
    // Returns false if player cleanly exited on this tick (sets outCleanExit = true).
    bool tickVehicleSeated(const Inv& inv, H h, G::Entity& e, H& vehUsing, V actual,
                           sim::Sm64Sim& sim, sim::SimFrame& frame, render::SceneRenderer& renderer,
                           const InputPoller& input, PedVisualState& playerVis, PedWeaponTracker& playerWeps,
                           CenteredCamera& cam, VoiceSwap& voice, PartnerDuo& partner,
                           RigModeState& rigMode, OnFootState& onFoot,
                           bool& hidden, int serial, bool focus, bool isCutscene,
                           bool isMaleNow, bool usePeach, bool rawEnterEdge,
                           float zn, float zf, double dtSec,
                           float sunDirX, float sunDirY, float dayFactor,
                           V& foot, V& lastSafe, double& accum, ULONGLONG now,
                           bool& outCleanExit, bool& outPublishFailed);

    void handleVehicleExit(const Inv& inv, G::World& world, H h, G::Entity& e, V& actual,
                           sim::Sm64Sim& sim, const sim::SimFrame& frame,
                           PedVisualState& playerVis, OnFootState& onFoot,
                           float baseOffset, bool isCutscene, bool usePeach, bool cleanVehExit,
                           V& foot, V& lastSafe, double& accum, ULONGLONG now);
};

} // namespace v64::game
