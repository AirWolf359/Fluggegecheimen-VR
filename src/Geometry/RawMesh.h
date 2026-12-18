#pragma once

#include "Geometry/Math3D.h"

#include <cstdint>
#include <string>
#include <vector>

namespace Fluggegecheimen::Geom
{
    struct RawVertex
    {
        Vec3                  pos{};
        Vec3                  normal{ 0.0f, 0.0f, 1.0f };
        Vec2                  uv{};
        Vec3                  tangent{ 1.0f, 0.0f, 0.0f };
        Vec3                  bitangent{ 0.0f, 1.0f, 0.0f };
        std::array<std::uint8_t, 4> color{ 255, 255, 255, 255 };
    };

    [[nodiscard]] inline RawVertex LerpVertex(const RawVertex& a, const RawVertex& b, float t) noexcept
    {
        RawVertex out{};
        out.pos = Lerp(a.pos, b.pos, t);
        out.normal = Lerp(a.normal, b.normal, t).Normalized(a.normal);
        out.uv = Lerp(a.uv, b.uv, t);
        out.tangent = Lerp(a.tangent, b.tangent, t).Normalized(a.tangent);
        out.bitangent = Lerp(a.bitangent, b.bitangent, t).Normalized(a.bitangent);
        for (int i = 0; i < 4; ++i) {
            const float c = static_cast<float>(a.color[i]) + (static_cast<float>(b.color[i]) - static_cast<float>(a.color[i])) * t;
            out.color[i] = static_cast<std::uint8_t>(std::clamp(static_cast<int>(std::lround(c)), 0, 255));
        }
        return out;
    }

    enum class MaterialHint : std::uint8_t
    {
        Unknown = 0,
        Wood,
        Stone,
        Metal,
        Foliage,
        Pottery,
        Glass,
        Cloth
    };

    struct SubMesh
    {
        std::vector<RawVertex>      vertices;
        std::vector<std::uint32_t>  indices;  // Triangle list (3 indices per triangle)
        std::uint64_t               shaderTag{ 0 };
        std::uint64_t               alphaPropTag{ 0 };
        bool                        hasVertexColors{ true };
        bool                        hasNormals{ true };
        bool                        hasTangents{ false };
        bool                        hasUVs{ true };
        bool                        isFoliage{ false };
        bool                        twoSided{ false };
        bool                        alphaTest{ false };
        MaterialHint                materialHint{ MaterialHint::Unknown };
        std::string                 name;
        AABB                        bounds{};

        [[nodiscard]] std::size_t TriangleCount() const noexcept
        {
            return indices.size() / 3;
        }

        void RecomputeBounds() noexcept
        {
            bounds = AABB{};
            for (const auto& v : vertices) {
                if (v.pos.IsFinite()) {
                    bounds.Expand(v.pos);
                }
            }
        }
    };

    struct RawMesh
    {
        std::vector<SubMesh> submeshes;
        AABB                 bounds{};

        void RecomputeBounds() noexcept
        {
            bounds = AABB{};
            for (auto& sm : submeshes) {
                sm.RecomputeBounds();
                if (sm.bounds.IsValid()) {
                    bounds.Expand(sm.bounds.min);
                    bounds.Expand(sm.bounds.max);
                }
            }
        }

        [[nodiscard]] std::size_t TotalTriangles() const noexcept
        {
            std::size_t count = 0;
            for (const auto& sm : submeshes) {
                count += sm.TriangleCount();
            }
            return count;
        }

        [[nodiscard]] std::size_t TotalVertices() const noexcept
        {
            std::size_t count = 0;
            for (const auto& sm : submeshes) {
                count += sm.vertices.size();
            }
            return count;
        }

        [[nodiscard]] bool IsEmpty() const noexcept
        {
            return TotalTriangles() == 0;
        }
    };
}
