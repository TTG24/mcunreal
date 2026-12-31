// Grass, leaves and water have the colours of their biome: from its warmth and rain by three pictures, or as it says itself.
#include "HAL/CriticalSection.h"
#include "MCUnreal.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/ScopeLock.h"
#include "Net/MCPackAtlas.h"
#include "Util/MCDice.h"
#include "World/MCEnvironment.h"
#include "World/MCModels.h"

namespace
{
FCriticalSection Guard; TSharedPtr<const FMCBiomeColors> Now; TArray<FString> Biomes; // Biomes: in the order of the server, for other packs
FColor Ink(int32 C) { return FColor(C >> 16 & 255, C >> 8 & 255, C & 255); }
struct FPatches // a field of soft hills and hollows, always the same one: swamps have two greens in patches
{
	uint8 Mixed[256]; FPatches() { FMCDice D(2345); for (int32 I = 0; I < 3; ++I) D.Fine(); for (int32 I = 0; I < 256; ++I) Mixed[I] = (uint8)I; for (int32 I = 0; I < 256; ++I) Swap(Mixed[I], Mixed[I + D.Below(256 - I)]); }
	double Pull(int32 Kx, int32 Ky, double X, double Y) const // of one corner of the triangle a place lies in: along one of twelve ways, less with the distance
	{
		static const int8 Ways[12][2] = { { 1, 1 }, { -1, 1 }, { 1, -1 }, { -1, -1 }, { 1, 0 }, { -1, 0 }, { 1, 0 }, { -1, 0 }, { 0, 1 }, { 0, -1 }, { 0, 1 }, { 0, -1 } }; const double Near = 0.5 - X * X - Y * Y; if (Near <= 0) return 0; const int8* W = Ways[Mixed[(Kx + Mixed[Ky & 255]) & 255] % 12]; return FMath::Square(Near * Near) * (W[0] * X + W[1] * Y);
	}
	double At(double X, double Y) const { const double Root = FMath::Sqrt(3.0), Slant = (X + Y) * (Root - 1) / 2, Back = (3 - Root) / 6; const int32 Kx = FMath::FloorToInt32(X + Slant), Ky = FMath::FloorToInt32(Y + Slant); const double Dx = X - Kx + (Kx + Ky) * Back, Dy = Y - Ky + (Kx + Ky) * Back; const int32 R = Dx > Dy; return 70 * (Pull(Kx, Ky, Dx, Dy) + Pull(Kx + R, Ky + 1 - R, Dx - R + Back, Dy - 1 + R + Back) + Pull(Kx + 1, Ky + 1, Dx - 1 + 2 * Back, Dy - 1 + 2 * Back)); }
};
}
TSharedPtr<const FMCBiomeColors, ESPMode::ThreadSafe> MCBiomeColors() { FScopeLock L(&Guard); return Now; }
void MCBiomeColors_Again() { if (Biomes.Num()) MCBiomeColors_Build(TArray<FString>(Biomes)); }
void MCBiomeColors_Build(const TArray<FString>& Order)
{
	Biomes = Order; constexpr int32 Side = 256; TArray<uint8> Maps; if (!FFileHelper::LoadFileToArray(Maps, *(FPaths::ProjectContentDir() / TEXT("MCUnreal/Data/mccolormaps.bin"))) || Maps.Num() != 9 * Side * Side) { UE_LOG(LogMCUnreal, Error, TEXT("BIOMES: cannot use mccolormaps.bin")); return; } MCPackRes_ColorMaps(Maps); const TSharedRef<FMCBiomeColors> New = MakeShared<FMCBiomeColors>();
	for (const FString& Name : Order)
	{
		const FMCBiomeInfo& B = FMCEnvironment::Get().Biome(Name); const double Warm = FMath::Clamp(B.Temperature, 0.0f, 1.0f), Wet = FMath::Clamp(B.Downfall, 0.0f, 1.0f) * Warm; const int32 At = (int32)((1 - Wet) * (Side - 1)) * Side + (int32)((1 - Warm) * (Side - 1)); const auto Pick = [&](int32 Own, int32 Map) { const uint8* C = &Maps[(Map * Side * Side + At) * 3]; return Own >= 0 ? Ink(Own) : FColor(C[0], C[1], C[2]); };
		New->Grass.Add(Pick(B.GrassOverride, 0)); New->Foliage.Add(Pick(B.FoliageOverride, 1)); New->Dry.Add(Pick(B.DryFoliageOverride, 2)); New->Water.Add(Ink(B.WaterColor)); New->Modifier.Add(B.GrassModifier);
	}
	{ FScopeLock L(&Guard); Now = New; } UE_LOG(LogMCUnreal, Log, TEXT("BIOMES: colours for %d biomes"), Order.Num());
}
FColor MCBiome_GrassAt(const FMCBiomeColors& C, int32 Biome, int32 X, int32 Z)
{
	enum : uint8 { Dark = 1, Swamp = 2 }; const FColor G = C.Grass[Biome]; const uint8 How = C.Modifier[Biome]; if (How == Dark) return FColor((G.R + 0x28) / 2, (G.G + 0x34) / 2, (G.B + 0x0A) / 2); if (How != Swamp) return G; static const FPatches P; return P.At(X * 0.0225, Z * 0.0225) < -0.1 ? FColor(0x4C, 0x76, 0x3C) : FColor(0x6A, 0x70, 0x39);
}
