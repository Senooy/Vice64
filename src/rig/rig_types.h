#pragma once
#include <cstdint>
#include "core/math.h"

namespace v64::rig {

enum PartId : int {
    P_BUTT = 0,
    P_TORSO,
    P_HEAD,
    P_L_ARM,
    P_L_FORE,
    P_L_HAND,
    P_R_ARM,
    P_R_FORE,
    P_R_HAND,
    P_L_THIGH,
    P_L_SHIN,
    P_L_FOOT,
    P_R_THIGH,
    P_R_SHIN,
    P_R_FOOT,
    P_COUNT
};

inline constexpr int PART_TRI_START[P_COUNT] = {
       0,  72, 190,
     380, 416, 444,
     490, 526, 554,
     600, 630, 650,
     676, 706, 726
};

inline constexpr int PART_TRI_COUNT[P_COUNT] = {
      72, 118, 190,
      36,  28,  46,
      36,  28,  46,
      30,  20,  26,
      30,  20,  26
};

inline constexpr int TOTAL_TRIS = 752;
inline constexpr uint32_t MAX_TRIS_CAP = 3072;

// Standard RAGE SKEL_* 16-bit bone tags (plus joaat32 names as fallback).
enum GtaBone : int {
    GB_PELVIS = 0,
    GB_SPINE3,
    GB_NECK,
    GB_HEAD,
    GB_L_SH,
    GB_L_EL,
    GB_L_HD,
    GB_R_SH,
    GB_R_EL,
    GB_R_HD,
    GB_L_HIP,
    GB_L_KN,
    GB_L_FT,
    GB_R_HIP,
    GB_R_KN,
    GB_R_FT,
    GB_COUNT
};

inline constexpr int32_t GTA_BONE_TAGS[GB_COUNT] = {
    11816, // SKEL_Pelvis
    24818, // SKEL_Spine3
    39317, // SKEL_Neck_1
    31086, // SKEL_Head
    45509, // SKEL_L_UpperArm
    61163, // SKEL_L_Forearm
    18905, // SKEL_L_Hand
    40269, // SKEL_R_UpperArm
    28252, // SKEL_R_Forearm
    57005, // SKEL_R_Hand
    58271, // SKEL_L_Thigh
    63931, // SKEL_L_Calf
    14201, // SKEL_L_Foot
    51826, // SKEL_R_Thigh
    36864, // SKEL_R_Calf
    52301  // SKEL_R_Foot
};

inline constexpr const char* GTA_BONE_NAMES[GB_COUNT] = {
    "SKEL_Pelvis", "SKEL_Spine3", "SKEL_Neck_1", "SKEL_Head",
    "SKEL_L_UpperArm", "SKEL_L_Forearm", "SKEL_L_Hand",
    "SKEL_R_UpperArm", "SKEL_R_Forearm", "SKEL_R_Hand",
    "SKEL_L_Thigh", "SKEL_L_Calf", "SKEL_L_Foot",
    "SKEL_R_Thigh", "SKEL_R_Calf", "SKEL_R_Foot"
};

struct GtaPose {
    V b[GB_COUNT]{};
    V headFwd{0, 1, 0};
    bool hasHeadFwd = false;
    bool valid = false;
};

struct AttachFrame {
    V center{};
    V right{1, 0, 0};
    V fwd{0, 1, 0};
    V up{0, 0, 1};
    V lHand{};
    V lArmDir{0, 0, -1};
    V rHand{};
    V rArmDir{0, 0, -1};
    bool valid = false;
};

enum WepKind {
    WK_PISTOL = 0,
    WK_SMG,
    WK_SHOTGUN,
    WK_RIFLE,
    WK_SNIPER,
    WK_HEAVY,
    WK_GRENADE,
    WK_MOLOTOV,
    WK_STICKY,
    WK_KNIFE,
    WK_MELEE
};

struct CarriedWeapons {
    bool hasBackRight = false;
    WepKind backRightKind = WK_RIFLE;
    bool hasBackLeft = false;
    WepKind backLeftKind = WK_SHOTGUN;
    bool hasLeftHand = false;
    WepKind leftHandKind = WK_RIFLE;
    // N64-style heist duffel bags (max 2: back/shoulder + 2nd back/side or hand-carried!)
    int backBagCount = 0; // 0, 1, or 2
    bool hasBagLeftHand = false;
    bool hasBagRightHand = false;

    bool any() const {
        return hasBackRight || hasBackLeft || hasLeftHand ||
               backBagCount > 0 || hasBagLeftHand || hasBagRightHand;
    }

    uint32_t signature() const {
        return (hasBackRight ? (1u | ((uint32_t)backRightKind << 4)) : 0u) |
               (hasBackLeft  ? (2u | ((uint32_t)backLeftKind  << 8)) : 0u) |
               (hasLeftHand  ? (4u | ((uint32_t)leftHandKind  << 12)) : 0u) |
               (((uint32_t)(backBagCount & 3)) << 16) |
               (hasBagLeftHand ? (1u << 18) : 0u) |
               (hasBagRightHand ? (1u << 19) : 0u);
    }
};

struct ArmedAnimState {
    bool init = false;
    float aimBlend = 0.0f;
    float crouchBlend = 0.0f;
    float coverBlend = 0.0f;
    float moveBlend = 0.0f;
    float localFwd = 0.0f;
    float localRight = 0.0f;
    float walkPhase = 0.0f;
    float breathePhase = 0.0f;
    float recoil = 0.0f;
    float muzzleFlash = 0.0f;
    float bodyYaw = 0.0f;
    float aimYaw = 0.0f;
    float aimPitch = 0.0f;

    void reset() { *this = ArmedAnimState{}; }
};

// Exact SM64 Mario anatomical lengths in meters (from geo.inc.c * 0.25 / 100.0):
inline constexpr float L_BUTT_TORSO = 0.1700f;
inline constexpr float L_TORSO_HEAD = 0.2175f;
inline constexpr float L_UPPER_ARM  = 0.1625f;
inline constexpr float L_FOREARM    = 0.1500f;
inline constexpr float L_HAND_PALM  = 0.0850f;
inline constexpr float L_THIGH      = 0.2225f;
inline constexpr float L_SHIN       = 0.1675f;
inline constexpr float L_FOOT_SOLE  = 0.1300f;

// Exact SM64 Princess Peach ROM proportions in meters (from baserom.us.z64 group10_geo 0x0C00009C):
inline constexpr float PEACH_UNIT    = 0.00195f;             // 1.53m standing height (crown top) beside Mario's 1.49m!
inline constexpr float LP_BUTT_TORSO = 78.0f  * PEACH_UNIT;  // 0.1521m
inline constexpr float LP_TORSO_HEAD = 132.0f * PEACH_UNIT;  // 0.2574m
inline constexpr float LP_UPPER_ARM  = 104.0f * PEACH_UNIT;  // 0.2028m
inline constexpr float LP_FOREARM    = 87.0f  * PEACH_UNIT;  // 0.1697m
inline constexpr float LP_HAND_PALM  = 65.0f  * PEACH_UNIT;  // 0.1268m
inline constexpr float LP_SKIRT_DROP = 357.0f * PEACH_UNIT;  // 0.6962m (waist -> skirt hem)

} // namespace v64::rig
