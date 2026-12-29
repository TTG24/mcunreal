#include "MCChunkMesher.h"
#include "Render/MCAtlasLayout.h"
#include "World/MCEnvironment.h"
#include "World/MCModels.h"
#include "MCUnreal.h"
#include "Render/MCTextureUtil.h"
#include "HAL/ConsoleManager.h"

using namespace GMCBlockModels;

static TAutoConsoleVariable<int32> CVarMCAO(
	TEXT("mc.render.ao"), 1,
	TEXT("Baked per-vertex ambient occlusion (1, vanilla 26.4 BlockModelLighter) vs flat (0). "));

static TAutoConsoleVariable<int32> CVarMCCutoutLeaves(
	TEXT("mc.render.cutoutleaves"), 1,
	TEXT("Leaves in the solid pass when 0. Synced from GMCOptions 'cutoutLeaves'."));

static TAutoConsoleVariable<int32> CVarMCBiomeBlendRadius(
	TEXT("mc.render.biomeblendradius"), 2,
	TEXT("Biome colour blend radius 0..7 (ClientLevel.calculateBlockTint :1002-1024). Synced from GMCOptions 'biomeBlendRadius'."));

namespace
{
	// Smooth light. The four neighbours that touch a face, as sides of the block (0 down, 1 up, 2 north, 3 south, 4 west, 5 east): two along one edge direction, two along the
	// other. Corner i of the face lies towards the pair TouchPair(i); an odd side is the far end of its axis.
	const uint8 GTouch[6][4] = { { 4, 5, 2, 3 }, { 5, 4, 2, 3 }, { 1, 0, 5, 4 }, { 4, 5, 0, 1 }, { 1, 0, 2, 3 }, { 0, 1, 2, 3 } };
	struct FTouchPair { uint8 A, B; };
	FTouchPair TouchPair(int32 Dir, int32 i) { return { GTouch[Dir][i < 2 ? 0 : 1], GTouch[Dir][i == 0 || i == 3 ? 3 : 2] }; }
	// How much light sample i counts at corner v of a face that does not fill its side: the closer the corner lies to that sample, the more (Shape = the face's bounds, then 1 - bounds).
	float TouchWeight(const float Shape[12], int32 Dir, int32 v, int32 i)
	{
		const FTouchPair At = TouchPair(Dir, v), To = TouchPair(Dir, i); return Shape[At.A + (To.A & 1 ? 0 : 6)] * Shape[At.B + (To.B & 1 ? 0 : 6)];
	}

	// ---------------------------------------------------------------- vanilla block lighting
	int32 PackLight(int32 Block, int32 Sky) { return Block << 4 | Sky << 20; }
	int32 SkyOf(int32 P) { return P >> 20 & 15; }
	int32 BlockOf(int32 P) { return P >> 4 & 15; }
	int32 SmoothBlend(int32 A, int32 B, int32 C, int32 Center)
	{
		if (SkyOf(Center) > 2 || BlockOf(Center) > 2)
			for (int32* N : { &A, &B, &C }) { if (*N == 0) *N = Center; else if (SkyOf(*N) == 0) *N |= Center & 0xFF0000; }
		return (A + B + C + Center) >> 2 & 16711935;
	}
	int32 WithEmission(int32 L, int32 E) { return E == 0 ? L : PackLight(FMath::Max(BlockOf(L), E), FMath::Max(SkyOf(L), E)); }

	// States and light of one section plus two blocks around it (the lighter looks that far).
	struct FSectionCache
	{
		static constexpr int32 N = 20;
		uint32 State[N * N * N]; int32 Light[N * N * N]; const FMCRenderState* Facts[N * N * N];
		int32 BX, BY, BZ;
		static int32 Idx(int32 X, int32 Y, int32 Z) { return ((Y + 2) * N + Z + 2) * N + X + 2; } // section-local, -2..17
		void Fill(const FMCWorldAccess& W, int32 X0, int32 Y0, int32 Z0, bool bSky)
		{
			BX = X0; BY = Y0; BZ = Z0; const FMCModelStore& M = FMCModelStore::Get();
			for (int32 Y = -2, i = 0; Y < 18; ++Y) for (int32 Z = -2; Z < 18; ++Z) for (int32 X = -2; X < 18; ++X, ++i)
			{
				State[i] = W.GetStateId(X0 + X, Y0 + Y, Z0 + Z); Facts[i] = &M.State(State[i]);
				Light[i] = PackLight(W.GetBlockLight(X0 + X, Y0 + Y, Z0 + Z), bSky ? W.GetSkyLight(X0 + X, Y0 + Y, Z0 + Z) : 0);
			}
		}
		int32 Coords(int32 I) const { return Coords(*Facts[I], I); }
		int32 Coords(const FMCRenderState& S, int32 I) const
		{
			if (S.Flags & FMCRenderState::Emissive) return 15728880;
			return BlockOf(Light[I]) < S.LightEmission ? (Light[I] & 0xFF0000) | S.LightEmission << 4 : Light[I];
		}
	};
	struct FQuadLight { uint8 Bright[4]; int32 Coords[4]; };
	uint8 As8(float V) { return (uint8)FMath::FloorToInt32(V * 255.0f); }

