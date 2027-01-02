# MCUnreal design

How the project is built, where things are, and how to change and debug it. What is done and what is left is in [PROGRESS.md](PROGRESS.md).

Written 2026-12-25 from the files themselves, updated 2026-12-26. Folder sizes are from the clean source (the backup named in PROGRESS.md).

## 1. What it is

A Minecraft Java 26.4.1 client written in C++ for Unreal Engine 5.9. It speaks the real network protocol (779) to a real 26.4.1 server; the version stands only in `Net/MCProtocol.h`. The server decides the game rules; the client draws, predicts movement and sends what the player does.

Rules that every change follows:

1. Everything here is written by us, in C++, with our own design. Nothing is translated from Minecraft's code: it may only be looked at to learn a fact (a number, an order on the wire, when something happens), and the fact is then checked by a test. No names of its classes, no file names and no line numbers in our comments. `python dev/wip/audit/funcs2.py` measures how much any function looks like Minecraft's: with 0.9 % we stand where the engine's own code stands (0.6 %).
2. The server is right. The client predicts and then accepts corrections.
3. Playing has no frame limit of ours (`play.bat` sets t.MaxFPS 0 since 2026-12-26; Max Framerate and VSync in the options count, 260 = unlimited). Tests and everything else stay at 30 fps (`mcunreal/Config/DefaultGameUserSettings.ini`).
4. Tests never touch the user's mouse, focus, clipboard, options or worlds.
5. Every crash counts as a failure and is logged.

Mods (Fabric, NeoForge, Forge): [MODS.md](MODS.md).

## 2. Folders

| Path | What it is |
|---|---|
| `mcunreal/` | The playable project. Main source: `mcunreal/Source/mcunreal/Private` |
| `dev/mcunreal/` | Private copy for building and testing. Never edit here; `dev/sync.sh pull` brings the main source over |
| `dev/tests/` | The tests, driven by `mcdev.py` |
| `dev/online/` | Stand-in for Mojang's services plus an online-mode server, both only on this computer |
| `dev/backup/` | Clean source copies |
| `java-src/c264`, `java-src/m264` | Decompiled Java code: client, and common plus server |
| `dev/results/` | Results and pictures of the tests |
| `dev/rcon.py` | Sends console commands to a test server |
| `dev/old-temp/` | Old logs and scripts moved here from C:. Only old scripts use them |
| `mc264-data/` | The Java client jar and the asset index |
| `mcunreal/Content/MCUnreal/` | Data, textures and sounds made from the jar |
| `mcunreal/tools/` | Scripts that make that data (`tools/java` runs the real client classes and dumps their values) |
| `mcunreal/Saved/` | The user's options, logs, own worlds (`BundledServer/`). Do not touch from tests |

Outside the project, and needed:

