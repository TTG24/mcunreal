// MCTracks.cpp: see MCTracks.h. A map of 64 x 64 blocks that goes round and round, 32 pixels a block (MCUltra.ush MCTrackBoth), in pieces of two by two blocks.
#include "Render/MCTracks.h"
#include "MCUltra.h"
#include "MCUnreal.h"
#include "Entity/MCBabyDims.h"
#include "Entity/MCEntityStore.h"
#include "Net/MCConnection.h"
#include "Player/MCOptions.h"
#include "Player/MCOwnBody.h"
#include "Player/MCPhysics.h"
#include "Render/MCPiles.h"
#include "Sound/MCSoundLoops.h"
#include "World/MCEnvironment.h"

namespace MCTracks
{
namespace // inside the named one: the build puts many files together
{
constexpr int32 TrN = 2048, TrPer = 32, TrTile = 64, TrTiles = TrN / TrTile; TArray<FColor> TrMap;
struct FTrTile { FIntPoint Of = FIntPoint(MAX_int32, 0); double Last = 0; bool bAny = false, bNew = false; }; FTrTile TrOf[TrTiles * TrTiles]; double TrNow = 0;
FTrTile& TrPiece(int32 X, int32 Z) // that of a pixel of the world; what was left there of another place goes
{
	const int32 Tx = X >> 6, Tz = Z >> 6, I = (Tz & (TrTiles - 1)) * TrTiles + (Tx & (TrTiles - 1)); FTrTile& T = TrOf[I]; if (T.Of != FIntPoint(Tx, Tz)) { if (T.bAny) for (int32 z = 0; z < TrTile; ++z) FMemory::Memzero(&TrMap[((Tz & (TrTiles - 1)) * TrTile + z) * TrN + (Tx & (TrTiles - 1)) * TrTile], TrTile * 4); T.Of = FIntPoint(Tx, Tz); T.bAny = false; T.Last = TrNow; T.bNew = true; } return T;
}
struct FStamp { FVector2D At, Way; double Hx, Hz, Round, Depth, Bevel, RimWide, RimHigh; }; // half width, half length, radius of the corners; how deep 0..1, width of the slope into it; what it pushes up round itself, in blocks
void Stamp(const FStamp& S, double Y)
{
	const double Out = FMath::Sqrt(S.Hx * S.Hx + S.Hz * S.Hz) + S.RimWide; const int32 X0 = FMath::FloorToInt32((S.At.X - Out) * TrPer), X1 = FMath::FloorToInt32((S.At.X + Out) * TrPer), Z0 = FMath::FloorToInt32((S.At.Y - Out) * TrPer), Z1 = FMath::FloorToInt32((S.At.Y + Out) * TrPer); const uint8 High = (uint8)(FMath::FloorToInt32(Y + 0.05) & 255);
	for (int32 z = Z0; z <= Z1; ++z) for (int32 x = X0; x <= X1; ++x)
	{
		const FVector2D D((x + 0.5) / TrPer - S.At.X, (z + 0.5) / TrPer - S.At.Y); const double F = D.X * S.Way.X + D.Y * S.Way.Y, A = D.X * -S.Way.Y + D.Y * S.Way.X, Qx = FMath::Abs(A) - S.Hx + S.Round, Qz = FMath::Abs(F) - S.Hz + S.Round, E = FMath::Sqrt(FMath::Square(FMath::Max(Qx, 0.0)) + FMath::Square(FMath::Max(Qz, 0.0))) + FMath::Min(FMath::Max(Qx, Qz), 0.0) - S.Round; if (E >= S.RimWide) continue;
		FTrTile& T = TrPiece(x, z); T.bAny = T.bNew = true; FColor& M = TrMap[(z & (TrN - 1)) * TrN + (x & (TrN - 1))]; if (M.G != High) M = FColor(0, High, 0, 0); const uint32 H = (uint32)x * 73856093u ^ (uint32)z * 19349663u; const double Rough = ((H ^ H >> 13) * 1274126177u >> 24) / 255.0;
		if (E <= 0) { const double In = FMath::SmoothStep(0.0, S.Bevel, -E); M.R = (uint8)FMath::Max<double>(M.R, 255.0 * S.Depth * In); M.B = (uint8)(M.B * (1.0 - In)); }
		else { const double U = E / S.RimWide, Hill = (U < 0.28 ? FMath::SmoothStep(-0.1, 0.28, U) : 1.0 - FMath::SmoothStep(0.28, 1.0, U)) * (0.72 + 0.28 * F / FMath::Max(D.Size(), 1e-3)) * (0.80 + 0.35 * Rough); M.B = (uint8)FMath::Max<double>(M.B, FMath::Min(255.0, Hill * S.RimHigh * 4.0 * 255.0)); M.R = (uint8)(M.R * (1.0 - 0.45 * FMath::Min(1.0, Hill))); } // what comes down beside it falls into the old prints
	}
}
FVector2D Ahead(float Yaw) { const double A = FMath::DegreesToRadians((double)Yaw); return FVector2D(-FMath::Sin(A), FMath::Cos(A)); }
int32 LegsOf(const FString& Type) // how many it walks on; 0: it slides, hops or flies
{
	static TMap<FString, int32> Known; if (const int32* K = Known.Find(Type)) return *K; FString T = Type; T.RemoveFromStart(TEXT("minecraft:")); const auto Has = [&T](std::initializer_list<const TCHAR*> L) { for (const TCHAR* X : L) if (T.Contains(X)) return true; return false; };
	const int32 N = Has({ TEXT("slime"), TEXT("magma"), TEXT("cube"), TEXT("snow_golem"), TEXT("armor_stand"), TEXT("shulker"), TEXT("squid"), TEXT("fish"), TEXT("cod"), TEXT("salmon"), TEXT("ghast"), TEXT("silverfish"), TEXT("endermite"), TEXT("guardian"), TEXT("blaze"), TEXT("wither_boss"), TEXT("dolphin"), TEXT("tadpole") }) || T == TEXT("wither") ? 0
		: Has({ TEXT("zombie"), TEXT("skeleton"), TEXT("husk"), TEXT("drowned"), TEXT("stray"), TEXT("bogged"), TEXT("parched"), TEXT("villager"), TEXT("pillager"), TEXT("vindicator"), TEXT("evoker"), TEXT("illusioner"), TEXT("witch"), TEXT("piglin"), TEXT("enderman"), TEXT("golem"), TEXT("chicken"), TEXT("player"), TEXT("mannequin"), TEXT("trader"), TEXT("warden"), TEXT("creaking"), TEXT("giant"), TEXT("parrot"), TEXT("strider") }) && !Has({ TEXT("_horse") }) ? 2 : 4; return Known.Add(Type, N);
}
struct FWalks { double Seen = 0; int64 Step = 0; FVector Was = FVector::ZeroVector, Dug = FVector::ZeroVector; bool bStood = false, bGround = false, bFirst = true; }; TMap<int32, FWalks> TrWalks;

// One creature in one picture. Legs: how far the swing of its legs has come (walkAnimationPos), Pace: how hard they swing. Gives true if a foot has just come down
bool Walk(int32 Id, const FVector& At, double Wide, int32 Legs, double Swing, double Pace, float Yaw, bool bGround)
{
	FWalks& K = TrWalks.FindOrAdd(Id); const bool bCame = bGround && !K.bGround && !K.bFirst; const int64 Step = FMath::FloorToInt64((Swing * 0.6662 - HALF_PI) / PI); const bool bFar = K.bFirst || FVector::DistSquared(K.Was, At) > 16; if (bFar) { K.Dug = At; K.Step = Step; K.bFirst = false; } const FVector Was = K.Was; K.Was = At; K.Seen = TrNow; K.bGround = bGround;
	if (!bGround) { K.Step = Step; K.bStood = false; return false; } MCPiles::FGround G; MCPiles::Ground(At.X, At.Z, At.Y, G); const bool bLeaves = G.Sort == 4, bSand = G.Sort == 2 || G.Sort == 3; const double Free = G.Sort ? FMath::Max((double)G.Free, 0.05) : 0.1; const FVector2D Way = Ahead(Yaw), Right(-Way.Y, Way.X), C(At.X, At.Z);
	const auto Foot = [&](double Side, double Front, double Half, double Hard) { FStamp S; S.At = C + Right * Side + Way * Front; S.Way = Way; S.Hx = Half * (bLeaves ? 1.5 : 1.0); S.Hz = Half * (bLeaves ? 1.7 : 1.08); S.Round = Half * (bLeaves ? 1.4 : bSand ? 0.55 : 0.22); S.Depth = FMath::Min(1.0, 0.34 / Free); S.Bevel = FMath::Min(Half * 0.9, bLeaves ? 0.10 : bSand ? 0.075 : 0.050); S.RimWide = Half * (bSand ? 1.25 : bLeaves ? 1.9 : 0.95); S.RimHigh = FMath::Min(0.16, (bLeaves ? 0.045 : bSand ? 0.030 : 0.024) + 0.16 * FMath::Max(0.0, Free - 0.08)) * FMath::Min(1.5, Half / 0.12) * Hard; Stamp(S, At.Y); };
	const auto Side = [&](int32 Which, double Hard) // 0: the right leg of two; of four the right one in front and the left one behind, as they swing
	{
		const double Sg = Which ? -1 : 1; if (Legs == 2) { Foot(Sg * FMath::Min(Wide * 0.19, 0.30), 0, FMath::Clamp(Wide * 0.20, 0.05, 0.20), Hard); return; } const double Half = FMath::Clamp(Wide * 0.13, 0.05, 0.24); Foot(-Sg * Wide * 0.24, Wide * 0.40, Half, Hard); Foot(Sg * Wide * 0.24, -Wide * 0.40, Half, Hard);
	};
	bool bDown = false; if (Legs && !bFar)
	{
		if (Pace > 0.04) { if (Step != K.Step) { Side(Step & 1 ? 0 : 1, 1.0); bDown = true; } K.bStood = false; } // the legs cross: the one that moves backwards stands on the ground, right below the body
		if (bCame) { Side(0, 1.7); Side(1, 1.7); } else if (Pace <= 0.04 && !K.bStood) { Side(0, 1.0); Side(1, 1.0); K.bStood = true; }
	}
	K.Step = Step; const FVector2D Went(At.X - K.Dug.X, At.Z - K.Dug.Z); if (const double L = Went.Size(); L > 0.06 && !bFar)
	{ // in a high pile the legs push its upper part aside. What has no legs leaves its belly's trail
		K.Dug = At; const double Over = Free - (bLeaves ? 0.08 : 0.17); if (Over > 0.01 || !Legs) { FStamp S; S.At = C + Went / L * (Wide * 0.15); S.Way = Went / L; S.Hx = S.Hz = S.Round = FMath::Clamp(Wide * (Legs ? 0.36 : 0.45), 0.08, 0.9); S.Depth = Legs ? FMath::Min(0.85, Over / Free) : 0.8; S.Bevel = S.Hx * 0.8; S.RimWide = S.Hx * 1.1; S.RimHigh = FMath::Clamp((Legs ? Over : 0.05) * 0.8, 0.0, 0.2); Stamp(S, At.Y); }
	}
	return bDown;
}
}
}

