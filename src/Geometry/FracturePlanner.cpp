#include "Geometry/FracturePlanner.h"
#include "Geometry/MeshDent.h"

#include "Geometry/BranchSplitter.h"
#include "Geometry/PlaneSlicer.h"

#include <algorithm>
#include <cmath>

namespace Fluggegecheimen::Geom
{
    namespace
    {
        float EstimateMaterialDensityKgPerCubicMeter(DestructibleKind kind, ShardRole role) noexcept
        {
            if (role == ShardRole::Stump || role == ShardRole::Trunk || role == ShardRole::Log) {
                return 680.0f;
            }
            switch (kind) {
            case DestructibleKind::Rock:
                return 2400.0f;
            case DestructibleKind::Pottery:
                return 1600.0f;
            case DestructibleKind::Bush:
                return 260.0f;
            case DestructibleKind::Tree:
            case DestructibleKind::Container:
            case DestructibleKind::Furniture:
                return 650.0f;
            default:
                return 1100.0f;
            }
        }

        // Convert Skyrim units (1 meter ~= 70 game units) to Havok kg mass with safe clamp.
        float ComputeMassKg(const Vec3& halfExtentsUnits, DestructibleKind kind, ShardRole role, float scale) noexcept
        {
            const Vec3 sizeM{
                std::max(halfExtentsUnits.x * 2.0f / 70.0f, 0.05f),
                std::max(halfExtentsUnits.y * 2.0f / 70.0f, 0.05f),
                std::max(halfExtentsUnits.z * 2.0f / 70.0f, 0.05f)
            };
            const float volM3 = sizeM.x * sizeM.y * sizeM.z * 0.55f;  // organic fill factor < box
            const float rawKg = volM3 * EstimateMaterialDensityKgPerCubicMeter(kind, role) * std::max(scale, 0.1f);
            if (role == ShardRole::Trunk) {
                return std::clamp(rawKg, 85.0f, 650.0f);
            }
            if (role == ShardRole::Log) {
                return std::clamp(rawKg, 20.0f, 180.0f);
            }
            return std::clamp(rawKg, 1.5f, 140.0f);
        }

        // Concatenates meshes, joining submeshes that share a material so draw calls don't pile up.
        RawMesh MergeMeshes(std::vector<RawMesh>& parts)
        {
            RawMesh out;
            for (auto& part : parts) {
                for (auto& sm : part.submeshes) {
                    if (sm.indices.empty()) {
                        continue;
                    }
                    SubMesh* dst = nullptr;
                    for (auto& o : out.submeshes) {
                        if (o.vertices.size() + sm.vertices.size() > 60000) {
                            continue;  // 16-bit index buffers
                        }
                        if (o.shaderTag == sm.shaderTag && o.alphaPropTag == sm.alphaPropTag && o.name == sm.name &&
                            o.isFoliage == sm.isFoliage && o.alphaTest == sm.alphaTest && o.twoSided == sm.twoSided) {
                            dst = &o;
                            break;
                        }
                    }
                    if (!dst) {
                        out.submeshes.push_back(std::move(sm));
                        continue;
                    }
                    const auto base = static_cast<std::uint32_t>(dst->vertices.size());
                    dst->vertices.insert(dst->vertices.end(), sm.vertices.begin(), sm.vertices.end());
                    for (auto i : sm.indices) {
                        dst->indices.push_back(base + i);
                    }
                    dst->hasVertexColors = dst->hasVertexColors || sm.hasVertexColors;
                }
            }
            out.RecomputeBounds();
            return out;
        }

        // Symmetric 3x3 eigenvectors (Jacobi). Columns of the result are the principal axes.
        Mat3 PrincipalAxes(const RawMesh& mesh) noexcept
        {
            double c[3][3]{};
            std::size_t n = 0;
            for (const auto& sm : mesh.submeshes) {
                for (const auto& v : sm.vertices) {
                    const double p[3]{ v.pos.x, v.pos.y, v.pos.z };
                    for (int i = 0; i < 3; ++i) {
                        for (int j = 0; j < 3; ++j) {
                            c[i][j] += p[i] * p[j];
                        }
                    }
                    ++n;
                }
            }
            Mat3 r{};
            if (n < 4) {
                return r;
            }
            double a[3][3], vecs[3][3]{ { 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 } };
            for (int i = 0; i < 3; ++i) {
                for (int j = 0; j < 3; ++j) {
                    a[i][j] = c[i][j] / static_cast<double>(n);
                }
            }
            for (int sweep = 0; sweep < 24; ++sweep) {
                int p = 0, q = 1;
                double best = std::abs(a[0][1]);
                if (std::abs(a[0][2]) > best) { p = 0; q = 2; best = std::abs(a[0][2]); }
                if (std::abs(a[1][2]) > best) { p = 1; q = 2; best = std::abs(a[1][2]); }
                if (best < 1e-9) {
                    break;
                }
                const double theta = (a[q][q] - a[p][p]) / (2.0 * a[p][q]);
                const double t = (theta >= 0 ? 1.0 : -1.0) / (std::abs(theta) + std::sqrt(theta * theta + 1.0));
                const double cs = 1.0 / std::sqrt(t * t + 1.0), sn = t * cs;
                for (int k = 0; k < 3; ++k) {
                    const double akp = a[k][p], akq = a[k][q];
                    a[k][p] = cs * akp - sn * akq;
                    a[k][q] = sn * akp + cs * akq;
                }
                for (int k = 0; k < 3; ++k) {
                    const double apk = a[p][k], aqk = a[q][k];
                    a[p][k] = cs * apk - sn * aqk;
                    a[q][k] = sn * apk + cs * aqk;
                }
                for (int k = 0; k < 3; ++k) {
                    const double vkp = vecs[k][p], vkq = vecs[k][q];
                    vecs[k][p] = cs * vkp - sn * vkq;
                    vecs[k][q] = sn * vkp + cs * vkq;
                }
            }
            for (int i = 0; i < 3; ++i) {
                for (int j = 0; j < 3; ++j) {
                    r.m[i][j] = static_cast<float>(vecs[i][j]);
                }
            }
            // Keep it a proper rotation (det +1)
            const Vec3 c0{ r.m[0][0], r.m[1][0], r.m[2][0] };
            const Vec3 c1{ r.m[0][1], r.m[1][1], r.m[2][1] };
            const Vec3 c2{ r.m[0][2], r.m[1][2], r.m[2][2] };
            if (c0.Cross(c1).Dot(c2) < 0.0f) {
                for (int i = 0; i < 3; ++i) {
                    r.m[i][2] = -r.m[i][2];
                }
            }
            return r;
        }

