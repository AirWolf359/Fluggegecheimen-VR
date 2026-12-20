#include "Engine/MeshExtractor.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>

namespace Fluggegecheimen::Engine
{
    namespace
    {
        inline constexpr std::size_t kMaxCacheEntries = 256;

        std::size_t GetActualVertexStride(
            const RE::BSGraphics::VertexDesc& vd,
            std::size_t                       byteWidth,
            std::uint16_t                     vertCount) noexcept
        {
            std::uint64_t raw = 0;
            std::memcpy(&raw, &vd, sizeof(raw));
            const std::size_t nibbleStride = static_cast<std::size_t>(raw & 0xFULL) * 4u;
            if (vertCount > 0 && byteWidth > 0 && (byteWidth % vertCount) == 0) {
                const std::size_t exact = byteWidth / vertCount;
                if (exact >= 8 && exact <= 128) {
                    return exact;
                }
            }
            if (nibbleStride >= 8 && nibbleStride <= 128) {
                return nibbleStride;
            }
            auto copy = vd;
            return copy.GetSize();
        }

        float HalfToFloat(std::uint16_t h) noexcept
        {
            const std::uint32_t sign = static_cast<std::uint32_t>(h & 0x8000u) << 16;
            const std::uint32_t exp = (h >> 10) & 0x1Fu;
            const std::uint32_t mant = h & 0x03FFu;

            std::uint32_t fBits = 0;
            if (exp == 0) {
                if (mant != 0) {
                    std::uint32_t e = 127 - 14;
                    std::uint32_t m = mant;
                    while ((m & 0x0400u) == 0) {
                        m <<= 1;
                        --e;
                    }
                    m &= 0x03FFu;
                    fBits = sign | (e << 23) | (m << 13);
                } else {
                    fBits = sign;
                }
            } else if (exp == 31) {
                fBits = sign | 0x7F800000u | (mant << 13);
            } else {
                fBits = sign | ((exp + (127 - 15)) << 23) | (mant << 13);
            }
            float out = 0.0f;
            std::memcpy(&out, &fBits, sizeof(out));
            return out;
        }

        Geom::MaterialHint DetectMaterialHint(RE::BSLightingShaderProperty* shader, std::string_view name, bool isFoliage)
        {
            if (isFoliage) {
                return Geom::MaterialHint::Foliage;
            }
            std::string low{ name };
            for (char& ch : low) {
                ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
            }
            if (low.find("bark") != std::string::npos || low.find("wood") != std::string::npos || low.find("trunk") != std::string::npos) {
                return Geom::MaterialHint::Wood;
            }
            if (low.find("leaf") != std::string::npos || low.find("needle") != std::string::npos || low.find("branch") != std::string::npos) {
                return Geom::MaterialHint::Foliage;
            }
            if (low.find("rock") != std::string::npos || low.find("stone") != std::string::npos) {
                return Geom::MaterialHint::Stone;
            }
            if (shader) {
                if (auto* mat = static_cast<RE::BSLightingShaderMaterialBase*>(shader->GetBaseMaterial())) {
                    if (mat->GetFeature() == RE::BSShaderMaterial::Feature::kEnvironmentMap) {
                        return Geom::MaterialHint::Metal;
                    }
                }
            }
            return Geom::MaterialHint::Unknown;
        }

