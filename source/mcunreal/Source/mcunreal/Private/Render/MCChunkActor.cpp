#include "MCChunkActor.h"
#include "MCMem.h"
#include "MCMat.h"
#include "Render/MCLook.h"
#include "Render/MCHidden.h"
#include "Render/MCSectionGraph.h" // MCView_CullFrustum
#include <atomic>
#include "Async/Async.h"
#include "MCTerrainGpu.h"
#include "Render/MCAtlasLayout.h"
#include "UObject/UObjectIterator.h"
#include "World/MCBlockFx.h"
#include "World/MCBlockEmit.h"
#include "World/MCModels.h" // Q430: FMCModelStore baked quads + position seed for the destroy overlay
#include "Entity/MCModelDraw.h"
#include "MCUnreal.h"
#include "Components/SceneComponent.h"
#include "ProceduralMeshComponent.h"
#include "EngineUtils.h"
#include "World/MCWorldManager.h"
#include "Materials/MaterialExpressionPixelDepth.h"
#include "Materials/MaterialExpressionSceneTexture.h"
#include "Materials/MaterialExpressionTextureObjectParameter.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialExpressionTextureObject.h"
#include "Materials/MaterialExpressionTextureCoordinate.h"
#include "Materials/MaterialExpressionVertexInterpolator.h"
#include "Materials/MaterialExpressionWorldPosition.h"
#include "Materials/MaterialExpressionCustom.h"
#include "Render/MCEnvTexture.h"
#include "Render/MCSkyRenderer.h" // MCSkyHlsl
#include "Materials/Material.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialExpression.h"
#include "Materials/MaterialExpressionTextureSampleParameter2D.h"
#include "Materials/MaterialExpressionVertexColor.h"
#include "Materials/MaterialExpressionMultiply.h"
#include "Materials/MaterialExpressionScalarParameter.h"
#include "Materials/MaterialExpressionPower.h" // VIS4 JOB B: Emissive = (Tex*VC)^2.2 gamma encode
#include "Materials/MaterialExpressionComponentMask.h"
#include "Materials/MaterialExpressionConstant4Vector.h"
#include "Materials/MaterialExpressionConstant.h"
#include "UObject/SoftObjectPath.h"
#include "UObject/Package.h" // UPackage complete type: GetTransientPackage() -> UObject* conversion for NewObject/MakeUniqueObjectName
#include "UObject/UnrealType.h"
#include "MaterialDomain.h" // UE 5.9: EMaterialDomain (MD_Surface) moved here; Materials/Material.h only forward-declares it
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Engine/Texture2D.h"
#include "ImageUtils.h"
#include "GameFramework/PlayerController.h"
#include "Camera/PlayerCameraManager.h"
#include "World/MCBlockRegistry.h"
#include "Player/MCOptions.h" // Q261: GMCOptions.Get("chunkSectionFadeInTime")
#include "Render/MCTextureUtil.h"
#include "Util/MCLogThrottle.h" // PERF JOB 1: MCSetSectionMesh rate-limit
#include "Algo/Sort.h" // Q347: Algo::StableSort (Java IntArrays.mergeSort is stable, VertexSorting.java:30)

static TSet<TWeakObjectPtr<AMCChunkActor>> WithSpecials; // chunks with block entities (DrawAllSpecials)
float MCTexFilterValue();

// TEXA4 T2 bisect cvar: which node feeds EmissiveColor on the block material.
// 0 = Mul(atlas RGBA, vertexColor RGB) — the run-41 suspect that rendered pure grey (VC dropped,
//     Tex*white); retested now that MCTextureUtil may have fixed the black-sampler root cause.
// 1 = VertexColor DIRECTLY — the run-41 proven fallback (screen == baked tint*light*shade*AO).

// MESHPOL Job 3 — mc.render.animtex cvar (task card): 1 = animated atlas tiles on (default),
// 0 = frozen at mesher-baked frame 0. Mechanism: CPU UV-offset table per tile per frame —
// AnimateTiles rewrites UV0 and re-uploads the mesh section; NO texture re-upload (the atlas
// strip frames all live in the one mcatlas.png, addressed via GMCAtlas::GAtlasFrameUV).
// Global clock = vanilla tick rate 20 tps: Ticks = WorldTimeSeconds * 20,
// Frame = (Ticks / FrameTime) % FrameCount (existing AnimateTiles, MCChunkActor.cpp).
// mcmeta values cited from client-26.4.jar (packed into GMCAtlas::GAtlasAnims,
// MCAtlas.generated.h): water_still.png.mcmeta {"animation":{"frametime":2}} ->
// {FrameCount=32, FrameTime=2} (:3001); lava_still.png.mcmeta frametime=2 + explicit frames ->
// {FrameCount=38, FrameTime=2} (:3002); fire_0.png.mcmeta explicit frames list, no frametime ->
// vanilla default :2843
static TAutoConsoleVariable<int32> CVarMCAnimTex(
	TEXT("mc.render.animtex"), 1,
	TEXT("Animated atlas tiles (water/lava/fire UV frame stepping at 20 tps from mcmeta frametime/frames). 1=on, 0=frozen."));

namespace
{
	// Shared runtime atlas texture + materials (created once per process).
	// TEXA4 T2: material caches are now indexed by mc.mat.wire (0=Mul, 1=VC-direct) so both
	// wirings can be compared within one run by flipping the cvar before the first chunk meshes.
	UTexture2D* GAtlasTexture = nullptr;
	UMaterialInterface* GDebugRedMaterial = nullptr;

	UTexture2D* GetAtlasTexture()
	{
		// WORLD GW1: the cache is a raw static pointer invisible to GC. A transient-package
		// texture/material whose last UPROPERTY reference (a chunk PMC's material slot) dies with
		// a culled actor is collected, leaving the cache dangling -> SetSectionMesh AVs at
		// Mesh->SetMaterial (observed 2026-12-20 14:41 + 17:24, EXCEPTION_ACCESS_VIOLATION
		// 0x22260 = offset into the freed UMaterial). Validate + rebuild if stale.
		if (GAtlasTexture) return IsValid(GAtlasTexture) ? GAtlasTexture : (GAtlasTexture = nullptr);
		// TEXA4 T1/T2: atlas now goes through MCTextureUtil (mc.tex.path selects the creation
		// path; default A = CreateTransient + props BEFORE manual BulkData mip0 fill +
		// UpdateResource — the run-28 black-sampler suspect was props-AFTER-import with no
		// second UpdateResource). SRGB=1 -> hardware sRGB decode on sample (T3 color pipeline).
		GAtlasTexture = MCLoadBlockAtlas();
		if (GAtlasTexture)
		{
			// WORLD GW1: root the process-lifetime shared atlas (see GetAtlasTexture cache comment).
			GAtlasTexture->AddToRoot();
			const bool bDimMatch = (GAtlasTexture->GetSizeX() == GMCBlockRegistry.AtlasW && GAtlasTexture->GetSizeY() == GMCBlockRegistry.AtlasH);
			UE_LOG(LogMCUnreal, Log, TEXT("ChunkAtlas loaded via MCTextureUtil: %dx%d (registry %dx%d, match=%d)"),
				GAtlasTexture->GetSizeX(), GAtlasTexture->GetSizeY(),
				GMCBlockRegistry.AtlasW, GMCBlockRegistry.AtlasH, bDimMatch ? 1 : 0);
		}
		return GAtlasTexture;
	}

	// core/terrain.vsh + terrain.fsh: texture x vertex colour x lightmap in raw sRGB values, then fog. The lightmap and fog come live from
	// MCEnvTexture, so time, weather and dimension never touch a mesh. Output is pow 2.2, the inverse of the project's display curve.
	enum { BM_Solid = 0, BM_Liquid = 1, BM_Semi = 2 };
#if WITH_EDITOR
	template <class T> T* AddNode(UMaterial* M) { T* E = NewObject<T>(M); M->GetEditorOnlyData()->ExpressionCollection.AddExpression(E); return E; }
	void AddInput(UMaterialExpressionCustom* C, const TCHAR* Name, UMaterialExpression* E, int32 Out = 0) { FCustomInput I; I.InputName = Name; I.Input.Expression = E; I.Input.OutputIndex = Out; C->Inputs.Add(I); }
	UMaterialExpression* TexNode(UMaterial* M, UTexture2D* T, const TCHAR* Slot) { auto* E = AddNode<UMaterialExpressionTextureObjectParameter>(M); E->ParameterName = Slot; E->Texture = T; E->SamplerType = T->SRGB ? SAMPLERTYPE_Color : SAMPLERTYPE_LinearColor; return E; }

#endif

	UMaterialInterface* GMCBlockMats[3] = {};

	UMaterialInterface* GetBlockMaterial(int32 Kind)
	{
		if (!GMCBlockMats[Kind] && GetAtlasTexture()) { static const TCHAR* Names[3] = { TEXT("MC_SolidMat"), TEXT("MC_LiquidMat"), TEXT("MC_SemiMat") }; GMCBlockMats[Kind] = MCMakeWorldMaterial(Names[Kind], GetAtlasTexture(), Kind != BM_Solid, false, false, Kind != BM_Solid); if (auto* D = Cast<UMaterialInstanceDynamic>(GMCBlockMats[Kind])) { D->SetScalarParameterValue(TEXT("Terrain"), 1.0f); D->SetScalarParameterValue(TEXT("TexFilter"), MCTexFilterValue()); } } // Q394: TexFilter from options.textureFiltering, set like Terrain
		return GMCBlockMats[Kind];
	}

