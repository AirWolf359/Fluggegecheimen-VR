#include "Destruction/HitDetector.h"
#include "Debug/FreezeWatch.h"
#include "Engine/GroundDents.h"
#include "Config/Config.h"

#include "Config/Config.h"
#include "Destruction/DestructionController.h"
#include "Physics/ShardManager.h"

#include <algorithm>
#include <cmath>

namespace Fluggegecheimen
{
    namespace
    {
        Geom::Vec3 ToGeom(const RE::NiPoint3& p) noexcept
        {
            return { p.x, p.y, p.z };
        }

#if defined(EXCLUSIVE_SKYRIM_VR)
        const RE::NiNode* GetHmdNode(RE::PlayerCharacter* player) noexcept
        {
            const auto* nodes = player ? player->GetVRNodeData() : nullptr;
            return nodes ? nodes->HmdNode.get() : nullptr;
        }
#endif

        Geom::Vec3 GetPlayerAimDir(RE::PlayerCharacter* player) noexcept
        {
#if defined(EXCLUSIVE_SKYRIM_VR)
            if (const auto* hmd = GetHmdNode(player)) {
                const auto       fwd = hmd->world.rotate.GetVectorY();
                const Geom::Vec3 v{ fwd.x, fwd.y, fwd.z };
                if (v.IsFinite() && v.LengthSq() > 1e-4f) {
                    return v.Normalized();
                }
            }
#endif
            if (const auto* cam = RE::PlayerCamera::GetSingleton(); cam && cam->cameraRoot) {
                // In Skyrim NiCamera/PlayerCamera world matrix, column 1 (Y axis) points forward
                const auto forward = cam->cameraRoot->world.rotate.GetVectorY();
                const Geom::Vec3 v{ forward.x, forward.y, forward.z };
                if (v.LengthSq() > 1e-4f) {
                    return v.Normalized();
                }
            }
            const float yaw = player->GetAngleZ();
            const float pitch = player->GetAngleX();
            return Geom::Vec3{
                std::sin(yaw) * std::cos(pitch),
                std::cos(yaw) * std::cos(pitch),
                -std::sin(pitch)
            }.Normalized();
        }

        float ComputePlayerMeleeDamage(RE::PlayerCharacter* player, bool isPowerOrBash)
        {
            float baseDmg = 24.0f;
            if (const auto* weap = player->GetEquippedObject(false) ? player->GetEquippedObject(false)->As<RE::TESObjectWEAP>() : nullptr) {
                baseDmg = std::max<float>(static_cast<float>(weap->attackDamage), 10.0f);
                const auto wtype = weap->GetWeaponType();
                if (wtype == RE::WEAPON_TYPE::kTwoHandAxe || wtype == RE::WEAPON_TYPE::kTwoHandSword) {
                    baseDmg *= 1.45f;
                }
            } else if (const auto* leftWeap = player->GetEquippedObject(true) ? player->GetEquippedObject(true)->As<RE::TESObjectWEAP>() : nullptr) {
                baseDmg = std::max<float>(static_cast<float>(leftWeap->attackDamage), 10.0f);
            }
            if (isPowerOrBash) {
                baseDmg *= 1.65f;
            }
            return std::clamp(baseDmg, 10.0f, 350.0f);
        }
    }

#if defined(EXCLUSIVE_SKYRIM_VR)
    namespace
    {
        struct VRWeapon
        {
            bool              valid{ false };
            bool              bash{ false };
            float             damage{ 0.0f };
            RE::FormID        form{ 0 };
            const RE::NiNode* node{ nullptr };  // grip; its Y axis points along the weapon
            float             length{ 0.0f };
        };

        // What this controller can strike with. Bows, staves, spells and torches are left out.
        VRWeapon GetVRWeapon(RE::PlayerCharacter* player, const RE::VR_NODE_DATA& nodes, bool isLeft)
        {
            VRWeapon   out{};
            const bool offhand = isLeft != RE::BSOpenVRControllerDevice::IsLeftHandedMode();
            const auto* mainForm = player->GetEquippedObject(false);
            const auto* mainWeap = mainForm ? mainForm->As<RE::TESObjectWEAP>() : nullptr;
            if (offhand && mainWeap) {
                switch (mainWeap->GetWeaponType()) {
                case RE::WEAPON_TYPE::kTwoHandSword:
                case RE::WEAPON_TYPE::kTwoHandAxe:
                case RE::WEAPON_TYPE::kBow:
                case RE::WEAPON_TYPE::kCrossbow:
                    return out;  // this hand only supports the weapon in the other one
                default:
                    break;
                }
            }
            const auto* form = offhand ? player->GetEquippedObject(true) : mainForm;
            const auto* weap = form ? form->As<RE::TESObjectWEAP>() : nullptr;
            out.form = form ? form->GetFormID() : 0;
            out.node = isLeft ? nodes.LeftMeleeWeaponOffsetNode.get() : nodes.RightMeleeWeaponOffsetNode.get();

            if (!form || (weap && weap->GetWeaponType() == RE::WEAPON_TYPE::kHandToHandMelee)) {
                out.length = 10.0f;
                out.damage = 12.0f;
            } else if (weap) {
                const auto type = weap->GetWeaponType();
                if (type == RE::WEAPON_TYPE::kBow || type == RE::WEAPON_TYPE::kCrossbow || type == RE::WEAPON_TYPE::kStaff) {
                    return out;
                }
                // Weapon models start at the grip and run along +Y; fall back to a sword if the form has no bounds
                const float modelLength = static_cast<float>(weap->boundData.boundMax.y);
                out.length = modelLength > 5.0f ? std::clamp(modelLength, 20.0f, 160.0f) : 75.0f;
                out.damage = std::max(static_cast<float>(weap->attackDamage), 10.0f);
                if (type == RE::WEAPON_TYPE::kTwoHandAxe || type == RE::WEAPON_TYPE::kTwoHandSword) {
                    out.damage *= 1.45f;
                }
            } else if (form->Is(RE::FormType::Armor)) {
                out.node = isLeft ? nodes.LeftShieldOffsetNode.get() : nodes.RightShieldOffsetNode.get();
                out.length = 10.0f;
                out.damage = 15.0f;
                out.bash = true;
            } else {
                return out;
            }
            out.valid = out.node != nullptr;
            return out;
        }
    }