        void CollectSubMeshesVisitor(
            RE::NiAVObject*                obj,
            const RE::NiTransform&         invRootWorld,
            std::vector<GpuSubMeshSource>& outSources)
        {
            if (!obj || obj->GetAppCulled()) {
                return;
            }

            if (const auto& name = obj->name; !name.empty()) {
                std::string_view sv = name.c_str();
                if (sv.find("EditorMarker") != std::string_view::npos) {
                    return;
                }
            }

            if (auto* geom = obj->AsGeometry()) {
                if (auto* triShape = geom->AsTriShape()) {
                    const auto& triData = triShape->GetTrishapeRuntimeData();
                    const auto& geomData = triShape->GetGeometryRuntimeData();
                    auto* rendererData = geomData.rendererData;

                    if (triData.vertexCount > 0 && triData.triangleCount > 0 && rendererData) {
                        GpuSubMeshSource src{};
                        src.vertexCount = triData.vertexCount;
                        src.triangleCount = triData.triangleCount;
                        using Flag = RE::BSGraphics::Vertex::Flags;
                        src.vertexDesc = geomData.vertexDesc.HasFlag(Flag::VF_VERTEX)
                                             ? geomData.vertexDesc
                                             : rendererData->vertexDesc;
                        src.localToRoot = invRootWorld * geom->world;
                        src.name = obj->name.c_str() ? obj->name.c_str() : "";

                        src.hasVertexColors = src.vertexDesc.HasFlag(Flag::VF_COLORS);
                        src.hasNormals = src.vertexDesc.HasFlag(Flag::VF_NORMAL);
                        src.hasTangents = src.vertexDesc.HasFlag(Flag::VF_TANGENT);
                        src.hasUVs = src.vertexDesc.HasFlag(Flag::VF_UV);

                        if (auto* shaderProp = geomData.shaderProperty.get()) {
                            if (auto* lighting = netimmerse_cast<RE::BSLightingShaderProperty*>(shaderProp)) {
                                if (auto* clonedObj = lighting->Clone()) {
                                    if (auto* clonedLsp = netimmerse_cast<RE::BSLightingShaderProperty*>(clonedObj)) {
                                        src.clonedShader.reset(clonedLsp);
                                    }
                                }
                                using SFlag = RE::BSShaderProperty::EShaderPropertyFlag;
                                src.twoSided = lighting->flags.all(SFlag::kTwoSided);
                                src.isFoliage = lighting->flags.all(SFlag::kTreeAnim);
                            } else {
                                src.isEffect = true;
                            }
                        }

                        if (auto* alphaProp = geomData.alphaProperty.get()) {
                            src.alphaTest = alphaProp->GetAlphaTesting() || alphaProp->GetAlphaBlending();
                            if (auto* clonedAlphaObj = alphaProp->Clone()) {
                                if (auto* clonedAlpha = netimmerse_cast<RE::NiAlphaProperty*>(clonedAlphaObj)) {
                                    src.clonedAlpha.reset(clonedAlpha);
                                }
                            }
                        }

                        src.materialHint = DetectMaterialHint(src.clonedShader.get(), src.name, src.isFoliage);

                        if (rendererData->rawVertexData && rendererData->rawIndexData) {
                            const std::size_t stride = GetActualVertexStride(src.vertexDesc, 0, src.vertexCount);
                            if (stride > 0) {
                                const std::size_t vBytes = static_cast<std::size_t>(src.vertexCount) * stride;
                                const std::size_t iCount = static_cast<std::size_t>(src.triangleCount) * 3;
                                src.rawVertexBytes.resize(vBytes);
                                src.rawIndexWords.resize(iCount);
                                std::memcpy(src.rawVertexBytes.data(), rendererData->rawVertexData, vBytes);
                                std::memcpy(src.rawIndexWords.data(), rendererData->rawIndexData, iCount * sizeof(std::uint16_t));
                            }
                        } else if (rendererData->vertexBuffer && rendererData->indexBuffer) {
                            src.vertexBuffer = reinterpret_cast<ID3D11Buffer*>(rendererData->vertexBuffer);
                            src.indexBuffer = reinterpret_cast<ID3D11Buffer*>(rendererData->indexBuffer);
                        }

                        if (!src.rawVertexBytes.empty() || (src.vertexBuffer && src.indexBuffer)) {
                            outSources.push_back(std::move(src));
                        }
                    }
                }
            }

            if (auto* node = obj->AsNode()) {
                // A switch node (snow/LOD/state variants) draws only its active child: reading every child
                // stacked all variants into the shards.
                if (auto* sw = netimmerse_cast<RE::NiSwitchNode*>(obj)) {
                    const auto& kids = node->GetChildren();
                    if (sw->index >= 0 && static_cast<std::size_t>(sw->index) < kids.size()) {
                        const auto idx = static_cast<std::uint16_t>(sw->index);
                        if (kids[idx]) {
                            CollectSubMeshesVisitor(kids[idx].get(), invRootWorld, outSources);
                        }
                    }
                    return;
                }
                for (auto& child : node->GetChildren()) {
                    if (child) {
                        CollectSubMeshesVisitor(child.get(), invRootWorld, outSources);
                    }
                }
            }
        }

