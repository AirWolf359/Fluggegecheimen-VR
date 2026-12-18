#include "Geometry/PlaneSlicer.h"

#include <cmath>
#include <limits>
#include <unordered_map>

namespace Fluggegecheimen::Geom
{
    namespace
    {
        struct CutEdge
        {
            RawVertex a;
            RawVertex b;
        };

        void AppendTri(
            SubMesh&         out,
            const RawVertex& v0,
            const RawVertex& v1,
            const RawVertex& v2)
        {
            const Vec3 e1 = v1.pos - v0.pos;
            const Vec3 e2 = v2.pos - v0.pos;
            if (e1.Cross(e2).LengthSq() <= 1e-8f) {
                return;
            }
            const auto base = static_cast<std::uint32_t>(out.vertices.size());
            out.vertices.push_back(v0);
            out.vertices.push_back(v1);
            out.vertices.push_back(v2);
            out.indices.push_back(base);
            out.indices.push_back(base + 1);
            out.indices.push_back(base + 2);
        }

        // Order cut segment as (a -> b) so that (a -> b) x faceNormal aligns with front/cap winding.
        CutEdge OrientCutEdge(
            const RawVertex& p0,
            const RawVertex& p1,
            const Vec3&      triNormal,
            const Vec3&      planeNormal)
        {
            // When keeping front half (cap normal = -planeNormal):
            // Looking along -planeNormal, interior of solid is to the left of directed boundary (a->b).
            // Cross(b - a, triNormal) points toward +planeNormal? Check dot with planeNormal:
            const Vec3 edgeDir = p1.pos - p0.pos;
            if (edgeDir.Cross(triNormal).Dot(planeNormal) >= 0.0f) {
                return { p0, p1 };
            }
            return { p1, p0 };
        }

        struct SnapKey
        {
            std::int64_t ix{};
            std::int64_t iy{};
            std::int64_t iz{};
            bool operator==(const SnapKey&) const = default;
        };

        struct SnapKeyHash
        {
            std::size_t operator()(const SnapKey& k) const noexcept
            {
                std::size_t h = static_cast<std::size_t>(k.ix) * 73856093ULL;
                h ^= static_cast<std::size_t>(k.iy) * 19349663ULL;
                h ^= static_cast<std::size_t>(k.iz) * 83492791ULL;
                return h;
            }
        };

        void WeldAndCompactSubMesh(SubMesh& sm, float eps)
        {
            if (sm.indices.empty() || sm.vertices.empty()) {
                sm.vertices.clear();
                sm.indices.clear();
                return;
            }

            const float inv = (eps > 1e-6f) ? (1.0f / eps) : 1000.0f;
            struct VertexBucketKey
            {
                std::int64_t px, py, pz;
                std::int32_t nx, ny, nz;
                std::int32_t u, v;
                bool operator==(const VertexBucketKey&) const = default;
            };
            struct BucketHash
            {
                std::size_t operator()(const VertexBucketKey& k) const noexcept
                {
                    std::size_t h = static_cast<std::size_t>(k.px) * 73856093ULL;
                    h ^= static_cast<std::size_t>(k.py) * 19349663ULL;
                    h ^= static_cast<std::size_t>(k.pz) * 83492791ULL;
                    h ^= static_cast<std::size_t>(k.nx) * 2654435761ULL;
                    h ^= static_cast<std::size_t>(k.u) * 97531ULL;
                    h ^= static_cast<std::size_t>(k.v) * 43112609ULL;
                    return h;
                }
            };

            std::vector<RawVertex>                    newVerts;
            std::vector<std::uint32_t>                newIndices;
            std::unordered_map<VertexBucketKey, std::uint32_t, BucketHash> map;
            newVerts.reserve(sm.vertices.size());
            newIndices.reserve(sm.indices.size());
            map.reserve(sm.vertices.size());

            auto getOrInsert = [&](const RawVertex& rv) -> std::uint32_t {
                const VertexBucketKey key{
                    static_cast<std::int64_t>(std::llround(rv.pos.x * inv)),
                    static_cast<std::int64_t>(std::llround(rv.pos.y * inv)),
                    static_cast<std::int64_t>(std::llround(rv.pos.z * inv)),
                    static_cast<std::int32_t>(std::lround(rv.normal.x * 16.0f)),
                    static_cast<std::int32_t>(std::lround(rv.normal.y * 16.0f)),
                    static_cast<std::int32_t>(std::lround(rv.normal.z * 16.0f)),
                    static_cast<std::int32_t>(std::lround(rv.uv.x * 512.0f)),
                    static_cast<std::int32_t>(std::lround(rv.uv.y * 512.0f))
                };
                if (auto it = map.find(key); it != map.end()) {
                    return it->second;
                }
                const auto idx = static_cast<std::uint32_t>(newVerts.size());
                newVerts.push_back(rv);
                map.emplace(key, idx);
                return idx;
            };

            for (std::size_t i = 0; i + 2 < sm.indices.size(); i += 3) {
                const auto i0 = getOrInsert(sm.vertices[sm.indices[i]]);
                const auto i1 = getOrInsert(sm.vertices[sm.indices[i + 1]]);
                const auto i2 = getOrInsert(sm.vertices[sm.indices[i + 2]]);
                if (i0 != i1 && i1 != i2 && i0 != i2) {
                    newIndices.push_back(i0);
                    newIndices.push_back(i1);
                    newIndices.push_back(i2);
                }
            }

            sm.vertices = std::move(newVerts);
            sm.indices = std::move(newIndices);
            sm.RecomputeBounds();
        }

