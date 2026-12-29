#include "MCChunkMesher.h"
#include "Render/MCAtlasLayout.h"
#include "World/MCEnvironment.h"
#include "World/MCModels.h"
#include "MCUnreal.h"
#include "Render/MCTextureUtil.h"
#include "HAL/ConsoleManager.h"

using namespace GMCBlockModels;

// MESHPOL Job 1 — mc.render.ao cvar (task card): 1 = baked per-vertex corner AO (default),
// 0 = flat (AO=3 on every corner, the pre-AO TEXA4 look). Toggling requires a chunk remesh
// (re-place a block via mc.test.setblock or rejoin) — AO is baked into vertex colors at mesh
// time, per the task card ("bake into existing VC at mesh time").
//
// Vanilla 26.4 AO mechanism (c264 source, cited per task card):
//   BlockModelLighter.java prepareQuadAmbientOcclusion :36-205 samples the 4 corner neighbors
//   (AdjacencyInfo.corners :292-562) and per-neighbor shade via Cache.getShadeBrightness
//   :688-707 -> BlockBehaviour.java:311-313 getShadeBrightness = isCollisionShapeFullBlock
//   ? 0.2F : 1.0F. Per-vertex brightness = (shadeA+shadeB+shadeCorner+shadeCenter)*0.25
//   (:189-192 non-smooth-blend branch). For full-block (shade 0.2) neighbors that average is
//   EXACTLY the classic AO table: 0 occ -> 1.0, 1 -> 0.8, 2 -> 0.6, 3 -> 0.4 (= 0.4+0.2*AO
//   with AO = 3 - occ, baked below). Diagonal rule: when both side neighbors are opaque the
//   corner is not sampled (lightPermeable shortcut :60-114, shadeCorner = shadeCenter) — the
//   classic (b1&&b2) ? 0 form below; flip-quad triangulation keeps the darker diagonal
//   (AmbientVertexRemap :603-636 picks the vertex order so the AO gradient follows the
//   shorter edge; our FaceInfo-order quads + fixed triangulation match for axis-aligned cubes).
//   Documented approximation vs 26.4: (a) non-full-block occluders (fences/slabs, shade 1.0)
//   still count as occ 1 here where vanilla averages them as bright; (b) we use single-sample
//   shade + the 0.4/0.6/0.8/1.0 multiplier table instead of LightCoordsUtil.smoothBlend
//   (:66-88) light-coords averaging — the task card prescribes exactly this bake.
static TAutoConsoleVariable<int32> CVarMCAO(
	TEXT("mc.render.ao"), 1,
	TEXT("Baked per-vertex ambient occlusion (1, vanilla 26.4 BlockModelLighter) vs flat (0). "));

// Q280: cutoutLeaves option (Options.java:221-226, default true). 1 = fancy: leaf quads stay in the
// TRANSLUCENT/Semi buffer; 0 = fast: forceOpaque (ModelBlockRenderer.java:46-47
// `forceOpaque = !cutoutLeaves && blockState.getBlock() instanceof LeavesBlock`; SectionCompiler.java:101
// picks opaqueQuadOutput). Toggling needs a remesh (synced in MCApplyMcOptions).
static TAutoConsoleVariable<int32> CVarMCCutoutLeaves(
	TEXT("mc.render.cutoutleaves"), 1,
	TEXT("Leaves in the solid pass when 0 (fast graphics, ModelBlockRenderer.java:46-47). Synced from GMCOptions 'cutoutLeaves'."));

// Q280: biomeBlendRadius option (Options.java:475-478 IntRange(0,7) default 2). Applied in the
// BiomeTint lambda below (ClientLevel.calculateBlockTint :1002-1024). Toggling needs a remesh.
static TAutoConsoleVariable<int32> CVarMCBiomeBlendRadius(
	TEXT("mc.render.biomeblendradius"), 2,
	TEXT("Biome colour blend radius 0..7 (ClientLevel.calculateBlockTint :1002-1024). Synced from GMCOptions 'biomeBlendRadius'."));

// VIS3 JOB 2: mc.grassdump — set to a block name (e.g. grass_block) and every quad emitted for
// that block on the next remesh is logged: buffer (Solid/Semi), vertex base index (= emission
// order inside the buffer), element index, face, tile index + atlas name, tint index, light,
// shade, corner brightness, and per-vertex pos/UV/baked vertex color. The grass block side is
// two coplanar quads (vanilla models/block/grass_block.json: element 0 faces use #side,
// element 1 the four side faces use #overlay tintindex 0, both AABB [0,0,16]) — this dump says
// which one is black and why, instead of guessing. Trigger a remesh with mc.test.setblock on
// the block after setting the cvar.
static TAutoConsoleVariable<FString> CVarMCDumpName(
	TEXT("mc.grassdump"), TEXT(""),
	TEXT("Block name whose emitted quads are logged at remesh (e.g. grass_block). Empty = off."));

