#include "World/MCModels.h"
#include "MCMem.h"
#include "Render/MCAtlasLayout.h"
#include "MCUnreal.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "World/MCBlockRegistry.h"
#include "World/MCEnvironment.h"
#include "Dom/JsonObject.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Net/MCServerPacks.h"
#include "Net/MCPackAtlas.h" // MCPackRes_ColorMaps
#include "Render/MCTextureUtil.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "World/MCPackModels.h"
#include "World/MCParticles.h"
#include "World/MCWorldManager.h"
#include <atomic>

namespace
{
	uint8 MCModels_LayerOf(int32 Transparency) { return Transparency == 2 ? 2 : Transparency; } // ChunkSectionLayer.byTransparency
	bool MCModels_ForcedClear(const FString& Name) { return Name.Contains(TEXT("glass")) || Name.StartsWith(TEXT("block/redstone_dust")); } // force_translucent of the vanilla models
	TSharedPtr<FJsonObject> MCModels_MissingVariant() { TSharedPtr<FJsonObject> O = MakeShared<FJsonObject>(); O->SetStringField(TEXT("model"), TEXT("minecraft:builtin/missing")); return O; }
	void MCPackModel_Missing(FMCPackModel& M) // MissingCuboidModel: a full block
	{
		static const float C[6][12] = { { 0,0,1, 0,0,0, 1,0,0, 1,0,1 }, { 0,1,0, 0,1,1, 1,1,1, 1,1,0 }, { 1,1,0, 1,0,0, 0,0,0, 0,1,0 }, { 0,1,1, 0,0,1, 1,0,1, 1,1,1 }, { 0,1,0, 0,0,0, 0,0,1, 0,1,1 }, { 1,1,1, 1,0,1, 1,0,0, 1,1,0 } }; // FaceInfo
		for (int32 d = 0; d < 6; ++d) { FMCPackModel::FQuad& Q = M.Quads.AddDefaulted_GetRef(); Q.Dir = (uint8)d; Q.Cull = (int8)d; FMemory::Memcpy(Q.P, C[d], sizeof(Q.P)); const float U[4] = { 0, 0, 1, 1 }, V[4] = { 0, 1, 1, 0 }; FMemory::Memcpy(Q.U, U, 16); FMemory::Memcpy(Q.V, V, 16); }
	}
	struct FRead
	{
		const TArray<uint8>& B; int32 P = 0;
		uint8 U8() { return B[P++]; } int8 I8() { return (int8)U8(); } uint16 U16() { const uint16 V = B[P] | B[P + 1] << 8; P += 2; return V; }
		int32 I32() { int32 V; FMemory::Memcpy(&V, &B[P], 4); P += 4; return V; } float F() { float V; FMemory::Memcpy(&V, &B[P], 4); P += 4; return V; }
	};
	struct FJavaRandom // LegacyRandomSource
	{
		uint64 S; explicit FJavaRandom(int64 Seed) { SetSeed(Seed); }
		void SetSeed(int64 Seed) { S = ((uint64)Seed ^ 0x5DEECE66DULL) & ((1ULL << 48) - 1); }
		int32 Next(int32 Bits) { S = (S * 0x5DEECE66DULL + 0xBULL) & ((1ULL << 48) - 1); return (int32)(uint32)(S >> (48 - Bits)); }
		int64 NextLong() { const int64 Hi = Next(32); const int64 Lo = Next(32); return (int64)((uint64)Hi << 32) + Lo; }
		int32 NextInt(int32 N) { if ((N & (N - 1)) == 0) return (int32)(((int64)N * Next(31)) >> 31); int32 B, V; do { B = Next(31); V = B % N; } while ((int32)((uint32)B - (uint32)V + (uint32)(N - 1)) < 0); return V; }
		double NextDouble() { const int64 Hi = Next(26); const int64 Lo = Next(27); return (double)((Hi << 27) + Lo) * 1.1102230246251565e-16; }
	};
	int64 PosSeed(int32 X, int32 Y, int32 Z) // Mth.getSeed
	{
		uint64 S = (uint64)(int64)(int32)((uint32)X * 3129871u) ^ ((uint64)(int64)Z * 116129781ULL) ^ (uint64)(int64)Y;
		S = S * S * 42317861ULL + S * 11ULL;
		return (int64)S >> 16;
	}

	// FluidRenderer.java:296-303: a water side face draws the block/water_overlay sprite only when the
	// neighbour block's class chain contains HalfTransparentBlock or LeavesBlock. This list is every
	// block whose 26.4 registration uses HalfTransparentBlock or a subclass (Blocks.java: glass
	//
	//
	//
	//
	// :3554-3568 extend the IceBlock chain). packed_ice registers with properties only = plain
	// Blocks.java:2980-2983, :4557-4559
	// NOT in the list. Names verified against mc264-data/blockstatedump.tsv.
	bool IsWaterOverlayBlock(const FString& Name)
	{
		static const TArray<FString> HalfTransparent = {
			TEXT("glass"), TEXT("tinted_glass"),
			TEXT("white_stained_glass"), TEXT("orange_stained_glass"), TEXT("magenta_stained_glass"), TEXT("light_blue_stained_glass"),
			TEXT("yellow_stained_glass"), TEXT("lime_stained_glass"), TEXT("pink_stained_glass"), TEXT("gray_stained_glass"),
			TEXT("light_gray_stained_glass"), TEXT("cyan_stained_glass"), TEXT("purple_stained_glass"), TEXT("blue_stained_glass"),
			TEXT("brown_stained_glass"), TEXT("green_stained_glass"), TEXT("red_stained_glass"), TEXT("black_stained_glass"),
			TEXT("ice"), TEXT("frosted_ice"), TEXT("brittle_ice"), TEXT("blue_ice"),
			TEXT("slime_block"), TEXT("honey_block"),
			TEXT("copper_grate"), TEXT("exposed_copper_grate"), TEXT("weathered_copper_grate"), TEXT("oxidized_copper_grate"),
			TEXT("waxed_copper_grate"), TEXT("waxed_exposed_copper_grate"), TEXT("waxed_weathered_copper_grate"), TEXT("waxed_oxidized_copper_grate"),
		};
		return HalfTransparent.Contains(Name);
	}