        // Issues a GPU->staging copy; the data is read on a later frame so the CPU never waits for the GPU.
        bool IssueStagingCopy(
            ID3D11Device*                         device,
            ID3D11DeviceContext*                  context,
            ID3D11Buffer*                         srcBuffer,
            Microsoft::WRL::ComPtr<ID3D11Buffer>& outStaging,
            UINT&                                 outBytes)
        {
            outStaging.Reset();
            outBytes = 0;
            if (!device || !context || !srcBuffer) {
                return false;
            }
            D3D11_BUFFER_DESC srcDesc{};
            srcBuffer->GetDesc(&srcDesc);
            if (srcDesc.ByteWidth == 0) {
                return false;
            }

            D3D11_BUFFER_DESC stagingDesc{};
            stagingDesc.ByteWidth = srcDesc.ByteWidth;
            stagingDesc.Usage = D3D11_USAGE_STAGING;
            stagingDesc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
            if (FAILED(device->CreateBuffer(&stagingDesc, nullptr, &outStaging)) || !outStaging) {
                outStaging.Reset();
                return false;
            }
            context->CopyResource(outStaging.Get(), srcBuffer);
            outBytes = srcDesc.ByteWidth;
            return true;
        }

        enum class ReadResult { kDone, kNotReady, kFailed };

        ReadResult TryReadStaging(
            ID3D11DeviceContext*                  context,
            Microsoft::WRL::ComPtr<ID3D11Buffer>& staging,
            UINT                                  bytes,
            bool                                  allowWait,
            std::vector<std::uint8_t>&            outBytes)
        {
            D3D11_MAPPED_SUBRESOURCE mapped{};
            const HRESULT hr = context->Map(staging.Get(), 0, D3D11_MAP_READ, allowWait ? 0u : D3D11_MAP_FLAG_DO_NOT_WAIT, &mapped);
            if (hr == DXGI_ERROR_WAS_STILL_DRAWING) {
                return ReadResult::kNotReady;
            }
            if (FAILED(hr) || !mapped.pData) {
                staging.Reset();
                return ReadResult::kFailed;
            }
            outBytes.resize(bytes);
            std::memcpy(outBytes.data(), mapped.pData, bytes);
            context->Unmap(staging.Get(), 0);
            staging.Reset();
            return ReadResult::kDone;
        }

        Geom::Vec3 TransformNormal(const RE::NiMatrix3& r, const Geom::Vec3& n) noexcept
        {
            const Geom::Vec3 t{
                r.entry[0][0] * n.x + r.entry[0][1] * n.y + r.entry[0][2] * n.z,
                r.entry[1][0] * n.x + r.entry[1][1] * n.y + r.entry[1][2] * n.z,
                r.entry[2][0] * n.x + r.entry[2][1] * n.y + r.entry[2][2] * n.z
            };
            return t.Normalized(n);
        }

        float MatrixDeterminant(const RE::NiMatrix3& m) noexcept
        {
            return m.entry[0][0] * (m.entry[1][1] * m.entry[2][2] - m.entry[1][2] * m.entry[2][1]) -
                   m.entry[0][1] * (m.entry[1][0] * m.entry[2][2] - m.entry[1][2] * m.entry[2][0]) +
                   m.entry[0][2] * (m.entry[1][0] * m.entry[2][1] - m.entry[1][1] * m.entry[2][0]);
        }
    }

    MeshExtractor& MeshExtractor::GetSingleton()
    {
        static MeshExtractor instance;
        return instance;
    }

