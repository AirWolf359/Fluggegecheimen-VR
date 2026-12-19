# Fluggegecheimen VR

> **Unofficial test version for Skyrim VR 1.4.15.** The original mod, Fluggegecheimen, is by **Alhimik**; this is a
> modified version of its 1.3.0 source and is not made or supported by them. Please don't report problems with it to
> the original author. What changed, how to install and how to test: [docs/VR_PORT.md](docs/VR_PORT.md).

The original description follows.

GPL-3.0-or-later SKSE64 procedural 3D mesh destruction and tree felling plugin for **Skyrim SE 1.5.97** and **AE 1.6.1170** (single Address Library DLL, zero `.esp` required).

## Features
- **True Procedural 3D Geometry Slicing**: Reads live geometry (`BSGraphics::TriShape` CPU or D3D11 staging buffer), slices along impact-driven planes, closes open cut faces with planar-UV ear-triangulated caps, and spawns independent `BSTriShape` visuals backed by `hkpRigidBody` + `hkpBoxShape`.
- **Tree Felling & Recursive Log Chopping**: Trees split cleanly near the axe/spell strike into a grounded static stump (`kFixed`) and a falling dynamic trunk (`kBoxInertia`) with topple torque; chopped trunks can be cut again into individual rolling logs and firewood.
- **Branch-Aware Plant Breaking**: Bushes fly apart as their real boughs, fronds and leaf clusters, and a felled tree sheds part of its crown (`bBranchBreak`, `iMaxBranchPieces`, `fTreeBranchShare`). The plant analysis comes from [Interactive Foliage](https://github.com/saruzoru/InteractivePlants) by Saruzoru (GPL-3.0-or-later).
- **Universal Object Categories**: Handles trees, bushes/shrubs/flora (including zero-collision meshes via ray-sphere fallback), boulders/rocks (repeatable surface chipping on large boulders into a static core + flying chips), furniture (tables/chairs/benches), containers (barrels/crates/chests with loot spill), pottery/clutter, and generic static props.
- **Safety Protections**: Ignores actors, quest objects, load doors, persistent refs, disabled objects, craft stations/beds, oversized architecture/terrain (`Fluggegecheimen_overrides.json` + heuristic filtering).
- **Persistence & Timed Respawn**: Stores broken objects in SKSE co-saves (`'SKFR'`) and automatically restores them after configurable `fRespawnDays` or via the in-game Restore action.
- **Horizontal Tabbed ImGui Overlay (`Shift+F11`)**: Live English/Russian configuration panel with hot-apply sliders, tooltips, runtime telemetry, and INI save/reload.

## Build
```bat
build.bat Release
```
Builds `Fluggegecheimen.dll`, runs `FluggegecheimenTests.exe`, and deploys to SE/AE MO2 mod folders when present.

## License
GPL-3.0-or-later, see `LICENSE`. `src/ThirdParty/IFol/` (plant analysis) is from Interactive Foliage, Copyright (C) 2026 Saruzoru, GPL-3.0-or-later. See `THIRD_PARTY_LICENSES.txt`.
