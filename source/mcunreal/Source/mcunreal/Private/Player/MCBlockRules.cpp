#include "Player/MCBlockRules.h"
#include "Net/MCConnection.h"
#include "Player/MCPlaceState.h"
#include "World/MCBlock.h"
#include "World/MCEnvironment.h"
#include "World/MCWorldManager.h"

using namespace MCBlk;

namespace
{
constexpr int32 Edge = 30000000; // so far the world goes
FB Of(const FMCRuleWorld& W, const FIntVector& P) { return { W.At(P) }; }
bool AnyBurns(const FMCRuleWorld& W, const FIntVector& P) { for (const FIntVector& S : Step) if (Of(W, P + S).Burns()) return true; return false; }

// ---- the frame of a portal ----
bool Frame(FB B) { return B.Tag(TEXT("nether_portal_frame")); }
bool Within(FB B) { return B.Air() || B.Is(EF::Fire) || B.Is(TEXT("soul_fire")) || B.Is(TEXT("nether_portal")); }
int32 Reach(const FMCRuleWorld& W, FIntVector P, const FIntVector& Way) // how many places it is over a floor of frame to a wall of frame; 0: it is not closed
{
	for (int32 N = 0; N <= 21; ++N, P += Way) { const FB B = Of(W, P); if (!Within(B)) return Frame(B) ? N : 0; if (!Frame(Of(W, P + Step[Down]))) return 0; } return 0;
}
bool Portal(const FMCRuleWorld& W, FIntVector P, const FIntVector& Way) // an empty frame round P, 2 to 21 wide and 3 to 21 high
{
	for (int32 N = 0; N < 21 && P.Y > W.MinY && Within(Of(W, P + Step[Down])); ++N) --P.Y;
	const int32 Before = Reach(W, P, Way * -1), Wide = Before ? Reach(W, P - Way * (Before - 1), Way) : 0; if (Wide < 2) return false; const FIntVector Corner = P - Way * (Before - 1);
	int32 High = 0; while (High < 21 && Within(Of(W, Corner + Step[Up] * High))) ++High; if (High < 3) return false;
	for (int32 Y = 0; Y <= High; ++Y) for (int32 X = -1; X <= Wide; ++X)
	{
		const bool bSide = X < 0 || X == Wide, bTop = Y == High; if (bSide && bTop) continue; const FB B = Of(W, Corner + Way * X + Step[Up] * Y); if (bSide || bTop ? !Frame(B) : !Within(B) || B.Is(TEXT("nether_portal"))) return false; // the corners may be anything
	}
	return true;
}
}

// ---- the world ----

FMCRuleWorld MCBlockRules::World(const ::UMCConnection& C, const ::UMCWorldManager* WM)
{
	const FMCEnvironment& Env = FMCEnvironment::Get(); FMCRuleWorld W; W.MinY = Env.MinY(); W.Height = Env.Height(); W.SeaLevel = C.JoinGameSeaLevel; const auto Chunk = [&C](int32 X, int32 Z) { return C.Chunks.Find(((int64)(X >> 4) << 32) | (uint32)(Z >> 4)); }; W.State = [&C](int32 X, int32 Y, int32 Z) { return C.GetBlockStateAt(X, Y, Z); };
	W.Light = [WM, bSky = Env.HasSkyLight()](int32 X, int32 Y, int32 Z) -> int32 { if (!WM) return 15; const int32 Lamps = WM->GetBlockLight(X, Y, Z); return bSky ? FMath::Max(Lamps, (int32)WM->GetSkyLight(X, Y, Z)) : Lamps; }; W.Clear = [&C](const FIntVector& P) { return MCPlace_Clear(C, P); };
	W.Biome = [Chunk](int32 X, int32 Y, int32 Z) { const FMCChunk* Ch = Chunk(X, Z); return Ch ? Ch->GetBiomeId(X & 15, Y, Z & 15) : -1; }; W.Top = [Chunk, Sea = W.SeaLevel, MinY = W.MinY](int32 Kind, int32 X, int32 Z) { if (X < -Edge || Z < -Edge || X >= Edge || Z >= Edge) return Sea + 1; const FMCChunk* Ch = Chunk(X, Z); return Ch ? Ch->GetHeightmap(Kind, X & 15, Z & 15) : MinY; }; return W;
}
bool MCBlockRules::HasTag(uint32 State, const TCHAR* Tag) { return FB{ State }.Tag(Tag); }
bool MCBlockRules::Air(uint32 State) { return FB{ State }.Air(); }
bool MCBlockRules::Solid(uint32 State) { return FB{ State }.Solid(); }
bool MCBlockRules::Sturdy(uint32 State, int32 Face) { return FB{ State }.Firm(FMath::Clamp(Face, 0, 5)); }
bool MCBlockRules::FullWater(const FMCRuleWorld& W, const FIntVector& Pos) { const FB B = Of(W, Pos); return B.Is(TEXT("water")) && B.FullWater(); }

