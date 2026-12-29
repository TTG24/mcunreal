#include "World/MCClimate.h"
#include "Net/MCConnection.h"
#include "Sound/MCSoundLoops.h"
#include "Util/MCDice.h"
#include "World/MCEnvironment.h"
#include "World/MCWorldManager.h"

namespace
{
struct FHills // simplex noise in two dimensions: smooth hills between -1 and 1
{
	uint8 Order[256]; explicit FHills(FMCDice& Dice) { for (int32 I = 0; I < 3; ++I) Dice.Fine(); for (int32 I = 0; I < 256; ++I) Order[I] = (uint8)I; for (int32 I = 0; I < 256; ++I) Swap(Order[I], Order[I + Dice.Below(256 - I)]); }
	int32 Mix(int64 V) const { return Order[V & 255]; }
	float operator()(double X, double Z) const
	{
		static const int8 Slopes[12][2] = { { 1, 1 }, { -1, 1 }, { 1, -1 }, { -1, -1 }, { 1, 0 }, { -1, 0 }, { 1, 0 }, { -1, 0 }, { 0, 1 }, { 0, -1 }, { 0, 1 }, { 0, -1 } }; static const double Lean = (FMath::Sqrt(3.0) - 1) / 2, Back = (3 - FMath::Sqrt(3.0)) / 6; // triangles that become squares when they lean
		const int64 I = FMath::FloorToInt64(X + (X + Z) * Lean), J = FMath::FloorToInt64(Z + (X + Z) * Lean); const double Dx = X - (I - (I + J) * Back), Dz = Z - (J - (I + J) * Back); const int32 East = Dx > Dz; double Sum = 0;
		for (int32 K = 0; K < 3; ++K) { const int32 Di = K == 2 ? 1 : K * East, Dj = K == 2 ? 1 : K * (1 - East); const double Px = Dx - Di + K * Back, Pz = Dz - Dj + K * Back, Near = 0.5 - Px * Px - Pz * Pz; if (Near <= 0) continue; const int8* S = Slopes[Mix(I + Di + Mix(J + Dj)) % 12]; Sum += FMath::Pow(Near, 4) * (S[0] * Px + S[1] * Pz); } return (float)(70 * Sum);
	}
};
struct FClimate
{
	FMCDice A{ 1234 }, B{ 3456 }, C{ 2345 }; FHills Warmth{ A }, Fine{ B }, Middle{ B }, Coarse{ B }, Patches{ C };
	bool Thaws(int32 X, int32 Z) const { float Sheet = 0; const double Px = X * 0.05, Pz = Z * 0.05; Sheet += Fine(Px, Pz) * 0.14285715f; Sheet += Middle(Px * 0.5, Pz * 0.5) * 0.2857143f; Sheet += Coarse(Px * 0.25, Pz * 0.25) * 0.5714286f; return (double)(Sheet * 7) + Patches(X * 0.2, Z * 0.2) < 0.3 && Patches(X * 0.09, Z * 0.09) < 0.8; } // holes in the ice of frozen seas
};
const FClimate& Climate() { static const FClimate All; return All; }
struct FHere { const UMCConnection* C = MCSound_Connection(); const UMCWorldManager* Map = C && C->GetWorld() ? C->GetWorld()->GetSubsystem<UMCWorldManager>() : nullptr; const FString* Biome(int32 X, int32 Y, int32 Z) const { const auto* All = Map ? C->Registries.Find(TEXT("minecraft:worldgen/biome")) : nullptr; const int32 I = All ? Map->GetBiomeId(X, Y, Z) : -1; return All && All->IsValidIndex(I) ? &(*All)[I].Key : nullptr; } };
}
namespace MCClimate
{
int32 SeaLevel() { const UMCConnection* C = MCSound_Connection(); return C && C->JoinGameSeaLevel ? C->JoinGameSeaLevel : 63; }
EMCFalls At(int32 X, int32 Y, int32 Z)
{
	const FString* Name = FHere().Biome(X, Y, Z); if (!Name) return EMCFalls::Unknown; const FMCBiomeInfo& Biome = FMCEnvironment::Get().Biome(*Name); if (!Biome.bPrecipitation) return EMCFalls::Nothing;
	float Warm = Biome.bFrozenModifier && Climate().Thaws(X, Z) ? 0.2f : Biome.Temperature; const int32 Above = Y - SeaLevel() - 17; if (Above > 0) Warm -= (Climate().Warmth(X / 8.0f, Z / 8.0f) * 8 + Above) * 0.05f / 40; return Warm >= 0.15f ? EMCFalls::Rain : EMCFalls::Snow; // colder with every block upwards
}
EMCFalls OnGround(int32 X, int32 Z) { const FHere H; return H.Map && FMCEnvironment::Get().HasSkyLight() ? At(X, H.Map->GetMotionHeight(X, Z), Z) : EMCFalls::Unknown; }
bool RainsOn(int32 X, int32 Y, int32 Z) { const FHere H; const FMCEnvironment& Env = FMCEnvironment::Get(); return H.Map && Env.HasSkyLight() && Env.RainLevel() > 0.2f && H.Map->GetSkyLight(X, Y, Z) >= 15 && H.Map->GetMotionHeight(X, Z) <= Y && At(X, Y, Z) == EMCFalls::Rain; }
FColor Land(int32 X, int32 Z)
{
	const FHere H; const FString* Name = H.Map && FMCEnvironment::Get().HasSkyLight() ? H.Biome(X, H.Map->GetMotionHeight(X, Z), Z) : nullptr; if (!Name) return FColor(0, 0, 0, 0); const EMCFalls F = OnGround(X, Z); auto Full = [](bool b) { return (uint8)(b ? 255 : 0); }; return FColor(Full(F == EMCFalls::Rain), Full(F == EMCFalls::Snow), Full(Name->Contains(TEXT("ocean"))), Full(Name->Contains(TEXT("swamp"))));
}
}
