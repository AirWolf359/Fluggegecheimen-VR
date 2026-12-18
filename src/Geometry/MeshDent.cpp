#include "Geometry/MeshDent.h"

#include <algorithm>
#include <cmath>
#include <unordered_map>

namespace Fluggegecheimen::Geom
{
    namespace
    {
        std::uint64_t EdgeKey(std::uint32_t a, std::uint32_t b)
        {
            if (a > b) {
                std::swap(a, b);
            }
            return (static_cast<std::uint64_t>(a) << 32) | b;
        }

        // Shortest distance from the sphere centre to a triangle's bounding box, cheap overlap test
        bool TriNearSphere(const Vec3& a, const Vec3& b, const Vec3& c, const Vec3& center, float r)
        {
            const Vec3 lo{ std::min({ a.x, b.x, c.x }), std::min({ a.y, b.y, c.y }), std::min({ a.z, b.z, c.z }) };
            const Vec3 hi{ std::max({ a.x, b.x, c.x }), std::max({ a.y, b.y, c.y }), std::max({ a.z, b.z, c.z }) };
            const Vec3 q{ std::clamp(center.x, lo.x, hi.x), std::clamp(center.y, lo.y, hi.y), std::clamp(center.z, lo.z, hi.z) };
            return (q - center).LengthSq() <= r * r;
        }

        Vec3 ClosestPointOnTriangle(const Vec3& p, const Vec3& a, const Vec3& b, const Vec3& c)
        {
            // Ericson, Real-Time Collision Detection 5.1.5
            const Vec3  ab = b - a, ac = c - a, ap = p - a;
            const float d1 = ab.Dot(ap), d2 = ac.Dot(ap);
            if (d1 <= 0.0f && d2 <= 0.0f) return a;
            const Vec3  bp = p - b;
            const float d3 = ab.Dot(bp), d4 = ac.Dot(bp);
            if (d3 >= 0.0f && d4 <= d3) return b;
            const float vc = d1 * d4 - d3 * d2;
            if (vc <= 0.0f && d1 >= 0.0f && d3 <= 0.0f) return a + ab * (d1 / (d1 - d3));
            const Vec3  cp = p - c;
            const float d5 = ab.Dot(cp), d6 = ac.Dot(cp);
            if (d6 >= 0.0f && d5 <= d6) return c;
            const float vb = d5 * d2 - d1 * d6;
            if (vb <= 0.0f && d2 >= 0.0f && d6 <= 0.0f) return a + ac * (d2 / (d2 - d6));
            const float va = d3 * d6 - d5 * d4;
            if (va <= 0.0f && (d4 - d3) >= 0.0f && (d5 - d6) >= 0.0f) return b + (c - b) * ((d4 - d3) / ((d4 - d3) + (d5 - d6)));
            const float denom = 1.0f / (va + vb + vc);
            return a + ab * (vb * denom) + ac * (vc * denom);
        }

        // One refinement round on a submesh: split every too-long edge of the triangles near the sphere
        // (red-green: a triangle with 1/2/3 split edges becomes 2/3/4 triangles, so no T-junctions).
        bool RefineOnce(SubMesh& sm, const Vec3& center, float reach, float maxEdge, std::size_t triBudget, int& added)
        {
            const std::size_t triCount = sm.indices.size() / 3;
            std::unordered_map<std::uint64_t, std::uint32_t> mid;  // edge -> new vertex (filled lazily)
            std::vector<std::uint64_t> marked;
            const float maxEdgeSq = maxEdge * maxEdge;
            for (std::size_t t = 0; t < triCount; ++t) {
                const std::uint32_t i[3] = { sm.indices[t * 3], sm.indices[t * 3 + 1], sm.indices[t * 3 + 2] };
                const Vec3& a = sm.vertices[i[0]].pos;
                const Vec3& b = sm.vertices[i[1]].pos;
                const Vec3& c = sm.vertices[i[2]].pos;
                if (!TriNearSphere(a, b, c, center, reach)) {
                    continue;
                }
                for (int e = 0; e < 3; ++e) {
                    const auto& p = sm.vertices[i[e]].pos;
                    const auto& q = sm.vertices[i[(e + 1) % 3]].pos;
                    if ((p - q).LengthSq() > maxEdgeSq) {
                        mid.emplace(EdgeKey(i[e], i[(e + 1) % 3]), 0xFFFFFFFFu);
                    }
                }
            }
            if (mid.empty()) {
                return false;
            }
            if (sm.indices.size() / 3 + mid.size() * 2 > triBudget || sm.vertices.size() + mid.size() > 60000) {
                return false;
            }
            auto midOf = [&](std::uint32_t a, std::uint32_t b) -> std::uint32_t {
                auto it = mid.find(EdgeKey(a, b));
                if (it == mid.end()) {
                    return 0xFFFFFFFFu;
                }
                if (it->second == 0xFFFFFFFFu) {
                    it->second = static_cast<std::uint32_t>(sm.vertices.size());
                    sm.vertices.push_back(LerpVertex(sm.vertices[a], sm.vertices[b], 0.5f));
                }
                return it->second;
            };
            std::vector<std::uint32_t> out;
            out.reserve(sm.indices.size() + mid.size() * 9);
            auto tri = [&](std::uint32_t a, std::uint32_t b, std::uint32_t c) {
                out.push_back(a);
                out.push_back(b);
                out.push_back(c);
            };
            for (std::size_t t = 0; t < triCount; ++t) {
                const std::uint32_t v[3] = { sm.indices[t * 3], sm.indices[t * 3 + 1], sm.indices[t * 3 + 2] };
                const std::uint32_t m[3] = { midOf(v[0], v[1]), midOf(v[1], v[2]), midOf(v[2], v[0]) };
                const int n = (m[0] != 0xFFFFFFFFu) + (m[1] != 0xFFFFFFFFu) + (m[2] != 0xFFFFFFFFu);
                if (n == 0) {
                    tri(v[0], v[1], v[2]);
                } else if (n == 3) {
                    tri(v[0], m[0], m[2]);
                    tri(m[0], v[1], m[1]);
                    tri(m[2], m[1], v[2]);
                    tri(m[0], m[1], m[2]);
                    added += 3;
                } else if (n == 1) {
                    const int e = m[0] != 0xFFFFFFFFu ? 0 : (m[1] != 0xFFFFFFFFu ? 1 : 2);
                    const std::uint32_t a = v[e], b = v[(e + 1) % 3], c = v[(e + 2) % 3], mm = m[e];
                    tri(a, mm, c);
                    tri(mm, b, c);
                    added += 1;
                } else {
                    // two split edges: the unsplit one is k
                    const int k = m[0] == 0xFFFFFFFFu ? 0 : (m[1] == 0xFFFFFFFFu ? 1 : 2);
                    // edge k = (v[k], v[k+1]); split edges are k+1 and k+2
                    const std::uint32_t a = v[k], b = v[(k + 1) % 3], c = v[(k + 2) % 3];
                    const std::uint32_t mbc = m[(k + 1) % 3], mca = m[(k + 2) % 3];
                    tri(mca, mbc, c);
                    tri(a, b, mbc);
                    tri(a, mbc, mca);
                    added += 2;
                }
            }
            sm.indices = std::move(out);
            return true;
        }
    }

