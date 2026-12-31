#include "MCWorldManager.h"
#include "ProfilingDebugging/CsvProfiler.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "Engine/PostProcessVolume.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "Camera/PlayerCameraManager.h"
#include "GameFramework/PlayerController.h"
#include "Gui/MCHud.h"
#include "MCLit.h"
#include "MCMem.h"
#include "MCTerrainGpu.h"
#include "MCUnreal.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Net/MCConnection.h"
#include "Net/MCOwnServer.h"
#include "Player/MCOptions.h"
#include "Player/MCPhysics.h"
#include "Render/MCAtlasLayout.h"
#include "Render/MCChunkActor.h"
#include "Render/MCWorldMaterial.h"
#include "Render/MCLook.h"
#include "Render/MCLookLamps.h"
#include "Render/MCOutline.h"
#include "Render/MCSkyRenderer.h"
#include "Render/MCTextureUtil.h"
#include "Sound/MCSoundLoops.h"
#include "World/MCBlockFx.h"
#include "World/MCBlockRegistry.h"
#include "World/MCEnvironment.h"

using W = UMCWorldManager;

namespace
{
int32 ColumnX(int64 Key) { return (int32)(Key >> 32); }
int32 ColumnZ(int64 Key) { return (int32)Key; }
template<typename F> void Around(int32 X, int32 Z, F Do) { for (int32 K = 0; K < 9; ++K) if (K != 4) Do(X + K % 3 - 1, Z + K / 3 - 1); } // the eight columns beside one
}

// ---- what is where ----

uint32 W::GetStateId(int32 X, int32 Y, int32 Z) const { const FMCChunk* C = Chunks.Find(ChunkKey(X >> 4, Z >> 4)); return C ? C->GetBlockStateId(X & 15, Y, Z & 15) : 0; }
uint8 W::GetSkyLight(int32 X, int32 Y, int32 Z) const { const FMCChunk* C = Chunks.Find(ChunkKey(X >> 4, Z >> 4)); return C ? C->GetSkyLight(X & 15, Y, Z & 15) : 15; }
uint8 W::GetBlockLight(int32 X, int32 Y, int32 Z) const { const FMCChunk* C = Chunks.Find(ChunkKey(X >> 4, Z >> 4)); return C ? C->GetBlockLight(X & 15, Y, Z & 15) : 0; }
int32 W::GetBiomeId(int32 X, int32 Y, int32 Z) const { const FMCChunk* C = Chunks.Find(ChunkKey(X >> 4, Z >> 4)); return C ? C->GetBiomeId(X & 15, Y, Z & 15) : -1; }
int32 W::GetMotionHeight(int32 X, int32 Z) const { const FMCChunk* C = Chunks.Find(ChunkKey(X >> 4, Z >> 4)); return C ? C->GetMotionHeight(X & 15, Z & 15) : -1; }
bool W::HasAllNeighbors(int32 X, int32 Z) const { bool bAll = true; Around(X, Z, [&](int32 A, int32 B) { bAll &= Chunks.Contains(ChunkKey(A, B)); }); return bAll; }

// ---- columns come, change and go ----

void W::ShareChunks() { UMCConnection::FWorldChunks::Of = &Chunks; } // the connection reads the same ones
void W::Deinitialize() { if (UMCConnection::FWorldChunks::Of == &Chunks) UMCConnection::FWorldChunks::Of = nullptr; Super::Deinitialize(); }

void W::AddChunk(FMCChunk&& In)
{ MC_MEM("Chunks");
	const int32 X = In.ChunkX, Z = In.ChunkZ; const int64 Key = ChunkKey(X, Z); FarData.Remove(Key); FarAsked.Remove(Key); // a normal column again: a far mesh of it that is still being made must not come after the normal one
	Touched(Key); ++ChunkVersions.FindOrAdd(Key); Chunks.Add(Key, MoveTemp(In));
	const auto Ready = [this](int32 A, int32 B) { const int64 K = ChunkKey(A, B); if (Chunks.Contains(K) && (MeshedOnce.Contains(K) || HasAllNeighbors(A, B))) DirtyChunks.Add(K); }; Ready(X, Z); Around(X, Z, Ready); // a mesh needs the blocks beside it, so the first one waits for all eight
	if (FarRadius()) FarAround(Key); // the edge of the normal distance never gets all of them as normal ones
}

