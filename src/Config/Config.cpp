#include "Config/Config.h"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <sstream>

namespace Fluggegecheimen
{
    namespace
    {
        std::string Trim(std::string_view sv)
        {
            std::size_t b = 0;
            while (b < sv.size() && std::isspace(static_cast<unsigned char>(sv[b]))) {
                ++b;
            }
            std::size_t e = sv.size();
            while (e > b && std::isspace(static_cast<unsigned char>(sv[e - 1]))) {
                --e;
            }
            return std::string{ sv.substr(b, e - b) };
        }

        std::string ToLower(std::string_view sv)
        {
            std::string out{ sv };
            for (char& ch : out) {
                ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
            }
            return out;
        }

        bool ParseBool(std::string_view sv, bool fallback)
        {
            const std::string low = ToLower(Trim(sv));
            if (low == "1" || low == "true" || low == "yes" || low == "on") {
                return true;
            }
            if (low == "0" || low == "false" || low == "no" || low == "off") {
                return false;
            }
            return fallback;
        }

        int ParseInt(std::string_view sv, int fallback)
        {
            try {
                return std::stoi(Trim(sv));
            } catch (...) {
                return fallback;
            }
        }

        float ParseFloat(std::string_view sv, float fallback)
        {
            try {
                return std::stof(Trim(sv));
            } catch (...) {
                return fallback;
            }
        }

        Geom::DestructibleKind ParseKind(std::string_view sv)
        {
            const std::string low = ToLower(Trim(sv));
            if (low == "tree") return Geom::DestructibleKind::Tree;
            if (low == "bush") return Geom::DestructibleKind::Bush;
            if (low == "rock") return Geom::DestructibleKind::Rock;
            if (low == "furniture") return Geom::DestructibleKind::Furniture;
            if (low == "container") return Geom::DestructibleKind::Container;
            if (low == "pottery") return Geom::DestructibleKind::Pottery;
            if (low == "none") return Geom::DestructibleKind::None;
            return Geom::DestructibleKind::GenericProp;
        }

        void ClampSettings(Settings& s)
        {
            s.maxRecursionDepth = std::clamp(s.maxRecursionDepth, 0, 4);
            s.shardSelfCollideDelay = std::clamp(s.shardSelfCollideDelay, -1.0f, 10.0f);
            s.blacklistVK = std::clamp(s.blacklistVK, 0, 255);
            s.rockHitsToBreak = std::clamp(s.rockHitsToBreak, 1, 50);
            s.vrSwingSpeed = std::clamp(s.vrSwingSpeed, 1.0f, 20.0f);
            s.vrWeaponLengthScale = std::clamp(s.vrWeaponLengthScale, 0.25f, 3.0f);
            s.rockUnbreakableSize = std::clamp(s.rockUnbreakableSize, 30.0f, 100000.0f);
            s.rockFlakeSize = std::clamp(s.rockFlakeSize, 4.0f, 60.0f);
            s.healthMultiplier = std::clamp(s.healthMultiplier, 0.1f, 20.0f);
            s.treeHealthMultiplier = std::clamp(s.treeHealthMultiplier, 0.1f, 20.0f);
            s.treeHP = std::clamp(s.treeHP, 1.0f, 100000.0f);
            s.bushHP = std::clamp(s.bushHP, 1.0f, 100000.0f);
            s.rockChipHP = std::clamp(s.rockChipHP, 1.0f, 100000.0f);
            s.furnitureHP = std::clamp(s.furnitureHP, 1.0f, 100000.0f);
            s.containerHP = std::clamp(s.containerHP, 1.0f, 100000.0f);
            s.potteryHP = std::clamp(s.potteryHP, 1.0f, 100000.0f);
            s.genericHP = std::clamp(s.genericHP, 1.0f, 100000.0f);

            s.bushHealthMultiplier = std::clamp(s.bushHealthMultiplier, 0.05f, 20.0f);
            s.maxBranchPieces = std::clamp(s.maxBranchPieces, 1, 48);
            s.treeBranchShare = std::clamp(s.treeBranchShare, 0.0f, 1.0f);
            s.rockHealthMultiplier = std::clamp(s.rockHealthMultiplier, 0.1f, 20.0f);
            s.woodHealthMultiplier = std::clamp(s.woodHealthMultiplier, 0.1f, 20.0f);
            s.potteryHealthMultiplier = std::clamp(s.potteryHealthMultiplier, 0.05f, 20.0f);

            s.minShards = std::clamp(s.minShards, 2, 32);
            s.maxShards = std::clamp(s.maxShards, s.minShards, 32);
            s.subBreakShards = std::clamp(s.subBreakShards, 2, 6);
            s.maxShardTriangles = std::clamp(s.maxShardTriangles, 250, 20000);
            s.cutJitter = std::clamp(s.cutJitter, 0.0f, 0.35f);
            s.capUVScale = std::clamp(s.capUVScale, 0.001f, 0.5f);
            s.rockChipsPerHit = std::clamp(s.rockChipsPerHit, 1, 8);
            s.rockChipSizeRatio = std::clamp(s.rockChipSizeRatio, 0.10f, 0.45f);
            s.rockFullShatterSize = std::clamp(s.rockFullShatterSize, 20.0f, 300.0f);

            s.trunkToppleForce = std::clamp(s.trunkToppleForce, 20.0f, 1000.0f);
            s.woodPerTrunk = std::clamp(s.woodPerTrunk, 0, 20);
            s.woodPerLog = std::clamp(s.woodPerLog, 0, 10);

            s.maxActiveShards = std::clamp(s.maxActiveShards, 8, 512);
            s.maxShardsPerBreak = std::clamp(s.maxShardsPerBreak, 2, 32);
            s.maxBreaksPerFrame = std::clamp(s.maxBreaksPerFrame, 0, 64);
            s.maxFallenObjects = std::clamp(s.maxFallenObjects, 8, 256);
            s.fallenObjectLifetimeSec = std::clamp(s.fallenObjectLifetimeSec, 0.0f, 86400.0f);
            s.shardLifetimeSec = std::clamp(s.shardLifetimeSec, 0.0f, 600.0f);
            s.shardMassScale = std::clamp(s.shardMassScale, 0.1f, 10.0f);
            s.impulseMultiplier = std::clamp(s.impulseMultiplier, 0.1f, 5.0f);
            s.explosionImpulseMultiplier = std::clamp(s.explosionImpulseMultiplier, 0.1f, 8.0f);
            s.shardRestitution = std::clamp(s.shardRestitution, 0.0f, 0.95f);
            s.shardFriction = std::clamp(s.shardFriction, 0.05f, 1.5f);

            s.respawnDays = std::clamp(s.respawnDays, 0.0f, 365.0f);
            s.maxObjectExtent = std::clamp(s.maxObjectExtent, 100.0f, 6000.0f);
            s.minObjectExtent = std::clamp(s.minObjectExtent, 1.0f, 200.0f);
            s.language = (s.language == 1) ? 1 : 0;
        }