        void BuildLoopsFromCutEdges(
            const std::vector<CutEdge>&           edges,
            float                                 weldEps,
            std::vector<std::vector<RawVertex>>&  outLoops)
        {
            if (edges.empty()) {
                return;
            }

            const float inv = (weldEps > 1e-6f) ? (1.0f / weldEps) : 100.0f;
            auto makeKey = [inv](const Vec3& p) -> SnapKey {
                return {
                    static_cast<std::int64_t>(std::llround(p.x * inv)),
                    static_cast<std::int64_t>(std::llround(p.y * inv)),
                    static_cast<std::int64_t>(std::llround(p.z * inv))
                };
            };

            struct DirectedSeg
            {
                RawVertex a;
                RawVertex b;
                SnapKey   ka;
                SnapKey   kb;
                bool      used{ false };
            };

            std::vector<DirectedSeg> segs;
            segs.reserve(edges.size());
            std::unordered_map<SnapKey, std::vector<std::size_t>, SnapKeyHash> startMap;

            for (const auto& e : edges) {
                if ((e.b.pos - e.a.pos).LengthSq() <= weldEps * weldEps * 0.04f) {
                    continue;
                }
                DirectedSeg s{};
                s.a = e.a;
                s.b = e.b;
                s.ka = makeKey(e.a.pos);
                s.kb = makeKey(e.b.pos);
                if (s.ka == s.kb) {
                    continue;
                }
                const std::size_t id = segs.size();
                segs.push_back(s);
                startMap[s.ka].push_back(id);
            }

            for (std::size_t startIdx = 0; startIdx < segs.size(); ++startIdx) {
                if (segs[startIdx].used) {
                    continue;
                }

                std::vector<RawVertex> loop;
                segs[startIdx].used = true;
                loop.push_back(segs[startIdx].a);
                Vec3   curPos = segs[startIdx].b.pos;
                SnapKey curKey = segs[startIdx].kb;
                const SnapKey loopStartKey = segs[startIdx].ka;
                const Vec3    loopStartPos = segs[startIdx].a.pos;

                std::size_t guard = segs.size() + 4;
                while (guard-- > 0) {
                    if (curKey == loopStartKey || (curPos - loopStartPos).LengthSq() <= weldEps * weldEps) {
                        break;
                    }

                    std::size_t nextSeg = static_cast<std::size_t>(-1);
                    if (auto it = startMap.find(curKey); it != startMap.end()) {
                        for (std::size_t cand : it->second) {
                            if (!segs[cand].used) {
                                nextSeg = cand;
                                break;
                            }
                        }
                    }

                    // Tolerance bridge for NIF open seams (match closest unused start endpoint within small gap)
                    if (nextSeg == static_cast<std::size_t>(-1)) {
                        float bestDistSq = std::max(weldEps * weldEps * 25.0f, 1.5f);
                        for (std::size_t i = 0; i < segs.size(); ++i) {
                            if (segs[i].used) {
                                continue;
                            }
                            const float d2 = (segs[i].a.pos - curPos).LengthSq();
                            if (d2 < bestDistSq) {
                                bestDistSq = d2;
                                nextSeg = i;
                            }
                        }
                    }

                    if (nextSeg == static_cast<std::size_t>(-1)) {
                        break;
                    }

                    segs[nextSeg].used = true;
                    loop.push_back(segs[nextSeg].a);
                    curPos = segs[nextSeg].b.pos;
                    curKey = segs[nextSeg].kb;
                }

                if (loop.size() >= 3) {
                    outLoops.push_back(std::move(loop));
                }
            }
        }

