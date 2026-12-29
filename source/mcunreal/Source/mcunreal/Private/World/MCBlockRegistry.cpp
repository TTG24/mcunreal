#include "MCBlockRegistry.h"
#include "MCUnreal.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

UMCBlockRegistry GMCBlockRegistry;

// Default biome tints (plains), mirrored from c264 BlockColors.createDefault.
static FVector4f TintGrass() { return FVector4f(0x91 / 255.f, 0xBD / 255.f, 0x59 / 255.f, 1.f); }
static FVector4f TintFoliage() { return FVector4f(0x77 / 255.f, 0xAB / 255.f, 0x2F / 255.f, 1.f); }
static FVector4f TintWater() { return FVector4f(0x3F / 255.f, 0x76 / 255.f, 0xE4 / 255.f, 1.f); }
static FVector4f TintDry() { return FVector4f(0x87 / 255.f, 0x87 / 255.f, 0x4A / 255.f, 1.f); }

void UMCBlockRegistry::BuildTintTable()
{
	// kind -> color. Constants from c264 BlockColors.createDefault (ARGB ints decoded).
	auto L = [](FVector4f C) { FTintLayer T; T.Color = C; return T; };
	auto B = []() { FTintLayer T; T.bBlank = true; return T; };
	auto C = [L](int R, int G, int Bc) { return L(FVector4f(R / 255.f, G / 255.f, Bc / 255.f, 1.f)); };

	BlockTints.Add("grass_block", { L(TintGrass()) });
	for (const TCHAR* N : { TEXT("fern"), TEXT("short_grass"), TEXT("potted_fern"), TEXT("bush"), TEXT("tall_grass"), TEXT("large_fern") })
		BlockTints.Add(N, { L(TintGrass()) });
	BlockTints.Add(TEXT("pink_petals"), { B(), L(TintGrass()) });
	BlockTints.Add(TEXT("wildflowers"), { B(), L(TintGrass()) });
	for (const TCHAR* N : { TEXT("oak_leaves"), TEXT("jungle_leaves"), TEXT("acacia_leaves"), TEXT("dark_oak_leaves"), TEXT("mangrove_leaves"), TEXT("vine") })
		BlockTints.Add(N, { L(TintFoliage()) });
	BlockTints.Add(TEXT("spruce_leaves"), { C(97, 153, 97) });
	BlockTints.Add(TEXT("birch_leaves"), { C(128, 167, 85) });
	BlockTints.Add(TEXT("leaf_litter"), { L(TintDry()) });
	BlockTints.Add(TEXT("water_cauldron"), { L(TintWater()) });
	BlockTints.Add(TEXT("water"), { L(TintWater()) });
	BlockTints.Add(TEXT("bubble_column"), { L(TintWater()) });
	BlockTints.Add(TEXT("redstone_wire"), { C(76, 0, 0) }); // RedstoneWireBlock.java:49-57 power-0 color (76,0,0); per-power via MCChunkMesher FallbackTint
	BlockTints.Add(TEXT("sugar_cane"), { L(TintGrass()) }); // BlockTintSources.java:87-98 colorInWorld = biome average grass color, not a constant
	BlockTints.Add(TEXT("attached_melon_stem"), { C(224, 199, 28) }); // BlockColors.java:42-43 constant(-2046180) = 0xFFE0C71C
	BlockTints.Add(TEXT("attached_pumpkin_stem"), { C(224, 199, 28) }); // BlockColors.java:42-43 constant(-2046180) = 0xFFE0C71C
	BlockTints.Add(TEXT("melon_stem"), { C(0, 255, 0) }); // BlockTintSources.java:171-183 stem() age 0 = (0,255,0); per-age via MCChunkMesher FallbackTint
	BlockTints.Add(TEXT("pumpkin_stem"), { C(0, 255, 0) }); // BlockTintSources.java:171-183 stem() age 0 = (0,255,0); per-age via MCChunkMesher FallbackTint
	BlockTints.Add(TEXT("lily_pad"), { C(113, 195, 92), C(32, 128, 48) });

	// Banner cloth tints (approx vanilla dye colors)
	struct FBanner { const TCHAR* Name; int R, G, B; };
	static const FBanner Banners[] = {
		{ TEXT("white"), 233, 236, 237 }, { TEXT("orange"), 240, 132, 29 }, { TEXT("magenta"), 189, 80, 161 },
		{ TEXT("light_blue"), 58, 175, 217 }, { TEXT("yellow"), 249, 197, 39 }, { TEXT("lime"), 112, 185, 32 },
		{ TEXT("pink"), 213, 101, 142 }, { TEXT("gray"), 62, 62, 64 }, { TEXT("light_gray"), 142, 142, 145 },
		{ TEXT("cyan"), 21, 119, 136 }, { TEXT("purple"), 121, 42, 172 }, { TEXT("blue"), 53, 61, 153 },
		{ TEXT("brown"), 114, 78, 43 }, { TEXT("green"), 84, 140, 32 }, { TEXT("red"), 160, 39, 34 }, { TEXT("black"), 27, 27, 32 },
	};
	for (const FBanner& Bn : Banners)
	{
		BlockTints.Add(FString::Printf(TEXT("%s_banner"), Bn.Name), { C(Bn.R, Bn.G, Bn.B) });
		BlockTints.Add(FString::Printf(TEXT("%s_wall_banner"), Bn.Name), { C(Bn.R, Bn.G, Bn.B) });
	}
}

