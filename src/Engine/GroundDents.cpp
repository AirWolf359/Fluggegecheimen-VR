#include "Engine/GroundDents.h"

#include "Engine/Addresses.h"
#include "Geometry/MeshDent.h"

#include <d3d11.h>

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>

namespace Fluggegecheimen::Engine
{
    namespace
    {
        constexpr int   kGrid = 17;      // 17 x 17 vertices per land quadrant
        constexpr float kSpacing = 128.0f;

        float HalfToFloat(std::uint16_t h)
        {
            const std::uint32_t sign = (h & 0x8000u) << 16;
            std::uint32_t       exp = (h >> 10) & 0x1F;
            std::uint32_t       man = h & 0x3FF;
            std::uint32_t       bits;
            if (exp == 0) {
                if (man == 0) {
                    bits = sign;
                } else {
                    exp = 127 - 15 + 1;
                    while (!(man & 0x400)) {
                        man <<= 1;
                        --exp;
                    }
                    man &= 0x3FF;
                    bits = sign | (exp << 23) | (man << 13);
                }
            } else if (exp == 31) {
                bits = sign | 0x7F800000u | (man << 13);
            } else {
                bits = sign | ((exp + 127 - 15) << 23) | (man << 13);
            }
            return std::bit_cast<float>(bits);
        }

        std::uint16_t FloatToHalf(float value)
        {
            // From SkyBuild TerrainBuffers.h (GPL-3.0)
            const auto bits = std::bit_cast<std::uint32_t>(value);
            const auto sign = (bits >> 16) & 0x8000;
            const int  exponent = int((bits >> 23) & 255) - 112;
            if (exponent <= 0) {
                return static_cast<std::uint16_t>(sign);
            }
            if (exponent >= 31) {
                return static_cast<std::uint16_t>(sign | 0x7BFF);
            }
            return static_cast<std::uint16_t>(sign | (std::uint32_t(exponent) << 10) | ((bits >> 13) & 1023));
        }

        std::uint8_t PackN(float v) { return static_cast<std::uint8_t>(std::clamp(std::lround((v + 1.0f) * 127.5f), 0L, 255L)); }
        float        UnpackN(std::uint8_t b) { return static_cast<float>(b) / 127.5f - 1.0f; }

        // The landscape quadrants share one index list when the shape has none of its own
        // (SkyBuild LandscapeGeometry.cpp, GPL-3.0: Address Library ids 514769/400927, 514770/400928).
        const std::uint16_t* LandIndices(RE::BSTriShape* geom, const RE::BSGraphics::TriShape* r)
        {
            if (r->rawIndexData) {
                return r->rawIndexData;
            }
            const auto& counts = geom->GetTrishapeRuntimeData();
            const REL::Relocation<std::uintptr_t*>        sharedBuffer{ Addr::LandSharedIndexBuffer };
            const REL::Relocation<const std::uint16_t**> sharedIndices{ Addr::LandSharedIndices };
            const auto wrapper = *sharedBuffer;
            if (counts.vertexCount != 289 || counts.triangleCount != 512 || !wrapper ||
                *reinterpret_cast<void**>(wrapper) != reinterpret_cast<void*>(r->indexBuffer) || !*sharedIndices) {
                return nullptr;
            }
            return *sharedIndices;
        }

        RE::BSTriShape* CreateBSTriShape()
        {
            using Fn = RE::BSTriShape* (*)();
            static REL::Relocation<Fn> func{ Addr::CreateBSTriShape };
            return func();
        }
    }

    GroundDents& GroundDents::GetSingleton()
    {
        static GroundDents inst;
        return inst;
    }

