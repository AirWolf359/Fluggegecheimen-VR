// Adapted from X-ray's Runtime/ObjectHighlighter.cpp (GPL-3.0).
#include "Destruction/BreakHighlighter.h"

#include <RE/B/BSEffectShaderData.h>
#include <RE/B/BSGeometry.h>
#include <RE/B/BSShaderProperty.h>
#include <RE/B/BSVisit.h>
#include <RE/S/State.h>

namespace Fluggegecheimen
{
    namespace
    {
        struct Spec
        {
            RE::NiColorA fill;
            RE::NiColorA rim;
            float        edge;
        };
        constexpr Spec kSpecs[5] = {
            { { 0, 0, 0, 0 }, { 0, 0, 0, 0 }, 1.0f },
            { { 0.25f, 0.95f, 0.35f, 0.20f }, { 0.45f, 1.00f, 0.50f, 0.90f }, 1.80f },  // Breakable
            { { 1.00f, 0.80f, 0.20f, 0.20f }, { 1.00f, 0.88f, 0.35f, 0.90f }, 1.80f },  // FlakeOnly
            { { 1.00f, 0.22f, 0.18f, 0.24f }, { 1.00f, 0.35f, 0.30f, 0.95f }, 1.75f },  // Excluded
            { { 0.22f, 0.86f, 1.00f, 0.28f }, { 0.48f, 0.97f, 1.00f, 0.98f }, 1.70f },  // Selected
        };

        using ShaderSet = std::array<RE::BSTSmartPointer<RE::BSEffectShaderData>, 5>;

        bool IsOurs(const RE::BSEffectShaderData* d, const ShaderSet& set)
        {
            for (std::size_t i = 1; i < set.size(); ++i) {
                if (d && set[i].get() == d) {
                    return true;
                }
            }
            return false;
        }

        void TraverseApply(RE::NiAVObject* root, const RE::BSTSmartPointer<RE::BSEffectShaderData>& target, const ShaderSet& set)
        {
            RE::BSVisit::TraverseScenegraphGeometries(root, [&](RE::BSGeometry* g) -> RE::BSVisit::BSVisitControl {
                if (!g) {
                    return RE::BSVisit::BSVisitControl::kContinue;
                }
                auto& eff = g->GetGeometryRuntimeData().shaderProperty;
                auto* sp = eff.get();
                if (!sp || !sp->AcceptsEffectData()) {
                    return RE::BSVisit::BSVisitControl::kContinue;
                }
                const auto* cur = sp->effectData.get();
                if (cur != target.get() && (!cur || IsOurs(cur, set))) {
                    sp->SetEffectShaderData(target);  // never replace someone else's magic effect
                }
                return RE::BSVisit::BSVisitControl::kContinue;
            });
        }

        void TraverseClear(RE::NiAVObject* root, const ShaderSet& set)
        {
            RE::BSVisit::TraverseScenegraphGeometries(root, [&](RE::BSGeometry* g) -> RE::BSVisit::BSVisitControl {
                if (!g) {
                    return RE::BSVisit::BSVisitControl::kContinue;
                }
                auto& eff = g->GetGeometryRuntimeData().shaderProperty;
                auto* sp = eff.get();
                if (sp && IsOurs(sp->effectData.get(), set)) {
                    sp->SetEffectShaderData({});
                }
                return RE::BSVisit::BSVisitControl::kContinue;
            });
        }

        bool SafeApply(RE::NiAVObject* root, const RE::BSTSmartPointer<RE::BSEffectShaderData>& t, const ShaderSet& set) noexcept
        {
            __try {
                TraverseApply(root, t, set);
                return true;
            } __except (EXCEPTION_EXECUTE_HANDLER) {
                return false;
            }
        }
        void SafeClear(RE::NiAVObject* root, const ShaderSet& set) noexcept
        {
            __try {
                TraverseClear(root, set);
            } __except (EXCEPTION_EXECUTE_HANDLER) {
            }
        }

        RE::NiAVObject* RootOf(RE::FormID id)
        {
            auto* ref = RE::TESForm::LookupByID<RE::TESObjectREFR>(id);
            if (!ref || ref->IsDeleted() || !ref->Is3DLoaded()) {
                return nullptr;
            }
            return ref->Get3D(false);
        }
    }

    BreakHighlighter& BreakHighlighter::GetSingleton()
    {
        static BreakHighlighter inst;
        return inst;
    }

    void BreakHighlighter::EnsureShaders()
    {
        if (shadersInit_) {
            return;
        }
        auto* gs = RE::BSGraphics::State::GetSingleton();
        if (!gs || !gs->GetRuntimeData().defaultTextureWhite) {
            return;
        }
        for (std::size_t i = 1; i < shaders_.size(); ++i) {
            RE::BSTSmartPointer<RE::BSEffectShaderData> sd(new RE::BSEffectShaderData());
            sd->baseTexture = gs->GetRuntimeData().defaultTextureWhite;
            sd->fillColor = kSpecs[i].fill;
            sd->rimColor = kSpecs[i].rim;
            sd->baseFillScale = 1.0f;
            sd->baseFillAlpha = 1.0f;
            sd->baseRimAlpha = 1.0f;
            sd->edgeExponent = kSpecs[i].edge;
            sd->srcBlend = RE::NiAlphaProperty::AlphaFunction::kSrcAlpha;
            sd->destBlend = RE::NiAlphaProperty::AlphaFunction::kInvSrcAlpha;
            sd->zTestFunc = RE::BSGraphics::DepthStencilDepthMode::kTest;
            shaders_[i] = std::move(sd);
        }
        shadersInit_ = true;
    }

    void BreakHighlighter::Apply(const std::unordered_map<RE::FormID, HighlightRole>& desired)
    {
        if (desired.empty() && applied_.empty()) {
            return;
        }
        EnsureShaders();
        if (!shadersInit_) {
            return;
        }
        for (auto it = applied_.begin(); it != applied_.end();) {
            if (desired.contains(it->first)) {
                ++it;
                continue;
            }
            if (auto* root = RootOf(it->first)) {
                SafeClear(root, shaders_);
            }
            it = applied_.erase(it);
        }
        for (const auto& [id, role] : desired) {
            auto* root = RootOf(id);
            const auto idx = static_cast<std::size_t>(role);
            if (!root || idx == 0 || idx >= shaders_.size()) {
                applied_.erase(id);
                continue;
            }
            const auto addr = reinterpret_cast<std::uintptr_t>(root);
            if (auto a = applied_.find(id); a != applied_.end() && a->second.role == role && a->second.root == addr) {
                continue;  // unchanged; a rebuilt 3D gets a new root address and is re-tinted
            }
            if (SafeApply(root, shaders_[idx], shaders_)) {
                applied_[id] = { role, addr };
            }
        }
    }

    void BreakHighlighter::ClearRef(RE::FormID id)
    {
        if (auto it = applied_.find(id); it != applied_.end()) {
            if (auto* root = RootOf(id)) {
                SafeClear(root, shaders_);
            }
            applied_.erase(it);
        }
    }

    void BreakHighlighter::ClearAll()
    {
        Apply({});
    }
}