	// P2 render-black bisection: plain runtime unlit red material (no texture, no vertex color).
	// If a debug cube with this material renders while chunk meshes stay black, the problem is
	// in the atlas/mesh path; if it is black too, runtime material rendering itself is broken.
	UMaterialInterface* GetDebugRedMaterial()
	{
		if (GDebugRedMaterial) return GDebugRedMaterial;
#if WITH_EDITOR
		UMaterial* Mat = NewObject<UMaterial>(GetTransientPackage(), FName(TEXT("MC_DebugRedMat")));
		Mat->MaterialDomain = MD_Surface;
		Mat->SetShadingModel(MSM_Unlit);
		Mat->BlendMode = BLEND_Opaque;
		Mat->TwoSided = true;
		UMaterialExpressionConstant4Vector* C = NewObject<UMaterialExpressionConstant4Vector>(Mat);
		C->Constant = FLinearColor(1.0f, 0.0f, 0.0f, 1.0f);
		Mat->GetEditorOnlyData()->ExpressionCollection.AddExpression(C);
		if (FExpressionInput* Base = Mat->GetExpressionInputForProperty(MP_BaseColor))
		{
			Base->Expression = C;
			Base->OutputIndex = 0;
		}
		// Run-40: unlit materials take their final color from EmissiveColor only
		// (BasePassPixelShader.usf:1342-1356/1662/1723) — wire the constant here too, else the
		// debug cube renders black-on-black and "proves" nothing.
		if (FExpressionInput* Em = Mat->GetExpressionInputForProperty(MP_EmissiveColor))
		{
			Em->Expression = C;
			Em->OutputIndex = 0;
		}
		Mat->PreEditChange(nullptr);
		FPropertyChangedEvent Ev(nullptr);
		Mat->PostEditChangeProperty(Ev);
		Mat->AddToRoot(); // WORLD GW1: rooted shared debug material.
		GDebugRedMaterial = Mat;
		UE_LOG(LogMCUnreal, Log, TEXT("P2 diag: runtime red debug material built (unlit opaque)"));
#endif
		return GDebugRedMaterial;
	}

	// ---- MESHPOL Job 2: destroy-stage crack overlay (mcdestroy.png + MC_DestroyMat) ----
	// Texture: Content/MCUnreal/Textures/mcdestroy.png — 160x16 RGBA strip packing vanilla
	// destroy_stage_0..9.png (16x16 each; Tools/meshpol_destroy.py extracts them from
	// client-26.4.jar assets/minecraft/textures/block/destroy_stage_N.png; stage count 10 per
	// ModelBakery.java:50-66 DESTROY_STAGE_COUNT). Tile n at U in [n/10,(n+1)/10].
	// Rows flipped like MCLoadBlockAtlas (V=0 = image bottom); SRGB=1 hardware decode
	// (bEotf=false) — the destroy PNGs are sRGB-encoded grays (stage0 crack pixels
	// (61,61,61)/(155,155,155) alpha 255, background white alpha 1).
	UTexture2D* GDestroyTexture = nullptr;
	UMaterialInterface* GDestroyMaterial = nullptr;

	UTexture2D* GetDestroyTexture()
	{
		if (GDestroyTexture) return IsValid(GDestroyTexture) ? GDestroyTexture : (GDestroyTexture = nullptr);
		const FString Path = FPaths::Combine(FPaths::ProjectContentDir(), TEXT("MCUnreal/Textures/mcdestroy.png"));
		TArray<uint8> Png;
		if (!FFileHelper::LoadFileToArray(Png, *Path))
		{
			UE_LOG(LogMCUnreal, Warning, TEXT("MESHPOL: mcdestroy.png not found at %s (run Tools/meshpol_destroy.py) — destroy overlay disabled"), *Path);
			return nullptr;
		}
		int32 W = 0, H = 0;
		TArray<uint8> BGRA;
		if (!MCDecodePngToBGRA(Png, W, H, BGRA))
		{
			UE_LOG(LogMCUnreal, Warning, TEXT("MESHPOL: mcdestroy.png decode failed"));
			return nullptr;
		}
		// Row flip: PNG is top-down, UE buffer row 0 samples at V=0 (MCLoadBlockAtlas convention).
		TArray<uint8> Flipped;
		Flipped.SetNumUninitialized(W * H * 4);
		const int64 RowBytes = (int64)W * 4;
		for (int32 r = 0; r < H; ++r)
			FMemory::Memcpy(Flipped.GetData() + (int64)r * RowBytes, BGRA.GetData() + (int64)(H - 1 - r) * RowBytes, (size_t)RowBytes);
		GDestroyTexture = MCCreateTextureFromBGRA(TEXT("mcdestroy"), MCVecTexPathFromCVar(), Flipped.GetData(), W, H, /*bEotf=*/false, &Png);
		if (GDestroyTexture)
		{
			UE_LOG(LogMCUnreal, Log, TEXT("MESHPOL: mcdestroy texture %dx%d SRGB=%d (10 stages, strip U=n/10)"), W, H, (int32)GDestroyTexture->SRGB);
		}
		return GDestroyTexture;
	}

	UMaterialInterface* GetDestroyMaterial()
	{
		if (GDestroyMaterial) return IsValid(GDestroyMaterial) ? GDestroyMaterial : (GDestroyMaterial = nullptr);
#if WITH_EDITOR
		UTexture2D* Tex = GetDestroyTexture();
		if (!Tex) return nullptr;
		UMaterial* Mat = NewObject<UMaterial>(GetTransientPackage(), FName(TEXT("MC_DestroyMat")));
		Mat->MaterialDomain = MD_Surface;
		Mat->SetShadingModel(MSM_Unlit);
		Mat->TwoSided = true;
		// Vanilla crumbling blend, cited: RenderPipelines.java:863-889 ColorTargetState
		// BlendFunction(DST_COLOR, SRC_COLOR, ONE, ZERO) = pure multiplicative Dst*Src; UE
		// equivalent BLEND_Modulate (EngineTypes.h:252 rename of BLEND_Multiplicative) with
		// blend state CW_RGB, BO_Add, BF_DestColor, BF_Zero (TranslucentRendering.cpp:2712-2717)
		// = Result.rgb = Dst.rgb * Src.rgb, alpha untouched. Vanilla's rendertype_crumbling.fsh
		// (jar assets/minecraft/shaders/core/) does color = texture * vertexColor with
		// if (color.a < 0.1) discard: the destroy PNG backgrounds are WHITE with alpha=1
		// (verified Tools/meshpol_destroy.py: stage0 = 252 px white-a1 + crack px a255), so
		// white*Dst = Dst = identity — the discard has no UE equivalent and needs none.
		// Vertex colors are white (full bright: SubmitNodeCollection.java:361-374 lightCoords
		// FULL_BRIGHT), so texture*vertexColor == texture here; Emissive = Tex.rgb directly.
		Mat->BlendMode = BLEND_Modulate; Mat->TranslucencyPass = MTP_BeforeDOF; /* into the picture itself: after it, with the smoothing of FABULOUS and ULTRA (TSR), the engine leaves this blend out and no cracks were seen */
		UMaterialExpressionTextureSampleParameter2D* TexS = NewObject<UMaterialExpressionTextureSampleParameter2D>(Mat);
		TexS->ParameterName = TEXT("DestroyTex");
		TexS->Texture = Tex;
		TexS->SamplerType = Tex->SRGB ? SAMPLERTYPE_Color : SAMPLERTYPE_LinearColor;
		// VIS4 JOB B: Emissive = pow(Tex.rgb, 2.2) — the destroy stage multiplies the scene
		// (BLEND_Modulate), and the gamma-only tonemap applies pow(1/2.2) at the end, so the
		// screen shows Dst_screen * Tex_byte/255 exactly (vanilla rendertype_crumbling.fsh
		// color = texture * vertexColor on raw sRGB bytes; white bg = identity).
		// DST_COLOR, SRC_COLOR = src * dst + dst * src: the picture counts twice (dark lines 0.48, light ones 1.22); alpha < 0.1 is discarded.
		UMaterialExpressionCustom* Pw = NewObject<UMaterialExpressionCustom>(Mat); Pw->OutputType = CMOT_Float3; Pw->Inputs[0].InputName = TEXT("T"); Pw->Inputs[0].Input.Expression = TexS; Pw->Inputs[0].Input.OutputIndex = 5;
		Pw->Code = Tex->SRGB ? TEXT("return T.a < 0.1 ? float3(1, 1, 1) : T.rgb * 4.5948;") : TEXT("return T.a < 0.1 ? float3(1, 1, 1) : pow(T.rgb * 2.0, 2.2);");
		UMaterialExpressionConstant* Opq = NewObject<UMaterialExpressionConstant>(Mat);
		Opq->R = 1.0f;
		UMaterialEditorOnlyData* EditorOnly = Mat->GetEditorOnlyData();
		EditorOnly->ExpressionCollection.AddExpression(TexS);
		EditorOnly->ExpressionCollection.AddExpression(Pw);
		EditorOnly->ExpressionCollection.AddExpression(Opq);
		if (FExpressionInput* Em = Mat->GetExpressionInputForProperty(MP_EmissiveColor))
		{
			Em->Expression = static_cast<UMaterialExpression*>(Pw);
			Em->OutputIndex = 0; // RGB float3 (run-40 lesson: MSM_Unlit final color == Emissive ONLY)
		}
		if (FExpressionInput* Op = Mat->GetExpressionInputForProperty(MP_Opacity))
		{
			Op->Expression = static_cast<UMaterialExpression*>(Opq);
			Op->OutputIndex = 0;
		}
		Mat->PreEditChange(nullptr);
		FPropertyChangedEvent Ev(nullptr);
		Mat->PostEditChangeProperty(Ev);
		Mat->AddToRoot(); // WORLD GW1: rooted process-lifetime material.
		MCMat::Keep(Mat, TEXT("MC_DestroyMat")); GDestroyMaterial = Mat;
		UE_LOG(LogMCUnreal, Log, TEXT("MESHPOL: MC_DestroyMat built (unlit BLEND_Modulate, emissive=pow(Tex.rgb,2.2), IsComplete=%d)"), Mat->IsComplete() ? 1 : 0);
		return GDestroyMaterial;
#else
		if (UMaterialInstanceDynamic* I = MCMat::Use(MCMat::Baked(TEXT("MC_DestroyMat")))) { I->SetTextureParameterValue(TEXT("DestroyTex"), GetDestroyTexture()); I->AddToRoot(); GDestroyMaterial = I; }
		return GDestroyMaterial;
#endif
	}
}


