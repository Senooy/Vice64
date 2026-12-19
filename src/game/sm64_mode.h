#pragma once
#include "core/input.h"
#include "game/camera.h"
#include "game/combat.h"
#include "game/game_types.h"
#include "game/partner_duo.h"
#include "game/ped_visual.h"
#include "game/voice_swap.h"
#include "game/world_probe.h"
#include "render/scene_renderer.h"
#include "sim/sim_types.h"
#include "sim/sm64_sim.h"

namespace v64::game {

enum class GrabPhase : uint8_t { None = 0, Grabbing, Holding, Releasing };
enum class GrabKind  : uint8_t { Ped = 0, Vehicle, Object };

struct BowserGrabState {
    GrabPhase phase = GrabPhase::None;
    GrabKind kind = GrabKind::Ped;
    H target{};
    V startPos{};
    float orbitRadius = 1.35f;
    float liftHeight = 0.95f;
    float spinYaw = 0.0f;
    float prevSpinYaw = 0.0f;
    float angleVel = 0.0f;
    float stickPrevYaw = 0.0f;
    bool hasStickPrev = false;
    float prevCamYaw = 0.0f;
    bool hasPrevCamYaw = false;
    float spinAccumSound = 0.0f;
    int phaseTicks = 0;
    int idleTicks = 0;
    ULONGLONG grabStartMs = 0;
    ULONGLONG lastRagdollPulseMs = 0;
    bool heldMode = false;
    bool prevR2 = false;
    bool prevB = false;

    // Post-release velocity boost for reliable hyper-launch on Euphoria ragdolls & vehicles
    H launchedEnt{};
    V launchVel{};
    int launchBoostTicks = 0;

    bool active() const noexcept { return phase != GrabPhase::None; }
    void resetFields() {
        phase = GrabPhase::None;
        kind = GrabKind::Ped;
        target = {};
        startPos = {};
        orbitRadius = 1.35f;
        liftHeight = 0.95f;
        spinYaw = prevSpinYaw = angleVel = stickPrevYaw = prevCamYaw = spinAccumSound = 0.0f;
        hasStickPrev = hasPrevCamYaw = heldMode = prevR2 = prevB = false;
        phaseTicks = idleTicks = 0;
        grabStartMs = 0;
        lastRagdollPulseMs = 0;
        launchedEnt = {};
        launchVel = {};
        launchBoostTicks = 0;
    }
};

struct OnFootState {
    bool wasSwimming = false;
    bool hasSmoothWater = false;
    float smoothWaterZ = 0.0f;

    bool inCover = false;
    V coverNorm{};
    V coverWallPos{};

    BowserGrabState bowserGrab{};

    ULONGLONG bljGraceUntilMs = 0;
    float bljTurboVel = 0.0f;
    int bljTurboTick = 0;

    int noGround = 0;
    uint16_t playerMeshTris = 0;

    // 10x raycast reduction cache (idle reuse + 5-ray floor + staggered walls + surfing entity reuse)
    bool hasProbeCache = false;
    uint32_t idleVerifyTick = 0;
    uint32_t wallStaggerTick = 0;
    float cachedGround[9]{};
    V cachedWall[8]{};
    V cachedNorm[8]{};
    H lastFloorEntity{};

    void reset();
    void cancelBowserGrab(const Inv& inv);

    // Returns nullptr on success, or a stop reason string ("simulation", "publish", "freeze denied", "world changed").
    const char* tickSm64OnFoot(const Inv& inv, G::World& world, H h, G::Entity& e, H vehUsing,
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
                               ULONGLONG now);
};

} // namespace v64::game
