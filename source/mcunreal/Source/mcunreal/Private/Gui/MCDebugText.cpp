#include "Gui/MCDebugText.h"
#include "Gui/MCServerDebug.h"
#include "DynamicRHI.h"
#include "RHIGlobals.h"
#include "Net/MCConnection.h"
#include "Gui/MCEnvAttributeScreen.h"
#include "Render/MCSectionGraph.h"
#include "Camera/PlayerCameraManager.h"
#include "GameFramework/PlayerController.h"
#include "MCDebugCharts.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Entity/MCEntityActor.h"
#include "Player/MCOwnBody.h"
#include "Entity/MCEntityStore.h" // FMCEntityRecord: crosshair target Pos/TypeName/TypeNetId (MCEntityStore.h:79-87)
#include "Gui/MCDebugCharts.h"
#include "Gui/MCDebugOptionsScreen.h" // GMCDebugEntries + MCDebugEntryAllowed: entry statuses gate the lines (DebugScreenEntryList.java:155-169)
#include "Gui/MCGameScreens.h" // GMCGameScreens.WorldDifficulty: the synced difficulty feeding Local Difficulty (MCConnection.cpp:2894)
#include "Gui/MCGuiDraw.h" // MCGui_Scale for the chart GuiH, same source as MCHudWidget.cpp:67
#include "Gui/MCHud.h" // GMCHud.TargetEid: the crosshair-picked entity id, set per tick (MCActions.cpp:1710-1712)
#include "Net/MCConnection.h" // UMCConnection::GetBlockStateAt (MCConnection.h:202) + EntityStore (:247)
#include "Net/MCTagStore.h" // GMCTags: registry -> tag -> ids, as ClientboundUpdateTagsPacket sends them
#include "Player/MCBlockInteractor.h" // MCRaycastBlocks/FMCBlockHit: the Looking At block/fluid picks
#include "Player/MCOptions.h" // GMCOptions.Get("debugGuiScale"): the F3 scale option (MCOptions.cpp:81-86, Options.java:930-943)
#include "Player/MCPhysics.h" // GMCPlayer eye height + FMCPhysState fluid Amount/Falling (MCPhysics.h:44-46), Pos/PrevPos for Speed (MCPhysics.h:107)
#include "Render/MCPostEffects.h" // MCPostEffects::GetActive(): the server-sent post effect ids (MCPostEffects.h:10-11)
#include "Sound/MCSoundEngine.h" // FMCSoundEngine::Status(): the "Sounds: %d/%d + %d/%d" channel counts (MCSoundEngine.cpp:699-702)
#include "Sound/MCSoundLoops.h" // MCSound_Connection(): null outside a world
#include "World/MCBlockRegistry.h" // GMCBlockRegistry.GetState: block state name + properties
#include "World/MCEnvironment.h" // Q375: FMCEnvironment::Lightmap — the LIGHT group's 64x64 lightmap texture (DebugEntryLightmapTexture.java:24,36)
#include "World/MCParticles.h" // MCParticles::Count(): the "Particles" fact total (MCParticles.h:32)
#include "World/MCWorldManager.h" // UMCWorldManager: light layers + the MOTION_BLOCKING heightmap (MCWorldManager.h:23-32)
#include <cmath>

// File-scope declaration before the anonymous namespace below, so calls from inside it link against the
// global definition (MCConnection.cpp:4854); same pattern as MCActions.cpp:143-146.
FString MCEntity_RegistryName(const TCHAR* Registry, int32 Id);
// GEngine->GetWorld() is null in the running game: the world is the one the connection lives in.
static UMCWorldManager* MCPD_WorldManager() { const UMCConnection* C = MCSound_Connection(); UWorld* W = C ? C->GetWorld() : nullptr; return W ? W->GetSubsystem<UMCWorldManager>() : nullptr; }

// Encoding of the MCDebug_Lines output, parsed by MCDebug_Draw: group "\x01<Title>\x02<Accent>", fact "\x02<Name>\x03<Value>", white value run "\x04<text>\x05",
// coloured value run "\x07<text>\x08<RRGGBB hex>\x05" (DebugEntryLookingAt.java:112,114), lightmap renderer line "\x06"
// (Q375: the DebugCustomRenderer of DebugEntryLightmapTexture.java:33-48, drawn 64x64 by MCDebug_Draw).

namespace
{
	float MCWrapDegrees(float A) // Mth.wrapDegrees(float), CM/util/Mth.java:206-213
	{
		float N = fmodf(A, 360.0F);
		if (N >= 180.0F) N -= 360.0F;
		if (N < -180.0F) N += 360.0F;
		return N;
	}

	FString MCPad(int64 V, TCHAR Pad, int32 W) // Java String.format width specs %2d / %03d / %02d, space or zero padded
	{
		FString S = FString::Printf(TEXT("%lld"), V);
		while (S.Len() < W) S.InsertAt(0, Pad);
		return S;
	}

	FString MCPresentMode(int32 M) // DebugEntryFps.presentModeName, DebugEntryFps.java:37-44
	{
		switch (M)
		{
			case 1: return TEXT(" (immediate)");
			case 2: return TEXT(" (mailbox)");
			case 3: return TEXT(" (fifo)");
			case 4: return TEXT(" (fifo relaxed)");
			default: return TEXT(""); // null mode
		}
	}

	// Direction enum names lowercased, Direction.toString() returns the name field (CM/core/Direction.java:32-37,364-366)
	const TCHAR* MCDirectionName[] = { TEXT("down"), TEXT("up"), TEXT("north"), TEXT("south"), TEXT("west"), TEXT("east") };

	struct FMCVal // DebugFact builder: value() runs are white (DebugFacts.java:5 VALUE_STYLE color -1), text() runs plain
	{
		FString S;
		void White(const FString& T) { S += TEXT("\x04"); S += T; S += TEXT("\x05"); }
		void Colored(const FString& T, int32 RGB) { S += TEXT("\x07"); S += T; S += TEXT("\x08"); S += FString::Printf(TEXT("%06X"), RGB); S += TEXT("\x05"); } // text() with a colour (DebugEntryLookingAt.java:112,114)
		void Plain(const FString& T) { S += T; }
	};

	FString MCFact(const TCHAR* Name, const FString& Value) { return FString::Printf(TEXT("\x02%s\x03%s"), Name, *Value); }
	FString MCGroupMarker(const FString& Title, int32 Accent) { return FString::Printf(TEXT("\x01%s\x02%d"), *Title, Accent); }

	// Eye + view direction in MC axes, same math as MCActions.cpp:1706-1708 (McX/Y/Z = GMCPlayer.Pos, MCActions.cpp:1592)
	void MCPDAtEyeDir(const FMCDebugInput& In, FVector& OutEye, FVector& OutDir)
	{
		OutEye = FVector(In.CamX, In.CamY + GMCPlayer.EyeHeight(), In.CamZ);
		const double PR = FMath::DegreesToRadians((double)In.Pitch), YR = FMath::DegreesToRadians((double)In.Yaw);
		OutDir = FVector(-FMath::Sin(YR) * FMath::Cos(PR), -FMath::Sin(PR), FMath::Cos(YR) * FMath::Cos(PR));
	}

	int32 MCPDAtBlockWireId(const FString& Namespaced) // synced minecraft:block registry wire order, same scan as MCPActBlockWireId (MCActions.cpp:515-524)
	{
		for (int32 Id = 0; Id < 65536; ++Id)
		{
			const FString N = MCEntity_RegistryName(TEXT("minecraft:block"), Id);
			if (N.IsEmpty()) break; // registry entries are non-empty; the first empty one ends the synced list (MCActions.cpp:520)
			if (N == Namespaced) return Id;
		}
		return -1;
	}

	TArray<FString> MCPDAtTags(const TCHAR* Registry, int32 Id) // "#location" per tag the instance holds (DebugEntryLookingAt.java:55-57); sorted by tag name for determinism
	{
		TArray<FString> Out;
		if (const TMap<FString, TArray<int32>>* Reg = GMCTags.Registries.Find(Registry))
			for (const TPair<FString, TArray<int32>>& Pair : *Reg)
				if (Pair.Value.ContainsByPredicate([Id](int32 TagId) { return TagId == Id; })) Out.Add(Pair.Key);
		Out.Sort();
		for (FString& S : Out) S = TEXT("#") + S;
		return Out;
	}

	// The fluid the look meets within RANGE = 20 (DebugEntryLookingAt.java:24,138 pick(20.0, 0.0F, true)): 0.05 march like
	// HitsFluidSource (MCActions.cpp:751-760), cut at the block hit; the first non-air fluid position wins (level.getFluidState, :142).
	bool MCPDAtFluidPick(const UMCConnection& C, const FVector& Eye, const FVector& Dir, int32& OutX, int32& OutY, int32& OutZ, FMCPhysState& OutState)
	{
		double Range = 20.0;
		FMCBlockHit H;
		if (MCRaycastBlocks(C, Eye, Dir, (float)Range, H)) Range = FVector::Dist(Eye, FVector(H.PosX + H.CursorX, H.PosY + H.CursorY, H.PosZ + H.CursorZ));
		for (double T = 0; T < Range; T += 0.05)
		{
			const FVector P = Eye + Dir * T;
			const FMCPhysState& S = FMCPhysicsData::Get().State(C.GetBlockStateAt(FMath::FloorToInt32(P.X), FMath::FloorToInt32(P.Y), FMath::FloorToInt32(P.Z)));
			if (S.Fluid) { OutX = FMath::FloorToInt32(P.X); OutY = FMath::FloorToInt32(P.Y); OutZ = FMath::FloorToInt32(P.Z); OutState = S; return true; }
		}
		return false;
	}
}

struct FMCDebugGrp // one DebugGroups entry as collected in DebugScreenOverlay's LinkedHashMap (DebugScreenOverlay.java:123)
{
	FString Title;
	int32 Accent = -1;
	int32 Pref = -1; // DebugGroup.preferredColumn(): -1 none, 0 LEFT, 1 RIGHT (DebugGroups.java:5-17)
	TArray<FString> Facts, Lines;
};

void MCSoundEngine_CacheStats(int32& Count, int64& Bytes); // Sound/MCSoundEngine.cpp

