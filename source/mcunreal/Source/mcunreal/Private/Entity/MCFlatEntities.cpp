// Flat-quad entities: experience orb + painting (port of c264 ExperienceOrbRenderer.java / PaintingRenderer.java, m264 PaintingVariants.java).
#include "Entity/MCFlatEntities.h"
#include "Net/MCRegistryData.h"

// Table from m264 PaintingVariants.java:65-115 (name, width, height).
static const FMCFlatPaintingVariant GPaintingVariants[] = {
	{ "kebab", 1, 1 },          // PaintingVariants.java:65
	{ "aztec", 1, 1 },          // :66
	{ "alban", 1, 1 },          // :67
	{ "aztec2", 1, 1 },         // :68
	{ "bomb", 1, 1 },           // :69
	{ "plant", 1, 1 },          // :70
	{ "wasteland", 1, 1 },      // :71
	{ "pool", 2, 1 },           // :72
	{ "courbet", 2, 1 },        // :73
	{ "sea", 2, 1 },            // :74
	{ "sunset", 2, 1 },         // :75
	{ "creebet", 2, 1 },        // :76
	{ "wanderer", 1, 2 },       // :77
	{ "graham", 1, 2 },         // :78
	{ "match", 2, 2 },          // :79
	{ "bust", 2, 2 },           // :80
	{ "stage", 2, 2 },          // :81
	{ "void", 2, 2 },           // :82
	{ "skull_and_roses", 2, 2 },// :83
	{ "wither", 2, 2 },         // :84
	{ "fighters", 4, 2 },       // :85
	{ "pointer", 4, 4 },        // :86
	{ "pigscene", 4, 4 },       // :87
	{ "burning_skull", 4, 4 },  // :88
	{ "skeleton", 4, 3 },       // :89
	{ "earth", 2, 2 },          // :90
	{ "wind", 2, 2 },           // :91
	{ "water", 2, 2 },          // :92
	{ "fire", 2, 2 },           // :93
	{ "donkey_kong", 4, 3 },    // :94
	{ "baroque", 2, 2 },        // :95
	{ "humble", 2, 2 },         // :96
	{ "meditative", 1, 1 },     // :97
	{ "prairie_ride", 1, 2 },   // :98
	{ "unpacked", 4, 4 },       // :99
	{ "backyard", 3, 4 },       // :100
	{ "bouquet", 3, 3 },        // :101
	{ "cavebird", 3, 3 },       // :102
	{ "changing", 4, 2 },       // :103
	{ "cotan", 3, 3 },          // :104
	{ "endboss", 3, 3 },        // :105
	{ "fern", 3, 3 },           // :106
	{ "finding", 4, 2 },        // :107
	{ "lowmist", 4, 2 },        // :108
	{ "orb", 4, 4 },            // :109
	{ "owlemons", 3, 3 },       // :110
	{ "passage", 4, 2 },        // :111
	{ "pond", 3, 4 },           // :112
	{ "sunflowers", 3, 3 },     // :113
	{ "tides", 3, 3 },          // :114
	{ "dennis", 3, 3 },         // :115
};

const FMCFlatPaintingVariant* MCPainting_FindVariant(const FString& Name)
{
	if (const FNbtTag* D = MCReg_Find(TEXT("painting_variant"), Name)) // PaintingVariant.DIRECT_CODEC, from a data pack
	{
		static TMap<FString, FMCFlatPaintingVariant> Own; static int32 Version = -1; if (Version != MCReg_Version()) { Version = MCReg_Version(); Own.Reset(); Own.Reserve(4096); } // rows are handed out by address: no growing while a version lasts
		if (const FMCFlatPaintingVariant* V = Own.Find(Name)) return V; if (Own.Num() >= 4096) return nullptr;
		return &Own.Add(Name, { "", FMath::Clamp((int32)MCReg_Num(D, TEXT("width"), 1), 1, 16), FMath::Clamp((int32)MCReg_Num(D, TEXT("height"), 1), 1, 16) });
	}
	for (const FMCFlatPaintingVariant& V : GPaintingVariants)
	{
		if (Name == V.Name)
		{
			return &V;
		}
	}
	return nullptr;
}

