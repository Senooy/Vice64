#pragma once
#include "game/game_types.h"

namespace v64::game {

void showPedVisual(const Inv& inv, H h);

// Dirty-tracking visual hide state so we avoid redundant per-tick visibility natives
// while still re-asserting cleanly when hideMode/ped/alpha state changes or periodically.
struct PedVisualState {
    H lastPed{};
    bool isHidden = false;
    bool lastUseAlpha = false;
    bool lastAllowProps = false;
    uint32_t tickCounter = 0;

    void hide(const Inv& inv, H h, bool needLogicVis = false, bool force = false, bool allowProps = false);
    void show(const Inv& inv, H h);
    void reset();
};

// Unified player & partner weapon/bag visual hider and N64 carried gear tracker.
// - 8-entry (wHash -> WepKind, grpHash) classification cache
// - 1x full 18-slot attach-point hide on ped link + 1-slot/tick round-robin re-assert
// - entR checked every tick for instant draw/holster response
// - Throttled bag/sling scans every 5 ticks (or immediately on ped/entR change)
struct PedWeaponTracker {
    struct WepClassCache {
        uint32_t wHash = 0;
        uint32_t grpHash = 0;
        rig::WepKind kind = rig::WK_PISTOL;
        bool isThrow = false;
        bool isMelee = false;
        bool isKnife = false;
        bool isGun = false;
        bool valid = false;
    };

    H hiddenEnts[16]{};
    int hiddenCount = 0;
    H trackedPed{};
    H cachedEntR{};
    int32_t bagItemSet = 0;

    rig::CarriedWeapons carried{};
    uint32_t lastCarriedSig = 0xFFFFFFFFu;
    bool holdingToolProp = false;
    bool prevSkipHandProps = false;

    int rrAttachSlot = 0;
    uint32_t scanTick = 0;

    WepClassCache classCache[8]{};
    int classCursor = 0;

    uint32_t getWeaponGroup(const Inv& inv, uint32_t wHash);
    rig::WepKind classifyWeapon(const Inv& inv, uint32_t wHash, uint32_t grpHash, bool twoHandHint,
                                bool* outThrow = nullptr, bool* outMelee = nullptr, bool* outGun = nullptr);
    rig::WepKind resolveCarriedKind(const Inv& inv, H h, H ent, int attachPoint, bool defaultLong);

    // Sync & hide weapon/bag entities on `h`. Set `trackBags = true` for player, `false` for partner.
    // Set `skipHandProps = true` while holding the smartphone so it is NEVER hidden or turned into a duffel bag!
    void syncAndHide(const Inv& inv, H h, bool trackBags, bool skipHandProps = false);

    // Query partner's active right-hand weapon using cached weapon classification.
    void queryActiveWeapon(const Inv& inv, H h, rig::WepKind& outKind, bool& outHasWep);

    void restoreAll(const Inv& inv);
    void reset();

private:
    const WepClassCache* findOrPopulateClass(const Inv& inv, uint32_t wHash, uint32_t grpHint);
};

} // namespace v64::game
