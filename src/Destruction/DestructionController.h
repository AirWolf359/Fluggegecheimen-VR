#pragma once

#include "Config/Config.h"
#include "Destruction/BreakQueue.h"
#include "Destruction/HitDetector.h"
#include "Destruction/ObjectClassifier.h"
#include "Geometry/FracturePlanner.h"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <mutex>
#include <unordered_map>
#include <vector>

namespace Fluggegecheimen
{
    struct PendingRefDestruction
    {
        RE::FormID             refFormID{ 0 };
        RE::FormID             cellFormID{ 0 };
        Geom::DestructibleKind kind{ Geom::DestructibleKind::GenericProp };
        Geom::Vec3             hitPointLocal{};
        Geom::Vec3             hitDirLocal{};
        RE::NiTransform        refWorldTransform{};
        float                  impactForceScale{ 1.0f };
        std::uint64_t          seed{ 0 };
        bool                   flakeOnly{ false };       // knock flakes off a rock, leave the rock in place
        bool                   fallWhole{ false };       // its support broke: it falls in one piece
        bool                   mustGo{ false };          // its support broke: if it cannot be cut into pieces, it vanishes
        bool                   rockFullShatter{ false }; // final break of a flaked rock: plain shatter, no core
    };

    struct CrosshairTargetInfo
    {
        bool                   hasTarget{ false };
        bool                   zeroCollisionFallback{ false };
        RE::FormID             refFormID{ 0 };
        std::string            editorId;
        std::string            modelPath;
        std::uint8_t           formType{ 0 };
        Geom::DestructibleKind kind{ Geom::DestructibleKind::None };
        bool                   destructible{ false };
        std::string            reason;
        float                  diagonalExtent{ 0.0f };
        float                  currentHp{ 0.0f };
        float                  maxHp{ 0.0f };
    };

    // A breakable (or blacklisted) object near the player, for the inspector overlay
    struct HighlightMark
    {
        RE::FormID   refFormID{ 0 };
        RE::NiPoint3 pos{};
        float        radius{ 0.0f };
        bool         breakable{ false };
    };

    class DestructionController
    {
    public:
        static DestructionController& GetSingleton();

        void OnDataLoaded();
        void OnPreLoadGame();
        void OnPostLoadGame();

        void ProcessImpact(const ImpactEvent& impact);
        void TickMainUpdate(float deltaSeconds);

        // Enforce persisted destroyed state when loading saves or entering loaded cells
        void ApplyPersistedBrokenInLoadedCells();

        // User-triggered maintenance & diagnostics from Settings UI
        void                 RestoreAllBrokenObjects();
        void                 ClearAllActiveShards();
        ClassificationResult ClassifyReference(RE::TESObjectREFR* ref, ObjectDescriptor* outDesc = nullptr, bool decorationOnBroken = false,
                                               bool lightOnBroken = false) const;
        CrosshairTargetInfo  InspectCrosshairTarget() const;
        CrosshairTargetInfo  InspectRef(RE::TESObjectREFR* ref) const;
        // Inspector highlight: markers over breakable objects in range (refreshed on the main thread)
        void                            SetHighlightEnabled(bool on);
        [[nodiscard]] bool              IsHighlightEnabled() const { return highlightEnabled_.load(); }
        [[nodiscard]] std::vector<HighlightMark> GetHighlightMarks() const;
        void                            SetSelectedRef(RE::FormID id) { selectedRef_.store(id); }
        // Model path of the last breakable object that was hit (for the blacklist button)
        [[nodiscard]] std::string GetLastHitModel() const;

    private:
        DestructionController() = default;

        void CollectSupported(RE::TESObjectREFR* ref, std::vector<RE::TESObjectREFR*>& loose, std::vector<RE::TESObjectREFR*>& statics) const;
        // The intact, breakable post this sign hangs on (nullptr: not a sign, or nothing holds it)
        RE::TESObjectREFR* FindSignPost(RE::TESObjectREFR* sign, const RE::TESObjectREFR* ignore = nullptr) const;
        // The signs hanging on this post
        std::vector<RE::TESObjectREFR*> CollectHangingSigns(RE::TESObjectREFR* post) const;
        // Torches and candles that only this object holds up
        std::vector<RE::TESObjectREFR*> CollectHeldLights(RE::TESObjectREFR* support) const;
        // Fire, smoke and glow that are placed on this object as objects of their own
        std::vector<RE::TESObjectREFR*> CollectFlames(RE::TESObjectREFR* ref) const;
        // Takes an object away without pieces; it comes back like a broken one
        void                       RemoveQuietly(RE::TESObjectREFR* ref);
        void                       RemoveUnbreakable(RE::FormID refFormID);
        void                       RefreshHighlightMarks();
        std::atomic<bool>          highlightEnabled_{ false };
        std::atomic<RE::FormID>    selectedRef_{ 0 };
        bool                       highlightApplied_{ false };
        float                      highlightTimer_{ 0.0f };
        mutable std::mutex         highlightMutex_;
        std::vector<HighlightMark> highlightMarks_;

