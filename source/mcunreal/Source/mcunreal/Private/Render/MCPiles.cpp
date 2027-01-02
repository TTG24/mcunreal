// MCPiles.cpp: see MCPiles.h. Two maps of 128 x 128 blocks that go round and round (a cell a block), and a grid of corners that is fine near the camera; the card puts every corner where the map says.
#include "Render/MCPiles.h"
#include "MCLit.h"
#include "MCUltra.h"
#include "MCUnreal.h"
#include "Misc/ScopeExit.h"
#include "ProceduralMeshComponent.h"
#include "Player/MCOptions.h"
#include "Render/MCAtlasLayout.h"
#include "Render/MCTracks.h"
#include "Net/MCChunk.h"
#include "World/MCBlockRegistry.h"
#include "World/MCClimate.h"
#include "World/MCModels.h"
#include "World/MCWorldManager.h"
#include "UObject/UObjectIterator.h"

static TAutoConsoleVariable<int32> CVarPiles(TEXT("mc.ultra.piles"), 1, TEXT("ULTRA: snow, sand and leaves lie in piles on the ground; 0 = flat"));

namespace
{
	constexpr int32 PileN = 128; TArray<FColor> Leaves, Piles; FIntPoint Mid(0, 0); int32 PileEye = 0; // Mid: the block under the camera when the map was last written
	TWeakObjectPtr<UProceduralMeshComponent> Grid; TWeakObjectPtr<AMCLitLook> GridOf;

	enum class EOn : uint8 { Other, Free, Snow }; // what stands on the ground: something that must stay seen, nothing or a plant, layers of snow
	struct FSort { uint8 Crown = 0, Ground = 0, Layers = 0; EOn On = EOn::Other; bool bFull = false, bFluid = false, bLava = false; }; // Crown: sort of its leaves; Ground: sort of pile on it, 5 none of its own
	FSort SortOf(uint32 State) // a copy: the table grows
	{
		static TMap<uint32, FSort> Known; if (const FSort* K = Known.Find(State)) return *K; FSort S; const FMCRenderState& R = FMCModelStore::Get().State(State); S.bFull = (R.Flags & FMCRenderState::SolidRender) != 0; S.bFluid = R.Fluid != 0; S.bLava = R.Fluid == 2; if (State == 0 || (R.Flags & FMCRenderState::Air)) S.On = EOn::Free;
		if (const FMCBlockState* B = GMCBlockRegistry.GetState(State))
		{
			FString M = B->Name; M.RemoveFromStart(TEXT("minecraft:")); const auto Is = [&M](std::initializer_list<const TCHAR*> L) { for (const TCHAR* X : L) if (M == X) return true; return false; };
			if (M.Contains(TEXT("leaves"))) S.Crown = M.Contains(TEXT("cherry")) ? 2 : M.Contains(TEXT("pale")) ? 3 : M.Contains(TEXT("spruce")) ? 4 : M.Contains(TEXT("red_")) ? 5 : M.Contains(TEXT("orange_")) ? 6 : M.Contains(TEXT("yellow_")) ? 7 : M.Contains(TEXT("jungle")) || M.Contains(TEXT("mangrove")) || M.Contains(TEXT("azalea")) ? 8 : M.Contains(TEXT("birch")) ? 7 : 1;
			if (M == TEXT("snow")) { S.On = EOn::Snow; const FString* L = B->Props.Find(TEXT("layers")); S.Layers = (uint8)FMath::Clamp(L ? FCString::Atoi(**L) : 1, 1, 8); }
			else if (Is({ TEXT("short_grass"), TEXT("tall_grass"), TEXT("fern"), TEXT("large_fern"), TEXT("dead_bush"), TEXT("bush"), TEXT("short_dry_grass"), TEXT("tall_dry_grass"), TEXT("dandelion"), TEXT("poppy"), TEXT("leaf_litter"), TEXT("cactus"), TEXT("sugar_cane"), TEXT("sweet_berry_bush") })) S.On = EOn::Free;
			S.Ground = !S.bFull ? 0 : M == TEXT("sand") ? 2 : M == TEXT("red_sand") ? 3 : Is({ TEXT("snow_block"), TEXT("powder_snow") }) ? 1 : 5;
		}
		return Known.Add(State, S);
	}