	TSharedPtr<const FMCBiomeColors, ESPMode::ThreadSafe> GBiomeColors;
	FCriticalSection GBiomeLock;

	// SimplexNoise, single octave, seeded as Biome.BIOME_INFO_NOISE (LegacyRandomSource 2345): only the swamp grass colour needs it.
	struct FSimplex
	{
		int32 P[512]; double XO, YO;
		FSimplex() { FJavaRandom R(2345); XO = R.NextDouble() * 256.0; YO = R.NextDouble() * 256.0; R.NextDouble(); for (int32 i = 0; i < 256; ++i) P[i] = i; for (int32 i = 0; i < 256; ++i) { const int32 O = R.NextInt(256 - i); Swap(P[i], P[O + i]); } }
		double Get(double X, double Y) const
		{
			static const int32 G[16][3] = { {1,1,0},{-1,1,0},{1,-1,0},{-1,-1,0},{1,0,1},{-1,0,1},{1,0,-1},{-1,0,-1},{0,1,1},{0,-1,1},{0,1,-1},{0,-1,-1},{1,1,0},{0,-1,1},{-1,1,0},{0,-1,-1} };
			const double F2 = 0.5 * (FMath::Sqrt(3.0) - 1.0), G2 = (3.0 - FMath::Sqrt(3.0)) / 6.0, S = (X + Y) * F2;
			const int32 I = FMath::FloorToInt32(X + S), J = FMath::FloorToInt32(Y + S); const double T = (I + J) * G2, X0 = X - (I - T), Y0 = Y - (J - T);
			const int32 I1 = X0 > Y0 ? 1 : 0, J1 = 1 - I1; const double X1 = X0 - I1 + G2, Y1 = Y0 - J1 + G2, X2 = X0 - 1.0 + 2.0 * G2, Y2 = Y0 - 1.0 + 2.0 * G2;
			auto At = [this](int32 V) { return P[V & 255]; };
			auto Corner = [](int32 Gi, double Xc, double Yc) { double A = 0.5 - Xc * Xc - Yc * Yc; if (A < 0) return 0.0; A *= A; return A * A * (G[Gi][0] * Xc + G[Gi][1] * Yc); };
			const int32 II = I & 255, JJ = J & 255;
			return 70.0 * (Corner(At(II + At(JJ)) % 12, X0, Y0) + Corner(At(II + I1 + At(JJ + J1)) % 12, X1, Y1) + Corner(At(II + 1 + At(JJ + 1)) % 12, X2, Y2));
		}
	};
}

static std::atomic<const FMCModelStore*> GStore{ nullptr }; static FCriticalSection GStoreLock; // replaced ones are kept: a mesh job may still read them

const FMCModelStore& FMCModelStore::Get()
{
	const FMCModelStore* S = GStore.load(std::memory_order_acquire); if (S) return *S; FScopeLock L(&GStoreLock); if (!GStore.load()) { FMCModelStore* N = new FMCModelStore(); N->Load(); GStore.store(N, std::memory_order_release); } return *GStore.load();
}

void FMCModelStore::Lift(FMCModelPart& P)
{
	for (int32 j = 1; j < P.Quads.Num(); ++j)
	{
		int32 Below = 0; const int32 A = P.Quads[j].Dir < 2 ? 1 : P.Quads[j].Dir < 4 ? 2 : 0;
		for (int32 i = 0; i < j; ++i) if (P.Quads[i].Dir == P.Quads[j].Dir && FMath::Abs(P.Quads[i].Pos[A] - P.Quads[j].Pos[A]) < 0.01f && FMath::Abs(P.Quads[i].Pos[A + 6] - P.Quads[j].Pos[A + 6]) < 0.01f && P.Quads[i].Tile != P.Quads[j].Tile) ++Below;
		if (Below) for (int32 k = 0; k < 4; ++k) P.Quads[j].Pos[k * 3 + A] += (P.Quads[j].Dir & 1 ? 0.001f : -0.001f) * Below;
	}
}

void FMCModelStore::FillUV(FMCBakedQuad& Q, const float U[4], const float V[4])
{
	float U0 = 0, V0 = 0, U1 = 0, V1 = 0; if (Q.Tile != 0xFFFF) MCAtlas().FrameUV(Q.Tile, 0, U0, V0, U1, V1);
	const float CU = (U[0] + U[1] + U[2] + U[3]) * 0.25f, CV = (V[0] + V[1] + V[2] + V[3]) * 0.25f;
	for (int32 k = 0; k < 4; ++k) { Q.AU[k] = U0 + FMath::Lerp(U[k], CU, 0.0005f) * (U1 - U0); Q.AV[k] = V0 + FMath::Lerp(V[k], CV, 0.0005f) * (V1 - V0); } // a hair inwards so edge pixels never read the next sprite
}