        // Rotates a centroid-based mesh into its principal frame and re-centres it on its box.
        // Returns the box centre offset (in the parent frame) to add to the piece position.
        Vec3 AlignToPrincipalAxes(RawMesh& mesh, Mat3& outRot) noexcept
        {
            outRot = PrincipalAxes(mesh);
            for (auto& sm : mesh.submeshes) {
                for (auto& v : sm.vertices) {
                    v.pos = outRot.MulTranspose(v.pos);
                    v.normal = outRot.MulTranspose(v.normal);
                    v.tangent = outRot.MulTranspose(v.tangent);
                    v.bitangent = outRot.MulTranspose(v.bitangent);
                }
            }
            mesh.RecomputeBounds();
            if (!mesh.bounds.IsValid()) {
                return {};
            }
            const Vec3 boxCenter = mesh.bounds.Center();
            for (auto& sm : mesh.submeshes) {
                for (auto& v : sm.vertices) {
                    v.pos -= boxCenter;
                }
            }
            mesh.RecomputeBounds();
            return outRot.Mul(boxCenter);
        }

        Vec3 ClampSafeHalfExtents(const AABB& localBounds) noexcept
        {
            const Vec3 he = localBounds.IsValid() ? localBounds.HalfExtents() : Vec3{ 6.0f, 6.0f, 6.0f };
            // Minimum 3.0 units prevents ultra-thin Havok box tunneling & degenerate inertia tensors
            return {
                std::clamp(he.x, 3.0f, 900.0f),
                std::clamp(he.y, 3.0f, 900.0f),
                std::clamp(he.z, 3.0f, 1600.0f)
            };
        }

        void IterativeCutPool(
            std::vector<RawMesh>& pool,
            const Plane&          plane,
            const SliceOptions&   opts)
        {
            std::vector<RawMesh> nextPool;
            nextPool.reserve(pool.size() * 2);
            for (auto& piece : pool) {
                if (piece.IsEmpty()) {
                    continue;
                }
                auto split = PlaneSlicer::SliceMesh(piece, plane, opts);
                if (split.didSplit) {
                    nextPool.push_back(std::move(split.front));
                    nextPool.push_back(std::move(split.back));
                } else {
                    nextPool.push_back(std::move(piece));
                }
            }
            pool = std::move(nextPool);
        }

        Vec3 RandomJitteredNormal(const Vec3& baseNormal, float jitter, FastRng& rng) noexcept
        {
            if (jitter <= 1e-5f) {
                return baseNormal.Normalized();
            }
            const Vec3 delta{
                rng.NextRange(-jitter, jitter),
                rng.NextRange(-jitter, jitter),
                rng.NextRange(-jitter, jitter)
            };
            return (baseNormal.Normalized() + delta).Normalized();
        }
    }

    std::vector<PlannedShard> FracturePlanner::PlanFracture(
        const RawMesh&        sourceMesh,
        const FractureParams& params)
    {
        if (sourceMesh.IsEmpty()) {
            return {};
        }

        if (params.kind == DestructibleKind::Tree && !params.isFallenTrunk && params.recursionDepth == 0) {
            return PlanTreeFelling(sourceMesh, params);
        }

        if (params.recursionDepth > 0 || params.isFallenTrunk) {
            return PlanTruncatedOrLogSlice(sourceMesh, params);
        }

        switch (params.kind) {
        case DestructibleKind::Bush:
            return PlanBushShatter(sourceMesh, params);
        case DestructibleKind::Rock:
            if (params.rockChippingMode) {
                return PlanRockChipping(sourceMesh, params);
            }
            return PlanRadialShatter(sourceMesh, params);
        case DestructibleKind::Furniture:
        case DestructibleKind::GenericProp:
            return PlanFurnitureOrLongBreak(sourceMesh, params);
        case DestructibleKind::Container:
        case DestructibleKind::Pottery:
        default:
            return PlanRadialShatter(sourceMesh, params);
        }
    }