        std::string UnescapeJsonString(std::string_view sv)
        {
            std::string out;
            out.reserve(sv.size());
            for (std::size_t i = 0; i < sv.size(); ++i) {
                if (sv[i] == '\\' && i + 1 < sv.size()) {
                    const char next = sv[i + 1];
                    if (next == '\\' || next == '"' || next == '/') {
                        out.push_back(next);
                        ++i;
                        continue;
                    }
                }
                out.push_back(sv[i]);
            }
            return out;
        }

        // Minimal clean-room string array extractor & override object extractor
        std::string ReadWholeFile(const std::filesystem::path& p)
        {
            std::ifstream in(p, std::ios::binary);
            if (!in) {
                return {};
            }
            std::ostringstream ss;
            ss << in.rdbuf();
            return ss.str();
        }
    }

    Config& Config::GetSingleton()
    {
        static Config instance;
        return instance;
    }

    void Config::InitializePaths(const std::filesystem::path& pluginDir)
    {
        std::scoped_lock lock(mutex_);
        iniPath_ = pluginDir / "Fluggegecheimen.ini";
        overridesPath_ = pluginDir / "Fluggegecheimen_overrides.json";
        blacklistPath_ = pluginDir / "Fluggegecheimen_blacklist.txt";
    }

    bool Config::LoadFromDisk()
    {
        std::scoped_lock lock(mutex_);
        bool ok = false;
        if (const std::string iniText = ReadWholeFile(iniPath_); !iniText.empty()) {
            Settings parsed = settings_;
            std::istringstream iss(iniText);
            std::string line;
            while (std::getline(iss, line)) {
                if (auto semi = line.find(';'); semi != std::string::npos) {
                    line.resize(semi);
                }
                const std::string t = Trim(line);
                if (t.empty() || t.front() == '[') {
                    continue;
                }
                const auto eq = t.find('=');
                if (eq == std::string::npos) {
                    continue;
                }
                const std::string key = ToLower(Trim(std::string_view(t).substr(0, eq)));
                const std::string val = Trim(std::string_view(t).substr(eq + 1));

                if (key == "benabled") parsed.enabled = ParseBool(val, parsed.enabled);
                else if (key == "benableininteriors") parsed.enableInInteriors = ParseBool(val, parsed.enableInInteriors);
                else if (key == "benableinexteriors") parsed.enableInExteriors = ParseBool(val, parsed.enableInExteriors);
                else if (key == "bplayeronly") parsed.playerOnly = ParseBool(val, parsed.playerOnly);
                else if (key == "brecursiveshardbreaking") parsed.recursiveShardBreaking = ParseBool(val, parsed.recursiveShardBreaking);
                else if (key == "imaxrecursiondepth") parsed.maxRecursionDepth = ParseInt(val, parsed.maxRecursionDepth);

                else if (key == "bdestroytrees") parsed.destroyTrees = ParseBool(val, parsed.destroyTrees);
                else if (key == "bdestroybushes") parsed.destroyBushes = ParseBool(val, parsed.destroyBushes);
                else if (key == "bdestroyfences") parsed.destroyFences = ParseBool(val, parsed.destroyFences);
                else if (key == "bdestroycarts") parsed.destroyCarts = ParseBool(val, parsed.destroyCarts);
                else if (key == "bdestroyhouseholdprops") parsed.destroyHouseholdProps = ParseBool(val, parsed.destroyHouseholdProps);
                else if (key == "bdestroylightsandsigns") parsed.destroyLightsAndSigns = ParseBool(val, parsed.destroyLightsAndSigns);
                else if (key == "bdestroynaturedebris") parsed.destroyNatureDebris = ParseBool(val, parsed.destroyNatureDebris);
                else if (key == "bdestroydungeonprops") parsed.destroyDungeonProps = ParseBool(val, parsed.destroyDungeonProps);
            else if (key == "bbranchbreak") parsed.branchBreak = ParseBool(val, parsed.branchBreak);
            else if (key == "btreebranchessink") parsed.treeBranchesSink = ParseBool(val, parsed.treeBranchesSink);
            else if (key == "bdropsupporteditems") parsed.dropSupportedItems = ParseBool(val, parsed.dropSupportedItems);
            else if (key == "bbreaksupportedstatics") parsed.breakSupportedStatics = ParseBool(val, parsed.breakSupportedStatics);
            else if (key == "bsignshangonpost") parsed.signsHangOnPost = ParseBool(val, parsed.signsHangOnPost);
            else if (key == "blightsbreakwithsupport") parsed.lightsBreakWithSupport = ParseBool(val, parsed.lightsBreakWithSupport);
            else if (key == "bsupportedobjectsfall") parsed.supportedObjectsFall = ParseBool(val, parsed.supportedObjectsFall);
            else if (key == "imaxfallenobjects") parsed.maxFallenObjects = ParseInt(val, parsed.maxFallenObjects);
            else if (key == "ffallenobjectlifetimesec") parsed.fallenObjectLifetimeSec = ParseFloat(val, parsed.fallenObjectLifetimeSec);
            else if (key == "fplantminheight") parsed.plantMinHeight = std::clamp(ParseFloat(val, parsed.plantMinHeight), 0.0f, 1000.0f);
            else if (key == "imaxbranchpieces") parsed.maxBranchPieces = ParseInt(val, parsed.maxBranchPieces);
            else if (key == "bonehitbreak") parsed.oneHitBreak = ParseBool(val, parsed.oneHitBreak);
            else if (key == "fshardselfcollidedelay") parsed.shardSelfCollideDelay = ParseFloat(val, parsed.shardSelfCollideDelay);
            else if (key == "bdebrispassthroughplayer") parsed.debrisPassThroughPlayer = ParseBool(val, parsed.debrisPassThroughPlayer);
            else if (key == "iblacklistvk") parsed.blacklistVK = ParseInt(val, parsed.blacklistVK);
            else if (key == "ftreebranchshare") parsed.treeBranchShare = ParseFloat(val, parsed.treeBranchShare);
                else if (key == "bbranchbreak") parsed.branchBreak = ParseBool(val, parsed.branchBreak);
                else if (key == "btreebranchessink") parsed.treeBranchesSink = ParseBool(val, parsed.treeBranchesSink);
                else if (key == "bdropsupporteditems") parsed.dropSupportedItems = ParseBool(val, parsed.dropSupportedItems);
                else if (key == "bbreaksupportedstatics") parsed.breakSupportedStatics = ParseBool(val, parsed.breakSupportedStatics);
                else if (key == "bsignshangonpost") parsed.signsHangOnPost = ParseBool(val, parsed.signsHangOnPost);
                else if (key == "blightsbreakwithsupport") parsed.lightsBreakWithSupport = ParseBool(val, parsed.lightsBreakWithSupport);
                else if (key == "bsupportedobjectsfall") parsed.supportedObjectsFall = ParseBool(val, parsed.supportedObjectsFall);
                else if (key == "imaxfallenobjects") parsed.maxFallenObjects = ParseInt(val, parsed.maxFallenObjects);
                else if (key == "ffallenobjectlifetimesec") parsed.fallenObjectLifetimeSec = ParseFloat(val, parsed.fallenObjectLifetimeSec);
                else if (key == "fplantminheight") parsed.plantMinHeight = std::clamp(ParseFloat(val, parsed.plantMinHeight), 0.0f, 1000.0f);
                else if (key == "imaxbranchpieces") parsed.maxBranchPieces = ParseInt(val, parsed.maxBranchPieces);
                else if (key == "bonehitbreak") parsed.oneHitBreak = ParseBool(val, parsed.oneHitBreak);
                else if (key == "fshardselfcollidedelay") parsed.shardSelfCollideDelay = ParseFloat(val, parsed.shardSelfCollideDelay);
                else if (key == "bdebrispassthroughplayer") parsed.debrisPassThroughPlayer = ParseBool(val, parsed.debrisPassThroughPlayer);
                else if (key == "iblacklistvk") parsed.blacklistVK = ParseInt(val, parsed.blacklistVK);
                else if (key == "ftreebranchshare") parsed.treeBranchShare = ParseFloat(val, parsed.treeBranchShare);
                else if (key == "bdestroyrocks") parsed.destroyRocks = ParseBool(val, parsed.destroyRocks);
                else if (key == "bdestroyfurniture") parsed.destroyFurniture = ParseBool(val, parsed.destroyFurniture);
                else if (key == "bdestroycontainers") parsed.destroyContainers = ParseBool(val, parsed.destroyContainers);
                else if (key == "bdestroyclutter") parsed.destroyClutter = ParseBool(val, parsed.destroyClutter);
                else if (key == "bdestroygenericstatics") parsed.destroyGenericStatics = ParseBool(val, parsed.destroyGenericStatics);
                else if (key == "fhealthmultiplier") parsed.healthMultiplier = ParseFloat(val, parsed.healthMultiplier);
                else if (key == "ftreehealthmultiplier") parsed.treeHealthMultiplier = ParseFloat(val, parsed.treeHealthMultiplier);
                else if (key == "ftreehp") parsed.treeHP = ParseFloat(val, parsed.treeHP);
                else if (key == "fbushhp") parsed.bushHP = ParseFloat(val, parsed.bushHP);
                else if (key == "frockchiphp") parsed.rockChipHP = ParseFloat(val, parsed.rockChipHP);
                else if (key == "ffurniturehp") parsed.furnitureHP = ParseFloat(val, parsed.furnitureHP);
                else if (key == "fcontainerhp") parsed.containerHP = ParseFloat(val, parsed.containerHP);
                else if (key == "fpotteryhp") parsed.potteryHP = ParseFloat(val, parsed.potteryHP);
                else if (key == "fgenerichp") parsed.genericHP = ParseFloat(val, parsed.genericHP);
                else if (key == "fbushhealthmultiplier") parsed.bushHealthMultiplier = ParseFloat(val, parsed.bushHealthMultiplier);
                else if (key == "frockhealthmultiplier") parsed.rockHealthMultiplier = ParseFloat(val, parsed.rockHealthMultiplier);
                else if (key == "fwoodhealthmultiplier") parsed.woodHealthMultiplier = ParseFloat(val, parsed.woodHealthMultiplier);
                else if (key == "fpotteryhealthmultiplier") parsed.potteryHealthMultiplier = ParseFloat(val, parsed.potteryHealthMultiplier);

                else if (key == "iminshards") parsed.minShards = ParseInt(val, parsed.minShards);
                else if (key == "imaxshards") parsed.maxShards = ParseInt(val, parsed.maxShards);
                else if (key == "isubbreakshards") parsed.subBreakShards = ParseInt(val, parsed.subBreakShards);
                else if (key == "imaxshardtriangles") parsed.maxShardTriangles = ParseInt(val, parsed.maxShardTriangles);
                else if (key == "fcutjitter") parsed.cutJitter = ParseFloat(val, parsed.cutJitter);
                else if (key == "fcapuvscale") parsed.capUVScale = ParseFloat(val, parsed.capUVScale);
                else if (key == "benablerockchipping") parsed.enableRockChipping = ParseBool(val, parsed.enableRockChipping);
                else if (key == "irockchipsperhit") parsed.rockChipsPerHit = ParseInt(val, parsed.rockChipsPerHit);
                else if (key == "frockchipsizeratio") parsed.rockChipSizeRatio = ParseFloat(val, parsed.rockChipSizeRatio);
                else if (key == "frockfullshattersize") parsed.rockFullShatterSize = ParseFloat(val, parsed.rockFullShatterSize);
                else if (key == "brockflakes") parsed.rockFlakes = ParseBool(val, parsed.rockFlakes);
                else if (key == "brockdents") parsed.rockDents = ParseBool(val, parsed.rockDents);
                else if (key == "bgrounddents") parsed.groundDents = ParseBool(val, parsed.groundDents);
                else if (key == "fgrounddentradius") parsed.groundDentRadius = std::clamp(ParseFloat(val, parsed.groundDentRadius), 4.0f, 80.0f);
                else if (key == "igrounddentmax") parsed.groundDentMax = std::clamp(ParseInt(val, parsed.groundDentMax), 1, 500);
                else if (key == "irockhitstobreak") parsed.rockHitsToBreak = ParseInt(val, parsed.rockHitsToBreak);
                else if (key == "frockunbreakablesize") parsed.rockUnbreakableSize = ParseFloat(val, parsed.rockUnbreakableSize);
                else if (key == "frockflakesize") parsed.rockFlakeSize = ParseFloat(val, parsed.rockFlakeSize);

                else if (key == "bleavetreestump") parsed.leaveTreeStump = ParseBool(val, parsed.leaveTreeStump);
                else if (key == "ftrunktoppleforce") parsed.trunkToppleForce = ParseFloat(val, parsed.trunkToppleForce);
                else if (key == "bchopfallentrunkintologs") parsed.chopFallenTrunkIntoLogs = ParseBool(val, parsed.chopFallenTrunkIntoLogs);
                else if (key == "bdropwoodloot") parsed.dropWoodLoot = ParseBool(val, parsed.dropWoodLoot);
                else if (key == "iwoodpertrunk") parsed.woodPerTrunk = ParseInt(val, parsed.woodPerTrunk);
                else if (key == "iwoodperlog") parsed.woodPerLog = ParseInt(val, parsed.woodPerLog);

                else if (key == "imaxactiveshards") parsed.maxActiveShards = ParseInt(val, parsed.maxActiveShards);
                else if (key == "imaxshardsperbreak") parsed.maxShardsPerBreak = ParseInt(val, parsed.maxShardsPerBreak);
                else if (key == "imaxbreaksperframe") parsed.maxBreaksPerFrame = ParseInt(val, parsed.maxBreaksPerFrame);
                else if (key == "fshardlifetimesec") parsed.shardLifetimeSec = ParseFloat(val, parsed.shardLifetimeSec);
                else if (key == "fshardmassscale") parsed.shardMassScale = ParseFloat(val, parsed.shardMassScale);
                else if (key == "fimpulsemultiplier") parsed.impulseMultiplier = ParseFloat(val, parsed.impulseMultiplier);
                else if (key == "fexplosionimpulsemultiplier") parsed.explosionImpulseMultiplier = ParseFloat(val, parsed.explosionImpulseMultiplier);
                else if (key == "fshardrestitution") parsed.shardRestitution = ParseFloat(val, parsed.shardRestitution);
                else if (key == "fshardfriction") parsed.shardFriction = ParseFloat(val, parsed.shardFriction);
                else if (key == "bhitwobblefeedback") parsed.hitWobbleFeedback = ParseBool(val, parsed.hitWobbleFeedback);

                else if (key == "bdroprockloot") parsed.dropRockLoot = ParseBool(val, parsed.dropRockLoot);
                else if (key == "bspillcontainercontents") parsed.spillContainerContents = ParseBool(val, parsed.spillContainerContents);
                else if (key == "bplayeffectsandsounds") parsed.playEffectsAndSounds = ParseBool(val, parsed.playEffectsAndSounds);
                else if (key == "bpersistdestroyedacrosssaves") parsed.persistDestroyedAcrossSaves = ParseBool(val, parsed.persistDestroyedAcrossSaves);
                else if (key == "frespawndays") parsed.respawnDays = ParseFloat(val, parsed.respawnDays);

                else if (key == "bprotectquestrefs") parsed.protectQuestRefs = ParseBool(val, parsed.protectQuestRefs);
                else if (key == "bprotectnameduniquerefs") parsed.protectNamedUniqueRefs = ParseBool(val, parsed.protectNamedUniqueRefs);
                else if (key == "bprotectloaddoors") parsed.protectLoadDoors = ParseBool(val, parsed.protectLoadDoors);
                else if (key == "bprotectpersistentrefs") parsed.protectPersistentRefs = ParseBool(val, parsed.protectPersistentRefs);
                else if (key == "bprotectdisabledorownedbed") parsed.protectDisabledOrOwnedBed = ParseBool(val, parsed.protectDisabledOrOwnedBed);
                else if (key == "fmaxobjectextent") parsed.maxObjectExtent = ParseFloat(val, parsed.maxObjectExtent);
                else if (key == "fminobjectextent") parsed.minObjectExtent = ParseFloat(val, parsed.minObjectExtent);

                else if (key == "bvrphysicalswings") parsed.vrPhysicalSwings = ParseBool(val, parsed.vrPhysicalSwings);
                else if (key == "fvrswingspeed") parsed.vrSwingSpeed = ParseFloat(val, parsed.vrSwingSpeed);
                else if (key == "fvrweaponlengthscale") parsed.vrWeaponLengthScale = ParseFloat(val, parsed.vrWeaponLengthScale);

                else if (key == "imenuvk") parsed.menuVK = ParseInt(val, parsed.menuVK);
                else if (key == "bmenurequireshift") parsed.menuRequireShift = ParseBool(val, parsed.menuRequireShift);
                else if (key == "bmenurequirectrl") parsed.menuRequireCtrl = ParseBool(val, parsed.menuRequireCtrl);
                else if (key == "bmenurequirealt") parsed.menuRequireAlt = ParseBool(val, parsed.menuRequireAlt);
                else if (key == "ilanguage") parsed.language = ParseInt(val, parsed.language);
                else if (key == "bdebugoverlay") parsed.debugOverlay = ParseBool(val, parsed.debugOverlay);
                else if (key == "bfreezewatch") parsed.freezeWatch = ParseBool(val, parsed.freezeWatch);
            }
            ClampSettings(parsed);
            settings_ = parsed;
            ok = true;
        }

        if (const std::string jsonText = ReadWholeFile(overridesPath_); !jsonText.empty()) {
            mutex_.unlock();
            LoadOverridesFromJsonString(jsonText);
            mutex_.lock();
        }
        {
            const std::string blText = ReadWholeFile(blacklistPath_);
            mutex_.unlock();
            LoadBlacklistFromString(blText);
            mutex_.lock();
        }
        return ok;
    }

