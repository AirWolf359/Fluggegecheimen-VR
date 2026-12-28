# Changelog

Versions of this port are counted on their own, as major.minor.patch: the middle number goes up for new features, the last
one for fixes, and 1.0.0 will be the first public release. All of them are based on Fluggegecheimen 1.3.0. The earlier test
builds keep their names below and would have been:

| Test build | Version |
|---|---|
| test6b | 0.6.1 |
| test7 | 0.7.0 |
| test7b | 0.7.1 |

## 0.8.1 (not released yet)
- The freeze log is quieter: while a save loads or a loading screen is up, it only reports after 2 minutes, and a long
  load gets one short line instead of a stack. It can be turned off (`bFreezeWatch`, "Log Freezes" in the menu). It is a
  testing aid and will be taken out before a public release.

## 0.8.0 (2026-12-20)
- Small objects on broken furniture fall down whole instead of breaking: books, pots, plates, candlesticks, ink wells
  (`bSupportedObjectsFall`). They can still be smashed on the floor. They stay for 10 minutes or until a save is loaded
  (`iMaxFallenObjects`, `fFallenObjectLifetimeSec`). Cloth, signs and big objects break as before.
- Objects without a size in their record are noticed, like the book piles of some modlists: their collision is measured.
- Urns, jars and other containers on broken furniture are noticed. Empty ones fall; the others break and spill their contents.
- Things on the lowest board of a shelf fall with it too (the urns on the ruin shelves in Farengar's study). Things on the floor under furniture still stay.
- Breaking an urn or pot that is a container spills its contents instead of deleting them.
- What also stands on something else stays when one of the two breaks.
- Objects a script places while playing are left alone, such as another mod's effects (Durability VR's bursting shield) or
  arrows. Things that were dropped or spilled can still be broken.
- Freeze detector: if the game stops for 10 seconds, the log says whether it stopped inside this mod, at which step, and
  which modules are on the main thread's stack (`FreezeWatch` lines).

## 1.3.0 VR test7 (modified version, 2026-12-20)
Made by H☬SE:
- Torches on a post and candles on a table or shelf no longer float when it breaks: they break with it
  (`bLightsBreakWithSupport`). Lights that a wall, the floor or other furniture also holds stay.
- Flames, smoke and glow placed as objects of their own go out with the torch or candle they belong to.
- Flame sheets in a mesh no longer turn into solid pieces.
- What loses its support but cannot be cut into pieces vanishes instead of hanging in the air.

Added while merging (test7b):
- A wall torch or a separate fire beside furniture that stands at an angle is no longer taken for part of it.
- Trees and bushes do not break by default (`bDestroyTrees`, `bDestroyBushes`). NPC hits still break things
  (`bPlayerOnly=false`).

## 1.3.0 VR test6 (modified version)
Floor and room fixes made by H☬SE:
- Pieces no longer fall through floors indoors: they start on the floor instead of in it, are checked continuously
  against fixed surfaces, and are put back if they still get through.
- Indoors, pieces of objects that belong to no room are attached to the room they are in, so they are drawn.
- The debris collision layer is checked against the game's own collision table before it is used.
- Pieces are never dropped as "unloaded" while the player is in their cell.

Added while merging:
- Rock flakes are not put back into the rock they came from, nor shot out of it.
- Pieces are only put back when they went through something that can really stop them.
- The floor is searched near the foot of the broken object, so pieces are no longer raised onto what stands on it.
- Small decorations on broken furniture break with it even if their folder is protected (table runners in Dragonsreach).
- The floor is found under piles of up to 15 loose objects (was 3).

## 1.3.0 VR test5 (modified version)
- Arrows in flight, explosions, hazards and spell effects can no longer be broken.
- At most `iMaxBreaksPerFrame` objects (2) break in one frame; the rest follow in the next frames.
- Projectiles and explosions are kept alive while the mod looks at them.

## 1.3.0 VR test4 (modified version, 2026-12-19)
- Combines 1.3.0-vr2 below (which was based on test1) with the test2 and test3 fixes. See `VR_PORT.md`.

