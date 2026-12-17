#include "game/partner_duo.h"

#include <algorithm>

#include "core/config.h"
#include "core/log.h"
#include "game/world_probe.h"
#include "rig/weapon_meshes.h"

namespace v64::game {

void PartnerDuo::learnPlayerModel(bool isMale, uint64_t modelHash) {
    if (modelHash == 0ull) return;
    if (isMale) learnedMaleModel = modelHash;
    else learnedFemaleModel = modelHash;
}

void PartnerDuo::releasePartner(const Inv& inv, H playerPed, bool skipShowIfPlayer) {
    weapons.restoreAll(inv);
    if (visual.isHidden && partnerPed.valid() &&
        (!skipShowIfPlayer || !G::handles_equal(partnerPed, playerPed))) {
        visual.show(inv, partnerPed);
    }
    partnerPed = {};
    cachedIsMale = false;
    cachedModelHash = 0;
    cachedVeh = {};
    cachedVehIsBike = false;
    cachedVehIsBoat = false;
    poseCache.reset();
    visual.reset();
}

void PartnerDuo::reset(const Inv& inv, H playerPed) {
    releasePartner(inv, playerPed, false);
    lastScanMs = 0;
    curPartnerStartVert = 0;
    curPartnerVertCount = 0;
}

H PartnerDuo::findPartnerPed(const Inv& inv, H playerPed, V actual, H vehUsing,
                             bool playerIsMale, ULONGLONG now) {
    if (v64::config().duoMode.load(std::memory_order_relaxed) == 0) {
        if (partnerPed.valid() || visual.isHidden) releasePartner(inv, playerPed);
        return {};
    }

    auto checkBasic = [&](H cand, float maxDist) -> bool {
        if (!cand.valid() || G::handles_equal(cand, playerPed)) return false;
        G::Entity ce(inv, cand);
        if (!ce.exists() || inv.call<bool>(N::ENTITY::IS_ENTITY_DEAD, cand, false)) return false;
        V cp = v(ce.coords());
        return cp.ok() && (cp - actual).len() < maxDist;
    };

    if (partnerPed.valid() && now < lastScanMs + 250) {
        if (checkBasic(partnerPed, 48.0f)) return partnerPed;
    }
    lastScanMs = now;

    const uint64_t oppModel = playerIsMale ? learnedFemaleModel : learnedMaleModel;
    auto isTrustedPartner = [&](H cand, bool allowOppGender) -> bool {
        if (!checkBasic(cand, 45.0f)) return false;
        if (inv.call<bool>(N::PED::_ARE_BOTH_PEDS_IN_SAME_BUDDY_GROUP, playerPed, cand)) return true;
        if (oppModel != 0ull && G::Entity(inv, cand).model_hash() == oppModel) return true;
        if (allowOppGender && inv.call<bool>(N::PED::IS_PED_MALE, cand) != playerIsMale) return true;
        return false;
    };

    H found{};
    int src = 0;

    // 1. Official GTA VI protagonist partner native (covers free-roam duo, missions, cars, cutscenes!)
    H p0 = inv.call<H>(N::PLAYER::_GET_PARTNER_PED);
    if (checkBasic(p0, 45.0f)) {
        found = p0;
        src = 1;
    }

    // 2. Player's CPedGroup (buddy / mission squad)
    if (!found.valid()) {
        H grp = G::Ped(inv, playerPed).get_ped_group_index();
        if (grp.valid()) {
            H ldr = inv.call<H>(N::PED::GET_PED_AS_GROUP_LEADER, grp);
            if (isTrustedPartner(ldr, true)) {
                found = ldr;
                src = 2;
            }
            if (!found.valid()) {
                int32_t hasLdr = 0, numFol = 0;
                inv.call<void>(N::PED::GET_GROUP_SIZE, grp, &hasLdr, &numFol);
                for (int32_t i = 0; i < numFol && i < 8; ++i) {
                    H mem = inv.call<H>(N::PED::GET_PED_AS_GROUP_MEMBER, grp, i);
                    if (isTrustedPartner(mem, true)) {
                        found = mem;
                        src = 2;
                        break;
                    }
                }
            }
        }
    }

    // 3. Same vehicle seats (passenger or driver)
    if (!found.valid() && vehUsing.valid()) {
        for (int32_t s = -1; s <= 3; ++s) {
            H occ = inv.call<H>(N::VEHICLE::GET_PED_IN_VEHICLE_SEAT, vehUsing, s);
            if (isTrustedPartner(occ, false)) {
                found = occ;
                src = 3;
                break;
            }
        }
    }

    if (found.valid()) {
        if (!G::handles_equal(found, partnerPed)) {
            releasePartner(inv, playerPed);
            partnerPed = found;
            cachedIsMale = inv.call<bool>(N::PED::IS_PED_MALE, found);
            G::Entity fe(inv, found);
            V pPos = v(fe.coords());
            cachedModelHash = fe.model_hash();
            if (cachedIsMale && learnedMaleModel == 0ull) learnedMaleModel = cachedModelHash;
            if (!cachedIsMale && learnedFemaleModel == 0ull) learnedFemaleModel = cachedModelHash;
            v64::logf("duo partner linked: %s (male=%d src=%d dist=%.1fm model=0x%llx)",
                      cachedIsMale ? "Mario(Jason)" : "Peach(Lucia)",
                      (int)cachedIsMale, src, (pPos - actual).len(),
                      (unsigned long long)cachedModelHash);
        }
        return partnerPed;
    }

    if (partnerPed.valid() || visual.isHidden) {
        releasePartner(inv, playerPed);
        v64::logf("duo partner unlinked");
    }
    return {};
}

bool PartnerDuo::appendPartnerMesh(const Inv& inv, sim::Sm64Sim& sim, sim::SimFrame& frame,
                                   H playerPed, V actual, H vehUsing, bool playerIsMale,
                                   bool playerUsePeach, bool allowTargetVis, ULONGLONG now) {
    curPartnerStartVert = 0;
    curPartnerVertCount = 0;

    H pPed = findPartnerPed(inv, playerPed, actual, vehUsing, playerIsMale, now);
    if (!pPed.valid()) return false;

    auto& cfg = v64::config();
    const int chm = cfg.charMode.load(std::memory_order_relaxed);
    const bool partnerUsePeach = (chm == 0) ? (!cachedIsMale) : (!playerUsePeach);
    if ((partnerUsePeach && !sim.peachRom.ready) || (!partnerUsePeach && !sim.marioRig.ready)) {
        return false;
    }

    G::Entity pe(inv, pPed);
    const V pCoords = v(pe.coords());
    if (!pCoords.ok()) return false;

    visual.hide(inv, pPed, allowTargetVis);
    weapons.syncAndHide(inv, pPed, /*trackBags=*/false);

    rig::WepKind pWepKind = rig::WK_PISTOL;
    bool pHasWep = false;
    weapons.queryActiveWeapon(inv, pPed, pWepKind, pHasWep);

    rig::GtaPose pgp{};
    if (!queryGtaPoseForPed(inv, pPed, pCoords, poseCache, "duo", pgp)) return false;

    H pVeh = inv.call<H>(N::PED::GET_VEHICLE_PED_IS_USING, pPed, false);
    const bool pInVeh = pVeh.valid();
    float pScale = cfg.rigScale.load(std::memory_order_relaxed);
    bool pIkL = false, pIkR = false;
    float pFwdOff = 0.0f, pUpOff = 0.0f;
    float pGroundZ = pCoords.z - 0.95f;

    if (pInVeh) {
        H drv = inv.call<H>(N::VEHICLE::GET_PED_IN_VEHICLE_SEAT, pVeh, -1);
        const bool pDriver = drv.valid() && G::handles_equal(drv, pPed);
        if (!G::handles_equal(pVeh, cachedVeh)) {
            cachedVeh = pVeh;
            uint64_t vm = G::Vehicle(inv, pVeh).model_hash();
            cachedVehIsBike = inv.call<bool>(N::VEHICLE::IS_THIS_MODEL_A_BIKE, vm) ||
                              inv.call<bool>(N::VEHICLE::IS_THIS_MODEL_A_BICYCLE, vm);
            cachedVehIsBoat = inv.call<bool>(N::VEHICLE::IS_THIS_MODEL_A_BOAT, vm);
        }
        pScale = (cachedVehIsBike || cachedVehIsBoat) ? 0.94f : cfg.vehScale.load(std::memory_order_relaxed);
        pIkL = pIkR = pDriver && (cfg.vehIK.load(std::memory_order_relaxed) != 0);
        const float vFwd = cfg.vehFwd.load(std::memory_order_relaxed);
        pFwdOff = pDriver ? vFwd : (vFwd * 0.5f);
        pUpOff = cfg.vehZ.load(std::memory_order_relaxed);
    } else {
        const bool pClimb = inv.call<bool>(N::PED::_IS_PED_CLIMBING_LADDER, pPed) ||
                            inv.call<bool>(N::PED::IS_PED_CLIMBING, pPed);
        pIkL = pIkR = pClimb;
        // resolveFootGround uses foot bone heights directly — zero wasted floorAt raycast!
        pGroundZ = rig::MarioRig::resolveFootGround(pgp, pCoords.z - 0.95f);
    }

    const uint32_t startTri = sim.geo.numTrianglesUsed;
    uint32_t triCursor = startTri;
    rig::AttachFrame paf{};

    if (!sim.marioRig.buildPose(pgp, &sim.peachRom, sim.origin, pScale, pInVeh, pIkL, pIkR,
                                0.0f, pFwdOff, pUpOff, pGroundZ,
                                sim.curPos(), sim.curNorm(), sim.colors, sim.uv, kSm64Scale,
                                pInVeh ? 1.15f : 1.18f,
                                nullptr, nullptr, nullptr, &paf,
                                partnerUsePeach, &triCursor, /*appendMode=*/true)) {
        return false;
    }

    const float wepObjScale = cfg.wepObjScale.load(std::memory_order_relaxed);
    if (pHasWep && paf.valid) {
        const V gF = vNorm(paf.rArmDir.len() > 0.1f ? paf.rArmDir : paf.fwd, paf.fwd);
        const V gR = vNorm(vCross(gF, V{0, 0, 1}), paf.right);
        const V gU = vNorm(vCross(gR, gF), paf.up);
        const V itemPos = paf.rHand + rig::itemGloveOffset(pWepKind, gF, gU, partnerUsePeach, pScale);
        const bool pShoot = inv.call<bool>(N::PED::IS_PED_SHOOTING, pPed);
        rig::emitWeaponMesh(pWepKind, itemPos, gR, gF, gU, wepObjScale * pScale,
                            pShoot ? 1.0f : 0.0f,
                            sim.origin, sim.curPos(), sim.curNorm(), sim.colors, sim.uv,
                            kSm64Scale, triCursor);
    }

    if (weapons.carried.any() && paf.valid) {
        rig::emitCarriedWeapons(weapons.carried, paf, pScale, wepObjScale, !pHasWep, false,
                                sim.origin, sim.curPos(), sim.curNorm(), sim.colors, sim.uv,
                                kSm64Scale, triCursor);
    }

    triCursor = std::min<uint32_t>(triCursor, rig::MAX_TRIS_CAP);
    curPartnerStartVert = (UINT)(startTri * 3u);
    curPartnerVertCount = (UINT)((triCursor - startTri) * 3u);
    sim.geo.numTrianglesUsed = (uint16_t)triCursor;
    frame.triangles = (int)triCursor;
    return true;
}

} // namespace v64::game