void FMCModelStore::Load()
{ MC_MEM("Models");
	States.SetNum(1);
	const double T0 = FPlatformTime::Seconds();
	TArray<uint8> Bytes; const FString Path = FPaths::ProjectContentDir() / TEXT("MCUnreal/Data/mcmodels.bin");
	if (!FFileHelper::LoadFileToArray(Bytes, *Path) || Bytes.Num() < 64 || FMemory::Memcmp(Bytes.GetData(), "MCM1", 4) != 0)
	{
		UE_LOG(LogMCUnreal, Error, TEXT("MODELS: cannot load %s (run Tools/java/run_dump_models.sh)"), *Path);
		return;
	}
	FRead R{ Bytes, 4 };
	TMap<FString, int32> TileByName; for (int32 i = 0; i < GMCBlockRegistry.Tiles.Num(); ++i) TileByName.Add(GMCBlockRegistry.Tiles[i].Key, i);
	TArray<int32> SpriteTile; int32 Missing = 0;
	for (int32 N = R.I32(), i = 0; i < N; ++i)
	{
		const int32 L = R.U8(); const FString Name(L, UTF8_TO_TCHAR(reinterpret_cast<const char*>(&Bytes[R.P]))); R.P += L;
		const int32* T = TileByName.Find(Name.Left(L)); SpriteTile.Add(T ? *T : 0xFFFF); if (!T) ++Missing;
	}
	Parts.SetNum(R.I32());
	for (FMCModelPart& P : Parts)
	{
		P.bAO = R.U8() != 0; P.Quads.SetNum(R.U16());
		for (FMCBakedQuad& Q : P.Quads)
		{
			Q.Cull = R.I8(); Q.Dir = R.U8(); Q.Tint = R.I8(); Q.ShadeDir = R.I8(); Q.Emission = R.U8(); Q.Layer = R.U8(); Q.Tile = (uint16)SpriteTile[R.U16()];
			for (float& V : Q.Pos) V = R.F();
			float U[4], V[4]; for (int32 k = 0; k < 4; ++k) { U[k] = R.F(); V[k] = R.F(); } FillUV(Q, U, V);
		}
	}
	// Layers drawn over the same face (grass side overlay) rely on an equal-depth redraw. Unreal's base pass skips the cut-out test for anything
	// already in the depth pre-pass, so equal depth would show the transparent texels: lift each layer 1/1000 block instead.
	for (FMCModelPart& P : Parts) Lift(P);
	Models.SetNum(R.I32());
	for (FMCStateModel& M : Models)
	{
		M.bMultipart = R.U8() != 0; M.Groups.SetNum(R.U8());
		for (auto& G : M.Groups) { G.Entries.SetNum(R.U16()); for (auto& E : G.Entries) { E.Part = R.I32(); E.Weight = R.U16(); G.Total += E.Weight; M.bAnyQuads |= Parts[E.Part].Quads.Num() > 0; } }
	}
	NumShapes = R.I32(); const int32 JoinBytes = (NumShapes * NumShapes + 7) / 8; Join.Append(&Bytes[R.P], JoinBytes); R.P += JoinBytes;
	States.SetNum(R.I32());
	for (FMCRenderState& S : States)
	{
		S.Model = R.I32(); S.Flags = R.U8(); S.LightEmission = R.U8(); S.Shade = R.F(); for (uint16& O : S.Occlusion) O = R.U16(); for (int8& O : S.SeedOffset) O = R.I8();
		S.OffsetType = R.U8(); S.MaxH = R.F(); S.MaxV = R.F(); S.Skip = R.U8(); S.Connect = R.U8(); S.Block = R.U16();
		for (auto& T : S.Tint) { T.Kind = R.U8(); T.R = R.U8(); T.G = R.U8(); T.B = R.U8(); }
		S.Fluid = R.U8(); S.Amount = R.U8(); S.Falling = R.U8(); for (uint8& C : S.Cover) C = R.U8();
	}
	// FMCRenderState::WaterOverlay (bit 64, MCModels.h:26) — read at MCChunkMesher.cpp side-face sprite
	// choice. Set here from the registry, which is indexed by the same block-state id order as the
	// mcmodels.bin rows (DumpModels.java:157 BLOCK_STATE_REGISTRY.getId): LeavesBlock = GCBStateSkip
	// bit 6 (MCBlockRegistry.h:77), HalfTransparentBlock = IsWaterOverlayBlock name list above
	// (FluidRenderer.java:299 `faceState.getBlock() instanceof HalfTransparentBlock || ... LeavesBlock`).
	for (int32 i = 0; i < States.Num(); ++i)
	{
		const FMCBlockState* B = GMCBlockRegistry.GetState((uint32)i);
		if (B && ((B->Skip & 64) != 0 || IsWaterOverlayBlock(B->Name))) States[i].Flags |= FMCRenderState::WaterOverlay;
	}
	UE_LOG(LogMCUnreal, Log, TEXT("MODELS: %d states, %d models, %d parts, %d occlusion shapes, %d sprites not in atlas, %d bytes left, %.0f ms"), States.Num(), Models.Num(), Parts.Num(), NumShapes, Missing, Bytes.Num() - R.P, (FPlatformTime::Seconds() - T0) * 1000.0);
}

bool FMCModelStore::ShouldRenderFace(const FMCRenderState& S, const FMCRenderState& N, int32 Dir) const
{
	const uint16 Occluder = N.Occlusion[Dir ^ 1];
	if (Occluder == 1) return false;
	switch (S.Skip) // Block.skipRendering overrides
	{
	case 1: if (N.Block == S.Block) return false; break;
	case 2: if (N.Connect & 128) return false; break;
	case 3: case 4:
		if (N.Block == S.Block || (S.Skip == 4 && N.Skip == 4))
		{
			if (Dir < 2) return false;
			if ((S.Connect >> (Dir - 2) & 1) && (N.Connect >> ((Dir ^ 1) - 2) & 1)) return false;
		}
		break;
	case 5: if (N.Block == S.Block && Dir < 2) return false; break;
	default: break;
	}
	if (Occluder == 0) return true;
	const uint16 Mine = S.Occlusion[Dir];
	if (Mine == 0) return true;
	const int32 Bit = Mine * NumShapes + Occluder;
	return (Join[Bit >> 3] >> (Bit & 7)) & 1;
}

void FMCModelStore::Collect(const FMCStateModel& M, const FMCRenderState& S, int32 X, int32 Y, int32 Z, TArray<const FMCModelPart*, TInlineAllocator<8>>& Out) const
{
	FJavaRandom R(PosSeed(X + S.SeedOffset[0], Y + S.SeedOffset[1], Z + S.SeedOffset[2]));
	const int64 Seed = M.bMultipart ? R.NextLong() : 0;
	for (const FMCStateModel::FGroup& G : M.Groups)
	{
		if (M.bMultipart) R.SetSeed(Seed);
		int32 Pick = 0;
		if (G.Entries.Num() > 1) { int32 V = R.NextInt(G.Total); while (V >= G.Entries[Pick].Weight) V -= G.Entries[Pick++].Weight; }
		Out.Add(&Parts[G.Entries[Pick].Part]);
	}
}