| Path | What it is |
|---|---|
| `dev/testsrv`, `dev/bench/server`, `dev/online/server` | Our own Paper 26.4.1 test servers: ordinary tests, frame rates at 32 chunks, signed-in play. The old shared folder `test servers/paper26.4-test` belongs to another project: never start anything there |
| `mcunreal/Source/MCTerrainGpu`, `mcunreal/Shaders/MCTerrain` | The terrain on the graphics card: packing, memory blocks of 256 MB, culling on the card (view, direction, what was hidden in the last picture), one indirect draw per block, how much graphics memory there is. Loaded before the engine starts (`PostConfigInit` in `MCUnreal.uproject`). Shaders are edited in `mcunreal/Shaders` and copied to `dev/mcunreal/Shaders` by hand: `trial.sh` does not take them along. `World/MCWorldManager.cpp` `TickGpuTerrain`, `TickGraphicsMemory` |
| `World/MCFarChunks.cpp`, `tools/ownserver/src/mcunreal/FarChunks.java` | More than 32 chunks in own worlds. `@far RADIUS` on the console link; log lines `GPUTERRAIN`, `FARCHUNKS`, `FARMISSING` (which columns are not drawn and why). Background and measurements: `dev/results/plan-128.md`. Order: normal chunks first, then ring by ring (`countMissing`, `away`). The server may hold only so many chunks (`MOST`, in use, on their way out and waiting to be written; at most 1,500 waiting, `writing`), else its memory fills up and it dies (2026-12-26, a hole at 128 chunks). What the client lacks after 10 quiet seconds it asks for again: `@far need x z ...`. `@far` alone answers with the state. With Extended Distance on, the server gets a quarter of the computer's memory, at most 14 GB, and does not wait for the disk after each chunk (`-Dmcunreal.far`) |
| `Entity/MCGpuModels.*`, `MCTerrainGpu/MCModelGpu.*` | Mobs, items, boats, particles and rain on the graphics card: the boxes of a model lie there once, a frame brings one matrix a part. Switch `mc.render.gpumodels`, log line `GPUMODELS` |
| `World/MCWorldManager.cpp`: `GpuWater`, `GpuGlass`, `FlushDirtyChunks`, `FlushCopies`, `LastMeshAt` | Water and glass of all chunks on the card, ordered from far to near (`MCTerrainSort.usf`, order made with the mesh); chunks to be made again: nearest first, at most 2 ms a frame, beyond 4 chunks at most once a second; copies for the workers are kept until the chunk changes (`Touched`) |
| Log category `LogMCNoise` | One line for every packet and mesh; off in `play.bat`, on in tests |
| `launcher/` | The launcher (C#, WPF, own README.md): sign-in, ownership check, Mojang's files, setup, start with the arguments of `play.bat` plus `-mcaccount=` and `-mc.world.ram=GB` |
| `Player/MCPlaceState.*` | What the client changes at once when a block is placed; used by `McStartUse` in `Player/MCActions.cpp`. Offline check against Java: `dev/wip/place/check.sh` |
| `Render/MCLook.*`, `Render/MCLookLamps.*`, `Source/MCTerrainGpu/MCLit*`, `Shaders/MCTerrain/MCLit*` | The FABULOUS look: real values of the game, colour of block light, lit materials, sky, voxel light. Console variables `mc.lit.*` |
| `Source/MCTerrainGpu/MCUltra.*` (options, passes, materials), `MCUltraScene.*` (chunks, mobs and lamps as the rays see them), `Shaders/MCTerrain/MCUltra*` | ULTRA FABULOUS: ray tracing on top of the FABULOUS look. Drops on the lens: `MCLens.ush` with `MakeLens` in `MCLit.cpp`; northern lights: `MCAurora` in `MCLitSky.ush`; footprints: `Render/MCTracks.*`. Smoke, sparks, bolts, who bends plants and stirs water: `Render/MCUltraFx.cpp` fills `FMCUltraFx` once a frame. DLSS: `Plugins/NVIDIA` (public version: only DLSS and StreamlineNGXCommon), spoken to by console variables in `Render/MCUpscale.cpp`. Without ray tracing it stays off. Console variables `mc.ultra.*` |
| `Render/MCUltraFx.*`, `Render/MCBiomeFx.h` | The little things of ULTRA: held light, eyes that glow, whirls of dust, drips, spray. `MCBiomeFx.h` has one line for every biome (style, colour, how many) and is made from the list in the jar |
| `Render/MCEnter.*`, `MCEnter()` in `Shaders/MCTerrain/MCLens.ush` | The arrival in a world and the way out (option `ultraEnter`). Only the camera of the picture and the lens material know of it; the player stands where the server says. `mc.enter.at 0..1` with `mc.enter.kind 0..4` holds it still for pictures (test `t92`) |
| Speed of ULTRA | `LightCS` in MCUltraRT.usf costs nearly all. t94 prints the cost of each pass (`where`, `free` without Hold FPS, `geode`); `Pace()` in MCUltra.cpp is Hold FPS (`ultraPace`, `mc.ultra.pace`). `Coarse` exists only there: a flag that changes at run time makes the driver compile every ray twice |
| Clouds, far shadows, skins and pack materials in ULTRA | `CloudShade`, `FarSun`, `SunEven` in MCUltraRT.usf; `MCHeights` in MCTerrainGpu.cpp (heights of all columns); `MCLook_Sheet` in Render/MCLook.cpp and `MCUltra_Sheet` (pictures of mobs and items for the rays); `MCLit_MakeMade` in MCLitAtlas.cpp (LabPBR). Test t120 |
| Piles of snow, sand and leaves, puddles | `Render/MCPiles.*` (grid and map, a cell a block: how much, height, sort, light; water: its floor), `Shaders/MCTerrain/MCUltraPile.ush` (`MCPileHigh` is the surface, used by corners and pixels), material `MCUltra_Pile` in MCLit.cpp. Puddles in `MCUltraSolid`. The map knows heights only up to 256: cells more than 100 over or under the eye count as unknown. `MCPiles::Ground` is the same height reckoned by the game: change both together. What offsets corners must count from `MCPileRel`, or everything blurs in motion. Tests t160, t170 |
| Prints and loose leaves | `Render/MCTracks.*` (map of 2048 x 2048: depth, height, raised; prints go by the swing of the legs, the own step sound with them), `Render/MCLeaves.*` (each leaf reckoned by the game, 128 x 288 texels tell the card; material `MCUltra_Leaves`, `MCLoosePlace` and `MCLooseSurface` in MCUltraPile.ush) |
| Weather and far land of ULTRA | `WeatherCS`, the veil in `FinalCS` (MCUltraRT.usf); `Weather()` with a line for each kind of biome in Render/MCUltraFx.cpp; `Fall` and `Melt` in MCUltra.cpp, `MCUltraMelt.usf`. Test t130 |
| Simple far land, capes, zoom | `FLod` in World/MCChunkMesher.cpp and `MCTerrainGpu_Join`; `Entity/MCCape.cpp`; `Player/MCZoom.cpp`. Tests t140, t122, t121 |
| Portals, ores, the dragon of ULTRA | `PortalLook` in MCUltraRT.usf (Nether), `PortalMaterial` in World/MCBlockFx.cpp (End), `MCOreGlow` in MCLit.ush, `FEnd` in Render/MCUltraFx.cpp (the death), `OnHead` in MCGpuModels (eyes). Test t96: `small`, `port`, `ore`, `dragon`. Water and portals write their depth in a pass of their own (`DepthPS`), the fog of the engine needs it |
| Arrival and an own world | `MCEnter_Waits` (land comes, world frozen by `tick freeze`), `MCEnter_Falls` (paused). Test t97 reads the clock of the world |
| `Sound/MCSoundRoom.cpp` | Echo and muffled sound of ULTRA through OpenAL's EFX. Log: "SOUNDROOM" |
| Vertex alpha of the terrain (`World/MCChunkMesher.cpp` `MCHang_At`, read in `MCTerrainVertexFactory.ush`) | 0 fast leaves without holes, 1 to 120 and 127 hangs and swings, 121 snow on leaves, 128 to 255 the colour of the light. The marks reach the materials through the light colour (x above 1.5 or below 0) |
| `Shaders/MCTerrain/MCUltraBlur.usf`, `Entity/MCOwnBody.cpp`, `MCGoes` in `MCLit.ush`, `MCRaycastSeen` in `Player/MCBlockInteractor.cpp` | Our own motion blur (mobs stay sharp); the own body that only the rays see (mask 32); where the water of the rays dissolves into the engine's; the aim bent by water |
| `Render/MCUpscale.*`, `Plugins/XeSS` (Intel's own files, never compiled anew) | Which upscaler makes the full picture, and frame generation. Spoken to through `r.XeSS.*` and `r.XeFG.*` only |
| `C:/java/jdk-25` | Java 25, also used for the user's own worlds |
| `C:/Program Files/Epic Games/UE_5.9` | The engine |
| `%APPDATA%/PrismLauncher/assets` | Minecraft's sound files, read by the sound scripts in `mcunreal/tools` |

On 2026-12-25 the project's files moved from the Windows temporary folder to G:. Code comments and old task cards may still name `<java-source>`: that is `java-src` now. The scripts from before the move are in `dev/backup/scripts-2026-12-25`.

`PLAN.md`, `TASK-*.md`, `*-POLL-*.md`, `QWEN4-*.md` and `STATUS-PAUSE-*.md` are old. Their to-do marks are out of date. `WORKER-RULES.md` still has useful traps.

## 3. How the parts connect

```
Paper server <-> Net/MCTransport (socket thread) -> Net/MCConnection (reads packets, game thread)
                                                        |
      +--------------------+-----------------+----------+---------+
      v                    v                 v                    v
 World/MCWorldManager  Entity/MCEntityStore  Gui (HUD, screens)  Sound
      |                    |
 Thread/MeshJobPool    Entity/MCEntityActor + MCEntityRender
      |
 Render/MCChunkActor

Player/MCUnrealPlayerController: input, the 20-per-second game tick, camera
   -> MCPhysics (movement), MCActions (mine, place, attack, use) -> MCConnection -> server
```

- Connection states: Handshake, Login, Configuration, Play (`EMCNetState` in `Net/MCConnection.h`).
- The game tick is 0.05 s, counted in the player controller, at most 10 ticks per frame, as in Java.
- Chunk meshes are built on 2 worker threads from read-only copies of the chunks. A result with an old version number is thrown away. The scheme is written at the top of `Thread/MeshJobPool.h`.
- Own worlds: the client starts Minecraft's own server code (`mcunreal/tools/ownserver` -> `Content/MCUnreal/Data/mcownserver.jar`, with Mojang's server jar from `mc264-data`, unpacked to `Saved/OwnServer`) on this computer and joins it; `Net/MCOwnServer.cpp` talks to it, `Saved/BundledServer` holds the worlds. A world that Paper has kept is backed up and changed at its first opening. `-mcpaper` starts the old Paper server instead.
- While the own world is paused, the server stands still by itself (`OwnServer.tickServer`).
- **Mods:** `-mcmods=<folder>` (from the launcher) names a folder with `loader.json`; `Net/MCMods.cpp` then starts the world server through Fabric, NeoForge or Forge. Our helper comes in as a mod itself: `mcunreal/door/MainDoor` takes over in Minecraft's `main` right after the mods are loaded. `mcunreal/tables/Tables` writes the tables about blocks and items for exactly these mods into `Saved/ModTables/<sum>` (4 seconds, once for every set); `MCMods_Table(File)` says which table counts. Pictures, models and texts come out of the jars like out of resource packs, below all others.
- Services behind an account (friends, reports, Realms) use one address each, which a test can point at this computer. A test run never sends its made-up account to a real service.
- Sign-in: `signin.py` does it outside the game, `Net/MCAccount.cpp` reads the result, `Net/MCCrypto.cpp` encrypts the login, `Net/MCSignedChat.cpp` signs chat.

### Position and direction

Unreal = (x, z, y) * 100 of the Minecraft position. Camera yaw = Minecraft yaw + 90. Always use `MCToUE` and `MCFromUE` from `MCAxes.h`. Never negate an axis: that mirrors the world.

## 4. Where to look

All paths are below `mcunreal/Source/mcunreal/Private`.

| Folder | Size (.cpp) | What is in it |
|---|---|---|
| `Net` | 605 KB | Connection, packets, items on the wire, server packs, sign-in, chat signing, LAN, server ping |
| `World` | 582 KB | Chunks, meshing, light, block and item models, special blocks, environment, particles |
| `Render` | 366 KB | Chunk drawing, sky, weather, textures, outlines, F3 overlays |
| `Entity` | 468 KB | Mobs: data, movement, poses, layers, gear, riders, name tags |
| `Player` | 552 KB | Controller, physics, actions, options, hand, vehicles, F3 keys |
| `Gui` | 1,534 KB | HUD, chat, every screen, tooltips, text |
| `Sound` | 99 KB | Sound engine, events, loops, block ambience |
| `Thread` | 20 KB | Mesh workers, crash notes |

| If this is wrong | Start here | Test |
|---|---|---|
| Cannot join, kicked, "misread packet" | `Net/MCConnection.cpp`, `Net/MCTransport.cpp` | `join1`, `reconf1` |
| Online mode, skins, capes | `Net/MCAccount.cpp`, `Net/MCCrypto.cpp`, `signin.py` | `online1`, `skins1`, `signin1` |
| Chat | `Gui/MCHudChat.cpp`, letters come in through `FMCMenuLeaf::OnKeyChar` (`Gui/MCMainMenu.cpp`) and `Gui/MCIme.cpp`, `Net/MCSignedChat.cpp` | `chat1`, `chat2` (real keys), `chatidx1`, `restrict1` |
| Commands while typing | `Gui/MCCommandParse.cpp`, `Gui/MCArgSuggest.cpp` | `cmd1`, `suggest1` |
| Walking, jumping, falling | `Player/MCPhysics.cpp` | `phys1`, `phys2`, `stand1` |
| Boats, horses, elytra | `Player/MCBoatSim.cpp`, `Player/MCMountSim.cpp`, `Player/MCOwnRide.cpp` | `ride`, `glide1`, `rip1` |
| Mining, placing, using, attacking | `Player/MCActions.cpp`, `Player/MCUseBlock.cpp`, `Player/MCToolUse.cpp` | `act1`, `place1`, `use1` |
| Keys and mouse | `Player/MCUnrealPlayerController.cpp`, `Gui/MCKeyBindsScreen.cpp` | `keys1`, `keys2`, `nav1` |
| What happens 20 times a second | `Player/MCPlayerTick.cpp` (own movement, world, creatures) | `phys1`, `things` |
| Commands for tests (`mc.test...`) | `Player/MCTestCommands.cpp` and the end of `Player/MCUnrealPlayerController.cpp` | |
| Camera, F5, view angle | `Player/MCPlayerView.cpp`, `Player/MCCameraFx.cpp` | `cam1`, `fov1` |
| Skins, the own one, raised layers | `Entity/MCSkins.cpp`, `Entity/MCSkin3D.cpp` | `skin2`, `t100 skin` |
| Mouse and other programs, zoom | `MCMouseWatch` in `Player/MCUnrealPlayerController.cpp`, `Player/MCZoom.cpp` | `front1`, `t100 zoom` |
| Own hand or own body | `Player/MCHand.cpp` (what it does), `Player/MCHandDraw.cpp`, `Player/MCOwnBody.cpp` | `hand`, `body` |
| Missing or wrong blocks | `World/MCChunkMesher.cpp`, `World/MCModels.cpp`, `Render/MCSectionGraph.cpp` | `glass1`, `fade1` |
| Chests, signs, heads, banners | `World/MCSpecialBlocks.cpp` | `lid`, `sign1`, `trim1` |
| Too dark or too bright | `World/MCLightEngine.cpp`, `World/MCEnvironment.cpp` | `light1`, `sky1`, `env1` |
| Pistons, beams, block outline, end portal | `World/MCPistons.cpp`, `World/MCLightBeams.cpp`, `Render/MCBlockOutline.cpp`, `Render/MCEndPortal.cpp` | |
| Sky, clouds, rain | `Render/MCSkyRenderer.cpp`, `Render/MCWeather.cpp`, `World/MCClimate.cpp` (where it rains) | `clouds1`, `env1` |
| Mob looks | `Entity/MCMobLook.cpp` (picture, shape, layers), `Entity/MCMobArms.cpp`, `Entity/MCMobState*.cpp` (what is remembered), `Entity/MCEntityRender.cpp` (drawing), `Entity/MCMobLayers.cpp` | `mobs`, `layers`, `variants`, `gear` |
| How a mob holds and moves its parts | `Entity/MCMobMotion.cpp` (written by hand: small motions put together per mob, table at its end), `Entity/MCModelRuntime.h` | `mcunreal/Tools/check_poses.sh` (compares with Minecraft's own answers, outside the engine; `SRC=` for the work copy), `dev/wip/newmoves/run.sh` |
| Boats, frames, arrows, displays | `Entity/MCThingVisual.cpp` and the `*Visual.cpp` files | `things` |
| Name tags, what is drawn at all | `Entity/MCEntityTag.cpp`, `Entity/MCEntityEyes.cpp` | `mobs` |
| Mob or item movement | `Entity/MCEntityMotion.cpp`, `Entity/MCProjectileMotion.cpp` | `move`, `things` |
| Item pictures | `World/MCItemModels.cpp`, `Gui/MCItemIcon.cpp` | `items`, `decor1`, `glint1` |
| Tooltips | `Gui/MCItemTooltip.cpp`, `Gui/MCStackFacts.cpp` | `tip2`, `trim1` |
| Inventory and containers | `Gui/MCScreen.cpp` (clicks), `Gui/MCScreenWidget.cpp` (drawing) | `inv1`, `screens`, `anvil1` |
| Creative inventory | `Gui/MCCreativeScreen.cpp`, `Gui/MCCreativeClicks.cpp` | `creative1` |
| Title, world list, server list | `Gui/MCMainMenu.cpp`, `Gui/MCWorldListScreen.cpp`, `Gui/MCServerListScreen.cpp` | `menus1`, `create1`, `worldedit1` |
| Pause menu and in-game screens | `Gui/MCGameScreens.cpp`, `Gui/MCPauseScreen.cpp` | `gamescreens`, `pause1` |
| Options | `Gui/MCOptionsScreens.cpp`, `Player/MCOptions.cpp` | `options1`, `options2`, `opts1` |
| F3 | `Gui/MCDebugText.cpp`, `Player/MCDebugKeys.cpp`, `Render/MCDebugOverlays.cpp` | `f3all`, `f3srv1`, `over1` |
| Resource packs | `Net/MCServerPacks.cpp`, `World/MCPackModels.cpp`, `World/MCPackItems.cpp`, `Gui/MCPackScreen.cpp` | `pack1` |
| Particles | `World/MCParticles.cpp`, `World/Motes/`, `World/MCAmbientParticles.cpp` (from blocks), `World/MCWorldEvents.cpp`, `Entity/MCEntityTrails.cpp` | `parts` |
| Sound | `Sound/MCSoundEngine.cpp`, `Sound/MCSoundManager.cpp`, `Sound/MCSoundLoops.cpp` | `sound`, `sndwave` |
| Shift-click, clicks in containers, results of anvil, loom, ... | `Gui/MCMenuRules.cpp`, `Net/MCItemHash.cpp` | `rules1`, `inv1`, `anvil1` |
| Friends, World Options, report links | `Net/MCFriendsService.cpp`, `Gui/MCFriends*.cpp`, `Gui/MCWorldOptionsScreen.cpp` | `friends1` |
| Reporting players, ban notices | `Net/MCReport.cpp`, `Gui/MCReportScreens.cpp`, `Gui/MCStartNotices.cpp` | `report1` |
| Realms | `Net/MCRealmsClient.cpp`, `Gui/MCRealms*.cpp` | `realms1` |
| Optimize, repair, upgrade a world, zip backup | `Gui/MCWorldRepair.cpp` | `worldedit1` |
| Mods in own worlds | `Net/MCMods.cpp`, `tools/ownserver`, `launcher/src/Mods.cs` | `mods1`, `modsapi` |
| The mods' own half | `Net/MCShadow.cpp`, `tools/shadow`, `launcher/src/ModClient.cs` | `modsclient`, `modsknown`, `shadowstart` |
| What mods draw themselves, particles | `Entity/MCModShapes.cpp`, `tools/shadow` `Shapes.java`, `Extras.java` | `modsknown` with `trial3/shapemod` |
| Models, colors and fluids that mods build in code | `World/MCModModels.cpp`, `tools/shadow` `Models.java` | the same, `wetmod` |
| Sounds and keys of mods | `Sound/MCModSounds.cpp`, `Gui/MCKeyBindsScreen.cpp` | the same |
| Servers of others with NeoForge or Forge | `MCShadow_InSetup`, `MCMods_AddressMark` | `modsforeign` |
| Servers with Fabric | `Net/MCMods.cpp` (`MCMods_Hears`), `launcher/src/Game.cs` (`Again`) | `modsjoin` |
| Rain and snow | `Render/MCWeather.cpp` | `rainx` |
| Pausing the own world, closing the game | `Net/MCOwnWorld.cpp`, `Gui/MCMainMenu.cpp` | `pause1`, `ownquit1` |
| Something is missing in Performance Mode | `Render/MCPlainView.cpp` (what is gathered), `MCTerrainGpu/MCPlain.cpp`, `Shaders/MCTerrain/MCPlain.usf` | `x1` to `x6` in `dev/wip/ultragame/tests` |
| Slow frames | `Thread/MeshJobPool.cpp`, `World/MCWorldManager.cpp` | `perf`, `mobperf` |

The first comment line in most test files says what the test checks.

## 5. Generated files: do not edit by hand

| File | Made by |
|---|---|
| `Public/Generated/*.generated.h` | `tools/build_*.py` |
| `Content/MCUnreal/Data/*.bin` | `tools/java/run_dump_*.sh` and `tools/build_*.py` |

Shapes are never built in: mobs come from `Data/mcentities.bin`, blocks from `Data/mcmodels.bin`, both made on the player's computer. `MCBlockModels.generated.h` holds only facts per block state and the names of the pictures.

`MCBlockModels.generated.h`, `MCAtlas.generated.h` and `mcatlas.png` belong together: after `build_block_models.py` always run `build_atlas.py`, or most blocks get the wrong picture.

## 6. Changing something

1. Read PROGRESS.md first: the main source may be half changed.
2. When a fact is missing, look it up once; then write the thing ourselves, in the main source.
3. Compile only the changed files, about 6 seconds each: `bash check.sh Gui/MCFoo.cpp Net/MCBar.cpp`
4. Build the dev copy and test it: `bash dev/bt.sh inv1 chat1`
   - `a+b` runs two tests at once. Tests that change the time of day (`cam1`, `env1`, `skins1`, `sign1`) must run alone.
   - **Since 2026-12-27: write in the staging copy `dev/stage/Source` and `dev/stage/Shaders`, never in `mcunreal` itself** (the user may be playing). `bash dev/stage/build.sh` puts both into `dev/mcunreal` and builds the test copy. Only the release copies them into `mcunreal`. Do not use `trial.sh` or `sync.sh pull` meanwhile: they take the old code from `mcunreal`.
   - `bash dev/trial.sh` only builds the test copy, `bash dev/run.sh a b+c` only runs tests on it.
5. Release: `bash dev/release.sh "dev tests" "main tests"`. It builds the playable copy only when no dev test fails, and prints RELEASED or NOT RELEASED. The tests on the playable copy run afterwards and do not change that word, so read their lines too.
6. Update PROGRESS.md.

Do not build or test while the user is playing.

Servers the tests need:

| Server | Ports | Start |
|---|---|---|
| Test server | 25660, console 25661 | In `dev/testsrv`, with the Java 25 above: `java -Xms1G -Xmx3G -Dpaper.disableJoinThrottle=true -jar paper-26.4.1-87.jar --nogui` |
| Frame rate server | 25650, console 25651 | The same in `dev/bench/server` with 6 GB; tests: `MC_PORT=25650 MC_RCON=25651 MC_SRVLOG=G:/minecraftunreal/dev/bench/server/logs/latest.log` |
| Online-mode stand-in | 25630, 25620, console 25621 | `bash dev/online/run.sh` |
| Stand-ins for Realms and friends | 25631, 25632 | Started by `realms1`, `friends1`, `report1` |
| Dev copy's own world | 25610, 25611 | Started by the tests |
| The user's own world | 25600, 25601 | Started by the game. Never use it in tests |

### The build without the Unreal Editor
The player's game ran inside `UnrealEditor.exe` until 2026-12-28. The packaged program (`MCUnreal.exe`) needs 1.5 GB less memory and starts faster.

| Step | Command |
|---|---|
| All of it | `bash dev/pack/all.sh` (editor build, game build, package); `bash dev/pack/all.sh bake` when a material or its HLSL changed |
| Only code changed | `bash dev/stage/buildgame.sh`, then copy `dev/mcunreal/Binaries/Win64/MCUnreal.exe` into `dev/pack/out/Windows/MCUnreal/Binaries/Win64/` |
| Materials | `python dev/pack/bake.py`: the editor build starts with `-mcbake`, makes all materials and saves them to `Content/MCBaked` |
| Package | `bash dev/pack/pack.sh Development`: result in `dev/pack/out`, log `dev/results/pack_raw.txt` |
| Test it | `MC_EXE=.../MCUnreal.exe` before any test: the tests then start this program with `-UserDir=` pointing at the test copy |

- Materials are made in code, which only an editor build can do. `MCTerrainGpu/MCMat.*`: `Keep` saves (while baking), `Baked` loads, `Use` makes an instance and fills the slots. Every texture of a material is a parameter with a name; textures that are the same everywhere get a line `static MCMat::FSlot` where they are made
- New material: a maker under `#if WITH_EDITOR` that ends with `MCMat::Keep(M, Name)`, and `return MCMat::Baked(Name)` in the `#else`; make sure `PrepBake` (Render/MCPrepareShaders.cpp) asks for it
- Shaders under `Shaders/MCTerrain` are cooked into the package: a changed `.usf` needs `pack.sh`, not only a new program
- Configuration (`Config/*.ini`) is inside the package as well

### The version for everyone

`dev/release/` makes it, `dev/pub/` is its project folder. Same sources, but `MC_PUBLIC=1` (MCUnreal.Build.cs): no console, no command file, no debug keys, no start without the launcher (`Util/MCPlaces.cpp`), bug links to our own GitHub page, our own icon, no NVIDIA plugins. The game gets its places on the command line: `-mcjava=`, `-mcdata=`, `-mcaccount=`. **Whatever the game reads must come from its Content folder, from the launcher or from `launcher/setup/build_content.py`**; a file that only lies on the maker's computer is missing for everybody else. Steps and tests: `launcher/README.md`.

### Things that stand still

Item frames and paintings are built once and then copied into every picture: `MCGpuModels::Keep` remembers what `Mesh` hands over, `Play` hands it over again (`AMCEntityActor::DrawThing`). The key says when to build again: data from the server (`MetaSerial`), place, light, look, packs; and twice a second in any case. **Whatever moves by itself must not be kept** (clock, compass, glint). Candidates for later: displays that do not turn, chests, signs.

### Performance Mode

The option `performanceMode` draws the world with a small renderer of our own; Unreal's scene renderer does not run at all (`bDisableWorldRendering`), not even in the menu.

- **Gathering** (`Render/MCPlainView.cpp`, game thread, at the end of the viewport's `Draw`): the camera, the three terrain components, the layers of `MCGpuModels`, and every visible procedural mesh (hand, own body, chests, signs, name tags, outline, cracks, rain). A mesh is copied as it is, about 0.02 ms a frame.
- **Drawing** (`MCTerrainGpu/MCPlain.cpp`): the culling and sorting passes of the terrain as always, one pass for everything solid and the sky, one for everything see-through. Colours are Java's screen colours, written straight to the window, so blending is Java's as well.
- **Materials**: `MCPlain_Look` reads from the name and the parameters of a material what is left of it (picture, cutout, blending). **A new kind of material must be added there**, or its mesh is not drawn in this mode.
- Components are hidden from Unreal while it is on (`Hide`), so that it makes no copies of them. Ask `GetVisibleFlag()`, not `IsVisible()`.
- Left out on purpose: clouds, stars, the sunrise glow, improved fog, post effects. A glowing creature is a coloured shape instead of an outline.

### Memory
- `MC_MEM("Name")` (MCTerrainGpu/MCMem.h) labels what a part asks for; run test u1 with `LLM=1`, then `python dev/pack/llm.py 5`
- `python dev/pack/ws.py PID`: what a process really keeps in RAM. `mc.world.memory`: the stored chunks
- `mc.test.zones 90`: the parts of a picture on the game thread, in microseconds. Every ten seconds the same goes into each log by itself: "ZONES:" and "CLOCKS:" (`Gui/MCProfiler.cpp`)
- Special blocks have two meshes per chunk: `Special` (still, built when something changes) and `SpecialMoving` (lids, banners, books; every picture when close). `mc.test.specials.anew 1` brings back the old way for comparing
- XeLL replaces the engine's waiting by one that uses a whole core; `Render/MCUpscale.cpp` switches it on only with frame generation
- What the public build loads by name must be in `DirectoriesToAlwaysCook` of `dev/mcunreal/Config/DefaultGame.ini` (the one in `dev/pub` is overwritten)

## 7. Debugging

- **Crashes:** `python crashlog.py` collects new ones into `CRASHES.md`. When a cause is fixed, add the first words of its heading to `CRASHES-FIXED.txt`.
- **Logs:** playing writes `mcunreal/Saved/Logs/Player.log`. A test writes `dev/mcunreal/Saved/Logs/<test player>.log`.
- **Before risky code:** call `MCCrashNotes::Doing(TEXT("..."))` so the crash log says what the game was doing.
- **Test switches** (environment, read by `mcdev.py`): `MC_PROJ` picks the copy, `MC_NOGPU=1` runs without graphics (the HUD does not update then), `MC_TITLE` starts at the title screen.

- **Memory damage:** `MC_CDB=<file> python dev/tests/<test>.py` runs the game below the debugger with Windows' checking heap and writes the first damage to the file. A game that does not close leaves its threads in `dev/results/hang_<player>.txt`.
- **Finding buttons in tests:** `mc.test.ui` logs every text and sprite of a frame, `mc.test.realms` the widgets of a Realms screen.

Useful console commands:

| Command | Does |
|---|---|
| `mc.key "w sprint"`, `mc.keyseq "jump*2 none*3 w*20"` | Holds keys, or plays a timed list |
| `mc.look "yaw pitch"` | Sets the view |
| `mc.physics.log 1` | Logs movement every tick |
| `mc.env.dump` | Logs time, rain, sky, fog and light |
| `mc.lightat` | Light at a position |
| `mc.inv.log` | Logs inventory clicks |
| `mc.test.f3entry NAME 0` | F3 line: 0 always, 1 with F3, 2 never |
| `mc.SndLog` | Logs sounds |

## 8. Traps that already cost time

- `FUTF8ToTCHAR(ptr, length)` gives text without an end mark. Never `FString(Conv.Get())`, always `FString::ConstructFromPtrSize(Conv.Get(), Conv.Length())`. Cost: a crash in one of some ten starts of a world, for months
- A crash of a test game leaves its log in `dev/results/crashlogs` (tests/mcdev.py)

**C++ and Unreal**
- `FString::StartsWith(TEXT(""))` is false.
- Two network reads as arguments of one call can run in the wrong order. Read into named variables first.
- A reference from `TMap::FindOrAdd` is invalid after the next add.
- `FNbtTag` can only be moved. `AsyncTask` needs `Async/Async.h`.
- Files are compiled together, so file-static names must be unique in the whole project.
- Never create materials, textures or named objects in a constructor. Create them on first use and `AddToRoot`.
- Delegates that several systems need must be multicast, or the second listener removes the first.
- A ported Java random must use the masked 48-bit seed. The raw product gives negative numbers.

- Never keep a culture, text or other engine object in a static that is destroyed at the end: the engine frees its own first (crash while closing). Allocate it once and leave it.
- File-static names must also differ from Unreal's own types (`FMenuStack`). `check.sh` does not notice, only the build does.
- `FMCGuiList::Clip` and `Unclip` are a stack.
- `FString::StartsWith` and `EndsWith` say no to an empty text. A list that is narrowed by what was typed needs `Word.IsEmpty() ||` before it (2026-12-29: no suggestions after a lone "/").
- Never keep a pointer to a value that lies in a `TMap` or `TArray`: it moves when the next one comes in. `TMap<FString, TUniquePtr<T>>` stays where it is (crash with enchanted things, in every version up to 1.0.6).
- Data read from a file may hold 0 for "as it is" (`mcguiatlas.bin`: the size a picture is meant for).

**Drawing**
- Never draw two cut-out faces at the same depth. Lift the upper one by 1/1000 block. The holes of the upper one show black, not the lower one: saddle over horse armour, in every version up to 1.0.6.
- World things use `MCMakeWorldMaterial`. Do not bake light into vertex colours and do not edit that material's graph.

**Tests**
- A test that fails beside another may only be disturbed by it (time of day). Run it alone first.
- A test that joins a server straight away skips the preparation on the title page: rain and snow are not drawn then. Pictures of them need the title first (`mc.test.join 127.0.0.1 25660`, see `titlejoin1`).
- Searching a result for `FAIL` can find the test's own code, quoted by a Python warning or traceback (`fade1`, `cmd1`). Read the line before believing it.
- Tests that press F3 keys can change saved options. Put `options.txt` back byte for byte.
- Clean up only your own entities on the test server, by area.
- While `check.sh` runs in many agents, a starting game would wait for the build tool. Tests start it with `-Multiprocess`, which skips that.
- A sleeping own server does not answer a test's console: `mc.pause.sleep 0` first.
- Generated data in `mcunreal/Content` must reach the test copy; `dev/bt.sh` and `dev/trial.sh` copy it.
- Test results go to `dev/results`: `t_<test>.txt` from the dev copy, `m_<test>.txt` from the playable copy.
- **Tests and the mouse.** `mc.test.mouse` and `mc.test.realkey` send real events (they prove the whole way); `mc.test.seq +MouseScrollDown` carries no distance and counts as nothing. `Ui.shot()` pins a pretend mouse in the corner (`mc.inv.cursorx`): real clicks miss from then on, use `move=False`.
- **A console variable registered twice** keeps the first one's value without a word that anyone reads: `mc.renderdistance` stood at 8 for weeks.
- **Another program may hold the card or end all Java programs.** `dev/room.sh` waits for 6 GB of graphics memory; look at it first when a queue stands still.
- **An empty result is no result.** `check_convert.py` crashed and the test still said PASS; a check that found nothing to compare must fail.
- `MCUnreal.uproject` loads only the plugins it lists (`DisableEnginePluginsByDefault`). For a tool that needs Python in the editor add `-EnablePlugins=PythonScriptPlugin`.
- Nobody plays without an account that owns Minecraft: `MCOwner_*` in `Net/MCAccount.cpp`. Whatever starts a world or a connection asks `MCOwner_Ok` first. No way around it may be built, not for tests either: those go through `Net/MCTestDoor.h`, which stays on the maker's computer.
- What is hidden behind blocks: `Render/MCHidden`. One bit a block for the sections within 6 of the eye, rays on a thread of its own, four misses in a row until a thing counts as hidden, one hit and it is there again. A new kind of thing must say its box, and must not be hidden when it shows something outside of it (`AMCEntityActor::HideBox`, `AMCChunkActor::SpecialsHidden`).
- A mesh that stands still for Performance Mode: call `MCPlain_Built` after every change, else the old corners stay on the screen.
- A changed material or its HLSL reaches the build without the editor only through `dev/pack/bake.py`. `dev/release/build.sh` runs it by itself when a file with `MCMat::Keep` is newer.
- Things drawn through `MCGpuModels::Mesh` need a name (`Who`, or `Each` for many small ones) with the same number of corners in every picture. Without it DLSS and TSR do not know how they move, and they look like ghosts.
- `dev/wip/ultragame/mine.sh` lists the running games of the test copy and nothing else. Never pick a game by its program name: the user's own has the same one.
