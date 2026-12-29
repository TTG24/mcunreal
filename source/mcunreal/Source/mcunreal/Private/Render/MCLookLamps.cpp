// MCLookLamps.cpp: see MCLookLamps.h.
#include "Render/MCLookLamps.h"
#include "Async/Async.h"
#include "MCTerrainGpu.h"
#include "MCLitVoxel.h"
#include "Net/MCChunk.h"
#include "Render/MCLook.h"
#include "Render/MCTextureUtil.h"
#include "World/MCBlockRegistry.h"
#include "World/MCModels.h"
#include "World/MCWorldManager.h"

static uint8 HueOf(uint32 State) // the colour of a lamp by its name; the first word that fits counts
{
	static std::atomic<uint8> Table[65536] = {}; if (State >= 65536) return 0; if (!Table[State])
	{
		struct FWord { const TCHAR* In; float R, G, B; }; static const FWord Words[] = { { TEXT("soul_"), 0.16f, 0.72f, 1.0f }, { TEXT("redstone_lamp"), 1.0f, 0.45f, 0.18f }, { TEXT("redstone"), 1.0f, 0.10f, 0.04f }, { TEXT("copper_torch"), 0.30f, 1.0f, 0.42f }, { TEXT("copper_wall_torch"), 0.30f, 1.0f, 0.42f }, { TEXT("copper_fire"), 0.30f, 1.0f, 0.42f }, { TEXT("copper_lantern"), 0.30f, 1.0f, 0.42f }, { TEXT("lava"), 1.0f, 0.34f, 0.07f }, { TEXT("magma"), 1.0f, 0.34f, 0.07f }, { TEXT("fire"), 1.0f, 0.42f, 0.12f },
			{ TEXT("sea_lantern"), 0.62f, 0.90f, 1.0f }, { TEXT("conduit"), 0.40f, 0.88f, 1.0f }, { TEXT("beacon"), 0.70f, 0.95f, 1.0f }, { TEXT("sea_pickle"), 0.70f, 1.0f, 0.55f }, { TEXT("glow_lichen"), 0.55f, 0.90f, 0.75f }, { TEXT("glowstone"), 1.0f, 0.70f, 0.30f }, { TEXT("shroomlight"), 1.0f, 0.52f, 0.20f }, { TEXT("pearlescent"), 0.95f, 0.50f, 0.92f }, { TEXT("verdant"), 0.45f, 1.0f, 0.45f }, { TEXT("ochre"), 1.0f, 0.86f, 0.38f },
			{ TEXT("nether_portal"), 0.62f, 0.16f, 1.0f }, { TEXT("crying_obsidian"), 0.62f, 0.16f, 1.0f }, { TEXT("respawn_anchor"), 0.70f, 0.25f, 1.0f }, { TEXT("amethyst"), 0.70f, 0.30f, 1.0f }, { TEXT("ender_chest"), 0.22f, 1.0f, 0.72f }, { TEXT("end_portal"), 0.35f, 0.80f, 0.75f }, { TEXT("end_gateway"), 0.60f, 0.40f, 1.0f }, { TEXT("end_rod"), 0.95f, 0.85f, 1.0f }, { TEXT("sculk"), 0.15f, 0.75f, 0.85f }, { TEXT("enchanting"), 0.62f, 0.32f, 1.0f }, { TEXT("cave_vines"), 1.0f, 0.70f, 0.28f } };
		const FMCBlockState* S = GMCBlockRegistry.GetState(State); uint8 H = 0; if (S) for (const FWord& W : Words) if (S->Name.Contains(W.In)) { H = MCTerrainGpu_LightColor(FLinearColor(W.R, W.G, W.B)); break; }
		Table[State] = H + 1; return H;
	}
	return Table[State] - 1;
}

