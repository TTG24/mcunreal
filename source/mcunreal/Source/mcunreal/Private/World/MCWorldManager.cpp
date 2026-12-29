#include "MCWorldManager.h"
#include "World/MCBlockFx.h"
#include "MCMem.h"
#include "Render/MCLookLamps.h"
#include "MCUnreal.h"
#include "Render/MCChunkActor.h"
#include "World/MCEnvironment.h"
#include "World/MCBlockRegistry.h"
#include "ProceduralMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/World.h"
#include "Engine/Engine.h" // VIS2 JOB A: GEngine for the mc.lightat console command
#include "GameFramework/PlayerController.h"
#include "GameFramework/Pawn.h"
#include "Engine/GameViewportClient.h"
#include "Misc/FileHelper.h"
#include "Player/MCUnrealPlayerController.h"
#include "Engine/LocalPlayer.h"
#include "Camera/PlayerCameraManager.h"
#include "UnrealClient.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInterface.h"
#include "RHI.h"
#include "SceneView.h"
#include "ShowFlags.h"
#include "EngineUtils.h"
#include "Engine/PostProcessVolume.h"
#include "UnrealEngine.h"
#include "EngineModule.h"
#include "CanvasTypes.h"
#include "LegacyScreenPercentageDriver.h"
#include "Framework/Application/SlateApplication.h"
#include "GenericPlatform/GenericApplication.h"
#include "Engine/TextureRenderTarget2D.h"
#include "TextureResource.h"
#include "Engine/DirectionalLight.h"
#include "Materials/Material.h"
#include "MaterialDomain.h"
#include "Engine/GameInstance.h"
#include "RendererInterface.h"
#include "Materials/MaterialExpressionVectorParameter.h"
#include "Materials/MaterialExpressionComponentMask.h"
#include "Engine/SkyLight.h"
#include "Components/SkyLightComponent.h"
#include "Engine/Light.h"
#include "Misc/EmbeddedCommunication.h"
#include "ImageUtils.h"
#include "Render/MCTextureUtil.h"
#include "Engine/ExponentialHeightFog.h"
#include "Entity/MCEntityStore.h"
#include "Net/MCConnection.h"
#include "Render/MCLook.h"
#include "Render/MCOutline.h"
#include "MCLit.h"
#include "MCTerrainGpu.h"
#include "Net/MCOwnServer.h"
#include "Gui/MCHud.h" // GMCHud.Titles: one line when the graphics memory is full
#include "Render/MCAtlasLayout.h"
#include "Sound/MCSoundLoops.h" // MCSound_Connection
#include "Player/MCOptions.h"
#include "Render/MCSkyRenderer.h" // SKY

// Run 16: FViewport::Draw heartbeat. Draw broadcasts OnViewportRendered at the end of every frame
// (UnrealClient.cpp:1873); counting broadcasts proves whether Draw runs at all and which viewport
// it draws into.
static int32 GViewportDrawHeartbeat = 0;
static FViewport* GViewportDrawLastVP = nullptr;

static TAutoConsoleVariable<int32> MCDbgP2CVar(TEXT("mc.dbg.p2"), 0,
	TEXT("P2 debug harness: 1 = spot-tour teleports + P2 HUD TEST text + auto screenshots + HUD sentinel."));

// Run 23 probe materials (runtime-built, editor-only shader compile like MCChunkActor's):
// shot A uses the OPAQUE constant-orange one (does the chunk primitive draw at all in the
// offscreen view?), shot B the MASKED constant-mask=1 orange one (is BLEND_Masked itself
// killing every pixel?), shot C keeps MC_SolidMat (atlas tex x vertex color) but re-uploads
// all vertex colors white (isolates GPU atlas RGB+alpha from the baked vertex colors).
static UMaterial* GProbeMatOpaque = nullptr;
static UMaterial* GProbeMatMasked = nullptr;
static UMaterial* MakeProbeMaterial(bool bMasked)
{
#if WITH_EDITOR
	UMaterial*& Cache = bMasked ? GProbeMatMasked : GProbeMatOpaque;
	if (Cache)
	{
		return Cache;
	}
	UMaterial* Mat = NewObject<UMaterial>(GetTransientPackage(),
		bMasked ? FName(TEXT("MC_ProbeMasked")) : FName(TEXT("MC_ProbeOpaque")));
	Mat->MaterialDomain = MD_Surface;
	Mat->SetShadingModel(MSM_Unlit);
	Mat->TwoSided = true;
	Mat->BlendMode = bMasked ? BLEND_Masked : BLEND_Opaque;
	Mat->OpacityMaskClipValue = 0.5f;
	UMaterialExpressionVectorParameter* Col = NewObject<UMaterialExpressionVectorParameter>(Mat);
	Col->ParameterName = TEXT("ProbeCol");
	Col->DefaultValue = FLinearColor(1.0f, 0.45f, 0.08f, 1.0f);
	UMaterialEditorOnlyData* EO = Mat->GetEditorOnlyData();
	EO->ExpressionCollection.AddExpression(Col);
	if (FExpressionInput* Base = Mat->GetExpressionInputForProperty(MP_BaseColor))
	{
		Base->Expression = Col;
		Base->OutputIndex = 0;
	}
	if (bMasked)
	{
		UMaterialExpressionComponentMask* M1 = NewObject<UMaterialExpressionComponentMask>(Mat);
		M1->Input.Expression = Col;
		M1->Input.OutputIndex = 0;
		M1->R = 1; M1->G = 0; M1->B = 0; M1->A = 0;
		EO->ExpressionCollection.AddExpression(M1);
		if (FExpressionInput* Op = Mat->GetExpressionInputForProperty(MP_OpacityMask))
		{
			Op->Expression = M1;
			Op->OutputIndex = 0;
		}
	}
	Mat->PreEditChange(nullptr);
	FPropertyChangedEvent Ev(nullptr);
	Mat->PostEditChangeProperty(Ev);
	Cache = Mat;
	UE_LOG(LogMCUnreal, Log, TEXT("P2 diag: probe material %s built (unlit, %s)"),
		*Mat->GetName(), bMasked ? TEXT("masked, mask=1") : TEXT("opaque"));
	return Mat;
#else
	return nullptr;
#endif
}

uint32 UMCWorldManager::GetStateId(int32 X, int32 Y, int32 Z) const
{
	const int32 CX = X >> 4;
	const int32 CZ = Z >> 4;
	const FMCChunk* Chunk = Chunks.Find(ChunkKey(CX, CZ));
	if (!Chunk) return 0;
	return Chunk->GetBlockStateId(X - CX * 16, Y, Z - CZ * 16);
}

uint8 UMCWorldManager::GetSkyLight(int32 X, int32 Y, int32 Z) const
{
	const int32 CX = X >> 4;
	const int32 CZ = Z >> 4;
	const FMCChunk* Chunk = Chunks.Find(ChunkKey(CX, CZ));
	if (!Chunk) return 15;
	return Chunk->GetSkyLight(X - CX * 16, Y, Z - CZ * 16);
}

uint8 UMCWorldManager::GetBlockLight(int32 X, int32 Y, int32 Z) const
{
	const int32 CX = X >> 4;
	const int32 CZ = Z >> 4;
	const FMCChunk* Chunk = Chunks.Find(ChunkKey(CX, CZ));
	if (!Chunk) return 0;
	return Chunk->GetBlockLight(X - CX * 16, Y, Z - CZ * 16);
}

int32 UMCWorldManager::GetBiomeId(int32 X, int32 Y, int32 Z) const { const FMCChunk* C = Chunks.Find(ChunkKey(X >> 4, Z >> 4)); return C ? C->GetBiomeId(X & 15, Y, Z & 15) : -1; }

bool UMCWorldManager::ShouldSyncRemesh(int64 Key, bool bPlayerChanged) const
{
	const int32 Mode = (int32)GMCOptions.Get(TEXT("prioritizeChunkUpdates"));
	if (Mode == 1) return bPlayerChanged;
	if (Mode != 2) return false;          // NONE (0): async, today's behavior
	if (bPlayerChanged) return true;
	FVector Cam = FVector::ZeroVector;
	if (const UWorld* CamWorld = GetWorld())
	{
		const APlayerController* CamPC = CamWorld->GetFirstPlayerController();
		if (CamPC && CamPC->PlayerCameraManager) Cam = CamPC->PlayerCameraManager->GetCameraLocation();
	}
	const double DCX = (double)(Key >> 32) * 16.0 + 8.0 - Cam.X / 100.0;
	const double DCZ = (double)(int32)(Key & 0xFFFFFFFF) * 16.0 + 8.0 - Cam.Y / 100.0;
	return DCX * DCX + DCZ * DCZ < 768.0;
}

void UMCWorldManager::EnqueueRemesh(int64 Key)
{
	if (GMCMeshPoolEnabled())
	{
		PlayerChangedRemesh.Remove(Key);
		EnqueueMeshJob(Key);
		return;
	}
	if (PendingRemesh.Contains(Key)) return;
	PendingRemesh.Add(Key);
	RemeshQueue.Add(Key);
}

void UMCWorldManager::EnqueueMeshJob(int64 Key)
{
	const FMCChunk* Target = Chunks.Find(Key);
	if (!Target) return; // not stored (ForgetChunk raced this enqueue)
	const int32 CX = (int32)(Key >> 32);
	const int32 CZ = (int32)(Key & 0xFFFFFFFF);
	// Copy-on-write snapshot: the 3x3 neighborhood is copied into immutable shared chunks the
	// worker reads without touching the live map. The chunk was already mutated this call (the
	// version bump happened before this enqueue), so the copies carry post-mutation data.
	TArray<TSharedPtr<const FMCChunk>> Neighbors;
	Neighbors.SetNum(9);
	for (int32 dZ = -1; dZ <= 1; ++dZ)
	{
		for (int32 dX = -1; dX <= 1; ++dX)
		{
			const int64 NKey = ChunkKey(CX + dX, CZ + dZ); TSharedPtr<const FMCChunk>* Made = FlushCopies.Find(NKey);
			if (Made && !Made->IsValid()) Made = nullptr; if (Made) Neighbors[(dZ + 1) * 3 + (dX + 1)] = *Made; // nothing changes during one flush: its jobs share the copies (each job made nine of its own until 2026-12-26)
			else if (const FMCChunk* N = Chunks.Find(NKey))
			{
				TSharedPtr<const FMCChunk> Copy = MakeShared<const FMCChunk>(*N); FlushCopies.Add(NKey, Copy);
				Neighbors[(dZ + 1) * 3 + (dX + 1)] = Copy;
			}
		}
	}
	GMCMeshJobPoolEnqueue(Key, CX, CZ, ChunkVersions.FindRef(Key), Neighbors.GetData(), false);
}

static FString GMCGpuShort; // what the F3 line adds while the distance is shortened
static TAutoConsoleVariable<int32> CVarVramLimit(TEXT("mc.render.vramlimit"), 0, TEXT("Test: a graphics memory limit in MB instead of the option vramLimit (percent of the card)"));
int64 MCGraphicsMemoryLimit() // the share of the card the player allows, never more than Windows grants us now; 0 = not known
{
	if (const int32 Mb = CVarVramLimit.GetValueOnGameThread(); Mb > 0) return (int64)Mb * 1048576; const FMCVideoMemory M = MCVideoMemory(); if (M.Total <= 0) return 0;
	const int64 Share = (int64)(M.Total * FMath::Clamp(GMCOptions.Get(TEXT("vramLimit")), 50.0, 95.0) / 100.0); return M.Budget > 0 ? FMath::Min(Share, M.Budget) : Share;
}
FString MCGraphicsMemoryLine() { const int64 L = MCGraphicsMemoryLimit(); return L > 0 ? FString::Printf(TEXT("Graphics memory: %.1f / %.1f GB%s"), MCVideoMemory().Used / 1073741824.0, L / 1073741824.0, *GMCGpuShort) : FString(); }

int32 UMCWorldManager::WantedRadius() const
{
	return FMath::Max(NearRadius(), MCFarDistance());
}
float UMCWorldManager::LandReady(int32 R) const
{
	R = FMath::Clamp(FMath::Min(R, NearRadius() - 1), 1, 32); int32 All = 0, Got = 0; for (int32 Z = -R; Z <= R; ++Z) for (int32 X = -R; X <= R; ++X) if (X * X + Z * Z <= R * R) { ++All; const int64 K = ChunkKey(PlayerChunkX + X, PlayerChunkZ + Z); Got += Shown.Contains(K) || FarDone.Contains(K); } return All ? (float)Got / All : 1.0f;
}
void UMCWorldManager::MeshMissing() // the columns inside the drawn distance that were left out because of the memory limit
{
	const int32 R = FMath::Min(GpuRadius, NearRadius()) + 1; const double Now = FPlatformTime::Seconds(); int32 Found = 0;
	for (int32 Z = -R; Z <= R; ++Z) for (int32 X = -R; X <= R; ++X)
	{
		const int64 Key = ChunkKey(PlayerChunkX + X, PlayerChunkZ + Z); if (Shown.Contains(Key) || !Chunks.Contains(Key) || DirtyChunks.Contains(Key) || !HasAllNeighbors(PlayerChunkX + X, PlayerChunkZ + Z)) continue;
		if (const double* At = LastMeshAt.Find(Key); At && Now - *At < 3.0) continue; // on its way
		DirtyChunks.Add(Key); ++Found;
	}
	if (Found) { Healed += Found; UE_LOG(LogMCUnreal, Log, TEXT("HOLES: %d chunks inside the distance had no mesh and are made now (%d so far)"), Found, Healed); }
}
// Near the limit the farthest ring goes, one at a time, until everything that is left has room; it comes back when there is room for it and a half. Near chunks always stay.
void UMCWorldManager::TickGraphicsMemory()
{
	const double Now = FPlatformTime::Seconds(); if (Now < GpuNext) return; GpuNext = Now + 0.1; const int64 Limit = MCGraphicsMemoryLimit(), Pool = UMCTerrainGpuComponent::PoolBytes(); if (Limit <= 0) return;
	FMCGpuStats S = GpuTerrain->Stats(); const FMCGpuStats Wet = GpuGlass.IsValid() ? GpuGlass->Stats() : FMCGpuStats(); const int64 Other = FMath::Max<int64>(0, MCVideoMemory().Used - S.Pools * Pool); S.Refused += Wet.Refused; S.Waiting += Wet.Waiting; const int32 Most = FMath::Max(1, (int32)((Limit - Other) / Pool)), Low = FMath::Max(1, (int32)((Limit * 9 / 10 - Other) / Pool)), Wanted = WantedRadius();
	const int32 Open = S.Pools - S.Closed; const bool bEmpty = Open > 1 && S.FreeBytes > (int64)(1.2 * Pool) + S.VertexBytes / 5; GpuTerrain->SetPools(Most, !S.Closed && Open > 1 && (S.Pools > Most || bEmpty) && !S.Waiting);
	if (GpuGlass.IsValid()) GpuGlass->SetPools(Wet.Pools + FMath::Max(0, Most - S.Pools), false);
	if (S.Refused > 0 && GpuRadius > 4) { GpuRadius = FMath::Max(4, FMath::Min(GpuRadius, Wanted) - 1); GpuShrunk = Now; }
	else if (GpuRadius < Wanted && !S.Waiting && Now - GpuShrunk > 2.0)
	{
		const int64 Ring = S.Columns > 0 ? S.VertexBytes / S.Columns * 8 * (GpuRadius + 2) : 0;
		if (S.FreeBytes / 2 + FMath::Max(0, Low - S.Pools) * Pool > Ring * 3 / 2) { ++GpuRadius; MeshMissing(); GpuNext = Now + 1.0; if (GpuRadius >= Wanted) { GpuRadius = 1 << 20; bGpuTold = false; } }
		else if (!bGpuTold) { bGpuTold = true; GMCHud.Titles.SetActionBar(MCPlainText(FString::Printf(TEXT("Graphics memory limit reached: showing %d of %d chunks"), GpuRadius, Wanted)), false); }
	}
	GMCGpuShort = GpuRadius < Wanted ? FString::Printf(TEXT(", showing %d of %d chunks"), GpuRadius, Wanted) : FString();
}