void W::ForgetChunk(int32 X, int32 Z)
{
	const int64 Key = ChunkKey(X, Z); if (!Chunks.Contains(Key) && FarRadius()) return; // it is a far one already
	const bool bFar = FarKeep(Key); ++ChunkVersions.FindOrAdd(Key); GMCMeshJobPoolPruneChunk(Key); Touched(Key); Chunks.Remove(Key); LastMeshAt.Remove(Key);
	for (TSet<int64>* S : { &Shown, &DirtyChunks, &MeshedOnce, &Renderable, &PlayerChangedRemesh }) S->Remove(Key); if (bFar) return; // a far one keeps its mesh until the other one is there (FarApply)
	FarData.Remove(Key); FarAsked.Remove(Key); FarDone.Remove(Key); DropColumn(Key); FadeAt.Remove(Key); TObjectPtr<AMCChunkActor> A; if (ChunkActors.RemoveAndCopyValue(Key, A) && A) A->Destroy();
}

void W::SetBlockState(int32 X, int32 Y, int32 Z, uint32 State, bool bPlayer)
{
	const int64 Key = ChunkKey(X >> 4, Z >> 4); FMCChunk* C = Chunks.Find(Key); if (!C) return; const uint32 Was = C->GetBlockStateId(X & 15, Y, Z & 15); Touched(Key); C->SetBlockStateId(X & 15, Y, Z & 15, State); Light.BlockChanged(Chunks, X, Y, Z, Was, State, FMCEnvironment::Get().HasSkyLight());
	for (int32 A = (X - 1) >> 4; A <= (X + 1) >> 4; ++A) for (int32 B = (Z - 1) >> 4; B <= (Z + 1) >> 4; ++B) { const int64 K = ChunkKey(A, B); DirtyChunks.Add(K); if (bPlayer) PlayerChangedRemesh.Add(K); } // a block at the edge also changes what its neighbour shows
}

void W::ApplyLightUpdate(int32 X, int32 Z, const TArray<FMCSectionLight>& Sky, const TArray<FMCSectionLight>& Block)
{
	const int64 Key = ChunkKey(X, Z); FMCChunk* C = Chunks.Find(Key); if (!C) return; Touched(Key); const auto Take = [](TArray<FMCSectionLight>& To, const TArray<FMCSectionLight>& New) { for (int32 I = 0; I < FMath::Min(To.Num(), New.Num()); ++I) if (New[I].bPresent || New[I].bHasData) To[I] = New[I]; }; Take(C->SkyLight, Sky); Take(C->BlockLight, Block);
	for (const FIntPoint D : { FIntPoint(0, 0), FIntPoint(1, 0), FIntPoint(-1, 0), FIntPoint(0, 1), FIntPoint(0, -1) }) DirtyChunks.Add(ChunkKey(X + D.X, Z + D.Y)); // light reaches over the edge
}

// ---- from blocks to meshes ----

bool W::ShouldSyncRemesh(int64 Key, bool bPlayer) const // the option Chunk Builder: 0 the workers make everything, 1 what the player changes is there in the same frame, 2 also what is close
{
	const int32 How = (int32)GMCOptions.Get(TEXT("prioritizeChunkUpdates")); if (How <= 0) return false; if (bPlayer) return true; const FVector& P = GMCPlayer.Pos; return How == 2 && MeshedOnce.Contains(Key) && FMath::Square(ColumnX(Key) * 16 + 8 - P.X) + FMath::Square(ColumnZ(Key) * 16 + 8 - P.Z) < 768;
}
void W::RemeshChunk(int64 Key) { if (const FMCChunk* C = Chunks.Find(Key)) FinishMeshApply(Key, FMC_BuildChunkMesh(*C, GMCBlockRegistry, *this)); }

void W::EnqueueMeshJob(int64 Key) // the workers get copies that nobody changes any more; all jobs of a moment share them
{
	TSharedPtr<const FMCChunk> Near[9]; for (int32 K = 0; K < 9; ++K) { const int64 N = ChunkKey(ColumnX(Key) + K % 3 - 1, ColumnZ(Key) + K / 3 - 1); TSharedPtr<const FMCChunk>& Copy = FlushCopies.FindOrAdd(N); if (!Copy) { if (const FMCChunk* C = Chunks.Find(N)) Copy = MakeShared<const FMCChunk>(*C); else { FlushCopies.Remove(N); continue; } } Near[K] = Copy; }
	if (Near[4]) GMCMeshJobPoolEnqueue(Key, ColumnX(Key), ColumnZ(Key), ChunkVersions.FindRef(Key), Near, false);
}

