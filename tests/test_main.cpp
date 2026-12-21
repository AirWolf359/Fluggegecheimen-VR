#include "Config/Config.h"
#include "Destruction/VRSwingTracker.h"
#include "Destruction/BreakQueue.h"
#include "Geometry/FloorGuard.h"
#include "Destruction/ObjectClassifier.h"
#include "Geometry/BranchSplitter.h"
#include "Geometry/FracturePlanner.h"
#include "Geometry/MeshDent.h"
#include "Geometry/PlaneSlicer.h"

#include <cmath>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

using namespace Fluggegecheimen;
using namespace Fluggegecheimen::Geom;

namespace
{
    int g_failures = 0;

    void Check(bool cond, const char* msg)
    {
        if (!cond) {
            std::cerr << "[FAIL] " << msg << "\n";
            ++g_failures;
        }
    }

    RawMesh MakeBoxMesh(float hx, float hy, float hz, bool isFoliage = false)
    {
        RawMesh mesh;
        SubMesh sm{};
        sm.hasNormals = true;
        sm.hasUVs = true;
        sm.isFoliage = isFoliage;

        const Vec3 p[8]{
            { -hx, -hy, -hz }, { hx, -hy, -hz }, { hx, hy, -hz }, { -hx, hy, -hz },
            { -hx, -hy,  hz }, { hx, -hy,  hz }, { hx, hy,  hz }, { -hx, hy,  hz }
        };
        const int faces[12][3]{
            { 0, 2, 1 }, { 0, 3, 2 },  // bottom (-Z)
            { 4, 5, 6 }, { 4, 6, 7 },  // top (+Z)
            { 0, 1, 5 }, { 0, 5, 4 },  // front (-Y)
            { 1, 2, 6 }, { 1, 6, 5 },  // right (+X)
            { 2, 3, 7 }, { 2, 7, 6 },  // back (+Y)
            { 3, 0, 4 }, { 3, 4, 7 }   // left (-X)
        };
        const Vec3 normals[6]{
            { 0, 0, -1 }, { 0, 0, 1 }, { 0, -1, 0 }, { 1, 0, 0 }, { 0, 1, 0 }, { -1, 0, 0 }
        };

        for (int f = 0; f < 12; ++f) {
            const Vec3 n = normals[f / 2];
            for (int k = 0; k < 3; ++k) {
                RawVertex rv{};
                rv.pos = p[faces[f][k]];
                rv.normal = n;
                rv.uv = { static_cast<float>(k & 1), static_cast<float>((k >> 1) & 1) };
                sm.indices.push_back(static_cast<std::uint32_t>(sm.vertices.size()));
                sm.vertices.push_back(rv);
            }
        }
        sm.RecomputeBounds();
        mesh.submeshes.push_back(std::move(sm));
        mesh.RecomputeBounds();
        return mesh;
    }

    RawMesh MakeTreeMesh(float trunkRadius, float height)
    {
        RawMesh mesh = MakeBoxMesh(trunkRadius, trunkRadius, height * 0.5f, false);
        for (auto& v : mesh.submeshes[0].vertices) {
            v.pos.z += height * 0.5f;  // base sits at Z=0, crown at Z=height
        }
        // Canopy foliage submesh at upper 40%
        RawMesh canopy = MakeBoxMesh(trunkRadius * 4.0f, trunkRadius * 4.0f, height * 0.25f, true);
        canopy.submeshes[0].alphaTest = true;
        for (auto& v : canopy.submeshes[0].vertices) {
            v.pos.z += height * 0.78f;
        }
        mesh.submeshes.push_back(std::move(canopy.submeshes[0]));
        mesh.RecomputeBounds();
        return mesh;
    }

    void TestWatertightBoxSliceAndCaps()
    {
        const RawMesh box = MakeBoxMesh(20.0f, 30.0f, 40.0f);
        const Plane slicePlane = Plane::FromPointNormal({ 0, 0, 5.0f }, { 0, 0, 1.0f });

        SliceOptions opts{};
        opts.generateCaps = true;
        opts.capUVScale = 0.05f;
        const SliceResult res = PlaneSlicer::SliceMesh(box, slicePlane, opts);

        Check(res.didSplit, "Box should split into front and back halves");
        Check(res.capTriangles >= 4, "Watertight cut should emit >= 2 cap triangles per half");
        Check(res.front.bounds.min.z >= 4.9f && res.front.bounds.max.z <= 40.1f, "Front bounds match upper half");
        Check(res.back.bounds.max.z <= 5.1f && res.back.bounds.min.z >= -40.1f, "Back bounds match lower half");
    }

    void TestConcaveLShapedEarClipping()
    {
        std::vector<Vec2> lShape{
            { 0, 0 }, { 10, 0 }, { 10, 3 }, { 3, 3 }, { 3, 10 }, { 0, 10 }
        };
        const auto tris = PlaneSlicer::TriangulatePolygon2D(lShape);
        Check(tris.size() == (lShape.size() - 2) * 3, "L-shape 6-gon ear-clips into exactly 4 triangles");

        double areaSum = 0.0;
        for (std::size_t i = 0; i + 2 < tris.size(); i += 3) {
            const Vec2 a = lShape[tris[i]];
            const Vec2 b = lShape[tris[i + 1]];
            const Vec2 c = lShape[tris[i + 2]];
            const double triArea = 0.5 * std::abs((b.x - a.x) * (c.y - a.y) - (c.x - a.x) * (b.y - a.y));
            areaSum += triArea;
        }
        // Expected area = 10*10 - 7*7 = 51
        Check(std::abs(areaSum - 51.0) < 0.05, "Concave L-shape triangulated area equals exact 51.0");
    }

    void TestTreeFellingAndRecursiveLogChopping()
    {
        const RawMesh tree = MakeTreeMesh(18.0f, 380.0f);
        FractureParams fp{};
        fp.kind = DestructibleKind::Tree;
        fp.hitPointLocal = { 0.0f, 0.0f, 55.0f };
        fp.hitDirLocal = { 1.0f, 0.0f, 0.0f };
        fp.leaveTreeStump = true;
        fp.trunkToppleForce = 200.0f;
        fp.seed = 42;

        const auto shards = FracturePlanner::PlanFracture(tree, fp);
        Check(shards.size() == 2, "Tree felling should produce exactly 2 parts (Stump + Trunk)");
        bool sawStump = false;
        bool sawTrunk = false;
        PlannedShard fallenTrunk{};
        for (const auto& s : shards) {
            if (s.role == ShardRole::Stump) {
                sawStump = true;
                Check(s.linearVelocityLocal.LengthSq() < 1e-6f, "Stump remains static with zero velocity");
            }
            if (s.role == ShardRole::Trunk) {
                sawTrunk = true;
                Check(s.angularVelocityLocal.LengthSq() > 0.1f, "Felled trunk gets toppling angular velocity");
                fallenTrunk = s;
            }
        }
        Check(sawStump && sawTrunk, "Both tree stump and falling trunk emitted");

        // Chop felled trunk into logs recursively
        FractureParams logParams{};
        logParams.kind = DestructibleKind::Tree;
        logParams.isFallenTrunk = true;
        logParams.recursionDepth = 1;
        logParams.subBreakShards = 2;
        logParams.hitPointLocal = { 0.0f, 0.0f, 10.0f };
        const auto logs = FracturePlanner::PlanFracture(fallenTrunk.mesh, logParams);
        Check(logs.size() >= 2, "Chopping felled trunk produces >= 2 dynamic logs");
        for (const auto& l : logs) {
            Check(l.role == ShardRole::Log, "Recursive trunk chunks are tagged ShardRole::Log");
            Check(!l.mesh.IsEmpty(), "Log mesh is non-empty");
        }
    }

