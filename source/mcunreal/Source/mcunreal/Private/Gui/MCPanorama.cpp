#include "Gui/MCPanorama.h"
#include "Engine/Texture2D.h"
#include "Gui/MCGuiSheet.h"
#include "MCMat.h"
#include "Materials/Material.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Player/MCOptions.h"
#include "Render/MCGraph.h"

static float Turn = 0, Aspect = 1; // degrees; width by height
UMaterialInterface* MCPanorama_Material()
{
	static UMaterialInstanceDynamic* I = nullptr; static UTexture2D* Has[6] = {}; UTexture2D* Now[6]; for (int32 K = 0; K < 6; ++K) if (!(Now[K] = MCGuiSheet::File(FString::Printf(TEXT("textures/gui/title/background/panorama_%d.png"), K)).T)) return nullptr; const auto Slot = [](int32 K) { return FString::Printf(TEXT("Side%d"), K); };
	if (!I)
	{
#if WITH_EDITOR
		FMCGraph G(TEXT("MC_Panorama"), BLEND_Translucent, false, TEXT( // Way: from the middle of the cube through this pixel, with a view 85 degrees high that looks down by ten and is turned by Turn. The largest of its three parts says through which side
			"const float High = 0.916331174, Down = 0.173648178, Level = 0.984807753; const float2 P = float2((UV.x * 2.0 - 1.0) * Aspect, 1.0 - UV.y * 2.0) * High; const float Back = P.y * Down + Level, S = sin(radians(Turn)), C = cos(radians(Turn));\n"
			"const float3 Way = float3(C * P.x + S * Back, Down - Level * P.y, C * Back - S * P.x), A = abs(Way); float3 K; float2 At; [branch] if (A.z >= max(A.x, A.y)) { At = float2(Way.x * sign(Way.z), Way.y) / A.z; At = At * 0.5 + 0.5; K = Way.z > 0 ? Side0.SampleLevel(Side0Sampler, At, 0).rgb : Side2.SampleLevel(Side2Sampler, At, 0).rgb; }\n"
			"else if (A.x >= A.y) { At = float2(-Way.z * sign(Way.x), Way.y) / A.x; At = At * 0.5 + 0.5; K = Way.x > 0 ? Side1.SampleLevel(Side1Sampler, At, 0).rgb : Side3.SampleLevel(Side3Sampler, At, 0).rgb; }\n"
			"else { At = float2(Way.x, -Way.z * sign(Way.y)) / A.y; At = At * 0.5 + 0.5; K = Way.y > 0 ? Side5.SampleLevel(Side5Sampler, At, 0).rgb : Side4.SampleLevel(Side4Sampler, At, 0).rgb; } return float4(K, VCA);"));
		G.M->MaterialDomain = MD_UI; G.Coord(TEXT("UV"), 0); G.Ink(); G.Number(TEXT("Turn")); G.Number(TEXT("Aspect"), 1); for (int32 K = 0; K < 6; ++K) G.Picture(*Slot(K), Now[K]); I = MCMat::Use(G.Done());
#else
		I = MCMat::Use(MCMat::Baked(TEXT("MC_Panorama")));
#endif
		if (!I) return nullptr; I->AddToRoot();
	}
	for (int32 K = 0; K < 6; ++K) if (Has[K] != Now[K]) I->SetTextureParameterValue(FName(Slot(K)), Has[K] = Now[K]); I->SetScalarParameterValue(TEXT("Turn"), Turn); I->SetScalarParameterValue(TEXT("Aspect"), Aspect); return I;
}
void MCPanorama_Draw(FMCGuiList& L, int32 W, int32 H)
{
	static double Before = 0; const double Now = FPlatformTime::Seconds(); if (Before > 0) Turn = (float)FMath::Fmod(Turn + FMath::Min(1.0, Now - Before) * 2 * GMCOptions.Get(TEXT("panoramaScrollSpeed")), 360.0); Before = Now; Aspect = (float)W / FMath::Max(H, 1); // two degrees a second
	L.Add(FMCGuiOp::EKind::Panorama, 0, 0, W, H, -1); L.Texture(TEXT("textures/gui/title/background/panorama_overlay.png"), 0, 0, 0, 0, W, H, 16, 128); L.Ops.Last().UW = 16; L.Ops.Last().VH = 128; // the shade above and below, stretched over all of it
}
