#include "Physics/HavokBridge.h"

#include "Engine/Addresses.h"
#include "Geometry/FloorGuard.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace Fluggegecheimen::Physics
{
    namespace
    {
        RE::hkpBoxShape* CreateBoxShape(const RE::hkVector4& halfExtents, float convexRadius)
        {
            auto* router = RE::hkMemoryRouter::GetInstancePtr();
            if (!router || !router->Heap) {
                spdlog::warn("HavokBridge: hkMemoryRouter Heap unavailable.");
                return nullptr;
            }
            void* raw = router->Heap->BlockAlloc(0x40);
            if (!raw) {
                return nullptr;
            }
            std::memset(raw, 0, 0x40);

            using CtorBoxShapeFn = RE::hkpBoxShape* (*)(void*, const RE::hkVector4&, float);
            static REL::Relocation<CtorBoxShapeFn> ctor{ Addr::hkpBoxShape_ctor };
            auto* shape = ctor(raw, halfExtents, convexRadius);
            if (shape) {
                // Ctor sets 0xFFFF in memSizeAndFlags; stamp 0x40 so Havok Heap::BlockFree releases it cleanly.
                shape->memSizeAndFlags = 0x40;
            }
            return shape;
        }

        void ClearRefCollisionVisitor(RE::NiAVObject* obj)
        {
            if (!obj) {
                return;
            }
            if (obj->collisionObject) {
                if (auto* bhkCol = obj->collisionObject->AsBhkNiCollisionObject()) {
                    if (bhkCol->body) {
                        bhkCol->body->RemoveFromCurrentWorld();
                    }
                }
            }
            if (auto* node = obj->AsNode()) {
                for (auto& child : node->GetChildren()) {
                    if (child) {
                        ClearRefCollisionVisitor(child.get());
                    }
                }
            }
        }
    }

    RE::hkQuaternion HavokBridge::NiMatrixToHkQuat(const RE::NiMatrix3& mat)
    {
        const float m00 = mat.entry[0][0], m01 = mat.entry[0][1], m02 = mat.entry[0][2];
        const float m10 = mat.entry[1][0], m11 = mat.entry[1][1], m12 = mat.entry[1][2];
        const float m20 = mat.entry[2][0], m21 = mat.entry[2][1], m22 = mat.entry[2][2];

        float qw, qx, qy, qz;
        const float trace = m00 + m11 + m22;
        if (trace > 0.0f) {
            const float s = std::sqrt(trace + 1.0f) * 2.0f;
            qw = 0.25f * s;
            qx = (m21 - m12) / s;
            qy = (m02 - m20) / s;
            qz = (m10 - m01) / s;
        } else if (m00 > m11 && m00 > m22) {
            const float s = std::sqrt(std::max(1.0f + m00 - m11 - m22, 1e-6f)) * 2.0f;
            qw = (m21 - m12) / s;
            qx = 0.25f * s;
            qy = (m01 + m10) / s;
            qz = (m02 + m20) / s;
        } else if (m11 > m22) {
            const float s = std::sqrt(std::max(1.0f + m11 - m00 - m22, 1e-6f)) * 2.0f;
            qw = (m02 - m20) / s;
            qx = (m01 + m10) / s;
            qy = 0.25f * s;
            qz = (m12 + m21) / s;
        } else {
            const float s = std::sqrt(std::max(1.0f + m22 - m00 - m11, 1e-6f)) * 2.0f;
            qw = (m10 - m01) / s;
            qx = (m02 + m20) / s;
            qy = (m12 + m21) / s;
            qz = 0.25f * s;
        }

        const float inv = 1.0f / std::max(std::sqrt(qx * qx + qy * qy + qz * qz + qw * qw), 1e-6f);
        RE::hkQuaternion out{};
        out.vec = RE::hkVector4(qx * inv, qy * inv, qz * inv, qw * inv);
        return out;
    }

    RE::NiMatrix3 HavokBridge::HkQuatToNiMatrix(const RE::hkQuaternion& quat)
    {
        alignas(16) float v[4]{};
        _mm_store_ps(v, quat.vec.quad);
        const float x = v[0], y = v[1], z = v[2], w = v[3];

        const float xx = x * x, yy = y * y, zz = z * z;
        const float xy = x * y, xz = x * z, yz = y * z;
        const float wx = w * x, wy = w * y, wz = w * z;

        RE::NiMatrix3 mat{};
        mat.entry[0][0] = 1.0f - 2.0f * (yy + zz);
        mat.entry[0][1] = 2.0f * (xy - wz);
        mat.entry[0][2] = 2.0f * (xz + wy);

        mat.entry[1][0] = 2.0f * (xy + wz);
        mat.entry[1][1] = 1.0f - 2.0f * (xx + zz);
        mat.entry[1][2] = 2.0f * (yz - wx);

        mat.entry[2][0] = 2.0f * (xz - wy);
        mat.entry[2][1] = 2.0f * (yz + wx);
        mat.entry[2][2] = 1.0f - 2.0f * (xx + yy);
        return mat;
    }

    RE::hkpRigidBody* HavokBridge::CreateBoxRigidBody(const BodySpawnDesc& desc)
    {
        auto* router = RE::hkMemoryRouter::GetInstancePtr();
        if (!router || !router->Heap) {
            return nullptr;
        }

        const float      worldScale = RE::bhkWorld::GetWorldScale();
        const Geom::Vec3 collider = ColliderHalfExtents(desc);
        const float hx = collider.x * worldScale;
        const float hy = collider.y * worldScale;
        const float hz = collider.z * worldScale;
        const float minDim = std::min({ hx, hy, hz });
        const float convexRadius = std::clamp(minDim * 0.25f, 0.005f, 0.05f);

        RE::hkVector4 halfExtentsHk(hx, hy, hz, 0.0f);
        RE::hkpBoxShape* boxShape = CreateBoxShape(halfExtentsHk, convexRadius);
        if (!boxShape) {
            return nullptr;
        }

        HkpRigidBodyCinfo cinfo{};
        std::memset(&cinfo, 0, sizeof(cinfo));
        using CtorCinfoFn = void (*)(HkpRigidBodyCinfo*);
        static REL::Relocation<CtorCinfoFn> ctorCinfo{ Addr::hkpRigidBodyCinfo_ctor };
        ctorCinfo(&cinfo);

        cinfo.shape = boxShape;
        cinfo.collisionFilterInfo = (static_cast<std::uint32_t>(desc.systemGroup) << 16) |
                                    (desc.collisionLayer & 0x7Fu);
        cinfo.position = RE::hkVector4(
            desc.worldPosSkyrim.x * worldScale,
            desc.worldPosSkyrim.y * worldScale,
            desc.worldPosSkyrim.z * worldScale,
            0.0f);
        cinfo.rotation = NiMatrixToHkQuat(desc.worldRotSkyrim);
        cinfo.friction = std::clamp(desc.friction, 0.05f, 1.5f);
        cinfo.restitution = std::clamp(desc.restitution, 0.0f, 0.95f);

        if (desc.isStatic) {
            cinfo.motionType = 5;  // hkpMotion::MotionType::kFixed
            cinfo.mass = 0.0f;
            cinfo.qualityType = 1;  // kFixed
            cinfo.linearDamping = 0.0f;
            cinfo.angularDamping = 0.0f;
        } else {
            const float mass = std::clamp(desc.massKg, 1.0f, 800.0f);
            const float dx = 2.0f * hx;
            const float dy = 2.0f * hy;
            const float dz = 2.0f * hz;
            const float ix = std::max((mass / 12.0f) * (dy * dy + dz * dz), 0.01f);
            const float iy = std::max((mass / 12.0f) * (dx * dx + dz * dz), 0.01f);
            const float iz = std::max((mass / 12.0f) * (dx * dx + dy * dy), 0.01f);

            cinfo.motionType = 3;  // hkpMotion::MotionType::kBoxInertia
            cinfo.mass = mass;
            // MOVING: checked continuously against fixed surfaces. Left to itself Havok picks DEBRIS, which may skip
            // through a thin floor between two physics steps. A rock flake starts inside its rock: checked continuously
            // it was shot out of it.
            cinfo.qualityType = desc.continuous ? 4 : -1;
            cinfo.inertiaTensor.col0 = RE::hkVector4(ix, 0.0f, 0.0f, 0.0f);
            cinfo.inertiaTensor.col1 = RE::hkVector4(0.0f, iy, 0.0f, 0.0f);
            cinfo.inertiaTensor.col2 = RE::hkVector4(0.0f, 0.0f, iz, 0.0f);
            cinfo.linearDamping = 0.08f;
            cinfo.angularDamping = 0.14f;
            cinfo.maxLinearVelocity = 45.0f;
            cinfo.maxAngularVelocity = 18.0f;
            cinfo.linearVelocity = RE::hkVector4(
                desc.linearVelocitySkyrim.x * worldScale,
                desc.linearVelocitySkyrim.y * worldScale,
                desc.linearVelocitySkyrim.z * worldScale,
                0.0f);
            cinfo.angularVelocity = RE::hkVector4(
                desc.angularVelocityRad.x,
                desc.angularVelocityRad.y,
                desc.angularVelocityRad.z,
                0.0f);
        }

        void* rbMem = router->Heap->BlockAlloc(0x2D0);
        if (!rbMem) {
            boxShape->RemoveReference();
            return nullptr;
        }
        std::memset(rbMem, 0, 0x2D0);
        *reinterpret_cast<std::uint16_t*>(static_cast<std::uint8_t*>(rbMem) + 8) = 0x2D0;

        using CtorRigidBodyFn = RE::hkpRigidBody* (*)(void*, const HkpRigidBodyCinfo*);
        static REL::Relocation<CtorRigidBodyFn> ctorRb{ Addr::hkpRigidBody_ctor };
        RE::hkpRigidBody* rb = ctorRb(rbMem, &cinfo);

        // hkpRigidBody took ownership reference to boxShape
        boxShape->RemoveReference();
        return rb;
    }

    Geom::Vec3 HavokBridge::ColliderHalfExtents(const BodySpawnDesc& desc)
    {
        const float worldScale = RE::bhkWorld::GetWorldScale();
        // Slightly shrink dynamic box colliders so sibling shards don't overlap and explode on spawn
        const float heScale = desc.isStatic ? 1.0f : desc.fullSize ? 0.95f : 0.76f;
        const float minHalf = (desc.isStatic ? 0.04f : 0.035f) / worldScale;
        return { std::max(desc.halfExtentsSkyrim.x * heScale, minHalf),
                 std::max(desc.halfExtentsSkyrim.y * heScale, minHalf),
                 std::max(desc.halfExtentsSkyrim.z * heScale, minHalf) };
    }

    bool HavokBridge::CastSolid(RE::bhkWorld* bhkWorld, const Geom::Vec3& from, const Geom::Vec3& to, std::uint32_t pieceLayer,
                                RE::FormID ignoreRef, SolidHit& outHit)
    {
        auto*       hkWorld = bhkWorld ? bhkWorld->GetWorld1() : nullptr;
        const float length = (to - from).Length();
        if (!hkWorld || !from.IsFinite() || !to.IsFinite() || length < 1e-3f) {
            return false;
        }
        const float           scale = RE::bhkWorld::GetWorldScale();
        const Geom::Vec3      dir = (to - from) / length;
        Geom::Vec3            start = from;
        const auto*           filter = RE::bhkCollisionFilter::GetSingleton();
        const std::uint64_t   stoppedBy = filter && pieceLayer < 64 ? filter->layerBitfields[pieceLayer] : ~0ull;
        RE::BSReadLockGuard   lock(bhkWorld->worldLock);
        // Each turn passes one loose object, so the limit must be higher than a crowded pile
        constexpr int kMaxPassed = 16;
        for (int i = 0; i < kMaxPassed; ++i) {
            RE::hkpWorldRayCastInput input{};
            input.from = RE::hkVector4(start.x * scale, start.y * scale, start.z * scale, 0.0f);
            input.to = RE::hkVector4(to.x * scale, to.y * scale, to.z * scale, 0.0f);
            input.enableShapeCollectionFilter = true;
            input.filterInfo.SetCollisionLayer(RE::COL_LAYER::kClutter);
            RE::hkpWorldRayCastOutput output{};
            hkWorld->CastRay(input, output);
            if (!output.HasHit() || !output.rootCollidable) {
                return false;
            }
            const Geom::Vec3 point = Geom::Lerp(start, to, std::clamp(output.hitFraction, 0.0f, 1.0f));
            const auto       layer = output.rootCollidable->GetCollisionLayer();
            // 1 = hkpWorldObject::BroadPhaseType entity; triggers and other phantoms are no rigid bodies
            const auto*      body = output.rootCollidable->broadPhaseHandle.type == 1 ? output.rootCollidable->GetOwner<RE::hkpRigidBody>() : nullptr;
            const bool       fixed = layer == RE::COL_LAYER::kStatic || layer == RE::COL_LAYER::kTerrain || layer == RE::COL_LAYER::kGround ||
                               (body && body->motion.type == RE::hkpMotion::MotionType::kFixed);
            const bool       solid = fixed && Geom::LayerStops(stoppedBy, static_cast<std::uint32_t>(layer));
            // Pieces start inside the object they come from: a chipped rock keeps its collision
            // (no userData: one of our own pieces)
            const auto*      hitRef = solid && body && body->userData ? RE::TESHavokUtilities::FindCollidableRef(*output.rootCollidable) : nullptr;
            const RE::FormID hitID = hitRef ? hitRef->GetFormID() : 0;
            if (solid && (hitID == 0 || hitID != ignoreRef)) {
                alignas(16) float n[4]{};
                _mm_store_ps(n, output.normal.quad);
                outHit.point = point;
                outHit.normal = { n[0], n[1], n[2] };
                outHit.layer = static_cast<int>(layer);
                outHit.refFormID = hitID;
                return true;
            }
            start = point + dir * 1.0f;
            if ((to - start).Dot(dir) <= 0.0f) {
                return false;
            }
        }
        return false;
    }

    float HavokBridge::LiftOutOfFloor(RE::bhkWorld* bhkWorld, BodySpawnDesc& desc, float searchTopZ, RE::FormID ignoreRef, SolidHit& outHit)
    {
        const auto&      r = desc.worldRotSkyrim.entry;
        const float      reach = Geom::BoxReachDown({ r[2][0], r[2][1], r[2][2] }, ColliderHalfExtents(desc));
        const Geom::Vec3 pos = desc.worldPosSkyrim;
        const float      bottomZ = pos.z - reach - 0.5f;
        if (bottomZ >= searchTopZ) {
            return 0.0f;  // all of it is well above the floor
        }
        if (!CastSolid(bhkWorld, { pos.x, pos.y, searchTopZ }, { pos.x, pos.y, bottomZ }, desc.collisionLayer, ignoreRef, outHit) ||
            std::abs(outHit.normal.z) < 0.5f) {
            return 0.0f;  // nothing there, or a wall
        }
        const float lift = Geom::FloorLift(pos.z, reach, outHit.point.z);
        desc.worldPosSkyrim.z += lift;
        return lift;
    }

    Geom::Vec3 HavokBridge::GetBodyPosition(RE::bhkWorld* bhkWorld, const RE::hkpRigidBody* rb)
    {
        alignas(16) float pos[4]{};
        if (bhkWorld) {
            RE::BSReadLockGuard lock(bhkWorld->worldLock);
            _mm_store_ps(pos, rb->motion.motionState.transform.translation.quad);
        } else {
            _mm_store_ps(pos, rb->motion.motionState.transform.translation.quad);
        }
        const float inv = RE::bhkWorld::GetWorldScaleInverse();
        return { pos[0] * inv, pos[1] * inv, pos[2] * inv };
    }

    bool HavokBridge::MoveBody(RE::bhkWorld* bhkWorld, RE::hkpRigidBody* rb, const Geom::Vec3& posSkyrim)
    {
        if (!bhkWorld || !rb || !posSkyrim.IsFinite()) {
            return false;
        }
        // Out of the world, moved, and back in: the broadphase then starts from the new place
        rb->AddReference();
        if (!RemoveRigidBodyFromWorld(bhkWorld, rb)) {
            rb->RemoveReference();
            return false;
        }
        const float   scale = RE::bhkWorld::GetWorldScale();
        auto&         state = rb->motion.motionState;
        auto&         swept = state.sweptTransform;
        RE::hkVector4 pos(posSkyrim.x * scale, posSkyrim.y * scale, posSkyrim.z * scale, 0.0f);
        alignas(16) float oldCenter[4]{};
        _mm_store_ps(oldCenter, swept.centerOfMass0.quad);
        state.transform.translation = pos;
        // A box's centre of mass is its origin. W of centerOfMass0 is Havok's time stamp, so it stays.
        swept.centerOfMass0 = RE::hkVector4(posSkyrim.x * scale, posSkyrim.y * scale, posSkyrim.z * scale, oldCenter[3]);
        swept.centerOfMass1 = pos;
        swept.rotation0 = swept.rotation1;
        state.deltaAngle = RE::hkVector4(0.0f, 0.0f, 0.0f, 0.0f);
        rb->motion.linearVelocity = RE::hkVector4(0.0f, 0.0f, 0.0f, 0.0f);
        rb->motion.angularVelocity = RE::hkVector4(0.0f, 0.0f, 0.0f, 0.0f);
        const bool added = AddRigidBodyToWorld(bhkWorld, rb);
        rb->RemoveReference();
        return added;
    }

    std::uint32_t HavokBridge::DebrisLayer()
    {
        static std::uint32_t s_layer = 0;
        if (s_layer == 0) {
            const auto* filter = RE::bhkCollisionFilter::GetSingleton();
            if (!filter) {
                return static_cast<std::uint32_t>(RE::COL_LAYER::kClutter);
            }
            const std::uint64_t floors = (1ull << static_cast<int>(RE::COL_LAYER::kStatic)) | (1ull << static_cast<int>(RE::COL_LAYER::kTerrain)) |
                                         (1ull << static_cast<int>(RE::COL_LAYER::kGround));
            s_layer = static_cast<std::uint32_t>(RE::COL_LAYER::kClutter);  // always lands, but the player bumps into it
            for (const auto layer : { RE::COL_LAYER::kDebrisSmall, RE::COL_LAYER::kDebrisLarge }) {
                const auto bits = filter->layerBitfields[static_cast<int>(layer)];
                spdlog::info("HavokBridge: collision layer {} meets 0x{:016X}.", static_cast<int>(layer), bits);
                if ((bits & floors) == floors) {
                    s_layer = static_cast<std::uint32_t>(layer);
                    break;
                }
            }
            spdlog::info("HavokBridge: pieces use collision layer {}.", s_layer);
        }
        return s_layer;
    }

    bool HavokBridge::AddRigidBodyToWorld(RE::bhkWorld* bhkWorld, RE::hkpRigidBody* rb)
    {
        if (!bhkWorld || !rb) {
            return false;
        }
        auto* hkWorld = bhkWorld->GetWorld1();
        if (!hkWorld) {
            return false;
        }
        RE::BSWriteLockGuard locker(bhkWorld->worldLock);
        using AddEntityFn = RE::hkpEntity* (*)(RE::hkpWorld*, RE::hkpEntity*, std::uint32_t);
        static REL::Relocation<AddEntityFn> addEntity{ Addr::hkpWorld_addEntity };
        const bool isFixed = (rb->motion.type == RE::hkpMotion::MotionType::kFixed);
        // HK_ENTITY_ACTIVATION_DO_NOT_ACTIVATE = 0, DO_ACTIVATE = 1
        addEntity(hkWorld, rb, isFixed ? 0u : 1u);
        if (!isFixed) {
            using ActivateFn = void (*)(RE::hkpEntity*);
            static REL::Relocation<ActivateFn> activateEntity{ Addr::hkpEntity_activate };
            activateEntity(rb);
        }
        return true;
    }

    bool HavokBridge::RemoveRigidBodyFromWorld(RE::bhkWorld* bhkWorld, RE::hkpRigidBody* rb)
    {
        if (!bhkWorld || !rb) {
            return false;
        }
        if (!rb->world) {
            return true;
        }
        auto* hkWorld = bhkWorld->GetWorld1();
        if (!hkWorld) {
            return false;
        }
        RE::BSWriteLockGuard locker(bhkWorld->worldLock);
        // Called directly: it returns hkBool through a hidden pointer (second argument), which CommonLibSSE-NG's
        // own RemoveEntity(entity) wrapper leaves out, so the engine would get the arguments shifted by one.
        using RemoveEntityFn = bool* (*)(RE::hkpWorld*, bool*, RE::hkpEntity*);
        static REL::Relocation<RemoveEntityFn> removeEntity{ Addr::hkpWorld_removeEntity };
        bool removed = false;
        removeEntity(hkWorld, &removed, rb);
        if (!removed) {
            spdlog::debug(
                "HavokBridge::RemoveRigidBodyFromWorld deferred by Havok critical lock (rb=0x{:X}, world=0x{:X}).",
                reinterpret_cast<std::uintptr_t>(rb),
                reinterpret_cast<std::uintptr_t>(hkWorld));
        }
        return removed;
    }

    void HavokBridge::Activate(RE::bhkWorld* bhkWorld, RE::hkpRigidBody* rb)
    {
        if (!bhkWorld || !rb || !rb->world || rb->motion.type == RE::hkpMotion::MotionType::kFixed) {
            return;
        }
        RE::BSWriteLockGuard locker(bhkWorld->worldLock);
        using ActivateFn = void (*)(RE::hkpEntity*);
        static REL::Relocation<ActivateFn> activateEntity{ Addr::hkpEntity_activate };
        activateEntity(rb);
    }

    bool HavokBridge::ClearSystemGroup(RE::bhkWorld* bhkWorld, RE::hkpRigidBody* rb)
    {
        if (!rb) {
            return true;
        }
        auto& filter = rb->collidable.broadPhaseHandle.collisionFilterInfo;
        if (!rb->world || !bhkWorld) {
            filter.SetSystemGroup(0);
            return true;
        }
        // The filter is read when the body enters the broadphase, so take it out and put it back.
        rb->AddReference();
        if (!RemoveRigidBodyFromWorld(bhkWorld, rb)) {
            rb->RemoveReference();
            return false;
        }
        filter.SetSystemGroup(0);
        AddRigidBodyToWorld(bhkWorld, rb);
        rb->RemoveReference();
        return true;
    }

    void HavokBridge::ReleaseRigidBody(RE::hkpRigidBody*& rb)
    {
        if (!rb) {
            return;
        }
        rb->RemoveReference();
        rb = nullptr;
    }

    void HavokBridge::SyncRigidBodyToNode(
        RE::bhkWorld*           bhkWorld,
        const RE::hkpRigidBody* rb,
        RE::NiAVObject*         node)
    {
        if (!rb || !node) {
            return;
        }

        const float worldScaleInv = RE::bhkWorld::GetWorldScaleInverse();
        alignas(16) float pos[4]{};
        alignas(16) float c0[4]{}, c1[4]{}, c2[4]{};
        if (bhkWorld) {
            RE::BSReadLockGuard lock(bhkWorld->worldLock);
            _mm_store_ps(pos, rb->motion.motionState.transform.translation.quad);
            _mm_store_ps(c0, rb->motion.motionState.transform.rotation.col0.quad);
            _mm_store_ps(c1, rb->motion.motionState.transform.rotation.col1.quad);
            _mm_store_ps(c2, rb->motion.motionState.transform.rotation.col2.quad);
        } else {
            _mm_store_ps(pos, rb->motion.motionState.transform.translation.quad);
            _mm_store_ps(c0, rb->motion.motionState.transform.rotation.col0.quad);
            _mm_store_ps(c1, rb->motion.motionState.transform.rotation.col1.quad);
            _mm_store_ps(c2, rb->motion.motionState.transform.rotation.col2.quad);
        }

        const RE::NiPoint3 worldPos{
            pos[0] * worldScaleInv,
            pos[1] * worldScaleInv,
            pos[2] * worldScaleInv
        };
        if (!std::isfinite(worldPos.x) || !std::isfinite(worldPos.y) || !std::isfinite(worldPos.z)) {
            return;
        }

        RE::NiMatrix3 rot{};
        rot.entry[0][0] = c0[0]; rot.entry[0][1] = c1[0]; rot.entry[0][2] = c2[0];
        rot.entry[1][0] = c0[1]; rot.entry[1][1] = c1[1]; rot.entry[1][2] = c2[1];
        rot.entry[2][0] = c0[2]; rot.entry[2][1] = c1[2]; rot.entry[2][2] = c2[2];

        // Shard node is attached directly under cell3D/worldRoot (identity parent world transform),
        // or compute local relative to parent world transform for exact placement!
        if (auto* parent = node->parent) {
            const RE::NiTransform invParent = parent->world.Invert();
            node->local.translate = invParent * worldPos;
            node->local.rotate = invParent.rotate * rot;
            node->local.scale = 1.0f;
        } else {
            node->local.translate = worldPos;
            node->local.rotate = rot;
            node->local.scale = 1.0f;
        }

        RE::NiUpdateData updateData{ 0.0f, RE::NiUpdateData::Flag::kDirty };
        node->Update(updateData);
        node->UpdateWorldBound();
    }

    void HavokBridge::ApplyImpulse(RE::hkpRigidBody* rb, const Geom::Vec3& impulseWorld)
    {
        if (!rb || rb->motion.type == RE::hkpMotion::MotionType::kFixed) {
            return;
        }
        const float scale = RE::bhkWorld::GetWorldScale();
        RE::hkVector4 imp(impulseWorld.x * scale, impulseWorld.y * scale, impulseWorld.z * scale, 0.0f);
        rb->ApplyLinearImpulse(imp);
    }

    bool HavokBridge::GetCollisionBox(RE::TESObjectREFR* ref, Geom::Vec3& lo, Geom::Vec3& hi)
    {
        auto* obj3D = ref ? ref->Get3D() : nullptr;
        if (!obj3D) {
            return false;
        }
        const float scale = RE::bhkWorld::GetWorldScale();
        lo = { 1e30f, 1e30f, 1e30f };
        hi = { -1e30f, -1e30f, -1e30f };
        bool found = false;
        // Without the world lock on purpose: this is called while a cell's reference list is locked, and waiting for Havok
        // there could lock up the game. Only the body's own shape and place are read, on the main thread.
        RE::BSVisit::TraverseScenegraphCollision(obj3D, [&](RE::bhkNiCollisionObject* collision) {
            auto*       bhkBody = collision->body ? collision->body->AsBhkRigidBody() : nullptr;
            const auto* body = bhkBody ? static_cast<const RE::hkpRigidBody*>(bhkBody->referencedObject.get()) : nullptr;
            const auto* shape = body ? body->collidable.GetShape() : nullptr;
            if (shape) {
                RE::hkAabb box{};
                shape->GetAabbImpl(body->motion.motionState.transform, 0.0f, box);
                alignas(16) float a[4], b[4];
                _mm_store_ps(a, box.min.quad);
                _mm_store_ps(b, box.max.quad);
                const Geom::Vec3 l{ a[0] / scale, a[1] / scale, a[2] / scale }, h{ b[0] / scale, b[1] / scale, b[2] / scale };
                if (l.IsFinite() && h.IsFinite() && l.x <= h.x && (h - l).Length() < 20000.0f) {
                    lo = { std::min(lo.x, l.x), std::min(lo.y, l.y), std::min(lo.z, l.z) };
                    hi = { std::max(hi.x, h.x), std::max(hi.y, h.y), std::max(hi.z, h.z) };
                    found = true;
                }
            }
            return RE::BSVisit::BSVisitControl::kContinue;
        });
        return found;
    }

    void HavokBridge::RemoveRefCollisionFromWorld(RE::TESObjectREFR* ref)
    {
        if (!ref) {
            return;
        }
        if (auto* obj3D = ref->Get3D()) {
            ClearRefCollisionVisitor(obj3D);
        }
    }
}