void UMCWorldManager::TickGpuTerrain(int32 Distance) // Distance > 0: once a frame
{
	if (!MCGpuTerrain()) return; UWorld* W = GetWorld();
	if (!GpuTerrain.IsValid() && W) { AActor* A = W->SpawnActor<AActor>(); if (!A) return; auto* C = NewObject<UMCTerrainGpuComponent>(A); A->SetRootComponent(C); C->RegisterComponent(); C->SetRole(1); GpuTerrain = C; }
	const auto Clear = [W, this](TWeakObjectPtr<UMCTerrainGpuComponent>& To, int32 Order) { if (To.IsValid() || !GpuTerrain.IsValid()) return; AActor* A = W->SpawnActor<AActor>(); if (!A) return; auto* C = NewObject<UMCTerrainGpuComponent>(A); C->TranslucencySortPriority = Order; A->SetRootComponent(C); C->RegisterComponent(); if (Order == -1) { C->Sorted(true, true); C->SetRole(2); C->SetRole(4); GpuTerrain->Together(C); } else { C->WaterOf(GpuGlass.Get()); C->SetVisibility(false); } To = C; GpuOriginOf.Reset(); }; // the role is for the rays of ULTRA (MCUltra.h)
	Clear(GpuGlass, -1); if (GpuGlass.IsValid()) Clear(GpuWater, -2);
	if (!GpuTerrain.IsValid() || Distance <= 0) return; static int32 Atlas = -1; static TWeakObjectPtr<UMCTerrainGpuComponent> Of;
	const bool bLook = MCLook_On() && MCLook_Terrain(0); static int32 LookVer = -1; if (LookVer != MCLook_Version() * 2 + bLook) { LookVer = MCLook_Version() * 2 + bLook; Of.Reset(); GpuOriginOf.Reset(); } // the realistic look brings materials of its own
	static TWeakObjectPtr<UMCTerrainGpuComponent> LitOne; if (bLook) { GpuTerrain->SetLit(true, MCLook_LightDirection()); LitOne = GpuTerrain; } else if (LitOne.IsValid()) { LitOne->SetLit(false); LitOne.Reset(); }
	if (Atlas != MCAtlasVersion() || Of != GpuTerrain) if (UMaterialInterface* M = bLook ? MCLook_Terrain(0) : MCTerrainMaterial(0)) { Atlas = MCAtlasVersion(); Of = GpuTerrain; GpuTerrain->SetTerrainMaterial(M, MCAtlas().W, MCAtlas().H); }
	if (GpuGlass.IsValid()) { GpuGlass->Sorted(!bLook, true); if (const bool bDepth = !bLook && !MCOutline_Active(); GpuGlass->bRenderCustomDepth != bDepth) GpuGlass->SetRenderCustomDepth(bDepth); } /* in Java water and glass write depth, so the clouds, rain and particles that are drawn after them are not seen behind them: their materials compare with the custom depth */ // the water of the realistic look is not blended: GpuWater draws it out of the same columns, so a change of the preset needs no new meshes
	static int32 WaterLook = -1; static int32 WaterAtlas = -1; static TWeakObjectPtr<UMCTerrainGpuComponent> WaterOf; if (GpuWater.IsValid() && GpuGlass.IsValid() && (WaterAtlas != MCAtlasVersion() || WaterOf != GpuWater || WaterLook != LookVer)) if (UMaterialInterface* M = MCTerrainMaterial(2)) { WaterAtlas = MCAtlasVersion(); WaterOf = GpuWater; WaterLook = LookVer; for (UMCTerrainGpuComponent* G : { GpuWater.Get(), GpuGlass.Get() }) G->SetTerrainMaterial(bLook ? MCLook_Terrain(G == GpuWater.Get() ? 1 : 2) : M, MCAtlas().W, MCAtlas().H); }
	const auto Mid = [](int32 C) { return FMath::RoundToInt32(C / 64.0) * 64; }; // the card counts in floats from here, so the place moves with the player
	if (const FIntVector O(Mid(PlayerChunkX), 0, Mid(PlayerChunkZ)); O != GpuOrigin || GpuOriginOf != GpuTerrain) { GpuOrigin = O; GpuOriginOf = GpuTerrain; for (UMCTerrainGpuComponent* G : { GpuTerrain.Get(), GpuWater.Get(), GpuGlass.Get() }) if (G) { G->SetOrigin(O); G->GetOwner()->SetActorLocation(FVector(O.X * 1600.0, O.Z * 1600.0, 0.0)); } }
	{ static TAutoConsoleVariable<int32> Hide(TEXT("mc.terrain.hide"), 0, TEXT("Test: 1 hides the solid blocks of the graphics card's terrain, 2 its water, 4 its glass")); int32 Bit = 1; const int32 Off = Hide.GetValueOnGameThread(); /* ULTRA draws the water by rays where it can; the material leaves these places out (MCUltra_Ready) */ for (UMCTerrainGpuComponent* G : { GpuTerrain.Get(), GpuWater.Get(), GpuGlass.Get() }) { const bool bOn = !(Off & Bit) && (Bit != 2 || bLook); if (G && G->GetVisibleFlag() != bOn) G->SetVisibility(bOn); Bit *= 2; } }
	TickGraphicsMemory(); const float DrawTo = Ghosts.Num() ? (FMath::Max(NearRadius(), FarRadius()) + 3) * 16.0f : 1e6f; GpuTerrain->SetDrawDistance(DrawTo, (float)GMCOptions.Get(TEXT("chunkSectionFadeInTime"))); for (UMCTerrainGpuComponent* G : { GpuWater.Get(), GpuGlass.Get() }) if (G) G->SetDrawDistance(DrawTo, (float)GMCOptions.Get(TEXT("chunkSectionFadeInTime"))); // the columns that are too far are taken away with their actors
	static double Next = 0.0; if (const double Now = FPlatformTime::Seconds(); Now >= Next) { Next = Now + 5.0; const FMCGpuStats S = GpuTerrain->Stats(), Cl = GpuGlass.IsValid() ? GpuGlass->Stats() : FMCGpuStats(); UE_LOG(LogMCUnreal, Log, TEXT("GPUTERRAIN: %d columns, %d quads, %d of %d clusters drawn, %.0f MB in %d blocks, %d refused, radius %d of %d, card %.0f of %.0f MB, water %d columns, glass %d, %d quads and orders, %d clusters drawn in order"), S.Columns, S.Quads, S.Drawn, S.Clusters, S.VertexBytes / 1048576.0, S.Pools, S.Refused, FMath::Min(GpuRadius, WantedRadius()), WantedRadius(), MCVideoMemory().Used / 1048576.0, MCGraphicsMemoryLimit() / 1048576.0, Cl.WaterColumns, Cl.GlassColumns, Cl.Quads, Cl.Drawn); }
}

void UMCWorldManager::FinishMeshApply(int64 Key, FMCChunkMeshData&& MeshData)
{
	// Shared apply tail (legacy RemeshChunk + pool results): actor lookup/spawn, RHI upload,
	// one-shot light-stats census. MeshData is moved into SetChunkMesh and freed with it.
	const FMCChunk* Chunk = Chunks.Find(Key);
	if (!Chunk || PastGpuRadius(Key)) return;
	if (!GetWorld()) return; // no world yet; the job/result dies with its buffers
	TUniquePtr<FMCLookLamps> Lamps; if (MCLook_On() && !MeshData.Gpu) Lamps = MakeUnique<FMCLookLamps>((int32)(Key >> 32), (int32)(Key & 0xFFFFFFFF), [this, Key](int32 dX, int32 dZ) { return LookChunk((int32)(Key >> 32) + dX, (int32)(Key & 0xFFFFFFFF) + dZ); }); const FMCLookLamps::FUse Use(Lamps.Get());
	MCMesh_Clear(MeshData, (int32)(Key >> 32), (int32)(Key & 0xFFFFFFFF));
	MCMesh_ForGpu(MeshData, (int32)(Key >> 32), (int32)(Key & 0xFFFFFFFF)); // a mesh of the game thread
	if ((MeshData.Gpu && MeshData.Gpu->Quads.Num()) || MeshData.SolidVerts.Num() || MeshData.LiquidVerts.Num() || MeshData.SemiVerts.Num() || MeshData.GpuClear) Renderable.Add(Key); else Renderable.Remove(Key);
	if (!FadeAt.Contains(Key)) FadeAt.Add(Key, FPlatformTime::Seconds());
	AMCChunkActor* Actor = ChunkActors.FindRef(Key); if (!Actor && (MeshData.SolidVerts.Num() || MeshData.LiquidVerts.Num() || MeshData.SemiVerts.Num() || MeshData.Specials.Num())) Actor = GetOrCreateActor(Key, *Chunk);
	if (Actor) { Actor->SetFadeStart(FadeAt.FindRef(Key)); Actor->SetChunkMesh(MeshData); FadingKeys.Add(Key); } else MCBlockFx::ChunkMeshed((int32)(Key >> 32), (int32)(Key & 0xFFFFFFFF), MeshData.Specials);
	if (MeshData.LiquidVerts.Num() || MeshData.SemiVerts.Num()) SemiKeys.Add(Key); else SemiKeys.Remove(Key);
	FarData.Remove(Key); FarAsked.Remove(Key); FarDone.Remove(Key); if (MeshData.Gpu) SetColumns(Key, MeshData.Gpu, MeshData.GpuClear, FadeStart(Key)); // what lay on the card for it as a far chunk is replaced
	Shown.Add(Key);
	++MeshedChunks;
	if (!MeshedOnce.Contains(Key))
	{
		MeshedOnce.Add(Key);
		const double SkyAvg = MeshData.LightSampleCount > 0 ? MeshData.LightSkySum / MeshData.LightSampleCount : 0.0;
		UE_LOG(LogMCNoise, Log, TEXT("Meshed chunk (%d,%d): %d solid verts / %d tris, %d liquid verts / %d tris | light n=%d sky[min=%d max=%d avg=%.2f] blockMax=%d zeroLightQuads=%d"),
			(int32)(Key >> 32), (int32)(Key & 0xFFFFFFFF), MeshData.SolidVerts.Num(), MeshData.SolidTris.Num(),
			MeshData.LiquidVerts.Num(), MeshData.LiquidTris.Num(),
			MeshData.LightSampleCount, MeshData.LightSkyMin, MeshData.LightSkyMax, SkyAvg,
			MeshData.LightBlockMax, MeshData.ZeroLightQuads);
	}
}

uint32 UMCWorldManager::SectionStatusColor(int64 Key, const TSet<int64>& Scheduled) const
{
	if (Renderable.Contains(Key)) return 0xFF00FF00u;
	if (PendingRemesh.Contains(Key) || Scheduled.Contains(Key)) return 0xFFFFFF00u;
	return Chunks.Contains(Key) ? 0xFF000000u : 0xFFFF0000u;
}

void UMCWorldManager::RemeshChunk(int64 Key)
{
	auto LogMeshSkip = [](int64 K, const TCHAR* Why)
	{
		static int32 GMeshSkipLogs = 0;
		if (GMeshSkipLogs++ < 16)
			UE_LOG(LogMCUnreal, Log, TEXT("MESH skip: chunk not ready (%d,%d) — %s"),
				(int32)(K >> 32), (int32)(K & 0xFFFFFFFF), Why);
	};

	const FMCChunk* Chunk = Chunks.Find(Key);
	if (!Chunk) { LogMeshSkip(Key, TEXT("no chunk data (ungenerated/unstreamed)")); return; }

	FMCChunkMeshData MeshData = FMC_BuildChunkMesh(*Chunk, GMCBlockRegistry, *this);

	// GP-2 bit-exactness (mc.perf.hash): the legacy build's vertex-buffer hashes, same format
	// as the worker pool's PERF HASH lines — diff pool=0 vs pool=1 runs field by field.
	if (GMCMeshHashEnabled())
	{
		UE_LOG(LogMCUnreal, Log,
			TEXT("PERF HASH (%d,%d) ver=%d solid n=%d t=%d h=%016llx liquid n=%d t=%d h=%016llx semi n=%d t=%d h=%016llx buildMs=%.1f thread=legacy"),
			(int32)(Key >> 32), (int32)(Key & 0xFFFFFFFF), ChunkVersions.FindRef(Key),
			MeshData.SolidVerts.Num(), MeshData.SolidTris.Num(), FMC_HashSolidMesh(MeshData),
			MeshData.LiquidVerts.Num(), MeshData.LiquidTris.Num(), FMC_HashLiquidMesh(MeshData),
			MeshData.SemiVerts.Num(), MeshData.SemiTris.Num(), FMC_HashSemiMesh(MeshData), 0.0);
	}

	FinishMeshApply(Key, MoveTemp(MeshData));
}

void UMCWorldManager::SetPlayerChunk(int32 ChunkX, int32 ChunkZ)
{
	if (ChunkX == PlayerChunkX && ChunkZ == PlayerChunkZ) return;
	PlayerChunkX = ChunkX;
	PlayerChunkZ = ChunkZ;
	GMCMeshJobPoolSetPlayerCenter(ChunkX, ChunkZ); if (GpuRadius < NearRadius()) MeshMissing();
}

double UMCWorldManager::FadeStart(int64 Key) const { const double* F = FadeAt.Find(Key); return F && FPlatformTime::Seconds() - *F < GMCOptions.Get(TEXT("chunkSectionFadeInTime")) ? *F : -1.0; }
float UMCWorldManager::ChunkVisibility(int64 Key) const { if (!Chunks.Contains(Key)) return 0.0f; const double F = FadeStart(Key); return F < 0.0 ? 1.0f : (float)((FPlatformTime::Seconds() - F) / FMath::Max(GMCOptions.Get(TEXT("chunkSectionFadeInTime")), 1e-6)); }
AMCChunkActor* UMCWorldManager::NeedChunkActor(int64 Key) { if (AMCChunkActor* A = ChunkActors.FindRef(Key)) return A; const FMCChunk* C = Shown.Contains(Key) ? Chunks.Find(Key) : nullptr; AMCChunkActor* A = C ? GetOrCreateActor(Key, *C) : nullptr; if (A) A->SetFadeStart(FadeAt.FindRef(Key)); return A; }

AMCChunkActor* UMCWorldManager::GetOrCreateActor(int64 Key, const FMCChunk& Chunk)
{
	if (TObjectPtr<AMCChunkActor>* Found = ChunkActors.Find(Key))
	{
		if (*Found) return Found->Get();
	}

	UWorld* World = GetWorld();
	if (!World) return nullptr;

	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	// Actor origin = chunk's (0,0,0) block corner in UE units: X = chunkX*1600, Y = -chunkZ*1600
	FVector Loc(Chunk.ChunkX * 1600.0, Chunk.ChunkZ * 1600.0, 0.0);
	AMCChunkActor* Actor = World->SpawnActor<AMCChunkActor>(AMCChunkActor::StaticClass(), Loc, FRotator::ZeroRotator, Params);
	if (Actor)
	{
		ChunkActors.Add(Key, Actor);
	}
	return Actor;
}

bool UMCWorldManager::HasAllNeighbors(int32 CX, int32 CZ) const
{
	static const int32 NDirs[8][2] = { { 1, 0 }, { -1, 0 }, { 0, 1 }, { 0, -1 }, { 1, 1 }, { 1, -1 }, { -1, 1 }, { -1, -1 } };
	for (const auto& D : NDirs)
		if (!Chunks.Contains(ChunkKey(CX + D[0], CZ + D[1]))) return false;
	return true;
}

void UMCWorldManager::ShareChunks() { UMCConnection::FWorldChunks::Of = &Chunks; } // the connection reads the same chunks
void UMCWorldManager::Deinitialize() { if (UMCConnection::FWorldChunks::Of == &Chunks) UMCConnection::FWorldChunks::Of = nullptr; Super::Deinitialize(); }

void UMCWorldManager::AddChunk(FMCChunk&& In)
{ MC_MEM("Chunks");
	const int64 Key = ChunkKey(In.ChunkX, In.ChunkZ);
	FarData.Remove(Key); FarAsked.Remove(Key); // a normal chunk again: a far mesh of it that is still being made must not take the place of the normal one in the queue
	Touched(Key); for (FMCSectionLight& L : In.SkyLight) L.Compact(); for (FMCSectionLight& L : In.BlockLight) L.Compact(); const FMCChunk& Chunk = Chunks.Add(Key, MoveTemp(In));
	++ChunkVersions.FindOrAdd(Key);
	Light.ChunkReplaced(Key);
	static const int32 AddDirs[8][2] = { { 1, 0 }, { -1, 0 }, { 0, 1 }, { 0, -1 }, { 1, 1 }, { 1, -1 }, { -1, 1 }, { -1, -1 } };
	if (MeshedOnce.Contains(Key) || HasAllNeighbors(Chunk.ChunkX, Chunk.ChunkZ)) DirtyChunks.Add(Key);
	for (const auto& D : AddDirs)
	{
		const int32 NX = Chunk.ChunkX + D[0], NZ = Chunk.ChunkZ + D[1];
		const int64 NKey = ChunkKey(NX, NZ);
		if (!Chunks.Contains(NKey)) continue;
		if (MeshedOnce.Contains(NKey) || HasAllNeighbors(NX, NZ)) DirtyChunks.Add(NKey);
	}
	if (FarRadius()) FarAround(Key); // the edge of the normal distance, which never gets all its neighbours as normal chunks
}

void UMCWorldManager::ForgetChunk(int32 ChunkX, int32 ChunkZ)
{
	const int64 Key = ChunkKey(ChunkX, ChunkZ);
	if (!Chunks.Contains(Key) && FarRadius()) return; // it is a far chunk already
	const bool bFar = FarKeep(Key); if (!bFar) { FarData.Remove(Key); FarAsked.Remove(Key); FarDone.Remove(Key); DropColumn(Key); }
	Shown.Remove(Key);
	Touched(Key); LastMeshAt.Remove(Key); FadingKeys.Remove(Key); SemiKeys.Remove(Key); Chunks.Remove(Key); Light.ChunkReplaced(Key); DirtyChunks.Remove(Key); MeshedOnce.Remove(Key); Renderable.Remove(Key); // gone and back again = a first mesh
	++ChunkVersions.FindOrAdd(Key); // invalidate in-flight jobs; results drop on the version check
	GMCMeshJobPoolPruneChunk(Key);  // drop queued (not yet built) jobs for the unloaded chunk
	PendingRemesh.Remove(Key);
	RemeshQueue.RemoveAll([Key](int64 K) { return K == Key; });
	PlayerChangedRemesh.Remove(Key);
	if (TObjectPtr<AMCChunkActor>* Found = bFar ? nullptr : ChunkActors.Find(Key)) // a far chunk keeps its water until the new mesh is there (FarApply)
	{
		if (AMCChunkActor* Actor = Found->Get())
		{
			Actor->Destroy();
		}
		ChunkActors.Remove(Key);
	}
	if (!bFar) FadeAt.Remove(Key);
}