    bool GroundDents::Capture(RE::BSTriShape* geom, Patch& p)
    {
        auto* r = static_cast<RE::BSGraphics::TriShape*>(geom->GetGeometryRuntimeData().rendererData);
        const auto& counts = geom->GetTrishapeRuntimeData();
        if (!r || !r->rawVertexData || counts.vertexCount != 289) {
            spdlog::info("GroundDents: land CPU data missing (renderer={}, raw={}, verts={}).", r != nullptr, r && r->rawVertexData, counts.vertexCount);
            return false;
        }
        std::uint64_t bits = 0;
        std::memcpy(&bits, &r->vertexDesc, sizeof(bits));
        const auto& vd = r->vertexDesc;
        p.stride = static_cast<std::uint32_t>(bits & 15) * 4;
        p.desc = bits;
        if (!vd.HasFlag(RE::BSGraphics::Vertex::VF_VERTEX) || !vd.HasFlag(RE::BSGraphics::Vertex::VF_FULLPREC) || p.stride < 16) {
            spdlog::info("GroundDents: land vertex format 0x{:016X} not supported.", bits);
            return false;
        }
        if (std::abs(geom->world.scale - 1.0f) > 1e-4f) {
            return false;
        }
        const std::uint16_t* idx = LandIndices(geom, r);
        if (!idx) {
            spdlog::info("GroundDents: land index list not found.");
            return false;
        }
        p.sourceBlob.assign(r->rawVertexData, r->rawVertexData + static_cast<std::size_t>(p.stride) * 289);

        const bool hasUV = vd.HasFlag(RE::BSGraphics::Vertex::VF_UV);
        const bool hasN = vd.HasFlag(RE::BSGraphics::Vertex::VF_NORMAL);
        const bool hasC = vd.HasFlag(RE::BSGraphics::Vertex::VF_COLORS);
        const auto oUV = vd.GetAttributeOffset(RE::BSGraphics::Vertex::VA_TEXCOORD0);
        const auto oN = vd.GetAttributeOffset(RE::BSGraphics::Vertex::VA_NORMAL);
        const auto oC = vd.GetAttributeOffset(RE::BSGraphics::Vertex::VA_COLOR);

        Geom::SubMesh sm{};
        sm.vertices.resize(289);
        for (std::size_t i = 0; i < 289; ++i) {
            const std::uint8_t* v = p.sourceBlob.data() + i * p.stride;
            auto&               rv = sm.vertices[i];
            float               pos[3];
            std::memcpy(pos, v, sizeof(pos));
            rv.pos = { pos[0], pos[1], pos[2] };
            if (hasUV) {
                std::uint16_t uv[2];
                std::memcpy(uv, v + oUV, sizeof(uv));
                rv.uv = { HalfToFloat(uv[0]), HalfToFloat(uv[1]) };
            }
            if (hasN) {
                rv.normal = Geom::Vec3{ UnpackN(v[oN]), UnpackN(v[oN + 1]), UnpackN(v[oN + 2]) }.Normalized();
            }
            if (hasC) {
                for (int c = 0; c < 4; ++c) {
                    rv.color[c] = v[oC + c];
                }
            }
        }
        sm.indices.assign(idx, idx + counts.triangleCount * 3);
        p.mesh.submeshes.clear();
        p.mesh.submeshes.push_back(std::move(sm));
        p.mesh.RecomputeBounds();
        return true;
    }