    bool Config::LoadFromIniString(const std::string& content)
    {
        if (content.empty()) {
            return false;
        }
        Settings backup{};
        {
            std::scoped_lock lock(mutex_);
            backup = settings_;
        }

        // Write into settings directly using temporary stream without touching disk
        Settings parsed = backup;
        std::istringstream iss(content);
        std::string line;
        while (std::getline(iss, line)) {
            if (auto semi = line.find(';'); semi != std::string::npos) {
                line.resize(semi);
            }
            const std::string t = Trim(line);
            if (t.empty() || t.front() == '[') {
                continue;
            }
            const auto eq = t.find('=');
            if (eq == std::string::npos) {
                continue;
            }
            const std::string key = ToLower(Trim(std::string_view(t).substr(0, eq)));
            const std::string val = Trim(std::string_view(t).substr(eq + 1));

            if (key == "benabled") parsed.enabled = ParseBool(val, parsed.enabled);
            else if (key == "bvrphysicalswings") parsed.vrPhysicalSwings = ParseBool(val, parsed.vrPhysicalSwings);
            else if (key == "fvrswingspeed") parsed.vrSwingSpeed = ParseFloat(val, parsed.vrSwingSpeed);
            else if (key == "fvrweaponlengthscale") parsed.vrWeaponLengthScale = ParseFloat(val, parsed.vrWeaponLengthScale);
            else if (key == "iminshards") parsed.minShards = ParseInt(val, parsed.minShards);
            else if (key == "imaxshards") parsed.maxShards = ParseInt(val, parsed.maxShards);
            else if (key == "imaxbreaksperframe") parsed.maxBreaksPerFrame = ParseInt(val, parsed.maxBreaksPerFrame);
            else if (key == "fhealthmultiplier") parsed.healthMultiplier = ParseFloat(val, parsed.healthMultiplier);
            else if (key == "ilanguage") parsed.language = ParseInt(val, parsed.language);
            else if (key == "bdestroytrees") parsed.destroyTrees = ParseBool(val, parsed.destroyTrees);
            else if (key == "bdestroybushes") parsed.destroyBushes = ParseBool(val, parsed.destroyBushes);
            else if (key == "bdestroyfences") parsed.destroyFences = ParseBool(val, parsed.destroyFences);
            else if (key == "bdestroycarts") parsed.destroyCarts = ParseBool(val, parsed.destroyCarts);
            else if (key == "bdestroyhouseholdprops") parsed.destroyHouseholdProps = ParseBool(val, parsed.destroyHouseholdProps);
            else if (key == "bdestroylightsandsigns") parsed.destroyLightsAndSigns = ParseBool(val, parsed.destroyLightsAndSigns);
            else if (key == "bdestroynaturedebris") parsed.destroyNatureDebris = ParseBool(val, parsed.destroyNatureDebris);
            else if (key == "bdestroydungeonprops") parsed.destroyDungeonProps = ParseBool(val, parsed.destroyDungeonProps);
            else if (key == "bbranchbreak") parsed.branchBreak = ParseBool(val, parsed.branchBreak);
            else if (key == "imaxbranchpieces") parsed.maxBranchPieces = ParseInt(val, parsed.maxBranchPieces);
            else if (key == "bsignshangonpost") parsed.signsHangOnPost = ParseBool(val, parsed.signsHangOnPost);
            else if (key == "blightsbreakwithsupport") parsed.lightsBreakWithSupport = ParseBool(val, parsed.lightsBreakWithSupport);
            else if (key == "bsupportedobjectsfall") parsed.supportedObjectsFall = ParseBool(val, parsed.supportedObjectsFall);
            else if (key == "imaxfallenobjects") parsed.maxFallenObjects = ParseInt(val, parsed.maxFallenObjects);
            else if (key == "ffallenobjectlifetimesec") parsed.fallenObjectLifetimeSec = ParseFloat(val, parsed.fallenObjectLifetimeSec);
            else if (key == "bonehitbreak") parsed.oneHitBreak = ParseBool(val, parsed.oneHitBreak);
            else if (key == "fshardselfcollidedelay") parsed.shardSelfCollideDelay = ParseFloat(val, parsed.shardSelfCollideDelay);
            else if (key == "bdebrispassthroughplayer") parsed.debrisPassThroughPlayer = ParseBool(val, parsed.debrisPassThroughPlayer);
            else if (key == "iblacklistvk") parsed.blacklistVK = ParseInt(val, parsed.blacklistVK);
            else if (key == "ftreebranchshare") parsed.treeBranchShare = ParseFloat(val, parsed.treeBranchShare);
            else if (key == "bdestroyrocks") parsed.destroyRocks = ParseBool(val, parsed.destroyRocks);
            else if (key == "benablerockchipping") parsed.enableRockChipping = ParseBool(val, parsed.enableRockChipping);
            else if (key == "irockchipsperhit") parsed.rockChipsPerHit = ParseInt(val, parsed.rockChipsPerHit);
            else if (key == "frockchipsizeratio") parsed.rockChipSizeRatio = ParseFloat(val, parsed.rockChipSizeRatio);
            else if (key == "frockfullshattersize") parsed.rockFullShatterSize = ParseFloat(val, parsed.rockFullShatterSize);
            else if (key == "brockflakes") parsed.rockFlakes = ParseBool(val, parsed.rockFlakes);
            else if (key == "brockdents") parsed.rockDents = ParseBool(val, parsed.rockDents);
            else if (key == "bgrounddents") parsed.groundDents = ParseBool(val, parsed.groundDents);
            else if (key == "fgrounddentradius") parsed.groundDentRadius = std::clamp(ParseFloat(val, parsed.groundDentRadius), 4.0f, 80.0f);
            else if (key == "igrounddentmax") parsed.groundDentMax = std::clamp(ParseInt(val, parsed.groundDentMax), 1, 500);
            else if (key == "irockhitstobreak") parsed.rockHitsToBreak = ParseInt(val, parsed.rockHitsToBreak);
            else if (key == "frockunbreakablesize") parsed.rockUnbreakableSize = ParseFloat(val, parsed.rockUnbreakableSize);
            else if (key == "frockflakesize") parsed.rockFlakeSize = ParseFloat(val, parsed.rockFlakeSize);
            else if (key == "fshardlifetimesec") parsed.shardLifetimeSec = ParseFloat(val, parsed.shardLifetimeSec);
        }
        ClampSettings(parsed);
        std::scoped_lock lock(mutex_);
        settings_ = parsed;
        return true;
    }