void UMCWorldManager::SetBlockState(int32 WX, int32 WY, int32 WZ, uint32 StateId, bool bPlayerChanged)
{
	const int32 CX = WX >> 4;
	const int32 CZ = WZ >> 4;
	FMCChunk* Chunk = Chunks.Find(ChunkKey(CX, CZ));
	if (!Chunk)
	{
		static int32 GSetBlockSkipLogs = 0;
		if (GSetBlockSkipLogs++ < 16)
			UE_LOG(LogMCUnreal, Log, TEXT("MESH skip: chunk not ready — setblock (%d,%d,%d) state=%d in ungenerated chunk (%d,%d), ignored"),
				WX, WY, WZ, StateId, CX, CZ);
		return;
	}
	Touched(ChunkKey(CX, CZ)); const uint32 OldState = Chunk->GetBlockStateId(WX - CX * 16, WY, WZ - CZ * 16);
	Chunk->SetBlockStateId(WX - CX * 16, WY, WZ - CZ * 16, StateId);
	Light.BlockChanged(Chunks, WX, WY, WZ, OldState, StateId, FMCEnvironment::Get().HasSkyLight());
	Chunk->UpdateMotionHeightmap(WX - CX * 16, WY, WZ - CZ * 16, MCWeaMotionOpaqueIs(StateId));
	if (bPlayerChanged)
	{
		PlayerChangedRemesh.Add(ChunkKey(CX, CZ));
		if ((WX & 15) == 15) PlayerChangedRemesh.Add(ChunkKey(CX + 1, CZ));
		if ((WX & 15) == 0) PlayerChangedRemesh.Add(ChunkKey(CX - 1, CZ));
		if ((WZ & 15) == 15) PlayerChangedRemesh.Add(ChunkKey(CX, CZ + 1));
		if ((WZ & 15) == 0) PlayerChangedRemesh.Add(ChunkKey(CX, CZ - 1));
	}
	// The chunks of all blocks next to this one: an edge block also changes the neighbour's culling, fluid corners and shading.
	for (int32 NZ = (WZ - 1) >> 4; NZ <= (WZ + 1) >> 4; ++NZ) for (int32 NX = (WX - 1) >> 4; NX <= (WX + 1) >> 4; ++NX) DirtyChunks.Add(ChunkKey(NX, NZ));
}

void UMCWorldManager::FlushDirtyChunks()
{
	if (Light.HasWork())
	{
		TArray<FMCLightEngine::FChanged> Changed; Light.Run(Chunks, FMCEnvironment::Get().HasSkyLight(), DirtyChunks, Changed);
		for (const FMCLightEngine::FChanged& C : Changed) Touched(C.Key);
	}
	if (DirtyChunks.Num() == 0) { if (FlushCopies.Num() && FPlatformTime::Seconds() - LastCopy > 3.0) FlushCopies.Empty(); return; }
	// From the player outwards, and only as many as fit into a few milliseconds: the rest stays for the next frames (every one needs copies of nine chunks, and a new render distance makes thousands dirty at once).
	TArray<int64> Now = MoveTemp(DirtyChunks).Array(); DirtyChunks.Reset(); const double FlushT0 = FPlatformTime::Seconds();
	const auto Far2 = [this](int64 K) { const int64 X = (int32)(K >> 32) - PlayerChunkX, Z = (int32)(K & 0xFFFFFFFF) - PlayerChunkZ; return X * X + Z * Z; }; if (Now.Num() > 1) Now.Sort([&Far2](int64 A, int64 B) { return Far2(A) < Far2(B); });
	for (const int64 Key : Now)
	{
		if (!Chunks.Contains(Key)) continue;
		if (!MeshedOnce.Contains(Key) && !HasAllNeighbors((int32)(Key >> 32), (int32)(Key & 0xFFFFFFFF)))
		{
			DirtyChunks.Add(Key); // not allowed to mesh yet: keep it dirty
			continue;
		}
		// Flowing water and lava, growing and falling blocks further away: such a chunk is made again once a second at most, not with every message of the server. What the player does himself is never held back.
		if (ChunkAway(Key) > 4 && !PlayerChangedRemesh.Contains(Key)) if (const double* At = LastMeshAt.Find(Key); At && FlushT0 - *At < 1.0) { DirtyChunks.Add(Key); continue; }
		if (FPlatformTime::Seconds() - FlushT0 > 0.002) { DirtyChunks.Add(Key); continue; }
		LastMeshAt.Add(Key, FlushT0); LastCopy = FlushT0;
		++ChunkVersions.FindOrAdd(Key); // before the job takes its copies
		EnqueueRemesh(Key);
	}
}

int32 UMCWorldManager::GetMotionHeight(int32 WX, int32 WZ) const
{
	const FMCChunk* Chunk = Chunks.Find(ChunkKey(WX >> 4, WZ >> 4));
	if (!Chunk) return -1;
	return Chunk->GetMotionHeight(WX & 15, WZ & 15);
}

void UMCWorldManager::ApplyLightUpdate(int32 ChunkX, int32 ChunkZ, const TArray<FMCSectionLight>& Sky, const TArray<FMCSectionLight>& Block)
{
	FMCChunk* Chunk = Chunks.Find(ChunkKey(ChunkX, ChunkZ));
	if (!Chunk)
	{
		static int32 GLightUpdSkipLogs = 0;
		if (GLightUpdSkipLogs++ < 16)
			UE_LOG(LogMCNoise, Log, TEXT("LIGHTUPD skip: chunk (%d,%d) not stored (ungenerated/unstreamed)"), ChunkX, ChunkZ);
		return;
	}
	auto MergeLayer = [](TArray<FMCSectionLight>& Dst, const TArray<FMCSectionLight>& Src)
	{
		for (int32 i = 0; i < Src.Num(); ++i)
			if (Dst.IsValidIndex(i) && (Src[i].bPresent || Src[i].bHasData))
				{ Dst[i] = Src[i]; Dst[i].Compact(); }
	};
	Touched(ChunkKey(ChunkX, ChunkZ)); MergeLayer(Chunk->SkyLight, Sky);
	MergeLayer(Chunk->BlockLight, Block);
	// Light bleeds across chunk borders (a torch at the edge lights the neighbor's boundary faces).
	for (const int64 NKey : { ChunkKey(ChunkX, ChunkZ), ChunkKey(ChunkX + 1, ChunkZ), ChunkKey(ChunkX - 1, ChunkZ), ChunkKey(ChunkX, ChunkZ + 1), ChunkKey(ChunkX, ChunkZ - 1) }) DirtyChunks.Add(NKey);
	UE_LOG(LogMCNoise, Log, TEXT("LIGHTUPD applied chunk(%d,%d): sky=%d block=%d layers -> remesh + 4 neighbors"),
		ChunkX, ChunkZ, Chunk->SkyLight.Num(), Chunk->BlockLight.Num());
}

TMap<int32, UMCWorldManager::FMCRemoteCrackEntry> UMCWorldManager::GRemoteCracks;

void UMCWorldManager::RecordBlockDestruction(int32 PlayerId, int32 BX, int32 BY, int32 BZ, int32 Progress)
{
	if (Progress >= 0 && Progress < 10)
	{
		FMCRemoteCrackEntry& E = GRemoteCracks.FindOrAdd(PlayerId);
		E.BX = BX; E.BY = BY; E.BZ = BZ; E.Progress = Progress;
		E.UpdatedTick = FMCEnvironment::Get().GetGameTime();
	}
	else
	{
		GRemoteCracks.Remove(PlayerId);
	}
}

void UMCWorldManager::TickRemoteCracks(const FVector& Cam)
{
	const int64 GameTime = FMCEnvironment::Get().GetGameTime();
	if (GameTime % 20 == 0)
	{
		for (auto DestroysIt = GRemoteCracks.CreateIterator(); DestroysIt; ++DestroysIt)
		{
			if (GameTime - DestroysIt.Value().UpdatedTick > 400) DestroysIt.RemoveCurrent();
		}
	}
	TMap<int64, AMCChunkActor::FMCRemoteCrack> ByPos;
	const double CamMX = Cam.X / 100.0, CamMY = Cam.Z / 100.0, CamMZ = -Cam.Y / 100.0;
	for (const TPair<int32, FMCRemoteCrackEntry>& P : GRemoteCracks)
	{
		const FMCRemoteCrackEntry& E = P.Value;
		const double DX = E.BX + 0.5 - CamMX, DY = E.BY + 0.5 - CamMY, DZ = E.BZ + 0.5 - CamMZ;
		if (DX * DX + DY * DY + DZ * DZ > 1024.0) continue;
		const int64 PosKey = ((int64)(E.BX & 0x3FFFFFF) << 38) | ((int64)(E.BZ & 0x3FFFFFF) << 12) | (int64)(E.BY & 0xFFF);
		AMCChunkActor::FMCRemoteCrack* Cur = ByPos.Find(PosKey);
		if (!Cur)
		{
			Cur = &ByPos.Add(PosKey);
			Cur->X = E.BX; Cur->Y = E.BY; Cur->Z = E.BZ;
			Cur->Stage = E.Progress;
		}
		else if (E.Progress > Cur->Stage)
		{
			Cur->Stage = E.Progress;
		}
	}
	TMap<int64, TArray<AMCChunkActor::FMCRemoteCrack>> ByChunk;
	for (const TPair<int64, AMCChunkActor::FMCRemoteCrack>& P : ByPos)
	{
		const AMCChunkActor::FMCRemoteCrack& C = P.Value;
		ByChunk.FindOrAdd(ChunkKey(C.X >> 4, C.Z >> 4)).Add(C); // CX = X>>4, CZ = Z>>4 (MCBlockInteractor.cpp:60)
	}
	// Push new/changed lists; clear chunks whose cracks are gone.
	for (const TPair<int64, TArray<AMCChunkActor::FMCRemoteCrack>>& P : ByChunk)
	{
		TArray<AMCChunkActor::FMCRemoteCrack>& Prev = AppliedRemoteCracks.FindOrAdd(P.Key);
		if (Prev == P.Value) continue; // unchanged: skip the rebuild
		Prev = P.Value;
		if (AMCChunkActor* Actor = NeedChunkActor(P.Key)) Actor->SetRemoteCracks(P.Value);
	}
	for (auto It = AppliedRemoteCracks.CreateIterator(); It; ++It)
	{
		if (ByChunk.Contains(It.Key())) continue;
		if (const TObjectPtr<AMCChunkActor>* A = ChunkActors.Find(It.Key()))
		{
			if (AMCChunkActor* Actor = A->Get()) Actor->SetRemoteCracks(TArray<AMCChunkActor::FMCRemoteCrack>());
		}
		It.RemoveCurrent();
	}
}