void MCOrb_Build(int32 Value, float AgeInTicks, const FQuat& Camera, TArray<FMCFlatQuad>& Out, int32& LightBoost)
{
	// getBlockLightLevel: clamp(super.getBlockLightLevel + 7, 0, 15) (ExperienceOrbRenderer.java:26-28).
	LightBoost = 7;
	// Icon UVs in the 64px orb sheet; Java int % and / truncate (ExperienceOrbRenderer.java:35-38).
	const float u0 = (float)((Value % 4) * 16) / 64.0F;
	const float u1 = (float)((Value % 4) * 16 + 16) / 64.0F;
	const float v0 = (float)((Value / 4) * 16) / 64.0F;
	const float v1 = (float)((Value / 4) * 16 + 16) / 64.0F;
	// Colour wave (ExperienceOrbRenderer.java:43-46); (int) cast truncates, Mth.sin == Math.sin.
	const float rr = AgeInTicks / 2.0F;
	const int32 rc = (int32)((FMath::Sin(rr) + 1.0F) * 0.5F * 255.0F);
	const int32 gc = 255;
	const int32 bc = (int32)((FMath::Sin(rr + (float)(PI * 4.0 / 3.0)) + 1.0F) * 0.1F * 255.0F);
	// setColor(r, g, b, 128) (ExperienceOrbRenderer.java:74); ARGB, alpha 128.
	const int32 Color = ((int32)128 << 24) | (rc << 16) | (gc << 8) | bc;
	// Pose: translate(0, 0.1, 0), rotate(camera.orientation), scale(0.3) (ExperienceOrbRenderer.java:47-50); vertex z = 0, normal (0, 1, 0) (:52-55, :78).
	const FVector Offset(0.0, 0.1, 0.0);
	const FVector N = Camera.RotateVector(FVector(0.0, 1.0, 0.0));
	const FVector L[4] = {
		FVector(-0.5, -0.25, 0.0),
		FVector(0.5, -0.25, 0.0),
		FVector(0.5, 0.75, 0.0),
		FVector(-0.5, 0.75, 0.0)
	};
	const FVector2D UVs[4] = {
		FVector2D(u0, v1),
		FVector2D(u1, v1),
		FVector2D(u1, v0),
		FVector2D(u0, v0)
	};
	FMCFlatQuad Q;
	for (int32 i = 0; i < 4; i++)
	{
		Q.P[i] = Offset + Camera.RotateVector(L[i] * 0.3F);
		Q.UV[i] = UVs[i];
		Q.Color = Color;
		Q.N = N;
		Q.Texture = TEXT("textures/entity/experience/experience_orb.png"); // ExperienceOrbRenderer.java:17.
	}
	Out.Add(Q);
}

FVector MCPainting_Center(const FString& Variant, int32 Direction2D, const FIntVector& AttachedPos)
{
	int32 W = 1, H = 1;
	if (const FMCFlatPaintingVariant* V = MCPainting_FindVariant(Variant))
	{
		W = V->Width;
		H = V->Height;
	}
	// Direction normal and left = getCounterClockWise (Direction.java:34-37, :245-253); Direction2D 0 SOUTH, 1 WEST, 2 NORTH, 3 EAST.
	FVector DirN, LeftN;
	switch (Direction2D)
	{
	case 0: DirN = FVector(0, 0, 1); LeftN = FVector(1, 0, 0); break;  // SOUTH, left EAST.
	case 1: DirN = FVector(-1, 0, 0); LeftN = FVector(0, 0, 1); break; // WEST, left SOUTH.
	case 2: DirN = FVector(0, 0, -1); LeftN = FVector(-1, 0, 0); break; // NORTH, left WEST.
	default: DirN = FVector(1, 0, 0); LeftN = FVector(0, 0, -1); break; // EAST, left NORTH.
	}
	// attachedToWall = Vec3.atCenterOf(pos).relative(direction, -0.46875) (Painting.java:150-151, Vec3.java:303-306).
	const FVector AttachedToWall = FVector((double)AttachedPos.X + 0.5, (double)AttachedPos.Y + 0.5, (double)AttachedPos.Z + 0.5) + DirN * -0.46875;
	// offsetForPaintingSize: size % 2 == 0 ? 0.5 : 0.0 (Painting.java:164-166).
	const double HorizontalOffset = (W % 2 == 0) ? 0.5 : 0.0;
	const double VerticalOffset = (H % 2 == 0) ? 0.5 : 0.0;
	// position = attachedToWall.relative(left, horizontalOffset).relative(UP, verticalOffset) (Painting.java:155-156); entity pos = AABB centre (HangingEntity.java:76-78).
	return AttachedToWall + LeftN * HorizontalOffset + FVector(0.0, VerticalOffset, 0.0);
}

