#include "game/camera.h"

#include <algorithm>
#include <cmath>

#include "core/config.h"
#include "core/log.h"
#include "game/world_probe.h"

namespace v64::game {

void CenteredCamera::end(const Inv& inv, bool ease, int easeMs) {
    (void)inv;
    if (lakituCam.active()) {
        lakituCam.end(ease, easeMs);
        lakituGraceUntilMs = GetTickCount64() + (ULONGLONG)(ease ? easeMs + 500 : 250);
        v64::logf("centered cam OFF (ease=%d)", easeMs);
    }
    camAimBlend = 0.0f;
    camCrouchBlend = 0.0f;
}

void CenteredCamera::update(const Inv& inv, G::World& world, H h, V marioFoot, float dtSec,
                            bool aiming, bool crouched, bool cineIdleActive, float currentFov,
                            ULONGLONG bljGraceUntilMs, ULONGLONG now) {
    auto& cfg = v64::config();
    if (cfg.camMode.load(std::memory_order_relaxed) != 0) {
        end(inv, true, 180);
        return;
    }

    // Keep GTA VI's AFK Idle Camera timer reset (and exit Idle Cam if already active at F3 startup!)
    // using an imperceptible 1-frame look pulse — NEVER call _TRIGGER_CINEMATIC_CAM_EXIT (it starts cinematic cam!).
    if (cineIdleActive || (now > lastCamKickMs + 6000 && !aiming)) {
        inv.call<bool>(N::PAD::SET_CONTROL_VALUE_NEXT_FRAME, 0, INPUT_LOOK_LR_HASH, 0.002f);
        if (cineIdleActive && now > lastCamKickMs + 500) {
            if (lakituCam.active()) {
                G::Camera c(inv);
                c.set_active(lakituCam.handle(), true);
                c.render_script_cams(true, false, 0);
            }
            v64::logf("idle cam dismissed via look pulse (fov=%.2f)", currentFov);
        }
        lastCamKickMs = now;
    }

    const float dt = std::clamp(dtSec, 0.001f, 0.05f);
    const float expK = 1.0f - expf(-dt * 12.0f);
    camAimBlend += ((aiming ? 1.0f : 0.0f) - camAimBlend) * expK;
    camCrouchBlend += ((crouched ? 1.0f : 0.0f) - camCrouchBlend) * (1.0f - expf(-dt * 10.0f));

    V gpRot = v(inv.call<Vec>(N::CAMERA::GET_GAMEPLAY_CAM_ROT, 2));
    float gpFov = inv.call<float>(N::CAMERA::GET_GAMEPLAY_CAM_FOV);
    if (!gpRot.ok()) gpRot = v(inv.call<Vec>(N::CAMERA::GET_FINAL_RENDERED_CAM_ROT, 2));
    if (!gpRot.ok()) return;
    if (fabsf(gpRot.z) > 6.4f || fabsf(gpRot.x) > 3.2f) gpRot = gpRot * 0.0174532925f;
    // Keep wide comfortable FOV (never let idle/aim telephoto zoom magnify Mario's head!)
    if (!std::isfinite(gpFov) || gpFov < 25.0f || gpFov > 100.0f) gpFov = 50.0f;
    gpFov = std::clamp(gpFov, 49.0f, 68.0f);

    const float cp = cosf(gpRot.x), sp = sinf(gpRot.x);
    const float cy = cosf(gpRot.z), sy = sinf(gpRot.z);
    const V fwd = {-sy * cp, cy * cp, sp};
    const V right = {cy, sy, 0.0f};

    const float baseDist = cfg.camDist.load(std::memory_order_relaxed);
    const float aimDist = cfg.camAimDist.load(std::memory_order_relaxed);
    const float baseH = cfg.camH.load(std::memory_order_relaxed);
    const float aimH = cfg.camAimH.load(std::memory_order_relaxed);
    const float aimRight = cfg.camAimRight.load(std::memory_order_relaxed);

    const float wantDist = baseDist + (aimDist - baseDist) * camAimBlend;
    const float wantH = (baseH + (aimH - baseH) * camAimBlend) - 0.18f * camCrouchBlend;
    const float wantRight = aimRight * camAimBlend;
    const V desiredTgt = marioFoot + V{0, 0, wantH} + right * wantRight;

    if (!lakituCam.active()) {
        lakituCam = G::Freecam(inv);
        lakituDist = wantDist;
        lakituTarget = desiredTgt;
        V eye = lakituTarget - fwd * lakituDist;
        if (lakituCam.begin(w(eye), w(gpRot), gpFov, G::Camera::kCamDefaultAnimated, 2)) {
            v64::logf("centered cam ON dist=%.2f h=%.2f aim=%.2f/%.2f/%.2f",
                      baseDist, baseH, aimDist, aimH, aimRight);
        }
        return;
    }

    const float kXY = 1.0f - expf(-dt * (aiming ? 24.0f : (now < bljGraceUntilMs ? 30.0f : 16.0f)));
    const float kZ = 1.0f - expf(-dt * (aiming ? 18.0f : (now < bljGraceUntilMs ? 24.0f : 10.0f)));
    lakituTarget.x += (desiredTgt.x - lakituTarget.x) * kXY;
    lakituTarget.y += (desiredTgt.y - lakituTarget.y) * kXY;
    lakituTarget.z += (desiredTgt.z - lakituTarget.z) * kZ;

    const V rawEye = lakituTarget - fwd * wantDist;
    float targetDist = wantDist;
    auto wallHit = world.raycast(w(lakituTarget), w(rawEye), 1, h, 4);
    if (wallHit && wallHit->hit && v(wallHit->coords).ok()) {
        float hd = (v(wallHit->coords) - lakituTarget).len() - 0.32f;
        targetDist = std::clamp(hd, 1.15f, wantDist);
    }
    if (targetDist < lakituDist) lakituDist = targetDist;
    else lakituDist += (targetDist - lakituDist) * (1.0f - expf(-dt * 8.0f));

    V eye = lakituTarget - fwd * lakituDist;
    auto eg = floorAtMask(world, eye + V{0, 0, 0.8f}, h, 1);
    if (eg && eye.z < eg->z + 0.32f) eye.z = eg->z + 0.32f;
    lakituCam.update(w(eye), w(gpRot), gpFov, 2);
}

void CenteredCamera::reset() {
    lakituCam = {};
    lakituTarget = {};
    lakituDist = 5.6f;
    camAimBlend = 0.0f;
    camCrouchBlend = 0.0f;
    lakituGraceUntilMs = 0;
    lastCamKickMs = 0;
}

} // namespace v64::game
