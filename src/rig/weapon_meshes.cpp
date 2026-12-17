#include "rig/weapon_meshes.h"
#include <algorithm>
#include <cmath>

namespace v64::rig {

WepKind classifyWeapon(uint32_t grpHash, bool twoHandedHint, uint32_t wepHash,
                       bool isThrowable, bool isMelee, bool isKnife, bool isGun) {
    if (isThrowable || grpHash == 0x5C4C5883u) { // GROUP_THROWN
        if (wepHash == 0x24B17070u || wepHash == 0x7067E7A7u) return WK_MOLOTOV; // WEAPON_MOLOTOV / WEAPON_THROWN_MOLOTOV
        if (wepHash == 0x2C3731D9u || wepHash == 0xAB564B93u || wepHash == 0xBA45E8B8u) return WK_STICKY; // STICKYBOMB / PROXMINE / PIPEBOMB
        return WK_GRENADE;
    }
    if (isKnife) return WK_KNIFE;
    if (isMelee || grpHash == 0xD49321D4u) return WK_MELEE; // GROUP_MELEE
    switch (grpHash) {
        case 0x18D5FA97u: return WK_PISTOL;  // GROUP_PISTOL
        case 0xC6E9A5C5u: return WK_SMG;     // GROUP_SMG
        case 0x33431399u: return WK_SHOTGUN; // GROUP_SHOTGUN
        case 0x39D5C192u:                    // GROUP_RIFLE
        case 0x451B04BCu: return WK_RIFLE;   // GROUP_MG
        case 0xB7BBD827u: return WK_SNIPER;  // GROUP_SNIPER
        case 0xA27A4F9Fu: return WK_HEAVY;   // GROUP_HEAVY
        default:
            if (!isGun) return WK_GRENADE;
            return twoHandedHint ? WK_RIFLE : WK_PISTOL;
    }
}

V itemGloveOffset(WepKind kind, V gF, V gU, bool usePeach, float scale) {
    if (kind == WK_GRENADE || kind == WK_MOLOTOV || kind == WK_STICKY) {
        const float fOut = usePeach ? 0.050f : 0.105f;
        const float uOut = usePeach ? 0.035f : 0.072f;
        return gF * (fOut * scale) + gU * (uOut * scale);
    }
    if (kind == WK_KNIFE || kind == WK_MELEE) {
        const float fOut = usePeach ? 0.035f : 0.075f;
        const float uOut = usePeach ? 0.020f : 0.045f;
        return gF * (fOut * scale) + gU * (uOut * scale);
    }
    return {0.0f, 0.0f, 0.0f};
}

void emitBox(V center, V axR, V axF, V axU, float hx, float hy, float hz,
             float r, float g, float b, V originWorld,
             float* outPos, float* outNorm, float* outCol, float* outUv,
             float scaleS, uint32_t& triCursor, uint32_t maxTris) {
    if (triCursor + 12u > maxTris) return;

    // Precompute the 8 corners directly in SM64 buffer space.
    float cx[8], cy[8], cz[8];
    const V relC = center - originWorld;
    const V rH = axR * hx;
    const V fH = axF * hy;
    const V uH = axU * hz;
    for (int i = 0; i < 8; ++i) {
        const float sx = (i & 1) ? 1.0f : -1.0f;
        const float sy = (i & 2) ? 1.0f : -1.0f;
        const float sz = (i & 4) ? 1.0f : -1.0f;
        const V rel = relC + rH * sx + fH * sy + uH * sz;
        cx[i] = rel.x * scaleS;
        cy[i] = rel.z * scaleS;
        cz[i] = -rel.y * scaleS;
    }

    static constexpr int faces[6][4] = {
        {1, 3, 7, 5}, // +R
        {2, 0, 4, 6}, // -R
        {3, 2, 6, 7}, // +F
        {0, 1, 5, 4}, // -F
        {4, 5, 7, 6}, // +U
        {2, 3, 1, 0}  // -U
    };
    static constexpr int qIdx[6] = {0, 1, 2, 0, 2, 3};
    const V fNorm[6] = { axR, axR * -1.0f, axF, axF * -1.0f, axU, axU * -1.0f };

    for (int f = 0; f < 6; ++f) {
        const float nx = fNorm[f].x;
        const float ny = fNorm[f].z;
        const float nz = -fNorm[f].y;
        for (int t = 0; t < 2; ++t) {
            const uint32_t baseV = triCursor * 3u;
            for (int k = 0; k < 3; ++k) {
                const int ci = faces[f][qIdx[t * 3 + k]];
                const uint32_t vi = baseV + (uint32_t)k;
                outPos[3 * vi]     = cx[ci];
                outPos[3 * vi + 1] = cy[ci];
                outPos[3 * vi + 2] = cz[ci];
                outNorm[3 * vi]     = nx;
                outNorm[3 * vi + 1] = ny;
                outNorm[3 * vi + 2] = nz;
                outCol[3 * vi]     = r;
                outCol[3 * vi + 1] = g;
                outCol[3 * vi + 2] = b;
                outUv[2 * vi]      = 1.0f; // untextured white-alpha atlas texel -> pure vertex color!
                outUv[2 * vi + 1]  = 1.0f;
            }
            triCursor++;
        }
    }
}

void emitWeaponMesh(WepKind kind, V gripPos, V gR, V gF, V gU, float sc, float muzzleFlash,
                    V originWorld, float* outPos, float* outNorm, float* outCol, float* outUv,
                    float scaleS, uint32_t& triCursor) {
    auto box = [&](float x, float y, float z, float hx, float hy, float hz, float r, float g, float b) {
        V p = gripPos + gR * (x * sc) + gF * (y * sc) + gU * (z * sc);
        emitBox(p, gR, gF, gU, hx * sc, hy * sc, hz * sc, r, g, b,
                originWorld, outPos, outNorm, outCol, outUv, scaleS, triCursor);
    };

    float barrelTipY = 0.30f;
    float barrelTipZ = 0.06f;
    if (kind == WK_PISTOL) {
        // Positioned cleanly forward/above Mario's chunky white N64 glove so grip & slide never sink into the palm!
        box(0.0f,  0.045f,  0.000f, 0.021f, 0.034f, 0.058f, 0.16f, 0.16f, 0.18f); // Grip
        box(0.0f,  0.125f,  0.068f, 0.022f, 0.132f, 0.030f, 0.24f, 0.26f, 0.30f); // Slide
        box(0.0f,  0.115f,  0.040f, 0.020f, 0.112f, 0.016f, 0.14f, 0.14f, 0.16f); // Frame
        box(0.0f,  0.260f,  0.068f, 0.014f, 0.028f, 0.014f, 0.55f, 0.58f, 0.62f); // Barrel tip
        barrelTipY = 0.30f; barrelTipZ = 0.068f;
    } else if (kind == WK_SMG) {
        box(0.0f, -0.01f, -0.02f,  0.022f, 0.032f, 0.055f, 0.15f, 0.15f, 0.17f); // Grip
        box(0.0f,  0.09f,  0.045f, 0.026f, 0.155f, 0.036f, 0.22f, 0.24f, 0.27f); // Receiver
        box(0.0f,  0.14f, -0.045f, 0.016f, 0.024f, 0.075f, 0.12f, 0.12f, 0.14f); // Extended mag
        box(0.0f,  0.29f,  0.048f, 0.014f, 0.065f, 0.014f, 0.32f, 0.34f, 0.38f); // Barrel
        box(0.0f, -0.10f,  0.042f, 0.018f, 0.065f, 0.020f, 0.18f, 0.18f, 0.20f); // Compact stock
        box(0.0f,  0.09f,  0.092f, 0.014f, 0.040f, 0.016f, 0.15f, 0.15f, 0.18f); // Sight
        barrelTipY = 0.37f; barrelTipZ = 0.048f;
    } else if (kind == WK_SHOTGUN) {
        // Iconic chunky Shotgun Mario 64 pump-action!
        box(0.0f, -0.13f,  0.005f, 0.024f, 0.125f, 0.042f, 0.48f, 0.26f, 0.12f); // Wood stock
        box(0.0f,  0.06f,  0.045f, 0.028f, 0.115f, 0.038f, 0.24f, 0.26f, 0.30f); // Steel receiver
        box(0.0f,  0.34f,  0.062f, 0.018f, 0.215f, 0.018f, 0.34f, 0.36f, 0.42f); // Top barrel
        box(0.0f,  0.29f,  0.024f, 0.016f, 0.165f, 0.016f, 0.22f, 0.23f, 0.26f); // Underbarrel tube
        box(0.0f,  0.25f,  0.020f, 0.028f, 0.088f, 0.028f, 0.54f, 0.30f, 0.14f); // Wood pump forend
        box(0.0f,  0.54f,  0.085f, 0.008f, 0.010f, 0.010f, 0.92f, 0.78f, 0.18f); // Brass bead sight
        barrelTipY = 0.57f; barrelTipZ = 0.062f;
    } else if (kind == WK_SNIPER) {
        box(0.0f, -0.14f,  0.012f, 0.022f, 0.135f, 0.042f, 0.16f, 0.18f, 0.16f); // Stock
        box(0.0f,  0.08f,  0.048f, 0.026f, 0.140f, 0.036f, 0.22f, 0.24f, 0.26f); // Receiver
        box(0.0f,  0.10f, -0.028f, 0.016f, 0.038f, 0.048f, 0.13f, 0.13f, 0.15f); // Mag
        box(0.0f,  0.42f,  0.056f, 0.014f, 0.255f, 0.014f, 0.30f, 0.32f, 0.35f); // Long barrel
        box(0.0f,  0.26f,  0.036f, 0.024f, 0.095f, 0.024f, 0.18f, 0.20f, 0.18f); // Handguard
        box(0.0f,  0.09f,  0.112f, 0.019f, 0.120f, 0.019f, 0.14f, 0.15f, 0.18f); // Scope tube
        box(0.0f,  0.21f,  0.112f, 0.021f, 0.012f, 0.021f, 0.25f, 0.55f, 0.92f); // Scope lens
        barrelTipY = 0.70f; barrelTipZ = 0.056f;
    } else if (kind == WK_HEAVY) {
        box(0.0f,  0.00f, -0.025f, 0.022f, 0.035f, 0.060f, 0.18f, 0.18f, 0.20f); // Grip
        box(0.0f,  0.20f, -0.020f, 0.020f, 0.030f, 0.055f, 0.18f, 0.18f, 0.20f); // Front handle
        box(0.0f,  0.05f,  0.075f, 0.044f, 0.340f, 0.044f, 0.24f, 0.34f, 0.20f); // Olive launcher tube
        box(0.0f, -0.32f,  0.075f, 0.056f, 0.055f, 0.056f, 0.16f, 0.22f, 0.14f); // Rear exhaust bell
        box(0.0f,  0.45f,  0.075f, 0.054f, 0.085f, 0.054f, 0.78f, 0.16f, 0.14f); // Red warhead
        box(0.0f,  0.54f,  0.075f, 0.030f, 0.035f, 0.030f, 0.95f, 0.80f, 0.18f); // Gold nose cone
        barrelTipY = 0.59f; barrelTipZ = 0.075f;
    } else if (kind == WK_GRENADE) {
        // Chunky N64 pineapple grenade resting cleanly in front/top of Mario's big white glove!
        box(0.0f,   0.00f, 0.020f, 0.054f, 0.054f, 0.068f, 0.24f, 0.36f, 0.20f); // Olive grenade body
        box(0.0f,   0.00f, 0.020f, 0.060f, 0.060f, 0.016f, 0.18f, 0.26f, 0.15f); // Center ridge band
        box(0.0f,   0.00f, 0.102f, 0.024f, 0.024f, 0.024f, 0.28f, 0.30f, 0.32f); // Top fuse assembly
        box(0.040f, 0.00f, 0.055f, 0.012f, 0.016f, 0.058f, 0.56f, 0.58f, 0.62f); // Silver safety spoon
        box(-0.042f,0.00f, 0.108f, 0.022f, 0.010f, 0.022f, 0.96f, 0.82f, 0.20f); // Brass pull ring
        muzzleFlash = 0.0f;
    } else if (kind == WK_MOLOTOV) {
        // Chunky N64 Molotov cocktail resting cleanly in front/top of the glove with glowing flame!
        box(0.0f, 0.00f, 0.015f, 0.044f, 0.044f, 0.086f, 0.24f, 0.44f, 0.18f); // Glass bottle body
        box(0.0f, 0.00f, 0.000f, 0.048f, 0.048f, 0.032f, 0.82f, 0.58f, 0.16f); // Label / amber liquid
        box(0.0f, 0.00f, 0.132f, 0.022f, 0.022f, 0.044f, 0.26f, 0.48f, 0.20f); // Bottle neck
        box(0.0f, 0.01f, 0.188f, 0.020f, 0.026f, 0.028f, 0.90f, 0.86f, 0.76f); // Cloth rag wick
        box(0.0f, 0.01f, 0.236f, 0.030f, 0.030f, 0.044f, 1.00f, 0.46f, 0.08f); // Outer orange flame
        box(0.0f, 0.01f, 0.260f, 0.018f, 0.018f, 0.028f, 1.00f, 0.92f, 0.22f); // Bright yellow core
        muzzleFlash = 0.0f;
    } else if (kind == WK_STICKY) {
        // Chunky N64 Sticky Bomb / C4 brick cleanly proud of the glove with bright red/green LEDs!
        box(0.0f,    0.02f,  0.022f, 0.062f, 0.040f, 0.082f, 0.20f, 0.22f, 0.24f); // C4 main brick
        box(0.0f,    0.02f, -0.020f, 0.066f, 0.044f, 0.014f, 0.10f, 0.10f, 0.11f); // Lower strap
        box(0.0f,    0.02f,  0.062f, 0.066f, 0.044f, 0.014f, 0.10f, 0.10f, 0.11f); // Upper strap
        box(0.0f,    0.062f, 0.030f, 0.032f, 0.014f, 0.036f, 0.14f, 0.15f, 0.17f); // Detonator pad
        box(0.018f,  0.076f, 0.042f, 0.012f, 0.010f, 0.012f, 0.98f, 0.16f, 0.14f); // Red armed LED
        box(-0.018f, 0.076f, 0.042f, 0.012f, 0.010f, 0.012f, 0.20f, 0.94f, 0.30f); // Green status LED
        muzzleFlash = 0.0f;
    } else if (kind == WK_KNIFE) {
        // Chunky N64 combat knife cleanly protruding from the glove!
        box(0.0f, 0.00f, 0.015f, 0.018f, 0.020f, 0.060f, 0.16f, 0.15f, 0.14f); // Handle
        box(0.0f, 0.00f, 0.082f, 0.030f, 0.030f, 0.011f, 0.74f, 0.62f, 0.22f); // Crossguard
        box(0.0f, 0.00f, 0.195f, 0.010f, 0.026f, 0.110f, 0.80f, 0.84f, 0.90f); // Steel blade
        box(0.0f, 0.00f, 0.315f, 0.008f, 0.015f, 0.026f, 0.88f, 0.92f, 0.96f); // Blade tip
        muzzleFlash = 0.0f;
    } else if (kind == WK_MELEE) {
        // Chunky N64 wooden baseball bat / blunt melee weapon cleanly emerging from the glove!
        box(0.0f, 0.00f, 0.000f, 0.020f, 0.020f, 0.090f, 0.15f, 0.15f, 0.16f); // Taped grip
        box(0.0f, 0.00f, 0.200f, 0.026f, 0.026f, 0.125f, 0.68f, 0.44f, 0.20f); // Wood shaft
        box(0.0f, 0.00f, 0.425f, 0.038f, 0.038f, 0.145f, 0.76f, 0.50f, 0.24f); // Heavy barrel
        muzzleFlash = 0.0f;
    } else { // WK_RIFLE
        box(0.0f, -0.01f, -0.020f, 0.021f, 0.030f, 0.055f, 0.15f, 0.15f, 0.17f); // Pistol grip
        box(0.0f, -0.14f,  0.025f, 0.022f, 0.110f, 0.040f, 0.17f, 0.17f, 0.19f); // Stock
        box(0.0f,  0.08f,  0.048f, 0.026f, 0.135f, 0.038f, 0.22f, 0.24f, 0.27f); // Receiver
        box(0.0f,  0.14f, -0.045f, 0.017f, 0.032f, 0.072f, 0.14f, 0.14f, 0.16f); // Curved mag
        box(0.0f,  0.27f,  0.046f, 0.025f, 0.105f, 0.028f, 0.18f, 0.19f, 0.21f); // Handguard
        box(0.0f,  0.44f,  0.052f, 0.014f, 0.095f, 0.014f, 0.34f, 0.36f, 0.40f); // Barrel + brake
        box(0.0f,  0.08f,  0.102f, 0.017f, 0.065f, 0.020f, 0.15f, 0.15f, 0.18f); // Carry optic
        barrelTipY = 0.56f; barrelTipZ = 0.052f;
    }

    // Crisp bright muzzle flash burst when shooting!
    if (muzzleFlash > 0.12f) {
        float mf = muzzleFlash * sc;
        V tip = gripPos + gF * (barrelTipY * sc) + gU * (barrelTipZ * sc);
        emitBox(tip + gF * (0.04f * mf), gR, gF, gU, 0.042f * mf, 0.095f * mf, 0.042f * mf,
                1.0f, 0.88f, 0.25f, originWorld, outPos, outNorm, outCol, outUv, scaleS, triCursor);
        emitBox(tip + gF * (0.02f * mf), gR, gF, gU, 0.085f * mf, 0.032f * mf, 0.085f * mf,
                1.0f, 0.58f, 0.10f, originWorld, outPos, outNorm, outCol, outUv, scaleS, triCursor);
    }
}

void emitDuffelBagMesh(int variant, V center, V bR, V bF, V bU, float sc,
                       V originWorld, float* outPos, float* outNorm, float* outCol, float* outUv,
                       float scaleS, uint32_t& triCursor) {
    auto box = [&](float x, float y, float z, float hx, float hy, float hz, float r, float g, float b) {
        V p = center + bR * (x * sc) + bF * (y * sc) + bU * (z * sc);
        emitBox(p, bR, bF, bU, hx * sc, hy * sc, hz * sc, r, g, b,
                originWorld, outPos, outNorm, outCol, outUv, scaleS, triCursor);
    };
    // Variant 0 = classic black tactical heist duffel; Variant 1 = dark olive-green loot duffel!
    float br = (variant == 0) ? 0.13f : 0.15f;
    float bg = (variant == 0) ? 0.14f : 0.21f;
    float bb = (variant == 0) ? 0.16f : 0.14f;
    box(0.00f,  0.00f,  0.00f, 0.115f, 0.215f, 0.115f, br, bg, bb);                         // Main chunky duffel body
    box(0.00f, -0.220f, 0.00f, 0.098f, 0.028f, 0.098f, br + 0.05f, bg + 0.05f, bb + 0.06f); // Rear end cap
    box(0.00f,  0.220f, 0.00f, 0.098f, 0.028f, 0.098f, br + 0.05f, bg + 0.05f, bb + 0.06f); // Front end cap
    box(0.00f, -0.095f, 0.00f, 0.123f, 0.022f, 0.123f, 0.07f, 0.07f, 0.08f);                // Compression strap 1
    box(0.00f,  0.095f, 0.00f, 0.123f, 0.022f, 0.123f, 0.07f, 0.07f, 0.08f);                // Compression strap 2
    box(0.00f,  0.00f,  0.124f, 0.022f, 0.170f, 0.012f, 0.86f, 0.72f, 0.20f);               // Gold heist zipper strip!
    box(0.118f, 0.00f, -0.01f, 0.020f, 0.125f, 0.062f, br + 0.06f, bg + 0.06f, bb + 0.07f); // Outer zip pocket
}

void emitCarriedWeapons(const CarriedWeapons& cw, const AttachFrame& af,
                        float bodyScale, float wepObjScale, bool allowLeftHand, bool allowRightHand,
                        V originWorld, float* outPos, float* outNorm, float* outCol, float* outUv,
                        float scaleS, uint32_t& triCursor) {
    if (!af.valid || !cw.any()) return;
    const float sc = std::clamp(bodyScale, 0.70f, 1.35f);
    const float backGunSc = 0.80f * std::clamp(wepObjScale, 0.65f, 1.25f) * sc;
    const float leftGunSc = 0.88f * std::clamp(wepObjScale, 0.65f, 1.25f) * sc;

    // 1. Primary Back-Slung Weapon (right shoulder -> lower-left hip, laid flat against blue overalls!)
    if (cw.hasBackRight) {
        V gR = vNorm(af.fwd * -1.0f, {0.0f, -1.0f, 0.0f});
        V gF = vOrth(af.right * -0.46f - af.up * 0.89f, gR, af.up * -1.0f);
        V gU = vNorm(vCross(gR, gF), af.up);
        float centerShift = (cw.backRightKind == WK_PISTOL) ? 0.04f : ((cw.backRightKind == WK_HEAVY) ? 0.08f : 0.14f);
        V mount = af.center - af.fwd * (0.175f * sc) + af.right * (0.045f * sc) + af.up * (0.035f * sc) - gF * (centerShift * backGunSc);
        emitWeaponMesh(cw.backRightKind, mount, gR, gF, gU, backGunSc, 0.0f,
                       originWorld, outPos, outNorm, outCol, outUv, scaleS, triCursor);
    }

    // 2. Secondary Back-Slung Weapon (left shoulder -> lower-right hip; 4cm offset behind primary to prevent Z-fighting!)
    if (cw.hasBackLeft) {
        float backDepth = cw.hasBackRight ? 0.220f : 0.175f;
        V gR = vNorm(af.fwd, {0.0f, 1.0f, 0.0f});
        V gF = vOrth(af.right * 0.46f - af.up * 0.89f, gR, af.up * -1.0f);
        V gU = vNorm(vCross(gR, gF), af.up);
        float centerShift = (cw.backLeftKind == WK_PISTOL) ? 0.04f : ((cw.backLeftKind == WK_HEAVY) ? 0.08f : 0.14f);
        V mount = af.center - af.fwd * (backDepth * sc) - af.right * (0.045f * sc) + af.up * (0.035f * sc) - gF * (centerShift * backGunSc);
        emitWeaponMesh(cw.backLeftKind, mount, gR, gF, gU, backGunSc, 0.0f,
                       originWorld, outPos, outNorm, outCol, outUv, scaleS, triCursor);
    }

    // 3. Inactive Weapon Carried in Left Glove (gripped naturally at center of mass, barrel angled down-forward!)
    if (allowLeftHand && cw.hasLeftHand && !cw.hasBagLeftHand) {
        bool isShort = (cw.leftHandKind == WK_PISTOL || cw.leftHandKind == WK_SMG);
        V rawFwd = af.fwd * 0.76f - af.up * 0.56f - af.right * 0.14f + af.lArmDir * 0.22f;
        V gF = vNorm(rawFwd, af.fwd);
        V gU = vOrth(af.up * 0.86f - af.right * 0.36f, gF, af.up);
        V gR = vNorm(vCross(gF, gU), af.right);
        gU = vNorm(vCross(gR, gF), gU);
        float gripShift = isShort ? 0.02f : 0.13f;
        V mount = af.lHand - af.right * (0.020f * sc) - gF * (gripShift * leftGunSc);
        emitWeaponMesh(cw.leftHandKind, mount, gR, gF, gU, leftGunSc, 0.0f,
                       originWorld, outPos, outNorm, outCol, outUv, scaleS, triCursor);
    }

    // 4. N64-Style Heist Duffel Bags (max 2: back/shoulder slung + optional 2nd side-slung or hand-carried!)
    float bagSc = 0.86f * sc;
    int bagsEmitted = 0;
    bool anyBackGun = cw.hasBackRight || cw.hasBackLeft;
    if (cw.backBagCount >= 1 && bagsEmitted < 2) {
        // Bag #1: slung cleanly across back (below red cap, outward from any slung rifles!)
        float bDepth = anyBackGun ? 0.315f : 0.255f;
        V bR = vNorm(af.fwd * -1.0f, {0.0f, -1.0f, 0.0f});
        V bF = vOrth(af.right * 0.86f - af.up * 0.50f, bR, af.right);
        V bU = vNorm(vCross(bR, bF), af.up);
        V bPos = af.center - af.fwd * (bDepth * sc) - af.up * (0.045f * sc);
        emitDuffelBagMesh(0, bPos, bR, bF, bU, bagSc, originWorld, outPos, outNorm, outCol, outUv, scaleS, triCursor);
        bagsEmitted++;
    }
    if (cw.backBagCount >= 2 && bagsEmitted < 2) {
        // Bag #2 (double back/side duffel!): slung stylishly on left side/hip so both bags read clearly!
        V bR = vNorm(af.right * -0.82f - af.fwd * 0.57f, af.right * -1.0f);
        V bF = vOrth(af.fwd * 0.78f - af.up * 0.42f - af.right * 0.46f, bR, af.fwd);
        V bU = vNorm(vCross(bR, bF), af.up);
        V bPos = af.center - af.right * (0.265f * sc) - af.fwd * (0.145f * sc) - af.up * (0.125f * sc);
        emitDuffelBagMesh(1, bPos, bR, bF, bU, bagSc * 0.92f, originWorld, outPos, outNorm, outCol, outUv, scaleS, triCursor);
        bagsEmitted++;
    }
    if (allowLeftHand && cw.hasBagLeftHand && bagsEmitted < 2) {
        // Bag held in left white glove (hanging naturally downward from hand!)
        V bF = vNorm(af.fwd * 0.92f - af.up * 0.25f, af.fwd);
        V bU = vOrth(V{0.0f, 0.0f, 1.0f}, bF, af.up);
        V bR = vNorm(vCross(bF, bU), af.right * -1.0f);
        bU = vNorm(vCross(bR, bF), bU);
        V bPos = af.lHand - af.right * (0.05f * sc) - bU * (0.145f * bagSc);
        emitDuffelBagMesh(bagsEmitted, bPos, bR, bF, bU, bagSc * 0.90f, originWorld, outPos, outNorm, outCol, outUv, scaleS, triCursor);
        bagsEmitted++;
    }
    if (allowRightHand && cw.hasBagRightHand && bagsEmitted < 2) {
        // Bag held in right white glove (when unarmed!)
        V bF = vNorm(af.fwd * 0.92f - af.up * 0.25f, af.fwd);
        V bU = vOrth(V{0.0f, 0.0f, 1.0f}, bF, af.up);
        V bR = vNorm(vCross(bF, bU), af.right);
        bU = vNorm(vCross(bR, bF), bU);
        V bPos = af.rHand + af.right * (0.05f * sc) - bU * (0.145f * bagSc);
        emitDuffelBagMesh(bagsEmitted, bPos, bR, bF, bU, bagSc * 0.90f, originWorld, outPos, outNorm, outCol, outUv, scaleS, triCursor);
        bagsEmitted++;
    }
}

bool buildArmedPose(const MarioRig& rig, const PeachRomModel* peach, ArmedAnimState& st, WepKind wepKind,
                    V footWorld, float pedHeadingRad, V velWorld, float camYawRad, float camPitchRad,
                    bool aiming, bool shooting, bool crouched, bool inCover, float dtSec,
                    float scale, float wepObjScale, float offZ, float offFwd, float offLat,
                    V originWorld, float* outPos, float* outNorm, float* outCol, float* outUv,
                    float scaleS, uint32_t& outTriCount, const CarriedWeapons* carried,
                    bool usePeach) {
    if ((!usePeach && !rig.ready) || (usePeach && (!peach || !peach->ready))) return false;
    const float dt = std::clamp(dtSec, 0.001f, 0.05f);
    const float spd = sqrtf(velWorld.x * velWorld.x + velWorld.y * velWorld.y);
    const bool engaged = aiming || shooting || st.recoil > 0.15f;

    if (!st.init) {
        st.init = true;
        st.bodyYaw = std::isfinite(pedHeadingRad) ? pedHeadingRad : camYawRad;
        st.aimYaw = camYawRad;
        st.aimPitch = std::clamp(camPitchRad, -0.55f, 0.55f);
    }

    auto expK = [dt](float rate) { return 1.0f - expf(-dt * rate); };
    st.aimBlend    += ((engaged ? 1.0f : 0.0f) - st.aimBlend) * expK(13.0f);
    st.crouchBlend += ((crouched ? 1.0f : 0.0f) - st.crouchBlend) * expK(10.0f);
    st.coverBlend  += ((inCover ? 1.0f : 0.0f) - st.coverBlend) * expK(10.0f);
    const float tgtMove = std::clamp(spd / 3.2f, 0.0f, 1.35f);
    st.moveBlend   += (tgtMove - st.moveBlend) * expK(11.0f);
    st.breathePhase += dt * 2.4f;
    if (st.breathePhase > 62.83f) st.breathePhase -= 62.83f;
    if (spd > 0.15f) {
        st.walkPhase += dt * std::clamp(spd * 2.9f, 3.5f, 13.0f);
        if (st.walkPhase > 62.83f) st.walkPhase -= 62.83f;
    }
    if (shooting) {
        st.recoil = 1.0f;
        st.muzzleFlash = 1.0f;
    } else {
        st.recoil *= expf(-dt * 15.0f);
        st.muzzleFlash *= expf(-dt * 26.0f);
    }

    // Smooth body yaw & aim yaw/pitch (no abrupt snaps!)
    const float tgtAimYaw = camYawRad;
    const float tgtAimPitch = std::clamp(camPitchRad, -0.58f, 0.58f);
    const float tgtBodyYaw = engaged
        ? wrapPi(camYawRad - (wepKind == WK_PISTOL ? 0.14f : 0.26f) * st.aimBlend)
        : (spd > 0.35f ? atan2f(-velWorld.x, velWorld.y) : (std::isfinite(pedHeadingRad) ? pedHeadingRad : st.bodyYaw));
    st.bodyYaw  = lerpAngle(st.bodyYaw,  tgtBodyYaw,  expK(engaged ? 18.0f : 11.0f));
    st.aimYaw   = lerpAngle(st.aimYaw,   tgtAimYaw,   expK(24.0f));
    st.aimPitch += (tgtAimPitch - st.aimPitch) * expK(18.0f);

    const V bodyFwd   = {-sinf(st.bodyYaw), cosf(st.bodyYaw), 0.0f};
    const V bodyRight = {cosf(st.bodyYaw),  sinf(st.bodyYaw), 0.0f};
    const V upWorld   = {0.0f, 0.0f, 1.0f};

    // Decompose velocity into body-local forward & strafe components for natural walk/strafe animation
    const float rawFwd   = velWorld.x * bodyFwd.x   + velWorld.y * bodyFwd.y;
    const float rawRight = velWorld.x * bodyRight.x + velWorld.y * bodyRight.y;
    st.localFwd   += (std::clamp(rawFwd / 3.5f, -1.0f, 1.2f) - st.localFwd) * expK(12.0f);
    st.localRight += (std::clamp(rawRight / 3.5f, -1.0f, 1.0f) - st.localRight) * expK(12.0f);

    const float moveAmt = std::clamp(st.moveBlend, 0.0f, 1.0f);
    const float walkBob = (fabsf(sinf(st.walkPhase)) * 0.042f - 0.015f) * moveAmt;
    const float breathe = sinf(st.breathePhase) * 0.008f;

    // 1. Pelvis & Torso (proud, grounded Mario/Peach posture; cute bent-knee crouch with head cleanly upright!)
    const float lButtTorso = usePeach ? LP_BUTT_TORSO : L_BUTT_TORSO;
    const float lTorsoHead = usePeach ? LP_TORSO_HEAD : L_TORSO_HEAD;
    const float lUpperArm  = usePeach ? LP_UPPER_ARM  : L_UPPER_ARM;
    const float lForearm   = usePeach ? LP_FOREARM    : L_FOREARM;
    const float lHandPalm  = usePeach ? LP_HAND_PALM  : L_HAND_PALM;
    const float pelH = ((usePeach ? LP_SKIRT_DROP : 0.435f) - (usePeach ? 0.165f : 0.135f) * st.crouchBlend + walkBob + breathe) * scale;
    const V mPelvis = footWorld + V{0.0f, 0.0f, pelH} + bodyRight * (sinf(st.walkPhase) * 0.022f * moveAmt * scale);

    // Subtle athletic forward lean (and crisp kickback when firing!)
    const float torsoLean = 0.05f + 0.07f * st.aimBlend + 0.14f * st.crouchBlend - 0.10f * st.recoil;
    const float torsoTwist = wrapPi(st.aimYaw - st.bodyYaw) * (0.25f + 0.65f * st.aimBlend);
    const float tYaw = wrapPi(st.bodyYaw + torsoTwist);
    const V tFwdFlat = {-sinf(tYaw), cosf(tYaw), 0.0f};
    const V tRight   = {cosf(tYaw),  sinf(tYaw), 0.0f};
    const V torsoUp  = vNorm(upWorld * cosf(torsoLean) + tFwdFlat * sinf(torsoLean), upWorld);
    const V torsoFwd = vNorm(vCross(torsoUp, tRight), tFwdFlat);

    // Head tracks aim yaw + gentle pitch (NEVER clips into cap/crown or floor!)
    const float hYaw = lerpAngle(tYaw, st.aimYaw, 0.35f + 0.65f * st.aimBlend);
    const float hPitch = std::clamp(st.aimPitch * (0.30f + 0.45f * st.aimBlend) + 0.05f * st.recoil, -0.35f, 0.42f);
    const V hFwd   = vNorm(V{-sinf(hYaw) * cosf(hPitch), cosf(hYaw) * cosf(hPitch), sinf(hPitch)}, torsoFwd);
    const V hRight = vNorm(vCross(hFwd, upWorld), tRight);
    const V hUp    = vNorm(vCross(hRight, hFwd), upWorld);

    V jPos[P_COUNT]{};
    Basis jBas[P_COUNT]{};

    jPos[P_BUTT] = mPelvis;
    jBas[P_BUTT] = makeBasis(upWorld, bodyFwd);

    jPos[P_TORSO] = jPos[P_BUTT] + upWorld * (lButtTorso * scale);
    jBas[P_TORSO] = makeBasis(torsoUp, torsoFwd);

    jPos[P_HEAD] = jPos[P_TORSO] + torsoUp * (lTorsoHead * scale);
    jBas[P_HEAD] = makeBasis(hUp, hFwd);

    // Shoulders
    if (usePeach) {
        jPos[P_L_ARM] = jPos[P_TORSO] + torsoUp * (63.0f * PEACH_UNIT * scale) - tRight * (84.0f * PEACH_UNIT * scale);
        jPos[P_R_ARM] = jPos[P_TORSO] + torsoUp * (63.0f * PEACH_UNIT * scale) + tRight * (84.0f * PEACH_UNIT * scale);
    } else {
        jPos[P_L_ARM] = jPos[P_TORSO] + torsoUp * (0.1675f * scale) - tRight * (0.1975f * scale) - torsoFwd * (0.025f * scale);
        jPos[P_R_ARM] = jPos[P_TORSO] + torsoUp * (0.1700f * scale) + tRight * (0.1975f * scale) - torsoFwd * (0.025f * scale);
    }

    // 2. Smooth 2-Bone IK Mario Legs (athletic shooting stance + bouncy walk/strafe + cute crouch!)
    const V lHip = mPelvis + upWorld * (0.0325f * scale) - bodyRight * (0.1050f * scale) - bodyFwd * (0.020f * scale);
    const V rHip = mPelvis + upWorld * (0.0325f * scale) + bodyRight * (0.1050f * scale) - bodyFwd * (0.020f * scale);

    const float stanceW = (0.115f + 0.035f * st.crouchBlend + 0.020f * st.aimBlend) * scale;
    const float stanceStagger = (0.065f * st.aimBlend + 0.055f * st.crouchBlend) * scale;
    const float sL = sinf(st.walkPhase), cL = cosf(st.walkPhase);
    const float sR = sinf(st.walkPhase + kPi), cR = cosf(st.walkPhase + kPi);
    const float strideLen = (0.23f - 0.05f * st.crouchBlend) * scale;
    const float liftH = (0.115f - 0.035f * st.crouchBlend) * moveAmt * scale;

    const V lFootTgt = footWorld + V{0.0f, 0.0f, L_FOOT_SOLE * scale + std::max(0.0f, cL) * liftH}
                     - bodyRight * stanceW + bodyFwd * stanceStagger
                     + bodyFwd * (sL * strideLen * st.localFwd) + bodyRight * (sL * strideLen * 0.75f * st.localRight);
    const V rFootTgt = footWorld + V{0.0f, 0.0f, L_FOOT_SOLE * scale + std::max(0.0f, cR) * liftH}
                     + bodyRight * stanceW - bodyFwd * stanceStagger
                     + bodyFwd * (sR * strideLen * st.localFwd) + bodyRight * (sR * strideLen * 0.75f * st.localRight);

    const V lKneeHint = lHip + bodyFwd * (0.35f * scale) - bodyRight * (0.08f * scale);
    const V rKneeHint = rHip + bodyFwd * (0.35f * scale) + bodyRight * (0.08f * scale);
    V lKnee{}, lAnk{}, rKnee{}, rAnk{};
    MarioRig::solveLegIK(lHip, lFootTgt, lKneeHint, L_THIGH * scale, L_SHIN * scale, lKnee, lAnk);
    MarioRig::solveLegIK(rHip, rFootTgt, rKneeHint, L_THIGH * scale, L_SHIN * scale, rKnee, rAnk);

    jPos[P_L_THIGH] = lHip; jPos[P_L_SHIN] = lKnee; jPos[P_L_FOOT] = lAnk;
    jBas[P_L_THIGH] = makeBasis(lKnee - lHip, bodyRight, bodyFwd);
    jBas[P_L_SHIN]  = makeBasis(lAnk - lKnee, bodyRight, bodyFwd);
    jBas[P_L_FOOT]  = makeBasis(upWorld, bodyFwd);

    jPos[P_R_THIGH] = rHip; jPos[P_R_SHIN] = rKnee; jPos[P_R_FOOT] = rAnk;
    jBas[P_R_THIGH] = makeBasis(rKnee - rHip, bodyRight, bodyFwd);
    jBas[P_R_SHIN]  = makeBasis(rAnk - rKnee, bodyRight, bodyFwd);
    jBas[P_R_FOOT]  = makeBasis(upWorld, bodyFwd);

    // 3. Gun / Throwable / Melee Anchor & Orientation — cleanly below nose & cap/crown!
    const bool isThrown = (wepKind == WK_GRENADE || wepKind == WK_MOLOTOV || wepKind == WK_STICKY);
    const bool isMeleeW = (wepKind == WK_KNIFE || wepKind == WK_MELEE);
    const bool isOneHand = isThrown || isMeleeW;
    const float gunPitch = isOneHand
        ? (st.aimPitch * 0.45f * st.aimBlend + (isThrown ? 0.18f * st.aimBlend : 0.22f))
        : (st.aimPitch * st.aimBlend + (wepKind == WK_HEAVY ? 0.04f : -0.05f) * (1.0f - st.aimBlend) + 0.11f * st.recoil);
    const float hipAngOff = (wepKind == WK_PISTOL || isOneHand) ? 0.05f : (wepKind == WK_HEAVY ? 0.0f : 0.42f);
    const float gunYaw = wrapPi(lerpAngle(wrapPi(tYaw + hipAngOff), st.aimYaw, st.aimBlend));
    const V gF = vNorm(V{-sinf(gunYaw) * cosf(gunPitch), cosf(gunYaw) * cosf(gunPitch), sinf(gunPitch)}, torsoFwd);
    const V gR = vNorm(vCross(gF, upWorld), tRight);
    const V gU = vNorm(vCross(gR, gF), upWorld);

    // Position grip cleanly in front of right chest/shoulder (or raised right side for throwables/melee!)
    const float hipX = isOneHand ? 0.07f : ((wepKind == WK_PISTOL) ? 0.04f : (wepKind == WK_HEAVY ? 0.07f : 0.02f));
    const float hipY = isOneHand ? 0.16f : ((wepKind == WK_PISTOL) ? 0.22f : (wepKind == WK_HEAVY ? 0.12f : 0.22f));
    const float hipZ = isOneHand ? -0.14f : ((wepKind == WK_PISTOL) ? -0.10f : (wepKind == WK_HEAVY ? 0.07f : -0.06f));
    const float aimX = isOneHand ? 0.10f : ((wepKind == WK_PISTOL) ? -0.12f : (wepKind == WK_HEAVY ? 0.06f : -0.02f));
    const float aimY = isOneHand ? 0.22f : ((wepKind == WK_PISTOL) ? 0.30f : (wepKind == WK_HEAVY ? 0.14f : 0.25f));
    const float aimZ = isOneHand ? 0.05f : ((wepKind == WK_PISTOL) ? -0.01f : (wepKind == WK_HEAVY ? 0.08f : -0.01f));

    const float gx = hipX + (aimX - hipX) * st.aimBlend + offLat;
    const float gy = hipY + (aimY - hipY) * st.aimBlend + offFwd;
    const float gz = hipZ + (aimZ - hipZ) * st.aimBlend + offZ;

    // Subtle alive walk sway when hip-walking (stabilizes cleanly when aiming!)
    const float swayAmt = (1.0f - 0.75f * st.aimBlend) * moveAmt * scale;
    const V gunSway = tRight * (sinf(st.walkPhase) * 0.025f * swayAmt) + upWorld * (fabsf(cosf(st.walkPhase)) * 0.018f * swayAmt);
    const float kickDir = isOneHand ? 0.11f : -0.055f; // throw/swing lunges forward; firearms recoil backward!
    const V gunPos = jPos[P_R_ARM] + tRight * (gx * scale) + torsoFwd * (gy * scale) + upWorld * (gz * scale)
                   + gunSway + gF * (kickDir * st.recoil * scale);

    // 4. Natural Elbows-Down 2-Bone Arm IK!
    const V rElbowHint = jPos[P_R_ARM] + tRight * (0.24f * scale) - upWorld * (0.30f * scale) - torsoFwd * (0.08f * scale);
    const V lElbowHint = jPos[P_L_ARM] - tRight * (0.24f * scale) - upWorld * (0.30f * scale) - torsoFwd * (0.06f * scale);

    const V rHandTgt = gunPos;
    const float foreDist = (wepKind == WK_PISTOL) ? 0.03f : (wepKind == WK_SMG ? 0.15f : (wepKind == WK_HEAVY ? 0.19f : 0.22f));
    const V lHandGunTgt = gunPos + gF * (foreDist * wepObjScale * scale)
                        - gR * ((wepKind == WK_PISTOL ? 0.03f : 0.015f) * scale)
                        - gU * (0.015f * scale);
    // For 1H throwables/melee, keep left arm naturally free; for pistol, blend to 2H support grip when aiming!
    const V lHandSwingTgt = jPos[P_L_ARM] - tRight * (0.06f * scale) - upWorld * (0.26f * scale)
                          + bodyFwd * ((-sL * 0.16f * moveAmt + 0.05f) * scale);
    const float lGunBlend = isOneHand ? 0.0f : ((wepKind == WK_PISTOL) ? st.aimBlend : 1.0f);
    const V lHandTgt = lHandSwingTgt + (lHandGunTgt - lHandSwingTgt) * lGunBlend;

    auto reachScale = [&](V sh, V tgt) -> float {
        float d = (tgt - sh).len();
        float baseReach = (lUpperArm + lForearm + lHandPalm * 0.72f) * scale;
        return (d > baseReach && baseReach > 0.05f) ? (scale * std::clamp(d / baseReach, 1.0f, 1.18f)) : scale;
    };
    const float rArmSc = reachScale(jPos[P_R_ARM], rHandTgt);
    const float lArmSc = reachScale(jPos[P_L_ARM], lHandTgt);

    V rEl{}, rWr{}, rDir{};
    MarioRig::solveArmIK(jPos[P_R_ARM], rHandTgt, rElbowHint, lUpperArm * rArmSc, lForearm * rArmSc, lHandPalm * scale, rEl, rWr, rDir);
    jPos[P_R_FORE] = rEl; jPos[P_R_HAND] = rWr;
    jBas[P_R_ARM]  = makeBasis(rEl - jPos[P_R_ARM], torsoUp, torsoFwd);
    jBas[P_R_FORE] = makeBasis(rDir, torsoUp, torsoFwd);
    jBas[P_R_HAND] = makeBasis(rDir, torsoUp, torsoFwd);

    V lEl{}, lWr{}, lDir{};
    MarioRig::solveArmIK(jPos[P_L_ARM], lHandTgt, lElbowHint, lUpperArm * lArmSc, lForearm * lArmSc, lHandPalm * scale, lEl, lWr, lDir);
    jPos[P_L_FORE] = lEl; jPos[P_L_HAND] = lWr;
    jBas[P_L_ARM]  = makeBasis(lEl - jPos[P_L_ARM], torsoUp, torsoFwd);
    jBas[P_L_FORE] = makeBasis(lDir, torsoUp, torsoFwd);
    jBas[P_L_HAND] = makeBasis(lDir, torsoUp, torsoFwd);

    // 5. Emit Mario/Peach triangles + N64-style 3D weapon triangles directly into the same D3D12 buffer!
    uint32_t triCursor = 0;
    if (usePeach) {
        MarioRig::emitPeachParts(*peach, jPos, jBas, scale, lArmSc, rArmSc, false,
                                 footWorld.z, st.localFwd * 0.12f * moveAmt,
                                 originWorld, outPos, outNorm, outCol, outUv, scaleS, triCursor);
    } else {
        rig.emitMarioParts(jPos, jBas, scale, lArmSc, rArmSc,
                           originWorld, outPos, outNorm, outCol, outUv, scaleS, triCursor);
    }

    // Offset small/throwable/melee items cleanly OUT of oversized white N64 glove!
    const V itemPos = gunPos + itemGloveOffset(wepKind, gF, gU, usePeach, scale);
    emitWeaponMesh(wepKind, itemPos, gR, gF, gU, wepObjScale * scale, st.muzzleFlash,
                   originWorld, outPos, outNorm, outCol, outUv, scaleS, triCursor);

    if (carried && carried->any()) {
        AttachFrame af{};
        af.center  = jPos[P_TORSO] + torsoUp * (0.05f * scale);
        af.right   = tRight;
        af.fwd     = torsoFwd;
        af.up      = torsoUp;
        af.lHand   = jPos[P_L_HAND] + jBas[P_L_HAND].u * (lHandPalm * 0.55f * scale);
        af.lArmDir = jBas[P_L_HAND].u;
        af.rHand   = jPos[P_R_HAND] + jBas[P_R_HAND].u * (lHandPalm * 0.55f * scale);
        af.rArmDir = jBas[P_R_HAND].u;
        af.valid   = true;
        // Only mount left-hand inactive weapon when left glove isn't gripping the active weapon!
        const bool allowLeft = isOneHand || ((wepKind == WK_PISTOL) && (st.aimBlend < 0.35f));
        emitCarriedWeapons(*carried, af, scale, wepObjScale, allowLeft, false,
                           originWorld, outPos, outNorm, outCol, outUv, scaleS, triCursor);
    }
    outTriCount = triCursor;
    return true;
}

} // namespace v64::rig