    DentResult CarveSphere(RawMesh& mesh, const Vec3& center, float radius, float edgeFraction, int maxPasses,
                           std::size_t maxTriangles, float darken, const Vec3* inwardNormal)
    {
        DentResult res{};
        if (!(radius > 0.5f) || !center.IsFinite()) {
            return res;
        }
        const float maxEdge = std::max(radius * edgeFraction, 1.0f);
        const float reach = radius * 1.05f;
        for (auto& sm : mesh.submeshes) {
            for (int pass = 0; pass < maxPasses; ++pass) {
                if (!RefineOnce(sm, center, reach, maxEdge, maxTriangles, res.addedTriangles)) {
                    break;
                }
            }
            for (auto& v : sm.vertices) {
                const Vec3  d = v.pos - center;
                const float len = d.Length();
                if (len >= radius || len < 1e-4f) {
                    continue;
                }
                const Vec3 dir = d * (1.0f / len);
                const Vec3 target = center + dir * radius;
                if (inwardNormal) {
                    // back faces and anything that would move outward stay put
                    if (v.normal.Dot(*inwardNormal) < 0.1f || (target - v.pos).Dot(*inwardNormal) > -0.01f) {
                        continue;
                    }
                }
                v.pos = target;
                v.normal = -dir;  // the bowl faces the sphere centre
                const float f = std::clamp(darken + (1.0f - darken) * (len / radius), 0.0f, 1.0f);
                for (int c = 0; c < 3; ++c) {
                    v.color[c] = static_cast<std::uint8_t>(static_cast<float>(v.color[c]) * f);
                }
                ++res.movedVertices;
            }
        }
        mesh.RecomputeBounds();
        return res;
    }

    bool PickDentSphere(const RawMesh& mesh, const Vec3& hitPoint, const Vec3& hitDir, float radius,
                        Vec3& outCenter, Vec3& outSurface, Vec3& outNormal)
    {
        if (!mesh.bounds.IsValid()) {
            return false;
        }
        const Vec3  center = mesh.bounds.Center();
        const float diag = (mesh.bounds.max - mesh.bounds.min).Length();
        const Vec3  dir = hitDir.Normalized({ 1.0f, 0.0f, 0.0f });
        Vec3        target = hitPoint;
        if (!target.IsFinite() || (target - center).Length() < diag * 0.25f) {
            target = center - dir * (diag * 0.5f);  // hit event gave the origin: aim from the blow's side
        }
        // Closest point on the surface (triangles, not just vertices: big flat faces have none in the middle)
        float best = 1e30f;
        Vec3  bestTriN{};
        for (const auto& sm : mesh.submeshes) {
            for (std::size_t t = 0; t + 2 < sm.indices.size(); t += 3) {
                const Vec3& a = sm.vertices[sm.indices[t]].pos;
                const Vec3& b = sm.vertices[sm.indices[t + 1]].pos;
                const Vec3& c = sm.vertices[sm.indices[t + 2]].pos;
                const Vec3  q = ClosestPointOnTriangle(target, a, b, c);
                const float d2 = (q - target).LengthSq();
                if (d2 < best) {
                    best = d2;
                    outSurface = q;
                    bestTriN = (b - a).Cross(c - a);
                }
            }
        }
        if (best >= 1e29f) {
            return false;
        }
        // Face normal of the hit triangle, leaning a little toward the blow
        Vec3 n = bestTriN.Normalized((outSurface - center).Normalized(-dir));
        if (n.Dot(outSurface - center) < 0.0f) {
            n = -n;
        }
        n = (n * 0.8f - dir * 0.2f).Normalized(n);
        outNormal = n;
        outCenter = outSurface + n * (radius * 0.45f);  // shallow bowl, about half a radius deep
        return true;
    }
}