	float CardinalLight(int32 Dir, bool bNether) { static const float D[6] = { 0.5f, 1.0f, 0.8f, 0.8f, 0.6f, 0.6f }; return bNether && Dir < 2 ? 0.9f : D[Dir]; }

	void QuadShape(const FMCBakedQuad& Q, const FMCRenderState& S, float Shape[12], bool& bPartial, bool& bCubic) // prepareQuadShape
	{
		float Mn[3] = { 32, 32, 32 }, Mx[3] = { -32, -32, -32 };
		for (int32 k = 0; k < 4; ++k) for (int32 a = 0; a < 3; ++a) { Mn[a] = FMath::Min(Mn[a], Q.Pos[k * 3 + a]); Mx[a] = FMath::Max(Mx[a], Q.Pos[k * 3 + a]); }
		const float V[6] = { Mn[1], Mx[1], Mn[2], Mx[2], Mn[0], Mx[0] }; for (int32 i = 0; i < 6; ++i) { Shape[i] = V[i]; Shape[i + 6] = 1.0f - V[i]; }
		const int32 A = Q.Dir < 2 ? 1 : Q.Dir < 4 ? 2 : 0, T0 = A == 0 ? 1 : 0, T1 = A == 2 ? 1 : 2;
		bPartial = Mn[T0] >= 1.0e-4f || Mn[T1] >= 1.0e-4f || Mx[T0] <= 0.9999f || Mx[T1] <= 0.9999f;
		bCubic = Mn[A] == Mx[A] && ((Q.Dir & 1 ? Mx[A] > 0.9999f : Mn[A] < 1.0e-4f) || (S.Flags & FMCRenderState::CollisionFull));
	}

	const int32 DirStep[6] = { -FSectionCache::N * FSectionCache::N, FSectionCache::N * FSectionCache::N, -FSectionCache::N, FSectionCache::N, -1, 1 };

	void LightSmooth(const FSectionCache& C, const FMCRenderState& S, int32 I, const FMCBakedQuad& Q, bool bNether, FQuadLight& Out) // prepareQuadAmbientOcclusion
	{
		float Shape[12]; bool bPartial, bCubic; QuadShape(Q, S, Shape, bPartial, bCubic);
		const int32 D = DirStep[Q.Dir], Base = bCubic ? I + D : I; const uint8* Cr = GTouch[Q.Dir];
		int32 L[4]; float Sh[4]; bool bPerm[4];
		for (int32 c = 0; c < 4; ++c) { const int32 P = Base + DirStep[Cr[c]]; L[c] = C.Coords(P); Sh[c] = C.Facts[P]->Shade; bPerm[c] = (C.Facts[P + D]->Flags & FMCRenderState::LightPermeable) != 0; }
		auto Corner = [&](int32 a, int32 b, float& OutS, int32& OutL) // vanilla falls back to corner 0 in all four cases
		{
			if (!bPerm[b] && !bPerm[a]) { OutS = Sh[0]; OutL = L[0]; return; }
			const int32 P = Base + DirStep[Cr[a]] + DirStep[Cr[b]]; OutS = C.Facts[P]->Shade; OutL = C.Coords(P);
		};
		float S02, S03, S12, S13; int32 L02, L03, L12, L13; Corner(0, 2, S02, L02); Corner(0, 3, S03, L03); Corner(1, 2, S12, L12); Corner(1, 3, S13, L13);
		const int32 LC = bCubic || !(C.Facts[I + D]->Flags & FMCRenderState::SolidRender) ? C.Coords(I + D) : C.Coords(I);
		const float SC = C.Facts[Base]->Shade;
		const float T[4] = { (Sh[3] + Sh[0] + S03 + SC) * 0.25f, (Sh[2] + Sh[0] + S02 + SC) * 0.25f, (Sh[2] + Sh[1] + S12 + SC) * 0.25f, (Sh[3] + Sh[1] + S13 + SC) * 0.25f };
		const int32 K[4] = { SmoothBlend(L[3], L[0], L03, LC), SmoothBlend(L[2], L[0], L02, LC), SmoothBlend(L[2], L[1], L12, LC), SmoothBlend(L[3], L[1], L13, LC) };
		static const uint8 Remap[6][4] = { { 0, 1, 2, 3 }, { 2, 3, 0, 1 }, { 3, 0, 1, 2 }, { 0, 1, 2, 3 }, { 3, 0, 1, 2 }, { 1, 2, 3, 0 } };
		const float Card = CardinalLight(Q.ShadeDir >= 0 ? Q.ShadeDir : Q.Dir, bNether);
		for (int32 v = 0; v < 4; ++v)
		{
			const int32 O = Remap[Q.Dir][v]; float B = T[v]; int32 Lc = K[v];
			if (bPartial)
			{
				float w[4]; for (int32 i = 0; i < 4; ++i) w[i] = TouchWeight(Shape, Q.Dir, v, i);
				B = FMath::Clamp(T[0] * w[0] + T[1] * w[1] + T[2] * w[2] + T[3] * w[3], 0.0f, 1.0f);
				float Sk = 0, Bl = 0; for (int32 i = 0; i < 4; ++i) { Sk += (K[i] >> 16 & 255) * w[i]; Bl += (K[i] & 255) * w[i]; }
				Lc = ((int32)Bl & 255) | ((int32)Sk & 255) << 16;
			}
			Out.Bright[O] = (uint8)(int32)(As8(B) * Card); Out.Coords[O] = Lc;
		}
	}