FVector3f FMCModelStore::Offset(const FMCRenderState& S, int32 X, int32 Z) // BlockBehaviour.Properties.offsetType
{
	if (!S.OffsetType) return FVector3f::ZeroVector;
	const int64 Seed = PosSeed(X, 0, Z);
	const double DX = FMath::Clamp(((float)(Seed & 15) / 15.0f - 0.5) * 0.5, (double)-S.MaxH, (double)S.MaxH), DZ = FMath::Clamp(((float)(Seed >> 8 & 15) / 15.0f - 0.5) * 0.5, (double)-S.MaxH, (double)S.MaxH);
	return FVector3f((float)DX, S.OffsetType == 2 ? (float)(((float)(Seed >> 4 & 15) / 15.0f - 1.0) * S.MaxV) : 0.0f, (float)DZ);
}

TSharedPtr<const FMCBiomeColors, ESPMode::ThreadSafe> MCBiomeColors() { FScopeLock L(&GBiomeLock); return GBiomeColors; }

static TArray<FString> GMCBiomeOrder; // for a reload of the packs
void MCBiomeColors_Build(const TArray<FString>& Order)
{
	GMCBiomeOrder = Order;
	TArray<uint8> Maps; FFileHelper::LoadFileToArray(Maps, *(FPaths::ProjectContentDir() / TEXT("MCUnreal/Data/mccolormaps.bin")));
	if (Maps.Num() != 3 * 65536 * 3) { UE_LOG(LogMCUnreal, Error, TEXT("BIOMES: mccolormaps.bin missing (run Tools/build_colormaps.py)")); return; }
	MCPackRes_ColorMaps(Maps); auto Rgb = [](int32 C) { return FColor((C >> 16) & 255, (C >> 8) & 255, C & 255); };
	TSharedPtr<FMCBiomeColors, ESPMode::ThreadSafe> C = MakeShared<FMCBiomeColors, ESPMode::ThreadSafe>();
	for (const FString& Name : Order)
	{
		const FMCBiomeInfo& B = FMCEnvironment::Get().Biome(Name);
		const double T = FMath::Clamp(B.Temperature, 0.0f, 1.0f), Rn = FMath::Clamp(B.Downfall, 0.0f, 1.0f) * T; // ColorMapColorUtil
		const int32 I = ((int32)((1.0 - Rn) * 255.0) << 8) | (int32)((1.0 - T) * 255.0);
		auto Map = [&Maps, I](int32 M) { const uint8* P = &Maps[(M * 65536 + I) * 3]; return FColor(P[0], P[1], P[2]); };
		C->Grass.Add(B.GrassOverride >= 0 ? Rgb(B.GrassOverride) : Map(0)); C->Foliage.Add(B.FoliageOverride >= 0 ? Rgb(B.FoliageOverride) : Map(1));
		C->Dry.Add(B.DryFoliageOverride >= 0 ? Rgb(B.DryFoliageOverride) : Map(2)); C->Water.Add(Rgb(B.WaterColor)); C->Modifier.Add(B.GrassModifier);
	}
	FScopeLock L(&GBiomeLock); GBiomeColors = C;
	UE_LOG(LogMCUnreal, Log, TEXT("BIOMES: colours for %d biomes"), Order.Num());
}

FColor MCBiome_GrassAt(const FMCBiomeColors& C, int32 Biome, int32 X, int32 Z)
{
	const FColor G = C.Grass[Biome];
	if (C.Modifier[Biome] == 1) { const int32 V = ((((G.R << 16) | (G.G << 8) | G.B) & 16711422) + 2634762) >> 1; return FColor((V >> 16) & 255, (V >> 8) & 255, V & 255); }
	if (C.Modifier[Biome] == 2) { static const FSimplex N; return N.Get(X * 0.0225, Z * 0.0225) < -0.1 ? FColor(0x4c, 0x76, 0x3c) : FColor(0x6a, 0x70, 0x39); }
	return G;
}

// ---- resource packs: BlockStateModelDispatcher, VariantSelector, multipart conditions, ModelBakery for the blocks a pack touches

struct FMCModelStore::FPlan
{
	struct FVar { int32 Model = 0, Weight = 1; }; struct FGroup { TArray<FVar> Vars; }; struct FState { int32 State = 0; bool bMultipart = false; TArray<int32> Groups; };
	TArray<FMCPackModel> Baked; TMap<FString, int32> Key; TArray<FGroup> Groups; TArray<FState> States; TArray<FString> NewTex; bool bAll = false; // bAll: every block, whether a pack has it or not (the check against the baked data)
	int32 Bake(const TSharedPtr<FJsonObject>& O)
	{
		FString Id; if (!O || !O->TryGetStringField(TEXT("model"), Id)) return -1; const auto Quarter = [&O](const TCHAR* N) { int32 V = 0; O->TryGetNumberField(N, V); return ((V / 90) % 4 + 4) % 4; }; const int32 X = Quarter(TEXT("x")), Y = Quarter(TEXT("y")), Z = Quarter(TEXT("z")); bool bLock = false; O->TryGetBoolField(TEXT("uvlock"), bLock);
		const FString K = FString::Printf(TEXT("%s|%d%d%d%d"), *Id, X, Y, Z, bLock ? 1 : 0); if (const int32* F = Key.Find(K)) return *F; FMCPackModel M;
		if (!MCPackModel_BakeBlock(Id, X, Y, Z, bLock, M)) { UE_LOG(LogMCUnreal, Warning, TEXT("PACK: cannot load block model %s"), *Id); M = FMCPackModel(); MCPackModel_Missing(M); } return Key.Add(K, Baked.Add(MoveTemp(M)));
	}
	int32 Group(const TSharedPtr<FJsonValue>& V) // one variant or a weighted list of them
	{
		FGroup G; const TArray<TSharedPtr<FJsonValue>>* L = nullptr; const auto Add = [&](const TSharedPtr<FJsonValue>& E) { const TSharedPtr<FJsonObject>* O = nullptr; if (!E->TryGetObject(O)) return; FVar A; A.Model = Bake(*O); (*O)->TryGetNumberField(TEXT("weight"), A.Weight); if (A.Model >= 0 && A.Weight > 0) G.Vars.Add(A); };
		if (V->TryGetArray(L)) for (const auto& E : *L) Add(E); else Add(V); return G.Vars.Num() ? Groups.Add(MoveTemp(G)) : -1;
	}
	static bool Match(const FString& Sel, const TMap<FString, FString>& Props) // VariantSelector: "a=b,c=d"
	{
		TArray<FString> P; Sel.ParseIntoArray(P, TEXT(",")); for (const FString& S : P) { FString K, V; if (!S.Split(TEXT("="), &K, &V)) return false; const FString* H = Props.Find(K); if (!H || *H != V) return false; } return true;
	}
	static bool When(const TSharedPtr<FJsonObject>& O, const TMap<FString, FString>& Props) // Condition
	{
		for (const bool bOr : { true, false }) { const TArray<TSharedPtr<FJsonValue>>* L = nullptr; if (!O->TryGetArrayField(bOr ? TEXT("OR") : TEXT("AND"), L)) continue; for (const auto& E : *L) { const TSharedPtr<FJsonObject>* C = nullptr; const bool b = E->TryGetObject(C) && When(*C, Props); if (b == bOr) return bOr; } return !bOr; }
		for (const auto& KV : O->Values)
		{
			FString Want; if (KV.Value->Type == EJson::Boolean) Want = KV.Value->AsBool() ? TEXT("true") : TEXT("false"); else if (KV.Value->Type == EJson::Number) Want = FString::FromInt((int32)KV.Value->AsNumber()); else if (!KV.Value->TryGetString(Want)) return false;
			const FString* H = Props.Find(FString(KV.Key)); if (!H) return false; TArray<FString> T; Want.ParseIntoArray(T, TEXT("|")); bool bAny = false; for (const FString& E : T) bAny |= E.StartsWith(TEXT("!")) ? *H != E.Mid(1) : *H == E; if (!bAny) return false;
		}
		return true;
	}
};

