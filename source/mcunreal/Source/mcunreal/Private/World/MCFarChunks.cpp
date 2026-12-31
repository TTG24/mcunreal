#include "World/MCWorldManager.h"
#include "Engine/World.h"
#include "Misc/Compression.h"
#include "MCUnreal.h"
#include "MCTerrainGpu.h"
#include "Net/MCConnection.h"
#include "Net/MCLanShare.h"
#include "Net/MCOwnServer.h"
#include "Net/MCServerPacks.h"
#include "Player/MCOptions.h"
#include "Render/MCChunkActor.h"
#include "Sound/MCSoundLoops.h"
#include "Thread/MeshJobPool.h"
#include <atomic>

bool MCFarSender() { return GMCServerPacks.ServerKey == MCOwnWorldKey(); } // our own server: it sends chunks beyond the normal distance
int32 MCFarDistance() // chunks; 0 = nothing beyond the normal distance
{
	static FMCSettle Slider; const int32 Want = MCSettled((int32)GMCOptions.Get(TEXT("renderDistance")), Slider); return Want > 32 && GMCMeshPoolEnabled() && MCFarSender() ? FMath::Min(Want, 128) : 0;
}

int32 UMCWorldManager::NearRadius() const { const UMCConnection* C = MCSound_Connection(); return FMath::Max(2, C && C->JoinGameChunkRadius > 0 ? FMath::Min(MCRenderDistanceOption(), C->JoinGameChunkRadius) : MCRenderDistanceOption()); }
int32 UMCWorldManager::FarRadius() const { const int32 F = FMath::Min(MCFarDistance(), GpuRadius); return F > NearRadius() ? F : 0; }
bool UMCWorldManager::FarInside(int64 Key, int32 R) const { const int64 X = (int32)(Key >> 32) - PlayerChunkX, Z = (int32)(Key & 0xFFFFFFFF) - PlayerChunkZ; return X * X + Z * Z <= (int64)R * R; }

void UMCWorldManager::FarReset() // a new world: everything goes, and what is forgotten now does not become a far chunk
{
	Ghosts.Reset(); HoldR = HoldWas = 0; FarData.Reset(); FarDone.Reset(); FarAsked.Reset(); Shown.Reset(); bFarHold = true; if (GpuTerrain.IsValid()) GpuTerrain->Clear(); if (GpuGlass.IsValid()) GpuGlass->Clear(); ++FarEpoch;
}

void UMCWorldManager::FarAgain() { if (FarRadius() && FarDone.Num()) MCOwnServer::Say(TEXT("@far again")); }

void UMCWorldManager::AddFarChunk(FMCChunk&& Chunk)
{
	const int64 Key = ChunkKey(Chunk.ChunkX, Chunk.ChunkZ); const int32 R = FarRadius(); if (!R || !FarInside(Key, R + 2) || Chunks.Contains(Key)) return;
	FarDone.Remove(Key); FarAsked.Remove(Key); FarData.Add(Key, MakeShared<const FMCChunk>(MoveTemp(Chunk))); FarAround(Key);
}

// A chunk of the normal distance goes out of sight: its mesh stays until the one without caves is there. false = it is not to become a far chunk.
bool UMCWorldManager::FarKeep(int64 Key)
{
	const int32 R = FarRadius(); const FMCChunk* C = Chunks.Find(Key); if (!R || bFarHold || !C || !FarInside(Key, R + 2)) return false;
	FarDone.Remove(Key); FarAsked.Remove(Key); FarData.Add(Key, CopyOf(Key)); FarLeft.Add(Key); return true;
}

TSharedPtr<const FMCChunk> UMCWorldManager::CopyOf(int64 Key) { if (const auto* Has = FlushCopies.Find(Key)) if (*Has) return *Has; const FMCChunk* C = Chunks.Find(Key); if (!C) return nullptr; LastCopy = FPlatformTime::Seconds(); return FlushCopies.Add(Key, MakeShared<const FMCChunk>(*C)); } // one copy for all that need it, until the chunk changes

void UMCWorldManager::FarAround(int64 Key) { const int32 X = (int32)(Key >> 32), Z = (int32)(Key & 0xFFFFFFFF); for (int32 dZ = -1; dZ <= 1; ++dZ) for (int32 dX = -1; dX <= 1; ++dX) FarTry(ChunkKey(X + dX, Z + dZ)); }