	void FluidSpriteUV(const UMCBlockRegistry& Reg, int32 Tile, float SU, float SV, float& AU, float& AV)
	{
		if (Reg.Tiles.IsValidIndex(Tile))
		{
			float FU0, FV0, FU1, FV1;
			MCAtlas().FrameUV((uint16)Tile, 0, FU0, FV0, FU1, FV1);
			AU = FU0 + SU * (FU1 - FU0);
			AV = FV0 + SV * (FV1 - FV0);
		}
		else { AU = 0.0f; AV = 0.0f; }
	}
	thread_local bool GMeshFar = false;
	bool IsLeaves(const FMCModelStore& Models, const FMCRenderState& S) { const int64 Id = &S - &Models.State(0); return Id >= 0 && Id < 37840 && (GCBStateSkip[Id] & 64) != 0; }
	template <class FTint> void EmitBaked(const FSectionCache& Cache, const FMCModelStore& Models, const FMCStateModel& Baked, const FMCRenderState& RS, int32 I, int32 WX, int32 WY, int32 WZ,
		const FVector3f& Off, bool bNether, bool bLeaves, FTint& BiomeTint, FMCChunkMeshData& Out, int32* DirQuads)
	{
		TArray<const FMCModelPart*, TInlineAllocator<8>> PickedParts; Models.Collect(Baked, RS, WX, WY, WZ, PickedParts);
		const FVector3f Shift = Off + FMCModelStore::Offset(RS, WX, WZ) * 16.0f;
		const bool bAO = CVarMCAO.GetValueOnAnyThread() != 0 && RS.LightEmission == 0 && PickedParts.Num() && PickedParts[0]->bAO;
		static const auto IsSnow = [](uint32 Id) { const FMCBlockState* B = GMCBlockRegistry.GetState(Id); return B && (B->Name == TEXT("snow") || B->Name == TEXT("minecraft:snow")); }; static uint32 SnowLo = 1, SnowHi = 0; static const bool bSnowKnown = [] { for (uint32 i = 0; i < 37840; ++i) if (IsSnow(i)) { if (SnowHi < SnowLo) SnowLo = i; SnowHi = i; } return true; }(); (void)bSnowKnown;
		const int64 Me = &RS - &Models.State(0); const bool bOnLeaves = Me >= SnowLo && Me <= SnowHi && IsLeaves(Models, *Cache.Facts[I + DirStep[0]]); // a layer of snow on leaves sways with them (MCLit.cpp MakeUltra): the mark is 121 in the vertex alpha
		int32 FaceKnown = 0, FaceShown = 0; FColor TintOf[2]; bool bTinted[2] = { false, false };
		for (const FMCModelPart* Part : PickedParts) for (const FMCBakedQuad& Q : Part->Quads)
		{
			if (Q.Cull >= 0)
			{
				if (!(FaceKnown >> Q.Cull & 1)) { FaceKnown |= 1 << Q.Cull; if (Models.ShouldRenderFace(RS, *Cache.Facts[I + DirStep[Q.Cull]], Q.Cull) && !(bLeaves && GMeshFar && IsLeaves(Models, *Cache.Facts[I + DirStep[Q.Cull]]))) FaceShown |= 1 << Q.Cull; }
				if (!(FaceShown >> Q.Cull & 1)) continue;
			}
			if (Q.Tile == 0xFFFF) continue;
			FQuadLight L;
			if (bAO) LightSmooth(Cache, RS, I, Q, bNether, L);
			else // tesselateFlat
			{
				int32 At = I;
				if (Q.Cull >= 0) At = I + DirStep[Q.Cull];
				else { float Shape[12]; bool bPartial, bCubic; QuadShape(Q, RS, Shape, bPartial, bCubic); if (bCubic) At = I + DirStep[Q.Dir]; }
				const int32 C = Cache.Coords(RS, At); const uint8 B = As8(CardinalLight(Q.ShadeDir >= 0 ? Q.ShadeDir : Q.Dir, bNether));
				for (int32 k = 0; k < 4; ++k) { L.Coords[k] = C; L.Bright[k] = B; }
			}
			FColor T = FColor::White;
			if (Q.Tint == 0 || Q.Tint == 1)
			{
				if (!bTinted[Q.Tint])
				{
					const auto& K = RS.Tint[Q.Tint]; bTinted[Q.Tint] = true;
					TintOf[Q.Tint] = K.Kind == 0 ? FColor::White : K.Kind == 1 ? FColor(K.R, K.G, K.B) : K.Kind == 6 ? BiomeTint(2, WX, WY - 1, WZ) : BiomeTint(K.Kind, WX, WY, WZ);
				}
				T = TintOf[Q.Tint];
			}
			const bool bFastLeaves = bLeaves && CVarMCCutoutLeaves.GetValueOnAnyThread() == 0;
			const bool bToSemi = Q.Layer == 2 && !bLeaves;
			TArray<FMCVertex>& VB = bToSemi ? Out.SemiVerts : Out.SolidVerts; TArray<int32>& TB = bToSemi ? Out.SemiTris : Out.SolidTris;
			const int32 Base = VB.Num();
			for (int32 k = 0; k < 4; ++k)
			{
				FMCVertex& V = VB.AddDefaulted_GetRef(); const int32 B = L.Bright[k], C = WithEmission(L.Coords[k], Q.Emission);
				V.Pos = FVector3f(Q.Pos[k * 3], Q.Pos[k * 3 + 1], Q.Pos[k * 3 + 2]) * 16.0f + Shift; V.UV = FVector2f(Q.AU[k], Q.AV[k]); V.Tile = Q.Tile;
				// Vertex alpha 0 = fast leaves, drawn without the alpha test (SOLID has no alpha cutout); 255 = everything else.
				V.Color = FColor((uint8)((T.R * B + 127) / 255), (uint8)((T.G * B + 127) / 255), (uint8)((T.B * B + 127) / 255), bFastLeaves ? 0 : bOnLeaves ? 121 : 255);
				V.BlockLight = (uint8)(C & 255); V.SkyLight = (uint8)(C >> 16 & 255);
			}
			TB.Append({ Base, Base + 1, Base + 2, Base, Base + 2, Base + 3 });
			++DirQuads[Q.Dir]; ++Out.LightSampleCount;
		}
	}
}

