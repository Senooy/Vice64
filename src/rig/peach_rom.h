#pragma once
#include <cstddef>
#include <cstdint>
#include <vector>

// Runtime extractor for the 100% original 1996 Nintendo 64 Princess Peach 3D model (776 triangles)
// and her 6 original RGBA16 textures directly from baserom.us.z64 (group10 MIO0 @ 0x16D870).
// Zero external asset files required!

namespace v64::rig {

enum PeachPartId : int {
    PP_HIPS = 0,
    PP_SKIRT,
    PP_TORSO,
    PP_HEAD,
    PP_HAIR,
    PP_L_ARM,
    PP_L_FORE,
    PP_L_HAND,
    PP_R_ARM,
    PP_R_FORE,
    PP_R_HAND,
    PP_COUNT
};

struct PeachVert {
    float lx, ly, lz; // exact ROM local coordinates (in SM64 Peach units)
    float nx, ny, nz; // unit local normal
    float r, g, b;    // diffuse material color [0..1]
    float u, v;       // untextured=(1,1); textured=(rawU, rawV + 100*(slot+1))
};

struct PeachRomModel {
    static constexpr uint32_t GROUP10_MIO0_OFFSET = 0x16D870u;
    static constexpr int NUM_TEXTURES = 6;
    static constexpr int TOTAL_TRIS_EXPECTED = 776;

    bool ready = false;
    uint32_t totalTris = 0;
    std::vector<PeachVert> parts[PP_COUNT];

    // Decode Peach's 6 original RGBA16 textures into Row 1 of our 704x128 atlas (`atlasRow1Rgba` starts at y=64)
    // and extract all 776 original triangles across her 11 articulated body parts.
    bool loadFromRom(const uint8_t* rom, size_t romSize, uint8_t* atlasRow1Rgba, int atlasStridePx = 704);
};

} // namespace v64::rig
