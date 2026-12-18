#include "Engine/RuntimeMeshBuilder.h"

#include "Engine/Addresses.h"
#include "Engine/MeshExtractor.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <mutex>
#include <unordered_set>

namespace Fluggegecheimen::Engine
{
    namespace
    {
        std::uint16_t FloatToHalf(float value) noexcept
        {
            std::uint32_t bits = 0;
            std::memcpy(&bits, &value, sizeof(bits));
            const std::uint32_t sign = (bits >> 16) & 0x8000u;
            const std::int32_t  exp = static_cast<std::int32_t>((bits >> 23) & 0xFFu) - 127 + 15;
            const std::uint32_t mant = bits & 0x007FFFFFu;

            if (exp <= 0) {
                if (exp < -10) {
                    return static_cast<std::uint16_t>(sign);
                }
                const std::uint32_t m = (mant | 0x00800000u) >> (14 - exp);
                return static_cast<std::uint16_t>(sign | m);
            }
            if (exp >= 31) {
                return static_cast<std::uint16_t>(sign | 0x7BFFu);
            }
            return static_cast<std::uint16_t>(sign | (static_cast<std::uint32_t>(exp) << 10) | (mant >> 13));
        }

        std::uint8_t FloatToSNormByte(float v) noexcept
        {
            const float clamped = std::clamp(v * 0.5f + 0.5f, 0.0f, 1.0f);
            return static_cast<std::uint8_t>(std::lround(clamped * 255.0f));
        }

        // Full-precision 32-byte NIF BSTriShape vertex layout (matches VertexDesc::GetSize() == 32):
        // [0..15]  float3 position + float bitangent.x
        // [16..19] half2 uv
        // [20..23] unorm8x4 (nx, ny, nz, bitangent.y)
        // [24..27] unorm8x4 (tx, ty, tz, bitangent.z)
        // [28..31] rgba8 vertex colors
        struct PackedVertex32
        {
            float         pos[3];
            float         bitanX;
            std::uint16_t uv[2];
            std::uint8_t  normalBy[4];
            std::uint8_t  tangentBz[4];
            std::uint8_t  color[4];
        };
        static_assert(sizeof(PackedVertex32) == 32);

        RE::BSGraphics::VertexDesc BuildStandardVertexDesc32()
        {
            using Attr = RE::BSGraphics::Vertex::Attribute;
            using Flag = RE::BSGraphics::Vertex::Flags;
            RE::BSGraphics::VertexDesc vd{};
            *reinterpret_cast<std::uint64_t*>(&vd) = 8ull;  // 8 * 4 = 32-byte vertex stride in low nibble
            vd.SetFlag(Flag::VF_VERTEX);
            vd.SetFlag(Flag::VF_UV);
            vd.SetFlag(Flag::VF_NORMAL);
            vd.SetFlag(Flag::VF_TANGENT);
            vd.SetFlag(Flag::VF_COLORS);
            vd.SetAttributeOffset(Attr::VA_TEXCOORD0, 16);
            vd.SetAttributeOffset(Attr::VA_NORMAL, 20);
            vd.SetAttributeOffset(Attr::VA_BINORMAL, 24);
            vd.SetAttributeOffset(Attr::VA_COLOR, 28);
            return vd;
        }

        void ReleaseTempScrapMaterial(RE::BSLightingShaderMaterialBase* mat)
        {
            if (!mat) {
                return;
            }
            mat->diffuseTexture.reset();
            mat->normalTexture.reset();
            mat->rimSoftLightingTexture.reset();
            mat->specularBackLightingTexture.reset();
            mat->textureSet.reset();
            if (auto* mm = RE::MemoryManager::GetSingleton()) {
                if (auto* scrap = mm->GetThreadScrapHeap()) {
                    scrap->Deallocate(mat);
                }
            }
        }