void MCDebug_Lines(const FMCDebugInput& In, TArray<FString>& Left, TArray<FString>& Right)
{
	Left.Empty();
	Right.Empty();

	// Visible entries sorted by identifier (DebugScreenEntryList.rebuildCurrentList:113-117): 3d_crosshair (DebugEntryNoop, no lines),
	// fps, game_version, memory, player_position, player_section_position, simple_performance_impactors, system_specs, tps.
	// addPriorityLine balances the two priority columns (DebugScreenOverlay.java:126-131): fps goes left, game_version right.
	TArray<FString> LeftPrio, RightPrio;
	auto AddPrio = [&LeftPrio, &RightPrio](const FString& Line)
	{
		if (LeftPrio.Num() > RightPrio.Num()) RightPrio.Add(Line);
		else LeftPrio.Add(Line);
	};
	// Line shown by its entry state (DebugScreenEntryList.rebuildCurrentList:155-169): NEVER hidden, IN_OVERLAY only while
	// the overlay is visible, otherwise the entry's isAllowed(reducedDebugInfo) (DebugScreenEntry.java:10-12 and the overrides).
	auto EntryOn = [&In](const TCHAR* Name)
	{
		const int32 S = GMCDebugEntries.GetStatus(Name);
		if (S == MCDEStatusNever) return false;                                  // :158-159 NEVER is not in the list
		if (S == MCDEStatusInOverlay && !In.bOverlayVisible) return false;       // :160 IN_OVERLAY needs the overlay visible
		return MCDebugEntryAllowed(Name, In.bReducedDebugInfo);                  // :162 isAllowed(reducedDebugInfo)
	};
	// DebugEntryFps.java:24-31: "%d fps T: %s%s @%sHz", framerateLimit 260 prints as "inf"
	if (EntryOn(TEXT("fps"))) // DebugScreenEntries.java:71, DebugEntryFps.java:37-39 (always allowed)
	AddPrio(FString::Printf(TEXT("%d fps T: %s%s @%sHz"), In.Fps,
		In.FramerateLimit == 260 ? TEXT("inf") : *FString::Printf(TEXT("%d"), In.FramerateLimit),
		*MCPresentMode(In.PresentMode), *In.RefreshRate));
	// DebugEntryVersion.java:15-21: "Minecraft " + name + " (" + launched + "/" + brand + ")"
	if (EntryOn(TEXT("game_version"))) // DebugScreenEntries.java:70, DebugEntryVersion.java:27-29 (always allowed)
	AddPrio(FString::Printf(TEXT("Minecraft %s (%s/%s)"), *In.VersionName, *In.LaunchedVersion, *In.Brand));

	// Groups in insertion order (the LinkedHashMap of DebugScreenOverlay.java:123): entry groups first touched in sorted-identifier
	// order (DebugScreenEntryList.rebuildCurrentList:113-117): biome/player_position/player_speed -> Position, chunk_render_stats/
	// chunk_section_status/chunk_source_stats -> Chunk Rendering, day_count/entity_render_stats/light_levels/local_difficulty/
	// post_effects/sound_mood/tps -> MISC (first touched at day_count, before heightmap), heightmap -> Heightmap, lightmap_texture
	// -> Light, looking_at_block_state/tags -> Looking At Block, looking_at_entity(_tags) -> Looking At Entity,
	// looking_at_fluid_state/tags -> Looking At Fluid, memory -> Memory, particle_render_stats/simple_performance_impactors ->
	// Performance Impactors, system_specs -> System Specs; then MISC is moved to the end (DebugScreenOverlay.java:165-169) and
	// HELP appended (:171-192). SPAWN_COUNTS (entity_spawn_counts, DebugScreenOverlay.java:150) never gets touched in P: the
	// spawn-state counts live inside the server (ServerLevel.spawnState, ServerLevel.java:552-554) and the bundled Paper server
	// never sends them, same as the Java multiplayer client. Accents/preferred columns from DebugGroups.java:4-22.
	TArray<FMCDebugGrp> Groups;
	Groups.Add({ TEXT("Position"), 16777215, 0, {}, {} });             // DebugGroups.java:12 POSITION, accent 0xFFFFFF, LEFT
	Groups.Add({ TEXT("Chunk Rendering"), 15773856, -1, {}, {} });     // DebugGroups.java:13 CHUNK_RENDERING, accent 15773856, no preferred column
	Groups.Add({ TEXT("Heightmap"), 43775, -1, {}, {} });              // DebugGroups.java:22 HEIGHTMAP, accent 0xABFF, no preferred column
	Groups.Add({ TEXT("Light"), 16776960, -1, {}, {} });               // DebugGroups.java:7 LIGHT, accent 0xFFFF00, no preferred column
	Groups.Add({ TEXT("Looking At Block"), 13369599, -1, {}, {} });    // DebugGroups.java:8 LOOKING_AT_BLOCK, accent 0xCC00FF, no preferred column
	Groups.Add({ TEXT("Looking At Entity"), 65484, -1, {}, {} });      // DebugGroups.java:10 LOOKING_AT_ENTITY, accent 0x00FFCC, no preferred column (looking_at_entity sorts before looking_at_fluid)
	Groups.Add({ TEXT("Looking At Fluid"), 16763904, -1, {}, {} });    // DebugGroups.java:9 LOOKING_AT_FLUID, accent 0xFFCC00, no preferred column
	Groups.Add({ TEXT("Memory"), 16751360, 1, {}, {} });               // DebugGroups.java:11 MEMORY, accent 0xFF9B00, RIGHT
	Groups.Add({ TEXT("Performance Impactors"), 65280, 1, {}, {} });   // DebugGroups.java:14-17 PERFORMANCE_IMPACTORS, accent 0xFF00, RIGHT (memory sorts before particle_render_stats)
	Groups.Add({ TEXT("System Specs"), 16711680, 1, {}, {} });         // DebugGroups.java:18-21 SYSTEM_SPECS, accent 0xFF0000, RIGHT
	Groups.Add({ TEXT(""), -1, -1, {}, {} });                          // DebugGroups.java:5 MISC, titleless, moved to the end (:165-169)
	Groups.Add({ TEXT("Environment Attribute"), -1, -1, {}, {} });      // placeholder, moved below
	Groups.Swap(10, 11);
	Groups.Add({ TEXT("Help"), -1, -1, {}, {} });                      // DebugGroups.java:4 HELP, titled, appended after MISC (:171-192)
	Groups.Add({ TEXT("Chunk Generation"), 10092458, -1, {}, {} }); Groups.Add({ TEXT("Entity Spawn Counts"), 16729156, -1, {}, {} }); // DebugGroups.java CHUNK_GENERATION, SPAWN_COUNTS
	FMCDebugGrp& Pos = Groups[0];
	FMCDebugGrp& ChunkRen = Groups[1];
	FMCDebugGrp& Height = Groups[2];
	FMCDebugGrp& Light = Groups[3];
	FMCDebugGrp& LookBlock = Groups[4];
	FMCDebugGrp& LookEntity = Groups[5];
	FMCDebugGrp& LookFluid = Groups[6];
	FMCDebugGrp& Mem = Groups[7];
	FMCDebugGrp& Perf = Groups[8];
	FMCDebugGrp& Sys = Groups[9];
	FMCDebugGrp& EnvAttr = Groups[10]; // DebugEntryEnvironmentAttribute.java
	FMCDebugGrp& Misc = Groups[11];
	FMCDebugGrp& Help = Groups[12];
	FMCDebugGrp& ChunkGen = Groups[13];
	FMCDebugGrp& SpawnCounts = Groups[14];
	const FMCServerDebug* Srv = GMCServerDebug.Fresh() ? &GMCServerDebug : nullptr; // the own world's server
	if (Srv && In.bHasCameraEntity && EntryOn(TEXT("chunk_generation_stats"))) for (const TPair<FString, FString>& P : Srv->Generation) { FMCVal V; V.White(P.Value); ChunkGen.Facts.Add(MCFact(*P.Key, V.S)); } // DebugEntryChunkGeneration.java
	if (Srv && Srv->Status.Num() && EntryOn(TEXT("chunk_load_status"))) ChunkGen.Lines.Add(TEXT("\x0E")); // DebugEntryChunkLoadStatus.java, drawn by MCDebug_Draw
	if (Srv && Srv->bSpawns && In.bHasCameraEntity && EntryOn(TEXT("entity_spawn_counts"))) // DebugEntrySpawnCounts.java
	{
		const auto Put = [&SpawnCounts](const FString& K, int32 N) { FMCVal V; V.White(FString::Printf(TEXT("%d"), N)); SpawnCounts.Facts.Add(MCFact(*K, V.S)); }; Put(TEXT("Chunks"), Srv->SpawnChunks); for (const TPair<FString, int32>& P : Srv->Spawns) Put(P.Key, P.Value);
	}

	// LIGHT group (DebugEntryLightmapTexture.java:16-26): the 64x64 lightmap texture renderer joins the group only when
	// level != null (:23-24); the entry itself is gated like every entry (F3+4 toggles lightmap_texture, KeyboardHandler.java:358-361).
	// "\x06" is the renderer line marker; MCDebug_Draw blits it (DebugGroupContents.java:87-90 draws renderers after the lines).
	if (In.bHasLevel && EntryOn(TEXT("lightmap_texture"))) Light.Lines.Add(TEXT("\x06"));

	// CHUNK_RENDERING facts (DebugEntryChunkRenderStats.java:16 -> LevelExtractor.sectionStatistics, LevelExtractor.java:598-615):
	// view area gate is level != null (:598). P has no section storage — chunks are actors (MCWorldManager.h:13-14) — so total =
	// chunk actor count, rendered = actors with a baked mesh; SolidMesh exists from the ctor (MCChunkActor.cpp:342), so the meshed
	// test is the vertex count (MCChunkActor.h:60-72 GetDebugVtx -> SolidVerts.Num()).
	if (In.bHasLevel && EntryOn(TEXT("chunk_render_stats"))) // DebugScreenEntries.java:82, :20-22 (always allowed)
	{
		UMCWorldManager* CRWM = MCPD_WorldManager();
		if (CRWM)
		{
			int32 CRRendered = 0, CRTotal = 0; APlayerController* CRPC = GEngine && GEngine->GameViewport ? GEngine->GetFirstLocalPlayerController(GEngine->GameViewport->GetWorld()) : nullptr;
			if (const UMCConnection* CRC = MCSound_Connection()) if (CRPC && CRPC->PlayerCameraManager) // countRenderedSections / viewArea.size()
			{
				const FVector CRP = CRPC->PlayerCameraManager->GetCameraLocation() / 100.0; const FMCViewPlanes CRV = MCDebug_ViewPlanes(CRPC, FVector(CRP.X, CRP.Z, CRP.Y)); MCSectionGraph::Update(*CRC, *CRWM, CRV); MCSectionGraph::Counts(CRV, CRRendered, CRTotal);
			}
			FMCVal V;
			V.White(FString::Printf(TEXT("%d"), CRRendered)); V.Plain(TEXT(" / ")); V.White(FString::Printf(TEXT("%d"), CRTotal)); // :604
			ChunkRen.Facts.Add(MCFact(TEXT("Chunk Sections"), V.S));
			V.S.Empty(); // "Culling: off" (:605-607) only without smart culling
			V.White(FString::Printf(TEXT("%d"), FMCEnvironment::Get().RenderDistance)); // lastViewDistance (:609); P render distance is in chunks (MCEnvironment.h:52)
			ChunkRen.Facts.Add(MCFact(TEXT("View Distance"), V.S));
			int32 CDQueued = 0, CDRunning = 0, CDResults = 0, CDDropped = 0, CDBuilds = 0;
			GMCMeshJobPoolStats(CDQueued, CDRunning, CDResults, CDDropped, CDBuilds); // Thread/MeshJobPool.h:127-128; the pool is P's SectionRenderDispatcher
			V.S.Empty();
			V.White(FString::Printf(TEXT("%d"), CDQueued)); // getCompileQueueSize (:611)
			ChunkRen.Facts.Add(MCFact(TEXT("Queued"), V.S));
			TSet<int64> CDKeys; int32 CDFree = 0; GMCMeshJobPoolScheduled(CDKeys, CDFree); V.S.Empty(); V.White(FString::FromInt(CDFree)); ChunkRen.Facts.Add(MCFact(TEXT("Avail Buffers"), V.S)); // getFreeBufferCount (:612)
		}
	}
	// CHUNK_RENDERING section-status renderer (DebugEntryChunkSectionStatus.java:27-29): joins the group when level != null;
	// "\x09" is the renderer line marker, MCDebug_Draw blits the grid (:33-58).
	if (In.bHasLevel && EntryOn(TEXT("chunk_section_status"))) ChunkRen.Lines.Add(TEXT("\x09"));

	if (In.bHasLevel && !GMCEnvAttrSelected.IsEmpty() && EntryOn(TEXT("environment_attribute")))
	{
		const FString Id = GMCEnvAttrSelected.Contains(TEXT(":")) ? GMCEnvAttrSelected : TEXT("minecraft:") + GMCEnvAttrSelected; const int32 Shape = MCEnvAttrShape(Id); FMCVal V; V.White(Id); V.Plain(TEXT(" (")); V.White(FString(TEXT("minecraft:")) + MCEnvAttrTypeName(Id)); V.Plain(TEXT(", ")); V.White(Id.EndsWith(TEXT("fast_lava")) ? TEXT("global") : TEXT("positional")); V.Plain(TEXT(")")); EnvAttr.Facts.Add(MCFact(TEXT("Attribute"), V.S));
		TArray<FMCEnvironment::FLayerValue> Layers; const FVector4f Res = FMCEnvironment::Get().ValueAt(Id.StartsWith(TEXT("minecraft:visual/")) ? Id.Mid(17) : Id, nullptr, &Layers);
		const auto Say = [Shape](const FVector4f& F) { return Shape == 0 ? FString(F.X != 0 ? TEXT("true") : TEXT("false")) : Shape == 1 ? FString::Printf(TEXT("%.4f"), F.X) : Shape == 3 ? FString::Printf(TEXT("(%.4f, %.4f, %.4f)"), F.X, F.Y, F.Z) : Shape == 4 ? FString::Printf(TEXT("(%.4f, %.4f, %.4f, %.4f)"), F.X, F.Y, F.Z, F.W) : FString(TEXT("...")); };
		const auto Put = [&EnvAttr, Shape](const FString& Name, const FString& Text, const FVector4f* Swatch) // formatLine(.., 100) + the colour square
		{
			const FString Label = Name + TEXT(": "); FMCVal X; X.Plain(Label); if (Label.Len() + Text.Len() <= 100) X.White(Text); else { X.White(Text.Left(97 - Label.Len())); X.Plain(TEXT("...")); }
			const auto B = [](float F) { return (uint32)FMath::Clamp(FMath::FloorToInt32(F * 255.0f), 0, 255); }; EnvAttr.Lines.Add(TEXT("\x0B") + X.S + (Swatch && Shape >= 3 ? FString::Printf(TEXT("\x0C%08X"), (Shape == 4 ? B(Swatch->W) : 255u) << 24 | B(Swatch->X) << 16 | B(Swatch->Y) << 8 | B(Swatch->Z)) : FString()));
		};
		static const TCHAR* const Mods[] = { TEXT("override"), TEXT("multiply"), TEXT("maximum") }; int32 N = 0;
		for (const FMCEnvironment::FLayerValue& Y : Layers)
		{
			if (Y.Kind < 0) { Put(TEXT("Default"), Say(Y.After), &Y.After); continue; }
			Put(FString::Printf(TEXT("Layer %d"), N++), FString(MCEnvLayerKindName((uint8)Y.Kind)) + (Y.bOff ? TEXT(" [disabled]") : TEXT("")), nullptr);
			const FString Mod = Y.Mod < 3 ? FString(Mods[Y.Mod]) + TEXT("(") + Say(Y.Arg) + TEXT(")") : FString(); const FString Bio = Y.Kind == 1 ? FMCEnvironment::Get().BiomeName() + (Mod.IsEmpty() ? TEXT("") : TEXT(" ")) : FString(); if (!(Bio + Mod).IsEmpty()) Put(TEXT("  Modifier"), Bio + Mod, nullptr);
			Put(TEXT("  After layer"), Say(Y.After), &Y.After);
		}
		Put(TEXT("Result"), Say(Res), &Res);
	}

	// MEMORY group (DebugEntryMemory.java:24-44): Used / Alloc rate / Allocated facts
	if (EntryOn(TEXT("detailed_memory"))) // DebugEntryDetailedMemory.java; there is no Java heap here: the game's own memory, and what it holds outside of its allocator
	{
		const FPlatformMemoryStats MS = FPlatformMemory::GetStats(); const auto Put = [&Mem](const TCHAR* K, uint64 I, uint64 U, uint64 C, uint64 M) { FMCVal V; const auto One = [&V](const TCHAR* T, uint64 B) { V.Plain(T); V.White(FString::Printf(TEXT("%03llu"), B / 1048576)); }; One(TEXT("i="), I); One(TEXT("MiB u="), U); One(TEXT("MiB c="), C); One(TEXT("MiB m="), M); V.Plain(TEXT("MiB")); Mem.Facts.Add(MCFact(K, V.S)); };
		Put(TEXT("Heap"), 0, MS.UsedPhysical, MS.PeakUsedPhysical, MS.TotalPhysical); Put(TEXT("Non-heap"), 0, MS.UsedVirtual > MS.UsedPhysical ? MS.UsedVirtual - MS.UsedPhysical : 0, MS.UsedVirtual, MS.TotalVirtual);
	}
	if (EntryOn(TEXT("memory"))) // DebugScreenEntries.java:73, DebugEntryMemory.java:52-54 (always allowed); empty group drops itself (:194)
	{
		int64 UsedMib = In.MemUsed / 1024 / 1024, MaxMib = In.MemMax / 1024 / 1024, TotMib = In.MemTotal / 1024 / 1024; // bytesToMebibytes, DebugEntryMemory.java:47-49
		int64 RateMib = In.AllocRateBytesPerSec / 1024 / 1024;
		FMCVal V;
		V.White(MCPad(In.MemMax != 0 ? In.MemUsed * 100 / In.MemMax : 0, TEXT(' '), 2)); // "%2d" used * 100L / max
		V.Plain(TEXT("% "));
		V.White(MCPad(UsedMib, TEXT('0'), 3)); // "%03d"
		V.Plain(TEXT("/"));
		V.White(MCPad(MaxMib, TEXT('0'), 3));
		V.Plain(TEXT("MiB"));
		Mem.Facts.Add(MCFact(TEXT("Used"), V.S));
		V.S.Empty();
		V.White(MCPad(RateMib, TEXT('0'), 3));
		V.Plain(TEXT("MiB/s"));
		Mem.Facts.Add(MCFact(TEXT("Alloc rate"), V.S));
		V.S.Empty();
		V.White(MCPad(In.MemMax != 0 ? In.MemTotal * 100 / In.MemMax : 0, TEXT(' '), 2));
		V.Plain(TEXT("% "));
		V.White(MCPad(TotMib, TEXT('0'), 3));
		V.Plain(TEXT("MiB"));
		Mem.Facts.Add(MCFact(TEXT("Allocated"), V.S));
	}

	// POSITION group "Biome" fact (DebugEntryBiome.java:24-33): camera entity + level != null (:24), feet inside the build height (:26),
	// non-server-debug branch (:31); printBiome = the biome key identifier (:37-38). "biome" sorts before "player_position"
	// (DebugScreenEntryList.rebuildCurrentList:113-117), so this fact leads the group.
	if (In.bHasCameraEntity && In.bHasLevel && EntryOn(TEXT("biome"))) // DebugScreenEntries.java:95, DebugEntryBiome.java (default isAllowed)
	{
		const FMCEnvironment& BEnv = FMCEnvironment::Get();
		if (In.FeetY >= BEnv.MinY() && In.FeetY <= BEnv.MinY() + BEnv.Height() - 1) // LevelHeightAccessor.java:31-33 isInsideBuildHeight: minY <= y <= maxY
		{
			FMCVal V;
			V.White(BEnv.BiomeName()); // level.getBiome(feetPos) identifier; BiomeName is set per tick from the chunk biome (MCUnrealPlayerController.cpp:3834-3842)
			Pos.Facts.Add(MCFact(TEXT("Biome"), V.S));
		}
	}

	// POSITION group (DebugEntryPosition.java:31-83, DebugEntrySectionPosition.java:19-27), only when there is a camera entity
	if (In.bHasCameraEntity && EntryOn(TEXT("player_position"))) // DebugScreenEntries.java:89, DebugEntryPosition.java (default isAllowed)
	{
		int32 CX = In.FeetX >> 4, CZ = In.FeetZ >> 4; // ChunkPos.containing(feetPos) (DebugEntryPosition.java:27-28)
		FMCVal V;
		V.White(FString::Printf(TEXT("%.3f"), (double)In.CamX)); // XYZ fact, note Y uses %.5f (DebugEntryPosition.java:41-49)
		V.Plain(TEXT(" / "));
		V.White(FString::Printf(TEXT("%.5f"), (double)In.CamY));
		V.Plain(TEXT(" / "));
		V.White(FString::Printf(TEXT("%.3f"), (double)In.CamZ));
		Pos.Facts.Add(MCFact(TEXT("XYZ"), V.S));
		V.S.Empty(); // Block fact (DebugEntryPosition.java:50)
		V.White(FString::Printf(TEXT("%d"), In.FeetX));
		V.Plain(TEXT(" "));
		V.White(FString::Printf(TEXT("%d"), In.FeetY));
		V.Plain(TEXT(" "));
		V.White(FString::Printf(TEXT("%d"), In.FeetZ));
		Pos.Facts.Add(MCFact(TEXT("Block"), V.S));
		V.S.Empty(); // Chunk fact (DebugEntryPosition.java:51-62)
		V.White(FString::Printf(TEXT("%d"), CX));
		V.Plain(TEXT(" "));
		V.White(FString::Printf(TEXT("%d"), In.FeetY >> 4)); // SectionPos.blockToSectionCoord(feetPos.getY())
		V.Plain(TEXT(" "));
		V.White(FString::Printf(TEXT("%d"), CZ));
		V.Plain(TEXT(" ["));
		V.White(FString::Printf(TEXT("%d"), CX & 31)); // ChunkPos.getRegionLocalX (CM/world/level/ChunkPos.java:144-146)
		V.Plain(TEXT(" "));
		V.White(FString::Printf(TEXT("%d"), CZ & 31));
		V.Plain(TEXT(" in "));
		V.White(FString::Printf(TEXT("r.%d.%d.mca"), CX >> 5, CZ >> 5)); // formattedValue("r.%d.%d.mca", getRegionX(), getRegionZ())
		V.Plain(TEXT("]"));
		Pos.Facts.Add(MCFact(TEXT("Chunk"), V.S));
		V.S.Empty(); // Facing fact (DebugEntryPosition.java:33-38,63-65)
		int32 Dir = FMath::Clamp(In.Direction, 0, 5);
		FString Face;
		switch (Dir)
		{
			case 2: Face = TEXT("Towards negative Z"); break; // NORTH
			case 3: Face = TEXT("Towards positive Z"); break; // SOUTH
			case 4: Face = TEXT("Towards negative X"); break; // WEST
			case 5: Face = TEXT("Towards positive X"); break; // EAST
			default: Face = TEXT("Invalid"); break; // DOWN/UP
		}
		V.White(MCDirectionName[Dir]); // direction.toString()
		V.Plain(TEXT(" ("));
		V.White(Face);
		V.Plain(TEXT(") ("));
		V.White(FString::Printf(TEXT("%.1f"), (double)MCWrapDegrees(In.Yaw))); // Mth.wrapDegrees(entity.getYRot())
		V.Plain(TEXT(" / "));
		V.White(FString::Printf(TEXT("%.1f"), (double)MCWrapDegrees(In.Pitch))); // Mth.wrapDegrees(entity.getXRot())
		V.Plain(TEXT(")"));
		Pos.Facts.Add(MCFact(TEXT("Facing"), V.S));
		V.S.Empty(); // Dimension fact (DebugEntryPosition.java:79)
		V.White(In.Dimension);
		Pos.Facts.Add(MCFact(TEXT("Dimension"), V.S));
		if (In.ForcedChunks > 0) // Forced Chunks fact, hidden when the set is empty (DebugEntryPosition.java:80-82)
		{
			V.S.Empty();
			V.White(FString::Printf(TEXT("%d"), In.ForcedChunks));
			Pos.Facts.Add(MCFact(TEXT("Forced Chunks"), V.S));
		}
		if (EntryOn(TEXT("player_section_position"))) // its own entry (DebugScreenEntries.java:90, DebugEntrySectionPosition.java:32-34 always allowed)
		{
			V.S.Empty(); // Section-Relative fact (DebugEntrySectionPosition.java:23-27)
			V.White(MCPad(In.FeetX & 15, TEXT('0'), 2) + TEXT(" ") + MCPad(In.FeetY & 15, TEXT('0'), 2) + TEXT(" ") + MCPad(In.FeetZ & 15, TEXT('0'), 2)); // "%02d %02d %02d"
			Pos.Facts.Add(MCFact(TEXT("Section-Relative"), V.S));
		}
	}

	// POSITION "Speed" (DebugEntryPlayerSpeed.java:16-19): camera entity gate only, no level gate; getKnownSpeed().length()
	// (Entity.java:585-592) is the per-tick position delta, kept in P as Pos - PrevPos (MCPhysics.h:107, MCPhysics.cpp:434).
	if (In.bHasCameraEntity && EntryOn(TEXT("player_speed"))) // DebugScreenEntries.java:91
	{
		FMCVal V;
		V.White(FString::Printf(TEXT("%.3f"), (double)(GMCPlayer.Pos - GMCPlayer.PrevPos).Size())); // formattedValue("%.3f", ...) (:17-18)
		V.Plain(TEXT(" blocks/tick"));
		Pos.Facts.Add(MCFact(TEXT("Speed"), V.S));
	}

	// HEIGHTMAP group (DebugEntryHeightmap.java:31-58): entity + level + clientChunk gates (:40); one fact per
	// Types.values() in ordinal order (:43), name from HEIGHTMAP_NAMES (:14-29); value = clientHeight =
	// clientChunk.getHeight(type, feetX, feetZ) = firstAvailable - 1 (ChunkAccess.java:195-198). P is never an
	// integrated server so serverChunk == null (:46): the sendToClient types (1, 4, 5) show the client value
	// (:50-51), the others add the fact with no value (:52-54 branch not taken).
	if (In.bHasCameraEntity && In.bHasLevel && EntryOn(TEXT("heightmap"))) // DebugScreenEntries.java:94
	{
		const UMCConnection* HDC = MCSound_Connection();
		const FMCChunk* HDCh = HDC ? HDC->Chunks.Find((((int64)(In.FeetX >> 4)) << 32) | (uint32)(In.FeetZ >> 4)) : nullptr;
		if (HDCh) // :40 clientChunk != null gate
		{
			static const TCHAR* HMNames[6] = { TEXT("(WG) Surface"), TEXT("Surface"), TEXT("(WG) Ocean Floor"), TEXT("Ocean Floor"), TEXT("Motion"), TEXT("Motion (w/o Leaves)") }; // HEIGHTMAP_NAMES (:16-27)
			for (int32 T = 0; T < 6; ++T)
			{
				FMCVal V;
				const bool bSent = T == 1 || T == 4 || T == 5; const int32 Here = HDCh->GetHeightmap(T, In.FeetX & 15, In.FeetZ & 15) - 1;
				if (Srv && Srv->bChunk && bSent && Here != Srv->Heights[T]) { V.White(FString::FromInt(Here)); V.Plain(TEXT(" (client), ")); V.White(FString::FromInt(Srv->Heights[T])); V.Plain(TEXT(" (server)")); }
				else if (Srv && Srv->bChunk && !bSent) V.White(FString::FromInt(Srv->Heights[T]));
				else if (bSent) V.White(FString::Printf(TEXT("%d"), HDCh->GetHeightmap(T, In.FeetX & 15, In.FeetZ & 15) - 1)); // Usage.CLIENT types (Heightmap.java:150,153,154-159): fact.value(clientHeight) (:50-51)
				Height.Facts.Add(MCFact(HMNames[T], V.S));
			}
		}
	}

	// PERFORMANCE_IMPACTORS "Client Entities" (DebugEntryChunkSourceStats.java:20-39): level != null gate (:20); P's client entity
	// store is UMCConnection::EntityStore (MCConnection.h:247). count = all entities; sectionCount = distinct 16^3 sections of their
	// positions (EntitySectionStorage.java:125-127 / TransientEntitySectionManager.java:73-75); tickingCount = the same set, since
	// P ticks every entity every tick with no separate ticking set. The two server lines (:42-47) come from the own world's server (Srv). chunk_source_stats sorts before particle_render_stats and simple_performance_impactors.
	if (In.bHasLevel && EntryOn(TEXT("chunk_source_stats"))) // DebugScreenEntries.java:84, :51-53 (always allowed)
	{
		const UMCConnection* CSConn = MCSound_Connection();
		if (CSConn)
		{
			{ // "Client Chunks" (:21-28): what the storage of ClientChunkCache can hold (:39, :146-148)
				FMCVal V; const int32 Side = (FMath::Max(2, CSConn->JoinGameChunkRadius) + 3) * 2 + 1; V.White(FString::FromInt(CSConn->Chunks.Num())); V.Plain(TEXT(" loaded (")); V.White(FString::FromInt(Side * Side)); V.Plain(TEXT(" max)")); Perf.Facts.Add(MCFact(TEXT("Client Chunks"), V.S));
			}
			TSet<FIntVector> CSEcs;
			for (const TPair<int32, FMCEntityRecord>& CSEnt : CSConn->EntityStore.Entities)
			{
				const FVector& CSP = CSEnt.Value.Pos;
				CSEcs.Add(FIntVector(FMath::FloorToInt32(CSP.X) >> 4, FMath::FloorToInt32(CSP.Y) >> 4, FMath::FloorToInt32(CSP.Z) >> 4)); // BlockPos.section()
			}
			FMCVal V;
			V.White(FString::Printf(TEXT("%d"), CSConn->EntityStore.Entities.Num())); // value(entities.size()) (:30)
			V.Plain(TEXT(" in "));
			V.White(FString::Printf(TEXT("%d"), CSEcs.Num())); // value(sectionCount) (:31)
			V.Plain(TEXT(" sections ("));
			V.White(FString::Printf(TEXT("%d"), CSEcs.Num())); // value(tickingCount) (:32)
			V.Plain(TEXT(" ticking chunks)"));
			Perf.Facts.Add(MCFact(TEXT("Client Entities"), V.S));
			if (Srv) { V.S.Empty(); V.White(FString::FromInt(Srv->Chunks)); V.White(TEXT(" loaded")); Perf.Facts.Add(MCFact(TEXT("Server Chunks"), V.S)); V.S.Empty(); V.White(Srv->Entities); Perf.Facts.Add(MCFact(TEXT("Server Entities"), V.S)); } // :42-47
		}
	}
	// PERFORMANCE_IMPACTORS "Particles" (DebugEntryParticleRenderStats.java:16): no gate; value = ParticleEngine.countParticles()
	// (ParticleEngine.java:137-151) which prints "<shorthand> <size> " per render group (ParticleRenderType.java:4-7 SQ/IP/EG/NR), then "T <total>".
	if (EntryOn(TEXT("particle_render_stats"))) // DebugScreenEntries.java:86
	{
		FMCVal V;
		FString Pc; const TPair<mcp::ParticleRenderType, const TCHAR*> PGroups[] = { { mcp::ParticleRenderType::SINGLE_QUADS, TEXT("SQ") }, { mcp::ParticleRenderType::ITEM_PICKUP, TEXT("IP") }, { mcp::ParticleRenderType::ELDER_GUARDIANS, TEXT("EG") }, { mcp::ParticleRenderType::NO_RENDER, TEXT("NR") } };
		for (const auto& Gp : PGroups) Pc += FString::Printf(TEXT("%s %d "), Gp.Value, MCParticles::Count(Gp.Key));
		V.White(Pc + FString::Printf(TEXT("T %d"), MCParticles::Count()));
		Perf.Facts.Add(MCFact(TEXT("Particles"), V.S));
	}

	// PERFORMANCE_IMPACTORS group (DebugEntrySimplePerformanceImpactors.java:17-42)
	if (EntryOn(TEXT("simple_performance_impactors"))) // DebugScreenEntries.java:107, :44-46 (always allowed)
	{
		FMCVal V;
		V.White(In.bImprovedTransparency ? TEXT("On") : TEXT("Off"));
		Perf.Facts.Add(MCFact(TEXT("OIT"), V.S));
		V.S.Empty();
		V.White(In.CloudStatus == 0 ? TEXT("Off") : (In.CloudStatus == 1 ? TEXT("Fast") : TEXT("Fancy"))); // CloudStatus OFF/FAST/FANCY
		Perf.Facts.Add(MCFact(TEXT("Clouds"), V.S));
		V.S.Empty();
		V.White(FString::Printf(TEXT("%d"), In.BiomeBlendRadius)); // fact.value(int)
		Perf.Facts.Add(MCFact(TEXT("Biome Blend"), V.S));
		V.S.Empty(); // Filtering (DebugEntrySimplePerformanceImpactors.java:28-37), captions from TextureFilteringMethod.java:10-12 lang keys
		const TCHAR* Caption = In.Filtering == 2 ? TEXT("Anisotropic") : (In.Filtering == 1 ? TEXT("FXAA") : TEXT("None"));
		V.White(Caption);
		if (In.Filtering == 2) // ANISOTROPIC appends " <maxAnisotropy>x"
		{
			V.Plain(TEXT(" "));
			V.White(FString::Printf(TEXT("%d"), In.MaxAnisotropy));
			V.Plain(TEXT("x"));
		}
		Perf.Facts.Add(MCFact(TEXT("Filtering"), V.S));
		V.S.Empty();
		V.White(In.bMultiDrawIndirect ? TEXT("On") : TEXT("Off"));
		Perf.Facts.Add(MCFact(TEXT("Multi-draw"), V.S));
	}

	// SYSTEM_SPECS group (DebugEntrySystemSpecs.java:44-70)
	if (EntryOn(TEXT("system_specs"))) // DebugScreenEntries.java:75, DebugEntrySystemSpecs.java:89-91 (always allowed)
	{
		FMCVal V;
		V.White(In.JavaVersion); // fact.value(System.getProperty("java.version"))
		Sys.Facts.Add(MCFact(TEXT("Java"), V.S));
		V.S.Empty();
		V.White(In.CpuInfo); // getCpuInfo(), "<unknown>" on failure (DebugEntrySystemSpecs.java:20-33)
		Sys.Facts.Add(MCFact(TEXT("CPU"), V.S));
		V.S.Empty(); // Display (DebugEntrySystemSpecs.java:46-49)
		V.White(FString::Printf(TEXT("%d"), In.WindowWidth));
		V.Plain(TEXT("x"));
		V.White(FString::Printf(TEXT("%d"), In.WindowHeight));
		V.Plain(TEXT(" ("));
		V.White(In.GpuVendor);
		V.Plain(TEXT(")"));
		Sys.Facts.Add(MCFact(TEXT("Display"), V.S));
		V.S.Empty(); // Window (DebugEntrySystemSpecs.java:51-59)
		V.White(FString::Printf(TEXT("%d"), In.ScreenWidth));
		V.Plain(TEXT("x"));
		V.White(FString::Printf(TEXT("%d"), In.ScreenHeight));
		V.Plain(TEXT(" ("));
		V.White(FString::Printf(TEXT("%.2f"), (double)In.PixelDensity));
		V.Plain(TEXT("x pixel density)"));
		Sys.Facts.Add(MCFact(TEXT("Window"), V.S));
		V.S.Empty(); // DXGI, Windows platform only (DebugEntrySystemSpecs.java:60-62)
		V.White(In.bDXGI ? TEXT("On") : TEXT("Off"));
		Sys.Facts.Add(MCFact(TEXT("DXGI"), V.S));
		Sys.Lines.Add(FString::Printf(TEXT("%s%s"), *In.GpuName, *In.GpuTypeSuffix)); // "%s%s" name + typeName (DebugEntrySystemSpecs.java:65-69)
		Sys.Lines.Add(FString::Printf(TEXT("%s %s"), *In.GpuBackend, *In.GpuDriverFirstLine)); // "%s %s" backend + firstLine(driverInfo)
		if (!In.GpuMemory.IsEmpty()) Sys.Lines.Add(In.GpuMemory); // our own: the limit of the option vramLimit
	}

	// MISC "Day" fact (DebugEntryDayCount.java:18-23): level != null gate (:18), OVERWORLD_DAY timeline period count =
	// clock totalTicks / periodTicks, int division (Timeline.java:110-117,124-126). "day_count" sorts before "light_levels" and "tps".
	if (In.bHasLevel && EntryOn(TEXT("day_count"))) // DebugScreenEntries.java:97
	{
		FMCVal V;
		V.White(FString::Printf(TEXT("%d"), (int32)(FMCEnvironment::Get().DayTicks() / 24000))); // the day timeline's period is 24000 ticks (MCBlockAmbience.cpp:63 precedent)
		Misc.Facts.Add(MCFact(TEXT("Day"), V.S));
	}
	// MISC "Entities" + "Simulation Distance" (DebugEntryEntityRenderStats.java:18-25): clientLevel != null gate; the entities drawn in the last frame
	// and all entities of the level, both with the own player (LevelExtractor.java:617-623). getServerSimulationDistance = the value of the join packet.
	// entity_render_stats sorts after day_count and before light_levels.
	if (In.bConnected && In.bHasLevel && EntryOn(TEXT("entity_render_stats"))) // DebugScreenEntries.java:85, :29-31 (always allowed)
	{
		const UMCConnection* SDConn = MCSound_Connection();
		if (SDConn)
		{
			FMCVal V;
			V.White(FString::FromInt(MCEntity_ShownCount() + (MCOwnBody_Shown() ? 1 : 0))); V.Plain(TEXT(" / ")); V.White(FString::FromInt(SDConn->EntityStore.Entities.Num() + 1));
			Misc.Facts.Add(MCFact(TEXT("Entities"), V.S)); V.S.Empty();
			V.White(FString::Printf(TEXT("%d"), SDConn->JoinGameSimulationDistance)); // ClientboundPlayerInfoPacket join data (MCConnection.h:256)
			Misc.Facts.Add(MCFact(TEXT("Simulation Distance"), V.S));
		}
	}
	// MISC "Light" fact (DebugEntryLight.java:42,47-54): camera entity + level gates (:23), non-server-debug branch;
	// raw brightness at the feet, then " (sky sky, block block)" (:48-53)
	if (EntryOn(TEXT("gpu_utilization"))) // DebugEntryGpuUtilization.java
	{
		FMCVal V; float Use = 0.0f; if (GRHISupportsGPUUsage && RHIGetGPUUsage) Use = 100.0f * RHIGetGPUUsage(0).CurrentProcessMHz; if (Use > 100.0f) V.Colored(TEXT("100%"), 0xFF0000); else { V.White(FString::FromInt(FMath::RoundToInt32(Use))); V.Plain(TEXT("%")); } Misc.Facts.Add(MCFact(TEXT("GPU Utilization"), V.S));
	}
	if (In.bHasCameraEntity && In.bHasLevel && EntryOn(TEXT("light_levels"))) // DebugScreenEntries.java:92
	{
		const UMCWorldManager* LWM = MCPD_WorldManager();
		const FMCEnvironment& LEnv = FMCEnvironment::Get();
		if (LWM)
		{
			const int32 LBlock = (int32)LWM->GetBlockLight(In.FeetX, In.FeetY, In.FeetZ);
			const int32 LSky = LEnv.HasSkyLight() ? (int32)LWM->GetSkyLight(In.FeetX, In.FeetY, In.FeetZ) : 0; // sky light is dimension-gated (MCEntityActor.cpp:304-306 precedent)
			FMCVal V;
			V.White(FString::Printf(TEXT("%d"), FMath::Max(LBlock, LSky))); // getRawBrightness(feetPos, 0) (:48)
			V.Plain(TEXT(" ("));
			V.White(FString::Printf(TEXT("%d"), LSky)); // getBrightness(LightLayer.SKY, feetPos) (:50)
			V.Plain(TEXT(" sky, "));
			V.White(FString::Printf(TEXT("%d"), LBlock)); // getBrightness(LightLayer.BLOCK, feetPos) (:52)
			V.Plain(TEXT(" block)"));
			Misc.Facts.Add(MCFact(TEXT("Light"), V.S));
		}
	}
	// MISC "Local Difficulty" (DebugEntryLocalDifficulty.java:22-32): ServerLevel-only, so in P it is gated by
	// In.bIsLocalServer (the bundled singleplayer server); a multiplayer client never draws it. isInsideBuildHeight(feetY)
	// like the Biome fact (DebugEntryBiome.java:26). Formula (DifficultyInstance.java:39-57): base = the synced difficulty
	// (ClientboundChangeDifficultyPacket -> GMCGameScreens.WorldDifficulty, MCConnection.cpp:2894; ordinal = getId, Difficulty.java:11-14),
	// totalGameTime = the overworld clock (FMCEnvironment::DayTicks), localTime = the chunk inhabitedTime which P never receives
	// (0, the ServerLevel.java:689 null-chunk default), moonBrightness from the client moon phase via MOON_BRIGHTNESS_PER_PHASE
	// (DimensionType.java:56, ServerLevel.java:700-703). local_difficulty sorts after light_levels and before post_effects.
	if (Srv && Srv->bChunk && In.bHasCameraEntity && In.bHasLevel && EntryOn(TEXT("local_difficulty"))) // DebugScreenEntries.java:96
	{
		const FMCEnvironment& LDEnv = FMCEnvironment::Get();
		if (In.FeetY >= LDEnv.MinY() && In.FeetY <= LDEnv.MinY() + LDEnv.Height() - 1) // LevelHeightAccessor.java:31-33
		{
			const int32 LDBase = FMath::Clamp(GMCGameScreens.WorldDifficulty, 0, 3);
			float LDEff = 0.0F;
			if (LDBase != 0) // PEACEFUL returns difficulty 0 immediately (DifficultyInstance.java:40-42)
			{
				static const float LDMoon[] = { 1.0F, 0.75F, 0.5F, 0.25F, 0.0F, 0.25F, 0.5F, 0.75F }; // MOON_BRIGHTNESS_PER_PHASE, DimensionType.java:56
				const float LDMB = LDMoon[FMath::Clamp(LDEnv.MoonPhase(), 0, 7)]; // ServerLevel.getMoonBrightness (:700-703); MoonPhase 0 = full, same order
				const bool bLDHard = LDBase == 3; // isHard (:44)
				float LDScale = 0.75F; // :45
				const float LDGlobal = FMath::Clamp(((float)LDEnv.DayTicks() + -72000.0F) / 1440000.0F, 0.0F, 1.0F) * 0.25F; // globalScale, float math like Java (:46)
				LDScale += LDGlobal; // scale += globalScale (:47)
				float LDLocal = Srv ? FMath::Clamp((float)Srv->Inhabited / 3600000.0F, 0.0F, 1.0F) * (bLDHard ? 1.0F : 0.75F) : 0.0F; // localScale starts at 0 (:48); localTime = 0 so clamp(localTime/3600000,0,1)*(isHard?1:0.75) adds 0 (:49)
				LDLocal += FMath::Clamp(LDMB * 0.25F, 0.0F, LDGlobal); // moon term clamped to globalScale (:50)
				if (LDBase == 1) LDLocal *= 0.5F; // EASY halves localScale (:51-53)
				LDEff = LDBase * (LDScale + LDLocal); // base.getId() * scale (:55-56)
			}
			// getSpecialMultiplier (:31-37): below 2 -> 0, above 4 -> 1, otherwise (eff - 2) / 2
			const float LDSpecial = LDEff < 2.0F ? 0.0F : (LDEff > 4.0F ? 1.0F : (LDEff - 2.0F) / 2.0F);
			FMCVal V;
			V.White(FString::Printf(TEXT("%.2f"), (double)LDEff)); // formattedValue("%.2f", getEffectiveDifficulty) (:28-30)
			V.Plain(TEXT(" // "));
			V.White(FString::Printf(TEXT("%.2f"), (double)LDSpecial));
			Misc.Facts.Add(MCFact(TEXT("Local Difficulty"), V.S));
		}
	}
	// MISC "Post Effects" (DebugEntryPostEffects.java:19-25): NO level gate, only the non-empty check (:21); P's list is the
	// server-sent active effects (MCPostEffects::GetActive, MCPostEffects.h:10-11). post_effects sorts after local_difficulty.
	if (EntryOn(TEXT("post_effects"))) // DebugScreenEntries.java:101
	{
		const TArray<FString>& PPE = MCPostEffects::GetActive();
		if (!PPE.IsEmpty())
		{
			FMCVal V;
			V.White(FString::Join(PPE, TEXT(", "))); // the ids joined ", " (:23)
			Misc.Facts.Add(MCFact(TEXT("Post Effects"), V.S));
		}
	}
	// MISC "Sounds" (DebugEntrySoundMood.java:16-19): player != null gate; SoundManager.fillChannelDebug -> Library.
	// getChannelDebugString (Library.java:216-225) is "%d/%d static + %d/%d streaming"; P's FMCSoundEngine::Status
	// carries the same four numbers, parsed back out. "Mood" (:19) = getCurrentMood in percent.
	// "Sound Cache" (DebugEntrySoundCache.java:23-32) counts the SoundBufferLibrary cache (SoundBufferLibrary.java:60-84);
	// ours is the sound engine's cache of decoded files. sound_mood sorts after post_effects and before tps.
	if (EntryOn(TEXT("sound_cache"))) // DebugEntrySoundCache.java
	{
		int32 Count = 0; int64 Bytes = 0; MCSoundEngine_CacheStats(Count, Bytes); FMCVal V; V.White(FString::FromInt(Count)); V.Plain(TEXT(" buffers, ")); V.White(FString::Printf(TEXT("%lld"), (Bytes + 1048575) / 1048576)); V.Plain(TEXT(" MiB")); Misc.Facts.Add(MCFact(TEXT("Sound Cache"), V.S));
	}
	if (In.bHasCameraEntity && EntryOn(TEXT("sound_mood"))) // DebugScreenEntries.java:99
	{
		int32 SDSU = 0, SDSM = 0, SDST = 0, SDSS = 0;
		const FString SStat = FMCSoundEngine::Get().Status(); // Status() returns FString; sscanf needs a narrow char buffer
		if (sscanf_s(TCHAR_TO_ANSI(*SStat), "Sounds: %d/%d + %d/%d", &SDSU, &SDSM, &SDST, &SDSS) == 4)
		{
			FMCVal V;
			V.White(FString::Printf(TEXT("%d"), SDSU)); // value(usedStatic)
			V.Plain(TEXT("/"));
			V.White(FString::Printf(TEXT("%d"), SDSM)); // text("/").value(maxStatic)
			V.Plain(TEXT(" static + "));
			V.White(FString::Printf(TEXT("%d"), SDST));
			V.Plain(TEXT("/"));
			V.White(FString::Printf(TEXT("%d"), SDSS));
			V.Plain(TEXT(" streaming"));
			Misc.Facts.Add(MCFact(TEXT("Sounds"), V.S));
		}
		FMCVal Md; Md.White(FString::Printf(TEXT("%.2f"), MCSoundLoops::Mood() * 100.0f)); Md.Plain(TEXT("%")); Misc.Facts.Add(MCFact(TEXT("Mood"), Md.S));
	}


	// MISC group (DebugEntryTps.java:20-60), only when connected and level != null
	if (In.bConnected && In.bHasLevel && EntryOn(TEXT("tps"))) // DebugScreenEntries.java:72, DebugEntryTps.java:66-68 (always allowed)
	{
		FString RunStatus = In.bStepping ? TEXT("frozen - stepping") : (In.bFrozen ? TEXT("frozen") : TEXT("")); // DebugEntryTps.java:33-40
		FMCVal V;
		if (In.bIntegratedServer) // Server fact, integrated branch (DebugEntryTps.java:42-50)
		{
			if (In.bSprinting) RunStatus = TEXT("sprinting"); // ServerTickRateManager.isSprinting()
			V.White(TEXT("Integrated"));
			V.Plain(TEXT(" @ "));
			V.White(FString::Printf(TEXT("%.1f"), (double)In.SmoothedTickTimeMs)); // server.getCurrentSmoothedTickTime()
			V.Plain(TEXT("/"));
			V.White(In.bSprinting ? TEXT("-") : FString::Printf(TEXT("%.1f"), (double)In.MillisPerTick)); // tpsTarget
			V.Plain(TEXT(" ms"));
		}
		else // Server fact, multiplayer branch: quoted serverBrand (DebugEntryTps.java:51-53)
		{
			V.Plain(TEXT("\""));
			V.White(In.ServerBrand);
			V.Plain(TEXT("\""));
		}
		if (!RunStatus.IsEmpty()) // runStatus suffix (DebugEntryTps.java:55-57)
		{
			V.Plain(TEXT(" ("));
			V.White(RunStatus);
			V.Plain(TEXT(")"));
		}
		Misc.Facts.Add(MCFact(TEXT("Server"), V.S));
		V.S.Empty(); // Packets fact (DebugEntryTps.java:57-60)
		V.White(FString::Printf(TEXT("%.0f"), (double)In.AvgSentPackets));
		V.Plain(TEXT(" tx, "));
		V.White(FString::Printf(TEXT("%.0f"), (double)In.AvgReceivedPackets));
		V.Plain(TEXT(" rx"));
		Misc.Facts.Add(MCFact(TEXT("Packets"), V.S));
	}

	// LOOKING_AT_BLOCK state variant (DebugEntryLookingAt.java:59-76,102-119): pick(20.0, 0.0F, false) (:65), facts only on a
	// Type.BLOCK hit (:38-41); Coordinates + Type (:104-105), then one fact per state property (:109-119)
	if (In.bHasCameraEntity && In.bHasLevel && EntryOn(TEXT("looking_at_block_state"))) // DebugScreenEntries.java:76
	{
		const UMCConnection* BC = MCSound_Connection();
		FVector BEye, BDir;
		MCPDAtEyeDir(In, BEye, BDir);
		FMCBlockHit BH;
		if (BC && MCRaycastBlocks(*BC, BEye, BDir, 20.0F, BH) && BH.bHit) // RANGE = 20 (:24)
		{
			FMCVal V;
			V.White(FString::Printf(TEXT("%d"), BH.PosX)); // Coordinates: value(x).text(", ").value(y).text(", ").value(z) (:104)
			V.Plain(TEXT(", "));
			V.White(FString::Printf(TEXT("%d"), BH.PosY));
			V.Plain(TEXT(", "));
			V.White(FString::Printf(TEXT("%d"), BH.PosZ));
			LookBlock.Facts.Add(MCFact(TEXT("Coordinates"), V.S));
			const FMCBlockState* BS = GMCBlockRegistry.GetState(BC->GetBlockStateAt(BH.PosX, BH.PosY, BH.PosZ)); // level.getBlockState(pos) (:69)
			if (BS)
			{
				V.S.Empty();
				V.White(TEXT("minecraft:") + BS->Name); // Type: typeHolder().getRegisteredName() (:105); the registry strips the namespace (MCBlockRegistry.h:71)
				LookBlock.Facts.Add(MCFact(TEXT("Type"), V.S));
				TArray<FString> BKeys; // addStateProperties (:109-119): Java walks the property definition order, P's Props is an unordered TMap so keys sort (MCDebugKeys.cpp:170-180 precedent)
				BS->Props.GetKeys(BKeys);
				BKeys.Sort();
				for (const FString& BKey : BKeys)
				{
					const FString* BProp = BS->Props.Find(BKey); // bool properties are stored as "true"/"false" strings (MCBlockRegistry.cpp:90-94)
					V.S.Empty();
					if (BProp && *BProp == TEXT("true")) V.Colored(TEXT("true"), 0x00FF00);       // Boolean.TRUE literal, colour -16711936 (:112)
					else if (BProp && *BProp == TEXT("false")) V.Colored(TEXT("false"), 0xFF0000); // Boolean.FALSE literal, colour -65536 (:114)
					else if (BProp) V.White(*BProp);                                              // value(entry.valueName()) (:116)
					LookBlock.Facts.Add(MCFact(*BKey, V.S));                                       // entry.property().getName() (:110)
				}
			}
		}
	}
	// LOOKING_AT_BLOCK tags variant (DebugEntryLookingAt.java:78-92,126-129): "#tag" lines, the group joins only with non-empty tags (:43-45)
	if (In.bHasCameraEntity && In.bHasLevel && EntryOn(TEXT("looking_at_block_tags"))) // DebugScreenEntries.java:77
	{
		const UMCConnection* TC = MCSound_Connection();
		FVector TEye, TDir;
		MCPDAtEyeDir(In, TEye, TDir);
		FMCBlockHit TH;
		if (TC && MCRaycastBlocks(*TC, TEye, TDir, 20.0F, TH) && TH.bHit)
		{
			const FMCBlockState* TS = GMCBlockRegistry.GetState(TC->GetBlockStateAt(TH.PosX, TH.PosY, TH.PosZ));
			if (TS)
			{
				const int32 TW = MCPDAtBlockWireId(TEXT("minecraft:") + TS->Name); // synced block registry wire order (MCActions.cpp:515-524)
				if (TW >= 0) for (const FString& TT : MCPDAtTags(TEXT("minecraft:block"), TW)) LookBlock.Lines.Add(TT); // addTagEntries (:55-57)
			}
		}
	}
	// LOOKING_AT_FLUID state variant (DebugEntryLookingAt.java:132-149): pick(20.0, 0.0F, true) (:138), level.getFluidState(pos) (:142)
	if (In.bHasCameraEntity && In.bHasLevel && EntryOn(TEXT("looking_at_fluid_state"))) // DebugScreenEntries.java:78
	{
		const UMCConnection* FC = MCSound_Connection();
		FVector FEye, FDir;
		MCPDAtEyeDir(In, FEye, FDir);
		int32 FX = 0, FY = 0, FZ = 0;
		FMCPhysState FS;
		if (FC && MCPDAtFluidPick(*FC, FEye, FDir, FX, FY, FZ, FS))
		{
			FMCVal V;
			V.White(FString::Printf(TEXT("%d"), FX)); // Coordinates fact (:104)
			V.Plain(TEXT(", "));
			V.White(FString::Printf(TEXT("%d"), FY));
			V.Plain(TEXT(", "));
			V.White(FString::Printf(TEXT("%d"), FZ));
			LookFluid.Facts.Add(MCFact(TEXT("Coordinates"), V.S));
			V.S.Empty();
			V.White(FS.Fluid == 1 ? TEXT("minecraft:water") : TEXT("minecraft:lava")); // Type (:105); P Fluid 0 none/1 water/2 lava (MCPhysics.h:44), Fluids.java registers water then lava (Fluids.java:11-28)
			LookFluid.Facts.Add(MCFact(TEXT("Type"), V.S));
			const bool bSource = FS.Amount == 8 && !FS.Falling; // FlowingFluid: source state is SOURCE=true LEVEL=8 (FlowingFluid.java:60-62), flowing sets LEVEL=amount SOURCE=false (:262-264), isSource (:271-273); AMOUNT_FULL = 8 (FluidState.java:28)
			V.S.Empty(); // addStateProperties (:109-119); the FlowingFluid state definition adds source then level (FlowingFluid.java:54-57)
			V.Colored(bSource ? TEXT("true") : TEXT("false"), bSource ? 0x00FF00 : 0xFF0000); // BooleanProperty "source" (:112,114)
			LookFluid.Facts.Add(MCFact(TEXT("source"), V.S));
			V.S.Empty();
			V.White(FString::Printf(TEXT("%d"), FS.Amount)); // IntegerProperty "level", value(entry.valueName()) (:116)
			LookFluid.Facts.Add(MCFact(TEXT("level"), V.S));
		}
	}
	// LOOKING_AT_FLUID tags variant (DebugEntryLookingAt.java:151-165): minecraft:fluid wire order empty 0, water 1, lava 2 (Fluids.java:11-28)
	if (In.bHasCameraEntity && In.bHasLevel && EntryOn(TEXT("looking_at_fluid_tags"))) // DebugScreenEntries.java:79
	{
		const UMCConnection* GC = MCSound_Connection();
		FVector GEye, GDir;
		MCPDAtEyeDir(In, GEye, GDir);
		int32 GX = 0, GY = 0, GZ = 0;
		FMCPhysState GS;
		if (GC && MCPDAtFluidPick(*GC, GEye, GDir, GX, GY, GZ, GS))
			for (const FString& GT : MCPDAtTags(TEXT("minecraft:fluid"), GS.Fluid == 1 ? 1 : 2)) LookFluid.Lines.Add(GT); // addTagEntries (:55-57,126-129)
	}
	// LOOKING_AT_ENTITY (DebugEntryLookingAtEntity.java:18-26): crosshairPickEntity only, no level gate (:19);
	// Coordinates "%.2f" of the entity position (:23), Type = registered name (:25)
	if (EntryOn(TEXT("looking_at_entity"))) // DebugScreenEntries.java:80
	{
		const UMCConnection* EC = MCSound_Connection();
		const FMCEntityRecord* ER = EC && GMCHud.TargetEid >= 0 ? EC->EntityStore.Find(GMCHud.TargetEid) : nullptr; // crosshairPickEntity, set per tick (MCActions.cpp:1710-1712)
		if (ER)
		{
			FMCVal V;
			V.White(FString::Printf(TEXT("%.2f"), ER->Pos.X));
			V.Plain(TEXT(", "));
			V.White(FString::Printf(TEXT("%.2f"), ER->Pos.Y));
			V.Plain(TEXT(", "));
			V.White(FString::Printf(TEXT("%.2f"), ER->Pos.Z));
			LookEntity.Facts.Add(MCFact(TEXT("Coordinates"), V.S));
			V.S.Empty();
			V.White(ER->TypeName); // typeHolder().getRegisteredName(), resolved from the entity_type wire order (MCEntityStore.h:82)
			LookEntity.Facts.Add(MCFact(TEXT("Type"), V.S));
		}
	}
	// LOOKING_AT_ENTITY tags (DebugEntryLookingAtEntityTags.java:20-28): "#tag" lines, group joins only with non-empty tags (:26-28)
	if (EntryOn(TEXT("looking_at_entity_tags"))) // DebugScreenEntries.java:81
	{
		const UMCConnection* RC = MCSound_Connection();
		const FMCEntityRecord* RR = RC && GMCHud.TargetEid >= 0 ? RC->EntityStore.Find(GMCHud.TargetEid) : nullptr;
		if (RR) for (const FString& RT : MCPDAtTags(TEXT("minecraft:entity_type"), RR->TypeNetId)) LookEntity.Lines.Add(RT); // addTagEntries (DebugEntryLookingAt.java:55-57)
	}

	// HELP group, only while the overlay is visible (DebugScreenOverlay.java:173-192); formatChart/formatKeybind at DebugScreenOverlay.java:329-337
	if (In.bOverlayVisible)
	{
		auto FmtKeybind = [&In](const FString& Key)
		{
			return FString::Printf(TEXT("[%s%s]"), In.KeyModifier.IsEmpty() ? TEXT("") : *(In.KeyModifier + TEXT("+")), *Key);
		};
		auto FmtChart = [&FmtKeybind](const FString& Key, const FString& Name, bool bStatus)
		{
			return FmtKeybind(Key) + TEXT(" ") + Name + TEXT(" ") + (bStatus ? TEXT("visible") : TEXT("hidden"));
		};
		Help.Lines.Add(FString::Printf(TEXT("Debug charts: %s; %s;"),
			*FmtChart(In.KeyProfilerChart, TEXT("Profiler"), GMCChartProfilerOn),
			*FmtChart(In.KeyFpsCharts, In.bHasServer ? TEXT("fps + tps") : TEXT("fps"), GMCChartFpsOn))); // DebugScreenOverlay.java:177-181
		// !isLocalServer() -> "Bandwidth + Ping", local server -> "Ping" (DebugScreenOverlay.java:183)
		// :184 formatChart(..., "Lightmap" :407-409
		// isCurrentlyEnabled(LIGHTMAP_TEXTURE), the same state as the EntryOn gate above (In.bLightmapVisible is never set).
		Help.Lines.Add(FmtChart(In.KeyNetworkCharts, !In.bIsLocalServer ? TEXT("Bandwidth + Ping") : TEXT("Ping"), GMCChartNetworkOn)
			+ TEXT("; ") + FmtChart(In.KeyLightmap, TEXT("Lightmap"), EntryOn(TEXT("lightmap_texture")))); // DebugScreenOverlay.java:182-185
		if (In.bRestrictedFeatures && !In.bReducedDebugInfo) // DebugScreenOverlay.java:187-189
			Help.Lines.Add(FmtKeybind(In.KeyEnvAttributes) + TEXT(" Environment attributes"));
		Help.Lines.Add(TEXT("To edit: press ") + FmtKeybind(In.KeyDebugOptions)); // DebugScreenOverlay.java:191
	}

	{ // The groups in the order they were first touched: the entries run sorted by name (DebugScreenEntryList.java:167), MISC goes last, then HELP (DebugScreenOverlay.java:165-192)
		static const TArray<TArray<const TCHAR*>> By = { { TEXT("biome"), TEXT("player_position"), TEXT("player_section_position"), TEXT("player_speed") }, { TEXT("chunk_render_stats"), TEXT("chunk_section_status") }, { TEXT("heightmap") }, { TEXT("lightmap_texture") }, { TEXT("looking_at_block_state"), TEXT("looking_at_block_tags") }, { TEXT("looking_at_entity"), TEXT("looking_at_entity_tags") },
			{ TEXT("looking_at_fluid_state"), TEXT("looking_at_fluid_tags") }, { TEXT("detailed_memory"), TEXT("memory") }, { TEXT("chunk_source_stats"), TEXT("particle_render_stats"), TEXT("simple_performance_impactors") }, { TEXT("system_specs") }, { TEXT("environment_attribute") }, {}, {}, { TEXT("chunk_generation_stats"), TEXT("chunk_load_status") }, { TEXT("entity_spawn_counts") } };
		TArray<TPair<FString, int32>> Order; for (int32 i = 0; i < Groups.Num(); ++i) { FString First = i == 11 ? TEXT("~1") : i == 12 ? TEXT("~2") : TEXT("~0"); for (const TCHAR* E : By[i]) if (EntryOn(E)) { First = E; break; } Order.Add({ First, i }); }
		Order.StableSort([](const TPair<FString, int32>& A, const TPair<FString, int32>& B) { return A.Key.Compare(B.Key, ESearchCase::CaseSensitive) < 0; }); TArray<FMCDebugGrp> Sorted; for (const TPair<FString, int32>& O : Order) Sorted.Add(MoveTemp(Groups[O.Value])); Groups = MoveTemp(Sorted); // the references above are not used below this line
	}

	// Column layout (DebugScreenOverlay.java:218-270): priority groups first, then the preferred-column pass in map order,
	// then the remaining groups balanced by column height (isFull/scaledScreenHeight omitted: no screen height here).
	// DebugGroupContents.java:39-42: (lines + facts) * 9 + title 9; the lightmap renderer line ("\x06") counts
	// as its 64px height instead (:53-56 fullHeight += customRenderer.height()); the section-status renderer ("\x09")
	// counts height() = (radius * 2 + 1) * 5 - 2 (DebugEntryChunkSectionStatus.java:90-93), radius = render distance.
	auto GroupHeight = [](const FMCDebugGrp& G)
	{
		int32 H = G.Facts.Num() * 9 + (G.Title.IsEmpty() ? 0 : 9);
		const int32 SGR = FMCEnvironment::Get().RenderDistance;
		for (const FString& Ln : G.Lines) H += Ln == TEXT("\x06") ? 64 : (Ln == TEXT("\x09") ? (SGR * 2 + 1) * 5 - 2 : Ln == TEXT("\x0E") ? (GMCServerDebug.Radius * 2 + 1) * 5 - 1 : 9);
		return H;
	};
	int32 LH = 2, RH = 2; // DebugColumn.newFrame sets heightSoFar = MARGIN_TOP = 2 (DebugColumn.java:12,28-33)
	auto AddH = [&](int32 SideIdx, const FMCDebugGrp& G) { if (SideIdx == 0) LH += GroupHeight(G) + 9; else RH += GroupHeight(G) + 9; }; // DebugColumn.java:35-39, group gap 9
	// Empty groups are removed before the column passes (DebugScreenOverlay.java:194); Side[i] = -1 keeps them out.
	TArray<int32> Side;
	Side.Init(-1, Groups.Num());
	auto bEmpty = [](const FMCDebugGrp& G) { return G.Facts.Num() == 0 && G.Lines.Num() == 0; };
	for (int32 i = 0; i < Groups.Num(); ++i) // preferred-column pass (DebugScreenOverlay.java:249-262)
		if (!bEmpty(Groups[i]) && Groups[i].Pref >= 0) { Side[i] = Groups[i].Pref; AddH(Side[i], Groups[i]); }
	for (int32 i = 0; i < Groups.Num(); ++i) // height balancing pass (DebugScreenOverlay.java:264-270)
		if (!bEmpty(Groups[i]) && Side[i] < 0) { Side[i] = LH < RH ? 0 : 1; AddH(Side[i], Groups[i]); }

	if (!LeftPrio.IsEmpty()) // PRIORITY groups are titleless (DebugGroups.java:7-8)
	{
		Left.Add(MCGroupMarker(TEXT(""), -1));
		for (const FString& L : LeftPrio) Left.Add(L);
	}
	if (!RightPrio.IsEmpty())
	{
		Right.Add(MCGroupMarker(TEXT(""), -1));
		for (const FString& L : RightPrio) Right.Add(L);
	}
	for (int32 Pass = 0; Pass < 2; ++Pass) // preferred-column groups first, then the balanced ones, each in map order
		for (int32 i = 0; i < Groups.Num(); ++i)
		{
			if ((Groups[i].Pref >= 0) != (Pass == 0) || Side[i] < 0) continue;
			TArray<FString>& Col = Side[i] == 0 ? Left : Right;
			Col.Add(MCGroupMarker(Groups[i].Title, Groups[i].Accent));
			for (const FString& F : Groups[i].Facts) Col.Add(F);
			for (const FString& Ln : Groups[i].Lines) Col.Add(Ln);
		}
}