    void HitDetector::PollVRSwings(float deltaSeconds)
    {
        const auto settings = Config::GetSingleton().GetSettings();
        auto*      player = RE::PlayerCharacter::GetSingleton();
        auto*      ui = RE::UI::GetSingleton();
        auto*      nodes = player ? player->GetVRNodeData() : nullptr;
        auto*      cell = player ? player->GetParentCell() : nullptr;
        auto*      world = cell ? cell->GetbhkWorld() : nullptr;
        if (!settings.enabled || !settings.vrPhysicalSwings || !nodes || !nodes->RoomNode || !world || !player->Get3D() ||
            !ui || ui->GameIsPaused() || !player->AsActorState() || !player->AsActorState()->IsWeaponDrawn()) {
            for (auto& hand : vrHands_) {
                hand.tracker.Reset();
            }
            return;
        }

        const RE::NiTransform room = nodes->RoomNode->world;
        const RE::NiTransform toRoom = room.Invert();
        const auto            ToWorld = [&room](const Geom::Vec3& p) { return ToGeom(room * RE::NiPoint3{ p.x, p.y, p.z }); };

        for (std::size_t i = 0; i < vrHands_.size(); ++i) {
            auto&          hand = vrHands_[i];
            const VRWeapon weapon = GetVRWeapon(player, *nodes, i == 1);
            if (!weapon.valid || weapon.form != hand.equipped) {
                hand.tracker.Reset();
                hand.equipped = weapon.form;
                if (!weapon.valid) {
                    continue;
                }
            }

            const auto&        tf = weapon.node->world;
            const RE::NiPoint3 forward = tf.rotate.GetVectorY();
            const RE::NiPoint3 gripNi = tf.translate;
            const RE::NiPoint3 tipNi = gripNi + forward * (weapon.length * tf.scale * settings.vrWeaponLengthScale);
            const Geom::Vec3   grip = ToGeom(gripNi);
            const Geom::Vec3   tip = ToGeom(tipNi);

            const auto frame = hand.tracker.Update(ToGeom(toRoom * gripNi), ToGeom(toRoom * tipNi), deltaSeconds, settings.vrSwingSpeed);
            if (!frame.valid) {
                continue;
            }
            if (frame.speed >= settings.vrSwingSpeed * 0.5f) {
                vrStrikePoint_ = Geom::Lerp(grip, tip, 0.7f);
                vrStrikeTime_ = std::chrono::steady_clock::now();
            }
            if (!frame.strike) {
                continue;
            }

            const Geom::Vec3 dir = ToGeom(room.rotate * RE::NiPoint3{ frame.dir.x, frame.dir.y, frame.dir.z }).Normalized();
            const float      damage = std::clamp(weapon.damage * std::clamp(frame.speed / settings.vrSwingSpeed, 1.0f, 1.75f), 10.0f, 350.0f);
            // Last frame's positions are re-placed with this frame's room, so moving or turning adds no sweep
            if (SweepVRWeapon(player, world, ToWorld(frame.prevGrip), ToWorld(frame.prevTip), grip, tip, dir, damage, weapon.bash)) {
                hand.tracker.NotifyHit();
            }
        }
    }

    bool HitDetector::SweepVRWeapon(RE::PlayerCharacter* player, RE::bhkWorld* world, const Geom::Vec3& prevGrip, const Geom::Vec3& prevTip,
                                    const Geom::Vec3& grip, const Geom::Vec3& tip, const Geom::Vec3& dir, float damage, bool isBash)
    {
        auto& controller = DestructionController::GetSingleton();
        const auto TryHit = [&](ImpactEvent& impact) {
            if (!impact.targetShardBody && !(impact.targetRef && controller.ClassifyReference(impact.targetRef).destructible)) {
                return false;
            }
            impact.hitDirWorld = dir;  // objects break along the swing, not along the probing ray
            impact.source = isBash ? "vr-bash" : "vr-swing";
            controller.ProcessImpact(impact);
            return true;
        };

        // Along the weapon first (gives the entry point when the blade is already inside), then the path its points took
        {
            ImpactEvent impact{};
            if (CastSingleWorldRay(world, grip, grip + (tip - grip) * 1.08f, impact, damage, true, false) && TryHit(impact)) {
                return true;
            }
        }
        for (const float t : { 1.0f, 0.7f, 0.4f }) {
            ImpactEvent      impact{};
            const Geom::Vec3 from = Geom::Lerp(prevGrip, prevTip, t) - dir * 4.0f;
            const Geom::Vec3 to = Geom::Lerp(grip, tip, t) + dir * 8.0f;
            if (CastSingleWorldRay(world, from, to, impact, damage, true, false) && TryHit(impact)) {
                return true;
            }
        }
        // Bushes have no collision. This walks the loaded references, so only one ray per frame does it.
        ImpactEvent impact{};
        return FindZeroCollisionTargetAlongRay(player, grip, grip + (tip - grip) * 1.08f, 1.0f, impact, damage, true, false) && TryHit(impact);
    }
#endif

    HitDetector& HitDetector::GetSingleton()
    {
        static HitDetector instance;
        return instance;
    }

    void HitDetector::RegisterSinks()
    {
        if (auto* holder = RE::ScriptEventSourceHolder::GetSingleton()) {
            holder->AddEventSink<RE::TESHitEvent>(this);
            holder->AddEventSink<RE::TESSpellCastEvent>(this);
        }
        if (auto* player = RE::PlayerCharacter::GetSingleton()) {
            if (!playerSinkAttached_) {
                playerSinkAttached_ = player->AddAnimationGraphEventSink(this);
            }
        }
    }

