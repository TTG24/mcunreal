#include "Render/MCBeam.h"
#include "Player/MCHand.h"
#include "Player/MCPhysics.h"
#include "World/MCEnvironment.h"

extern int32 GMCameraType;
double MCBeam_Width(const FIntVector& At)
{
	const bool bGlass = GMCameraType == 0 && GMCHand.bUsing && FMCItemUse::Of(GMCHand.UseItemId).Use == FMCItemUse::Spyglass; return bGlass ? 1 : FMath::Max(1.0, FVector2D::Distance(FVector2D(At.X + 0.5, At.Z + 0.5), FVector2D(GMCPlayer.Pos.X, GMCPlayer.Pos.Z)) / 96);
}
void MCBeam_Emit(FMCModelMesh& Core, FMCModelMesh& Glow, const FVector& At, double From, double Height, uint32 Color, const FMCBeamLook& Look, float Partial, TArray<FVector2D>* CoreFar, TArray<FVector2D>* GlowFar)
{
	const double Time = FMath::Modulo<int64>(FMCEnvironment::Get().GetGameTime(), 40) + Partial, Low = FMath::Frac(-Time * 0.2) - 1; const FVector Mid = At + FVector(0.5, 0, 0.5); // the picture runs upwards
	auto Pillar = [&](FMCModelMesh& M, TArray<FVector2D>* Far, double Reach, double Turn, int32 Way, uint8 Alpha, double Long) // four sides; Reach: from the middle to a corner, Way: seen from inside (-1) or outside (1), Long: how much of the picture it shows
	{
		const FColor Ink((uint8)(Color >> 16), (uint8)(Color >> 8), (uint8)Color, Alpha); for (int32 Side = 0; Side < 4; ++Side)
		{
			const int32 V = M.P.Num(); auto Corner = [&](int32 I, bool bHigh) { const double A = Turn + Way * I * UE_DOUBLE_HALF_PI; return FVector(Mid.X + FMath::Cos(A) * Reach, Mid.Z + FMath::Sin(A) * Reach, Mid.Y + From + (bHigh ? Height : 0)) * 100; };
			for (int32 K = 0; K < 4; ++K) { const bool bNext = K > 1, bHigh = K == 0 || K == 3; const double Run = bHigh ? Long : 0; M.P.Add(Corner(Side + bNext, bHigh)); M.UV.Add(FVector2D(bNext ? 0 : 1, 1 - Low - (Far ? 0 : Run))); if (Far) Far->Add(FVector2D(0, -Run)); M.N.Add(FVector::UpVector); M.C.Add(Ink); M.L.Add(FVector2D(1000, 1000)); } for (const int32 I : { 0, 1, 2, 0, 2, 3 }) M.T.Add(V + I);
		}
	};
	Pillar(Core, CoreFar, Look.Core, FMath::DegreesToRadians(45 - Time * 2.25), -1, 255, Height * Look.Stretch * 0.5 / Look.Core); Pillar(Glow, GlowFar, Look.Glow * UE_DOUBLE_SQRT_2, UE_DOUBLE_PI / 4, 1, 32, Height * Look.Stretch); // the core turns, the glow stands
}
