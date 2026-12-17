#include "sim/sm64_sim.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <bcrypt.h>

#include <algorithm>
#include <cerrno>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <utility>

#include "core/log.h"
#include "rig/weapon_meshes.h"

namespace v64::sim {

Sm64Sim::Sm64Sim() {
    curPosPtr = posBuf[0];
    prevPosPtr = posBuf[1];
    curNormPtr = normBuf[0];
    prevNormPtr = normBuf[1];
    geo.position = curPosPtr;
    geo.normal = curNormPtr;
    geo.color = colors;
    geo.uv = uv;
    geo.numTrianglesUsed = 0;
}

bool Sm64Sim::init(const std::wstring& dataDir, bool openAudio) {
    if (!rom.empty()) return true;

    constexpr size_t kExpectedRomSize = 8388608; // 8 MiB SM64 US z64
    const std::wstring romPath = dataDir + L"\\baserom.us.z64";
    FILE* file = nullptr;
    const errno_t openErr = _wfopen_s(&file, romPath.c_str(), L"rb");
    if (openErr != 0 || !file) {
        logf("sim: missing ROM file baserom.us.z64 (errno=%d)", (int)openErr);
        return false;
    }

    _fseeki64(file, 0, SEEK_END);
    const __int64 fileSize = _ftelli64(file);
    _fseeki64(file, 0, SEEK_SET);
    if (fileSize != (const __int64)kExpectedRomSize) {
        std::fclose(file);
        logf("sim: baserom.us.z64 wrong size (%lld bytes, expected %zu)",
             (long long)fileSize, kExpectedRomSize);
        return false;
    }

    std::vector<uint8_t> bytes(kExpectedRomSize);
    const size_t nRead = std::fread(bytes.data(), 1, bytes.size(), file);
    const int extra = std::fgetc(file);
    std::fclose(file);
    if (nRead != bytes.size() || extra != EOF) {
        logf("sim: baserom.us.z64 read error (read=%zu/%zu, extra=%d)",
             nRead, bytes.size(), extra);
        return false;
    }

    static constexpr uint8_t kExpectedSha256[32] = {
        0x17, 0xCE, 0x07, 0x73, 0x43, 0xC6, 0x13, 0x3F,
        0x8C, 0x9F, 0x2D, 0x6D, 0x6D, 0x9A, 0x4A, 0xB6,
        0x2C, 0x8C, 0xD2, 0xAA, 0x57, 0xC4, 0x0A, 0xEA,
        0x1F, 0x49, 0x0B, 0x4C, 0x8B, 0xB2, 0x1D, 0x91
    };

    uint8_t digest[32]{};
    BCRYPT_ALG_HANDLE alg{};
    NTSTATUS status = BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr, 0);
    if (status != 0) {
        logf("sim: BCryptOpenAlgorithmProvider(SHA256) failed (status=0x%08x)", (unsigned)status);
        return false;
    }
    status = BCryptHash(alg, nullptr, 0, bytes.data(), (ULONG)bytes.size(), digest, sizeof(digest));
    BCryptCloseAlgorithmProvider(alg, 0);
    if (status != 0) {
        logf("sim: BCryptHash(SHA256) failed (status=0x%08x)", (unsigned)status);
        return false;
    }
    if (std::memcmp(digest, kExpectedSha256, sizeof(kExpectedSha256)) != 0) {
        char gotHex[65]{};
        for (int i = 0; i < 32; ++i) std::snprintf(gotHex + i * 2, 3, "%02x", digest[i]);
        logf("sim: baserom.us.z64 SHA-256 mismatch (got=%s expected=17ce077343c6133f8c9f2d6d6d9a4ab62c8cd2aa57c40aea1f490b4c8bb21d91)",
             gotHex);
        return false;
    }

    const std::wstring dllPath = dataDir + L"\\sm64.dll";
    HMODULE lib = LoadLibraryExW(dllPath.c_str(), nullptr,
                                 LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!lib) {
        logf("sim: LoadLibraryExW(sm64.dll) failed (err=%lu)", (unsigned long)GetLastError());
        return false;
    }