FVector2f MCTracks::At(double X, double Z, int32 Level)
{
	if (TrMap.Num() != TrN * TrN) return FVector2f(0, 0); const double Qx = X * TrPer - 0.5, Qz = Z * TrPer - 0.5; const int32 X0 = FMath::FloorToInt32(Qx), Z0 = FMath::FloorToInt32(Qz); const float Fx = (float)(Qx - X0), Fz = (float)(Qz - Z0); FVector2f S(0, 0);
	for (int32 i = 0; i < 4; ++i) { const int32 x = X0 + (i & 1), z = Z0 + (i >> 1); const FTrTile& T = TrOf[((z >> 6) & (TrTiles - 1)) * TrTiles + ((x >> 6) & (TrTiles - 1))]; if (!T.bAny || T.Of != FIntPoint(x >> 6, z >> 6)) continue; const FColor& M = TrMap[(z & (TrN - 1)) * TrN + (x & (TrN - 1))]; if (M.G == (uint8)(Level & 255)) S += FVector2f(M.R / 255.0f, M.B / 1020.0f) * ((i & 1 ? Fx : 1 - Fx) * (i >> 1 ? Fz : 1 - Fz)); } return S;
}

void MCTracks::Frame(const FVector& Eye, bool bAnew)
{
	static double Was = 0; TrNow = FPlatformTime::Seconds(); const double Dt = FMath::Min(TrNow - Was, 0.1); Was = TrNow; const bool bOn = GMCOptions.Get(TEXT("ultraTracks")) > 0.0; GMCPlayer.bLegsSound = false;
	if (bAnew || !bOn) { if (TrMap.Num()) { FMemory::Memzero(TrMap.GetData(), TrMap.Num() * 4); for (int32 i = 0; i < TrTiles * TrTiles; ++i) if (TrOf[i].bAny || TrOf[i].bNew) { MCUltra_TrackTile(TrMap.GetData(), i % TrTiles, i / TrTiles); TrOf[i] = FTrTile(); } } TrWalks.Reset(); } if (!bOn) { TrMap.Empty(); return; }
	if (TrMap.Num() != TrN * TrN) TrMap.SetNumZeroed(TrN * TrN); const FVector Me(Eye.X / 100.0, Eye.Z / 100.0, Eye.Y / 100.0); const float Pt = FMCEnvironment::Get().PartialTick;
	{
		const FMCPlayerPhysics& P = GMCPlayer; const FVector At = FMath::Lerp(P.PrevPos, P.Pos, (double)Pt); float Swing = 0, Pace = 0, Yaw = P.YRot; MCOwnBody_Legs(Pt, Swing, Pace, Yaw); const bool bGround = P.bOnGround && !P.bFlying && !P.bSpectator && !P.bPassenger && !P.bInWater && !P.bSwimming; const bool bDown = Walk(-1, FVector(At.X, bGround ? P.Pos.Y : At.Y, At.Z), 0.6 * P.AttrScale, 2, Swing, Pace, Yaw, bGround);
		MCPiles::FGround G; if (bGround && MCPiles::Ground(At.X, At.Z, P.Pos.Y, G) && G.Sort && G.Free > 0.02f) { GMCPlayer.bLegsSound = true; GMCPlayer.bTrod |= bDown; if (bDown) UE_LOG(LogMCUnreal, Verbose, TEXT("STEP print %.3f at %.2f %.2f"), TrNow, At.X, At.Z); } // where every step leaves its print it is heard with it
	}
	if (const UMCConnection* C = MCSound_Connection())
	{
		static double Next = 0; const bool bThings = TrNow > Next; if (bThings) Next = TrNow + 0.5; for (const auto& KV : C->EntityStore.Entities)
		{
			const FMCEntityRecord& E = KV.Value; const FVector At = E.GetRenderPos(); if (FMath::Abs(At.X - Me.X) > 28 || FMath::Abs(At.Z - Me.Z) > 28 || FMath::Abs(At.Y - Me.Y) > 24) continue; const double Wide = MCEntity_Box(E).X;
			if (E.IsLiving()) { if (!E.Vehicle) Walk(KV.Key, At, Wide, LegsOf(E.TypeName), E.WalkPos - E.WalkSpeed * (1 - Pt), E.WalkSpeed, E.bBodyYaw ? E.BodyYaw : E.GetRenderYaw(), E.bOnGround); continue; }
			MCPiles::FGround G; if (bThings && E.bOnGround && MCPiles::Ground(At.X, At.Z, At.Y, G) && G.Sort) { const double R = FMath::Clamp(Wide * 1.1, 0.22, 0.9); Stamp({ FVector2D(At.X, At.Z), FVector2D(1, 0), R, R, R, 1.0, R * 0.6, 0.12, 0.02 }, At.Y); } // what was dropped must be seen: it lies in a hollow
		}
	}
	if (TrWalks.Num() > 64) for (auto It = TrWalks.CreateIterator(); It; ++It) if (TrNow - It->Value.Seen > 5.0) It.RemoveCurrent();
	{ // it fills up again, in rain and snowfall faster. A few pieces a picture
		const FMCEnvironment& E = FMCEnvironment::Get(); static double Rate = 2.2; Rate = E.RainLevel(E.PartialTick) > 0.2f ? 14.0 : 2.2; static int32 Turn = 0; int32 Did = 0; for (int32 k = 0; k < TrTiles * TrTiles && Did < 6; ++k)
		{
			Turn = (Turn + 1) & (TrTiles * TrTiles - 1); FTrTile& T = TrOf[Turn]; if (!T.bAny) continue; const bool bGone = FMath::Abs(T.Of.X * 2 + 1 - Me.X) > 31.5 || FMath::Abs(T.Of.Y * 2 + 1 - Me.Z) > 31.5; const int32 Take = bGone ? 255 : (int32)((TrNow - T.Last) * Rate); if (Take < 2) continue; T.Last = TrNow; ++Did; bool bAny = false;
			for (int32 z = 0; z < TrTile; ++z) { FColor* M = &TrMap[((Turn / TrTiles) * TrTile + z) * TrN + (Turn % TrTiles) * TrTile]; for (int32 x = 0; x < TrTile; ++x, ++M) if (M->R | M->B) { M->R = (uint8)FMath::Max(0, M->R - Take); M->B = (uint8)FMath::Max(0, M->B - Take); bAny |= (M->R | M->B) != 0; } } T.bAny = bAny; T.bNew = true;
		}
	}
	for (int32 i = 0; i < TrTiles * TrTiles; ++i) if (TrOf[i].bNew) { TrOf[i].bNew = false; MCUltra_TrackTile(TrMap.GetData(), i % TrTiles, i / TrTiles); }
}
