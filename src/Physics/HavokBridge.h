#pragma once

#include "Geometry/Math3D.h"

#include <cstdint>

namespace Fluggegecheimen::Physics
{
    struct alignas(16) HkpRigidBodyCinfo
    {
        std::uint32_t     collisionFilterInfo{ 0 };
        std::uint32_t     pad04{ 0 };
        const RE::hkpShape* shape{ nullptr };
        void*             localFrame{ nullptr };
        std::int8_t       collisionResponse{ 1 };
        std::uint8_t      pad19{ 0 };
        std::uint16_t     contactPointCallbackDelay{ 0xFFFF };
        std::uint32_t     pad1C{ 0 };
        RE::hkVector4     position{};
        RE::hkQuaternion  rotation{};
        RE::hkVector4     linearVelocity{};
        RE::hkVector4     angularVelocity{};
        RE::hkMatrix3     inertiaTensor{};
        RE::hkVector4     centerOfMass{};
        float             mass{ 10.0f };
        float             linearDamping{ 0.04f };
        float             angularDamping{ 0.08f };
        float             timeFactor{ 1.0f };
        float             gravityFactor{ 1.0f };
        float             friction{ 0.65f };
        float             rollingFrictionMultiplier{ 0.0f };
        float             restitution{ 0.22f };
        float             maxLinearVelocity{ 104.4f };
        float             maxAngularVelocity{ 31.57f };
        float             allowedPenetrationDepth{ -1.0f };
        std::uint8_t      motionType{ 3 };
        std::uint8_t      enableDeactivation{ 1 };
        std::int8_t       solverDeactivation{ 2 };
        std::int8_t       qualityType{ -1 };
        std::uint8_t      autoRemoveLevel{ 0 };
        std::uint8_t      responseModifierFlags{ 0 };
        std::int8_t       numShapeKeysInContactPointProperties{ 0 };
        std::uint8_t      forceCollideOntoPpu{ 0 };
        std::uint8_t      padD4[12]{};
    };
    static_assert(sizeof(HkpRigidBodyCinfo) == 0xE0);
    static_assert(offsetof(HkpRigidBodyCinfo, shape) == 0x08);
    static_assert(offsetof(HkpRigidBodyCinfo, position) == 0x20);
    static_assert(offsetof(HkpRigidBodyCinfo, inertiaTensor) == 0x60);
    static_assert(offsetof(HkpRigidBodyCinfo, mass) == 0xA0);
    static_assert(offsetof(HkpRigidBodyCinfo, motionType) == 0xCC);

    struct BodySpawnDesc
    {
        Geom::Vec3   worldPosSkyrim{};
        RE::NiMatrix3 worldRotSkyrim{};
        Geom::Vec3   halfExtentsSkyrim{ 5.0f, 5.0f, 5.0f };
        Geom::Vec3   linearVelocitySkyrim{};
        Geom::Vec3   angularVelocityRad{};
        float        massKg{ 10.0f };
        float        friction{ 0.65f };
        float        restitution{ 0.22f };
        bool         isStatic{ false };
        std::uint32_t collisionLayer{ 4 };  // kClutter by default
        std::uint16_t systemGroup{ 0 };
        bool          fullSize{ false };   // the collider is as big as the object (pieces get a smaller one: they start side by side)
        bool          continuous{ true };  // never skips through a thin floor; false for pieces that start inside something solid
    };

    struct SolidHit
    {
        Geom::Vec3 point{};
        Geom::Vec3 normal{};
        int        layer{ -1 };
        RE::FormID refFormID{ 0 };  // 0: landscape, or none of the game's objects
    };

    class HavokBridge
    {
    public:
        // Half the size of the collision box a piece really gets (smaller than the piece itself)
        static Geom::Vec3        ColliderHalfExtents(const BodySpawnDesc& desc);
        // First floor, wall or other fixed surface between two points that stops pieces on pieceLayer; loose objects,
        // actors and the object ignoreRef are passed
        static bool              CastSolid(RE::bhkWorld* bhkWorld, const Geom::Vec3& from, const Geom::Vec3& to, std::uint32_t pieceLayer,
                                           RE::FormID ignoreRef, SolidHit& outHit);
        // Raises a new piece out of the floor, looking down from searchTopZ. Returns the lift; outHit = that floor.
        static float             LiftOutOfFloor(RE::bhkWorld* bhkWorld, BodySpawnDesc& desc, float searchTopZ, RE::FormID ignoreRef, SolidHit& outHit);
        static Geom::Vec3        GetBodyPosition(RE::bhkWorld* bhkWorld, const RE::hkpRigidBody* rb);
        // Puts a body somewhere else, at rest. False: Havok was busy; the body leaves the world by itself soon, call again then.
        static bool              MoveBody(RE::bhkWorld* bhkWorld, RE::hkpRigidBody* rb, const Geom::Vec3& posSkyrim);
        // The layer for pieces the player walks through: the first debris layer that the game's filter lets land on floors
        static std::uint32_t     DebrisLayer();
        static RE::hkpRigidBody* CreateBoxRigidBody(const BodySpawnDesc& desc);
        static bool              AddRigidBodyToWorld(RE::bhkWorld* bhkWorld, RE::hkpRigidBody* rb);
        static bool              RemoveRigidBodyFromWorld(RE::bhkWorld* bhkWorld, RE::hkpRigidBody* rb);
        static void              ReleaseRigidBody(RE::hkpRigidBody*& rb);
        // Moves a body back to system group 0 (collides with everything). Returns false if Havok was busy.
        // Wakes a body Havok put to sleep (pieces could stop mid-air right after spawning)
        static void              Activate(RE::bhkWorld* bhkWorld, RE::hkpRigidBody* rb);
        static bool              ClearSystemGroup(RE::bhkWorld* bhkWorld, RE::hkpRigidBody* rb);

        static void              SyncRigidBodyToNode(
                                     RE::bhkWorld*           bhkWorld,
                                     const RE::hkpRigidBody* rb,
                                     RE::NiAVObject*         node);
        static void              ApplyImpulse(RE::hkpRigidBody* rb, const Geom::Vec3& impulseWorld);
        // The box around an object's collision, in game units. False if it has none.
        static bool              GetCollisionBox(RE::TESObjectREFR* ref, Geom::Vec3& lo, Geom::Vec3& hi);
        static void              RemoveRefCollisionFromWorld(RE::TESObjectREFR* ref);

        static RE::hkQuaternion  NiMatrixToHkQuat(const RE::NiMatrix3& mat);
        static RE::NiMatrix3     HkQuatToNiMatrix(const RE::hkQuaternion& quat);
    };
}