    std::vector<PlannedShard> FracturePlanner::PlanTreeFelling(
        const RawMesh&        sourceMesh,
        const FractureParams& params)
    {
        RawMesh copy = sourceMesh;
        copy.RecomputeBounds();
        const AABB bounds = copy.bounds;
        if (!bounds.IsValid()) {
            return {};
        }

        const float height = std::max(bounds.max.z - bounds.min.z, 20.0f);
        // Cut where it was hit: the part above falls. (Hit events that only report the origin land at the
        // bottom of this range, i.e. a low felling cut.)
        const float minCutZ = bounds.min.z + height * 0.06f;
        const float maxCutZ = bounds.min.z + height * 0.85f;
        const float hitZ = std::clamp(params.hitPointLocal.z, minCutZ, maxCutZ);

        // Angled lumberjack wedge cut slightly tilted away from the strike direction
        Vec3 swingHoriz{ params.hitDirLocal.x, params.hitDirLocal.y, 0.0f };
        if (swingHoriz.LengthSq() < 1e-4f) {
            swingHoriz = { 1.0f, 0.0f, 0.0f };
        }
        swingHoriz = swingHoriz.Normalized();

        const Vec3 cutNormal = Vec3{ swingHoriz.x * 0.16f, swingHoriz.y * 0.16f, 1.0f }.Normalized();
        const Plane cutPlane = Plane::FromPointNormal(
            { bounds.Center().x, bounds.Center().y, hitZ },
            cutNormal);

        SliceOptions opts{};
        opts.generateCaps = true;
        opts.capUVScale = params.capUVScale;
        opts.interiorCapDarken = 0.80f;

        auto sliced = PlaneSlicer::SliceMesh(copy, cutPlane, opts);
        std::vector<PlannedShard> out;
        FastRng rng(params.seed);

        if (sliced.didSplit) {
            if (params.leaveTreeStump && !sliced.back.IsEmpty()) {
                out.push_back(FinalizeShard(
                    std::move(sliced.back),
                    ShardRole::Stump,
                    params,
                    params.hitPointLocal,
                    rng));
            }
            // Part of the crown comes off as separate boughs as the tree goes down
            std::vector<BranchPiece> loose;
            if (params.branchBreak && params.treeBranchShare > 0.0f && !sliced.front.IsEmpty()) {
                auto split = BranchSplitter::Split(sliced.front, std::max(params.maxBranchPieces, 1), true);
                if (!split.pieces.empty()) {
                    const auto detach = std::min<std::size_t>(
                        split.pieces.size(),
                        static_cast<std::size_t>(std::ceil(static_cast<float>(split.pieces.size()) * std::clamp(params.treeBranchShare, 0.0f, 1.0f))));
                    for (std::size_t i = detach; i < split.pieces.size(); ++i) {
                        for (auto& sm : split.pieces[i].mesh.submeshes) {
                            split.core.submeshes.push_back(std::move(sm));
                        }
                    }
                    split.pieces.resize(detach);
                    split.core.RecomputeBounds();
                    if (!split.core.IsEmpty() && !split.pieces.empty()) {
                        sliced.front = std::move(split.core);
                        loose = std::move(split.pieces);
                    }
                }
            }

            if (!sliced.front.IsEmpty()) {
                PlannedShard trunk = FinalizeShard(
                    std::move(sliced.front),
                    ShardRole::Trunk,
                    params,
                    params.hitPointLocal,
                    rng);

                // Topple rotation axis perpendicular to swingHoriz around horizontal ground plane
                const Vec3 up{ 0.0f, 0.0f, 1.0f };
                const Vec3 fallSide = up.Cross(swingHoriz).Normalized();
                const float push = std::clamp(params.trunkToppleForce / 180.0f, 0.25f, 3.0f);
                // Velocities are in Skyrim game units/s (HavokBridge scales by bhkWorld::GetWorldScale)
                trunk.linearVelocityLocal = swingHoriz * (85.0f * push) + Vec3{ 0.0f, 0.0f, 25.0f };
                trunk.angularVelocityLocal = fallSide * (1.15f * push);
                const Vec3 trunkVel = trunk.linearVelocityLocal;
                out.push_back(std::move(trunk));

                for (auto& piece : loose) {
                    PlannedShard bough = FinalizeShard(std::move(piece.mesh), ShardRole::Debris, params, piece.pivot, rng);
                    bough.sinkThrough = params.treeBranchesSink;
                    bough.linearVelocityLocal = trunkVel * 0.6f + piece.axis * rng.NextRange(25.0f, 60.0f) + swingHoriz * (30.0f * push);
                    bough.angularVelocityLocal = fallSide * (0.8f * push) + Vec3{ rng.NextRange(-0.8f, 0.8f), rng.NextRange(-0.8f, 0.8f), rng.NextRange(-0.5f, 0.5f) };
                    out.push_back(std::move(bough));
                }
            }
        } else {
            // Very small bush or tree whose bounds didn't span the cut height: drop as falling trunk
            out.push_back(FinalizeShard(
                std::move(copy),
                ShardRole::Trunk,
                params,
                params.hitPointLocal,
                rng));
        }

        return out;
    }

