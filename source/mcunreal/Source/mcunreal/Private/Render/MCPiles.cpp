// MCPiles.cpp: see MCPiles.h. Two maps of 128 x 128 blocks that go round and round (a cell a block), and a grid of corners that is fine near the camera; the card puts every corner where the map says.
#include "Render/MCPiles.h"
#include "MCLit.h"
#include "MCUltra.h"
#include "MCUnreal.h"
#include "Misc/ScopeExit.h"
#include "ProceduralMeshComponent.h"
#include "Player/MCOptions.h"
#include "Render/MCAtlasLayout.h"
#include "Net/MCChunk.h"
#include "World/MCBlockRegistry.h"
#include "World/MCClimate.h"
#include "World/MCModels.h"
#include "World/MCWorldManager.h"
#include "UObject/UObjectIterator.h"

static TAutoConsoleVariable<int32> CVarPiles(TEXT("mc.ultra.piles"), 1, TEXT("ULTRA: snow, sand and leaves lie in piles on the ground; 0 = flat"));

namespace
{
	constexpr int32 PileN = 128; TArray<FColor> Leaves, Piles; FIntPoint Mid(0, 0); // Mid: the block under the camera when the map was last written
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

	// Every block of the grid has corners of its own: at the edge of a block the ground may stand higher or lower, and no face goes across. 12 steps a block near the camera, 6 and 2 farther out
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
		Ring(0, 7, 12); Ring(7, 17, 6); Ring(17, 35, 2); C->CreateMeshSection(0, P, T, Nm, Off, At, None, None, TArray<FColor>(), TArray<FProcMeshTangent>(), false); UE_LOG(LogMCUnreal, Verbose, TEXT("PILES: a grid of %d faces"), T.Num() / 3);
	}
}

float MCPiles::Lies(const FVector& At)
{
	if (Piles.Num() != PileN * PileN || CVarPiles.GetValueOnGameThread() == 0) return 0.0f; const int32 X = FMath::FloorToInt32(At.X), Z = FMath::FloorToInt32(At.Z); if (FMath::Abs(X - Mid.X) > 60 || FMath::Abs(Z - Mid.Y) > 60) return 0.0f;
	const FColor V = Piles[(Z & (PileN - 1)) * PileN + (X & (PileN - 1))]; return V.B >> 4 == 0 || V.B >> 4 > 4 || V.G != (uint8)(FMath::FloorToInt32(At.Y + 0.05) & 255) ? 0.0f : V.R / 255.0f;
}

static float PileMs = 0.0f; float MCPiles::Cost() { return PileMs; }
void MCPiles::Hide() { if (Grid.IsValid() && Grid->GetVisibleFlag()) Grid->SetVisibility(false); }
void MCPiles::Prepare() { for (TObjectIterator<AMCLitLook> It; It; ++It) if (!It->IsTemplate() && IsValid(*It)) { It->Pile(); return; } }

void MCPiles::Frame(const FVector& Eye, bool bAnew, const UMCWorldManager& World, AMCLitLook* Look, FMCLitState& State)
{
	const double T0 = FPlatformTime::Seconds(); ON_SCOPE_EXIT { PileMs = FMath::Lerp(PileMs, (float)((FPlatformTime::Seconds() - T0) * 1000.0), 0.05f); }; static int32 Row = 0; static int32 Some[PileN] = {}; if (Leaves.Num() != PileN * PileN || bAnew) { Leaves.Reset(); Leaves.SetNumZeroed(PileN * PileN); Piles.Reset(); Piles.SetNumZeroed(PileN * PileN); MCUltra_LitterRows(Leaves.GetData(), 0, PileN); MCUltra_PileRows(Piles.GetData(), 0, PileN); FMemory::Memzero(Some); }
	const FMCOption* Op = GMCOptions.Find(TEXT("ultraPiles")); const bool bOn = !Op || Op->Value > 0.0, bPiles = bOn && CVarPiles.GetValueOnGameThread() != 0; const int32 CX = FMath::FloorToInt32(Eye.X / 100.0), CZ = FMath::FloorToInt32(Eye.Y / 100.0), EyeY = FMath::FloorToInt32(Eye.Z / 100.0); Mid = FIntPoint(CX, CZ); const float Lying = FMath::RoundToFloat(MCUltra_SnowLies() * 32.0f) / 32.0f;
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
		GridOf = Look; UProceduralMeshComponent* C = NewObject<UProceduralMeshComponent>(Look, TEXT("Piles")); C->SetMobility(EComponentMobility::Movable); C->SetCollisionEnabled(ECollisionEnabled::NoCollision); C->bUseAsyncCooking = false; C->CastShadow = false; C->bAffectDynamicIndirectLighting = false; C->bAffectDistanceFieldLighting = false; C->bVisibleInRayTracing = false; C->bReceivesDecals = false; C->BoundsScale = 1000.0f; // the card moves the corners: what the engine thinks of its place says nothing
		C->SetUsingAbsoluteLocation(true); C->RegisterComponent(); Build(C); Grid = C;
	}
	int32 All = 0; for (const int32 K : Some) All += K; if (Grid->GetMaterial(0) != Look->Pile()) Grid->SetMaterial(0, Look->Pile()); const bool bShow = bPiles && All > 0 && Look->Pile(); if (Grid->GetVisibleFlag() != bShow) Grid->SetVisibility(bShow);
	const FVector At(FMath::GridSnap(Eye.X, 6400.0), FMath::GridSnap(Eye.Y, 6400.0), FMath::GridSnap(Eye.Z, 6400.0)); if (!Grid->GetComponentLocation().Equals(At, 1.0)) Grid->SetWorldLocation(At);
}
