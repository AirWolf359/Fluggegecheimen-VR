#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>

namespace Fluggegecheimen::Geom
{
    inline constexpr float kPi = 3.14159265358979323846f;
    inline constexpr float kEps = 1e-5f;

    struct Vec2
    {
        float x{ 0.0f };
        float y{ 0.0f };

        constexpr Vec2() = default;
        constexpr Vec2(float a_x, float a_y) noexcept : x(a_x), y(a_y) {}

        constexpr Vec2 operator+(const Vec2& a_r) const noexcept { return { x + a_r.x, y + a_r.y }; }
        constexpr Vec2 operator-(const Vec2& a_r) const noexcept { return { x - a_r.x, y - a_r.y }; }
        constexpr Vec2 operator*(float a_s) const noexcept { return { x * a_s, y * a_s }; }
        constexpr float Dot(const Vec2& a_r) const noexcept { return x * a_r.x + y * a_r.y; }
        constexpr float Cross(const Vec2& a_r) const noexcept { return x * a_r.y - y * a_r.x; }
    };

    struct Vec3
    {
        float x{ 0.0f };
        float y{ 0.0f };
        float z{ 0.0f };

        constexpr Vec3() = default;
        constexpr Vec3(float a_x, float a_y, float a_z) noexcept : x(a_x), y(a_y), z(a_z) {}

        constexpr Vec3 operator+(const Vec3& a_r) const noexcept { return { x + a_r.x, y + a_r.y, z + a_r.z }; }
        constexpr Vec3 operator-(const Vec3& a_r) const noexcept { return { x - a_r.x, y - a_r.y, z - a_r.z }; }
        constexpr Vec3 operator-() const noexcept { return { -x, -y, -z }; }
        constexpr Vec3 operator*(float a_s) const noexcept { return { x * a_s, y * a_s, z * a_s }; }
        constexpr Vec3 operator/(float a_s) const noexcept { return { x / a_s, y / a_s, z / a_s }; }

        constexpr Vec3& operator+=(const Vec3& a_r) noexcept
        {
            x += a_r.x;
            y += a_r.y;
            z += a_r.z;
            return *this;
        }
        constexpr Vec3& operator-=(const Vec3& a_r) noexcept
        {
            x -= a_r.x;
            y -= a_r.y;
            z -= a_r.z;
            return *this;
        }
        constexpr Vec3& operator*=(float a_s) noexcept
        {
            x *= a_s;
            y *= a_s;
            z *= a_s;
            return *this;
        }

        [[nodiscard]] constexpr float Dot(const Vec3& a_r) const noexcept
        {
            return x * a_r.x + y * a_r.y + z * a_r.z;
        }

        [[nodiscard]] constexpr Vec3 Cross(const Vec3& a_r) const noexcept
        {
            return {
                y * a_r.z - z * a_r.y,
                z * a_r.x - x * a_r.z,
                x * a_r.y - y * a_r.x
            };
        }

        [[nodiscard]] constexpr float LengthSq() const noexcept { return Dot(*this); }

        [[nodiscard]] inline float Length() const noexcept { return std::sqrt(LengthSq()); }

        [[nodiscard]] inline Vec3 Normalized(const Vec3& a_fallback = { 0.0f, 0.0f, 1.0f }) const noexcept
        {
            const float lenSq = LengthSq();
            if (lenSq <= 1e-12f) {
                return a_fallback;
            }
            const float inv = 1.0f / std::sqrt(lenSq);
            return { x * inv, y * inv, z * inv };
        }

        [[nodiscard]] inline bool IsFinite() const noexcept
        {
            return std::isfinite(x) && std::isfinite(y) && std::isfinite(z);
        }
    };

    [[nodiscard]] constexpr Vec3 Lerp(const Vec3& a, const Vec3& b, float t) noexcept
    {
        return a + (b - a) * t;
    }

    [[nodiscard]] constexpr Vec2 Lerp(const Vec2& a, const Vec2& b, float t) noexcept
    {
        return a + (b - a) * t;
    }