void UMCWorldManager::FarTry(int64 Key) // makes the mesh when all neighbours are known; one whose blocks are gone already counts as air
{
	if (FarAsked.Contains(Key) || Shown.Contains(Key)) return; const TSharedPtr<const FMCChunk>* Own = FarData.Find(Key); const FMCChunk* Near = Own ? nullptr : Chunks.Find(Key); if (!Own && !Near) return;
	if (Near && ChunkAway(Key) <= FMath::Min(NearRadius(), GpuRadius) + 1 && HasAllNeighbors((int32)(Key >> 32), (int32)(Key & 0xFFFFFFFF))) return; // it gets its normal mesh. Farther away that one is taken off again (TickWorld), also if the server still counts the chunk as a normal one: until 2026-12-27 nobody made a mesh then, a hole for good
	const int32 X = (int32)(Key >> 32), Z = (int32)(Key & 0xFFFFFFFF); TArray<TSharedPtr<const FMCChunk>> N; N.SetNum(9);
	for (int32 i = 0; i < 9; ++i) { const int64 K = ChunkKey(X + i % 3 - 1, Z + i / 3 - 1); if (!FarData.Contains(K) && !Chunks.Contains(K) && !FarDone.Contains(K)) return; }
	for (int32 i = 0; i < 9; ++i) { const int64 K = ChunkKey(X + i % 3 - 1, Z + i / 3 - 1); if (const TSharedPtr<const FMCChunk>* D = FarData.Find(K)) N[i] = *D; else N[i] = CopyOf(K); }
	FarAsked.Add(Key); GMCMeshJobPoolEnqueue(Key, X, Z, FarEpoch, N.GetData(), true);
}

void UMCWorldManager::FarApply(int64 Key, int32 Epoch, FMCChunkMeshData&& Mesh)
{
	if (Epoch != FarEpoch || !FarAsked.Contains(Key) || Shown.Contains(Key) || !Mesh.Gpu) return; const int32 R = FarRadius(); if (!R || !FarInside(Key, R + 2)) { FarAsked.Remove(Key); return; }
	const bool bFirst = !FadeAt.Contains(Key); FadeAt.Remove(Key); if (AMCChunkActor* A = ChunkActors.FindRef(Key)) { A->Destroy(); } ChunkActors.Remove(Key); FarDone.Add(Key);
	const double Fade = bFirst ? FPlatformTime::Seconds() : -1.0; SetColumns(Key, Mesh.Gpu, Mesh.GpuClear, Fade);
	const int32 X = (int32)(Key >> 32), Z = (int32)(Key & 0xFFFFFFFF);
	for (int32 i = 0; i < 9; ++i) // blocks that no mesh needs any more
	{
		const int32 AX = X + i % 3 - 1, AZ = Z + i / 3 - 1; if (!FarData.Contains(ChunkKey(AX, AZ))) continue; bool bNeeded = false;
		for (int32 k = 0; k < 9 && !bNeeded; ++k) { const int64 K = ChunkKey(AX + k % 3 - 1, AZ + k / 3 - 1); bNeeded = !FarDone.Contains(K) && !Shown.Contains(K); }
		if (!bNeeded) FarData.Remove(ChunkKey(AX, AZ));
	}
}

extern std::atomic<int64> GFarQuads[3];
static int64 FarBytes(const FMCChunk& C) { int64 B = sizeof(C); for (const FMCSection& S : C.Sections) B += S.Storage.GetAllocatedSize() + S.Palette.GetAllocatedSize() + sizeof(S); for (const FMCSection& S : C.Biomes) B += S.Storage.GetAllocatedSize() + sizeof(S); for (const auto* L : { &C.SkyLight, &C.BlockLight }) for (const FMCSectionLight& S : *L) B += S.Data.GetAllocatedSize() + sizeof(S); return B; }

