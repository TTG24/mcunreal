// The stars of the end: many slow layers of one picture over each other, each turned, sized and coloured in its own way.
#include "World/MCBlockFx.h"
#include "Engine/Texture2D.h"
#include "Entity/MCModelDraw.h"
#include "Gui/MCGuiOps.h"
#include "MCMat.h"
#include "MCUltra.h"
#include "MaterialDomain.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionCustom.h"
#include "Materials/MaterialExpressionScalarParameter.h"
#include "Materials/MaterialExpressionScreenPosition.h"
#include "Materials/MaterialExpressionTextureCoordinate.h"
#include "Materials/MaterialExpressionTextureObjectParameter.h"
#include "Materials/MaterialExpressionWorldPosition.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Render/MCEnvTexture.h"
#include "Render/MCLook.h"
#include "UObject/Package.h"
#include "UObject/UnrealType.h"
#include "World/MCEnvironment.h"

namespace
{
enum EKind { Portal, Gateway, Screen, Kinds };
#if WITH_EDITOR
FString Stars(int32 Layers) // a function of Uv: every layer as (cosine, sine, shift, speed) and its colour, worked out here and not for every pixel
{
	static const float Ink[17][3] = { { 0.022087f, 0.098399f, 0.110818f }, { 0.022087f, 0.098399f, 0.110818f }, { 0.011892f, 0.095924f, 0.089485f }, { 0.027636f, 0.101689f, 0.100326f }, { 0.046564f, 0.109883f, 0.114838f }, { 0.064901f, 0.117696f, 0.097189f }, { 0.063761f, 0.086895f, 0.123646f }, { 0.084817f, 0.111994f, 0.166380f }, { 0.097489f, 0.154120f, 0.091064f },
		{ 0.106152f, 0.131144f, 0.195191f }, { 0.097721f, 0.110188f, 0.187229f }, { 0.133516f, 0.138278f, 0.148582f }, { 0.070006f, 0.243332f, 0.235792f }, { 0.196766f, 0.142899f, 0.214696f }, { 0.047281f, 0.315338f, 0.321970f }, { 0.204675f, 0.390010f, 0.302066f }, { 0.080955f, 0.314821f, 0.661491f } }; // the first one is the sky behind them
	FString Turn, Tint; for (int32 I = 1; I <= Layers; ++I) { const double Size = 4.5 - I / 4.0, A = FMath::DegreesToRadians(FMath::Fmod((I * I * 4321.0 + I * 9.0) * 2, 360.0)); Turn += FString::Printf(TEXT("%sfloat4(%.7f, %.7f, %.7f, %.7f)"), I > 1 ? TEXT(", ") : TEXT(""), Size * FMath::Cos(A), Size * FMath::Sin(A), 8.5 / I + 0.25, 1.5 + I / 2.0); Tint += FString::Printf(TEXT("%sfloat3(%.6f, %.6f, %.6f)"), I > 1 ? TEXT(", ") : TEXT(""), Ink[I][0], Ink[I][1], Ink[I][2]); }
	return FString::Printf(TEXT("const float4 Turn[%d] = { %s }; const float3 Tint[%d] = { %s }; uint W, H; float2 V = Uv, T = frac(V); T.y = 1 - T.y; SkyTex.GetDimensions(W, H); float4 C = float4(SkyTex.Load(int3(min(int2(T * float2(W, H)), int2(W, H) - 1), 0)).rgb * float3(%.6f, %.6f, %.6f), 1); PortalTex.GetDimensions(W, H);\n"
		"[loop] for (int i = 0; i < %d; ++i) { const float4 M = Turn[i]; T = frac(float2(V.x * M.x - V.y * M.y + M.z, V.x * M.y + V.y * M.x + 0.25 + M.w * GameTime)); T.y = 1 - T.y; C.rgb += PortalTex.Load(int3(min(int2(T * float2(W, H)), int2(W, H) - 1), 0)).rgb * Tint[i]; }\n"), Layers, *Turn, Layers, *Tint, Ink[0][0], Ink[0][1], Ink[0][2], Layers);
}
UMaterial* Build(EKind Kind, const TCHAR* Name, UTexture2D* Sky, UTexture2D* Star)
{
	const bool bScreen = Kind == Screen; UMaterial* M = NewObject<UMaterial>(GetTransientPackage(), FName(Name)); M->MaterialDomain = bScreen ? MD_UI : MD_Surface; M->SetShadingModel(MSM_Unlit); M->BlendMode = BLEND_Opaque; M->TwoSided = false; UMaterialEditorOnlyData* Editor = M->GetEditorOnlyData();
	auto* Code = NewObject<UMaterialExpressionCustom>(M); Editor->ExpressionCollection.AddExpression(Code); Code->OutputType = CMOT_Float3; Code->Inputs.Reset(); auto Give = [&](const TCHAR* As, UMaterialExpression* E) { Editor->ExpressionCollection.AddExpression(E); FCustomInput I; I.InputName = As; I.Input.Expression = E; Code->Inputs.Add(I); };
	auto Picture = [&](const TCHAR* As, const TCHAR* Slot, UTexture2D* T) { auto* E = NewObject<UMaterialExpressionTextureObjectParameter>(M); E->ParameterName = Slot; E->Texture = T; E->SamplerType = SAMPLERTYPE_LinearColor; Give(As, E); }; auto Number = [&](const TCHAR* As) { auto* E = NewObject<UMaterialExpressionScalarParameter>(M); E->ParameterName = As; Give(As, E); };
	const FString Start = TEXT("float2 Uv = float2(Scr.x, 1.0 - Scr.y);\n") + Stars(Kind == Gateway ? 16 : 15); if (bScreen) Code->Code = Start + TEXT("float3 G = saturate(C.rgb); return lerp(G / 12.92, pow((G + 0.055) / 1.055, 2.4), step(0.04045, G));"); // Slate turns linear colours into those of the screen
	else Code->Code = Start + TEXT("#if PIXELSHADER\n[branch] if (Deep > 0.5) { /* ULTRA: a sky with depth under the frame, seen as through a window: stars of whole pixels in six sheets, the farther the slower, and a slow green and blue haze */\n const float3 Wb = DFFmodDemote(ResolvedView.WorldCameraOrigin, 409600.0) * 0.01 + Rel * 0.01, Dn = normalize(Rel); const float2 Vd = Dn.xy / max(abs(Dn.z), 0.12); const float Tm = GameTime * 1200.0; float3 Ad = 0; float Fd = 1.0;\n [loop] for (int k = 0; k < 6; ++k) { const float Dp = 0.35 * pow(1.75, k), Px = 16.0 / (1.0 + 0.55 * k); const float2 X = Wb.xy + Vd * Dp + float2(0.012, 0.007) * Tm * (k + 1) * 0.35, Cl = floor(X * Px); const float Hh = frac(sin(dot(Cl + k * 17.0, float2(12.9898, 78.233))) * 43758.5453); if (Hh > 0.965) { const float Tw = 0.55 + 0.45 * sin(Tm * (0.6 + 2.0 * frac(Hh * 91.7)) + Hh * 700.0); Ad += lerp(float3(0.30, 0.95, 0.78), float3(0.62, 0.55, 1.0), frac(Hh * 313.0)) * (Hh - 0.955) * 26.0 * Tw * Fd; } Fd *= 0.80; }\n const float2 Nb = Wb.xy * 0.55 + Vd * 1.6; const float Hz = 0.5 + 0.25 * sin(Nb.x * 1.3 + Tm * 0.11 + sin(Nb.y * 1.7 - Tm * 0.07) * 1.4) + 0.25 * sin(Nb.y * 1.9 - Tm * 0.09 + sin(Nb.x * 1.1) * 1.8); C.rgb = C.rgb * 0.60 + Ad + lerp(float3(0.004, 0.035, 0.050), float3(0.030, 0.150, 0.125), Hz * Hz) * 1.3; }\n#endif\n") + TEXT("float3 D = float3(Rel.x, Rel.z, Rel.y) * 0.01;\n") + MCENV_HLSL_FOG + TEXT("return pow(max(C.rgb, 0.0), 2.2);");
	Give(TEXT("Scr"), bScreen ? (UMaterialExpression*)NewObject<UMaterialExpressionTextureCoordinate>(M) : NewObject<UMaterialExpressionScreenPosition>(M)); Picture(TEXT("SkyTex"), TEXT("EndSky"), Sky); Picture(TEXT("PortalTex"), TEXT("EndStars"), Star); Number(TEXT("GameTime")); Number(TEXT("Deep")); // the picture belongs to the screen, not to the block
	if (!bScreen) { Picture(TEXT("EnvTex"), TEXT("EnvTex"), MCEnvTexture()); auto* At = NewObject<UMaterialExpressionWorldPosition>(M); At->WorldPositionShaderOffset = WPT_CameraRelative; Give(TEXT("Rel"), At); }
	if (FExpressionInput* I = M->GetExpressionInputForProperty(MP_EmissiveColor)) { I->Expression = Code; I->OutputIndex = 0; } M->PreEditChange(nullptr); FPropertyChangedEvent Changed(nullptr); M->PostEditChangeProperty(Changed); M->AddToRoot(); MCMat::Keep(M, Name); return M;
}
#endif
UMaterialInstanceDynamic* Material(EKind Kind)
{
	static UMaterialInstanceDynamic* All[Kinds] = {}; static const TCHAR* const Names[] = { TEXT("MC_EndPortal"), TEXT("MC_EndGateway"), TEXT("MC_EndPortalGui") }; if (All[Kind]) return All[Kind]; UTexture2D *Sky = MCWorldTexture(TEXT("mob/environment/end_sky")), *Star = MCWorldTexture(TEXT("mob/end_portal/end_portal")); if (!Sky || !Star) return nullptr;
#if WITH_EDITOR
	UMaterial* M = Build(Kind, Names[Kind], Sky, Star);
#else
	UMaterial* M = MCMat::Baked(Names[Kind]);
#endif
	if (UMaterialInstanceDynamic* I = MCMat::Use(M)) { I->SetTextureParameterValue(TEXT("EndSky"), Sky); I->SetTextureParameterValue(TEXT("EndStars"), Star); I->AddToRoot(); All[Kind] = I; } return All[Kind];
}
double DayTime(double Partial) { return (FMCEnvironment::Get().GetGameTime() % 24000 + Partial) / 24000; }
}
namespace MCBlockFx
{
UMaterialInterface* PortalMaterial(bool bGateway) { UMaterialInstanceDynamic* M = Material(bGateway ? Gateway : Portal); static float Was[2] = { -1, -1 }; const float Deep = MCUltra_On() && MCLook_On(); if (M && Was[bGateway] != Deep) M->SetScalarParameterValue(TEXT("Deep"), Was[bGateway] = Deep); return M; }
UMaterialInterface* GuiPortalMaterial() { return Material(Screen); }
void TickPortals(float Partial) { for (const EKind K : { Portal, Gateway }) if (UMaterialInstanceDynamic* M = Material(K)) M->SetScalarParameterValue(TEXT("GameTime"), (float)DayTime(Partial)); }
void MCGui_EndPortal(FMCGuiList& L, double W, double H)
{
	const FMCEnvironment& Env = FMCEnvironment::Get(); if (UMaterialInstanceDynamic* M = Material(Screen)) M->SetScalarParameterValue(TEXT("GameTime"), (float)(Env.GetGameTime() > 0 ? DayTime(Env.PartialTick) : FMath::Frac(FPlatformTime::Seconds() / 1200))); else L.Fill(0, 0, W, H, (int32)0xFF000000); L.Texture(TEXT("#end_portal"), 0, 0, 0, 0, W, H, W, H);
}
}