	struct FColumn { const FMCChunk* C; int32 A, B; uint32 At(int32 y) const { const int32 S = (y >> 4) - C->MinSectionY; return C->Sections.IsValidIndex(S) && C->Sections[S].NonEmptyCount ? C->Sections[S].GetStateId(A, y & 15, B) : 0; } }; // one column of blocks: the world would look for its chunk anew for every block
	void Cell(const UMCWorldManager& W, int32 X, int32 Z, int32 EyeY, bool bSnowLand, float Lying, bool bPiles, FColor& Leaf, FColor& Pile)
	{
		Leaf = FColor(0, 0, 0, 0); Pile = FColor(0, 0, 0, 0); const int32 High = W.GetMotionHeight(X, Z); if (High < -60) return; const FColumn Col{ W.LookChunk(X >> 4, Z >> 4), X & 15, Z & 15 }; if (!Col.C) return; int32 Floor = High; bool bUnder = false, bWet = false; const FSort Top = SortOf(Col.At(High - 1));
		if (Top.bFluid && !Top.bLava) { int32 y = High - 2; while (y > High - 14 && !SortOf(Col.At(y)).bFull) --y; Pile = FColor(0, (uint8)((y + 1) & 255), 7 << 4, 0); return; } // water: how deep it is
		{ // what lies under a crown, a roof, a bridge: the first ground below open space
			int32 Crown = 0, Thick = 0, y = High - 1; bool bGap = false; for (; y > High - 36; --y) { const FSort S = SortOf(Col.At(y)); if (S.Crown) { ++Crown; bGap = false; continue; } if (S.bFluid) { bWet = !bGap && !Crown && !Thick; y = -999; break; } if (S.bFull) { if (bGap || (Crown && !Thick)) break; if (++Thick > 4) { y = -999; break; } continue; } bGap = true; }
			if (y > High - 36 && y > -60 && (Crown || Thick || bGap) && y + 1 < High) { bUnder = true; Floor = y + 1; Leaf = FColor(Top.Crown && Crown ? (uint8)FMath::Min(255, 120 + Crown * 35) : 0, (uint8)(Floor & 255), Top.Crown, 255); }
		}
		const FSort Under = SortOf(Col.At(Floor - 1)), On = SortOf(Col.At(Floor)); int32 Sort = 6, Level = Floor, Has = 0; float Much = 0.0f;
		if (!bWet && Under.bFull && On.On != EOn::Other)
		{
			Sort = 5; if (On.On == EOn::Snow) { Has = On.Layers * 2; if (Has > 15) { Has = 0; ++Level; } }
			if (!bUnder) { if (On.On == EOn::Snow || Under.Ground == 1) { Sort = 1; Much = 0.60f + 0.40f * Lying; } else if (bSnowLand && Lying > 0.02f) { Sort = 1; Much = Lying; } else if (Under.Ground == 2 || Under.Ground == 3) { Sort = Under.Ground; Much = 0.8f; } }
			else if (Leaf.R > 0) { Sort = 4; Much = FMath::Min(1.0f, 0.35f + Leaf.R / 600.0f); }
			if (!bPiles) { Sort = 5; Much = 0.0f; }
			if (FMath::Abs(Floor - EyeY) > 100) { Sort = 0; Much = 0.0f; } // the map knows heights only up to 256: from high up the sand of the sea shore stood in the air
		}
		const auto Quarter = [](int32 V) { return (uint8)FMath::Clamp(V, 0, 15); }; Pile = FColor((uint8)FMath::RoundToInt32(Much * 255.0f), (uint8)(Level & 255), (uint8)(Has | Sort << 4), (uint8)(Quarter(W.GetBlockLight(X, Floor, Z)) << 4 | Quarter(W.GetSkyLight(X, Floor, Z))));
	}

	// Every block of the grid has corners of its own: at the edge of a block the ground may stand higher or lower, and no face goes across. 32 steps a block where the camera stands, so that the walls of a print are real ones, 16, 6 and 2 farther out
	void Build(UProceduralMeshComponent* C)
	{
		TArray<FVector> P, Nm; TArray<int32> T; TArray<FVector2D> Off, At, None; const auto Ring = [&](int32 From, int32 To, int32 K)
		{
			for (int32 y = -To; y < To; ++y) for (int32 x = -To; x < To; ++x)
			{
				if (x >= -From && x < From && y >= -From && y < From) continue; const int32 B = P.Num(); for (int32 b = 0; b <= K; ++b) for (int32 a = 0; a <= K; ++a) { const FVector2D U((double)a / K, (double)b / K); P.Add(FVector((x + U.X) * 100.0, (y + U.Y) * 100.0, 0)); Nm.Add(FVector::UpVector); Off.Add(FVector2D(x, y)); At.Add(U); }
				for (int32 b = 0; b < K; ++b) for (int32 a = 0; a < K; ++a) { const int32 I = B + b * (K + 1) + a; T.Append({ I, I + K + 1, I + 1, I + 1, I + K + 1, I + K + 2 }); }
			}
		};
		Ring(0, 3, 32); Ring(3, 8, 16); Ring(8, 17, 6); Ring(17, 35, 2); C->CreateMeshSection(0, P, T, Nm, Off, At, None, None, TArray<FColor>(), TArray<FProcMeshTangent>(), false); UE_LOG(LogMCUnreal, Verbose, TEXT("PILES: a grid of %d faces"), T.Num() / 3);
	}
}

