#pragma once

#include "Geometry/FracturePlanner.h"

#include <cstdint>
#include <filesystem>
#include <mutex>
#include <string>
#include <vector>

namespace Fluggegecheimen
{
    struct CategoryOverrideRule
    {
        std::string               pattern;  // '|' separated substrings matched case-insensitively
        Geom::DestructibleKind    kind{ Geom::DestructibleKind::GenericProp };
        float                     healthScale{ 1.0f };
    };

    struct Settings
    {
        // [General]
        bool  enabled{ true };
        bool  enableInInteriors{ true };
        bool  enableInExteriors{ true };
        bool  playerOnly{ false };
        bool  recursiveShardBreaking{ true };
        int   maxRecursionDepth{ 2 };
        bool  oneHitBreak{ false };       // debug: any hit breaks the object at once (off = each object has its own health)

        // [Categories]
        bool  destroyTrees{ false };         // off: a felled tree leaves a gap until it respawns
        bool  destroyBushes{ false };
        bool  destroyRocks{ true };
        bool  destroyFurniture{ true };
        bool  destroyContainers{ true };
        bool  destroyClutter{ true };
        bool  destroyGenericStatics{ true };
        bool  destroyFences{ true };          // fences, railings
        bool  destroyCarts{ true };           // carts, wagons, wheelbarrows, rowboats
        bool  destroyHouseholdProps{ true };  // sacks, baskets, weapon racks, buckets
        bool  destroyLightsAndSigns{ true };  // lanterns, torch stands, braziers, signs
        bool  destroyNatureDebris{ true };    // fallen logs, stumps, mushrooms, cobwebs, bones, icicles
        bool  destroyDungeonProps{ true };    // dwemer pipes, grates
        float healthMultiplier{ 1.0f };
        // Damage an object takes before it breaks (rocks: damage per chipped crater). Arrow ~50, melee ~25.
        float treeHP{ 120.0f };
        float bushHP{ 15.0f };
        float rockChipHP{ 40.0f };
        float furnitureHP{ 50.0f };
        float containerHP{ 60.0f };
        float potteryHP{ 8.0f };
        float genericHP{ 35.0f };

        float treeHealthMultiplier{ 1.25f };
        float bushHealthMultiplier{ 0.35f };
        float rockHealthMultiplier{ 1.40f };
        float woodHealthMultiplier{ 0.90f };
        float potteryHealthMultiplier{ 0.45f };
        float plantMinHeight{ 102.0f };    // plants lower than this do not break (0 = off)
        bool  dropSupportedItems{ true };    // loose items standing on / inside a broken object fall down
        bool  signsHangOnPost{ true };       // a sign on a breakable post cannot be broken itself; it goes when its post goes
        bool  lightsBreakWithSupport{ true };  // torches on a post, candles on a table go when it goes, with their flames
        bool  supportedObjectsFall{ true };    // small objects on it fall down whole instead of breaking
        int   maxFallenObjects{ 64 };         // the oldest one goes when there are more
        float fallenObjectLifetimeSec{ 600.0f };  // 0 = until the cell unloads
        bool  breakSupportedStatics{ true }; // breakable static objects standing on it break with it (others stay)
        bool  treeBranchesSink{ true };   // boughs of a felled tree drop through the ground; only the trunk stays
        bool  branchBreak{ true };        // bushes and tree crowns break along their natural boughs
        int   maxBranchPieces{ 32 };
        float treeBranchShare{ 0.5f };

        // [Fracture]
        int   minShards{ 12 };
        int   maxShards{ 18 };
        int   subBreakShards{ 2 };
        int   maxShardTriangles{ 4000 };
        float cutJitter{ 0.124f };
        float capUVScale{ 0.025f };
        bool  enableRockChipping{ true };
        int   rockChipsPerHit{ 3 };
        float rockChipSizeRatio{ 0.24f };
        float rockFullShatterSize{ 65.0f };
        bool  rockDents{ true };            // the chipped rock gets a round crater (sphere carve) instead of a flat cut
        bool  groundDents{ true };         // hits on the ground leave small craters (visual only, collision unchanged)
        float groundDentRadius{ 18.0f };    // crater radius on the ground
        int   groundDentMax{ 48 };          // craters kept per area before the oldest area is restored
        bool  rockFlakes{ true };           // ICARUS-style: hits knock small flakes off a rock, the rock stays
        int   rockHitsToBreak{ 6 };         // flake hits before a medium rock finally shatters
        float rockUnbreakableSize{ 400.0f };// rocks bigger than this only ever flake
        float rockFlakeSize{ 14.0f };       // radius of the chipped patch (units)