    bool Config::LoadOverridesFromJsonString(const std::string& content)
    {
        if (content.empty()) {
            return false;
        }
        OverrideDatabase db{};

        // Extract "protectedEditorIds": [ ... ]
        if (auto pKey = content.find("\"protectedEditorIds\""); pKey != std::string::npos) {
            auto lb = content.find('[', pKey);
            auto rb = content.find(']', lb);
            if (lb != std::string::npos && rb != std::string::npos && rb > lb) {
                std::size_t cur = lb + 1;
                while (cur < rb) {
                    auto q1 = content.find('"', cur);
                    if (q1 == std::string::npos || q1 >= rb) break;
                    auto q2 = content.find('"', q1 + 1);
                    if (q2 == std::string::npos || q2 >= rb) break;
                    std::string item = ToLower(UnescapeJsonString(std::string_view(content).substr(q1 + 1, q2 - q1 - 1)));
                    if (!item.empty()) {
                        db.protectedEditorIds.push_back(std::move(item));
                    }
                    cur = q2 + 1;
                }
            }
        }

        // Extract "overrides": [ { ... }, ... ]
        if (auto oKey = content.find("\"overrides\""); oKey != std::string::npos) {
            auto lb = content.find('[', oKey);
            auto rb = content.rfind(']');
            if (lb != std::string::npos && rb != std::string::npos && rb > lb) {
                std::size_t cur = lb + 1;
                while (cur < rb) {
                    auto ob = content.find('{', cur);
                    if (ob == std::string::npos || ob >= rb) break;
                    auto cb = content.find('}', ob);
                    if (cb == std::string::npos || cb > rb) break;
                    const std::string obj = content.substr(ob + 1, cb - ob - 1);

                    CategoryOverrideRule rule{};
                    auto extractStr = [&](std::string_view field) -> std::string {
                        auto fk = obj.find(field);
                        if (fk == std::string::npos) return {};
                        auto col = obj.find(':', fk);
                        auto q1 = obj.find('"', col);
                        auto q2 = (q1 != std::string::npos) ? obj.find('"', q1 + 1) : std::string::npos;
                        if (q1 != std::string::npos && q2 != std::string::npos) {
                            return UnescapeJsonString(std::string_view(obj).substr(q1 + 1, q2 - q1 - 1));
                        }
                        return {};
                    };

                    rule.pattern = ToLower(extractStr("\"pattern\""));
                    const std::string cat = extractStr("\"category\"");
                    if (!cat.empty()) {
                        rule.kind = ParseKind(cat);
                    }
                    if (auto hk = obj.find("\"healthScale\""); hk != std::string::npos) {
                        if (auto col = obj.find(':', hk); col != std::string::npos) {
                            rule.healthScale = ParseFloat(std::string_view(obj).substr(col + 1), 1.0f);
                        }
                    }
                    if (!rule.pattern.empty()) {
                        db.rules.push_back(std::move(rule));
                    }
                    cur = cb + 1;
                }
            }
        }

        std::scoped_lock lock(mutex_);
        db.blacklistedModels = blacklist_;
        overrides_ = std::move(db);
        return true;
    }