// Window.calculateScale (Window.java:628-640): the largest scale <= MaxScale for which the framebuffer still fits 320x240 GUI pixels
static int32 MCPD_CalcScale(int32 FbW, int32 FbH, int32 MaxScale)
{
	int32 S = 1;
	while (S != MaxScale && S < FbW && S < FbH && FbW / (S + 1) >= 320 && FbH / (S + 1) >= 240) ++S;
	return S;
}

void MCDebug_Draw(FMCGuiList& L, int32 GuiW, const TArray<FString>& Left, const TArray<FString>& Right)
{
	// Q392: debugGuiScale scales the whole F3 screen, text and charts (DebugScreenOverlay.java:194-216).
	// standardGuiScale = window.getGuiScale() (:195) = the scale MCGui_Scale chose for this viewport (MCGuiDraw.cpp:880-887).
	// Option (MCOptions.cpp:81-86, Options.java:930-943, default 0): -1 -> standard (:197-198); >0 -> window.calculateScale(value)
	// (:202-203); 0 (auto, the default) -> the largest scale / 2 (:199-201).
	FVector2D DgsWin;
	int32 DgsFbW = 0, DgsFbH = 0, DgsStdGuiH = 0;
	if (GEngine && GEngine->GameViewport) { GEngine->GameViewport->GetViewportSize(DgsWin); const FMCGuiScale DgsS = MCGui_Scale(DgsWin, DgsWin); DgsFbW = DgsS.FbW; DgsFbH = DgsS.FbH; DgsStdGuiH = DgsS.GuiH; }
	const int32 DgsStandard = MCGui_ScaleNow(); // :195
	const int32 DgsOpt = (int32)GMCOptions.Get(TEXT("debugGuiScale")); // :196 options.debugGuiScale().get()
	int32 DgsNew = DgsOpt > 0 ? MCPD_CalcScale(DgsFbW, DgsFbH, DgsOpt) : DgsOpt == 0 ? MCPD_CalcScale(DgsFbW, DgsFbH, 0) / 2 : DgsStandard; // :197-203, auto = half of the largest scale
	int32 DgsW = GuiW, DgsH = DgsStdGuiH; // :214-215 graphics.guiWidth()/guiHeight() when not scaled
	bool bDgsScaled = false;
	if (DgsNew < DgsStandard && DgsNew > 0) // :209
	{
		L.Pivot(0.0, 0.0, (float)DgsNew / (float)DgsStandard, (float)DgsNew / (float)DgsStandard); // :206 pushMatrix + :210 pose().scale
		DgsW = DgsFbW / DgsNew; // :211 window.getWidth() / newScale, Java int division truncates
		DgsH = DgsFbH / DgsNew; // :212 window.getHeight() / newScale
		bDgsScaled = true;
	}
	// One group after parsing: title, accent (-1 none), facts as "Name\x03Value", plain lines.
	struct FMCGrpOut
	{
		FString Title;
		int32 Accent = -1;
		TArray<FString> Facts, Lines;
	};
	auto ParseValue = [](const FString& V) // "\x04...\x05" = white value() run (DebugFacts.java:5), "\x07<text>\x08<RRGGBB>\x05" = coloured run
	// (DebugEntryLookingAt.java:112,114), everything else plain text()
	{
		FMCRichText R;
		FString Cur;
		int32 Mode = 0, Col = 0xFFFFFF, HexN = 0; // 0 plain, 1 white text, 2 coloured text, 3 collecting hex digits, 4 after hex, waiting for \x05
		TCHAR Hex[6];
		auto Flush = [&R, &Cur](int32 Color) // Color < 0 = plain run
		{
			if (Cur.IsEmpty()) return;
			FMCTextRun T; T.Text = Cur;
			if (Color >= 0) { T.bHasColor = true; T.Color = Color; }
			R.Add(MoveTemp(T));
			Cur.Empty();
		};
		for (int32 i = 0; i < V.Len(); ++i)
		{
			const TCHAR C = V[i];
			if (Mode == 3) // six hex digits after \x08
			{
				Hex[HexN++] = C;
				if (HexN == 6)
				{
					int32 Parsed = 0;
					for (int32 h = 0; h < 6; ++h) { const TCHAR C2 = Hex[h]; Parsed = (Parsed << 4) | ((C2 >= TEXT('0') && C2 <= TEXT('9') ? C2 - TEXT('0') : ((C2 | 32) - TEXT('a') + 10)) & 15); }
					Col = Parsed; Mode = 4;
				}
				continue;
			}
			if (Mode == 4) { if (C == TEXT('\x05')) { Flush(Col); Mode = 0; } continue; } // the run ends at \x05
			if (C == TEXT('\x04') && Mode == 0) { Flush(-1); Mode = 1; }
			else if (C == TEXT('\x07') && Mode == 0) { Flush(-1); Mode = 2; }
			else if (C == TEXT('\x05') && Mode == 1) { Flush(0xFFFFFF); Mode = 0; }
			else if (C == TEXT('\x08') && Mode == 2) { Mode = 3; HexN = 0; }
			else if (C == TEXT('\x05') && Mode == 2) { Flush(Col); Mode = 0; }
			else Cur.AppendChar(C);
		}
		Flush(Mode == 1 ? 0xFFFFFF : (Mode == 2 ? Col : -1)); // trailing unterminated run
		return R;
	};
	auto Parse = [](const TArray<FString>& Col, TArray<FMCGrpOut>& Out)
	{
		Out.Reset();
		for (const FString& S : Col)
		{
			if (S.StartsWith(TEXT("\x01")))
			{
				FMCGrpOut G;
				FString Rest = S.Mid(1);
				int32 Sep = Rest.Find(TEXT("\x02"));
				G.Title = Sep >= 0 ? Rest.Left(Sep) : Rest;
				G.Accent = Sep >= 0 ? FCString::Atoi(*Rest.Mid(Sep + 1)) : -1;
				Out.Add(MoveTemp(G));
			}
			else if (S.StartsWith(TEXT("\x02")) && Out.Num() > 0) Out.Last().Facts.Add(S.Mid(1));
			else if (Out.Num() > 0) Out.Last().Lines.Add(S);
		}
	};
	auto DrawSide = [&](const TArray<FString>& Col, bool bLeftSide)
	{
		TArray<FMCGrpOut> Groups;
		Parse(Col, Groups);
		int32 Top = 2; // DebugColumn.MARGIN_TOP (DebugColumn.java:12)
		for (const FMCGrpOut& G : Groups)
		{
			// Widths (DebugGroupContents.java:36-52): widest line, title + 3, and each fact name + 5 + value
			int32 TitleW = 0, FullW = 0, FactNameW = 0;
			TArray<FMCRichText> Values;
			if (!G.Title.IsEmpty())
			{
				TitleW = L.WidthOf(MCPlainText(G.Title));
				FullW = FMath::Max(FullW, TitleW + 3);
			}
			const int32 DSGR = FMCEnvironment::Get().RenderDistance;
			for (const FString& Ln : G.Lines)
			{
				if (Ln == TEXT("\x06")) FullW = FMath::Max(FullW, 64); // lightmap renderer width (DebugEntryLightmapTexture.java:44-47), DebugGroupContents.java:53-54
				else if (Ln == TEXT("\x0E")) FullW = FMath::Max(FullW, (GMCServerDebug.Radius * 2 + 1) * 5 - 1);
				else if (Ln == TEXT("\x09")) FullW = FMath::Max(FullW, (DSGR * 2 + 1) * 5 - 2); // section-status width() = height() (DebugEntryChunkSectionStatus.java:96-98)
				else if (Ln.StartsWith(TEXT("\x0B"))) { const int32 Sw = Ln.Find(TEXT("\x0C")); FullW = FMath::Max(FullW, L.WidthOf(ParseValue(Sw >= 0 ? Ln.Mid(1, Sw - 1) : Ln.Mid(1))) + (Sw >= 0 ? 11 : 0)); } // DebugLineWithColorSwatchRenderer.width
				else FullW = FMath::Max(FullW, L.WidthOf(MCPlainText(Ln)));
			}
			for (const FString& F : G.Facts)
			{
				int32 Sep = F.Find(TEXT("\x03"));
				FString Name = Sep >= 0 ? F.Left(Sep) : F;
				FactNameW = FMath::Max(FactNameW, L.WidthOf(MCPlainText(Name)));
				Values.Add(ParseValue(Sep >= 0 ? F.Mid(Sep + 1) : F));
			}
			for (int32 i = 0; i < Values.Num(); ++i) FullW = FMath::Max(FullW, FactNameW + 5 + L.WidthOf(Values[i])); // DebugGroupContents.java:45-50
			int32 FullH = G.Facts.Num() * 9 + (TitleW > 0 ? 9 : 0); // DebugGroupContents.java:39-42
			for (const FString& Ln : G.Lines) FullH += Ln == TEXT("\x06") ? 64 : (Ln == TEXT("\x09") ? (DSGR * 2 + 1) * 5 - 2 : Ln == TEXT("\x0E") ? (GMCServerDebug.Radius * 2 + 1) * 5 - 1 : 9); // renderer lines count as their height (:53-56)
			int32 LeftX = bLeftSide ? 3 : DgsW - 3 - FullW; // DebugGroupContents.java:58, DgsW = scaledScreenWidth (DebugScreenOverlay.java:211/:214)
			int32 Y = Top;
			if (TitleW > 0)
			{
				L.Fill(LeftX - 1, Y - 1, LeftX + FullW + 1, Y + 9 - 1, -1875890128); // title backdrop 0x90303030 (DebugGroupContents.java:61)
				L.String(MCPlainText(G.Title), LeftX + 3, Y, -1, false); // title text white, no shadow (DebugGroupContents.java:62)
				Y += 9;
			}
			L.Fill(LeftX - 1, Y - 1, LeftX + FullW + 1, Top + FullH + 1, -1873784752); // grey group backdrop 0x90505050 (DebugGroupContents.java:66)
			for (int32 i = 0; i < G.Facts.Num(); ++i)
			{
				int32 Sep = G.Facts[i].Find(TEXT("\x03"));
				FString Name = Sep >= 0 ? G.Facts[i].Left(Sep) : G.Facts[i];
				// Fact name with colon, right-aligned so it ends at factNameWidth, colour 0xFFE0E0E0 (DebugGroupContents.java:69-70)
				L.String(MCPlainText(Name + TEXT(":")), LeftX + (FactNameW - L.WidthOf(MCPlainText(Name))), Y, -2039584, false);
				// Fact value at factNameWidth + 5, base 0xFFD0D0D0 with white value() runs (DebugGroupContents.java:71, DebugFacts.java:5)
				L.String(Values[i], LeftX + FactNameW + 5, Y, -3092272, false);
				Y += 9;
			}
			if (!G.Facts.IsEmpty() && !G.Lines.IsEmpty()) Y += 2; // gap between facts and lines (DebugGroupContents.java:75-77)
			for (const FString& Ln : G.Lines)
			{
				if (Ln == TEXT("\x06")) // lightmap renderer (DebugEntryLightmapTexture.java:33-48): extract at (left, top), then y += height (DebugGroupContents.java:87-90)
				{
					// blit u 0.0 -> 1.0, v 1.0 -> 0.0 (DebugEntryLightmapTexture.java:36): the GUI top row is the texture's
					// last row. The P bake stores sky light in the row index (MCEnvTexture.cpp:34 GTexels[S*W+B]), so GUI
					// row r shows sky 15 - r; the column is the block light. NEAREST clamp-to-edge, 4x4 px per texel.
					const FMCEnvironment& LmEnv = FMCEnvironment::Get();
					const float LmNV = LmEnv.NightVisionScale(); // MCEnvTexture.cpp:33
					for (int32 LmTy = 0; LmTy < 16; ++LmTy) for (int32 LmTx = 0; LmTx < 16; ++LmTx)
					{
						const FVector3f LmC = LmEnv.Lightmap(LmTx, 15 - LmTy, LmNV); // core/lightmap.fsh, bytes / 255 (MCEnvironment.h:47-48)
						const int32 LmR = FMath::Clamp((int32)(FMath::Max(0.0f, LmC.X) * 255.0f), 0, 255);
						const int32 LmG = FMath::Clamp((int32)(FMath::Max(0.0f, LmC.Y) * 255.0f), 0, 255);
						const int32 LmB = FMath::Clamp((int32)(FMath::Max(0.0f, LmC.Z) * 255.0f), 0, 255);
						L.Fill(LeftX + LmTx * 4, Y + LmTy * 4, LeftX + LmTx * 4 + 4, Y + LmTy * 4 + 4, (int32)(0xFF000000u | (LmR << 16) | (LmG << 8) | LmB)); // ARGB opaque
					}
					Y += 64; // renderer height (DebugEntryLightmapTexture.java:40-42)
				}
				else if (Ln == TEXT("\x0E")) // DebugEntryChunkLoadStatus.Renderer: extractChunksForRendering(size 3, margin 2, the own chunk marked red)
				{
					const int32 R = GMCServerDebug.Radius, Dia = R * 2 + 1, Size = Dia * 5 - 1, Cx = LeftX + Size / 2, Cy = Y + Size / 2, X0 = Cx - (Dia * 5 - 2) / 2, Y0 = Cy - (Dia * 5 - 2) / 2; L.Fill(Cx - 3, Cy - 3, Cx + 3, Cy + 3, (int32)0xFFFF0000u);
					for (int32 x = 0; x < Dia; ++x) for (int32 z = 0; z < Dia; ++z) if (GMCServerDebug.Status.IsValidIndex(x * Dia + z)) L.Fill(X0 + x * 5, Y0 + z * 5, X0 + x * 5 + 3, Y0 + z * 5 + 3, (int32)FMCServerDebug::StatusColor(GMCServerDebug.Status[x * Dia + z]));
					Y += Size;
				}
				else if (Ln == TEXT("\x09")) // chunk-section status grid (DebugEntryChunkSectionStatus.java:33-58): 3x3 px cells with 2 px margin (:17-18), then y += height (:90-93)
				{
					// The colour of a column: UMCWorldManager::SectionStatusColor; a white border marks the columns with a visible section (:51-53). Center = the player's chunk, radius =
					// the render distance in chunks (ViewArea sections radius, :39).
					UMCWorldManager* SGWM = MCPD_WorldManager();
					const int32 SGCX = FMath::FloorToInt32(GMCPlayer.Pos.X) >> 4, SGCZ = FMath::FloorToInt32(GMCPlayer.Pos.Z) >> 4; // the player's chunk, same source as the In.FeetX/Z the lines were built from
					TSet<FIntPoint> SGSeen; APlayerController* SGPC = GEngine && GEngine->GameViewport ? GEngine->GetFirstLocalPlayerController(GEngine->GameViewport->GetWorld()) : nullptr;
					if (const UMCConnection* SGC = MCSound_Connection(); SGC && SGWM && SGPC && SGPC->PlayerCameraManager)
					{
						const FVector SGP = SGPC->PlayerCameraManager->GetCameraLocation() / 100.0; const FMCViewPlanes SGV = MCDebug_ViewPlanes(SGPC, FVector(SGP.X, SGP.Z, SGP.Y)); MCSectionGraph::Update(*SGC, *SGWM, SGV); MCSectionGraph::Columns(SGV, SGSeen);
					}
					TSet<int64> SGWait; int32 SGFree = 0; GMCMeshJobPoolScheduled(SGWait, SGFree);
					for (int32 SGZ = -DSGR; SGZ <= DSGR; ++SGZ) for (int32 SGX = -DSGR; SGX <= DSGR; ++SGX)
					{
						const uint32 SGCol = SGWM ? SGWM->SectionStatusColor(UMCWorldManager::ChunkKey(SGCX + SGX, SGCZ + SGZ), SGWait) : 0xFFFF0000u;
						const int32 SGX0 = LeftX + (DSGR + SGX) * 5, SGY0 = Y + (DSGR + SGZ) * 5; // x0/y0 (:49-50)
						if (SGSeen.Contains(FIntPoint(SGCX + SGX, SGCZ + SGZ))) L.Fill(SGX0 - 1, SGY0 - 1, SGX0 + 4, SGY0 + 4, -1);
						L.Fill(SGX0, SGY0, SGX0 + 3, SGY0 + 3, (int32)SGCol); // fill(x0, y0, x0+3, y0+3, color) (:55)
					}
					Y += (DSGR * 2 + 1) * 5 - 2; // height() (:90-93)
				}
				else if (Ln.StartsWith(TEXT("\x0B")))
				{
					const int32 Sw = Ln.Find(TEXT("\x0C")); const FMCRichText T = ParseValue(Sw >= 0 ? Ln.Mid(1, Sw - 1) : Ln.Mid(1)); L.String(T, LeftX, Y, -2039584, false);
					if (Sw >= 0) { const int32 X = LeftX + L.WidthOf(T) + 3; L.Fill(X, Y, X + 8, Y + 8, -16777216); L.Fill(X + 1, Y + 1, X + 7, Y + 7, (int32)FParse::HexNumber(*Ln.Mid(Sw + 1))); }
					Y += 9;
				}
				else
				{
					if (!Ln.IsEmpty()) L.String(MCPlainText(Ln), LeftX, Y, -2039584, false); // line 0xFFE0E0E0, no shadow (DebugGroupContents.java:80-82)
					Y += 9;
				}
			}
			if (G.Accent >= 0) // accent strip, ARGB.opaque (DebugGroupContents.java:91-98)
			{
				int32 A = G.Accent | 0xFF000000;
				if (bLeftSide) L.Fill(0, Top - 1, 1, Top + FullH + 1, A);
				else L.Fill(DgsW - 1, Top - 1, DgsW, Top + FullH + 1, A);
			}
			Top += FullH + 9; // DebugColumn.add: heightSoFar += rect height + 9 (DebugColumn.java:35-39)
		}
	};
	DrawSide(Left, true);
	DrawSide(Right, false);
	// Bottom charts (DebugScreenOverlay.java:272-294): bottom = scaledScreenHeight (:276 etc.), maxWidth = scaledScreenWidth / 2 (:286).
	// DgsW/DgsH above carry the debugGuiScale-scaled dimensions, or the standard guiWidth/guiHeight when the option leaves the scale alone
	MCDChart_Draw(L, DgsW, DgsH);
	if (bDgsScaled) L.Restore(); // end of the debugGuiScale pose (DebugScreenOverlay.java:206 pushMatrix)
}