uint8 MCLook_HueOf(uint32 State) { return HueOf(State); }
static uint32 CellKey(int32 X, int32 Y, int32 Z) { return (uint32)(X + 64) | (uint32)(Z + 64) << 8 | (uint32)(Y + 1024) << 16; }
FMCLookLamps::FMCLookLamps(int32 CX, int32 CZ, TFunctionRef<const FMCChunk*(int32, int32)> Chunk, int32 MinY, int32 MaxY)
{
	const FMCModelStore& Store = FMCModelStore::Get();
	for (int32 dZ = -1; dZ <= 1; ++dZ) for (int32 dX = -1; dX <= 1; ++dX) if (const FMCChunk* C = Chunk(dX, dZ)) for (int32 s = 0; s < C->Sections.Num(); ++s)
	{
		const int32 Y0 = (C->MinSectionY + s) * 16; if (Y0 + 15 < MinY || Y0 > MaxY) continue; const FMCSection& S = C->Sections[s]; if (!S.NonEmptyCount && !S.FluidCount) continue;
		bool bAny = S.bGlobal; if (S.bSingle) bAny = Store.State(S.SingleStateId).LightEmission > 0; else for (const uint32 P : S.Palette) if (Store.State(P).LightEmission) { bAny = true; break; } if (!bAny) continue; // nearly every section ends here
		TArray<FLamp>& To = Cells.FindOrAdd(CellKey(dX, C->MinSectionY + s, dZ)); uint32 Last = MAX_uint32; uint8 Level = 0, Hue = 0; bool bLava = false;
		for (int32 y = 0; y < 16; ++y) for (int32 z = 0; z < 16; ++z) for (int32 x = 0; x < 16; ++x)
		{
			const uint32 Id = S.GetStateId(x, y, z); if (Id != Last) { Last = Id; const FMCRenderState& R = Store.State(Id); Level = R.LightEmission; bLava = R.Fluid == 2; if (Level) Hue = HueOf(Id); } if (!Level) continue;
			if (bLava && (((x | z) & 1) || (y < 15 && Store.State(S.GetStateId(x, y + 1, z)).Fluid == 2))) continue; // of a lake every fourth block of the surface will do
			To.Add({ (int16)(dX * 16 + x), (int16)(Y0 + y), (int16)(dZ * 16 + z), Level, Hue });
		}
		if (!To.Num()) Cells.Remove(CellKey(dX, C->MinSectionY + s, dZ));
	}
}
uint8 FMCLookLamps::At(float X, float Y, float Z) const // weighed by the level they would bring in the open, to the third power: the nearest one decides
{
	if (!Cells.Num()) return 0; const int32 Qx = FMath::RoundToInt32(X * 2), Qy = FMath::RoundToInt32(Y * 2), Qz = FMath::RoundToInt32(Z * 2); const uint32 Key = (uint32)(Qx + 8) | (uint32)(Qz + 8) << 6 | (uint32)(Qy + 4096) << 12; if (const uint8* K = Known.Find(Key)) return *K;
	const int32 Sx = FMath::FloorToInt32(X) >> 4, Sy = FMath::FloorToInt32(Y) >> 4, Sz = FMath::FloorToInt32(Z) >> 4; FLinearColor Sum(0, 0, 0, 0); float Weight = 0;
	for (int32 y = -1; y <= 1; ++y) for (int32 z = -1; z <= 1; ++z) for (int32 x = -1; x <= 1; ++x) if (const TArray<FLamp>* C = Cells.Find(CellKey(Sx + x, Sy + y, Sz + z))) for (const FLamp& L : *C)
	{
		if (FMath::Abs(X - L.X - 0.5f) < 0.499f && FMath::Abs(Z - L.Z - 0.5f) < 0.499f && Y >= L.Y - 0.01f && Y <= L.Y + 1.01f) return Known.Add(Key, L.Hue); /* on the lamp itself: its own colour, however strong its neighbours are (a redstone torch beside a copper one shone green) */ const float V = L.Level + 0.5f - (FMath::Abs(X - L.X - 0.5f) + FMath::Abs(Y - L.Y - 0.5f) + FMath::Abs(Z - L.Z - 0.5f)); if (V > 0) { const float K = V * V * V; Sum += MCTerrainGpu_LightHue(L.Hue) * K; Weight += K; }
	}
	return Known.Add(Key, Weight > 0 ? MCTerrainGpu_LightColor(Sum) : 0);
}
static thread_local const FMCLookLamps* GUse = nullptr;
FMCLookLamps::FUse::FUse(const FMCLookLamps* L) { GUse = L; } FMCLookLamps::FUse::~FUse() { GUse = nullptr; }
uint8 MCLook_Hue(const FVector3f& P, uint8 BlockLight) { return GUse && BlockLight ? GUse->At(P.X / 16.0f, P.Y / 16.0f, P.Z / 16.0f) : 0; }