    setMarioVelocity        = reinterpret_cast<void (*)(int32_t, float, float, float)>(GetProcAddress(lib, "sm64_set_mario_velocity"));
    setMarioForwardVelocity = reinterpret_cast<void (*)(int32_t, float)>(GetProcAddress(lib, "sm64_set_mario_forward_velocity"));
    setMarioFaceAngle       = reinterpret_cast<void (*)(int32_t, float)>(GetProcAddress(lib, "sm64_set_mario_faceangle"));
    setMarioWaterLevel      = reinterpret_cast<void (*)(int32_t, int32_t)>(GetProcAddress(lib, "sm64_set_mario_water_level"));
    setMarioHealth          = reinterpret_cast<void (*)(int32_t, uint16_t)>(GetProcAddress(lib, "sm64_set_mario_health"));
    setMarioAnimation       = reinterpret_cast<void (*)(int32_t, int32_t)>(GetProcAddress(lib, "sm64_set_mario_animation"));
    setMarioAnimFrame       = reinterpret_cast<void (*)(int32_t, int16_t)>(GetProcAddress(lib, "sm64_set_mario_anim_frame"));

    rom.swap(bytes);
    {
        std::lock_guard guard(lock);
        sm64_global_init(rom.data(), atlas);
    }

    if (peachRom.loadFromRom(rom.data(), rom.size(), atlas + 704 * 64 * 4, 704)) {
        logf("peach ROM loaded: %u original N64 tris + 6 RGBA16 textures", peachRom.totalTris);
    } else {
        logf("peach ROM load failed");
    }

    audio.init(lib, rom.data(), lock, openAudio);
    return true;
}

void Sm64Sim::loadTerrain(const SimFrame& f) {
    auto addTri = [&](int i, V a, V b, V c) {
        const V verts[3] = {
            worldToSm64(a, origin),
            worldToSm64(b, origin),
            worldToSm64(c, origin)
        };
        for (int j = 0; j < 3; ++j) {
            surf[i].vertices[j][0] = lround(verts[j].x);
            surf[i].vertices[j][1] = lround(verts[j].y);
            surf[i].vertices[j][2] = lround(verts[j].z);
        }
    };

    V g[9];
    for (int i = 0; i < 9; ++i) {
        g[i] = {
            f.foot.x + kFloorStep * (float)(i % 3 - 1),
            f.foot.y + kFloorStep * (float)(i / 3 - 1),
            f.ground[i]
        };
    }

    int k = 0;
    for (int i : {0, 1, 3, 4}) {
        addTri(k++, g[i], g[i + 1], g[i + 4]);
        addTri(k++, g[i], g[i + 4], g[i + 3]);
    }

    for (int i = 0; i < 8; ++i) {
        V n = f.norm[i];
        V a = f.wall[i];
        if (n.len() < 0.5f) {
            a = f.foot + V{12.0f, 0.0f, 0.0f};
            n = {-1.0f, 0.0f, 0.0f};
        }
        // Compact wall quad (0.56m wide) so narrow paths, doorways, gates, and alleys NEVER get sealed shut!
        constexpr float hw = 0.28f;
        const V d = {-n.y * hw, n.x * hw, 0.0f};
        const V z = {0.0f, 0.0f, 1.45f};
        addTri(k++, a - d - z, a + d - z, a + d + z);
        addTri(k++, a - d - z, a + d + z, a - d + z);
    }

    sm64_static_surfaces_load(surf, 24);
}

void Sm64Sim::savePrevPose() {
    const uint32_t clampedTris = std::min<uint32_t>(geo.numTrianglesUsed, rig::MAX_TRIS_CAP);
    if (clampedTris > 0) {
        prevOrigin = origin;
        prevFoot = pos;
        prevTriCount = clampedTris;
        // Zero-copy pointer swap between double-buffered position & normal arrays!
        std::swap(curPosPtr, prevPosPtr);
        std::swap(curNormPtr, prevNormPtr);
        geo.position = curPosPtr;
        geo.normal = curNormPtr;
        hasPrevPose = true;
    } else {
        hasPrevPose = false;
    }
}