namespace
{
	// FaceInfo.java vertex orders (corner bits: 1=x-max, 2=y-max, 4=z-max) for
	// DOWN, UP, NORTH, SOUTH, WEST, EAST, transcribed from the Extent lists:
	//   FaceInfo.java:11-16 DOWN  = (MIN_X,MIN_Y,MAX_Z)(MIN_X,MIN_Y,MIN_Z)(MAX_X,MIN_Y,MIN_Z)(MAX_X,MIN_Y,MAX_Z) = {4,0,1,5}
	//   FaceInfo.java:17-22 UP    = (MIN_X,MAX_Y,MIN_Z)(MIN_X,MAX_Y,MAX_Z)(MAX_X,MAX_Y,MAX_Z)(MAX_X,MAX_Y,MIN_Z) = {2,6,7,3}
	//   FaceInfo.java:23-28 NORTH = (MAX_X,MAX_Y,MIN_Z)(MAX_X,MIN_Y,MIN_Z)(MIN_X,MIN_Y,MIN_Z)(MIN_X,MAX_Y,MIN_Z) = {3,1,0,2}
	//   FaceInfo.java:29-34 SOUTH = (MIN_X,MAX_Y,MAX_Z)(MIN_X,MIN_Y,MAX_Z)(MAX_X,MIN_Y,MAX_Z)(MAX_X,MAX_Y,MAX_Z) = {6,4,5,7}
	//   FaceInfo.java:35-40 WEST  = (MIN_X,MAX_Y,MIN_Z)(MIN_X,MIN_Y,MIN_Z)(MIN_X,MIN_Y,MAX_Z)(MIN_X,MAX_Y,MAX_Z) = {2,0,4,6}
	//   FaceInfo.java:41-46 EAST  = (MAX_X,MAX_Y,MAX_Z)(MAX_X,MIN_Y,MAX_Z)(MAX_X,MIN_Y,MIN_Z)(MAX_X,MAX_Y,MIN_Z) = {7,5,1,3}
	// The registry (MCBlockRegistry.cpp GFaceVertOrder :126-133) baked FaceVerts with a DIFFERENT
	// wrong table for 5 of 6 faces (UP {4,6,7,5} -> quads on the z=16 plane, SOUTH {6,2,3,7} ->
	// y=16 plane, NORTH {7,5,0,4} -> twisted, WEST {4,0,2,6}, EAST {7,3,1,5}), so the mesher
	// rebuilds quad positions here from FMCModelElem::Corners (post-rotation AABB corners).
	const int32 GFaceCornerOrders[6][4] = {
		{ 4, 0, 1, 5 }, // down
		{ 2, 6, 7, 3 }, // up
		{ 3, 1, 0, 2 }, // north
		{ 6, 4, 5, 7 }, // south
		{ 2, 0, 4, 6 }, // west
		{ 7, 5, 1, 3 }, // east
	};

	// Rebuild one face quad in FaceInfo vertex order (0..16 block units) from the element's
	// post-rotation AABB corners. FMCModelElem::Corners[c] = corner c with bit0=x-max,
	// bit1=y-max, bit2=z-max (MCBlockRegistry.cpp :276-290), element rotation already applied —
	// the same position pipeline as FaceBakery.bakeVertex (FaceBakery.java:118-157:
	// vertexInfo.select(from,to) then elementRotation/modelState transforms).
	// Face.AU/AV stay index-paired: bakeVertex uses faceInfo.getVertexInfo(index) for position
	// and CuboidFace.getU/getV(uvs, uvRotation, index) for UV (FaceBakery.java:141-142;
	// CuboidFace.java:18-23 + UVs.getVertexU/V :78-82; Quadrant.rotateVertexIndex
	// (Quadrant.java:61-63) = (index+shift)%4 — matches the registry's UvIdx=(k+UVRot)&3 bake).
	void FaceQuadFromCorners(const FMCModelElem& E, int32 F, float Out[12])
	{
		for (int32 k = 0; k < 4; ++k)
		{
			const int32 c = GFaceCornerOrders[F][k];
			for (int32 j = 0; j < 3; ++j) Out[k * 3 + j] = E.Corners[c * 3 + j];
		}
	}