static UMaterial* MCWorldMaterialBase(UTexture2D* Tex, bool bTranslucent, bool bTwoSided, bool bVertexAlpha, bool bMasked, bool bThrough, bool bGlow) // bMasked: hidden behind RenderTypes.waterMask() ; one compiled shader per blend and side mode
{
	const FString Called = FString::Printf(TEXT("MC_World%s%s%s%s%s%s"), bGlow ? TEXT("Glow") : TEXT(""), bThrough ? TEXT("Through") : TEXT(""), bMasked ? TEXT("Water") : TEXT(""), bVertexAlpha ? TEXT("Fading") : TEXT(""), bTranslucent ? TEXT("Translucent") : TEXT("Cutout"), bTwoSided ? TEXT("TwoSided") : TEXT(""));
	if (bMasked || (bTranslucent && bVertexAlpha && !bThrough && !bGlow)) if (IConsoleVariable* V = IConsoleManager::Get().FindConsoleVariable(TEXT("r.CustomDepth"))) V->Set(3, ECVF_SetByCode); // with stencil
#if WITH_EDITOR
	static UMaterial* Bases[64] = {}; UMaterial*& M = Bases[(bTranslucent ? 1 : 0) + (bTwoSided ? 2 : 0) + (bVertexAlpha ? 4 : 0) + (bMasked ? 8 : 0) + (bThrough ? 16 : 0) + (bGlow ? 32 : 0)]; if (M) return M;
	M = NewObject<UMaterial>(GetTransientPackage(), FName(*Called));
		M->MaterialDomain = MD_Surface; M->SetShadingModel(MSM_Unlit); M->BlendMode = bGlow ? BLEND_Additive : bTranslucent ? BLEND_Translucent : BLEND_Masked; M->OpacityMaskClipValue = 0.5f; // bGlow: BlendFunction.ADDITIVE / LIGHTNING
		const bool bVeil = bTranslucent && bVertexAlpha && !bThrough && !bGlow; /* rain, snow and particles (Veil 1) come after water and glass, which write depth in Java: behind them they are not seen. Here that depth is the engine's custom depth */
		M->TwoSided = bTwoSided; M->bDisableDepthTest = bThrough; if (bMasked && bTranslucent) M->AllowTranslucentCustomDepthWrites = true; M->bUseTranslucencyVertexFog = false;

		// sample_lightmap(): bilinear between the 16 x 16 texels, evaluated per vertex like terrain.vsh.
		auto* L = AddNode<UMaterialExpressionCustom>(M); L->OutputType = CMOT_Float3; L->Inputs.Reset();
		L->Code = TEXT("if (LightUV.x > 300.0) return float3(1, 1, 1);\nfloat2 P = clamp(LightUV * (16.0 / 255.0), 0.0, 15.0); int2 A = int2(P), B = min(A + 1, 15); float2 F = P - A;\n"
			"return lerp(lerp(EnvTex.Load(int3(A.x, A.y, 0)).rgb, EnvTex.Load(int3(B.x, A.y, 0)).rgb, F.x), lerp(EnvTex.Load(int3(A.x, B.y, 0)).rgb, EnvTex.Load(int3(B.x, B.y, 0)).rgb, F.x), F.y);");
		auto* UV1 = AddNode<UMaterialExpressionTextureCoordinate>(M); UV1->CoordinateIndex = 1;
		AddInput(L, TEXT("LightUV"), UV1); AddInput(L, TEXT("EnvTex"), TexNode(M, MCEnvTexture(), TEXT("EnvTex")));
		auto* Interp = AddNode<UMaterialExpressionVertexInterpolator>(M); Interp->Input.Expression = L;

		// terrain.fsh calculateFinalColor: with improved fog the far end of the fog (and a chunk that fades in) is the sky behind the pixel, not the fog colour
		UTexture2D* SkyT = !bVertexAlpha && !bThrough && !bGlow ? MCSkyTexture() : nullptr;
		const FString FogCode = SkyT ? FString(TEXT("float4 F0 = EnvTex.Load(int3(0,16,0)), F1 = EnvTex.Load(int3(1,16,0));\nfloat Sph = length(D), Cyl = max(length(D.xz), abs(D.y));\n"
			"float EnvV = saturate((Sph - F1.x) / max(F1.y - F1.x, 1e-4)), FarV = saturate((Cyl - F1.z) / max(F1.w - F1.z, 1e-4)), FogV = max(EnvV, FarV), BackV = max(smoothstep(0.9, 1.0, EnvV), FarV);\nfloat3 Back = F0.rgb;\n"
			"[branch] if (Terrain > 0.5 && (BackV > 0.0 || FadeVis < 1.0) && EnvTex.Load(int3(2,16,0)).w > 0.5) { float3 SkyDir = normalize(D), SkyC; { float3 D = SkyDir, Star = 0;\n")) + MCSkyHlsl()
			+ TEXT("SkyC = C; } const float3 CloudDir = SkyDir; const float From = Sph;\n") + MCCloudFogHlsl() + TEXT(" Back = SkyC; }\nC.rgb = lerp(Back, lerp(C.rgb, lerp(F0.rgb, Back, BackV), FogV), FadeVis);\n")
			: FString(MCENV_HLSL_FOG) + TEXT("C.rgb = lerp(F0.rgb, C.rgb, FadeVis);\n");
		auto* C = AddNode<UMaterialExpressionCustom>(M); C->OutputType = CMOT_Float4; C->Inputs.Reset(); if (SkyT) AddInput(C, TEXT("SkyTex"), TexNode(M, SkyT, TEXT("SkyTex")));
		C->Code = FString(!bVertexAlpha ? TEXT("UV += UV2;\n") : TEXT("UV += UV2; if (UV.y < 0.0 || UV.y > 1.0) UV.y = frac(UV.y); if (UV.x < 0.0 || UV.x > 1.0) UV.x = frac(UV.x);\n")) + FString(TEXT("uint W, H; Atlas.GetDimensions(W, H);\nfloat2 TS = float2(W, H); float4 C;\n"
			"#if PIXELSHADER\nif (Terrain > 0.5) { float2 du = ddx(UV), dv = ddy(UV), S = max(sqrt(du * du + dv * dv), 1e-9), T = UV * TS, Ctr = round(T) - 0.5;\n" // texture_sampling.glsl sampleNearest()
			"float2 NUV = (Ctr + saturate((T - Ctr - 0.5) / (TS * S) + 0.5)) / TS; C = Atlas.SampleGrad(AtlasSampler, NUV, du, dv);\n"
			"if (TexFilter > 1.5) { float La = length(du * TS), Lb = length(dv * TS), Mx = max(La, Lb), Mn = max(max(min(La, Lb), Mx / TexFilter), 1.0), N = clamp(ceil(Mx / Mn), 1.0, TexFilter), Lod = log2(Mn); float2 Mj = La > Lb ? du : dv;\n" // anisotropic: sampleNearest() with a sampler of maxAnisotropy = TexFilter; the sampler of an Unreal texture cannot be set per option, so its N probes along the long axis are taken here
			"C = 0; for (float i = 0; i < N; i += 1.0) C += Atlas.SampleLevel(AtlasSampler, NUV + Mj * ((i + 0.5) / N - 0.5), Lod); C /= N; }\n"
			"else if (TexFilter > 0.5) { float Mp = min(1.0 / TS.x, 1.0 / TS.y), Bf = smoothstep(Mp, Mp * 2.0, max(S.x, S.y)); if (Bf > 0.0) { float Me = max(0.0, log2(max(sqrt(length(du) * length(dv)), 1e-9) / Mp)), Lo = floor(Me);\n" // texture_sampling.glsl sampleRGSS()
			"const float2 Of[4] = { float2(0.125, 0.375), float2(-0.125, -0.375), float2(0.375, -0.125), float2(-0.375, 0.125) }; float4 Cl = 0, Ch = 0;\n"
			"for (int i = 0; i < 4; ++i) { float2 Su = UV + Of[i] / TS; Cl += Atlas.SampleLevel(AtlasSampler, Su, Lo); Ch += Atlas.SampleLevel(AtlasSampler, Su, Lo + 1.0); } C = lerp(C, lerp(Cl, Ch, frac(Me)) * 0.25, Bf); } }\n"
			"%e } else\n#endif\n"
			"C = Atlas.Load(int3(min(int2(frac(UV) * TS), int2(TS) - 1), 0)); %s\nfloat3 D = float3(Rel.x, Rel.z, Rel.y) * 0.01;\n")).Replace(TEXT("%e"), bTranslucent ? TEXT("") : TEXT("{ const float Ea = length(du * TS), Eb = length(dv * TS), Em = max(Ea, Eb); if (Em >= 3.0 && Em >= min(Ea, Eb) * 6.0) C.a = min(C.a, Atlas.SampleLevel(AtlasSampler, (floor(UV * TS) + 0.5) / TS, 0).a); }")) /* plants seen from the edge: MCLit.ush MCEdgeOn */ .Replace(TEXT("%s"), bVertexAlpha ? TEXT("C *= float4(VC.rgb * Light, VCA);") : TEXT("C.rgb = (VCA < 0.1 ? lerp(float3(1, 1, 1), C.rgb * VC.rgb, 1.0 - VCA * 12.75) : lerp(float3(1, 0, 0), C.rgb * VC.rgb, VCA)) * Light;")) + FogCode + (bMasked ? TEXT("if (Stencil > 0.5 && PixDepth > MaskDepth) C.a = 0.0;\n") : bVeil ? TEXT("if (Veil > 0.5 && PixDepth > MaskDepth + 20.0) C.a = 0.0;\n") : TEXT("")) + (!bTranslucent && !bVertexAlpha ? TEXT("if (VCA < 0.002 && Cutout > 0.3) C.a = 1.0;\n") : TEXT("")) + (bTranslucent ? TEXT("clip(C.a - 0.1);\nreturn float4(pow(max(C.rgb, 0.0), 2.2), C.a);") : TEXT("return float4(pow(max(C.rgb, 0.0), 2.2), C.a + 0.5 - Cutout);")); // Q261: terrain.fsh mixes ChunkVisibility with the fog colour (F0.rgb, MCEnvTexture.h:18); FadeVis = 1 after the fade = identity. Vertex alpha 0 on terrain (Cutout 0.5; entities use 0.1 and keep 255 as their normal value) = fast leaves skip the mask test (SOLID variant hasAlphaCutout=false, TerrainRenderPipelineVariant.java:17-18); clip 0.1 = TRANSLUCENT alphaCutoutThreshold (TerrainRenderPipelineVariant.java:23-25)
		if (!bTranslucent) { auto* Cut = AddNode<UMaterialExpressionScalarParameter>(M); Cut->ParameterName = TEXT("Cutout"); Cut->DefaultValue = 0.5f; AddInput(C, TEXT("Cutout"), Cut); } // terrain 0.5, entities 0.1 (RenderPipelines.ALPHA_CUTOUT_THRESHOLD_*)
		auto* TerrP = AddNode<UMaterialExpressionScalarParameter>(M); TerrP->ParameterName = TEXT("Terrain"); TerrP->DefaultValue = 0.0f; AddInput(C, TEXT("Terrain"), TerrP); // 1 = the block atlas with its levels (terrain.fsh)
		auto* TexFP = AddNode<UMaterialExpressionScalarParameter>(M); TexFP->ParameterName = TEXT("TexFilter"); TexFP->DefaultValue = 0.0f; AddInput(C, TEXT("TexFilter"), TexFP); // Q394: options.textureFiltering 0 none, 1 RGSS, 2 anisotropic (TextureFilteringMethod.java:10-12), set like Terrain by GetBlockMaterial / MCApplyTextureFiltering
		auto* FadeP = AddNode<UMaterialExpressionScalarParameter>(M); FadeP->ParameterName = TEXT("FadeVis"); FadeP->DefaultValue = 1.0f; AddInput(C, TEXT("FadeVis"), FadeP); // Q261: chunk fade-in visibility, 1 = fully faded in
		auto* WP = AddNode<UMaterialExpressionWorldPosition>(M); WP->WorldPositionShaderOffset = WPT_CameraRelative;
		AddInput(C, TEXT("UV"), AddNode<UMaterialExpressionTextureCoordinate>(M)); { auto* T2 = AddNode<UMaterialExpressionTextureCoordinate>(M); T2->CoordinateIndex = 2; AddInput(C, TEXT("UV2"), T2); } auto* VCol = AddNode<UMaterialExpressionVertexColor>(M); AddInput(C, TEXT("VC"), VCol); AddInput(C, TEXT("VCA"), VCol, 4); AddInput(C, TEXT("Light"), Interp); AddInput(C, TEXT("Rel"), WP);
		if (bVeil) { auto* Vp = AddNode<UMaterialExpressionScalarParameter>(M); Vp->ParameterName = TEXT("Veil"); Vp->DefaultValue = 0.0f; AddInput(C, TEXT("Veil"), Vp); }
		if (bMasked || bVeil)
		{
			auto Scene = [&](ESceneTextureId Id) { auto* S = AddNode<UMaterialExpressionSceneTexture>(M); S->SceneTextureId = Id; auto* K = AddNode<UMaterialExpressionComponentMask>(M); K->Input.Expression = S; K->R = 1; K->G = K->B = K->A = 0; return K; };
			AddInput(C, TEXT("MaskDepth"), Scene(PPI_CustomDepth)); if (bMasked) AddInput(C, TEXT("Stencil"), Scene(PPI_CustomStencil)); AddInput(C, TEXT("PixDepth"), AddNode<UMaterialExpressionPixelDepth>(M));
		}
		M->bUsedWithVirtualHeightfieldMesh = true; // the mark of the vertex factories in module MCTerrainGpu: terrain and everything that moves
		if (!bVertexAlpha && !bThrough && !bGlow && (bTranslucent || !bMasked)) // the solid blocks, and the water and glass of far chunks, are also drawn from the memory of the graphics card (module MCTerrainGpu): the flag is that module's mark, TexCoord 3 its fade of new chunks (0 on every other mesh)
		{
			M->bUsedWithVirtualHeightfieldMesh = true; auto* T3 = AddNode<UMaterialExpressionTextureCoordinate>(M); T3->CoordinateIndex = 3; AddInput(C, TEXT("UV3"), T3); C->Code = FString(TEXT("FadeVis *= 1.0 - saturate(UV3.x);\n")) + C->Code;
		}
		auto* AtlasP = AddNode<UMaterialExpressionTextureObjectParameter>(M); AtlasP->ParameterName = TEXT("Atlas"); AtlasP->Texture = Tex; AtlasP->SamplerType = SAMPLERTYPE_LinearColor; AddInput(C, TEXT("Atlas"), AtlasP); AddInput(C, TEXT("EnvTex"), TexNode(M, MCEnvTexture(), TEXT("EnvTex")));
		auto* Rgb = AddNode<UMaterialExpressionComponentMask>(M); Rgb->Input.Expression = C; Rgb->R = Rgb->G = Rgb->B = 1; Rgb->A = 0;
		auto* A = AddNode<UMaterialExpressionComponentMask>(M); A->Input.Expression = C; A->R = A->G = A->B = 0; A->A = 1;
		if (FExpressionInput* I = M->GetExpressionInputForProperty(MP_EmissiveColor)) { I->Expression = Rgb; I->OutputIndex = 0; }
		if (FExpressionInput* I = M->GetExpressionInputForProperty(bTranslucent ? MP_Opacity : MP_OpacityMask)) { I->Expression = A; I->OutputIndex = 0; }
		M->PreEditChange(nullptr); FPropertyChangedEvent Ev(nullptr); M->PostEditChangeProperty(Ev);
		M->AddToRoot(); MCMat::Keep(M, *Called);
		return M;
#else
	return MCMat::Baked(*Called);
#endif
}

