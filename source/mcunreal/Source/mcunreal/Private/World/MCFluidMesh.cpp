// MCFluidMesh.cpp: the surface of water and lava. Its corners lie as high as the fluid stands in the four places that meet there, and its picture runs the way it flows.
#include "Render/MCAtlasLayout.h"
#include "World/MCModModels.h"
#include "World/MCSurround.h"

namespace
{
constexpr int32 Down = 0, Up = 1, North = 2, South = 3, West = 4, East = 5; constexpr float Hair = 0.001f, Whole = 8.0f / 9; const auto& To = FMCSurround::To; // a source stands 8/9 high
struct FPool // the place and what is round it
{
	const FMCSurround& S; const int32 I; const FMCRenderState& Me; bool Same(int32 P) const { return S.Is[P]->Fluid == Me.Fluid && S.Is[P]->Other == Me.Other; } static float Own(const FMCRenderState& R) { return R.Amount / 9.0f; }
	float High(int32 P) const { return Same(P) ? Same(P + To[Up]) ? 1 : Own(*S.Is[P]) : S.Is[P]->Flags & FMCRenderState::Solid ? -1 : 0; } // -1: a solid block, it does not count
	float Corner(float Mine, float A, float B, int32 Across) const
	{
		if (Mine >= 1 || A >= 1 || B >= 1) return 1; float Sum = 0, Count = 0; const auto Add = [&](float H) { if (H < 0) return; const float W = H >= 0.8f ? 10 : 1; Sum += H * W; Count += W; }; if (A > 0 || B > 0) { const float C = High(Across); if (C >= 1) return 1; Add(C); } Add(Mine); Add(A); Add(B); return Sum / Count; // full ones weigh more
	}
	bool Covered(int32 Way, float Height) const { const uint8 C = S.Is[I + To[Way]]->Cover[Way ^ 1]; return C && (Way == Up ? C == 16 && Height == 1 : Height * 16 <= C); }
	bool Open(int32 Way) const { return !Same(I + To[Way]) && Me.Cover[Way] != 16; }
	float Falls(int32 Way) const // how much lower the fluid stands there; it also runs down over an edge
	{
		const FMCRenderState& R = *S.Is[I + To[Way]]; if (R.Fluid && R.Fluid != Me.Fluid) return 0; if (R.Amount) return Own(Me) - Own(R); if (R.Flags & FMCRenderState::BlocksFlow) return 0; const FMCRenderState& Low = *S.Is[I + To[Way] + To[Down]]; return Low.Fluid == Me.Fluid && Low.Amount ? Own(Me) - Own(Low) + Whole : 0;
	}
	bool SeenFromBelow() const { for (int32 X = -1; X < 2; ++X) for (int32 Z = -1; Z < 2; ++Z) { const int32 P = I + To[Up] + X + Z * To[South]; if (!Same(P) && !(S.Is[P]->Flags & FMCRenderState::SolidRender)) return true; } return false; }
	int32 Light(int32 P) const { const int32 A = S.Seen[P], B = S.Seen[P + To[Up]]; return FMath::Max(A & 255, B & 255) | FMath::Max(A >> 16, B >> 16) << 16; }
};
}

FMCFluids::FMCFluids(FMCChunkMeshData& InOut, bool bInNether) : Out(InOut), bNether(bInNether)
{
	const FMCAtlasLayout& L = MCAtlas(); const auto Find = [&L](FRect& R, const TCHAR* Name) { const int32 I = L.Find(Name); if (I < 0) return; R.bIs = true; R.Tile = (uint16)I; L.FrameUV(I, 0, R.U0, R.V0, R.U1, R.V1); };
	Find(Still[0], TEXT("block/water_still")); Find(Still[1], TEXT("block/lava_still")); Find(Flow[0], TEXT("block/water_flow")); Find(Flow[1], TEXT("block/lava_flow")); Find(Overlay, TEXT("block/water_overlay")); for (const MCModModels::FFluid& F : MCModModels::Fluids()) { auto& R = Others.AddDefaulted_GetRef(); Find(R.Key, *F.Still); Find(R.Value, *F.Flow); }
}