    bool MeshExtractor::DecodeSubMeshBytes(
        const GpuSubMeshSource& src,
        const std::uint8_t*     vertBytes,
        std::size_t             vertByteLen,
        const std::uint16_t*    indices,
        std::size_t             indexCount,
        Geom::SubMesh&          outSubMesh)
    {
        const std::size_t stride = GetActualVertexStride(src.vertexDesc, vertByteLen, src.vertexCount);
        if (stride == 0 || vertByteLen < static_cast<std::size_t>(src.vertexCount) * stride ||
            indexCount < static_cast<std::size_t>(src.triangleCount) * 3) {
            return false;
        }

        using Attr = RE::BSGraphics::Vertex::Attribute;
        using Flag = RE::BSGraphics::Vertex::Flags;

        const bool hasPos = src.vertexDesc.HasFlag(Flag::VF_VERTEX);
        if (!hasPos) {
            return false;
        }
        const bool fullPrec = src.vertexDesc.HasFlag(Flag::VF_FULLPREC);
        const bool hasUV = src.vertexDesc.HasFlag(Flag::VF_UV);
        const bool hasNormal = src.vertexDesc.HasFlag(Flag::VF_NORMAL);
        const bool hasTangent = src.vertexDesc.HasFlag(Flag::VF_TANGENT);
        const bool hasColors = src.vertexDesc.HasFlag(Flag::VF_COLORS);

        const std::uint32_t offPos = src.vertexDesc.GetAttributeOffset(Attr::VA_POSITION);
        const std::uint32_t offUV = src.vertexDesc.GetAttributeOffset(Attr::VA_TEXCOORD0);
        const std::uint32_t offNorm = src.vertexDesc.GetAttributeOffset(Attr::VA_NORMAL);
        const std::uint32_t offTang = src.vertexDesc.GetAttributeOffset(Attr::VA_BINORMAL);
        const std::uint32_t offCol = src.vertexDesc.GetAttributeOffset(Attr::VA_COLOR);
        const bool posIsFloat32 = fullPrec || (hasUV && offUV >= 12) || (!hasUV && hasNormal && offNorm >= 12) || (!hasUV && !hasNormal && stride >= 16);

        outSubMesh.vertices.clear();
        outSubMesh.vertices.reserve(src.vertexCount);
        outSubMesh.hasVertexColors = true;
        outSubMesh.hasNormals = true;
        outSubMesh.hasTangents = hasTangent;
        outSubMesh.hasUVs = hasUV;
        outSubMesh.isFoliage = src.isFoliage;
        outSubMesh.twoSided = src.twoSided;
        outSubMesh.alphaTest = src.alphaTest;
        outSubMesh.materialHint = src.materialHint;
        outSubMesh.name = src.name;

        for (std::uint16_t v = 0; v < src.vertexCount; ++v) {
            const std::uint8_t* ptr = vertBytes + static_cast<std::size_t>(v) * stride;
            Geom::RawVertex rv{};

            Geom::Vec3 rawPos{};
            if (posIsFloat32 && offPos + 12 <= stride) {
                float px, py, pz;
                std::memcpy(&px, ptr + offPos, 4);
                std::memcpy(&py, ptr + offPos + 4, 4);
                std::memcpy(&pz, ptr + offPos + 8, 4);
                rawPos = { px, py, pz };
            } else if (!posIsFloat32 && offPos + 8 <= stride) {
                std::uint16_t hp[4]{};
                std::memcpy(hp, ptr + offPos, 8);
                rawPos = { HalfToFloat(hp[0]), HalfToFloat(hp[1]), HalfToFloat(hp[2]) };
            }

            if (!rawPos.IsFinite()) {
                rawPos = {};
            }

            const RE::NiPoint3 localPt{ rawPos.x, rawPos.y, rawPos.z };
            const RE::NiPoint3 rootPt = src.localToRoot * localPt;
            rv.pos = { rootPt.x, rootPt.y, rootPt.z };

            if (hasUV && offUV + 4 <= stride) {
                std::uint16_t huv[2]{};
                std::memcpy(huv, ptr + offUV, 4);
                rv.uv = { HalfToFloat(huv[0]), HalfToFloat(huv[1]) };
            }

            if (hasNormal && offNorm + 4 <= stride) {
                const auto* b = ptr + offNorm;
                const Geom::Vec3 rawN{
                    static_cast<float>(b[0]) * (2.0f / 255.0f) - 1.0f,
                    static_cast<float>(b[1]) * (2.0f / 255.0f) - 1.0f,
                    static_cast<float>(b[2]) * (2.0f / 255.0f) - 1.0f
                };
                rv.normal = TransformNormal(src.localToRoot.rotate, rawN);
            }

            if (hasTangent && offTang + 4 <= stride && offNorm + 4 <= stride) {
                const auto* bt = ptr + offTang;
                const auto* bn = ptr + offNorm;
                float bitanX = 0.0f;
                if (posIsFloat32 && offPos + 16 <= stride) {
                    std::memcpy(&bitanX, ptr + offPos + 12, sizeof(float));
                } else if (!posIsFloat32 && offPos + 8 <= stride) {
                    std::uint16_t hbx = 0;
                    std::memcpy(&hbx, ptr + offPos + 6, sizeof(hbx));
                    bitanX = HalfToFloat(hbx);
                }

                // Skyrim VA_BINORMAL packs tangent.xyz + bitangent.z; VA_NORMAL packs normal.xyz + bitangent.y;
                // VA_POSITION.w packs bitangent.x (matches RuntimeMeshBuilder::PackedVertex32).
                const Geom::Vec3 rawT{
                    static_cast<float>(bt[0]) * (2.0f / 255.0f) - 1.0f,
                    static_cast<float>(bt[1]) * (2.0f / 255.0f) - 1.0f,
                    static_cast<float>(bt[2]) * (2.0f / 255.0f) - 1.0f
                };
                const Geom::Vec3 rawB{
                    bitanX,
                    static_cast<float>(bn[3]) * (2.0f / 255.0f) - 1.0f,
                    static_cast<float>(bt[3]) * (2.0f / 255.0f) - 1.0f
                };
                rv.tangent = TransformNormal(src.localToRoot.rotate, rawT);
                if (rawB.IsFinite() && rawB.LengthSq() > 1e-4f) {
                    rv.bitangent = TransformNormal(src.localToRoot.rotate, rawB);
                } else {
                    rv.bitangent = rv.normal.Cross(rv.tangent).Normalized({ 0.0f, 1.0f, 0.0f });
                }
            } else {
                Geom::Vec3 u, t;
                Geom::BuildOrthonormalBasis(rv.normal, u, t);
                rv.tangent = u;
                rv.bitangent = t;
            }

            if (hasColors && offCol + 4 <= stride) {
                std::memcpy(rv.color.data(), ptr + offCol, 4);
            }

            outSubMesh.vertices.push_back(rv);
        }

        const bool flipWinding = (MatrixDeterminant(src.localToRoot.rotate) < 0.0f);
        const std::size_t triCount = src.triangleCount;
        outSubMesh.indices.reserve(triCount * 3);

        for (std::size_t t = 0; t < triCount; ++t) {
            const std::uint16_t i0 = indices[t * 3 + 0];
            const std::uint16_t i1 = indices[t * 3 + 1];
            const std::uint16_t i2 = indices[t * 3 + 2];
            if (i0 < src.vertexCount && i1 < src.vertexCount && i2 < src.vertexCount) {
                if (flipWinding) {
                    outSubMesh.indices.push_back(i0);
                    outSubMesh.indices.push_back(i2);
                    outSubMesh.indices.push_back(i1);
                } else {
                    outSubMesh.indices.push_back(i0);
                    outSubMesh.indices.push_back(i1);
                    outSubMesh.indices.push_back(i2);
                }
            }
        }

        outSubMesh.RecomputeBounds();
        return outSubMesh.TriangleCount() > 0;
    }

