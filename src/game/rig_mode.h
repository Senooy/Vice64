#pragma once
#include "core/input.h"
#include "game/camera.h"
#include "game/game_types.h"
#include "game/partner_duo.h"
#include "game/ped_visual.h"
#include "game/vehicle_mode.h"
#include "game/voice_swap.h"
#include "game/world_probe.h"
#include "render/scene_renderer.h"
#include "sim/sim_types.h"
#include "sim/sm64_sim.h"

namespace v64::game {

struct OnFootState;

struct L1WeaponResult {
    uint32_t activeWep = 0;
    uint32_t curGrp = GROUP_UNARMED_HASH;
    bool armed = false;
    bool unarmed = true;
};

struct RigTriggerResult {
    uint32_t activeWep = 0;
    uint32_t curGrp = GROUP_UNARMED_HASH;
    bool wantFullRig = false;
    bool armed = false;
    bool unarmed = true;
    bool l2NpcMode = false;
    bool interactMode = false;
    bool cinematicMode = false;
    bool minigameActive = false;
    bool climbingNow = false;
    bool openingDoor = false;
    bool padAim = false;
    bool cineIdleActive = false;
    bool wantTryClimbTask = false;
    bool wantUnifiedRig = false;
    bool gameInteracting = false;
    bool inScenario = false;
    bool hintCam = false;
    bool zoomMinigameCam = false;
    bool phoneActive = false;
    bool firstPerson = false;
    bool hidePlayerModel = false;
    uint32_t interactMask = 0;
};

struct RigModeState {
    bool inFullRig = false;
    bool inNpcLockOn = false;
    bool wasNpcTarget = false;
    bool inGtaCrouch = false;
    bool inGtaCover = false;
    bool inGtaArmed = false;
    bool pedRigUnlocked = false;

    ULONGLONG lastGtaCoverMs = 0;
    ULONGLONG lastGtaCrouchMs = 0;
    ULONGLONG lastArmedMs = 0;
    ULONGLONG lastL2NpcMs = 0;
    ULONGLONG interactHoldUntilMs = 0;
    ULONGLONG lastShootVoiceMs = 0;
    ULONGLONG wallPushStartMs = 0;
    ULONGLONG ladderProbeUntilMs = 0;
    ULONGLONG ladderCooldownUntilMs = 0;
    ULONGLONG doorBreachUntilMs = 0;
    ULONGLONG doorCooldownUntilMs = 0;
    ULONGLONG doorPushStartMs = 0;
    ULONGLONG climbGuardUntilMs = 0;
    V preClimbPos{};

    bool interactSawGameTask = false;
    bool hasLadderWall = false;
    bool hasDoorBreachWall = false;
    bool wasClimbingLadder = false;
    bool wasOpeningDoor = false;
    bool wasHidingForPhone = false;
    ULONGLONG phoneHideUntilMs = 0;
    V ladderWallNorm{0, 1, 0};
    V doorWallNorm{0, 1, 0};

    bool prevL1Down = false;
    ULONGLONG l1PressMs = 0;
    ULONGLONG l1ForceUnarmedUntilMs = 0;
    ULONGLONG lastInstantEquipMs = 0;
    uint32_t lastDrawnWep = 0;
    uint32_t holsteredSelWep = 0;
    rig::WepKind lastArmedWepKind = rig::WK_PISTOL;

    rig::ArmedAnimState armedAnim{};
    bool armedAnimLogged = false;
    uint32_t lastLoggedArmedWep = 0;

    PedPoseCache poseCache{};

    void reset();

    L1WeaponResult tickL1QuickSwitch(const Inv& inv, H h, PedWeaponTracker& weps,
                                     const InputPoller& input, bool focus, bool isCutscene,
                                     bool inWaterDeep, ULONGLONG now);

    RigTriggerResult evaluateRigTriggers(const Inv& inv, G::World& world, H h, G::Entity& e,
                                         H enteringVeh, V actual, V foot,
                                         const sim::Sm64Sim& sim, const sim::SimFrame& frame,
                                         const InputPoller& input, PedWeaponTracker& playerWeps,
                                         DoorTracker& doors, const VehicleState& veh,
                                         const OnFootState& onFoot,
                                         bool hidden, bool focus, bool isCutscene, bool gameCamLive,
                                         bool coverEdge, bool zEdge, ULONGLONG now);

    // Handles Unified Rig enter/exit transitions and executes the Rig/Armed frame when active.
    // Returns true if the frame was handled by Unified Rig (caller should return; check outPublishFailed).
    bool tickUnifiedRig(const Inv& inv, G::World& world, H h, G::Entity& e, H vehUsing,
                        V& actual, V& foot, V& lastSafe, double& accum,
                        sim::Sm64Sim& sim, sim::SimFrame& frame, render::SceneRenderer& renderer,
                        const InputPoller& input, PedVisualState& playerVis, PedWeaponTracker& playerWeps,
                        CenteredCamera& cam, VoiceSwap& voice, PartnerDuo& partner,
                        OnFootState& onFoot, const RigTriggerResult& trig,
                        int serial, float baseOffset, bool isCutscene, bool isMaleNow, bool usePeach,
                        float zn, float zf, double dtSec,
                        float& sunDirX, float& sunDirY, float& dayFactor,
                        ULONGLONG now, bool& outPublishFailed);
};

} // namespace v64::game