    bool Config::SaveToDisk() const
    {
        std::scoped_lock lock(mutex_);
        std::error_code ec;
        if (iniPath_.has_parent_path()) {
            std::filesystem::create_directories(iniPath_.parent_path(), ec);
        }
        std::ofstream out(iniPath_, std::ios::binary | std::ios::trunc);
        if (!out) {
            return false;
        }
        const auto& s = settings_;
        auto b = [](bool v) { return v ? "true" : "false"; };

        out << "; Fluggegecheimen Configuration\n\n"
            << "[General]\n"
            << "bEnabled=" << b(s.enabled) << "\n"
            << "bEnableInInteriors=" << b(s.enableInInteriors) << "\n"
            << "bEnableInExteriors=" << b(s.enableInExteriors) << "\n"
            << "bPlayerOnly=" << b(s.playerOnly) << "\n"
            << "bRecursiveShardBreaking=" << b(s.recursiveShardBreaking) << "\n"
            << "iMaxRecursionDepth=" << s.maxRecursionDepth << "\n\n"
            << "bOneHitBreak=" << b(s.oneHitBreak) << "\n"
            << "[Categories]\n"
            << "bDestroyTrees=" << b(s.destroyTrees) << "\n"
            << "bDestroyBushes=" << b(s.destroyBushes) << "\n"
            << "bDestroyRocks=" << b(s.destroyRocks) << "\n"
            << "bDestroyFurniture=" << b(s.destroyFurniture) << "\n"
            << "bDestroyContainers=" << b(s.destroyContainers) << "\n"
            << "bDestroyClutter=" << b(s.destroyClutter) << "\n"
            << "bDestroyGenericStatics=" << b(s.destroyGenericStatics) << "\n"
            << "bDestroyFences=" << b(s.destroyFences) << "\n"
            << "bDestroyCarts=" << b(s.destroyCarts) << "\n"
            << "bDestroyHouseholdProps=" << b(s.destroyHouseholdProps) << "\n"
            << "bDestroyLightsAndSigns=" << b(s.destroyLightsAndSigns) << "\n"
            << "bDestroyNatureDebris=" << b(s.destroyNatureDebris) << "\n"
            << "bDestroyDungeonProps=" << b(s.destroyDungeonProps) << "\n"
            << "fHealthMultiplier=" << s.healthMultiplier << "\n"
            << "fTreeHP=" << s.treeHP << "\n"
            << "fBushHP=" << s.bushHP << "\n"
            << "fRockChipHP=" << s.rockChipHP << "\n"
            << "fFurnitureHP=" << s.furnitureHP << "\n"
            << "fContainerHP=" << s.containerHP << "\n"
            << "fPotteryHP=" << s.potteryHP << "\n"
            << "fGenericHP=" << s.genericHP << "\n"
            << "fTreeHealthMultiplier=" << s.treeHealthMultiplier << "\n"
            << "fBushHealthMultiplier=" << s.bushHealthMultiplier << "\n"
            << "fRockHealthMultiplier=" << s.rockHealthMultiplier << "\n"
            << "fWoodHealthMultiplier=" << s.woodHealthMultiplier << "\n"
            << "fPotteryHealthMultiplier=" << s.potteryHealthMultiplier << "\n"
            << "bBranchBreak=" << b(s.branchBreak) << "\n"
            << "bTreeBranchesSink=" << b(s.treeBranchesSink) << "\n"
            << "bDropSupportedItems=" << b(s.dropSupportedItems) << "\n"
            << "bBreakSupportedStatics=" << b(s.breakSupportedStatics) << "\n"
            << "bSignsHangOnPost=" << b(s.signsHangOnPost) << "\n"
            << "bLightsBreakWithSupport=" << b(s.lightsBreakWithSupport) << "\n"
            << "bSupportedObjectsFall=" << b(s.supportedObjectsFall) << "\n"
            << "iMaxFallenObjects=" << s.maxFallenObjects << "\n"
            << "fFallenObjectLifetimeSec=" << s.fallenObjectLifetimeSec << "\n"
            << "fPlantMinHeight=" << s.plantMinHeight << "\n"
            << "iMaxBranchPieces=" << s.maxBranchPieces << "\n"
            << "fTreeBranchShare=" << s.treeBranchShare << "\n\n"
            << "[Fracture]\n"
            << "iMinShards=" << s.minShards << "\n"
            << "iMaxShards=" << s.maxShards << "\n"
            << "iSubBreakShards=" << s.subBreakShards << "\n"
            << "iMaxShardTriangles=" << s.maxShardTriangles << "\n"
            << "fCutJitter=" << s.cutJitter << "\n"
            << "fCapUVScale=" << s.capUVScale << "\n"
            << "bEnableRockChipping=" << b(s.enableRockChipping) << "\n"
            << "iRockChipsPerHit=" << s.rockChipsPerHit << "\n"
            << "fRockChipSizeRatio=" << s.rockChipSizeRatio << "\n"
            << "fRockFullShatterSize=" << s.rockFullShatterSize << "\n"
            << "bRockFlakes=" << b(s.rockFlakes) << "\n"
            << "bRockDents=" << b(s.rockDents) << "\n"
            << "bGroundDents=" << b(s.groundDents) << "\n"
            << "fGroundDentRadius=" << s.groundDentRadius << "\n"
            << "iGroundDentMax=" << s.groundDentMax << "\n"
            << "iRockHitsToBreak=" << s.rockHitsToBreak << "\n"
            << "fRockUnbreakableSize=" << s.rockUnbreakableSize << "\n"
            << "fRockFlakeSize=" << s.rockFlakeSize << "\n\n"
            << "[Trees]\n"
            << "bLeaveTreeStump=" << b(s.leaveTreeStump) << "\n"
            << "fTrunkToppleForce=" << s.trunkToppleForce << "\n"
            << "bChopFallenTrunkIntoLogs=" << b(s.chopFallenTrunkIntoLogs) << "\n"
            << "bDropWoodLoot=" << b(s.dropWoodLoot) << "\n"
            << "iWoodPerTrunk=" << s.woodPerTrunk << "\n"
            << "iWoodPerLog=" << s.woodPerLog << "\n\n"
            << "[Physics]\n"
            << "iMaxActiveShards=" << s.maxActiveShards << "\n"
            << "iMaxShardsPerBreak=" << s.maxShardsPerBreak << "\n"
            << "iMaxBreaksPerFrame=" << s.maxBreaksPerFrame << "\n"
            << "fShardLifetimeSec=" << s.shardLifetimeSec << "\n"
            << "fShardMassScale=" << s.shardMassScale << "\n"
            << "fImpulseMultiplier=" << s.impulseMultiplier << "\n"
            << "fExplosionImpulseMultiplier=" << s.explosionImpulseMultiplier << "\n"
            << "fShardRestitution=" << s.shardRestitution << "\n"
            << "fShardFriction=" << s.shardFriction << "\n"
            << "bHitWobbleFeedback=" << b(s.hitWobbleFeedback) << "\n"
            << "bDebrisPassThroughPlayer=" << b(s.debrisPassThroughPlayer) << "\n"
            << "fShardSelfCollideDelay=" << s.shardSelfCollideDelay << "\n\n"
            << "[Gameplay]\n"
            << "bDropRockLoot=" << b(s.dropRockLoot) << "\n"
            << "bSpillContainerContents=" << b(s.spillContainerContents) << "\n"
            << "bPlayEffectsAndSounds=" << b(s.playEffectsAndSounds) << "\n"
            << "bPersistDestroyedAcrossSaves=" << b(s.persistDestroyedAcrossSaves) << "\n"
            << "fRespawnDays=" << s.respawnDays << "\n\n"
            << "[Filtering]\n"
            << "bProtectQuestRefs=" << b(s.protectQuestRefs) << "\n"
            << "bProtectNamedUniqueRefs=" << b(s.protectNamedUniqueRefs) << "\n"
            << "bProtectLoadDoors=" << b(s.protectLoadDoors) << "\n"
            << "bProtectPersistentRefs=" << b(s.protectPersistentRefs) << "\n"
            << "bProtectDisabledOrOwnedBed=" << b(s.protectDisabledOrOwnedBed) << "\n"
            << "fMaxObjectExtent=" << s.maxObjectExtent << "\n"
            << "fMinObjectExtent=" << s.minObjectExtent << "\n\n"
            << "[VR]\n"
            << "bVRPhysicalSwings=" << b(s.vrPhysicalSwings) << "\n"
            << "fVRSwingSpeed=" << s.vrSwingSpeed << "\n"
            << "fVRWeaponLengthScale=" << s.vrWeaponLengthScale << "\n\n"
            << "[UI]\n"
            << "iMenuVK=" << s.menuVK << "\n"
            << "iBlacklistVK=" << s.blacklistVK << "\n"
            << "bMenuRequireShift=" << b(s.menuRequireShift) << "\n"
            << "bMenuRequireCtrl=" << b(s.menuRequireCtrl) << "\n"
            << "bMenuRequireAlt=" << b(s.menuRequireAlt) << "\n"
            << "iLanguage=" << s.language << "\n"
            << "bDebugOverlay=" << b(s.debugOverlay) << "\n"
            << "bFreezeWatch=" << b(s.freezeWatch) << "\n";

        return out.good();
    }