    std::vector<PlannedShard> FracturePlanner::PlanTruncatedOrLogSlice(
        const RawMesh&        sourceMesh,
        const FractureParams& params)
    {
        RawMesh copy = sourceMesh;
        copy.RecomputeBounds();
        if (!copy.bounds.IsValid()) {
            return {};
        }

        FastRng rng(params.seed);
        const Vec3 size = copy.bounds.max - copy.bounds.min;

        // Pick dominant principal axis so long trunks slice cleanly into cylindrical logs
        Vec3 cutNormal{ 1.0f, 0.0f, 0.0f };
        if (size.y >= size.x && size.y >= size.z) {
            cutNormal = { 0.0f, 1.0f, 0.0f };
        } else if (size.z >= size.x && size.z >= size.y) {
            cutNormal = { 0.0f, 0.0f, 1.0f };
        }

        const Vec3 center = copy.bounds.Center();
        const Vec3 clampedHit{
            std::clamp(params.hitPointLocal.x, copy.bounds.min.x + size.x * 0.2f, copy.bounds.max.x - size.x * 0.2f),
            std::clamp(params.hitPointLocal.y, copy.bounds.min.y + size.y * 0.2f, copy.bounds.max.y - size.y * 0.2f),
            std::clamp(params.hitPointLocal.z, copy.bounds.min.z + size.z * 0.2f, copy.bounds.max.z - size.z * 0.2f)
        };
        const Vec3 origin = (params.hitPointLocal.IsFinite() && params.hitPointLocal.LengthSq() > 1e-4f)
                                ? Lerp(center, clampedHit, 0.65f)
                                : center;

        SliceOptions opts{};
        opts.generateCaps = true;
        opts.capUVScale = params.capUVScale;

        std::vector<RawMesh> pool;
        pool.push_back(std::move(copy));

        const int targetSlices = std::clamp(params.subBreakShards - 1, 1, 3);
        for (int s = 0; s < targetSlices; ++s) {
            const Vec3 sliceOrigin = origin + cutNormal * (rng.NextRange(-0.1f, 0.1f) * size.Length());
            const Plane p = Plane::FromPointNormal(
                sliceOrigin,
                RandomJitteredNormal(cutNormal, params.cutJitter * 0.5f, rng));
            IterativeCutPool(pool, p, opts);
        }

        const ShardRole role = params.isFallenTrunk ? ShardRole::Log : ShardRole::Debris;
        std::vector<PlannedShard> out;
        for (auto& piece : pool) {
            if (piece.IsEmpty()) {
                continue;
            }
            out.push_back(FinalizeShard(std::move(piece), role, params, origin, rng));
            if (static_cast<int>(out.size()) >= params.maxShardsPerBreak) {
                break;
            }
        }
        return out;
    }

    std::vector<PlannedShard> FracturePlanner::PlanRockFlakes(
        const RawMesh&        sourceMesh,
        const FractureParams& params,
        RawMesh*              outRemaining)
    {
        if (outRemaining) {
            *outRemaining = RawMesh{};
        }
        RawMesh copy = sourceMesh;
        copy.RecomputeBounds();
        if (!copy.bounds.IsValid()) {
            return {};
        }
        const Vec3  center = copy.bounds.Center();
        const float diag = (copy.bounds.max - copy.bounds.min).Length();
        if (diag < 8.0f) {
            return {};
        }

        FastRng rng(params.seed ^ 0xF1A4Eull);
        const Vec3 hitDir = params.hitDirLocal.Normalized({ 1.0f, 0.0f, 0.0f });

        // Same surface point and normal as the crater (MeshDent), so the flakes fly out of the dent
        Vec3 surfaceHit{}, outNormal{}, unusedCenter{};
        if (!PickDentSphere(copy, params.hitPointLocal, hitDir, 10.0f, unusedCenter, surfaceHit, outNormal)) {
            return {};
        }
        (void)center;

        const float radius = std::clamp(params.rockFlakeSize, 4.0f, std::max(4.0f, diag * 0.2f));
        const float depth = radius * rng.NextRange(0.45f, 0.7f);

        SliceOptions opts{};
        opts.generateCaps = true;
        opts.capUVScale = params.capUVScale;
        opts.interiorCapDarken = 0.80f;

        // Outer slab under the hit point
        auto slab = PlaneSlicer::SliceMesh(
            copy,
            Plane::FromPointNormal(surfaceHit - outNormal * depth, RandomJitteredNormal(outNormal, params.cutJitter + 0.05f, rng)),
            opts);
        if (!slab.didSplit || slab.front.IsEmpty()) {
            return {};
        }
        RawMesh patch = std::move(slab.front);
        std::vector<RawMesh> leftovers;  // what stays on the rock: everything under the slab + trimmed slab rim
        leftovers.push_back(std::move(slab.back));

        // Trim the slab to a patch around the hit point
        const Vec3  refUp = (std::abs(outNormal.z) < 0.9f) ? Vec3{ 0.0f, 0.0f, 1.0f } : Vec3{ 1.0f, 0.0f, 0.0f };
        const Vec3  tangU = refUp.Cross(outNormal).Normalized({ 1.0f, 0.0f, 0.0f });
        const Vec3  tangV = outNormal.Cross(tangU).Normalized({ 0.0f, 1.0f, 0.0f });
        const float rot = rng.NextRange(0.0f, kPi);
        for (int side = 0; side < 4; ++side) {
            const float a = rot + static_cast<float>(side) * (kPi * 0.5f);
            const Vec3  dir = RandomJitteredNormal(tangU * std::cos(a) + tangV * std::sin(a), 0.12f, rng);
            const float reach = radius * rng.NextRange(0.75f, 1.15f);
            auto cut = PlaneSlicer::SliceMesh(patch, Plane::FromPointNormal(surfaceHit + dir * reach, dir), opts);
            if (cut.didSplit && !cut.back.IsEmpty()) {
                patch = std::move(cut.back);
                if (!cut.front.IsEmpty()) {
                    leftovers.push_back(std::move(cut.front));
                }
            }
        }
        patch.RecomputeBounds();
        if (patch.IsEmpty() || !patch.bounds.IsValid() || patch.TotalTriangles() < 4) {
            return {};
        }
        if (outRemaining) {
            *outRemaining = MergeMeshes(leftovers);
        }

        // Break the patch into a few flakes
        std::vector<RawMesh> pool;
        pool.push_back(std::move(patch));
        const int target_n = std::clamp(params.rockChipsPerHit, 1, std::max(1, params.maxShardsPerBreak));
        for (int attempt = 0; static_cast<int>(pool.size()) < target_n && attempt < target_n * 2; ++attempt) {
            std::size_t best = 0;
            float       bestExt = -1.0f;
            for (std::size_t i = 0; i < pool.size(); ++i) {
                pool[i].RecomputeBounds();
                if (!pool[i].bounds.IsValid() || pool[i].TotalTriangles() < 6) {
                    continue;
                }
                const float ext = (pool[i].bounds.max - pool[i].bounds.min).Length();
                if (ext > bestExt) {
                    bestExt = ext;
                    best = i;
                }
            }
            if (bestExt < 4.0f) {
                break;
            }
            const float a = rng.NextRange(0.0f, kPi);
            const Vec3  dir = RandomJitteredNormal(tangU * std::cos(a) + tangV * std::sin(a), params.cutJitter, rng);
            auto sub = PlaneSlicer::SliceMesh(pool[best], Plane::FromPointNormal(pool[best].bounds.Center(), dir), opts);
            if (sub.didSplit && !sub.front.IsEmpty() && !sub.back.IsEmpty()) {
                pool[best] = std::move(sub.front);
                pool.push_back(std::move(sub.back));
            }
        }

        std::vector<PlannedShard> out;
        const float imp = std::clamp(params.impulseScale, 0.2f, 5.0f);
        for (auto& m : pool) {
            if (m.IsEmpty()) {
                continue;
            }
            PlannedShard flake = FinalizeShard(std::move(m), ShardRole::Debris, params, surfaceHit, rng);
            // The rock keeps its original collision, so a flake made inside it would be shoved out (often
            // upward) and hang there. Start it just outside the surface and only nudge it off: gravity does
            // the rest. (Local space: the rock may be rotated, so no "up" kick here.)
            const float he = std::max({ flake.boxHalfExtents.x, flake.boxHalfExtents.y, flake.boxHalfExtents.z });
            flake.localOffset = flake.localOffset + outNormal * (he + 2.0f);
            flake.linearVelocityLocal = outNormal * (rng.NextRange(25.0f, 55.0f) * imp) +
                                        (tangU * rng.NextRange(-1.0f, 1.0f) + tangV * rng.NextRange(-1.0f, 1.0f)) * (15.0f * imp);
            flake.angularVelocityLocal = flake.angularVelocityLocal * 0.5f;
            out.push_back(std::move(flake));
            if (static_cast<int>(out.size()) >= params.maxShardsPerBreak) {
                break;
            }
        }
        return out;
    }

