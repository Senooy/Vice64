#pragma once
#include "game/game_types.h"
#include "sim/sm64_sim.h"

namespace v64::game {

struct HitCooldown {
    struct Slot {
        H h{};
        ULONGLONG until = 0;
    };

    Slot slots[16]{};
    int cursor = 0;

    bool canHit(H h, ULONGLONG now) const;
    void mark(H h, ULONGLONG now, ULONGLONG ms = 450);
    void clear();
};

struct CombatSystem {
    HitCooldown cooldown{};
    uint32_t prevAction = 0;

    bool strikeEntity(const Inv& inv, H player, H targetH, V hitPos, V pushDir,
                      int pedDmg, float vehPush, float vehLift, ULONGLONG now,
                      const char* moveTag, bool heavy);

    void applyMarioCombat(const Inv& inv, G::World& world, sim::Sm64Sim& sim,
                          H player, V foot, ULONGLONG now);

    void reset();
};

} // namespace v64::game