// ---- what hangs: chains, lanterns, signs. With ULTRA they swing (MCUltra.ush MCUltraHang). The free numbers of the vertex alpha tell the shader how: 1..120 = 1 + T (T - 1) / 2 + D, T the length of all that hangs together in blocks,
// D how many blocks of it are above this one; 127 = the place it is fixed at. 121 = snow that lies on leaves and goes along with them. 0 and 255 keep their meaning, and every other look reads 1..127 like 255 (MCTerrainVertexFactory.ush).
uint8 MCHang_Kind(uint32 StateId) // 1 chain, 2 lantern, 3 sign below a block, 4 sign at a wall; 0 does not hang
{
	static const TArray<uint8> Kinds = [] { TArray<uint8> K; K.SetNumZeroed(37840); for (uint32 i = 0; i < 37840; ++i) { const FMCBlockState* B = GMCBlockRegistry.GetState(i); if (!B) continue; const FString& N = B->Name; const FString* Ax = B->Props.Find(TEXT("axis")); const FString* Hg = B->Props.Find(TEXT("hanging"));
		K[i] = N.EndsWith(TEXT("chain")) && Ax && *Ax == TEXT("y") ? 1 : N.EndsWith(TEXT("lantern")) && Hg && *Hg == TEXT("true") ? 2 : N.EndsWith(TEXT("wall_hanging_sign")) ? 4 : N.EndsWith(TEXT("hanging_sign")) ? 3 : 0; } return K; }();
	return StateId < 37840 ? Kinds[StateId] : 0;
}
bool MCHang_At(uint32 Id, TFunctionRef<uint32(int32)> Rel, int32& D, int32& T) // Rel(n): the block n above (below: negative)
{
	const uint8 K = MCHang_Kind(Id); D = 0; T = 1; if (!K) return false; if (K == 4) return true; const auto Air = [](uint32 S) { const FMCBlockState* B = GMCBlockRegistry.GetState(S); return !B || B->Name.EndsWith(TEXT("air")) || B->Name.EndsWith(TEXT("water")); };
	while (D < 40 && MCHang_Kind(Rel(D + 1)) == 1) ++D; if (Air(Rel(D + 1))) return false; /* fixed to nothing: it stands in the air as it is */ int32 Below = 0; if (K == 1) { while (Below < 40 && MCHang_Kind(Rel(-Below - 1)) == 1) ++Below; const uint8 End = MCHang_Kind(Rel(-Below - 1)); if (End == 2 || End == 3) ++Below; else if (!Air(Rel(-Below - 1))) return false; /* held at both ends */ }
	T = D + 1 + Below; if (T > 15) { D -= T - 15; T = 15; } return D >= 0; // a very long one: only its lowest fifteen blocks move
}

