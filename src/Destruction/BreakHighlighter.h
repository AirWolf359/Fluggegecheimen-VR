#pragma once

// Inspector highlight: tints breakable objects with an effect-shader fill + rim, the way X-ray's
// ObjectHighlighter does (X-ray, GPL-3.0, same licence as Fluggegecheimen).

#include <array>
#include <cstdint>
#include <unordered_map>
#include <vector>

namespace Fluggegecheimen
{
    enum class HighlightRole : std::uint8_t
    {
        None = 0,
        Breakable = 1,  // green
        FlakeOnly = 2,  // yellow: big rock, only chips, never breaks
        Excluded = 3,   // red: blacklisted
        Selected = 4    // cyan
    };

    class BreakHighlighter
    {
    public:
        static BreakHighlighter& GetSingleton();

        // Main thread only. desired: ref -> role. Refs not in the map lose our tint.
        void Apply(const std::unordered_map<RE::FormID, HighlightRole>& desired);
        void ClearAll();
        // Main thread: drop our tint from one ref (before it is fractured)
        void ClearRef(RE::FormID id);
        // Load/revert: forget pointers without touching the scene graph
        void Forget() { applied_.clear(); }

    private:
        struct Applied
        {
            HighlightRole  role{ HighlightRole::None };
            std::uintptr_t root{ 0 };
        };
        void EnsureShaders();

        bool                                                       shadersInit_{ false };
        std::array<RE::BSTSmartPointer<RE::BSEffectShaderData>, 5> shaders_{};
        std::unordered_map<RE::FormID, Applied>                    applied_;
    };
}
