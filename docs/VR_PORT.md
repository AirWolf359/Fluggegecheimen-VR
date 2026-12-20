# Fluggegecheimen for Skyrim VR

Modified version of Fluggegecheimen 1.3.0 (GPL-3.0-or-later, by Alhimik), ported to Skyrim VR 1.4.15 in December 2026.
Version 1.3.4 was released without source in the material used here, so its changes are not included.

**Status:** test build, not an official release. test1 ran in the game for about 17 minutes without a crash; test2 for
about 9 minutes; test3 was tried indoors and its pieces are visible in Dragonsreach. test4 was played by two
people and mostly did what it should, but the game froze once in a large fight; the cause is not known. test5 ran
for about 15 minutes, including a brawl in Dragonsreach, without a freeze or an error. The first
test6 build was played for 11 minutes without a crash, but raised some pieces far too high; the build after it
(`VR test6b loaded`) fixes that and ran for 14 minutes with 209 broken objects and no crash. test7b ran
for 9 minutes in the Dragonsreach brawl, then the game froze; nothing points at this mod, but it is not ruled out. 0.8.0 is
not tested in the game yet. Try it on a spare save first.

## Changes in 0.8.0

- Small objects on broken furniture fall down whole (`bSupportedObjectsFall`). They are copies with a simple box as their
  collision, so a pile of books falls as one block and an urn hardly rolls. They are gone after loading a save.
- Book piles and other objects without a size in their record, and urns and jars, no longer stay in the air.
- Quest, scripted and blacklisted objects stay where they are.
- If the game freezes, wait at least 40 seconds before closing it: the log then says where it stopped (`FreezeWatch`).

Log lines to look for: `on broken 0x... falls`, `stays although what it stood on broke`, `it also stands on`, `fall whole`,
`dropped ref`. The first line of the log names the exact build.

## Changes in test7

Made by H☬SE: torches and candles break with what holds them, and their flames go out. Log lines to look for: `0x... on broken 0x...`,
`held N lights, N flames`, `cannot be cut into pieces`. Lanterns and braziers still cannot be broken by hitting them, but
they go when their support does.

Added while merging:

- A torch or fire beside furniture that stands at an angle is checked against the furniture's real outline, so a torch
  held by a wall stays.
- **New defaults:** trees and bushes do not break (`bDestroyTrees`, `bDestroyBushes`). An INI you already have keeps its own
  values. Set both to `true` to fell trees again. Cobwebs and mushrooms count as bushes.

## Changes in test6

Fixes by H☬SE for pieces that vanish or fall through the floor indoors:

- Pieces start on the floor instead of in it, and are put back if they pass through a floor or wall.
- Pieces of objects that belong to no room are attached to the room they are in, so the game draws them.
- Pieces are kept as long as the player is in their cell.

Added while merging:

- What stood on broken furniture breaks with it, also when its folder is protected, like the table runners in
  Dragonsreach. Walls, floors and quest objects stay. Anything left behind is logged as `stays although what it stood on broke`.

Log lines to look for: `pieces use collision layer`, `started in the floor and were raised`, `went through a surface`.
The object that broke is never counted as a floor or wall, so flakes are not pushed back into the rock they came from.
Moving pieces now cost a little more; if big fights get slower, lower `iMaxActiveShards`.

## Changes in test5

- Flying arrows, explosions, hazards and spell effects no longer count as breakable. test4 broke an arrow in flight. The
  `Impact` log line now shows the type of what was hit as `type=reference/base` (hexadecimal form types).
- When many objects break at once, two break per frame and the others follow in the next frames
  (`iMaxBreaksPerFrame` under `[Physics]`, 0 = no limit). The log says `many objects broke at once` when some have to wait.
  Pieces that break again into smaller ones are not limited.
- Projectiles and explosions can no longer be deleted by the game while the mod is reading them.

## Changes in test4

test3 combined with "1.3.0-vr2", made by H☬SE on top of test1:

- A sign on a breakable post only wobbles when hit, and breaks when its post does (`bSignsHangOnPost`, on by default).
  The log says `Sign held by its post` and names the post. Any tall, thin breakable object touching a sign counts as one.
- Braziers and lanterns never break. This is a rule in `Fluggegecheimen_overrides.json`, so install that file too.

## Changes in test3

All three are bugs in the original 1.3.0 code:

- Every object had 50 HP, whatever the settings said. The HP settings and health scales now work: trees take more hits,
  pottery and bushes break at once.
- Furniture was treated as pottery, because "furniture" contains "urn".
- In interiors divided into rooms (Dragonsreach), broken pieces were attached outside the rooms and not drawn. They now
  go where the object was. The `fractured` log line shows the node as `parent=`.

## Changes in test2

- Felling a tree or bush no longer breaks or loosens everything under its branches.
- Hits reported by the game, and shouts, are handled on the next main-thread update instead of inside the event.
- Debris is removed from the physics world it was created in, also after leaving an interior. Bodies that Havok has locked
  are released once it lets go of them.
- The sharpening wheel is protected like the other crafting stations.
- An object whose mesh cannot be read no longer stays stuck as "pending"; the log says why it did not break.
- Less logging while things break.

## Build

**On GitHub (nothing to install):** put this folder's contents, including `.github`, in a new GitHub repository.
Open its *Actions* tab, wait for *Build Skyrim VR DLL*, and download the `Fluggegecheimen-VR` artifact.

**On Windows:** install Visual Studio 2022 (C++), CMake, git and a full vcpkg clone, set `VCPKG_ROOT`, run `build-vr.bat`.

## Install

Needs SKSEVR and the latest VR Address Library for SKSEVR. Install the built folder with your mod manager.
Do not install the SE/AE `Fluggegecheimen.dll` next to it: both use the same file name.

## First test

1. Start the game and open `Documents\My Games\Skyrim VR\SKSE\Fluggegecheimen.log`. It should contain
   `hooked MainUpdate` and `hooked BSGraphics::Renderer::End`.
2. Load a spare save, draw a melee weapon and swing at a barrel. The log shows `Impact: ... src=vr-swing`.
3. Shoot an arrow at a pot, then chop a small tree.

| Problem | Try |
| --- | --- |
| Nothing in the log when you swing | lower `fVRSwingSpeed` (3 or 2.5) |
| Things break from small movements | raise `fVRSwingSpeed` (5 to 6) |
| The blade passes through before it counts | raise `fVRWeaponLengthScale` (1.2) |
| Frame drops on big breaks | lower `iMaxShards`, `iMaxActiveShards`, `iMaxBranchPieces` |

## Settings menu

Ctrl+F11 opens it on the desktop mirror window, not in the headset; click that window first so it has focus.
Or edit `SKSE\Plugins\Fluggegecheimen.ini` and load a save: the file is read again on every load.

## What changed

- **Separate VR DLL.** Structure layouts differ in VR. One DLL for all versions is refused at compile time: with
  CommonLibSSE-NG v4.39.3 it would allocate scene nodes too small and read the wrong switch-node child.
- **Addresses.** All in `src/Engine/Addresses.h`, with explicit VR offsets. Three are missing from the VR Address Library.
- **Melee.** The original reacts to attack animations, which real swings do not play. `VRSwingTracker` follows both
  controllers in room space (so walking and turning are not swings). One swing is one hit; faster swings hit harder.
  One-handed and two-handed weapons, shields and fists count. Bows, staves and spells use the projectile code.
- **Aiming.** Shouts and the object inspector start at the headset instead of a fixed eye height.
- **Hand and weapon bodies.** Rays share the player's collision group, so they skip the hand and weapon bodies that
  the game and HIGGS add.
- **Removing debris.** `hkpWorld::removeEntity` is called with its real signature. The public CommonLib wrapper drops
  one argument, and the 1.3.0 source does not compile against that library as published.
- **VR defaults** (`Data/VR/Fluggegecheimen.ini`): no one-hit breaking, at most 96 pieces instead of 192, English menu,
  ground craters off (their VR addresses have only one source).