void FMCModelStore::Gather(FPlan& P)
{ MC_MEM("Models");
	const TSet<FString> Changed = MCPackModels_Changed(); TMap<FString, TArray<int32>> ByName; for (int32 i = 0; i < GMCBlockRegistry.States.Num(); ++i) ByName.FindOrAdd(GMCBlockRegistry.States[i].Name).Add(i);
	TArray<FString> Lines; FFileHelper::LoadFileToStringArray(Lines, *(FPaths::ProjectContentDir() / TEXT("MCUnreal/Data/mcblockstates.txt")));
	for (const FString& L : Lines)
	{
		FString Id, Text; if (!L.Split(TEXT("\t"), &Id, &Text)) continue; const TArray<int32>* Of = ByName.Find(Id.Mid(10)); if (!Of) continue; const FString* Own = GMCServerPackModelJson.Find(TEXT("blockstates|") + Id); bool bUse = P.bAll || Own;
		if (!bUse && Changed.Num()) for (int32 A = 0; !bUse && (A = Text.Find(TEXT("\"model\":\""), ESearchCase::CaseSensitive, ESearchDir::FromStart, A)) >= 0;) { A += 9; const int32 E = Text.Find(TEXT("\""), ESearchCase::CaseSensitive, ESearchDir::FromStart, A); FString M = Text.Mid(A, E - A); if (!M.Contains(TEXT(":"))) M = TEXT("minecraft:") + M; bUse = Changed.Contains(M); }
		if (!bUse) continue; TSharedPtr<FJsonObject> Root; if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Own ? *Own : Text), Root) || !Root) { UE_LOG(LogMCUnreal, Warning, TEXT("PACK: cannot read block states of %s"), *Id); continue; }
		TMap<int32, int32> Done; const TSharedPtr<FJsonObject>* Vars = nullptr; const TArray<TSharedPtr<FJsonValue>>* Multi = nullptr;
		if (Root->TryGetObjectField(TEXT("variants"), Vars)) for (const auto& KV : (*Vars)->Values) { const FString Sel(KV.Key); int32 G = -2; for (const int32 S : *Of) if (!Done.Contains(S) && FPlan::Match(Sel, GMCBlockRegistry.States[S].Props)) { if (G == -2) G = P.Group(KV.Value); Done.Add(S, 1); FPlan::FState& T = P.States.AddDefaulted_GetRef(); T.State = S; if (G >= 0) T.Groups.Add(G); } }
		if (Root->TryGetArrayField(TEXT("multipart"), Multi))
		{
			TArray<int32> G; for (const auto& E : *Multi) { const TSharedPtr<FJsonObject>* O = nullptr; const TSharedPtr<FJsonValue> A = E->TryGetObject(O) ? (*O)->TryGetField(TEXT("apply")) : nullptr; G.Add(A ? P.Group(A) : -1); }
			for (const int32 S : *Of) if (!Done.Contains(S)) { FPlan::FState& T = P.States.AddDefaulted_GetRef(); T.State = S; T.bMultipart = true; for (int32 i = 0; i < Multi->Num(); ++i) { const TSharedPtr<FJsonObject>* C = nullptr; if (G[i] >= 0 && (!(*Multi)[i]->AsObject()->TryGetObjectField(TEXT("when"), C) || FPlan::When(*C, GMCBlockRegistry.States[S].Props))) T.Groups.Add(G[i]); } Done.Add(S, 1); }
		}
		if (Own) for (const int32 S : *Of) if (!Done.Contains(S)) { const int32 K = P.Bake(MCModels_MissingVariant()); FPlan::FGroup G; G.Vars.Add({ K, 1 }); FPlan::FState& T = P.States.AddDefaulted_GetRef(); T.State = S; T.Groups.Add(P.Groups.Add(G)); } // no variant for a state: the missing model
	}
	TSet<FString> Tex; for (const FMCPackModel& M : P.Baked) for (const auto& Q : M.Quads) Tex.Add(Q.Texture); for (FString T : Tex) { T.RemoveFromStart(TEXT("minecraft:")); if (T.IsEmpty()) T = TEXT("missingno"); P.NewTex.Add(T); }
}