        void EmitCapsForLoops(
            const std::vector<std::vector<RawVertex>>& loops,
            const Plane&                               plane,
            const SliceOptions&                        options,
            SubMesh&                                   frontSubMesh,
            SubMesh&                                   backSubMesh,
            std::size_t&                               outCapTriangles)
        {
            if (loops.empty()) {
                return;
            }

            Vec3 uAxis, vAxis;
            BuildOrthonormalBasis(plane.normal, uAxis, vAxis);

            for (const auto& loop : loops) {
                if (loop.size() < 3) {
                    continue;
                }

                std::vector<Vec2> poly2D;
                poly2D.reserve(loop.size());
                for (const auto& rv : loop) {
                    poly2D.emplace_back(rv.pos.Dot(uAxis), rv.pos.Dot(vAxis));
                }

                // Compute signed area
                double area2 = 0.0;
                for (std::size_t i = 0; i < poly2D.size(); ++i) {
                    const auto& a = poly2D[i];
                    const auto& b = poly2D[(i + 1) % poly2D.size()];
                    area2 += static_cast<double>(a.x) * static_cast<double>(b.y) -
                             static_cast<double>(b.x) * static_cast<double>(a.y);
                }

                if (options.dropTinyCapIslands && std::abs(area2) < 1e-2) {
                    continue;
                }

                std::vector<RawVertex> orderedVerts = loop;
                std::vector<Vec2>      orderedPoly = poly2D;
                if (area2 < 0.0) {
                    std::reverse(orderedVerts.begin(), orderedVerts.end());
                    std::reverse(orderedPoly.begin(), orderedPoly.end());
                }

                const auto tris = PlaneSlicer::TriangulatePolygon2D(orderedPoly);
                if (tris.size() < 3) {
                    continue;
                }

                const Vec3 frontCapNormal = -plane.normal;
                const Vec3 backCapNormal = plane.normal;

                auto makeCapVertex = [&](std::size_t idx, const Vec3& n) -> RawVertex {
                    RawVertex rv = orderedVerts[idx];
                    rv.normal = n;
                    rv.tangent = uAxis;
                    rv.bitangent = (n.Dot(plane.normal) > 0.0f) ? vAxis : -vAxis;
                    rv.uv = {
                        orderedPoly[idx].x * options.capUVScale,
                        orderedPoly[idx].y * options.capUVScale
                    };
                    const float shade = std::clamp(options.interiorCapDarken, 0.25f, 1.0f);
                    rv.color[0] = static_cast<std::uint8_t>(std::lround(static_cast<float>(rv.color[0]) * shade));
                    rv.color[1] = static_cast<std::uint8_t>(std::lround(static_cast<float>(rv.color[1]) * shade));
                    rv.color[2] = static_cast<std::uint8_t>(std::lround(static_cast<float>(rv.color[2]) * shade));
                    return rv;
                };

                // OrderedPoly is CCW in (uAxis, vAxis) where uAxis x vAxis = +plane.normal.
                // So (i0, i2, i1) faces -plane.normal (outward normal for Front mesh),
                // and (i0, i1, i2) faces +plane.normal (outward normal for Back mesh).
                for (std::size_t t = 0; t + 2 < tris.size(); t += 3) {
                    const std::uint32_t i0 = tris[t];
                    const std::uint32_t i1 = tris[t + 1];
                    const std::uint32_t i2 = tris[t + 2];

                    AppendTri(
                        frontSubMesh,
                        makeCapVertex(i0, frontCapNormal),
                        makeCapVertex(i2, frontCapNormal),
                        makeCapVertex(i1, frontCapNormal));
                    AppendTri(
                        backSubMesh,
                        makeCapVertex(i0, backCapNormal),
                        makeCapVertex(i1, backCapNormal),
                        makeCapVertex(i2, backCapNormal));
                    outCapTriangles += 2;
                }
            }
        }

        bool PointInTriangle2D(const Vec2& p, const Vec2& a, const Vec2& b, const Vec2& c) noexcept
        {
            const float c1 = (b - a).Cross(p - a);
            const float c2 = (c - b).Cross(p - b);
            const float c3 = (a - c).Cross(p - c);
            return c1 >= -1e-6f && c2 >= -1e-6f && c3 >= -1e-6f;
        }
    }