    bool GroundDents::Rebuild(Patch& p)
    {
        auto* device = reinterpret_cast<ID3D11Device*>(RE::BSGraphics::Renderer::GetDevice());
        const auto& sm = p.mesh.submeshes.front();
        if (!device || sm.vertices.size() > 65535 || sm.indices.size() / 3 > 65535) {
            return false;
        }
        RE::BSGraphics::VertexDesc vd{};
        std::memcpy(&vd, &p.desc, sizeof(p.desc));
        const bool hasUV = vd.HasFlag(RE::BSGraphics::Vertex::VF_UV);
        const bool hasN = vd.HasFlag(RE::BSGraphics::Vertex::VF_NORMAL);
        const bool hasC = vd.HasFlag(RE::BSGraphics::Vertex::VF_COLORS);
        const auto oUV = vd.GetAttributeOffset(RE::BSGraphics::Vertex::VA_TEXCOORD0);
        const auto oN = vd.GetAttributeOffset(RE::BSGraphics::Vertex::VA_NORMAL);
        const auto oC = vd.GetAttributeOffset(RE::BSGraphics::Vertex::VA_COLOR);

        std::vector<std::uint8_t> blob(sm.vertices.size() * p.stride);
        for (std::size_t i = 0; i < sm.vertices.size(); ++i) {
            const auto& rv = sm.vertices[i];
            // Texture blend weights etc. come from the original vertex at (or nearest to) this spot
            std::size_t src = i;
            if (src >= 289) {
                const int ix = std::clamp(static_cast<int>(std::lround(rv.pos.x / kSpacing)), 0, kGrid - 1);
                const int iy = std::clamp(static_cast<int>(std::lround(rv.pos.y / kSpacing)), 0, kGrid - 1);
                src = static_cast<std::size_t>(iy * kGrid + ix);
            }
            std::uint8_t* v = blob.data() + i * p.stride;
            std::memcpy(v, p.sourceBlob.data() + src * p.stride, p.stride);
            const float pos[3] = { rv.pos.x, rv.pos.y, rv.pos.z };
            std::memcpy(v, pos, sizeof(pos));
            if (hasUV) {
                const std::uint16_t uv[2] = { FloatToHalf(rv.uv.x), FloatToHalf(rv.uv.y) };
                std::memcpy(v + oUV, uv, sizeof(uv));
            }
            if (hasN) {
                v[oN] = PackN(rv.normal.x);
                v[oN + 1] = PackN(rv.normal.y);
                v[oN + 2] = PackN(rv.normal.z);
            }
            if (hasC) {
                for (int c = 0; c < 3; ++c) {
                    v[oC + c] = rv.color[c];
                }
            }
        }
        std::vector<std::uint16_t> idx(sm.indices.begin(), sm.indices.end());

        D3D11_BUFFER_DESC vbDesc{};
        vbDesc.Usage = D3D11_USAGE_IMMUTABLE;
        vbDesc.ByteWidth = static_cast<UINT>(blob.size());
        vbDesc.BindFlags = D3D11_BIND_VERTEX_BUFFER;
        D3D11_SUBRESOURCE_DATA vbInit{ blob.data(), 0, 0 };
        Microsoft::WRL::ComPtr<ID3D11Buffer> vb, ib;
        if (FAILED(device->CreateBuffer(&vbDesc, &vbInit, &vb)) || !vb) {
            return false;
        }
        D3D11_BUFFER_DESC ibDesc{};
        ibDesc.Usage = D3D11_USAGE_IMMUTABLE;
        ibDesc.ByteWidth = static_cast<UINT>(idx.size() * sizeof(std::uint16_t));
        ibDesc.BindFlags = D3D11_BIND_INDEX_BUFFER;
        D3D11_SUBRESOURCE_DATA ibInit{ idx.data(), 0, 0 };
        if (FAILED(device->CreateBuffer(&ibDesc, &ibInit, &ib)) || !ib) {
            return false;
        }

        RE::BSTriShape* shape = CreateBSTriShape();
        if (!shape) {
            return false;
        }
        auto* tri = new RE::BSGraphics::TriShape{};
        std::memset(tri, 0, sizeof(RE::BSGraphics::TriShape));
        tri->vertexBuffer = reinterpret_cast<RE::ID3D11Buffer*>(vb.Get());
        tri->indexBuffer = reinterpret_cast<RE::ID3D11Buffer*>(ib.Get());
        tri->vertexDesc = vd;
        tri->refCount = 1;
        auto& td = shape->GetTrishapeRuntimeData();
        td.vertexCount = static_cast<std::uint16_t>(sm.vertices.size());
        td.triangleCount = static_cast<std::uint16_t>(idx.size() / 3);
        auto& gd = shape->GetGeometryRuntimeData();
        gd.vertexDesc = vd;
        gd.rendererData = tri;
        shape->GetModelData().modelBound = p.original->GetModelData().modelBound;
        shape->local = p.original->local;

        // Same landscape material: a clone of the quadrant's own shader property
        auto* srcProp = p.original->GetGeometryRuntimeData().shaderProperty.get();
        RE::BSShaderProperty* prop = nullptr;
        if (srcProp) {
            if (auto* cl = srcProp->Clone()) {
                prop = netimmerse_cast<RE::BSShaderProperty*>(cl);
            }
        }
        if (!prop) {
            gd.rendererData = nullptr;
            delete tri;
            return false;  // the empty shape is left to the engine (never attached)
        }
        gd.shaderProperty.reset(prop);
        shape->SetAppCulled(false);
        p.parent->AttachChild(shape, true);
        prop->DoClearRenderPasses();
        prop->SetupGeometry(shape);
        prop->FinishSetupGeometry(shape);
        RE::NiUpdateData ud{};
        shape->Update(ud);

        // Swap: hide the original quadrant, retire the previous copy
        if (p.replacement) {
            Retired r{};
            p.parent->DetachChild2(p.replacement.get());
            r.shape = std::move(p.replacement);
            r.rendererData = p.rendererData;
            r.vb = std::move(p.vb);
            r.ib = std::move(p.ib);
            retired_.push_back(std::move(r));
        }
        p.replacement.reset(shape);
        p.rendererData = tri;
        p.vb = std::move(vb);
        p.ib = std::move(ib);
        p.original->SetAppCulled(true);
        return true;
    }

    void GroundDents::Retire(Patch& p, bool restoreOriginal)
    {
        if (restoreOriginal && p.original) {
            p.original->SetAppCulled(false);
        }
        if (p.replacement) {
            if (p.parent) {
                p.parent->DetachChild2(p.replacement.get());
            }
            Retired r{};
            r.shape = std::move(p.replacement);
            r.rendererData = p.rendererData;
            r.vb = std::move(p.vb);
            r.ib = std::move(p.ib);
            retired_.push_back(std::move(r));
        }
    }