void MCPainting_Build(const FString& Variant, int32 Direction2D, const FIntVector& AttachedPos, TArray<FMCFlatQuad>& Out)
{
	const FMCFlatPaintingVariant* V = MCPainting_FindVariant(Variant);
	if (!V)
	{
		return; // variant == null guard (PaintingRenderer.java:35).
	}
	const int32 width = V->Width;
	const int32 height = V->Height;
	const FVector Center = MCPainting_Center(Variant, Direction2D, AttachedPos);
	// rotateDegrees(Axis.YP, 180 - direction.get2DDataValue() * 90) (PaintingRenderer.java:37), MC right-handed about +Y:
	// SOUTH(0) 180deg: x'=-x z'=-z; WEST(1) 90deg: x'=z z'=-x; NORTH(2) 0deg: identity; EAST(3) -90deg: x'=-z z'=x.
	auto Rot = [Direction2D](double x, double y, double z) -> FVector {
		switch (Direction2D)
		{
		case 0: return FVector(-x, y, -z);
		case 1: return FVector(z, y, -x);
		case 2: return FVector(x, y, z);
		default: return FVector(-z, y, x);
		}
	};
	const float offsetX = -width / 2.0F;   // PaintingRenderer.java:112.
	const float offsetY = -height / 2.0F;  // :113.
	const float e = 0.03125F;              // edgeHalfWidth (Painting.java:40 DEPTH = 0.0625, half at :114).
	// Back sprite as its own texture, UV 0..1 (PaintingRenderer.java:115-126): getV(0.0625F) = 0.0625, getU(0.0625F) = 0.0625.
	const float backU0 = 0.0F, backU1 = 1.0F, backV0 = 0.0F, backV1 = 1.0F;
	const float topBottomU0 = backU0, topBottomU1 = backU1, topBottomV0 = backV0, topBottomV1 = 0.0625F;
	const float leftRightU0 = backU0, leftRightU1 = 0.0625F, leftRightV0 = backV0, leftRightV1 = backV1;
	const double deltaU = 1.0 / width;  // :127.
	const double deltaV = 1.0 / height; // :128.
	FString Asset = MCReg_Str(MCReg_Find(TEXT("painting_variant"), Variant), TEXT("asset_id")), Ns = TEXT("minecraft"), Path; if (Asset.IsEmpty()) Asset = Variant; if (!Asset.Split(TEXT(":"), &Ns, &Path)) Path = Asset;
	const FString FrontTex = (Ns == TEXT("minecraft") ? FString() : Ns + TEXT(":")) + TEXT("textures/painting/") + Path + TEXT(".png"); // atlas sprite via noPrefixMapper("painting") (AtlasProvider.java:95).
	const FString BackTex = TEXT("textures/painting/back.png"); // BACK_SPRITE_LOCATION minecraft:back (PaintingRenderer.java:25).

	auto Emit = [&](const FVector& L0, const FVector& L1, const FVector& L2, const FVector& L3,
		const FVector& NL, const FVector2D& UV0, const FVector2D& UV1, const FVector2D& UV2, const FVector2D& UV3,
		const FString& Tex, int32 BX, int32 BY, int32 BZ)
	{
		FMCFlatQuad Q;
		Q.P[0] = Center + Rot(L0.X, L0.Y, L0.Z);
		Q.P[1] = Center + Rot(L1.X, L1.Y, L1.Z);
		Q.P[2] = Center + Rot(L2.X, L2.Y, L2.Z);
		Q.P[3] = Center + Rot(L3.X, L3.Y, L3.Z);
		Q.N = Rot(NL.X, NL.Y, NL.Z);
		Q.UV[0] = UV0;
		Q.UV[1] = UV1;
		Q.UV[2] = UV2;
		Q.UV[3] = UV3;
		Q.Texture = Tex;
		Q.Color = -1; // setColor(-1), opaque (PaintingRenderer.java:194).
		Q.LightX = BX;
		Q.LightY = BY;
		Q.LightZ = BZ;
		Out.Add(Q);
	};

	for (int32 segmentX = 0; segmentX < width; segmentX++)
	{
		for (int32 segmentY = 0; segmentY < height; segmentY++)
		{
			const float x0 = offsetX + (segmentX + 1); // :132.
			const float x1 = offsetX + segmentX;       // :133.
			const float y0 = offsetY + (segmentY + 1); // :134.
			const float y1 = offsetY + segmentY;       // :135.
			// Light sample block per segment (extractRenderState, PaintingRenderer.java:71-96); entity pos = Center, Mth.floor truncates down.
			const float segmentOffsetX = segmentX + offsetX + 0.5F; // :77.
			const float segmentOffsetY = segmentY + offsetY + 0.5F; // :78.
			int32 bx = FMath::FloorToInt(Center.X); // entity.getBlockX() (:79).
			const int32 by = FMath::FloorToInt(Center.Y + segmentOffsetY); // :80.
			int32 bz = FMath::FloorToInt(Center.Z); // entity.getBlockZ() (:81).
			switch (Direction2D)
			{
			case 2: bx = FMath::FloorToInt(Center.X + segmentOffsetX); break; // NORTH (:83-85).
			case 1: bz = FMath::FloorToInt(Center.Z - segmentOffsetX); break; // WEST (:86-88).
			case 0: bx = FMath::FloorToInt(Center.X - segmentOffsetX); break; // SOUTH (:89-91).
			default: bz = FMath::FloorToInt(Center.Z + segmentOffsetX); break; // EAST (:92-94).
			}
			// Front sprite UVs (PaintingRenderer.java:137-140).
			const float frontU0 = (float)(deltaU * (width - segmentX));
			const float frontU1 = (float)(deltaU * (width - (segmentX + 1)));
			const float frontV0 = (float)(deltaV * (height - segmentY));
			const float frontV1 = (float)(deltaV * (height - (segmentY + 1)));
			// Front face, z = -0.03125, normal (0, 0, -1) (:141-144).
			Emit(FVector(x0, y1, -e), FVector(x1, y1, -e), FVector(x1, y0, -e), FVector(x0, y0, -e),
				FVector(0, 0, -1), FVector2D(frontU1, frontV0), FVector2D(frontU0, frontV0), FVector2D(frontU0, frontV1), FVector2D(frontU1, frontV1),
				FrontTex, bx, by, bz);
			// Back face, z = +0.03125, normal (0, 0, 1) (:145-148).
			Emit(FVector(x0, y0, e), FVector(x1, y0, e), FVector(x1, y1, e), FVector(x0, y1, e),
				FVector(0, 0, 1), FVector2D(backU1, backV0), FVector2D(backU0, backV0), FVector2D(backU0, backV1), FVector2D(backU1, backV1),
				BackTex, bx, by, bz);
			if (segmentY == height - 1)
			{
				// Top edge, normal (0, 1, 0) (:149-154).
				Emit(FVector(x0, y0, -e), FVector(x1, y0, -e), FVector(x1, y0, e), FVector(x0, y0, e),
					FVector(0, 1, 0), FVector2D(topBottomU0, topBottomV0), FVector2D(topBottomU1, topBottomV0), FVector2D(topBottomU1, topBottomV1), FVector2D(topBottomU0, topBottomV1),
					BackTex, bx, by, bz);
			}
			if (segmentY == 0)
			{
				// Bottom edge, normal (0, -1, 0) (:156-161).
				Emit(FVector(x0, y1, e), FVector(x1, y1, e), FVector(x1, y1, -e), FVector(x0, y1, -e),
					FVector(0, -1, 0), FVector2D(topBottomU0, topBottomV0), FVector2D(topBottomU1, topBottomV0), FVector2D(topBottomU1, topBottomV1), FVector2D(topBottomU0, topBottomV1),
					BackTex, bx, by, bz);
			}
			if (segmentX == width - 1)
			{
				// Right edge, normal (-1, 0, 0) (:163-168).
				Emit(FVector(x0, y0, e), FVector(x0, y1, e), FVector(x0, y1, -e), FVector(x0, y0, -e),
					FVector(-1, 0, 0), FVector2D(leftRightU1, leftRightV0), FVector2D(leftRightU1, leftRightV1), FVector2D(leftRightU0, leftRightV1), FVector2D(leftRightU0, leftRightV0),
					BackTex, bx, by, bz);
			}
			if (segmentX == 0)
			{
				// Left edge, normal (1, 0, 0) (:170-175).
				Emit(FVector(x1, y0, -e), FVector(x1, y1, -e), FVector(x1, y1, e), FVector(x1, y0, e),
					FVector(1, 0, 0), FVector2D(leftRightU1, leftRightV0), FVector2D(leftRightU1, leftRightV1), FVector2D(leftRightU0, leftRightV1), FVector2D(leftRightU0, leftRightV0),
					BackTex, bx, by, bz);
			}
		}
	}
}