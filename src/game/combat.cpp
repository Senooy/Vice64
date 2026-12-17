#include "game/combat.h"

#include <algorithm>
#include <cmath>
#include <mutex>

#include "audio/audio_engine.h"
#include "core/config.h"
#include "core/log.h"
#include "sim/sim_types.h"

namespace v64::game {

bool HitCooldown::canHit(H h, ULONGLONG now) const {
    if (!h.valid()) return false;
    for (const auto& s : slots) {
        if (G::handles_equal(s.h, h) && now < s.until) return false;
    }
    return true;
}

void HitCooldown::mark(H h, ULONGLONG now, ULONGLONG ms) {
    for (auto& s : slots) {
        if (G::handles_equal(s.h, h)) {
            s.until = now + ms;
            return;
        }
    }
    slots[(cursor++) & 15] = {h, now + ms};
}

void HitCooldown::clear() {
    for (auto& s : slots) s = {};
    cursor = 0;
}

bool CombatSystem::strikeEntity(const Inv& inv, H player, H targetH, V hitPos, V pushDir,
                                int pedDmg, float vehPush, float vehLift, ULONGLONG now,
                                const char* moveTag, bool heavy) {
    if (!targetH.valid() || G::handles_equal(targetH, player) || !cooldown.canHit(targetH, now)) {
        return false;
    }
    G::Entity target(inv, targetH);
    if (!target.exists()) return false;

    const float plen = pushDir.len();
    const V dirN = plen > 0.01f ? (pushDir * (1.0f / plen)) : V{1, 0, 0};

    if (inv.call<bool>(N::ENTITY::IS_ENTITY_A_PED, targetH)) {
        // Use GTA VI's native silent invisible physics impulse (DirAir / WaterHydrant) so Euphoria
        // ragdoll & animations react naturally instead of T-posing from incomplete RagdollParams.
        G::Ped ped(inv, targetH);
        ped.set_can_ragdoll(true);
        ped.set_can_ragdoll_from_player_impact(true);
        V pedCoords = v(target.coords());
        V originPos = (pedCoords.ok() ? pedCoords : hitPos) - dirN * 0.35f + V{0, 0, 0.45f};
        auto tag = static_cast<G::ExplosionTag>(
            heavy ? 63 : v64::config().hitTag.load(std::memory_order_relaxed));
        G::Fire(inv).add_owned_explosion(player, w(originPos), tag, 0.0f, false, true, 0.0f);
        int hp = target.health();
        if (hp > 0) target.set_health(std::max(0, hp - pedDmg), player, true, false);
        cooldown.mark(targetH, now, 500);
        v64::logf("combat %s hit ped dmg=%d tag=%d", moveTag, pedDmg, (int)tag);
        return true;
    }

    if (inv.call<bool>(N::ENTITY::IS_ENTITY_A_VEHICLE, targetH)) {
        V cur = v(target.get_velocity());
        if (!cur.ok()) cur = {};
        target.set_velocity(w(cur + dirN * vehPush + V{0, 0, vehLift}));
        cooldown.mark(targetH, now, 420);
        v64::logf("combat %s hit vehicle", moveTag);
        return true;
    }
    return false;
}

void CombatSystem::applyMarioCombat(const Inv& inv, G::World& world, sim::Sm64Sim& sim,
                                    H player, V foot, ULONGLONG now) {
    const uint32_t act = sim.mario.action;
    const V fwd = {sinf(sim.mario.faceAngle), -cosf(sim.mario.faceAngle), 0.0f};
    const V right = {-fwd.y, fwd.x, 0.0f};

    // 1. Ground pound shockwave (on landing edge)
    if (act == sim::ACT_GROUND_POUND_LAND && prevAction != sim::ACT_GROUND_POUND_LAND) {
        sim.audio.playGlobal(audio::SOUND_GENERAL_POUND_ROCK);
        for (int i = 0; i < 8; ++i) {
            V d = {kDir8[i][0], kDir8[i][1], 0.0f};
            V from = foot + V{0, 0, 0.65f};
            auto r = world.raycast(w(from), w(from + d * 2.8f), 2 | 4, player, 4);
            if (r && r->hit && r->entity.valid()) {
                strikeEntity(inv, player, r->entity, v(r->coords), d, 60, 6.0f, 2.4f,
                             now, "ground_pound", true);
            }
        }
    }

    // 2. Punch / Kick / Jump-Kick / Dive / Slide-Kick forward fan
    if ((act & sim::ACT_FLAG_ATTACKING) != 0 &&
        act != sim::ACT_GROUND_POUND && act != sim::ACT_GROUND_POUND_LAND) {
        static constexpr float ANGLES[3] = {0.0f, -0.46f, 0.46f};
        for (float ang : ANGLES) {
            float c = cosf(ang), s = sinf(ang);
            V d = fwd * c + right * s;
            for (float hz : {0.55f, 0.95f}) {
                V from = foot + V{0, 0, hz};
                auto r = world.raycast(w(from), w(from + d * 1.60f), 2 | 4, player, 4);
                if (r && r->hit && r->entity.valid()) {
                    if (strikeEntity(inv, player, r->entity, v(r->coords), d, 35, 3.8f, 0.9f,
                                     now, "melee", false)) {
                        sim.audio.playGlobal(audio::SOUND_ACTION_HIT);
                    }
                    break;
                }
            }
        }
    }

    // 3. Classic Mario Goomba Stomp when falling onto a ped
    if ((act & sim::ACT_FLAG_AIR) != 0 && sim.mario.velocity[1] < -10.0f &&
        act != sim::ACT_GROUND_POUND) {
        auto r = world.raycast(w(foot + V{0, 0, 0.35f}), w(foot - V{0, 0, 0.85f}), 4, player, 4);
        if (r && r->hit && r->entity.valid() &&
            strikeEntity(inv, player, r->entity, v(r->coords), fwd, 50, 0, 0, now, "stomp", true)) {
            {
                std::lock_guard lock(sim.lock);
                if (sim.id >= 0) sm64_set_mario_action(sim.id, 0x03000881u);
            }
            sim.audio.playGlobal(audio::SOUND_OBJ_STOMPED);
        }
    }

    prevAction = act;
}

void CombatSystem::reset() {
    cooldown.clear();
    prevAction = 0;
}

} // namespace v64::game