    void HitDetector::ResetTracking()
    {
        std::scoped_lock lock(mutex_);
        playerSinkAttached_ = false;
        meleeCooldown_ = 0.0f;
        pendingMeleeSweep_.store(false);
        pendingProjWindow_.store(false);
        pendingShoutSweep_.store(false);
        {
            std::scoped_lock hitsLock(pendingHitsMutex_);
            pendingHits_.clear();
        }
        explosionScanAccumulator_ = 0.0f;
        activeProjWindowSec_ = 0.0f;
        projScanAccumulator_ = 0.0f;
        trackedProjectiles_.clear();
        seenExplosions_.clear();
#if defined(EXCLUSIVE_SKYRIM_VR)
        for (auto& hand : vrHands_) {
            hand.tracker.Reset();
        }
#endif
    }

    RE::BSEventNotifyControl HitDetector::ProcessEvent(
        const RE::BSAnimationGraphEvent* a_event,
        RE::BSTEventSource<RE::BSAnimationGraphEvent>*)
    {
        if (!a_event || !a_event->tag.c_str()) {
            return RE::BSEventNotifyControl::kContinue;
        }
        const std::string_view tag = a_event->tag.c_str();
        const bool isSwing = (tag == "weaponSwing" || tag == "weaponLeftSwing" ||
                              tag == "Collision_AttackStart" || tag == "PowerAttack_Start_end" ||
                              tag == "bashRelease");
        // Breaking objects touches Havok, the scene graph and forms: done on the main thread in PollMainUpdate.
        if (isSwing) {
#if defined(EXCLUSIVE_SKYRIM_VR)
            // Some VR combat mods play attack animations; the swing itself is tracked from the controllers, and a
            // sweep from the headset would break whatever the player happens to look at.
            if (Config::GetSingleton().GetSettings().vrPhysicalSwings) {
                return RE::BSEventNotifyControl::kContinue;
            }
#endif
            pendingMeleeSweep_.store(true);
        } else if (tag == "BowRelease") {
            pendingProjWindow_.store(true);
        }
        return RE::BSEventNotifyControl::kContinue;
    }

    RE::BSEventNotifyControl HitDetector::ProcessEvent(
        const RE::TESHitEvent* a_event,
        RE::BSTEventSource<RE::TESHitEvent>*)
    {
        const Debug::FreezeWatch::Scope watch(Debug::FreezeWatch::Place::HitEvent, "hit event");
        if (!a_event || !a_event->target) {
            return RE::BSEventNotifyControl::kContinue;
        }
        auto* target = a_event->target.get();
        if (!target || target->Is(RE::FormType::ActorCharacter)) {
            return RE::BSEventNotifyControl::kContinue;
        }
        // A hit with no weapon, spell or projectile is a body bump, not an attack
        if (a_event->source == 0 && a_event->projectile == 0) {
            return RE::BSEventNotifyControl::kContinue;
        }

        const auto settings = Config::GetSingleton().GetSettings();
        if (!settings.enabled) {
            return RE::BSEventNotifyControl::kContinue;
        }

        const bool byPlayer = (a_event->cause && a_event->cause->IsPlayerRef());
        if (settings.playerOnly && !byPlayer) {
            return RE::BSEventNotifyControl::kContinue;
        }

        ImpactEvent ev{};
        ev.hitPointWorld = ToGeom(target->GetPosition());
        if (a_event->cause) {
            ev.hitDirWorld = (ev.hitPointWorld - ToGeom(a_event->cause->GetPosition())).Normalized();
        }
        ev.damage = 32.0f;
        ev.isExplosion = a_event->flags.all(RE::TESHitEvent::Flag::kBashAttack) || false;
        ev.isPlayerCause = byPlayer;
        ev.source = "TESHitEvent";
        if (const auto* causeActor = a_event->cause ? a_event->cause->As<RE::Actor>() : nullptr) {
            if (causeActor == RE::PlayerCharacter::GetSingleton()) {
                ev.damage = ComputePlayerMeleeDamage(RE::PlayerCharacter::GetSingleton(), false);
            }
        }
        std::scoped_lock lock(pendingHitsMutex_);
        pendingHits_.push_back({ target->CreateRefHandle(), ev });
        return RE::BSEventNotifyControl::kContinue;
    }

    RE::BSEventNotifyControl HitDetector::ProcessEvent(
        const RE::TESSpellCastEvent* a_event,
        RE::BSTEventSource<RE::TESSpellCastEvent>*)
    {
        if (!a_event) {
            return RE::BSEventNotifyControl::kContinue;
        }
        const bool byPlayer = (a_event->object && a_event->object->IsPlayerRef());
        if (!byPlayer && Config::GetSingleton().GetSettings().playerOnly) {
            return RE::BSEventNotifyControl::kContinue;
        }

        pendingProjWindow_.store(true);

        if (byPlayer && a_event->spell != 0) {
            if (const auto* spellForm = RE::TESForm::LookupByID<RE::SpellItem>(a_event->spell)) {
                if (spellForm->GetSpellType() == RE::MagicSystem::SpellType::kVoicePower) {
                    pendingShoutSweep_.store(true);
                }
            }
        }
        return RE::BSEventNotifyControl::kContinue;
    }

    void HitDetector::ProcessPendingHits()
    {
        const Debug::FreezeWatch::Scope watch(Debug::FreezeWatch::Place::Main, "reported hits");
        std::vector<PendingHit> hits;
        {
            std::scoped_lock lock(pendingHitsMutex_);
            hits.swap(pendingHits_);
        }
        for (auto& hit : hits) {
            if (const auto ref = hit.target.get(); ref && ref->Get3D()) {
                hit.impact.targetRef = ref.get();
                DestructionController::GetSingleton().ProcessImpact(hit.impact);
            }
        }
    }

