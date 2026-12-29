#include "World/MCBlockEmit.h"
#include "MCUnreal.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "World/MCModels.h"
#include "World/MCEnvironment.h"
#include "Render/MCLook.h"
#include "Net/MCPackAtlas.h" // MCPackRes_ColorMaps

namespace
{
	// GrassColor.getDefaultColor() (GrassColor.java:14-16) = get(0.5, 1.0): pixel index (127 << 8) | 127 of the grass colour map
	// (ColorMapColorUtil.java:5-9), the first 65536 RGB pixels of mccolormaps.bin (build_colormaps.py).
	FColor MCBlock_GrassDefault()
	{
		static int32 Of = -1; static FColor C; if (Of == MCPacks_Version()) return C; Of = MCPacks_Version();
		C = []
		{
			TArray<uint8> Maps;
			if (FFileHelper::LoadFileToArray(Maps, *(FPaths::ProjectContentDir() / TEXT("MCUnreal/Data/mccolormaps.bin"))) && Maps.Num() >= 3 * 65536)
			{
				MCPackRes_ColorMaps(Maps);
				const uint8* P = &Maps[((127 << 8) | 127) * 3];
				return FColor(P[0], P[1], P[2], 255);
			}
			UE_LOG(LogMCUnreal, Error, TEXT("BLOCK EMIT: mccolormaps.bin missing, grass tint falls back to Java's -65281"));
			return FColor(255, 0, 255, 255); // -65281 = 0xFFFF00FF, GrassColor.java:11 defaultMapColor
		}();
		return C;
	}

	// DumpModels.java:94-108 maps BlockColors sources to these kinds; without a world BlockTintSource.color(state) gives:
	FColor MCBlock_Tint(uint8 Kind, uint8 R, uint8 G, uint8 B)
	{
		switch (Kind)
		{
		case 1: return FColor(R, G, B, 255); // constant, the baked colour (BlockTintSources.java:17-19)
		case 2: case 6: return MCBlock_GrassDefault(); // grass() (:58), doubleTallGrass() (:39), grassBlock() (:72)
		case 3: return FColor(72, 181, 24, 255); // foliage() = -12012264 = 0xFF48B518 (BlockTintSources.java:105)
		case 4: return FColor(92, 60, 50, 255); // dryFoliage() = -10732494 = 0xFF5C3C32 (BlockTintSources.java:119)
		default: return FColor(255, 255, 255, 255); // kind 0 has no source (BlockColors.java:17), kind 5 water() = -1 (BlockTintSources.java:133)
		}
	}
}

void MCBlock_Emit(uint32 State, const FMCPose& Pose, const FVector2D& Light, FMCItemMeshes& Out, uint8 Overlay, bool bWorldShade)
{
	static const double Shade[2][6] = { { 0.5, 1.0, 0.8, 0.8, 0.6, 0.6 }, { 0.9, 0.9, 0.8, 0.8, 0.6, 0.6 } }; // CardinalLighting DEFAULT and NETHER: down, up, north, south, west, east
	bWorldShade &= !MCLook_On(); // the realistic look lights both alike by itself

	const FMCModelStore& Store = FMCModelStore::Get();
	const FMCRenderState S = Store.State(State);

	const FMCStateModel* M = Store.Model(State); if (!M) return; // states without a model (DumpModels.java:140) draw nothing
	// BlockModelResolver.java:21: emissive states get FULL_BRIGHT = pack(15, 15) = both 240 (LightCoordsUtil.java:9,13), else pack(LightEmission, 0)
	// only raises block light; BlockModelRenderState.java:103 maxes the components with the external coords (LightCoordsUtil.java:48-54). Light is x 16.
	const FVector2D Base(S.Flags & FMCRenderState::Emissive ? 240.0 : FMath::Max(Light.X, (double)S.LightEmission * 16.0), Light.Y);
	TArray<const FMCModelPart*, TInlineAllocator<8>> Parts; Store.Collect(*M, S, 0, 0, 0, Parts);
	static const double N[6][3] = { { 0, -1, 0 }, { 0, 1, 0 }, { 0, 0, -1 }, { 0, 0, 1 }, { -1, 0, 0 }, { 1, 0, 0 } }; // MCItemModels.cpp:79
	const FVector L0 = GMCModelLight[0], L1 = GMCModelLight[1];
	for (const FMCModelPart* Part : Parts)
	for (const FMCBakedQuad& Q : Part->Quads) // BlockModelFeatureRenderer.java:43-51 draws every quad, no culling without a world
	{
		FMCModelMesh& Msh = Out.FindOrAdd(Q.Layer == 2 ? TEXT("mcblocks|t") : TEXT("mcblocks"));
		const int32 Dr = FMath::Min<int32>(Q.Dir, 5); const FVector Nm = Pose.Normal(N[Dr][0], N[Dr][1], N[Dr][2]);
		const double Li = bWorldShade ? Shade[FMCEnvironment::Get().NetherShade()][Dr] : FMath::Min(1.0, (FMath::Max(0.0, L0 | Nm) + FMath::Max(0.0, L1 | Nm)) * 0.6 + 0.4); // MCItemModels.cpp:87
		// BlockModelFeatureRenderer.java:57-59: tintIndex -1 or past the baked layers is untinted white; the kinds resolve via BlockTintSources.color(state).
		const FColor Tint = Q.Tint >= 0 && Q.Tint < 2 ? MCBlock_Tint(S.Tint[Q.Tint].Kind, S.Tint[Q.Tint].R, S.Tint[Q.Tint].G, S.Tint[Q.Tint].B) : FColor(255, 255, 255, 255);
		const FColor Col((uint8)(Tint.R * Li + 0.5), (uint8)(Tint.G * Li + 0.5), (uint8)(Tint.B * Li + 0.5), Overlay); // MCItemModels.cpp:88
		// LightCoordsUtil.java:56-64: the quad's emission raises both light values; Light is x 16 (MCItemModels.cpp:89).
		const FVector2D Lt(FMath::Max(Base.X, (double)Q.Emission * 16.0), FMath::Max(Base.Y, (double)Q.Emission * 16.0));
		const int32 V = Msh.P.Num();
		for (int32 k = 0; k < 4; ++k) { const FVector W = Pose.Point(Q.Pos[k * 3], Q.Pos[k * 3 + 1], Q.Pos[k * 3 + 2]); Msh.P.Add(FVector(W.X, W.Z, W.Y) * 100.0); Msh.N.Add(FVector(Nm.X, Nm.Z, Nm.Y)); Msh.UV.Add(FVector2D(Q.AU[k], 1.0 - Q.AV[k])); Msh.C.Add(Col); Msh.L.Add(Lt); } // MCItemModels.cpp:90
		Msh.T.Append({ V, V + 1, V + 2, V, V + 2, V + 3 }); // MCItemModels.cpp:91
	}
}