    std::vector<std::uint32_t> PlaneSlicer::TriangulatePolygon2D(const std::vector<Vec2>& polygon)
    {
        std::vector<std::uint32_t> result;
        if (polygon.size() < 3) {
            return result;
        }

        std::vector<std::uint32_t> remaining;
        remaining.reserve(polygon.size());
        for (std::uint32_t i = 0; i < static_cast<std::uint32_t>(polygon.size()); ++i) {
            remaining.push_back(i);
        }

        // Remove near-collinear consecutive vertices first while keeping polygon closed
        std::size_t iter = 0;
        const std::size_t maxIter = polygon.size() * polygon.size() + 8;

        while (remaining.size() > 3 && iter++ < maxIter) {
            bool earFound = false;
            const std::size_t n = remaining.size();

            for (std::size_t i = 0; i < n; ++i) {
                const std::uint32_t prevIdx = remaining[(i + n - 1) % n];
                const std::uint32_t currIdx = remaining[i];
                const std::uint32_t nextIdx = remaining[(i + 1) % n];

                const Vec2& a = polygon[prevIdx];
                const Vec2& b = polygon[currIdx];
                const Vec2& c = polygon[nextIdx];

                const float cross = (b - a).Cross(c - b);
                if (cross <= 1e-6f) {
                    continue;  // Reflex or collinear vertex
                }

                bool containsOther = false;
                for (std::size_t j = 0; j < n; ++j) {
                    const std::uint32_t testIdx = remaining[j];
                    if (testIdx == prevIdx || testIdx == currIdx || testIdx == nextIdx) {
                        continue;
                    }
                    if (PointInTriangle2D(polygon[testIdx], a, b, c)) {
                        containsOther = true;
                        break;
                    }
                }

                if (!containsOther) {
                    result.push_back(prevIdx);
                    result.push_back(currIdx);
                    result.push_back(nextIdx);
                    remaining.erase(remaining.begin() + static_cast<std::ptrdiff_t>(i));
                    earFound = true;
                    break;
                }
            }

            if (!earFound) {
                break;
            }
        }

        if (remaining.size() == 3) {
            result.push_back(remaining[0]);
            result.push_back(remaining[1]);
            result.push_back(remaining[2]);
        } else if (remaining.size() > 3) {
            // Robust fan fallback for self-intersecting / imperfect NIF boundaries
            for (std::size_t i = 1; i + 1 < remaining.size(); ++i) {
                result.push_back(remaining[0]);
                result.push_back(remaining[i]);
                result.push_back(remaining[i + 1]);
            }
        }

        return result;
    }

