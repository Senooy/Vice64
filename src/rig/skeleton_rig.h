#pragma once
#include <cstdint>
#include "rig/peach_rom.h"
#include "rig/rig_types.h"

// Real-time 15-part hierarchical skeleton retargeter + 2-bone analytic Hand/Leg IK.
// Maps GTA VI ped bone transforms (Jason/Lucia) onto Super Mario 64's 15 authentic
// articulated ROM body parts (752 triangles) or 1996 N64 Princess Peach (776 triangles)
// while preserving chunky N64 proportions.

namespace v64::rig {

struct PartVert {
    float lu, lv, lw;
    float nu, nv, nw;
    float r, g, b;
    float u, v;
};

class MarioRig {
public:
    bool ready = false;
    PartVert verts[TOTAL_TRIS * 3]{};
    // Exact A-pose rest joints in GTA local space (+X=Right, +Y=Fwd, +Z=Up)
    V restJoint[P_COUNT]{};
    Basis restBasis[P_COUNT]{};

    // Capture Mario's 15 body parts from one MARIO_ANIM_A_POSE (0x0E) tick (faceAngle = pi -> faces +Y).
    bool captureFromAPose(const float* pos, const float* norm, const float* col, const float* uv,
                          uint32_t triCount, float scaleS);

    // Analytic 2-bone Arm IK solver (shoulder -> elbow -> hand target) preserving character arm lengths.
    static void solveArmIK(V sh, V targetHand, V elbowHint, float l1, float l2, float palmLen,
                           V& outEl, V& outWr, V& outHandDir);

    // Analytic 2-bone Leg IK solver (hip -> knee -> ankle) with forward knee pole hint.
    static void solveLegIK(V hip, V ankleTarget, V kneeHint, float l1, float l2,
                           V& outKnee, V& outAnkle);

    // Resolve foot ground Z from ped foot bones & raycast groundZ.
    static float resolveFootGround(const GtaPose& gp, float groundZ);

    // Compute world-space centroid of an SM64 Mario body part from live SM64 vertex positions.
    static V partCenter(const float* smPos, PartId pid, V originWorld, float scaleS);

    // Emit all 752 Mario triangles into SM64 buffer coordinates relative to `originWorld`.
    void emitMarioParts(const V jPos[P_COUNT], const Basis jBas[P_COUNT],
                        float scale, float lArmScale, float rArmScale,
                        V originWorld, float* outPos, float* outNorm, float* outCol, float* outUv,
                        float scaleS, uint32_t& triCursor) const;

    // Emit the 100% original 1996 Nintendo 64 Princess Peach (776 triangles + 6 RGBA16 ROM textures).
    static void emitPeachParts(const PeachRomModel& peach, const V jPos[P_COUNT], const Basis jBas[P_COUNT],
                               float scale, float lArmScale, float rArmScale, bool inVehicle,
                               float floorZ, float skirtTilt,
                               V originWorld, float* outPos, float* outNorm, float* outCol, float* outUv,
                               float scaleS, uint32_t& triCursor);

    // Build full retargeted character triangles in SM64 buffer coordinates relative to `originWorld`.
    bool buildPose(const GtaPose& gp, const PeachRomModel* peach, V originWorld, float scale,
                   bool inVehicle, bool ikLeft, bool ikRight,
                   float offRight, float offFwd, float offUp, float groundZ,
                   float* outPos, float* outNorm, float* outCol, float* outUv, float scaleS,
                   float maxArmStretch = 1.12f,
                   V* outPelvisWorld = nullptr, V* outLeftHandWorld = nullptr, V* outRightHandWorld = nullptr,
                   AttachFrame* outTorsoFrame = nullptr,
                   bool usePeach = false, uint32_t* outTriCount = nullptr, bool appendMode = false) const;

    // Replace a live 752-tri libsm64 Mario frame with 100% original N64 Princess Peach.
    static bool replaceSM64WithPeach(const PeachRomModel& peach, float* pos, float* norm, float* col, float* uv,
                                     uint16_t& numTris, V originWorld, float scaleS, float faceAngle);

    // Extract Mario's live 6-DOF torso & hand attachment frame directly from SM64's 752 rendered triangles.
    static bool extractSM64AttachFrame(const float* smPos, uint32_t triCount, V originWorld,
                                       float scaleS, float faceAngle, AttachFrame& out);
};

} // namespace v64::rig