UMaterialInterface* MCMakeWorldMaterial(const TCHAR* Name, UTexture2D* Tex, bool bTranslucent, bool bTwoSided, bool bVertexAlpha, bool bMasked, bool bThrough, bool bGlow)
{
	UMaterial* Base = Tex ? MCWorldMaterialBase(Tex, bTranslucent, bTwoSided, bVertexAlpha, bMasked, bThrough, bGlow) : nullptr; if (!Base) return nullptr;
	UMaterialInstanceDynamic* M = MCMat::Use(Base, GetTransientPackage(), MakeUniqueObjectName(GetTransientPackage(), UMaterialInstanceDynamic::StaticClass(), FName(Name)));
	M->SetTextureParameterValue(TEXT("Atlas"), Tex); M->AddToRoot();
	return M;
}

UMaterialInterface* MCTerrainMaterial(int32 Kind) { return GetBlockMaterial(Kind); }
UTexture2D* MCPlain_Atlas() { return GetAtlasTexture(); }

// options.textureFiltering (TextureFilteringMethod.java:10-12) as the TexFilter scalar of the block materials: 0 none, 1 RGSS,
// 2 and up = anisotropic with that many probes (Options.maxAnisotropyValue: 1 << bit; one probe is the plain picture).
float MCTexFilterValue()
{
	const int32 M = (int32)GMCOptions.Get(TEXT("textureFiltering"));
	if (M != 2) return M == 1 ? 1.0f : 0.0f;
	const int32 N = 1 << FMath::Clamp((int32)GMCOptions.Get(TEXT("maxAnisotropyBit")), 0, 4);
	return N > 1 ? (float)N : 0.0f;
}
void MCApplyTextureFiltering()
{
	for (TObjectIterator<UMaterialInstanceDynamic> It; It; ++It) // the fade copies of living chunks too: everything with Terrain 1
	{
		float Terrain = 0.0f;
		if (It->GetScalarParameterValue(FHashedMaterialParameterInfo(TEXT("Terrain")), Terrain) && Terrain > 0.5f) It->SetScalarParameterValue(TEXT("TexFilter"), MCTexFilterValue());
	}
}

UMaterialInterface* GetDebugRedMaterialForP2()
{
	return GetDebugRedMaterial();
}

// Run-39 bisection: expose the real chunk material (atlas * vertex color, masked) for the
// engine-cube reference actor in MCWorldManager.
UMaterialInterface* GetSolidBlockMaterialForP2()
{
	return GetBlockMaterial(BM_Solid);
}

AMCChunkActor::AMCChunkActor()
{
	PrimaryActorTick.bCanEverTick = false;
	SetActorEnableCollision(false);

	SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("SceneRoot"));
	RootComponent = SceneRoot;
}

UProceduralMeshComponent* AMCChunkActor::Need(TObjectPtr<UProceduralMeshComponent>& M, bool bColumn, int32 Priority) // Priority -3: before water and glass, as in Java (FeatureRenderDispatcher.executeTranslucent)
{
	if (M) return M; M = bColumn ? (UProceduralMeshComponent*)NewObject<UMCColumnMeshComponent>(this) : NewObject<UProceduralMeshComponent>(this); M->SetupAttachment(SceneRoot); M->SetCollisionEnabled(ECollisionEnabled::NoCollision); M->TranslucencySortPriority = Priority; M->RegisterComponent(); return M;
}