## 1.3.0-vr2 (modified version, 2026-12-19)
Made by H☬SE.
- Signs on a breakable post no longer break on their own; they break together with the post (`bSignsHangOnPost`).
- Braziers and lanterns never break (rule in `Fluggegecheimen_overrides.json`).

## 1.3.0-vr1 (modified version, 2026-12-18)
- Skyrim VR 1.4.15 build (`FLUGGEGECHEIMEN_VR`), with hits from real controller swings. See `VR_PORT.md`.
- Built-in defaults now match the 1.3.4 INI: one-hit breaking off, English menu.
- Havok body removal uses the function's real signature, so the source builds against the public CommonLibSSE-NG.

## 1.3.0
- Project renamed from SkyFracture to **Fluggegecheimen**: Fluggegecheimen.dll, Fluggegecheimen.ini, Fluggegecheimen_overrides.json, Fluggegecheimen_blacklist.txt, Fluggegecheimen.log. Copy your old SkyFracture.ini to the new name to keep your settings; remove the old SkyFracture.dll.
- Saves stay compatible (same co-save id 'SKFR').
- Per-category health, persistent non-scripted refs break, plant height threshold, items on a broken object fall, felled trees: trunk-only collision, boughs sink, cut at hit height.

## 1.2.2
- Rocks: each hit presses a round crater into the rock (sphere carve, idea from SkyBuild's terrain brushes) instead of a flat cut; flakes fly out of the crater (bRockDents).
- Optional ground craters from player hits (bGroundDents, off by default; visual only).
- One swing that arrives as two hit events counts once.
- Inspector: highlight breakable objects on the models themselves (X-ray style effect-shader tint): green breaks, yellow chips only, red excluded, cyan selected; click an object to select it; per-model "breaks" switch saved to the blacklist file.
- More breakable props (shelves, stools, kegs, vases, hay, firewood, banners, antlers, hives, stalagmites, crystals, gravestones, coffins, barricades, canoes, sleds...).

## 1.2.1 — 2026-12-13
- **Камень меняет форму.** На месте каждого скола остаётся выемка: видимый камень подменяется его вырезанной копией (коллизия остаётся от оригинала). При уходе из ячейки камень возвращается целым.
- **Ветки падают.** Коробка столкновений куска теперь повёрнута по его форме (главные оси) и стоит по центру куска. Раньше у длинной диагональной ветки коробка была огромной и смещённой, она упиралась углом в землю, и ветка «висела».
- **Камни как в ICARUS.** Удар откалывает от камня 1–3 небольших осколка в месте удара, сам камень остаётся целым. Средний камень раскалывается после `iRockHitsToBreak` ударов (6), камни крупнее `fRockUnbreakableSize` (400) только отщепляются. `bRockFlakes`, `fRockFlakeSize`. На камни режим «с первого удара» не действует.
- Ложные «пролёты снарядов» сквозь кусты (повторно используемые ID снарядов давали прямую через полкарты) отсеиваются: кусты больше не ломаются, когда рядом никто не стреляет.
- Свежие куски первые 4 с не засыпают: раньше Havok мог «усыпить» кусок в воздухе.
- В лог пишется причина, по которой ударенный объект не ломается (`Impact ignored: ... reason=`).
- **Новые группы ломающихся объектов**, у каждой своя галочка: заборы и ограды; телеги, тачки и лодки; мешки, корзины и стойки; фонари, жаровни и вывески; брёвна, пни, грибы, паутина, кости, сосульки; двемерские трубы и решётки. Защита квестовых, persistent- и уникальных объектов на них действует.
- **Игрок проходит сквозь мелкие обломки** (слой мелкого мусора); стволы и брёвна остаются твёрдыми. `bDebrisPassThroughPlayer` (вкл.).
- Касание куста телом больше не считается ударом: игнорируются попадания без оружия, заклинания и снаряда. В лог пишется источник каждого удара.
- Переключатель English / Русский всегда виден вверху меню.
- **Куски падают кучей.** Куски одного разрушения больше не сталкиваются друг с другом и не висят «этажеркой»; с миром, игроком и другими кусками сталкиваются как раньше. `fShardSelfCollideDelay` (0 — никогда, >0 — через N с, -1 — всегда).
- **Ломать с первого удара** для тестов: `bOneHitBreak` (вкл.), есть в меню.
- **Чёрный список моделей.** Shift+Delete добавляет объект под прицелом; в меню (вкладка фильтров) кнопки «под прицелом», «последний ударенный» и список с удалением. Хранится в `Fluggegecheimen_blacklist.txt`.

## 1.2.0 — 2026-12-13
- **Растения ломаются по веткам.** Куст разлетается своими настоящими ветками, вайями и пучками листвы, а не кусками, нарезанными плоскостями. Оставшиеся толстые стебли ломаются по-старому. У поваленного дерева при падении отлетает часть кроны.
- Настройки: `bBranchBreak` (вкл.), `iMaxBranchPieces` (10, от 1 до 24), `fTreeBranchShare` (0.5); есть в меню Shift+F11.
- Разбор растения на ветки взят из Interactive Foliage (Saruzoru, GPL-3.0-or-later), файлы в `src/ThirdParty/IFol` без изменений.
- **Лицензия проекта сменена с MIT на GPL-3.0-or-later.**
- Тест: синтетический куст делится на ветки, все треугольники сохраняются ровно один раз.

## 1.1.1 — 2026-12-13
- Объект, меш которого не удалось прочитать с видеокарты, больше не становится неразрушимым до перезагрузки (зависшая асинхронная задача снимается).
- Чтение мешей с видеокарты без простоя кадра: копия запрашивается в одном кадре, а читается в одном из следующих (раньше `Map` ждал GPU сразу после `CopyResource`).
- Повторные удары по модели, которая ещё читается, присоединяются к уже поставленному запросу, а не клонируют материалы и не копируют буферы заново.
- Утечка памяти: клонированные материалы (и их текстуры) копились всю сессию. Теперь они удаляются вместе с вытесненной из кеша моделью, если их не использует ни один живой осколок, и полностью очищаются при загрузке сохранения.
- Узлы `NiSwitchNode` (варианты со снегом, LOD, состояния): читается только активный вариант, а не все сразу друг поверх друга.
- Удаление осколков: буферы освобождаются только когда на форму больше никто не ссылается (например, список геометрии источника света), иначе возможен вылет при отрисовке освобождённой памяти.
- Удары оружием из событий анимации обрабатываются в главном потоке (события анимации могут приходить из рабочих потоков).
- Импульс по осколку применяется под блокировкой мира Havok и только пока тело в этом мире.
- Поиск снарядов через менеджер снарядов вместо обхода всех объектов в радиусе 3200 примерно 33 раза в секунду при обнажённом оружии; взрывы ищутся отдельно, 10 раз в секунду в радиусе 2500.
- Взрывы: учитывается `bPlayerOnly` (по владельцу взрыва); разрушение больше не выполняется во время обхода списка объектов ячейки.

## 1.1.0
- **Bushes, Trees, Flora & Cliff Rocks**:
  - Added dedicated `DestructibleKind::Bush` (`bDestroyBushes`, `fBushHealthMultiplier`) and unblocked `landscape\trees\` and `landscape\plants\` assets as well as `RockCliff*` boulders (`"Cliff"` removed from `protectedEditorIds`).
  - Added **zero-collision ray-sphere hit detection** (`HitDetector::FindZeroCollisionTargetAlongRay` / `CastWorldOrBushRay`) so bushes, ferns, and shrubs lacking Havok colliders can be chopped/blasted across melee sweeps, shouts, and projectile trajectories while respecting occluding walls.
  - Added furniture `modelPath` + `"bedroll"` checks in `DestructionController::BuildDescriptor`.
- **Rock Chipping Instead of Full Boulder Shatter**:
  - Added `FracturePlanner::PlanRockChipping` (`bEnableRockChipping`, `iRockChipsPerHit`, `fRockChipSizeRatio`, `fRockFullShatterSize`): boulders larger than `fRockFullShatterSize` chip `1..iRockChipsPerHit` debris pieces off the strike surface while keeping an anchored static `ShardRole::CoreChunk` that can be repeatedly chipped until small enough for radial shatter.
- **Rock & Shard Texture Fix**:
  - Fixed swapped tangent/bitangent decoding and `posIsFloat32` detection in `MeshExtractor::DecodeSubMeshBytes` (`VA_POSITION.w = bitanX`, `VA_NORMAL.w = bitanY`, `VA_BINORMAL = tan.xyz + bitanZ`), plus sibling `shaderTag` inheritance for zero-tag submeshes.
  - Dropped `VF_FULLPREC` from `BuildStandardVertexDesc32()` so shard vertex descriptors match vanilla/PGPatcher/SMIM 32-byte NIF layouts (`0x0003B00007650408`).
  - Added `SanitizeLightingShader()` to convert Complex Material (`Feature::kEnvironmentMap`), Dynamic Snow (`Feature::kMultiIndexTriShapeSnow`), parallax, and terrain-projected materials down to clean `Feature::kDefault` (`CopyBaseMembers` + `OnLoadTextureSet`) and attached child `BSTriShape` nodes prior to `DoClearRenderPasses()` / `SetupGeometry()` / `FinishSetupGeometry()`.
- **Havok Physics, Vanilla FormIDs & Diagnostics**:
  - Fixed dynamic shard `collisionLayer` (`RE::COL_LAYER::kClutter` = `4`, static pieces = `kStatic` = `1`), scaled dynamic half-extents by `0.76f` to stop frame-0 sibling interpenetration, set Havok auto `qualityType = -1`, locked `bhkWorld::worldLock` around `SyncRigidBodyToNode` with `NiUpdateData::Flag::kDirty` + `UpdateWorldBound()`, and added 0.35s physics displacement telemetry.
  - Fixed runtime reward/sound discovery via `TESDataHandler::LookupForm` on verified `Skyrim.esm` FormIDs (`Firewood01` `0x6F993`, `OreIron` `0x71CF3`, `NPCHumanWoodChopSD` `0x6C390`, `TRPRockfallReleaseSD` `0x3EA9C`, `PHYMaterialCeramicHSD` `0x4D2AF`) with EDID fallback.
  - Updated UI (`SettingsOverlay.cpp`), live `"Crosshair Target"` inspector (`InspectCrosshairTarget`), and expanded `FluggegecheimenTests.exe` to 8 passing unit test suites.

## 1.0.1
- Fixed crash in `HavokBridge::RemoveRigidBodyFromWorld` / `hkpWorld::RemoveEntity` (`RELOCATION_ID(60493, 61305)`, `SkyrimSE.exe+0B38020`): Havok's `removeEntity` returns `hkBool` via MSVC x64 hidden `sret` pointer (`RCX=world, RDX=&outResult, R8=entity`). Updated `CommonLibSSE-NG-mit/include/RE/H/hkpWorld.h` to pass the 3-argument ABI cleanly.
- Hardened `ShardManager::RetireShardLocked` to resolve a verified live `bhkWorld*` from attached cell / player cell before removing rigid bodies.
- Enabled immediate `spdlog::level::info` log flushing in `Plugin.cpp` and added fracture/retire diagnostics.

## 1.0.0
- Initial clean-room release of **Fluggegecheimen** targeting Skyrim SE 1.5.97 and AE 1.6.1170 via single Address Library DLL.
- Implemented watertight 3D mesh slicing with planar-UV ear-clipping caps and category-driven fracture plans (`Tree`, `Rock`, `Furniture`, `Container`, `Pottery`, `GenericProp`).
- Implemented tree felling (grounded `kFixed` stump + dynamic falling trunk + recursive log chopping + firewood drops).
- Added D3D11 staging readback + `NiPointer`-cached shader cloning + 32-byte `VF_FULLPREC` runtime `BSTriShape` emission + 5-frame deferred GPU buffer retirement.
- Added Havok `hkpBoxShape` / `hkpRigidBody` integration with `bhkWorld::worldLock` synchronization, static stump activation safety, and 1:1 reference scale baking.
- Added SKSE `'SKFR'` co-save persistence and timed `GameDaysPassed` respawn restoration.
- Added horizontal tabbed ImGui settings UI (`Shift+F11`, English/Russian, tooltips, hot-apply, INI save/reload, world restore).
- Added standalone C++23 test suite `FluggegecheimenTests.exe` covering geometry slicing, concave ear clipping, tree felling, classifier protections, and INI loading.
