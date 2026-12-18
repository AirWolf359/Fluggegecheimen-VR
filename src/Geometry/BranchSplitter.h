// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "Geometry/RawMesh.h"

#include <cstdint>
#include <vector>

namespace Fluggegecheimen::Geom
{
    // One bough, leaf cluster or frond of a plant, as found by the plant analysis (ThirdParty/IFol).
    struct BranchPiece
    {
        RawMesh       mesh;
        Vec3          pivot{};             // where it joins what it grows from
        Vec3          axis{ 0.0f, 0.0f, 1.0f };  // pivot towards the free end
        float         length{ 0.0f };
        std::uint32_t triangles{ 0 };
    };

    struct BranchSplit
    {
        std::vector<BranchPiece> pieces;   // largest first
        RawMesh                  core;     // trunk, thick limbs and everything that does not come off
        float                    millis{ 0.0f };
    };

    class BranchSplitter
    {
    public:
        // Splits a plant mesh (model space, already scaled) along its natural branches. Each first-level piece
        // comes with every piece that grows on it. At most a_maxPieces are returned; the rest stay in core.
        // Returns no pieces when the mesh is not a plant the analysis can read.
        [[nodiscard]] static BranchSplit Split(const RawMesh& a_mesh, int a_maxPieces, bool a_isTree);
    };
}