// The same height as MCUltraPile.ush MCPileHigh, for what the game has to put on it
namespace
{
	double PFrac(double V) { return V - FMath::FloorToDouble(V); } float PHash(float X, float Y) { float Qx = (float)PFrac(X * 0.1031f), Qy = (float)PFrac(Y * 0.1030f); const float D = Qx * (Qy + 33.33f) + Qy * (Qx + 33.33f); Qx += D; Qy += D; return (float)PFrac((Qx + Qy) * Qx); }
	float PNoise(double X, double Y) { const float Ix = (float)FMath::FloorToDouble(X), Iy = (float)FMath::FloorToDouble(Y), Fx = (float)(X - Ix), Fy = (float)(Y - Iy), Ux = Fx * Fx * (3 - 2 * Fx), Uy = Fy * Fy * (3 - 2 * Fy); return FMath::Lerp(FMath::Lerp(PHash(Ix, Iy), PHash(Ix + 1, Iy), Ux), FMath::Lerp(PHash(Ix, Iy + 1), PHash(Ix + 1, Iy + 1), Ux), Uy); }
	FVector3f PSort(int32 Sort, float Much) { return (Sort == 2 || Sort == 3 ? FVector3f(0.13f, 0.085f, 0.27f) : Sort == 4 ? FVector3f(0.13f, 0.060f, 0.16f) : FVector3f(0.24f, 0.085f, 0.27f)) * FVector3f(Much, FMath::SmoothStep(0.0f, 0.6f, Much), Much); }
	int32 PSigned(int32 A, int32 B) { return ((A - B + 128) & 255) - 128; } const FColor& PCell(int32 X, int32 Z) { return Piles[(Z & (PileN - 1)) * PileN + (X & (PileN - 1))]; }
	bool PNear(int32 X, int32 Z) { return Piles.Num() == PileN * PileN && FMath::Abs(X - Mid.X) < 60 && FMath::Abs(Z - Mid.Y) < 60; }
	float PFree(double X, double Z, int32 Cx, int32 Cz)
	{
		const FColor& Own = PCell(Cx, Cz); const int32 Sort = Own.B >> 4; const float Has = (Own.B & 15) / 16.0f, Fx = (float)(X - Cx - 0.5), Fz = (float)(Z - Cz - 0.5); const auto Sq = [](float V) { return V * V; }; const float Wx[3] = { 0.5f * Sq(0.5f - Fx), 0.75f - Fx * Fx, 0.5f * Sq(0.5f + Fx) }, Wz[3] = { 0.5f * Sq(0.5f - Fz), 0.75f - Fz * Fz, 0.5f * Sq(0.5f + Fz) }; const FVector3f Mine = PSort(Sort, Own.R / 255.0f); float T = 0, Edge = 1, Drift = 0; FVector3f M = FVector3f::ZeroVector;
		for (int32 b = -1; b < 2; ++b) for (int32 a = -1; a < 2; ++a)
		{
			const float W = Wx[a + 1] * Wz[b + 1]; if (!a && !b) { M += Mine * W; continue; } const FColor& C = PCell(Cx + a, Cz + b); const int32 S = C.B >> 4; const float Dz = PSigned(C.G, Own.G) + (C.B & 15) / 16.0f - Has, Near = 1 - FMath::Sqrt(Sq(FMath::Max(FMath::Abs(Fx - a) - 0.5f, 0.0f)) + Sq(FMath::Max(FMath::Abs(Fz - b) - 0.5f, 0.0f)));
			if (S > 0 && S < 6 && FMath::Abs(Dz) <= 0.5f) { if (Dz > 0) T = FMath::Max(T, Dz * FMath::SmoothStep(0.05f, 1.0f, Near)); M += PSort(S, C.R / 255.0f) * W; continue; } M += Mine * W; if (Dz > 0.5f) Drift = FMath::Max(Drift, Sq(FMath::Clamp((Near - 0.30f) / 0.70f, 0.0f, 1.0f))); else Edge *= 1 - FMath::SmoothStep(0.55f, 0.98f, Near);
		}
		const double Px = FMath::Fmod(X, 4096.0), Pz = FMath::Fmod(Z, 4096.0); const float N1 = PNoise(Px * 0.55, Pz * 0.55) * 0.60f + PNoise(Px * 1.27 + 7, Pz * 1.27 + 7) * 0.30f + PNoise(Px * 3.3 + 3, Pz * 3.3 + 3) * 0.10f;
		return T + Edge * (M.X * (FMath::SmoothStep(0.46f, 0.80f, N1) + 0.10f) + M.Y * (0.8f + 0.4f * PNoise(Px * 2.3 + 31, Pz * 2.3 + 31)) + M.Z * Drift * (0.45f + 0.9f * PNoise(Px * 1.7 + 19, Pz * 1.7 + 19)));
	}
}
bool MCPiles::Ground(double X, double Z, double Near, FGround& Out)
{
	Out = FGround(); const int32 Cx = FMath::FloorToInt32(X), Cz = FMath::FloorToInt32(Z); if (!PNear(Cx, Cz)) return false; const FColor& V = PCell(Cx, Cz); const int32 Sort = V.B >> 4; if (Sort < 1 || Sort > 5) return false; const int32 Y = FMath::FloorToInt32(Near + 0.05), Level = Y + PSigned(V.G, Y & 255); if (FMath::Abs(Level - Near) > 30) return false;
	const FVector2f Tr = MCTracks::At(X, Z, Level); const float Has = (V.B & 15) / 16.0f; Out.Free = PFree(X, Z, Cx, Cz); Out.Sort = Sort == 5 ? 0 : Sort; Out.High = Level + Has + Out.Free * (1 - (Sort == 4 ? 0.55f : 0.88f) * Tr.X) + Tr.Y * FMath::SmoothStep(0.0f, 0.03f, Out.Free); return true;
}
float MCPiles::Over(int32 X, int32 Top, int32 Z)
{
	if (!Grid.IsValid() || !Grid->GetVisibleFlag() || !PNear(X, Z)) return 0; const FColor& V = PCell(X, Z); const int32 Sort = V.B >> 4; if (Sort < 1 || Sort > 5 || V.G != (uint8)(Top & 255)) return 0; float Most = 0; for (int32 b = 0; b < 5; ++b) for (int32 a = 0; a < 5; ++a) { FGround G; if (Ground(X + 0.02 + a * 0.24, Z + 0.02 + b * 0.24, Top, G)) Most = FMath::Max(Most, (float)(G.High - Top) - (V.B & 15) / 16.0f); } return Most;
}
int32 MCPiles::LeavesOn(int32 X, int32 Z, float& Much, int32& Level)
{
	if (!PNear(X, Z)) return 0; const FColor &V = PCell(X, Z), &L = Leaves[(Z & (PileN - 1)) * PileN + (X & (PileN - 1))]; if (V.B >> 4 != 4 || !V.R || !L.B) return 0; Much = L.R / 255.0f; Level = PileEye + PSigned(V.G, PileEye & 255); return L.B;
}
void MCPiles::Plain(UProceduralMeshComponent* C)
{
	C->SetMobility(EComponentMobility::Movable); C->SetCollisionEnabled(ECollisionEnabled::NoCollision); C->bUseAsyncCooking = false; C->CastShadow = false; C->bAffectDynamicIndirectLighting = false; C->bAffectDistanceFieldLighting = false; C->bVisibleInRayTracing = false; C->bReceivesDecals = false; C->BoundsScale = 1000.0f; /* the card moves the corners: what the engine thinks of its place says nothing */ C->SetUsingAbsoluteLocation(true); C->RegisterComponent();
}

