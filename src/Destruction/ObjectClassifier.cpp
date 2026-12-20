#include "Destruction/ObjectClassifier.h"

#include <algorithm>
#include <cctype>
#include <sstream>

namespace Fluggegecheimen
{
    namespace
    {
        std::string ToLower(std::string_view sv)
        {
            std::string out{ sv };
            for (char& ch : out) {
                ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
            }
            return out;
        }

        // Like find(), but "urn" inside "furniture" is not an urn
        bool ContainsToken(std::string_view haystack, std::string_view token)
        {
            for (auto pos = haystack.find(token); pos != std::string_view::npos; pos = haystack.find(token, pos + 1)) {
                if (token != "urn" || pos == 0 || !haystack.substr(pos - 1).starts_with("furnitur")) {
                    return true;
                }
            }
            return false;
        }

        bool MatchesPipePattern(std::string_view haystack, std::string_view pipePattern)
        {
            std::size_t start = 0;
            while (start < pipePattern.size()) {
                const auto sep = pipePattern.find('|', start);
                const auto token = (sep == std::string_view::npos)
                                       ? pipePattern.substr(start)
                                       : pipePattern.substr(start, sep - start);
                if (!token.empty() && ContainsToken(haystack, token)) {
                    return true;
                }
                if (sep == std::string_view::npos) {
                    break;
                }
                start = sep + 1;
            }
            return false;
        }

        bool ContainsAny(std::string_view s, std::initializer_list<std::string_view> needles)
        {
            for (auto n : needles) {
                if (s.find(n) != std::string_view::npos) {
                    return true;
                }
            }
            return false;
        }
    }

    bool ObjectClassifier::CanSupportObjects(Geom::DestructibleKind kind, const std::string& modelPath)
    {
        if (kind == Geom::DestructibleKind::Bush) {
            return false;
        }
        if (kind != Geom::DestructibleKind::Tree) {
            return true;
        }
        // Tree records are also used for animated props (market stalls), and stumps and logs are flat enough
        return ContainsAny(ToLower(modelPath), { "architecture\\", "clutter\\", "furniture\\", "stump", "driftwood", "fallenlog", "treelog" });
    }

    SignRole ObjectClassifier::ClassifySign(std::string_view editorId, std::string_view modelPath,
                                            float sizeX, float sizeY, float sizeZ)
    {
        constexpr float kMinPostHeight = 80.0f;
        const float     wide = std::max(sizeX, sizeY);
        if (wide <= 0.0f && sizeZ <= 0.0f) {
            return SignRole::None;
        }
        std::string model = ToLower(modelPath);
        std::replace(model.begin(), model.end(), '/', '\\');
        const std::string edid = ToLower(editorId);
        const std::string names = edid + " " + model;
        const bool        isSign = ContainsAny(names, { "roadsign", "signpost", "shopsign", "signage", "sign0", "\\sign" });
        if (!isSign) {
            return (sizeZ >= kMinPostHeight && sizeZ >= wide * 2.0f) ? SignRole::Post : SignRole::None;
        }
        // Posts with arms are nearly as wide as tall
        if (sizeZ >= kMinPostHeight && sizeZ >= wide * 0.8f) {
            return SignRole::Post;
        }
        const auto        slash = model.rfind('\\');
        const std::string file = edid + " " + (slash == std::string::npos ? model : model.substr(slash + 1));
        if (sizeZ >= kMinPostHeight && ContainsAny(file, { "post", "pole", "pillar" })) {
            return SignRole::Post;
        }
        return SignRole::Board;
    }

    bool ObjectClassifier::IsTransientEffect(std::uint8_t formType)
    {
        if (formType >= static_cast<std::uint8_t>(KnownFormType::ProjectileMissile) &&
            formType <= static_cast<std::uint8_t>(KnownFormType::ProjectileBarrier)) {
            return true;
        }
        switch (static_cast<KnownFormType>(formType)) {
        case KnownFormType::Projectile:
        case KnownFormType::Hazard:
        case KnownFormType::EffectShader:
        case KnownFormType::Explosion:
        case KnownFormType::Debris:
        case KnownFormType::ArtObject:
        case KnownFormType::PlacedHazard:
            return true;
        default:
            return false;
        }
    }