    void Config::ResetToDefaults()
    {
        std::scoped_lock lock(mutex_);
        settings_ = Settings{};
    }

    Settings Config::GetSettings() const
    {
        std::scoped_lock lock(mutex_);
        return settings_;
    }

    void Config::SetSettings(const Settings& next)
    {
        Settings clamped = next;
        ClampSettings(clamped);
        std::scoped_lock lock(mutex_);
        settings_ = clamped;
    }

    OverrideDatabase Config::GetOverrides() const
    {
        std::scoped_lock lock(mutex_);
        return overrides_;
    }

    namespace
    {
        std::string NormalizeModelPath(std::string p)
        {
            p = ToLower(Trim(p));
            for (auto& c : p) {
                if (c == '/') c = '\\';
            }
            if (p.rfind("meshes\\", 0) == 0) {
                p.erase(0, 7);
            }
            return p;
        }
    }

    void Config::LoadBlacklistFromString(const std::string& content)
    {
        std::vector<std::string> list;
        std::size_t pos = 0;
        while (pos <= content.size()) {
            const auto nl = content.find('\n', pos);
            std::string line = content.substr(pos, nl == std::string::npos ? std::string::npos : nl - pos);
            pos = (nl == std::string::npos) ? content.size() + 1 : nl + 1;
            line = Trim(line);
            if (line.empty() || line[0] == '#' || line[0] == ';') {
                continue;
            }
            line = NormalizeModelPath(line);
            if (std::find(list.begin(), list.end(), line) == list.end()) {
                list.push_back(std::move(line));
            }
        }
        std::scoped_lock lock(mutex_);
        blacklist_ = list;
        overrides_.blacklistedModels = std::move(list);
    }

