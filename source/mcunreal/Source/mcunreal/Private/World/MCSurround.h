// MCSurround.h: a section of the world and two blocks round it, laid out for the mesher: which blocks, what they are like, and how bright each place looks.
#pragma once

#include "World/MCChunkMesher.h"
#include "World/MCModels.h"

struct FMCSurround
{
	static constexpr int32 N = 20, All = N * N * N; static constexpr int32 To[6] = { -N * N, N * N, -N, N, -1, 1 }; // To: a step down up north south west east
	static constexpr int32 At(int32 X, int32 Y, int32 Z) { return ((Y + 2) * N + Z + 2) * N + X + 2; }                  // from -2 to 17
	uint32 State[All]; const FMCRenderState* Is[All]; int32 Seen[All]; uint8 Raw[All];                                // Seen: light as the picture uses it, lamps in bits 4 to 7, sky in bits 20 to 23, what glows by itself included; Raw: sky << 4 | lamps

	static constexpr int32 Full = 15 << 4 | 15 << 20; static int32 Pack(int32 Lamps, int32 Sky) { return Lamps << 4 | Sky << 20; }
	static int32 With(const FMCRenderState& S, uint8 Light) { return S.Flags & FMCRenderState::Emissive ? Full : Pack(FMath::Max<int32>(Light & 15, S.LightEmission), Light >> 4); }
	void Read(const FMCWorldAccess& W, int32 X0, int32 Y0, int32 Z0, bool bSky);
	bool Buried(int32 I) const { for (int32 D = 0; D < 6; ++D) if (Is[I + To[D]]->Occlusion[D ^ 1] != 1) return false; return true; } // every side is covered by a full one
};

struct FMCTints // colours of grass, leaves and water in a column
{
	FMCTints(const FMCWorldAccess& InW, int32 InX, int32 InZ, int32 InBlend) : W(InW), X0(InX), Z0(InZ), Blend(FMath::Clamp(InBlend, 0, 7)), Colors(MCBiomeColors()) {}
	enum { Grass = 2, Foliage, Dry, Water }; FColor At(int32 Kind, int32 X, int32 Y, int32 Z); // X and Z within the column
private:
	struct FTable { FColor Of[256]; }; struct FEven { int32 Biome; FColor Of[4]; }; const FMCWorldAccess& W; const int32 X0, Z0, Blend; const TSharedPtr<const FMCBiomeColors, ESPMode::ThreadSafe> Colors;
	TMap<int32, FEven> Even; int32 LastSection = MIN_int32; FEven Last; TMap<int32, TUniquePtr<FTable>> Tables;              // Even: sections with one biome as far as one looks; Tables: every other layer, worked out once
	FColor Of(int32 Kind, int32 Biome, int32 X, int32 Z) const; bool Varies(int32 Kind, int32 Biome) const { return Kind == Grass && Colors && Colors->Modifier.IsValidIndex(Biome) && Colors->Modifier[Biome]; } FEven Look(int32 Section) const; void Fill(FTable& T, int32 Kind, int32 Y);
};

struct FMCFluids // the surface of water and lava (MCFluidMesh.cpp)
{
	FMCFluids(FMCChunkMeshData& InOut, bool bInNether); void Add(const FMCSurround& S, int32 I, const FVector3f& Origin, FColor Tint);
private:
	struct FRect { bool bIs = false; uint16 Tile = 0; float U0 = 0, V0 = 0, U1 = 0, V1 = 0; }; FRect Still[2], Flow[2], Overlay; TArray<TPair<FRect, FRect>> Others; FMCChunkMeshData& Out; const bool bNether;
};
inline float MCFace_Shade(int32 Way, bool bNether) { static constexpr float S[6] = { 0.5f, 1, 0.8f, 0.8f, 0.6f, 0.6f }; return bNether && Way < 2 ? 0.9f : S[Way]; } // sides are darker than tops