// Q261: per-chunk material instance of the shared kind material; FadeVis animates per chunk only.
UMaterialInterface* AMCChunkActor::GetFadeMaterial(int32 SectionKind)
{
	if (UMaterialInterface* L = SectionKind ? MCLook_Terrain(3) : nullptr) return L; // the realistic look: glass, ice, slime
	UMaterialInterface* Base = GetBlockMaterial(SectionKind);
	if (bFadeDone || !Base || !IsValid(Base)) return Base; // faded in: every chunk shares one material again
	if (!FadeMats[SectionKind])
	{
		// The shared material is itself a dynamic instance, which cannot be the parent of another one: take its material and copy the values (atlas, cutout).
		FadeMats[SectionKind] = UMaterialInstanceDynamic::Create(Base->GetMaterial(), this);
		if (UMaterialInstance* From = Cast<UMaterialInstance>(Base)) FadeMats[SectionKind]->CopyParameterOverrides(From);
	}
	return FadeMats[SectionKind];
}

// Q261: visibility = elapsed >= fadeDuration ? 1.0 : elapsed/fadeDuration (SectionRenderDispatcher.java:224-227);
// fadeDuration = options chunkSectionFadeInTime in seconds (LevelRenderer.java:814-815 Util.toMillis).
void AMCChunkActor::TickChunkFade()
{
	if (bFadeDone || FadeStartSec < 0.0) return; // stopped once faded: no per-frame cost after the fade
	const double Dur = GMCOptions.Get(TEXT("chunkSectionFadeInTime"));
	const double Elapsed = FPlatformTime::Seconds() - FadeStartSec;
	const float Vis = Elapsed >= Dur ? 1.0f : (float)(Elapsed / (Dur > 0.0 ? Dur : 1.0)); // Dur == 0 -> first branch, no divide
	for (int32 K = 0; K < 3; ++K)
		if (FadeMats[K]) FadeMats[K]->SetScalarParameterValue(TEXT("FadeVis"), Vis);
	if (Vis < 1.0f) return;
	bFadeDone = true;
	UProceduralMeshComponent* const Meshes[3] = { SolidMesh, nullptr, SemiMesh };
	for (int32 K = 0; K < 3; ++K)
	{
		if (UMaterialInterface* Shared = FadeMats[K] ? GetBlockMaterial(K) : nullptr; Shared && Meshes[K] && Meshes[K]->GetNumSections() > 0) Meshes[K]->SetMaterial(0, Shared);
		FadeMats[K] = nullptr;
	}
}

// Q275: visibility = elapsed >= fadeDuration ? 1.0 : elapsed/fadeDuration (SectionRenderDispatcher.java:224-227);
// fadeDuration = options chunkSectionFadeInTime in seconds (LevelExtractor.java:263 Util.toMillis). Never-faded
// chunk (FadeStartSec < 0) counts as 1: Java uploadedTime 0 makes elapsed huge -> 1.0 (:225-226).
float AMCChunkActor::GetChunkVisibility() const
{
	if (FadeStartSec < 0.0 || bFadeDone) return 1.0f; // never faded, or fade finished: no option lookup, no per-frame cost
	const double Dur = GMCOptions.Get(TEXT("chunkSectionFadeInTime"));
	const double Elapsed = FPlatformTime::Seconds() - FadeStartSec;
	return Elapsed >= Dur ? 1.0f : (float)(Elapsed / (Dur > 0.0 ? Dur : 1.0)); // Dur == 0 -> first branch, no divide
}

// Q347: translucent quad sort. Kick off from the per-frame AnimateTiles hook (header :90-92);
// gate = camera entered another block (LevelRenderer.java:1313-1317 blockPosChanged), at most 8
// chunks per frame. Worker sorts the quad centres by DESCENDING squared distance from
// the camera (VertexSorting.java:17 distanceSquared, :30 mergeSort comparator keys[o2] vs keys[o1]
// = descending; farthest drawn first so near faces blend over far ones).
void AMCChunkActor::RequestTranslucentSort(const FVector& CamWorld)
{
	const int32 NumQuads = SemiTris.Num() / 6; // a water quad with a back face counts twice, as in Java
	if (NumQuads == 0 || SemiTris.Num() != NumQuads * 6 || bSortScheduled) return;
	// Java blockPosChanged: resort only when the camera crosses into another block (100 uu).
	const FIntVector CamBlock(FMath::FloorToInt32(CamWorld.X / 100.0f), FMath::FloorToInt32(CamWorld.Y / 100.0f), FMath::FloorToInt32(CamWorld.Z / 100.0f));
	if (CamBlock == LastSortCamBlock) return;
	// Budget: at most 8 sections re-sorted per frame.
	static int32 GSortBudgetFrame = -1;
	static int32 GSortBudgetLeft = 0;
	if (GSortBudgetFrame != GFrameCounter) { GSortBudgetFrame = GFrameCounter; GSortBudgetLeft = 8; }
	if (GSortBudgetLeft <= 0) return; // no budget this frame: LastSortCamBlock stays stale, retried next frame
	--GSortBudgetLeft;
	LastSortCamBlock = CamBlock;
	bSortScheduled = true;
	const uint32 Build = SemiMeshBuild;
	const FVector CamLocal = CamWorld - GetActorLocation(); // actor sits at the chunk origin (header :25-26)
	if (!SortQuads) { bSortScheduled = false; return; } // made by SetChunkMesh
	const FVector3f CamQ((float)(CamLocal.X / 6.25), (float)(CamLocal.Z / 6.25), (float)(CamLocal.Y / 6.25)); // the mapping of SetSectionMesh, back to 16 units per block
	TWeakObjectPtr<AMCChunkActor> Weak(this);
	AsyncTask(ENamedThreads::AnyBackgroundThreadNormalTask, [Weak, Build, CamQ, Quads = SortQuads]() mutable
	{
		const int32 NumQuads = Quads->Centres.Num();
		TArray<int32> Order;
		Order.SetNumUninitialized(NumQuads);
		for (int32 i = 0; i < NumQuads; ++i) Order[i] = i;
		TArray<float> Keys;
		Keys.SetNumUninitialized(NumQuads);
		for (int32 i = 0; i < NumQuads; ++i) Keys[i] = FVector3f::DistSquared(Quads->Centres[i], CamQ);
		// Stable descending sort (Java IntArrays.mergeSort, VertexSorting.java:30).
		Algo::StableSort(Order, [&Keys](int32 A, int32 B) { return Keys[A] > Keys[B]; });
		TArray<int32> NewTris; // MeshData.java:139-147 writeIndices
		NewTris.SetNumUninitialized(NumQuads * 6);
		for (int32 q = 0; q < NumQuads; ++q) FMemory::Memcpy(&NewTris[q * 6], &Quads->Tris[Order[q] * 6], 6 * sizeof(int32));
		AsyncTask(ENamedThreads::GameThread, [Weak, Build, NewTris]() mutable
		{
			if (AMCChunkActor* ChunkActor = Weak.Get()) ChunkActor->ApplyTranslucentSort(Build, MoveTemp(NewTris));
		});
	});
}

void AMCChunkActor::ApplyTranslucentSort(uint32 Build, TArray<int32> NewTris)
{
	bSortScheduled = false;
	if (!IsValid(this)) return;
	if (Build != SemiMeshBuild) return; // mesh rebuilt meanwhile: drop the stale result
	if (NewTris.Num() != SemiTris.Num() || NewTris == SemiTris) return; // same order: nothing to upload
	SemiTris = MoveTemp(NewTris);
	FProcMeshSection* Sec = SemiMesh ? SemiMesh->GetProcMeshSection(0) : nullptr;
	if (!Sec || Sec->ProcIndexBuffer.Num() != SemiTris.Num()) return;
	for (int32 i = 0; i < SemiTris.Num(); ++i) Sec->ProcIndexBuffer[i] = (uint32)SemiTris[i]; // the vertices stay as they are
	SemiMesh->MarkRenderStateDirty();
}