// mc.world.memory: what the stored chunks take, and how small they become when packed
void UMCWorldManager::ReportMemory() const
{
	for (const auto* M : { &Chunks, (const TMap<int64, FMCChunk>*)nullptr }) if (M)
	{
		int64 Blocks = 0, Slack = 0, Biomes = 0, Lights = 0, Heights = 0, Frame = 0, Packed = 0; int32 ByBits[17] = {}, NLight = 0, NSections = 0, Tried = 0; TArray<uint8> All, Small;
		for (const auto& P : *M)
		{
			const FMCChunk& C = P.Value; Frame += sizeof(C) + C.Sections.GetAllocatedSize() + C.Biomes.GetAllocatedSize() + C.SkyLight.GetAllocatedSize() + C.BlockLight.GetAllocatedSize(); All.Reset(); const bool bTry = Tried < 400;
			for (const FMCSection& S : C.Sections) { ++NSections; ++ByBits[S.bSingle ? 0 : FMath::Min<int32>(S.StorageBits, 16)]; Blocks += S.Storage.Num() * 8 + S.Palette.Num() * 4; Slack += S.Storage.GetAllocatedSize() + S.Palette.GetAllocatedSize() - S.Storage.Num() * 8 - S.Palette.Num() * 4; if (bTry) All.Append((const uint8*)S.Storage.GetData(), S.Storage.Num() * 8); }
			for (const FMCSection& S : C.Biomes) Biomes += S.Storage.GetAllocatedSize() + S.Palette.GetAllocatedSize(); for (const auto& H : C.HeightmapsByType) Heights += H.GetAllocatedSize();
			for (const auto* L : { &C.SkyLight, &C.BlockLight }) for (const FMCSectionLight& S : *L) if (S.Data.Num()) { ++NLight; Lights += S.Data.GetAllocatedSize(); if (bTry) All.Append(S.Data); }
			if (bTry) { ++Tried; int64 To = FCompression::CompressMemoryBound(NAME_Oodle, All.Num()); Small.SetNumUninitialized(To, EAllowShrinking::No); int32 Got = (int32)To; if (All.Num() && FCompression::CompressMemory(NAME_LZ4, Small.GetData(), Got, All.GetData(), All.Num())) Packed += Got; else Packed += All.Num(); }
		}
		FString Bits; for (int32 i = 0; i < 17; ++i) if (ByBits[i]) Bits += FString::Printf(TEXT(" %d:%d"), i, ByBits[i]);
		UE_LOG(LogMCUnreal, Log, TEXT("CHUNKMEM: %d chunks, blocks %lld KB (+%lld unused), biomes %lld, light %lld in %d sections, heights %lld, frames %lld; sections by bits:%s; LZ4: %lld KB a chunk"), M->Num(), Blocks >> 10, Slack >> 10, Biomes >> 10, Lights >> 10, NLight, Heights >> 10, Frame >> 10, *Bits, Tried ? (Packed / Tried) >> 10 : 0);
	}
}
static FAutoConsoleCommandWithWorld GMCWorldMemory(TEXT("mc.world.memory"), TEXT("what the stored chunks take"), FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* W) { if (const UMCWorldManager* M = W ? W->GetSubsystem<UMCWorldManager>() : nullptr) M->ReportMemory(); }));

