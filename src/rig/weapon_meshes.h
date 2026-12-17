#pragma once
#include <cstdint>
#include "rig/peach_rom.h"
#include "rig/rig_types.h"
#include "rig/skeleton_rig.h"

namespace v64::rig {

WepKind classifyWeapon(uint32_t grpHash, bool twoHandedHint, uint32_t wepHash = 0u,
                       bool isThrowable = false, bool isMelee = false, bool isKnife = false, bool isGun = true);

// Shared glove clearance offset for throwables/melee so player & partner match 1:1.
V itemGloveOffset(WepKind kind, V gF, V gU, bool usePeach, float scale);

void emitBox(V center, V axR, V axF, V axU, float hx, float hy, float hz,
             float r, float g, float b, V originWorld,
             float* outPos, float* outNorm, float* outCol, float* outUv,
             float scaleS, uint32_t& triCursor, uint32_t maxTris = MAX_TRIS_CAP);

void emitWeaponMesh(WepKind kind, V gripPos, V gR, V gF, V gU, float sc, float muzzleFlash,
                    V originWorld, float* outPos, float* outNorm, float* outCol, float* outUv,
                    float scaleS, uint32_t& triCursor);

void emitDuffelBagMesh(int variant, V center, V bR, V bF, V bU, float sc,
                       V originWorld, float* outPos, float* outNorm, float* outCol, float* outUv,
                       float scaleS, uint32_t& triCursor);

void emitCarriedWeapons(const CarriedWeapons& cw, const AttachFrame& af,
                        float bodyScale, float wepObjScale, bool allowLeftHand, bool allowRightHand,
                        V originWorld, float* outPos, float* outNorm, float* outCol, float* outUv,
                        float scaleS, uint32_t& triCursor);

// Build smooth, custom-animated 15-part Mario/Peach armed pose + N64-style 3D weapon directly in gloves!
bool buildArmedPose(const MarioRig& rig, const PeachRomModel* peach, ArmedAnimState& st, WepKind wepKind,
                    V footWorld, float pedHeadingRad, V velWorld, float camYawRad, float camPitchRad,
                    bool aiming, bool shooting, bool crouched, bool inCover, float dtSec,
                    float scale, float wepObjScale, float offZ, float offFwd, float offLat,
                    V originWorld, float* outPos, float* outNorm, float* outCol, float* outUv,
                    float scaleS, uint32_t& outTriCount, const CarriedWeapons* carried = nullptr,
                    bool usePeach = false);

} // namespace v64::rig