    std::vector<PlannedShard> FracturePlanner::PlanRockChipping(
        const RawMesh&        sourceMesh,
        const FractureParams& params)
    {
        RawMesh copy = sourceMesh;
        copy.RecomputeBounds();
        const AABB bounds = copy.bounds;
        if (!bounds.IsValid()) {
            return {};
        }

        const float diag = (bounds.max - bounds.min).Length();
        if (diag < params.rockFullShatterSize || diag < 8.0f) {
            return PlanRadialShatter(copy, params);
        }

        FastRng rng(params.seed);
        const Vec3 center = bounds.Center();
        const Vec3 hitDirNorm = params.hitDirLocal.Normalized({ 1.0f, 0.0f, 0.0f });
        const Vec3 rawTarget = (params.hitPointLocal.IsFinite() && params.hitPointLocal.LengthSq() > 1e-4f)
                                   ? params.hitPointLocal
                                   : (center - hitDirNorm * (diag * 0.35f));

        // Snap strike origin to the closest actual vertex on the rock surface
        Vec3 surfaceHit = rawTarget;
        float bestDistSq = 1e30f;
        bool foundVert = false;
        for (const auto& sm : copy.submeshes) {
            for (const auto& v : sm.vertices) {
                const float d2 = (v.pos - rawTarget).LengthSq();
                if (d2 < bestDistSq) {
                    bestDistSq = d2;
                    surfaceHit = v.pos;
                    foundVert = true;
                }
            }
        }
        if (!foundVert) {
            return PlanRadialShatter(copy, params);
        }

        Vec3 outNormal = (surfaceHit - center).Normalized(-hitDirNorm);
        outNormal = (outNormal * 0.72f - hitDirNorm * 0.28f).Normalized(outNormal);

        const float chipRatio = std::clamp(params.rockChipSizeRatio, 0.10f, 0.45f);
        const float chipDepth = std::clamp(diag * chipRatio, 10.0f, diag * 0.38f);
        const Vec3 cutNormal = RandomJitteredNormal(outNormal, params.cutJitter + 0.04f, rng);

        SliceOptions opts{};
        opts.generateCaps = true;
        opts.capUVScale = params.capUVScale;
        opts.interiorCapDarken = 0.70f;

        Vec3 cutOrigin = surfaceHit - outNormal * chipDepth;
        auto sliced = PlaneSlicer::SliceMesh(copy, Plane::FromPointNormal(cutOrigin, cutNormal), opts);
        if (!sliced.didSplit || sliced.front.IsEmpty() || sliced.back.IsEmpty()) {
            // Retry with direct center-weighted plane if edge angle grazed off the corner
            const Vec3 fallbackNormal = (surfaceHit - center).Normalized({ 0.0f, 0.0f, 1.0f });
            const Vec3 fallbackOrigin = Lerp(surfaceHit, center, chipRatio);
            sliced = PlaneSlicer::SliceMesh(copy, Plane::FromPointNormal(fallbackOrigin, fallbackNormal), opts);
            outNormal = fallbackNormal;
        }

        if (!sliced.didSplit || sliced.front.IsEmpty() || sliced.back.IsEmpty()) {
            return PlanRadialShatter(copy, params);
        }

        // Subdivide the chipped surface cap into 1..N chips without discarding rock volume
        std::vector<RawMesh> chipPool;
        chipPool.push_back(std::move(sliced.front));

        // Build orthonormal tangent basis perpendicular to outNormal for secondary chip splits
        const Vec3 refUp = (std::abs(outNormal.z) < 0.9f) ? Vec3{ 0.0f, 0.0f, 1.0f } : Vec3{ 1.0f, 0.0f, 0.0f };
        const Vec3 tangU = refUp.Cross(outNormal).Normalized({ 1.0f, 0.0f, 0.0f });
        const Vec3 tangV = outNormal.Cross(tangU).Normalized({ 0.0f, 1.0f, 0.0f });

        const int targetChips = std::clamp(params.rockChipsPerHit, 1, std::max(1, params.maxShardsPerBreak - 1));
        const float baseAngle = rng.NextRange(0.0f, kPi);
        int cutAttempt = 0;
        while (static_cast<int>(chipPool.size()) < targetChips && cutAttempt < targetChips * 2) {
            std::size_t bestIdx = 0;
            float maxExtent = -1.0f;
            for (std::size_t i = 0; i < chipPool.size(); ++i) {
                chipPool[i].RecomputeBounds();
                if (!chipPool[i].bounds.IsValid() || chipPool[i].TotalTriangles() < 6) {
                    continue;
                }
                const float ext = (chipPool[i].bounds.max - chipPool[i].bounds.min).Length();
                if (ext > maxExtent) {
                    maxExtent = ext;
                    bestIdx = i;
                }
            }
            if (maxExtent < 6.0f) {
                break;
            }

            const float angle = baseAngle + static_cast<float>(cutAttempt) * (kPi * 0.5f);
            ++cutAttempt;
            const Vec3 splitDir = RandomJitteredNormal(tangU * std::cos(angle) + tangV * std::sin(angle), params.cutJitter, rng);
            const Vec3 pieceCenter = chipPool[bestIdx].bounds.Center();
            auto sub = PlaneSlicer::SliceMesh(chipPool[bestIdx], Plane::FromPointNormal(pieceCenter, splitDir), opts);
            if (sub.didSplit && !sub.front.IsEmpty() && !sub.back.IsEmpty()) {
                chipPool[bestIdx] = std::move(sub.front);
                chipPool.push_back(std::move(sub.back));
            }
        }

        std::vector<PlannedShard> out;
        out.reserve(1 + chipPool.size());

        // Anchor remaining sculpted rock boulder as static CoreChunk
        out.push_back(FinalizeShard(std::move(sliced.back), ShardRole::CoreChunk, params, surfaceHit, rng));

        const float imp = std::clamp(params.impulseScale, 0.2f, 5.0f);
        for (auto& chipMesh : chipPool) {
            if (chipMesh.IsEmpty()) {
                continue;
            }
            PlannedShard chip = FinalizeShard(std::move(chipMesh), ShardRole::Debris, params, surfaceHit, rng);
            // Offset chips slightly outward along surface normal so they clear the CoreChunk collider on frame 0
            chip.localOffset = chip.localOffset + outNormal * 6.0f;
            chip.linearVelocityLocal = chip.linearVelocityLocal + outNormal * (110.0f * imp);
            out.push_back(std::move(chip));
            if (static_cast<int>(out.size()) >= params.maxShardsPerBreak) {
                break;
            }
        }
        return out;
    }

