#include "render/scene_renderer.h"

#include <immintrin.h>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <iterator>
#include <type_traits>

#include "core/config.h"
#include "core/log.h"
#include "core/math.h"
#include "sim/sim_types.h"
#include "sim/sm64_sim.h"

namespace v64::render {

using Microsoft::WRL::ComPtr;

namespace {

template <typename T>
inline const uint8_t* atlasDataPtr(const T& a) {
    if constexpr (std::is_pointer_v<std::remove_cvref_t<T>>) {
        return reinterpret_cast<const uint8_t*>(a);
    } else {
        return reinterpret_cast<const uint8_t*>(std::data(a));
    }
}

template <typename T>
inline size_t atlasByteSize(const T& a) {
    if constexpr (std::is_pointer_v<std::remove_cvref_t<T>>) {
        return 704u * 128u * 4u;
    } else {
        return std::size(a) * sizeof(*std::data(a));
    }
}

// Bilinearly sample Mario's 3x3 ground heightfield (centered on q.foot with spacing kFloorStep).
inline float sampleGround3x3(const sim::SimFrame& q, float wx, float wy) {
    constexpr float invStep = 1.0f / v64::kFloorStep;
    const float gx = std::clamp((wx - q.foot.x) * invStep + 1.0f, 0.0f, 2.0f);
    const float gy = std::clamp((wy - q.foot.y) * invStep + 1.0f, 0.0f, 2.0f);
    const int x0 = std::min(static_cast<int>(gx), 1);
    const int y0 = std::min(static_cast<int>(gy), 1);
    const float fx = gx - static_cast<float>(x0);
    const float fy = gy - static_cast<float>(y0);
    const int row0 = y0 * 3 + x0;
    const int row1 = row0 + 3;
    const float g00 = q.ground[row0];
    const float g10 = q.ground[row0 + 1];
    const float g01 = q.ground[row1];
    const float g11 = q.ground[row1 + 1];
    const float a = g00 + (g10 - g00) * fx;
    const float b = g01 + (g11 - g01) * fx;
    return a + (b - a) * fy;
}

} // namespace

void RejectStats::dumpAndReset(const char* tag) {
    const unsigned a = fmt.exchange(0, std::memory_order_relaxed);
    const unsigned b = flags.exchange(0, std::memory_order_relaxed);
    const unsigned c = vp.exchange(0, std::memory_order_relaxed);
    const unsigned d = warm.exchange(0, std::memory_order_relaxed);
    const unsigned e = notReady.exchange(0, std::memory_order_relaxed);
    const unsigned f = lockBusy.exchange(0, std::memory_order_relaxed);
    const unsigned g = dupFrame.exchange(0, std::memory_order_relaxed);
    const unsigned h = depthFmt.exchange(0, std::memory_order_relaxed);
    auto& cfg = v64::config();
    v64::logf("scene stats (%s): fmt=%u flags=%u vp=%u warm=%u notReady=%u lock=%u dupFrame=%u depth=%u mv=%d gb=%d dp=%d sh=%d",
              tag, a, b, c, d, e, f, g, h,
              cfg.mvMode.load(std::memory_order_relaxed),
              cfg.gbufMode.load(std::memory_order_relaxed),
              cfg.depthMode.load(std::memory_order_relaxed),
              cfg.shadowMode.load(std::memory_order_relaxed));
}

void History64::update(Scene64& mesh, const D3D12_VIEWPORT& view, uint64_t frame,
                       float mx, float my, int mvMode) {
    const bool frameValid =
        (generation == mesh.generation) &&
        (width == view.Width) && (height == view.Height) &&
        (frame > token) && (frame - token <= 4) &&
        std::isfinite(mx) && std::isfinite(my) &&
        std::fabs(mx) > 0.0001f && std::fabs(my) > 0.0001f;

    const bool computeMv = frameValid && (mvMode != 1) && (mvMode != 4);
    const float f = mesh.scale * 0.5f * view.Height;
    const float maxDx = view.Width * 0.35f;
    const float maxDy = view.Height * 0.35f;

    float scaleX = 0.0f;
    float scaleY = 0.0f;
    if (computeMv) {
        if (mvMode == 2) {
            scaleX = -1.0f / mx;
            scaleY = -1.0f / my;
        } else if (mvMode == 3) {
            scaleX = 1.0f / view.Width;
            scaleY = 1.0f / view.Height;
        } else {
            scaleX = 1.0f / mx;
            scaleY = 1.0f / my;
        }
    }

    const V fwd = mesh.fwd;
    const V right = mesh.right;
    const V up = mesh.up;
    const float nearZ = mesh.nearZ;

    auto processSpan = [&](Vertex64* verts, UINT spanLen, Projection* hist, UINT prevLen) {
        const UINT mvEnd = computeMv ? std::min(spanLen, prevLen) : 0u;

        // Loop 1: branchless motion-vector calculation (1 division per vertex)
        for (UINT k = 0; k < mvEnd; ++k) {
            Vertex64& v = verts[k];
            const float z = v.relative.dot(fwd);
            float cx = FLT_MAX;
            float cy = 0.0f;
            if (z > nearZ) {
                const float invZ = f / z;
                const float px = v.relative.dot(right) * invZ;
                const float py = -v.relative.dot(up) * invZ;
                if (std::isfinite(px) && std::isfinite(py)) {
                    cx = px;
                    cy = py;
                }
            }
            const Projection before = hist[k];
            float outDx = 0.0f;
            float outDy = 0.0f;
            if (cx != FLT_MAX && before.x != FLT_MAX) {
                const float dx = before.x - cx;
                const float dy = before.y - cy;
                if (std::fabs(dx) < maxDx && std::fabs(dy) < maxDy) {
                    outDx = dx * scaleX;
                    outDy = dy * scaleY;
                }
            }
            v.dx = outDx;
            v.dy = outDy;
            hist[k] = {cx, cy};
        }

        // Loop 2: no prior history or MV disabled (project + zero velocity)
        for (UINT k = mvEnd; k < spanLen; ++k) {
            Vertex64& v = verts[k];
            const float z = v.relative.dot(fwd);
            float cx = FLT_MAX;
            float cy = 0.0f;
            if (z > nearZ) {
                const float invZ = f / z;
                const float px = v.relative.dot(right) * invZ;
                const float py = -v.relative.dot(up) * invZ;
                if (std::isfinite(px) && std::isfinite(py)) {
                    cx = px;
                    cy = py;
                }
            }
            v.dx = 0.0f;
            v.dy = 0.0f;
            hist[k] = {cx, cy};
        }
    };

    const UINT total = mesh.count;
    const bool hasPartner = (mesh.partnerCount > 0 && mesh.partnerStart + mesh.partnerCount <= total);
    const UINT pStart = hasPartner ? mesh.partnerStart : total;
    const UINT pCount = hasPartner ? mesh.partnerCount : 0u;
    const UINT pEnd = pStart + pCount;

    processSpan(mesh.data, pStart, prior, count);
    if (pCount > 0) {
        processSpan(mesh.data + pStart, pCount, priorPartner, partnerCount);
    }
    if (pEnd < total) {
        const UINT tailPrev = (count > pEnd) ? (count - pEnd) : 0u;
        processSpan(mesh.data + pEnd, total - pEnd, prior + pEnd, tailPrev);
    }

    width = view.Width;
    height = view.Height;
    count = hasPartner ? pStart : total;
    partnerCount = pCount;
    generation = mesh.generation;
    token = frame;
}

bool SceneRenderer::publish(const sim::Sm64Sim& sim, const sim::SimFrame& q, float zn, float zf,
                            float alpha, float sunDirX, float sunDirY, float dayFactor,
                            const PoseOverride64* ov, UINT interpVertLimit,
                            UINT partnerStartVert, UINT partnerVertCount) {
    const UINT numTris = sim.geo.numTrianglesUsed;
    if (!numTris || numTris > MAX_TRIS_64) return false;

    if (!atlasSrc_.load(std::memory_order_relaxed)) {
        atlasBytes_.store(atlasByteSize(sim.atlas), std::memory_order_relaxed);
        atlasSrc_.store(atlasDataPtr(sim.atlas), std::memory_order_release);
    }

    const float pitch = q.rot.x;
    const float yaw = q.rot.z;
    const float cp = std::cos(pitch);
    const float sp = std::sin(pitch);
    const float cy = std::cos(yaw);
    const float sy = std::sin(yaw);
    const float fov = (q.fov > v64::kPi) ? (q.fov * (v64::kPi / 180.0f)) : q.fov;

    const bool useOv = (ov && ov->active);
    const UINT playerTrisNow = (interpVertLimit == UINT_MAX)
        ? numTris
        : std::min<UINT>(numTris, interpVertLimit / 3u);
    const bool interp = !useOv && sim.hasPrevPose &&
                        (sim.prevTriCount == playerTrisNow) &&
                        ((sim.pos - sim.prevFoot).len() < 1.5f) &&
                        (alpha >= 0.0f && alpha < 0.999f);
    const V smoothFoot = useOv ? ov->anchor : (interp ? (sim.prevFoot + (sim.pos - sim.prevFoot) * alpha) : sim.pos);

    // Lock-free back buffer acquisition (zero mutex contention with VODKA's 8 D3D12 worker threads).
    const int cur = publishedIdx_.load(std::memory_order_relaxed);
    const int back = 1 - cur;
    while (readerSlot_.load(std::memory_order_acquire) == back) {
        _mm_pause();
    }

    Scene64& sc = scenes_[back];
    sc.right = {cy, sy, 0.0f};
    sc.fwd = {-sy * cp, cy * cp, sp};
    sc.up = {sy * sp, -cy * sp, cp};
    sc.scale = 1.0f / std::tan(std::clamp(fov, 0.4f, 2.4f) * 0.5f);
    sc.nearZ = (zn > 0.001f && zn < 2.0f) ? zn : 0.1f;
    sc.farZ = (zf > 50.0f && zf < 1e6f) ? zf : 10000.0f;
    sc.generation = q.run;
    const UINT count = numTris * 3u;
    sc.count = count;
    if (partnerVertCount > 0 && partnerStartVert + partnerVertCount <= count) {
        sc.partnerStart = partnerStartVert;
        sc.partnerCount = partnerVertCount;
    } else {
        sc.partnerStart = 0;
        sc.partnerCount = 0;
    }

    const float* posPtr = sim.curPos();
    const float* normPtr = sim.curNorm();
    const float* colPtr = &sim.colors[0];
    const float* uvPtr = &sim.uv[0];
    Vertex64* dst = sc.data;

    constexpr float invS = 1.0f / v64::kSm64Scale;

    if (useOv) {
        const float mpx = sim.mario.position[0];
        const float mpy = sim.mario.position[1];
        const float mpz = sim.mario.position[2];
        const V anchorRel = ov->anchor - q.eye;
        const float scaledInvS = ov->scale * invS;
        const V sRight = ov->right * scaledInvS;
        const V sFwd = ov->fwd * scaledInvS;
        const V sUp = ov->up * scaledInvS;
        const V oRight = ov->right;
        const V oFwd = ov->fwd;
        const V oUp = ov->up;

        for (UINT i = 0; i < count; ++i) {
            const float* a = posPtr + 3u * i;
            const float* n = normPtr + 3u * i;
            const float* c = colPtr + 3u * i;
            const float lx = a[0] - mpx;
            const float ly = -(a[2] - mpz);
            const float lz = a[1] - mpy;
            const V rel = anchorRel + sRight * lx + sFwd * ly + sUp * lz;
            const V n1 = oRight * n[0] + oFwd * (-n[2]) + oUp * n[1];
            dst[i] = {rel, n1, {c[0], c[1], c[2]}, uvPtr[2u * i], uvPtr[2u * i + 1u], 0.0f, 0.0f};
        }
    } else {
        const V baseRel = sim.origin - q.eye;
        const UINT interpEnd = interp ? std::min<UINT>(count, interpVertLimit) : 0u;

        if (interpEnd > 0) {
            const float* prevPosPtr = sim.prevPos();
            const float* prevNormPtr = sim.prevNorm();
            const float oneMinusAlpha = 1.0f - alpha;
            const V prevRel = sim.prevOrigin - q.eye;
            const V blendedOriginRel = prevRel * oneMinusAlpha + baseRel * alpha;
            const float aScale = alpha * invS;
            const float pScale = oneMinusAlpha * invS;

            for (UINT i = 0; i < interpEnd; ++i) {
                const float* a = posPtr + 3u * i;
                const float* n = normPtr + 3u * i;
                const float* pa = prevPosPtr + 3u * i;
                const float* pn = prevNormPtr + 3u * i;
                const float* c = colPtr + 3u * i;
                const V rel{
                    blendedOriginRel.x + pa[0] * pScale + a[0] * aScale,
                    blendedOriginRel.y - pa[2] * pScale - a[2] * aScale,
                    blendedOriginRel.z + pa[1] * pScale + a[1] * aScale
                };
                const V n1{
                    pn[0] * oneMinusAlpha + n[0] * alpha,
                    -pn[2] * oneMinusAlpha - n[2] * alpha,
                    pn[1] * oneMinusAlpha + n[1] * alpha
                };
                dst[i] = {rel, n1, {c[0], c[1], c[2]}, uvPtr[2u * i], uvPtr[2u * i + 1u], 0.0f, 0.0f};
            }
        }

        for (UINT i = interpEnd; i < count; ++i) {
            const float* a = posPtr + 3u * i;
            const float* n = normPtr + 3u * i;
            const float* c = colPtr + 3u * i;
            const V rel{
                baseRel.x + a[0] * invS,
                baseRel.y - a[2] * invS,
                baseRel.z + a[1] * invS
            };
            const V n1{n[0], -n[2], n[1]};
            dst[i] = {rel, n1, {c[0], c[1], c[2]}, uvPtr[2u * i], uvPtr[2u * i + 1u], 0.0f, 0.0f};
        }
    }

    // Build ground-conforming soft contact / sun-shifted shadow mesh using a 7x7 vertex grid
    // (49 ground samples instead of 144, early-out when suppressed).
    if (ov && ov->hideShadow) {
        sc.shadowCount = 0;
    } else {
        const float gCenter = sampleGround3x3(q, smoothFoot.x, smoothFoot.y);
        const bool deepWater = (q.hasWater && (q.waterZ - gCenter > 0.65f));
        const float height = std::max(0.0f, smoothFoot.z - gCenter);
        const float clampedDay = std::clamp(dayFactor, 0.0f, 1.0f);
        const float baseOpacity = 0.46f + 0.30f * clampedDay;
        const float opacity = deepWater ? 0.0f : (baseOpacity * std::exp(-height * 0.28f));

        if (opacity <= 0.03f || height >= 8.5f) {
            sc.shadowCount = 0;
        } else {
            const float radius = 0.58f * std::clamp(1.0f - height * 0.07f, 0.44f, 1.0f);
            const float sunLen = std::sqrt(sunDirX * sunDirX + sunDirY * sunDirY);
            const float sx = (sunLen > 0.01f) ? (sunDirX / sunLen) : 0.6f;
            const float sy2 = (sunLen > 0.01f) ? (sunDirY / sunLen) : 0.8f;
            const float sunShift = std::min(0.45f, 0.10f + height * 0.07f) * clampedDay;
            const float stretch = 1.0f + 0.28f * clampedDay;
            const float cx = smoothFoot.x + sx * sunShift;
            const float cy2 = smoothFoot.y + sy2 * sunShift;
            const float px = -sy2;
            const float py = sx;
            const float rStretch = radius * stretch;

            ShadowVert64 grid[SHADOW_GRID + 1][SHADOW_GRID + 1];
            constexpr float step = 2.0f / static_cast<float>(SHADOW_GRID);
            for (UINT gy = 0; gy <= SHADOW_GRID; ++gy) {
                const float vCoord = -1.0f + static_cast<float>(gy) * step;
                const float vr = vCoord * radius;
                const float rowBaseX = cx + px * vr;
                const float rowBaseY = cy2 + py * vr;
                for (UINT gx = 0; gx <= SHADOW_GRID; ++gx) {
                    const float uCoord = -1.0f + static_cast<float>(gx) * step;
                    const float urs = uCoord * rStretch;
                    const float wx = rowBaseX + sx * urs;
                    const float wy = rowBaseY + sy2 * urs;
                    const float wz = sampleGround3x3(q, wx, wy) + 0.048f;
                    grid[gy][gx] = {V{wx, wy, wz} - q.eye, uCoord, vCoord, opacity};
                }
            }

            UINT sCount = 0;
            ShadowVert64* sDst = sc.shadow;
            for (UINT gy = 0; gy < SHADOW_GRID; ++gy) {
                for (UINT gx = 0; gx < SHADOW_GRID; ++gx) {
                    const ShadowVert64& a0 = grid[gy][gx];
                    const ShadowVert64& a1 = grid[gy][gx + 1];
                    const ShadowVert64& a2 = grid[gy + 1][gx + 1];
                    const ShadowVert64& a3 = grid[gy + 1][gx];
                    sDst[sCount++] = a0;
                    sDst[sCount++] = a1;
                    sDst[sCount++] = a2;
                    sDst[sCount++] = a0;
                    sDst[sCount++] = a2;
                    sDst[sCount++] = a3;
                }
            }
            sc.shadowCount = sCount;
        }
    }

    publishedIdx_.store(back, std::memory_order_seq_cst);
    ready.store(true, std::memory_order_release);
    return true;
}

bool SceneRenderer::ensureFrameSnapshot(uint64_t frame, const D3D12_VIEWPORT& vp,
                                        uint64_t factors, int mvMode, int gbMode) {
    if (frameSnap.frame == frame && frameSnap.w == vp.Width && frameSnap.h == vp.Height &&
        frameSnap.upload && frameSnap.count) {
        frameSnap.cam.clip[2] = static_cast<float>(gbMode);
        frameSnap.cam.clip[3] = (mvMode == 1) ? 1.0f : 0.0f;
        return true;
    }

    // Pin the currently published Scene64 slot with Dekker handshake so publish() never overwrites it mid-read.
    int idx = 0;
    for (;;) {
        idx = publishedIdx_.load(std::memory_order_acquire);
        readerSlot_.store(idx, std::memory_order_seq_cst);
        if (publishedIdx_.load(std::memory_order_seq_cst) == idx) break;
    }
    struct SlotUnpin {
        std::atomic<int>& slot;
        ~SlotUnpin() { slot.store(-1, std::memory_order_release); }
    } unpin{readerSlot_};

    Scene64& sc = scenes_[idx];
    if (!sc.count) return false;

    float mv[2]{};
    std::memcpy(mv, &factors, sizeof(mv));
    if (history64.generation != sc.generation) {
        auto& cfg = v64::config();
        v64::logf("motion factors %.4f, %.4f mv=%d gb=%d dp=%d sh=%d vp=%.0fx%.0f mode=%s",
                  mv[0], mv[1], mvMode, gbMode,
                  cfg.depthMode.load(std::memory_order_relaxed),
                  cfg.shadowMode.load(std::memory_order_relaxed),
                  vp.Width, vp.Height,
                  patchedHostActive.load(std::memory_order_relaxed) ? "host-bridge" : "standalone-hook");
    }

    history64.update(sc, vp, frame, mv[0], mv[1], mvMode);

    ComPtr<ID3D12Resource> upload;
    D3D12_GPU_VIRTUAL_ADDRESS marioVA = 0;
    D3D12_GPU_VIRTUAL_ADDRESS shadowVA = 0;

    if (patchedHostActive.load(std::memory_order_relaxed)) {
        // Host bridge manages lifetime via list.keep(); allocate per-frame buffer so DepthProbe Marker retires cleanly.
        if (FAILED(gpu.upload(sc.data, sizeof(Vertex64) * sc.count, upload))) return false;
        marioVA = upload->GetGPUVirtualAddress();
        if (sc.shadowCount > 0) {
            ComPtr<ID3D12Resource> sbuf;
            D3D12_GPU_VIRTUAL_ADDRESS unused = 0;
            uploadRing.write(gpu.device.Get(), sc.data, 1, sc.shadow, sc.shadowCount, sbuf, unused, shadowVA);
        }
    } else {
        if (!uploadRing.write(gpu.device.Get(), sc.data, sc.count, sc.shadow, sc.shadowCount,
                              upload, marioVA, shadowVA)) {
            return false;
        }
    }

    const float zn = sc.nearZ;
    const float zf = sc.farZ;
    frameSnap.cam = {
        sc.right, sc.scale * vp.Height / vp.Width,
        sc.up, sc.scale,
        sc.fwd, 0.0f,
        {zn * zf / (zf - zn), -zn / (zf - zn), static_cast<float>(gbMode), (mvMode == 1) ? 1.0f : 0.0f}
    };
    frameSnap.frame = frame;
    frameSnap.w = vp.Width;
    frameSnap.h = vp.Height;
    frameSnap.count = sc.count;
    frameSnap.shadowCount = sc.shadowCount;
    frameSnap.upload = std::move(upload);
    frameSnap.marioVA = marioVA;
    frameSnap.shadowVA = shadowVA;
    return true;
}

ID3D12Resource* SceneRenderer::renderDepthCore(ID3D12GraphicsCommandList* l, const CmdOps64& ops,
                                               uint64_t frame, UINT df, UINT flags,
                                               const D3D12_VIEWPORT* vp, const RECT* rect,
                                               uint64_t factors, size_t depthRes, UINT sameRes,
                                               UINT rtCount, UINT rt0Fmt) {
    if (dprobeLogCount_.load(std::memory_order_relaxed) < 8 &&
        dprobeLogCount_.fetch_add(1, std::memory_order_relaxed) < 8) {
        v64::logf("depthPass df=%u flags=%u %.0fx%.0f rts=%u rt0=%u same=%u res=0x%llx",
                  df, flags, vp->Width, vp->Height, rtCount, rt0Fmt, sameRes,
                  static_cast<unsigned long long>(depthRes));
    }

    auto& cfg = v64::config();
    const int dpMode = cfg.depthMode.load(std::memory_order_relaxed);
    if (dpMode == 2) return nullptr;
    if (!sameRes) return nullptr;
    if (dpMode == 0 && rtCount != 0) return nullptr;
    if ((flags & 1u) || !df ||
        vp->TopLeftX != 0.0f || vp->TopLeftY != 0.0f ||
        rect->left > 0 || rect->top > 0 ||
        rect->right < vp->Width - 1.0f || rect->bottom < vp->Height - 1.0f) {
        return nullptr;
    }
    if (warm.state.load(std::memory_order_acquire) != 2) return nullptr;
    if (!ready.load(std::memory_order_acquire)) return nullptr;

    std::lock_guard lock(renderLock_);
    if (!ready.load(std::memory_order_relaxed)) return nullptr;
    if (df != gpu.depth || !gpu.pipelineDepth) return nullptr;

    if (frame != lastDepthSeenFrame_) {
        lastDepthSeenFrame_ = frame;
        seenDepthCount_ = 0;
    }
    for (int i = 0; i < seenDepthCount_; ++i) {
        if (seenDepthRes_[i] == depthRes) return nullptr;
    }
    if (seenDepthCount_ >= 2) return nullptr;

    if (!ensureFrameSnapshot(frame, *vp, factors,
                             cfg.mvMode.load(std::memory_order_relaxed),
                             cfg.gbufMode.load(std::memory_order_relaxed))) {
        return nullptr;
    }

    ID3D12PipelineState* dpso = (cfg.stencilMode.load(std::memory_order_relaxed) != 0 && gpu.pipelineDepthKeep)
        ? gpu.pipelineDepthKeep.Get()
        : gpu.pipelineDepth.Get();
    ops.setPSO(l, dpso);
    ops.setRS(l, gpu.root.Get());
    ops.setSRV(l, 0, frameSnap.marioVA);
    ops.setConsts(l, 2, 16, &frameSnap.cam, 0);
    ops.setTopo(l, D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ops.draw(l, frameSnap.count, 1, 0, 0);

    seenDepthRes_[seenDepthCount_++] = depthRes;
    lastDepthRes.store(depthRes, std::memory_order_relaxed);
    lastDepthFrame.store(frame, std::memory_order_relaxed);
    depthDraws.fetch_add(1, std::memory_order_relaxed);

    ComPtr<ID3D12Resource> ret = frameSnap.upload;
    return ret.Detach();
}

bool SceneRenderer::renderShadowCore(ID3D12GraphicsCommandList* l, const CmdOps64& ops,
                                     uint64_t frame, UINT df, const D3D12_VIEWPORT& vp,
                                     const RECT& rect, UINT targetFmt, uintptr_t rtvRes) {
    const int shMode = v64::config().shadowMode.load(std::memory_order_relaxed);
    if (shMode == 1) return false;
    if (targetFmt == 0 && shMode == 0 && hdrForwardSeen.load(std::memory_order_relaxed)) return false;
    if (targetFmt != 0 && shMode == 2) return false;
    if (warm.state.load(std::memory_order_acquire) != 2 || !ready.load(std::memory_order_acquire)) return false;
    if (vp.TopLeftX != 0.0f || vp.TopLeftY != 0.0f ||
        rect.left > 0 || rect.top > 0 ||
        rect.right < vp.Width - 1.0f || rect.bottom < vp.Height - 1.0f) {
        return false;
    }

    std::lock_guard lock(renderLock_);
    if (!ready.load(std::memory_order_relaxed) || df != gpu.depth) return false;

    ID3D12PipelineState* pso = (targetFmt == 10)
        ? gpu.pipelineShadowHdr10.Get()
        : ((targetFmt == 26) ? gpu.pipelineShadowHdr26.Get() : gpu.pipelineShadow.Get());
    if (!pso) return false;
    if (frameSnap.frame != frame || !frameSnap.shadowCount || !frameSnap.shadowVA) return false;

    if (frame != lastShadowFrame_) {
        lastShadowFrame_ = frame;
        seenShadowCount_ = 0;
    }
    const uintptr_t key = rtvRes ? rtvRes : static_cast<uintptr_t>(targetFmt + 1u);
    for (int i = 0; i < seenShadowCount_; ++i) {
        if (seenShadowRtv_[i] == key) return false;
    }
    if (seenShadowCount_ >= 8) return false;

    ops.setPSO(l, pso);
    ops.setRS(l, gpu.root.Get());
    ops.setSRV(l, 0, frameSnap.shadowVA);
    ops.setConsts(l, 2, 16, &frameSnap.cam, 0);
    ops.setTopo(l, D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ops.draw(l, frameSnap.shadowCount, 1, 0, 0);

    seenShadowRtv_[seenShadowCount_++] = key;
    shadowDraws.fetch_add(1, std::memory_order_relaxed);
    return true;
}

ID3D12Resource* SceneRenderer::renderSceneCore(ID3D12GraphicsCommandList* l, const CmdOps64& ops,
                                               uint64_t frame, const UINT* fmt, UINT df, UINT flags,
                                               const D3D12_VIEWPORT* vp, const RECT* rect,
                                               uint64_t factors, bool drawShadowInline,
                                               bool allowMultiPass) {
    if (passLogCount_.load(std::memory_order_relaxed) < 3 &&
        passLogCount_.fetch_add(1, std::memory_order_relaxed) < 3) {
        v64::logf("pass %u/%u/%u/%u/%u/%u depth=%u flags=%u %.0fx%.0f scissor=%ldx%ld",
                  fmt[0], fmt[1], fmt[2], fmt[3], fmt[4], fmt[5],
                  df, flags, vp->Width, vp->Height, rect->right, rect->bottom);
    }

    if (std::memcmp(fmt, materialFormats, sizeof(materialFormats)) != 0) {
        if (ready.load(std::memory_order_relaxed)) rejectStats.fmt.fetch_add(1, std::memory_order_relaxed);
        return nullptr;
    }
    if ((flags & 1u) || !df) {
        if (ready.load(std::memory_order_relaxed)) rejectStats.flags.fetch_add(1, std::memory_order_relaxed);
        return nullptr;
    }
    if (vp->TopLeftX != 0.0f || vp->TopLeftY != 0.0f ||
        rect->left > 0 || rect->top > 0 ||
        rect->right < vp->Width - 1.0f || rect->bottom < vp->Height - 1.0f) {
        if (ready.load(std::memory_order_relaxed)) rejectStats.vp.fetch_add(1, std::memory_order_relaxed);
        return nullptr;
    }

    if (!sceneAvailableLogged_.load(std::memory_order_relaxed) &&
        !sceneAvailableLogged_.exchange(true, std::memory_order_relaxed)) {
        v64::logf("native scene available depth=%u flags=%u %.0fx%.0f frame=%llu",
                  df, flags, vp->Width, vp->Height, static_cast<unsigned long long>(frame));
    }

    if (warm.state.load(std::memory_order_acquire) != 2) {
        warm.start(&gpu, l, df);
        if (ready.load(std::memory_order_relaxed)) rejectStats.warm.fetch_add(1, std::memory_order_relaxed);
        return nullptr;
    }
    if (!ready.load(std::memory_order_acquire)) {
        rejectStats.notReady.fetch_add(1, std::memory_order_relaxed);
        return nullptr;
    }

    std::lock_guard lock(renderLock_);
    if (!ready.load(std::memory_order_relaxed) || broken_) {
        rejectStats.notReady.fetch_add(1, std::memory_order_relaxed);
        return nullptr;
    }
    const bool firstInFrame = (frame != prevSceneFrame_);
    if (!firstInFrame && !allowMultiPass) {
        rejectStats.dupFrame.fetch_add(1, std::memory_order_relaxed);
        return nullptr;
    }
    if (df != gpu.depth) {
        rejectStats.depthFmt.fetch_add(1, std::memory_order_relaxed);
        return nullptr;
    }
    if (FAILED(gpu.ensureAtlas(atlasSrc_.load(std::memory_order_acquire),
                               atlasBytes_.load(std::memory_order_relaxed)))) {
        broken_ = true;
        return nullptr;
    }

    auto& cfg = v64::config();
    const int mvMode = cfg.mvMode.load(std::memory_order_relaxed);
    const int gbMode = cfg.gbufMode.load(std::memory_order_relaxed);
    const int stMode = cfg.stencilMode.load(std::memory_order_relaxed);

    if (!ensureFrameSnapshot(frame, *vp, factors, mvMode, gbMode)) return nullptr;

    ID3D12PipelineState* basePso = (stMode == 1 && gpu.pipelineKeepSt)
        ? gpu.pipelineKeepSt.Get()
        : ((stMode == 2 && gpu.pipelineReplSt) ? gpu.pipelineReplSt.Get() : gpu.pipeline.Get());
    ID3D12PipelineState* pso = (mvMode == 4)
        ? gpu.pipelineMaskMV.Get()
        : ((gbMode != 0) ? gpu.pipelineAll.Get() : basePso);

    ops.setPSO(l, pso);
    ops.setRS(l, gpu.root.Get());
    ops.setSRV(l, 0, frameSnap.marioVA);
    ops.setSRV(l, 1, gpu.atlasVA);
    ops.setConsts(l, 2, 16, &frameSnap.cam, 0);
    ops.setTopo(l, D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);

    const bool sample = firstInFrame && depthProbe.begin(
        gpu.device.Get(), l, frameSnap.upload.Get(), frame,
        !patchedHostActive.load(std::memory_order_relaxed));
    ops.draw(l, frameSnap.count, 1, 0, 0);
    if (sample) depthProbe.end(l);

    if (firstInFrame && drawShadowInline &&
        cfg.shadowMode.load(std::memory_order_relaxed) == 0 &&
        gpu.pipelineShadow && frameSnap.shadowCount > 0 && frameSnap.shadowVA) {
        ops.setPSO(l, gpu.pipelineShadow.Get());
        ops.setSRV(l, 0, frameSnap.shadowVA);
        ops.draw(l, frameSnap.shadowCount, 1, 0, 0);
        shadowDraws.fetch_add(1, std::memory_order_relaxed);
    }

    if (firstInFrame) {
        prevSceneFrame_ = frame;
        lastSceneFrame.store(frame, std::memory_order_relaxed);
        draws.fetch_add(1, std::memory_order_relaxed);
    }
    lastDraw.store(GetTickCount64(), std::memory_order_relaxed);

    ComPtr<ID3D12Resource> ret = frameSnap.upload;
    return ret.Detach();
}

void SceneRenderer::resetSession() {
    ready.store(false, std::memory_order_release);
    lastDraw.store(0, std::memory_order_relaxed);
    draws.store(0, std::memory_order_relaxed);
    depthDraws.store(0, std::memory_order_relaxed);
    shadowDraws.store(0, std::memory_order_relaxed);
    lastSceneFrame.store(UINT64_MAX, std::memory_order_relaxed);
    lastDepthFrame.store(UINT64_MAX, std::memory_order_relaxed);
    lastDepthRes.store(0, std::memory_order_relaxed);

    std::lock_guard lock(renderLock_);
    frameSnap.clear();
    history64.reset();
    depthProbe.reset();
    prevSceneFrame_ = UINT64_MAX;
    broken_ = false;
    lastDepthSeenFrame_ = UINT64_MAX;
    seenDepthCount_ = 0;
    lastShadowFrame_ = UINT64_MAX;
    seenShadowCount_ = 0;
}

void SceneRenderer::shutdown() {
    warm.close();
    {
        std::lock_guard lock(renderLock_);
        uploadRing.clear();
        frameSnap.clear();
    }
    resetSession();
}

} // namespace v64::render
