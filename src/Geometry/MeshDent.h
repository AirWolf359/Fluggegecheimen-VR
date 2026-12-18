#pragma once

// Sphere-subtract dents (the idea of SkyBuild's terrain brushes, GPL-3.0: density = max(d, -sphere)),
// done directly on a triangle mesh: refine the triangles around the sphere, then move every vertex
// that lies inside it out onto the sphere shell. UVs, materials and seams stay as they are.

#include "Geometry/RawMesh.h"

namespace Fluggegecheimen::Geom
{
    struct DentResult
    {
        int movedVertices{ 0 };
        int addedTriangles{ 0 };
    };

    // Refine triangles near the sphere until edges are shorter than radius * edgeFraction (at most
    // maxPasses rounds, triangle budget maxTriangles), then push inside vertices onto the shell.
    // darken (0..1) multiplies the vertex colour of the dented area (fresh broken surface).
    DentResult CarveSphere(RawMesh& mesh, const Vec3& center, float radius,
                           float edgeFraction = 0.3f, int maxPasses = 5,
                           std::size_t maxTriangles = 60000, float darken = 0.85f,
                           const Vec3* inwardNormal = nullptr);
    // inwardNormal (outward surface normal at the hit): only vertices facing it are moved, and only deeper
    // along -normal. Without it a thin leftover piece got its back side pushed out into a bump.

    // Pick the dent sphere for a hit on a closed mesh (rock): nearest surface vertex to the hit,
    // sphere centre slightly outside the surface so the crater is a shallow bowl.
    bool PickDentSphere(const RawMesh& mesh, const Vec3& hitPoint, const Vec3& hitDir, float radius,
                        Vec3& outCenter, Vec3& outSurface, Vec3& outNormal);
}
