#pragma once

// Every engine address this plugin uses directly, in one place: { SE id, AE id, Skyrim VR 1.4.15 offset }.
//
// VR takes explicit offsets instead of Address Library ids because the VR Address Library has no entry for
// some of these (60132, 514769, 514770): looking those up there stops the game with an error message.
// VR offsets were cross-checked between the SE->VR address maps in alandtse/skyrim_vr_address_library and, for
// the Havok functions, adamhynek/activeragdoll (PLANCK), which calls the same functions in Skyrim VR.

#if defined(SKYRIM_CROSS_VR)
#    error "Build either SE/AE or VR (FLUGGEGECHEIMEN_VR), not both in one DLL: with CommonLibSSE-NG v4.39.3 a combined build allocates NiNode too small and reads NiSwitchNode::index from the wrong place."
#endif

namespace Fluggegecheimen::Addr
{
    // Main::Update and the call inside it that we wrap
    inline constexpr REL::VariantID MainUpdate{ 35565, 36564, 0x5BAB10 };
    inline std::ptrdiff_t           MainUpdateCall() { return static_cast<std::ptrdiff_t>(REL::Relocate(0x748, 0xC26, 0x7EE)); }

    // BSGraphics::Renderer::End and the call inside it that we wrap
    inline constexpr REL::VariantID RendererEnd{ 75461, 77246, 0xDBBDD0 };
    inline std::ptrdiff_t           RendererEndCall() { return static_cast<std::ptrdiff_t>(REL::Relocate(0x9, 0x9, 0x15)); }

    inline constexpr REL::VariantID CreateBSTriShape{ 69284, 70655, 0xCAD6D0 };

    inline constexpr REL::VariantID hkpBoxShape_ctor{ 59603, 60287, 0xA93600 };
    inline constexpr REL::VariantID hkpRigidBodyCinfo_ctor{ 60893, 61755, 0xAC5FE0 };
    inline constexpr REL::VariantID hkpRigidBody_ctor{ 60132, 60887, 0xAA89C0 };
    inline constexpr REL::VariantID hkpWorld_addEntity{ 60492, 61304, 0xAB0CB0 };
    inline constexpr REL::VariantID hkpWorld_removeEntity{ 60493, 61305, 0xAB0E50 };
    inline constexpr REL::VariantID hkpEntity_activate{ 60096, 60849, 0xAA7130 };

    // Index list shared by the landscape quadrants (ground craters only)
    inline constexpr REL::VariantID LandSharedIndexBuffer{ 514769, 400927, 0x2FC4288 };
    inline constexpr REL::VariantID LandSharedIndices{ 514770, 400928, 0x2FC4290 };
}