// ---- fire ----

uint32 MCBlockRules::Fire(const FMCRuleWorld& W, const FIntVector& Pos) // on the ground it simply burns; in the air it clings to what burns around it
{
	const FB Low = Of(W, Pos + Step[Down]); if (Low.Tag(TEXT("soul_fire_base_blocks"))) return FB::New(TEXT("soul_fire")).Id; FB F = FB::New(TEXT("fire")); if (!Low.Firm(Up) && !Low.Burns()) for (int32 D = Up; D < 6; ++D) F = F.With(Named[D], Of(W, Pos + Step[D]).Burns()); return F.Id;
}
bool MCBlockRules::FireFits(const FMCRuleWorld& W, const FIntVector& Pos, bool bPortalDimension)
{
	if (!Of(W, Pos).Air()) return false; const FB Low = Of(W, Pos + Step[Down]); if (W.Inside(Pos.Y) && FMath::Max(FMath::Abs(Pos.X), FMath::Abs(Pos.Z)) < Edge && (Low.Firm(Up) || Low.Tag(TEXT("soul_fire_base_blocks")) || AnyBurns(W, Pos))) return true;
	if (bPortalDimension) for (const FIntVector& S : Step) if (Frame(Of(W, Pos + S))) return Portal(W, Pos, Step[West]) || Portal(W, Pos, Step[South]); return false;
}

// ---- cushions ----

bool MCBlockRules::CushionPlaces(const FMCRuleWorld& W, const FVector& Eye, const FIntVector& Clicked, int32 Face, const FVector& Hit) // it lies at the very height that was clicked, on something, and not buried
{
	const FB At = Of(W, Clicked); double Y = Hit.Y;
	if (At.Tag(TEXT("cushion_uses_collision_shape"))) { FMCPhysWorld Alone; Alone.GetState = [&](int32 X, int32 V, int32 Z) { return FIntVector(X, V, Z) == Clicked ? At.Id : 0u; }; if (const FMCOutlineHit H = MCPhys_ClipOutline(Alone, Eye, Hit + (Hit - Eye).GetSafeNormal() * 0.001, 2); H.bHit) { Face = H.Face; Y = H.Location.Y; } } // what is seen of it is not where things lie
	if (Face != Up) return false; const FIntVector P = At.GivesWay() ? Clicked : Clicked + Step[Up]; constexpr double Thin = 0.015625, High = 0.25, E = 1e-9; const FMCPhysicsData& D = FMCPhysicsData::Get();
	const auto Each = [&](double From, double To, auto Do) { for (int32 V = FMath::FloorToInt32(From); V <= FMath::FloorToInt32(To); ++V) Do(Of(W, { P.X, V, P.Z }), FVector(P.X, V, P.Z)); }; const auto Beside = [&P](FB B, uint32 Moves) { return B.Body().Has(Moves) ? FMCPhysicsData::ShapeOffset(B.Body(), P.X, P.Z) : FVector::ZeroVector; };
	bool bRests = false, bFree = false; const FBox3d Under(FVector(P.X, Y - Thin, P.Z), FVector(P.X + 1 - E, Y, P.Z + 1 - E)); Each(Y - Thin - 0.125, Y, [&](FB B, const FVector& O) { const FMCVoxelShape& V = D.Outline(B.Id); if (V.IsEmpty()) return; const FBox3d Is = BoundsOf(V).ShiftBy(O + Beside(B, MCPHYS_OUTLINE_OFFSET)); bool bMeets = true; for (int32 A = 0; A < 3; ++A) bMeets &= Is.Min[A] < Under.Max[A] && Is.Max[A] > Under.Min[A]; bRests |= bMeets; });
	if (!bRests) return false; Each(Y + E, Y + High - E, [&bFree](FB B, const FVector&) { bFree |= !B.Body().Has(MCPHYS_SUFFOCATING); }); if (!bFree) return false;
	FBoxes Full; Each(Y - 1, Y + Thin - E, [&](FB B, const FVector& O) { BoxesOf(B.Shape(), O + Beside(B, MCPHYS_COLLISION_OFFSET), Full); }); return !Covered(FBox3d(FVector(P.X, Y, P.Z), FVector(P.X + 1, Y + Thin, P.Z + 1)), Full);
}
