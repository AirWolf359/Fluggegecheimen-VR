#pragma once

#include "Geometry/RawMesh.h"

#include <d3d11.h>
#include <wrl/client.h>

#include <vector>

namespace Fluggegecheimen::Engine
{
    struct GpuShapeAllocation
    {
        RE::BSGraphics::TriShape*            bsTriShape{ nullptr };
        Microsoft::WRL::ComPtr<ID3D11Buffer> vertexBuffer;
        Microsoft::WRL::ComPtr<ID3D11Buffer> indexBuffer;
    };

    struct BuiltShardVisual
    {
        RE::NiPointer<RE::NiNode>       node;
        std::vector<GpuShapeAllocation> allocations;
    };

    class RuntimeMeshBuilder
    {
    public:
        [[nodiscard]] static BuiltShardVisual BuildShardNode(
            ID3D11Device*        device,
            const Geom::RawMesh& rawMesh,
            bool                 stripTreeWindAnim = true,
            int                  maxTriangles = 4000);
    };
}