    void HitDetector::PollMainUpdate(float deltaSeconds)
    {
        if (meleeCooldown_ > 0.0f) {
            meleeCooldown_ = std::max(0.0f, meleeCooldown_ - deltaSeconds);
        }
#if defined(EXCLUSIVE_SKYRIM_VR)
        {
            const Debug::FreezeWatch::Scope watch(Debug::FreezeWatch::Place::Main, "weapon swings");
            PollVRSwings(deltaSeconds);
        }
#endif
        ProcessPendingHits();
        if (pendingShoutSweep_.exchange(false)) {
            PerformShoutConeSweep(160.0f);
        }
        if (pendingMeleeSweep_.exchange(false) && meleeCooldown_ <= 0.0f) {
            meleeCooldown_ = 0.14f;
            PerformPlayerMeleeSweep();
        }
        if (pendingProjWindow_.exchange(false)) {
            activeProjWindowSec_ = std::max(activeProjWindowSec_, 4.5f);
        }

        if (!playerSinkAttached_) {
            if (auto* player = RE::PlayerCharacter::GetSingleton(); player && player->Get3D()) {
                playerSinkAttached_ = player->AddAnimationGraphEventSink(this);
            }
        }

        if (auto* player = RE::PlayerCharacter::GetSingleton()) {
            if (player->AsActorState() && player->AsActorState()->IsWeaponDrawn()) {
                activeProjWindowSec_ = std::max(activeProjWindowSec_, 0.5f);
            }
        }

        if (activeProjWindowSec_ > 0.0f) {
            activeProjWindowSec_ = std::max(0.0f, activeProjWindowSec_ - deltaSeconds);
            projScanAccumulator_ += deltaSeconds;
            if (projScanAccumulator_ >= 0.03f) {
                const float dt = projScanAccumulator_;
                projScanAccumulator_ = 0.0f;
                TrackAndSweepProjectiles(dt);
            }
        } else if (!trackedProjectiles_.empty() || !seenExplosions_.empty()) {
            TrackAndSweepProjectiles(deltaSeconds);
            if (trackedProjectiles_.empty()) {
                seenExplosions_.clear();
            }
        }
    }

    Geom::Vec3 HitDetector::ComputePlayerAimDir(RE::PlayerCharacter* player) noexcept
    {
        return GetPlayerAimDir(player);
    }

    Geom::Vec3 HitDetector::ComputePlayerEyePos(RE::PlayerCharacter* player) noexcept
    {
#if defined(EXCLUSIVE_SKYRIM_VR)
        if (const auto* hmd = GetHmdNode(player)) {
            const Geom::Vec3 p = ToGeom(hmd->world.translate);
            if (p.IsFinite()) {
                return p;
            }
        }
#endif
        return ToGeom(player->GetPosition()) + Geom::Vec3{ 0.0f, 0.0f, player->IsSneaking() ? 72.0f : 108.0f };
    }

    Geom::Vec3 HitDetector::ComputePlayerAttackDir(RE::PlayerCharacter* player) const noexcept
    {
#if defined(EXCLUSIVE_SKYRIM_VR)
        if (std::chrono::steady_clock::now() - vrStrikeTime_ < std::chrono::milliseconds(250)) {
            const Geom::Vec3 d = vrStrikePoint_ - ComputePlayerEyePos(player);
            if (d.LengthSq() > 1.0f) {
                return d.Normalized();
            }
        }
#endif
        return GetPlayerAimDir(player);
    }