void UMCWorldManager::TickFar() // once a frame, before the meshes are taken over
{
	const int32 R = FarRadius(); bFarHold = false; static double Next = 0.0; TickGhosts(); struct FHole { int32 D, X, Z; const TCHAR* Why; }; static TArray<FHole> Holes; static int32 No = 0, Data2 = 0, Asked = 0, Row = MAX_int32, Hx = 0, Hz = 0, Hr = -1;
	if (const double Now = FPlatformTime::Seconds(); R && Now >= Next) { Next = Now + 5.0; int64 B = 0; for (const auto& D : FarData) B += FarBytes(*D.Value); const FMCGpuStats W = GpuGlass.IsValid() ? GpuGlass->Stats() : FMCGpuStats(); UE_LOG(LogMCUnreal, Log, TEXT("FARCHUNKS: %d with blocks (%.0f MB), %d asked, %d done, water and glass %d quads in %d columns, %d normal chunks; made: %.1f M walls, %.1f M floors, %.1f M plants"), FarData.Num(), B / 1048576.0, FarAsked.Num(), FarDone.Num(), W.Quads, W.Columns, Chunks.Num(), GFarQuads[0] / 1e6, GFarQuads[1] / 1e6, GFarQuads[2] / 1e6);
		// What lies inside the distance but is not drawn, nearest first, and why. When nothing has moved for two looks, the server is asked for the missing ones again: whatever lost a chunk, no hole stays.
		Holes.Reset(); No = Data2 = Asked = 0; Row = -R + 2; Hx = PlayerChunkX; Hz = PlayerChunkZ; Hr = R;
	}
	if (R && Hr == R && Row <= R - 2) // sixteen rows a picture: all 50,000 places at once were a stutter every five seconds
	{
		const int32 First = Row; Row = FMath::Min(Row + 16, R - 1); for (int32 z = First; z < Row; ++z) for (int32 x = -R + 2; x <= R - 2; ++x) if (x * x + z * z <= (R - 2) * (R - 2))
		{
			const int64 K = ChunkKey(Hx + x, Hz + z); if (FarDone.Contains(K) || Shown.Contains(K)) continue; const bool bAsked = FarAsked.Contains(K), bData = FarData.Contains(K) || Chunks.Contains(K);
			(bAsked ? Asked : bData ? Data2 : No)++; Holes.Add({ x * x + z * z, x, z, bAsked ? TEXT("asked") : bData ? TEXT("blocks") : TEXT("nothing") });
		}
		static uint32 Last = 0; static int32 Same = 0; uint32 Hash = 0; const bool bAll = Row > R - 2; if (bAll && Holes.Num())
		{
			Holes.Sort([](const FHole& A, const FHole& B) { return A.D < B.D; }); FString Some; for (int32 i = 0; i < FMath::Min(12, Holes.Num()); ++i) Some += FString::Printf(TEXT(" (%d,%d %s)"), Holes[i].X, Holes[i].Z, Holes[i].Why);
			UE_LOG(LogMCUnreal, Log, TEXT("FARMISSING: %d not received, %d with blocks, %d asked, nearest:%s"), No, Data2, Asked, *Some);
			Hash = HashCombine(HashCombine(GetTypeHash(Holes.Num()), GetTypeHash(FarDone.Num())), HashCombine(GetTypeHash(FarData.Num()), GetTypeHash(ChunkKey(Hx, Hz)))); if (!Hash) Hash = 1;
		}
		if (bAll) { Same = Hash && Hash == Last ? Same + 1 : 0; Last = Hash; }
		if (bAll && Same >= 2 && MCOwnServer::Linked())
		{
			Same = 0; TSet<int64> Need; FString Line = TEXT("@far need");
			for (const FHole& H : Holes) { for (int32 i = 0; i < 9 && Need.Num() < 400; ++i) { const int32 X = Hx + H.X + i % 3 - 1, Z = Hz + H.Z + i / 3 - 1; const int64 K = ChunkKey(X, Z); if (!FarInside(K, R) || FarData.Contains(K) || Chunks.Contains(K) || FarDone.Contains(K) || Need.Contains(K)) continue; Need.Add(K); Line += FString::Printf(TEXT(" %d %d"), X, Z); } if (Need.Num() >= 400) break; }
			if (Line.Len() > 1300) Line = TEXT("@far need"); // the console link takes 1460 bytes
			if (Need.Num()) MCOwnServer::Say(Line); else for (const FHole& H : Holes) FarTry(ChunkKey(Hx + H.X, Hz + H.Z));
			UE_LOG(LogMCUnreal, Log, TEXT("FARMISSING: asked the server for %d chunks again"), Need.Num());
		} }
	for (const int64 Key : FarLeft) FarAround(Key); FarLeft.Reset(); // all chunks that were forgotten together are in FarData now
	MCOwnServer::Far(R); // told to every server anew: FarSaid outlived the server it was said to, and after coming back into a world nothing beyond 32 chunks came until the option was changed
	if (R == FarPrunedR && PlayerChunkX == FarPrunedX && PlayerChunkZ == FarPrunedZ) return; FarPrunedR = R; FarPrunedX = PlayerChunkX; FarPrunedZ = PlayerChunkZ;
	// After a step into the next chunk only the edge of the old circle can have come to lie outside: these few hundred places are looked at. All of them (three lists, 90,000 at 128 chunks, 3 ms) after a jump, and now and then
	static int32 WasX = 0, WasZ = 0, WasR = -1; static double Whole = 0; const int32 Lx = WasX, Lz = WasZ; const double Clock = FPlatformTime::Seconds(); const bool bStep = R > 8 && R == WasR && FMath::Abs(PlayerChunkX - Lx) <= 4 && FMath::Abs(PlayerChunkZ - Lz) <= 4 && Clock < Whole; WasX = PlayerChunkX; WasZ = PlayerChunkZ; WasR = R; if (!bStep) Whole = Clock + 60;
	if (bStep)
	{
		const int32 Q = R + 2; for (int32 z = -Q; z <= Q; ++z)
		{
			const int32 Half = (int32)FMath::Sqrt((float)(Q * Q - z * z)) + 1; const auto Look = [&](int32 X) { const int64 K = ChunkKey(X, Lz + z); if (FarInside(K, Q)) return; if (FarDone.Remove(K) && !Shown.Contains(K)) DropColumn(K); if (FarAsked.Remove(K) && !Chunks.Contains(K)) GMCMeshJobPoolPruneChunk(K); if (FarData.Contains(K)) { if (!Chunks.Contains(K)) DropColumn(K); FarData.Remove(K); } };
			const int32 New = Q * Q - FMath::Square(Lz + z - PlayerChunkZ), In = New < 0 ? -1 : (int32)FMath::Sqrt((float)New), From = PlayerChunkX - In + 1, To = PlayerChunkX + In - 1; for (int32 X = Lx - Half; X <= Lx + Half; ++X) { if (In >= 0 && X >= From && X < To) X = FMath::Min(To, Lx + Half); Look(X); }
		}
		return;
	}
	const auto Out = [this, R](int64 K) { return !R || !FarInside(K, R + 2); };
	for (auto It = FarDone.CreateIterator(); It; ++It) if (Out(*It)) { if (!Shown.Contains(*It)) DropColumn(*It); It.RemoveCurrent(); }
	for (auto It = FarAsked.CreateIterator(); It; ++It) if (Out(*It)) { if (!Chunks.Contains(*It)) GMCMeshJobPoolPruneChunk(*It); It.RemoveCurrent(); }
	for (auto It = FarData.CreateIterator(); It; ++It) if (Out(It.Key())) { if (!Chunks.Contains(It.Key()) && !FarDone.Contains(It.Key())) DropColumn(It.Key()); It.RemoveCurrent(); } // it still showed its mesh as a normal chunk
}