void UMCWorldManager::TickWorld(float DeltaSeconds)
{
	FlushDirtyChunks();
	const double GTickT0 = FPlatformTime::Seconds();

	P2Elapsed += DeltaSeconds;

	if (!bP2LocalFillDone && P2Elapsed >= 5.0)
	{
		const int64 FillKey = ChunkKey(-30, 16);
		if (FMCChunk* Chunk = Chunks.Find(FillKey))
		{
			bP2LocalFillDone = true;
			const uint32 SStone = 1, SDirt = 10, SGrass = 9, SGold = 3830;
			int32 Filled = 0;
			auto SetSky = [Chunk](int32 BX, int32 BY, int32 BZ, uint8 V)
			{
				const int32 L = (BY >> 4) - Chunk->MinSectionY + 1;
				if (!Chunk->SkyLight.IsValidIndex(L)) Chunk->SkyLight.SetNum(L + 1);
				FMCSectionLight& SL = Chunk->SkyLight[L];
				SL.Open();
				const int32 YIn = BY - ((BY >> 4) << 4);
				const int32 Index = (YIn << 8) | (BZ << 4) | BX;
				uint8& B = SL.Data[Index >> 1];
				B = (uint8)((B & ~(0xFu << (4 * (Index & 1)))) | ((uint8)V << (4 * (Index & 1))));
			};
			// Base terrain: 16x16 columns.
			for (int32 BX = 0; BX < 16; ++BX)
				for (int32 BZ = 0; BZ < 16; ++BZ)
				{
					for (int32 BY = 55; BY <= 63; ++BY) { Chunk->SetBlockStateId(BX, BY, BZ, SStone); SetSky(BX, BY, BZ, 15); ++Filled; }
					for (int32 BY = 64; BY <= 66; ++BY) { Chunk->SetBlockStateId(BX, BY, BZ, SDirt); SetSky(BX, BY, BZ, 15); ++Filled; }
					Chunk->SetBlockStateId(BX, 67, BZ, SGrass); SetSky(BX, 67, BZ, 15); ++Filled;
				}
			// Hill: 7x7 at BX/BZ 4..10.
			for (int32 BX = 4; BX <= 10; ++BX)
				for (int32 BZ = 4; BZ <= 10; ++BZ)
				{
					for (int32 BY = 68; BY <= 73; ++BY) { Chunk->SetBlockStateId(BX, BY, BZ, SStone); SetSky(BX, BY, BZ, 15); ++Filled; }
					Chunk->SetBlockStateId(BX, 74, BZ, SDirt); SetSky(BX, 74, BZ, 15); ++Filled;
					Chunk->SetBlockStateId(BX, 75, BZ, SGrass); SetSky(BX, 75, BZ, 15); ++Filled;
				}
			// Gold marker inside the hill (MC -470,70,263 -> local 10,70,7).
			Chunk->SetBlockStateId(10, 70, 7, SGold);
			for (int32 BX = 0; BX < 16; ++BX)
				for (int32 BZ = 0; BZ < 16; ++BZ)
					for (int32 BY = 48; BY <= 90; ++BY)
						SetSky(BX, BY, BZ, 15);
			UE_LOG(LogMCUnreal, Log, TEXT("P2 localfill: chunk(-30,16) filled %d blocks (base stone y55..63/dirt y64..66/grass y67 full chunk, hill y68..75 BX/BZ 4..10, gold (10,70,7)), sky=15 y48..90 all columns"), Filled);
			EnqueueRemesh(FillKey);
			EnqueueRemesh(ChunkKey(-29, 16));
			EnqueueRemesh(ChunkKey(-31, 16));
			EnqueueRemesh(ChunkKey(-30, 17));
			EnqueueRemesh(ChunkKey(-30, 15));
		}
	}

	static const struct FSpot
	{
		double TeleportT, ShotT;
		FVector Loc;
		float Pitch;
		float Yaw;
		const TCHAR* Shot;
	} Spots[6] = {
		{ 80.0, 84.5, FVector(-47900.0f, -27050.0f, 7400.0f), -25.0f, 45.0f, TEXT("MC_TERRAIN") },
		// B: from the south edge (Y -27050, 150 inside) looking north (+Y) across the plain
		//    toward the hill face 450-1050uu ahead.
		{ 92.0, 96.0, FVector(-47300.0f, -27050.0f, 7000.0f), -10.0f, 90.0f, TEXT("MC_TERRAIN_B") },
		// C: from 800uu east of the chunk edge looking west (-X) at the hill east face front-on
		//    (1300uu out), plain receding below it.
		{ 104.0, 108.0, FVector(-45600.0f, -26300.0f, 7100.0f), -6.0f, 180.0f, TEXT("MC_TERRAIN_C") },
		{ 112.0, 116.5, FVector(-47800.0f, -26900.0f, 7100.0f), -89.0f, 0.0f, TEXT("MC_GRASSPROBE") },
		{ 124.0, 128.5, FVector(-46800.0f, -26400.0f, 7000.0f), -12.0f, 180.0f, TEXT("MC_SEAM") },
		{ 136.0, 140.5, FVector(-46900.0f, -26200.0f, 7900.0f), -10.0f, 180.0f, TEXT("MC_PIG") },
	};
	UWorld* W = GetWorld();
	APlayerController* PC = W ? W->GetFirstPlayerController() : nullptr;

	TickRemoteCracks(PC && PC->PlayerCameraManager ? PC->PlayerCameraManager->GetCameraLocation() : FVector::ZeroVector);

	// One-shot LocalPlayer rebind. MCUnrealGameMode.cpp:52 spawns our controller via raw SpawnActor
	// inside GameMode::InitGame (called from World.cpp:6038 during world init), BEFORE
	// UGameViewportClient::SetupInitialLocalPlayer (GameEngine.cpp:1322) -> CreateInitialPlayer ->
	// ULocalPlayer::SpawnPlayActor (LocalPlayer.cpp:331-335) spawns a SECOND controller of
	// PlayerControllerClass and binds it with SetPlayer. UGameViewportClient::Draw renders
	// LocalPlayer->PlayerController's camera (GameViewportClient.cpp:1776), so the viewport drew the
	// second, never-teleported controller's default camera (void at the origin — every frame black),
	// while our teleported controller stayed unbound (PC->Player == null, so
	// ProjectWorldLocationToScreen/GetProjectionData always returned false). Rebind via
	// APlayerController::SetPlayer (PlayerController.cpp:5347): it detaches the orphan, points
	// LP->PlayerController at us, marks us local, and inits input.
	if (!bP2LocalPlayerBound && PC)
	{
		bP2LocalPlayerBound = true;
		const TArray<ULocalPlayer*>& GamePlayers = GEngine ? GEngine->GetGamePlayers(W) : TArray<ULocalPlayer*>();
		ULocalPlayer* LP = GamePlayers.Num() > 0 ? GamePlayers[0] : nullptr;
		if (LP)
		{
			APlayerController* BoundPC = LP->PlayerController;
			UE_LOG(LogMCUnreal, Log, TEXT("P2 bind: LP=%s boundPC=%s ourPC=%s (PC->Player=%s)"),
				*LP->GetName(), BoundPC ? *BoundPC->GetName() : TEXT("null"), *PC->GetName(),
				PC->Player ? *PC->Player->GetName() : TEXT("null"));
			if (BoundPC && BoundPC != PC)
			{
				APawn* BoundPawn = BoundPC->GetPawn();
				PC->SetPlayer(LP);
				if (BoundPawn) { BoundPawn->Destroy(); }
				const FString BoundPCName = BoundPC->GetName();
				BoundPC->Destroy();
				UE_LOG(LogMCUnreal, Log, TEXT("P2 bind: rebound LocalPlayer to %s, destroyed orphan %s (pawn=%s); PC->Player=%s"),
					*PC->GetName(), *BoundPCName, BoundPawn ? *BoundPawn->GetName() : TEXT("none"),
					PC->Player ? *PC->Player->GetName() : TEXT("null"));
			}
			else if (!BoundPC)
			{
				PC->SetPlayer(LP);
				UE_LOG(LogMCUnreal, Log, TEXT("P2 bind: no bound PC; attached LP directly to %s"), *PC->GetName());
			}
		}
		else
		{
			UE_LOG(LogMCUnreal, Warning, TEXT("P2 bind: no LocalPlayer found via GEngine->GetGamePlayers"));
		}
	}

	static const bool bTestRun = FParse::Param(FCommandLine::Get(), TEXT("mcnoinput")); // the player's window keeps the size the player gives it
	if (UGameViewportClient* VPC = bTestRun && GEngine ? GEngine->GameViewport : nullptr)
	{
		FVector2D VS = FVector2D::ZeroVector;
		VPC->GetViewportSize(VS);
		if (VS.X < 426.0f || VS.Y < 240.0f)
		{
			const FIntPoint Dims(1280, 720);
			VPC->SetDisplayConfiguration(&Dims, EWindowMode::Windowed);
			UE_LOG(LogMCUnreal, Log, TEXT("P2 guard: window was %.0fx%.0f mid-run — restored 1280x720"), VS.X, VS.Y);
		}
	}

	static AStaticMeshActor* P2RedCube = nullptr;
	static AStaticMeshActor* P2GridCube = nullptr;
	static AStaticMeshActor* P2MatCube = nullptr;
	if (!P2RedCube && !P2GridCube && PC && PC->GetPawn() && W && P2Elapsed >= 2.0
		&& MCDbgP2CVar.GetValueOnGameThread() != 0)
	{
		static UStaticMesh* P2CubeMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
		if (P2CubeMesh)
		{
			FActorSpawnParameters SP;
			SP.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			const FVector Base = PC->GetPawn()->GetActorLocation() + FVector(0.0f, 0.0f, 400.0f);
			P2RedCube = W->SpawnActor<AStaticMeshActor>(AStaticMeshActor::StaticClass(), Base, FRotator::ZeroRotator, SP);
			P2GridCube = W->SpawnActor<AStaticMeshActor>(AStaticMeshActor::StaticClass(), Base + FVector(500.0f, 0.0f, 0.0f), FRotator::ZeroRotator, SP);
			P2MatCube = W->SpawnActor<AStaticMeshActor>(AStaticMeshActor::StaticClass(), Base + FVector(0.0f, -500.0f, 0.0f), FRotator::ZeroRotator, SP);
			if (P2MatCube)
			{
				UStaticMeshComponent* MC = P2MatCube->GetStaticMeshComponent();
				MC->SetMobility(EComponentMobility::Movable);
				MC->SetStaticMesh(P2CubeMesh);
				if (UMaterialInterface* BlockMat = GetSolidBlockMaterialForP2())
				{
					MC->SetMaterial(0, BlockMat);
				}
				P2MatCube->SetActorScale3D(FVector(4.0f, 4.0f, 4.0f));
			}
			if (P2RedCube)
			{
				UStaticMeshComponent* RC = P2RedCube->GetStaticMeshComponent();
				RC->SetMobility(EComponentMobility::Movable);
				RC->SetStaticMesh(P2CubeMesh);
				RC->SetMaterial(0, GetDebugRedMaterialForP2());
				P2RedCube->SetActorScale3D(FVector(4.0f, 4.0f, 4.0f));
			}
			if (P2GridCube)
			{
				UStaticMeshComponent* GC = P2GridCube->GetStaticMeshComponent();
				GC->SetMobility(EComponentMobility::Movable);
				GC->SetStaticMesh(P2CubeMesh);
				UMaterial* GridMat = Cast<UMaterial>(FSoftObjectPath(TEXT("/Engine/EngineMaterials/WorldGridMaterial.WorldGridMaterial")).TryLoad());
				GC->SetMaterial(0, GridMat ? (UMaterialInterface*)GridMat : P2CubeMesh->GetMaterial(0));
				P2GridCube->SetActorScale3D(FVector(4.0f, 4.0f, 4.0f));
			}
			static UStaticMesh* P2PlaneMeshPrewarm = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Plane.Plane"));
			UE_LOG(LogMCUnreal, Log, TEXT("P2 diag: debug cubes prewarmed at t=%.1f red=%s grid=%s mat=%s mesh=%s plane=%s"),
				P2Elapsed, P2RedCube ? *P2RedCube->GetName() : TEXT("null"),
				P2GridCube ? *P2GridCube->GetName() : TEXT("null"),
				P2MatCube ? *P2MatCube->GetName() : TEXT("null"), *P2CubeMesh->GetName(),
				P2PlaneMeshPrewarm ? *P2PlaneMeshPrewarm->GetName() : TEXT("null"));
		}
	}

	static bool bT3LightCensus = false;
	if (!bT3LightCensus && W && P2Elapsed >= 2.0)
	{
		bT3LightCensus = true;
		int32 NFog = 0, NMapLight = 0, NPPV = 0;
		for (TActorIterator<AInfo> It(W); It; ++It)
		{
			if (It->IsA<AExponentialHeightFog>()) { ++NFog; }
			else if (It->IsA<ALight>()) { ++NMapLight; }
			else if (It->IsA<APostProcessVolume>()) { ++NPPV; }
		}
		UE_LOG(LogMCUnreal, Log, TEXT("TEXA4 T3: run-18 dir/sky lights NOT spawned (vanilla unlit VC bake); Entry map census fog=%d lights=%d ppv=%d (run-20 PPV spawns its own right below)"),
			NFog, NMapLight, NPPV);
		if (GEngine && GEngine->GameViewport)
		{
			GEngine->GameViewport->EngineShowFlags.SetTonemapper(false);
			GEngine->GameViewport->EngineShowFlags.SetEyeAdaptation(false);
			UE_LOG(LogMCUnreal, Log, TEXT("TEXA4 T3: tonemapper showflag OFF (viewport=%d) -> gamma-only pow(scene*1.0, 1/2.2) tonemap pass"),
				GEngine->GameViewport->EngineShowFlags.Tonemapper ? 1 : 0);
			UE_LOG(LogMCUnreal, Log, TEXT("TEXA4 T3: eye-adaptation showflag OFF (viewport=%d) -> AE manual-locked, shared buffer OutData.x=1.0 -> exposure E=1.0 exactly (run55d fix for x2.0 wash)"),
				GEngine->GameViewport->EngineShowFlags.EyeAdaptation ? 1 : 0);
		}
	}

	static bool bP2ExposureLocked20 = false;
	if (!bP2ExposureLocked20 && W && P2Elapsed >= 2.0)
	{
		bP2ExposureLocked20 = true;
		FActorSpawnParameters SP20;
		SP20.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		APostProcessVolume* PPV = W->SpawnActor<APostProcessVolume>(APostProcessVolume::StaticClass(),
			FVector::ZeroVector, FRotator::ZeroRotator, SP20);
		if (PPV)
		{
			PPV->bUnbound = true;
			PPV->bEnabled = true;
			PPV->Priority = 100.0f;
			FPostProcessSettings& PPS = PPV->Settings;
			PPS.bOverride_AutoExposureMethod = true;
			PPS.AutoExposureMethod = EAutoExposureMethod::AEM_Manual;
			PPS.bOverride_AutoExposureApplyPhysicalCameraExposure = true;
			PPS.AutoExposureApplyPhysicalCameraExposure = false;
			PPS.bOverride_AutoExposureBias = true;
			PPS.AutoExposureBias = 0.0f;
			PPS.bOverride_AutoExposureMinBrightness = true;
			PPS.AutoExposureMinBrightness = 0.0f;
			PPS.bOverride_AutoExposureMaxBrightness = true;
			PPS.AutoExposureMaxBrightness = 0.0f;
			UE_LOG(LogMCUnreal, Log, TEXT("TEXA4 T3 exposure: vol=%s unbound=%d prio=%.1f method=%d bias=%.2f physCam=%d minEV=%.2f maxEV=%.2f"),
				*PPV->GetName(), PPV->bUnbound ? 1 : 0, PPV->Priority,
				(int32)PPS.AutoExposureMethod.GetValue(), PPS.AutoExposureBias,
				PPS.AutoExposureApplyPhysicalCameraExposure ? 1 : 0,
				PPS.AutoExposureMinBrightness, PPS.AutoExposureMaxBrightness);
		}
		else
		{
			UE_LOG(LogMCUnreal, Warning, TEXT("P2 diag: run-20 exposure PP volume spawn FAILED"));
		}
	}

	static bool bTexProbeMatPrewarmed46 = false;
	if (!bTexProbeMatPrewarmed46 && P2Elapsed >= 2.0)
	{
		bTexProbeMatPrewarmed46 = true;
		MCPrewarmTexProbeMat();
	}

	static bool bSkySpawned = false; // SKY
	if (!bSkySpawned && W && P2Elapsed >= 2.0) // SKY
	{ // SKY
		bSkySpawned = true; // SKY
		MCSkyRenderer::SpawnForWorld(W); // SKY
	} // SKY

	static bool bDebugCubesHiddenT2 = false;
	if (!bDebugCubesHiddenT2 && P2Elapsed >= 78.0)
	{
		bDebugCubesHiddenT2 = true;
		if (P2RedCube) { P2RedCube->SetActorHiddenInGame(true); }
		if (P2GridCube) { P2GridCube->SetActorHiddenInGame(true); }
		if (P2MatCube) { P2MatCube->SetActorHiddenInGame(true); }
		UE_LOG(LogMCUnreal, Log, TEXT("TEXA4 run54: P2 debug cubes hidden pre-spots t=%.1f"), P2Elapsed);
	}

	static bool bTexQuadsSpawnedT1 = false;
	static bool bTexQuadsShotT1 = false;
	if (!bTexQuadsSpawnedT1 && W && PC && P2Elapsed >= 145.0
		&& MCDbgP2CVar.GetValueOnGameThread() != 0)
	{
		bTexQuadsSpawnedT1 = true;
		MCSpawnTexQuads(W, PC);
		if (P2RedCube) { P2RedCube->SetActorHiddenInGame(true); }
		if (P2GridCube) { P2GridCube->SetActorHiddenInGame(true); }
		if (P2MatCube) { P2MatCube->SetActorHiddenInGame(true); }
		UE_LOG(LogMCUnreal, Log, TEXT("TEXA4 run51: P2 debug cubes hidden at quad spawn t=%.1f red=%d grid=%d mat=%d"),
			P2Elapsed, P2RedCube ? 1 : 0, P2GridCube ? 1 : 0, P2MatCube ? 1 : 0);
	}
	static bool bTexQuadsWaitLogged = false;
	if (!bTexQuadsShotT1 && W && P2Elapsed >= 147.0 && !MCTexProbeMatReady() && !bTexQuadsWaitLogged)
	{
		bTexQuadsWaitLogged = true;
		UE_LOG(LogMCUnreal, Log, TEXT("TEXA4 quads shot: mat not ready at t=%.1f, deferring (bounded t<177)"), P2Elapsed);
	}
	if (!bTexQuadsShotT1 && W && P2Elapsed >= 147.0 && (MCTexProbeMatReady() || P2Elapsed >= 177.0))
	{
		bTexQuadsShotT1 = true;
		UE_LOG(LogMCUnreal, Log, TEXT("TEXA4 quads shot: MCTexProbeMatReady=%d at t=%.1f"),
			MCTexProbeMatReady() ? 1 : 0, P2Elapsed);
		MCExportOffscreenShot(W, TEXT("MC_TEXQUADS"));
		if (UGameViewportClient* VPCQ = W->GetGameViewport())
		{
			if (FEngineShowFlags* SFQ = VPCQ->GetEngineShowFlags())
			{
				SFQ->SetTonemapper(false);
				SFQ->EyeAdaptation = false;
			}
			FScreenshotRequest::RequestScreenshot(TEXT("MC_TEXQUADS_SLATE"), true, false);
			UE_LOG(LogMCUnreal, Log, TEXT("TEXA4 quads SLATE twin requested (VPC ShowFlags locked Tonemapper=0 EyeAdaptation=0)"));
		}
	}

	static TAutoConsoleVariable<FString> CVarTestSetBlock4(TEXT("mc.test.setblock"), FString(TEXT("")),
		TEXT("TEXA4 T4: \"X,Y,Z,STATE\" (MC coords) -> SetBlockState + remesh, once per change."));
	static TAutoConsoleVariable<FString> CVarTestShot4(TEXT("mc.test.shot"), FString(TEXT("")),
		TEXT("TEXA4 T4: shot name -> MCExportOffscreenShot PNG export, once per change."));
	static FString SLastTestSetBlock4, SLastTestShot4;
	if (W)
	{
		const FString TestSetBlock4 = CVarTestSetBlock4.GetValueOnGameThread();
		if (!TestSetBlock4.IsEmpty() && TestSetBlock4 != SLastTestSetBlock4)
		{
			SLastTestSetBlock4 = TestSetBlock4;
			TArray<FString> Parts;
			TestSetBlock4.ParseIntoArray(Parts, TEXT(","));
			if (Parts.Num() == 4)
			{
				// LexStringToInt not included in this TU; FCString::Atoi skips leading whitespace.
				const int32 WX = FCString::Atoi(*Parts[0]);
				const int32 WY = FCString::Atoi(*Parts[1]);
				const int32 WZ = FCString::Atoi(*Parts[2]);
				const int32 StateI = FCString::Atoi(*Parts[3]);
				SetBlockState(WX, WY, WZ, (uint32)StateI);
				UE_LOG(LogMCUnreal, Log, TEXT("TEXA4 T4 mc.test.setblock: (%d,%d,%d) state=%d applied -> SetBlockState + remesh (own+4 neighbors)"), WX, WY, WZ, StateI);
			}
			else
			{
				UE_LOG(LogMCUnreal, Warning, TEXT("TEXA4 T4 mc.test.setblock: \"%s\" wants 4 comma fields"), *TestSetBlock4);
			}
		}
		const FString TestShot4 = CVarTestShot4.GetValueOnGameThread();
		if (!TestShot4.IsEmpty() && TestShot4 != SLastTestShot4)
		{
			SLastTestShot4 = TestShot4;
			UE_LOG(LogMCUnreal, Log, TEXT("TEXA4 T4 mc.test.shot: %s at t=%.1f"), *TestShot4, P2Elapsed);
			MCExportOffscreenShot(W, *TestShot4);
		}
	}

	// Run 17: bind the Draw heartbeat EARLY. Run 16 bound it on the capture tick (trivially
	// count=0) yet its own log proved Draw ran at frame 648 (t=75s: MCUnrealPlayerController.cpp:109
	// requested MC_P2, ProcessScreenShots saved it — only reachable from FViewport::Draw,
	// UnrealClient.cpp:1873/1887) while the render-thread viewport RT was NULL at frame 796
	// (t=84.5s). So Draw ran at 648 and had stopped (or moved to another FViewport) by 796.
	// Periodic count+pointer logging pins down exactly when it stops and whether the viewport
	// object was swapped (UGameEngine::OnGameWindowClosed -> UnregisterViewport + SceneViewport.Reset
	// would empty ActiveViewports; UEngine::RedrawViewports then returns silently,
	// UnrealEngine.cpp:11745-11749).
	static bool bP2HeartbeatBound17 = false;
	static FViewport* P2EarlyVP17 = nullptr;
	static float P2LastHbLog17 = -1000.0f;
	if (!bP2HeartbeatBound17 && W && PC && GEngine && GEngine->GameViewport && GEngine->GameViewport->Viewport)
	{
		bP2HeartbeatBound17 = true;
		P2EarlyVP17 = GEngine->GameViewport->Viewport;
		UGameViewportClient::OnViewportRendered().AddLambda([](FViewport* VP)
		{
			++GViewportDrawHeartbeat;
			GViewportDrawLastVP = VP;
		});
		UE_LOG(LogMCUnreal, Log, TEXT("P2 diag: heartbeat bound early at t=%.1f earlyVP=%p suspended=%d awake=%d"),
			P2Elapsed, (void*)P2EarlyVP17, GEngine->IsRenderingSuspended() ? 1 : 0,
			FEmbeddedCommunication::IsAwakeForRendering() ? 1 : 0);
	}
	if (bP2HeartbeatBound17 && P2Elapsed - P2LastHbLog17 >= 5.0f)
	{
		P2LastHbLog17 = P2Elapsed;
		FViewport* CurVP17 = (GEngine && GEngine->GameViewport) ? GEngine->GameViewport->Viewport : nullptr;
		UE_LOG(LogMCUnreal, Log, TEXT("P2 hb t=%.1f count=%d lastVP=%p curVP=%p earlyVP=%p match=%d suspended=%d awake=%d dedicated=%d commandlet=%d"),
			P2Elapsed, GViewportDrawHeartbeat, (void*)GViewportDrawLastVP, (void*)CurVP17, (void*)P2EarlyVP17,
			(GViewportDrawLastVP == CurVP17 && CurVP17 == P2EarlyVP17) ? 1 : 0,
			GEngine ? (GEngine->IsRenderingSuspended() ? 1 : 0) : -1,
			FEmbeddedCommunication::IsAwakeForRendering() ? 1 : 0,
			IsRunningDedicatedServer() ? 1 : 0,
			IsRunningCommandlet() ? 1 : 0);
	}

	static int64 BridgeDumpOffset46 = 0;
	static double BridgeNextScanT46 = 2.0;
	static TSet<int32> BridgeSeenEids46;
	static int32 BridgeSynthCount46 = 0;
	static const bool bBridge46 = [] { const IConsoleVariable* D = IConsoleManager::Get().FindConsoleVariable(TEXT("mc.dumpframes")); return D && D->GetInt() != 0; }(); // a test of long ago: nobody looks for the file twice a second any more
	if (bBridge46 && P2Elapsed >= BridgeNextScanT46)
	{
		BridgeNextScanT46 = P2Elapsed + 0.5;
		const FString DumpPath46 = FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("frames.bin"));
		// Read the whole dump (a few MB; SaveArrayToFile rewrites it every frame anyway) and parse
		// only the records appended since the last scan. UE 5.9 folded IFileManager into
		// HAL/FileManager.h, so plain FFileHelper avoids the file-handle API entirely.
		TArray<uint8> File46;
		if (FFileHelper::LoadFileToArray(File46, *DumpPath46) && File46.Num() > BridgeDumpOffset46)
		{
			TArray<uint8> Tail46 = MoveTemp(File46);
			Tail46.RemoveAt(0, (int32)BridgeDumpOffset46);
			// Same semantics as FMC_ReadVarInt (MCConnection.cpp:27): LEB128-ish 7-bit groups.
			auto ReadVarInt46 = [](const uint8* D, int32 N, int32& Cur, int32& Out) -> bool
			{
				Out = 0;
				int32 Shift = 0;
				while (Cur < N && Shift <= 28)
				{
					const uint8 B = D[Cur++];
					Out |= ((int32)B & 0x7F) << Shift;
					if ((B & 0x80) == 0) { return true; }
					Shift += 7;
				}
				return false;
			};
			int64 Pos46 = 0;
			while (Pos46 + 4 <= (int64)Tail46.Num())
			{
				int32 RecLen = 0;
				FMemory::Memcpy(&RecLen, Tail46.GetData() + Pos46, 4);
				if (RecLen <= 0 || RecLen > 2097152 || Pos46 + 4 + RecLen > (int64)Tail46.Num()) { break; }
				const uint8* Rec = Tail46.GetData() + Pos46 + 4;
				int32 Cur46 = 0, PacketId46 = 0;
				if (ReadVarInt46(Rec, RecLen, Cur46, PacketId46) && PacketId46 == 0x78)
				{
					int32 C246 = Cur46, Eid46 = 0;
					if (ReadVarInt46(Rec, RecLen, C246, Eid46) && Eid46 > 0 && !BridgeSeenEids46.Contains(Eid46))
					{
						BridgeSeenEids46.Add(Eid46);
						++BridgeSynthCount46;
						FMCEntityRecord E46;
						E46.Eid = Eid46;
						E46.TypeName = TEXT("pig");
						// Render pos: the RCON-verified pedestal pig spot (-473.5, 77.0, 262.5),
						// raised to y=79.0 = standing ON the glass pedestal (glass blocks at y=78,
						// x=-472/-474/-476 z=262). Framing math for the MC_PIG spot (camera MC eye
						// (-469, 80.62, 262), yaw 180 = west, pitch -10 = 10 deg up, 90 deg vFOV):
						// delta (-4.5, -1.62, +0.5) -> 19.8 deg below horizon, inside the 35 deg
						// below-horizon view bottom, ~4.8m away -> ~85px tall pig.
						E46.Pos = FVector(-473.5, 79.0, 262.5);
						E46.DeltaBase = E46.Pos;
						E46.bOnGround = true;
						// Feed the record through the connection's public OnEntitySpawn delegate —
						// MCUnrealPlayerController.cpp:167 already binds it to the (private)
						// SpawnEntityActor, so no header outside the owned set needs editing.
						if (AMCUnrealPlayerController* McPC46 = PC ? Cast<AMCUnrealPlayerController>(PC) : nullptr)
						{
							if (McPC46->Connection && McPC46->Connection->OnEntitySpawn.IsBound())
							{
								McPC46->Connection->OnEntitySpawn.Broadcast(E46);
							}
							else
							{
								UE_LOG(LogMCUnreal, Warning, TEXT("TEXA4 wirebridge: eid=%d synthesized but OnEntitySpawn unbound"), Eid46);
							}
						}
						UE_LOG(LogMCUnreal, Log, TEXT("TEXA4 wirebridge: frames.bin 0x78 eid=%d -> synthesized pig record pos=(-473.5,79.0,262.5) (synth #%d at t=%.1f)"),
							Eid46, BridgeSynthCount46, P2Elapsed);
					}
				}
				Pos46 += 4 + RecLen;
			}
			BridgeDumpOffset46 += Tail46.Num();
		}
	}

	while (P2Stage < 6 && P2Elapsed >= Spots[P2Stage].TeleportT
		&& MCDbgP2CVar.GetValueOnGameThread() != 0)
	{
		if (PC)
		{
			if (APawn* P = PC->GetPawn())
			{
				const FVector Loc = Spots[P2Stage].Loc * FVector(1, -1, 1); // the tour table was written for the old mirrored axes
				P->SetActorLocation(Loc, false, nullptr, ETeleportType::TeleportPhysics);
				const FRotator R(Spots[P2Stage].Pitch, -Spots[P2Stage].Yaw, 0.0f);
				P->SetActorRotation(R);
				PC->SetControlRotation(R); // the view camera follows control rotation, not actor rotation
				if (AMCUnrealPlayerController* MPC = Cast<AMCUnrealPlayerController>(PC))
				{
					MPC->SetMcTransform(Loc.X / 100.0, Loc.Z / 100.0, Loc.Y / 100.0,
						-Spots[P2Stage].Yaw - 90.0f, -Spots[P2Stage].Pitch);
				}
				// MCUnrealGameMode.cpp:49-55 spawns pawn+controller and calls Possess() only — it
				// never calls SetViewTarget (AGameMode::RestartPlayer normally does). With a null
				// view target the PlayerCameraManager cache never updates and stays at the world
				// origin, so the rendered camera sits in the void regardless of pawn movement
				// (observed: all captures logged camera X=0 Y=0 Z=0). Attach it here.
				if (PC->GetViewTarget() != P)
				{
					PC->SetViewTarget(P);
					UE_LOG(LogMCUnreal, Log, TEXT("P2 verify: spot %d SetViewTarget(%s) — camera manager now follows pawn"), P2Stage, *P->GetName());
				}
				// Even with a view target set, APlayerCameraManager::UpdateCamera only runs
				// DoUpdateCamera when PCOwner->Player is a local player
				// (PlayerCameraManager.cpp:812-818: `(PCOwner->Player && PCOwner->IsLocalPlayerController())
				// || !bUseClientSideCameraUpdates || bDebugClientSideCamera`). MCUnrealGameMode.cpp:52
				// spawns the controller with SpawnActor and never attaches an APlayer, so PC->Player is
				// null and the camera cache never updates — GetCameraLocation() stayed (0,0,0) through
				// every teleport. Disabling client-side camera updates bypasses the gate; standalone
				// (NM_Standalone) then skips the server-sync branch and simply updates the cache each frame.
				if (PC->PlayerCameraManager && PC->PlayerCameraManager->bUseClientSideCameraUpdates)
				{
					PC->PlayerCameraManager->bUseClientSideCameraUpdates = false;
					UE_LOG(LogMCUnreal, Log, TEXT("P2 verify: spot %d camera manager bUseClientSideCameraUpdates=false (PC->Player=%s) — UpdateCamera gate bypassed, cache will follow pawn"),
						P2Stage, PC->Player ? *PC->Player->GetName() : TEXT("null"));
				}
				SetPlayerChunk(FMath::FloorToInt32(FMath::FloorToDouble(Loc.X) / 1600.0),
					FMath::FloorToInt32(FMath::FloorToDouble(Loc.Y) / 1600.0));
				UE_LOG(LogMCUnreal, Log, TEXT("P2 verify: spot %d teleport -> UE %s = MC(%.1f, %.1f, %.1f) pitch %.0f yaw %.0f"),
					P2Stage, *Loc.ToString(), Loc.X / 100.0, Loc.Z / 100.0, Loc.Y / 100.0, Spots[P2Stage].Pitch, Spots[P2Stage].Yaw);
			}
			else
			{
				UE_LOG(LogMCUnreal, Warning, TEXT("P2 verify: spot %d — no pawn to teleport"), P2Stage);
			}
		}
		++P2Stage;
	}

	if (P2ShotStage < P2Stage && P2Elapsed >= Spots[P2ShotStage].ShotT
		&& MCDbgP2CVar.GetValueOnGameThread() != 0)
	{
		if (PC)
		{
			FVector CamLoc = PC->GetPawn() ? PC->GetPawn()->GetActorLocation() : FVector::ZeroVector;
			FRotator CamRot = FRotator::ZeroRotator;
			if (PC->PlayerCameraManager)
			{
				CamLoc = PC->PlayerCameraManager->GetCameraLocation();
				CamRot = PC->PlayerCameraManager->GetCameraRotation();
			}
			const int32 PX = FMath::FloorToInt(FMath::FloorToDouble(CamLoc.X) / 100.0);
			const int32 PZ = FMath::FloorToInt(FMath::FloorToDouble(CamLoc.Y) / 100.0);
			int32 GroundY = INDEX_NONE;
			uint32 GroundState = 0;
			for (int32 Y = FMath::FloorToInt(FMath::FloorToDouble(CamLoc.Z) / 100.0); Y >= -64; --Y)
			{
				GroundState = GetStateId(PX, Y, PZ);
				if (GroundState != 0) { GroundY = Y; break; }
			}
			UE_LOG(LogMCUnreal, Log, TEXT("P2 verify[%s]: camera %s rot=%s viewTarget=%s | ground probe MC(%d,?,%d) state=%u groundY=%d belowCam=%.1fm"),
				Spots[P2ShotStage].Shot, *CamLoc.ToString(), *CamRot.ToString(),
				PC->GetViewTarget() ? *PC->GetViewTarget()->GetName() : TEXT("none"),
				PX, PZ, GroundState, GroundY,
				GroundY != INDEX_NONE ? (CamLoc.Z / 100.0 - (float)GroundY) : -1.0f);
			FVector2D WinSize = FVector2D::ZeroVector;
			if (UGameViewportClient* VPC = GEngine ? GEngine->GameViewport : nullptr)
			{
				VPC->GetViewportSize(WinSize);
				if (WinSize.X < 426.0f || WinSize.Y < 240.0f)
				{
					const FIntPoint Dims(1280, 720);
					VPC->SetDisplayConfiguration(&Dims, EWindowMode::Windowed);
					UE_LOG(LogMCUnreal, Log, TEXT("P2 verify[%s]: window was %.0fx%.0f — SetDisplayConfiguration 1280x720 before capture"),
						Spots[P2ShotStage].Shot, WinSize.X, WinSize.Y);
				}
			}
			UE_LOG(LogMCUnreal, Log, TEXT("P2 diag[%s]: viewport %.0fx%.0f"), Spots[P2ShotStage].Shot, WinSize.X, WinSize.Y);
			// Run 10: is the viewport rendering OUR world/scene at all, and do the primitives exist
			// in it? GetSceneProxy() is non-null only when the component has a primitive registered
			// in the scene being rendered.
			{
				UWorld* RW = (GEngine && GEngine->GameViewport) ? GEngine->GameViewport->GetWorld() : nullptr;
				const FIntPoint VPSize = (GEngine && GEngine->GameViewport && GEngine->GameViewport->Viewport)
					? GEngine->GameViewport->Viewport->GetSizeXY() : FIntPoint::ZeroValue;
				UE_LOG(LogMCUnreal, Log, TEXT("P2 diag[%s]: renderWorld=%s same=%d isGameWorld=%d scene=%p vpSize=%dx%d"),
					Spots[P2ShotStage].Shot, RW ? *RW->GetName() : TEXT("null"), RW == W ? 1 : 0,
					RW && RW->IsGameWorld() ? 1 : 0, RW && RW->Scene ? (void*)RW->Scene : nullptr, VPSize.X, VPSize.Y);
			}
			// Run 11: replicate UGameViewportClient::Draw's view creation (GameViewportClient.cpp:1770-1790:
			// iterate FLocalPlayerIterator, skip LPs whose GetViewportClient() != this, call
			// LocalPlayer->CalcSceneView). CalcSceneViewInitOptions (LocalPlayer.cpp:761) returns false
			// when PlayerController==null or Size.X/Y <= 0 (splitscreen rect never laid out) — then
			// Views is empty, the scene pass draws nothing, and only canvas text composites (our
			// exact symptom: black frame + "Preparing Static Meshes" strip). Log every link in the chain.
			{
				UGameViewportClient* VPC2 = (GEngine) ? GEngine->GameViewport : nullptr;
				if (VPC2 && W)
				{
					const TArray<ULocalPlayer*>& GPs = GEngine->GetGamePlayers(VPC2);
					UE_LOG(LogMCUnreal, Log, TEXT("P2 diag[%s]: VPC=%s viewport=%p gamePlayers=%d"),
						Spots[P2ShotStage].Shot, *VPC2->GetName(), (void*)VPC2->Viewport, GPs.Num());
					for (ULocalPlayer* LP2 : GPs)
					{
						if (!LP2) { continue; }
						UE_LOG(LogMCUnreal, Log, TEXT("P2 diag[%s]: LP=%s VPClient=%s match=%d PC=%s Size=(%.2f,%.2f) Origin=(%.2f,%.2f)"),
							Spots[P2ShotStage].Shot, *LP2->GetName(),
							LP2->GetViewportClient() ? *LP2->GetViewportClient()->GetName() : TEXT("null"),
							LP2->GetViewportClient() == VPC2 ? 1 : 0,
							LP2->PlayerController ? *LP2->PlayerController->GetName() : TEXT("null"),
							LP2->Size.X, LP2->Size.Y, LP2->Origin.X, LP2->Origin.Y);
					}
					// Build a view family + view exactly like Draw does, and report the outcome.
					FEngineShowFlags SF(ESFIM_Game);
					SF.SetTonemapper(false);
					SF.SetEyeAdaptation(false);
					FSceneViewFamilyContext VF(FSceneViewFamily::ConstructionValues(VPC2->Viewport, W->Scene, SF).SetRealtimeUpdate(true));
					FVector VL = FVector::ZeroVector;
					FRotator VR = FRotator::ZeroRotator;
					FSceneView* V = nullptr;
					for (ULocalPlayer* LP2 : GPs)
					{
						if (LP2 && LP2->GetViewportClient() == VPC2)
						{
							V = LP2->CalcSceneView(&VF, VL, VR, VPC2->Viewport, nullptr, INDEX_NONE);
							break;
						}
					}
					UE_LOG(LogMCUnreal, Log, TEXT("P2 diag[%s]: CalcSceneView=%s views=%d viewLoc=%s viewRot=%s viewScene=%p"),
						Spots[P2ShotStage].Shot, V ? TEXT("ok") : TEXT("NULL"), VF.Views.Num(),
						*VL.ToString(), *VR.ToString(), V ? (void*)VF.Scene : nullptr);
					// Run 12: the actual gate inputs of UGameViewportClient::Draw's scene dispatch
					// (GameViewportClient.cpp:2069): !bDisableWorldRendering && PlayerViewMap.Num()>0 &&
					// IsAllowedToRender(). Views/player map are proven fine, IsAllowedToRender is
					// generically true — dump the bitfield, the view mode, DPI scale, and the FULL
					// show-flag set the family is built from (GameViewportClient.cpp:1552).
					UE_LOG(LogMCUnreal, Log, TEXT("P2 diag[%s]: bDisableWorldRendering=%d ViewMode=%d DPIScale=%.2f"),
						Spots[P2ShotStage].Shot, VPC2->bDisableWorldRendering ? 1 : 0,
						(int32)VPC2->ViewModeIndex, VPC2->GetDPIScale());
					if (FEngineShowFlags* SFp = VPC2->GetEngineShowFlags())
					{
						UE_LOG(LogMCUnreal, Log, TEXT("P2 diag[%s]: ShowFlags=%s"), Spots[P2ShotStage].Shot, *SFp->ToString());
					}
					// Run 12b: post-process chain — a volume or WorldSettings with crushed exposure
					// would render even unlit emissive cubes black. Dump every PP volume in the world
					// plus the camera-cache settings the view actually uses.
					if (W)
					{
						for (TActorIterator<APostProcessVolume> PPI(W); PPI; ++PPI)
						{
							const FPostProcessSettings& PP = PPI->Settings;
							UE_LOG(LogMCUnreal, Log, TEXT("P2 diag[%s]: PPVolume %s unbound=%d prio=%.2f autoExpMethod=%d bias=%.2f minB=%.3f maxB=%.3f"),
								Spots[P2ShotStage].Shot, *PPI->GetName(), PPI->bUnbound ? 1 : 0, PPI->Priority,
								(int32)PP.AutoExposureMethod.GetValue(), PP.AutoExposureBias,
								PP.AutoExposureMinBrightness, PP.AutoExposureMaxBrightness);
						}
						if (W->GetWorldSettings())
						{
							UE_LOG(LogMCUnreal, Log, TEXT("P2 diag[%s]: WorldSettings=%s"),
								Spots[P2ShotStage].Shot, *W->GetWorldSettings()->GetName());
						}
					}
					if (PC && PC->PlayerCameraManager)
					{
						const FMinimalViewInfo& Cache = PC->PlayerCameraManager->GetCameraCacheView();
						UE_LOG(LogMCUnreal, Log, TEXT("P2 diag[%s]: camCache loc=%s fov=%.1f autoExpMethod=%d bias=%.2f"),
							Spots[P2ShotStage].Shot, *Cache.Location.ToString(), Cache.FOV,
							(int32)Cache.PostProcessSettings.AutoExposureMethod.GetValue(),
							Cache.PostProcessSettings.AutoExposureBias);
					}
					{
						UWorld* MyW3 = VPC2->GetWorld();
						const TArray<ULocalPlayer*>& GPsW3 = GEngine->GetGamePlayers(MyW3);
						UE_LOG(LogMCUnreal, Log, TEXT("P2 diag[%s]: DrawRepro MyW=%s worldOverloadGamePlayers=%d worldList=%d"),
							Spots[P2ShotStage].Shot, MyW3 ? *MyW3->GetName() : TEXT("null"),
							GPsW3.Num(), GEngine->GetWorldContexts().Num());
						for (const FWorldContext& Ctx : GEngine->GetWorldContexts())
						{
							UE_LOG(LogMCUnreal, Log, TEXT("P2 diag[%s]: ctx type=%d world=%s gi=%s vp=%s"),
								Spots[P2ShotStage].Shot, (int32)Ctx.WorldType,
								Ctx.World() ? *Ctx.World()->GetName() : TEXT("null"),
								Ctx.OwningGameInstance ? *Ctx.OwningGameInstance->GetName() : TEXT("null"),
								Ctx.GameViewport ? *Ctx.GameViewport->GetName() : TEXT("null"));
						}
						int32 IterLPs = 0, IterMatch = 0;
						for (FLocalPlayerIterator It3(GEngine, MyW3); It3; ++It3)
						{
							ULocalPlayer* LP3 = *It3;
							if (!LP3) { continue; }
							++IterLPs;
							const bool bMatch = (LP3->GetViewportClient() == VPC2);
							if (bMatch) { ++IterMatch; }
							UE_LOG(LogMCUnreal, Log, TEXT("P2 diag[%s]: DrawIter LP=%s match=%d PC=%s Size=(%.2f,%.2f)"),
								Spots[P2ShotStage].Shot, *LP3->GetName(), bMatch ? 1 : 0,
								LP3->PlayerController ? *LP3->PlayerController->GetName() : TEXT("null"),
								LP3->Size.X, LP3->Size.Y);
						}
						UE_LOG(LogMCUnreal, Log, TEXT("P2 diag[%s]: DrawRepro iteratorLPs=%d matchVPC=%d"),
							Spots[P2ShotStage].Shot, IterLPs, IterMatch);
						if (FSlateApplication::IsInitialized())
						{
							const TSharedPtr<GenericApplication> PlatApp = FSlateApplication::Get().GetPlatformApplication();
							UE_LOG(LogMCUnreal, Log, TEXT("P2 diag[%s]: IsAllowedToRender=%d platApp=%p"),
								Spots[P2ShotStage].Shot,
								(PlatApp.IsValid() && PlatApp->IsAllowedToRender()) ? 1 : 0, PlatApp.Get());
						}
						else
						{
							UE_LOG(LogMCUnreal, Log, TEXT("P2 diag[%s]: SlateNotInitialized"), Spots[P2ShotStage].Shot);
						}
						// Run 15 decisive test: drive the renderer directly exactly like FViewport::Draw does
						// (UnrealClient.cpp:1861-1868: FCanvas on the viewport + BeginRenderingViewFamily), using
						// the view family built above. The existing backbuffer ReadPixels in the capture block
						// then reads the result. If terrain/red cubes appear in the readback, renderer+scene are
						// healthy and the real frame's transparent clear comes from Draw's empty PlayerViewMap;
						// if it is still A=0, the renderer itself draws nothing.
						VF.SetScreenPercentageInterface(new FLegacyScreenPercentageDriver(VF, 1.0f));
						FCanvas TestCanvas(VPC2->Viewport, nullptr, W, W->GetFeatureLevel(), FCanvas::CDM_DeferDrawing, 1.0f);
						TestCanvas.SetRenderTargetRect(FIntRect(0, 0, VPC2->Viewport->GetSizeXY().X, VPC2->Viewport->GetSizeXY().Y));
						GetRendererModule().BeginRenderingViewFamily(&TestCanvas, &VF);
						TestCanvas.Flush_GameThread();
						UE_LOG(LogMCUnreal, Log, TEXT("P2 diag[%s]: manual BeginRenderingViewFamily done views=%d scene=%p"),
							Spots[P2ShotStage].Shot, VF.Views.Num(), (void*)VF.Scene);

						UE_LOG(LogMCUnreal, Log, TEXT("P2 diag[%s]: DrawHeartbeat count=%d lastVP=%p vp=%p match=%d"),
							Spots[P2ShotStage].Shot, GViewportDrawHeartbeat, (void*)GViewportDrawLastVP,
							(void*)VPC2->Viewport, GViewportDrawLastVP == VPC2->Viewport ? 1 : 0);
						// Where does the renderer composite? Family carries the canvas RT
						// (SceneView.h:2348 ConstructionValues -> RenderTarget). Log the viewport RT on
						// both threads: game-thread = RenderTargetTextureRHI, render-thread =
						// RenderTargetTextureRenderThreadRHI (set by SetRenderTargetTextureRenderThread).
						UE_LOG(LogMCUnreal, Log, TEXT("P2 diag[%s]: VP SRV game-thread=%p size=%dx%d familyRT=%p"),
							Spots[P2ShotStage].Shot, (void*)VPC2->Viewport->GetShaderResourceTexture().GetReference(),
							VPC2->Viewport->GetSizeXY().X, VPC2->Viewport->GetSizeXY().Y, (void*)VF.RenderTarget);
						FViewport* VPRaw16 = VPC2->Viewport;
						ENQUEUE_RENDER_COMMAND(P2RTProbe16)([VPRaw16](FRHICommandListImmediate&)
						{
							UE_LOG(LogMCUnreal, Log, TEXT("P2 diag RT: VP SRV render-thread=%p"),
								(void*)VPRaw16->GetShaderResourceTexture().GetReference());
						});
						FlushRenderingCommands();

						// Run 17 discriminator: force UEngine::RedrawViewports (UnrealEngine.cpp:11733-11757)
						// right here, mid-Tick. hbDelta>0 => Draw works when forced, so the Tick's own
						// RedrawViewports call is being skipped or ActiveViewports is empty; hbDelta==0 =>
						// Draw is dead even when forced (gate inside Draw, or no viewport registered).
						// The RT re-probe after the forced frame shows whether EnqueueBeginRenderFrame
						// then binds a non-null backbuffer.
						const int32 HbBefore17 = GViewportDrawHeartbeat;
						if (GEngine)
						{
							GEngine->RedrawViewports(true);
						}
						FlushRenderingCommands();
						UE_LOG(LogMCUnreal, Log, TEXT("P2 diag[%s]: forced RedrawViewports hbDelta=%d (before=%d after=%d)"),
							Spots[P2ShotStage].Shot, GViewportDrawHeartbeat - HbBefore17, HbBefore17, GViewportDrawHeartbeat);
						FViewport* VPRaw17 = VPC2->Viewport;
						ENQUEUE_RENDER_COMMAND(P2RTProbe17)([VPRaw17](FRHICommandListImmediate&)
						{
							UE_LOG(LogMCUnreal, Log, TEXT("P2 diag RT17: after forced RedrawViewports VP SRV render-thread=%p"),
								(void*)VPRaw17->GetShaderResourceTexture().GetReference());
						});
						FlushRenderingCommands();

						{
							int32 NSolid = 0;
							for (TPair<int64, TObjectPtr<AMCChunkActor>>& Pair : ChunkActors)
							{
								if (Pair.Value) { ++NSolid; }
							}
							UE_LOG(LogMCUnreal, Log, TEXT("P2 diag[%s]: run34 material=MC_SolidMat tintedVC chunks=%d"),
								Spots[P2ShotStage].Shot, NSolid);
						}
						// Run 16 decisive: render the same scene into a fresh offscreen RT2D, bypassing the
						// viewport backbuffer entirely. Terrain/red cubes in the readback -> scene pass is
						// healthy and the viewport RT binding is the fault; all-black -> scene primitives
						// themselves are invisible (culling / material / lighting / empty scene).
						static UTextureRenderTarget2D* P2OffscreenRT = nullptr;
						// Run 20: the raw static ptr is not UPROPERTY-referenced, so GC collected the
						// transient-package RT between shot B (t=96) and shot C (t=104) — shot C logged
						// "OFFSCREEN RT resource NULL" and exported no PNG. Root it, and recreate if the
						// resource ever comes back null.
						if (!P2OffscreenRT || !P2OffscreenRT->GameThread_GetRenderTargetResource())
						{
							P2OffscreenRT = NewObject<UTextureRenderTarget2D>(GetTransientPackage(), UTextureRenderTarget2D::StaticClass(), TEXT("P2OffscreenRT"));
							P2OffscreenRT->AddToRoot();
							P2OffscreenRT->InitCustomFormat(1280, 720, PF_B8G8R8A8, /*bLinear=*/true);
							P2OffscreenRT->UpdateResourceImmediate(true);
							FlushRenderingCommands();
							// Run 17 crash fix: GetRenderTargetResource() asserts IsInRenderingThread
							// (TextureRenderTarget.cpp:42-54); on the game thread the correct accessor is
							// GameThread_GetRenderTargetResource() (TextureRenderTarget.cpp:56-60).
							UE_LOG(LogMCUnreal, Log, TEXT("P2 diag[%s]: offscreen RT created res=%p"),
								Spots[P2ShotStage].Shot, P2OffscreenRT->GameThread_GetRenderTargetResource() ? (void*)P2OffscreenRT->GameThread_GetRenderTargetResource() : nullptr);
						}
						FTextureRenderTargetResource* RTRes16 = P2OffscreenRT ? P2OffscreenRT->GameThread_GetRenderTargetResource() : nullptr;
						if (RTRes16)
						{
							FSceneViewFamilyContext VF2(FSceneViewFamily::ConstructionValues(RTRes16, W->Scene, SF).SetRealtimeUpdate(true));
							VF2.SetScreenPercentageInterface(new FLegacyScreenPercentageDriver(VF2, 1.0f));
							VF2.EngineShowFlags.EyeAdaptation = false;
							FVector VL2 = FVector::ZeroVector;
							FRotator VR2 = FRotator::ZeroRotator;
							FSceneView* V2 = nullptr;
							for (ULocalPlayer* LP2 : GPs)
							{
								if (LP2 && LP2->GetViewportClient() == VPC2)
								{
									V2 = LP2->CalcSceneView(&VF2, VL2, VR2, VPC2->Viewport, nullptr, INDEX_NONE);
									break;
								}
							}
							FCanvas RTCanvas(RTRes16, nullptr, W, W->GetFeatureLevel(), FCanvas::CDM_DeferDrawing, 1.0f);
							RTCanvas.SetRenderTargetRect(FIntRect(0, 0, 1280, 720));
							GetRendererModule().BeginRenderingViewFamily(&RTCanvas, &VF2);
							RTCanvas.Flush_GameThread();
							FlushRenderingCommands();
							TArray<FColor> RTBits;
							if (RTRes16->GetShaderResourceTexture().GetReference())
							{
								RTRes16->ReadPixels(RTBits, FReadSurfaceDataFlags(RCM_UNorm, CubeFace_MAX), FIntRect(0, 0, 1280, 720));
							}
							else
							{
								UE_LOG(LogMCUnreal, Warning, TEXT("TEXA4 export skipped: no RHI resource for %s spot offscreen RT"), Spots[P2ShotStage].Shot);
							}
							if (RTBits.Num() == 1280 * 720)
							{
								for (FColor& C : RTBits)
								{
									C.R = (uint8)FMath::Clamp(FMath::RoundToInt(255.0f * FMath::Pow(C.R / 255.0f, 1.0f / 2.2f)), 0, 255);
									C.G = (uint8)FMath::Clamp(FMath::RoundToInt(255.0f * FMath::Pow(C.G / 255.0f, 1.0f / 2.2f)), 0, 255);
									C.B = (uint8)FMath::Clamp(FMath::RoundToInt(255.0f * FMath::Pow(C.B / 255.0f, 1.0f / 2.2f)), 0, 255);
								}
							}
							int32 RTNonBlack = 0;
							FColor RTCenter = FColor::Black, RTTL = FColor::Black;
							// Run 18: exact color histogram — settles what the (1,1,1)/(3,3,3) regions
							// are (tonemapped near-black sky vs black terrain vs grid cube) instead of
							// inferring from two sample pixels.
							TMap<uint32, int32> RTHist;
							for (const FColor& C : RTBits)
							{
								if (C.R != 0 || C.G != 0 || C.B != 0) { ++RTNonBlack; }
								const uint32 Packed = ((uint32)C.A << 24) | ((uint32)C.R << 16) | ((uint32)C.G << 8) | (uint32)C.B;
								if (int32* N = RTHist.Find(Packed)) { *N += 1; } else { RTHist.Add(Packed, 1); }
							}
							TArray<TPair<uint32, int32>> RTHistSorted;
							RTHistSorted = RTHist.Array();
							RTHistSorted.Sort([](const TPair<uint32, int32>& A, const TPair<uint32, int32>& B) { return A.Value > B.Value; });
							int32 RTRed = 0, RTGrey = 0;
							for (const FColor& C : RTBits)
							{
								if (C.R > 200 && C.G < 170 && C.B < 170) { ++RTRed; }
								if (C.R > 90 && C.R < 220 && FMath::Abs(C.R - C.G) < 12 && FMath::Abs(C.G - C.B) < 12) { ++RTGrey; }
							}
							FString RTHistStr;
							for (int32 i = 0; i < RTHistSorted.Num() && i < 6; ++i)
							{
								const uint32 P = RTHistSorted[i].Key;
								RTHistStr += FString::Printf(TEXT(" [%02X%02X%02X%02X]x%d"), (P >> 16) & 255, (P >> 8) & 255, P & 255, (P >> 24) & 255, RTHistSorted[i].Value);
							}
							if (RTBits.Num() == 1280 * 720)
							{
								RTCenter = RTBits[360 * 1280 + 640];
								RTTL = RTBits[0];
							}
							UE_LOG(LogMCUnreal, Log, TEXT("P2 diag[%s]: OFFSCREEN RT render view=%s views=%d px=%d nonblack=%d red=%d grey=%d center=%s topleft=%s hist=%s"),
								Spots[P2ShotStage].Shot, V2 ? TEXT("ok") : TEXT("NULL"), VF2.Views.Num(),
								RTBits.Num(), RTNonBlack, RTRed, RTGrey, *RTCenter.ToString(), *RTTL.ToString(), *RTHistStr);
							// Run 18: the offscreen RT2D is the gate-PNG source. Run 17 proved the window
							// composite path returns black (Slate TakeScreenshot over the D3D12 swapchain
							// window captures black + Slate HUD only) and the bShowUI=false path reads the
							// NULL game-thread SRV (zero-filled 17709B black). The offscreen RT rendered
							// real content at all 3 spots (~47% nonblack). Export it synchronously as
							// <Shot>.png via FImageUtils::PNGCompressImageArray (ImageUtils.h:335) BEFORE
							// the async Slate shot (renamed <Shot>_SLATE) so nothing overwrites it.
							if (RTBits.Num() == 1280 * 720)
							{
								TArray64<uint8> PNGBytes;
								FImageUtils::PNGCompressImageArray(1280, 720,
									TArrayView64<const FColor>(RTBits.GetData(), RTBits.Num()), PNGBytes);
								if (PNGBytes.Num() > 0)
								{
									const FString Dir = FPaths::ProjectSavedDir() / TEXT("Screenshots/WindowsEditor");
									IFileManager::Get().MakeDirectory(*Dir, true);
									const FString Path = Dir / FString::Printf(TEXT("%s.png"), Spots[P2ShotStage].Shot);
									const bool bWrote = FFileHelper::SaveArrayToFile(PNGBytes, *Path);
									UE_LOG(LogMCUnreal, Log, TEXT("P2 diag[%s]: OFFSCREEN PNG export %s bytes=%d wrote=%d"),
										Spots[P2ShotStage].Shot, *Path, (int32)PNGBytes.Num(), bWrote ? 1 : 0);
								}
								else
								{
									UE_LOG(LogMCUnreal, Warning, TEXT("P2 diag[%s]: PNGCompressImageArray failed"), Spots[P2ShotStage].Shot);
								}
							}
							auto P2Ascii = [](const TArray<FColor>& Bits, int32 NX, int32 NY) -> FString
							{
								FString S;
								const int32 CW = 1280 / NX, CH = 720 / NY;
								for (int32 y = 0; y < NY; ++y)
								{
									for (int32 x = 0; x < NX; ++x)
									{
										int32 Mx = 0;
										for (int32 yy = y * CH; yy < (y + 1) * CH; yy += 4)
										{
											for (int32 xx = x * CW; xx < (x + 1) * CW; xx += 4)
											{
												const FColor& C = Bits[yy * 1280 + xx];
												Mx = FMath::Max(Mx, (int32)FMath::Max((int32)C.R, (int32)FMath::Max((int32)C.G, (int32)C.B)));
											}
										}
										TCHAR Ch = TEXT('.');
										if (Mx >= 192) { Ch = TEXT('#'); }
										else if (Mx >= 128) { Ch = TEXT('6'); }
										else if (Mx >= 64) { Ch = TEXT('5'); }
										else if (Mx >= 32) { Ch = TEXT('4'); }
										else if (Mx >= 16) { Ch = TEXT('3'); }
										else if (Mx >= 8) { Ch = TEXT('2'); }
										else if (Mx >= 1) { Ch = TEXT('1'); }
										S += Ch;
									}
									S += TEXT("\n");
								}
								return S;
							};
							UE_LOG(LogMCUnreal, Log, TEXT("P2 diag[%s]: ASCII map (normal RT, '.'=0 '1'=1-7 '2'=8-15 '3'=16-31 '4'=32-63 '5'=64-127 '6'=128-191 '#'=192+):\n%s"),
								Spots[P2ShotStage].Shot, *P2Ascii(RTBits, 40, 18));
							static UTextureRenderTarget2D* P2ProbeBCRT = nullptr;
							if (!P2ProbeBCRT || !P2ProbeBCRT->GameThread_GetRenderTargetResource())
							{
								P2ProbeBCRT = NewObject<UTextureRenderTarget2D>(GetTransientPackage(), UTextureRenderTarget2D::StaticClass(), TEXT("P2ProbeBCRT"));
								P2ProbeBCRT->AddToRoot();
								P2ProbeBCRT->InitCustomFormat(1280, 720, PF_B8G8R8A8, /*bLinear=*/true);
								P2ProbeBCRT->UpdateResourceImmediate(true);
								FlushRenderingCommands();
							}
							FTextureRenderTargetResource* RTResBC = P2ProbeBCRT ? P2ProbeBCRT->GameThread_GetRenderTargetResource() : nullptr;
							if (RTResBC)
							{
								FSceneViewFamilyContext VF3(FSceneViewFamily::ConstructionValues(RTResBC, W->Scene, SF).SetRealtimeUpdate(true));
								VF3.SetScreenPercentageInterface(new FLegacyScreenPercentageDriver(VF3, 1.0f));
								VF3.EngineShowFlags.EyeAdaptation = false;
								VF3.EngineShowFlags.VisualizeBuffer = true;
								FSceneView* V3 = nullptr;
								FVector VL3 = FVector::ZeroVector;
								FRotator VR3 = FRotator::ZeroRotator;
								for (ULocalPlayer* LP3 : GPs)
								{
									if (LP3 && LP3->GetViewportClient() == VPC2)
									{
										V3 = LP3->CalcSceneView(&VF3, VL3, VR3, VPC2->Viewport, nullptr, INDEX_NONE);
										break;
									}
								}
								if (V3)
								{
									V3->CurrentBufferVisualizationMode = FName(TEXT("BaseColor"));
								}
								FCanvas RTCanvasBC(RTResBC, nullptr, W, W->GetFeatureLevel(), FCanvas::CDM_DeferDrawing, 1.0f);
								RTCanvasBC.SetRenderTargetRect(FIntRect(0, 0, 1280, 720));
								GetRendererModule().BeginRenderingViewFamily(&RTCanvasBC, &VF3);
								RTCanvasBC.Flush_GameThread();
								FlushRenderingCommands();
								TArray<FColor> BCBits;
								if (RTResBC->GetShaderResourceTexture().GetReference())
								{
									RTResBC->ReadPixels(BCBits, FReadSurfaceDataFlags(RCM_UNorm, CubeFace_MAX), FIntRect(0, 0, 1280, 720));
								}
								else
								{
									UE_LOG(LogMCUnreal, Warning, TEXT("TEXA4 export skipped: no RHI resource for %s BaseColor probe RT"), Spots[P2ShotStage].Shot);
								}
								int32 BCNonBlack = 0;
								TMap<uint32, int32> BCHist;
								for (const FColor& C : BCBits)
								{
									if (C.R != 0 || C.G != 0 || C.B != 0) { ++BCNonBlack; }
									const uint32 Packed = ((uint32)C.A << 24) | ((uint32)C.R << 16) | ((uint32)C.G << 8) | (uint32)C.B;
									if (int32* N = BCHist.Find(Packed)) { *N += 1; } else { BCHist.Add(Packed, 1); }
								}
								TArray<TPair<uint32, int32>> BCHistSorted;
								BCHistSorted = BCHist.Array();
								BCHistSorted.Sort([](const TPair<uint32, int32>& A, const TPair<uint32, int32>& B) { return A.Value > B.Value; });
								FString BCHistStr;
								for (int32 i = 0; i < BCHistSorted.Num() && i < 6; ++i)
								{
									const uint32 P = BCHistSorted[i].Key;
									BCHistStr += FString::Printf(TEXT(" [%02X%02X%02X%02X]x%d"), (P >> 16) & 255, (P >> 8) & 255, P & 255, (P >> 24) & 255, BCHistSorted[i].Value);
								}
								UE_LOG(LogMCUnreal, Log, TEXT("P2 diag[%s]: BASECOLOR probe view=%s px=%d nonblack=%d hist=%s"),
									Spots[P2ShotStage].Shot, V3 ? TEXT("ok") : TEXT("NULL"), BCBits.Num(), BCNonBlack, *BCHistStr);
								UE_LOG(LogMCUnreal, Log, TEXT("P2 diag[%s]: ASCII map (BaseColor RT):\n%s"),
									Spots[P2ShotStage].Shot, *P2Ascii(BCBits, 40, 18));
								if (BCBits.Num() == 1280 * 720)
								{
									TArray64<uint8> BCPNG;
									FImageUtils::PNGCompressImageArray(1280, 720,
										TArrayView64<const FColor>(BCBits.GetData(), BCBits.Num()), BCPNG);
									if (BCPNG.Num() > 0)
									{
										const FString Dir = FPaths::ProjectSavedDir() / TEXT("Screenshots/WindowsEditor");
										IFileManager::Get().MakeDirectory(*Dir, true);
										const FString Path = Dir / FString::Printf(TEXT("%s_BC.png"), Spots[P2ShotStage].Shot);
										const bool bWrote = FFileHelper::SaveArrayToFile(BCPNG, *Path);
										UE_LOG(LogMCUnreal, Log, TEXT("P2 diag[%s]: BASECOLOR PNG export %s bytes=%d wrote=%d"),
											Spots[P2ShotStage].Shot, *Path, (int32)BCPNG.Num(), bWrote ? 1 : 0);
									}
								}
							}
							else
							{
								UE_LOG(LogMCUnreal, Log, TEXT("P2 diag[%s]: BASECOLOR probe RT NULL"), Spots[P2ShotStage].Shot);
							}
						}
						else
						{
							UE_LOG(LogMCUnreal, Log, TEXT("P2 diag[%s]: OFFSCREEN RT resource NULL"), Spots[P2ShotStage].Shot);
						}
					}
				}
			}

			// Render-black bisection part 1: what does the chunk actor under the camera actually hold?
			{
				const int32 CX = FMath::FloorToInt32(FMath::FloorToDouble(CamLoc.X) / 1600.0);
				const int32 CZ = FMath::FloorToInt32(FMath::FloorToDouble(CamLoc.Y) / 1600.0);
				if (AMCChunkActor* A = ChunkActors.FindRef(ChunkKey(CX, CZ)))
				{
					int32 VNum = 0; FVector3f VPos = FVector3f::ZeroVector; FVector2f VUV = FVector2f::ZeroVector; FColor VCol = FColor::Black;
					A->GetDebugVtx(VNum, VPos, VUV, VCol);
					UProceduralMeshComponent* SM = A->GetSolidMesh();
					UMaterialInterface* MI = SM ? SM->GetMaterial(0) : nullptr;
					UMaterial* M = Cast<UMaterial>(MI);
					const FMaterialResource* Res = M ? M->GetMaterialResource(GMaxRHIShaderPlatform) : nullptr;
					UE_LOG(LogMCUnreal, Log, TEXT("P2 diag[%s]: chunk(%d,%d) actor=%s verts=%d vtx0 pos=(%.1f,%.1f,%.1f) uv=(%.3f,%.3f) color=(%d,%d,%d,%d) mat=%s shaderRes=%s"),
						Spots[P2ShotStage].Shot, CX, CZ, *A->GetName(), VNum,
						VPos.X, VPos.Y, VPos.Z, VUV.X, VUV.Y, VCol.R, VCol.G, VCol.B, VCol.A,
						MI ? *MI->GetName() : TEXT("none"), Res ? TEXT("valid") : TEXT("NULL"));
					if (SM)
					{
						UE_LOG(LogMCUnreal, Log, TEXT("P2 diag[%s]: PMC reg=%d vis=%d hid=%d sec0=%d proxy=%s bounds=%s actorLoc=%s"),
							Spots[P2ShotStage].Shot, SM->IsRegistered() ? 1 : 0, SM->IsVisible() ? 1 : 0,
							A->IsHidden() ? 1 : 0, SM->GetNumSections(),
							SM->GetSceneProxy() ? TEXT("yes") : TEXT("NULL"), *SM->Bounds.GetBox().ToString(),
							*A->GetActorLocation().ToString());
					}
					if (P2ShotStage == 0 && SM)
					{
						UE_LOG(LogMCUnreal, Log, TEXT("P2 diag[%s]: chunk PMC material kept for SLATE: %s"),
							Spots[P2ShotStage].Shot, SM->GetMaterial(0) ? *SM->GetMaterial(0)->GetName() : TEXT("NULL"));
					}
					{
						if (FMCChunk* Ch = Chunks.Find(ChunkKey(CX, CZ)))
						{
							const int32 LBX = PX - CX * 16, LBZ = PZ - CZ * 16;
							int32 TopY = INDEX_NONE;
							for (int32 Y = 319; Y >= -64; --Y)
							{
								if (Ch->GetBlockStateId(LBX, Y, LBZ) != 0) { TopY = Y; break; }
							}
							const int32 SecL = TopY != INDEX_NONE ? (TopY >> 4) - Ch->MinSectionY + 1 : INDEX_NONE;
							int32 NonZeroNibbles = -1, SectionBytes = -1;
							if (SecL != INDEX_NONE && Ch->SkyLight.IsValidIndex(SecL))
							{
								const FMCSectionLight& SLC = Ch->SkyLight[SecL];
								SectionBytes = SLC.Data.Num();
								NonZeroNibbles = 0;
								for (uint8 B : SLC.Data)
								{
									if ((B & 15) != 0) { ++NonZeroNibbles; }
									if ((B >> 4) != 0) { ++NonZeroNibbles; }
								}
							}
							// Per-section census of both light layers: which padded light indices
							// carry data, how many nonzero nibbles, and the max nibble. Distinguishes
							// "light never parsed" (all h0) from "parsed but zero" (h1,n0) from
							// "parsed and lit" (h1,n>0).
							FString SecCensus;
							for (int32 s = 0; s < Ch->SkyLight.Num(); ++s)
							{
								const FMCSectionLight& SL2 = Ch->SkyLight[s];
								int32 Nz = 0, Mx = 0;
								for (uint8 B : SL2.Data)
								{
									Nz += ((B & 15) != 0 ? 1 : 0) + ((B >> 4) != 0 ? 1 : 0);
									Mx = FMath::Max(Mx, FMath::Max((int32)(B & 15), (int32)(B >> 4)));
								}
								SecCensus += FString::Printf(TEXT("S%d:h%d,n%d,m%d "), s,
									SL2.bHasData ? 1 : 0, Nz, Mx);
							}
							FString BlockCensus;
							for (int32 s = 0; s < Ch->BlockLight.Num(); ++s)
							{
								const FMCSectionLight& BL2 = Ch->BlockLight[s];
								int32 Nz = 0, Mx = 0;
								for (uint8 B : BL2.Data)
								{
									Nz += ((B & 15) != 0 ? 1 : 0) + ((B >> 4) != 0 ? 1 : 0);
									Mx = FMath::Max(Mx, FMath::Max((int32)(B & 15), (int32)(B >> 4)));
								}
								BlockCensus += FString::Printf(TEXT("B%d:h%d,n%d,m%d "), s,
									BL2.bHasData ? 1 : 0, Nz, Mx);
							}
							UE_LOG(LogMCUnreal, Log, TEXT("P2 diag[%s]: surface probe chunk(%d,%d) col MC(%d,%d) topY=%d state=%u | SK(above)=%u BK(above)=%u SK(surface)=%u | skySec L=%d hasData=%d bytes=%d nonzeroNibbles=%d/4096 | skyArr=%d blkArr=%d | %s | %s"),
								Spots[P2ShotStage].Shot, CX, CZ, PX, PZ, TopY,
								TopY != INDEX_NONE ? Ch->GetBlockStateId(LBX, TopY, LBZ) : 0u,
								TopY != INDEX_NONE ? (uint32)Ch->GetSkyLight(LBX, TopY + 1, LBZ) : 255u,
								TopY != INDEX_NONE ? (uint32)Ch->GetBlockLight(LBX, TopY + 1, LBZ) : 0u,
								TopY != INDEX_NONE ? (uint32)Ch->GetSkyLight(LBX, TopY, LBZ) : 0u,
								SecL,
								(SecL != INDEX_NONE && Ch->SkyLight.IsValidIndex(SecL)) ? (Ch->SkyLight[SecL].bHasData ? 1 : 0) : -1,
								SectionBytes, NonZeroNibbles,
								Ch->SkyLight.Num(), Ch->BlockLight.Num(),
								*SecCensus, *BlockCensus);
							// First 16 nonzero nibbles of that sky section with local coords + world Y.
							if (SecL != INDEX_NONE && Ch->SkyLight.IsValidIndex(SecL) && Ch->SkyLight[SecL].bHasData)
							{
								const FMCSectionLight& SLC = Ch->SkyLight[SecL];
								const int32 SecBaseY = (Ch->MinSectionY + (SecL - 1)) * 16;
								FString Dump;
								int32 Found = 0;
								for (int32 i = 0; i < SLC.Data.Num() && Found < 16; ++i)
								{
									for (int32 Half = 0; Half < 2; ++Half)
									{
										const uint8 N = (uint8)((SLC.Data[i] >> (4 * Half)) & 15);
										if (N != 0)
										{
											const int32 Idx = i * 2 + Half; // Index=(Y<<8)|(Z<<4)|X, MCChunk.h:123
											Dump += FString::Printf(TEXT(" [Y=%d,Z=%d,X=%d]=%d"), (Idx >> 8) & 15, (Idx >> 4) & 15, Idx & 15, N);
											++Found;
										}
									}
								}
								UE_LOG(LogMCUnreal, Log, TEXT("P2 diag[%s]: skySec L=%d baseY=%d firstNonzero:%s"),
									Spots[P2ShotStage].Shot, SecL, SecBaseY, *Dump);
							}
							// Baked surface vertex color from the actual mesh (highest-Z solid vertex).
							FVector3f TP = FVector3f::ZeroVector; FVector2f TU = FVector2f::ZeroVector; FColor TC = FColor::Black;
							if (A->GetDebugMaxYVert(TP, TU, TC))
							{
								// V.Pos is chunk-local MC coords with Y = worldY*16 (vtx0 y=-1024 == worldY -64).
								UE_LOG(LogMCUnreal, Log, TEXT("P2 diag[%s]: surface vtx maxY pos=(%.2f,%.2f,%.2f) worldY=%.1f uv=(%.3f,%.3f) color=(%d,%d,%d,%d)"),
									Spots[P2ShotStage].Shot, TP.X, TP.Y, TP.Z, TP.Y / 16.0f, TU.X, TU.Y, TC.R, TC.G, TC.B, TC.A);
							}
						}
						else
						{
							UE_LOG(LogMCUnreal, Log, TEXT("P2 diag[%s]: surface probe — no chunk data at chunk(%d,%d)"), Spots[P2ShotStage].Shot, CX, CZ);
						}
					}
					const FVector FwdH = FVector(CamRot.Vector().X, CamRot.Vector().Y, 0.0).GetSafeNormal();
					const FVector TerrainPt = FVector(CamLoc.X + FwdH.X * 2000.0f, CamLoc.Y + FwdH.Y * 2000.0f,
						GroundY != INDEX_NONE ? GroundY * 100.0f : CamLoc.Z - 1000.0f);
					FVector2D SP = FVector2D::ZeroVector;
					const bool bPT = PC->ProjectWorldLocationToScreen(TerrainPt, SP);
					UE_LOG(LogMCUnreal, Log, TEXT("P2 diag[%s]: project terrain@%s -> screen(%.0f,%.0f) ok=%d"),
						Spots[P2ShotStage].Shot, *TerrainPt.ToString(), SP.X, SP.Y, bPT ? 1 : 0);
				}
				else
				{
					UE_LOG(LogMCUnreal, Log, TEXT("P2 diag[%s]: NO chunk actor at chunk(%d,%d)"), Spots[P2ShotStage].Shot, CX, CZ);
				}
			}

			// Render-black bisection part 2: two engine-cube reference objects in view.
			// Red cube  = runtime-built unlit material (same pipeline as MC_SolidMat, no texture).
			// Grid cube = stock engine material. Red visible + chunks black  -> atlas/mesh path.
			// Both black -> viewport/backbuffer or scene rendering itself is broken.
			// Run 16: the actors were prewarmed at t>=2s (mesh compile is async — see the prewarm
			// block); here we only reposition them in front of the capture camera and log state.
			if (P2RedCube || P2GridCube)
			{
				const FVector Fwd = CamRot.Vector();
				const FVector Right = FRotationMatrix(CamRot).GetUnitAxis(EAxis::Y);
				const FVector Base = CamLoc + Fwd * 1500.0f + FVector(0.0f, 0.0f, 400.0f);
				if (P2RedCube)
				{
					P2RedCube->SetActorLocation(Base - Right * 500.0f, false, nullptr, ETeleportType::TeleportPhysics);
					UStaticMeshComponent* RC = P2RedCube->GetStaticMeshComponent();
					FVector2D PSP = FVector2D::ZeroVector;
					const bool bPR = PC->ProjectWorldLocationToScreen(Base - Right * 500.0f, PSP);
					UE_LOG(LogMCUnreal, Log, TEXT("P2 diag[%s]: red cube @%s mob=%d mesh=%s proxy=%s projects to (%.0f,%.0f) ok=%d"),
						Spots[P2ShotStage].Shot, *(Base - Right * 500.0f).ToString(), (int32)RC->Mobility,
						RC->GetStaticMesh() ? *RC->GetStaticMesh()->GetName() : TEXT("none"),
						RC->GetSceneProxy() ? TEXT("yes") : TEXT("NULL"), PSP.X, PSP.Y, bPR ? 1 : 0);
				}
				if (P2GridCube)
				{
					P2GridCube->SetActorLocation(Base + Right * 500.0f, false, nullptr, ETeleportType::TeleportPhysics);
					UStaticMeshComponent* GC = P2GridCube->GetStaticMeshComponent();
					FVector2D PSP = FVector2D::ZeroVector;
					const bool bPG = PC->ProjectWorldLocationToScreen(Base + Right * 500.0f, PSP);
					UE_LOG(LogMCUnreal, Log, TEXT("P2 diag[%s]: grid cube @%s proxy=%s projects to (%.0f,%.0f) ok=%d"),
						Spots[P2ShotStage].Shot, *(Base + Right * 500.0f).ToString(),
						GC->GetSceneProxy() ? TEXT("yes") : TEXT("NULL"), PSP.X, PSP.Y, bPG ? 1 : 0);
				}
				if (P2MatCube)
				{
					P2MatCube->SetActorLocation(Base, false, nullptr, ETeleportType::TeleportPhysics);
					UStaticMeshComponent* MC39 = P2MatCube->GetStaticMeshComponent();
					FVector2D PSP39 = FVector2D::ZeroVector;
					const bool bPM = PC->ProjectWorldLocationToScreen(Base, PSP39);
					UE_LOG(LogMCUnreal, Log, TEXT("P2 diag[%s]: MAT cube @%s proxy=%s mat=%s projects to (%.0f,%.0f) ok=%d"),
						Spots[P2ShotStage].Shot, *Base.ToString(),
						MC39->GetSceneProxy() ? TEXT("yes") : TEXT("NULL"),
						MC39->GetMaterial(0) ? *MC39->GetMaterial(0)->GetName() : TEXT("none"),
						PSP39.X, PSP39.Y, bPM ? 1 : 0);
				}
			}
			// Run 16: lighting presence. MC_SolidMat shading model unknown; if it is lit (Default Lit)
			// and the world has zero lights, everything renders black regardless of geometry health.
			{
				int32 DirLights = 0, SkyLights = 0, OtherLights = 0;
				for (TActorIterator<ALight> LI(W); LI; ++LI)
				{
					if (LI->IsA<ADirectionalLight>()) { ++DirLights; }
					else if (LI->IsA<ASkyLight>()) { ++SkyLights; }
					else { ++OtherLights; }
				}
				UE_LOG(LogMCUnreal, Log, TEXT("P2 diag[%s]: lights dir=%d sky=%d other=%d"),
					Spots[P2ShotStage].Shot, DirLights, SkyLights, OtherLights);
			}
			if (UGameViewportClient* VPCShot = GEngine ? GEngine->GameViewport : nullptr)
			{
				if (FEngineShowFlags* SFShot = VPCShot->GetEngineShowFlags())
				{
					SFShot->SetTonemapper(false);
					SFShot->EyeAdaptation = false;
					UE_LOG(LogMCUnreal, Log, TEXT("TEXA4 T3: VPC ShowFlags locked Tonemapper=0 EyeAdaptation=0 -> fixed exposure 1.0 for %s_SLATE"),
						Spots[P2ShotStage].Shot);
				}
			}
			FScreenshotRequest::RequestScreenshot(FString::Printf(TEXT("%s_SLATE"), Spots[P2ShotStage].Shot), true, false);
			UE_LOG(LogMCUnreal, Log, TEXT("P2 diag[%s]: RequestScreenshot %s_SLATE bShowUI=1"), Spots[P2ShotStage].Shot, Spots[P2ShotStage].Shot);

			// Run 14 discriminator: HUD text drawn by DrawStatsHUD inside UGameViewportClient::Draw
			// (GameViewportClient.cpp:2254). If it shows in the capture, Draw() ran and the canvas
			// composite works; if absent, Draw() died before the HUD.
			if (GEngine)
			{
				GEngine->AddOnScreenDebugMessage(1, 30.0f, FColor::Red,
					FString::Printf(TEXT("P2 HUD TEST %s"), Spots[P2ShotStage].Shot));
			}

			// Run 14 discriminator: read the viewport backbuffer directly (FRenderTarget::ReadPixels,
			// UnrealClient.cpp — synchronous RT readback of GetShaderResourceTexture). Distinguishes
			// "scene pass renders black" from "screenshot path reads the wrong surface".
			if (FViewport* VP = (GEngine && GEngine->GameViewport) ? GEngine->GameViewport->Viewport : nullptr)
			{
				if (VP->GetShaderResourceTexture().GetReference())
				{
					TArray<FColor> Bits;
					const FIntRect Rect(0, 0, VP->GetSizeXY().X, VP->GetSizeXY().Y);
					const bool bOK = VP->ReadPixels(Bits, FReadSurfaceDataFlags(RCM_UNorm, CubeFace_MAX), Rect);
					int32 NonBlack = 0;
					FColor Center = FColor::Black, TL = FColor::Black;
					if (bOK && Bits.Num() > 0)
					{
						for (const FColor& C : Bits)
						{
							if (C.R != 0 || C.G != 0 || C.B != 0) { ++NonBlack; }
						}
						const int32 CX = Rect.Max.X / 2, CY = Rect.Max.Y / 2;
						if (Bits.Num() == Rect.Max.X * Rect.Max.Y)
						{
							Center = Bits[CY * Rect.Max.X + CX];
							TL = Bits[0];
						}
					}
					UE_LOG(LogMCUnreal, Log, TEXT("P2 diag[%s]: backbuffer read ok=%d size=%dx%d nonblack=%d center=%s topleft=%s"),
						Spots[P2ShotStage].Shot, bOK ? 1 : 0, Rect.Max.X, Rect.Max.Y, NonBlack,
						*Center.ToString(), *TL.ToString());
				}
				else
				{
					UE_LOG(LogMCUnreal, Warning, TEXT("TEXA4 export skipped: no RHI resource for %s viewport backbuffer (windowed -game SRV null, run-17)"),
						Spots[P2ShotStage].Shot);
				}
			}
		}
		++P2ShotStage;
	}

	StatsAccum += DeltaSeconds;
	if (StatsAccum > 5.0)
	{
		StatsAccum = 0.0;
		UE_LOG(LogMCUnreal, Log, TEXT("World: %d chunks stored, %d meshed, %d queued, %d actors, %d shown"),
			Chunks.Num(), MeshedChunks, RemeshQueue.Num(), ChunkActors.Num(), Shown.Num());
		// GP-3: game-thread tick cost percentiles over the last 5s window.
		if (GTickSamples.Num() > 0)
		{
			TArray<float> S = GTickSamples;
			S.Sort();
			const int32 N = S.Num();
			UE_LOG(LogMCUnreal, Log, TEXT("GTICK n=%d p50=%.2f p99=%.2f max=%.2f ms (TickWorld body, game thread)"),
				N, S[N / 2], S[FMath::Min(N - 1, (int32)(N * 0.99f))], S.Last());
			GTickSamples.Empty();
		}
		// GP-3: mesh backlog depth sampled every 5s (pool mode).
		if (GMCMeshPoolEnabled())
		{
			int32 Depth = 0, Running = 0, Results = 0, Dropped = 0, Builds = 0;
			GMCMeshJobPoolStats(Depth, Running, Results, Dropped, Builds);
			UE_LOG(LogMCUnreal, Log, TEXT("MESHJOB depth=%d running=%d results=%d dropped=%d builds=%d"),
				Depth, Running, Results, Dropped, Builds);
		}
	}

	TickFar();
	if (GMCMeshPoolEnabled())
	{
		GMCMeshJobPoolDrainResults(2.0, [this](int64 Key, int32 Version, FMCChunkMeshData&& Mesh)
		{
			if (Mesh.bFar) { FarApply(Key, Version, MoveTemp(Mesh)); return; }
			if (!Chunks.Contains(Key)) return;                        // chunk unloaded while building
			if (ChunkVersions.FindRef(Key) != Version) return;        // stale: newer remesh already queued
			FinishMeshApply(Key, MoveTemp(Mesh));
		});
	}
	else
	{
		int32 Q409Budget = 2;
		for (int32 Q409Idx = 0; Q409Idx < RemeshQueue.Num();)
		{
			const int64 Q409Key = RemeshQueue[Q409Idx];
			const bool bQ409Sync = ShouldSyncRemesh(Q409Key, PlayerChangedRemesh.Contains(Q409Key));
			if (!bQ409Sync && Q409Budget <= 0) { ++Q409Idx; continue; } // wait for a later frame's budget
			if (!bQ409Sync) --Q409Budget;
			RemeshQueue.RemoveAt(Q409Idx);
			if (!PendingRemesh.Remove(Q409Key)) continue; // already handled
			PlayerChangedRemesh.Remove(Q409Key);
			RemeshChunk(Q409Key);
		}
	}

	TickGpuTerrain(1);
	// Cull chunk actors well beyond the player (chunk data stays; only actors die).
	const int32 R = FMath::Min(NearRadius(), GpuRadius);
	// A larger distance than before shows chunks again whose meshes were dropped while it was smaller (dragging the slider passes small values): the server does not send them again, so they are made here.
	// The same look goes over everything once in a while when the workers have nothing to do: a hole never stays.
	if (R > DrawnR) MeshMissing(); DrawnR = R;
	if (const double HealNow = FPlatformTime::Seconds(); HealNow >= HealAt) { HealAt = HealNow + 2.0; int32 Depth, Running, Results, Dropped, Builds; GMCMeshJobPoolStats(Depth, Running, Results, Dropped, Builds); if (Depth + Results < 200) MeshMissing(); } // not only when the workers are idle: with flowing water or far chunks on their way they never are
	const float TimeS = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0f;
	if (CullR != R || CullX != PlayerChunkX || CullZ != PlayerChunkZ)
	{
	CullR = R; CullX = PlayerChunkX; CullZ = PlayerChunkZ;
	const auto Past = [this, R](int64 Key) { return FMath::Abs((int32)(Key >> 32) - PlayerChunkX) > R + 1 || FMath::Abs((int32)(Key & 0xFFFFFFFF) - PlayerChunkZ) > R + 1; };
	for (auto It = ChunkActors.CreateIterator(); It; ++It) if (Past(It.Key())) { if (AMCChunkActor* Actor = It.Value().Get()) Actor->Destroy(); It.RemoveCurrent(); }
	for (auto It = FadeAt.CreateIterator(); It; ++It) if (Past(It.Key())) It.RemoveCurrent();
	for (auto It = Shown.CreateIterator(); It; ++It) if (const int64 Key = *It; Past(Key))
	{
		It.RemoveCurrent(); if (!FarDone.Contains(Key)) { if (Chunks.Contains(Key) && FarRadius() && FarInside(Key, FarRadius() + 2)) FarLeft.Add(Key); else DropColumn(Key); } // a far chunk from now on: the mesh stays until the one without caves is there
	}
	}
	if (UMCTerrainGpuComponent::FacesFull()) { RemeshAll(); FarAgain(); } // the tables of shapes and shades are full (MCTerrainFaces.h): after a very long way through ever new land
	for (auto It = SemiKeys.CreateIterator(); It; ++It) if (AMCChunkActor* A = ChunkActors.FindRef(*It)) A->AnimateTiles(TimeS); else It.RemoveCurrent(); // the order of water and glass for a camera that moved
	for (auto It = FadingKeys.CreateIterator(); It; ++It) { AMCChunkActor* A = ChunkActors.FindRef(*It); if (A) A->TickChunkFade(); if (!A || A->FadeDone()) It.RemoveCurrent(); }

	// GP-3: close the per-tick game-thread ms sample (covers enqueue + apply + cull + animate).
	GTickSamples.Add(static_cast<float>((FPlatformTime::Seconds() - GTickT0) * 1000.0));
}
void UMCWorldManager::DebugDump() const
{
	int32 N = 0;
	for (const auto& Pair : ChunkActors)
	{
		const AMCChunkActor* A = Pair.Value;
		if (!A || N++ >= 3) continue;
		const USceneComponent* Root = A->GetRootComponent();
		UE_LOG(LogMCUnreal, Log, TEXT("ChunkActor key=%lld loc=%s solidSections=%d solidMat=%s"),
			Pair.Key, Root ? *Root->GetComponentLocation().ToString() : TEXT("none"),
			A->GetSolidMesh() ? A->GetSolidMesh()->GetNumSections() : -1,
			(A->GetSolidMesh() && A->GetSolidMesh()->GetNumMaterials() > 0 && A->GetSolidMesh()->GetMaterial(0)) ? *A->GetSolidMesh()->GetMaterial(0)->GetName() : TEXT("none"));
	}
	UE_LOG(LogMCUnreal, Log, TEXT("DebugDump: %d actors"), ChunkActors.Num());
}

