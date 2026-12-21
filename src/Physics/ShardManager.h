#pragma once

#include "Engine/RuntimeMeshBuilder.h"
#include "Geometry/FracturePlanner.h"

#include <chrono>
#include <cstdint>
#include <mutex>
#include <vector>

namespace Fluggegecheimen::Physics
{
    struct ActiveShard
    {
        std::uint64_t               id{ 0 };
        RE::FormID                  sourceRefFormID{ 0 };
        RE::FormID                  cellFormID{ 0 };
        Geom::DestructibleKind      kind{ Geom::DestructibleKind::GenericProp };
        Geom::ShardRole             role{ Geom::ShardRole::Debris };
        int                         recursionDepth{ 0 };
        int                         chipCount{ 0 };
        bool                        persistentStump{ false };
        bool                        visualOnly{ false };  // carved-rock stand-in: hits on it mean the rock
        bool                        logMotionTelemetry{ false };
        bool                        motionTelemetryLogged{ false };
        Geom::Vec3                  spawnPosSkyrim{};

        RE::hkpRigidBody*           rigidBody{ nullptr };
        RE::NiPointer<RE::bhkWorld> bhkWorld;  // the world the body was added to, kept alive until the body is out
        Engine::BuiltShardVisual    visual;
        RE::NiPointer<RE::NiNode>   parentNode;

        Geom::RawMesh               localMesh;  // Kept for recursive shard slicing
        Geom::Vec3                  halfExtents{ 5.0f, 5.0f, 5.0f };
        float                       remainingHealth{ 25.0f };
        float                       maxLifetimeSec{ 45.0f };
        float                       siblingCollideAfterSec{ 0.0f };
        // Floor guard: a piece whose centre passes through a floor or wall is put back (not for sinking boughs)
        bool                        guarded{ false };
        bool                        rescuePending{ false };  // Havok was busy; rescuePos is tried again
        int                         rescueWait{ 0 };
        int                         rescues{ 0 };
        Geom::Vec3                  guardPos{};
        Geom::Vec3                  rescuePos{};
        float                       lastWakeSec{ -1.0f };  // >0: still in a no-collide group until this age
        std::chrono::steady_clock::time_point spawnTime{};
    };

    struct RetiredVisualBatch
    {
        Engine::BuiltShardVisual visual;
        int                      framesRemaining{ 5 };
    };

    // A body Havok would not let go of yet (world locked). Havok queues the removal itself, so this mostly waits
    // for that; asking again at once could queue the same body twice.
    struct PendingBodyRemoval
    {
        RE::hkpRigidBody*           rigidBody{ nullptr };
        RE::NiPointer<RE::bhkWorld> bhkWorld;
        int                         framesWaiting{ 0 };
    };

    class ShardManager
    {
    public:
        static ShardManager& GetSingleton();

        std::uint64_t SpawnShard(ActiveShard shard, int maxActivePoolSize);

        // MainUpdate tick: sync Havok rigid body transforms to scene graph, retire expired non-stump shards
        void TickMainThread(float currentGameDay);

        // Render-thread tick: decrements retire frames and safely drops D3D11 buffers after GPU finishes using them
        void TickRenderThreadRetire();

        // Lookup rigidBody / collidable / NiAVObject back to active shard for recursive breaking!
        bool TryFindShardByRigidBody(const RE::hkpRigidBody* rb, std::uint64_t& outShardId);
        // Stand-in of a carved rock: returns the rock's ref id
        bool IsVisualOnly(std::uint64_t shardId, RE::FormID& outSourceRef) const;
        bool TryFindShardByCollidable(
            const RE::hkpCollidable* collidable,
            std::uint64_t&           outShardId,
            RE::hkpRigidBody*&       outBody);
        bool TryFindShardByNode(const RE::NiAVObject* obj, std::uint64_t& outShardId);
        [[nodiscard]] RE::NiPointer<RE::NiNode> GetShardParent(std::uint64_t shardId) const;
        bool TryCopyShardSnapshot(
            std::uint64_t           shardId,
            Geom::RawMesh&          outMesh,
            Geom::DestructibleKind& outKind,
            Geom::ShardRole&        outRole,
            int&                    outRecursionDepth,
            int&                    outChipCount,
            RE::FormID&             outSourceRefFormID,
            RE::NiTransform&        outWorldTransform);

        bool ApplyShardDamage(
            std::uint64_t shardId,
            float         damage,
            bool&         outShouldSplit);

        void RemoveShard(std::uint64_t shardId);
        void RemoveShardsForSourceRef(RE::FormID sourceRefFormID);
        // The carved rock (static CoreChunk) that stands in for an untouched rock reference
        void RemoveCoreShardsForRef(RE::FormID sourceRefFormID);
        [[nodiscard]] bool HasCoreShardForRef(RE::FormID sourceRefFormID) const;
        void ClearAllShards();

        // Material tags the live shards' meshes refer to (kept when the mesh cache evicts a model)
        void CollectShaderTags(std::vector<std::uint64_t>& out) const;

        [[nodiscard]] std::size_t ActiveCount() const;
        [[nodiscard]] std::size_t StumpCount() const;

    private:
        ShardManager() = default;

        void RetireShardLocked(ActiveShard&& shard);
        void RetryPendingRemovalsLocked();
        static void GuardAgainstFloor(ActiveShard& s);
        // Pieces and whole fallen objects each have their own limit
        void EvictOldestDebrisIfNeededLocked(int maxActivePoolSize, bool whole);

        mutable std::mutex mutex_;
        std::uint64_t nextShardId_{ 1 };
        std::vector<ActiveShard> shards_;
        std::vector<PendingBodyRemoval> pendingRemovals_;
        std::size_t retiredSinceLog_{ 0 };
        std::size_t retiredOtherWorldSinceLog_{ 0 };

        std::mutex retireMutex_;
        std::vector<RetiredVisualBatch> retired_;
    };
}