    bool MeshExtractor::TryGetCached(
        RE::FormID                                               baseFormID,
        Geom::RawMesh&                                           outMesh,
        std::vector<RE::NiPointer<RE::BSLightingShaderProperty>>& outShaders,
        std::vector<RE::NiPointer<RE::NiAlphaProperty>>&         outAlphas)
    {
        if (baseFormID == 0) {
            return false;
        }
        std::scoped_lock lock(mutex_);
        auto it = cache_.find(baseFormID);
        if (it == cache_.end()) {
            return false;
        }
        it->second.lastUsedTick = lruTick_++;
        outMesh = it->second.mesh;
        outShaders = it->second.shaders;
        outAlphas = it->second.alphas;
        return !outMesh.IsEmpty();
    }

    bool MeshExtractor::ExtractOrQueue(
        RE::NiAVObject*                                          rootNode,
        RE::FormID                                               baseFormID,
        bool                                                     cacheByBaseForm,
        Geom::RawMesh&                                           outSyncMesh,
        std::vector<RE::NiPointer<RE::BSLightingShaderProperty>>& outSyncShaders,
        std::vector<RE::NiPointer<RE::NiAlphaProperty>>&         outSyncAlphas,
        std::function<void(std::uint64_t, bool, Geom::RawMesh)>  onAsyncComplete)
    {
        if (!rootNode) {
            return false;
        }

        if (cacheByBaseForm && baseFormID != 0 &&
            TryGetCached(baseFormID, outSyncMesh, outSyncShaders, outSyncAlphas)) {
            return true;
        }

        // A readback of this model is already queued: join it instead of cloning materials and copying again.
        if (cacheByBaseForm && baseFormID != 0) {
            std::scoped_lock lock(mutex_);
            auto join = [&](auto& queue) {
                for (auto& req : queue) {
                    if (req.cacheByBaseForm && req.baseFormID == baseFormID) {
                        if (onAsyncComplete) {
                            req.onComplete.push_back(std::move(onAsyncComplete));
                        }
                        return true;
                    }
                }
                return false;
            };
            if (join(pendingGpu_) || join(inflightGpu_) || join(completedGpu_)) {
                return false;
            }
        }

        const RE::NiTransform invRoot = rootNode->world.Invert();
        std::vector<GpuSubMeshSource> sources;
        CollectSubMeshesVisitor(rootNode, invRoot, sources);
        // Flames and glows are sheets with an effect shader: not something that breaks into pieces (unless there is
        // nothing else)
        if (std::any_of(sources.begin(), sources.end(), [](const auto& s) { return !s.isEffect; })) {
            std::erase_if(sources, [](const auto& s) { return s.isEffect; });
        }
        if (sources.empty()) {
            if (onAsyncComplete) {
                onAsyncComplete(0, false, {});  // otherwise the caller waits for a result that never comes
            }
            return false;
        }

        bool needsGpu = false;
        for (const auto& s : sources) {
            if (s.rawVertexBytes.empty() || s.rawIndexWords.empty()) {
                needsGpu = true;
                break;
            }
        }

        if (!needsGpu) {
            Geom::RawMesh mesh;
            std::vector<RE::NiPointer<RE::BSLightingShaderProperty>> shaders;
            std::vector<RE::NiPointer<RE::NiAlphaProperty>> alphas;

            for (auto& src : sources) {
                Geom::SubMesh sm{};
                if (DecodeSubMeshBytes(
                        src,
                        src.rawVertexBytes.data(),
                        src.rawVertexBytes.size(),
                        src.rawIndexWords.data(),
                        src.rawIndexWords.size(),
                        sm)) {
                    const std::uint64_t tag = reinterpret_cast<std::uint64_t>(src.clonedShader.get());
                    const std::uint64_t alphaTag = reinterpret_cast<std::uint64_t>(src.clonedAlpha.get());
                    sm.shaderTag = tag;
                    sm.alphaPropTag = alphaTag;

                    if (src.clonedShader || src.clonedAlpha) {
                        std::scoped_lock lock(mutex_);
                        if (src.clonedShader) shaderPrototypes_[tag] = src.clonedShader;
                        if (src.clonedAlpha) alphaPrototypes_[alphaTag] = src.clonedAlpha;
                    }
                    shaders.push_back(std::move(src.clonedShader));
                    alphas.push_back(std::move(src.clonedAlpha));
                    mesh.submeshes.push_back(std::move(sm));
                }
            }
            {
                std::uint64_t fallbackShaderTag = 0;
                for (const auto& existing : mesh.submeshes) {
                    if (existing.shaderTag != 0) {
                        fallbackShaderTag = existing.shaderTag;
                        break;
                    }
                }
                if (fallbackShaderTag != 0) {
                    for (auto& existing : mesh.submeshes) {
                        if (existing.shaderTag == 0) {
                            existing.shaderTag = fallbackShaderTag;
                        }
                    }
                }
            }
            mesh.RecomputeBounds();
            if (!mesh.IsEmpty()) {
                if (cacheByBaseForm && baseFormID != 0) {
                    StoreInCache(baseFormID, mesh, shaders, alphas);
                }
                outSyncMesh = std::move(mesh);
                outSyncShaders = std::move(shaders);
                outSyncAlphas = std::move(alphas);
                return true;
            }
            return false;
        }

        std::scoped_lock lock(mutex_);
        PendingMeshExtract req{};
        req.requestId = nextRequestId_++;
        req.baseFormID = baseFormID;
        req.cacheByBaseForm = cacheByBaseForm;
        req.submeshes = std::move(sources);
        if (onAsyncComplete) {
            req.onComplete.push_back(std::move(onAsyncComplete));
        }
        pendingGpu_.push_back(std::move(req));
        return false;
    }