// The one way in which a column gets onto the card or off it: ground, water and glass always together, in the same picture (UMCTerrainGpuComponent::Together). null: it goes.
void UMCWorldManager::SetColumns(int64 Key, TSharedPtr<FMCGpuColumn> Ground, TSharedPtr<FMCGpuColumn> Clear, double Fade) { Ghosts.Remove(Key); if (!GpuTerrain.IsValid() || !GpuGlass.IsValid()) TickGpuTerrain(0); if (Ground) Ground->bWet = Clear && Clear->WaterClusters > 0; if (GpuGlass.IsValid()) GpuGlass->SetColumn(Key, MoveTemp(Clear), Fade); if (GpuTerrain.IsValid()) GpuTerrain->SetColumn(Key, MoveTemp(Ground), Fade); }

// The distance was made smaller, by the slider or by a graphics preset, which brings one of its own (8, 16, 32 chunks): what lies beyond is only no longer drawn (SetDrawDistance), and when the old distance is chosen again within
// two minutes, all of it is there at once and stays until its new mesh comes. Until 2026-12-27 it was thrown away, and 128 chunks took two minutes to come back.
void UMCWorldManager::DropColumn(int64 Key) { if (GpuRadius >= WantedRadius() && FarInside(Key, FMath::Max(HoldR, HoldWas) + 2)) Ghosts.Add(Key); else SetColumns(Key, nullptr, nullptr); }
void UMCWorldManager::TickGhosts()
{
	const int32 W = FMath::Max(NearRadius(), FarRadius()); const double Now = FPlatformTime::Seconds(); if (W < HoldWas) { HoldR = FMath::Max(HoldR, HoldWas); HoldUntil = Now + 120.0; } if (W >= HoldR || Now > HoldUntil) HoldR = 0; HoldWas = W; if (!Ghosts.Num()) return;
	static double Next = 0.0; if (Now < Next) return; Next = Now + 0.5; const bool bRoom = GpuRadius >= WantedRadius(); const int32 Keep = FMath::Max(HoldR, W) + 2; TArray<int64> Out; for (const int64 K : Ghosts) if (!bRoom || !FarInside(K, Keep) || Shown.Contains(K) || FarDone.Contains(K)) Out.Add(K);
	for (const int64 K : Out) { if (Shown.Contains(K) || FarDone.Contains(K)) Ghosts.Remove(K); else SetColumns(K, nullptr, nullptr); }
}

bool MCTrackedChunk(int32 DX, int32 DZ, int32 Radius) { const int64 X = FMath::Max(0, FMath::Abs(DX) - 2), Z = FMath::Max(0, FMath::Abs(DZ) - 2); return X * X + Z * Z < (int64)Radius * Radius; }