// ---- voxels ----
static constexpr int32 GSide = 128, GHigh = 96, GCols = GSide / 16;
static uint32 VoxelOf(uint32 State) // colour of a block in the trace: middle of the upper face; A 255 solid, 128 leaves, 0 lets light through
{
	static std::atomic<uint32> Table[65536] = {}; if (State >= 65536) return 0; if (const uint32 V = Table[State]) return V == 1 ? 0 : V; const FMCRenderState& S = FMCModelStore::Get().State(State); uint32 V = 1; const FMCBlockState* B = GMCBlockRegistry.GetState(State); const bool bLeaves = B && B->Name.Contains(TEXT("leaves")), bLava = S.Fluid == 2;
	if ((S.Flags & FMCRenderState::SolidRender) || bLeaves || bLava)
	{
		float Mean[3] = { 0.25f, 0.25f, 0.25f }; int8 Tint = -1; if (bLava) { Mean[0] = 0.9f; Mean[1] = 0.25f; Mean[2] = 0.03f; } else if (const FMCStateModel* M = FMCModelStore::Get().Model(State)) { TArray<const FMCModelPart*, TInlineAllocator<8>> Parts; FMCModelStore::Get().Collect(*M, S, 0, 0, 0, Parts); const FMCBakedQuad* Best = nullptr; for (const FMCModelPart* P : Parts) for (const FMCBakedQuad& Q : P->Quads) if (!Best || (Q.Dir == 1 && Best->Dir != 1)) Best = &Q; if (Best && Best->Tile != 0xFFFF) { GMCAtlasGetTileMeanLin(Best->Tile, Mean); for (float& V2 : Mean) V2 = FMath::Pow(V2, 2.2f); Tint = Best->Tint; } }
		FLinearColor C(Mean[0], Mean[1], Mean[2]); if (Tint >= 0 && Tint < 2) { const auto& K = S.Tint[Tint]; const FColor T = K.Kind == 1 ? FColor(K.R, K.G, K.B) : K.Kind == 2 || K.Kind == 6 ? FColor(145, 189, 89) : K.Kind == 3 || K.Kind == 4 ? FColor(119, 171, 47) : FColor::White; C *= FLinearColor(FMath::Pow(T.R / 255.0f, 2.2f), FMath::Pow(T.G / 255.0f, 2.2f), FMath::Pow(T.B / 255.0f, 2.2f)); } // the middle values of the biomes will do for reflected light
		const auto Root = [](float F) { return (uint8)FMath::Clamp(FMath::RoundToInt32(FMath::Sqrt(FMath::Max(F, 0.0f)) * 255.0f), 0, 255); }; V = FColor(Root(C.R), Root(C.G), Root(C.B), bLeaves ? 128 : 255).DWColor();
	}
	Table[State] = V; return V == 1 ? 0 : V;
}

struct FColumn { TArray<FColor> Color, Light; TArray<uint8> Hue; };
struct FHave { int32 Version = -1, Low = MIN_int32; bool bAsked = false; TArray<uint8> Hue; }; static TMap<int64, FHave> GHave; static FIntVector GCorner(MAX_int32); static FString GLevel; static TWeakObjectPtr<UMCWorldManager> GOf; static int32 GEpoch = 0, GRunning = 0;

static FColumn MakeColumn(const TArray<TSharedPtr<const FMCChunk>>& Around, int32 Low)
{
	FColumn R; R.Color.SetNumUninitialized(256 * GHigh); R.Light.SetNumUninitialized(256 * GHigh); R.Hue.SetNumZeroed(256 * GHigh); const FMCChunk& C = *Around[4]; const FMCLookLamps Lamps(C.ChunkX, C.ChunkZ, [&](int32 x, int32 z) { return Around[(z + 1) * 3 + x + 1].Get(); }, Low - 16, Low + GHigh + 16); const FMCModelStore& Store = FMCModelStore::Get();
	uint8 Curve[16]; for (int32 i = 0; i < 16; ++i) { const float L = i / 15.0f; Curve[i] = (uint8)FMath::RoundToInt32(FMath::Sqrt(L / (4.0f - 3.0f * L)) * 255.0f); }
	for (int32 y = 0; y < GHigh; ++y)
	{
		const int32 Y = Low + y, s = (Y >> 4) - C.MinSectionY; const FMCSection* S = C.Sections.IsValidIndex(s) ? &C.Sections[s] : nullptr; const bool bDeep = s < 0;
		for (int32 z = 0; z < 16; ++z) for (int32 x = 0; x < 16; ++x)
		{
			const int32 i = y * 256 + z * 16 + x; const uint32 Id = S ? S->GetStateId(x, Y & 15, z) : 0; R.Color[i] = bDeep ? FColor(60, 60, 60, 255) : FColor(VoxelOf(Id)); const uint8 L = FMath::Max(C.GetBlockLight(x, Y, z), Store.State(Id).LightEmission), Sky = C.GetSkyLight(x, Y, z); FColor O(0, 0, 0, Sky * 17);
			if (L) { const uint8 H = R.Hue[i] = Store.State(Id).LightEmission ? HueOf(Id) : Lamps.At(x + 0.5f, Y + 0.5f, z + 0.5f); const FLinearColor K = MCTerrainGpu_LightHue(H); O.R = (uint8)(FMath::Sqrt(K.R) * Curve[L]); O.G = (uint8)(FMath::Sqrt(K.G) * Curve[L]); O.B = (uint8)(FMath::Sqrt(K.B) * Curve[L]); } R.Light[i] = O;
		}
	}
	return R;
}

