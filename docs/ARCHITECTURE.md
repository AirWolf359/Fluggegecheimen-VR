# Fluggegecheimen Architecture

## Module Layout (repository root)

| Module | Layer | Responsibility |
| :--- | :--- | :--- |
| `Geometry/Math3D.h`, `RawMesh.h` | Pure C++23 | Vector/matrix/plane math, seeded RNG, intermediate multi-submesh container |
| `Geometry/PlaneSlicer.*` | Pure C++23 | Sutherland-Hodgman triangle clipping, open-seam boundary loop stitching, ear-clipping 2D caps, centroid rebasing |
| `Geometry/FracturePlanner.*` | Pure C++23 | Category-specific break plans (`PlanTreeFelling`, `PlanRockChipping` core + chips, `PlanBushShatter` capless foliage, `PlanRadialShatter`, `PlanFurnitureOrLongBreak`) |
| `Geometry/BranchSplitter.*` | Pure C++23 | Splits a plant mesh into its natural boughs (first-level piece + everything growing on it) and a rigid core, using `ThirdParty/IFol` |
| `ThirdParty/IFol/Analysis.*`, `Alpha.*` | Pure C++23 (GPL-3.0, Saruzoru) | Plant piece analysis from Interactive Foliage, unchanged |
| `Config/Config.*` | Pure C++23 | Thread-safe INI loader/writer and JSON override/blacklist parser with escape decoding (`Fluggegecheimen.ini`, `Fluggegecheimen_overrides.json`) |
| `Destruction/ObjectClassifier.*` | Pure C++23 | Pure metadata + safety rules classifier (`Tree`, `Bush`, `Rock`, `Furniture`, `Container`, `Pottery`, `GenericProp`) and category HP calculation |
| `Destruction/PersistenceStore.*` | SKSE DLL | SKSE `'SKFR'` co-save serializer and `GameDaysPassed` respawn expiration |
| `Engine/MeshExtractor.*` | SKSE + D3D11 | CPU `rawVertexData` decode + D3D11 staging readback queue (`Renderer::End`), accurate stride/pos/normal/tangent/bitangent decoding, sibling `shaderTag` fallback, owning `NiPointer` shader cache |
| `Engine/RuntimeMeshBuilder.*` | SKSE + D3D11 | Procedural `BSTriShape` (`69284/70655`), vanilla 32-byte `VertexDesc` (`pos+bitanX, half2 uv, norm+bitanY, tan+bitanZ, color`, no `VF_FULLPREC`), parent-attached before `SetupGeometry`, `Feature::kDefault` material & flag sanitization |
| `Physics/HavokBridge.*` | SKSE + Havok | `hkpBoxShape` (`59603/60287`, `0.76x` dynamic half-extents), `HkpRigidBodyCinfo` (`60893/61755`, auto `qualityType=-1`), `hkpRigidBody` (`60132/60887`), `kStatic`/`kClutter` layers, locked `SyncRigidBodyToNode` (`kDirty` + bounds), `RemoveEntity` `hkBool` `sret` fix |
| `Physics/ShardManager.*` | SKSE + D3D11 | Active debris pool, static `Stump`/`CoreChunk` tracking with repeatable core chipping, collidable lookup, live `bhkWorld` sync & retire, 0.35s motion telemetry, 5-frame delayed render-thread COM retire queue |
| `Destruction/HitDetector.*` | SKSE Gameplay | Melee fan, shout cone, projectiles & explosions with `CastWorldOrBushRay` / `FindZeroCollisionTargetAlongRay` sphere intersection for collisionless bushes/flora |
| `Destruction/DestructionController.*` | SKSE Gameplay | Verified `Skyrim.esm` reward/sound FormIDs, structural HP, hit wobble, reference scale baking, `SpawnPlannedShards`, `ClassifyReference`, and `InspectCrosshairTarget` diagnostics |
| `UI/Dx11ImGuiBackend.*`, `SettingsOverlay.*` | SKSE + ImGui | Render hook (`Renderer::End+0x9`), GPU queue pump, horizontal tabbed EN/RU overlay (`Shift+F11`) with rock chipping, bush controls, and crosshair inspector |

## Safety & Concurrency Decisions
- **Collision Removal Ordering**: Source ref Havok collision is detached (`bhkWorldObject::RemoveFromCurrentWorld`) and `TESObjectREFR::Disable()` runs BEFORE shard rigid bodies are inserted into `hkpWorld`, preventing interpenetration impulses.
- **Render-Thread Lifetime Safety**: `BSTriShape::GetGeometryRuntimeData().rendererData` is nulled prior to scene-graph detachment; COM vertex/index buffers and `BSGraphics::TriShape` wrappers are deferred 5 `Renderer::End` frames before deletion.
- **Cross-Cell Material Safety**: `MeshExtractor` stores `NiPointer<BSLightingShaderProperty>` prototypes rather than raw pointers so unloading cells never dangle shader clones.
- **License**: GPL-3.0-or-later. Includes the GPL-3.0 plant analysis of Interactive Foliage (`src/ThirdParty/IFol`, unchanged, author headers kept); other dependencies are MIT/BSD (`THIRD_PARTY_LICENSES.txt`).