    bool HitDetector::CastSingleWorldRay(
        RE::bhkWorld*     world,
        const Geom::Vec3& fromWorld,
        const Geom::Vec3& toWorld,
        ImpactEvent&      outImpact,
        float             baseDamage,
        bool              isPlayerCause,
        bool              isExplosion,
        float*            outRawHitFrac)
    {
        if (outRawHitFrac) {
            *outRawHitFrac = 1.0f;
        }
        if (!world) {
            return false;
        }
        auto* hkWorld = world->GetWorld1();
        if (!hkWorld) {
            return false;
        }

        const float scale = RE::bhkWorld::GetWorldScale();
        RE::hkpWorldRayCastInput input{};
        input.from = RE::hkVector4(fromWorld.x * scale, fromWorld.y * scale, fromWorld.z * scale, 0.0f);
        input.to = RE::hkVector4(toWorld.x * scale, toWorld.y * scale, toWorld.z * scale, 0.0f);
        input.enableShapeCollectionFilter = true;
        input.filterInfo.SetCollisionLayer(RE::COL_LAYER::kWeapon);
#if defined(EXCLUSIVE_SKYRIM_VR)
        // Share the player's collision group, so the ray passes the player's own body and the hand and weapon
        // bodies (the game's, and those of HIGGS) that sit right where a swing starts.
        if (auto* player = RE::PlayerCharacter::GetSingleton(); isPlayerCause && player && player->Get3D()) {
            RE::CFilter playerFilter{};
            player->GetCollisionFilterInfo(playerFilter);
            input.filterInfo.SetSystemGroup(playerFilter.GetSystemGroup());
        }
#endif

        RE::hkpWorldRayCastOutput output{};
        {
            RE::BSReadLockGuard lock(world->worldLock);
            hkWorld->CastRay(input, output);
        }

        if (!output.HasHit() || !output.rootCollidable) {
            return false;
        }

        const float frac = std::clamp(output.hitFraction, 0.0f, 1.0f);
        if (outRawHitFrac) {
            *outRawHitFrac = frac;
        }
        const Geom::Vec3 dir = (toWorld - fromWorld).Normalized();
        const Geom::Vec3 hitPt = Geom::Lerp(fromWorld, toWorld, frac);

        std::uint64_t shardId = 0;
        RE::hkpRigidBody* shardBody = nullptr;
        if (Physics::ShardManager::GetSingleton().TryFindShardByCollidable(output.rootCollidable, shardId, shardBody)) {
            outImpact.targetRef = nullptr;
            outImpact.targetShardBody = shardBody;
            outImpact.hitPointWorld = hitPt;
            outImpact.hitDirWorld = dir;
            outImpact.damage = baseDamage;
            outImpact.isPlayerCause = isPlayerCause;
            outImpact.isExplosion = isExplosion;
            return true;
        }

        RE::TESObjectREFR* hitRef = RE::TESHavokUtilities::FindCollidableRef(*output.rootCollidable);
        if (!hitRef) {
            // Landscape: optional crater (player's hits only; the crosshair probe passes no damage)
            if (isPlayerCause && baseDamage > 0.0f) {
                const auto settings = Config::GetSingleton().GetSettings();
                if (settings.enabled && settings.groundDents) {
                    // Ground = the hit point lies on the landscape height (layer ids differ between setups)
                    const auto layer = output.rootCollidable->GetCollisionLayer();
                    float      landZ = 0.0f;
                    auto*      tes = RE::TES::GetSingleton();
                    const bool onLand = tes && tes->GetLandHeight(RE::NiPoint3{ hitPt.x, hitPt.y, hitPt.z + 50.0f }, landZ) &&
                                        std::abs(landZ - hitPt.z) < 24.0f;
                    if (onLand || layer == RE::COL_LAYER::kTerrain || layer == RE::COL_LAYER::kGround) {
                        Engine::GroundDents::GetSingleton().AddDent(hitPt, dir, settings.groundDentRadius, settings.groundDentMax);
                    } else {
                        static int s_logged = 0;
                        if (s_logged++ < 20) {
                            spdlog::info("GroundDents: no-ref hit not on land (layer={}, z={:.0f}, landZ={:.0f}).",
                                         static_cast<int>(layer), hitPt.z, landZ);
                        }
                    }
                }
            }
            return false;
        }
        if (hitRef->IsPlayerRef() || hitRef->Is(RE::FormType::ActorCharacter)) {
            return false;
        }

        outImpact.targetRef = hitRef;
        outImpact.targetShardBody = nullptr;
        outImpact.hitPointWorld = hitPt;
        outImpact.hitDirWorld = dir;
        outImpact.damage = baseDamage;
        outImpact.isPlayerCause = isPlayerCause;
        outImpact.isExplosion = isExplosion;
        return true;
    }

    bool HitDetector::CastDownForGround(RE::bhkWorld* world, const Geom::Vec3& fromWorld, const Geom::Vec3& toWorld,
                                        Geom::Vec3& outPt, int& outLayer, bool& outHasRef)
    {
        auto* hkWorld = world ? world->GetWorld1() : nullptr;
        if (!hkWorld) {
            return false;
        }
        const float scale = RE::bhkWorld::GetWorldScale();
        RE::hkpWorldRayCastInput input{};
        input.from = RE::hkVector4(fromWorld.x * scale, fromWorld.y * scale, fromWorld.z * scale, 0.0f);
        input.to = RE::hkVector4(toWorld.x * scale, toWorld.y * scale, toWorld.z * scale, 0.0f);
        input.enableShapeCollectionFilter = true;
        input.filterInfo.SetCollisionLayer(RE::COL_LAYER::kLOS);  // sees terrain and statics, not debris
        RE::hkpWorldRayCastOutput output{};
        {
            RE::BSReadLockGuard lock(world->worldLock);
            hkWorld->CastRay(input, output);
        }
        if (!output.HasHit() || !output.rootCollidable) {
            return false;
        }
        outPt = Geom::Lerp(fromWorld, toWorld, std::clamp(output.hitFraction, 0.0f, 1.0f));
        outLayer = static_cast<int>(output.rootCollidable->GetCollisionLayer());
        outHasRef = RE::TESHavokUtilities::FindCollidableRef(*output.rootCollidable) != nullptr;
        return true;
    }