    std::vector<PlannedShard> FracturePlanner::PlanBushShatter(
        const RawMesh&        sourceMesh,
        const FractureParams& params)
    {
        if (params.branchBreak && params.recursionDepth == 0) {
            auto split = BranchSplitter::Split(sourceMesh, std::max(params.maxBranchPieces, 1), false);
            if (split.pieces.size() >= 2) {
                FastRng rng(params.seed ^ 0xB5A9C3ull);
                std::vector<PlannedShard> out;
                for (auto& piece : split.pieces) {
                    PlannedShard shard = FinalizeShard(std::move(piece.mesh), ShardRole::Debris, params, params.hitPointLocal, rng);
                    // Boughs are light and catch air: a gentler throw than a solid fragment, out along the bough
                    shard.linearVelocityLocal = shard.linearVelocityLocal * 0.55f + piece.axis * (45.0f * std::clamp(params.impulseScale, 0.1f, 6.0f));
                    shard.angularVelocityLocal = shard.angularVelocityLocal * 0.6f;
                    out.push_back(std::move(shard));
                }
                // What is left (stems, the thick base) breaks the old way, without cap plates
                if (!split.core.IsEmpty()) {
                    FractureParams rest = params;
                    rest.branchBreak = false;
                    rest.maxShardsPerBreak = std::max(1, std::min(3, params.maxShardsPerBreak - static_cast<int>(out.size())));
                    auto coreShards = PlanBushShatter(split.core, rest);
                    for (auto& c : coreShards) {
                        out.push_back(std::move(c));
                    }
                }
                return out;
            }
        }

        RawMesh copy = sourceMesh;
        copy.RecomputeBounds();
        if (!copy.bounds.IsValid()) {
            return {};
        }

        FastRng rng(params.seed);
        const Vec3 center = copy.bounds.Center();
        const Vec3 extents = copy.bounds.HalfExtents();
        const Vec3 hitPos = (params.hitPointLocal.IsFinite() && params.hitPointLocal.LengthSq() > 1e-4f)
                                ? Lerp(center, params.hitPointLocal, 0.45f)
                                : center;

        // Leaf cards / crossed billboard foliage are open sheets: avoid opaque cap plates
        SliceOptions opts{};
        opts.generateCaps = false;
        opts.capUVScale = params.capUVScale;

        std::vector<RawMesh> pool;
        pool.push_back(std::move(copy));

        const float baseAngle = rng.NextRange(0.0f, kPi);
        for (int i = 0; i < 2; ++i) {
            const float angle = baseAngle + static_cast<float>(i) * (kPi * 0.5f);
            const Vec3 radialDir{ std::cos(angle), std::sin(angle), rng.NextRange(-0.2f, 0.2f) };
            const Vec3 cutOrigin = center + Vec3{
                rng.NextRange(-extents.x * 0.15f, extents.x * 0.15f),
                rng.NextRange(-extents.y * 0.15f, extents.y * 0.15f),
                0.0f
            };
            IterativeCutPool(pool, Plane::FromPointNormal(cutOrigin, radialDir.Normalized()), opts);
        }

        std::vector<PlannedShard> out;
        out.reserve(pool.size());
        for (auto& piece : pool) {
            if (piece.IsEmpty()) {
                continue;
            }
            out.push_back(FinalizeShard(std::move(piece), ShardRole::Debris, params, hitPos, rng));
            if (static_cast<int>(out.size()) >= params.maxShardsPerBreak) {
                break;
            }
        }
        return out;
    }