void FMCFluids::Add(const FMCSurround& S, int32 I, const FVector3f& Origin, FColor Tint)
{
	const FPool P{ S, I, *S.Is[I] }; const int32 Mod = P.Me.Other - 1; const bool bMod = Others.IsValidIndex(Mod), bLava = bMod ? !MCModModels::Fluids()[Mod].bClear : P.Me.Fluid == 2; const FRect &Calm = bMod ? Others[Mod].Key : Still[bLava], &Runny = bMod ? Others[Mod].Value : Flow[bLava]; const bool bTop = !P.Same(I + To[Up]), bLow = P.Open(Down) && !P.Covered(Down, Whole); bool bSide[6]; bool bAny = bTop || bLow; for (int32 D = North; D <= East; ++D) bAny |= bSide[D] = P.Open(D); if (!bAny) return; // deep in the sea
	TArray<FMCVertex>& Verts = bLava ? Out.SolidVerts : Out.LiquidVerts; TArray<int32>& Tris = bLava ? Out.SolidTris : Out.LiquidTris;
	const auto Put = [&](const FVector3f (&At)[4], const FVector2f (&UV)[4], const FRect& R, float Shade, int32 Light, bool bBothSides)
	{
		if (!R.bIs) return; const int32 Base = Verts.AddUninitialized(4), Bright = FMath::RoundToInt32(Shade * 255); const auto Dim = [Bright](uint8 C) { return (uint8)(C * Bright / 255); }; const FColor Color(Dim(Tint.R), Dim(Tint.G), Dim(Tint.B), 255);
		for (int32 K = 0; K < 4; ++K) { FMCVertex& V = Verts[Base + K]; V.Pos = At[K] * 16 + Origin; V.UV = FVector2f(FMath::Lerp(R.U0, R.U1, FMath::Lerp(UV[K].X, 0.5f, 0.0005f)), FMath::Lerp(R.V0, R.V1, FMath::Lerp(UV[K].Y, 0.5f, 0.0005f))); V.Color = Color; V.BlockLight = (uint8)Light; V.SkyLight = (uint8)(Light >> 16); V.Tile = R.Tile; }
		Tris.Append({ Base, Base + 1, Base + 2, Base, Base + 2, Base + 3 }); if (bBothSides) Tris.Append({ Base, Base + 2, Base + 1, Base, Base + 3, Base + 2 });
	};

	const float Mine = P.High(I), N = P.High(I + To[North]), O = P.High(I + To[South]), W = P.High(I + To[West]), E = P.High(I + To[East]); float H[2][2]; // by x and z
	for (int32 X = 0; X < 2; ++X) for (int32 Z = 0; Z < 2; ++Z) H[X][Z] = P.Corner(Mine, Z ? O : N, X ? E : W, I + To[West + X] + To[North + Z]);
	const float Floor = bLow ? Hair : 0, TopShade = MCFace_Shade(Up, bNether); const int32 Here = P.Light(I);
	if (bTop && !P.Covered(Up, FMath::Min(FMath::Min(H[0][0], H[0][1]), FMath::Min(H[1][0], H[1][1]))))
	{
		for (auto& Row : H) for (float& C : Row) C -= Hair; const FVector2f Runs(P.Falls(East) - P.Falls(West), P.Falls(South) - P.Falls(North)); const FVector3f At[4] = { { 0, H[0][0], 0 }, { 0, H[0][1], 1 }, { 1, H[1][1], 1 }, { 1, H[1][0], 0 } };
		if (Runs.IsZero()) Put(At, { { 0, 0 }, { 0, 1 }, { 1, 1 }, { 1, 0 } }, Calm, TopShade, Here, P.SeenFromBelow());
		else { const FVector2f Way = Runs / Runs.Size() * 0.25f, Side(Way.Y, Way.X), Mid(0.5f, 0.5f); FVector2f UV[4]; for (int32 K = 0; K < 4; ++K) { const float A = K < 2 ? -1 : 1, B = K == 1 || K == 2 ? 1 : -1; UV[K] = Mid + FVector2f(A * Side.X - B * Side.Y, A * Side.Y + B * Side.X); } Put(At, UV, Runny, TopShade, Here, P.SeenFromBelow()); } // the picture turned so that it runs that way
	}
	if (bLow) Put({ { 0, Floor, 0 }, { 1, Floor, 0 }, { 1, Floor, 1 }, { 0, Floor, 1 } }, { { 0, 0 }, { 1, 0 }, { 1, 1 }, { 0, 1 } }, Calm, MCFace_Shade(Down, bNether), P.Light(I + To[Down]), false);
	for (int32 D = North; D <= East; ++D) if (bSide[D])
	{
		const bool bZ = D < West, bFar = D & 1; const float In = bFar ? 1 - Hair : Hair; const int32 X0 = bFar, Z0 = bZ ? bFar : !bFar, X1 = bZ ? !bFar : X0, Z1 = bZ ? Z0 : !Z0; const float H0 = H[X0][Z0], H1 = H[X1][Z1]; if (P.Covered(D, FMath::Max(H0, H1))) continue;
		const FVector3f A(bZ ? X0 : In, 0, bZ ? In : Z0), B(bZ ? X1 : In, 0, bZ ? In : Z1), Rise(0, 1, 0); const bool bGlass = !bLava && !bMod && Overlay.bIs && S.Is[I + To[D]]->Flags & FMCRenderState::WaterOverlay;
		Put({ A + Rise * H0, B + Rise * H1, B + Rise * Floor, A + Rise * Floor }, { { 0, (1 - H0) / 2 }, { 0.5f, (1 - H1) / 2 }, { 0.5f, 0.5f }, { 0, 0.5f } }, bGlass ? Overlay : Runny, TopShade * MCFace_Shade(D, bNether), Here, !bGlass);
	}
}