bool Sm64Sim::ensureRigCaptured() {
    if (marioRig.ready) return true;
    if (id < 0 || !setMarioAnimation || !setMarioFaceAngle) return false;

    std::lock_guard guard(lock);
    if (marioRig.ready) return true;

    // Save Mario's state, tick one clean A-pose frame (faceAngle = pi -> +Y forward), then restore!
    const float savedPos[3] = { mario.position[0], mario.position[1], mario.position[2] };
    const uint32_t savedAct = mario.action;
    const float savedFace = mario.faceAngle;

    if (savedAct == ACT_CUSTOM_POSE) {
        sm64_set_mario_action(id, ACT_IDLE);
        SM64MarioInputs z0{};
        sm64_mario_tick(id, &z0, &mario, &geo);
    }

    sm64_set_mario_action(id, ACT_CUSTOM_POSE);
    sm64_set_mario_position(id, 0.0f, 0.0f, 0.0f);
    setMarioFaceAngle(id, kPi);
    setMarioAnimation(id, MARIO_ANIM_A_POSE);
    if (setMarioAnimFrame) setMarioAnimFrame(id, 0);

    SM64MarioInputs zeroIn{};
    sm64_mario_tick(id, &zeroIn, &mario, &geo);
    if (geo.numTrianglesUsed > rig::MAX_TRIS_CAP) {
        geo.numTrianglesUsed = (uint16_t)rig::MAX_TRIS_CAP;
    }

    const bool ok = marioRig.captureFromAPose(curPosPtr, curNormPtr, colors, uv,
                                              geo.numTrianglesUsed, kSm64Scale);

    // Restore Mario cleanly
    sm64_set_mario_position(id, savedPos[0], savedPos[1], savedPos[2]);
    setMarioFaceAngle(id, savedFace);
    sm64_set_mario_action(id, savedAct ? savedAct : ACT_IDLE);

    if (ok) {
        logf("rig: captured 15 Mario body parts (%u tris)", (unsigned)geo.numTrianglesUsed);
    }
    return ok;
}

void Sm64Sim::ensureInstance(SimFrame& f, V anchor) {
    std::lock_guard guard(lock);
    if (run != f.run || id < 0) {
        if (id >= 0) sm64_mario_delete(id);
        origin = pos = prevOrigin = prevFoot = anchor;
        hasPrevPose = false;
        prevTriCount = 0;
        f.foot = anchor;
        for (int i = 0; i < 9; ++i) f.ground[i] = anchor.z - 1.0f;
        for (int i = 0; i < 8; ++i) {
            f.norm[i] = {};
            f.wall[i] = {};
        }
        loadTerrain(f);
        id = sm64_mario_create(0.0f, 8.0f, 0.0f);
        if (id >= 0) {
            sm64_set_mario_action(id, ACT_IDLE);
            run = f.run;
            SM64MarioInputs z0{};
            sm64_mario_tick(id, &z0, &mario, &geo);
            if (geo.numTrianglesUsed > rig::MAX_TRIS_CAP) {
                geo.numTrianglesUsed = (uint16_t)rig::MAX_TRIS_CAP;
            }
        }
    }
    if (id >= 0) ensureRigCaptured();
}

