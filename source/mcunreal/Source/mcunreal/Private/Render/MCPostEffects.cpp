#include "Render/MCPostEffects.h"
#include "MCMat.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionCustom.h"
#include "Materials/MaterialExpressionScalarParameter.h"
#include "Materials/MaterialExpressionSceneTexture.h"
#include "UObject/Package.h" // UPackage complete type: GetTransientPackage() -> UObject* conversion for NewObject (MCChunkActor.cpp:30 precedent)
#include "MaterialDomain.h"  // UE 5.9: EMaterialDomain (MD_PostProcess) moved here; Materials/Material.h only forward-declares it

static TArray<FString> GMCServerPostEffects;

void MCPostEffects::SetActive(const TArray<FString>& InIds)
{
	GMCServerPostEffects = InIds;
}

const TArray<FString>& MCPostEffects::GetActive()
{
	return GMCServerPostEffects;
}

namespace
{
const TCHAR* const Eyes = TEXT(R"(
struct FEyes
{
	float2 Size;
	float4 Tap(float2 Uv, bool bSmooth) { return SceneTextureLookup(ClampSceneTextureUV(ViewportUVToSceneTextureUV(float2(Uv.x, 1 - Uv.y), 14), 14), 14, bSmooth); }
	float4 Blur(float2 Uv, int Taps) // the mean of a square; every tap lies between two pixels and takes both, the last one counts half
	{
		float4 Sum = 0; float All = 0;
		[loop] for (int Y = 0; Y <= Taps; ++Y) [loop] for (int X = 0; X <= Taps; ++X) { float2 Off = float2(X, Y) * 2 - Taps + 0.5; float2 Part = float2(X == Taps ? 0.5 : 1, Y == Taps ? 0.5 : 1); Off -= (1 - Part); float Share = Part.x * Part.y; Sum += Tap(Uv + Off / Size, true) * Share; All += Share; }
		return Sum / All;
	}
	float4 Eye(float4 Under, float2 Uv, float Turn, float2 Scale, float2 Move, float2 Lo, float2 Hi, float2 Fade, bool bSharp) // one more picture of the world, that fades at its edges into what is under it
	{
		float S, C; sincos(radians(Turn), S, C); float2 At = float2(Uv.x * C - Uv.y * S, Uv.y * C + Uv.x * S) * Scale + Move; float2 In = saturate((At - Lo) / Fade) * saturate((Hi - At) / Fade); float Seen = In.x * In.y;
		if (Seen <= 0) return Under; return lerp(Under, bSharp ? Tap(At, false) : Blur((floor(At * Size) + 0.5) / Size, 7), Seen);
	}
};
FEyes V; V.Size = GetSceneTextureViewSize(14).xy; float2 Uv = GetViewportUV(Parameters); Uv.y = 1 - Uv.y;
if (Effect < 0.5) // a creeper: green squares in sixteen steps
{
	float2 Cells = V.Size / 4; float Light = dot(V.Tap((floor(Uv * Cells) * 4 + 0.5) / V.Size, false).rgb, float3(0.3, 0.59, 0.11)); return float4(0, floor(saturate(Light * 1.328) * 16) / 16 * 1.205, 0, 1);
}
if (Effect < 1.5) // a spider: five eyes over a blurred picture, reddish
{
	float4 Out = V.Blur(Uv, 15); float2 Small = float2(2.35, 4.2), Round = 2.35;
	Out = V.Eye(Out, Uv, 0, float2(1.25, 2), float2(-0.125, -0.1), 0, 1, 0.1, true);
	Out = V.Eye(Out, Uv, -45, Small, float2(-1.1, -1.5), float2(0.21, 0), float2(0.79, 1), 0.1, false); Out = V.Eye(Out, Uv, 45, Small, float2(0.45, -4.45), float2(0.21, 0), float2(0.79, 1), 0.1, false);
	Out = V.Eye(Out, Uv, 0, Round, float2(-0.385, -1.29), 0, 1, float2(0.31, 0.1), false); Out = V.Eye(Out, Uv, 0, Round, float2(-0.965, -1.29), 0, 1, float2(0.31, 0.1), false); return float4(Out.rgb * float3(1, 0.8, 0.8), 1);
}
return float4(0.8 - 0.6 * V.Tap(Uv, false).rgb, 1); // an enderman: nearly the negative
)");
}
UMaterialInterface* MCPostEffects::GetSpectatorMaterial()
{
#if WITH_EDITOR
	static UMaterial* McPeMat = nullptr;
	if (McPeMat) return McPeMat;
	McPeMat = NewObject<UMaterial>(GetTransientPackage(), FName(TEXT("MC_SpectatorPost"))); // FName()-wrapped like MCWorldManager.cpp:79, MCTextureUtil.cpp:669
	McPeMat->MaterialDomain = MD_PostProcess;
	McPeMat->BlendableLocation = BL_SceneColorAfterTonemapping;
	McPeMat->SetShadingModel(MSM_Unlit);
	auto Node = [&](auto* E) { McPeMat->GetEditorOnlyData()->ExpressionCollection.AddExpression(E); return E; }; // template keeps the derived node type, like MCOutline.cpp:37
	auto* Scene = Node(NewObject<UMaterialExpressionSceneTexture>(McPeMat)); Scene->SceneTextureId = PPI_PostProcessInput0; // MCOutline.cpp:38
	auto* Eff = Node(NewObject<UMaterialExpressionScalarParameter>(McPeMat)); Eff->ParameterName = TEXT("Effect"); // 0 creeper, 1 spider, 2 invert
	auto* C = Node(NewObject<UMaterialExpressionCustom>(McPeMat)); C->OutputType = CMOT_Float4; C->Inputs.Reset();
	auto In = [&](const TCHAR* N, UMaterialExpression* E) { FCustomInput I; I.InputName = N; I.Input.Expression = E; C->Inputs.Add(I); };
	In(TEXT("Scene"), Scene); In(TEXT("Effect"), Eff);
	C->Code = Eyes;
	if (FExpressionInput* I = McPeMat->GetExpressionInputForProperty(MP_EmissiveColor)) { I->Expression = C; I->OutputIndex = 0; }
	McPeMat->PreEditChange(nullptr); FPropertyChangedEvent Ev(nullptr); McPeMat->PostEditChangeProperty(Ev); McPeMat->AddToRoot(); MCMat::Keep(McPeMat, TEXT("MC_SpectatorPost"));
	return McPeMat;
#else
	return MCMat::Baked(TEXT("MC_SpectatorPost"));
#endif
}