FMCChunkMeshData FMC_BuildChunkMesh(const FMCChunk& Chunk, const UMCBlockRegistry& Reg, const FMCWorldAccess& World, bool bFar)
{ GMeshFar = bFar;
	FMCChunkMeshData Out;
	if (!Reg.bLoaded) return Out;

	const int32 BaseX = Chunk.ChunkX * 16;
	const int32 BaseZ = Chunk.ChunkZ * 16;
	const int32 MinY = Chunk.MinSectionY; // section INDEX of section 0: overworld -64/16 = -4 (MCChunk.h:132)

	int32 WaterOverlayTile = INDEX_NONE; // block/water_overlay, seen through glass and leaves
	int32 WaterTile = INDEX_NONE, LavaTile = INDEX_NONE, WaterFlowTile = INDEX_NONE, LavaFlowTile = INDEX_NONE;
	for (int32 t = 0; t < Reg.Tiles.Num(); ++t)
	{
		if (Reg.Tiles[t].Key == TEXT("block/water_still")) WaterTile = t;
		else if (Reg.Tiles[t].Key == TEXT("block/water_overlay")) WaterOverlayTile = t;
		else if (Reg.Tiles[t].Key == TEXT("block/lava_still")) LavaTile = t;
		else if (Reg.Tiles[t].Key == TEXT("block/water_flow")) WaterFlowTile = t;
		else if (Reg.Tiles[t].Key == TEXT("block/lava_flow")) LavaFlowTile = t;
	}

	const FMCModelStore& Models = FMCModelStore::Get();
	const FMCEnvironment& Env = FMCEnvironment::Get();
	const bool bSkyDim = Env.HasSkyLight(), bNether = Env.NetherShade();
	const TSharedPtr<const FMCBiomeColors, ESPMode::ThreadSafe> Colors = MCBiomeColors();
	TMap<int64, FColor> TintCache;
	const int32 BlendDist = CVarMCBiomeBlendRadius.GetValueOnAnyThread();
	auto BiomeTint = [&](int32 Kind, int32 X, int32 Y, int32 Z) -> FColor
	{
		const int64 Key = ((int64)(Y + 2048) << 24) | ((int64)Kind << 16) | ((X & 255) << 8) | (Z & 255); // BlendDist constant per build, not in key
		if (const FColor* F = TintCache.Find(Key)) return *F;
		int32 R = 0, G = 0, B = 0;
		for (int32 DZ = -BlendDist; DZ <= BlendDist; ++DZ) for (int32 DX = -BlendDist; DX <= BlendDist; ++DX)
		{
			int32 Id = World.GetBiomeId(X + DX, Y, Z + DZ); if (Id < 0) Id = World.GetBiomeId(X, Y, Z);
			FColor C(145, 189, 89);
			if (Colors && Colors->Grass.IsValidIndex(Id)) C = Kind == 2 ? MCBiome_GrassAt(*Colors, Id, X + DX, Z + DZ) : Kind == 3 ? Colors->Foliage[Id] : Kind == 4 ? Colors->Dry[Id] : Colors->Water[Id];
			R += C.R; G += C.G; B += C.B;
		}
		const int32 Count = (2 * BlendDist + 1) * (2 * BlendDist + 1);
		return TintCache.Add(Key, FColor((uint8)(R / Count), (uint8)(G / Count), (uint8)(B / Count)));
	};
	const TUniquePtr<FSectionCache> Cache = MakeUnique<FSectionCache>();

	int32 DirQuads[6] = { 0, 0, 0, 0, 0, 0 };

	for (int32 Sec = 0; Sec < Chunk.Sections.Num(); ++Sec)
	{
		const FMCSection& S = Chunk.Sections[Sec];
		if (S.bSingle && S.SingleStateId == 0) continue; // all air
		// NOTE: server sends single-value sections with nonEmptyCount==0 (e.g. the sapling
		// superflat test world), so only skip non-single empty sections.
		if (S.NonEmptyCount == 0 && !S.bSingle) continue;

		const int32 SecBaseY = (MinY + Sec) * 16;
		Cache->Fill(World, BaseX, SecBaseY, BaseZ, bSkyDim);
		for (int32 Y = 0; Y < 16; ++Y)
		{
			for (int32 Z = 0; Z < 16; ++Z)
			{
				for (int32 X = 0; X < 16; ++X)
				{
					const uint32 StateId = S.GetStateId(X, Y, Z);
					if (StateId == 0) continue;
					const FMCBlockState* Info = Reg.GetState(StateId);
					if (!Info) continue;
					const int32 WX = BaseX + X;
					const int32 WY = SecBaseY + Y;
					const int32 WZ = BaseZ + Z;
					// Vertices are CHUNK-LOCAL in X/Z, WORLD-Y up (FMCVertex.Pos doc, MCChunkMesher.h:16):
					// the chunk actor sits at (ChunkX*1600, -ChunkZ*1600, 0) (MCWorldManager.cpp GetOrCreateActor,
					// MCChunkActor.h:13-14), so vertex X/Z must NOT already include BaseX/BaseZ or the chunk is
					// offset twice (was: every chunk landed ChunkX*1600 further out — terrain ~490m behind the
					// camera -> 100% black P2 frame). World queries below still use WX/WY/WZ.
					// Model-space origin: MC block = 16 model units (CubeModel/FaceInfo quads span
					// 0..16 within a block), so the block origin is block index * 16, not the index.
					// (Was Off=(X,WY,Z): every block's quad spanned [idx, idx+16] instead of
					// [idx*16, idx*16+16] — 16x-overlapping 16m cubes; the camera ended up INSIDE a
					// solid block's black (sky-light-0, two-sided) inner shell -> 100% black frames.)
					const FVector3f Off((float)X * 16.0f, (float)WY * 16.0f, (float)Z * 16.0f);

					if (const FMCRenderState& FS = Models.State(StateId); FS.Fluid)
					{
						const int32 I = FSectionCache::Idx(X, Y, Z), F = FS.Fluid; const FMCRenderState* const* N = &Cache->Facts[I];
						const bool bLava = F == 2;
						auto Own = [](const FMCRenderState& S) { return S.Amount / 9.0f; };
						auto Height = [&](int32 P) { const FMCRenderState& S = *Cache->Facts[P]; return S.Fluid == F ? (Cache->Facts[P + DirStep[1]]->Fluid == F ? 1.0f : Own(S)) : S.Flags & FMCRenderState::Solid ? -1.0f : 0.0f; };
						auto Hidden = [&](int32 Dir, float H) { const uint8 C = N[DirStep[Dir]]->Cover[Dir ^ 1]; return C != 0 && (Dir == 1 ? C == 16 && H == 1.0f : H <= C / 16.0f); }; // isFaceOccludedByNeighbor
						auto Shown = [&](int32 Dir) { return N[DirStep[Dir]]->Fluid != F && FS.Cover[Dir] != 16; };
						const bool bUp = N[DirStep[1]]->Fluid != F, bDown = Shown(0) && !Hidden(0, 0.8888889f);
						const float HSelf = Height(I); float NW = 1, NE = 1, SW = 1, SE = 1;
						if (HSelf < 1.0f)
						{
							const float HN = Height(I + DirStep[2]), HS = Height(I + DirStep[3]), HW = Height(I + DirStep[4]), HE = Height(I + DirStep[5]);
							auto Avg = [&](float H2, float H1, int32 Corner)
							{
								if (H1 >= 1.0f || H2 >= 1.0f) return 1.0f;
								float Sum = 0, W = 0; auto Take = [&](float H) { if (H >= 0.8f) { Sum += H * 10.0f; W += 10.0f; } else if (H >= 0.0f) { Sum += H; W += 1.0f; } };
								if (H1 > 0.0f || H2 > 0.0f) { const float HC = Height(Corner); if (HC >= 1.0f) return 1.0f; Take(HC); }
								Take(HSelf); Take(H1); Take(H2); return Sum / W;
							};
							NE = Avg(HN, HE, I + DirStep[2] + DirStep[5]); NW = Avg(HN, HW, I + DirStep[2] + DirStep[4]); SE = Avg(HS, HE, I + DirStep[3] + DirStep[5]); SW = Avg(HS, HW, I + DirStep[3] + DirStep[4]);
						}
						const FColor T = bLava ? FColor::White : BiomeTint(5, WX, WY, WZ);
						auto LightAt = [&](int32 P) { const int32 A = Cache->Coords(P), B = Cache->Coords(P + DirStep[1]); return PackLight(FMath::Max(BlockOf(A), BlockOf(B)), FMath::Max(SkyOf(A), SkyOf(B))); };
						TArray<FMCVertex>& VB = bLava ? Out.SolidVerts : Out.LiquidVerts; TArray<int32>& TB = bLava ? Out.SolidTris : Out.LiquidTris;
						auto Face = [&](const FVector3f (&P)[4], const float (&U)[4], const float (&V)[4], int32 Tile, float Shade, int32 L, bool bBack)
						{
							if (Tile < 0) return;
							const int32 Base = VB.Num(), B = FMath::RoundToInt32(Shade * 255.0f);
							for (int32 k = 0; k < 4; ++k)
							{
								FMCVertex& Vt = VB.AddDefaulted_GetRef(); Vt.Pos = P[k] * 16.0f + Off; Vt.Tile = (uint16)Tile;
								FluidSpriteUV(Reg, Tile, FMath::Lerp(U[k], 0.5f, 0.0005f), FMath::Lerp(V[k], 0.5f, 0.0005f), Vt.UV.X, Vt.UV.Y);
								Vt.Color = FColor((uint8)(T.R * B / 255), (uint8)(T.G * B / 255), (uint8)(T.B * B / 255), 255); Vt.BlockLight = (uint8)(L & 255); Vt.SkyLight = (uint8)(L >> 16 & 255);
							}
							TB.Append({ Base, Base + 1, Base + 2, Base, Base + 2, Base + 3 });
							if (bBack) TB.Append({ Base, Base + 2, Base + 1, Base, Base + 3, Base + 2 });
						};
						bool bUpBack = false;
						for (int32 ox = -1; ox <= 1 && !bUpBack; ++ox) for (int32 oz = -1; oz <= 1; ++oz)
						{
							const FMCRenderState& A = *N[DirStep[1] + ox * DirStep[4] + oz * DirStep[2]];
							if (A.Fluid != F && !(A.Flags & FMCRenderState::SolidRender)) bUpBack = true;
						}
						const int32 Still = bLava ? LavaTile : WaterTile, Flow = bLava ? LavaFlowTile : WaterFlowTile;
						const float ShUp = CardinalLight(1, bNether), Lo = bDown ? 0.001f : 0.0f;
						if (bUp && !Hidden(1, FMath::Min(FMath::Min(NW, SW), FMath::Min(SE, NE))))
						{
							NW -= 0.001f; SW -= 0.001f; SE -= 0.001f; NE -= 0.001f;
							double FX = 0, FZ = 0;
							for (int32 D = 2; D < 6; ++D)
							{
								const FMCRenderState& Nb = *N[DirStep[D]]; if (Nb.Fluid && Nb.Fluid != F) continue;
								float NH = Own(Nb), Dist = 0.0f;
								if (NH == 0.0f)
								{
									if (!(Nb.Flags & FMCRenderState::BlocksFlow)) { const FMCRenderState& Bl = *N[DirStep[D] + DirStep[0]]; if ((!Bl.Fluid || Bl.Fluid == F) && Own(Bl) > 0.0f) Dist = Own(FS) - (Own(Bl) - 0.8888889f); }
								}
								else Dist = Own(FS) - NH;
								FX += (D == 5 ? 1 : D == 4 ? -1 : 0) * Dist; FZ += (D == 3 ? 1 : D == 2 ? -1 : 0) * Dist;
							}
							const FVector3f P[4] = { { 0, NW, 0 }, { 0, SW, 1 }, { 1, SE, 1 }, { 1, NE, 0 } };
							if (FX == 0.0 && FZ == 0.0) Face(P, { 0, 0, 1, 1 }, { 0, 1, 1, 0 }, Still, ShUp, LightAt(I), bUpBack);
							else
							{
								const float A = (float)FMath::Atan2(FZ, FX) - UE_HALF_PI, Sn = FMath::Sin(A) * 0.25f, Cs = FMath::Cos(A) * 0.25f;
								Face(P, { 0.5f - Cs - Sn, 0.5f - Cs + Sn, 0.5f + Cs + Sn, 0.5f + Cs - Sn }, { 0.5f - Cs + Sn, 0.5f + Cs + Sn, 0.5f + Cs - Sn, 0.5f - Cs - Sn }, Flow, ShUp, LightAt(I), bUpBack);
							}
						}
						if (bDown) Face({ { 0, Lo, 0 }, { 1, Lo, 0 }, { 1, Lo, 1 }, { 0, Lo, 1 } }, { 0, 1, 1, 0 }, { 0, 0, 1, 1 }, Still, CardinalLight(0, bNether), LightAt(I + DirStep[0]), false);
						for (int32 D = 2; D < 6; ++D)
						{
							const float H0 = D == 2 ? NW : D == 3 ? SE : D == 4 ? SW : NE, H1 = D == 2 ? NE : D == 3 ? SW : D == 4 ? NW : SE;
							if (!Shown(D) || Hidden(D, FMath::Max(H0, H1))) continue;
							constexpr float E = 0.001f;
							const float X0 = D == 2 ? 0.0f : D == 3 ? 1.0f : D == 4 ? E : 1.0f - E, X1 = D == 2 ? 1.0f : D == 3 ? 0.0f : X0, Z0 = D == 2 ? E : D == 3 ? 1.0f - E : D == 4 ? 1.0f : 0.0f, Z1 = D < 4 ? Z0 : 1.0f - Z0;
							const int32 Side = !bLava && WaterOverlayTile >= 0 && (N[DirStep[D]]->Flags & FMCRenderState::WaterOverlay) ? WaterOverlayTile : Flow;
							Face({ { X0, H0, Z0 }, { X1, H1, Z1 }, { X1, Lo, Z1 }, { X0, Lo, Z0 } }, { 0, 0.5f, 0.5f, 0 }, { (1 - H0) * 0.5f, (1 - H1) * 0.5f, 0.5f, 0.5f }, Side, ShUp * CardinalLight(D, bNether), LightAt(I), Side != WaterOverlayTile);
						}
					}

										const EMCSpecial Special = MCSpecial_KindOf(StateId);
					if (Special != EMCSpecial::None) Out.Specials.Add({ WX, WY, WZ, StateId, Special });

					if (const FMCStateModel* Baked = Models.Model(StateId); Baked && Baked->bAnyQuads)
					{
						// bit 6 of Skip = block class chain contains LeavesBlock (MCBlockRegistry.h:77).
						const int32 HangFrom = Out.SolidVerts.Num(); EmitBaked(*Cache, Models, *Baked, Models.State(StateId), FSectionCache::Idx(X, Y, Z), WX, WY, WZ, Off, bNether, (Info->Skip & 64) != 0, BiomeTint, Out, DirQuads);
						if (int32 Hd, Ht; MCHang_Kind(StateId) && MCHang_At(StateId, [&](int32 n) { return World.GetStateId(WX, WY + n, WZ); }, Hd, Ht)) for (int32 v = HangFrom; v < Out.SolidVerts.Num(); ++v)
						{
							const float Up = (Out.SolidVerts[v].Pos.Y - Off.Y) / 16.0f; const int32 At = Hd - (Up >= 0.9999f ? 1 : 0); Out.SolidVerts[v].Color.A = At < 0 || (Ht == 1 && Up > 0.874f && MCHang_Kind(StateId) == 4) ? 127 : (uint8)(1 + Ht * (Ht - 1) / 2 + At);
						}
						continue;
					}
				}
			}
		}
	}

	UE_LOG(LogMCNoise, Log, TEXT("MCBuildCensus: verts=%d semi=%d quads D=%d U=%d N=%d S=%d W=%d E=%d"),
		Out.SolidVerts.Num(), Out.SemiVerts.Num(), DirQuads[0], DirQuads[1], DirQuads[2], DirQuads[3], DirQuads[4], DirQuads[5]);

	return Out;
}