void AMCChunkActor::SetSectionMesh(UProceduralMeshComponent* Mesh, const TArray<FMCVertex>& Verts,
	const TArray<int32>& Tris, int32 SectionKind, const TArray<FVector2D>* UVOverride)
{
	// WORLD GW1: defensive guards — a destroyed/pending-kill actor can hand us a null component,
	// and a stale material cache used to AV here (SetSectionMesh:399, 2026-12-20). Skip + log.
	// 04:31Z recurrence: TickWorld's cull loop Actor->Destroy()es far chunk actors while the
	// remesh queue still holds their keys; a pending-kill actor's TObjectPtr components stay
	// non-null until GC, so the !Mesh guard below misses them and CreateMeshSection AVs inside
	// the engine frame (0x22260). IsValid(this) catches the pending-kill window.
	if (!IsValid(this)) return;
	// VIS2 JOB D: section label for logs (0 solid, 1 liquid, 2 semi/TRANSLUCENT).
	const TCHAR* SecName = SectionKind == 2 ? TEXT("semi") : SectionKind == 1 ? TEXT("liquid") : TEXT("solid");
	if (!Mesh)
	{
		static int32 GMeshSkipNullLogs = 0;
		if (GMeshSkipNullLogs++ < 16)
			UE_LOG(LogMCUnreal, Warning, TEXT("MESH skip: chunk not ready (null mesh component, %s section)"),
				SecName);
		return;
	}
	if (Verts.Num() == 0)
	{
		Mesh->ClearMeshSection(0);
		return;
	}

	TArray<FVector> Positions;
	TArray<FVector> Normals;
	TArray<FVector2D> UV0;
	TArray<FColor> Colors;
	TArray<FProcMeshTangent> Tangents;
	Positions.SetNum(Verts.Num());
	Normals.SetNum(Verts.Num());
	UV0.SetNum(Verts.Num());
	Colors.SetNum(Verts.Num());
	Tangents.SetNum(Verts.Num());
	for (int32 i = 0; i < Verts.Num(); ++i)
	{
		const FMCVertex& V = Verts[i];
		// Mesher space is MC model units (16 per block, y-up): 1 model unit = 1/16 m = 6.25 UE units.
		// MC block-local (x, y-up, z) -> UE local (x*6.25, -z*6.25, y*6.25) => 1 m block = 100 UE.
		// (Was *100 on model units: every block became a 16 m cube.)
		Positions[i] = FVector(V.Pos.X * 6.25f, V.Pos.Z * 6.25f, V.Pos.Y * 6.25f);
		Normals[i] = FVector::UpVector; // unlit material: normals unused
		// Run-27: GMCAtlasUVs bakes V top-down (V = atlasY / H), but the runtime-imported atlas
		// (FImageUtils::ImportBufferAsTexture2D) samples V=0 at the BOTTOM row: the run-26/27 RT
		// showed every face discarded by the masked clip because v=0.725 (stone, PNG row 1485
		// top-down) landed on the empty cell at PNG row 563. Flip V at upload so top-down rect
		// rows map to the bottom-origin V axis (stone v -> 0.275 -> PNG row 1485).
		UV0[i] = UVOverride ? FVector2D((*UVOverride)[i].X, 1.0f - (*UVOverride)[i].Y)
			: FVector2D(V.UV.X, 1.0f - V.UV.Y);
		Colors[i] = V.Color; if (Colors[i].A > 0 && Colors[i].A < 128) Colors[i].A = 255; // marks for the card (MCChunkMesher.cpp MCHang_At)
		Tangents[i] = FProcMeshTangent(1, 0, 0);
	}
	// The vertex buffer keeps texture positions as half floats, one texel of the atlas at best: channel 2 carries the rest,
	// with each quad drawn in by 1/100 texel so that a pixel on its edge never picks the neighbouring sprite (the Java atlas pads its sprites).
	TArray<FVector2D> UV2; UV2.SetNumZeroed(Verts.Num());
	const double AW = 2048.0; const FVector2D Inset(0.01 / MCAtlas().W, 0.01 / MCAtlas().H); // the grid a half float holds exactly below 1
	const bool bQuads = Verts.Num() % 4 == 0;
	for (int32 q = 0; q < Verts.Num(); q += 4)
	{
		FVector2D Mid(0, 0); const int32 K = FMath::Min(4, Verts.Num() - q);
		for (int32 j = 0; j < K; ++j) Mid += UV0[q + j] / K;
		for (int32 j = 0; j < K; ++j)
		{
			const FVector2D Full = UV0[q + j]; FVector2D& B = UV0[q + j];
			B = FVector2D(FMath::RoundToDouble(Full.X * AW) / AW, FMath::RoundToDouble(Full.Y * AW) / AW);
			UV2[q + j] = Full - B;
			if (bQuads) { const FVector2D D = Mid - Full; UV2[q + j] += FVector2D(FMath::Sign(D.X) * FMath::Min(Inset.X, FMath::Abs(D.X)), FMath::Sign(D.Y) * FMath::Min(Inset.Y, FMath::Abs(D.Y))); }
		}
	}
	TArray<FVector2D> UV1, None; UV1.SetNumUninitialized(Verts.Num());
	for (int32 i = 0; i < Verts.Num(); ++i) UV1[i] = FVector2D(Verts[i].BlockLight, Verts[i].SkyLight);
	Mesh->CreateMeshSection(0, Positions, Tris, Normals, UV0, UV1, UV2, None, Colors, Tangents, false);
	if (UMaterialInterface* Mat = GetFadeMaterial(SectionKind)) // Q261: per-chunk instance carrying FadeVis
	{
		// WORLD GW1: IsValid gate — with the rooted cache this should never fire, but a dangling
		// Mat here was the exact AV address 0x22260 crash.
		if (!IsValid(Mat))
		{
			UE_LOG(LogMCUnreal, Warning, TEXT("MESH skip: chunk not ready (invalid block material, %s section)"),
				SecName);
			return;
		}
		Mesh->SetMaterial(0, Mat);
	}
}

void AMCChunkActor::SetChunkMesh(const FMCChunkMeshData& MeshData)
{
	if (!IsValid(this)) return; // pending-kill chunk actor (TickWorld cull vs remesh queue race)
	SolidVerts = MeshData.SolidVerts;
	SolidTris = MeshData.SolidTris;
	SemiVerts = MeshData.SemiVerts;   // VIS2 JOB D: TRANSLUCENT pass
	SemiTris = MeshData.SemiTris;
	// Water is in the same layer as glass (FluidModel.java:29) and is sorted together with it (SectionCompiler.java:126-127).
	const int32 WaterBase = SemiVerts.Num(); SemiVerts.Append(MeshData.LiquidVerts); SemiTris.Reserve(SemiTris.Num() + MeshData.LiquidTris.Num());
	for (const int32 Ix : MeshData.LiquidTris) SemiTris.Add(Ix + WaterBase);
	SortQuads.Reset();
	++SemiMeshBuild; // Q347: in-flight worker sorts with the old Build get dropped in ApplyTranslucentSort
	LastSortCamBlock = FIntVector(INDEX_NONE, INDEX_NONE, INDEX_NONE); // fresh mesh sorts against the current camera on the next tick

	bHasAnimatedTiles = false;
	auto ScanAnimated = [](const TArray<FMCVertex>& Verts)
	{
		for (const FMCVertex& V : Verts)
		{
			if (V.Tile == 0xFFFF) continue;
			const GMCAtlas::FCAtlasAnim* An = GMCBlockRegistry.GetAnim(V.Tile);
			if (An && An->FrameCount > 1) return true;
		}
		return false;
	};
	bHasAnimatedTiles = ScanAnimated(SolidVerts) || ScanAnimated(SemiVerts);

	// PERF JOB 1: chunk-close summary — one line per SetChunkMesh (remesh apply), replacing the
	// per-section MCSetSectionMesh flood (now every-64th in SetSectionMesh). Chunk key derived
	// from the actor location: actors sit at (ChunkX*1600, -ChunkZ*1600, 0).
	{
		const FVector Loc = GetActorLocation();
		const int32 CX = FMath::RoundToInt(Loc.X / 1600.0f);
		const int32 CZ = FMath::RoundToInt(Loc.Y / 1600.0f);
		UE_LOG(LogMCNoise, Log, TEXT("MCSetChunkMesh (%d,%d) solid v=%d t=%d liquid v=%d t=%d semi v=%d t=%d anim=%d (section logs throttled 1/64, n=%d)"),
			CX, CZ, SolidVerts.Num(), SolidTris.Num(), MeshData.LiquidVerts.Num(), MeshData.LiquidTris.Num(),
			MeshData.SemiVerts.Num(), MeshData.SemiTris.Num(),
			bHasAnimatedTiles ? 1 : 0, MCLogThrottle::GetCount(TEXT("MCSetSectionMesh")));
	}

	// Q261: fade starts with the FIRST uploaded mesh; a rebuilt section keeps its upload time and
	// does not fade again (SectionRenderDispatcher.java:325-336 updateUploadTime stamps only when 0).
	if (FadeStartSec < 0.0) FadeStartSec = FPlatformTime::Seconds();
	if (SolidVerts.Num()) Need(SolidMesh, false, 0); if (SemiVerts.Num()) Need(SemiMesh, true, 0);
	if (SolidMesh) SetSectionMesh(SolidMesh, SolidVerts, SolidTris, 0, nullptr);
	if (SemiMesh) SetSectionMesh(SemiMesh, SemiVerts, SemiTris, 2, nullptr); // VIS2 JOB D: TRANSLUCENT pass, water included
	// The mesh components hold the vertices now. Kept here: the number and two samples for F3 and the diagnosis, and what sorting needs (no vertices).
	DebugNum = MeshData.Gpu ? MeshData.Gpu->Quads.Num() * 4 : SolidVerts.Num(); if (SolidVerts.Num()) { DebugFirst = DebugTop = SolidVerts[0]; for (const FMCVertex& V : SolidVerts) if (V.Pos.Y > DebugTop.Pos.Y) DebugTop = V; }
	SolidVerts.Empty(); SolidTris.Empty();
	if (const int32 NumQuads = SemiTris.Num() / 6; NumQuads > 0 && SemiTris.Num() == NumQuads * 6)
	{
		TSharedRef<FSortQuads> Q = MakeShared<FSortQuads>(); Q->Tris = SemiTris; Q->Centres.SetNumUninitialized(NumQuads);
		for (int32 q = 0; q < NumQuads; ++q) { const int32 B = SemiTris[q * 6] / 4 * 4; Q->Centres[q] = (SemiVerts[B].Pos + SemiVerts[B + 2].Pos) * 0.5f; } // MeshData.java:106 decodeQuadCentroids: the middle of corners 0 and 2
		SortQuads = Q;
	}
	SemiVerts.Empty();
	TickChunkFade(); // Q261: sync FadeVis on the fresh per-chunk materials before the next frame draws
	if (MeshData.Specials.Num() || Specials.Num()) WithSpecials.Add(this); Specials = MeshData.Specials; bSpecialDirty = true;
	MCBlockFx::ChunkMeshed(FMath::RoundToInt32(GetActorLocation().X / 1600.0), FMath::RoundToInt32(GetActorLocation().Y / 1600.0), Specials);
}

// P6M build unbreak: the header declares the member GetDestroyMaterial() (:94) but the
// builder lives as a TU-local free function in the anon namespace above (:360), so the
// member was never defined (LNK2019 from SetDestroyOverlay). Thin member wrapper; the
// ::-qualified call picks the anon-namespace builder (class-scope member would recurse).
UMaterialInterface* AMCChunkActor::GetDestroyMaterial()
{
	return ::GetDestroyMaterial();
}

