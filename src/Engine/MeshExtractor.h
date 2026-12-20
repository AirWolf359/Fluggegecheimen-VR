#pragma once

#include "Geometry/RawMesh.h"

#include <d3d11.h>
#include <wrl/client.h>

#include <cstdint>
#include <deque>
#include <functional>
#include <mutex>
#include <unordered_map>
#include <vector>

namespace Fluggegecheimen::Engine
{
    struct GpuSubMeshSource
    {
        Microsoft::WRL::ComPtr<ID3D11Buffer> vertexBuffer;
        Microsoft::WRL::ComPtr<ID3D11Buffer> indexBuffer;
        RE::BSGraphics::VertexDesc           vertexDesc{};
        std::uint16_t                        vertexCount{ 0 };
        std::uint16_t                        triangleCount{ 0 };
        RE::NiTransform                      localToRoot{};
        RE::NiPointer<RE::BSLightingShaderProperty> clonedShader;
        RE::NiPointer<RE::NiAlphaProperty>          clonedAlpha;
        bool                                 hasVertexColors{ true };
        bool                                 hasNormals{ true };
        bool                                 hasTangents{ true };
        bool                                 hasUVs{ true };
        bool                                 isEffect{ false };
        bool                                 isFoliage{ false };
        bool                                 twoSided{ false };
        bool                                 alphaTest{ false };
        Geom::MaterialHint                   materialHint{ Geom::MaterialHint::Unknown };
        std::string                          name;

        // Staging copies issued on one frame and read back on a later one (no GPU stall)
        Microsoft::WRL::ComPtr<ID3D11Buffer> stagingVB;
        Microsoft::WRL::ComPtr<ID3D11Buffer> stagingIB;
        UINT                                 stagingVBBytes{ 0 };
        UINT                                 stagingIBBytes{ 0 };

        // Staging readback data populated on render thread
        std::vector<std::uint8_t>            rawVertexBytes;
        std::vector<std::uint16_t>           rawIndexWords;
    };

    struct PendingMeshExtract
    {
        std::uint64_t                 requestId{ 0 };
        RE::FormID                    baseFormID{ 0 };
        bool                          cacheByBaseForm{ true };
        std::vector<GpuSubMeshSource> submeshes;
        Geom::RawMesh                 decodedCpuMesh;
        // Several hits on the same model while its readback is in flight share one request
        std::vector<std::function<void(std::uint64_t, bool, Geom::RawMesh)>> onComplete;
        int                           framesWaited{ 0 };
    };

    struct CachedBaseMesh
    {
        Geom::RawMesh mesh;
        std::vector<RE::NiPointer<RE::BSLightingShaderProperty>> shaders;
        std::vector<RE::NiPointer<RE::NiAlphaProperty>>          alphas;
        std::uint64_t lastUsedTick{ 0 };
    };

    class MeshExtractor
    {
    public:
        static MeshExtractor& GetSingleton();

        // Returns cached mesh synchronously if present (fast path).
        bool TryGetCached(
            RE::FormID                                               baseFormID,
            Geom::RawMesh&                                           outMesh,
            std::vector<RE::NiPointer<RE::BSLightingShaderProperty>>& outShaders,
            std::vector<RE::NiPointer<RE::NiAlphaProperty>>&         outAlphas);

        // Decodes immediately if all rawVertexData/rawIndexData are in RAM;
        // otherwise queues GPU staging readback for next Renderer::End.
        // Returns true if completed synchronously and outMesh was filled!
        bool ExtractOrQueue(
            RE::NiAVObject*                                          rootNode,
            RE::FormID                                               baseFormID,
            bool                                                     cacheByBaseForm,
            Geom::RawMesh&                                           outSyncMesh,
            std::vector<RE::NiPointer<RE::BSLightingShaderProperty>>& outSyncShaders,
            std::vector<RE::NiPointer<RE::NiAlphaProperty>>&         outSyncAlphas,
            std::function<void(std::uint64_t, bool, Geom::RawMesh)>  onAsyncComplete);

        // Render-thread hook: performs staging copies for queued GPU extracts
        void PumpGpuReadbacks(ID3D11Device* device, ID3D11DeviceContext* context);

        // Main-thread pump: finishes decoding copied GPU bytes & delivers callbacks
        void ProcessCompletedOnMainThread();

        void ClearCache();

        // Drops cached prototype materials of evicted meshes that no live shard still uses.
        void SetLiveTagProvider(std::function<void(std::vector<std::uint64_t>&)> provider);
        [[nodiscard]] std::size_t GetCachedCount() const;

        // Exposed so DestructionController can look up detached prototypes safely
        bool GetPrototypeMaterial(
            std::uint64_t                                tag,
            RE::NiPointer<RE::BSLightingShaderProperty>& outShader,
            RE::NiPointer<RE::NiAlphaProperty>&          outAlpha) const;

    private:
        MeshExtractor() = default;

        static bool DecodeSubMeshBytes(
            const GpuSubMeshSource& src,
            const std::uint8_t*     vertBytes,
            std::size_t             vertByteLen,
            const std::uint16_t*    indices,
            std::size_t             indexCount,
            Geom::SubMesh&          outSubMesh);

        void StoreInCache(
            RE::FormID                                                    baseFormID,
            const Geom::RawMesh&                                          mesh,
            const std::vector<RE::NiPointer<RE::BSLightingShaderProperty>>& shaders,
            const std::vector<RE::NiPointer<RE::NiAlphaProperty>>&          alphas);

        mutable std::mutex mutex_;
        std::uint64_t nextRequestId_{ 1 };
        std::uint64_t lruTick_{ 1 };

        std::unordered_map<RE::FormID, CachedBaseMesh> cache_;
        std::unordered_map<std::uint64_t, RE::NiPointer<RE::BSLightingShaderProperty>> shaderPrototypes_;
        std::unordered_map<std::uint64_t, RE::NiPointer<RE::NiAlphaProperty>>          alphaPrototypes_;

        std::function<void(std::vector<std::uint64_t>&)> liveTagProvider_;

        std::deque<PendingMeshExtract> pendingGpu_;
        std::deque<PendingMeshExtract> inflightGpu_;
        std::deque<PendingMeshExtract> completedGpu_;
        std::vector<PendingMeshExtract> completedToDeliver_;
    };
}