    struct Mat3
    {
        // Row-major 3x3 matching RE::NiMatrix3::entry[3][3]
        float m[3][3]{
            { 1.0f, 0.0f, 0.0f },
            { 0.0f, 1.0f, 0.0f },
            { 0.0f, 0.0f, 1.0f }
        };

        [[nodiscard]] constexpr Vec3 Mul(const Vec3& v) const noexcept
        {
            return {
                m[0][0] * v.x + m[0][1] * v.y + m[0][2] * v.z,
                m[1][0] * v.x + m[1][1] * v.y + m[1][2] * v.z,
                m[2][0] * v.x + m[2][1] * v.y + m[2][2] * v.z
            };
        }

        [[nodiscard]] constexpr Vec3 MulTranspose(const Vec3& v) const noexcept
        {
            return {
                m[0][0] * v.x + m[1][0] * v.y + m[2][0] * v.z,
                m[0][1] * v.x + m[1][1] * v.y + m[2][1] * v.z,
                m[0][2] * v.x + m[1][2] * v.y + m[2][2] * v.z
            };
        }
    };

    struct Plane
    {
        Vec3  normal{ 0.0f, 0.0f, 1.0f };
        float d{ 0.0f };  // dot(normal, p) + d = 0

        static Plane FromPointNormal(const Vec3& point, const Vec3& normalDir) noexcept
        {
            const Vec3 n = normalDir.Normalized();
            return { n, -n.Dot(point) };
        }

        [[nodiscard]] constexpr float SignedDistance(const Vec3& p) const noexcept
        {
            return normal.Dot(p) + d;
        }
    };

    struct AABB
    {
        Vec3 min{ std::numeric_limits<float>::max(), std::numeric_limits<float>::max(), std::numeric_limits<float>::max() };
        Vec3 max{ -std::numeric_limits<float>::max(), -std::numeric_limits<float>::max(), -std::numeric_limits<float>::max() };

        [[nodiscard]] bool IsValid() const noexcept
        {
            return min.x <= max.x && min.y <= max.y && min.z <= max.z;
        }

        void Expand(const Vec3& p) noexcept
        {
            min.x = std::min(min.x, p.x);
            min.y = std::min(min.y, p.y);
            min.z = std::min(min.z, p.z);
            max.x = std::max(max.x, p.x);
            max.y = std::max(max.y, p.y);
            max.z = std::max(max.z, p.z);
        }

        [[nodiscard]] Vec3 Center() const noexcept
        {
            if (!IsValid()) {
                return {};
            }
            return (min + max) * 0.5f;
        }

        [[nodiscard]] Vec3 HalfExtents() const noexcept
        {
            if (!IsValid()) {
                return {};
            }
            return (max - min) * 0.5f;
        }

        [[nodiscard]] float Diagonal() const noexcept
        {
            if (!IsValid()) {
                return 0.0f;
            }
            return (max - min).Length();
        }
    };

    inline void BuildOrthonormalBasis(const Vec3& n, Vec3& outU, Vec3& outV) noexcept
    {
        const Vec3 axis = (std::abs(n.z) < 0.9f) ? Vec3{ 0.0f, 0.0f, 1.0f } : Vec3{ 1.0f, 0.0f, 0.0f };
        outU = axis.Cross(n).Normalized({ 1.0f, 0.0f, 0.0f });
        outV = n.Cross(outU).Normalized({ 0.0f, 1.0f, 0.0f });
    }

    struct FastRng
    {
        std::uint64_t state{ 0x9E3779B97F4A7C15ULL };

        explicit constexpr FastRng(std::uint64_t seed) noexcept
            : state(seed ? seed : 0x9E3779B97F4A7C15ULL) {}

        [[nodiscard]] constexpr std::uint64_t NextU64() noexcept
        {
            state += 0x9E3779B97F4A7C15ULL;
            std::uint64_t z = state;
            z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
            z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
            return z ^ (z >> 31);
        }

        [[nodiscard]] constexpr float NextFloat01() noexcept
        {
            return static_cast<float>(NextU64() >> 40) * (1.0f / 16777216.0f);
        }

        [[nodiscard]] constexpr float NextRange(float lo, float hi) noexcept
        {
            return lo + (hi - lo) * NextFloat01();
        }
    };
}