    void MeshExtractor::PumpGpuReadbacks(ID3D11Device* device, ID3D11DeviceContext* context)
    {
        if (!device || !context) {
            return;
        }

        std::deque<PendingMeshExtract> inflight;
        std::deque<PendingMeshExtract> fresh;
        {
            std::scoped_lock lock(mutex_);
            if (pendingGpu_.empty() && inflightGpu_.empty()) {
                return;
            }
            inflight.swap(inflightGpu_);
            // Limit per-frame staging work to keep frame times smooth
            const std::size_t budget = std::min<std::size_t>(pendingGpu_.size(), 2);
            for (std::size_t i = 0; i < budget; ++i) {
                fresh.push_back(std::move(pendingGpu_.front()));
                pendingGpu_.pop_front();
            }
        }

        // Read back copies issued on earlier frames. Only after several frames is a blocking Map allowed.
        std::deque<PendingMeshExtract> stillWaiting;
        std::vector<PendingMeshExtract> done;
        for (auto& req : inflight) {
            const bool allowWait = ++req.framesWaited >= 8;
            bool ready = true;
            for (auto& src : req.submeshes) {
                if (src.stagingVB) {
                    if (TryReadStaging(context, src.stagingVB, src.stagingVBBytes, allowWait, src.rawVertexBytes) == ReadResult::kNotReady) {
                        ready = false;
                    }
                }
                if (src.stagingIB) {
                    std::vector<std::uint8_t> idxRaw;
                    const auto r = TryReadStaging(context, src.stagingIB, src.stagingIBBytes, allowWait, idxRaw);
                    if (r == ReadResult::kNotReady) {
                        ready = false;
                    } else if (r == ReadResult::kDone && idxRaw.size() >= sizeof(std::uint16_t)) {
                        const std::size_t words = idxRaw.size() / sizeof(std::uint16_t);
                        src.rawIndexWords.resize(words);
                        std::memcpy(src.rawIndexWords.data(), idxRaw.data(), words * sizeof(std::uint16_t));
                    }
                }
            }
            if (ready) {
                done.push_back(std::move(req));
            } else {
                stillWaiting.push_back(std::move(req));
            }
        }

        // Issue copies for new requests; they are read on a later frame.
        for (auto& req : fresh) {
            for (auto& src : req.submeshes) {
                if (!src.rawVertexBytes.empty() && !src.rawIndexWords.empty()) {
                    continue;
                }
                if (src.vertexBuffer && src.indexBuffer) {
                    IssueStagingCopy(device, context, src.vertexBuffer.Get(), src.stagingVB, src.stagingVBBytes);
                    IssueStagingCopy(device, context, src.indexBuffer.Get(), src.stagingIB, src.stagingIBBytes);
                    src.vertexBuffer.Reset();
                    src.indexBuffer.Reset();
                }
            }
            stillWaiting.push_back(std::move(req));
        }

        std::scoped_lock lock(mutex_);
        for (auto& req : stillWaiting) {
            inflightGpu_.push_back(std::move(req));
        }
        for (auto& req : done) {
            completedGpu_.push_back(std::move(req));
        }
    }