    SliceResult PlaneSlicer::SliceMesh(
        const RawMesh&      mesh,
        const Plane&        plane,
        const SliceOptions& options)
    {
        SliceResult result{};
        if (mesh.IsEmpty()) {
            return result;
        }

        bool anyFront = false;
        bool anyBack = false;

        for (const auto& sm : mesh.submeshes) {
            if (sm.indices.size() < 3 || sm.vertices.empty()) {
                continue;
            }

            SubMesh frontSm{};
            frontSm.shaderTag = sm.shaderTag;
            frontSm.alphaPropTag = sm.alphaPropTag;
            frontSm.hasVertexColors = sm.hasVertexColors;
            frontSm.hasNormals = sm.hasNormals;
            frontSm.hasTangents = sm.hasTangents;
            frontSm.hasUVs = sm.hasUVs;
            frontSm.isFoliage = sm.isFoliage;
            frontSm.twoSided = sm.twoSided;
            frontSm.alphaTest = sm.alphaTest;
            frontSm.materialHint = sm.materialHint;
            frontSm.name = sm.name;

            SubMesh backSm = frontSm;
            std::vector<CutEdge> cutEdges;

            const bool splitIndividualTris = !(sm.isFoliage || sm.alphaTest);

            for (std::size_t t = 0; t + 2 < sm.indices.size(); t += 3) {
                const auto i0 = sm.indices[t];
                const auto i1 = sm.indices[t + 1];
                const auto i2 = sm.indices[t + 2];
                if (i0 >= sm.vertices.size() || i1 >= sm.vertices.size() || i2 >= sm.vertices.size()) {
                    continue;
                }

                const RawVertex& v0 = sm.vertices[i0];
                const RawVertex& v1 = sm.vertices[i1];
                const RawVertex& v2 = sm.vertices[i2];

                const float d0 = plane.SignedDistance(v0.pos);
                const float d1 = plane.SignedDistance(v1.pos);
                const float d2 = plane.SignedDistance(v2.pos);

                const bool f0 = d0 >= -options.planeEpsilon;
                const bool f1 = d1 >= -options.planeEpsilon;
                const bool f2 = d2 >= -options.planeEpsilon;

                if (!splitIndividualTris) {
                    const Vec3 centroid = (v0.pos + v1.pos + v2.pos) * (1.0f / 3.0f);
                    if (plane.SignedDistance(centroid) >= 0.0f) {
                        AppendTri(frontSm, v0, v1, v2);
                        anyFront = true;
                    } else {
                        AppendTri(backSm, v0, v1, v2);
                        anyBack = true;
                    }
                    continue;
                }

                const int frontCount = (f0 ? 1 : 0) + (f1 ? 1 : 0) + (f2 ? 1 : 0);
                if (frontCount == 3) {
                    AppendTri(frontSm, v0, v1, v2);
                    anyFront = true;
                    continue;
                }
                if (frontCount == 0) {
                    AppendTri(backSm, v0, v1, v2);
                    anyBack = true;
                    continue;
                }

                // Straddling triangle: Sutherland-Hodgman style split keeping winding
                anyFront = true;
                anyBack = true;

                const RawVertex verts[3]{ v0, v1, v2 };
                const float     dists[3]{ d0, d1, d2 };
                const bool      sides[3]{ d0 >= 0.0f, d1 >= 0.0f, d2 >= 0.0f };

                std::vector<RawVertex> frontPoly;
                std::vector<RawVertex> backPoly;
                std::vector<RawVertex> crossPts;
                frontPoly.reserve(4);
                backPoly.reserve(4);
                crossPts.reserve(2);

                for (int e = 0; e < 3; ++e) {
                    const int next = (e + 1) % 3;
                    const RawVertex& a = verts[e];
                    const RawVertex& b = verts[next];
                    const float da = dists[e];
                    const float db = dists[next];
                    const bool  sa = sides[e];
                    const bool  sb = sides[next];

                    if (sa) {
                        frontPoly.push_back(a);
                    } else {
                        backPoly.push_back(a);
                    }

                    if (sa != sb) {
                        const float denom = da - db;
                        const float alpha = (std::abs(denom) > 1e-8f) ? std::clamp(da / denom, 0.0f, 1.0f) : 0.5f;
                        const RawVertex mid = LerpVertex(a, b, alpha);
                        frontPoly.push_back(mid);
                        backPoly.push_back(mid);
                        crossPts.push_back(mid);
                    }
                }

                if (frontPoly.size() >= 3) {
                    AppendTri(frontSm, frontPoly[0], frontPoly[1], frontPoly[2]);
                    if (frontPoly.size() == 4) {
                        AppendTri(frontSm, frontPoly[0], frontPoly[2], frontPoly[3]);
                    }
                }
                if (backPoly.size() >= 3) {
                    AppendTri(backSm, backPoly[0], backPoly[1], backPoly[2]);
                    if (backPoly.size() == 4) {
                        AppendTri(backSm, backPoly[0], backPoly[2], backPoly[3]);
                    }
                }

                if (crossPts.size() == 2) {
                    const Vec3 triNormal = (v1.pos - v0.pos).Cross(v2.pos - v0.pos);
                    if (triNormal.LengthSq() > 1e-8f) {
                        cutEdges.push_back(OrientCutEdge(crossPts[0], crossPts[1], triNormal, plane.normal));
                    }
                }
            }

            if (options.generateCaps && !sm.isFoliage && !sm.alphaTest && !sm.twoSided && cutEdges.size() >= 3) {
                std::vector<std::vector<RawVertex>> loops;
                BuildLoopsFromCutEdges(cutEdges, options.weldEpsilon, loops);
                EmitCapsForLoops(loops, plane, options, frontSm, backSm, result.capTriangles);
            }

            WeldAndCompactSubMesh(frontSm, options.weldEpsilon * 0.25f);
            WeldAndCompactSubMesh(backSm, options.weldEpsilon * 0.25f);

            if (frontSm.TriangleCount() > 0) {
                result.front.submeshes.push_back(std::move(frontSm));
            }
            if (backSm.TriangleCount() > 0) {
                result.back.submeshes.push_back(std::move(backSm));
            }
        }

        result.front.RecomputeBounds();
        result.back.RecomputeBounds();
        result.didSplit = anyFront && anyBack && !result.front.IsEmpty() && !result.back.IsEmpty();
        return result;
    }

    Vec3 PlaneSlicer::RebaseToCentroid(RawMesh& mesh)
    {
        if (mesh.IsEmpty()) {
            return {};
        }

        Vec3 sum{};
        std::size_t count = 0;
        for (const auto& sm : mesh.submeshes) {
            for (const auto& v : sm.vertices) {
                if (v.pos.IsFinite()) {
                    sum += v.pos;
                    ++count;
                }
            }
        }

        if (count == 0) {
            return {};
        }

        const Vec3 centroid = sum / static_cast<float>(count);
        for (auto& sm : mesh.submeshes) {
            for (auto& v : sm.vertices) {
                v.pos -= centroid;
            }
            sm.RecomputeBounds();
        }
        mesh.RecomputeBounds();
        return centroid;
    }
}