void FMCModelStore::Build(const FPlan& P)
{ MC_MEM("Models");
	const FMCAtlasLayout& L = MCAtlas(); const int32 Base = Parts.Num();
	if (GMCServerPackTextures.Num()) for (FMCModelPart& Pt : Parts) for (FMCBakedQuad& Q : Pt.Quads) // a new picture for an old model: solid, with holes or see-through follows it
		if (Q.Tile != 0xFFFF && GMCServerPackTextures.Contains(MCAtlas_TexturePath(L.Names[Q.Tile])))
		{
			float U0, V0, U1, V1; L.FrameUV(Q.Tile, 0, U0, V0, U1, V1); const float DU = FMath::Max(U1 - U0, 1e-9f), DV = FMath::Max(V1 - V0, 1e-9f); const auto Rnd = [](float F) { return FMath::RoundToFloat(F * 64.0f) / 64.0f; };
			Q.Layer = (uint8)(Q.Layer == 2 && MCModels_ForcedClear(L.Names[Q.Tile]) ? 2 : 0) ? 2 : MCModels_LayerOf(MCAtlas_Transparency(Q.Tile, Rnd((FMath::Min(FMath::Min(Q.AU[0], Q.AU[1]), FMath::Min(Q.AU[2], Q.AU[3])) - U0) / DU), Rnd((FMath::Min(FMath::Min(Q.AV[0], Q.AV[1]), FMath::Min(Q.AV[2], Q.AV[3])) - V0) / DV), Rnd((FMath::Max(FMath::Max(Q.AU[0], Q.AU[1]), FMath::Max(Q.AU[2], Q.AU[3])) - U0) / DU), Rnd((FMath::Max(FMath::Max(Q.AV[0], Q.AV[1]), FMath::Max(Q.AV[2], Q.AV[3])) - V0) / DV)));
		}
	for (const FMCPackModel& M : P.Baked)
	{
		FMCModelPart& Pt = Parts.AddDefaulted_GetRef(); Pt.bAO = M.bAO;
		for (const int32 Pass : { 0, 1, 2, 3, 4, 5, 6 }) for (const FMCPackModel::FQuad& S : M.Quads) // QuadCollection: the hidden-by-neighbour ones by side, then the others... the order only matters for layers over the same face
		{
			if ((S.Cull < 0 ? 6 : S.Cull) != Pass) continue; FMCBakedQuad& Q = Pt.Quads.AddDefaulted_GetRef(); Q.Cull = S.Cull; Q.Dir = S.Dir; Q.Tint = S.Tint; Q.ShadeDir = S.ShadeDir; Q.Emission = S.Emission; FMemory::Memcpy(Q.Pos, S.P, sizeof(Q.Pos)); FString T = S.Texture; T.RemoveFromStart(TEXT("minecraft:")); int32 I = L.Find(T); if (I < 0) I = L.Find(TEXT("missingno"));
			Q.Tile = I < 0 ? 0xFFFF : (uint16)I; Q.Layer = S.bForce ? 2 : MCModels_LayerOf(MCAtlas_Transparency(I, S.Part[0], S.Part[1], S.Part[2], S.Part[3])); FillUV(Q, S.U, S.V);
		}
		Lift(Pt);
	}
	TMap<FString, int32> Same;
	for (const FPlan::FState& S : P.States)
	{
		if (!States.IsValidIndex(S.State)) continue; FString K = S.bMultipart ? TEXT("m") : TEXT("v"); for (const int32 G : S.Groups) K += FString::Printf(TEXT(",%d"), G); if (const int32* F = Same.Find(K)) { States[S.State].Model = *F; continue; }
		FMCStateModel M; M.bMultipart = S.bMultipart; for (const int32 G : S.Groups) { FMCStateModel::FGroup& O = M.Groups.AddDefaulted_GetRef(); for (const FPlan::FVar& V : P.Groups[G].Vars) { O.Entries.Add({ Base + V.Model, V.Weight }); O.Total += V.Weight; M.bAnyQuads |= Parts[Base + V.Model].Quads.Num() > 0; } }
		States[S.State].Model = Same.Add(K, Models.Add(MoveTemp(M)));
	}
}

void FMCModelStore::ApplyPacks() // game thread
{ MC_MEM("Models");
	static bool bMaps = false; const bool bWas = bMaps; bMaps = false; for (const TCHAR* N : { TEXT("grass"), TEXT("foliage"), TEXT("dry_foliage") }) bMaps |= GMCServerPackTextures.Contains(FString(TEXT("assets/minecraft/textures/colormap/")) + N + TEXT(".png"));
	if (bMaps || bWas) { if (GMCBiomeOrder.Num()) MCBiomeColors_Build(TArray<FString>(GMCBiomeOrder)); if (UWorld* W = GEngine && GEngine->GameViewport ? GEngine->GameViewport->GetWorld() : nullptr) if (UMCWorldManager* X = W->GetSubsystem<UMCWorldManager>()) X->RemeshAll(); }
	bool bBlocks = false; for (const auto& K : GMCServerPackModelJson) if (!K.Key.Contains(TEXT("|")) || K.Key.StartsWith(TEXT("blockstates|"))) { bBlocks = true; break; }
	bool bTex = false; for (const auto& K : GMCServerPackTextures) if (K.Key.Contains(TEXT("/textures/block/"))) { bTex = true; break; } if (!bBlocks && !bTex && !bPacked) return;
	const double T0 = FPlatformTime::Seconds(); MCLoadBlockAtlas(); FPlan P; if (bBlocks) Gather(P); MCAtlas_Restitch(P.NewTex); bPacked = bBlocks || bTex; FMCModelStore* N = new FMCModelStore(); N->Load(); if (bPacked) N->Build(P); GStore.store(N, std::memory_order_release);
	UE_LOG(LogMCUnreal, Log, TEXT("PACK: block models made again: %d models for %d states, %.0f ms"), P.Baked.Num(), P.States.Num(), (FPlatformTime::Seconds() - T0) * 1000.0);
	MCParticles_AtlasChanged(); if (UWorld* W = GEngine && GEngine->GameViewport ? GEngine->GameViewport->GetWorld() : nullptr) if (UMCWorldManager* M = W->GetSubsystem<UMCWorldManager>()) M->RemeshAll();
}