        void SanitizeLightingShader(
            RE::BSLightingShaderProperty* lsp,
            bool                          stripTreeWindAnim,
            bool                          twoSided,
            std::uint64_t                 shaderTag)
        {
            using Flag8 = RE::BSShaderProperty::EShaderPropertyFlag8;
            using Feature = RE::BSShaderMaterial::Feature;

            const auto flagsBefore = lsp->flags.underlying();
            Feature origFeature = Feature::kDefault;
            bool convertedToDefault = false;
            bool hasDiffuse = false;
            bool hasTexSet = false;

            auto* baseMat = lsp->GetBaseMaterial();
            if (baseMat) {
                origFeature = baseMat->GetFeature();
            }

            // Strip incompatible flags BEFORE SetMaterial() since SetMaterial() hashes kGlowMap
            lsp->SetFlags(Flag8::kEnvMap, false);
            lsp->SetFlags(Flag8::kEnvmapLightFade, false);
            lsp->SetFlags(Flag8::kParallax, false);
            lsp->SetFlags(Flag8::kParallaxOcclusion, false);
            lsp->SetFlags(Flag8::kMultiLayerParallax, false);
            lsp->SetFlags(Flag8::kMultiIndexSnow, false);
            lsp->SetFlags(Flag8::kProjectedUV, false);
            lsp->SetFlags(Flag8::kFitSlope, false);
            lsp->SetFlags(Flag8::kSnow, false);
            lsp->SetFlags(Flag8::kOwnEmit, false);
            lsp->SetFlags(Flag8::kRemappableTextures, false);
            if (origFeature != Feature::kDefault) {
                lsp->SetFlags(Flag8::kGlowMap, false);
            }
            if (stripTreeWindAnim || origFeature == Feature::kTreeAnim) {
                lsp->SetFlags(Flag8::kTreeAnim, false);
            }
            if (twoSided) {
                lsp->SetFlags(Flag8::kTwoSided, true);
            }
            lsp->SetFlags(Flag8::kVertexColors, true);
            lsp->SetFlags(Flag8::kZBufferTest, true);
            lsp->SetFlags(Flag8::kZBufferWrite, true);
            lsp->SetFlags(Flag8::kReceiveShadows, true);
            lsp->SetFlags(Flag8::kCastShadows, true);

            if (baseMat && baseMat->GetType() == RE::BSShaderMaterial::Type::kLighting) {
                auto* lmat = static_cast<RE::BSLightingShaderMaterialBase*>(baseMat);
                hasDiffuse = (lmat->diffuseTexture != nullptr);
                hasTexSet = (lmat->textureSet != nullptr);
                if (origFeature != Feature::kDefault) {
                    if (auto* defMat = RE::BSLightingShaderMaterialBase::CreateMaterial(Feature::kDefault)) {
                        defMat->CopyBaseMembers(lmat);
                        if (!defMat->diffuseTexture && defMat->textureSet) {
                            defMat->OnLoadTextureSet(0, defMat->textureSet.get());
                        }
                        hasDiffuse = (defMat->diffuseTexture != nullptr);
                        hasTexSet = (defMat->textureSet != nullptr);
                        lsp->SetMaterial(defMat, false);
                        ReleaseTempScrapMaterial(defMat);
                        convertedToDefault = true;
                    }
                } else if (!lmat->diffuseTexture && lmat->textureSet) {
                    lmat->OnLoadTextureSet(0, lmat->textureSet.get());
                    hasDiffuse = (lmat->diffuseTexture != nullptr);
                }
            }

            static std::mutex s_logMutex;
            static std::unordered_set<std::uint64_t> s_loggedTags;
            std::scoped_lock lk(s_logMutex);
            if (s_loggedTags.insert(shaderTag).second) {
                SKSE::log::debug(
                    "Shard shader tag=0x{:X}: feature={} -> {} flags=0x{:016X} -> 0x{:016X} diffuse={} texSet={} twoSided={}",
                    shaderTag,
                    static_cast<int>(origFeature),
                    convertedToDefault ? 0 : static_cast<int>(origFeature),
                    flagsBefore,
                    lsp->flags.underlying(),
                    hasDiffuse,
                    hasTexSet,
                    twoSided);
            }
        }

        RE::BSTriShape* CreateBSTriShape()
        {
            using Fn = RE::BSTriShape* (*)();
            static REL::Relocation<Fn> func{ Addr::CreateBSTriShape };
            return func();
        }
    }

