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
        Scroll = 23,
        Activator = 24,
        Armor = 26,
        Book = 27,
        Container = 28,
        Door = 29,
        Ingredient = 30,
        Light = 31,
        Misc = 32,
        Apparatus = 33,
        Static = 34,
        MoveableStatic = 36,
        Tree = 38,
        Flora = 39,
        Furniture = 40,
        Weapon = 41,
        Ammo = 42,
        KeyMaster = 45,
        Potion = 46,
        Note = 48,
        SoulGem = 52,
        ActorCharacter = 62,

        // Things in flight and passing effects. The first group are base objects, the second placed references.
        Projectile = 0x32,
        Hazard = 0x33,
        EffectShader = 0x55,
        Explosion = 0x57,  // both the base object and the live explosion
        Debris = 0x58,
        ArtObject = 0x7D,
        ProjectileMissile = 0x3F,  // first of the projectile references: missile, arrow, grenade, beam, flame, cone, barrier
        ProjectileBarrier = 0x45,  // last of them
        PlacedHazard = 0x46
    };

    struct ObjectDescriptor
    {
        std::uint8_t  formType{ 0 };     // of the base object
        std::uint8_t  refFormType{ 0 };  // of the reference itself: a flying arrow is not a plain reference
        std::string   editorId;
        std::string   modelPath;
        std::string   displayName;
        float         diagonalExtent{ 100.0f };
        float         height{ -1.0f };  // object bounds height (OBND x scale), -1 = unknown
        bool          isInteriorCell{ false };
        bool          isActor{ false };
        bool          isQuestObject{ false };
        bool          isPersistentRef{ false };
        bool          isCreatedInGame{ false };  // placed while playing (form ID 0xFF...), by a script or by dropping it
        bool          isScriptedOrLinked{ false };  // has a Papyrus script, linked/activate/enable-parent refs or aliases
        bool          isLoadDoor{ false };
        bool          isDisabled{ false };
        bool          isOwnedBedOrStation{ false };
        bool          isImportantUnique{ false };
        bool          hasMesh3D{ true };
        bool          isLightOnBroken{ false };  // a torch or candle whose support just broke: it cannot stay in the air
        bool          isFalling{ false };  // lost its support and falls in one piece: only the protections count
        bool          isDecorationOnBroken{ false };  // lies wholly on an object that just broke (see IsDecorationBox)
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

    enum class LightRole : std::uint8_t
    {
        None,
        Fixture,  // a torch, candle, sconce or lantern
        Flame     // fire, smoke or glow placed on one as an object of its own
    };

    enum class Attachment : std::uint8_t
    {
        None,
        Rests,   // stands on it
        Mounted  // hangs on its side, or just above it
    };

    class ObjectClassifier
    {
    public:
        [[nodiscard]] static LightRole ClassifyLight(std::uint8_t formType, std::string_view editorId, std::string_view modelPath);

        // How a small object is held by a bigger one, going by their world boxes. What stands on the same floor is not.
        [[nodiscard]] static Attachment ClassifyAttachment(const Geom::Vec3& lo, const Geom::Vec3& hi,
                                                           const Geom::Vec3& supportLo, const Geom::Vec3& supportHi);

        // World boxes of objects standing at an angle are much wider than the objects. Is this point, given in the
        // object's own space, really over or in its footprint? False without bounds.
        [[nodiscard]] static bool IsInFootprint(const Geom::Vec3& local, const Geom::Vec3& boundMin, const Geom::Vec3& boundMax, float margin);

        // Where does the bottom of something over an object's footprint lie, measured against the object's box?
        // On: on its top or on a board inside it. AtBottom: at its very bottom, where a shelf's lowest board can
        // lie below the size its record gives, but the floor beside it lies too. None: above it, or under it.
        enum class RestHeight : std::uint8_t { None, On, AtBottom };
        [[nodiscard]] static RestHeight ClassifyRestHeight(float bottomZ, float supportLoZ, float supportHiZ);

        // Does a flame at this point belong to the object in this box?
        [[nodiscard]] static bool IsFlameOf(const Geom::Vec3& flame, const Geom::Vec3& lo, const Geom::Vec3& hi, bool isFixture);

        // Sizes are the model's own (unrotated) bounds. A post and its boards are separate objects that often share
        // a folder and name, so the shape decides. Posts need not be named like a sign: any tall, thin object is one.
        [[nodiscard]] static SignRole ClassifySign(std::string_view editorId, std::string_view modelPath,
                                                   float sizeX, float sizeY, float sizeZ);

        [[nodiscard]] static ClassificationResult Classify(
            const ObjectDescriptor& desc,
            const Settings&         settings,
            const OverrideDatabase& overrides);

        // Does this box lie on or in the other one, without reaching out of it? Walls and floors do reach out.
        [[nodiscard]] static bool IsDecorationBox(const Geom::Vec3& lo, const Geom::Vec3& hi, const Geom::Vec3& supportLo, const Geom::Vec3& supportHi);

        // Does an object that lost its support fall in one piece? Cloth and big things break instead. size = its world box.
        // Something one can carry: a weapon, armor, a book, a potion and so on, but not ammunition
        [[nodiscard]] static bool IsLooseItem(std::uint8_t formType);
        [[nodiscard]] static bool FallsWhole(std::string_view editorId, std::string_view modelPath, const Geom::Vec3& size);

        // A projectile, explosion, hazard or effect: the game owns these and deletes them itself
        [[nodiscard]] static bool IsTransientEffect(std::uint8_t formType);

        // Can other objects stand on this one? Not on a growing tree or bush: its bounds include the whole
        // crown, so everything under the branches would count as standing on it.
        [[nodiscard]] static bool CanSupportObjects(Geom::DestructibleKind kind, const std::string& modelPath);
    };
}