    bool Config::SaveBlacklistLocked() const
    {
        std::error_code ec;
        std::filesystem::create_directories(blacklistPath_.parent_path(), ec);
        std::ofstream out(blacklistPath_, std::ios::binary | std::ios::trunc);
        if (!out) {
            return false;
        }
        out << "# Fluggegecheimen model blacklist: one model path per line (relative to Data\\Meshes).\n"
            << "# Objects using these models never break. Edit by hand or via the Shift+Delete hotkey / Shift+F11 menu.\n";
        for (const auto& m : blacklist_) {
            out << m << "\n";
        }
        return static_cast<bool>(out);
    }

    bool Config::AddToBlacklist(const std::string& modelPath)
    {
        const std::string norm = NormalizeModelPath(modelPath);
        if (norm.empty()) {
            return false;
        }
        std::scoped_lock lock(mutex_);
        if (std::find(blacklist_.begin(), blacklist_.end(), norm) != blacklist_.end()) {
            return false;
        }
        blacklist_.push_back(norm);
        overrides_.blacklistedModels = blacklist_;
        SaveBlacklistLocked();
        return true;
    }

    bool Config::RemoveFromBlacklist(const std::string& modelPath)
    {
        const std::string norm = NormalizeModelPath(modelPath);
        std::scoped_lock lock(mutex_);
        const auto it = std::find(blacklist_.begin(), blacklist_.end(), norm);
        if (it == blacklist_.end()) {
            return false;
        }
        blacklist_.erase(it);
        overrides_.blacklistedModels = blacklist_;
        SaveBlacklistLocked();
        return true;
    }

    std::vector<std::string> Config::GetBlacklist() const
    {
        std::scoped_lock lock(mutex_);
        return blacklist_;
    }
}
