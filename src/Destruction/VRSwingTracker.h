#pragma once

#include "Geometry/Math3D.h"

#include <algorithm>
#include <array>
#include <cstddef>

namespace Fluggegecheimen
{
    // Turns the tracked positions of one hand's weapon into "this is a swing" (no engine types: unit-tested).
    // Positions are in room space, so walking, snap turning and teleporting do not count as swinging.
    class VRSwingTracker
    {
    public:
        static constexpr float kUnitsPerMeter = 70.0f;
        static constexpr float kGlitchSpeed = 45.0f;  // m/s; faster than any arm: lost tracking or a weapon swap
        static constexpr float kRearmRatio = 0.6f;    // after a hit the weapon must slow below this share of the threshold

        struct Frame
        {
            bool       valid{ false };   // prevGrip / prevTip hold last frame's positions
            bool       strike{ false };  // fast enough, and not the rest of a swing that already hit
            float      speed{ 0.0f };    // m/s, averaged over the last frames
            Geom::Vec3 dir{};            // swing direction (room space)
            Geom::Vec3 prevGrip{};
            Geom::Vec3 prevTip{};
        };

        void Reset() noexcept
        {
            hasPrev_ = false;
            armed_ = true;
            count_ = 0;
            next_ = 0;
        }

        // The current swing hit something: one swing is one hit
        void NotifyHit() noexcept { armed_ = false; }

        Frame Update(const Geom::Vec3& grip, const Geom::Vec3& tip, float dt, float threshold) noexcept
        {
            Frame out{};
            if (!grip.IsFinite() || !tip.IsFinite() || dt <= 0.0f) {
                Reset();
                return out;
            }
            if (!hasPrev_) {
                Store(grip, tip);
                return out;
            }
            const Geom::Vec3 v = (tip - prevTip_) / (dt * kUnitsPerMeter);
            if (v.Length() > kGlitchSpeed) {
                count_ = 0;
                next_ = 0;
                Store(grip, tip);
                return out;
            }
            history_[next_] = v;
            next_ = (next_ + 1) % history_.size();
            count_ = std::min(count_ + 1, history_.size());

            Geom::Vec3 avg{};
            for (std::size_t i = 0; i < count_; ++i) {
                avg += history_[i];
            }
            avg = avg / static_cast<float>(count_);

            out.valid = true;
            out.speed = avg.Length();
            out.dir = avg.Normalized({ 0.0f, 1.0f, 0.0f });
            out.prevGrip = prevGrip_;
            out.prevTip = prevTip_;
            if (!armed_ && out.speed < threshold * kRearmRatio) {
                armed_ = true;
            }
            // A single fast frame is jitter, not a swing
            out.strike = armed_ && count_ >= 2 && out.speed >= threshold;
            Store(grip, tip);
            return out;
        }

    private:
        void Store(const Geom::Vec3& grip, const Geom::Vec3& tip) noexcept
        {
            prevGrip_ = grip;
            prevTip_ = tip;
            hasPrev_ = true;
        }

        Geom::Vec3                prevGrip_{};
        Geom::Vec3                prevTip_{};
        std::array<Geom::Vec3, 3> history_{};
        std::size_t               count_{ 0 };
        std::size_t               next_{ 0 };
        bool                      hasPrev_{ false };
        bool                      armed_{ true };
    };
}