// LevelRenderer.submitBlockDestroyAnimation (:1105-1128): the model parts of the state at the block position, drawn once more with
// the crack picture of the stage projected on their faces. random.setSeed(state.getSeed(pos)) (:1121-1122) is the position seed the
// mesher passes too (MCChunkMesher.cpp:292), so plants and weighted variants pick the same parts as the terrain here. The state
// offset is Java :1119 poseStack.translate(state.getOffset(pos)). Quad emission mirrors MCBlockEmit.cpp:50-67; every quad is drawn
// (BlockModelFeatureRenderer.java:43-51). Blocks drawn by a block entity renderer have no model quads here; MCSpecialBlocks cracks those.
static void MCAppendCrackModel(uint32 State, int32 BX, int32 BY, int32 BZ, int32 Stage, FMCModelMesh& O)
{
	const FMCModelStore& Store = FMCModelStore::Get();
	const FMCRenderState S = Store.State(State);
	const FMCStateModel* M = Store.Model(State); if (!M) return; // states without a model draw nothing (MCBlockEmit.cpp:46)
	TArray<const FMCModelPart*, TInlineAllocator<8>> Parts; Store.Collect(*M, S, BX, BY, BZ, Parts);
	const FVector3f Off = FMCModelStore::Offset(S, BX, BZ); // getOffset, in blocks (MCModels.cpp:195-201)
	static const double N[6][3] = { { 0, -1, 0 }, { 0, 1, 0 }, { 0, 0, -1 }, { 0, 0, 1 }, { -1, 0, 0 }, { 1, 0, 0 } }; // face normals, MCBlockEmit.cpp:51
	FMCPose Ps; Ps.Translate(BX & 15, BY, BZ & 15);
	const int32 V = O.P.Num();
	for (const FMCModelPart* Part : Parts)
	for (const FMCBakedQuad& Q : Part->Quads)
	{
		const int32 Dr = FMath::Min<int32>(Q.Dir, 5); const int32 B = O.P.Num();
		const FVector Nm(N[Dr][0], N[Dr][2], N[Dr][1]); // stored Y/Z-swapped like MCBlockEmit.cpp:65
		for (int32 k = 0; k < 4; ++k)
		{
			const FVector W = Ps.Point(Q.Pos[k * 3] + Off.X, Q.Pos[k * 3 + 1] + Off.Y, Q.Pos[k * 3 + 2] + Off.Z);
			O.P.Add(FVector(W.X, W.Z, W.Y) * 100.0 + Nm * 0.5); // pushed out a little instead of Java's depth bias; along Nm: with Y and Z mixed up only the sides to the east and west got a distance, the others flickered (until 1.0.1)
			O.N.Add(Nm); O.C.Add(FColor::White); // SheetedDecalTextureGenerator.java:38-41 forces white vertex colour
		}
		O.UV.AddZeroed(4); O.T.Append({ B, B + 1, B + 2, B, B + 2, B + 3 });
	}
	MCModel_CrackUV(O, V, Stage); // SheetedDecalTextureGenerator.setNormal (:73-83): crack UV by the dominant axis of the normal, U = stage/10
}

void AMCChunkActor::SetRemoteCracks(const TArray<FMCRemoteCrack>& Cracks)
{
	// Q430: rebuild only when a crack was added, removed or changed stage (TickRemoteCracks pushes the
	// whole per-chunk list every tick, MCWorldManager.cpp:458-481).
	if (Cracks.Num() == RemoteCracks.Num())
	{
		bool bSame = true;
		for (int32 i = 0; i < Cracks.Num(); ++i) if (!(Cracks[i] == RemoteCracks[i])) { bSame = false; break; }
		if (bSame) return;
	}
	RemoteCracks = Cracks;
	RebuildOverlayMesh();
}

// Q240: re-upload overlay section 0 with the local mining block (if any) plus every remote
// crack in this chunk — several blocks crack at the same time (LevelExtractor.java:356-365
// iterates ALL destructionProgress entries per frame).
void AMCChunkActor::RebuildOverlayMesh()
{
	if (OverlayStage == -1 && RemoteCracks.Num() == 0 && !OverlayMesh) return; Need(OverlayMesh, false, -3);
	if (OverlayStage == -1 && RemoteCracks.Num() == 0)
	{
		OverlayMesh->ClearMeshSection(0);
		return;
	}
	const UMCWorldManager* WM = GetWorld() ? GetWorld()->GetSubsystem<UMCWorldManager>() : nullptr; if (!WM) return;
	FMCModelMesh O;
	if (OverlayStage != -1) MCAppendCrackModel(WM->GetStateId(OverlayBX, OverlayBY, OverlayBZ), OverlayBX, OverlayBY, OverlayBZ, OverlayStage, O);
	for (const FMCRemoteCrack& C : RemoteCracks) MCAppendCrackModel(WM->GetStateId(C.X, C.Y, C.Z), C.X, C.Y, C.Z, FMath::Clamp(C.Stage, 0, 9), O);
	if (!O.P.Num()) { OverlayMesh->ClearMeshSection(0); return; }
	OverlayMesh->CreateMeshSection(0, O.P, O.T, O.N, O.UV, O.C, TArray<FProcMeshTangent>(), false);
	if (UMaterialInterface* Mat = GetDestroyMaterial())
	{
		OverlayMesh->SetMaterial(0, Mat);
	}
	static int32 GOverlayLogs = 0;
	if (GOverlayLogs++ < 24)
		UE_LOG(LogMCUnreal, Log, TEXT("MESHPOL destroy overlay: local (%d,%d,%d) stage %d/9 + %d remote cracks"),
			OverlayBX, OverlayBY, OverlayBZ, OverlayStage, RemoteCracks.Num());
}

void AMCChunkActor::SetDestroyOverlay(bool bShow, int32 BX, int32 BY, int32 BZ, int32 Stage)
{
	if (!bShow)
	{
		if (OverlayStage != -1)
		{
			OverlayBX = OverlayBY = OverlayBZ = INDEX_NONE;
			OverlayStage = -1; OverlayState = -1;
			RebuildOverlayMesh(); // remote cracks (if any) stay drawn
		}
		return;
	}
	Stage = FMath::Clamp(Stage, 0, 9);
	// Q430: rebuild only when the block, its state or the stage changes; the interactor drives this
	// every tick while mining. The state id matters because the block under the pick can be replaced
	// (e.g. placed/broken) while the position and stage stay the same.
	const UMCWorldManager* WM = GetWorld() ? GetWorld()->GetSubsystem<UMCWorldManager>() : nullptr; if (!WM) return;
	const int32 State = (int32)WM->GetStateId(BX, BY, BZ);
	if (BX == OverlayBX && BY == OverlayBY && BZ == OverlayBZ && Stage == OverlayStage && State == OverlayState) return;
	OverlayBX = BX; OverlayBY = BY; OverlayBZ = BZ; OverlayStage = Stage; OverlayState = State;
	RebuildOverlayMesh();
}

bool AMCChunkActor::SpecialsHidden()
{
	if (bSpecialDirty) // new ones: their boxes, joined in cells of 4 blocks. They are built in this picture and count as seen
	{
		SpecialBoxes.Reset(); bSpecialBoxes = true; TMap<FIntVector, FBox> Cells;
		for (const FMCSpecialBlock& S : Specials)
		{
			double Down = 0.0, Up = 1.0; switch (S.Kind)
			{
			case EMCSpecial::Chest: Up = 1.6; break; // the open lid
			case EMCSpecial::Banner: Down = 1.0; Up = 2.0; break; case EMCSpecial::EnchantTable: Up = 1.5; break; case EMCSpecial::Lectern: Up = 1.4; break; case EMCSpecial::Sign: Up = 1.1; break;
			case EMCSpecial::Skull: case EMCSpecial::Pot: case EMCSpecial::Bell: break;
			default: bSpecialBoxes = false; break; // beams, portals, flames, mobs in cages, things of packs
			}
			if (!bSpecialBoxes) break; const FVector P(S.X, S.Y, S.Z); Cells.FindOrAdd(FIntVector(S.X >> 2, S.Y >> 2, S.Z >> 2), FBox(ForceInit)) += FBox(P - FVector(0.1, Down, 0.1), P + FVector(1.1, Up, 1.1));
		}
		if (bSpecialBoxes) for (const auto& C : Cells) SpecialBoxes.Add({ C.Value.Min, C.Value.Max }); return false;
	}
	if (!bSpecialBoxes || !SpecialBoxes.Num() || OverlayStage != -1 || RemoteCracks.Num()) return false;
	bool bAll = true; for (int32 i = 0; i < SpecialBoxes.Num(); ++i) bAll &= MCHidden::Is(1ull << 63 | (uint64)GetUniqueID() << 24 | (uint32)i, SpecialBoxes[i].Key, SpecialBoxes[i].Value); return bAll; // all of them are asked, so that the answer is there when the first comes into sight
}

void AMCChunkActor::DrawSpecials(float Partial, const FVector& Cam, const FVector& Fwd)
{
	if (!Specials.Num() && !SpecialSections) return;
	const UMCWorldManager* WM = GetWorld() ? GetWorld()->GetSubsystem<UMCWorldManager>() : nullptr; if (!WM || (!SpecialMesh && !Specials.Num())) return; Need(SpecialMesh, false, -3);
	const FVector C = GetActorLocation() + FVector(800, 800, Cam.Z), To = C - Cam; const double Dist = To.Size2D(); // BlockEntityRenderer.getViewDistance = 64 blocks; a chunk that fades in shows them from 0.3 on (LevelExtractor.java:312)
	// Structure and test instance blocks draw without a look at the view (shouldRenderOffScreen, LevelExtractor.java:334-346), up to 96 blocks and, with the beam of a test, at any distance.
	bool bGlobal = false, bTest = false; for (const FMCSpecialBlock& S : Specials) { bTest |= S.Kind == EMCSpecial::TestInstance; bGlobal |= bTest || S.Kind == EMCSpecial::Structure; }
	bool bShow = bTest || (Dist < (bGlobal ? 10800.0 : 7600.0) && (bGlobal || GetChunkVisibility() >= 0.3f)); if (bShow && !bGlobal && !((To | Fwd) < 0.0 && Dist > 2400.0) && SpecialsHidden()) bShow = false; if (SpecialMesh->GetVisibleFlag() != bShow) SpecialMesh->SetVisibility(bShow); if (SpecialMoving && SpecialMoving->GetVisibleFlag() != bShow) SpecialMoving->SetVisibility(bShow);
	if (!bShow || (!bGlobal && Dist > 2400.0 && (To | Fwd) < 0.0 && !bSpecialDirty)) return;
	const APlayerController* PC = GetWorld()->GetFirstPlayerController(); MCSpecial::Draw(SpecialMesh, [this] { return Need(SpecialMoving, false, -3); }, Specials, FMath::RoundToInt32(GetActorLocation().X / 1600.0), FMath::RoundToInt32(GetActorLocation().Y / 1600.0), *WM, Partial, bSpecialDirty, SpecialSections, SpecialMovingSections, FVector(Cam.X, Cam.Z, Cam.Y) / 100.0, PC && !MCLook_On() ? &MCView_CullFrustum(PC) : nullptr);
}

