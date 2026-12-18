#pragma once
#include <cstdint>
#include "core/math.h"

namespace v64::sim {

struct SimFrame {
    int seq = 0;
    int run = 0;
    int ticks = 1;
    int triangles = 0;

    float fov = 0.0f;
    float sx = 0.0f;
    float sy = 0.0f;

    int jump = 0;
    int punch = 0;
    int crouch = 0;

    V foot{};
    V result{};
    V eye{};
    V rot{};

    float ground[9]{};
    V wall[8]{};
    V norm[8]{};

    bool hasWater = false;
    float waterZ = -100.0f;
};

// Super Mario 64 action flags & IDs
inline constexpr uint32_t ACT_FLAG_ATTACKING      = 0x00800000u;
inline constexpr uint32_t ACT_FLAG_AIR            = 0x00000800u;
inline constexpr uint32_t ACT_FLAG_SWIMMING       = 0x00002000u;
inline constexpr uint32_t ACT_IDLE                = 0x0C400201u;
inline constexpr uint32_t ACT_JUMP                = 0x03000880u;
inline constexpr uint32_t ACT_DIVE                = 0x0188088Au;
inline constexpr uint32_t ACT_CUSTOM_POSE         = 0x00000000u; // ACT_UNINITIALIZED: O(1) skip of execute_mario_action
inline constexpr uint32_t ACT_GROUND_POUND        = 0x008008A9u;
inline constexpr uint32_t ACT_GROUND_POUND_LAND   = 0x0080023Cu;
inline constexpr uint32_t ACT_LONG_JUMP           = 0x03000888u;
inline constexpr uint32_t ACT_LONG_JUMP_LAND      = 0x00000479u;
inline constexpr uint32_t ACT_LONG_JUMP_LAND_STOP = 0x0800023Bu;

// Super Mario 64 animation IDs
inline constexpr int32_t MARIO_ANIM_A_POSE                             = 0x0E;
inline constexpr int32_t MARIO_ANIM_CREDITS_WAVING                     = 0x1D;
inline constexpr int32_t MARIO_ANIM_SLIDING_ON_BOTTOM_WITH_LIGHT_OBJ   = 0x45;
inline constexpr int32_t MARIO_ANIM_WALKING                            = 0x48;
inline constexpr int32_t MARIO_ANIM_STAND_AGAINST_WALL                 = 0x7E;
inline constexpr int32_t MARIO_ANIM_SIDESTEP_LEFT                      = 0x7F;
inline constexpr int32_t MARIO_ANIM_SIDESTEP_RIGHT                     = 0x80;
inline constexpr int32_t MARIO_ANIM_SLIDE                              = 0x91;
inline constexpr int32_t MARIO_ANIM_GRAB_BOWSER                        = 0xB5;
inline constexpr int32_t MARIO_ANIM_SWINGING_BOWSER                    = 0xB6;
inline constexpr int32_t MARIO_ANIM_RELEASE_BOWSER                     = 0xB7;
inline constexpr int32_t MARIO_ANIM_HOLDING_BOWSER                     = 0xB8;
inline constexpr int32_t MARIO_ANIM_IDLE_HEAD_CENTER                   = 0xC5;

} // namespace v64::sim