        mutable std::mutex lastHitMutex_;
        std::string        lastHitModel_;

        ObjectDescriptor BuildDescriptor(RE::TESObjectREFR* ref) const;
        void HandleRefImpact(const ImpactEvent& impact);
        void HandleShardImpact(const ImpactEvent& impact);

        void BeginFractureRef(
            RE::TESObjectREFR*     ref,
            Geom::DestructibleKind kind,
            const Geom::Vec3&      hitPointWorld,
            const Geom::Vec3&      hitDirWorld,
            float                  impactScale,
            bool                   flakeOnly = false,
            bool                   rockFullShatter = false,
            bool                   breakNext = false, bool fallWhole = false);
        // What stood on or hung from a broken object: falls whole, breaks or (protected) stays. Returns 'f', 'b' or 's'.
        char                       LoseSupport(RE::TESObjectREFR* ref, RE::FormID supportID, bool isLight, bool isDecoration, bool fallsWhole);  // ahead of everything already waiting

        // Reads the object's mesh and breaks it, now or when the mesh arrives
        void StartFracture(PendingRefDestruction job);
        void StartQueuedFractures();
        void ForgetPendingJob(RE::FormID refFormID);

        void ExecuteFractureWithMesh(
            const PendingRefDestruction& job,
            const Geom::RawMesh&         mesh);

        void ExecuteAsyncShardSplit(
            std::uint64_t          shardId,
            const Geom::RawMesh&   sourceMesh,
            Geom::DestructibleKind kind,
            Geom::ShardRole        role,
            int                    recursionDepth,
            int                    chipCount,
            RE::FormID             sourceRefFormID,
            const RE::NiTransform& worldTransform,
            const Geom::Vec3&      hitPointWorld,
            const Geom::Vec3&      hitDirWorld,
            float                  impactScale,
            RE::NiNode*            sourceParent);

        std::size_t SpawnPlannedShards(
            ID3D11Device*                        device,
            RE::bhkWorld*                        bhkWorld,
            RE::TESObjectCELL*                   cell,
            RE::NiNode*                          parentNode,
            const RE::NiTransform&               worldTransform,
            std::vector<Geom::PlannedShard>&     planned,
            RE::FormID                           sourceRefFormID,
            Geom::DestructibleKind               kind,
            const Settings&                      settings,
            bool                                 isSubSplit,
            bool                                 wasCoreChunk,
            int                                  recursionDepth,
            int                                  chipCount,
            bool&                                outHasStump);

        void ApplyWobbleVisual(RE::TESObjectREFR* ref, const Geom::Vec3& dirWorld);
        void SpillContainerLoot(RE::TESObjectREFR* ref, const Geom::Vec3& dropCenter);
        void SpawnCategoryLoot(RE::TESObjectREFR* ref, Geom::DestructibleKind kind, Geom::ShardRole role, const Geom::Vec3& posWorld);
        void PlayBreakSoundAndEffects(RE::TESObjectREFR* ref, Geom::DestructibleKind kind, const Geom::Vec3& posWorld);

        struct RefHealthState
        {
            // 0 = not hit yet; the first hit fills in the object's real HP
            float currentHp{ 0.0f };
            float maxHp{ 0.0f };
            std::chrono::steady_clock::time_point lastHit{};
        };

        struct ActiveWobble
        {
            RE::FormID    refFormID{ 0 };
            RE::NiMatrix3 originalRotate{};
            Geom::Vec3    axisLocal{ 1.0f, 0.0f, 0.0f };
            float         elapsed{ 0.0f };
            float         duration{ 0.28f };
            float         amplitudeRad{ 0.035f };
        };

        mutable std::mutex mutex_;
        std::unordered_map<RE::FormID, RefHealthState> healthMap_;
        // Every object that is about to break, from the moment it is queued until its pieces spawn
        std::unordered_map<std::uint64_t, PendingRefDestruction> asyncPendingJobs_;
        BreakQueue<PendingRefDestruction>                        breakQueue_;
        bool                                                     loggedBacklog_{ false };

        // Rocks being chipped away: current carved mesh (source frame, already scaled) per reference
        struct CarvedRock
        {
            Geom::RawMesh mesh;
            int           carves{ 0 };
        };
        std::unordered_map<RE::FormID, CarvedRock> carvedRocks_;
        std::vector<ActiveWobble> activeWobbles_;
        float respawnCheckAccum_{ 0.0f };
        std::uint64_t asyncJobSeq_{ 1 };

        // Discovered runtime vanilla reward/sound forms (never hardcoded blindly)
        RE::TESBoundObject*          firewoodForm_{ nullptr };
        RE::TESBoundObject*          stoneOrOreForm_{ nullptr };
        RE::BGSSoundDescriptorForm*  woodBreakSound_{ nullptr };
        RE::BGSSoundDescriptorForm*  stoneBreakSound_{ nullptr };
        RE::BGSSoundDescriptorForm*  potteryBreakSound_{ nullptr };
        bool                         formsDiscovered_{ false };
    };
}