	// True face normal, vanilla-exact: FaceBakery.calculateFacing (:173-176) =
	// GeometryUtils.normal(p0,p1,p2) = cross(p1-p0, p2-p0) over the FaceInfo-ordered quad,
	// then findClosestDirection (:181-197): dot with each Direction unit vec over
	// Direction.values() order (DOWN,UP,NORTH,SOUTH,WEST,EAST == MCDIR_*), product >= 0 &&
	// product > closestProduct (STRICT >, init 0.0F — ties keep the earlier direction, unlike
	// the registry's X-priority SnapNormal). For an unrotated cube the cross product is exactly
	// the outward axis normal (hand-verified per face: DOWN (0,-256,0), UP (0,256,0),
	// NORTH (0,0,-256), SOUTH (0,0,256), WEST (-256,0,0), EAST (256,0,0)); for rotated elements
	// it reproduces vanilla's finalDirection on the rotated quad.
	void FaceNormalFromQuad(const float P[12], int8& NX, int8& NY, int8& NZ)
	{
		const float ax = P[3] - P[0], ay = P[4] - P[1], az = P[5] - P[2]; // p1 - p0
		const float bx = P[6] - P[0], by = P[7] - P[1], bz = P[8] - P[2]; // p2 - p0
		const float N[3] = { ay * bz - az * by, az * bx - ax * bz, ax * by - ay * bx };
		const float Unit[6][3] = { { 0, -1, 0 }, { 0, 1, 0 }, { 0, 0, -1 }, { 0, 0, 1 }, { -1, 0, 0 }, { 1, 0, 0 } };
		int32 Best = -1;
		float BestProd = 0.0f;
		for (int32 d = 0; d < 6; ++d)
		{
			const float Prod = N[0] * Unit[d][0] + N[1] * Unit[d][1] + N[2] * Unit[d][2];
			if (Prod >= 0.0f && Prod > BestProd) { BestProd = Prod; Best = d; }
		}
		NX = Best >= 0 ? (int8)Unit[Best][0] : 0;
		NY = Best >= 0 ? (int8)Unit[Best][1] : 0;
		NZ = Best >= 0 ? (int8)Unit[Best][2] : 0;
	}

	// Vanilla face shading by normal direction (CardinalLighting defaults, confirmed in
	// c264 BlockModelLighter.java): up 1.0, down 0.5, X-facing 0.6, Z-facing 0.8.
	float FaceShade(int8 NX, int8 NY, int8 NZ)
	{
		if (NY == 1) return 1.0f;
		if (NY == -1) return 0.5f;
		if (NX != 0) return 0.6f;
		return 0.8f;
	}

	// Direction index 0..5 (DOWN, UP, NORTH, SOUTH, WEST, EAST) of a snapped normal.
	int32 DirOfNormal(int8 NX, int8 NY, int8 NZ)
	{
		if (NY < 0) return MCDIR_DOWN;
		if (NY > 0) return MCDIR_UP;
		if (NZ < 0) return MCDIR_NORTH;
		if (NZ > 0) return MCDIR_SOUTH;
		if (NX < 0) return MCDIR_WEST;
		return MCDIR_EAST;
	}

	// Light travels to the GPU as lightmap coordinates (x16); the terrain material samples the live lightmap (MCEnvTexture).
	struct FMCVertexLight { uint8 Block = 0, Sky = 240; };
	FMCVertexLight ComputeVertexLight(int32 SkyLevel, int32 BlockLevel) { return { (uint8)(BlockLevel * 16), (uint8)(SkyLevel * 16) }; }

#include "World/MCLighterTables.inl"

