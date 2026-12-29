#include "Render/MCPostEffects.h"
#include "MCMat.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionCustom.h"
#include "Materials/MaterialExpressionScalarParameter.h"
#include "Materials/MaterialExpressionSceneTexture.h"
#include "UObject/Package.h" // UPackage complete type: GetTransientPackage() -> UObject* conversion for NewObject (MCChunkActor.cpp:30 precedent)
#include "MaterialDomain.h"  // UE 5.9: EMaterialDomain (MD_PostProcess) moved here; Materials/Material.h only forward-declares it

static TArray<FString> GMCServerPostEffects; // the LocalPlayer.postEffects list (LocalPlayer.java:1293-1294)

void MCPostEffects::SetActive(const TArray<FString>& InIds)
{
	GMCServerPostEffects = InIds; // LocalPlayer.java:1292 LocalPlayer.java:1292-1295
}

const TArray<FString>& MCPostEffects::GetActive()
{
	return GMCServerPostEffects; // LocalPlayer.java:1297-1299: returns the list itself
}

namespace
{
	// Q317: the whole spectator post chain in one custom-expression body. Scene texture 14 = PPI_PostProcessInput0 (MaterialTemplate.ush:82; 25 is the custom stencil)
	// (MCOutline.cpp:38,46); nearest taps where the json input has no "bilinear": true (PostPass.java:95, the
	// codec default false at PostChainConfig.java:91). Values: post_effect/{creeper,spider,invert}.json and
	// shaders/post/{color_convolve,bits,box_blur,spiderclip,blit,invert}.fsh + post/rotscale.vsh of the client assets.
	FString MCPostEffectsHlsl()
	{
		return FString()
			+ TEXT("#define MCPE_TAP(UV, FILTER) SceneTextureLookup(ClampSceneTextureUV(ViewportUVToSceneTextureUV(float2((UV).x, 1.0 - (UV).y), 14), 14), 14, FILTER)\n") // the uv of the game starts at the bottom of the screen, ours at the top
			+ TEXT("#define MCPE_SNAP(UV) ((floor((UV) * InSize) + 0.5) * OT)\n") // nearest read of a blur target: the texel centre under uv
			+ TEXT("#define MCPE_SMALLBLUR(SC, OUT) float4 OUT = 0; [loop] for (int i = 0; i < 7; ++i) { float a = -6.5 + 2.0 * float(i); float2 U2 = (SC) + float2(0.0, a) * OT; float4 H = 0; [unroll] for (int j = 0; j < 7; ++j) { float b = -6.5 + 2.0 * float(j); H += MCPE_TAP(U2 + float2(b, 0.0) * OT, true); } H += MCPE_TAP(U2 + float2(7.0, 0.0) * OT, true) * 0.5; OUT += H / 7.5; } { float2 U2 = (SC) + float2(0.0, 7.0) * OT; float4 H = 0; [unroll] for (int j = 0; j < 7; ++j) { float b = -6.5 + 2.0 * float(j); H += MCPE_TAP(U2 + float2(b, 0.0) * OT, true); } H += MCPE_TAP(U2 + float2(7.0, 0.0) * OT, true) * 0.5; OUT += H / 7.5 * 0.5; } OUT /= 7.5;\n") // small_blur = V7(H7(main)), box_blur.fsh:26-35 with Radius 7 (spider.json:30,56), bilinear inputs (spider.json:78,104)
			+ TEXT("float2 Uv = GetViewportUV(Parameters); Uv.y = 1.0 - Uv.y; float2 InSize = GetSceneTextureViewSize(14).xy; float2 OT = 1.0 / InSize; float3 Gray = float3(0.3, 0.59, 0.11); float4 Out;\n") // Gray = color_convolve.fsh:19, also bits.fsh:30
			+ TEXT("if (Effect < 0.5) {\n")
			+ TEXT(" float2 MS = InSize / 4.0; float2 CellUv = (floor(Uv * MS) * 4.0 + 0.5) * OT; float4 C1 = MCPE_TAP(CellUv, false);\n") // MosaicSize 4.0 (creeper.json:54); bits.fsh:24-25,27: texCoord - fract(texCoord * mosaicInSize) / mosaicInSize, In = swap nearest
			+ TEXT(" float G1 = dot(C1.rgb, float3(0.3, 0.59, 0.11)); float3 OC = float3(0.0, G1, 0.0); float L1 = dot(OC, Gray);\n") // GreenMatrix (creeper.json:26); RedMatrix, BlueMatrix zero (creeper.json:21,31); color_convolve.fsh:29-32
			+ TEXT(" OC = saturate((OC - L1) * 1.8 + L1);\n") // Saturation 1.8 (color_convolve.fsh:20,35-37); the UNORM swap target clamps the written value
			+ TEXT(" float3 FT = OC - frac(OC * 16.0) / 16.0; float BL = dot(FT, Gray);\n") // Resolution 16.0 (creeper.json:51); bits.fsh:29-30
			+ TEXT(" Out = float4(BL + (FT - BL) * 1.5, 1.0);\n") // Saturation 1.5 (bits.fsh:20,31-32), alpha 1 (bits.fsh:33)
			+ TEXT("} else if (Effect < 1.5) {\n")
			+ TEXT(" float4 Large = 0; [loop] for (int i = 0; i < 15; ++i) { float a = -14.5 + 2.0 * float(i); float2 U2 = Uv + float2(0.0, a) * OT; float4 H = 0; [unroll] for (int j = 0; j < 15; ++j) { float b = -14.5 + 2.0 * float(j); H += MCPE_TAP(U2 + float2(b, 0.0) * OT, true); } H += MCPE_TAP(U2 + float2(15.0, 0.0) * OT, true) * 0.5; Large += H / 15.5; } { float2 U2 = Uv + float2(0.0, 15.0) * OT; float4 H = 0; [unroll] for (int j = 0; j < 15; ++j) { float b = -14.5 + 2.0 * float(j); H += MCPE_TAP(U2 + float2(b, 0.0) * OT, true); } H += MCPE_TAP(U2 + float2(15.0, 0.0) * OT, true) * 0.5; Large += H / 15.5 * 0.5; } Large /= 15.5;\n") // large_blur = V15(H15(main)), Radius 15 (spider.json:30,56), box_blur.fsh:26-35, bilinear (spider.json:16,44)
			+ TEXT(" float2 SC5 = Uv * float2(1.25, 2.0) + float2(-0.125, -0.1); float4 O5 = MCPE_TAP(SC5, false);\n") // pass 1: In = main nearest, Blur = large_blur at texCoord (spider.json:113-157); InScale, InOffset, InRotation 0 (spider.json:130-142), rotscale.vsh:25-31
			+ TEXT(" if (SC5.x < 0.0) O5 = Large; if (SC5.y < 0.0) O5 = Large; if (SC5.x > 1.0) O5 = Large; if (SC5.y > 1.0) O5 = Large;\n") // Scissor (0,0,1,1) (spider.json:149), spiderclip.fsh:28-31
			+ TEXT(" if (SC5.x < 0.1) O5 = lerp(Large, O5, (0.0 - SC5.x) / (0.0 - 0.1)); if (SC5.y < 0.1) O5 = lerp(Large, O5, (0.0 - SC5.y) / (0.0 - 0.1)); if (SC5.x > 0.9) O5 = lerp(Large, O5, (1.0 - SC5.x) / (1.0 - 0.9)); if (SC5.y > 0.9) O5 = lerp(Large, O5, (1.0 - SC5.y) / (1.0 - 0.9));\n") // Vignette (0.1,0.1,0.9,0.9) (spider.json:153), spiderclip.fsh:35-38; the clamp at :33 discards its result in vanilla
			+ TEXT(" float R6 = -45.0 * 0.0174532925; float2 SC6 = float2(Uv.x * cos(R6) - Uv.y * sin(R6), Uv.y * cos(R6) + Uv.x * sin(R6)) * float2(2.35, 4.2) + float2(-1.1, -1.5);\n") // pass 2 (spider.json:159-203): In = small_blur nearest at scaledCoord, Blur = temp = O5; InRotation -45 (spider.json:188), rotscale.vsh:25-31
			+ TEXT(" MCPE_SMALLBLUR(MCPE_SNAP(SC6), S6) float4 O6 = S6;\n")
			+ TEXT(" if (SC6.x < 0.21) O6 = O5; if (SC6.y < 0.0) O6 = O5; if (SC6.x > 0.79) O6 = O5; if (SC6.y > 1.0) O6 = O5;\n") // Scissor (0.21,0,0.79,1) (spider.json:195)
			+ TEXT(" if (SC6.x < 0.31) O6 = lerp(O5, O6, (0.21 - SC6.x) / (0.21 - 0.31)); if (SC6.y < 0.1) O6 = lerp(O5, O6, (0.0 - SC6.y) / (0.0 - 0.1)); if (SC6.x > 0.69) O6 = lerp(O5, O6, (0.79 - SC6.x) / (0.79 - 0.69)); if (SC6.y > 0.9) O6 = lerp(O5, O6, (1.0 - SC6.y) / (1.0 - 0.9));\n") // Vignette (0.31,0.1,0.69,0.9) (spider.json:200)
			+ TEXT(" float R7 = 45.0 * 0.0174532925; float2 SC7 = float2(Uv.x * cos(R7) - Uv.y * sin(R7), Uv.y * cos(R7) + Uv.x * sin(R7)) * float2(2.35, 4.2) + float2(0.45, -4.45);\n") // pass 3 (spider.json:205-249): InRotation 45 (:234), InOffset (0.45,-4.45) (:229), Blur = swap = O6
			+ TEXT(" MCPE_SMALLBLUR(MCPE_SNAP(SC7), S7) float4 O7 = S7;\n")
			+ TEXT(" if (SC7.x < 0.21) O7 = O6; if (SC7.y < 0.0) O7 = O6; if (SC7.x > 0.79) O7 = O6; if (SC7.y > 1.0) O7 = O6;\n")
			+ TEXT(" if (SC7.x < 0.31) O7 = lerp(O6, O7, (0.21 - SC7.x) / (0.21 - 0.31)); if (SC7.y < 0.1) O7 = lerp(O6, O7, (0.0 - SC7.y) / (0.0 - 0.1)); if (SC7.x > 0.69) O7 = lerp(O6, O7, (0.79 - SC7.x) / (0.79 - 0.69)); if (SC7.y > 0.9) O7 = lerp(O6, O7, (1.0 - SC7.y) / (1.0 - 0.9));\n")
			+ TEXT(" float2 SC8 = Uv * float2(2.35, 2.35) + float2(-0.385, -1.29); MCPE_SMALLBLUR(MCPE_SNAP(SC8), S8) float4 O8 = S8;\n") // pass 4 (spider.json:251-295): InScale (2.35,2.35) (:270), InOffset (-0.385,-1.29) (:275), InRotation 0 (:280), Blur = temp = O7
			+ TEXT(" if (SC8.x < 0.0) O8 = O7; if (SC8.y < 0.0) O8 = O7; if (SC8.x > 1.0) O8 = O7; if (SC8.y > 1.0) O8 = O7;\n") // Scissor (0,0,1,1) (:287)
			+ TEXT(" if (SC8.x < 0.31) O8 = lerp(O7, O8, (0.0 - SC8.x) / (0.0 - 0.31)); if (SC8.y < 0.1) O8 = lerp(O7, O8, (0.0 - SC8.y) / (0.0 - 0.1)); if (SC8.x > 0.69) O8 = lerp(O7, O8, (1.0 - SC8.x) / (1.0 - 0.69)); if (SC8.y > 0.9) O8 = lerp(O7, O8, (1.0 - SC8.y) / (1.0 - 0.9));\n") // Vignette (0.31,0.1,0.69,0.9) (:292)
			+ TEXT(" float2 SC9 = Uv * float2(2.35, 2.35) + float2(-0.965, -1.29); MCPE_SMALLBLUR(MCPE_SNAP(SC9), S9) float4 O9 = S9;\n") // pass 5 (spider.json:297-341): InOffset (-0.965,-1.29) (:321), Blur = swap = O8
			+ TEXT(" if (SC9.x < 0.0) O9 = O8; if (SC9.y < 0.0) O9 = O8; if (SC9.x > 1.0) O9 = O8; if (SC9.y > 1.0) O9 = O8;\n")
			+ TEXT(" if (SC9.x < 0.31) O9 = lerp(O8, O9, (0.0 - SC9.x) / (0.0 - 0.31)); if (SC9.y < 0.1) O9 = lerp(O8, O9, (0.0 - SC9.y) / (0.0 - 0.1)); if (SC9.x > 0.69) O9 = lerp(O8, O9, (1.0 - SC9.x) / (1.0 - 0.69)); if (SC9.y > 0.9) O9 = lerp(O8, O9, (1.0 - SC9.y) / (1.0 - 0.9));\n")
			+ TEXT(" Out = float4(O9.rgb * float3(1.0, 0.8, 0.8), 1.0);\n")
			+ TEXT("} else { float4 D = MCPE_TAP(Uv, false); Out = float4(lerp(D.rgb, 1.0 - D.rgb, 0.8), 1.0); }\n") // invert: InverseAmount 0.8 (invert.json:21), 1 - color and mix (invert.fsh:22-25); the closing blit modulates by (1,1,1,1) (invert.json:40); sizeRatio at invert.fsh:20 is unused
			+ TEXT("return Out;");
	}
}