static float PileMs = 0.0f; float MCPiles::Cost() { return PileMs; }
void MCPiles::Hide() { if (Grid.IsValid() && Grid->GetVisibleFlag()) Grid->SetVisibility(false); }
void MCPiles::Prepare() { for (TObjectIterator<AMCLitLook> It; It; ++It) if (!It->IsTemplate() && IsValid(*It)) { It->Pile(); It->Leaves(); return; } }

void MCPiles::Frame(const FVector& Eye, bool bAnew, const UMCWorldManager& World, AMCLitLook* Look, FMCLitState& State)
{
	const double T0 = FPlatformTime::Seconds(); ON_SCOPE_EXIT { PileMs = FMath::Lerp(PileMs, (float)((FPlatformTime::Seconds() - T0) * 1000.0), 0.05f); }; static int32 Row = 0; static int32 Some[PileN] = {}; if (Leaves.Num() != PileN * PileN || bAnew) { Leaves.Reset(); Leaves.SetNumZeroed(PileN * PileN); Piles.Reset(); Piles.SetNumZeroed(PileN * PileN); MCUltra_LitterRows(Leaves.GetData(), 0, PileN); MCUltra_PileRows(Piles.GetData(), 0, PileN); FMemory::Memzero(Some); }
	const FMCOption* Op = GMCOptions.Find(TEXT("ultraPiles")); const bool bOn = !Op || Op->Value > 0.0, bPiles = bOn && CVarPiles.GetValueOnGameThread() != 0; const int32 CX = FMath::FloorToInt32(Eye.X / 100.0), CZ = FMath::FloorToInt32(Eye.Y / 100.0), EyeY = FMath::FloorToInt32(Eye.Z / 100.0); Mid = FIntPoint(CX, CZ); PileEye = EyeY; const float Lying = FMath::RoundToFloat(MCUltra_SnowLies() * 32.0f) / 32.0f;
	static double Was = 0.0; const float Dt = (float)FMath::Clamp(T0 - Was, 0.0, 0.1); Was = T0; const int32 First = Row, Rows = FMath::Min(FMath::Clamp(FMath::RoundToInt32(Dt * 240.0f), 1, 4), PileN - First); // all of it twice a second, however fast the pictures come
	bool bLeaf = false, bPile = false;
	for (int32 r = 0; r < Rows; ++r, ++Row)
	{
		const int32 z0 = Row & (PileN - 1), Z = CZ - 64 + ((z0 - (CZ - 64)) & (PileN - 1)); int32 Cold4 = MAX_int32; bool bCold = false; int32 Any = 0;
		for (int32 k = 0; k < PileN; ++k)
		{
			const int32 X = CX - 64 + k, i = X & (PileN - 1); if (const int32 Q = X >> 2; Q != Cold4) { Cold4 = Q; bCold = State.Dimension == 0 && MCClimate::Land(Q * 4 + 2, Z).G > 127; }
			FColor L, P; Cell(World, X, Z, EyeY, bCold, Lying, bPiles, L, P); if (!bOn) L.R = 0; FColor &OL = Leaves[z0 * PileN + i], &OP = Piles[z0 * PileN + i]; if (OL != L) { OL = L; bLeaf = true; } if (OP != P) { OP = P; bPile = true; } Any += P.R > 0;
		}
		Some[z0] = Any;
	}
	Row &= PileN - 1; if (bLeaf) MCUltra_LitterRows(Leaves.GetData(), First, Rows); if (bPile) MCUltra_PileRows(Piles.GetData(), First, Rows);

	{ const FMCAtlasLayout& A = MCAtlas(); const TCHAR* Names[3] = { TEXT("block/snow"), TEXT("block/sand"), TEXT("block/red_sand") }; for (int32 i = 0; i < 3; ++i) { const int32 T = A.Find(Names[i]); State.PileTiles[i] = T >= 0 && A.Rects[T].W == 16 ? FVector4f(A.Rects[T].X, A.Rects[T].Y, 16, 16) : FVector4f(0, 0, 0, 0); } }
	if (!Look) return; if (!Grid.IsValid() || GridOf != Look)
	{
		GridOf = Look; UProceduralMeshComponent* C = NewObject<UProceduralMeshComponent>(Look, TEXT("Piles")); Plain(C); Build(C); Grid = C;
	}
	int32 All = 0; for (const int32 K : Some) All += K; if (Grid->GetMaterial(0) != Look->Pile()) Grid->SetMaterial(0, Look->Pile()); const bool bShow = bPiles && All > 0 && Look->Pile(); if (Grid->GetVisibleFlag() != bShow) Grid->SetVisibility(bShow);
	const FVector At(FMath::GridSnap(Eye.X, 6400.0), FMath::GridSnap(Eye.Y, 6400.0), FMath::GridSnap(Eye.Z, 6400.0)); if (!Grid->GetComponentLocation().Equals(At, 1.0)) Grid->SetWorldLocation(At);
}
