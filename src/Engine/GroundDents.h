#pragma once

// Small craters in the landscape where hits land (optional, bGroundDents). Visual only: the quadrant
// of the cell that was hit is replaced by a refined copy with a sphere pressed into it, the way
// SkyBuild (GPL-3.0) swaps terrain chunks; collision stays the original ground.

#include "Geometry/RawMesh.h"

#include <chrono>
#include <cstdint>
#include <unordered_map>
#include <vector>
#include <wrl/client.h>

struct ID3D11Buffer;

namespace Fluggegecheimen::Engine
{
    class GroundDents
    {
    public:
        static GroundDents& GetSingleton();

        // Main thread. Returns true if a crater was made.
        bool AddDent(const Geom::Vec3& worldPos, const Geom::Vec3& dirWorld, float radius, int maxPerQuad);
        // Main thread, each frame: drop patches whose land was unloaded, free retired buffers
        void Tick();
        // Load/revert: forget everything without touching the old scene graph
        void Forget();

    private:
        struct Patch
        {
            RE::NiPointer<RE::BSTriShape>        original;
            RE::NiPointer<RE::NiNode>            parent;
            RE::NiPointer<RE::BSTriShape>        replacement;
            RE::BSGraphics::TriShape*            rendererData{ nullptr };
            Microsoft::WRL::ComPtr<ID3D11Buffer> vb, ib;
            std::vector<std::uint8_t>            sourceBlob;  // original 289 vertices, raw
            std::uint32_t                        stride{ 0 };
            std::uint64_t                        desc{ 0 };
            Geom::RawMesh                        mesh;        // positions relative to the quadrant origin
            int                                  dents{ 0 };
        };
        struct Retired
        {
            RE::NiPointer<RE::BSTriShape>        shape;
            RE::BSGraphics::TriShape*            rendererData{ nullptr };
            Microsoft::WRL::ComPtr<ID3D11Buffer> vb, ib;
            int                                  frames{ 0 };
        };

        bool Capture(RE::BSTriShape* geom, Patch& p);
        bool Rebuild(Patch& p);
        void Retire(Patch& p, bool restoreOriginal);

        std::unordered_map<std::uintptr_t, Patch> patches_;  // key: original BSTriShape
        std::vector<Retired>                      retired_;
        std::chrono::steady_clock::time_point     lastDent_{};
    };
}