    void MeshExtractor::ProcessCompletedOnMainThread()
    {
        std::vector<PendingMeshExtract> ready;
        {
            std::scoped_lock lock(mutex_);
            while (!completedGpu_.empty()) {
                ready.push_back(std::move(completedGpu_.front()));
                completedGpu_.pop_front();
            }
        }

        for (auto& req : ready) {
            Geom::RawMesh mesh;
            std::vector<RE::NiPointer<RE::BSLightingShaderProperty>> shaders;
            std::vector<RE::NiPointer<RE::NiAlphaProperty>> alphas;

            for (auto& src : req.submeshes) {
                if (src.rawVertexBytes.empty() || src.rawIndexWords.empty()) {
                    continue;
                }
                Geom::SubMesh sm{};
                if (DecodeSubMeshBytes(
                        src,
                        src.rawVertexBytes.data(),
                        src.rawVertexBytes.size(),
                        src.rawIndexWords.data(),
                        src.rawIndexWords.size(),
                        sm)) {
                    const std::uint64_t tag = reinterpret_cast<std::uint64_t>(src.clonedShader.get());
                    const std::uint64_t alphaTag = reinterpret_cast<std::uint64_t>(src.clonedAlpha.get());
                    sm.shaderTag = tag;
                    sm.alphaPropTag = alphaTag;

                    if (src.clonedShader || src.clonedAlpha) {
                        std::scoped_lock lock(mutex_);
                        if (src.clonedShader) shaderPrototypes_[tag] = src.clonedShader;
                        if (src.clonedAlpha) alphaPrototypes_[alphaTag] = src.clonedAlpha;
                    }
                    shaders.push_back(std::move(src.clonedShader));
                    alphas.push_back(std::move(src.clonedAlpha));
                    mesh.submeshes.push_back(std::move(sm));
                }
            }

            {
                std::uint64_t fallbackShaderTag = 0;
                for (const auto& existing : mesh.submeshes) {
                    if (existing.shaderTag != 0) {
                        fallbackShaderTag = existing.shaderTag;
                        break;
                    }
                }
                if (fallbackShaderTag != 0) {
                    for (auto& existing : mesh.submeshes) {
                        if (existing.shaderTag == 0) {
                            existing.shaderTag = fallbackShaderTag;
                        }
                    }
                }
            }
            mesh.RecomputeBounds();
            const bool ok = !mesh.IsEmpty();
            if (ok && req.cacheByBaseForm && req.baseFormID != 0) {
                StoreInCache(req.baseFormID, mesh, shaders, alphas);
            }
            for (std::size_t c = 0; c < req.onComplete.size(); ++c) {
                if (!req.onComplete[c]) {
                    continue;
                }
                if (c + 1 == req.onComplete.size()) {
                    req.onComplete[c](req.requestId, ok, std::move(mesh));
                } else {
                    req.onComplete[c](req.requestId, ok, mesh);
                }
            }
        }
    }

