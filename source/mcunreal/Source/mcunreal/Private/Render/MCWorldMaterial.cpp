#include "Render/MCWorldMaterial.h"
#include "Engine/Texture2D.h"
#include "HAL/IConsoleManager.h"
#include "MCMat.h"
#include "Materials/Material.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Player/MCOptions.h"
#include "Render/MCEnvTexture.h"
#include "Render/MCSkyRenderer.h"
#include "Render/MCTextureUtil.h"
#include "UObject/Package.h"
#if WITH_EDITOR
#include "Materials/MaterialExpressionVertexInterpolator.h"
#include "Render/MCGraph.h"
#endif

namespace
{
enum : uint8 { Clear = 1, TwoSided = 2, Fades = 4, NotInBoats = 8, Through = 16, Glows = 32 };
FString NameOf(uint8 How) { FString N = TEXT("MC_World"); for (const TPair<uint8, const TCHAR*>& P : { TPair<uint8, const TCHAR*>(Glows, TEXT("Glow")), { Through, TEXT("Through") }, { NotInBoats, TEXT("Water") }, { Fades, TEXT("Fading") } }) if (How & P.Key) N += P.Value; N += How & Clear ? TEXT("Translucent") : TEXT("Cutout"); if (How & TwoSided) N += TEXT("TwoSided"); return N; } // MCPlain.cpp reads these names
#if WITH_EDITOR
UMaterial* Build(uint8 How, UTexture2D* Any)
{
	const bool bClear = How & Clear, bPlain = !(How & (Fades | Through | Glows)), bVeil = bClear && (How & Fades) && !(How & (Through | Glows)), bBoats = How & NotInBoats, bLand = bPlain && (bClear || !bBoats); // bPlain: may be land, which the card also draws out of its own memory. bVeil: rain, snow and particles come after water and glass and are not seen behind them; how deep those are is the engine's custom depth
	FString C = TEXT("UV += UV2; "); if (How & Fades) C += TEXT("UV = lerp(UV, frac(UV), float2(UV < 0.0 || UV > 1.0)); "); // a picture may be repeated, but one that ends exactly at its edge ends there
	C += TEXT("float4 C; const float3 D = Rel.xzy * 0.01;\n#if PIXELSHADER\n[branch] if (Terrain > 0.5) C = MCAtlasLand(Atlas, AtlasSampler, UV, TexFilter, ") + FString(bClear ? TEXT("false") : TEXT("true")) + TEXT("); else\n#endif\nC = MCPixel(Atlas, frac(UV));\n");
	C += How & Fades ? TEXT("C *= float4(VC.rgb * Light, VCA);\n") : TEXT("C.rgb = MCFlash(C.rgb * VC.rgb, VCA) * Light;\n"); const FString Shown = bLand ? TEXT("1.0 - saturate(UV3.x)") : TEXT("1.0"); // channel 3 of the land: a new chunk that is not all there yet
	if (bPlain) C += TEXT("[branch] if (Terrain > 0.5) C.rgb = MCLandInAir(EnvTex, SkyTex, C.rgb, D, ") + Shown + TEXT("); else "); C += TEXT("C.rgb = MCThroughAir(EnvTex, C.rgb, D, ") + Shown + TEXT(");\n");
	if (bBoats) C += TEXT("if (Stencil > 0.5 && Depth > Front) C.a = 0.0;\n"); else if (bVeil) C += TEXT("if (Veil > 0.5 && Depth > Front + 20.0) C.a = 0.0;\n");
	C += bClear ? TEXT("clip(C.a - 0.1); return MCScreen(C.rgb, C.a);") : bPlain ? TEXT("if (VCA < 0.002 && Cutout > 0.3) C.a = 1.0; return MCScreen(C.rgb, C.a + 0.5 - Cutout);") : TEXT("return MCScreen(C.rgb, C.a + 0.5 - Cutout);"); // land without holes says so with an alpha of nothing
	FMCGraph G(NameOf(How), How & Glows ? BLEND_Additive : bClear ? BLEND_Translucent : BLEND_Masked, (How & TwoSided) != 0, C); G.M->OpacityMaskClipValue = 0.5f; G.M->bDisableDepthTest = (How & Through) != 0; G.M->AllowTranslucentCustomDepthWrites = bBoats && bClear; G.M->SetUsageByFlag(MATUSAGE_VirtualHeightfieldMesh, true); // the mark of the vertex factories of module MCTerrainGpu
	auto* Lit = G.Hlsl(TEXT("return MCLightOf(EnvTex, L);"), CMOT_Float3); G.Coord(TEXT("L"), 1, Lit); G.Picture(TEXT("EnvTex"), MCEnvTexture(), nullptr, Lit); auto* Between = G.Node<UMaterialExpressionVertexInterpolator>(); Between->Input.Expression = Lit; G.Give(TEXT("Light"), Between); // once a corner
	G.Coord(TEXT("UV"), 0); G.Coord(TEXT("UV2"), 2); if (bLand) G.Coord(TEXT("UV3"), 3); G.Ink(); G.Place(); G.Picture(TEXT("Atlas"), Any); G.Picture(TEXT("EnvTex"), MCEnvTexture()); if (bPlain) G.Picture(TEXT("SkyTex"), MCSkyTexture()); G.Number(TEXT("Terrain")); G.Number(TEXT("TexFilter")); if (!bClear) G.Number(TEXT("Cutout"), 0.5f);
	if (bVeil) G.Number(TEXT("Veil")); if (bBoats || bVeil) { G.Scene(TEXT("Front"), PPI_CustomDepth); G.Depth(); } if (bBoats) G.Scene(TEXT("Stencil"), PPI_CustomStencil); return G.Done();
}
#endif
UMaterial* Base(uint8 How, UTexture2D* Any)
{
	if (How & (NotInBoats | Fades)) if (IConsoleVariable* V = IConsoleManager::Get().FindConsoleVariable(TEXT("r.CustomDepth")); V && V->GetInt() != 3) V->Set(3, ECVF_SetByCode); // with stencil
#if WITH_EDITOR
	static UMaterial* All[64] = {}; if (!All[How]) All[How] = Build(How, Any); return All[How];
#else
	return MCMat::Baked(*NameOf(How));
#endif
}
}

