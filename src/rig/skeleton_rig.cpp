#include "rig/skeleton_rig.h"
#include <algorithm>
#include <cmath>

namespace v64::rig {

bool MarioRig::captureFromAPose(const float* pos, const float* norm, const float* col, const float* uv,
                                uint32_t triCount, float scaleS) {
    if (!pos || !norm || !col || !uv || triCount != (uint32_t)TOTAL_TRIS || scaleS <= 1e-6f) return false;

    // Exact A-pose joint centers verified against geo.inc.c & probe_rig:
    restJoint[P_BUTT]    = {  0.000f,  0.000f, 0.520f };
    restJoint[P_TORSO]   = {  0.000f,  0.000f, 0.690f };
    restJoint[P_HEAD]    = {  0.000f,  0.000f, 0.908f };
    restJoint[P_L_ARM]   = { -0.198f, -0.025f, 0.858f };
    restJoint[P_L_FORE]  = { -0.313f, -0.040f, 0.743f };
    restJoint[P_L_HAND]  = { -0.415f, -0.055f, 0.635f };
    restJoint[P_R_ARM]   = { +0.198f, -0.025f, 0.858f };
    restJoint[P_R_FORE]  = { +0.313f, -0.040f, 0.743f };
    restJoint[P_R_HAND]  = { +0.415f, -0.055f, 0.635f };
    restJoint[P_L_THIGH] = { -0.105f, -0.020f, 0.520f };
    restJoint[P_L_SHIN]  = { -0.120f, -0.010f, 0.298f };
    restJoint[P_L_FOOT]  = { -0.125f, -0.010f, 0.130f };
    restJoint[P_R_THIGH] = { +0.105f, -0.020f, 0.520f };
    restJoint[P_R_SHIN]  = { +0.120f, -0.010f, 0.298f };
    restJoint[P_R_FOOT]  = { +0.125f, -0.010f, 0.130f };

    const V fwd = {0.0f, 1.0f, 0.0f};
    const V up = {0.0f, 0.0f, 1.0f};
    const V right = {1.0f, 0.0f, 0.0f};

    restBasis[P_BUTT]    = makeBasis(up, fwd);
    restBasis[P_TORSO]   = makeBasis(up, fwd);
    restBasis[P_HEAD]    = makeBasis(up, fwd);
    // Arms use +Z (up) as roll hint so forward steering-wheel arms never hit a gimbal flip!
    restBasis[P_L_ARM]   = makeBasis(restJoint[P_L_FORE] - restJoint[P_L_ARM],  up, fwd);
    restBasis[P_L_FORE]  = makeBasis(restJoint[P_L_HAND] - restJoint[P_L_FORE], up, fwd);
    restBasis[P_L_HAND]  = makeBasis(restJoint[P_L_HAND] - restJoint[P_L_FORE], up, fwd);
    restBasis[P_R_ARM]   = makeBasis(restJoint[P_R_FORE] - restJoint[P_R_ARM],  up, fwd);
    restBasis[P_R_FORE]  = makeBasis(restJoint[P_R_HAND] - restJoint[P_R_FORE], up, fwd);
    restBasis[P_R_HAND]  = makeBasis(restJoint[P_R_HAND] - restJoint[P_R_FORE], up, fwd);
    // Legs use +X (right) as roll hint so standing, sprinting, and seated car thighs never gimbal-flip!
    restBasis[P_L_THIGH] = makeBasis(restJoint[P_L_SHIN] - restJoint[P_L_THIGH], right, fwd);
    restBasis[P_L_SHIN]  = makeBasis(restJoint[P_L_FOOT] - restJoint[P_L_SHIN],  right, fwd);
    restBasis[P_L_FOOT]  = makeBasis(up, fwd);
    restBasis[P_R_THIGH] = makeBasis(restJoint[P_R_SHIN] - restJoint[P_R_THIGH], right, fwd);
    restBasis[P_R_SHIN]  = makeBasis(restJoint[P_R_FOOT] - restJoint[P_R_SHIN],  right, fwd);
    restBasis[P_R_FOOT]  = makeBasis(up, fwd);

    const float invS = 1.0f / scaleS;
    for (int p = 0; p < P_COUNT; ++p) {
        const V j0 = restJoint[p];
        const Basis b = restBasis[p];
        const int v0 = PART_TRI_START[p] * 3;
        const int vn = PART_TRI_COUNT[p] * 3;
        for (int i = v0; i < v0 + vn; ++i) {
            V wp = { pos[3 * i] * invS, -pos[3 * i + 2] * invS, pos[3 * i + 1] * invS };
            V wn = vNorm({ norm[3 * i], -norm[3 * i + 2], norm[3 * i + 1] }, up);
            V d = wp - j0;
            PartVert& pv = verts[i];
            pv.lu = d.dot(b.u); pv.lv = d.dot(b.v); pv.lw = d.dot(b.w);
            pv.nu = wn.dot(b.u); pv.nv = wn.dot(b.v); pv.nw = wn.dot(b.w);
            pv.r = col[3 * i]; pv.g = col[3 * i + 1]; pv.b = col[3 * i + 2];
            pv.u = uv[2 * i];  pv.v = uv[2 * i + 1];
        }
    }
    ready = true;
    return true;
}

void MarioRig::solveArmIK(V sh, V targetHand, V elbowHint, float l1, float l2, float palmLen,
                          V& outEl, V& outWr, V& outHandDir) {
    V toT = targetHand - sh;
    float dist = toT.len();
    if (dist < 1e-4f) {
        outEl = sh + V{0.0f, 0.0f, -l1};
        outWr = outEl + V{0.0f, l2, 0.0f};
        outHandDir = {0.0f, 1.0f, 0.0f};
        return;
    }
    V dirT = toT * (1.0f / dist);
    // Target the wrist slightly short of the palm center along the incoming forearm direction
    float effTargetDist = std::clamp(dist - palmLen * 0.75f, fabsf(l1 - l2) + 0.015f, (l1 + l2) * 0.992f);
    float cosA = std::clamp((l1 * l1 + effTargetDist * effTargetDist - l2 * l2) / (2.0f * l1 * effTargetDist), -1.0f, 1.0f);
    float sinA = sqrtf(std::max(0.0f, 1.0f - cosA * cosA));
    V poleDir = vOrth(elbowHint - sh, dirT, V{0.0f, 0.0f, -1.0f});
    outEl = sh + dirT * (l1 * cosA) + poleDir * (l1 * sinA);
    V wristTarget = sh + dirT * effTargetDist;
    outHandDir = vNorm(wristTarget - outEl, dirT);
    outWr = outEl + outHandDir * l2;
}

void MarioRig::solveLegIK(V hip, V ankleTarget, V kneeHint, float l1, float l2,
                          V& outKnee, V& outAnkle) {
    V toT = ankleTarget - hip;
    float d = toT.len();
    float maxD = (l1 + l2) * 0.992f;
    float minD = fabsf(l1 - l2) + 0.03f;
    float effD = std::clamp(d, minD, maxD);
    V dirT = vNorm(toT, V{0.0f, 0.0f, -1.0f});
    float cosA = std::clamp((l1 * l1 + effD * effD - l2 * l2) / (2.0f * l1 * effD), -1.0f, 1.0f);
    float sinA = sqrtf(std::max(0.0f, 1.0f - cosA * cosA));
    V pole = vOrth(kneeHint - hip, dirT, V{0.0f, 1.0f, 0.0f});
    outKnee = hip + dirT * (l1 * cosA) + pole * (l1 * sinA);
    outAnkle = hip + dirT * effD;
}

float MarioRig::resolveFootGround(const GtaPose& gp, float groundZ) {
    float boneGround = std::min(gp.b[GB_L_FT].z, gp.b[GB_R_FT].z) - 0.08f;
    if (std::isfinite(boneGround)) {
        if (std::isfinite(groundZ) && fabsf(boneGround - groundZ) < 0.35f) return boneGround;
        return boneGround;
    }
    return std::isfinite(groundZ) ? groundZ : (gp.b[GB_PELVIS].z - 0.90f);
}

V MarioRig::partCenter(const float* smPos, PartId pid, V originWorld, float scaleS) {
    const int v0 = PART_TRI_START[pid] * 3;
    const int vn = PART_TRI_COUNT[pid] * 3;
    V sum{0.0f, 0.0f, 0.0f};
    for (int i = v0; i < v0 + vn; ++i) {
        sum.x += smPos[3 * i];
        sum.y += -smPos[3 * i + 2];
        sum.z += smPos[3 * i + 1];
    }
    const float inv = 1.0f / (float(vn) * scaleS);
    return originWorld + sum * inv;
}

void MarioRig::emitMarioParts(const V jPos[P_COUNT], const Basis jBas[P_COUNT],
                              float scale, float lArmScale, float rArmScale,
                              V originWorld, float* outPos, float* outNorm, float* outCol, float* outUv,
                              float scaleS, uint32_t& triCursor) const {
    if (triCursor + (uint32_t)TOTAL_TRIS > MAX_TRIS_CAP) return;
    const uint32_t baseV = triCursor * 3u;

    for (int p = 0; p < P_COUNT; ++p) {
        const V jp = jPos[p];
        const Basis& b = jBas[p];
        float ps = scale;
        if (p == P_L_ARM || p == P_L_FORE) ps = lArmScale;
        else if (p == P_R_ARM || p == P_R_FORE) ps = rArmScale;

        // Precompute per-part SM64-swizzled scaled origin & basis vectors OUTSIDE the vertex loop!
        // SM64 (x, y, z) = ((wx - ox)*S, (wz - oz)*S, -(wy - oy)*S)
        const float oX = (jp.x - originWorld.x) * scaleS;
        const float oY = (jp.z - originWorld.z) * scaleS;
        const float oZ = -(jp.y - originWorld.y) * scaleS;

        const float pS = ps * scaleS;
        const float uPX = b.u.x * pS, uPY = b.u.z * pS, uPZ = -b.u.y * pS;
        const float vPX = b.v.x * pS, vPY = b.v.z * pS, vPZ = -b.v.y * pS;
        const float wPX = b.w.x * pS, wPY = b.w.z * pS, wPZ = -b.w.y * pS;

        const float uNX = b.u.x, uNY = b.u.z, uNZ = -b.u.y;
        const float vNX = b.v.x, vNY = b.v.z, vNZ = -b.v.y;
        const float wNX = b.w.x, wNY = b.w.z, wNZ = -b.w.y;

        const int v0 = PART_TRI_START[p] * 3;
        const int vn = PART_TRI_COUNT[p] * 3;
        const PartVert* src = verts + v0;
        float* pDst = outPos  + 3u * (baseV + (uint32_t)v0);
        float* nDst = outNorm + 3u * (baseV + (uint32_t)v0);
        float* cDst = outCol  + 3u * (baseV + (uint32_t)v0);
        float* tDst = outUv   + 2u * (baseV + (uint32_t)v0);

        for (int i = 0; i < vn; ++i) {
            const PartVert& pv = src[i];
            pDst[0] = oX + uPX * pv.lu + vPX * pv.lv + wPX * pv.lw;
            pDst[1] = oY + uPY * pv.lu + vPY * pv.lv + wPY * pv.lw;
            pDst[2] = oZ + uPZ * pv.lu + vPZ * pv.lv + wPZ * pv.lw;

            nDst[0] = uNX * pv.nu + vNX * pv.nv + wNX * pv.nw;
            nDst[1] = uNY * pv.nu + vNY * pv.nv + wNY * pv.nw;
            nDst[2] = uNZ * pv.nu + vNZ * pv.nv + wNZ * pv.nw;

            cDst[0] = pv.r;
            cDst[1] = pv.g;
            cDst[2] = pv.b;

            tDst[0] = pv.u;
            tDst[1] = pv.v;

            pDst += 3;
            nDst += 3;
            cDst += 3;
            tDst += 2;
        }
    }
    triCursor += (uint32_t)TOTAL_TRIS;
}

void MarioRig::emitPeachParts(const PeachRomModel& peach, const V jPos[P_COUNT], const Basis jBas[P_COUNT],
                              float scale, float lArmScale, float rArmScale, bool inVehicle,
                              float floorZ, float skirtTilt,
                              V originWorld, float* outPos, float* outNorm, float* outCol, float* outUv,
                              float scaleS, uint32_t& triCursor) {
    if (!peach.ready) return;
    const float u0  = PEACH_UNIT * scale;
    const float uLA = PEACH_UNIT * lArmScale;
    const float uRA = PEACH_UNIT * rArmScale;

    auto emitPart = [&](PeachPartId pid, V jp, V bU, V bV, V bW, float scU, float scV, float scW) {
        const auto& vertsP = peach.parts[pid];
        const uint32_t nTris = (uint32_t)(vertsP.size() / 3);
        if (nTris == 0 || triCursor + nTris > MAX_TRIS_CAP) return;

        // Precompute per-part SM64-swizzled scaled origin & basis vectors OUTSIDE the vertex loop!
        // Normals in PeachVert are already unit-length and (bU, bV, bW) is strictly orthonormal,
        // eliminating 2,328 redundant sqrtf + divisions per frame!
        const float oX = (jp.x - originWorld.x) * scaleS;
        const float oY = (jp.z - originWorld.z) * scaleS;
        const float oZ = -(jp.y - originWorld.y) * scaleS;

        const float sU = scU * scaleS;
        const float sV = scV * scaleS;
        const float sW = scW * scaleS;

        const float uPX = bU.x * sU, uPY = bU.z * sU, uPZ = -bU.y * sU;
        const float vPX = bV.x * sV, vPY = bV.z * sV, vPZ = -bV.y * sV;
        const float wPX = bW.x * sW, wPY = bW.z * sW, wPZ = -bW.y * sW;

        const float uNX = bU.x, uNY = bU.z, uNZ = -bU.y;
        const float vNX = bV.x, vNY = bV.z, vNZ = -bV.y;
        const float wNX = bW.x, wNY = bW.z, wNZ = -bW.y;

        const uint32_t nVerts = nTris * 3u;
        const uint32_t baseV = triCursor * 3u;
        const PeachVert* src = vertsP.data();
        float* pDst = outPos  + 3u * baseV;
        float* nDst = outNorm + 3u * baseV;
        float* cDst = outCol  + 3u * baseV;
        float* tDst = outUv   + 2u * baseV;

        for (uint32_t i = 0; i < nVerts; ++i) {
            const PeachVert& pv = src[i];
            pDst[0] = oX + uPX * pv.lx + vPX * pv.ly + wPX * pv.lz;
            pDst[1] = oY + uPY * pv.lx + vPY * pv.ly + wPY * pv.lz;
            pDst[2] = oZ + uPZ * pv.lx + vPZ * pv.ly + wPZ * pv.lz;

            nDst[0] = uNX * pv.nx + vNX * pv.ny + wNX * pv.nz;
            nDst[1] = uNY * pv.nx + vNY * pv.ny + wNY * pv.nz;
            nDst[2] = uNZ * pv.nx + vNZ * pv.ny + wNZ * pv.nz;

            cDst[0] = pv.r;
            cDst[1] = pv.g;
            cDst[2] = pv.b;

            tDst[0] = pv.u;
            tDst[1] = pv.v;

            pDst += 3;
            nDst += 3;
            cDst += 3;
            tDst += 2;
        }
        triCursor += nTris;
    };

    // 1. Hips & Skirt (exact SM64 group10_geo 0x0C00009C hierarchy!)
    emitPart(PP_HIPS, jPos[P_BUTT], jBas[P_BUTT].u, jBas[P_BUTT].v, jBas[P_BUTT].w, u0, u0, u0);
    {
        V skPos = jPos[P_BUTT] - jBas[P_BUTT].u * (23.0f * u0) - jBas[P_BUTT].v * (1.0f * u0);
        V skU = vNorm(jBas[P_BUTT].u * -1.0f + jBas[P_BUTT].v * skirtTilt, jBas[P_BUTT].u * -1.0f);
        V skV = jBas[P_BUTT].w;
        V skW = vNorm(vCross(skU, skV), jBas[P_BUTT].v);
        float availDrop = std::isfinite(floorZ) ? (jPos[P_BUTT].z - floorZ) : (LP_SKIRT_DROP * scale);
        float skAx  = inVehicle ? 0.58f : std::clamp(availDrop / std::max(LP_SKIRT_DROP * scale, 0.1f), 0.54f, 1.00f);
        float skRad = inVehicle ? 0.72f : 1.00f;
        emitPart(PP_SKIRT, skPos, skU, skV, skW, u0 * skAx, u0 * skRad, u0 * skRad);
    }

    // 2. Torso (bodice + sapphire brooch + neck collar)
    emitPart(PP_TORSO, jPos[P_TORSO], jBas[P_TORSO].u, jBas[P_TORSO].v, jBas[P_TORSO].w, u0, u0, u0);

    // 3. Head (original N64 eyes, lips, blonde hair, earrings & golden crown) + Back Hair cascade!
    emitPart(PP_HEAD, jPos[P_HEAD], jBas[P_HEAD].u, jBas[P_HEAD].v, jBas[P_HEAD].w, u0, u0, u0);
    {
        V hairPos = jPos[P_HEAD] + jBas[P_HEAD].u * (38.0f * u0) - jBas[P_HEAD].v * (78.0f * u0);
        V hU = vNorm(jBas[P_HEAD].u * -0.94f - jBas[P_HEAD].v * 0.35f, jBas[P_HEAD].u * -1.0f);
        V hV = vNorm(jBas[P_HEAD].u *  0.35f - jBas[P_HEAD].v * 0.94f, jBas[P_HEAD].v * -1.0f);
        V hW = jBas[P_HEAD].w;
        emitPart(PP_HAIR, hairPos, hU, hV, hW, u0, u0, u0);
    }

    // 4. Left & Right Arms (puffy pink sleeves + bare upper arms + white opera glove forearms + white gloved hands!)
    emitPart(PP_L_ARM,  jPos[P_L_ARM],  jBas[P_L_ARM].u,  jBas[P_L_ARM].v,  jBas[P_L_ARM].w,  uLA, u0, u0);
    emitPart(PP_L_FORE, jPos[P_L_FORE], jBas[P_L_FORE].u, jBas[P_L_FORE].v, jBas[P_L_FORE].w, uLA, u0, u0);
    emitPart(PP_L_HAND, jPos[P_L_HAND], jBas[P_L_HAND].u, jBas[P_L_HAND].v, jBas[P_L_HAND].w, u0,  u0, u0);

    emitPart(PP_R_ARM,  jPos[P_R_ARM],  jBas[P_R_ARM].u,  jBas[P_R_ARM].v,  jBas[P_R_ARM].w,  uRA, u0, u0);
    emitPart(PP_R_FORE, jPos[P_R_FORE], jBas[P_R_FORE].u, jBas[P_R_FORE].v, jBas[P_R_FORE].w, uRA, u0, u0);
    emitPart(PP_R_HAND, jPos[P_R_HAND], jBas[P_R_HAND].u, jBas[P_R_HAND].v, jBas[P_R_HAND].w, u0,  u0, u0);
}

bool MarioRig::buildPose(const GtaPose& gp, const PeachRomModel* peach, V originWorld, float scale,
                         bool inVehicle, bool ikLeft, bool ikRight,
                         float offRight, float offFwd, float offUp, float groundZ,
                         float* outPos, float* outNorm, float* outCol, float* outUv, float scaleS,
                         float maxArmStretch,
                         V* outPelvisWorld, V* outLeftHandWorld, V* outRightHandWorld,
                         AttachFrame* outTorsoFrame,
                         bool usePeach, uint32_t* outTriCount, bool appendMode) const {
    if ((!usePeach && !ready) || (usePeach && (!peach || !peach->ready)) || !gp.valid) return false;

    // 1. Compute Pelvis & Torso world frames from Jason/Lucia's bones
    V spineUp = vNorm(gp.b[GB_SPINE3] - gp.b[GB_PELVIS], {0.0f, 0.0f, 1.0f});
    V shRight = vNorm(gp.b[GB_R_SH] - gp.b[GB_L_SH], {1.0f, 0.0f, 0.0f});
    V hipRight = vNorm(gp.b[GB_R_HIP] - gp.b[GB_L_HIP], shRight);

    // Right-handed GTA VI coords (+X=Right, +Y=Fwd, +Z=Up): cross(Up, Right) = Fwd!
    V torsoFwd = vNorm(vCross(spineUp, shRight), {0.0f, 1.0f, 0.0f});
    V torsoRight = vNorm(vCross(torsoFwd, spineUp), shRight);
    V torsoUp = vNorm(vCross(torsoRight, torsoFwd), spineUp);
    // Prevent Mario's chunky torso & big head from pitching nose-first into the ground while crouched!
    if (!inVehicle && spineUp.z >= 0.30f && torsoUp.z < 0.68f) {
        torsoUp = vNorm(torsoUp + V{0.0f, 0.0f, 0.68f - torsoUp.z}, {0.0f, 0.0f, 1.0f});
        torsoFwd = vNorm(vCross(torsoUp, shRight), torsoFwd);
        torsoRight = vNorm(vCross(torsoFwd, torsoUp), shRight);
    }

    V pelvisFwd = vNorm(vCross(spineUp, hipRight), torsoFwd);
    V pelvisRight = vNorm(vCross(pelvisFwd, spineUp), hipRight);
    V pelvisUp = vNorm(vCross(pelvisRight, pelvisFwd), spineUp);

    // 2. Compute Head frame (follows Jason/Lucia's exact neck/head tilt + look direction, keeping cap above floor!)
    V headUp = vNorm(gp.b[GB_HEAD] - gp.b[GB_NECK], torsoUp);
    if (headUp.dot(torsoUp) < 0.25f) headUp = torsoUp;
    if (!inVehicle) {
        float minHeadUpZ = (spineUp.z >= 0.30f) ? 0.80f : 0.28f;
        if (headUp.z < minHeadUpZ) headUp = vNorm(headUp + V{0.0f, 0.0f, minHeadUpZ - headUp.z}, {0.0f, 0.0f, 1.0f});
    }
    V headFwd = gp.hasHeadFwd ? vOrth(gp.headFwd, headUp, torsoFwd) : vOrth(torsoFwd, headUp, torsoFwd);
    if (headFwd.dot(torsoFwd) < -0.25f) headFwd = vOrth(torsoFwd, headUp, torsoFwd);

    // 3. Place pelvis anchor (seat-anchored in vehicles, foot-grounded on foot!)
    V mPelvis = gp.b[GB_PELVIS] + pelvisRight * offRight + pelvisFwd * offFwd + pelvisUp * offUp;

    // Compute legs first relative to mPelvis so on-foot mode can ground Mario's lowest shoe!
    V mLHipOff = pelvisUp * (0.0325f * scale) - pelvisRight * (0.1050f * scale) - pelvisFwd * (0.020f * scale);
    V mRHipOff = pelvisUp * (0.0325f * scale) + pelvisRight * (0.1050f * scale) - pelvisFwd * (0.020f * scale);
    V dirLThigh = vNorm(gp.b[GB_L_KN] - gp.b[GB_L_HIP], {0.0f, 0.0f, -1.0f});
    V dirLShin  = vNorm(gp.b[GB_L_FT] - gp.b[GB_L_KN],  {0.0f, 0.0f, -1.0f});
    V dirRThigh = vNorm(gp.b[GB_R_KN] - gp.b[GB_R_HIP], {0.0f, 0.0f, -1.0f});
    V dirRShin  = vNorm(gp.b[GB_R_FT] - gp.b[GB_R_KN],  {0.0f, 0.0f, -1.0f});

    V mLAnkleRel = mLHipOff + dirLThigh * (L_THIGH * scale) + dirLShin * (L_SHIN * scale);
    V mRAnkleRel = mRHipOff + dirRThigh * (L_THIGH * scale) + dirRShin * (L_SHIN * scale);

    float targetGround = resolveFootGround(gp, groundZ);
    if (!inVehicle) {
        float lowestSoleRelZ = std::min(mLAnkleRel.z, mRAnkleRel.z) - L_FOOT_SOLE * scale;
        float minPelZ = targetGround + ((spineUp.z >= 0.30f) ? (0.30f * scale) : (0.16f * scale));
        mPelvis.z = std::max(targetGround - lowestSoleRelZ, minPelZ) + offUp;
        if (usePeach) mPelvis.z += std::max(0.0f, (LP_SKIRT_DROP - 0.520f) * scale);
    }

    // 4. Hierarchical Mario / Peach joints with authentic ROM proportions * scale
    float lButtTorso = usePeach ? LP_BUTT_TORSO : L_BUTT_TORSO;
    float lTorsoHead = usePeach ? LP_TORSO_HEAD : L_TORSO_HEAD;
    float lUpperArm  = usePeach ? LP_UPPER_ARM  : L_UPPER_ARM;
    float lForearm   = usePeach ? LP_FOREARM    : L_FOREARM;
    float lHandPalm  = usePeach ? LP_HAND_PALM  : L_HAND_PALM;

    V jPos[P_COUNT]{};
    Basis jBas[P_COUNT]{};

    jPos[P_BUTT]  = mPelvis;
    jBas[P_BUTT]  = makeBasis(pelvisUp, pelvisFwd);

    jPos[P_TORSO] = jPos[P_BUTT] + pelvisUp * (lButtTorso * scale);
    jBas[P_TORSO] = makeBasis(torsoUp, torsoFwd);

    jPos[P_HEAD]  = jPos[P_TORSO] + torsoUp * (lTorsoHead * scale);
    if (!inVehicle && jPos[P_HEAD].z < targetGround + 0.24f * scale) {
        jPos[P_HEAD].z = targetGround + 0.24f * scale;
    }
    jBas[P_HEAD]  = makeBasis(headUp, headFwd);

    // Shoulders
    if (usePeach) {
        jPos[P_L_ARM] = jPos[P_TORSO] + torsoUp * (63.0f * PEACH_UNIT * scale) - torsoRight * (84.0f * PEACH_UNIT * scale);
        jPos[P_R_ARM] = jPos[P_TORSO] + torsoUp * (63.0f * PEACH_UNIT * scale) + torsoRight * (84.0f * PEACH_UNIT * scale);
    } else {
        jPos[P_L_ARM] = jPos[P_TORSO] + torsoUp * (0.1675f * scale) - torsoRight * (0.1975f * scale) - torsoFwd * (0.025f * scale);
        jPos[P_R_ARM] = jPos[P_TORSO] + torsoUp * (0.1700f * scale) + torsoRight * (0.1975f * scale) - torsoFwd * (0.025f * scale);
    }

    // Arms: per-arm 2-bone IK (steering wheel / handlebars / rifles / pistols) or pure proportional rotations!
    float lArmScale = scale, rArmScale = scale;
    auto calcReachScale = [&](V sh, V target) -> float {
        float d = (target - sh).len();
        float baseReach = (lUpperArm + lForearm + lHandPalm * 0.75f) * scale;
        if (d > baseReach && baseReach > 0.05f) {
            return scale * std::clamp(d / baseReach, 1.0f, std::max(1.0f, maxArmStretch));
        }
        return scale;
    };
    if (ikLeft) {
        lArmScale = inVehicle ? (scale * std::max(1.12f, maxArmStretch)) : calcReachScale(jPos[P_L_ARM], gp.b[GB_L_HD]);
        V lEl{}, lWr{}, lDir{};
        solveArmIK(jPos[P_L_ARM], gp.b[GB_L_HD], gp.b[GB_L_EL], lUpperArm * lArmScale, lForearm * lArmScale, lHandPalm * scale, lEl, lWr, lDir);
        jPos[P_L_FORE] = lEl; jPos[P_L_HAND] = lWr;
        jBas[P_L_ARM]  = makeBasis(lEl - jPos[P_L_ARM], torsoUp, torsoFwd);
        jBas[P_L_FORE] = makeBasis(lDir, torsoUp, torsoFwd);
        jBas[P_L_HAND] = makeBasis(lDir, torsoUp, torsoFwd);
    } else {
        V dirLUA = vNorm(gp.b[GB_L_EL] - gp.b[GB_L_SH], torsoUp * -1.0f);
        V dirLFA = vNorm(gp.b[GB_L_HD] - gp.b[GB_L_EL], dirLUA);
        jPos[P_L_FORE] = jPos[P_L_ARM]  + dirLUA * (lUpperArm * scale);
        jPos[P_L_HAND] = jPos[P_L_FORE] + dirLFA * (lForearm * scale);
        jBas[P_L_ARM]  = makeBasis(dirLUA, torsoUp, torsoFwd);
        jBas[P_L_FORE] = makeBasis(dirLFA, torsoUp, torsoFwd);
        jBas[P_L_HAND] = makeBasis(dirLFA, torsoUp, torsoFwd);
    }
    if (ikRight) {
        rArmScale = inVehicle ? (scale * std::max(1.12f, maxArmStretch)) : calcReachScale(jPos[P_R_ARM], gp.b[GB_R_HD]);
        V rEl{}, rWr{}, rDir{};
        solveArmIK(jPos[P_R_ARM], gp.b[GB_R_HD], gp.b[GB_R_EL], lUpperArm * rArmScale, lForearm * rArmScale, lHandPalm * scale, rEl, rWr, rDir);
        jPos[P_R_FORE] = rEl; jPos[P_R_HAND] = rWr;
        jBas[P_R_ARM]  = makeBasis(rEl - jPos[P_R_ARM], torsoUp, torsoFwd);
        jBas[P_R_FORE] = makeBasis(rDir, torsoUp, torsoFwd);
        jBas[P_R_HAND] = makeBasis(rDir, torsoUp, torsoFwd);
    } else {
        V dirRUA = vNorm(gp.b[GB_R_EL] - gp.b[GB_R_SH], torsoUp * -1.0f);
        V dirRFA = vNorm(gp.b[GB_R_HD] - gp.b[GB_R_EL], dirRUA);
        jPos[P_R_FORE] = jPos[P_R_ARM]  + dirRUA * (lUpperArm * scale);
        jPos[P_R_HAND] = jPos[P_R_FORE] + dirRFA * (lForearm * scale);
        jBas[P_R_ARM]  = makeBasis(dirRUA, torsoUp, torsoFwd);
        jBas[P_R_FORE] = makeBasis(dirRFA, torsoUp, torsoFwd);
        jBas[P_R_HAND] = makeBasis(dirRFA, torsoUp, torsoFwd);
    }

    // Legs (gimbal-free across standing, sprinting, and seated driving using pelvisRight!)
    jPos[P_L_THIGH] = mPelvis + mLHipOff;
    jPos[P_L_SHIN]  = jPos[P_L_THIGH] + dirLThigh * (L_THIGH * scale);
    jPos[P_L_FOOT]  = jPos[P_L_SHIN]  + dirLShin  * (L_SHIN * scale);
    jBas[P_L_THIGH] = makeBasis(dirLThigh, pelvisRight, pelvisFwd);
    jBas[P_L_SHIN]  = makeBasis(dirLShin,  pelvisRight, pelvisFwd);
    jBas[P_L_FOOT]  = makeBasis(inVehicle ? (dirLShin * -1.0f) : pelvisUp, pelvisFwd);

    jPos[P_R_THIGH] = mPelvis + mRHipOff;
    jPos[P_R_SHIN]  = jPos[P_R_THIGH] + dirRThigh * (L_THIGH * scale);
    jPos[P_R_FOOT]  = jPos[P_R_SHIN]  + dirRShin  * (L_SHIN * scale);
    jBas[P_R_THIGH] = makeBasis(dirRThigh, pelvisRight, pelvisFwd);
    jBas[P_R_SHIN]  = makeBasis(dirRShin,  pelvisRight, pelvisFwd);
    jBas[P_R_FOOT]  = makeBasis(inVehicle ? (dirRShin * -1.0f) : pelvisUp, pelvisFwd);

    if (outPelvisWorld) *outPelvisWorld = jPos[P_BUTT];
    if (outLeftHandWorld) *outLeftHandWorld = jPos[P_L_HAND];
    if (outRightHandWorld) *outRightHandWorld = jPos[P_R_HAND];

    // 5. Transform all character triangles into SM64 buffer coordinates relative to `originWorld`!
    uint32_t triCursor = (appendMode && outTriCount) ? *outTriCount : 0u;
    if (usePeach) {
        emitPeachParts(*peach, jPos, jBas, scale, lArmScale, rArmScale, inVehicle, targetGround, 0.0f,
                       originWorld, outPos, outNorm, outCol, outUv, scaleS, triCursor);
    } else {
        emitMarioParts(jPos, jBas, scale, lArmScale, rArmScale,
                       originWorld, outPos, outNorm, outCol, outUv, scaleS, triCursor);
    }
    if (outTriCount) *outTriCount = triCursor;

    if (outTorsoFrame) {
        outTorsoFrame->center = jPos[P_TORSO] + torsoUp * (0.05f * scale);
        outTorsoFrame->right = torsoRight;
        outTorsoFrame->fwd = torsoFwd;
        outTorsoFrame->up = torsoUp;
        outTorsoFrame->lHand = jPos[P_L_HAND] + jBas[P_L_HAND].u * (lHandPalm * 0.55f * scale);
        outTorsoFrame->lArmDir = jBas[P_L_HAND].u;
        outTorsoFrame->rHand = jPos[P_R_HAND] + jBas[P_R_HAND].u * (lHandPalm * 0.55f * scale);
        outTorsoFrame->rArmDir = jBas[P_R_HAND].u;
        outTorsoFrame->valid = true;
    }
    return true;
}

bool MarioRig::replaceSM64WithPeach(const PeachRomModel& peach, float* pos, float* norm, float* col, float* uv,
                                    uint16_t& numTris, V originWorld, float scaleS, float faceAngle) {
    if (!peach.ready || numTris < (uint16_t)TOTAL_TRIS) return false;

    const V cButt  = partCenter(pos, P_BUTT,   originWorld, scaleS);
    const V cHead  = partCenter(pos, P_HEAD,   originWorld, scaleS);
    const V cLArm  = partCenter(pos, P_L_ARM,  originWorld, scaleS);
    const V cLFore = partCenter(pos, P_L_FORE, originWorld, scaleS);
    const V cLHand = partCenter(pos, P_L_HAND, originWorld, scaleS);
    const V cRArm  = partCenter(pos, P_R_ARM,  originWorld, scaleS);
    const V cRFore = partCenter(pos, P_R_FORE, originWorld, scaleS);
    const V cRHand = partCenter(pos, P_R_HAND, originWorld, scaleS);
    const V cLFoot = partCenter(pos, P_L_FOOT, originWorld, scaleS);
    const V cRFoot = partCenter(pos, P_R_FOOT, originWorld, scaleS);

    const V faceFwd   = { sinf(faceAngle), -cosf(faceAngle), 0.0f };
    const V faceRight = { -faceFwd.y, faceFwd.x, 0.0f };
    V torsoUp    = vNorm(cHead - cButt, {0.0f, 0.0f, 1.0f});
    V shRight    = vNorm(cRArm - cLArm, faceRight);
    V torsoFwd   = vNorm(vCross(torsoUp, shRight), faceFwd);
    V torsoRight = vNorm(vCross(torsoFwd, torsoUp), shRight);
    torsoUp      = vNorm(vCross(torsoRight, torsoFwd), torsoUp);

    V jPos[P_COUNT]{};
    Basis jBas[P_COUNT]{};
    // Lift waist by (LP_SKIRT_DROP - 0.520) so Peach's original N64 gown hem rests right at Mario's shoe soles!
    jPos[P_BUTT]  = cButt + torsoUp * (LP_SKIRT_DROP - 0.520f);
    jBas[P_BUTT]  = makeBasis(torsoUp, torsoFwd);
    jPos[P_TORSO] = jPos[P_BUTT] + torsoUp * LP_BUTT_TORSO;
    jBas[P_TORSO] = makeBasis(torsoUp, torsoFwd);
    jPos[P_HEAD]  = jPos[P_TORSO] + torsoUp * LP_TORSO_HEAD;
    V headUp = vNorm(cHead - cButt, torsoUp);
    if (headUp.dot(torsoUp) < 0.35f) headUp = torsoUp;
    V headFwd = vOrth(torsoFwd, headUp, torsoFwd);
    jBas[P_HEAD]  = makeBasis(headUp, headFwd);

    jPos[P_L_ARM]  = jPos[P_TORSO] + torsoUp * (63.0f * PEACH_UNIT) - torsoRight * (84.0f * PEACH_UNIT);
    V dLUA = vNorm(cLFore - cLArm, torsoUp * -1.0f);
    jPos[P_L_FORE] = jPos[P_L_ARM] + dLUA * LP_UPPER_ARM;
    V dLFA = vNorm(cLHand - cLFore, dLUA);
    jPos[P_L_HAND] = jPos[P_L_FORE] + dLFA * LP_FOREARM;
    jBas[P_L_ARM]  = makeBasis(dLUA, torsoUp, torsoFwd);
    jBas[P_L_FORE] = makeBasis(dLFA, torsoUp, torsoFwd);
    jBas[P_L_HAND] = makeBasis(dLFA, torsoUp, torsoFwd);

    jPos[P_R_ARM]  = jPos[P_TORSO] + torsoUp * (63.0f * PEACH_UNIT) + torsoRight * (84.0f * PEACH_UNIT);
    V dRUA = vNorm(cRFore - cRArm, torsoUp * -1.0f);
    jPos[P_R_FORE] = jPos[P_R_ARM] + dRUA * LP_UPPER_ARM;
    V dRFA = vNorm(cRHand - cRFore, dRUA);
    jPos[P_R_HAND] = jPos[P_R_FORE] + dRFA * LP_FOREARM;
    jBas[P_R_ARM]  = makeBasis(dRUA, torsoUp, torsoFwd);
    jBas[P_R_FORE] = makeBasis(dRFA, torsoUp, torsoFwd);
    jBas[P_R_HAND] = makeBasis(dRFA, torsoUp, torsoFwd);

    float smFloorZ  = std::min(cLFoot.z, cRFoot.z) - 0.12f;
    float skirtTilt = std::clamp((cLFoot - cRFoot).dot(torsoFwd) * 0.35f, -0.18f, 0.18f);
    uint32_t triCursor = 0;
    emitPeachParts(peach, jPos, jBas, 1.0f, 1.0f, 1.0f, false, smFloorZ, skirtTilt,
                   originWorld, pos, norm, col, uv, scaleS, triCursor);
    numTris = (uint16_t)std::min<uint32_t>(triCursor, MAX_TRIS_CAP);
    return triCursor > 0;
}

bool MarioRig::extractSM64AttachFrame(const float* smPos, uint32_t triCount, V originWorld,
                                      float scaleS, float faceAngle, AttachFrame& out) {
    out = {};
    if (!smPos || triCount < (uint32_t)TOTAL_TRIS) return false;

    const V cButt  = partCenter(smPos, P_BUTT,   originWorld, scaleS);
    const V cTorso = partCenter(smPos, P_TORSO,  originWorld, scaleS);
    const V cHead  = partCenter(smPos, P_HEAD,   originWorld, scaleS);
    const V cLArm  = partCenter(smPos, P_L_ARM,  originWorld, scaleS);
    const V cRArm  = partCenter(smPos, P_R_ARM,  originWorld, scaleS);
    const V cLFore = partCenter(smPos, P_L_FORE, originWorld, scaleS);
    const V cLHand = partCenter(smPos, P_L_HAND, originWorld, scaleS);
    const V cRFore = partCenter(smPos, P_R_FORE, originWorld, scaleS);
    const V cRHand = partCenter(smPos, P_R_HAND, originWorld, scaleS);

    const V faceFwd   = { sinf(faceAngle), -cosf(faceAngle), 0.0f };
    const V faceRight = { -faceFwd.y, faceFwd.x, 0.0f };
    V tUp    = vNorm(cHead - cButt, {0.0f, 0.0f, 1.0f});
    V shR    = vNorm(cRArm - cLArm, faceRight);
    V tFwd   = vNorm(vCross(tUp, shR), faceFwd);
    V tRight = vNorm(vCross(tFwd, tUp), shR);
    tUp      = vNorm(vCross(tRight, tFwd), tUp);

    out.center  = cTorso;
    out.right   = tRight;
    out.fwd     = tFwd;
    out.up      = tUp;
    out.lHand   = cLHand;
    out.lArmDir = vNorm(cLHand - cLFore, tUp * -1.0f);
    out.rHand   = cRHand;
    out.rArmDir = vNorm(cRHand - cRFore, tUp * -1.0f);
    out.valid   = true;
    return true;
}

} // namespace v64::rig
