#include "Physics/ShardManager.h"

#include "Geometry/FloorGuard.h"
#include "Physics/HavokBridge.h"

namespace Fluggegecheimen::Physics
{
    ShardManager& ShardManager::GetSingleton()
    {
        // Never destroyed: at process exit it would release physics worlds and D3D buffers the game already tore down
        static auto* instance = new ShardManager();
        return *instance;
    }

    std::uint64_t ShardManager::SpawnShard(ActiveShard shard, int maxActivePoolSize)
    {
        std::scoped_lock lock(mutex_);
        if (!shard.persistentStump) {
            EvictOldestDebrisIfNeededLocked(std::max(maxActivePoolSize, 8), shard.role == Geom::ShardRole::Whole);
        }
        const std::uint64_t id = nextShardId_++;
        shard.id = id;
        shard.spawnTime = std::chrono::steady_clock::now();
        shards_.push_back(std::move(shard));
        return id;
    }

    void ShardManager::GuardAgainstFloor(ActiveShard& s)
    {
        auto* world = s.bhkWorld.get();
        if (s.rescuePending) {
            // Once Havok has taken the body out on its own, it can go back in at the right place
            if (s.rigidBody->world && ++s.rescueWait % 60 != 0) {
                return;
            }
            if (HavokBridge::MoveBody(world, s.rigidBody, s.rescuePos)) {
                s.rescuePending = false;
                s.guardPos = s.rescuePos;
            }
            return;
        }
        const Geom::Vec3 pos = HavokBridge::GetBodyPosition(world, s.rigidBody);
        if (!pos.IsFinite() || (pos - s.guardPos).LengthSq() < 1.0f) {
            return;  // resting: costs nothing
        }
        SolidHit hit{};
        const auto layer = static_cast<std::uint32_t>(s.rigidBody->collidable.GetCollisionLayer());
        if (!HavokBridge::CastSolid(world, s.guardPos, pos, layer, s.sourceRefFormID, hit)) {
            s.guardPos = pos;
            return;
        }
        constexpr int kMaxRescues = 10;
        if (++s.rescues > kMaxRescues) {
            s.guarded = false;
            spdlog::info("ShardManager: piece {} keeps going through layer {} of ref=0x{:08X}; left alone after {} times.",
                         s.id, hit.layer, hit.refFormID, kMaxRescues);
            return;
        }
        const float clearance = std::clamp(std::min({ s.halfExtents.x, s.halfExtents.y, s.halfExtents.z }), 3.0f, 12.0f);
        s.rescuePos = Geom::BackThroughSurface(s.guardPos, hit.point, hit.normal, clearance);
        static int s_logged = 0;
        if (s.rescues == 1 && s_logged++ < 200) {  // once per piece
            spdlog::info("ShardManager: piece {} went through a surface at ({:.0f},{:.0f},{:.0f}), normal z={:.2f}, layer={}, ref=0x{:08X}; put back.",
                         s.id, hit.point.x, hit.point.y, hit.point.z, hit.normal.z, hit.layer, hit.refFormID);
        }
        if (HavokBridge::MoveBody(world, s.rigidBody, s.rescuePos)) {
            s.guardPos = s.rescuePos;
        } else {
            s.rescuePending = true;
            s.rescueWait = 0;
        }
    }