    bool HitDetector::FindZeroCollisionTargetAlongRay(
        RE::TESObjectREFR* rangeOrigin,
        const Geom::Vec3&  fromWorld,
        const Geom::Vec3&  toWorld,
        float              maxT,
        ImpactEvent&       outImpact,
        float              baseDamage,
        bool               isPlayerCause,
        bool               isExplosion,
        float*             outHitFrac,
        bool               includeAllForDiagnostics)
    {
        if (outHitFrac) {
            *outHitFrac = 1.0f;
        }
        auto* tes = RE::TES::GetSingleton();
        auto* origin = rangeOrigin ? rangeOrigin : RE::PlayerCharacter::GetSingleton();
        if (!tes || !origin) {
            return false;
        }

        const Geom::Vec3 rayVec = toWorld - fromWorld;
        const float rayLen = rayVec.Length();
        if (rayLen < 1.0f) {
            return false;
        }
        const Geom::Vec3 unitDir = rayVec / rayLen;
        const float clampedMaxT = std::clamp(maxT, 0.0f, 1.0f);
        const float maxDist = clampedMaxT * rayLen;
        if (maxDist < 1.0f) {
            return false;
        }

        const Geom::Vec3 rayMid = fromWorld + unitDir * (maxDist * 0.5f);
        const Geom::Vec3 originPos = ToGeom(origin->GetPosition());
        const float searchRadius = std::clamp((rayMid - originPos).Length() + maxDist * 0.5f + 220.0f, 250.0f, 3600.0f);

        auto& controller = DestructionController::GetSingleton();
        RE::TESObjectREFR* bestRef = nullptr;
        float bestFrac = clampedMaxT + 1.0f;
        Geom::Vec3 bestHitPt{};

        tes->ForEachReferenceInRange(origin, searchRadius, [&](RE::TESObjectREFR* ref) {
            if (!ref || ref->IsDisabled() || ref->IsMarkedForDeletion() || !ref->Is3DLoaded() ||
                ref->IsPlayerRef() || ref->Is(RE::FormType::ActorCharacter)) {
                return RE::BSContainer::ForEachResult::kContinue;
            }
            const auto* base = ref->GetBaseObject();
            auto* obj3D = ref->Get3D();
            if (!base || !obj3D) {
                return RE::BSContainer::ForEachResult::kContinue;
            }

            const auto ft = base->GetFormType();
            if (ft != RE::FormType::Flora &&
                ft != RE::FormType::Tree &&
                ft != RE::FormType::Static &&
                ft != RE::FormType::MovableStatic &&
                ft != RE::FormType::Activator) {
                return RE::BSContainer::ForEachResult::kContinue;
            }

            const auto cls = controller.ClassifyReference(ref);
            if (!includeAllForDiagnostics) {
                if (!cls.destructible || cls.kind != Geom::DestructibleKind::Bush) {
                    return RE::BSContainer::ForEachResult::kContinue;
                }
            } else if (cls.kind != Geom::DestructibleKind::Bush && cls.kind != Geom::DestructibleKind::Tree) {
                return RE::BSContainer::ForEachResult::kContinue;
            }

            const float rawRadius = obj3D->worldBound.radius;
            const float effRadius = std::clamp(rawRadius > 2.0f ? rawRadius : 34.0f, 18.0f, 260.0f);
            Geom::Vec3 sphereCenter = ToGeom(obj3D->worldBound.center);
            const Geom::Vec3 refPos = ToGeom(ref->GetPosition());
            // Guard against stale local zero worldBound center by anchoring around reference world origin
            if (!sphereCenter.IsFinite() ||
                (sphereCenter - refPos).LengthSq() > (effRadius * effRadius * 4.0f + 40000.0f)) {
                sphereCenter = refPos + Geom::Vec3{ 0.0f, 0.0f, effRadius * 0.55f };
            }

            const float proj = (sphereCenter - fromWorld).Dot(unitDir);
            if (proj < -effRadius * 0.5f || proj > maxDist + effRadius * 0.35f) {
                return RE::BSContainer::ForEachResult::kContinue;
            }

            const float clampedProj = std::clamp(proj, 0.0f, maxDist);
            const Geom::Vec3 closest = fromWorld + unitDir * clampedProj;
            const float distSq = (closest - sphereCenter).LengthSq();
            if (distSq <= effRadius * effRadius) {
                const float frac = std::clamp(clampedProj / rayLen, 0.0f, 1.0f);
                if (frac < bestFrac) {
                    bestFrac = frac;
                    bestRef = ref;
                    bestHitPt = closest;
                }
            }
            return RE::BSContainer::ForEachResult::kContinue;
        });

        if (!bestRef) {
            return false;
        }

        if (outHitFrac) {
            *outHitFrac = bestFrac;
        }
        outImpact.targetRef = bestRef;
        outImpact.targetShardBody = nullptr;
        outImpact.hitPointWorld = bestHitPt;
        outImpact.hitDirWorld = unitDir;
        outImpact.damage = baseDamage;
        outImpact.isPlayerCause = isPlayerCause;
        outImpact.isExplosion = isExplosion;
        return true;
    }

    bool HitDetector::CastWorldOrBushRay(
        RE::bhkWorld*      world,
        RE::TESObjectREFR* rangeOrigin,
        const Geom::Vec3&  fromWorld,
        const Geom::Vec3&  toWorld,
        ImpactEvent&       outImpact,
        float              baseDamage,
        bool               isPlayerCause,
        bool               isExplosion,
        bool*              outUsedZeroCollision,
        bool               includeAllForDiagnostics)
    {
        if (outUsedZeroCollision) {
            *outUsedZeroCollision = false;
        }
        ImpactEvent havokImpact{};
        float havokFrac = 1.0f;
        const bool havokHit = CastSingleWorldRay(
            world,
            fromWorld,
            toWorld,
            havokImpact,
            baseDamage,
            isPlayerCause,
            isExplosion,
            &havokFrac);

        ImpactEvent bushImpact{};
        float bushFrac = 1.0f;
        const bool bushHit = FindZeroCollisionTargetAlongRay(
            rangeOrigin,
            fromWorld,
            toWorld,
            havokFrac,
            bushImpact,
            baseDamage,
            isPlayerCause,
            isExplosion,
            &bushFrac,
            includeAllForDiagnostics);

        if (bushHit && (!havokHit || bushFrac <= havokFrac + 0.02f)) {
            outImpact = bushImpact;
            if (outUsedZeroCollision) {
                *outUsedZeroCollision = true;
            }
            return true;
        }
        if (havokHit) {
            outImpact = havokImpact;
            return true;
        }
        return false;
    }

    void HitDetector::PerformPlayerMeleeSweep()
    {
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!player || !player->Get3D()) {
            return;
        }
        auto* cell = player->GetParentCell();
        auto* bhkWorld = cell ? cell->GetbhkWorld() : nullptr;
        if (!bhkWorld) {
            return;
        }

        const Geom::Vec3 aim = GetPlayerAimDir(player);
        Geom::Vec3 right, up;
        Geom::BuildOrthonormalBasis(aim, right, up);
        if (up.z < 0.0f) {
            up = -up;
        }

        const Geom::Vec3 eyePos = ComputePlayerEyePos(player);

        float reach = 155.0f;
        if (const auto* weap = player->GetEquippedObject(false) ? player->GetEquippedObject(false)->As<RE::TESObjectWEAP>() : nullptr) {
            reach = std::clamp(weap->GetReach() * 145.0f, 125.0f, 220.0f);
        }

        const bool powerAttack = player->AsActorState() && player->AsActorState()->IsSprinting();
        const float dmg = ComputePlayerMeleeDamage(player, powerAttack);