bool UMCBlockRegistry::LoadDump(const FString& Path)
{
	TArray<FString> Lines;
	if (!FFileHelper::LoadFileToStringArray(Lines, *Path))
	{
		UE_LOG(LogMCUnreal, Error, TEXT("MCBlockRegistry: cannot read %s"), *Path);
		return false;
	}

	States.SetNum(Lines.Num());
	for (const FString& Line : Lines)
	{
		TArray<FString> Parts;
		Line.ParseIntoArray(Parts, TEXT("\t"), true);
		if (Parts.Num() < 3) continue;
		const int32 StateId = FCString::Atoi(*Parts[0]);
		if (!States.IsValidIndex(StateId)) continue;

		FMCBlockState& S = States[StateId];
		FString Name = Parts[2];
		if (Name.StartsWith(TEXT("minecraft:"))) Name = Name.RightChop(10);
		S.Name = Name;

		// Properties from "Block{minecraft:name}[a=b,c=d]"
		if (Parts.Num() >= 4)
		{
			const int32 Open = Parts[3].Find(TEXT("["));
			const int32 Close = Parts[3].Len() - 1;
			if (Open != INDEX_NONE && Close > Open)
			{
				const FString PropsStr = Parts[3].Mid(Open + 1, Close - Open - 1);
				TArray<FString> KVs;
				PropsStr.ParseIntoArray(KVs, TEXT(","), true);
				for (const FString& KV : KVs)
				{
					const int32 Eq = KV.Find(TEXT("="));
					if (Eq > 0) S.Props.Add(KV.Left(Eq), KV.Mid(Eq + 1));
				}
			}
		}
	}
	UE_LOG(LogMCUnreal, Log, TEXT("MCBlockRegistry: loaded %d block states from dump"), States.Num());
	return true;
}

// ---------------------------------------------------------------- generated geometry bake
//
// Port of the vanilla cuboid bake pipeline:
//   FaceBakery.bakeVertex (c264 .../resources/model/cuboid/FaceBakery.java): vertex = FaceInfo
//   corner select(from,to)/16, then element rotation around CuboidRotation origin, then the part
//   (ModelState/BlockModelRotation) quadrant rotation around BLOCK_MIDDLE (0.5,0.5,0.5).
//   CuboidRotation.java: SingleAxisRotation = right-handed rotation about the positive axis;
//   EulerXYZRotation = Matrix4f.rotationZYX(z,y,x) = Rx*Ry*Rz; rescale scales each input axis by
//   1/maxComponent of the transformed axis unit (computeRescale).
//   Variant.java:74: part orientation = Quadrant.fromXYZAngles(x,y,z) = zQ.compose(yQ.compose(xQ))
//   -> apply Rx, then Ry, then Rz (OctahedralGroup.compose: this-first).
//   CuboidFace.getU/getV: per-vertex uv from the face UVs rect with the rotation quadrant shifting
//   the vertex index ((k + UVRot) % 4; getVertexU: idx 0/1 -> minU else maxU; getVertexV: idx 0/3
//   -> minV else maxV).
//   FaceInfo.java: vertex order per facing (corner bits: 1=x-max, 2=y-max, 4=z-max).