    void ShardManager::TickMainThread(float)
    {
        std::scoped_lock lock(mutex_);
        RetryPendingRemovalsLocked();
        const auto now = std::chrono::steady_clock::now();
        auto*      player = RE::PlayerCharacter::GetSingleton();
        auto*      playerCell = player ? player->GetParentCell() : nullptr;

        for (std::size_t i = 0; i < shards_.size();) {
            ActiveShard& s = shards_[i];

            // Verify parent cell / scene node is still valid
            auto* cell = s.cellFormID != 0 ? RE::TESForm::LookupByID<RE::TESObjectCELL>(s.cellFormID) : nullptr;
            // The cell the player stands in is never "unloaded", whatever state it reports
            const bool cellUnloaded = (s.cellFormID != 0 && (!cell || (!cell->IsAttached() && cell != playerCell)));

            const float ageSec = std::chrono::duration<float>(now - s.spawnTime).count();
            bool expired = false;
            if (!s.persistentStump && s.maxLifetimeSec > 0.0f && ageSec >= s.maxLifetimeSec) {
                expired = true;
            }

            if (cellUnloaded || expired) {
                RetireShardLocked(std::move(s));
                shards_.erase(shards_.begin() + static_cast<std::ptrdiff_t>(i));
                continue;
            }

            // Keep fresh pieces awake for their first seconds: Havok could put a slow piece to sleep
            // before gravity got it going, and it then hung in the air.
            if (s.rigidBody && !s.persistentStump && ageSec < 4.0f && s.lastWakeSec + 0.25f <= ageSec) {
                s.lastWakeSec = ageSec;
                RE::bhkWorld* liveWorld = (cell && cell->IsAttached()) ? cell->GetbhkWorld() : s.bhkWorld.get();
                HavokBridge::Activate(liveWorld, s.rigidBody);
            }

            if (s.rigidBody && s.siblingCollideAfterSec > 0.0f && ageSec >= s.siblingCollideAfterSec) {
                RE::bhkWorld* liveWorld = (cell && cell->IsAttached()) ? cell->GetbhkWorld() : s.bhkWorld.get();
                if (HavokBridge::ClearSystemGroup(liveWorld, s.rigidBody)) {
                    s.siblingCollideAfterSec = 0.0f;
                }
            }

            if (s.rigidBody && s.guarded) {
                GuardAgainstFloor(s);
            }

            if (s.rigidBody && s.visual.node && !s.persistentStump) {
                RE::bhkWorld* liveWorld = (cell && cell->IsAttached()) ? cell->GetbhkWorld() : s.bhkWorld.get();
                HavokBridge::SyncRigidBodyToNode(liveWorld, s.rigidBody, s.visual.node.get());
                if (s.logMotionTelemetry && !s.motionTelemetryLogged && ageSec >= 0.35f) {
                    s.motionTelemetryLogged = true;
                    const auto& wp = s.visual.node->world.translate;
                    const float dx = wp.x - s.spawnPosSkyrim.x;
                    const float dy = wp.y - s.spawnPosSkyrim.y;
                    const float dz = wp.z - s.spawnPosSkyrim.z;
                    const float moved = std::sqrt(dx * dx + dy * dy + dz * dz);
                    spdlog::info(
                        "ShardManager: physics telemetry shard={} (role={}, spawn=({:.1f},{:.1f},{:.1f}), t+0.35s=({:.1f},{:.1f},{:.1f}), moved={:.2f}u).",
                        s.id,
                        static_cast<int>(s.role),
                        s.spawnPosSkyrim.x, s.spawnPosSkyrim.y, s.spawnPosSkyrim.z,
                        wp.x, wp.y, wp.z,
                        moved);
                }
            }
            ++i;
        }
    }

    void ShardManager::TickRenderThreadRetire()
    {
        std::scoped_lock lock(retireMutex_);
        for (std::size_t i = 0; i < retired_.size();) {
            RetiredVisualBatch& b = retired_[i];
            b.framesRemaining--;
            if (b.framesRemaining <= 0) {
                // Something besides our node may still hold a shape (a light's geometry list keeps a
                // reference for a while after detach). Freeing its buffers then leaves it drawing freed
                // memory, so wait until our node is the only owner.
                bool stillReferenced = false;
                if (b.visual.node) {
                    for (auto& child : b.visual.node->GetChildren()) {
                        if (child && child->GetRefCount() > 1) {
                            stillReferenced = true;
                            break;
                        }
                    }
                }
                if (stillReferenced) {
                    if (b.framesRemaining == -600) {
                        spdlog::warn("ShardManager: retired shard visual still referenced after 600 frames; keeping its buffers.");
                    }
                    ++i;
                    continue;
                }
                // Detach rendererData so ~BSTriShape never frees our manual BSGraphics::TriShape / D3D buffers.
                if (b.visual.node) {
                    for (auto& child : b.visual.node->GetChildren()) {
                        if (child) {
                            if (auto* geom = child->AsGeometry()) {
                                geom->GetGeometryRuntimeData().rendererData = nullptr;
                            }
                        }
                    }
                }
                // D3D11 vertex/index ComPtrs and BSGraphics::TriShape release cleanly here
                for (auto& alloc : b.visual.allocations) {
                    delete alloc.bsTriShape;
                    alloc.bsTriShape = nullptr;
                    alloc.vertexBuffer.Reset();
                    alloc.indexBuffer.Reset();
                }
                b.visual.allocations.clear();
                b.visual.node.reset();
                retired_.erase(retired_.begin() + static_cast<std::ptrdiff_t>(i));
            } else {
                ++i;
            }
        }
    }

    bool ShardManager::TryFindShardByRigidBody(const RE::hkpRigidBody* rb, std::uint64_t& outShardId)
    {
        if (!rb) {
            return false;
        }
        std::scoped_lock lock(mutex_);
        for (const auto& s : shards_) {
            if (s.rigidBody == rb) {
                outShardId = s.id;
                return true;
            }
        }
        return false;
    }

