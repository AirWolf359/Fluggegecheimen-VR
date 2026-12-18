// SPDX-License-Identifier: GPL-3.0-or-later
#include "Geometry/BranchSplitter.h"

#include "ThirdParty/IFol/Analysis.h"

#include <algorithm>
#include <chrono>
#include <numeric>

namespace Fluggegecheimen::Geom
{
    namespace
    {
        // Copies the listed triangles of one submesh into a new compact submesh.
        SubMesh ExtractTriangles(const SubMesh& a_src, const std::vector<std::uint32_t>& a_tris)
        {
            SubMesh out{};
            out.shaderTag = a_src.shaderTag;
            out.alphaPropTag = a_src.alphaPropTag;
            out.hasVertexColors = a_src.hasVertexColors;
            out.hasNormals = a_src.hasNormals;
            out.hasTangents = a_src.hasTangents;
            out.hasUVs = a_src.hasUVs;
            out.isFoliage = a_src.isFoliage;
            out.twoSided = a_src.twoSided;
            out.alphaTest = a_src.alphaTest;
            out.materialHint = a_src.materialHint;
            out.name = a_src.name;

            std::vector<std::int32_t> remap(a_src.vertices.size(), -1);
            out.indices.reserve(a_tris.size() * 3);
            for (const std::uint32_t t : a_tris) {
                for (int k = 0; k < 3; ++k) {
                    const std::uint32_t vi = a_src.indices[t * 3 + k];
                    if (remap[vi] < 0) {
                        remap[vi] = static_cast<std::int32_t>(out.vertices.size());
                        out.vertices.push_back(a_src.vertices[vi]);
                    }
                    out.indices.push_back(static_cast<std::uint32_t>(remap[vi]));
                }
            }
            out.RecomputeBounds();
            return out;
        }

        Vec3 ToVec(const IFol::Analysis::V3& a_v) noexcept
        {
            return { a_v.x, a_v.y, a_v.z };
        }
    }