namespace
{
	// Face base normals, MCDIR order DOWN, UP, NORTH, SOUTH, WEST, EAST.
	const int8 GFaceNormal[6][3] = {
		{ 0, -1, 0 }, { 0, 1, 0 }, { 0, 0, -1 }, { 0, 0, 1 }, { -1, 0, 0 }, { 1, 0, 0 },
	};
	// FaceInfo vertex orders (corner index = bit0 x-max, bit1 y-max, bit2 z-max).
	const int32 GFaceVertOrder[6][4] = {
		{ 4, 0, 1, 5 }, // DOWN
		{ 4, 6, 7, 5 }, // UP
		{ 7, 5, 0, 4 }, // NORTH
		{ 6, 2, 3, 7 }, // SOUTH
		{ 4, 0, 2, 6 }, // WEST
		{ 7, 3, 1, 5 }, // EAST
	};

using namespace GMCBlockModels;

	struct FMat3
	{
		float M[3][3] = { { 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 } };
	};

	static FMat3 MatMul(const FMat3& A, const FMat3& B)
	{
		FMat3 R;
		for (int i = 0; i < 3; ++i)
			for (int j = 0; j < 3; ++j)
				R.M[i][j] = A.M[i][0] * B.M[0][j] + A.M[i][1] * B.M[1][j] + A.M[i][2] * B.M[2][j];
		return R;
	}

	// Right-handed rotation about the positive axis (0=x, 1=y, 2=z), degrees.
	static FMat3 RotAxis(int32 Axis, float Deg)
	{
		const float a = FMath::DegreesToRadians(Deg);
		const float c = FMath::Cos(a), s = FMath::Sin(a);
		FMat3 R;
		switch (Axis)
		{
		case 0: R.M[1][1] = c; R.M[1][2] = -s; R.M[2][1] = s; R.M[2][2] = c; break; // x
		case 1: R.M[0][0] = c; R.M[0][2] = s; R.M[2][0] = -s; R.M[2][2] = c; break; // y
		case 2: R.M[0][0] = c; R.M[0][1] = -s; R.M[1][0] = s; R.M[1][1] = c; break; // z
		}
		return R;
	}

	static FMat3 ElementRotationMatrix(const FCBElement& E)
	{
		FMat3 R;
		if (E.RotMode == MCROT_AXIS)
		{
			R = RotAxis(E.RotAxis, E.RotAngle);
		}
		else if (E.RotMode == MCROT_EULER)
		{
			// Matrix4f.rotationZYX(z, y, x) = Rx(x) * Ry(y) * Rz(z)
			R = MatMul(RotAxis(0, E.RotEuler[0]), MatMul(RotAxis(1, E.RotEuler[1]), RotAxis(2, E.RotEuler[2])));
		}
		if (E.bRescale)
		{
			// CuboidRotation.computeRescale: scale input axis a by 1/maxComponent(R * unitAxis a).
			float S[3] = { 1, 1, 1 };
			for (int a = 0; a < 3; ++a)
			{
				float MaxC = 0;
				for (int i = 0; i < 3; ++i)
					MaxC = FMath::Max(MaxC, FMath::Abs(R.M[i][a]));
				if (MaxC > 1e-6f) S[a] = 1.0f / MaxC;
			}
			for (int i = 0; i < 3; ++i)
				for (int j = 0; j < 3; ++j)
					R.M[i][j] *= S[j];
		}
		return R;
	}

	static FVector3f ApplyRot(const FMat3& R, const FVector3f& V, const FVector3f& Origin)
	{
		const FVector3f D = V - Origin;
		return FVector3f(
			R.M[0][0] * D.X + R.M[0][1] * D.Y + R.M[0][2] * D.Z,
			R.M[1][0] * D.X + R.M[1][1] * D.Y + R.M[1][2] * D.Z,
			R.M[2][0] * D.X + R.M[2][1] * D.Y + R.M[2][2] * D.Z) + Origin;
	}

	// Snap a (possibly scaled) normal to the closest axis direction (FaceBakery.calculateFacing).
	static void SnapNormal(const FVector3f& N, int8& NX, int8& NY, int8& NZ)
	{
		const float AX = FMath::Abs(N.X), AY = FMath::Abs(N.Y), AZ = FMath::Abs(N.Z);
		if (AX >= AY && AX >= AZ) { NX = N.X >= 0 ? 1 : -1; NY = 0; NZ = 0; }
		else if (AY >= AX && AY >= AZ) { NX = 0; NY = N.Y >= 0 ? 1 : -1; NZ = 0; }
		else { NX = 0; NY = 0; NZ = N.Z >= 0 ? 1 : -1; }
	}
}