        // Multi-ray sweep fan so axes & swords reliably hit low boulders, tables, barrels, and trunks
        static constexpr std::array<std::pair<float, float>, 5> kFanOffsets{ {
            { 0.0f, 0.0f },
            { -0.15f, -0.04f },
            { 0.15f, -0.04f },
            { 0.0f, -0.18f },
            { 0.0f, 0.12f }
        } };

        for (const auto& [rx, ry] : kFanOffsets) {
            const Geom::Vec3 rayDir = (aim + right * rx + up * ry).Normalized();
            ImpactEvent impact{};
            if (CastWorldOrBushRay(
                    bhkWorld,
                    player,
                    eyePos + rayDir * 14.0f,
                    eyePos + rayDir * reach,
                    impact,
                    dmg,
                    true,
                    false)) {
                impact.source = "melee";
                DestructionController::GetSingleton().ProcessImpact(impact);
                break;
            }
        }
    }

    void HitDetector::PerformShoutConeSweep(float forceMagnitude)
    {
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!player || !player->GetParentCell()) {
            return;
        }
        auto* bhkWorld = player->GetParentCell()->GetbhkWorld();
        if (!bhkWorld) {
            return;
        }

        const Geom::Vec3 aim = GetPlayerAimDir(player);
        Geom::Vec3 right, up;
        Geom::BuildOrthonormalBasis(aim, right, up);
#if defined(EXCLUSIVE_SKYRIM_VR)
        const Geom::Vec3 origin = ComputePlayerEyePos(player);
#else
        const Geom::Vec3 origin = ToGeom(player->GetPosition()) + Geom::Vec3{ 0.0f, 0.0f, 105.0f };