// mc.test.bakeall: every block state of the game made from its jsons by the code above, against the models the Java client baked. Needs no graphics.
void MCModels_Compare()
{
	MCLoadBlockAtlas(); const double T0 = FPlatformTime::Seconds(); const FMCModelStore& A = FMCModelStore::Get(); FMCModelStore::FPlan P; P.bAll = true; FMCModelStore::Gather(P); FMCModelStore B; B.Load(); B.Build(P); int32 Same = 0, Bad = 0, Skipped = 0; TMap<FString, int32> Why; TSet<FString> Told; FString Say; TSet<int32> Got; for (const auto& S : P.States) Got.Add(S.State);
	for (int32 i = 0; i < A.States.Num(); ++i)
	{
		const FMCStateModel* X = A.Model(i); if (!Got.Contains(i)) { ++Skipped; continue; } const FMCStateModel* Y = B.Model(i); FString W; const FString Name = GMCBlockRegistry.States.IsValidIndex(i) ? GMCBlockRegistry.States[i].Name : FString();
		if (!X || !Y) { if ((X && X->bAnyQuads) || (Y && Y->bAnyQuads)) W = TEXT("no model"); }
		else if (X->Groups.Num() != Y->Groups.Num()) W = FString::Printf(TEXT("groups %d/%d"), X->Groups.Num(), Y->Groups.Num());
		else for (int32 g = 0; g < X->Groups.Num() && W.IsEmpty(); ++g)
		{
			const auto& GX = X->Groups[g]; const auto& GY = Y->Groups[g]; if (GX.Entries.Num() != GY.Entries.Num() || GX.Total != GY.Total) { W = TEXT("weights"); break; }
			for (int32 e = 0; e < GX.Entries.Num() && W.IsEmpty(); ++e)
			{
				const FMCModelPart& PX = A.Parts[GX.Entries[e].Part]; const FMCModelPart& PY = B.Parts[GY.Entries[e].Part]; if (PX.bAO != PY.bAO) W = TEXT("ao"); if (PX.Quads.Num() != PY.Quads.Num()) { W = FString::Printf(TEXT("quads %d/%d"), PX.Quads.Num(), PY.Quads.Num()); break; }
				for (const FMCBakedQuad& Q : PX.Quads)
				{
					const TCHAR* Best = TEXT("shape"); bool bHit = false;
					for (const FMCBakedQuad& K : PY.Quads)
					{
						bool bPos = true; for (int32 k = 0; k < 12; ++k) bPos &= FMath::Abs(Q.Pos[k] - K.Pos[k]) < 0.004f; if (!bPos) continue; if (Q.Tile != K.Tile) { Best = TEXT("texture"); continue; }
						bool bUv = true; for (int32 k = 0; k < 4; ++k) bUv &= FMath::Abs(Q.AU[k] - K.AU[k]) < 2e-5f && FMath::Abs(Q.AV[k] - K.AV[k]) < 2e-5f; if (!bUv) { Best = TEXT("uv"); continue; }
						if (Q.Cull != K.Cull) Best = TEXT("cull"); else if (Q.Dir != K.Dir) Best = TEXT("dir"); else if (Q.Tint != K.Tint || Q.ShadeDir != K.ShadeDir || Q.Emission != K.Emission) Best = TEXT("tint"); else if (Q.Layer != K.Layer) Best = TEXT("layer"); else { bHit = true; break; }
					}
					if (!bHit) { W = Best; Say = FString::Printf(TEXT("dir %d tile %s layer %d cull %d pos %.3f %.3f %.3f .. %.3f %.3f %.3f"), Q.Dir, Q.Tile == 0xFFFF ? TEXT("-") : *MCAtlas().Names[Q.Tile], Q.Layer, Q.Cull, Q.Pos[0], Q.Pos[1], Q.Pos[2], Q.Pos[6], Q.Pos[7], Q.Pos[8]); for (const FMCBakedQuad& K : PY.Quads) if (K.Dir == Q.Dir) Say += FString::Printf(TEXT(" | tile %s layer %d cull %d pos %.3f %.3f %.3f"), K.Tile == 0xFFFF ? TEXT("-") : *MCAtlas().Names[K.Tile], K.Layer, K.Cull, K.Pos[0], K.Pos[1], K.Pos[2]); break; }
				}
			}
		}
		if (W.IsEmpty()) { ++Same; continue; } ++Bad; int32& C = Why.FindOrAdd(W); ++C; if (!Told.Contains(W + Name) && Told.Num() < 400) { Told.Add(W + Name); UE_LOG(LogMCUnreal, Warning, TEXT("BAKEALL %s: %s %d %s"), *W, *Name, i, *Say.Left(230)); } Say.Reset();
	}
	FString Sum; for (const auto& K : Why) Sum += FString::Printf(TEXT(" %s=%d"), *K.Key, K.Value); UE_LOG(LogMCUnreal, Log, TEXT("BAKEALL done: %d the same, %d different, %d without block state file, %d models, %.0f ms;%s"), Same, Bad, Skipped, P.Baked.Num(), (FPlatformTime::Seconds() - T0) * 1000.0, *Sum);
}
static FAutoConsoleCommand GMCBakeAll(TEXT("mc.test.bakeall"), TEXT("compare the block model baker with the baked models"), FConsoleCommandDelegate::CreateStatic(&MCModels_Compare));