    bool ObjectClassifier::IsDecorationBox(const Geom::Vec3& lo, const Geom::Vec3& hi, const Geom::Vec3& supportLo, const Geom::Vec3& supportHi)
    {
        constexpr float kSide = 8.0f;   // cloth hangs a little over the edge
        constexpr float kAbove = 40.0f;  // candle holders, busts
        return lo.x >= supportLo.x - kSide && hi.x <= supportHi.x + kSide && lo.y >= supportLo.y - kSide && hi.y <= supportHi.y + kSide &&
               lo.z >= supportLo.z + 2.0f && hi.z <= supportHi.z + kAbove;
    }

    ClassificationResult ObjectClassifier::Classify(
        const ObjectDescriptor& desc,
        const Settings&         settings,
        const OverrideDatabase& overrides)
    {
        if (!settings.enabled) {
            return { false, Geom::DestructibleKind::None, 0.0f, "ModDisabled" };
        }
        if (desc.isInteriorCell && !settings.enableInInteriors) {
            return { false, Geom::DestructibleKind::None, 0.0f, "InteriorDisabled" };
        }
        if (!desc.isInteriorCell && !settings.enableInExteriors) {
            return { false, Geom::DestructibleKind::None, 0.0f, "ExteriorDisabled" };
        }
        if (!desc.hasMesh3D) {
            return { false, Geom::DestructibleKind::None, 0.0f, "No3D" };
        }
        if (desc.isActor || desc.formType == static_cast<std::uint8_t>(KnownFormType::ActorCharacter)) {
            return { false, Geom::DestructibleKind::None, 0.0f, "ActorProtected" };
        }
        if (IsTransientEffect(desc.refFormType) || IsTransientEffect(desc.formType)) {
            return { false, Geom::DestructibleKind::None, 0.0f, "ProjectileOrEffect" };
        }
        if (desc.formType == static_cast<std::uint8_t>(KnownFormType::Light)) {
            return { false, Geom::DestructibleKind::None, 0.0f, "LightProtected" };
        }
        if (settings.protectQuestRefs && desc.isQuestObject) {
            return { false, Geom::DestructibleKind::None, 0.0f, "QuestObject" };
        }
        if (settings.protectLoadDoors && desc.isLoadDoor) {
            return { false, Geom::DestructibleKind::None, 0.0f, "LoadDoor" };
        }
        // Mods often place plain barrels or trees as persistent. Only persistent refs that something in the
        // game is tied to (script, links, aliases, enable parent) are protected.
        if (settings.protectPersistentRefs && desc.isPersistentRef && desc.isScriptedOrLinked) {
            return { false, Geom::DestructibleKind::None, 0.0f, "PersistentScripted" };
        }
        if (settings.protectDisabledOrOwnedBed && (desc.isDisabled || desc.isOwnedBedOrStation)) {
            return { false, Geom::DestructibleKind::None, 0.0f, "DisabledOrWorkstation" };
        }
        if (settings.protectNamedUniqueRefs && desc.isImportantUnique) {
            return { false, Geom::DestructibleKind::None, 0.0f, "UniqueRef" };
        }

        const std::string lowEdid = ToLower(desc.editorId);
        const std::string lowModel = ToLower(desc.modelPath);
        const std::string combined = lowEdid + " " + lowModel + " " + ToLower(desc.displayName);

        if (!overrides.blacklistedModels.empty()) {
            std::string normModel = lowModel;
            for (auto& c : normModel) {
                if (c == '/') c = '\\';
            }
            if (normModel.rfind("meshes\\", 0) == 0) {
                normModel.erase(0, 7);
            }
            for (const auto& bl : overrides.blacklistedModels) {
                if (!bl.empty() && normModel == bl) {
                    return { false, Geom::DestructibleKind::None, 0.0f, "Blacklisted" };
                }
            }
        }

        // Extra prop groups (fences, carts, household props, lights/signs, nature debris, dungeon props).
        // They often sit under architecture\ or dungeons\ and carry names like "...Wall", so they skip the
        // architecture protection; quest/persistent/unique protection above still applies. Each group has
        // its own toggle so it can be switched off while debugging.
        struct ExtraGroup
        {
            bool                                    Settings::*flag;
            std::initializer_list<std::string_view> words;
            Geom::DestructibleKind                  kind;
        };
        using DK = Geom::DestructibleKind;
        static const ExtraGroup kExtraGroups[] = {
            { &Settings::destroyFences, { "fence", "railing" }, DK::Furniture },
            { &Settings::destroyCarts, { "farmcart", "cart01", "cart02", "cart\\", "\\cart", "wagon", "wheelbarrow", "handcart",
                                         "carriagecart", "carriage01", "carriagebroken", "brokencart", "rowboat", "boat0", "boat\\", "canoe", "sled" }, DK::Furniture },
            { &Settings::destroyHouseholdProps, { "sack", "basket", "weaponrack", "shieldrack", "rack0", "bucket", "shelf", "drawer", "endtable", "nightstand", "stool",
                                                   "dresser", "wardrobe", "cupboard", "loom", "spinningwheel", "haybale", "hay0", "firewood",
                                                   "woodpile", "logpile", "plank", "keg", "tub0", "vase", "jug", "lute", "drum0", "birdcage",
                                                   "trainingdummy", "practicedummy", "dummy0", "archerytarget", "target0", "fishingnet", "netting", "scaffold" }, DK::Furniture },
            { &Settings::destroyLightsAndSigns, { "lantern", "torchstand", "sconce", "brazier", "signpost", "shopsign", "roadsign", "sign0", "\\sign", "banner", "flagpole", "standingtorch", "candlestand" }, DK::Furniture },
            { &Settings::destroyNatureDebris, { "fallenlog", "treelog", "log0", "stump", "driftwood", "deadbranch", "branch0" }, DK::Furniture },
            { &Settings::destroyNatureDebris, { "mushroom", "shroom", "cobweb", "spiderweb", "web0" }, DK::Bush },
            { &Settings::destroyNatureDebris, { "bone", "skull", "ribcage", "antler", "beehive", "nest0", "birdnest" }, DK::Pottery },
            { &Settings::destroyNatureDebris, { "icicle", "icechunk", "iceshard", "stalagmite", "stalactite", "crystal", "geode", "gravestone", "tombstone", "rubble" }, DK::Rock },
            { &Settings::destroyDungeonProps, { "dwepipe", "dwemerpipe", "pipe0", "grate", "coffin", "sarcophaguslid", "woodenbarricade", "barricade", "debrispile" }, DK::GenericProp },
        };
        const std::string edidAndModel = lowEdid + " " + lowModel;
        const ExtraGroup* extraGroup = nullptr;
        for (const auto& g : kExtraGroups) {
            if (ContainsAny(edidAndModel, g.words)) {
                extraGroup = &g;
                break;
            }
        }
        if (extraGroup && !(settings.*(extraGroup->flag))) {
            return { false, extraGroup->kind, 0.0f, "CategoryDisabled" };
        }
        const bool isFenceOrCart = (extraGroup != nullptr);

        // Plants are never architecture ("Mountain" in the protected words caught MountainFlower)
        const bool isPlantAsset = ContainsAny(lowModel, { "landscape\\trees\\", "landscape\\plants\\", "\\plants\\", "\\trees\\" }) ||
                                  desc.formType == static_cast<std::uint8_t>(KnownFormType::Tree) ||
                                  desc.formType == static_cast<std::uint8_t>(KnownFormType::Flora);
        // Protected by its name or folder only (a table runner lies in architecture\whiterun), but what it lay on is gone
        bool isOrphan = false;
        for (const auto& prot : overrides.protectedEditorIds) {
            if (isFenceOrCart || isPlantAsset) {
                break;
            }
            if (!prot.empty() && (lowEdid.find(prot) != std::string::npos || lowModel.find(prot) != std::string::npos)) {
                if (desc.isDecorationOnBroken) {
                    isOrphan = true;
                    break;
                }
                return { false, Geom::DestructibleKind::None, 0.0f, "ProtectedArchitecture" };
            }
        }

        if (ContainsAny(lowModel, { "architecture\\", "landscape\\", "dungeons\\", "clutter\\quest" })) {
            const bool isNaturalVegetation = ContainsAny(lowModel, { "landscape\\trees\\", "landscape\\plants\\" }) ||
                desc.formType == static_cast<std::uint8_t>(KnownFormType::Tree) ||
                desc.formType == static_cast<std::uint8_t>(KnownFormType::Flora);
            const bool isDestructibleAsset = ContainsAny(lowModel, {
                "barrel", "crate", "table", "chair", "bench", "pot", "urn",
                "rock", "boulder", "cliff", "shrub", "bush", "fern", "thicket",
                "bramble", "heather", "juniper", "briar", "clover", "gorse",
                "pine", "aspen", "birch", "deadwood"
            });
            if (!isNaturalVegetation && !isDestructibleAsset && !isFenceOrCart) {
                if (!desc.isDecorationOnBroken) {
                    return { false, Geom::DestructibleKind::None, 0.0f, "ArchitectureMesh" };
                }
                isOrphan = true;
            }
        }

        if (desc.diagonalExtent < settings.minObjectExtent) {
            return { false, Geom::DestructibleKind::None, 0.0f, "TooSmall" };
        }
        if (desc.diagonalExtent > settings.maxObjectExtent &&
            desc.formType != static_cast<std::uint8_t>(KnownFormType::Tree)) {
            return { false, Geom::DestructibleKind::None, 0.0f, "TooLarge" };
        }

        // Category detection
        Geom::DestructibleKind kind = Geom::DestructibleKind::GenericProp;
        float overrideHealthScale = 1.0f;
        bool matchedOverride = false;

        for (const auto& rule : overrides.rules) {
            if (MatchesPipePattern(combined, rule.pattern)) {
                kind = rule.kind;
                overrideHealthScale = rule.healthScale;
                matchedOverride = true;
                break;
            }
        }

        const bool looksLikeBush = ContainsAny(combined, {
            "shrub", "bush", "fern", "thicket", "bramble", "heather", "juniper",
            "flora", "briar", "clover", "gorse", "snowberry", "nightshade",
            "deathbell", "thistle", "lavender", "tundracotton", "mountainflower",
            "canis", "jazbay", "plants\\"
        });

        if (extraGroup && (!matchedOverride || kind == Geom::DestructibleKind::GenericProp)) {
            kind = extraGroup->kind;
            matchedOverride = true;
        }

        if (!matchedOverride) {
            switch (static_cast<KnownFormType>(desc.formType)) {
            case KnownFormType::Flora:
                kind = Geom::DestructibleKind::Bush;
                break;
            case KnownFormType::Tree:
                kind = looksLikeBush ? Geom::DestructibleKind::Bush : Geom::DestructibleKind::Tree;
                break;
            case KnownFormType::Container:
                kind = Geom::DestructibleKind::Container;
                break;
            case KnownFormType::Furniture:
                kind = Geom::DestructibleKind::Furniture;
                break;
            case KnownFormType::Static:
            case KnownFormType::MoveableStatic:
            case KnownFormType::Activator:
                if (looksLikeBush) {
                    kind = Geom::DestructibleKind::Bush;
                } else if (ContainsAny(combined, { "tree", "pine", "aspen", "birch", "cypress", "deadwood", "trees\\" })) {
                    kind = Geom::DestructibleKind::Tree;
                } else if (ContainsAny(combined, { "rock", "boulder", "stone", "ore", "stalagmite", "cliff" })) {
                    kind = Geom::DestructibleKind::Rock;
                } else if (ContainsAny(combined, { "barrel", "crate", "keg", "cask", "chest" })) {
                    kind = Geom::DestructibleKind::Container;
                } else if (ContainsToken(combined, "urn") || ContainsAny(combined, { "pot", "vase", "jug", "bottle", "goblet", "bowl" })) {
                    kind = Geom::DestructibleKind::Pottery;
                } else if (ContainsAny(combined, { "table", "chair", "bench", "stool", "shelf", "cabinet", "wardrobe", "furniture\\" })) {
                    kind = Geom::DestructibleKind::Furniture;
                } else {
                    kind = Geom::DestructibleKind::GenericProp;
                }
                break;
            case KnownFormType::Misc:
            case KnownFormType::Potion:
            case KnownFormType::Book:
            case KnownFormType::Ingredient:
            case KnownFormType::Weapon:
            case KnownFormType::Armor:
                if (ContainsToken(combined, "urn") || ContainsAny(combined, { "pot", "vase", "jug", "bottle", "goblet", "bowl", "plate" })) {
                    kind = Geom::DestructibleKind::Pottery;
                } else {
                    kind = Geom::DestructibleKind::GenericProp;
                }
                break;
            case KnownFormType::Door:
                kind = Geom::DestructibleKind::Furniture;
                break;
            default:
                kind = Geom::DestructibleKind::GenericProp;
                break;
            }
        }

        if (isOrphan && !matchedOverride) {
            kind = Geom::DestructibleKind::GenericProp;  // its name says where it belongs, not what it is
        }

        // Check category toggles (promote bush-named Tree overrides so shrubs don't spawn huge tree stumps)
        if (kind == Geom::DestructibleKind::Tree && looksLikeBush) {
            kind = Geom::DestructibleKind::Bush;
        }
        switch (kind) {
        case Geom::DestructibleKind::None:
            return { false, Geom::DestructibleKind::None, 0.0f, "OverrideDisabled" };
        case Geom::DestructibleKind::Tree:
            if (!settings.destroyTrees) return { false, kind, 0.0f, "CategoryDisabled" };
            break;
        case Geom::DestructibleKind::Bush:
            if (!settings.destroyBushes) return { false, kind, 0.0f, "CategoryDisabled" };
            // Low plants (grass tufts, small flowers) stay: optional height threshold
            if (settings.plantMinHeight > 0.0f && desc.height >= 0.0f && desc.height < settings.plantMinHeight) {
                return { false, kind, 0.0f, "PlantTooLow" };
            }
            break;
        case Geom::DestructibleKind::Rock:
            if (!settings.destroyRocks) return { false, kind, 0.0f, "CategoryDisabled" };
            break;
        case Geom::DestructibleKind::Furniture:
            if (!settings.destroyFurniture) return { false, kind, 0.0f, "CategoryDisabled" };
            break;
        case Geom::DestructibleKind::Container:
            if (!settings.destroyContainers) return { false, kind, 0.0f, "CategoryDisabled" };
            break;
        case Geom::DestructibleKind::Pottery:
            if (!settings.destroyClutter) return { false, kind, 0.0f, "CategoryDisabled" };
            break;
        case Geom::DestructibleKind::GenericProp:
            if (static_cast<KnownFormType>(desc.formType) == KnownFormType::Misc) {
                if (!settings.destroyClutter) return { false, kind, 0.0f, "CategoryDisabled" };
            } else {
                if (!settings.destroyGenericStatics) return { false, kind, 0.0f, "CategoryDisabled" };
            }
            break;
        }

        // Health per category (absolute, set in the menu)
        float baseHp = settings.genericHP;
        switch (kind) {
        case Geom::DestructibleKind::Tree: baseHp = settings.treeHP; break;
        case Geom::DestructibleKind::Bush: baseHp = settings.bushHP; break;
        case Geom::DestructibleKind::Rock: baseHp = settings.rockChipHP; break;
        case Geom::DestructibleKind::Furniture: baseHp = settings.furnitureHP; break;
        case Geom::DestructibleKind::Container: baseHp = settings.containerHP; break;
        case Geom::DestructibleKind::Pottery: baseHp = settings.potteryHP; break;
        default: break;
        }

        const float finalHp = std::max(1.0f, baseHp * settings.healthMultiplier * overrideHealthScale);
        return { true, kind, finalHp, "OK" };
    }
}
