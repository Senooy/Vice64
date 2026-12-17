#include "rig/peach_rom.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <initializer_list>

namespace v64::rig {

namespace {

inline uint32_t rd32(const uint8_t* p) {
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | (uint32_t)p[3];
}

inline uint16_t rd16(const uint8_t* p) {
    return (uint16_t)(((uint16_t)p[0] << 8) | (uint16_t)p[1]);
}

inline int16_t rds16(const uint8_t* p) {
    return (int16_t)rd16(p);
}

// Self-contained Nintendo MIO0 decompressor (matches SM64 US ROM format).
bool decodeMIO0(const uint8_t* src, size_t maxSrc, std::vector<uint8_t>& out) {
    if (maxSrc < 16 || std::memcmp(src, "MIO0", 4) != 0) return false;
    uint32_t destSize  = rd32(src + 4);
    uint32_t compOff   = rd32(src + 8);
    uint32_t uncompOff = rd32(src + 12);
    if (destSize == 0 || destSize > 2 * 1024 * 1024 || compOff >= maxSrc || uncompOff >= maxSrc) return false;
    out.resize(destSize);
    size_t bp = 16, cp = compOff, up = uncompOff, wp = 0;
    uint32_t bits = 0;
    int left = 0;
    while (wp < destSize) {
        if (left == 0) {
            if (bp + 4 > maxSrc) return false;
            bits = rd32(src + bp);
            bp += 4;
            left = 32;
        }
        if (bits & 0x80000000u) {
            if (up >= maxSrc) return false;
            out[wp++] = src[up++];
        } else {
            if (cp + 2 > maxSrc) return false;
            uint8_t b0 = src[cp++], b1 = src[cp++];
            size_t len  = (size_t)(b0 >> 4) + 3;
            size_t disp = (size_t)(((b0 & 0x0F) << 8) | b1) + 1;
            if (disp > wp) return false;
            for (size_t k = 0; k < len && wp < destSize; ++k) {
                out[wp] = out[wp - disp];
                wp++;
            }
        }
        bits <<= 1;
        left--;
    }
    return true;
}

struct TexDesc {
    uint32_t segAddr;
    int w, h;
};

constexpr TexDesc PEACH_TEX[PeachRomModel::NUM_TEXTURES] = {
    { 0x05000A28u, 32, 32 }, // slot 0: skin/face/neck/arms (clamp)
    { 0x05002A28u, 16, 16 }, // slot 1: lips/crown gold (clamp)
    { 0x05002C28u, 16, 16 }, // slot 2: sapphire chest brooch (clamp)
    { 0x05002E28u, 32, 32 }, // slot 3: iconic SM64 blue eyes (clamp)
    { 0x05003E28u, 16, 16 }, // slot 4: crown ruby/sapphire jewels (clamp)
    { 0x05004028u, 32, 32 }, // slot 5: pink dress gradient (wrap-S, clamp-T!)
};

int findTexSlot(uint32_t segAddr) {
    for (int i = 0; i < PeachRomModel::NUM_TEXTURES; ++i) {
        if (PEACH_TEX[i].segAddr == segAddr) return i;
    }
    return -1;
}

struct F3dVtx {
    int16_t x, y, z, s, t;
    int8_t nx, ny, nz;
};

struct F3dState {
    F3dVtx vbuf[16]{};
    uint32_t curTex = 0;
    int curW = 32, curH = 32;
    bool useTex = false;
    float scS = 1.0f, scT = 1.0f;
    uint32_t cc0 = 0, cc1 = 0;
    float colR = 1.0f, colG = 1.0f, colB = 1.0f;
};

void parseDL(const std::vector<uint8_t>& seg, uint32_t addr, F3dState& st, std::vector<PeachVert>& out, int depth = 0) {
    if (depth > 8 || (addr >> 24) != 0x05u) return;
    size_t p = (size_t)(addr & 0x00FFFFFFu);
    while (p + 8 <= seg.size()) {
        uint32_t w0 = rd32(seg.data() + p);
        uint32_t w1 = rd32(seg.data() + p + 4);
        p += 8;
        uint8_t op = (uint8_t)(w0 >> 24);
        if (op == 0xB8u) { // G_ENDDL
            break;
        } else if (op == 0x06u) { // G_DL
            parseDL(seg, w1, st, out, depth + 1);
            if ((w0 >> 16) & 0xFFu) break;
        } else if (op == 0x03u) { // G_MOVEMEM (diffuse light L1 = material RGB)
            if (((w0 >> 16) & 0xFFu) == 0x86u && (w1 >> 24) == 0x05u) {
                size_t lo = (size_t)(w1 & 0x00FFFFFFu);
                if (lo + 3 <= seg.size()) {
                    st.colR = seg[lo] / 255.0f;
                    st.colG = seg[lo + 1] / 255.0f;
                    st.colB = seg[lo + 2] / 255.0f;
                }
            }
        } else if (op == 0xBBu) { // G_TEXTURE
            uint16_t scS = (uint16_t)(w1 >> 16), scT = (uint16_t)(w1 & 0xFFFFu);
            st.useTex = (scS != 0 || scT != 0);
            st.scS = (scS == 0xFFFFu) ? 1.0f : (scS / 65536.0f);
            st.scT = (scT == 0xFFFFu) ? 1.0f : (scT / 65536.0f);
        } else if (op == 0xFCu) { // G_SETCOMBINE
            st.cc0 = w0 & 0x00FFFFFFu;
            st.cc1 = w1;
        } else if (op == 0xFDu) { // G_SETTIMG
            st.curTex = w1;
        } else if (op == 0xF2u) { // G_SETTILESIZE
            int uls = (int)((w0 >> 12) & 0xFFFu), ult = (int)(w0 & 0xFFFu);
            int lrs = (int)((w1 >> 12) & 0xFFFu), lrt = (int)(w1 & 0xFFFu);
            st.curW = std::max(1, ((lrs - uls) >> 2) + 1);
            st.curH = std::max(1, ((lrt - ult) >> 2) + 1);
        } else if (op == 0x04u) { // G_VTX
            int n  = (int)((w0 >> 20) & 0xFu) + 1;
            int v0 = (int)((w0 >> 16) & 0xFu);
            if ((w1 >> 24) == 0x05u) {
                size_t vo = (size_t)(w1 & 0x00FFFFFFu);
                for (int k = 0; k < n && (v0 + k) < 16 && vo + (size_t)(k + 1) * 16 <= seg.size(); ++k) {
                    const uint8_t* vp = seg.data() + vo + (size_t)k * 16;
                    F3dVtx& dst = st.vbuf[v0 + k];
                    dst.x = rds16(vp + 0); dst.y = rds16(vp + 2); dst.z = rds16(vp + 4);
                    dst.s = rds16(vp + 8); dst.t = rds16(vp + 10);
                    dst.nx = (int8_t)vp[12]; dst.ny = (int8_t)vp[13]; dst.nz = (int8_t)vp[14];
                }
            }
        } else if (op == 0xBFu) { // G_TRI1
            int idx[3] = {
                (int)(((w1 >> 16) & 0xFFu) / 10u),
                (int)(((w1 >> 8) & 0xFFu) / 10u),
                (int)((w1 & 0xFFu) / 10u)
            };
            int slot = (st.useTex && st.cc0 == 0x127E24u && st.cc1 == 0xFFFFFBFDu) ? findTexSlot(st.curTex) : -1;
            float tw = (slot >= 0) ? (float)PEACH_TEX[slot].w : 32.0f;
            float th = (slot >= 0) ? (float)PEACH_TEX[slot].h : 32.0f;
            for (int k = 0; k < 3; ++k) {
                if (idx[k] < 0 || idx[k] >= 16) continue;
                const F3dVtx& v = st.vbuf[idx[k]];
                PeachVert pv{};
                pv.lx = (float)v.x; pv.ly = (float)v.y; pv.lz = (float)v.z;
                float nx = (float)v.nx, ny = (float)v.ny, nz = (float)v.nz;
                float nl = std::sqrt(nx * nx + ny * ny + nz * nz);
                if (nl > 1e-4f) {
                    float invNl = 1.0f / nl;
                    pv.nx = nx * invNl; pv.ny = ny * invNl; pv.nz = nz * invNl;
                } else {
                    pv.nx = 1.0f; pv.ny = 0.0f; pv.nz = 0.0f;
                }
                pv.r = st.colR; pv.g = st.colG; pv.b = st.colB;
                if (slot >= 0) {
                    pv.u = ((float)v.s * st.scS) / (32.0f * tw);
                    pv.v = ((float)v.t * st.scT) / (32.0f * th) + 100.0f * (float)(slot + 1);
                } else {
                    // Untextured G_CC_SHADE (golden hair, sapphire earrings, white opera gloves) -> pure vertex color!
                    pv.u = 1.0f;
                    pv.v = 1.0f;
                }
                out.push_back(pv);
            }
        }
    }
}

} // namespace

bool PeachRomModel::loadFromRom(const uint8_t* rom, size_t romSize, uint8_t* atlasRow1Rgba, int atlasStridePx) {
    ready = false;
    totalTris = 0;
    for (int i = 0; i < PP_COUNT; ++i) parts[i].clear();
    if (!rom || romSize < GROUP10_MIO0_OFFSET + 64 || !atlasRow1Rgba || atlasStridePx < NUM_TEXTURES * 64) {
        return false;
    }

    std::vector<uint8_t> seg5;
    if (!decodeMIO0(rom + GROUP10_MIO0_OFFSET, romSize - GROUP10_MIO0_OFFSET, seg5)) return false;

    // 1. Decode all 6 original RGBA16 textures into 64x64 slots 0..5 of Row 1
    std::memset(atlasRow1Rgba, 0, (size_t)atlasStridePx * 64 * 4);
    for (int s = 0; s < NUM_TEXTURES; ++s) {
        size_t off = (size_t)(PEACH_TEX[s].segAddr & 0x00FFFFFFu);
        int w = PEACH_TEX[s].w, h = PEACH_TEX[s].h;
        if (off + (size_t)(w * h * 2) > seg5.size()) return false;
        for (int y = 0; y < h; ++y) {
            for (int x = 0; x < w; ++x) {
                uint16_t raw = rd16(seg5.data() + off + (size_t)(y * w + x) * 2);
                uint8_t r = (uint8_t)((((raw >> 11) & 31u) * 255u) / 31u);
                uint8_t g = (uint8_t)((((raw >> 6)  & 31u) * 255u) / 31u);
                uint8_t b = (uint8_t)((((raw >> 1)  & 31u) * 255u) / 31u);
                uint8_t a = (raw & 1u) ? 255u : 0u;
                size_t dst = ((size_t)y * (size_t)atlasStridePx + (size_t)(s * 64 + x)) * 4;
                atlasRow1Rgba[dst + 0] = r;
                atlasRow1Rgba[dst + 1] = g;
                atlasRow1Rgba[dst + 2] = b;
                atlasRow1Rgba[dst + 3] = a;
            }
        }
    }

    // 2. Parse all 16 original Peach F3D Display Lists into her articulated body parts
    auto loadPart = [&](PeachPartId pid, std::initializer_list<uint32_t> dls) {
        for (uint32_t dl : dls) {
            F3dState st{};
            parseDL(seg5, dl, st, parts[pid]);
        }
    };
    loadPart(PP_HIPS,   { 0x05007230u });
    loadPart(PP_SKIRT,  { 0x0500A108u });
    loadPart(PP_TORSO,  { 0x05006A18u, 0x050060E0u });
    loadPart(PP_HEAD,   { 0x05005CE0u, 0x050091A8u, 0x05008F80u }); // Open eyes + crown/hair + earrings!
    loadPart(PP_HAIR,   { 0x05007B18u });
    loadPart(PP_L_ARM,  { 0x05007EB8u, 0x050085C0u });              // Puffy pink sleeve + bare upper arm (Left +Z)
    loadPart(PP_L_FORE, { 0x05008808u });                           // White opera glove forearm
    loadPart(PP_L_HAND, { 0x05009560u });                           // White gloved hand
    loadPart(PP_R_ARM,  { 0x05008288u, 0x05008B10u });              // Puffy pink sleeve + bare upper arm (Right -Z)
    loadPart(PP_R_FORE, { 0x05008D58u });                           // White opera glove forearm
    loadPart(PP_R_HAND, { 0x050099A0u });                           // White gloved hand

    for (int i = 0; i < PP_COUNT; ++i) totalTris += (uint32_t)(parts[i].size() / 3);
    ready = (totalTris == (uint32_t)TOTAL_TRIS_EXPECTED);
    return ready;
}

} // namespace v64::rig