void W::FlushDirtyChunks()
{
	if (Light.HasWork()) { TArray<FMCLightEngine::FChanged> Lit; Light.Run(Chunks, FMCEnvironment::Get().HasSkyLight(), DirtyChunks, Lit); for (const auto& C : Lit) Touched(C.Key); }
	const double Now = FPlatformTime::Seconds(); if (!DirtyChunks.Num()) { if (FlushCopies.Num() && Now - LastCopy > 3) FlushCopies.Empty(); return; }
	// From the player outwards, for two milliseconds at most; the rest waits. A new distance makes thousands dirty at once, and each needs copies of nine columns.
	struct FNext { int64 Key, Far; }; TArray<FNext> All; All.Reserve(DirtyChunks.Num()); for (const int64 K : DirtyChunks) if (Chunks.Contains(K)) All.Add({ K, FMath::Square((int64)ColumnX(K) - PlayerChunkX) + FMath::Square((int64)ColumnZ(K) - PlayerChunkZ) }); DirtyChunks.Reset(); All.Sort([](const FNext& A, const FNext& B) { return A.Far < B.Far; });
	bool bTime = true;
	for (const FNext& N : All)
	{
		const bool bPlayer = PlayerChangedRemesh.Contains(N.Key), bReady = MeshedOnce.Contains(N.Key) || HasAllNeighbors(ColumnX(N.Key), ColumnZ(N.Key)); const double* At = LastMeshAt.Find(N.Key); bTime = bTime && FPlatformTime::Seconds() - Now < 0.002;
		if (!bTime || !bReady || (At && !bPlayer && ChunkAway(N.Key) > 4 && Now - *At < 1)) { DirtyChunks.Add(N.Key); continue; } // flowing water and growing plants further away: once a second is enough
		LastMeshAt.Add(N.Key, Now); ++ChunkVersions.FindOrAdd(N.Key); PlayerChangedRemesh.Remove(N.Key); if (ShouldSyncRemesh(N.Key, bPlayer)) RemeshChunk(N.Key); else { LastCopy = Now; EnqueueMeshJob(N.Key); }
	}
}

void W::FinishMeshApply(int64 Key, FMCChunkMeshData&& M)
{
	const FMCChunk* C = Chunks.Find(Key); if (!C || PastGpuRadius(Key) || !GetWorld()) return; const int32 X = ColumnX(Key), Z = ColumnZ(Key);
	{ // the lamps are only looked at while the mesh is packed
		TUniquePtr<FMCLookLamps> Lamps; if (MCLook_On() && !M.Gpu) Lamps = MakeUnique<FMCLookLamps>(X, Z, [this, X, Z](int32 A, int32 B) { return LookChunk(X + A, Z + B); }); const FMCLookLamps::FUse Use(Lamps.Get()); MCMesh_Clear(M, X, Z); MCMesh_ForGpu(M, X, Z);
	}
	if (M.GpuClear || (M.Gpu && M.Gpu->Quads.Num())) Renderable.Add(Key); else Renderable.Remove(Key); const double Since = FadeAt.FindOrAdd(Key, FPlatformTime::Seconds()); AMCChunkActor* A = ChunkActors.FindRef(Key); if (!A && M.Specials.Num()) A = GetOrCreateActor(Key, *C);
	if (A) { A->ShownSince(Since); A->Take(M.Specials); } else MCBlockFx::ChunkMeshed(X, Z, M.Specials);
	FarData.Remove(Key); FarAsked.Remove(Key); FarDone.Remove(Key); if (M.Gpu) SetColumns(Key, M.Gpu, M.GpuClear, FadeStart(Key)); Shown.Add(Key); MeshedOnce.Add(Key); ++MeshedChunks;
}

uint32 W::SectionStatusColor(int64 Key, const TSet<int64>& Scheduled) const { return Renderable.Contains(Key) ? 0xFF00FF00 : Scheduled.Contains(Key) || DirtyChunks.Contains(Key) ? 0xFFFFFF00 : Chunks.Contains(Key) ? 0xFF000000 : 0xFFFF0000; }
void W::SetPlayerChunk(int32 X, int32 Z) { if (X == PlayerChunkX && Z == PlayerChunkZ) return; PlayerChunkX = X; PlayerChunkZ = Z; GMCMeshJobPoolSetPlayerCenter(X, Z); if (GpuRadius < NearRadius()) MeshMissing(); }