    BranchSplit BranchSplitter::Split(const RawMesh& a_mesh, int a_maxPieces, bool a_isTree)
    {
        using namespace IFol::Analysis;
        BranchSplit out{};
        if (a_mesh.IsEmpty() || a_maxPieces <= 0) {
            return out;
        }
        const auto start = std::chrono::steady_clock::now();

        // The analysis reads 16-bit triangle lists; a submesh too large for that keeps to the core.
        std::vector<Source> sources;
        std::vector<std::size_t> sourceOf;  // submesh index of each source
        sources.reserve(a_mesh.submeshes.size());
        for (std::size_t s = 0; s < a_mesh.submeshes.size(); ++s) {
            const auto& sm = a_mesh.submeshes[s];
            if (sm.vertices.empty() || sm.vertices.size() > 0xFFFF || sm.indices.size() < 3) {
                continue;
            }
            Source src{};
            src.pos.reserve(sm.vertices.size());
            src.uv.reserve(sm.vertices.size() * 2);
            bool anyWind = false;
            for (const auto& v : sm.vertices) {
                src.pos.push_back({ v.pos.x, v.pos.y, v.pos.z });
                src.uv.push_back(v.uv.x);
                src.uv.push_back(v.uv.y);
                anyWind = anyWind || v.color[3] != 255;
            }
            // The game keeps the wind weight in vertex colour alpha; all opaque means the shape has none.
            if (sm.hasVertexColors && anyWind) {
                src.wind.reserve(sm.vertices.size());
                for (const auto& v : sm.vertices) {
                    src.wind.push_back(static_cast<float>(v.color[3]) / 255.0f);
                }
            }
            src.idx.reserve(sm.indices.size());
            for (const std::uint32_t i : sm.indices) {
                src.idx.push_back(static_cast<std::uint16_t>(i));
            }
            src.card = sm.alphaTest;
            src.canSplit = false;  // no added vertices: every triangle keeps its own vertex data
            sources.push_back(std::move(src));
            sourceOf.push_back(s);
        }
        if (sources.empty()) {
            return out;
        }

        Params params{};
        params.grown = true;
        params.subdivide = 0;
        params.segments = 1;
        params.boughSegment = 0.0f;  // whole boughs: a bough that breaks off goes in one piece
        params.strands = 1;
        params.maxPieces = 96;
        params.maxChildren = 10;
        if (!a_isTree) {
            // A bush has no trunk worth keeping: only really thick wood stays put.
            params.rigidRadius = 12.0f;
        }

        const Result result = Analyse(sources, params);
        if (result.pieces.empty()) {
            out.core = a_mesh;
            return out;
        }

        // Each triangle goes with the first-level piece it (or the piece it sits on) belongs to.
        std::vector<std::int32_t> topOf(result.pieces.size(), -1);
        for (std::size_t p = 0; p < result.pieces.size(); ++p) {
            const auto parent = result.pieces[p].parent;
            topOf[p] = parent < 0 ? static_cast<std::int32_t>(p) : topOf[static_cast<std::size_t>(parent)];
        }

        // per first-level piece, per submesh: its triangles
        std::vector<std::vector<std::vector<std::uint32_t>>> trisOf(result.pieces.size());
        std::vector<std::uint32_t> triCount(result.pieces.size(), 0);
        std::vector<std::vector<std::uint32_t>> coreTris(a_mesh.submeshes.size());
        std::vector<bool> analysed(a_mesh.submeshes.size(), false);

        for (std::size_t si = 0; si < sources.size(); ++si) {
            const std::size_t s = sourceOf[si];
            analysed[s] = true;
            const auto& pieceOfTri = si < result.pieceOfTri.size() ? result.pieceOfTri[si] : std::vector<std::int16_t>{};
            const std::size_t tris = a_mesh.submeshes[s].TriangleCount();
            for (std::uint32_t t = 0; t < tris; ++t) {
                const std::int32_t piece = t < pieceOfTri.size() ? pieceOfTri[t] : -1;
                if (piece < 0 || static_cast<std::size_t>(piece) >= topOf.size()) {
                    coreTris[s].push_back(t);
                    continue;
                }
                const auto top = static_cast<std::size_t>(topOf[static_cast<std::size_t>(piece)]);
                if (trisOf[top].empty()) {
                    trisOf[top].resize(a_mesh.submeshes.size());
                }
                trisOf[top][s].push_back(t);
                ++triCount[top];
            }
        }

        // Largest first; small scraps (a few triangles) are not worth a rigid body and stay with the core.
        std::vector<std::size_t> order;
        for (std::size_t p = 0; p < result.pieces.size(); ++p) {
            if (triCount[p] >= 4) {
                order.push_back(p);
            }
        }
        std::sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) { return triCount[a] > triCount[b]; });

        const std::size_t keep = std::min<std::size_t>(order.size(), static_cast<std::size_t>(a_maxPieces));
        for (std::size_t o = 0; o < order.size(); ++o) {
            const std::size_t p = order[o];
            if (o >= keep) {
                for (std::size_t s = 0; s < trisOf[p].size(); ++s) {
                    coreTris[s].insert(coreTris[s].end(), trisOf[p][s].begin(), trisOf[p][s].end());
                }
                continue;
            }
            BranchPiece bp{};
            for (std::size_t s = 0; s < trisOf[p].size(); ++s) {
                if (!trisOf[p][s].empty()) {
                    bp.mesh.submeshes.push_back(ExtractTriangles(a_mesh.submeshes[s], trisOf[p][s]));
                }
            }
            bp.mesh.RecomputeBounds();
            const auto& piece = result.pieces[p];
            bp.pivot = ToVec(piece.pivot);
            bp.axis = ToVec(piece.axis).Normalized({ 0.0f, 0.0f, 1.0f });
            bp.length = piece.reach > 0.0f ? piece.reach : piece.length;
            bp.triangles = triCount[p];
            out.pieces.push_back(std::move(bp));
        }

        for (std::size_t s = 0; s < a_mesh.submeshes.size(); ++s) {
            if (!analysed[s]) {
                out.core.submeshes.push_back(a_mesh.submeshes[s]);
                continue;
            }
            std::sort(coreTris[s].begin(), coreTris[s].end());
            if (!coreTris[s].empty()) {
                out.core.submeshes.push_back(ExtractTriangles(a_mesh.submeshes[s], coreTris[s]));
            }
        }
        out.core.RecomputeBounds();
        out.millis = std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - start).count();
        return out;
    }
}