    std::vector<PlannedShard> FracturePlanner::PlanRadialShatter(
        const RawMesh&        sourceMesh,
        const FractureParams& params)
    {
        RawMesh copy = sourceMesh;
        copy.RecomputeBounds();
        if (!copy.bounds.IsValid()) {
            return {};
        }

        FastRng rng(params.seed);
        const Vec3 center = copy.bounds.Center();
        const Vec3 extents = copy.bounds.HalfExtents();
        const Vec3 hitPos = params.hitPointLocal.IsFinite()
                                ? Lerp(center, params.hitPointLocal, 0.45f)
                                : center;

        SliceOptions opts{};
        opts.generateCaps = true;
        opts.capUVScale = params.capUVScale;
        opts.interiorCapDarken = (params.kind == DestructibleKind::Rock) ? 0.68f : 0.78f;

        std::vector<RawMesh> pool;
        pool.push_back(std::move(copy));

        const int desiredShards = std::clamp(params.shardCount, 2, params.maxShardsPerBreak);
        // Binary cuts produce 2^k chunks; 2..3 orthogonal/radial cuts yield 4..8 natural pieces cleanly
        const int numRadialCuts = (desiredShards >= 6) ? 3 : 2;
        const float baseAngle = rng.NextRange(0.0f, kPi);

        for (int i = 0; i < numRadialCuts; ++i) {
            const float angle = baseAngle + static_cast<float>(i) * (kPi / static_cast<float>(numRadialCuts));
            const Vec3 radialDir{
                std::cos(angle),
                std::sin(angle),
                rng.NextRange(-0.28f, 0.28f)
            };
            const Vec3 planeOrigin = hitPos + Vec3{
                rng.NextRange(-extents.x * 0.22f, extents.x * 0.22f),
                rng.NextRange(-extents.y * 0.22f, extents.y * 0.22f),
                rng.NextRange(-extents.z * 0.15f, extents.z * 0.15f)
            };
            const Plane p = Plane::FromPointNormal(
                planeOrigin,
                RandomJitteredNormal(radialDir, params.cutJitter, rng));
            IterativeCutPool(pool, p, opts);
        }

        // Additional horizontal cleavage cut when object is tall enough or user wants >= 5 shards
        if (static_cast<int>(pool.size()) < desiredShards && extents.z > 6.0f) {
            const float zOffset = std::clamp(hitPos.z - center.z, -extents.z * 0.45f, extents.z * 0.45f);
            const Vec3 planeOrigin{ center.x, center.y, center.z + zOffset };
            const Plane p = Plane::FromPointNormal(
                planeOrigin,
                RandomJitteredNormal({ 0.0f, 0.0f, 1.0f }, params.cutJitter + 0.04f, rng));
            IterativeCutPool(pool, p, opts);
        }

        std::vector<PlannedShard> out;
        out.reserve(pool.size());
        for (auto& piece : pool) {
            if (piece.IsEmpty()) {
                continue;
            }
            out.push_back(FinalizeShard(std::move(piece), ShardRole::Debris, params, hitPos, rng));
            if (static_cast<int>(out.size()) >= params.maxShardsPerBreak) {
                break;
            }
        }
        return out;
    }

    std::vector<PlannedShard> FracturePlanner::PlanFurnitureOrLongBreak(
        const RawMesh&        sourceMesh,
        const FractureParams& params)
    {
        RawMesh copy = sourceMesh;
        copy.RecomputeBounds();
        if (!copy.bounds.IsValid()) {
            return {};
        }

        FastRng rng(params.seed);
        const Vec3 center = copy.bounds.Center();
        const Vec3 extents = copy.bounds.HalfExtents();
        const Vec3 hitPos = params.hitPointLocal.IsFinite()
                                ? Lerp(center, params.hitPointLocal, 0.55f)
                                : center;

        SliceOptions opts{};
        opts.generateCaps = true;
        opts.capUVScale = params.capUVScale;

        std::vector<RawMesh> pool;
        pool.push_back(std::move(copy));

        // 1. Cut along dominant horizontal axis (snaps table tops / benches into halves)
        Vec3 longHoriz = (extents.x >= extents.y) ? Vec3{ 1.0f, 0.0f, 0.0f } : Vec3{ 0.0f, 1.0f, 0.0f };
        Vec3 shortHoriz = (extents.x >= extents.y) ? Vec3{ 0.0f, 1.0f, 0.0f } : Vec3{ 1.0f, 0.0f, 0.0f };

        {
            const Plane p1 = Plane::FromPointNormal(
                hitPos,
                RandomJitteredNormal(longHoriz, params.cutJitter + 0.06f, rng));
            IterativeCutPool(pool, p1, opts);
        }

        // 2. Shear legs / underside from tabletop if tall enough
        if (extents.z > 8.0f) {
            const float shelfZ = center.z + rng.NextRange(-0.15f, 0.25f) * extents.z;
            const Plane p2 = Plane::FromPointNormal(
                { center.x, center.y, shelfZ },
                RandomJitteredNormal({ 0.0f, 0.0f, 1.0f }, params.cutJitter, rng));
            IterativeCutPool(pool, p2, opts);
        }

        // 3. Cross-split planks if shard target needs more pieces
        if (static_cast<int>(pool.size()) < params.shardCount) {
            const Plane p3 = Plane::FromPointNormal(
                hitPos + shortHoriz * rng.NextRange(-extents.Length() * 0.1f, extents.Length() * 0.1f),
                RandomJitteredNormal(shortHoriz, params.cutJitter, rng));
            IterativeCutPool(pool, p3, opts);
        }

        std::vector<PlannedShard> out;
        for (auto& piece : pool) {
            if (piece.IsEmpty()) {
                continue;
            }
            out.push_back(FinalizeShard(std::move(piece), ShardRole::Debris, params, hitPos, rng));
            if (static_cast<int>(out.size()) >= params.maxShardsPerBreak) {
                break;
            }
        }
        return out;
    }

