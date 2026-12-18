#include "game/ped_visual.h"

#include "core/config.h"
#include "core/log.h"
#include "rig/weapon_meshes.h"

namespace v64::game {

void showPedVisual(const Inv& inv, H h) {
    if (!h.valid()) return;
    G::Entity e(inv, h);
    if (!e.exists()) return;
    inv.call<void>(N::PED::_RESET_ALL_PED_PROPS_VISIBILITY, h);
    inv.call<void>(N::ENTITY::_SET_ENTITY_APPEARANCE_VISIBLE, h, true);
    e.reset_alpha();
    e.set_visible(true);
}

void PedVisualState::hide(const Inv& inv, H h, bool needLogicVis, bool force, bool allowProps) {
    if (!h.valid()) return;
    const int hm = v64::config().hideMode.load(std::memory_order_relaxed);
    // Smart mode (default=2): keep real ped set_visible(false) so it's removed from GTA VI's DXR BVH
    // (eliminating raytraced local-light self-shadow flicker inside buildings!), switching to
    // visible+alpha=0 during L2 NPC lock-on (Greet/Antagonize) or while holding the smartphone
    // so child-attached entities like the phone remain 100% rendered while Jason/Lucia's body stays hidden!
    const bool useAlpha = (hm == 1) || (hm == 2 && needLogicVis) || allowProps;
    const bool samePed = G::handles_equal(h, lastPed);
    ++tickCounter;

    // Re-assert periodically (every 10 ticks) or immediately on any state/ped change
    if (!force && isHidden && samePed && useAlpha == lastUseAlpha && allowProps == lastAllowProps &&
        (tickCounter % 10u) != 0u) {
        return;
    }

    G::Entity e(inv, h);
    if (!e.exists()) return;
    if (useAlpha) {
        e.set_visible(true);
        e.set_alpha(0, false);
        inv.call<void>(N::ENTITY::_SET_ENTITY_APPEARANCE_VISIBLE, h, false);
        if (allowProps) {
            inv.call<void>(N::PED::_RESET_ALL_PED_PROPS_VISIBILITY, h);
        } else {
            inv.call<void>(N::PED::_REQUEST_PED_ALL_PROPS_VISIBILITY, h, false);
        }
    } else {
        e.set_visible(false);
        inv.call<void>(N::ENTITY::_SET_ENTITY_APPEARANCE_VISIBLE, h, false);
        inv.call<void>(N::PED::_REQUEST_PED_ALL_PROPS_VISIBILITY, h, false);
    }
    lastPed = h;
    isHidden = true;
    lastUseAlpha = useAlpha;
    lastAllowProps = allowProps;
}

void PedVisualState::show(const Inv& inv, H h) {
    showPedVisual(inv, h);
    if (G::handles_equal(h, lastPed)) {
        isHidden = false;
        lastPed = {};
    }
}

void PedVisualState::reset() {
    lastPed = {};
    isHidden = false;
    lastUseAlpha = false;
    lastAllowProps = false;
    tickCounter = 0;
}

const PedWeaponTracker::WepClassCache* PedWeaponTracker::findOrPopulateClass(
    const Inv& inv, uint32_t wHash, uint32_t grpHint) {
    if (wHash == 0u) return nullptr;
    for (const auto& entry : classCache) {
        if (entry.valid && entry.wHash == wHash) return &entry;
    }

    WepClassCache& dst = classCache[(classCursor++) & 7];
    dst.wHash = wHash;
    dst.grpHash = grpHint ? grpHint : inv.call<uint32_t>(N::WEAPON::GET_WEAPONTYPE_GROUP, wHash);
    dst.isThrow = inv.call<bool>(N::WEAPON::_IS_WEAPON_THROWABLE, wHash);
    dst.isMelee = inv.call<bool>(N::WEAPON::IS_WEAPON_MELEE_WEAPON, wHash);
    dst.isKnife = inv.call<bool>(N::WEAPON::_IS_WEAPON_KNIFE, wHash);
    dst.isGun = inv.call<bool>(N::WEAPON::IS_WEAPON_A_GUN, wHash);
    dst.kind = rig::classifyWeapon(dst.grpHash, false, wHash, dst.isThrow, dst.isMelee, dst.isKnife, dst.isGun);
    dst.valid = true;
    return &dst;
}

uint32_t PedWeaponTracker::getWeaponGroup(const Inv& inv, uint32_t wHash) {
    if (wHash == 0u || wHash == WEAPON_UNARMED_HASH) return GROUP_UNARMED_HASH;
    if (const auto* entry = findOrPopulateClass(inv, wHash, 0u)) {
        return entry->grpHash;
    }
    return GROUP_UNARMED_HASH;
}

rig::WepKind PedWeaponTracker::classifyWeapon(const Inv& inv, uint32_t wHash, uint32_t grpHash,
                                              bool twoHandHint, bool* outThrow, bool* outMelee, bool* outGun) {
    if (!wHash) {
        if (outThrow) *outThrow = false;
        if (outMelee) *outMelee = false;
        if (outGun) *outGun = true;
        return rig::classifyWeapon(grpHash, twoHandHint);
    }
    const auto* entry = findOrPopulateClass(inv, wHash, grpHash);
    if (outThrow) *outThrow = entry->isThrow;
    if (outMelee) *outMelee = entry->isMelee;
    if (outGun) *outGun = entry->isGun;
    if (twoHandHint) {
        return rig::classifyWeapon(entry->grpHash, true, wHash, entry->isThrow, entry->isMelee,
                                   entry->isKnife, entry->isGun);
    }
    return entry->kind;
}

rig::WepKind PedWeaponTracker::resolveCarriedKind(const Inv& inv, H h, H ent, int attachPoint, bool defaultLong) {
    uint32_t wHash = ent.valid() ? inv.call<uint32_t>(N::WEAPON::_GET_WEAPON_TYPE_FROM_OBJECT, ent) : 0u;
    if (!wHash && attachPoint >= 0) {
        auto opt = G::Weapon(inv).current_weapon(h, attachPoint, false);
        if (opt) wHash = *opt;
    }
    uint32_t grp = wHash ? getWeaponGroup(inv, wHash) : 0u;
    return classifyWeapon(inv, wHash, grp, defaultLong);
}

void PedWeaponTracker::syncAndHide(const Inv& inv, H h, bool trackBags, bool skipHandProps) {
    if (!h.valid()) return;

    const bool pedChanged = !G::handles_equal(h, trackedPed);
    const bool skipChanged = (skipHandProps != prevSkipHandProps);
    prevSkipHandProps = skipHandProps;
    if (pedChanged) {
        // Hide all 18 RAGE9 weapon attach points ONCE on ped link (unless smartphone is currently active)!
        for (int ap = 0; ap < 18; ++ap) {
            inv.call<void>(N::WEAPON::_SET_PED_WEAPON_ATTACH_POINT_VISIBILITY, h, ap, skipHandProps);
        }
        trackedPed = h;
        rrAttachSlot = 0;
        scanTick = 0;
        cachedEntR = {};
    } else if (skipChanged) {
        // Smartphone pulled out -> unhide attach points so the phone renders; stowed -> re-hide weapon attach points!
        for (int ap = 0; ap < 18; ++ap) {
            inv.call<void>(N::WEAPON::_SET_PED_WEAPON_ATTACH_POINT_VISIBILITY, h, ap, skipHandProps);
        }
    } else if (!skipHandProps) {
        // Round-robin 1-slot/tick re-assert (saves 17 natives/tick per ped!)
        inv.call<void>(N::WEAPON::_SET_PED_WEAPON_ATTACH_POINT_VISIBILITY, h, rrAttachSlot, false);
        rrAttachSlot = (rrAttachSlot + 1) % 18;
    }

    // Always query active right-hand weapon every tick for instant draw/holster responsiveness!
    H rawRHand = inv.call<H>(N::ENTITY::_GET_ENTITY_ATTACHED_TO_PED_RIGHT_HAND, h);
    H entR = inv.call<H>(N::WEAPON::GET_CURRENT_PED_WEAPON_ENTITY_INDEX, h, 0);
    if (!entR.valid() && rawRHand.valid() &&
        inv.call<uint32_t>(N::WEAPON::_GET_WEAPON_TYPE_FROM_OBJECT, rawRHand) != 0u) {
        entR = rawRHand;
    }

    const bool entRChanged = !G::handles_equal(entR, cachedEntR);
    cachedEntR = entR;

    const bool doFullScan = pedChanged || entRChanged || skipChanged || skipHandProps || ((scanTick % 5u) == 0u);
    ++scanTick;

    if (!doFullScan) {
        // Fast tick: keep active right-hand weapon hidden (zero realistic weapon flash!)
        if (entR.valid()) {
            G::Entity we(inv, entR);
            if (we.exists()) {
                we.set_alpha(0, false);
                inv.call<void>(N::ENTITY::_SET_ENTITY_APPEARANCE_VISIBLE, entR, false);
            }
        }
        return;
    }

    // Full scan (on ped link, entR change, or every 5 ticks): query inactive left-hand, holsters, back slings, and bags!
    H rawLHand = inv.call<H>(N::ENTITY::_GET_ENTITY_ATTACHED_TO_PED_LEFT_HAND, h);
    H entL = inv.call<H>(N::WEAPON::GET_CURRENT_PED_WEAPON_ENTITY_INDEX, h, 1);
    if (!entL.valid() && rawLHand.valid() &&
        (!entR.valid() || !G::handles_equal(rawLHand, entR)) &&
        inv.call<uint32_t>(N::WEAPON::_GET_WEAPON_TYPE_FROM_OBJECT, rawLHand) != 0u) {
        entL = rawLHand;
    }
    H entHR = inv.call<H>(N::WEAPON::GET_CURRENT_PED_WEAPON_ENTITY_INDEX, h, 2);
    H entHL = inv.call<H>(N::WEAPON::GET_CURRENT_PED_WEAPON_ENTITY_INDEX, h, 3);
    H entB1 = inv.call<H>(N::WEAPON::GET_CURRENT_PED_WEAPON_ENTITY_INDEX, h, 9);
    H entB2 = inv.call<H>(N::WEAPON::GET_CURRENT_PED_WEAPON_ENTITY_INDEX, h, 10);

    H bagEnts[4]{};
    uint64_t bagModels[4]{};
    int bagFound = 0;

    auto isKnownWep = [&](H obj) -> bool {
        return (entR.valid() && G::handles_equal(obj, entR)) ||
               (entL.valid() && G::handles_equal(obj, entL)) ||
               (entHR.valid() && G::handles_equal(obj, entHR)) ||
               (entHL.valid() && G::handles_equal(obj, entHL)) ||
               (entB1.valid() && G::handles_equal(obj, entB1)) ||
               (entB2.valid() && G::handles_equal(obj, entB2));
    };

    if (trackBags) {
        if (!bagItemSet || !inv.call<bool>(N::ITEMSETS::IS_ITEMSET_VALID, bagItemSet)) {
            bagItemSet = inv.call<int32_t>(N::ITEMSETS::CREATE_ITEMSET, true);
        }
        auto addBagCandidate = [&](H obj) {
            if (!obj.valid() || bagFound >= 4 || G::handles_equal(obj, h) || isKnownWep(obj)) return;
            // Never hide or replace hand-held props (e.g. smartphone) while the mobile phone is active!
            if (skipHandProps &&
                ((rawRHand.valid() && G::handles_equal(obj, rawRHand)) ||
                 (rawLHand.valid() && G::handles_equal(obj, rawLHand)))) {
                return;
            }
            for (int i = 0; i < bagFound; ++i) {
                if (G::handles_equal(bagEnts[i], obj)) return;
            }
            G::Entity be(inv, obj);
            if (!be.exists()) return;
            if (inv.call<bool>(N::ENTITY::IS_ENTITY_A_PED, obj) ||
                inv.call<bool>(N::ENTITY::IS_ENTITY_A_VEHICLE, obj)) return;
            if (inv.call<uint32_t>(N::WEAPON::_GET_WEAPON_TYPE_FROM_OBJECT, obj) != 0u) return;
            bagModels[bagFound] = be.model_hash();
            bagEnts[bagFound++] = obj;
        };

        if (bagItemSet && inv.call<bool>(N::ITEMSETS::IS_ITEMSET_VALID, bagItemSet)) {
            inv.call<void>(N::ITEMSETS::_CLEAR_ITEMSET, bagItemSet);
            inv.call<void>(N::PED::FIND_ALL_ATTACHED_CARRIABLE_ENTITIES, h, bagItemSet);
            int32_t sz = inv.call<int32_t>(N::ITEMSETS::GET_ITEMSET_SIZE, bagItemSet);
            for (int32_t i = 0; i < sz && i < 8; ++i) {
                int32_t item = inv.call<int32_t>(N::ITEMSETS::GET_INDEXED_ITEM_IN_ITEMSET, i, bagItemSet);
                if (item) {
                    H obj = inv.call<H>(N::MISC::_GET_OBJECT_FROM_INDEXED_ITEM, item);
                    addBagCandidate(obj);
                }
            }
        }
        if (bagFound == 0 && !skipHandProps) {
            H firstCarry = inv.call<H>(N::PED::_GET_FIRST_ENTITY_PED_IS_CARRYING, h);
            addBagCandidate(firstCarry);
        }
        bool inItemIntNow = inv.call<bool>(N::ENTITY::_IS_ENTITY_IN_ITEM_INTERACTION, h);
        if (!inItemIntNow && !skipHandProps) {
            if (rawLHand.valid() && inv.call<bool>(N::TASK::GET_IS_CARRIABLE_ENTITY, rawLHand)) {
                addBagCandidate(rawLHand);
            }
            if (rawRHand.valid() && inv.call<bool>(N::TASK::GET_IS_CARRIABLE_ENTITY, rawRHand)) {
                addBagCandidate(rawRHand);
            }
        }
        auto isHandTool = [&](H obj) -> bool {
            if (!obj.valid() || G::handles_equal(obj, h) || isKnownWep(obj)) return false;
            for (int i = 0; i < bagFound; ++i) {
                if (G::handles_equal(bagEnts[i], obj)) return false;
            }
            G::Entity te(inv, obj);
            if (!te.exists()) return false;
            if (inv.call<bool>(N::ENTITY::IS_ENTITY_A_PED, obj) ||
                inv.call<bool>(N::ENTITY::IS_ENTITY_A_VEHICLE, obj)) return false;
            return inv.call<uint32_t>(N::WEAPON::_GET_WEAPON_TYPE_FROM_OBJECT, obj) == 0u;
        };
        holdingToolProp = isHandTool(rawRHand) || isHandTool(rawLHand);
    } else {
        holdingToolProp = false;
    }

    if (skipHandProps) {
        // Explicitly force-show any non-weapon hand-attached object (smartphone!) every tick while phone is active.
        H carryObj = inv.call<H>(N::PED::_GET_FIRST_ENTITY_PED_IS_CARRYING, h);
        auto ensureHandPropVisible = [&](H obj) {
            if (!obj.valid() || G::handles_equal(obj, h) || isKnownWep(obj)) return;
            G::Entity pe(inv, obj);
            if (!pe.exists()) return;
            if (inv.call<bool>(N::ENTITY::IS_ENTITY_A_PED, obj) ||
                inv.call<bool>(N::ENTITY::IS_ENTITY_A_VEHICLE, obj)) return;
            if (inv.call<uint32_t>(N::WEAPON::_GET_WEAPON_TYPE_FROM_OBJECT, obj) != 0u) return;
            inv.call<void>(N::ENTITY::_SET_ENTITY_APPEARANCE_VISIBLE, obj, true);
            pe.reset_alpha();
            pe.set_visible(true);
        };
        ensureHandPropVisible(rawRHand);
        ensureHandPropVisible(rawLHand);
        ensureHandPropVisible(carryObj);
        if (skipChanged) {
            auto mh = [&](H obj) -> uint64_t {
                return (obj.valid() && G::Entity(inv, obj).exists()) ? G::Entity(inv, obj).model_hash() : 0ull;
            };
            const int32_t phSt = inv.call<int32_t>(N::MOBILE::_GET_MOBILE_PHONE_STATE_FOR_PED, h);
            const int32_t phMd = inv.call<int32_t>(N::MOBILE::_GET_PLAYER_MOBILE_PHONE_MODE, h);
            v64::logf("phone prop unhide: rH=%d(0x%llx) lH=%d(0x%llx) carry=%d(0x%llx) st=%d mode=%d",
                      (int)rawRHand.valid(), (unsigned long long)mh(rawRHand),
                      (int)rawLHand.valid(), (unsigned long long)mh(rawLHand),
                      (int)carryObj.valid(), (unsigned long long)mh(carryObj),
                      phSt, phMd);
        }
    }

    // Hide every weapon & carried bag entity (removing slung/carried meshes from DXR BVH!), restoring dropped ones!
    H nextList[16]{};
    int nextCount = 0;
    const int maxSlots = trackBags ? 16 : 8;
    auto trackHide = [&](H ent, bool removeFromBvh) {
        if (!ent.valid() || nextCount >= maxSlots) return;
        for (int i = 0; i < nextCount; ++i) {
            if (G::handles_equal(nextList[i], ent)) return;
        }
        G::Entity we(inv, ent);
        if (!we.exists()) return;
        we.set_alpha(0, false);
        inv.call<void>(N::ENTITY::_SET_ENTITY_APPEARANCE_VISIBLE, ent, false);
        if (removeFromBvh) we.set_visible(false);
        nextList[nextCount++] = ent;
    };

    trackHide(entR, false);
    trackHide(entL, true);
    trackHide(entHR, true);
    trackHide(entHL, true);
    trackHide(entB1, true);
    trackHide(entB2, true);
    for (int i = 0; i < bagFound; ++i) trackHide(bagEnts[i], true);

    for (int i = 0; i < hiddenCount; ++i) {
        bool stillHidden = false;
        for (int j = 0; j < nextCount; ++j) {
            if (G::handles_equal(hiddenEnts[i], nextList[j])) {
                stillHidden = true;
                break;
            }
        }
        if (!stillHidden && hiddenEnts[i].valid()) {
            G::Entity we(inv, hiddenEnts[i]);
            if (we.exists()) {
                inv.call<void>(N::ENTITY::_SET_ENTITY_APPEARANCE_VISIBLE, hiddenEnts[i], true);
                we.reset_alpha();
                we.set_visible(true);
            }
        }
    }
    for (int i = 0; i < nextCount; ++i) hiddenEnts[i] = nextList[i];
    hiddenCount = nextCount;

    // Classify slung back weapons (ap=9, ap=10), left-hand weapon (ap=1), and up to 2 heist duffel bags!
    rig::CarriedWeapons cw{};
    if (entL.valid() && (!entR.valid() || !G::handles_equal(entL, entR))) {
        cw.hasLeftHand = true;
        cw.leftHandKind = resolveCarriedKind(inv, h, entL, 1, true);
    }
    if (entB1.valid() &&
        (!entR.valid() || !G::handles_equal(entB1, entR)) &&
        (!entL.valid() || !G::handles_equal(entB1, entL))) {
        cw.hasBackRight = true;
        cw.backRightKind = resolveCarriedKind(inv, h, entB1, 9, true);
    }
    if (entB2.valid() &&
        (!entR.valid() || !G::handles_equal(entB2, entR)) &&
        (!entL.valid() || !G::handles_equal(entB2, entL)) &&
        (!entB1.valid() || !G::handles_equal(entB2, entB1))) {
        cw.hasBackLeft = true;
        cw.backLeftKind = resolveCarriedKind(inv, h, entB2, 10, true);
    }
    for (int i = 0; i < bagFound; ++i) {
        int totalBags = cw.backBagCount + (cw.hasBagLeftHand ? 1 : 0) + (cw.hasBagRightHand ? 1 : 0);
        if (totalBags >= 2) break;
        if (rawLHand.valid() && G::handles_equal(bagEnts[i], rawLHand)) cw.hasBagLeftHand = true;
        else if (rawRHand.valid() && G::handles_equal(bagEnts[i], rawRHand)) cw.hasBagRightHand = true;
        else cw.backBagCount++;
    }
    carried = cw;
    if (trackBags) {
        uint32_t sig = cw.signature();
        if (sig != lastCarriedSig) {
            lastCarriedSig = sig;
            v64::logf("carried N64 gear: backR=%d(%d) backL=%d(%d) leftH=%d(%d) bags=(back=%d lH=%d rH=%d raw=%d m0=0x%llx m1=0x%llx) hiddenEnts=%d",
                      (int)cw.hasBackRight, (int)cw.backRightKind,
                      (int)cw.hasBackLeft, (int)cw.backLeftKind,
                      (int)cw.hasLeftHand, (int)cw.leftHandKind,
                      cw.backBagCount, (int)cw.hasBagLeftHand, (int)cw.hasBagRightHand,
                      bagFound, (unsigned long long)bagModels[0], (unsigned long long)bagModels[1],
                      hiddenCount);
        }
    }
}

void PedWeaponTracker::queryActiveWeapon(const Inv& inv, H h, rig::WepKind& outKind, bool& outHasWep) {
    outHasWep = false;
    outKind = rig::WK_PISTOL;
    if (!h.valid()) return;
    auto pCurOpt = G::Weapon(inv).current_weapon(h);
    uint32_t pw = pCurOpt.value_or(0u);
    if (pw != 0u && pw != WEAPON_UNARMED_HASH) {
        uint32_t pgrp = getWeaponGroup(inv, pw);
        if (pgrp != GROUP_UNARMED_HASH) {
            outHasWep = true;
            outKind = classifyWeapon(inv, pw, pgrp, false);
        }
    }
}

void PedWeaponTracker::restoreAll(const Inv& inv) {
    for (int i = 0; i < hiddenCount; ++i) {
        if (hiddenEnts[i].valid()) {
            G::Entity we(inv, hiddenEnts[i]);
            if (we.exists()) {
                inv.call<void>(N::ENTITY::_SET_ENTITY_APPEARANCE_VISIBLE, hiddenEnts[i], true);
                we.reset_alpha();
                we.set_visible(true);
            }
        }
        hiddenEnts[i] = {};
    }
    hiddenCount = 0;

    if (trackedPed.valid() && G::Entity(inv, trackedPed).exists()) {
        for (int ap = 0; ap < 18; ++ap) {
            inv.call<void>(N::WEAPON::_SET_PED_WEAPON_ATTACH_POINT_VISIBILITY, trackedPed, ap, true);
        }
    }
    if (bagItemSet && inv.call<bool>(N::ITEMSETS::IS_ITEMSET_VALID, bagItemSet)) {
        inv.call<void>(N::ITEMSETS::DESTROY_ITEMSET, bagItemSet);
    }
    reset();
}

void PedWeaponTracker::reset() {
    for (auto& e : hiddenEnts) e = {};
    hiddenCount = 0;
    trackedPed = {};
    cachedEntR = {};
    bagItemSet = 0;
    carried = {};
    lastCarriedSig = 0xFFFFFFFFu;
    holdingToolProp = false;
    prevSkipHandProps = false;
    rrAttachSlot = 0;
    scanTick = 0;
}

} // namespace v64::game
