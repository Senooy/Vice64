#pragma once
#include <cstdio>
#include <string>

#include "core/input.h"
#include "core/overlay.h"
#include "core/updater.h"
#include "game/camera.h"
#include "game/combat.h"
#include "game/game_types.h"
#include "game/partner_duo.h"
#include "game/ped_visual.h"
#include "game/rig_mode.h"
#include "game/sm64_mode.h"
#include "game/vehicle_mode.h"
#include "game/voice_swap.h"
#include "game/world_probe.h"
#include "render/d3d12_hook.h"
#include "render/scene_renderer.h"
#include "sim/sim_types.h"
#include "sim/sm64_sim.h"

namespace v64::game {

// Top-level Vice64 runtime owning all modular subsystems cleanly with zero state leaks across F3 cycles.
struct Vice64Runtime {
    vise::Host host{nullptr};
    vise_handle_t tickHandle{};
    std::wstring dataDir;
    std::wstring asiPath;
    FILE* logFile = nullptr;

    sim::Sm64Sim sim;
    render::SceneRenderer renderer;
    render::D3D12Hook d3dHook;
    InputPoller input;
    ControlsOverlay overlay;
    AutoUpdater updater;
    DoorTracker doors;
    PedVisualState playerVis;
    PedWeaponTracker playerWeps;
    CenteredCamera cam;
    CombatSystem combat;
    VoiceSwap voice;
    PartnerDuo partner;
    VehicleState veh;
    RigModeState rigMode;
    OnFootState onFoot;

    sim::SimFrame frame{};
    bool active = false;
    bool hidden = false;
    bool userStoppedAuto = false;
    bool heldToggle = false;
    bool heldHelpToggle = false;
    ULONGLONG nextIdlePollMs = 0;

    int serial = 0;
    int oldGameTimer = -1;
    ULONGLONG sentMs = 0;
    ULONGLONG graceMs = 0;
    double prevSec = 0.0;
    double accum = 0.0;
    V foot{};
    V lastSafe{};
    H player{};
    float baseOffset = 0.95f;
    float sunDirX = 0.45f;
    float sunDirY = 0.35f;
    float dayFactor = 1.0f;

    // Cached player identity per ped handle (eliminates per-tick IS_PED_MALE & model_hash natives!)
    H cachedIdentityPed{};
    bool playerIsMale = true;
    uint64_t playerModelHash = 0;
    bool curUsePeach = false;
    bool hasCharInit = false;

    bool prevEnterBtn = false;
    bool prevCoverBtn = false;
    bool prevCamResetBtn = false;
    bool prevCrouchBtn = false;
    bool prevZBtn = false;

    static std::wstring resolveSelfAsiPath();
    static std::wstring resolvePluginDataDir();

    void refreshPlayerIdentity(const Inv& inv, H h);
    bool startSession(const Inv& inv, G::World& world, H h, G::Entity& e, H vehUsing, V actual,
                      bool isCutscene, bool gameCamLive, bool edge, bool autoWant, ULONGLONG now);
    void stop(const Inv& inv, const char* why);
    void onTick(double dt);
};

} // namespace v64::game