UMaterialInterface* MCPostEffects::GetSpectatorMaterial()
{
#if WITH_EDITOR
	static UMaterial* McPeMat = nullptr;
	if (McPeMat) return McPeMat;
	McPeMat = NewObject<UMaterial>(GetTransientPackage(), FName(TEXT("MC_SpectatorPost"))); // FName()-wrapped like MCWorldManager.cpp:79, MCTextureUtil.cpp:669
	McPeMat->MaterialDomain = MD_PostProcess;                          // the card's domain, like MCOutline.cpp:36
	McPeMat->BlendableLocation = BL_SceneColorAfterTonemapping;        // the vanilla post chain runs on the tonemapped image (GameRenderer.java:481-487)
	McPeMat->SetShadingModel(MSM_Unlit);
	auto Node = [&](auto* E) { McPeMat->GetEditorOnlyData()->ExpressionCollection.AddExpression(E); return E; }; // template keeps the derived node type, like MCOutline.cpp:37
	auto* Scene = Node(NewObject<UMaterialExpressionSceneTexture>(McPeMat)); Scene->SceneTextureId = PPI_PostProcessInput0; // MCOutline.cpp:38
	auto* Eff = Node(NewObject<UMaterialExpressionScalarParameter>(McPeMat)); Eff->ParameterName = TEXT("Effect"); // 0 creeper, 1 spider, 2 invert
	auto* C = Node(NewObject<UMaterialExpressionCustom>(McPeMat)); C->OutputType = CMOT_Float4; C->Inputs.Reset();
	auto In = [&](const TCHAR* N, UMaterialExpression* E) { FCustomInput I; I.InputName = N; I.Input.Expression = E; C->Inputs.Add(I); };
	In(TEXT("Scene"), Scene); In(TEXT("Effect"), Eff);
	C->Code = MCPostEffectsHlsl();
	if (FExpressionInput* I = McPeMat->GetExpressionInputForProperty(MP_EmissiveColor)) { I->Expression = C; I->OutputIndex = 0; }
	McPeMat->PreEditChange(nullptr); FPropertyChangedEvent Ev(nullptr); McPeMat->PostEditChangeProperty(Ev); McPeMat->AddToRoot(); MCMat::Keep(McPeMat, TEXT("MC_SpectatorPost"));
	return McPeMat;
#else
	return MCMat::Baked(TEXT("MC_SpectatorPost"));
#endif
}