void AMCChunkActor::DrawAllSpecials(UWorld* W, float Partial)
{
	const APlayerController* PC = W ? W->GetFirstPlayerController() : nullptr; if (!PC || !PC->PlayerCameraManager) return;
	const FVector Cam = PC->PlayerCameraManager->GetCameraLocation(), Fwd = PC->PlayerCameraManager->GetCameraRotation().Vector();
	for (auto It = WithSpecials.CreateIterator(); It; ++It) if (AMCChunkActor* A = It->Get(); A && A->GetWorld() == W) A->DrawSpecials(Partial, Cam, Fwd); else It.RemoveCurrent(); // only chunks that have or had any: the walk over all of them took a part of every frame
}

void AMCChunkActor::AnimateTiles(float)
{
	// frames are written into the atlas itself, see MCAtlas_TickAnimations.
	// Q347: TickWorld calls this every frame for chunks in view (header :90-92), so it is our
	// per-frame hook; the camera-block gate lives inside RequestTranslucentSort.
	UWorld* ChunkWorld = GetWorld();
	if (!ChunkWorld || SemiTris.Num() == 0) return;
	if (const APlayerController* PC = ChunkWorld->GetFirstPlayerController())
		if (PC->PlayerCameraManager) RequestTranslucentSort(PC->PlayerCameraManager->GetCameraLocation());
}

// SpriteContents.AnimatedTexture: every tick, write each animated sprite's current frame over its frame-0 slot in every level, blending where the
// metadata asks. The frame carries its own padding; below and beside frame 0 that covers strip frames, which nothing samples on the GPU.
void MCAtlas_TickAnimations(int64 Tick)
{
	UTexture2D* T = GetAtlasTexture(); const TArray<uint8>& Src = MCAtlasPixels();
	if (!T || !T->GetPlatformData() || !Src.Num() || CVarMCAnimTex.GetValueOnGameThread() == 0) return;
	const int32 W = MCAtlas().W, H = MCAtlas().H, Levels = T->GetPlatformData()->Mips.Num();
	static int32 Version = -1; static TArray<int32> Last; using FChain = TArray<TArray<uint8>>; static TMap<int32, TSharedPtr<const FChain, ESPMode::ThreadSafe>> Chains; // each strip's levels, made once per atlas version
	if (Version != MCAtlasVersion()) { Version = MCAtlasVersion(); Last.Reset(); Chains.Reset(); }
	Last.SetNumZeroed(MCAtlas().Num());
	struct FJob { TSharedPtr<const FChain, ESPMode::ThreadSafe> Px; GMCAtlas::FCAtlasRect R; int32 FrameW, FrameH, AX, AY, BX, BY; float F; }; TArray<FJob> Jobs;
	for (int32 i = 0; i < (int32)MCAtlas().Num(); ++i)
	{
		const GMCAtlas::FCAtlasAnim& An = MCAtlas().Anims[i]; if (An.FrameCount <= 1) continue;
		int32 Total = 0; auto Time = [&An](int32 f) { const auto& Fr = MCAtlas().Frames[An.FramesStart + f]; return FMath::Max<int32>(1, Fr.TimeOverride ? Fr.TimeOverride : An.FrameTime); };
		for (int32 f = 0; f < An.FrameCount; ++f) Total += Time(f);
		int32 At = (int32)(Tick % Total), f = 0; while (At >= Time(f)) At -= Time(f++);
		const int32 Stamp = 1 + f * 1024 + (An.bInterpolate ? At : 0); if (Last[i] == Stamp) continue; Last[i] = Stamp;
		const GMCAtlas::FCAtlasRect& R = MCAtlas().Rects[i];
		if (!Chains.Contains(i)) { const TSharedRef<FChain, ESPMode::ThreadSafe> New = MakeShared<FChain, ESPMode::ThreadSafe>(); MCMipSpriteFromTopDown(Src, R.X, R.Y, R.W, R.H, GMCAtlasTileIsCutout((uint16)i), Levels - 1, W, *New); Chains.Add(i, New); }
		const int32 S0 = MCAtlas().Frames[An.FramesStart + f].StripIndex, S1 = MCAtlas().Frames[An.FramesStart + (f + 1) % An.FrameCount].StripIndex, Cols = FMath::Max(1, (int32)R.W / An.FrameW);
		Jobs.Add({ Chains[i], R, (int32)An.FrameW, (int32)An.FrameH, S0 % Cols * An.FrameW, S0 / Cols * An.FrameH, S1 % Cols * An.FrameW, S1 / Cols * An.FrameH, An.bInterpolate ? (float)At / Time(f) : 0.0f });
	}
	if (!Jobs.Num()) return;
	// The blending of all frames and levels runs on a worker; the game thread only hands the finished rows to the graphics card. The order stays: one update at a time.
	static TSharedPtr<std::atomic<bool>, ESPMode::ThreadSafe> Busy = MakeShared<std::atomic<bool>, ESPMode::ThreadSafe>(false); if (Busy->exchange(true)) { for (const FJob& J : Jobs) (void)J; Last.Init(0, Last.Num()); return; } // still at the last one: everything again with the next tick
	Async(EAsyncExecution::ThreadPool, [Jobs = MoveTemp(Jobs), Levels, H, Tex = TWeakObjectPtr<UTexture2D>(T), Made = Version, Done = Busy]
	{
	struct FUp { TArray<FUpdateTextureRegion2D>* Regions; uint8* Data; int32 MaxW; }; TArray<FUp> Ups;
	for (int32 L = 0; L < Levels; ++L)
	{
		const int32 Pad = (int32)GMCAtlas::GAtlasBleed >> L; int32 MaxW = 0, SumH = 0;
		for (const FJob& J : Jobs) { MaxW = FMath::Max<int32>(MaxW, (J.FrameW >> L) + 2 * Pad); SumH += (J.FrameH >> L) + 2 * Pad; }
		uint8* Data = (uint8*)FMemory::Malloc((SIZE_T)MaxW * SumH * 4); int32 Row = 0;
		TArray<FUpdateTextureRegion2D>* Regions = new TArray<FUpdateTextureRegion2D>();
		for (const FJob& J : Jobs)
		{
			const auto& R = J.R; const TArray<uint8>& Px = (*J.Px)[L];
			const int32 FW = J.FrameW >> L, FH = J.FrameH >> L, Stride = (int32)R.W >> L, RW = FW + 2 * Pad, RH = FH + 2 * Pad;
			if (FW <= 0 || FH <= 0 || Px.Num() < Stride * ((int32)R.H >> L) * 4) continue;
			for (int32 y = 0; y < RH; ++y) // the GPU copy is stored bottom row first
			{
				const int32 SY = FMath::Clamp(RH - 1 - y - Pad, 0, FH - 1); uint8* D = Data + ((SIZE_T)(Row + y) * MaxW) * 4;
				for (int32 x = 0; x < RW; ++x, D += 4)
				{
					const int32 SX = FMath::Clamp(x - Pad, 0, FW - 1);
					const uint8* A = &Px[(((J.AY >> L) + SY) * Stride + (J.AX >> L) + SX) * 4];
					if (J.F <= 0.0f) { FMemory::Memcpy(D, A, 4); continue; }
					const uint8* B = &Px[(((J.BY >> L) + SY) * Stride + (J.BX >> L) + SX) * 4];
					for (int32 c = 0; c < 3; ++c) D[c] = (uint8)FMath::Lerp((float)A[c], (float)B[c], J.F);
					D[3] = A[3];
				}
			}
			Regions->Add(FUpdateTextureRegion2D(((int32)R.X >> L) - Pad, (H >> L) - (((int32)R.Y >> L) - Pad) - RH, 0, Row, RW, RH)); Row += RH;
		}
		Ups.Add({ Regions, Data, MaxW });
	}
	AsyncTask(ENamedThreads::GameThread, [Ups = MoveTemp(Ups), Tex, Made, Levels, Done]
	{
		// The atlas may have been filled again in the meantime (another preset, mipmap level or resource pack): places and levels of the old one do not exist in it any more, and the graphics card stops at a copy outside of a texture.
		const bool bSame = Tex.IsValid() && Made == MCAtlasVersion() && Tex->GetPlatformData() && Tex->GetPlatformData()->Mips.Num() == Levels;
		for (int32 L = 0; L < Ups.Num(); ++L)
		{
			const FUp& U = Ups[L]; if (!bSame) { FMemory::Free(U.Data); delete U.Regions; continue; }
			Tex->UpdateTextureRegions(L, U.Regions->Num(), U.Regions->GetData(), U.MaxW * 4, 4, U.Data, [Regions = U.Regions](uint8* P, const FUpdateTextureRegion2D*) { FMemory::Free(P); delete Regions; });
		}
		*Done = false;
	});
	});
}