AMCChunkActor* W::GetOrCreateActor(int64 Key, const FMCChunk& C)
{
	TObjectPtr<AMCChunkActor>& A = ChunkActors.FindOrAdd(Key); if (A || !GetWorld()) return A; FActorSpawnParameters How; How.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn; AMCChunkActor* New = GetWorld()->SpawnActor<AMCChunkActor>(AMCChunkActor::StaticClass(), FVector(C.ChunkX, C.ChunkZ, 0) * 1600, FRotator::ZeroRotator, How);
	if (New) ChunkActors.Add(Key, New); else ChunkActors.Remove(Key); return New;
}

// ---- the graphics card ----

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
	UWorld* W = GetWorld();
	if (!GpuTerrain.IsValid() && W) { AActor* A = W->SpawnActor<AActor>(); if (!A) return; auto* C = NewObject<UMCTerrainGpuComponent>(A); A->SetRootComponent(C); C->RegisterComponent(); C->SetRole(1); GpuTerrain = C; }
	const auto Clear = [W, this](TWeakObjectPtr<UMCTerrainGpuComponent>& To, int32 Order) { if (To.IsValid() || !GpuTerrain.IsValid()) return; AActor* A = W->SpawnActor<AActor>(); if (!A) return; auto* C = NewObject<UMCTerrainGpuComponent>(A); C->TranslucencySortPriority = Order; A->SetRootComponent(C); C->RegisterComponent(); if (Order == -1) { C->Sorted(true, true); C->SetRole(2); C->SetRole(4); GpuTerrain->Together(C); } else { C->WaterOf(GpuGlass.Get()); C->SetVisibility(false); } To = C; GpuOriginOf.Reset(); }; // the role is for the rays of ULTRA (MCUltra.h)
	Clear(GpuGlass, -1); if (GpuGlass.IsValid()) Clear(GpuWater, -2);
	if (!GpuTerrain.IsValid() || Distance <= 0) return; static int32 Atlas = -1; static TWeakObjectPtr<UMCTerrainGpuComponent> Of;
	const bool bLook = MCLook_On() && MCLook_Terrain(0); static int32 LookVer = -1; if (LookVer != MCLook_Version() * 2 + bLook) { LookVer = MCLook_Version() * 2 + bLook; Of.Reset(); GpuOriginOf.Reset(); } // the realistic look brings materials of its own
	static TWeakObjectPtr<UMCTerrainGpuComponent> LitOne; if (bLook) { GpuTerrain->SetLit(true, MCLook_LightDirection()); LitOne = GpuTerrain; } else if (LitOne.IsValid()) { LitOne->SetLit(false); LitOne.Reset(); }
	if (Atlas != MCAtlasVersion() || Of != GpuTerrain) if (UMaterialInterface* M = bLook ? MCLook_Terrain(0) : MCTerrainMaterial(0)) { Atlas = MCAtlasVersion(); Of = GpuTerrain; GpuTerrain->SetTerrainMaterial(M, MCAtlas().W, MCAtlas().H); }
	if (GpuGlass.IsValid()) { GpuGlass->Sorted(!bLook, true); if (const bool bDepth = !bLook && !MCOutline_Active(); GpuGlass->bRenderCustomDepth != bDepth) GpuGlass->SetRenderCustomDepth(bDepth); } /* in Java water and glass write depth, so the clouds, rain and particles that are drawn after them are not seen behind them: their materials compare with the custom depth */ // the water of the realistic look is not blended: GpuWater draws it out of the same columns, so a change of the preset needs no new meshes
	static int32 WaterLook = -1; static int32 WaterAtlas = -1; static TWeakObjectPtr<UMCTerrainGpuComponent> WaterOf; if (GpuWater.IsValid() && GpuGlass.IsValid() && (WaterAtlas != MCAtlasVersion() || WaterOf != GpuWater || WaterLook != LookVer)) if (UMaterialInterface* M = MCTerrainMaterial(1)) { WaterAtlas = MCAtlasVersion(); WaterOf = GpuWater; WaterLook = LookVer; for (UMCTerrainGpuComponent* G : { GpuWater.Get(), GpuGlass.Get() }) G->SetTerrainMaterial(bLook ? MCLook_Terrain(G == GpuWater.Get() ? 1 : 2) : M, MCAtlas().W, MCAtlas().H); }
	const auto Mid = [](int32 C) { return FMath::RoundToInt32(C / 64.0) * 64; }; // the card counts in floats from here, so the place moves with the player
	if (const FIntVector O(Mid(PlayerChunkX), 0, Mid(PlayerChunkZ)); O != GpuOrigin || GpuOriginOf != GpuTerrain) { GpuOrigin = O; GpuOriginOf = GpuTerrain; for (UMCTerrainGpuComponent* G : { GpuTerrain.Get(), GpuWater.Get(), GpuGlass.Get() }) if (G) { G->SetOrigin(O); G->GetOwner()->SetActorLocation(FVector(O.X * 1600.0, O.Z * 1600.0, 0.0)); } }
	{ static TAutoConsoleVariable<int32> Hide(TEXT("mc.terrain.hide"), 0, TEXT("Test: 1 hides the solid blocks of the graphics card's terrain, 2 its water, 4 its glass")); int32 Bit = 1; const int32 Off = Hide.GetValueOnGameThread(); /* ULTRA draws the water by rays where it can; the material leaves these places out (MCUltra_Ready) */ for (UMCTerrainGpuComponent* G : { GpuTerrain.Get(), GpuWater.Get(), GpuGlass.Get() }) { const bool bOn = !(Off & Bit) && (Bit != 2 || bLook); if (G && G->GetVisibleFlag() != bOn) G->SetVisibility(bOn); Bit *= 2; } }
	TickGraphicsMemory(); const float DrawTo = Ghosts.Num() ? (FMath::Max(NearRadius(), FarRadius()) + 3) * 16.0f : 1e6f; GpuTerrain->SetDrawDistance(DrawTo, (float)GMCOptions.Get(TEXT("chunkSectionFadeInTime"))); for (UMCTerrainGpuComponent* G : { GpuWater.Get(), GpuGlass.Get() }) if (G) G->SetDrawDistance(DrawTo, (float)GMCOptions.Get(TEXT("chunkSectionFadeInTime"))); // the columns that are too far are taken away with their actors
	static double Next = 0.0; if (const double Now = FPlatformTime::Seconds(); Now >= Next) { Next = Now + 5.0; const FMCGpuStats S = GpuTerrain->Stats(), Cl = GpuGlass.IsValid() ? GpuGlass->Stats() : FMCGpuStats(); UE_LOG(LogMCUnreal, Log, TEXT("GPUTERRAIN: %d columns, %d quads, %d of %d clusters drawn, %.0f MB in %d blocks, %d refused, radius %d of %d, card %.0f of %.0f MB, water %d columns, glass %d, %d quads and orders, %d clusters drawn in order"), S.Columns, S.Quads, S.Drawn, S.Clusters, S.VertexBytes / 1048576.0, S.Pools, S.Refused, FMath::Min(GpuRadius, WantedRadius()), WantedRadius(), MCVideoMemory().Used / 1048576.0, MCGraphicsMemoryLimit() / 1048576.0, Cl.WaterColumns, Cl.GlassColumns, Cl.Quads, Cl.Drawn); }
}