    bool ShardManager::TryFindShardByCollidable(
        const RE::hkpCollidable* collidable,
        std::uint64_t&           outShardId,
        RE::hkpRigidBody*&       outBody)
    {
        outBody = nullptr;
        if (!collidable) {
            return false;
        }
        std::scoped_lock lock(mutex_);
        for (const auto& s : shards_) {
            if (s.rigidBody && &s.rigidBody->collidable == collidable) {
                outShardId = s.id;
                outBody = s.rigidBody;
                return true;
            }
        }
        return false;
    }

    bool ShardManager::TryFindShardByNode(const RE::NiAVObject* obj, std::uint64_t& outShardId)
    {
        if (!obj) {
            return false;
        }
        std::scoped_lock lock(mutex_);
        for (const auto* cur = obj; cur != nullptr; cur = cur->parent) {
            for (const auto& s : shards_) {
                if (s.visual.node && s.visual.node.get() == cur) {
                    outShardId = s.id;
                    return true;
                }
            }
        }
        return false;
    }

    bool ShardManager::TryCopyShardSnapshot(
        std::uint64_t           shardId,
        Geom::RawMesh&          outMesh,
        Geom::DestructibleKind& outKind,
        Geom::ShardRole&        outRole,
        int&                    outRecursionDepth,
        int&                    outChipCount,
        RE::FormID&             outSourceRefFormID,
        RE::NiTransform&        outWorldTransform)
    {
        std::scoped_lock lock(mutex_);
        for (const auto& s : shards_) {
            if (s.id == shardId) {
                outMesh = s.localMesh;
                outKind = s.kind;
                outRole = s.role;
                outRecursionDepth = s.recursionDepth;
                outChipCount = s.chipCount;
                outSourceRefFormID = s.sourceRefFormID;
                if (s.visual.node) {
                    outWorldTransform = s.visual.node->world;
                }
                return true;
            }
        }
        return false;
    }

    RE::NiPointer<RE::NiNode> ShardManager::GetShardParent(std::uint64_t shardId) const
    {
        std::scoped_lock lock(mutex_);
        for (const auto& s : shards_) {
            if (s.id == shardId) {
                return s.parentNode;
            }
        }
        return nullptr;
    }

    bool ShardManager::ApplyShardDamage(std::uint64_t shardId, float damage, bool& outShouldSplit)
    {
        outShouldSplit = false;
        std::scoped_lock lock(mutex_);
        for (auto& s : shards_) {
            if (s.id == shardId) {
                if (s.role == Geom::ShardRole::Stump) {
                    return true;
                }
                s.remainingHealth -= std::max(damage, 1.0f);
                if (s.remainingHealth <= 0.0f) {
                    outShouldSplit = true;
                }
                return true;
            }
        }
        return false;
    }

    bool ShardManager::IsVisualOnly(std::uint64_t shardId, RE::FormID& outSourceRef) const
    {
        std::scoped_lock lock(mutex_);
        for (const auto& s : shards_) {
            if (s.id == shardId) {
                outSourceRef = s.sourceRefFormID;
                return s.visualOnly;
            }
        }
        return false;
    }

    void ShardManager::RemoveShard(std::uint64_t shardId)
    {
        std::scoped_lock lock(mutex_);
        for (std::size_t i = 0; i < shards_.size(); ++i) {
            if (shards_[i].id == shardId) {
                RetireShardLocked(std::move(shards_[i]));
                shards_.erase(shards_.begin() + static_cast<std::ptrdiff_t>(i));
                return;
            }
        }
    }

    void ShardManager::RemoveShardsForSourceRef(RE::FormID sourceRefFormID)
    {
        std::scoped_lock lock(mutex_);
        for (std::size_t i = 0; i < shards_.size();) {
            if (shards_[i].sourceRefFormID == sourceRefFormID) {
                RetireShardLocked(std::move(shards_[i]));
                shards_.erase(shards_.begin() + static_cast<std::ptrdiff_t>(i));
            } else {
                ++i;
            }
        }
    }

    void ShardManager::RemoveCoreShardsForRef(RE::FormID sourceRefFormID)
    {
        std::scoped_lock lock(mutex_);
        for (std::size_t i = 0; i < shards_.size();) {
            if (shards_[i].sourceRefFormID == sourceRefFormID && shards_[i].role == Geom::ShardRole::CoreChunk) {
                RetireShardLocked(std::move(shards_[i]));
                shards_.erase(shards_.begin() + static_cast<std::ptrdiff_t>(i));
                continue;
            }
            ++i;
        }
    }

    bool ShardManager::HasCoreShardForRef(RE::FormID sourceRefFormID) const
    {
        std::scoped_lock lock(mutex_);
        for (const auto& s : shards_) {
            if (s.sourceRefFormID == sourceRefFormID && s.role == Geom::ShardRole::CoreChunk) {
                return true;
            }
        }
        return false;
    }