        // [Trees]
        bool  leaveTreeStump{ true };
        float trunkToppleForce{ 180.0f };
        bool  chopFallenTrunkIntoLogs{ true };
        bool  dropWoodLoot{ true };
        int   woodPerTrunk{ 2 };
        int   woodPerLog{ 1 };

        // [Physics]
        int   maxActiveShards{ 192 };
        int   maxShardsPerBreak{ 24 };
        int   maxBreaksPerFrame{ 2 };  // more objects than this wait for the next frames; 0 = no limit
        float shardLifetimeSec{ 45.0f };
        float shardMassScale{ 3.87f };
        float impulseMultiplier{ 0.6f };
        float explosionImpulseMultiplier{ 1.4f };
        float shardRestitution{ 0.05f };
        float shardFriction{ 0.85f };
        bool  hitWobbleFeedback{ true };
        bool  debrisPassThroughPlayer{ true };  // small pieces don't block the player (trunks/logs still do)
        float shardSelfCollideDelay{ 0.0f };  // pieces of one break: 0 = never collide with each other, >0 = after N s, <0 = always

        // [Gameplay]
        bool  dropRockLoot{ true };
        bool  spillContainerContents{ true };
        bool  playEffectsAndSounds{ true };
        bool  persistDestroyedAcrossSaves{ true };
        float respawnDays{ 10.0f };

        // [Filtering]
        bool  protectQuestRefs{ true };
        bool  protectNamedUniqueRefs{ true };
        bool  protectLoadDoors{ true };
        bool  protectPersistentRefs{ true };
        bool  protectDisabledOrOwnedBed{ true };
        float maxObjectExtent{ 1400.0f };
        float minObjectExtent{ 12.0f };

        // [VR] (only used by the Skyrim VR build)
        bool  vrPhysicalSwings{ true };       // swinging a controller with a drawn melee weapon or fist hits objects
        float vrSwingSpeed{ 4.0f };           // weapon tip speed (m/s) that counts as a blow
        float vrWeaponLengthScale{ 1.0f };    // reach of the weapon model

        // [UI]
        int   menuVK{ 122 };  // VK_F11
        bool  menuRequireShift{ false };
        bool  menuRequireCtrl{ true };
        bool  menuRequireAlt{ false };
        int   language{ 0 };  // 0 = EN, 1 = RU
        bool  debugOverlay{ false };
        bool  freezeWatch{ true };  // log where the game is stuck when the main loop stops (testing aid)
        int   blacklistVK{ 46 };  // VK_DELETE, used with Shift: blacklist the model under the crosshair
    };

    struct OverrideDatabase
    {
        std::vector<std::string>          protectedEditorIds;
        std::vector<CategoryOverrideRule> rules;
        std::vector<std::string>          blacklistedModels;  // lower-case model paths that never break
    };

    class Config
    {
    public:
        static Config& GetSingleton();

        void InitializePaths(const std::filesystem::path& pluginDir);
        bool LoadFromDisk();
        bool LoadFromIniString(const std::string& content);
        bool LoadOverridesFromJsonString(const std::string& content);
        bool SaveToDisk() const;
        void ResetToDefaults();

        [[nodiscard]] Settings         GetSettings() const;
        void                           SetSettings(const Settings& next);
        [[nodiscard]] OverrideDatabase GetOverrides() const;

        // Model blacklist (Fluggegecheimen_blacklist.txt, one model path per line)
        bool                                   AddToBlacklist(const std::string& modelPath);
        bool                                   RemoveFromBlacklist(const std::string& modelPath);
        [[nodiscard]] std::vector<std::string> GetBlacklist() const;
        void                                   LoadBlacklistFromString(const std::string& content);

        [[nodiscard]] const std::filesystem::path& GetIniPath() const noexcept { return iniPath_; }
        [[nodiscard]] const std::filesystem::path& GetOverridesPath() const noexcept { return overridesPath_; }

    private:
        Config() = default;

        mutable std::mutex mutex_;
        Settings           settings_{};
        OverrideDatabase   overrides_{};
        std::filesystem::path iniPath_{ "Data/SKSE/Plugins/Fluggegecheimen.ini" };
        std::filesystem::path overridesPath_{ "Data/SKSE/Plugins/Fluggegecheimen_overrides.json" };
        std::filesystem::path blacklistPath_{ "Data/SKSE/Plugins/Fluggegecheimen_blacklist.txt" };
        std::vector<std::string> blacklist_;

        bool SaveBlacklistLocked() const;
    };
}