double UMCWorldManager::FadeStart(int64 Key) const { const double* F = FadeAt.Find(Key); return F && FPlatformTime::Seconds() - *F < GMCOptions.Get(TEXT("chunkSectionFadeInTime")) ? *F : -1.0; }
float UMCWorldManager::ChunkVisibility(int64 Key) const { if (!Chunks.Contains(Key)) return 0.0f; const double F = FadeStart(Key); return F < 0.0 ? 1.0f : (float)((FPlatformTime::Seconds() - F) / FMath::Max(GMCOptions.Get(TEXT("chunkSectionFadeInTime")), 1e-6)); }
AMCChunkActor* UMCWorldManager::NeedChunkActor(int64 Key) { if (AMCChunkActor* A = ChunkActors.FindRef(Key)) return A; const FMCChunk* C = Shown.Contains(Key) ? Chunks.Find(Key) : nullptr; AMCChunkActor* A = C ? GetOrCreateActor(Key, *C) : nullptr; if (A) A->ShownSince(FadeAt.FindRef(Key)); return A; }

// ---- cracks that other players make ----

TMap<int32, W::FMCRemoteCrackEntry> W::GRemoteCracks;

void W::RecordBlockDestruction(int32 Who, int32 X, int32 Y, int32 Z, int32 Stage) { if (Stage < 0 || Stage > 9) GRemoteCracks.Remove(Who); else GRemoteCracks.Add(Who, { X, Y, Z, Stage, FMCEnvironment::Get().GetGameTime() }); }

