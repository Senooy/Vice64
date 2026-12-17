#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace v64 {

struct V {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;

    constexpr V operator+(V a) const noexcept { return {x + a.x, y + a.y, z + a.z}; }
    constexpr V operator-(V a) const noexcept { return {x - a.x, y - a.y, z - a.z}; }
    constexpr V operator*(float f) const noexcept { return {x * f, y * f, z * f}; }
    constexpr V operator-() const noexcept { return {-x, -y, -z}; }

    constexpr float dot(V a) const noexcept { return x * a.x + y * a.y + z * a.z; }
    float len() const noexcept { return std::sqrt(dot(*this)); }
    bool ok() const noexcept { return std::isfinite(x) && std::isfinite(y) && std::isfinite(z); }
};

inline constexpr float kPi = 3.14159265f;
inline constexpr float kSm64Scale = 100.0f;
inline constexpr float kFloorStep = 0.52f;
inline constexpr float kDir8[8][2] = {
    { 1.0f,     0.0f    },
    { 0.7071f,  0.7071f },
    { 0.0f,     1.0f    },
    {-0.7071f,  0.7071f },
    {-1.0f,     0.0f    },
    {-0.7071f, -0.7071f },
    { 0.0f,    -1.0f    },
    { 0.7071f, -0.7071f },
};

inline V vCross(V a, V b) noexcept {
    return {
        a.y * b.z - a.z * b.y,
        a.z * b.x - a.x * b.z,
        a.x * b.y - a.y * b.x
    };
}

inline V vNorm(V a, V fallback = {0.0f, 0.0f, 1.0f}) noexcept {
    const float l = a.len();
    return (l > 1e-5f && std::isfinite(l)) ? (a * (1.0f / l)) : fallback;
}

inline V vOrth(V v, V axis, V fallback) noexcept {
    const V p = v - axis * v.dot(axis);
    return vNorm(p, fallback);
}

// Right-handed orthonormal basis (u, v, w) where u = primary bone axis,
// v = secondary hint orthogonalized against u, w = cross(u, v).
struct Basis {
    V u;
    V v;
    V w;
};

inline Basis makeBasis(V dirU, V hintV, V fallbackV = {0.0f, 1.0f, 0.0f}) noexcept {
    Basis b{};
    b.u = vNorm(dirU, {0.0f, 0.0f, 1.0f});
    b.v = vOrth(
        hintV,
        b.u,
        vOrth(fallbackV, b.u, std::fabs(b.u.z) < 0.9f ? V{0.0f, 0.0f, 1.0f} : V{1.0f, 0.0f, 0.0f}));
    b.w = vNorm(vCross(b.u, b.v), {1.0f, 0.0f, 0.0f});
    b.v = vNorm(vCross(b.w, b.u), b.v);
    return b;
}

inline float wrapPi(float a) noexcept {
    if (!std::isfinite(a)) return 0.0f;
    while (a > 3.14159265f) a -= 6.2831853f;
    while (a < -3.14159265f) a += 6.2831853f;
    return a;
}

inline float lerpAngle(float cur, float tgt, float k) noexcept {
    return wrapPi(cur + wrapPi(tgt - cur) * k);
}

inline V worldToSm64(V w, V origin) noexcept {
    return {
        (w.x - origin.x) * kSm64Scale,
        (w.z - origin.z) * kSm64Scale,
        -(w.y - origin.y) * kSm64Scale
    };
}

inline V sm64ToWorld(float sx, float sy, float sz, V origin) noexcept {
    return {
        origin.x + sx / kSm64Scale,
        origin.y - sz / kSm64Scale,
        origin.z + sy / kSm64Scale
    };
}

// Case-insensitive ASCII 32-bit Jenkins one-at-a-time hash (matches G::joaat32 & legacy hashInput).
constexpr uint32_t joaat32(const char* s) noexcept {
    if (!s) return 0u;
    uint32_t h = 0u;
    while (*s) {
        unsigned char c = static_cast<unsigned char>(*s++);
        if (c >= 'A' && c <= 'Z') {
            c = static_cast<unsigned char>(c + ('a' - 'A'));
        }
        h += static_cast<uint32_t>(c);
        h += (h << 10u);
        h ^= (h >> 6u);
    }
    h += (h << 3u);
    h ^= (h >> 11u);
    h += (h << 15u);
    return h;
}

double qpcSeconds();

} // namespace v64
