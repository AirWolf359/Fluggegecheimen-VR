#pragma once

#include "Geometry/Math3D.h"
#include "Geometry/RawMesh.h"

#include <cstdint>
#include <vector>

namespace Fluggegecheimen::Geom
{
    enum class DestructibleKind : std::uint8_t
    {
        None = 0,
        Tree,
        Bush,
        Rock,
        Furniture,
        Container,
        Pottery,
        GenericProp
    };

    enum class ShardRole : std::uint8_t
    {
        Stump = 0,
        Trunk,
        Log,
        Debris,
        CoreChunk,
        Whole  // an unbroken object that lost its support
    };

    struct FractureParams
    {
        DestructibleKind kind{ DestructibleKind::GenericProp };
        Vec3             hitPointLocal{};
        Vec3             hitDirLocal{ 1.0f, 0.0f, 0.0f };
        int              shardCount{ 5 };
        int              maxShardsPerBreak{ 8 };
        int              subBreakShards{ 2 };
        float            cutJitter{ 0.05f };
        float            capUVScale{ 0.025f };
        float            massScale{ 1.0f };
        float            impulseScale{ 1.0f };
        float            trunkToppleForce{ 180.0f };
        bool             leaveTreeStump{ true };
        bool             isFallenTrunk{ false };
        bool             rockChippingMode{ true };
        int              rockChipsPerHit{ 3 };
        float            rockChipSizeRatio{ 0.24f };
        float            rockFullShatterSize{ 65.0f };
        float            rockFlakeSize{ 14.0f };  // ICARUS-style flakes: radius of the chipped patch (units)
        // Plants break along their natural boughs (BranchSplitter) instead of plane cuts
        bool             branchBreak{ true };
        bool             treeBranchesSink{ true };
        int              maxBranchPieces{ 10 };
        float            treeBranchShare{ 0.5f };  // share of a felled tree's boughs that come off its trunk
        int              recursionDepth{ 0 };
        std::uint64_t    seed{ 1 };
    };

    struct PlannedShard
    {
        RawMesh   mesh;
        Vec3      localOffset{};
        Vec3      boxHalfExtents{ 5.0f, 5.0f, 5.0f };
        Vec3      linearVelocityLocal{};
        Vec3      angularVelocityLocal{};
        float     massKg{ 10.0f };
        ShardRole role{ ShardRole::Debris };
        // Piece frame relative to the source object: the mesh is stored along its own principal axes so
        // the collision box fits a long diagonal branch instead of its huge axis-aligned bounds.
        Mat3      localRotation{};
        bool      visualOnly{ false };  // static piece with no collision (the carved rock keeps its original collider)
        bool      sinkThrough{ false }; // falls through the ground (no collision) and is removed after a few seconds
    };

    class FracturePlanner
    {
    public:
        [[nodiscard]] static std::vector<PlannedShard> PlanFracture(
            const RawMesh&        sourceMesh,
            const FractureParams& params);

        // ICARUS-style: small flakes knocked off the surface at the hit point; the rock itself is untouched.
        // Returns only Debris pieces (empty if nothing could be cut).
        // outRemaining (optional): the rock with the chipped patch removed, in the source frame.
        [[nodiscard]] static std::vector<PlannedShard> PlanRockFlakes(
            const RawMesh&        sourceMesh,
            const FractureParams& params,
            RawMesh*              outRemaining = nullptr);


    public:
        // The object in one piece, at rest: it only falls. It turns a little, so that tall things tip over.
        [[nodiscard]] static PlannedShard PlanWhole(const RawMesh& sourceMesh, const FractureParams& params);

        static PlannedShard FinalizeShard(
            RawMesh               mesh,
            ShardRole             role,
            const FractureParams& params,
            const Vec3&           impulseOriginLocal,
            FastRng&              rng);

    private:
        [[nodiscard]] static std::vector<PlannedShard> PlanTreeFelling(
            const RawMesh&        sourceMesh,
            const FractureParams& params);

        [[nodiscard]] static std::vector<PlannedShard> PlanTruncatedOrLogSlice(
            const RawMesh&        sourceMesh,
            const FractureParams& params);

        [[nodiscard]] static std::vector<PlannedShard> PlanRockChipping(
            const RawMesh&        sourceMesh,
            const FractureParams& params);

        [[nodiscard]] static std::vector<PlannedShard> PlanBushShatter(
            const RawMesh&        sourceMesh,
            const FractureParams& params);

        [[nodiscard]] static std::vector<PlannedShard> PlanRadialShatter(
            const RawMesh&        sourceMesh,
            const FractureParams& params);

        [[nodiscard]] static std::vector<PlannedShard> PlanFurnitureOrLongBreak(
            const RawMesh&        sourceMesh,
            const FractureParams& params);

    };
}