    void ShardManager::ClearAllShards()
    {
        std::scoped_lock lock(mutex_);
        for (auto& s : shards_) {
            RetireShardLocked(std::move(s));
        }
        shards_.clear();
    }

    void ShardManager::CollectShaderTags(std::vector<std::uint64_t>& out) const
    {
        std::scoped_lock lock(mutex_);
        for (const auto& s : shards_) {
            for (const auto& sm : s.localMesh.submeshes) {
                if (sm.shaderTag != 0) {
                    out.push_back(sm.shaderTag);
                }
                if (sm.alphaPropTag != 0) {
                    out.push_back(sm.alphaPropTag);
                }
            }
        }
    }

    std::size_t ShardManager::ActiveCount() const
    {
        std::scoped_lock lock(mutex_);
        return shards_.size();
    }

    std::size_t ShardManager::StumpCount() const
    {
        std::scoped_lock lock(mutex_);
        std::size_t c = 0;
        for (const auto& s : shards_) {
            if (s.persistentStump) {
                ++c;
            }
        }
        return c;
    }

    void ShardManager::RetryPendingRemovalsLocked()
    {
        if (retiredSinceLog_ > 0) {
            spdlog::info("ShardManager: retired {} pieces ({} from a world the player has left, {} waiting for Havok).",
                         retiredSinceLog_, retiredOtherWorldSinceLog_, pendingRemovals_.size());
            retiredSinceLog_ = 0;
            retiredOtherWorldSinceLog_ = 0;
        }
        std::erase_if(pendingRemovals_, [](PendingBodyRemoval& p) {
            if (p.rigidBody->world && ++p.framesWaiting % 60 != 0) {
                return false;
            }
            if (p.rigidBody->world && !HavokBridge::RemoveRigidBodyFromWorld(p.bhkWorld.get(), p.rigidBody)) {
                return false;
            }
            HavokBridge::ReleaseRigidBody(p.rigidBody);
            return true;
        });
    }

    void ShardManager::RetireShardLocked(ActiveShard&& shard)
    {
        if (shard.rigidBody) {
            // Always the world the body was added to: after leaving an interior the player is already in another one
            ++retiredSinceLog_;
            if (auto* player = RE::PlayerCharacter::GetSingleton()) {
                auto* pcell = player->GetParentCell();
                if (pcell && pcell->GetbhkWorld() != shard.bhkWorld.get()) {
                    ++retiredOtherWorldSinceLog_;
                }
            }
            spdlog::debug("ShardManager: retiring shard {} (cell=0x{:08X}).", shard.id, shard.cellFormID);

            if (!shard.rigidBody->world || HavokBridge::RemoveRigidBodyFromWorld(shard.bhkWorld.get(), shard.rigidBody)) {
                HavokBridge::ReleaseRigidBody(shard.rigidBody);
            } else {
                pendingRemovals_.push_back({ shard.rigidBody, shard.bhkWorld });
                shard.rigidBody = nullptr;
            }
        }

        if (shard.visual.node) {
            // rendererData is detached on the render thread right before the buffers are freed
            // (TickRenderThreadRetire), once nothing else holds the shapes.
            if (shard.parentNode) {
                shard.parentNode->DetachChild(shard.visual.node.get());
            } else if (shard.visual.node->parent) {
                shard.visual.node->parent->DetachChild(shard.visual.node.get());
            }
        }

        RetiredVisualBatch batch{};
        batch.visual = std::move(shard.visual);
        batch.framesRemaining = 5;

        std::scoped_lock rlock(retireMutex_);
        retired_.push_back(std::move(batch));
    }

    void ShardManager::EvictOldestDebrisIfNeededLocked(int maxActivePoolSize, bool whole)
    {
        const auto  counts = [&](const ActiveShard& s) { return !s.persistentStump && (s.role == Geom::ShardRole::Whole) == whole; };
        std::size_t nonStumps = 0;
        for (const auto& s : shards_) {
            if (counts(s)) {
                ++nonStumps;
            }
        }
        while (nonStumps >= static_cast<std::size_t>(maxActivePoolSize)) {
            bool erased = false;
            for (std::size_t i = 0; i < shards_.size(); ++i) {
                if (counts(shards_[i])) {
                    RetireShardLocked(std::move(shards_[i]));
                    shards_.erase(shards_.begin() + static_cast<std::ptrdiff_t>(i));
                    --nonStumps;
                    erased = true;
                    break;
                }
            }
            if (!erased) {
                break;
            }
        }
    }
}
