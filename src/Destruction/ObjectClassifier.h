#pragma once

#include "Config/Config.h"
#include "Geometry/FracturePlanner.h"

#include <cstdint>
#include <string>
#include <string_view>

namespace Fluggegecheimen
{
    // Pure FormType numeric constants matching RE::FormType without pulling Skyrim headers into Core
    enum class KnownFormType : std::uint8_t
    {
        Activator = 24,
        Armor = 26,
        Book = 27,
        Container = 28,
        Door = 29,
        Ingredient = 30,
        Light = 31,
        Misc = 32,
        Static = 34,
        MoveableStatic = 36,
        Tree = 38,
        Flora = 39,
        Furniture = 40,
        Weapon = 41,
        Potion = 46,
        ActorCharacter = 62
    };

    struct ObjectDescriptor
    {
        std::uint8_t  formType{ 0 };
        std::string   editorId;
        std::string   modelPath;
        std::string   displayName;
        float         diagonalExtent{ 100.0f };
        float         height{ -1.0f };  // object bounds height (OBND x scale), -1 = unknown
        bool          isInteriorCell{ false };
        bool          isActor{ false };
        bool          isQuestObject{ false };
        bool          isPersistentRef{ false };
        bool          isScriptedOrLinked{ false };  // has a Papyrus script, linked/activate/enable-parent refs or aliases
        bool          isLoadDoor{ false };
        bool          isDisabled{ false };
        bool          isOwnedBedOrStation{ false };
        bool          isImportantUnique{ false };
        bool          hasMesh3D{ true };
    };

    struct ClassificationResult
    {
        bool                   destructible{ false };
        Geom::DestructibleKind kind{ Geom::DestructibleKind::None };
        float                  maxHealth{ 100.0f };
        const char*            reason{ "" };
    };

    enum class SignRole : std::uint8_t
    {
        None,
        Board,  // hangs on something
        Post    // can hold boards
    };

    class ObjectClassifier
    {
    public:
        // Sizes are the model's own (unrotated) bounds. A post and its boards are separate objects that often share
        // a folder and name, so the shape decides. Posts need not be named like a sign: any tall, thin object is one.
        [[nodiscard]] static SignRole ClassifySign(std::string_view editorId, std::string_view modelPath,
                                                   float sizeX, float sizeY, float sizeZ);

        [[nodiscard]] static ClassificationResult Classify(
            const ObjectDescriptor& desc,
            const Settings&         settings,
            const OverrideDatabase& overrides);

        // Can other objects stand on this one? Not on a growing tree or bush: its bounds include the whole
        // crown, so everything under the branches would count as standing on it.
        [[nodiscard]] static bool CanSupportObjects(Geom::DestructibleKind kind, const std::string& modelPath);
    };
}
