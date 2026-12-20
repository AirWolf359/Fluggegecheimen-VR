#pragma once

#include "Geometry/Math3D.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

// Keeps pieces above thin floors (no engine types: unit-tested). The landscape is solid all the way down, but the
// floors of interiors are sheets of triangles: a piece that starts inside one, or crosses it, falls for ever.
namespace Fluggegecheimen::Geom
{
    // How far a rotated box reaches below its centre. rowZ = world Z part of the box's three axes.
    [[nodiscard]] inline float BoxReachDown(const Vec3& rowZ, const Vec3& halfExtents) noexcept
    {
        return std::abs(rowZ.x) * halfExtents.x + std::abs(rowZ.y) * halfExtents.y + std::abs(rowZ.z) * halfExtents.z;
    }

    // How far to raise a piece so that it starts on the floor instead of in it
    [[nodiscard]] inline float FloorLift(float centerZ, float reachDown, float floorZ) noexcept
    {
        constexpr float kGap = 0.5f;
        constexpr float kMaxLift = 80.0f;
        return std::clamp(floorZ + kGap - (centerZ - reachDown), 0.0f, kMaxLift);
    }

    // Where the search for the floor starts: just above the lowest point of the broken object. Higher up it would find
    // what stands on or next to the object, and raise the pieces onto that.
    [[nodiscard]] inline float FloorSearchTop(float lowestPieceZ) noexcept
    {
        constexpr float kDeepestSunk = 16.0f;  // objects are often placed a little into the floor
        return lowestPieceZ + kDeepestSunk;
    }

    // Can a piece whose layer meets the layers in layerMask be stopped by something on 'surfaceLayer'? If not, putting
    // it back only makes it fall through again.
    [[nodiscard]] inline bool LayerStops(std::uint64_t layerMask, std::uint32_t surfaceLayer) noexcept
    {
        return surfaceLayer < 64 && ((layerMask >> surfaceLayer) & 1u) != 0;
    }

    // Where to put a piece whose centre went from 'from' through a surface: back on the side it came from
    [[nodiscard]] inline Vec3 BackThroughSurface(const Vec3& from, const Vec3& hitPoint, const Vec3& hitNormal, float clearance) noexcept
    {
        Vec3 n = hitNormal.Normalized({ 0.0f, 0.0f, 1.0f });
        if (n.Dot(from - hitPoint) < 0.0f) {
            n = n * -1.0f;
        }
        return hitPoint + n * clearance;
    }
}