UMaterialInterface* MCMakeWorldMaterial(const TCHAR* Name, UTexture2D* Picture, bool bClear, bool bTwoSided, bool bFades, bool bBehindBoats, bool bThrough, bool bGlows)
{
	UMaterial* B = Picture ? Base((bClear ? Clear : 0) | (bTwoSided ? TwoSided : 0) | (bFades ? Fades : 0) | (bBehindBoats ? NotInBoats : 0) | (bThrough ? Through : 0) | (bGlows ? Glows : 0), Picture) : nullptr; if (!B) return nullptr; UMaterialInstanceDynamic* I = MCMat::Use(B, GetTransientPackage(), MakeUniqueObjectName(GetTransientPackage(), UMaterialInstanceDynamic::StaticClass(), FName(Name))); I->SetTextureParameterValue(TEXT("Atlas"), Picture); I->AddToRoot(); return I;
}
UMaterialInterface* MCTerrainMaterial(int32 Kind)
{
	static UMaterialInterface* Two[2] = {}; UMaterialInterface*& M = Two[Kind != 0]; if (!M) if (UTexture2D* T = MCLoadBlockAtlas()) { M = MCMakeWorldMaterial(Kind ? TEXT("MC_ClearLand") : TEXT("MC_Land"), T, Kind != 0, false, false, Kind != 0); if (auto* I = Cast<UMaterialInstanceDynamic>(M)) { I->SetScalarParameterValue(TEXT("Terrain"), 1); I->SetScalarParameterValue(TEXT("TexFilter"), MCTexFilterValue()); } } return M;
}
UMaterialInterface* MCCrackMaterial(UTexture2D* Sheet)
{
	if (!Sheet) return nullptr;
#if WITH_EDITOR
	static UMaterial* B = nullptr; if (!B) { FMCGraph G(TEXT("MC_DestroyMat"), BLEND_Modulate, true, TEXT("const float4 C = MCPixel(DestroyTex, frac(UV)); return C.a < 0.1 ? float3(1, 1, 1) : pow(C.rgb * 2.0, 2.2);"), CMOT_Float3); G.M->TranslucencyPass = MTP_BeforeDOF; /* into the picture itself: after it, with the smoothing of FABULOUS and ULTRA, the engine leaves this blend out */ G.Coord(TEXT("UV"), 0); G.Picture(TEXT("DestroyTex"), Sheet); B = G.Done(); }
#else
	UMaterial* B = MCMat::Baked(TEXT("MC_DestroyMat"));
#endif
	UMaterialInstanceDynamic* I = MCMat::Use(B); if (I) { I->SetTextureParameterValue(TEXT("DestroyTex"), Sheet); I->AddToRoot(); } return I;
}
UMaterialInterface* MCBlockCracks() { static UMaterialInterface* M = nullptr; if (!M) M = MCCrackMaterial(MCLoadSheet(TEXT("mcdestroy"))); return M; }

float MCTexFilterValue() { const int32 Way = (int32)GMCOptions.Get(TEXT("textureFiltering")); if (Way < 2) return (float)Way; const int32 Bit = FMath::Clamp((int32)GMCOptions.Get(TEXT("maxAnisotropyBit")), 0, 4); return Bit ? (float)(1 << Bit) : 0; }
void MCApplyTextureFiltering() { for (const int32 K : { 0, 1 }) if (auto* I = Cast<UMaterialInstanceDynamic>(MCTerrainMaterial(K))) I->SetScalarParameterValue(TEXT("TexFilter"), MCTexFilterValue()); }