    BuiltShardVisual RuntimeMeshBuilder::BuildShardNode(
        ID3D11Device*        device,
        const Geom::RawMesh& rawMesh,
        bool                 stripTreeWindAnim,
        int                  maxTriangles)
    {
        BuiltShardVisual result{};
        if (!device || rawMesh.IsEmpty()) {
            return result;
        }

        const auto subCount = static_cast<std::uint16_t>(std::min<std::size_t>(rawMesh.submeshes.size(), 64));
        result.node.reset(RE::NiNode::Create(subCount));
        if (!result.node) {
            return result;
        }

        auto& extractor = MeshExtractor::GetSingleton();
        int remainingTriBudget = std::max(maxTriangles, 100);

        for (const auto& sm : rawMesh.submeshes) {
            if (sm.vertices.empty() || sm.indices.size() < 3 || remainingTriBudget <= 0) {
                continue;
            }

            // Guard uint16 index limit and user triangle cap
            const std::size_t maxVerts = std::min<std::size_t>(sm.vertices.size(), 65535);
            const std::size_t requestedTris = std::min<std::size_t>(
                sm.TriangleCount(),
                static_cast<std::size_t>(remainingTriBudget));

            std::vector<PackedVertex32> packedVerts(maxVerts);
            for (std::size_t i = 0; i < maxVerts; ++i) {
                const auto& sv = sm.vertices[i];
                auto& pv = packedVerts[i];
                pv.pos[0] = sv.pos.x;
                pv.pos[1] = sv.pos.y;
                pv.pos[2] = sv.pos.z;

                const Geom::Vec3 n = sv.normal.Normalized();
                const Geom::Vec3 t = sv.tangent.Normalized({ 1.0f, 0.0f, 0.0f });
                const Geom::Vec3 b = sv.bitangent.Normalized({ 0.0f, 1.0f, 0.0f });

                pv.bitanX = b.x;
                pv.uv[0] = FloatToHalf(sv.uv.x);
                pv.uv[1] = FloatToHalf(sv.uv.y);

                pv.normalBy[0] = FloatToSNormByte(n.x);
                pv.normalBy[1] = FloatToSNormByte(n.y);
                pv.normalBy[2] = FloatToSNormByte(n.z);
                pv.normalBy[3] = FloatToSNormByte(b.y);

                pv.tangentBz[0] = FloatToSNormByte(t.x);
                pv.tangentBz[1] = FloatToSNormByte(t.y);
                pv.tangentBz[2] = FloatToSNormByte(t.z);
                pv.tangentBz[3] = FloatToSNormByte(b.z);

                std::memcpy(pv.color, sv.color.data(), 4);
            }

            std::vector<std::uint16_t> packedIndices;
            packedIndices.reserve(requestedTris * 3);
            for (std::size_t t = 0; t < requestedTris; ++t) {
                const auto i0 = sm.indices[t * 3 + 0];
                const auto i1 = sm.indices[t * 3 + 1];
                const auto i2 = sm.indices[t * 3 + 2];
                if (i0 < maxVerts && i1 < maxVerts && i2 < maxVerts) {
                    packedIndices.push_back(static_cast<std::uint16_t>(i0));
                    packedIndices.push_back(static_cast<std::uint16_t>(i1));
                    packedIndices.push_back(static_cast<std::uint16_t>(i2));
                }
            }

            const auto finalTriCount = static_cast<std::uint16_t>(packedIndices.size() / 3);
            if (finalTriCount == 0) {
                continue;
            }
            remainingTriBudget -= finalTriCount;

            D3D11_BUFFER_DESC vbDesc{};
            vbDesc.Usage = D3D11_USAGE_IMMUTABLE;
            vbDesc.ByteWidth = static_cast<UINT>(packedVerts.size() * sizeof(PackedVertex32));
            vbDesc.BindFlags = D3D11_BIND_VERTEX_BUFFER;
            D3D11_SUBRESOURCE_DATA vbInit{ packedVerts.data(), 0, 0 };

            Microsoft::WRL::ComPtr<ID3D11Buffer> vb;
            if (FAILED(device->CreateBuffer(&vbDesc, &vbInit, &vb)) || !vb) {
                continue;
            }

            D3D11_BUFFER_DESC ibDesc{};
            ibDesc.Usage = D3D11_USAGE_IMMUTABLE;
            ibDesc.ByteWidth = static_cast<UINT>(packedIndices.size() * sizeof(std::uint16_t));
            ibDesc.BindFlags = D3D11_BIND_INDEX_BUFFER;
            D3D11_SUBRESOURCE_DATA ibInit{ packedIndices.data(), 0, 0 };

            Microsoft::WRL::ComPtr<ID3D11Buffer> ib;
            if (FAILED(device->CreateBuffer(&ibDesc, &ibInit, &ib)) || !ib) {
                continue;
            }

            RE::BSTriShape* shape = CreateBSTriShape();
            if (!shape) {
                continue;
            }

            const auto vdesc = BuildStandardVertexDesc32();
            auto* bsTri = new RE::BSGraphics::TriShape{};
            std::memset(bsTri, 0, sizeof(RE::BSGraphics::TriShape));
            bsTri->vertexBuffer = reinterpret_cast<RE::ID3D11Buffer*>(vb.Get());
            bsTri->indexBuffer = reinterpret_cast<RE::ID3D11Buffer*>(ib.Get());
            bsTri->vertexDesc = vdesc;
            bsTri->refCount = 1;

            auto& triData = shape->GetTrishapeRuntimeData();
            triData.triangleCount = finalTriCount;
            triData.vertexCount = static_cast<std::uint16_t>(packedVerts.size());

            auto& geomData = shape->GetGeometryRuntimeData();
            geomData.vertexDesc = vdesc;
            geomData.rendererData = bsTri;

            const auto center = sm.bounds.IsValid() ? sm.bounds.Center() : Geom::Vec3{};
            const float radius = sm.bounds.IsValid() ? std::max(sm.bounds.Diagonal() * 0.5f, 1.0f) : 10.0f;
            shape->GetModelData().modelBound.center = { center.x, center.y, center.z };
            shape->GetModelData().modelBound.radius = radius;

            // Attach cloned & sanitized shader property so shards retain textures cleanly
            RE::NiPointer<RE::BSLightingShaderProperty> protoShader;
            RE::NiPointer<RE::NiAlphaProperty> protoAlpha;
            RE::BSLightingShaderProperty* activeShader = nullptr;
            if (extractor.GetPrototypeMaterial(sm.shaderTag, protoShader, protoAlpha) && protoShader) {
                if (auto* clonedObj = protoShader->Clone()) {
                    if (auto* lsp = netimmerse_cast<RE::BSLightingShaderProperty*>(clonedObj)) {
                        SanitizeLightingShader(lsp, stripTreeWindAnim, sm.twoSided, sm.shaderTag);
                        geomData.shaderProperty.reset(lsp);
                        activeShader = lsp;
                    }
                }
            }
            if (!activeShader) {
                auto* rawProp = RE::malloc<RE::BSLightingShaderProperty>(sizeof(RE::BSLightingShaderProperty));
                std::memset(rawProp, 0, sizeof(RE::BSLightingShaderProperty));
                rawProp->Ctor();
                rawProp->SetFlags(RE::BSShaderProperty::EShaderPropertyFlag8::kVertexColors, true);
                rawProp->SetFlags(RE::BSShaderProperty::EShaderPropertyFlag8::kZBufferTest, true);
                rawProp->SetFlags(RE::BSShaderProperty::EShaderPropertyFlag8::kZBufferWrite, true);
                if (sm.twoSided) {
                    rawProp->SetFlags(RE::BSShaderProperty::EShaderPropertyFlag8::kTwoSided, true);
                }
                auto* mat = RE::BSLightingShaderMaterialBase::CreateMaterial(RE::BSShaderMaterial::Feature::kDefault);
                rawProp->SetMaterial(mat, false);
                ReleaseTempScrapMaterial(mat);
                geomData.shaderProperty.reset(rawProp);
                activeShader = rawProp;
            }

            if (sm.alphaPropTag != 0 && extractor.GetPrototypeMaterial(sm.alphaPropTag, protoShader, protoAlpha) && protoAlpha) {
                if (auto* clonedA = protoAlpha->Clone()) {
                    if (auto* alpha = netimmerse_cast<RE::NiAlphaProperty*>(clonedA)) {
                        geomData.alphaProperty.reset(alpha);
                    }
                }
            }

            shape->SetAppCulled(false);
            shape->GetFlags().set(
                RE::NiAVObject::Flag::kSelectiveUpdate,
                RE::NiAVObject::Flag::kSelectiveUpdateTransforms,
                RE::NiAVObject::Flag::kSelectiveUpdateController);

            // Attach child to parent node BEFORE SetupGeometry so SetupGeometry sees parent hierarchy
            result.node->AttachChild(shape, true);
            activeShader->DoClearRenderPasses();
            activeShader->SetupGeometry(shape);
            activeShader->FinishSetupGeometry(shape);

            GpuShapeAllocation alloc{};
            alloc.bsTriShape = bsTri;
            alloc.vertexBuffer = std::move(vb);
            alloc.indexBuffer = std::move(ib);
            result.allocations.push_back(std::move(alloc));
        }

        if (result.allocations.empty()) {
            result.node.reset();
        }
        return result;
    }
}
