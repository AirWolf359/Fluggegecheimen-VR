#pragma once

#include "Geometry/Math3D.h"
#include "Geometry/RawMesh.h"

#include <vector>

namespace Fluggegecheimen::Geom
{
    struct SliceOptions
    {
        bool  generateCaps{ true };
        float capUVScale{ 0.025f };
        float planeEpsilon{ 1e-3f };
        float weldEpsilon{ 1e-2f };
        float interiorCapDarken{ 0.72f };
        bool  dropTinyCapIslands{ true };
    };

    struct SliceResult
    {
        RawMesh     front;  // SignedDistance >= 0
        RawMesh     back;   // SignedDistance <= 0
        bool        didSplit{ false };
        std::size_t capTriangles{ 0 };
    };

    class PlaneSlicer
    {
    public:
        [[nodiscard]] static SliceResult SliceMesh(
            const RawMesh&      mesh,
            const Plane&        plane,
            const SliceOptions& options = {});

        // Rebase all vertices so the mesh centroid sits at local (0, 0, 0).
        // Returns the centroid offset in source local space.
        static Vec3 RebaseToCentroid(RawMesh& mesh);

        // Ear-clipping triangulation of a 2D simple polygon (CCW ordering expected).
        // Exposed publicly so unit tests can exercise concave and star-shaped cap contours.
        [[nodiscard]] static std::vector<std::uint32_t> TriangulatePolygon2D(
            const std::vector<Vec2>& polygon);
    };
}
