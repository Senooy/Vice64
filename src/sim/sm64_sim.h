#pragma once
#include <cstdint>
#include <mutex>
#include <string>
#include <vector>

#include <libsm64.h>

#include "audio/audio_engine.h"
#include "core/math.h"
#include "rig/peach_rom.h"
#include "rig/rig_types.h"
#include "rig/skeleton_rig.h"
#include "sim/sim_types.h"

namespace v64::sim {

struct Sm64Sim {
    std::recursive_mutex lock;
    std::vector<uint8_t> rom;
    // Row 0 (y=0..63): 11 Mario N64 ROM textures; Row 1 (y=64..127): 6 original Peach N64 ROM textures.
    uint8_t atlas[704 * 128 * 4]{};

    // Double-buffered position/normal arrays for zero-copy savePrevPose() pointer swap.
    float posBuf[2][rig::MAX_TRIS_CAP * 9]{};
    float normBuf[2][rig::MAX_TRIS_CAP * 9]{};
    float* curPosPtr = posBuf[0];
    float* prevPosPtr = posBuf[1];
    float* curNormPtr = normBuf[0];
    float* prevNormPtr = normBuf[1];

    float colors[rig::MAX_TRIS_CAP * 9]{};
    float uv[rig::MAX_TRIS_CAP * 6]{};

    uint32_t prevTriCount = 0;
    bool hasPrevPose = false;

    SM64MarioGeometryBuffers geo{};
    SM64MarioState mario{};
    SM64Surface surf[24]{};

    int id = -1;
    int run = 0;
    V origin{};
    V pos{};
    V prevOrigin{};
    V prevFoot{};

    rig::PeachRomModel peachRom;
    rig::MarioRig marioRig;
    audio::AudioEngine audio;

    void (*setMarioVelocity)(int32_t, float, float, float) = nullptr;
    void (*setMarioForwardVelocity)(int32_t, float) = nullptr;
    void (*setMarioFaceAngle)(int32_t, float) = nullptr;
    void (*setMarioWaterLevel)(int32_t, int32_t) = nullptr;
    void (*setMarioHealth)(int32_t, uint16_t) = nullptr;
    void (*setMarioAnimation)(int32_t, int32_t) = nullptr;
    void (*setMarioAnimFrame)(int32_t, int16_t) = nullptr;

    Sm64Sim();
    ~Sm64Sim() = default;
    Sm64Sim(const Sm64Sim&) = delete;
    Sm64Sim& operator=(const Sm64Sim&) = delete;

    bool init(const std::wstring& dataDir, bool openAudio = true);
    void loadTerrain(const SimFrame& f);
    void savePrevPose();
    bool ensureRigCaptured();
    void ensureInstance(SimFrame& f, V anchor);
    bool simulate(SimFrame& f);
    void finalizeSM64Mesh(SimFrame& f, const rig::CarriedWeapons& carried, float wepObjScale, bool usePeach);

    float* curPos() const noexcept { return curPosPtr; }
    float* curNorm() const noexcept { return curNormPtr; }
    const float* prevPos() const noexcept { return prevPosPtr; }
    const float* prevNorm() const noexcept { return prevNormPtr; }

    void shutdown();
};

} // namespace v64::sim