bool Sm64Sim::simulate(SimFrame& f) {
    std::lock_guard guard(lock);
    if (run != f.run) {
        if (id >= 0) sm64_mario_delete(id);
        origin = pos = prevOrigin = prevFoot = f.foot;
        hasPrevPose = false;
        prevTriCount = 0;
        loadTerrain(f);
        id = sm64_mario_create(0.0f, 8.0f, 0.0f);
        if (id < 0) return false;
        sm64_set_mario_action(id, ACT_IDLE);
        run = f.run;
        logf("start %d", run);
        // Warm one idle tick & capture the 15-part Mario rig immediately!
        SM64MarioInputs z0{};
        sm64_mario_tick(id, &z0, &mario, &geo);
        ensureRigCaptured();
        sm64_set_mario_position(id, 0.0f, 8.0f, 0.0f);
    } else if (f.ticks > 0) {
        savePrevPose();
    }

    if ((pos - origin).len() > 26.0f) {
        origin = pos;
        sm64_set_mario_position(id, 0.0f, 0.0f, 0.0f);
    }

    loadTerrain(f);
    if (setMarioWaterLevel) {
        const int32_t wl = f.hasWater ? (int32_t)lround((f.waterZ - origin.z) * kSm64Scale) : -11000;
        setMarioWaterLevel(id, wl);
    }
    if (f.hasWater && setMarioHealth && mario.health < 0x680) {
        setMarioHealth(id, 0x880);
    }

    SM64MarioInputs input{};
    input.camLookX = -sinf(f.rot.z);
    input.camLookZ = -cosf(f.rot.z);
    input.stickX   = f.sx;
    input.stickY   = f.sy;
    input.buttonA  = (uint8_t)f.jump;
    input.buttonB  = (uint8_t)f.punch;
    input.buttonZ  = (uint8_t)f.crouch;

    for (int i = 0; i < f.ticks; ++i) {
        sm64_mario_tick(id, &input, &mario, &geo);
        if (geo.numTrianglesUsed > rig::MAX_TRIS_CAP) {
            geo.numTrianglesUsed = (uint16_t)rig::MAX_TRIS_CAP;
        }
        pos = sm64ToWorld(mario.position[0], mario.position[1], mario.position[2], origin);
        const bool bljAct = (mario.action == ACT_LONG_JUMP ||
                             mario.action == ACT_LONG_JUMP_LAND ||
                             mario.action == ACT_LONG_JUMP_LAND_STOP);
        const bool airAct = (mario.action & ACT_FLAG_AIR) != 0;
        const float maxStep = bljAct ? 120.0f : (airAct ? 12.0f : 3.5f);
        const float maxDrop = (bljAct || airAct) ? 80.0f : 2.5f;
        if (!pos.ok() || (pos - f.foot).len() > maxStep ||
            (!f.hasWater && pos.z < f.ground[4] - maxDrop) || mario.health < 256) {
            return false;
        }
    }

    if (geo.numTrianglesUsed > rig::MAX_TRIS_CAP) {
        geo.numTrianglesUsed = (uint16_t)rig::MAX_TRIS_CAP;
    }
    f.result = pos;
    f.triangles = (int)geo.numTrianglesUsed;
    return true;
}

void Sm64Sim::finalizeSM64Mesh(SimFrame& f, const rig::CarriedWeapons& carried, float wepObjScale, bool usePeach) {
    if (geo.numTrianglesUsed > rig::MAX_TRIS_CAP) {
        geo.numTrianglesUsed = (uint16_t)rig::MAX_TRIS_CAP;
    }
    if (geo.numTrianglesUsed < (uint16_t)rig::TOTAL_TRIS) return;

    rig::AttachFrame af{};
    const bool needAttach = carried.any();
    if (needAttach) {
        rig::MarioRig::extractSM64AttachFrame(curPosPtr, geo.numTrianglesUsed, origin,
                                              kSm64Scale, mario.faceAngle, af);
    }
    if (usePeach) {
        rig::MarioRig::replaceSM64WithPeach(peachRom, curPosPtr, curNormPtr, colors, uv,
                                            geo.numTrianglesUsed, origin, kSm64Scale, mario.faceAngle);
    }
    if (needAttach && af.valid) {
        uint32_t triCursor = std::min<uint32_t>(geo.numTrianglesUsed, rig::MAX_TRIS_CAP);
        rig::emitCarriedWeapons(carried, af, 1.0f, wepObjScale, true, true,
                                origin, curPosPtr, curNormPtr, colors, uv, kSm64Scale, triCursor);
        geo.numTrianglesUsed = (uint16_t)std::min<uint32_t>(triCursor, rig::MAX_TRIS_CAP);
    }
    f.triangles = (int)geo.numTrianglesUsed;
}

void Sm64Sim::shutdown() {
    audio.shutdown();
    std::lock_guard guard(lock);
    if (id >= 0) {
        sm64_mario_delete(id);
        id = -1;
    }
    hasPrevPose = false;
    prevTriCount = 0;
}

} // namespace v64::sim
