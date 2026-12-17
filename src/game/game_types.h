#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <cstdint>

#include <vise.hpp>
#include <vise_game.hpp>
#include <vise_natives.hpp>

#include "core/math.h"
#include "rig/rig_types.h"

namespace v64::game {

namespace N = vise::natives;
namespace G = vise::game;
using H = vise::NativeHandle;
using Inv = G::NativeInvoker;
using Vec = vise::Vec3;

inline constexpr V v(Vec a) noexcept { return {a.x, a.y, a.z}; }
inline constexpr Vec w(V a) noexcept { return {a.x, a.y, a.z}; }

inline constexpr int COLL_MASK  = 1 | 2 | 4 | 16; // World + Vehicles + Peds/NPCs + Objects
inline constexpr int FLOOR_MASK = 1 | 2 | 16;     // Floor/stairs/slopes: exclude Peds so passing NPCs never spike floor

inline constexpr uint32_t GROUP_UNARMED_HASH         = v64::joaat32("GROUP_UNARMED");
inline constexpr uint32_t WEAPON_UNARMED_HASH        = v64::joaat32("WEAPON_UNARMED");
inline constexpr uint32_t INPUT_INTERACT_LOCKON_HASH = 0xF8982F00u;

// Precomputed constexpr input hashes (zero per-tick string hashing!)
inline constexpr uint32_t INPUT_LOOK_LR_HASH            = v64::joaat32("INPUT_LOOK_LR");
inline constexpr uint32_t INPUT_ENTER_HASH              = v64::joaat32("INPUT_ENTER");
inline constexpr uint32_t INPUT_VEH_EXIT_HASH           = v64::joaat32("INPUT_VEH_EXIT");
inline constexpr uint32_t INPUT_VEH_HORN_HASH           = v64::joaat32("INPUT_VEH_HORN");
inline constexpr uint32_t INPUT_SELECT_WEAPON_HASH      = v64::joaat32("INPUT_SELECT_WEAPON");
inline constexpr uint32_t INPUT_AIM_HASH                = v64::joaat32("INPUT_AIM");
inline constexpr uint32_t INPUT_CONTEXT_HASH            = v64::joaat32("INPUT_CONTEXT");
inline constexpr uint32_t INPUT_ATTACK_HASH             = v64::joaat32("INPUT_ATTACK");
inline constexpr uint32_t INPUT_RELOAD_HASH             = v64::joaat32("INPUT_RELOAD");
inline constexpr uint32_t INPUT_SPRINT_HASH             = v64::joaat32("INPUT_SPRINT");
inline constexpr uint32_t INPUT_JUMP_HASH               = v64::joaat32("INPUT_JUMP");
inline constexpr uint32_t INPUT_DUCK_HASH               = v64::joaat32("INPUT_DUCK");
inline constexpr uint32_t INPUT_COVER_HASH              = v64::joaat32("INPUT_COVER");
inline constexpr uint32_t INPUT_MELEE_ATTACK_HASH       = v64::joaat32("INPUT_MELEE_ATTACK");
inline constexpr uint32_t INPUT_MELEE_ATTACK_LIGHT_HASH = v64::joaat32("INPUT_MELEE_ATTACK_LIGHT");
inline constexpr uint32_t INPUT_MOVE_LR_HASH            = v64::joaat32("INPUT_MOVE_LR");
inline constexpr uint32_t INPUT_MOVE_UD_HASH            = v64::joaat32("INPUT_MOVE_UD");
inline constexpr uint32_t INPUT_DIVE_HASH               = v64::joaat32("INPUT_DIVE");
inline constexpr uint32_t INPUT_LOOK_BEHIND_HASH        = v64::joaat32("INPUT_LOOK_BEHIND");

inline constexpr uint32_t kOnFootDisabledInputs[12] = {
    INPUT_ATTACK_HASH,
    INPUT_RELOAD_HASH,
    INPUT_SPRINT_HASH,
    INPUT_JUMP_HASH,
    INPUT_DUCK_HASH,
    INPUT_COVER_HASH,
    INPUT_MELEE_ATTACK_HASH,
    INPUT_MELEE_ATTACK_LIGHT_HASH,
    INPUT_MOVE_LR_HASH,
    INPUT_MOVE_UD_HASH,
    INPUT_DIVE_HASH,
    INPUT_LOOK_BEHIND_HASH,
};

inline constexpr uint32_t kGtaBoneNameHashes[rig::GB_COUNT] = {
    v64::joaat32(rig::GTA_BONE_NAMES[0]),
    v64::joaat32(rig::GTA_BONE_NAMES[1]),
    v64::joaat32(rig::GTA_BONE_NAMES[2]),
    v64::joaat32(rig::GTA_BONE_NAMES[3]),
    v64::joaat32(rig::GTA_BONE_NAMES[4]),
    v64::joaat32(rig::GTA_BONE_NAMES[5]),
    v64::joaat32(rig::GTA_BONE_NAMES[6]),
    v64::joaat32(rig::GTA_BONE_NAMES[7]),
    v64::joaat32(rig::GTA_BONE_NAMES[8]),
    v64::joaat32(rig::GTA_BONE_NAMES[9]),
    v64::joaat32(rig::GTA_BONE_NAMES[10]),
    v64::joaat32(rig::GTA_BONE_NAMES[11]),
    v64::joaat32(rig::GTA_BONE_NAMES[12]),
    v64::joaat32(rig::GTA_BONE_NAMES[13]),
    v64::joaat32(rig::GTA_BONE_NAMES[14]),
    v64::joaat32(rig::GTA_BONE_NAMES[15]),
};

// Cached per-ped bone indices and learned head forward probe axis (0 = unknown, 1 = +Y, 2 = +Z).
struct PedPoseCache {
    H cachedPed{};
    int32_t boneIdx[rig::GB_COUNT]{};
    bool logged = false;
    int8_t headAxis = 0;

    void reset() {
        cachedPed = {};
        for (int i = 0; i < rig::GB_COUNT; ++i) boneIdx[i] = -1;
        logged = false;
        headAxis = 0;
    }
};

} // namespace v64::game
