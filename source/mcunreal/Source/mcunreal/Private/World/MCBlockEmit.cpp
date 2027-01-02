#include "World/MCBlockEmit.h"
#include "Entity/MCGpuModels.h"
#include "MCUnreal.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Net/MCPackAtlas.h"
#include "Net/MCServerPacks.h"
#include "Render/MCLook.h"
#include "World/MCEnvironment.h"
#include "World/MCModels.h"

namespace
{
FColor Grass() // of a mild place
{
	static int32 Of = -1; static FColor C; if (Of == MCPacks_Version()) return C; Of = MCPacks_Version(); constexpr int32 Mild = (127 << 8 | 127) * 3; TArray<uint8> Maps; if (!FFileHelper::LoadFileToArray(Maps, *(FPaths::ProjectContentDir() / TEXT("MCUnreal/Data/mccolormaps.bin"))) || Maps.Num() < 3 * 65536) { UE_LOG(LogMCUnreal, Error, TEXT("BLOCK EMIT: mccolormaps.bin is missing")); return C = FColor::Magenta; }
	MCPackRes_ColorMaps(Maps); return C = FColor(Maps[Mild], Maps[Mild + 1], Maps[Mild + 2]);
}
template <class T> FColor TintOf(const T& Of) { enum { None, Fixed, OfGrass, OfLeaves, OfDryLeaves, OfWater, OfStem }; switch (Of.Kind) { case Fixed: return FColor(Of.R, Of.G, Of.B); case OfGrass: case OfStem: return Grass(); case OfLeaves: return FColor(72, 181, 24); case OfDryLeaves: return FColor(92, 60, 50); default: return FColor::White; } }
}

void MCBlock_Emit(uint32 State, const FMCPose& Pose, const FVector2D& Light, FMCItemMeshes& Out, uint8 Overlay, bool bWorldShade)
{
	const FMCModelStore& Store = FMCModelStore::Get(); const FMCRenderState S = Store.State(State); const FMCStateModel* Model = Store.Model(State); if (!Model) return; TArray<const FMCModelPart*, TInlineAllocator<8>> Parts; Store.Collect(*Model, S, 0, 0, 0, Parts); const double Own = S.Flags & FMCRenderState::Emissive ? 240 : S.LightEmission * 16;
	static const double Sides[2][6] = { { 0.5, 1, 0.8, 0.8, 0.6, 0.6 }, { 0.9, 0.9, 0.8, 0.8, 0.6, 0.6 } }; const double* Shades = bWorldShade && !MCLook_On() ? Sides[FMCEnvironment::Get().NetherShade()] : nullptr; for (const FMCModelPart* Part : Parts) for (const FMCBakedQuad& Q : Part->Quads)
	{
		const int32 Side = FMath::Min<int32>(Q.Dir, 5), Axis = Side < 2 ? 1 : Side < 4 ? 2 : 0; FVector To = FVector::ZeroVector; To[Axis] = Side & 1 ? 1 : -1; const FVector N = Pose.Normal(To.X, To.Y, To.Z); auto Lit = [&N](int32 I) { return FMath::Max(0.0, GMCModelLight[I] | N); }; const double Shade = Shades ? Shades[Side] : FMath::Min(1.0, (Lit(0) + Lit(1)) * 0.6 + 0.4);
		FColor C = Q.Tint == 0 || Q.Tint == 1 ? TintOf(S.Tint[Q.Tint]) : FColor::White; for (uint8* V : { &C.R, &C.G, &C.B }) *V = (uint8)(*V * Shade + 0.5); C.A = Overlay; const double Glow = Q.Emission * 16.0; const FVector2D L(FMath::Max3(Light.X, Own, Glow), FMath::Max(Light.Y, Glow));
		FMCModelMesh& M = Out.FindOrAdd(Q.Layer == 2 ? TEXT("mcblocks|t") : TEXT("mcblocks")); MCGpuModels::FellFace(M, TEXT("block"), Pose, N); const int32 B = M.P.Num(); for (int32 I = 0; I < 4; ++I) { const FVector P = Pose.Point(Q.Pos[I * 3], Q.Pos[I * 3 + 1], Q.Pos[I * 3 + 2]); M.P.Add(FVector(P.X, P.Z, P.Y) * 100); M.N.Add(FVector(N.X, N.Z, N.Y)); M.UV.Add(FVector2D(Q.AU[I], 1 - Q.AV[I])); M.C.Add(C); M.L.Add(L); } M.T.Append({ B, B + 1, B + 2, B, B + 2, B + 3 });
	}
}
