#pragma once

#if defined(EXCLUSIVE_SKYRIM_VR)
#    include "Destruction/VRSwingTracker.h"
#endif

#include "Geometry/Math3D.h"

#include <cstdint>
#include <atomic>
#include <mutex>
#include <unordered_map>
#include <vector>

namespace Fluggegecheimen
{
    struct ImpactEvent
    {
        RE::TESObjectREFR* targetRef{ nullptr };
        RE::hkpRigidBody*  targetShardBody{ nullptr };
        Geom::Vec3         hitPointWorld{};
        Geom::Vec3         hitDirWorld{ 1.0f, 0.0f, 0.0f };
        float              damage{ 25.0f };
        bool               isExplosion{ false };
        bool               isPlayerCause{ false };
        bool               isNonLethalSpell{ false };
        const char*        source{ "?" };  // for the log: what produced this impact
    };

    class HitDetector :
        public RE::BSTEventSink<RE::BSAnimationGraphEvent>,
        public RE::BSTEventSink<RE::TESHitEvent>,
        public RE::BSTEventSink<RE::TESSpellCastEvent>
    {
    public:
        static HitDetector& GetSingleton();

        void RegisterSinks();
        void PollMainUpdate(float deltaSeconds);
        void ResetTracking();

        [[nodiscard]] static Geom::Vec3 ComputePlayerAimDir(RE::PlayerCharacter* player) noexcept;
        // Where the player looks from: the headset in VR, a fixed eye height otherwise
        [[nodiscard]] static Geom::Vec3 ComputePlayerEyePos(RE::PlayerCharacter* player) noexcept;
        // Direction from the eyes to what the player is attacking: towards the swung weapon in VR, else the aim direction
        [[nodiscard]] Geom::Vec3 ComputePlayerAttackDir(RE::PlayerCharacter* player) const noexcept;

        bool FindZeroCollisionTargetAlongRay(
            RE::TESObjectREFR* rangeOrigin,
            const Geom::Vec3&  fromWorld,
            const Geom::Vec3&  toWorld,
            float              maxT,
            ImpactEvent&       outImpact,
            float              baseDamage,
            bool               isPlayerCause,
            bool               isExplosion,
            float*             outHitFrac = nullptr,
            bool               includeAllForDiagnostics = false);

        bool CastDownForGround(RE::bhkWorld* world, const Geom::Vec3& fromWorld, const Geom::Vec3& toWorld,
                               Geom::Vec3& outPt, int& outLayer, bool& outHasRef);
        bool CastWorldOrBushRay(
            RE::bhkWorld*     world,
            RE::TESObjectREFR* rangeOrigin,
            const Geom::Vec3&  fromWorld,
            const Geom::Vec3&  toWorld,
            ImpactEvent&       outImpact,
            float              baseDamage,
            bool               isPlayerCause,
            bool               isExplosion,
            bool*              outUsedZeroCollision = nullptr,
            bool               includeAllForDiagnostics = false);

        RE::BSEventNotifyControl ProcessEvent(
            const RE::BSAnimationGraphEvent*                a_event,
            RE::BSTEventSource<RE::BSAnimationGraphEvent>* a_source) override;

        RE::BSEventNotifyControl ProcessEvent(
            const RE::TESHitEvent*                a_event,
            RE::BSTEventSource<RE::TESHitEvent>* a_source) override;

        RE::BSEventNotifyControl ProcessEvent(
            const RE::TESSpellCastEvent*                a_event,
            RE::BSTEventSource<RE::TESSpellCastEvent>* a_source) override;

    private:
        HitDetector() = default;

        void ProcessPendingHits();
        void PerformPlayerMeleeSweep();
        void PerformShoutConeSweep(float forceMagnitude);
        void TrackAndSweepProjectiles(float deltaSeconds);
#if defined(EXCLUSIVE_SKYRIM_VR)
        void PollVRSwings(float deltaSeconds);
        bool SweepVRWeapon(RE::PlayerCharacter* player, RE::bhkWorld* world, const Geom::Vec3& prevGrip, const Geom::Vec3& prevTip,
                           const Geom::Vec3& grip, const Geom::Vec3& tip, const Geom::Vec3& dir, float damage, bool isBash);

        struct VRHand
        {
            VRSwingTracker tracker;
            RE::FormID     equipped{ 0 };
        };
        std::array<VRHand, 2> vrHands_{};  // 0 = right controller, 1 = left
        Geom::Vec3            vrStrikePoint_{};
        std::chrono::steady_clock::time_point vrStrikeTime_{};
#endif
        bool CastSingleWorldRay(
            RE::bhkWorld*   world,
            const Geom::Vec3& fromWorld,
            const Geom::Vec3& toWorld,
            ImpactEvent&      outImpact,
            float             baseDamage,
            bool              isPlayerCause,
            bool              isExplosion,
            float*            outRawHitFrac = nullptr);

        struct TrackedProjectile
        {
            RE::FormID id{ 0 };
            Geom::Vec3 lastPos{};
            Geom::Vec3 lastVel{};
            float      damage{ 25.0f };
            bool       isPlayerCause{ false };
        };

        std::mutex mutex_;
        bool       playerSinkAttached_{ false };
        // Animation events can arrive off the main thread: they only raise these, PollMainUpdate acts on them
        std::atomic<bool> pendingMeleeSweep_{ false };
        std::atomic<bool> pendingProjWindow_{ false };
        std::atomic<bool> pendingShoutSweep_{ false };
        // Hit events can arrive while Havok is locked; breaking things then leaves bodies behind
        struct PendingHit
        {
            RE::ObjectRefHandle target;
            ImpactEvent         impact;  // targetRef is filled in from the handle when it is processed
        };
        std::mutex              pendingHitsMutex_;
        std::vector<PendingHit> pendingHits_;
        float      explosionScanAccumulator_{ 0.0f };
        float      meleeCooldown_{ 0.0f };
        float      activeProjWindowSec_{ 0.0f };
        float      projScanAccumulator_{ 0.0f };
        std::unordered_map<RE::FormID, TrackedProjectile> trackedProjectiles_;
        std::unordered_set<RE::FormID> seenExplosions_;
    };
}