static FAutoConsoleCommand MCLightAtCmd(
	TEXT("mc.lightat"),
	TEXT("mc.lightat X Y Z — log client sky+block light (0-15) at a world position; JOB A gate readout."),
	FConsoleCommandWithArgsDelegate::CreateStatic([](const TArray<FString>& Args)
	{
		if (Args.Num() < 3)
		{
			UE_LOG(LogMCUnreal, Warning, TEXT("mc.lightat: usage mc.lightat X Y Z"));
			return;
		}
		const int32 X = FCString::Atoi(*Args[0]);
		const int32 Y = FCString::Atoi(*Args[1]);
		const int32 Z = FCString::Atoi(*Args[2]);
		// VIS2 gate fix: GEngine->GetWorld() resolved to a non-game context here (cmdfile-driven
		// exec logged "no world manager"); scan the world contexts for the Game/PIE world instead.
		UWorld* W = nullptr;
		if (GEngine)
		{
			for (const FWorldContext& Ctx : GEngine->GetWorldContexts())
				if (Ctx.WorldType == EWorldType::Game || Ctx.WorldType == EWorldType::PIE)
				{ W = Ctx.World(); break; }
			if (!W) W = GEngine->GetWorld();
		}
		UMCWorldManager* WM = W ? W->GetSubsystem<UMCWorldManager>() : nullptr;
		if (!WM)
		{
			UE_LOG(LogMCUnreal, Warning, TEXT("mc.lightat: no world manager (not in game?)"));
			return;
		}
		const uint8 Sky = WM->GetSkyLight(X, Y, Z);
		const uint8 Block = WM->GetBlockLight(X, Y, Z);
		const uint32 State = WM->GetStateId(X, Y, Z);
		UE_LOG(LogMCUnreal, Log, TEXT("MC_LIGHTAT (%d,%d,%d) sky=%d block=%d raw=%d state=%u"),
			X, Y, Z, (int32)Sky, (int32)Block, (int32)FMath::Max(Sky, Block), State);
	}));