void W::TickRemoteCracks(const FVector& Cam) // those within 32 blocks; of several at one place the deepest
{
	if (!GRemoteCracks.Num() && !AppliedRemoteCracks.Num()) return; const int64 Now = FMCEnvironment::Get().GetGameTime(); const FVector Eye(Cam.X / 100, Cam.Z / 100, -Cam.Y / 100); TMap<int64, TArray<AMCChunkActor::FMCRemoteCrack>> Want;
	for (auto It = GRemoteCracks.CreateIterator(); It; ++It)
	{
		const FMCRemoteCrackEntry& E = It->Value; if (Now - E.UpdatedTick > 400) { It.RemoveCurrent(); continue; } if (FVector::DistSquared(FVector(E.BX, E.BY, E.BZ) + 0.5, Eye) > 32 * 32) continue; auto& L = Want.FindOrAdd(ChunkKey(E.BX >> 4, E.BZ >> 4));
		if (auto* Same = L.FindByPredicate([&E](const auto& C) { return C.X == E.BX && C.Y == E.BY && C.Z == E.BZ; })) Same->Stage = FMath::Max(Same->Stage, E.Progress); else { auto& C = L.AddDefaulted_GetRef(); C.X = E.BX; C.Y = E.BY; C.Z = E.BZ; C.Stage = E.Progress; }
	}
	for (auto It = AppliedRemoteCracks.CreateIterator(); It; ++It) if (!Want.Contains(It->Key)) { if (AMCChunkActor* A = ChunkActors.FindRef(It->Key)) A->SetRemoteCracks({}); It.RemoveCurrent(); }
	for (auto& P : Want) if (auto& Has = AppliedRemoteCracks.FindOrAdd(P.Key); Has != P.Value) { Has = P.Value; if (AMCChunkActor* A = NeedChunkActor(P.Key)) A->SetRemoteCracks(P.Value); }
}

// ---- every frame ----

void W::Prepare(APlayerController* PC) // once, a moment after the start
{
	UWorld* const World = GetWorld(); if (ULocalPlayer* L = GEngine ? GEngine->GetFirstGamePlayer(World) : nullptr; L && L->PlayerController != PC) // the engine makes a player controller of its own beside ours and would show the picture of that one
	{
		APlayerController* Other = L->PlayerController; PC->SetPlayer(L); if (Other) { if (APawn* Body = Other->GetPawn()) Body->Destroy(); Other->Destroy(); }
	}
	if (GEngine && GEngine->GameViewport) { FEngineShowFlags& F = GEngine->GameViewport->EngineShowFlags; F.SetTonemapper(false); F.SetEyeAdaptation(false); } // Minecraft's colours are finished colours: no film look, and no eye that gets used to the dark
	FActorSpawnParameters How; How.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	if (APostProcessVolume* V = World->SpawnActor<APostProcessVolume>(APostProcessVolume::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, How))
	{
		V->bUnbound = V->bEnabled = true; V->Priority = 100; FPostProcessSettings& S = V->Settings; S.bOverride_AutoExposureMethod = S.bOverride_AutoExposureApplyPhysicalCameraExposure = S.bOverride_AutoExposureBias = S.bOverride_AutoExposureMinBrightness = S.bOverride_AutoExposureMaxBrightness = true;
		S.AutoExposureMethod = EAutoExposureMethod::AEM_Manual; S.AutoExposureApplyPhysicalCameraExposure = false; S.AutoExposureBias = S.AutoExposureMinBrightness = S.AutoExposureMaxBrightness = 0;
	}
	MCSkyRenderer::SpawnForWorld(World);
}