bool UMCBlockRegistry::LoadGenerated()
{
	using namespace GMCBlockModels;
	using namespace GMCAtlas;

	const int32 NumStates = sizeof(GCBStates) / sizeof(FCBState);
	const int32 NumModels = sizeof(GCBModels) / sizeof(FCBModel);
	if (States.Num() < NumStates) States.SetNum(NumStates);
	Models.SetNum(NumModels);
	AtlasW = GAtlasWidth;
	AtlasH = GAtlasHeight;

	// Texture name + rect table (order == GCBTextureNames == GAtlasRects).
	Tiles.SetNum(GAtlasNumTextures);
	for (int32 i = 0; i < GAtlasNumTextures; ++i)
	{
		Tiles[i].Key = FString(UTF8_TO_TCHAR(GCBTextureNames[i]));
		Tiles[i].X = (uint16)GAtlasRects[i].X;
		Tiles[i].Y = (uint16)GAtlasRects[i].Y;
		Tiles[i].W = (uint16)GAtlasRects[i].W;
		Tiles[i].H = (uint16)GAtlasRects[i].H;
	}

	// Per-state: part list (part 0 = ModelId; multi-part states beyond part 0 are a registry
	// limitation) + occlusion flags from GCBStates/GCBStateBlock/GCBStateSkip.
	for (int32 i = 0; i < NumStates; ++i)
	{
		const FCBState* S = GCBStateOf(i);
		if (!S) continue;
		FMCBlockState& St = States[i];
		St.Flags = S->Flags;
		St.TouchMask = S->TouchMask;
		St.Skip = GCBStateSkip[i];
		St.BlockIdx = GCBStateBlock[i];
		St.ModelId = S->PartCount ? GCBParts[S->PartStart].ModelIdx : 0;
	}

	for (int32 mi = 0; mi < NumModels; ++mi)
	{
		const FCBModel& M = GCBModels[mi];
		FMCModel& Out = Models[mi];
		Out.RenderType = M.RenderType;
		Out.Translucent = M.Translucent;

		if (M.RenderType == MCRT_CUBE)
		{
			Out.Elems.SetNum(M.ElemCount);
			for (int32 e = 0; e < M.ElemCount; ++e)
			{
				const FCBElement& E = GCBElems[M.ElemStart + e];
				FMCModelElem& OE = Out.Elems[e];

				const FMat3 RElem = ElementRotationMatrix(E);
				const FVector3f Origin(E.RotOrigin[0] * 16.0f, E.RotOrigin[1] * 16.0f, E.RotOrigin[2] * 16.0f);
				const FVector3f BlockMid(8.0f, 8.0f, 8.0f);

				auto Transform = [&RElem, &Origin, &BlockMid](const FVector3f& V)
				{
					return ApplyRot(RElem, V, Origin);
				};

				// 8 AABB corners (bit0=x, bit1=y, bit2=z).
				float MinB = 1e9f, MaxB = -1e9f;
				for (int32 c = 0; c < 8; ++c)
				{
					const FVector3f V(
						(c & 1) ? E.To[0] : E.From[0],
						(c & 2) ? E.To[1] : E.From[1],
						(c & 4) ? E.To[2] : E.From[2]);
					const FVector3f RV = Transform(V);
					OE.Corners[c * 3] = RV.X; OE.Corners[c * 3 + 1] = RV.Y; OE.Corners[c * 3 + 2] = RV.Z;
					MinB = FMath::Min(MinB, FMath::Min(RV.X, FMath::Min(RV.Y, RV.Z)));
					MaxB = FMath::Max(MaxB, FMath::Max(RV.X, FMath::Max(RV.Y, RV.Z)));
				}
				Out.bFullCube = (MinB <= 0.01f && MaxB >= 15.99f) ? 1 : 0;

				for (int32 f = 0; f < 6; ++f)
				{
					const FCBFace& BF = E.Faces[f];
					FMCModelFace& MF = OE.Faces[f];
					MF.TintIndex = BF.TintIndex;
					MF.UVRot = BF.UVRot;
					MF.U0 = BF.U0; MF.V0 = BF.V0; MF.U1 = BF.U1; MF.V1 = BF.V1;
					MF.Tile = BF.bPresent ? BF.TexIdx : 0xFFFF;

					// Face verts in FaceInfo order, element rotation applied.
					FVector3f V4[4];
					for (int32 k = 0; k < 4; ++k)
					{
						const int32 c = GFaceVertOrder[f][k];
						const FVector3f V(
							(c & 1) ? E.To[0] : E.From[0],
							(c & 2) ? E.To[1] : E.From[1],
							(c & 4) ? E.To[2] : E.From[2]);
						V4[k] = Transform(V);
						OE.FaceVerts[f][k * 3] = V4[k].X;
						OE.FaceVerts[f][k * 3 + 1] = V4[k].Y;
						OE.FaceVerts[f][k * 3 + 2] = V4[k].Z;
					}

					// Final normal from the rotated quad (FaceBakery.calculateFacing).
					const FVector3f N = FVector3f::CrossProduct(V4[1] - V4[0], V4[2] - V4[0]);
					SnapNormal(N, MF.NX, MF.NY, MF.NZ);

					// Per-vertex atlas uv: CuboidFace.getU/getV with the uv rotation quadrant,
					// mapped into the texture's frame-0 atlas rect (GAtlasFrameUV).
					if (MF.Tile != 0xFFFF && Tiles.IsValidIndex(MF.Tile))
					{
						float FU0, FV0, FU1, FV1;
						GAtlasFrameUV(MF.Tile, 0, FU0, FV0, FU1, FV1);
						for (int32 k = 0; k < 4; ++k)
						{
							const int32 UvIdx = (k + MF.UVRot) & 3;
							const float U = (UvIdx == 0 || UvIdx == 1) ? MF.U0 : MF.U1; // getVertexU
							const float V = (UvIdx == 0 || UvIdx == 3) ? MF.V0 : MF.V1; // getVertexV
							MF.AU[k] = FU0 + (U / 16.0f) * (FU1 - FU0);
							MF.AV[k] = FV0 + (V / 16.0f) * (FV1 - FV0);
						}
					}
				}
			}
		}
		else if (M.RenderType == MCRT_CROSS)
		{
			Out.CrossQuads.SetNum(M.QuadCount);
			for (int32 q = 0; q < M.QuadCount; ++q)
			{
				const FCBCrossQuad& Q = GCBCrossQuads[M.QuadStart + q];
				FMCModelCrossQuad& OQ = Out.CrossQuads[q];
				for (int32 v = 0; v < 4; ++v)
				{
					OQ.Verts[v * 3] = Q.Verts[v * 3] * 16.0f;
					OQ.Verts[v * 3 + 1] = Q.Verts[v * 3 + 1] * 16.0f;
					OQ.Verts[v * 3 + 2] = Q.Verts[v * 3 + 2] * 16.0f;
					OQ.UVs[v * 2] = Q.UVs[v * 2];
					OQ.UVs[v * 2 + 1] = Q.UVs[v * 2 + 1];
				}
				OQ.Tile = Q.TexIdx;
				OQ.TintIndex = Q.TintIndex;
				if (OQ.Tile != 0xFFFF && Tiles.IsValidIndex(OQ.Tile))
				{
					float FU0, FV0, FU1, FV1;
					GAtlasFrameUV(OQ.Tile, 0, FU0, FV0, FU1, FV1);
					for (int32 v = 0; v < 4; ++v)
					{
						OQ.AU[v] = FU0 + (OQ.UVs[v * 2] / 16.0f) * (FU1 - FU0);
						OQ.AV[v] = FV0 + (OQ.UVs[v * 2 + 1] / 16.0f) * (FV1 - FV0);
					}
				}
			}
		}
	}

	// Part quadrant rotation (Variant.java:74 -> Quadrant.fromXYZAngles -> OctahedralGroup):
	// BLOCK_ROT_X_90 = ROT_90_X_NEG, BLOCK_ROT_Y_90 = ROT_90_Y_NEG, BLOCK_ROT_Z_90 = ROT_90_Z_NEG
	// (OctahedralGroup.java:63-71); expanding their signed-permutation transforms gives a
	// right-handed rotation of -90*q degrees per axis quadrant q. OctahedralGroup.compose(A,B)
	// = CAYLEY[A][B] with permutation second.compose(first) = B o A (OctahedralGroup.java:88,120),
	// so fromXYZAngles = zQ.compose(yQ.compose(xQ)) yields matrix R = Rx(-90xq)*Ry(-90yq)*Rz(-90zq)
	// (z applied first), around the block middle (8,8,8) (FaceBakery.BLOCK_MIDDLE).
	// Models are shared between states with different orientations, so bake one variant per
	// (model, xq, yq, zq) and point the state at it. (bUVLock face-uv transform ignored.)
	TMap<uint32, uint32> VariantOf;
	for (int32 i = 0; i < NumStates; ++i)
	{
		const FCBState* S = GCBStateOf(i);
		if (!S || !S->PartCount) continue;
		const FCBPart& P = GCBParts[S->PartStart];
		if (!P.XRot && !P.YRot && !P.ZRot) continue; // identity: base model
		const uint32 Key = P.ModelIdx | ((uint32)(P.XRot & 3) << 12) | ((uint32)(P.YRot & 3) << 14) | ((uint32)(P.ZRot & 3) << 16);
		if (const uint32* Existing = VariantOf.Find(Key))
		{
			States[i].ModelId = *Existing;
			continue;
		}
		const FMat3 RPart = MatMul(MatMul(RotAxis(0, -90.0f * (float)P.XRot), RotAxis(1, -90.0f * (float)P.YRot)), RotAxis(2, -90.0f * (float)P.ZRot));
		const FVector3f Mid(8.0f, 8.0f, 8.0f);
		FMCModel VarModel = Models[P.ModelIdx];
		const uint32 VarIdx = (uint32)Models.Num();
		Models.Add(MoveTemp(VarModel));
		FMCModel& V = Models[VarIdx];
		if (V.RenderType == MC_RT_CUBE)
		{
			for (FMCModelElem& OE : V.Elems)
			{
				for (int32 c = 0; c < 8; ++c)
				{
					const FVector3f RV = ApplyRot(RPart, FVector3f(OE.Corners[c * 3], OE.Corners[c * 3 + 1], OE.Corners[c * 3 + 2]), Mid);
					OE.Corners[c * 3] = RV.X; OE.Corners[c * 3 + 1] = RV.Y; OE.Corners[c * 3 + 2] = RV.Z;
				}
				for (int32 f = 0; f < 6; ++f)
				{
					FVector3f V4[4];
					for (int32 k = 0; k < 4; ++k)
					{
						const FVector3f RV = ApplyRot(RPart, FVector3f(OE.FaceVerts[f][k * 3], OE.FaceVerts[f][k * 3 + 1], OE.FaceVerts[f][k * 3 + 2]), Mid);
						OE.FaceVerts[f][k * 3] = RV.X; OE.FaceVerts[f][k * 3 + 1] = RV.Y; OE.FaceVerts[f][k * 3 + 2] = RV.Z;
						V4[k] = RV;
					}
					// face normal follows the part rotation (FaceBakery.calculateFacing).
					SnapNormal(FVector3f::CrossProduct(V4[1] - V4[0], V4[2] - V4[0]), OE.Faces[f].NX, OE.Faces[f].NY, OE.Faces[f].NZ);
				}
			}
		}
		else if (V.RenderType == MC_RT_CROSS)
		{
			for (FMCModelCrossQuad& OQ : V.CrossQuads)
				for (int32 v = 0; v < 4; ++v)
				{
					const FVector3f RV = ApplyRot(RPart, FVector3f(OQ.Verts[v * 3], OQ.Verts[v * 3 + 1], OQ.Verts[v * 3 + 2]), Mid);
					OQ.Verts[v * 3] = RV.X; OQ.Verts[v * 3 + 1] = RV.Y; OQ.Verts[v * 3 + 2] = RV.Z;
				}
		}
		VariantOf.Add(Key, VarIdx);
		States[i].ModelId = VarIdx;
	}

	bLoaded = true;
	UE_LOG(LogMCUnreal, Log, TEXT("MCBlockRegistry: generated tables states=%d models=%d tiles=%d atlas=%dx%d"),
		NumStates, NumModels, GAtlasNumTextures, AtlasW, AtlasH);
	return true;
}

FVector4f UMCBlockRegistry::GetFaceTint(const FString& BlockName, int8 TintIndex) const
{
	if (TintIndex < 0) return FVector4f(1, 1, 1, 1);
	const TArray<FTintLayer>* Layers = BlockTints.Find(BlockName);
	if (!Layers || !Layers->IsValidIndex(TintIndex)) return FVector4f(1, 1, 1, 1);
	const FTintLayer& L = (*Layers)[TintIndex];
	return L.bBlank ? FVector4f(1, 1, 1, 1) : L.Color;
}

bool UMCBlockRegistry::Load(const FString& DataDir)
{
	BuildTintTable();
	const FString Own = FPaths::ProjectContentDir() / TEXT("MCUnreal/Data/blockstatedump.tsv"); // a player's computer: made there by the setup of the launcher
	const bool bDump = LoadDump(FPaths::FileExists(Own) ? Own : FPaths::Combine(DataDir, TEXT("blockstatedump.tsv")));
	const bool bModels = LoadGenerated();
	return bDump && bModels;
}