    PlannedShard FracturePlanner::PlanWhole(const RawMesh& sourceMesh, const FractureParams& params)
    {
        FastRng      rng(params.seed ^ 0xFA11ull);
        PlannedShard whole = FinalizeShard(RawMesh(sourceMesh), ShardRole::Whole, params, {}, rng);
        whole.linearVelocityLocal = {};
        whole.angularVelocityLocal = { rng.NextRange(-0.6f, 0.6f), rng.NextRange(-0.6f, 0.6f), rng.NextRange(-0.4f, 0.4f) };
        return whole;
    }

    PlannedShard FracturePlanner::FinalizeShard(
        RawMesh               mesh,
        ShardRole             role,
        const FractureParams& params,
        const Vec3&           impulseOriginLocal,
        FastRng&              rng)
    {
        PlannedShard shard{};
        shard.role = role;
        shard.localOffset = PlaneSlicer::RebaseToCentroid(mesh);
        if (role == ShardRole::Debris || role == ShardRole::Log || role == ShardRole::Whole) {
            shard.localOffset += AlignToPrincipalAxes(mesh, shard.localRotation);
        }
        mesh.RecomputeBounds();
        shard.boxHalfExtents = ClampSafeHalfExtents(mesh.bounds);
        if (role == ShardRole::Trunk && params.kind == DestructibleKind::Tree) {
            // The crown's bounds made a huge box and the trunk floated on it. Fit the box to the trunk only:
            // the bark around the vertical axis of the lowest part; the crown mesh just sinks into the ground.
            const float h = mesh.bounds.max.z - mesh.bounds.min.z;
            const float baseTop = mesh.bounds.min.z + h * 0.15f;
            Vec3  axis{};
            int   n = 0;
            for (const auto& sm : mesh.submeshes) {
                if (sm.isFoliage || sm.alphaTest) continue;
                for (const auto& v : sm.vertices) {
                    if (v.pos.z <= baseTop) { axis.x += v.pos.x; axis.y += v.pos.y; ++n; }
                }
            }
            if (n >= 6 && h > 40.0f) {
                axis.x /= static_cast<float>(n);
                axis.y /= static_cast<float>(n);
                std::vector<float> radii;
                for (const auto& sm : mesh.submeshes) {
                    if (sm.isFoliage || sm.alphaTest) continue;
                    for (const auto& v : sm.vertices) {
                        if (v.pos.z <= baseTop) {
                            radii.push_back(std::hypot(v.pos.x - axis.x, v.pos.y - axis.y));
                        }
                    }
                }
                std::sort(radii.begin(), radii.end());
                const float r = std::clamp(radii[radii.size() * 3 / 4], 4.0f, 120.0f);
                // Body centre on the trunk axis, half way up
                const Vec3 c{ axis.x, axis.y, (mesh.bounds.min.z + mesh.bounds.max.z) * 0.5f };
                for (auto& sm : mesh.submeshes) {
                    for (auto& v : sm.vertices) {
                        v.pos = v.pos - c;
                    }
                }
                mesh.RecomputeBounds();
                shard.localOffset += c;
                shard.boxHalfExtents = { r, r, std::max(h * 0.5f, r) };
            }
        }
        shard.massKg = ComputeMassKg(shard.boxHalfExtents, params.kind, role, params.massScale);

        if (role != ShardRole::Stump && role != ShardRole::CoreChunk) {
            Vec3 away = shard.localOffset - impulseOriginLocal;
            if (away.LengthSq() < 1e-4f) {
                away = { rng.NextRange(-1.0f, 1.0f), rng.NextRange(-1.0f, 1.0f), 0.5f };
            }
            away = away.Normalized();

            const Vec3 hitDir = params.hitDirLocal.Normalized({ 1.0f, 0.0f, 0.0f });
            const float imp = std::clamp(params.impulseScale, 0.1f, 6.0f);
            // Output in Skyrim game units/s (HavokBridge converts to Havok meters/s)
            const float burst = (role == ShardRole::Trunk || role == ShardRole::Log)
                                    ? (95.0f * imp)
                                    : (rng.NextRange(130.0f, 290.0f) * imp);

            shard.linearVelocityLocal = (away * 0.65f + hitDir * 0.55f + Vec3{ 0.0f, 0.0f, 0.45f }) * burst;
            shard.angularVelocityLocal = {
                rng.NextRange(-2.5f, 2.5f) * imp,
                rng.NextRange(-2.5f, 2.5f) * imp,
                rng.NextRange(-2.0f, 2.0f) * imp
            };
        }

        shard.mesh = std::move(mesh);
        return shard;
    }
}