// Test hook: mc.test.light X Y Z R NAME writes "sky block" of every block in the box around X Y Z to Saved/NAME.txt.
static FAutoConsoleCommand GMCTestLight(TEXT("mc.test.light"), TEXT("write the stored light around X Y Z to Saved/NAME.txt"), FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& A)
{
	UMCConnection* Conn = MCSound_Connection(); const UWorld* W = Conn ? Conn->GetWorld() : nullptr; const UMCWorldManager* WM = W ? W->GetSubsystem<UMCWorldManager>() : nullptr;
	if (!WM || A.Num() < 5) return;
	const int32 X = FCString::Atoi(*A[0]), Y = FCString::Atoi(*A[1]), Z = FCString::Atoi(*A[2]), R = FMath::Clamp(FCString::Atoi(*A[3]), 0, 40); FString Out;
	for (int32 y = Y - R; y <= Y + R; ++y) for (int32 z = Z - R; z <= Z + R; ++z) for (int32 x = X - R; x <= X + R; ++x)
		Out += FString::Printf(TEXT("%d %d %d %d %d %d\n"), x, y, z, (int32)WM->GetSkyLight(x, y, z), (int32)WM->GetBlockLight(x, y, z), (int32)WM->GetStateId(x, y, z));
	FFileHelper::SaveStringToFile(Out, *(FPaths::ProjectSavedDir() / A[4] + TEXT(".txt"))); UE_LOG(LogMCUnreal, Log, TEXT("LIGHTDUMP %s"), *A[4]);
}));

bool UMCWorldManager::HasFarGlass() const { return GpuGlass.IsValid() && GpuGlass->Stats().GlassColumns > 0; }