#endif

        std::unordered_set<RE::FormID> hitRefs;
        std::unordered_set<RE::hkpRigidBody*> hitBodies;

        for (int ix = -2; ix <= 2; ++ix) {
            for (int iy = -1; iy <= 1; ++iy) {
                const Geom::Vec3 dir = (aim + right * (ix * 0.14f) + up * (iy * 0.12f)).Normalized();
                ImpactEvent impact{};
                if (CastWorldOrBushRay(
                        bhkWorld,
                        player,
                        origin + dir * 20.0f,
                        origin + dir * 720.0f,
                        impact,
                        forceMagnitude * 0.55f,
                        true,
                        true)) {
                    impact.source = "shout";
                    if (impact.targetRef && hitRefs.insert(impact.targetRef->GetFormID()).second) {
                        DestructionController::GetSingleton().ProcessImpact(impact);
                    } else if (impact.targetShardBody && hitBodies.insert(impact.targetShardBody).second) {
                        DestructionController::GetSingleton().ProcessImpact(impact);
                    }
                }
            }
        }
    }

    void HitDetector::TrackAndSweepProjectiles(float deltaSeconds)
    {
        const Debug::FreezeWatch::Scope watch(Debug::FreezeWatch::Place::Main, "projectiles and explosions");
        auto* player = RE::PlayerCharacter::GetSingleton();
        auto* tes = RE::TES::GetSingleton();
        if (!player || !tes || !player->GetParentCell()) {
            return;
        }
        auto* bhkWorld = player->GetParentCell()->GetbhkWorld();
        if (!bhkWorld) {
            return;
        }

        const bool playerOnly = Config::GetSingleton().GetSettings().playerOnly;
        std::unordered_map<RE::FormID, TrackedProjectile> currentFrame;
        const Geom::Vec3 playerPos = ToGeom(player->GetPosition());

        // Live projectiles come from the projectile manager: walking every reference in 3200 units
        // ~33 times a second whenever a weapon was drawn cost far more.
        auto trackProjectile = [&](RE::Projectile* proj) {
            if (!proj || !proj->Is3DLoaded() || proj->IsDisabled() || proj->IsMarkedForDeletion()) {
                return;
            }
            const Geom::Vec3 pos = ToGeom(proj->GetPosition());
            if ((pos - playerPos).LengthSq() > 3200.0f * 3200.0f) {
                return;
            }
            const auto& rt = proj->GetProjectileRuntimeData();
            bool byPlayer = false;
            if (rt.actorCause) {
                if (const auto shooter = rt.actorCause->actor.get()) {
                    byPlayer = shooter->IsPlayerRef();
                }
            }
            if (playerOnly && !byPlayer) {
                return;
            }
            RE::NiPoint3 vel{};
            proj->GetLinearVelocity(vel);
            TrackedProjectile tp{};
            tp.id = proj->GetFormID();
            tp.lastPos = pos;
            tp.lastVel = ToGeom(vel);
            tp.isPlayerCause = byPlayer;
            tp.damage = std::clamp(22.0f + tp.lastVel.Length() * 0.012f, 20.0f, 160.0f);
            currentFrame[tp.id] = tp;
        };
        if (auto* mgr = RE::Projectile::Manager::GetSingleton()) {
            // Counted pointers: the game can delete a projectile as soon as the lock is gone
            std::vector<RE::NiPointer<RE::Projectile>> live;
            {
                RE::BSSpinLockGuard lock(mgr->projectileLock);
                for (auto* list : { &mgr->limited, &mgr->unlimited }) {
                    for (auto& handle : *list) {
                        if (auto ptr = handle.get()) {
                            live.emplace_back(ptr.get());
                        }
                    }
                }
            }
            for (const auto& proj : live) {
                trackProjectile(proj.get());
            }
        }

        // Explosions are not in that manager; a slower, smaller reference scan finds them.
        explosionScanAccumulator_ += deltaSeconds;
        if (explosionScanAccumulator_ >= 0.1f) {
            explosionScanAccumulator_ = 0.0f;
            // Collected first: breaking objects (loot drops, Disable) must not run while a cell's
            // reference list is being walked.
            std::vector<RE::NiPointer<RE::TESObjectREFR>> explosions;
            tes->ForEachReferenceInRange(player, 2500.0f, [&](RE::TESObjectREFR* ref) {
                if (ref && ref->GetFormType() == RE::FormType::Explosion && ref->Is3DLoaded() &&
                    seenExplosions_.insert(ref->GetFormID()).second) {
                    explosions.emplace_back(ref);
                }
                return RE::BSContainer::ForEachResult::kContinue;
            });
            for (const auto& explosionRef : explosions) {
                auto* ref = explosionRef.get();
                bool byPlayer = false;
                if (auto* expl = ref->As<RE::Explosion>()) {
                    if (auto owner = expl->GetExplosionRuntimeData().actorOwner.get()) {
                        byPlayer = owner->IsPlayerRef();
                    }
                }
                if (playerOnly && !byPlayer) {
                    continue;
                }
                const Geom::Vec3 center = ToGeom(ref->GetPosition());
                std::vector<RE::NiPointer<RE::TESObjectREFR>> victims;
                tes->ForEachReferenceInRange(ref, 450.0f, [&](RE::TESObjectREFR* nearRef) {
                    if (nearRef && nearRef != ref && !nearRef->Is(RE::FormType::ActorCharacter)) {
                        victims.emplace_back(nearRef);
                    }
                    return RE::BSContainer::ForEachResult::kContinue;
                });
                for (const auto& nearRef : victims) {
                    const Geom::Vec3 pos = ToGeom(nearRef->GetPosition());
                    const float dist = (pos - center).Length();
                    if (dist <= 450.0f) {
                        ImpactEvent ev{};
                        ev.targetRef = nearRef.get();
                        ev.hitPointWorld = pos;
                        ev.hitDirWorld = (pos - center).Normalized({ 0.0f, 0.0f, 1.0f });
                        ev.damage = 75.0f * (1.0f - (dist / 500.0f));
                        ev.isExplosion = true;
                        ev.isPlayerCause = byPlayer;
                        ev.source = "explosion";
                        DestructionController::GetSingleton().ProcessImpact(ev);
                    }
                }
            }
            if (seenExplosions_.size() > 512) {
                seenExplosions_.clear();
            }
        }

        // Check active flying projectiles passing through zero-collision bushes along this frame's segment
        for (const auto& [curId, curTp] : currentFrame) {
            const auto prevIt = trackedProjectiles_.find(curId);
            if (prevIt == trackedProjectiles_.end()) {
                continue;
            }
            // Projectile form IDs get reused: a "segment" from an old arrow's spot to a new one cut straight
            // through every bush in between. Only trust a step that matches the projectile's own speed.
            const float stepLen = (curTp.lastPos - prevIt->second.lastPos).Length();
            const float speed = std::max(curTp.lastVel.Length(), prevIt->second.lastVel.Length());
            const float maxStep = speed * std::max(deltaSeconds, 0.02f) * 2.5f + 40.0f;
            if (stepLen > 2.0f && stepLen <= maxStep && speed >= 300.0f) {
                ImpactEvent bushImpact{};
                if (FindZeroCollisionTargetAlongRay(
                        player,
                        prevIt->second.lastPos,
                        curTp.lastPos,
                        1.0f,
                        bushImpact,
                        curTp.damage,
                        curTp.isPlayerCause,
                        false)) {
                    bushImpact.source = "projectile-through-bush";
                    DestructionController::GetSingleton().ProcessImpact(bushImpact);
                }
            }
        }

        // Projectiles present last frame that vanished or stalled this frame hit something!
        for (const auto& [oldId, oldTp] : trackedProjectiles_) {
            const auto it = currentFrame.find(oldId);
            const bool vanished = (it == currentFrame.end());
            const bool stalled = (!vanished && it->second.lastVel.LengthSq() < 400.0f && oldTp.lastVel.LengthSq() > 4000.0f);

            if ((vanished || stalled) && oldTp.lastVel.LengthSq() > 100.0f) {
                const Geom::Vec3 dir = oldTp.lastVel.Normalized();
                const float sweepLen = std::clamp(oldTp.lastVel.Length() * std::max(deltaSeconds, 0.04f) + 60.0f, 70.0f, 280.0f);
                ImpactEvent impact{};
                if (CastWorldOrBushRay(
                        bhkWorld,
                        player,
                        oldTp.lastPos - dir * 18.0f,
                        oldTp.lastPos + dir * sweepLen,
                        impact,
                        oldTp.damage,
                        oldTp.isPlayerCause,
                        false)) {
                    impact.source = "projectile";
                    DestructionController::GetSingleton().ProcessImpact(impact);
                } else if (oldTp.isPlayerCause) {
                    // Nothing breakable there: did it land in the ground? (compare with the landscape height)
                    const auto settings = Config::GetSingleton().GetSettings();
                    if (settings.enabled && settings.groundDents) {
                        // Like SkyBuild: a ray down from where the arrow stopped; land = a hit body with no
                        // reference behind it (landscape collision), on the terrain/ground/static layer.
                        const Geom::Vec3 p = oldTp.lastPos;
                        Geom::Vec3       groundPt{};
                        int              layer = -1;
                        bool             hasRef = false;
                        const bool       hit = CastDownForGround(bhkWorld, p + Geom::Vec3{ 0.0f, 0.0f, 40.0f }, p - Geom::Vec3{ 0.0f, 0.0f, 160.0f },
                                                                 groundPt, layer, hasRef);
                        if (hit && !hasRef) {
                            Engine::GroundDents::GetSingleton().AddDent(groundPt, dir, settings.groundDentRadius, settings.groundDentMax);
                        } else {
                            static int s_logged = 0;
                            if (s_logged++ < 20) {
                                spdlog::info("GroundDents: arrow stopped at ({:.0f},{:.0f},{:.0f}); ray down hit={} layer={} ref={}.",
                                             p.x, p.y, p.z, hit, layer, hasRef);
                            }
                        }
                    }
                }
            }
        }

        trackedProjectiles_ = std::move(currentFrame);
    }
}