void MCLook_Voxels(UMCWorldManager* WM, const FVector& Eye, const FString& Level, bool bOn)
{
	if (!bOn || !WM) { if (GHave.Num() || GCorner.X != MAX_int32) { GHave.Reset(); GCorner = FIntVector(MAX_int32); ++GEpoch; MCLitVoxel_Clear(); } return; }
	const auto Snap = [](double V, int32 Half) { return FMath::FloorToInt32(V / 1600.0 + 0.5) * 16 - Half; }; FIntVector C(Snap(Eye.X, GSide / 2), Snap(Eye.Y, GSide / 2), Snap(Eye.Z, GHigh / 2));
	if (Level != GLevel || GOf != WM) { GLevel = Level; GOf = WM; GHave.Reset(); GCorner = FIntVector(MAX_int32); ++GEpoch; MCLitVoxel_Clear(); }
	if (GCorner.X != MAX_int32 && FMath::Abs(Eye.X / 100.0 - GCorner.X - GSide / 2) < 13.0 && FMath::Abs(Eye.Y / 100.0 - GCorner.Y - GSide / 2) < 13.0 && FMath::Abs(Eye.Z / 100.0 - GCorner.Z - GHigh / 2) < 13.0) C = GCorner; // it moves only when the camera is well past the middle: at the border every jump moved it there and back, and all of its light was made anew (flicker below the player, 2026-12-27)
	if (C != GCorner) { GCorner = C; MCLitVoxel_Box(C, FIntVector(GSide, GSide, GHigh)); for (auto It = GHave.CreateIterator(); It; ++It) { const int32 X = (int32)(It.Key() >> 32) * 16 - C.X, Z = (int32)(It.Key() & 0xFFFFFFFF) * 16 - C.Y; if (X < 0 || Z < 0 || X >= GSide || Z >= GSide) It.RemoveCurrent(); } }
	if (GRunning >= 4) return; int64 Best = 0; int32 Away = MAX_int32; // the nearest column that is missing or old
	for (int32 z = 0; z < GCols; ++z) for (int32 x = 0; x < GCols; ++x)
	{
		const int32 X = C.X / 16 + x, Z = C.Y / 16 + z; const int64 Key = ((int64)X << 32) | (uint32)Z; if (!WM->LookChunk(X, Z)) continue; const FHave* H = GHave.Find(Key); if (H && (H->bAsked || (H->Low == C.Z && H->Version == WM->GetChunkVersions().FindRef(Key)))) continue;
		const int32 D = FMath::Square(x * 2 - GCols + 1) + FMath::Square(z * 2 - GCols + 1) + (H && H->Low == C.Z ? 40 : 0); if (D < Away) { Away = D; Best = Key; }
	}
	if (Away == MAX_int32) return; const int32 X = (int32)(Best >> 32), Z = (int32)(Best & 0xFFFFFFFF); TArray<TSharedPtr<const FMCChunk>> Around; for (int32 dZ = -1; dZ <= 1; ++dZ) for (int32 dX = -1; dX <= 1; ++dX) { const FMCChunk* N = WM->LookChunk(X + dX, Z + dZ); TSharedPtr<const FMCChunk> Copy; if (N) Copy = MakeShared<const FMCChunk>(*N); Around.Add(Copy); }
	FHave& H = GHave.FindOrAdd(Best); H.bAsked = true; H.Version = WM->GetChunkVersions().FindRef(Best); H.Low = C.Z; ++GRunning;
	Async(EAsyncExecution::ThreadPool, [Around = MoveTemp(Around), Low = C.Z, Best, Epoch = GEpoch]
	{
		FColumn R = MakeColumn(Around, Low); AsyncTask(ENamedThreads::GameThread, [R = MoveTemp(R), Low, Best, Epoch]() mutable { --GRunning; FHave* H = Epoch == GEpoch ? GHave.Find(Best) : nullptr; if (!H) return; H->bAsked = false; H->Hue = MoveTemp(R.Hue); if (H->Low == GCorner.Z) MCLitVoxel_Put(FIntVector((int32)(Best >> 32) * 16, (int32)(Best & 0xFFFFFFFF) * 16, Low), FIntVector(16, 16, GHigh), MoveTemp(R.Color), MoveTemp(R.Light)); });
	});
}

uint8 MCLook_HueAt(const FVector& W)
{
	const int32 X = FMath::FloorToInt32(W.X / 100.0), Z = FMath::FloorToInt32(W.Y / 100.0), Y = FMath::FloorToInt32(W.Z / 100.0 + 0.3); const FHave* H = GHave.Find(((int64)(X >> 4) << 32) | (uint32)(Z >> 4)); if (!H || H->Hue.Num() == 0 || Y < H->Low || Y >= H->Low + GHigh) return 0; return H->Hue[(Y - H->Low) * 256 + (Z & 15) * 16 + (X & 15)];
}