// mc.test.packblocks: a made-up pack (64 px bricks, an animated new texture, a half block for coarse_dirt) goes in and out again; shapes, sheet and pixels are looked at. Needs no graphics.
static void MCModels_PackCheck()
{
	const auto Say = [](bool b, const FString& W) { UE_LOG(LogMCUnreal, Log, TEXT("PACKBLOCKS %s %s"), b ? TEXT("PASS") : TEXT("FAIL"), *W); };
	if (GMCServerPackTextures.Num() || GMCServerPackModelJson.Num()) { Say(false, TEXT("a pack is loaded, take it out first")); return; }
	const auto Pic = [](int32 W, int32 H, TFunctionRef<FColor(int32, int32)> C) { FMCGPackTexture T; T.W = W; T.H = H; T.BGRA.SetNumUninitialized(W * H * 4); for (int32 Y = 0; Y < H; ++Y) for (int32 X = 0; X < W; ++X) { const FColor K = C(X, Y); uint8* D = &T.BGRA[(Y * W + X) * 4]; D[0] = K.B; D[1] = K.G; D[2] = K.R; D[3] = K.A; } return T; };
	const auto Id = [](const TCHAR* N) { for (int32 i = 0; i < GMCBlockRegistry.States.Num(); ++i) if (GMCBlockRegistry.States[i].Name == N) return i; return 0; };
	const auto First = [](int32 S) -> const FMCModelPart* { const FMCStateModel* M = FMCModelStore::Get().Model(S); if (!M) return nullptr; TArray<const FMCModelPart*, TInlineAllocator<8>> P; FMCModelStore::Get().Collect(*M, FMCModelStore::Get().State(S), 0, 0, 0, P); return P.Num() ? P[0] : nullptr; };
	const auto Pixel = [](float U, float V) { const FMCAtlasLayout& L = MCAtlas(); const int32 X = FMath::Clamp((int32)(U * L.W), 0, L.W - 1), Y = FMath::Clamp((int32)(V * L.H), 0, L.H - 1); const uint8* P = &MCAtlasPixels()[((int64)Y * L.W + X) * 4]; return FColor(P[2], P[1], P[0], P[3]); };
	MCLoadBlockAtlas(); const int32 Bricks = Id(TEXT("bricks")), Dirt = Id(TEXT("coarse_dirt")), Stone = Id(TEXT("stone")); const auto Mid = [&](int32 S) { const FMCModelPart* P = First(S); if (!P || !P->Quads.Num()) return FColor(0, 0, 0, 0); const FMCBakedQuad& Q = P->Quads[0]; return Pixel(Q.AU[0] * .7f + Q.AU[2] * .3f, Q.AV[0] * .7f + Q.AV[2] * .3f); };
	const FColor Stone0 = Mid(Stone), Bricks0 = Mid(Bricks), Dirt0 = Mid(Dirt); const int32 W0 = MCAtlas().W, H0 = MCAtlas().H;
	GMCServerPackTextures.Add(TEXT("assets/minecraft/textures/block/bricks.png"), Pic(64, 64, [](int32 X, int32) { return X < 32 ? FColor(20, 230, 20) : FColor(230, 20, 20); }));
	GMCServerPackTextures.Add(TEXT("assets/tst/textures/block/sky.png"), Pic(32, 96, [](int32, int32 Y) { return Y < 32 ? FColor(20, 20, 240) : Y < 64 ? FColor(20, 240, 240) : FColor(240, 240, 20, 128); })); GMCServerPackMeta.Add(TEXT("assets/tst/textures/block/sky.png"), TEXT("{\"animation\":{\"frametime\":3,\"frames\":[1,0,{\"index\":2,\"time\":9}]}}"));
	GMCServerPackModelJson.Add(TEXT("tst:block/half"), TEXT("{\"textures\":{\"a\":\"tst:block/sky\"},\"elements\":[{\"from\":[0,0,0],\"to\":[16,8,16],\"faces\":{\"up\":{\"texture\":\"#a\"},\"north\":{\"texture\":\"#a\",\"cullface\":\"north\"}}}]}"));
	GMCServerPackModelJson.Add(TEXT("blockstates|minecraft:coarse_dirt"), TEXT("{\"variants\":{\"\":{\"model\":\"tst:block/half\",\"y\":90}}}"));
	MCPackModels_Clear(); FMCModelStore::ApplyPacks(); MCApplyPackAtlasOverrides(); const FMCAtlasLayout& L = MCAtlas(); const int32 Sky = L.Find(TEXT("tst:block/sky"));
	Say(L.W * L.H >= W0 * H0 && Sky >= 0, FString::Printf(TEXT("sheet %dx%d -> %dx%d, new texture %d"), W0, H0, L.W, L.H, Sky)); Say(Sky >= 0 && L.Anims[Sky].FrameCount == 3 && L.Anims[Sky].FrameTime == 3 && L.Anims[Sky].FrameH == 32, TEXT("animation of the new texture"));
	const FMCModelPart* D = First(Dirt); bool bUp = false, bEast = false, bLayer = true; if (D) for (const FMCBakedQuad& Q : D->Quads) { if (Q.Dir == 1) bUp = FMath::IsNearlyEqual(Q.Pos[1], 0.5f); if (Q.Dir == 5 && Q.Cull == 5) bEast = true; bLayer &= Q.Layer == 2 && Q.Tile == Sky; } Say(D && D->Quads.Num() == 2 && bUp && bEast && bLayer, FString::Printf(TEXT("half block turned by 90: %d faces, top %d, north became east %d, see-through %d"), D ? D->Quads.Num() : 0, bUp, bEast, bLayer));
	Say(Mid(Stone) == Stone0, TEXT("a block the pack leaves alone keeps its picture")); { const FMCModelPart* P = First(Bricks); const FMCBakedQuad& Q = P->Quads[0]; float A = 9, B = -9; for (const float U : Q.AU) { A = FMath::Min(A, U); B = FMath::Max(B, U); } const float V = (Q.AV[0] + Q.AV[2]) * .5f; const FColor X = Pixel(FMath::Lerp(A, B, .1f), V), Y = Pixel(FMath::Lerp(A, B, .9f), V); Say(X.G > 200 && Y.R > 200 && FMath::RoundToInt((B - A) * L.W) == 64, FString::Printf(TEXT("64 px bricks: %s %s, %.1f px wide"), *X.ToString(), *Y.ToString(), (B - A) * L.W)); }
	MCModels_Compare();
	GMCServerPackTextures.Empty(); GMCServerPackMeta.Empty(); GMCServerPackModelJson.Empty(); MCPackModels_Clear(); FMCModelStore::ApplyPacks(); MCApplyPackAtlasOverrides(); Say(MCAtlas().W == W0 && MCAtlas().H == H0 && Mid(Stone) == Stone0 && Mid(Bricks) == Bricks0 && Mid(Dirt) == Dirt0, TEXT("pack out: everything as before")); MCModels_Compare(); UE_LOG(LogMCUnreal, Log, TEXT("PACKBLOCKS done"));
}
static FAutoConsoleCommand GMCPackBlocks(TEXT("mc.test.packblocks"), TEXT("a made-up pack in and out, block shapes and texture sheet"), FConsoleCommandDelegate::CreateStatic(&MCModels_PackCheck));
