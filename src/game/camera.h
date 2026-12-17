#pragma once
#include "game/game_types.h"

namespace v64::game {

// Centered & pulled-back GTA VI follow camera: uses GTA VI's native gameplay cam rotation & FOV
// (100% native stick/mouse feel & aim-assist!), centers Mario/Peach farther back, and smoothly
// transitions to a clear over-the-shoulder aim view when holding L2.
struct CenteredCamera {
    G::Freecam lakituCam{};
    V lakituTarget{};
    float lakituDist = 5.6f;
    float camAimBlend = 0.0f;
    float camCrouchBlend = 0.0f;
    ULONGLONG lakituGraceUntilMs = 0;
    ULONGLONG lastCamKickMs = 0;

    bool active() const { return lakituCam.active(); }
    bool withinGrace(ULONGLONG now) const { return now < lakituGraceUntilMs; }

    void end(const Inv& inv, bool ease = false, int easeMs = 0);

    // Accepts pre-queried `cineIdleActive` to avoid duplicate IS_CINEMATIC_IDLE_CAM_RENDERING calls.
    void update(const Inv& inv, G::World& world, H h, V marioFoot, float dtSec,
                bool aiming, bool crouched, bool cineIdleActive, float currentFov,
                ULONGLONG bljGraceUntilMs, ULONGLONG now);

    void reset();
};

} // namespace v64::game