    void TestRockAndTableShatterAndExtentSafety()
    {
        const RawMesh rock = MakeBoxMesh(45.0f, 40.0f, 35.0f);
        FractureParams rp{};
        rp.kind = DestructibleKind::Rock;
        rp.hitPointLocal = { 10.0f, 0.0f, 5.0f };
        rp.shardCount = 6;
        rp.maxShardsPerBreak = 8;
        rp.cutJitter = 0.06f;
        rp.rockChippingMode = false;

        const auto rockShards = FracturePlanner::PlanFracture(rock, rp);
        Check(rockShards.size() >= 4 && rockShards.size() <= 8, "Rock shatter produces 4-8 chunks");
        for (const auto& s : rockShards) {
            Check(!s.mesh.IsEmpty(), "Each rock shard has triangles");
            Check(s.boxHalfExtents.x >= 3.0f && s.boxHalfExtents.y >= 3.0f && s.boxHalfExtents.z >= 3.0f,
                  "Shard Havok half extents are safely clamped >= 3.0 units");
            Check(s.massKg >= 1.5f, "Shard mass is realistic >= 1.5 kg");
        }
    }

    void TestClassifierProtectionsAndOverrides()
    {
        Config::GetSingleton().ResetToDefaults();
        const std::string json = R"({
            "protectedEditorIds": ["Whiterun", "Cliff"],
            "overrides": [{ "pattern": "mycustomboulder", "category": "Rock", "healthScale": 2.0 }]
        })";
        Config::GetSingleton().LoadOverridesFromJsonString(json);
        const auto settings = Config::GetSingleton().GetSettings();
        const auto ovr = Config::GetSingleton().GetOverrides();

        ObjectDescriptor questDesc{};
        questDesc.formType = static_cast<std::uint8_t>(KnownFormType::Container);
        questDesc.editorId = "Barrel01";
        questDesc.isQuestObject = true;
        Check(!ObjectClassifier::Classify(questDesc, settings, ovr).destructible, "Quest object must be protected");

        ObjectDescriptor doorDesc{};
        doorDesc.formType = static_cast<std::uint8_t>(KnownFormType::Door);
        doorDesc.isLoadDoor = true;
        Check(!ObjectClassifier::Classify(doorDesc, settings, ovr).destructible, "Load door must be protected");

        ObjectDescriptor cityWall{};
        cityWall.formType = static_cast<std::uint8_t>(KnownFormType::Static);
        cityWall.editorId = "WhiterunWall01";
        Check(!ObjectClassifier::Classify(cityWall, settings, ovr).destructible, "Override protectedEditorIds blocks architecture");

        ObjectDescriptor customRock{};
        customRock.formType = static_cast<std::uint8_t>(KnownFormType::Static);
        customRock.editorId = "MyCustomBoulder_01";
        customRock.diagonalExtent = 120.0f;
        const auto res = ObjectClassifier::Classify(customRock, settings, ovr);
        Check(res.destructible && res.kind == DestructibleKind::Rock && res.maxHealth > settings.rockChipHP * 1.5f,
              "JSON category override applies Rock type and 2x healthScale");

        ObjectDescriptor fence{};
        fence.formType = static_cast<std::uint8_t>(KnownFormType::Static);
        fence.editorId = "WhiterunFarmFence01";
        fence.modelPath = "Architecture\\Farmhouse\\FarmFence01.nif";
        fence.diagonalExtent = 260.0f;
        const auto fenceRes = ObjectClassifier::Classify(fence, settings, ovr);
        Check(fenceRes.destructible && fenceRes.kind == DestructibleKind::Furniture,
              "Fence under architecture breaks as wood despite a protected name");

        ObjectDescriptor cart{};
        cart.formType = static_cast<std::uint8_t>(KnownFormType::Static);
        cart.editorId = "FarmCart01";
        cart.modelPath = "Clutter\\Cart\\FarmCart01.nif";
        cart.diagonalExtent = 300.0f;
        const auto cartRes = ObjectClassifier::Classify(cart, settings, ovr);
        Check(cartRes.destructible && cartRes.kind == DestructibleKind::Furniture, "Cart breaks as wood");

        auto noCarts = settings;
        noCarts.destroyCarts = false;
        Check(!ObjectClassifier::Classify(cart, noCarts, ovr).destructible, "Cart group toggle switches carts off");

        ObjectDescriptor icicle{};
        icicle.formType = static_cast<std::uint8_t>(KnownFormType::Static);
        icicle.editorId = "IceIcicle01";
        icicle.modelPath = "Landscape\\Ice\\Icicle01.nif";
        icicle.diagonalExtent = 90.0f;
        const auto icRes = ObjectClassifier::Classify(icicle, settings, ovr);
        Check(icRes.destructible && icRes.kind == DestructibleKind::Rock, "Icicle breaks like rock");

        auto blOvr = ovr;
        blOvr.blacklistedModels = { "clutter\\cart\\farmcart01.nif" };
        Check(!ObjectClassifier::Classify(cart, settings, blOvr).destructible, "Blacklisted model never breaks");

        using Kind = Geom::DestructibleKind;
        // "furniture" contains "urn": furniture must not become pottery, through the rules or without them
        OverrideDatabase potteryOvr{};
        potteryOvr.rules.push_back({ "urn|pot|vase", DestructibleKind::Pottery, 0.4f });
        ObjectDescriptor noble{};
        noble.formType = static_cast<std::uint8_t>(KnownFormType::Static);
        noble.diagonalExtent = 120.0f;
        for (const char* model : { "Furniture\\Noble\\NobleChair02.nif", "Hylios\\furniture\\Noble\\NobleConsole02.nif" }) {
            noble.modelPath = model;
            Check(ObjectClassifier::Classify(noble, settings, potteryOvr).kind == DestructibleKind::Furniture, "Furniture is not pottery (rules)");
            Check(ObjectClassifier::Classify(noble, settings, OverrideDatabase{}).kind == DestructibleKind::Furniture, "Furniture is not pottery (built-in)");
        }
        noble.modelPath = "DLC02\\Clutter\\DLC2DarkElfUrn01.nif";
        Check(ObjectClassifier::Classify(noble, settings, potteryOvr).kind == DestructibleKind::Pottery, "An urn is still pottery");
        noble.modelPath = "Furniture\\Urn01.nif";
        Check(ObjectClassifier::Classify(noble, settings, potteryOvr).kind == DestructibleKind::Pottery, "An urn in the furniture folder is pottery");

        Check(!ObjectClassifier::CanSupportObjects(Kind::Tree, "Landscape\\Trees\\TreePineForest02.nif"), "Things under a tree do not stand on it");
        Check(!ObjectClassifier::CanSupportObjects(Kind::Bush, "Landscape\\Plants\\PineShrub02.nif"), "Things under a bush do not stand on it");
        Check(ObjectClassifier::CanSupportObjects(Kind::Tree, "architecture\\whiterun\\wrbuildings\\wrmarketstand02anim.nif"), "A market stall carries its goods");
        Check(ObjectClassifier::CanSupportObjects(Kind::Tree, "Landscape\\Trees\\TreePineForestCutStump01.nif"), "A stump can carry things");
        Check(ObjectClassifier::CanSupportObjects(Kind::Furniture, "Furniture\\Farm\\FarmTable01.nif"), "A table carries things");
    }

    void TestIniParsingRoundTrip()
    {
        auto& cfg = Config::GetSingleton();
        cfg.ResetToDefaults();
        const bool ok = cfg.LoadFromIniString("bEnabled=false\niMinShards=3\niMaxShards=9\niLanguage=1\n");
        Check(ok, "Config::LoadFromIniString succeeds");
        const auto s = cfg.GetSettings();
        Check(!s.enabled && s.minShards == 3 && s.maxShards == 9 && s.language == 1,
              "INI settings parsed and clamped accurately");
        cfg.ResetToDefaults();
    }

    void TestRockChippingPreservesCoreAndSpawnsChips()
    {
        const RawMesh boulder = MakeBoxMesh(120.0f, 110.0f, 95.0f);
        {
            FractureParams fp{};
            fp.kind = DestructibleKind::Rock;
            fp.hitPointLocal = { 0.0f, 0.0f, 0.0f };  // hit events report the origin: must still find a face
            fp.hitDirLocal = { -1.0f, 0.0f, 0.0f };
            fp.rockChipsPerHit = 3;
            fp.rockFlakeSize = 14.0f;
            fp.seed = 77;
            RawMesh remaining;
            const auto flakes = FracturePlanner::PlanRockFlakes(boulder, fp, &remaining);
            Check(!remaining.IsEmpty() && remaining.TotalTriangles() > boulder.TotalTriangles(),
                  "Carved rock keeps its body and gains the crater faces");
            bool allSmall = !flakes.empty();
            for (const auto& f : flakes) {
                const auto he = f.boxHalfExtents;
                allSmall = allSmall && f.role == ShardRole::Debris && std::max({ he.x, he.y, he.z }) < 25.0f;
            }
            std::printf("  rock flakes: %zu pieces\n", flakes.size());
            Check(allSmall, "Rock flakes are small debris pieces off the surface");
        }
        {
            // Sphere carve: a round crater pressed into the -X face of the boulder
            RawMesh dented = boulder;
            dented.RecomputeBounds();
            Vec3 c{}, surf{}, n{};
            const float r = 20.0f;
            const bool picked = PickDentSphere(dented, { 0.0f, 0.0f, 0.0f }, { 1.0f, 0.0f, 0.0f }, r, c, surf, n);
            const auto dr = CarveSphere(dented, c, r);
            float deepest = -1e9f;
            for (const auto& sm : dented.submeshes) {
                for (const auto& v : sm.vertices) {
                    if ((v.pos - surf).Length() < r * 1.5f) {
                        deepest = std::max(deepest, -(v.pos - surf).Dot(n));
                    }
                }
            }
            std::printf("  rock dent: moved=%d added=%d depth=%.1f\n", dr.movedVertices, dr.addedTriangles, deepest);
            Check(picked && dr.movedVertices > 10 && dr.addedTriangles > 0, "Dent refines the face and moves vertices");
            Check(deepest > r * 0.35f && deepest < r * 0.75f, "Dent is a shallow bowl about half a radius deep");
            // Thin leftover (a slab 8 units thick): the dent must never bulge out of the original box
            {
                RawMesh slab = MakeBoxMesh(60.0f, 60.0f, 8.0f);
                slab.RecomputeBounds();
                const AABB before = slab.bounds;
                Vec3 c2{}, s2{}, n2{};
                PickDentSphere(slab, { 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, -1.0f }, 20.0f, c2, s2, n2);
                CarveSphere(slab, c2, 20.0f, 0.3f, 5, 60000, 0.85f, &n2);
                const bool inside = slab.bounds.min.x >= before.min.x - 0.01f && slab.bounds.max.x <= before.max.x + 0.01f &&
                                    slab.bounds.min.y >= before.min.y - 0.01f && slab.bounds.max.y <= before.max.y + 0.01f &&
                                    slab.bounds.min.z >= before.min.z - 0.01f && slab.bounds.max.z <= before.max.z + 0.01f;
                Check(inside, "Dent on a thin piece only pushes inward, never bulges out");
            }
            // Second shot at the same spot: flakes must stay small, not tear off the whole face
            FractureParams fp2{};
            fp2.kind = DestructibleKind::Rock;
            fp2.hitPointLocal = { 0.0f, 0.0f, 0.0f };
            fp2.hitDirLocal = { 1.0f, 0.0f, 0.0f };
            fp2.rockChipsPerHit = 3;
            fp2.rockFlakeSize = 14.0f;
            fp2.seed = 78;
            const auto flakes2 = FracturePlanner::PlanRockFlakes(dented, fp2, nullptr);
            float biggest = 0.0f;
            for (const auto& f : flakes2) {
                biggest = std::max({ biggest, f.boxHalfExtents.x, f.boxHalfExtents.y, f.boxHalfExtents.z });
            }
            std::printf("  second-shot flakes: %zu, biggest half-extent %.1f\n", flakes2.size(), biggest);
            Check(!flakes2.empty() && biggest < 25.0f, "Second shot into a crater still knocks off small flakes");
        }
        {
            // A long stick lying diagonally: its collision box must follow the stick, not the world axes
            RawMesh stick = MakeBoxMesh(200.0f, 6.0f, 6.0f);
            const float c = 0.7071f;
            for (auto& sm : stick.submeshes) {
                for (auto& v : sm.vertices) {
                    const Vec3 p = v.pos;
                    v.pos = { p.x * c - p.y * c, p.x * c + p.y * c, p.z };
                }
            }
            stick.RecomputeBounds();
            FractureParams sp{};
            FastRng rng(5);
            const auto shard = FracturePlanner::FinalizeShard(RawMesh(stick), ShardRole::Debris, sp, {}, rng);
            const auto he = shard.boxHalfExtents;
            const float vol = he.x * he.y * he.z;
            std::printf("  diagonal stick box: %.1f x %.1f x %.1f\n", he.x, he.y, he.z);
            Check(vol < 200.0f * 6.0f * 6.0f * 1.5f, "Debris box is aligned to the piece, not the world axes");
        }
        FractureParams cp{};
        cp.kind = DestructibleKind::Rock;
        cp.hitPointLocal = { 55.0f, 10.0f, 10.0f };
        cp.hitDirLocal = { -1.0f, 0.0f, 0.0f };
        cp.shardCount = 6;
        cp.maxShardsPerBreak = 8;
        cp.cutJitter = 0.05f;
        cp.rockChippingMode = true;
        cp.rockChipsPerHit = 3;
        cp.rockChipSizeRatio = 0.24f;
        cp.rockFullShatterSize = 65.0f;

        const auto shards = FracturePlanner::PlanFracture(boulder, cp);
        Check(shards.size() >= 2 && shards.size() <= 4, "Large boulder strike produces 1 core + 1..3 chips");

        bool hasCore = false;
        int debrisCount = 0;
        PlannedShard coreShard{};
        for (const auto& s : shards) {
            Check(!s.mesh.IsEmpty(), "Each rock core/chip piece has triangles");
            if (s.role == ShardRole::CoreChunk) {
                hasCore = true;
                Check(s.linearVelocityLocal.LengthSq() < 1e-6f, "CoreChunk remains anchored statically");
                coreShard = s;
            } else if (s.role == ShardRole::Debris) {
                ++debrisCount;
                Check(s.linearVelocityLocal.LengthSq() > 1.0f, "Chipped debris flies away from rock face");
            }
        }
        Check(hasCore && debrisCount >= 1, "Boulder chipping emits both CoreChunk and flying chips");

        // Second strike on CoreChunk also chips cleanly until reduced below rockFullShatterSize
        cp.seed += 19;
        cp.hitPointLocal = { coreShard.boxHalfExtents.x * 0.8f, 0.0f, 0.0f };
        const auto secondPass = FracturePlanner::PlanFracture(coreShard.mesh, cp);
        Check(secondPass.size() >= 2, "Second strike on CoreChunk splits further");
    }

    void TestBushClassificationAndZeroCollisionRules()
    {
        Config::GetSingleton().ResetToDefaults();
        const std::string json = R"({
            "protectedEditorIds": ["Whiterun", "Mountain"],
            "overrides": [
                { "pattern": "bush|shrub|fern|thicket|juniper|plants\\", "category": "Bush", "healthScale": 0.35 },
                { "pattern": "tree|pine|aspen|trees\\", "category": "Tree", "healthScale": 1.25 },
                { "pattern": "rock|boulder|cliff", "category": "Rock", "healthScale": 1.4 }
            ]
        })";
        Config::GetSingleton().LoadOverridesFromJsonString(json);
        auto settings = Config::GetSingleton().GetSettings();
        Check(!settings.destroyTrees && !settings.destroyBushes && !settings.playerOnly, "Default categories");
        settings.destroyTrees = settings.destroyBushes = true;
        const auto ovr = Config::GetSingleton().GetOverrides();

        ObjectDescriptor flora{};
        flora.formType = static_cast<std::uint8_t>(KnownFormType::Flora);
        flora.editorId = "TreeFloraJuniper01";
        flora.modelPath = "landscape\\plants\\florajuniperberries01.nif";
        flora.diagonalExtent = 48.0f;
        const auto floraRes = ObjectClassifier::Classify(flora, settings, ovr);
        Check(floraRes.destructible && floraRes.kind == DestructibleKind::Bush,
              "Flora shrub in landscape\\plants\\ classifies as Bush");

        ObjectDescriptor thicket{};
        thicket.formType = static_cast<std::uint8_t>(KnownFormType::Tree);
        thicket.editorId = "TreeThicket01";
        thicket.modelPath = "landscape\\trees\\treethicket01.nif";
        thicket.diagonalExtent = 120.0f;
        const auto thicketRes = ObjectClassifier::Classify(thicket, settings, ovr);
        Check(thicketRes.destructible && thicketRes.kind == DestructibleKind::Bush,
              "Shrub in landscape\\trees\\ classifies as Bush (not Tree)");

        ObjectDescriptor fern{};
        fern.formType = static_cast<std::uint8_t>(KnownFormType::Static);
        fern.editorId = "SwordFern01";
        fern.modelPath = "landscape\\plants\\fern01.nif";
        fern.diagonalExtent = 15.0f;
        const auto fernRes = ObjectClassifier::Classify(fern, settings, ovr);
        Check(fernRes.destructible && fernRes.kind == DestructibleKind::Bush,
              "Small fern in landscape\\plants\\ passes minObjectExtent and classifies as Bush");

        ObjectDescriptor rockCliff{};
        rockCliff.formType = static_cast<std::uint8_t>(KnownFormType::Static);
        rockCliff.editorId = "RockCliff01";
        rockCliff.modelPath = "landscape\\rocks\\rockcliff01.nif";
        rockCliff.diagonalExtent = 340.0f;
        const auto cliffRes = ObjectClassifier::Classify(rockCliff, settings, ovr);
        Check(cliffRes.destructible && cliffRes.kind == DestructibleKind::Rock,
              "RockCliff01 classifies as Rock when Cliff is unblocked");

        Settings disabledBushes = settings;
        disabledBushes.destroyBushes = false;
        Check(!ObjectClassifier::Classify(flora, disabledBushes, ovr).destructible,
              "Disabling destroyBushes blocks Bush classification while keeping Trees");
    }

    // A fern-like bush: fronds of alpha-tested cards fanning out from one base, the wind weight (vertex colour alpha)
    // rising from 0 at the base to 1 at the tip.
    RawMesh MakeFernBush(int fronds)
    {
        RawMesh mesh;
        SubMesh sm{};
        sm.alphaTest = true;
        sm.twoSided = true;
        sm.isFoliage = true;
        constexpr int kSegs = 4;
        constexpr float kLen = 70.0f;
        constexpr float kHalfW = 7.0f;
        for (int f = 0; f < fronds; ++f) {
            const float a = 6.2831853f * static_cast<float>(f) / static_cast<float>(fronds);
            const Vec3 dir = Vec3{ std::cos(a), std::sin(a), 0.9f }.Normalized();
            const Vec3 side{ -std::sin(a), std::cos(a), 0.0f };
            const auto first = static_cast<std::uint32_t>(sm.vertices.size());
            for (int i = 0; i <= kSegs; ++i) {
                const float t = static_cast<float>(i) / kSegs;
                for (int k = 0; k < 2; ++k) {
                    RawVertex v{};
                    v.pos = dir * (6.0f + kLen * t) + side * (k ? kHalfW : -kHalfW);
                    v.normal = side.Cross(dir).Normalized();
                    v.uv = { static_cast<float>(k), t };
                    v.color = { 255, 255, 255, static_cast<std::uint8_t>(std::lround(255.0f * t)) };
                    sm.vertices.push_back(v);
                }
            }
            for (int i = 0; i < kSegs; ++i) {
                const std::uint32_t b = first + static_cast<std::uint32_t>(i * 2);
                sm.indices.insert(sm.indices.end(), { b, b + 1, b + 3, b, b + 3, b + 2 });
            }
        }
        sm.RecomputeBounds();
        mesh.submeshes.push_back(std::move(sm));
        mesh.RecomputeBounds();
        return mesh;
    }

    void TestBranchSplitBreaksBushIntoFronds()
    {
        const RawMesh bush = MakeFernBush(6);
        const auto split = BranchSplitter::Split(bush, 10, false);
        std::size_t tris = split.core.TotalTriangles();
        for (const auto& p : split.pieces) {
            tris += p.mesh.TotalTriangles();
        }
        std::cout << "  branch split: " << split.pieces.size() << " pieces, core " << split.core.TotalTriangles()
                  << " tris, " << split.millis << " ms\n";
        Check(split.pieces.size() >= 3, "Fern bush splits into at least three frond pieces");
        Check(tris == bush.TotalTriangles(), "Branch split keeps every triangle exactly once");

        const auto capped = BranchSplitter::Split(bush, 2, false);
        Check(capped.pieces.size() <= 2, "Branch split honours the piece limit");

        FractureParams params{};
        params.kind = DestructibleKind::Bush;
        params.hitPointLocal = { 20.0f, 0.0f, 20.0f };
        params.maxShardsPerBreak = 12;
        params.seed = 7;
        const auto shards = FracturePlanner::PlanFracture(bush, params);
        Check(shards.size() >= split.pieces.size(), "Bush plan spawns a shard per frond");

        params.branchBreak = false;
        Check(!FracturePlanner::PlanFracture(bush, params).empty(), "Bush plan still works with branch break off");
    }

    // One hand moving along a straight line at a given tip speed; returns the number of strikes seen
    struct SwingRun
    {
        Fluggegecheimen::VRSwingTracker tracker;
        Vec3                            tip{ 0.0f, 80.0f, 100.0f };

        Fluggegecheimen::VRSwingTracker::Frame Step(float metersPerSecond, float dt, float threshold)
        {
            tip.x += metersPerSecond * Fluggegecheimen::VRSwingTracker::kUnitsPerMeter * dt;
            return tracker.Update({ tip.x * 0.2f, 0.0f, 100.0f }, tip, dt, threshold);
        }
    };

    void TestVRSwingTracker()
    {
        for (const float hz : { 45.0f, 72.0f, 90.0f, 120.0f }) {
            const float dt = 1.0f / hz;
            SwingRun    slow{};
            bool        any = false;
            for (int i = 0; i < 60; ++i) {
                any |= slow.Step(2.0f, dt, 4.0f).strike;
            }
            Check(!any, "VR: slow hand movement is not a swing");

            SwingRun fast{};
            int      strikes = 0;
            for (int i = 0; i < 12; ++i) {
                const auto f = fast.Step(7.0f, dt, 4.0f);
                if (f.strike) {
                    ++strikes;
                    Check(std::abs(f.speed - 7.0f) < 0.1f, "VR: swing speed is measured in m/s at any frame rate");
                    Check(f.dir.x > 0.99f, "VR: swing direction follows the weapon");
                    fast.tracker.NotifyHit();
                }
            }
            Check(strikes == 1, "VR: one swing hits once");
            for (int i = 0; i < 6; ++i) {
                fast.Step(0.5f, dt, 4.0f);
            }
            strikes = 0;
            for (int i = 0; i < 12; ++i) {
                if (fast.Step(7.0f, dt, 4.0f).strike) {
                    ++strikes;
                    fast.tracker.NotifyHit();
                }
            }
            Check(strikes == 1, "VR: after slowing down the next swing hits again");
        }

        // Tracking lost for a moment: the hand jumps two metres in one frame, then rests
        SwingRun jump{};
        bool     any = false;
        any |= jump.Step(0.2f, 1.0f / 90.0f, 4.0f).strike;
        any |= jump.Step(180.0f, 1.0f / 90.0f, 4.0f).strike;
        for (int i = 0; i < 10; ++i) {
            any |= jump.Step(0.2f, 1.0f / 90.0f, 4.0f).strike;
        }
        Check(!any, "VR: a tracking jump is not a swing");

        auto& cfg = Fluggegecheimen::Config::GetSingleton();
        cfg.ResetToDefaults();
        cfg.LoadFromIniString("bVRPhysicalSwings=false\nfVRSwingSpeed=6.5\nfVRWeaponLengthScale=99\n");
        const auto s = cfg.GetSettings();
        Check(!s.vrPhysicalSwings && std::abs(s.vrSwingSpeed - 6.5f) < 1e-4f, "VR settings are read from the INI");
        Check(s.vrWeaponLengthScale <= 3.0f, "VR weapon length is clamped");
        cfg.ResetToDefaults();
    }

    void TestSignRoles()
    {
        using Fluggegecheimen::SignRole;
        const auto role = [](const char* model, float x, float y, float z) {
            return Fluggegecheimen::ObjectClassifier::ClassifySign("", model, x, y, z);
        };
        Check(role("Clutter\\Signage\\RoadSigns\\RoadSignPost01.nif", 24, 24, 220) == SignRole::Post, "Sign post by shape");
        Check(role("Clutter\\Signage\\RoadSigns\\Base.nif", 190, 20, 200) == SignRole::Post, "Sign post with an arm");
        Check(role("Clutter/Signage/RoadSigns/Whiterun01.nif", 100, 8, 24) == SignRole::Board, "Board in the same folder");
        Check(role("Clutter\\RoadSignPostWhiterun.nif", 100, 8, 24) == SignRole::Board, "A flat board stays a board despite its name");
        Check(role("Clutter\\WoodPole.nif", 12, 12, 200) == SignRole::Post, "Plain pole can hold signs");
        Check(role("Clutter\\Barrel01.nif", 60, 60, 90) == SignRole::None, "Barrel is no post");
        Check(role("Clutter\\Signage\\Broken.nif", 0, 0, 0) == SignRole::None, "No bounds, no role");

        auto& cfg = Fluggegecheimen::Config::GetSingleton();
        cfg.ResetToDefaults();
        Check(cfg.GetSettings().signsHangOnPost, "Signs hang on posts by default");
        cfg.LoadFromIniString("bSignsHangOnPost=false\n");
        Check(!cfg.GetSettings().signsHangOnPost, "bSignsHangOnPost is read");
        cfg.ResetToDefaults();
    }

    void TestProjectilesAndEffectsNeverBreak()
    {
        using Fluggegecheimen::ObjectClassifier;
        auto& cfg = Fluggegecheimen::Config::GetSingleton();
        cfg.ResetToDefaults();
        const auto classify = [&](int refType, int baseType, const char* model) {
            Fluggegecheimen::ObjectDescriptor d{};
            d.refFormType = static_cast<std::uint8_t>(refType);
            d.formType = static_cast<std::uint8_t>(baseType);
            d.modelPath = model;
            return ObjectClassifier::Classify(d, cfg.GetSettings(), cfg.GetOverrides());
        };
        // The same model as a plain placed object breaks, so only the form type can be what stops it
        Check(classify(0x3D, 34, "Clutter\\Barrel01.nif").destructible, "A placed barrel breaks");
        for (int t = 0x3F; t <= 0x46; ++t) {
            Check(!classify(t, 34, "Clutter\\Barrel01.nif").destructible, "Projectile and hazard references never break");
        }
        for (const int t : { 0x32, 0x33, 0x55, 0x57, 0x58, 0x7D }) {
            Check(!classify(0x3D, t, "Clutter\\Barrel01.nif").destructible, "Projectile and effect base objects never break");
        }
        Check(!classify(0x57, 0x57, "Magic\\FireStormAreaEffect.nif").destructible, "A live explosion never breaks");
        for (const int t : { 24, 28, 32, 34, 36, 38, 39, 40, 0x3D }) {
            Check(!ObjectClassifier::IsTransientEffect(static_cast<std::uint8_t>(t)), "Ordinary objects are not effects");
        }
    }

    void TestBreakQueueSpreadsBursts()
    {
        Fluggegecheimen::BreakQueue<int> q;
        for (int i = 0; i < 5; ++i) {
            q.Push(i);
        }
        std::vector<int> order;
        const auto frame = [&](int limit) {
            q.BeginFrame(limit);
            int n = 0;
            while (auto job = q.TakeNext()) {
                Check(q.TryBreak(), "A job that may start may also break");
                order.push_back(*job);
                ++n;
            }
            return n;
        };
        Check(frame(2) == 2, "Two per frame");
        q.PushFront(99);
        Check(frame(2) == 2, "Still two per frame");
        Check(frame(2) == 2 && frame(2) == 0, "The rest follow, then nothing is left");
        Check(order == std::vector<int>({ 0, 1, 99, 2, 3, 4 }), "In order, with what must go next first");

        // Meshes that arrive late count too
        q.BeginFrame(2);
        q.Push(7);
        Check(q.TryBreak() && q.TryBreak() && !q.TryBreak(), "Late meshes share the same limit");
        Check(!q.TakeNext() && q.Size() == 1, "A full frame starts nothing more and loses nothing");
        Check(frame(0) == 1, "The waiting one breaks later");

        for (int i = 0; i < 50; ++i) {
            q.Push(i);
        }
        Check(frame(0) == 50, "0 means no limit");

        auto& cfg = Fluggegecheimen::Config::GetSingleton();
        cfg.ResetToDefaults();
        Check(cfg.GetSettings().maxBreaksPerFrame == 2, "Two breaks per frame by default");
        cfg.LoadFromIniString("[Physics]\niMaxBreaksPerFrame=5\n");
        Check(cfg.GetSettings().maxBreaksPerFrame == 5, "iMaxBreaksPerFrame is read");
        cfg.LoadFromIniString("[Physics]\niMaxBreaksPerFrame=-3\n");
        Check(cfg.GetSettings().maxBreaksPerFrame == 0, "iMaxBreaksPerFrame is clamped");
        cfg.ResetToDefaults();
    }

    void TestFloorGuard()
    {
        Check(std::abs(Geom::BoxReachDown({ 0, 0, 1 }, { 10, 20, 3 }) - 3.0f) < 1e-4f, "Flat box reach");
        Check(std::abs(Geom::BoxReachDown({ 0, -1, 0 }, { 10, 20, 3 }) - 20.0f) < 1e-4f, "Box on its side reach");
        Check(Geom::FloorLift(50.0f, 5.0f, 0.0f) == 0.0f, "A piece above the floor stays where it is");
        const float lift = Geom::FloorLift(1.0f, 5.0f, 0.0f);
        Check(1.0f + lift - 5.0f > 0.0f && lift < 6.0f, "A piece in the floor is raised just onto it");
        Check(-30.0f + Geom::FloorLift(-30.0f, 5.0f, 0.0f) - 5.0f > 0.0f, "A piece below the floor is raised onto it");
        // Floors can report either side's normal
        for (const float nz : { 1.0f, -1.0f }) {
            const Vec3 p = Geom::BackThroughSurface({ 0, 0, 10 }, { 0, 0, 0 }, { 0, 0, nz }, 4.0f);
            Check(std::abs(p.z - 4.0f) < 1e-4f, "A fallen piece goes back above the floor");
        }
        Check(Geom::BackThroughSurface({ -5, 0, 10 }, { 0, 0, 10 }, { 1, 0, 0 }, 4.0f).x < 0.0f, "A piece goes back to its side of a wall");

        // A shelf standing at 0: the bottle on its top board (70) must not count as the floor, a floor at 5 must
        Check(Geom::FloorSearchTop(0.0f) < 70.0f && Geom::FloorSearchTop(0.0f) > 5.0f, "The floor is searched near the object's foot");

        const std::uint64_t debris = 0x01013049023A6637ull;  // small debris in the game's own table
        for (const std::uint32_t layer : { 1u, 13u, 17u }) {
            Check(Geom::LayerStops(debris, layer), "Statics, terrain and ground stop pieces");
        }
        for (const std::uint32_t layer : { 15u, 27u, 31u, 64u }) {
            Check(!Geom::LayerStops(debris, layer), "Non-collidable, invisible walls and stair helpers do not stop pieces");
        }
    }

    void TestDecorationsBreakWithTheirFurniture()
    {
        using Fluggegecheimen::ObjectClassifier;
        // Dragonsreach: NobleTableLong03 and its runner, bounds from Skyrim.esm
        const Vec3 tableLo{ -302, -60, 0 }, tableHi{ 302, 60, 64 };
        Check(ObjectClassifier::IsDecorationBox({ -302, -37, 24 }, { 302, 37, 63 }, tableLo, tableHi), "A runner lies on its table");
        Check(!ObjectClassifier::IsDecorationBox({ -128, -128, 0 }, { 128, 128, 0 }, tableLo, tableHi), "A floor tile is no decoration");
        Check(!ObjectClassifier::IsDecorationBox({ -35, -36, -31 }, { 34, 36, 514 }, tableLo, tableHi), "A pillar is no decoration");
        Check(!ObjectClassifier::IsDecorationBox({ -302, 50, 10 }, { 302, 90, 63 }, tableLo, tableHi), "A wall panel behind it is no decoration");

        auto& cfg = Fluggegecheimen::Config::GetSingleton();
        cfg.ResetToDefaults();
        auto overrides = cfg.GetOverrides();
        overrides.protectedEditorIds = { "whiterun", "arch" };
        Fluggegecheimen::ObjectDescriptor d{};
        d.refFormType = 0x3D;
        d.formType = 34;
        d.editorId = "NobleTableLong03ClothWR01";
        d.modelPath = "Architecture\\WhiteRun\\WRClutter\\NobleTableLong03ClothWR01.nif";
        d.diagonalExtent = 610.0f;
        Check(!ObjectClassifier::Classify(d, cfg.GetSettings(), overrides).destructible, "The runner cannot be broken by itself");
        d.isDecorationOnBroken = true;
        const auto cls = ObjectClassifier::Classify(d, cfg.GetSettings(), overrides);
        Check(cls.destructible && cls.kind == DestructibleKind::GenericProp, "The runner breaks with its table");
        d.isQuestObject = true;
        Check(!ObjectClassifier::Classify(d, cfg.GetSettings(), overrides).destructible, "Quest objects stay protected");

        // Cloth is a sheet without thickness: it must still give pieces
        auto sheet = MakeBoxMesh(302, 37, 0);
        sheet.submeshes[0].vertices.resize(12);
        sheet.submeshes[0].indices.resize(12);
        sheet.RecomputeBounds();
        FractureParams fp{};
        fp.kind = DestructibleKind::GenericProp;
        Check(FracturePlanner::PlanFracture(sheet, fp).size() > 1, "A flat cloth is cut into pieces");
    }

    void TestSupportedObjectsFallWhole()
    {
        using namespace Fluggegecheimen;
        using OC = ObjectClassifier;
        Check(OC::FallsWhole("", "Hylios\\clutter\\Books\\BookPileLarge01.nif", { 30, 45, 20 }), "A pile of books");
        Check(OC::FallsWhole("", "Clutter\\Common\\InkWell01.nif", { 4, 4, 5 }), "An ink well");
        Check(!OC::FallsWhole("", "Architecture\\Whiterun\\NobleTableLong03ClothWR01.nif", { 100, 60, 10 }), "A table runner breaks");
        Check(!OC::FallsWhole("", "Furniture\\Noble\\NobleShelf02.nif", { 82, 28, 201 }), "A shelf breaks");

        Settings         settings{};
        OverrideDatabase none{};
        ObjectDescriptor d{};
        d.formType = static_cast<std::uint8_t>(KnownFormType::Static);
        d.modelPath = "Clutter\\Common\\InkWell01.nif";
        d.diagonalExtent = 6.0f;
        Check(!OC::Classify(d, settings, none).destructible, "Too small to be broken");
        d.isFalling = true;
        Check(OC::Classify(d, settings, none).destructible, "But it falls");
        d.isQuestObject = true;
        Check(!OC::Classify(d, settings, none).destructible, "Quest objects stay");

        // What a script placed while playing is left alone; what was dropped can still break
        ObjectDescriptor placed{};
        placed.formType = static_cast<std::uint8_t>(KnownFormType::Ammo);  // Durability VR's bursting shield is one
        placed.modelPath = "durability\\ExplodingShield.nif";
        placed.diagonalExtent = 60.0f;
        placed.isCreatedInGame = true;
        Check(OC::Classify(placed, settings, none).reason == std::string("CreatedDuringPlay"), "Placed by a script");
        placed.isFalling = true;
        Check(!OC::Classify(placed, settings, none).destructible, "Also when it would fall");
        placed.formType = static_cast<std::uint8_t>(KnownFormType::Static);
        Check(!OC::Classify(placed, settings, none).destructible, "A static placed by a script");
        ObjectDescriptor dropped{};
        dropped.formType = static_cast<std::uint8_t>(KnownFormType::Potion);
        dropped.modelPath = "Clutter\\Potions\\PotionStaminaLesser.nif";
        dropped.diagonalExtent = 30.0f;
        dropped.isCreatedInGame = true;
        Check(OC::Classify(dropped, settings, none).destructible, "A dropped potion still breaks");

        // A flat box, well away from its own origin
        RawMesh box;
        SubMesh sm;
        for (int i = 0; i < 8; ++i) {
            RawVertex v{};
            v.pos = { (i & 1) ? 120.0f : 100.0f, (i & 2) ? 30.0f : 0.0f, (i & 4) ? 6.0f : 0.0f };
            sm.vertices.push_back(v);
        }
        sm.indices = { 0, 2, 1, 1, 2, 3, 4, 5, 6, 5, 7, 6, 0, 1, 4, 1, 5, 4, 2, 6, 3, 3, 6, 7, 0, 4, 2, 2, 4, 6, 1, 3, 5, 3, 7, 5 };
        box.submeshes.push_back(sm);
        box.RecomputeBounds();
        FractureParams params{};
        const auto     whole = FracturePlanner::PlanWhole(box, params);
        Check(whole.role == ShardRole::Whole && whole.mesh.TotalTriangles() == 12, "It stays in one piece");
        Check(whole.linearVelocityLocal.LengthSq() == 0.0f, "It only falls");
        Check((whole.localOffset - Vec3{ 110.0f, 15.0f, 3.0f }).Length() < 0.5f, "It starts where it stood");
        const auto h = whole.boxHalfExtents;
        Check(std::abs(h.x * h.y * h.z - 10.0f * 15.0f * 3.0f) < 100.0f, "Its collision has its size");

        // Falling objects do not use up the breaks of a frame, up to a limit
        BreakQueue<int> q;
        for (int i = 0; i < 20; ++i) {
            q.Push(i);
        }
        q.BeginFrame(2);
        int started = 0;
        while (q.TakeNext()) {
            q.StartedCheap();
            Check(q.TryBreak(true), "A falling object that may start may also fall");
            ++started;
        }
        Check(started == 6, "Four falling ones for free, then two more");

        auto& cfg = Config::GetSingleton();
        cfg.ResetToDefaults();
        Check(cfg.GetSettings().supportedObjectsFall && cfg.GetSettings().maxFallenObjects == 64, "On by default");
        cfg.LoadFromIniString("[Categories]\nbSupportedObjectsFall=false\niMaxFallenObjects=2\nfFallenObjectLifetimeSec=30\n");
        Check(!cfg.GetSettings().supportedObjectsFall && cfg.GetSettings().maxFallenObjects == 8 && cfg.GetSettings().fallenObjectLifetimeSec == 30.0f,
              "The settings are read and kept in range");
        cfg.ResetToDefaults();
    }

    void TestLightsAndTheirSupports()
    {
        using namespace Fluggegecheimen;
        using OC = ObjectClassifier;
        const auto role = [](KnownFormType t, const char* model) { return OC::ClassifyLight(static_cast<std::uint8_t>(t), "", model); };
        Check(role(KnownFormType::Light, "Clutter\\Candles\\CandleHornTable01.nif") == LightRole::Fixture, "Lit candle");
        Check(role(KnownFormType::Light, "") == LightRole::Flame, "Bare light source");
        Check(role(KnownFormType::Static, "Clutter/TorchSconce01.nif") == LightRole::Fixture, "Static torch");
        Check(role(KnownFormType::MoveableStatic, "Effects\\FXFireWithEmbers01.nif") == LightRole::Flame, "Fire effect");
        Check(role(KnownFormType::Static, "Effects\\FXWaterfallBody.nif") == LightRole::None, "Waterfall");
        Check(role(KnownFormType::Static, "Clutter\\Barrel01.nif") == LightRole::None, "Barrel");
        Check(role(KnownFormType::Misc, "Clutter\\Candle.nif") == LightRole::None, "Loose items fall on their own");

        const Vec3 tableLo{ -60, -30, 0 }, tableHi{ 60, 30, 50 }, postLo{ -8, -8, 0 }, postHi{ 8, 8, 160 };
        Check(OC::ClassifyAttachment({ 10, 0, 50 }, { 16, 6, 62 }, tableLo, tableHi) == Attachment::Rests, "Candle on a table");
        Check(OC::ClassifyAttachment({ 10, 0, 25 }, { 16, 6, 37 }, tableLo, tableHi) == Attachment::Rests, "Candle on a shelf board");
        Check(OC::ClassifyAttachment({ 64, 0, 0 }, { 84, 20, 90 }, tableLo, tableHi) == Attachment::None, "Candelabra on the floor beside it");
        Check(OC::ClassifyAttachment({ 8, -5, 110 }, { 30, 5, 150 }, postLo, postHi) == Attachment::Mounted, "Torch on the side of a post");
        Check(OC::ClassifyAttachment({ -5, -5, 158 }, { 5, 5, 190 }, postLo, postHi) == Attachment::Rests, "Torch on top of a post");
        Check(OC::ClassifyAttachment({ 80, -5, 110 }, { 100, 5, 150 }, postLo, postHi) == Attachment::None, "Torch on another post");
        Check(OC::ClassifyAttachment({ -5, -5, 200 }, { 5, 5, 220 }, tableLo, tableHi) == Attachment::None, "Lamp under the ceiling");
        Check(OC::IsFlameOf({ 13, 3, 66 }, { 10, 0, 50 }, { 16, 6, 62 }, true), "Candle flame");
        Check(!OC::IsFlameOf({ 0, 0, 2 }, tableLo, tableHi, false), "A fire on the floor is not the table's");
        // A shelf turned 45 degrees: its world box reaches 57 units each way, the shelf itself is 20 deep
        const Vec3 shelfLo{ -70, -10, 0 }, shelfHi{ 70, 10, 120 };
        Check(OC::IsInFootprint({ 60, 8, 60 }, shelfLo, shelfHi, 4.0f), "On the shelf");
        Check(!OC::IsInFootprint({ 0, 40, 60 }, shelfLo, shelfHi, 4.0f), "On the wall beside the shelf");
        Check(!OC::IsInFootprint({ 0, 0, 0 }, {}, {}, 4.0f), "No bounds");
        // RuinShelfSmallFull01 at z -87.5: its record starts 25 up, the urns on its lowest board stand 21.5 up
        using RH = OC::RestHeight;
        Check(OC::ClassifyRestHeight(-66.0f, -62.5f, 131.5f) == RH::AtBottom, "Urn on the lowest board, below the record's size");
        Check(OC::ClassifyRestHeight(-87.5f, -87.5f, -10.0f) == RH::AtBottom, "Basket on the floor under a table: the floor decides");
        Check(OC::ClassifyRestHeight(-21.0f, -62.5f, 131.5f) == RH::On, "Pot on a middle board");
        Check(OC::ClassifyRestHeight(140.0f, -62.5f, 131.5f) == RH::On, "Jar on top");
        Check(OC::ClassifyRestHeight(160.0f, -62.5f, 131.5f) == RH::None, "Lamp hanging above");
        Check(OC::ClassifyRestHeight(-75.0f, -62.5f, 131.5f) == RH::None, "Well below it");

        Settings         settings{};
        OverrideDatabase never{};
        never.rules.push_back({ "brazier|lantern", DestructibleKind::None, 1.0f });
        ObjectDescriptor d{};
        d.formType = static_cast<std::uint8_t>(KnownFormType::Light);
        d.modelPath = "Clutter\\Lantern01.nif";
        d.diagonalExtent = 4.0f;
        Check(!OC::Classify(d, settings, never).destructible, "A light cannot be broken by hitting it");
        d.isLightOnBroken = true;
        Check(OC::Classify(d, settings, never).destructible, "It goes when its support goes");
        d.isPersistentRef = d.isScriptedOrLinked = true;
        Check(!OC::Classify(d, settings, never).destructible, "Scripted lights are left alone");

        auto& cfg = Config::GetSingleton();
        cfg.ResetToDefaults();
        Check(cfg.GetSettings().lightsBreakWithSupport, "On by default");
        cfg.LoadFromIniString("bLightsBreakWithSupport=false\n");
        Check(!cfg.GetSettings().lightsBreakWithSupport, "bLightsBreakWithSupport is read");
        cfg.ResetToDefaults();
    }
}

int main()
{
    TestWatertightBoxSliceAndCaps();
    TestConcaveLShapedEarClipping();
    TestTreeFellingAndRecursiveLogChopping();
    TestRockAndTableShatterAndExtentSafety();
    TestClassifierProtectionsAndOverrides();
    TestIniParsingRoundTrip();
    TestRockChippingPreservesCoreAndSpawnsChips();
    TestBushClassificationAndZeroCollisionRules();
    TestBranchSplitBreaksBushIntoFronds();
    TestVRSwingTracker();
    TestSignRoles();
    TestProjectilesAndEffectsNeverBreak();
    TestBreakQueueSpreadsBursts();
    TestFloorGuard();
    TestDecorationsBreakWithTheirFurniture();
    TestLightsAndTheirSupports();
    TestSupportedObjectsFallWhole();

    if (g_failures == 0) {
        std::cout << "[FluggegecheimenTests] All 17 unit test suites PASSED.\n";
        return 0;
    }
    std::cerr << "[FluggegecheimenTests] FAILED suites: " << g_failures << "\n";
    return 1;
}