	// ---------------------------------------------------------------- vanilla block lighting
	int32 PackLight(int32 Block, int32 Sky) { return Block << 4 | Sky << 20; }
	int32 SkyOf(int32 P) { return P >> 20 & 15; }
	int32 BlockOf(int32 P) { return P >> 4 & 15; }
	int32 SmoothBlend(int32 A, int32 B, int32 C, int32 Center) // LightCoordsUtil.smoothBlend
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
		int32 Coords(const FMCRenderState& S, int32 I) const // LightCoordsUtil.getLightCoords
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
		const int32 D = DirStep[Q.Dir], Base = bCubic ? I + D : I; const uint8* Cr = GCorners[Q.Dir];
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
				const uint8* W = &GWeights[Q.Dir][v * 8]; float w[4]; for (int32 i = 0; i < 4; ++i) w[i] = Shape[W[i * 2]] * Shape[W[i * 2 + 1]];
				B = FMath::Clamp(T[0] * w[0] + T[1] * w[1] + T[2] * w[2] + T[3] * w[3], 0.0f, 1.0f);
				float Sk = 0, Bl = 0; for (int32 i = 0; i < 4; ++i) { Sk += (K[i] >> 16 & 255) * w[i]; Bl += (K[i] & 255) * w[i]; }
				Lc = ((int32)Bl & 255) | ((int32)Sk & 255) << 16;
			}
			Out.Bright[O] = (uint8)(int32)(As8(B) * Card); Out.Coords[O] = Lc;
		}
	}

	// Block.java:303-334 shouldRenderFace. A state occludes when its occlusion shape is
	// non-empty: canOcclude (initCache: occlusionShape = canOcclude ? getOcclusionShape
	// : Shapes.empty(), BlockBehaviour.java ~:514) and not Shapes.empty().
	bool StateOccludes(const FMCBlockState* S)
	{
		return S && (S->Flags & MCOF_CAN_OCCLUDE) && !(S->Flags & MCOF_EMPTY_SHAPE);
	}

	bool Occludes(uint32 StateId, const UMCBlockRegistry& Reg)
	{
		return StateOccludes(Reg.GetState(StateId));
	}

	// Bake one quad from 4 positions (0..16 block units, FaceInfo order) + per-vertex normalized
	// atlas UVs + per-corner brightness (light*shade*AO already combined per channel).
	void EmitQuad(TArray<FMCVertex>& Verts, TArray<int32>& Tris, const float Pos[12],
		const float AU[4], const float AV[4], const FVector4f& Tint,
		const FMCVertexLight& Light, float Shade, const float AOB[4], const FVector3f& Off, uint16 Tile)
	{
		const int32 Base = Verts.Num();
		for (int32 k = 0; k < 4; ++k)
		{
			FMCVertex V;
			V.Pos = FVector3f(Pos[k * 3] + Off.X, Pos[k * 3 + 1] + Off.Y, Pos[k * 3 + 2] + Off.Z);
			V.UV = FVector2f(AU[k], AV[k]); V.Tile = Tile; V.BlockLight = Light.Block; V.SkyLight = Light.Sky;
			const float B = 255.0f * Shade * AOB[k]; // vertexColor = tint x shade x AO in raw sRGB bytes
			V.Color = FColor((uint8)FMath::Clamp(FMath::RoundToInt32(Tint.X * B), 0, 255), (uint8)FMath::Clamp(FMath::RoundToInt32(Tint.Y * B), 0, 255), (uint8)FMath::Clamp(FMath::RoundToInt32(Tint.Z * B), 0, 255), 255);
			Verts.Add(V);
		}
		Tris.Append({ Base, Base + 1, Base + 2, Base, Base + 2, Base + 3 }); // counter-clockwise in Minecraft axes faces the viewer
	}

	// FluidRenderer.java port: map a sprite-local UV (su left->right 0..1, sv top->bottom
	// 0..1, per TextureAtlasSprite.getU/getV) through the atlas frame rect to absolute
	// atlas UVs. Frame 0 of the tile (water_still/lava_still are animated; the mesher
	// bakes frame 0 like every other tile).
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
	thread_local bool GMeshFar = false; // LeavesBlock.skipRendering as with cutoutLeaves off, only for far chunks: nobody sees the faces inside a tree from 500 blocks away
	bool IsLeaves(const FMCModelStore& Models, const FMCRenderState& S) { const int64 Id = &S - &Models.State(0); return Id >= 0 && Id < 37840 && (GCBStateSkip[Id] & 64) != 0; }
	// ModelBlockRenderer.tesselateBlock for one block; vertices in 1/16 block, Off = where the block sits.
	// bLeaves = the block class chain contains LeavesBlock (bit 6 of GCBStateSkip, MCBlockRegistry.h:77).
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
			// cutoutLeaves 0 (fast graphics): leaf quads bake into the SOLID buffer instead of Semi
			// (ModelBlockRenderer.java:46-47 forceOpaque; SectionCompiler.java:101 opaqueQuadOutput).
			const bool bFastLeaves = bLeaves && CVarMCCutoutLeaves.GetValueOnAnyThread() == 0;
			// Fancy leaves bake to the CUTOUT layer: alpha-tested, never blended (ChunkSectionLayer.java:14
			// and :34 byTransparency hasTransparent -> CUTOUT; TerrainRenderPipelineVariant.java:20-21 cutout
			// test 0.5). The masked Solid buffer is our CUTOUT pass, so leaf quads leave the blended Semi
			// pass entirely; fast leaves mark themselves with vertex alpha 0 so the shader skips the test
			// (SOLID variant hasAlphaCutout=false, TerrainRenderPipelineVariant.java:17-18).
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

	// VIS3 JOB 2: read once per build (run-constant cvar, worker-thread safe like CVarMCAO).
	const FString GDumpName = CVarMCDumpName.GetValueOnAnyThread();

	const int32 BaseX = Chunk.ChunkX * 16;
	const int32 BaseZ = Chunk.ChunkZ * 16;
	const int32 MinY = Chunk.MinSectionY; // section INDEX of section 0: overworld -64/16 = -4 (MCChunk.h:132)

	// P2-gate light instrumentation: record every light sample taken for an emitted face.
	// VIS2 JOB A: light comes from SERVER DATA ONLY. The invented fallbacks (ColTopOpaque
	// column scan + the `15 - (Top-SY)*2` depth ramp for SK==0) are gone: with the
	// little-endian light-mask fix and the SkyLightSectionStorage walk-up in
	// FMCChunk::GetSkyLight (MCChunk.h), a real server packet answers every sample —
	// absent sky sections walk up to the next section with a layer and read its bottom
	// row; above the top data section the value is 15; absent block light is 0.
	auto SampleLight = [&Out, &World](int32 SX, int32 SY, int32 SZ) -> FMCVertexLight
	{
		const int32 SK = World.GetSkyLight(SX, SY, SZ);
		const int32 BK = World.GetBlockLight(SX, SY, SZ);
		++Out.LightSampleCount;
		Out.LightSkyMin = FMath::Min(Out.LightSkyMin, SK);
		Out.LightSkyMax = FMath::Max(Out.LightSkyMax, SK);
		Out.LightSkySum += SK;
		Out.LightBlockMax = FMath::Max(Out.LightBlockMax, BK);
		if (SK == 0 && BK == 0) ++Out.ZeroLightQuads;
		return ComputeVertexLight(SK, BK);
	};

	// Fluid textures resolved once (procedural fluid cubes ignore model JSON geometry).
	// Still + flowing sprites per FluidModel.java (stillMaterial / flowingMaterial).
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
	// Q280: mc.render.biomeblendradius, read once per build (run-constant cvar, worker-thread safe
	// like CVarMCAO). Options.java:475-478 IntRange(0,7) default 2.
	const int32 BlendDist = CVarMCBiomeBlendRadius.GetValueOnAnyThread();
	auto BiomeTint = [&](int32 Kind, int32 X, int32 Y, int32 Z) -> FColor // ClientLevel.calculateBlockTint :1002-1024; Kind 2 grass 3 foliage 4 dry 5 water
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
		// count = (dist*2+1)^2 (:1008), integer channel division (:1023); dist 0 -> one sample /1,
		// same RGB as the single-biome getColor(getBiome(pos)) path (:1004-1006).
		const int32 Count = (2 * BlendDist + 1) * (2 * BlendDist + 1);
		return TintCache.Add(Key, FColor((uint8)(R / Count), (uint8)(G / Count), (uint8)(B / Count)));
	};
	// Non-baked fallback tint: Java BlockTintSources per-state colors the static registry table cannot hold.
	auto FallbackTint = [&](const FMCBlockState* St, int8 TI, int32 BX, int32 BY, int32 BZ) -> FVector4f
	{
		if (TI < 0 || !St) return FVector4f(1, 1, 1, 1); // GetFaceTint semantics (MCBlockRegistry.cpp:440-444)
		auto F4 = [](int R, int G, int B) { return FVector4f(R / 255.f, G / 255.f, B / 255.f, 1.f); };
		auto Prop = [&St](const TCHAR* Key, int32 Def) { const FString* V = St->Props.Find(Key); return V ? FCString::Atoi(**V) : Def; };
		if (St->Name == TEXT("redstone_wire") && TI == 0) // RedstoneWireBlock.java:49-57 COLORS[16] by power property
		{
			const float P = Prop(TEXT("power"), 0) / 15.0f;
			const float R = P * 0.6f + (P > 0.0f ? 0.4f : 0.3f);
			const float G = FMath::Clamp(P * P * 0.7f - 0.5f, 0.0f, 1.0f);
			const float B = FMath::Clamp(P * P * 0.6f - 0.7f, 0.0f, 1.0f);
			return F4(FMath::FloorToInt(R * 255.0f), FMath::FloorToInt(G * 255.0f), FMath::FloorToInt(B * 255.0f)); // ARGB.java:341-343 channel = Mth.floor(value*255)
		}
		if ((St->Name == TEXT("melon_stem") || St->Name == TEXT("pumpkin_stem")) && TI == 0) // BlockTintSources.java:171-183 stem(): ARGB.color(age*32, 255-age*8, age*4)
		{
			const int32 A = Prop(TEXT("age"), 0);
			return F4(A * 32, 255 - A * 8, A * 4);
		}
		if (St->Name == TEXT("sugar_cane") && TI == 0) // BlockTintSources.java:87-98 colorInWorld = BiomeColors.getAverageGrassColor
		{
			const FColor C = BiomeTint(2, BX, BY, BZ);
			return FVector4f(C.R / 255.f, C.G / 255.f, C.B / 255.f, 1.f);
		}
		return Reg.GetFaceTint(St->Name, TI);
	};
	const TUniquePtr<FSectionCache> Cache = MakeUnique<FSectionCache>();

	// Run-37: per-direction emitted-quad census, logged once per Build at the end.
	int32 DirQuads[6] = { 0, 0, 0, 0, 0, 0 };

	for (int32 Sec = 0; Sec < Chunk.Sections.Num(); ++Sec)
	{
		const FMCSection& S = Chunk.Sections[Sec];
		if (S.bSingle && S.SingleStateId == 0) continue; // all air
		// NOTE: server sends single-value sections with nonEmptyCount==0 (e.g. the sapling
		// superflat test world), so only skip non-single empty sections.
		if (S.NonEmptyCount == 0 && !S.bSingle) continue;

		// World Y of section Sec = (sectionIndex + MinSectionY) << 4:
		//   LevelHeightAccessor.java:52-54 getSectionYFromSectionIndex(i) = i + getMinSectionY();
		//   SectionPos.java:128-129 sectionToBlockCoord(c) = c << 4;
		//   overworld getMinSectionY = blockToSectionCoord(-64) = -4 (LevelHeightAccessor.java:49-51).
		// (Was `MinY + Sec * 16` — treated the section index -4 as a world Y, shifting every
		// block +60 up and making all light samples read from empty sections above the terrain.)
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
					const FMCModel* Model = Reg.GetModel(StateId);
					if (!Info || !Model) continue;
					// VIS2 JOB D: MCOF_TRANSLUCENT (generator: FaceBakery.computeMaterialTransparency
					// semantics — slot force_translucent or 0<alpha<255 pixels in the face uv rect)
					// routes this state's cube/cross faces to the Semi second pass, like vanilla's
					// ChunkSectionLayer.TRANSLUCENT. Fluids keep their own Liquid pass above.
					const bool bSemi = (Info->Flags & MCOF_TRANSLUCENT) != 0;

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

					// ---- FluidRenderer.tesselate: any state holding a fluid, waterlogged blocks and water plants included ----
					if (const FMCRenderState& FS = Models.State(StateId); FS.Fluid)
					{
						const int32 I = FSectionCache::Idx(X, Y, Z), F = FS.Fluid; const FMCRenderState* const* N = &Cache->Facts[I];
						const bool bLava = F == 2;
						auto Own = [](const FMCRenderState& S) { return S.Amount / 9.0f; };
						auto Height = [&](int32 P) { const FMCRenderState& S = *Cache->Facts[P]; return S.Fluid == F ? (Cache->Facts[P + DirStep[1]]->Fluid == F ? 1.0f : Own(S)) : S.Flags & FMCRenderState::Solid ? -1.0f : 0.0f; };
						// FluidRenderer.java:46-61 isFaceOccludedByState. Cover (DumpModels.java) = the greatest height in 1/16 whose box this face shape still hides:
						// 0 for none, 16 for a full face, 8 for the side of a bottom slab, which hides water up to half a block high.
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
							// FluidRenderer.java:345-379 addFace(..., addBackFace): the back quad keeps the same
							// position/UV pairing (x0,x3,x2,x1 / uv0,uv3,uv2,uv1) with reversed vertex order.
							if (bBack) TB.Append({ Base, Base + 2, Base + 1, Base, Base + 3, Base + 2 });
						};
						// FluidState.java:85-97 shouldRenderBackwardUpFace(level, pos.above()): the up face gets a
						// back face (FluidRenderer.java:196) when any of the 8 neighbours of pos.above() holds a
						// fluid state that is not this fluid's type and whose block is not isSolidRender. The
						// centre cell is the fluid itself and never matches, so the 3x3 sweep is the Java
						// BlockPos.betweenClosed ring around pos.above().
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
							double FX = 0, FZ = 0; // FlowingFluid.getFlow; its falling term only tilts y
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
						// FluidRenderer.java:212-235: the down face is added with addBackFace = false.
						if (bDown) Face({ { 0, Lo, 0 }, { 1, Lo, 0 }, { 1, Lo, 1 }, { 0, Lo, 1 } }, { 0, 1, 1, 0 }, { 0, 0, 1, 1 }, Still, CardinalLight(0, bNether), LightAt(I + DirStep[0]), false);
						for (int32 D = 2; D < 6; ++D)
						{
							const float H0 = D == 2 ? NW : D == 3 ? SE : D == 4 ? SW : NE, H1 = D == 2 ? NE : D == 3 ? SW : D == 4 ? NW : SE;
							if (!Shown(D) || Hidden(D, FMath::Max(H0, H1))) continue;
							constexpr float E = 0.001f;
							const float X0 = D == 2 ? 0.0f : D == 3 ? 1.0f : D == 4 ? E : 1.0f - E, X1 = D == 2 ? 1.0f : D == 3 ? 0.0f : X0, Z0 = D == 2 ? E : D == 3 ? 1.0f - E : D == 4 ? 1.0f : 0.0f, Z1 = D < 4 ? Z0 : 1.0f - Z0;
							const int32 Side = !bLava && WaterOverlayTile >= 0 && (N[DirStep[D]]->Flags & FMCRenderState::WaterOverlay) ? WaterOverlayTile : Flow;
							// FluidRenderer.java:294-303 + :316-339: side faces are added with
							// addBackFace = !isOverlay; isOverlay is true only when the overlay sprite was
							// picked, which needs model.overlayMaterial() != null — null for lava
							// (FluidStateModelSet.java:19-21), so lava sides always get a back face.
							Face({ { X0, H0, Z0 }, { X1, H1, Z1 }, { X1, Lo, Z1 }, { X0, Lo, Z0 } }, { 0, 0.5f, 0.5f, 0 }, { (1 - H0) * 0.5f, (1 - H1) * 0.5f, 0.5f, 0.5f }, Side, ShUp * CardinalLight(D, bNether), LightAt(I), Side != WaterOverlayTile);
						}
					}

					if (Model->RenderType == MC_RT_VOID && MCSpecial_KindOf(StateId) == EMCSpecial::None) continue;

					const EMCSpecial Special = MCSpecial_KindOf(StateId);
					if (Special != EMCSpecial::None) Out.Specials.Add({ WX, WY, WZ, StateId, Special });

					// ---- the client's own baked model (ModelBlockRenderer.tesselateBlock) ----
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
					if (Special != EMCSpecial::None) continue;
					// Below: anything left without a baked model, from our own approximations.

					// ---- CROSS (plants): double-sided quads, no culling/AO, shade 1.0 ----
					if (Model->RenderType == MC_RT_CROSS)
					{
						// VIS2 JOB D: buffer choice per state (e.g. tripwire bakes to TRANSLUCENT).
						TArray<FMCVertex>& VBuf = bSemi ? Out.SemiVerts : Out.SolidVerts;
						TArray<int32>& TBuf = bSemi ? Out.SemiTris : Out.SolidTris;
						const FMCVertexLight Light = SampleLight(WX, WY, WZ);
						for (const FMCModelCrossQuad& Q : Model->CrossQuads)
						{
							if (Q.Tile == 0xFFFF) continue;
							const FVector4f Tint = FallbackTint(Info, Q.TintIndex, WX, WY, WZ);
							const float AOB[4] = { 1, 1, 1, 1 };
							EmitQuad(VBuf, TBuf, Q.Verts, Q.AU, Q.AV, Tint, Light, 1.0f, AOB, Off, Q.Tile);
							// second winding: cross quads are double-sided (RenderShape CROSS,
							// ModelBakery renders them with culling off).
							float RV[12];
							for (int32 v = 0; v < 4; ++v)
								for (int32 c = 0; c < 3; ++c)
									RV[v * 3 + c] = Q.Verts[((3 - v) & 3) * 3 + c];
							float RU[4], RWr[4];
							for (int32 v = 0; v < 4; ++v) { RU[v] = Q.AU[(3 - v) & 3]; RWr[v] = Q.AV[(3 - v) & 3]; }
							EmitQuad(VBuf, TBuf, RV, RU, RWr, Tint, Light, 1.0f, AOB, Off, Q.Tile);
						}
						continue;
					}

					// ---- CUBE ----
					// VIS2 JOB D: buffer choice per state (glass/stained glass/ice/slime/honey/
					// tinted glass bake to Out.Semi*, everything else stays in Solid*).
					TArray<FMCVertex>& VBuf = bSemi ? Out.SemiVerts : Out.SolidVerts;
					TArray<int32>& TBuf = bSemi ? Out.SemiTris : Out.SolidTris;
					for (int32 ElemIdx = 0; ElemIdx < Model->Elems.Num(); ++ElemIdx)
					{
						const FMCModelElem& E = Model->Elems[ElemIdx];
						for (int32 F = 0; F < 6; ++F)
						{
							const FMCModelFace& Face = E.Faces[F];
							if (Face.Tile == 0xFFFF) continue;

							// Rebuild the quad in FaceInfo order from the post-rotation AABB corners
							// (registry FaceVerts carry the broken corner-order bake) and derive the
							// true normal vanilla-style: cross(p1-p0, p2-p0) -> findClosestDirection
							// (FaceBakery.java:173-197). Dir/neighbor/shade/AO all key off this normal.
							float FV[12];
							FaceQuadFromCorners(E, F, FV);
							int8 NX, NY, NZ;
							FaceNormalFromQuad(FV, NX, NY, NZ);
							const int32 Dir = DirOfNormal(NX, NY, NZ);
							const int32 LNbX = WX + NX, LNbY = WY + NY, LNbZ = WZ + NZ;
							const uint32 NbState = World.GetStateId(LNbX, LNbY, LNbZ);
							// Block.java:303-334 shouldRenderFace on the real client data: mcmodels.bin stores
							// each state's per-face getFaceOcclusionShape (DumpModels.java:143), the
							// skipRendering category byte (:150) and the Shapes.joinIsNotEmpty(ONLY_FIRST)
							// join table (:162-163), so faces between two different blocks of a family
							// (stairs/slabs/panes/walls/bars/gates) cull exactly like vanilla — the same
							// call the baked-model path makes (EmitBaked above).
							if (!Models.ShouldRenderFace(Models.State(StateId), Models.State(NbState), Dir)) continue;
							++DirQuads[Dir];

							// light sampled at the neighbor (air-side) block
							const FMCVertexLight Light = SampleLight(LNbX, LNbY, LNbZ);
							const float Shade = FaceShade(NX, NY, NZ);

							// AO: tangent axes = the two axes the normal is not along.
							const int32 NormAxis = (NX != 0) ? 0 : (NY != 0 ? 1 : 2);
							int32 Tang[2] = { 0, 0 };
							{
								int32 T = 0;
								for (int32 a = 0; a < 3; ++a)
									if (a != NormAxis) Tang[T++] = a;
							}

							const FVector4f Tint = FallbackTint(Info, Face.TintIndex, WX, WY, WZ);
							// FV: rebuilt FaceInfo-order quad positions (0..16 units), see above.

							// mc.render.ao gate (Job 1): AO=3 (brightest, 0.4+0.2*3 = 1.0) on every
							// corner when the cvar is 0 — the flat pre-AO TEXA4 look. Sampling still
							// runs (3 GetStateId calls per corner) so the cvar toggle is the only delta.
							// PERF JOB 2: GetValueOnAnyThread — the bake runs on MeshJobPool workers too;
							// the int read is atomic-enough for a run-constant cvar (default 1, never toggled mid-build).
							const bool bAOEnabled = CVarMCAO.GetValueOnAnyThread() != 0;
							float CornerBright[4];
							for (int32 k = 0; k < 4; ++k)
							{
								// corner signs along tangent axes (block-local 0..16; <8 => -1)
								const float PC[3] = { FV[k * 3], FV[k * 3 + 1], FV[k * 3 + 2] };
								const int32 SU = PC[Tang[0]] < 8.0f ? -1 : 1;
								const int32 SV = PC[Tang[1]] < 8.0f ? -1 : 1;
								int32 S1[3] = { LNbX, LNbY, LNbZ };
								S1[Tang[0]] += SU;
								int32 S2[3] = { LNbX, LNbY, LNbZ };
								S2[Tang[1]] += SV;
								int32 CC[3] = { LNbX, LNbY, LNbZ };
								CC[Tang[0]] += SU;
								CC[Tang[1]] += SV;
								const bool b1 = Occludes(World.GetStateId(S1[0], S1[1], S1[2]), Reg);
								const bool b2 = Occludes(World.GetStateId(S2[0], S2[1], S2[2]), Reg);
								const bool bc = Occludes(World.GetStateId(CC[0], CC[1], CC[2]), Reg);
								// Diagonal rule: both side neighbors opaque -> AO 0 regardless of corner
								// (26.4 lightPermeable shortcut, BlockModelLighter.java:60-114).
								const int32 AO = !bAOEnabled ? 3 : ((b1 && b2) ? 0 : (3 - ((b1 ? 1 : 0) + (b2 ? 1 : 0) + (bc ? 1 : 0))));
								CornerBright[k] = Shade * (0.4f + 0.2f * (float)AO);
							}

							EmitQuad(VBuf, TBuf, FV, Face.AU, Face.AV, Tint, Light, 1.0f, CornerBright, Off, Face.Tile);

						}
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