void W::CullFar(int32 R) // only after a step into another column or with another distance: what is too far away loses its actor and its mesh
{
	if (R > DrawnR) MeshMissing(); DrawnR = R; if (CullR == R && CullX == PlayerChunkX && CullZ == PlayerChunkZ) return; CullR = R; CullX = PlayerChunkX; CullZ = PlayerChunkZ; const auto Past = [this, R](int64 Key) { return ChunkAway(Key) > R + 1; };
	for (auto It = ChunkActors.CreateIterator(); It; ++It) if (Past(It->Key)) { if (It->Value) It->Value->Destroy(); It.RemoveCurrent(); } for (auto It = FadeAt.CreateIterator(); It; ++It) if (Past(It->Key)) It.RemoveCurrent();
	for (auto It = Shown.CreateIterator(); It; ++It) { const int64 Key = *It; if (!Past(Key)) continue; It.RemoveCurrent(); if (FarDone.Contains(Key)) continue; if (Chunks.Contains(Key) && FarRadius() && FarInside(Key, FarRadius() + 2)) FarLeft.Add(Key); else DropColumn(Key); } // a far one from now on: its mesh stays until the one without caves is there
}

void W::TickWorld(float Seconds)
{
	UWorld* const World = GetWorld(); if (!World) return; const double Begin = FPlatformTime::Seconds(); { CSV_SCOPED_TIMING_STAT_EXCLUSIVE(MCFlush); FlushDirtyChunks(); } const double Flushed = FPlatformTime::Seconds(); Age += Seconds; APlayerController* const PC = World->GetFirstPlayerController(); if (!bPrepared && PC && Age >= 0.1) { bPrepared = true; Prepare(PC); }
	TickRemoteCracks(PC && PC->PlayerCameraManager ? PC->PlayerCameraManager->GetCameraLocation() : FVector::ZeroVector);
	static const bool bTest = FParse::Param(FCommandLine::Get(), TEXT("mcnoinput")); if (UGameViewportClient* V = bTest && GEngine ? GEngine->GameViewport : nullptr) { FVector2D Size(0, 0); V->GetViewportSize(Size); if (Size.X < 426 || Size.Y < 240) { const FIntPoint Usual(1280, 720); V->SetDisplayConfiguration(&Usual, EWindowMode::Windowed); } } // the window of a test must not get lost; the player's keeps its size

	{ CSV_SCOPED_TIMING_STAT_EXCLUSIVE(MCFar); TickFar(); } CSV_SCOPED_TIMING_STAT_EXCLUSIVE(MCWorld);
	GMCMeshJobPoolDrainResults(2.0, [this](int64 Key, int32 Version, FMCChunkMeshData&& M) { if (M.bFar) FarApply(Key, Version, MoveTemp(M)); else if (ChunkVersions.FindRef(Key) == Version) FinishMeshApply(Key, MoveTemp(M)); }); // an older one than the last asked for is left
	TickGpuTerrain(1); CullFar(FMath::Min(NearRadius(), GpuRadius)); if (UMCTerrainGpuComponent::FacesFull()) { RemeshAll(); FarAgain(); } // the tables of shapes and shades (MCTerrainFaces.h), after a very long way through ever new land
	int32 Waiting, Running, Ready, Dropped, Built; if (Begin >= HealAt) { HealAt = Begin + 2; GMCMeshJobPoolStats(Waiting, Running, Ready, Dropped, Built); if (Waiting + Ready < 200) MeshMissing(); } // a hole never stays, whatever made it

	GTickSamples.Add((float)((FPlatformTime::Seconds() - Flushed) * 1000)); if ((StatsAccum += Seconds) < 5) return; StatsAccum = 0; GTickSamples.Sort(); const int32 N = GTickSamples.Num(); GMCMeshJobPoolStats(Waiting, Running, Ready, Dropped, Built);
	UE_LOG(LogMCUnreal, Log, TEXT("World: %d chunks stored, %d meshed, %d queued, %d actors, %d shown"), Chunks.Num(), MeshedChunks, DirtyChunks.Num(), ChunkActors.Num(), Shown.Num());
	UE_LOG(LogMCUnreal, Log, TEXT("GTICK n=%d p50=%.2f p99=%.2f max=%.2f ms (TickWorld body, game thread)"), N, GTickSamples[N / 2], GTickSamples[FMath::Min(N - 1, N * 99 / 100)], GTickSamples.Last()); GTickSamples.Reset();
	UE_LOG(LogMCUnreal, Log, TEXT("MESHJOB depth=%d running=%d results=%d dropped=%d builds=%d"), Waiting, Running, Ready, Dropped, Built);
}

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

bool W::HasFarGlass() const { return GpuGlass.IsValid() && GpuGlass->Stats().GlassColumns > 0; }