// MovingBlockFeatureRenderer: one block as if it stood alone at X, Y, Z with the light of the world around it. Vertices relative to the block. Game thread.
FMCChunkMeshData FMC_BuildSingleBlock(uint32 StateId, int32 X, int32 Y, int32 Z, const FMCWorldAccess& World)
{
	FMCChunkMeshData Out; const FMCModelStore& Models = FMCModelStore::Get(); const FMCStateModel* Baked = Models.Model(StateId); if (!Baked || !Baked->bAnyQuads) return Out;
	const FMCEnvironment& Env = FMCEnvironment::Get(); const bool bSky = Env.HasSkyLight(), bNether = Env.NetherShade();
	static FSectionCache* C = nullptr; if (!C) { C = new FSectionCache(); for (int32 i = 0; i < FSectionCache::N * FSectionCache::N * FSectionCache::N; ++i) { C->State[i] = 0; C->Light[i] = 0; C->Facts[i] = &Models.State(0); } }
	for (int32 DY = -2; DY <= 2; ++DY) for (int32 DZ = -2; DZ <= 2; ++DZ) for (int32 DX = -2; DX <= 2; ++DX) C->Light[FSectionCache::Idx(8 + DX, 8 + DY, 8 + DZ)] = PackLight(World.GetBlockLight(X + DX, Y + DY, Z + DZ), bSky ? World.GetSkyLight(X + DX, Y + DY, Z + DZ) : 0);
	const int32 I = FSectionCache::Idx(8, 8, 8); C->State[I] = StateId; C->Facts[I] = &Models.State(StateId);
	const TSharedPtr<const FMCBiomeColors, ESPMode::ThreadSafe> Colors = MCBiomeColors(); const int32 Id = World.GetBiomeId(X, Y, Z);
	auto Tint = [&](int32 Kind, int32 TX, int32, int32 TZ) { if (!Colors || !Colors->Grass.IsValidIndex(Id)) return FColor::White; return Kind == 2 ? MCBiome_GrassAt(*Colors, Id, TX, TZ) : Kind == 3 ? Colors->Foliage[Id] : Kind == 4 ? Colors->Dry[Id] : Colors->Water[Id]; };
	// cutoutLeaves leaf detection (no Reg here): GCBStateSkip bit 6 (MCBlockRegistry.h:77),
	// same 37840-state bound as GCBStateOf (MCBlockModels.generated.h:116488).
	const bool bLeaves = StateId < 37840 && (GCBStateSkip[StateId] & 64) != 0;
	int32 Dirs[6] = {}; EmitBaked(*C, Models, *Baked, *C->Facts[I], I, X, Y, Z, FVector3f::ZeroVector, bNether, bLeaves, Tint, Out, Dirs);
	C->State[I] = 0; C->Facts[I] = &Models.State(0); return Out;
}