    void MeshExtractor::StoreInCache(
        RE::FormID                                                    baseFormID,
        const Geom::RawMesh&                                          mesh,
        const std::vector<RE::NiPointer<RE::BSLightingShaderProperty>>& shaders,
        const std::vector<RE::NiPointer<RE::NiAlphaProperty>>&          alphas)
    {
        std::vector<std::uint64_t> liveTags;
        std::function<void(std::vector<std::uint64_t>&)> provider;
        {
            std::scoped_lock lock(mutex_);
            provider = liveTagProvider_;
        }
        if (provider) {
            provider(liveTags);  // outside our lock: it takes the shard manager's lock
        }

        std::scoped_lock lock(mutex_);
        if (cache_.size() >= kMaxCacheEntries) {
            RE::FormID oldestId = 0;
            std::uint64_t oldestTick = std::numeric_limits<std::uint64_t>::max();
            for (const auto& [k, v] : cache_) {
                if (v.lastUsedTick < oldestTick) {
                    oldestTick = v.lastUsedTick;
                    oldestId = k;
                }
            }
            if (oldestId != 0) {
                // Each extraction clones its own materials; without this they (and their textures) piled up
                // for the whole session.
                if (auto it = cache_.find(oldestId); it != cache_.end()) {
                    for (const auto& sm : it->second.mesh.submeshes) {
                        for (const std::uint64_t tag : { sm.shaderTag, sm.alphaPropTag }) {
                            if (tag != 0 && std::find(liveTags.begin(), liveTags.end(), tag) == liveTags.end()) {
                                shaderPrototypes_.erase(tag);
                                alphaPrototypes_.erase(tag);
                            }
                        }
                    }
                }
                cache_.erase(oldestId);
            }
        }
        CachedBaseMesh entry{};
        entry.mesh = mesh;
        entry.shaders = shaders;
        entry.alphas = alphas;
        entry.lastUsedTick = lruTick_++;
        cache_[baseFormID] = std::move(entry);
    }

    void MeshExtractor::ClearCache()
    {
        std::scoped_lock lock(mutex_);
        cache_.clear();
        shaderPrototypes_.clear();
        alphaPrototypes_.clear();
        pendingGpu_.clear();
        inflightGpu_.clear();
        completedGpu_.clear();
    }

    void MeshExtractor::SetLiveTagProvider(std::function<void(std::vector<std::uint64_t>&)> provider)
    {
        std::scoped_lock lock(mutex_);
        liveTagProvider_ = std::move(provider);
    }

    std::size_t MeshExtractor::GetCachedCount() const
    {
        std::scoped_lock lock(mutex_);
        return cache_.size();
    }

    bool MeshExtractor::GetPrototypeMaterial(
        std::uint64_t                                tag,
        RE::NiPointer<RE::BSLightingShaderProperty>& outShader,
        RE::NiPointer<RE::NiAlphaProperty>&          outAlpha) const
    {
        std::scoped_lock lock(mutex_);
        if (tag == 0) {
            return false;
        }
        if (auto it = shaderPrototypes_.find(tag); it != shaderPrototypes_.end()) {
            outShader = it->second;
            return outShader != nullptr;
        }
        if (auto it = alphaPrototypes_.find(tag); it != alphaPrototypes_.end()) {
            outAlpha = it->second;
            return outAlpha != nullptr;
        }
        return false;
    }
}