    bool GroundDents::AddDent(const Geom::Vec3& worldPos, const Geom::Vec3& dirWorld, float radius, int maxPerQuad)
    {
        const auto now = std::chrono::steady_clock::now();
        if (now - lastDent_ < std::chrono::milliseconds(120)) {
            return false;  // one blow = one crater
        }
        auto* tes = RE::TES::GetSingleton();
        auto* cell = tes ? tes->GetCell(RE::NiPoint3{ worldPos.x, worldPos.y, worldPos.z }) : nullptr;
        auto* land = cell ? cell->GetRuntimeData().cellLand : nullptr;
        auto* ld = land ? land->loadedData : nullptr;
        if (!ld) {
            spdlog::info("GroundDents: no loaded land at ({:.0f},{:.0f}) cell={}.", worldPos.x, worldPos.y, cell ? "yes" : "no");
            return false;
        }
        RE::BSTriShape* geom = nullptr;
        for (int q = 0; q < 4; ++q) {
            auto* g = ld->geom[q].get();
            if (!g || !g->parent) {
                continue;
            }
            const auto& t = g->world.translate;
            if (worldPos.x >= t.x - 1.0f && worldPos.x <= t.x + 2049.0f && worldPos.y >= t.y - 1.0f && worldPos.y <= t.y + 2049.0f) {
                geom = g;
                break;
            }
        }
        if (!geom) {
            spdlog::info("GroundDents: no land quadrant contains ({:.0f},{:.0f}).", worldPos.x, worldPos.y);
            return false;
        }
        const auto key = reinterpret_cast<std::uintptr_t>(geom);
        auto it = patches_.find(key);
        if (it == patches_.end()) {
            Patch p{};
            p.original.reset(geom);
            p.parent.reset(geom->parent);
            if (!Capture(geom, p)) {
                spdlog::info("GroundDents: land quadrant format not supported, no craters here.");
                return false;
            }
            it = patches_.emplace(key, std::move(p)).first;
        }
        Patch& p = it->second;
        if (p.dents >= maxPerQuad) {
            return false;
        }
        const auto&      t = geom->world.translate;
        const Geom::Vec3 local{ worldPos.x - t.x, worldPos.y - t.y, worldPos.z - t.z };
        // Sphere a little above the hit point, tilted against the blow: a shallow bowl in the ground
        const Geom::Vec3 d = dirWorld.Normalized({ 0.0f, 0.0f, -1.0f });
        const Geom::Vec3 up = (Geom::Vec3{ 0.0f, 0.0f, 1.0f } * 0.75f - d * 0.25f).Normalized({ 0.0f, 0.0f, 1.0f });
        const Geom::Vec3 center = local + up * (radius * 0.5f);
        Geom::RawMesh backup = p.mesh;
        const auto res = Geom::CarveSphere(p.mesh, center, radius, 0.3f, 6, 30000, 0.72f);
        if (res.movedVertices == 0) {
            spdlog::info("GroundDents: crater moved no vertices (local {:.0f},{:.0f},{:.0f}).", local.x, local.y, local.z);
            p.mesh = std::move(backup);
            return false;
        }
        if (!Rebuild(p)) {
            spdlog::info("GroundDents: rebuilding the land quadrant failed.");
            p.mesh = std::move(backup);
            return false;
        }
        ++p.dents;
        lastDent_ = now;
        spdlog::info("GroundDents: crater at ({:.0f},{:.0f},{:.0f}) r={:.0f}, quadrant now {} verts / {} tris ({} craters).",
                     worldPos.x, worldPos.y, worldPos.z, radius, p.mesh.TotalVertices(), p.mesh.TotalTriangles(), p.dents);
        return true;
    }

    void GroundDents::Tick()
    {
        for (auto it = patches_.begin(); it != patches_.end();) {
            auto& p = it->second;
            // The land unloaded or rebuilt its quadrant: our copy goes with it
            const bool gone = !p.original || !p.original->parent || p.original->parent != p.parent.get() ||
                              p.original->GetRefCount() <= 1;
            if (gone) {
                Retire(p, false);
                it = patches_.erase(it);
                continue;
            }
            ++it;
        }
        for (auto it = retired_.begin(); it != retired_.end();) {
            if (++it->frames < 120 || (it->shape && it->shape->GetRefCount() > 1 && it->frames < 2000)) {
                ++it;
                continue;
            }
            if (it->shape) {
                it->shape->GetGeometryRuntimeData().rendererData = nullptr;
            }
            delete it->rendererData;
            it = retired_.erase(it);
        }
    }

    void GroundDents::Forget()
    {
        for (auto& [k, p] : patches_) {
            if (p.replacement) {
                if (p.parent) {
                    p.parent->DetachChild2(p.replacement.get());
                }
                p.replacement->GetGeometryRuntimeData().rendererData = nullptr;
            }
            delete p.rendererData;
            p.replacement.reset();
            p.original.reset();
            p.parent.reset();
        }
        patches_.clear();
        // Retired shapes were already detached; drop them now
        for (auto& r : retired_) {
            if (r.shape) {
                r.shape->GetGeometryRuntimeData().rendererData = nullptr;
            }
            delete r.rendererData;
        }
        retired_.clear();
    }
}
