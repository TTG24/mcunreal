// MCLit.cpp: see MCLit.h.
#include "MCLit.h"
#include "MCLitVoxel.h"
#include "MCMat.h"
#include "MCUltra.h"

#include "Components/DirectionalLightComponent.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "Components/PostProcessComponent.h"
#include "Components/SkyAtmosphereComponent.h"
#include "Components/SkyLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/VolumetricCloudComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "HAL/IConsoleManager.h"
#include "Materials/Material.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/Crc.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "RHITypes.h"
#if WITH_EDITOR
#include "Materials/MaterialExpressionCameraVectorWS.h"
#include "Materials/MaterialExpressionComponentMask.h"
#include "Materials/MaterialExpressionCustom.h"
#include "Materials/MaterialExpressionIf.h"
#include "Materials/MaterialExpressionConstant.h"
#include "Materials/MaterialExpressionPreviousFrameSwitch.h"
#include "Materials/MaterialExpressionScalarParameter.h"
#include "Materials/MaterialExpressionShadingModel.h"
#include "Materials/MaterialExpressionSingleLayerWaterMaterialOutput.h"
#include "Materials/MaterialExpressionSkyAtmosphereLightIlluminance.h"
#include "Materials/MaterialExpressionSkyAtmosphereViewLuminance.h"
#include "Materials/MaterialExpressionTextureCoordinate.h"
#include "Materials/MaterialExpressionTextureObjectParameter.h"
#include "Materials/MaterialExpressionSceneTexture.h"
#include "Materials/MaterialExpressionSceneDepth.h"
#include "Materials/MaterialExpressionTime.h"
#include "Materials/MaterialExpressionTextureObject.h"
#include "Materials/MaterialExpressionVertexColor.h"
#include "Materials/MaterialExpressionVertexNormalWS.h"
#include "Materials/MaterialExpressionWorldPosition.h"
#endif

static TAutoConsoleVariable<float> CVarTilt(TEXT("mc.lit.suntilt"), 28.0f, TEXT("degrees the path of sun and moon leans to the south; 0 = straight over the head as in Java"));
static TAutoConsoleVariable<float> CVarNight(TEXT("mc.lit.night"), 1.3f, TEXT("stops by which the eye opens less under the night sky: with the full amount a night looked like dusk"));
static TAutoConsoleVariable<float> CVarExposure(TEXT("mc.lit.exposure"), 0.0f, TEXT("stops added to the exposure"));
static TAutoConsoleVariable<float> CVarFog(TEXT("mc.lit.fog"), 1.0f, TEXT("thickness of haze and mist"));
static TAutoConsoleVariable<int32> CVarVolumetric(TEXT("mc.lit.volumetricfog"), 1, TEXT("1: light shafts and lit mist"));
static TAutoConsoleVariable<float> CVarSway(TEXT("mc.lit.sway"), 1.0f, TEXT("how far leaves and plants sway"));
static TAutoConsoleVariable<float> CVarRelief(TEXT("mc.lit.relief"), 1.0f, TEXT("relief of the block textures"));
static TAutoConsoleVariable<float> CVarParallax(TEXT("mc.lit.parallax"), 0.035f, TEXT("depth of the parallax in blocks, near the camera only; 0 = none"));
static TAutoConsoleVariable<float> CVarContact(TEXT("mc.lit.contactshadows"), 0.04f, TEXT("contact shadows: length of the ray as part of the screen; 0 = none"));
static TAutoConsoleVariable<int32> CVarCaustics(TEXT("mc.lit.caustics"), 1, TEXT("light patterns on the ground under water"));
static TAutoConsoleVariable<float> CVarShadowBlocks(TEXT("mc.lit.shadowdistance"), 160.0f, TEXT("blocks the sun's shadows reach"));
static TAutoConsoleVariable<int32> CVarCascades(TEXT("mc.lit.cascades"), 4, TEXT("number of shadow cascades"));
static TAutoConsoleVariable<int32> CVarVoxels(TEXT("mc.lit.voxels"), 1, TEXT("1: diffuse light by a trace through voxels in place of Lumen's, once MCLitVoxel_Set has brought any; reflections stay with Lumen"));
static TAutoConsoleVariable<int32> CVarClouds(TEXT("mc.lit.clouds"), 2, TEXT("0 none, 1 painted on a layer in the sky, 2 lit boxes as in Minecraft, 3 volumetric"));
static TAutoConsoleVariable<int32> CVarCloudSteps(TEXT("mc.lit.cloudsteps"), 32, TEXT("boxes a ray looks at (clouds 2)"));
static TAutoConsoleVariable<float> CVarCloudSamples(TEXT("mc.lit.cloudsamples"), 0.35f, TEXT("samples of the volumetric clouds (clouds 3), 1 = the engine's own"));
static TAutoConsoleVariable<float> CVarGI(TEXT("mc.lit.lumen"), 1.0f, TEXT("1: light and reflections from Lumen, 0: only sky light, block light and shadows"));

// ---- ULTRA (MCUltra.h): what the materials and the picture as a whole do; the rays have their own in MCUltra.cpp ----
static TAutoConsoleVariable<float> CVarUWind(TEXT("mc.ultra.wind"), 1.0f, TEXT("ULTRA: wind in leaves, grass, flowers, crops and vines; stronger in rain and thunder. 0 = all stands still"));
static TAutoConsoleVariable<float> CVarUWet(TEXT("mc.ultra.wet"), 1.0f, TEXT("ULTRA: ground open to the sky gets dark and shiny in rain; 0 = stays dry"));
static TAutoConsoleVariable<float> CVarUPuddles(TEXT("mc.ultra.puddles"), 1.0f, TEXT("ULTRA: puddles in flat places; 0 = none"));
static TAutoConsoleVariable<float> CVarUSoak(TEXT("mc.ultra.wettime"), 25.0f, TEXT("ULTRA: seconds of rain until the ground is wet"));
static TAutoConsoleVariable<float> CVarUDry(TEXT("mc.ultra.drytime"), 150.0f, TEXT("ULTRA: seconds after the rain until it is dry again"));
static TAutoConsoleVariable<float> CVarURelief(TEXT("mc.ultra.relief"), 0.060f, TEXT("ULTRA: depth of the block textures up close, in blocks; 0 = flat"));
static TAutoConsoleVariable<float> CVarUSharp(TEXT("mc.ultra.sharp"), 1.0f, TEXT("ULTRA: sharper block textures at a distance, 0..1"));
static TAutoConsoleVariable<float> CVarUBloom(TEXT("mc.ultra.bloom"), 1.0f, TEXT("ULTRA: glow round bright things; 0 = none"));
static TAutoConsoleVariable<float> CVarUGrade(TEXT("mc.ultra.grade"), 1.0f, TEXT("ULTRA: stronger colours and contrast, 0..1; 0 = as in FABULOUS"));
static TAutoConsoleVariable<int32> CVarULens(TEXT("mc.ultra.lens"), 1, TEXT("ULTRA: rain on the lens, water that runs off it after a dive"));
static TAutoConsoleVariable<float> CVarUNorth(TEXT("mc.ultra.aurora"), 1.0f, TEXT("ULTRA: strength of the northern lights at night over cold biomes; 0 = none"));
static TAutoConsoleVariable<int32> CVarUSnow(TEXT("mc.ultra.snow"), 1, TEXT("ULTRA: falling snow whitens what lies open, and melts again"));
static TAutoConsoleVariable<float> CVarUFine(TEXT("mc.ultra.fine"), 1.0f, TEXT("ULTRA: fine structure inside the pixels of the block textures, up close; 0 = none"));
static TAutoConsoleVariable<float> CVarUBlur(TEXT("mc.ultra.motionblur"), 0.0f, TEXT("ULTRA: motion blur, 0..1"));
static TAutoConsoleVariable<float> CVarUCave(TEXT("mc.ultra.cavedark"), 0.65f, TEXT("ULTRA: how much of the little light everywhere is missing where no sky light comes, 0..1"));
static TAutoConsoleVariable<int32> CVarUFocus(TEXT("mc.ultra.focus"), 1, TEXT("ULTRA: through a spyglass only what one looks at is sharp"));
static FAutoConsoleCommand GSnowNow(TEXT("mc.ultra.snownow"), TEXT("sets how much snow lies, 0..1 (for tests)"), FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& A) { extern float GUltraSnow; if (A.Num()) GUltraSnow = FMath::Clamp(FCString::Atof(*A[0]), 0.0f, 1.0f); }));
float GUltraSnow = 0.0f;
static TAutoConsoleVariable<int32> CVarUColour(TEXT("mc.ultra.colour"), 0, TEXT("ULTRA: colour profile, 0 natural, 1 vivid, 2 cinematic, 3 golden, 4 frost, 5 dream, 6 noir, 7 horror"));
static TAutoConsoleVariable<float> CVarULocal(TEXT("mc.ultra.localexposure"), 1.0f, TEXT("ULTRA: keeps detail in very bright and very dark parts of one picture, 0..1"));
static TAutoConsoleVariable<float> CVarUFill(TEXT("mc.ultra.fill"), 0.12f, TEXT("ULTRA: share of Java's own block light that stays without shadows, so that no lit place is ever black"));
static TAutoConsoleVariable<int32> CVarUGlass(TEXT("mc.ultra.glassshadows"), 1, TEXT("ULTRA: 1: the engine's shadow maps stay on for what one can see through (ice, glass, slime): the rays do not light those"));
float GUltraWet = 0.0f;
static FAutoConsoleCommand GUltraWetNow(TEXT("mc.ultra.wetnow"), TEXT("sets how wet the ground is, 0..1 (for tests)"), FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& A) { if (A.Num()) GUltraWet = FMath::Clamp(FCString::Atof(*A[0]), 0.0f, 1.0f); }));
extern UTexture2D* MCUltra_Rain(); extern UTexture2D* MCUltra_Ready(); extern UTexture2D* MCUltra_Tracks(); extern UTexture2D* MCUltra_Loose(); extern UTexture2D* MCUltra_Open(); extern UTexture2D* MCUltra_Litter(); extern UTexture2D* MCUltra_PileMap();
float MCUltra_SnowLies() { extern float GUltraSnow; return GUltraSnow; }
float MCUltra_Lying() { extern float GUltraSnow, GUltraWet; return FMath::Max(GUltraSnow, GUltraWet); }

void MCLit_Quality(int32 Step)
{
	const auto Set = [](const TCHAR* Name, float V) { if (IConsoleVariable* C = IConsoleManager::Get().FindConsoleVariable(Name)) if (C->GetFloat() != V) C->Set(V, ECVF_SetByCode); }; const int32 q = FMath::Clamp(Step, 1, 3) - 1; const auto Pick = [q](float A, float B, float C) { const float V[3] = { A, B, C }; return V[q]; };
	Set(TEXT("mc.lit.lumen"), Pick(0, 1, 1)); Set(TEXT("mc.lit.voxels"), 1); Set(TEXT("mc.lit.volumetricfog"), Pick(0, 1, 1)); Set(TEXT("mc.lit.contactshadows"), Pick(0, 0.04f, 0.04f)); Set(TEXT("mc.lit.caustics"), Pick(0, 1, 1));
	Set(TEXT("mc.lit.cascades"), Pick(3, 4, 4)); Set(TEXT("mc.lit.shadowdistance"), Pick(96, 160, 224)); Set(TEXT("mc.lit.cloudsteps"), Pick(20, 32, 48)); Set(TEXT("r.Shadow.MaxCSMResolution"), Pick(2048, 2048, 4096));
}
static FAutoConsoleCommand GQuality(TEXT("mc.lit.quality"), TEXT("1 fast, 2 balanced, 3 everything"), FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& A) { if (A.Num()) MCLit_Quality(FCString::Atoi(*A[0])); }));

// The values of the frame lie in a texture of their own, one texel each: hundreds of materials (one per mob texture) read them, and none has to be told anything.
static const TCHAR* const GValueNames[] = { TEXT("W0"), TEXT("W1"), TEXT("W2"), TEXT("W3"), TEXT("W4"), TEXT("S0"), TEXT("S1"), TEXT("S2"), TEXT("S3"), TEXT("S4"), TEXT("A0"), TEXT("A1"), TEXT("A2"), TEXT("U0"), TEXT("U1"), TEXT("U2"), TEXT("U3"), TEXT("U4"), TEXT("S5"), TEXT("S6"), TEXT("U5"), TEXT("U6"), TEXT("U7"), TEXT("U8"), TEXT("U9") }; static constexpr int32 GNumValues = UE_ARRAY_COUNT(GValueNames), GNumMore = 48; static FVector4f GMore[GNumMore]; // behind the named ones: 16 who bend plants, 8 burnt places, 3 textures for piles (MCUltraPile.ush), from 32 on 12 steps in puddles (MCUltra.ush)
static UTexture2D* Values()
{
	static UTexture2D* T = nullptr; if (T) return T; T = UTexture2D::CreateTransient(GNumValues + GNumMore, 1, PF_A32B32G32R32F, TEXT("MCLitValues")); T->SRGB = false; T->CompressionSettings = TC_HDR; T->Filter = TF_Nearest; T->NeverStream = true; T->AddToRoot(); T->UpdateResource(); return T;
}
static void SendValues(const FVector4f (&V)[GNumValues])
{
	static FUpdateTextureRegion2D All(0, 0, 0, 0, GNumValues + GNumMore, 1); uint8* Copy = (uint8*)FMemory::Malloc(sizeof(V) + sizeof(GMore)); FMemory::Memcpy(Copy, V, sizeof(V)); FMemory::Memcpy(Copy + sizeof(V), GMore, sizeof(GMore)); Values()->UpdateTextureRegions(0, 1, &All, sizeof(V) + sizeof(GMore), sizeof(FVector4f), Copy, [](uint8* D, const FUpdateTextureRegion2D*) { FMemory::Free(D); });
}

static MCMat::FSlot GSlotValues(TEXT("Values"), []() -> UTexture* { return Values(); }), GSlotRain(TEXT("RainMap"), []() -> UTexture* { return MCUltra_Rain(); }), GSlotTracks(TEXT("Tracks"), []() -> UTexture* { return MCUltra_Tracks(); }), GSlotLoose(TEXT("Loose"), []() -> UTexture* { return MCUltra_Loose(); }),
	GSlotOpen(TEXT("OpenMap"), []() -> UTexture* { return MCUltra_Open(); }), GSlotLeaf(TEXT("LeafMap"), []() -> UTexture* { return MCUltra_Litter(); }), GSlotPile(TEXT("PileMap"), []() -> UTexture* { return MCUltra_PileMap(); }), GSlotReady(TEXT("Ready"), []() -> UTexture* { return MCUltra_Ready(); });

#if WITH_EDITOR
namespace
{
	// puts a material together: nodes, inputs of a piece of HLSL, results
	struct FMaker
	{
		UMaterial* M; UMaterialEditorOnlyData* D; const TCHAR* Called;
		explicit FMaker(const TCHAR* Name) : M(NewObject<UMaterial>(GetTransientPackage(), MakeUniqueObjectName(GetTransientPackage(), UMaterial::StaticClass(), Name))), D(M->GetEditorOnlyData()), Called(Name) { M->MaterialDomain = MD_Surface; M->bUsedWithVirtualHeightfieldMesh = true; M->bUseEmissiveForDynamicAreaLighting = false; } // the mark of the vertex factories of this module
		template <class T> T* Add() { T* E = NewObject<T>(M); D->ExpressionCollection.AddExpression(E); return E; }
		UMaterialExpression* Coord(int32 I) { auto* T = Add<UMaterialExpressionTextureCoordinate>(); T->CoordinateIndex = I; return T; }
		UMaterialExpression* Vec(const TCHAR* Name) // one of the values of the frame
		{
			int32 At = 0; while (FCString::Strcmp(GValueNames[At], Name)) ++At; auto* C = Add<UMaterialExpressionCustom>(); C->Inputs.Reset(); C->OutputType = CMOT_Float4; C->Code = FString::Printf(TEXT("return Values.Load(int3(%d, 0, 0));"), At); In(C, TEXT("Values"), Tex(TEXT("Values"), Values(), SAMPLERTYPE_LinearColor)); return C;
		}
		UMaterialExpression* Tex(const TCHAR* Name, UTexture2D* T, EMaterialSamplerType Type) { auto* P = Add<UMaterialExpressionTextureObjectParameter>(); P->ParameterName = Name; P->Texture = T; P->SamplerType = Type; return P; }
		UMaterialExpression* Place(EWorldPositionIncludedOffsets Offsets = WPT_CameraRelative) { auto* W = Add<UMaterialExpressionWorldPosition>(); W->WorldPositionShaderOffset = Offsets; return W; }
		UMaterialExpression* Before() { auto* S = Add<UMaterialExpressionPreviousFrameSwitch>(); auto *Now = Add<UMaterialExpressionConstant>(), *Was = Add<UMaterialExpressionConstant>(); Now->R = 0.0f; Was->R = 1.0f; S->CurrentFrame.Expression = Now; S->PreviousFrame.Expression = Was; return S; } // 1 where the engine asks for the place in the last picture
		UMaterialExpressionCustom* Hlsl(const TCHAR* File, ECustomMaterialOutputType Out, const TCHAR* Code)
		{
			auto* C = Add<UMaterialExpressionCustom>(); C->Inputs.Reset(); C->OutputType = Out; C->IncludeFilePaths.Add(FString(TEXT("/MCTerrain/")) + File);
			uint32 Crc = 0; for (const TCHAR* F : { TEXT("MCColour.ush"), TEXT("MCLit.ush"), TEXT("MCLitSky.ush"), TEXT("MCLens.ush") }) { FString S; FFileHelper::LoadFileToString(S, *(FPaths::ProjectDir() / TEXT("Shaders/MCTerrain") / F)); Crc = FCrc::StrCrc32(*S, Crc); } // the engine does not notice changes of files a material includes: their sum is part of the code
			C->Code = FString::Printf(TEXT("// %08x\n"), Crc) + Code; return C;
		}
		static void In(UMaterialExpressionCustom* C, const TCHAR* Name, UMaterialExpression* E, int32 Output = 0) { FCustomInput& I = C->Inputs.AddDefaulted_GetRef(); I.InputName = Name; I.Input.Expression = E; I.Input.OutputIndex = Output; }
		static void Out(UMaterialExpressionCustom* C, std::initializer_list<TPair<const TCHAR*, ECustomMaterialOutputType>> L) { for (const auto& P : L) { FCustomOutput& O = C->AdditionalOutputs.AddDefaulted_GetRef(); O.OutputName = P.Key; O.OutputType = P.Value; } C->RebuildOutputs(); }
		void Set(EMaterialProperty P, UMaterialExpression* E, int32 Output = 0) { if (FExpressionInput* I = M->GetExpressionInputForProperty(P)) { I->Expression = E; I->OutputIndex = Output; } }
		void VertexColor(UMaterialExpressionCustom* C) { auto* V = Add<UMaterialExpressionVertexColor>(); In(C, TEXT("VC"), V); In(C, TEXT("VCA"), V, 4); }
		void ShadingByNode() { FProperty* P = FindFProperty<FProperty>(UMaterial::StaticClass(), TEXT("ShadingModel")); check(P); *P->ContainerPtrToValuePtr<TEnumAsByte<EMaterialShadingModel>>(M) = MSM_FromMaterialExpression; } // the setter refuses this one; Done() rebuilds what hangs on it
		UMaterial* Done() { M->PreEditChange(nullptr); FPropertyChangedEvent Ev(nullptr); M->PostEditChangeProperty(Ev); MCMat::Keep(M, Called); return M; }
	};

	void SwayInputs(FMaker& K, UTexture2D* Atlas, UTexture2D* Classes, UTexture2D* Relief) // leaves and plants move in the vertex shader, for the picture, the depth and the shadows alike
	{
		auto* C = K.Hlsl(TEXT("MCLit.ush"), CMOT_Float3, TEXT("uint W, H; Atlas.GetDimensions(W, H); const float2 T = UV * float2(W, H); const float Kind = (uint)(Classes.Load(int3(int2(T) >> 4, 0)).b * 255.0 + 0.5) & 7;\nreturn MCSway(MCBlocks(Rel), Kind, 1.0 - frac(T.y / 16.0), Time, W2.z);")); FMaker::In(C, TEXT("Time"), K.Add<UMaterialExpressionTime>());
		FMaker::In(C, TEXT("UV"), K.Coord(0)); FMaker::In(C, TEXT("Rel"), K.Place(WPT_CameraRelativeNoOffsets)); FMaker::In(C, TEXT("W2"), K.Vec(TEXT("W2"))); FMaker::In(C, TEXT("Atlas"), K.Tex(TEXT("Atlas"), Atlas, SAMPLERTYPE_LinearColor)); FMaker::In(C, TEXT("Classes"), K.Tex(TEXT("Classes"), Classes, SAMPLERTYPE_LinearColor)); K.Set(MP_WorldPositionOffset, C);
	}

	UMaterial* MakeSolid(UTexture2D* Atlas, UTexture2D* Classes, UTexture2D* Relief) // blocks
	{
		FMaker K(TEXT("MCLit_Solid")); K.M->BlendMode = BLEND_Masked; K.M->OpacityMaskClipValue = 0.5f; K.ShadingByNode(); K.M->bTangentSpaceNormal = false; K.M->bUseMaterialAttributes = false;
		auto* C = K.Hlsl(TEXT("MCLit.ush"), CMOT_Float3, TEXT("#if PIXELSHADER\nif (UV3.x > 0.0 && MCHash(floor(Parameters.SvPosition.xy) + 0.5) < UV3.x) clip(-1);\nMCEdge(Rel, W4, Parameters.SvPosition.xy);\nconst FMCLitOut O = MCLitSolid(UV, Light, float4(VC, VCA), float3(UV2, UV3.y), N, Rel, Atlas, AtlasSampler, Classes, Relief, ReliefSampler, W0, W1, W2, W4.z, U5.z, Made);\n"
			"Normal = O.Normal; Rough = O.Rough; Spec = O.Spec; Glow = O.Glow; AO = O.AO; Mask = O.Mask; Leaf = O.Leaf; Sub = O.Sub; Metal = O.Metal; return O.Base;\n#else\nNormal = float3(0, 0, 1); Rough = 1; Spec = 0; Glow = 0; AO = 1; Mask = 1; Leaf = 0; Sub = 0; Metal = 0; return float3(0.5, 0.5, 0.5);\n#endif"));
		FMaker::In(C, TEXT("UV"), K.Coord(0)); FMaker::In(C, TEXT("Light"), K.Coord(1)); FMaker::In(C, TEXT("UV2"), K.Coord(2)); FMaker::In(C, TEXT("UV3"), K.Coord(3)); K.VertexColor(C); FMaker::In(C, TEXT("N"), K.Add<UMaterialExpressionVertexNormalWS>()); FMaker::In(C, TEXT("Rel"), K.Place());
		FMaker::In(C, TEXT("W0"), K.Vec(TEXT("W0"))); FMaker::In(C, TEXT("W1"), K.Vec(TEXT("W1"))); FMaker::In(C, TEXT("W2"), K.Vec(TEXT("W2"))); FMaker::In(C, TEXT("W4"), K.Vec(TEXT("W4"))); FMaker::In(C, TEXT("U5"), K.Vec(TEXT("U5"))); FMaker::In(C, TEXT("W3"), K.Vec(TEXT("W3"))); FMaker::In(C, TEXT("Made"), K.Tex(TEXT("Made"), MCLit_Made(), SAMPLERTYPE_LinearColor)); FMaker::In(C, TEXT("Atlas"), K.Tex(TEXT("Atlas"), Atlas, SAMPLERTYPE_LinearColor)); FMaker::In(C, TEXT("Classes"), K.Tex(TEXT("Classes"), Classes, SAMPLERTYPE_LinearColor)); FMaker::In(C, TEXT("Relief"), K.Tex(TEXT("Relief"), Relief, SAMPLERTYPE_LinearColor));
		FMaker::Out(C, { { TEXT("Normal"), CMOT_Float3 }, { TEXT("Rough"), CMOT_Float1 }, { TEXT("Spec"), CMOT_Float1 }, { TEXT("Glow"), CMOT_Float3 }, { TEXT("AO"), CMOT_Float1 }, { TEXT("Mask"), CMOT_Float1 }, { TEXT("Leaf"), CMOT_Float1 }, { TEXT("Sub"), CMOT_Float3 }, { TEXT("Metal"), CMOT_Float1 } });
		K.Set(MP_BaseColor, C, 0); K.Set(MP_Normal, C, 1); K.Set(MP_Roughness, C, 2); K.Set(MP_Specular, C, 3); K.Set(MP_EmissiveColor, C, 4); K.Set(MP_AmbientOcclusion, C, 5); K.Set(MP_OpacityMask, C, 6); K.Set(MP_SubsurfaceColor, C, 8); K.Set(MP_Metallic, C, 9);
		auto* Lit = K.Add<UMaterialExpressionShadingModel>(); Lit->ShadingModel = MSM_DefaultLit; auto* Leaf = K.Add<UMaterialExpressionShadingModel>(); Leaf->ShadingModel = MSM_TwoSidedFoliage;
		auto* If = K.Add<UMaterialExpressionIf>(); If->A.Expression = C; If->A.OutputIndex = 7; If->ConstB = 0.5f; If->AGreaterThanB.Expression = Leaf; If->AEqualsB.Expression = Leaf; If->ALessThanB.Expression = Lit; K.Set(MP_ShadingModel, If);
		SwayInputs(K, Atlas, Classes, Relief); return K.Done();
	}

	UMaterial* MakePile(UTexture2D* Atlas) // snow, sand and leaves that gather on the ground (MCUltraPile.ush)
	{
		FMaker K(TEXT("MCUltra_Pile")); K.M->BlendMode = BLEND_Masked; K.M->OpacityMaskClipValue = 0.5f; K.M->bTangentSpaceNormal = false; FString Files; for (const TCHAR* F : { TEXT("MCUltra.ush"), TEXT("MCUltraPile.ush") }) { FString S; FFileHelper::LoadFileToString(S, *(FPaths::ProjectDir() / TEXT("Shaders/MCTerrain") / F)); Files += S; } const FString Sum = FString::Printf(TEXT("// %08x\n"), FCrc::StrCrc32(*Files));
		const auto Maps = [&K](UMaterialExpressionCustom* C) { FMaker::In(C, TEXT("PileMap"), K.Tex(TEXT("PileMap"), MCUltra_PileMap(), SAMPLERTYPE_LinearColor)); FMaker::In(C, TEXT("Tracks"), K.Tex(TEXT("Tracks"), MCUltra_Tracks(), SAMPLERTYPE_LinearColor)); };
		auto* C = K.Hlsl(TEXT("MCUltraPile.ush"), CMOT_Float3, *(Sum + TEXT("#if PIXELSHADER\nconst FMCLitOut O = MCPileSurface(Rel, PileMap, Tracks, LeafMap, Atlas, More, MC_MORE, W1, U0, U1, U4, float3(1.0, 0.62, 0.32), W3.xyz);\n"
			"Normal = O.Normal; Rough = O.Rough; Spec = O.Spec; Glow = O.Glow; AO = O.AO; Mask = O.Mask; return O.Base;\n#else\nNormal = float3(0, 0, 1); Rough = 1; Spec = 0; Glow = 0; AO = 1; Mask = 1; return float3(0.5, 0.5, 0.5);\n#endif"))); C->Code.ReplaceInline(TEXT("MC_MORE"), *FString::FromInt(GNumValues), ESearchCase::CaseSensitive);
		FMaker::In(C, TEXT("Rel"), K.Place()); Maps(C); FMaker::In(C, TEXT("LeafMap"), K.Tex(TEXT("LeafMap"), MCUltra_Litter(), SAMPLERTYPE_LinearColor)); FMaker::In(C, TEXT("Atlas"), K.Tex(TEXT("Atlas"), Atlas, SAMPLERTYPE_LinearColor)); FMaker::In(C, TEXT("More"), K.Tex(TEXT("Values"), Values(), SAMPLERTYPE_LinearColor)); for (const TCHAR* V : { TEXT("W1"), TEXT("W3"), TEXT("U0"), TEXT("U1"), TEXT("U4") }) FMaker::In(C, V, K.Vec(V));
		FMaker::Out(C, { { TEXT("Normal"), CMOT_Float3 }, { TEXT("Rough"), CMOT_Float1 }, { TEXT("Spec"), CMOT_Float1 }, { TEXT("Glow"), CMOT_Float3 }, { TEXT("AO"), CMOT_Float1 }, { TEXT("Mask"), CMOT_Float1 } });
		K.Set(MP_BaseColor, C, 0); K.Set(MP_Normal, C, 1); K.Set(MP_Roughness, C, 2); K.Set(MP_Specular, C, 3); K.Set(MP_EmissiveColor, C, 4); K.Set(MP_AmbientOcclusion, C, 5); K.Set(MP_OpacityMask, C, 6);
		auto* H = K.Hlsl(TEXT("MCUltraPile.ush"), CMOT_Float3, *(Sum + TEXT("return MCPilePlace(PileMap, Tracks, Off, At, Rel0, Before);"))); FMaker::In(H, TEXT("Off"), K.Coord(0)); FMaker::In(H, TEXT("At"), K.Coord(1)); FMaker::In(H, TEXT("Rel0"), K.Place(WPT_CameraRelativeNoOffsets)); FMaker::In(H, TEXT("Before"), K.Before()); Maps(H); K.Set(MP_WorldPositionOffset, H); return K.Done();
	}

	UMaterial* MakeLeaves() // leaves that lie loose on the ground and fly when somebody walks through them (MCUltraPile.ush)
	{
		FMaker K(TEXT("MCUltra_Leaves")); K.M->BlendMode = BLEND_Masked; K.M->OpacityMaskClipValue = 0.5f; K.M->TwoSided = true; K.M->bTangentSpaceNormal = false; FString Files; for (const TCHAR* F : { TEXT("MCUltra.ush"), TEXT("MCUltraPile.ush") }) { FString S; FFileHelper::LoadFileToString(S, *(FPaths::ProjectDir() / TEXT("Shaders/MCTerrain") / F)); Files += S; } const FString Sum = FString::Printf(TEXT("// %08x\n"), FCrc::StrCrc32(*Files)); const auto State = [&K](UMaterialExpressionCustom* C) { FMaker::In(C, TEXT("Loose"), K.Tex(TEXT("Loose"), MCUltra_Loose(), SAMPLERTYPE_LinearColor)); };
		auto* C = K.Hlsl(TEXT("MCUltraPile.ush"), CMOT_Float3, *(Sum + TEXT("#if PIXELSHADER\nconst int I = (int)(Index.x + 0.5); const FMCLitOut O = MCLooseSurface(Rel, At, Loose.Load(int3(I & 127, I >> 7, 0)).w, PileMap, W1, U0, U1, U4, float3(1.0, 0.62, 0.32));\n"
			"Normal = O.Normal; Rough = O.Rough; Spec = O.Spec; Glow = O.Glow; AO = O.AO; Mask = O.Mask; return O.Base;\n#else\nNormal = float3(0, 0, 1); Rough = 1; Spec = 0; Glow = 0; AO = 1; Mask = 1; return float3(0.5, 0.5, 0.5);\n#endif")));
		FMaker::In(C, TEXT("Rel"), K.Place()); FMaker::In(C, TEXT("Index"), K.Coord(0)); FMaker::In(C, TEXT("At"), K.Coord(1)); State(C); FMaker::In(C, TEXT("PileMap"), K.Tex(TEXT("PileMap"), MCUltra_PileMap(), SAMPLERTYPE_LinearColor)); for (const TCHAR* V : { TEXT("W1"), TEXT("U0"), TEXT("U1"), TEXT("U4") }) FMaker::In(C, V, K.Vec(V));
		FMaker::Out(C, { { TEXT("Normal"), CMOT_Float3 }, { TEXT("Rough"), CMOT_Float1 }, { TEXT("Spec"), CMOT_Float1 }, { TEXT("Glow"), CMOT_Float3 }, { TEXT("AO"), CMOT_Float1 }, { TEXT("Mask"), CMOT_Float1 } });
		K.Set(MP_BaseColor, C, 0); K.Set(MP_Normal, C, 1); K.Set(MP_Roughness, C, 2); K.Set(MP_Specular, C, 3); K.Set(MP_EmissiveColor, C, 4); K.Set(MP_AmbientOcclusion, C, 5); K.Set(MP_OpacityMask, C, 6);
		auto* H = K.Hlsl(TEXT("MCUltraPile.ush"), CMOT_Float3, *(Sum + TEXT("return MCLoosePlace(Loose, Index.x, At, Rel0, Before);"))); FMaker::In(H, TEXT("Index"), K.Coord(0)); FMaker::In(H, TEXT("At"), K.Coord(1)); FMaker::In(H, TEXT("Rel0"), K.Place(WPT_CameraRelativeNoOffsets)); FMaker::In(H, TEXT("Before"), K.Before()); State(H); K.Set(MP_WorldPositionOffset, H); return K.Done();
	}

	UMaterial* MakeUltra(UTexture2D* Atlas, UTexture2D* Classes, UTexture2D* Relief) // the blocks of ULTRA: the light comes from MCUltraRT.usf
	{
		FMaker K(TEXT("MCUltra_Solid")); K.M->BlendMode = BLEND_Masked; K.M->OpacityMaskClipValue = 0.5f; K.ShadingByNode(); K.M->bTangentSpaceNormal = false; K.M->bUseMaterialAttributes = false; FString File; FFileHelper::LoadFileToString(File, *(FPaths::ProjectDir() / TEXT("Shaders/MCTerrain/MCUltra.ush"))); const FString Sum = FString::Printf(TEXT("// %08x\n"), FCrc::StrCrc32(*File));
		auto* C = K.Hlsl(TEXT("MCUltra.ush"), CMOT_Float3, *(Sum + TEXT("#if PIXELSHADER\nif (UV3.x > 0.0 && MCHash(floor(Parameters.SvPosition.xy) + 0.5) < UV3.x) clip(-1);\nMCEdge(Rel, W4, Parameters.SvPosition.xy);\nconst FMCLitOut O = MCUltraSolid(UV, Light, float4(VC, VCA), float3(UV2, UV3.y), N, Rel, Atlas, AtlasSampler, Classes, Relief, ReliefSampler, RainMap, Tracks, W0, W1, W2, U0, U1, U4, More, MC_MORE, OpenMap, W3.xyz, Rel0, U5.z, W4.z, LeafMap, U7.xyz, Made);\n"
			"Normal = O.Normal; Rough = O.Rough; Spec = O.Spec; Glow = O.Glow; AO = O.AO; Mask = O.Mask; Leaf = O.Leaf; Sub = O.Sub; Metal = O.Metal; return O.Base;\n#else\nNormal = float3(0, 0, 1); Rough = 1; Spec = 0; Glow = 0; AO = 1; Mask = 1; Leaf = 0; Sub = 0; Metal = 0; return float3(0.5, 0.5, 0.5);\n#endif"))); C->Code.ReplaceInline(TEXT("MC_MORE"), *FString::FromInt(GNumValues), ESearchCase::CaseSensitive);
		const auto More = [&K](UMaterialExpressionCustom* To) { FMaker::In(To, TEXT("More"), K.Tex(TEXT("Values"), Values(), SAMPLERTYPE_LinearColor)); }; More(C);
		FMaker::In(C, TEXT("UV"), K.Coord(0)); FMaker::In(C, TEXT("Light"), K.Coord(1)); FMaker::In(C, TEXT("UV2"), K.Coord(2)); FMaker::In(C, TEXT("UV3"), K.Coord(3)); K.VertexColor(C); FMaker::In(C, TEXT("N"), K.Add<UMaterialExpressionVertexNormalWS>()); FMaker::In(C, TEXT("Rel"), K.Place());
		for (const TCHAR* V : { TEXT("W0"), TEXT("W1"), TEXT("W2"), TEXT("W3"), TEXT("W4"), TEXT("U0"), TEXT("U1"), TEXT("U4"), TEXT("U5") }) FMaker::In(C, V, K.Vec(V)); FMaker::In(C, TEXT("Rel0"), K.Place(WPT_CameraRelativeNoOffsets)); FMaker::In(C, TEXT("Atlas"), K.Tex(TEXT("Atlas"), Atlas, SAMPLERTYPE_LinearColor)); FMaker::In(C, TEXT("Classes"), K.Tex(TEXT("Classes"), Classes, SAMPLERTYPE_LinearColor)); FMaker::In(C, TEXT("Relief"), K.Tex(TEXT("Relief"), Relief, SAMPLERTYPE_LinearColor));
		FMaker::In(C, TEXT("Made"), K.Tex(TEXT("Made"), MCLit_Made(), SAMPLERTYPE_LinearColor)); FMaker::In(C, TEXT("RainMap"), K.Tex(TEXT("RainMap"), MCUltra_Rain(), SAMPLERTYPE_LinearColor)); FMaker::In(C, TEXT("Tracks"), K.Tex(TEXT("Tracks"), MCUltra_Tracks(), SAMPLERTYPE_LinearColor)); FMaker::In(C, TEXT("OpenMap"), K.Tex(TEXT("OpenMap"), MCUltra_Open(), SAMPLERTYPE_LinearColor)); { FMaker::In(C, TEXT("LeafMap"), K.Tex(TEXT("LeafMap"), MCUltra_Litter(), SAMPLERTYPE_LinearColor)); FMaker::In(C, TEXT("U7"), K.Vec(TEXT("U7"))); }
		FMaker::Out(C, { { TEXT("Normal"), CMOT_Float3 }, { TEXT("Rough"), CMOT_Float1 }, { TEXT("Spec"), CMOT_Float1 }, { TEXT("Glow"), CMOT_Float3 }, { TEXT("AO"), CMOT_Float1 }, { TEXT("Mask"), CMOT_Float1 }, { TEXT("Leaf"), CMOT_Float1 }, { TEXT("Sub"), CMOT_Float3 }, { TEXT("Metal"), CMOT_Float1 } });
		K.Set(MP_BaseColor, C, 0); K.Set(MP_Normal, C, 1); K.Set(MP_Roughness, C, 2); K.Set(MP_Specular, C, 3); K.Set(MP_EmissiveColor, C, 4); K.Set(MP_AmbientOcclusion, C, 5); K.Set(MP_OpacityMask, C, 6); K.Set(MP_SubsurfaceColor, C, 8); K.Set(MP_Metallic, C, 9);
		auto* Lit = K.Add<UMaterialExpressionShadingModel>(); Lit->ShadingModel = MSM_DefaultLit; auto* Leaf = K.Add<UMaterialExpressionShadingModel>(); Leaf->ShadingModel = MSM_TwoSidedFoliage;
		auto* If = K.Add<UMaterialExpressionIf>(); If->A.Expression = C; If->A.OutputIndex = 7; If->ConstB = 0.5f; If->AGreaterThanB.Expression = Leaf; If->AEqualsB.Expression = Leaf; If->ALessThanB.Expression = Lit; K.Set(MP_ShadingModel, If);
		auto* S = K.Hlsl(TEXT("MCUltra.ush"), CMOT_Float3, *(Sum + TEXT("uint W, H; Atlas.GetDimensions(W, H); [branch] if (UV2.x > 1.5) return MCUltraHang(MCBlocks(Rel), UV2.x - 2.0, UV2.y, Time, float3(U6.xy, Light.y)); const float2 T = UV * float2(W, H); const uint Bits = (uint)(Classes.Load(int3(int2(T) >> 4, 0)).b * 255.0 + 0.5), Kind = Bits & 7;\nconst bool bLaid = UV2.x < -0.5; /* snow that lies on leaves goes along with them (MCChunkMesher.cpp marks it) */ if (Kind != 1 && Kind != 2 && !bLaid) return float3(0, 0, 0); const float3 B = MCBlocks(Rel); const int Way = bLaid ? 1 : Bits >> 4; const float Up = frac(T.y / 16.0); float3 To = MCUltraSway(B, Way, Up, N, Time, U1.xy); [branch] if (Way > 1 && dot(Rel, Rel) < 9.0e6) for (int i = 0; i < 16; ++i) { const float4 P = More.Load(int3(MC_MORE + i, 0, 0)); if (P.w <= 0.0) break; To += MCUltraBend(B, Way, Up, P); } return To;"))); S->Code.ReplaceInline(TEXT("MC_MORE"), *FString::FromInt(GNumValues), ESearchCase::CaseSensitive); More(S); FMaker::In(S, TEXT("Time"), K.Add<UMaterialExpressionTime>());
		FMaker::In(S, TEXT("UV"), K.Coord(0)); FMaker::In(S, TEXT("Light"), K.Coord(1)); FMaker::In(S, TEXT("UV2"), K.Coord(2)); FMaker::In(S, TEXT("U6"), K.Vec(TEXT("U6"))); FMaker::In(S, TEXT("Rel"), K.Place(WPT_CameraRelativeNoOffsets)); FMaker::In(S, TEXT("N"), K.Add<UMaterialExpressionVertexNormalWS>()); FMaker::In(S, TEXT("U1"), K.Vec(TEXT("U1"))); FMaker::In(S, TEXT("Atlas"), K.Tex(TEXT("Atlas"), Atlas, SAMPLERTYPE_LinearColor)); FMaker::In(S, TEXT("Classes"), K.Tex(TEXT("Classes"), Classes, SAMPLERTYPE_LinearColor)); K.Set(MP_WorldPositionOffset, S); return K.Done();
	}

	UMaterial* MakeSkin(UTexture2D* Any, bool bMesh) // mobs, items, special blocks: a texture of their own, Java's red and white overlay in the vertex alpha
	{
		FMaker K(bMesh ? TEXT("MCLit_Mesh") : TEXT("MCLit_Model")); K.M->BlendMode = BLEND_Masked; K.M->OpacityMaskClipValue = 0.5f; K.M->SetShadingModel(MSM_DefaultLit); K.M->bTangentSpaceNormal = false; K.M->TwoSided = true;
		auto* Cut = K.Add<UMaterialExpressionScalarParameter>(); Cut->ParameterName = TEXT("Cutout"); Cut->DefaultValue = 0.1f;
		auto* C = K.Hlsl(TEXT("MCLit.ush"), CMOT_Float3, bMesh ? TEXT("#if PIXELSHADER\nconst FMCLitOut O = MCLitSkin(UV + UV2, Light, float4(VC, VCA), float3(1.0, 0.62, 0.32), normalize(cross(ddx(Rel), ddy(Rel))), Rel, Atlas, Cutout, W0, W1, A0, A1, U4.w * lerp(1.0, U5.x, Living), 0.0, W2.x, U5, -2.0);\nNormal = O.Normal; Rough = O.Rough; Spec = O.Spec; Glow = O.Glow; AO = O.AO; Mask = O.Mask; Metal = Living > 0.5 ? 2.0 / 255.0 : 0.0; return O.Base;\n#else\nNormal = float3(0, 0, 1); Rough = 1; Spec = 0; Glow = 0; AO = 1; Mask = 1; Metal = 0; return 0.5;\n#endif")
			: TEXT("#if PIXELSHADER\nconst bool bFur = UV3.x > 7.5; const float Fur = bFur ? saturate(frac(UV3.x + 0.001) / 0.96) : 0.0; float2 Root = UV, Hair = 0; float Tone = 1.0; if (bFur) Root = MCFurCut(UV, Fur < 0.01 ? 0.0 : Fur, UV3.x > 8.99, Atlas, Hair, Tone); FMCLitOut O = MCLitSkin(Root, Light, float4(VC, VCA), float3(UV2, UV3.y), N, Rel, Atlas, Cutout, W0, W1, A0, A1, bFur ? 0.0 : U4.w * lerp(1.0, U5.x, Living), bFur ? 0.0 : UV3.x, W2.x, Living > 0.5 ? U5 : float4(0, 0, 0, 0), UV4.x); if (bFur) { O.Base *= Tone; O.Rough = 0.72; O.Spec = 0.22; const float2 Du = ddx(UV), Dv = ddy(UV); const float Dt = Du.x * Dv.y - Du.y * Dv.x; if (abs(Dt) > 1e-14) { const float3 Px = ddx(Rel), Py = ddy(Rel); const float3 Along = ((Px * Dv.y - Py * Du.y) * Hair.x + (Py * Du.x - Px * Dv.x) * Hair.y) / Dt; O.Normal = normalize(O.Normal + normalize(Along + 1e-5) * 0.35 * Fur); } }\nNormal = O.Normal; Rough = O.Rough; Spec = O.Spec; Glow = O.Glow; AO = O.AO; Mask = O.Mask; Metal = Living > 0.5 ? 2.0 / 255.0 : 0.0; return O.Base;\n#else\nNormal = float3(0, 0, 1); Rough = 1; Spec = 0; Glow = 0; AO = 1; Mask = 1; Metal = 0; return 0.5;\n#endif"));
		FMaker::In(C, TEXT("UV"), K.Coord(0)); FMaker::In(C, TEXT("Light"), K.Coord(1)); FMaker::In(C, TEXT("UV2"), K.Coord(2)); if (!bMesh) { FMaker::In(C, TEXT("UV3"), K.Coord(3)); FMaker::In(C, TEXT("UV4"), K.Coord(4)); FMaker::In(C, TEXT("N"), K.Add<UMaterialExpressionVertexNormalWS>()); } K.VertexColor(C); FMaker::In(C, TEXT("Rel"), K.Place()); FMaker::In(C, TEXT("Cutout"), Cut);
		FMaker::In(C, TEXT("W0"), K.Vec(TEXT("W0"))); FMaker::In(C, TEXT("W1"), K.Vec(TEXT("U2"))); /* W1, but in ULTRA the rays bring the light */ { auto* Lv = K.Add<UMaterialExpressionScalarParameter>(); Lv->ParameterName = TEXT("Living"); Lv->DefaultValue = 0.0f; FMaker::In(C, TEXT("Living"), Lv); FMaker::In(C, TEXT("U5"), K.Vec(TEXT("U5"))); }
		FMaker::In(C, TEXT("U4"), K.Vec(TEXT("U4"))); FMaker::In(C, TEXT("W2"), K.Vec(TEXT("W2"))); FMaker::In(C, TEXT("A0"), K.Vec(TEXT("A0"))); FMaker::In(C, TEXT("A1"), K.Vec(TEXT("A1"))); FMaker::In(C, TEXT("Atlas"), K.Tex(TEXT("Atlas"), Any, SAMPLERTYPE_LinearColor));
		FMaker::Out(C, { { TEXT("Normal"), CMOT_Float3 }, { TEXT("Rough"), CMOT_Float1 }, { TEXT("Spec"), CMOT_Float1 }, { TEXT("Glow"), CMOT_Float3 }, { TEXT("AO"), CMOT_Float1 }, { TEXT("Mask"), CMOT_Float1 }, { TEXT("Metal"), CMOT_Float1 } });
		K.Set(MP_BaseColor, C, 0); K.Set(MP_Normal, C, 1); K.Set(MP_Roughness, C, 2); K.Set(MP_Specular, C, 3); K.Set(MP_EmissiveColor, C, 4); K.Set(MP_AmbientOcclusion, C, 5); K.Set(MP_OpacityMask, C, 6); K.Set(MP_Metallic, C, 7);
		if (bMesh) { auto* S = K.Hlsl(TEXT("MCUltra.ush"), CMOT_Float3, TEXT("return UV3.x > 1.5 ? MCUltraHang(MCBlocks(Rel), UV3.x - 2.0, UV3.y, Time, float3(U6.xy, Light.y)) : float3(0, 0, 0);")); FMaker::In(S, TEXT("UV3"), K.Coord(3)); FMaker::In(S, TEXT("Light"), K.Coord(1)); FMaker::In(S, TEXT("Rel"), K.Place(WPT_CameraRelativeNoOffsets)); FMaker::In(S, TEXT("U6"), K.Vec(TEXT("U6"))); FMaker::In(S, TEXT("Time"), K.Add<UMaterialExpressionTime>()); K.Set(MP_WorldPositionOffset, S); } // the writing of a hanging sign goes with its board
		return K.Done();
	}

	UMaterial* MakeWater() // Unreal's single layer water: refraction and colour by depth come from the engine
	{
		FMaker K(TEXT("MCLit_Water")); K.M->BlendMode = BLEND_Masked; K.M->SetShadingModel(MSM_SingleLayerWater); K.M->bTangentSpaceNormal = false; K.M->TwoSided = false; // the game brings the lower side as faces of its own
		auto* C = K.Hlsl(TEXT("MCLit.ush"), CMOT_Float3, TEXT("#if PIXELSHADER\nif (W4.w > 1.5) clip(-1); /* the eye is in the water: far away it is all blue, and this one shone white there */ if (abs(N.z) < 0.5 && dot(Rel.xy, Rel.xy) > 1.6e4 * 1.6e4 && MCBlocks(Rel).z < 63.2) clip(-1); /* a wall of water below the level of the sea, far away: the side of a chunk whose neighbour was not there when its mesh was made. It was painted over the sea in front of it, a dark patch near the horizon */ [branch] if (W4.w > 0.5 && max(abs(Rel.x), abs(Rel.y)) < 96000.0) { const int2 Ch = int2(floor((MCBlocks(Rel) - N * 0.02).xy / 16.0)) & 127; if ((uint)(Ready.Load(int3(Ch, 0)).r * 255.0 + 0.5) & 1) if (length(Rel.xy) * 0.01 < MCGoes(U6.z, Parameters.SvPosition.xy)) clip(-1); }\nMCEdge(Rel, W4, Parameters.SvPosition.xy); const float3 B = MCBlocks(Rel); const float Dist = length(Rel), T = ResolvedView.GameTime, Sky = saturate(Light.y / 240.0); float2 S = MCWaves(B.xy, T, Dist, W0.x) * (0.25 + 0.75 * Sky);\n"
			"S += MCRipples(B.xy, T, 0.85 * W0.x) * 0.22 * saturate(1.3 - Dist * 0.0007) * saturate(Sky * 4.0 - 3.0);\nconst float Top = saturate(N.z * 4.0 - 2.0); Normal = normalize(lerp(N, float3(-S, 1), Top));\n"
			"const float2 Tx = View.BufferSizeAndInvSize.zw, ScreenUV = Parameters.SvPosition.xy * Tx; const float Mine = Parameters.ScreenPosition.w; float Behind = MaterialExpressionSceneDepthWithoutWater(ScreenUV, 1e6);\n" // a place in the buffer, not in the picture: in a window of odd size the two differ by some pixels, and every edge in front of the water had a white rim
			"for (int e = 0; e < 4; ++e) Behind = max(Behind, MaterialExpressionSceneDepthWithoutWater(ScreenUV + Tx * float2(e == 0 ? 1.5 : e == 1 ? -1.5 : 0.0, e == 2 ? 1.5 : e == 3 ? -1.5 : 0.0), 1e6));\n" // what stands in front of the water next to this pixel does not touch it
			"const float Deep = Behind > Mine ? (Behind - Mine) * abs(dot(normalize(Rel), float3(0, 0, 1))) : 1e6;\n"
			"const float Line = MCNoise(B.xy * 1.7 + T * 0.25) * 0.6 + MCNoise(B.xy * 5.0 - T * 0.4) * 0.4; const float Foam = Top * saturate(1.0 - Deep / 13.0) * smoothstep(0.35, 0.65, Line + 0.35 * sin(Deep * 0.4 - T * 1.1) + 0.05) * 0.5;\n"
			"const float3 Hue = float3(UV2, UV3.y), Tint = lerp(pow(max(VC, 0.0), 2.2), float3(0.10, 0.42, 0.50), lerp(0.85, 0.45, Sky)); Rough = lerp(0.05 + 0.10 * W0.x, 0.7, Foam); Glow = (Tint * 0.10 + Foam * 0.5) * (MCBlockLight(saturate(Light.x / 240.0), Hue) * W1.w + W1.rgb);\n"
			"Scatter = Tint * 0.00055 * lerp(0.25, 1.0, Sky); Absorb = (1.0 - Tint * 0.9) * 0.0016 * float3(2.2, 0.8, 0.5); AO = lerp(1.0, MCCurve(Sky), W0.y > 1.5 ? W0.y - 2.0 : W0.y); Opac = Foam * 0.75; Shine = 0.5 * lerp(0.02, 1.0, saturate(AO * 1.5)) * lerp(0.12, 1.0, Top);\n"
			"[branch] if (W4.w > 0.5 && N.z > -0.5) { const float3 Eats = float3(0.34, 0.085, 0.055) * 0.8, Own = (A0.rgb * 0.10 + A1.rgb * 0.05) * float3(0.10, 0.62, 0.80) + U3.w * float3(0.0022, 0.0130, 0.0165); const float Way = Behind > Mine ? (Behind - Mine) * 0.01 : 80.0; Glow = (Own * lerp(0.15, 1.0, MCCurve(Sky)) + W1.rgb * float3(0.10, 0.42, 0.50) * MCCurve(Sky)) * (1.0 - exp(-Eats * min(Way, 80.0))) + Foam * 0.1 * W1.rgb; Scatter = 0; Absorb = Eats * 0.01; }\n"
			"Under = 1; const float Way = saturate(1.6 - Dist * 0.0004) * W3.w * Sky; [branch] if (Way > 0.0 && W3.z > 0.03) { const float3 G = Rel * (Behind / Mine), Gb = MCBlocks(G); const float Dp = max(Rel.z - G.z, 0.0) * 0.01; Under = lerp(1.0, 0.55 + MCCaustics(Gb.xy + W3.xy / max(W3.z, 0.25) * Dp, T) * 1.3, saturate(Dp * 1.5) * exp(-Dp * 0.12) * Way); }\n"
			"[branch] if (N.z < -0.5) { const float3 D = normalize(Rel); const float2 Sl = MCWaves(B.xy, T, Dist, W0.x) * 2.2; const float Up = dot(D, normalize(float3(Sl, 1))), Win = smoothstep(0.60, 0.72, Up); Normal = normalize(float3(Sl, -1)); Scatter = 0; Absorb = 0; Under = 1; Rough = 0.1;\n"
			"Opac = lerp(0.88, 0.04, Win); Glow = Tint * lerp(0.10, 0.02, Win) * (A0.rgb + A1.rgb) * MCCurve(Sky) + (A0.rgb + A1.rgb) * MCCurve(Sky) * 0.30 * exp(-pow((Up - 0.67) * 16.0, 2.0)); return Tint * 0.05; }\n" // from below: only straight up one sees out, all around the surface is a mirror of the deep
			"return lerp(0.02, 0.75, Foam);\n"
			"#else\nNormal = float3(0, 0, 1); Rough = 1; Glow = 0; Scatter = 0; Absorb = 0; AO = 1; Opac = 0; Under = 1; Shine = 0; return 0;\n#endif"));
		FMaker::In(C, TEXT("Light"), K.Coord(1)); FMaker::In(C, TEXT("UV2"), K.Coord(2)); FMaker::In(C, TEXT("UV3"), K.Coord(3)); K.VertexColor(C); FMaker::In(C, TEXT("N"), K.Add<UMaterialExpressionVertexNormalWS>()); FMaker::In(C, TEXT("Rel"), K.Place());
		FMaker::In(C, TEXT("W0"), K.Vec(TEXT("W0"))); FMaker::In(C, TEXT("W1"), K.Vec(TEXT("W1"))); FMaker::In(C, TEXT("W3"), K.Vec(TEXT("W3"))); FMaker::In(C, TEXT("W4"), K.Vec(TEXT("W4"))); FMaker::In(C, TEXT("A0"), K.Vec(TEXT("A0"))); FMaker::In(C, TEXT("A1"), K.Vec(TEXT("A1"))); FMaker::In(C, TEXT("U3"), K.Vec(TEXT("U3"))); FMaker::In(C, TEXT("U6"), K.Vec(TEXT("U6")));
		FMaker::Out(C, { { TEXT("Normal"), CMOT_Float3 }, { TEXT("Rough"), CMOT_Float1 }, { TEXT("Glow"), CMOT_Float3 }, { TEXT("Scatter"), CMOT_Float3 }, { TEXT("Absorb"), CMOT_Float3 }, { TEXT("AO"), CMOT_Float1 }, { TEXT("Opac"), CMOT_Float1 }, { TEXT("Under"), CMOT_Float1 }, { TEXT("Shine"), CMOT_Float1 } }); { FMaker::In(C, TEXT("Ready"), K.Tex(TEXT("Ready"), MCUltra_Ready(), SAMPLERTYPE_LinearGrayscale)); }
		K.Set(MP_BaseColor, C, 0); K.Set(MP_Normal, C, 1); K.Set(MP_Roughness, C, 2); K.Set(MP_EmissiveColor, C, 3); K.Set(MP_AmbientOcclusion, C, 6); K.Set(MP_Opacity, C, 7); K.Set(MP_Specular, C, 9);
		auto* W = K.Add<UMaterialExpressionSingleLayerWaterMaterialOutput>(); W->ScatteringCoefficients.Expression = C; W->ScatteringCoefficients.OutputIndex = 4; W->AbsorptionCoefficients.Expression = C; W->AbsorptionCoefficients.OutputIndex = 5; W->ColorScaleBehindWater.Expression = C; W->ColorScaleBehindWater.OutputIndex = 8;
		auto* H = K.Hlsl(TEXT("MCLit.ush"), CMOT_Float3, TEXT("const float3 B = MCBlocks(Rel); const float T = Time; return float3(0, 0, (sin(B.x * 0.8 + T * 1.3) + sin(B.y * 0.6 - T * 1.1 + B.x * 0.3) + sin((B.x + B.y) * 1.7 + T * 2.0) * 0.4) * 1.6 * (1.0 + 1.5 * W0.x) * saturate(1.0 - length(Rel) * 0.0001));")); // the surface itself moves a few centimetres
		FMaker::In(H, TEXT("Time"), K.Add<UMaterialExpressionTime>()); FMaker::In(H, TEXT("Rel"), K.Place(WPT_CameraRelativeNoOffsets)); FMaker::In(H, TEXT("W0"), K.Vec(TEXT("W0"))); K.Set(MP_WorldPositionOffset, H);
		return K.Done();
	}

	UMaterial* MakeGlass(UTexture2D* Atlas, UTexture2D* Classes, UTexture2D* Relief) // ice, stained glass, slime, honey
	{
		FMaker K(TEXT("MCLit_Glass")); K.M->BlendMode = BLEND_Translucent; K.M->TranslucencyPass = MTP_BeforeDOF; /* else it is laid over the picture after the haze (MCUltraMelt.usf): ice beyond the rays would stay as bright as near by */ K.M->SetShadingModel(MSM_DefaultLit); K.M->bTangentSpaceNormal = false; K.M->TranslucencyLightingMode = TLM_SurfacePerPixelLighting; K.M->bScreenSpaceReflections = true;
		auto* C = K.Hlsl(TEXT("MCLit.ush"), CMOT_Float3, TEXT("#if PIXELSHADER\nconst float3 Hue = float3(UV2, UV3.y);\n[branch] if (W4.w > 0.5 && max(abs(Rel.x), abs(Rel.y)) < 96000.0) { const int2 Ch = int2(floor((MCBlocks(Rel) - N * 0.02).xy / 16.0)) & 127; if ((uint)(Ready.Load(int3(Ch, 0)).r * 255.0 + 0.5) & 2) if (W4.w > 1.5 || length(Rel.xy) * 0.01 < MCGoes(U6.z, Parameters.SvPosition.xy)) clip(-1); } /* ULTRA: the rays draw it */\nconst FMCLitOut O = MCLitSolid(UV, Light, float4(VC, VCA), Hue, N, Rel, Atlas, AtlasSampler, Classes, Relief, ReliefSampler, W0, W1, W2, 0.0, 0.0, Made);\nconst float F = pow(1.0 - saturate(abs(dot(normalize(Rel), N))), 4.0);\n"
			"Normal = O.Normal; Rough = 0.12; Glow = O.Glow + O.Base * O.AO * W3.w * 1.6 * (0.10 + pow(saturate(dot(normalize(Rel), W3.xyz)), 3.0)); Opac = saturate(Atlas.SampleLevel(AtlasSampler, UV, 0).a + F * 0.5); return O.Base;\n#else\nNormal = float3(0, 0, 1); Rough = 1; Glow = 0; Opac = 1; return 0.5;\n#endif"));
		FMaker::In(C, TEXT("UV"), K.Coord(0)); FMaker::In(C, TEXT("Light"), K.Coord(1)); FMaker::In(C, TEXT("UV2"), K.Coord(2)); FMaker::In(C, TEXT("UV3"), K.Coord(3)); K.VertexColor(C); FMaker::In(C, TEXT("N"), K.Add<UMaterialExpressionVertexNormalWS>()); FMaker::In(C, TEXT("Rel"), K.Place());
		FMaker::In(C, TEXT("W0"), K.Vec(TEXT("W0"))); FMaker::In(C, TEXT("W1"), K.Vec(TEXT("W1"))); FMaker::In(C, TEXT("W2"), K.Vec(TEXT("W2"))); FMaker::In(C, TEXT("W3"), K.Vec(TEXT("W3"))); FMaker::In(C, TEXT("Made"), K.Tex(TEXT("Made"), MCLit_Made(), SAMPLERTYPE_LinearColor)); FMaker::In(C, TEXT("Atlas"), K.Tex(TEXT("Atlas"), Atlas, SAMPLERTYPE_LinearColor)); FMaker::In(C, TEXT("Classes"), K.Tex(TEXT("Classes"), Classes, SAMPLERTYPE_LinearColor)); FMaker::In(C, TEXT("Relief"), K.Tex(TEXT("Relief"), Relief, SAMPLERTYPE_LinearColor));
		FMaker::Out(C, { { TEXT("Normal"), CMOT_Float3 }, { TEXT("Rough"), CMOT_Float1 }, { TEXT("Glow"), CMOT_Float3 }, { TEXT("Opac"), CMOT_Float1 } });
		{ FMaker::In(C, TEXT("Ready"), K.Tex(TEXT("Ready"), MCUltra_Ready(), SAMPLERTYPE_LinearGrayscale)); FMaker::In(C, TEXT("W4"), K.Vec(TEXT("W4"))); FMaker::In(C, TEXT("U6"), K.Vec(TEXT("U6"))); }
		K.Set(MP_BaseColor, C, 0); K.Set(MP_Normal, C, 1); K.Set(MP_Roughness, C, 2); K.Set(MP_EmissiveColor, C, 3); K.Set(MP_Opacity, C, 4); return K.Done();
	}

	UMaterial* MakeLens() // rain on the lens: the finished picture, read at another place
	{
		FMaker K(TEXT("MCUltra_Lens")); K.M->MaterialDomain = MD_PostProcess; K.M->bUsedWithVirtualHeightfieldMesh = false; K.M->BlendableLocation = BL_SceneColorAfterTonemapping; K.M->SetShadingModel(MSM_Unlit);
		auto* Pic = K.Add<UMaterialExpressionSceneTexture>(); Pic->SceneTextureId = PPI_PostProcessInput0; Pic->bFiltered = true;
		auto* C = K.Hlsl(TEXT("MCLens.ush"), CMOT_Float3, TEXT("#if PIXELSHADER\nconst float2 UV = GetViewportUV(Parameters); float Rim, Glint; const float2 To = MCLens(UV, View.ViewSizeAndInvSize.x * View.ViewSizeAndInvSize.w, View.RealTime, U3.x, U3.y, U3.z, Rim, Glint); float3 C = all(abs(To - UV) < 1e-6) ? Here.rgb : SceneTextureLookup(ViewportUVToSceneTextureUV(To, 14), 14, true).rgb * (1.0 - Rim) + Glint * (0.12 + 0.5 * dot(Here.rgb, 0.333)); [branch] if (U8.x > 0.5) { const float2 Sc = (UV * 2.0 - 1.0) * float2(1, -1); const float3 Fw = View.ViewForward, Rt = View.ViewRight, Uu = View.ViewUp, Ray = Fw + Rt * Sc.x / View.ViewToClip[0][0] + Uu * Sc.y / View.ViewToClip[1][1], Rel = Ray * Dep * 0.01; C = MCEnter(C, Rel, DFFmodDemote(ResolvedView.WorldCameraOrigin, 409600.0) * 0.01 + Rel, normalize(Ray), Fw, Rt, Uu, U8, U9); } return C;\n#else\nreturn 0;\n#endif"));
		FMaker::In(C, TEXT("Here"), Pic); FMaker::In(C, TEXT("U3"), K.Vec(TEXT("U3"))); FMaker::In(C, TEXT("U8"), K.Vec(TEXT("U8"))); FMaker::In(C, TEXT("U9"), K.Vec(TEXT("U9"))); FMaker::In(C, TEXT("Dep"), K.Add<UMaterialExpressionSceneDepth>()); K.Set(MP_EmissiveColor, C); return K.Done();
	}

	UMaterial* MakeSky()
	{
		FMaker K(TEXT("MCLit_Sky")); K.M->BlendMode = BLEND_Opaque; K.M->SetShadingModel(MSM_Unlit); K.M->TwoSided = true; K.M->bIsSky = true;
		auto* C = K.Hlsl(TEXT("MCLitSky.ush"), CMOT_Float3, TEXT("#if PIXELSHADER\nreturn MCSky(-V, Atmos, Disk, SunLit, MoonLit, Ambient, S0, S1, S2, S3, S4, A2, S5, S6);\n#else\nreturn 0;\n#endif"));
		auto* Disk = K.Add<UMaterialExpressionSkyAtmosphereLightDiskLuminance>(); auto* L0 = K.Add<UMaterialExpressionSkyAtmosphereLightIlluminanceOnGround>(); auto* L1 = K.Add<UMaterialExpressionSkyAtmosphereLightIlluminanceOnGround>(); L1->LightIndex = 1;
		FMaker::In(C, TEXT("V"), K.Add<UMaterialExpressionCameraVectorWS>()); FMaker::In(C, TEXT("Atmos"), K.Add<UMaterialExpressionSkyAtmosphereViewLuminance>()); FMaker::In(C, TEXT("Disk"), Disk); FMaker::In(C, TEXT("SunLit"), L0); FMaker::In(C, TEXT("MoonLit"), L1); FMaker::In(C, TEXT("Ambient"), K.Add<UMaterialExpressionSkyAtmosphereDistantLightScatteredLuminance>());
		for (const TCHAR* P : { TEXT("S0"), TEXT("S1"), TEXT("S2"), TEXT("S3"), TEXT("S4"), TEXT("A2"), TEXT("S5"), TEXT("S6") }) FMaker::In(C, P, K.Vec(P)); K.Set(MP_EmissiveColor, C); return K.Done();
	}
}
#else
namespace
{
	UMaterial* MakeSolid(UTexture2D*, UTexture2D*, UTexture2D*) { return MCMat::Baked(TEXT("MCLit_Solid")); }
	UMaterial* MakeUltra(UTexture2D*, UTexture2D*, UTexture2D*) { return MCMat::Baked(TEXT("MCUltra_Solid")); }
	UMaterial* MakePile(UTexture2D*) { return MCMat::Baked(TEXT("MCUltra_Pile")); }
	UMaterial* MakeLeaves() { return MCMat::Baked(TEXT("MCUltra_Leaves")); }
	UMaterial* MakeSkin(UTexture2D*, bool bMesh) { return MCMat::Baked(bMesh ? TEXT("MCLit_Mesh") : TEXT("MCLit_Model")); }
	UMaterial* MakeWater() { return MCMat::Baked(TEXT("MCLit_Water")); }
	UMaterial* MakeGlass(UTexture2D*, UTexture2D*, UTexture2D*) { return MCMat::Baked(TEXT("MCLit_Glass")); }
	UMaterial* MakeLens() { return MCMat::Baked(TEXT("MCUltra_Lens")); }
	UMaterial* MakeSky() { return MCMat::Baked(TEXT("MCLit_Sky")); }
}
#endif

static float GSandNow = 0.0f; static int32 GEnterShown = 0; bool MCUltra_EnterShown() { return GEnterShown > 4; } // pictures the arrival has been on the lens

AMCLitLook::AMCLitLook()
{
	PrimaryActorTick.bCanEverTick = false; RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	const auto Light = [this](const TCHAR* Name, int32 Index) { auto* L = CreateDefaultSubobject<UDirectionalLightComponent>(Name); L->SetupAttachment(RootComponent); L->SetMobility(EComponentMobility::Movable); L->bAtmosphereSunLight = true; L->AtmosphereSunLightIndex = Index; L->bUsedAsAtmosphereSunLight_DEPRECATED = false; L->LightSourceAngle = 0.6f; L->CascadeDistributionExponent = 2.4f; L->DynamicShadowCascades = 4; L->ShadowBias = 0.35f; L->ShadowSlopeBias = 0.5f; L->bCastCloudShadows = false; L->VolumetricScatteringIntensity = 1.0f; return L; };
	Sun = Light(TEXT("Sun"), 0); Moon = Light(TEXT("Moon"), 1);
	SkyLight = CreateDefaultSubobject<USkyLightComponent>(TEXT("SkyLight")); SkyLight->SetupAttachment(RootComponent); SkyLight->SetMobility(EComponentMobility::Movable); SkyLight->bRealTimeCapture = true; SkyLight->bLowerHemisphereIsBlack = false; SkyLight->VolumetricScatteringIntensity = 0.35f; SkyLight->CubemapResolution = 128;
	Air = CreateDefaultSubobject<USkyAtmosphereComponent>(TEXT("Air")); Air->SetupAttachment(RootComponent); Air->SetMobility(EComponentMobility::Movable);
	Fog = CreateDefaultSubobject<UExponentialHeightFogComponent>(TEXT("Fog")); Fog->SetupAttachment(RootComponent); Fog->SetMobility(EComponentMobility::Movable);
	Clouds3 = CreateDefaultSubobject<UVolumetricCloudComponent>(TEXT("Clouds")); Clouds3->SetupAttachment(RootComponent); Clouds3->SetMobility(EComponentMobility::Movable); Clouds3->SetVisibility(false); Clouds3->LayerBottomAltitude = 1.6f; Clouds3->LayerHeight = 3.0f; Clouds3->TracingMaxDistance = 40.0f;
	Post = CreateDefaultSubobject<UPostProcessComponent>(TEXT("Post")); Post->SetupAttachment(RootComponent); Post->bUnbound = true; Post->Priority = 1000.0f; /* the game has settings of its own in every world, with a fixed exposure: until 2026-12-27 they won, the eye never adapted and Brightness did nothing */
	Dome = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Dome")); Dome->SetupAttachment(RootComponent); Dome->SetMobility(EComponentMobility::Movable); Dome->SetCollisionEnabled(ECollisionEnabled::NoCollision); Dome->CastShadow = false; Dome->bAffectDynamicIndirectLighting = false; Dome->bAffectDistanceFieldLighting = false;
}

void AMCLitLook::SetUltra(UTexture2D* Classes) { UltraClasses = Classes; UltraMat = nullptr; MCUltra_Textures(AtlasNow, Classes, ReliefNow); }

UMaterialInterface* AMCLitLook::Material(EMCLitMaterial Kind)
{
	if (Kind == EMCLitMaterial::Num) { static UMaterialInterface* One = nullptr; if (!One) { One = MCMat::Use(MakeLens()); if (One) One->AddToRoot(); } return One; } // the lens
	if (Kind == EMCLitMaterial::Solid && UltraClasses && MCUltra_On())
	{
		static UMaterial* Base = nullptr; if (!Base) { Base = MakeUltra(AtlasNow, UltraClasses, ReliefNow); if (!Base) return nullptr; Base->AddToRoot(); } if (!UltraMat) { auto* I = MCMat::Use(Base, this); I->SetTextureParameterValue(TEXT("Atlas"), AtlasNow); I->SetTextureParameterValue(TEXT("Classes"), UltraClasses); I->SetTextureParameterValue(TEXT("Relief"), ReliefNow); I->SetTextureParameterValue(TEXT("Made"), MCLit_Made()); UltraMat = I; } return UltraMat;
	}
	return Mats.IsValidIndex((int32)Kind) ? Mats[(int32)Kind] : nullptr;
}

UMaterialInterface* AMCLitLook::Pile()
{
	static UMaterial* Base = nullptr; if (!Base) { Base = MakePile(AtlasNow); if (!Base) return nullptr; Base->AddToRoot(); } if (!PileMat) { auto* I = MCMat::Use(Base, this); I->SetTextureParameterValue(TEXT("Atlas"), AtlasNow); PileMat = I; } return PileMat;
}

UMaterialInterface* AMCLitLook::Leaves() { static UMaterialInterface* One = nullptr; if (!One) { One = MCMat::Use(MakeLeaves()); if (One) One->AddToRoot(); } return One; }

void AMCLitLook::Atlas(UTexture2D* A, UTexture2D* Classes, UTexture2D* Relief)
{
	AtlasNow = A; ReliefNow = Relief; UltraMat = PileMat = nullptr;
	for (TObjectPtr<UMaterialInterface>& M : Mats) if (auto* I = Cast<UMaterialInstanceDynamic>(M.Get())) M = MCMat::Use(I->GetMaterial(), this); if (Mats.Num()) Dome->SetMaterial(0, Mats[(int32)EMCLitMaterial::Sky]);
	for (UMaterialInterface* M : Mats) if (auto* I = Cast<UMaterialInstanceDynamic>(M)) { I->SetTextureParameterValue(TEXT("Atlas"), A); I->SetTextureParameterValue(TEXT("Classes"), Classes); I->SetTextureParameterValue(TEXT("Relief"), Relief); I->SetTextureParameterValue(TEXT("Made"), MCLit_Made()); }
}

UMaterialInterface* AMCLitLook::Skin(UTexture2D* T, bool bMesh, float Cutout, bool bLiving)
{
	static UMaterial* Base[2] = {}; UMaterial*& B = Base[bMesh ? 1 : 0]; if (!B) { B = MakeSkin(T, bMesh); if (!B) return nullptr; B->AddToRoot(); } auto* I = MCMat::Use(B); I->SetTextureParameterValue(TEXT("Atlas"), T); I->SetScalarParameterValue(TEXT("Cutout"), Cutout); I->SetScalarParameterValue(TEXT("Living"), bLiving ? 1.0f : 0.0f); return I;
}

FLinearColor AMCLitLook::UnlitLight(float Block, float Sky) const
{
	const auto Curve = [](float L) { return L / (4.0f - 3.0f * L); }; const float B = Curve(Block), S = Curve(Sky); const FLinearColor Warm(1.0f, 0.80f, 0.60f); return Warm * (B * 0.75f + B * B * B * 0.85f) + Around + Air_ * S + SunNow * FMath::Clamp((Sky - 0.9f) * 10.0f, 0.0f, 1.0f);
}

void AMCLitLook::Start(UTexture2D* InAtlas, UTexture2D* Classes, UTexture2D* Relief)
{
	static UMaterial* Base[(int32)EMCLitMaterial::Num] = {}; // once for the whole program: the look can be switched off and on again
	if (!Base[0]) { UMaterial* Made[] = { MakeSolid(InAtlas, Classes, Relief), MakeWater(), MakeGlass(InAtlas, Classes, Relief), nullptr, nullptr, MakeSky() }; for (int32 i = 0; i < UE_ARRAY_COUNT(Made); ++i) { Base[i] = Made[i]; if (Base[i]) Base[i]->AddToRoot(); } }
	for (UMaterial* M : Base) Mats.Add(MCMat::Use(M, this)); Atlas(InAtlas, Classes, Relief);
	Dome->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere"))); Dome->SetWorldScale3D(FVector(40000.0)); if (Mats.Num()) Dome->SetMaterial(0, Mats[(int32)EMCLitMaterial::Sky]);

	if (IConsoleVariable* V = IConsoleManager::Get().FindConsoleVariable(TEXT("r.Shadow.Virtual.Enable"))) { VirtualBefore = V->GetInt(); V->Set(0, ECVF_SetByCode); } // virtual shadow maps cannot draw the terrain (its vertex factory is not in the GPU scene): cascades do
	FPostProcessSettings& P = Post->Settings; // everything the look needs is set for its own view only, so that no other preset sees any of it
	P.bOverride_DynamicGlobalIlluminationMethod = P.bOverride_ReflectionMethod = true;
	P.bOverride_AutoExposureMethod = P.bOverride_AutoExposureBias = P.bOverride_AutoExposureApplyPhysicalCameraExposure = true; P.AutoExposureMethod = AEM_Manual; P.AutoExposureApplyPhysicalCameraExposure = false;
	P.bOverride_BloomIntensity = P.bOverride_BloomThreshold = true; P.BloomIntensity = 0.55f; P.BloomThreshold = -1.0f; P.bOverride_VignetteIntensity = true; P.VignetteIntensity = 0.18f; P.bOverride_MotionBlurAmount = true; P.MotionBlurAmount = 0.0f; P.bOverride_LensFlareIntensity = true; P.LensFlareIntensity = 0.0f;
	P.bOverride_ColorSaturation = P.bOverride_ColorContrast = true; P.ColorSaturation = FVector4(1.06, 1.06, 1.06, 1.0); P.ColorContrast = FVector4(1.04, 1.04, 1.04, 1.0);
	P.bOverride_AmbientOcclusionStaticFraction = true; P.AmbientOcclusionStaticFraction = 0.0f; // without Lumen the engine would multiply the whole picture, lamps too, by the material's occlusion, which is our sky light
	P.bOverride_LumenSceneDetail = false; P.bOverride_AmbientOcclusionIntensity = true; P.AmbientOcclusionIntensity = 0.7f;
}

void AMCLitLook::EndPlay(const EEndPlayReason::Type Why)
{
	MCUltra_Frame(FMCUltraFrame()); MCLitVoxel_Frame(FMCLitVoxelFrame()); if (VirtualBefore >= 0) if (IConsoleVariable* V = IConsoleManager::Get().FindConsoleVariable(TEXT("r.Shadow.Virtual.Enable"))) V->Set(VirtualBefore, ECVF_SetByCode); Super::EndPlay(Why);
}

bool AMCLitLook::UltraWater() { static const auto* W = IConsoleManager::Get().FindConsoleVariable(TEXT("mc.ultra.water")); return MCUltra_On() && W && W->GetInt() != 0; }

void AMCLitLook::Picture(FPostProcessSettings& P, bool bUltra) // glow, colours, contrast. Not ULTRA: exactly the values of Start
{
	if (!bUltra) { Mood = 0.0f; if (bPicture) { bPicture = false; P.MotionBlurAmount = 0.0f; P.bOverride_MotionBlurMax = P.bOverride_DepthOfFieldFocalDistance = P.bOverride_DepthOfFieldFstop = P.bOverride_DepthOfFieldSensorWidth = false; Colours(P, 0); P.BloomIntensity = 0.55f; P.ColorSaturation = FVector4(1.06, 1.06, 1.06, 1.0); P.ColorContrast = FVector4(1.04, 1.04, 1.04, 1.0); P.bOverride_BloomSizeScale = P.bOverride_LocalExposureHighlightContrastScale = P.bOverride_LocalExposureShadowContrastScale = P.bOverride_FilmToe = P.bOverride_FilmSlope = false; } return; }
	bPicture = true; const float G = FMath::Clamp(CVarUGrade.GetValueOnGameThread(), 0.0f, 1.0f), L = FMath::Clamp(CVarULocal.GetValueOnGameThread(), 0.0f, 1.0f), B = FMath::Max(0.0f, CVarUBloom.GetValueOnGameThread()); P.BloomIntensity = 0.75f * B; P.bOverride_BloomSizeScale = true; P.BloomSizeScale = 5.0f; const float Sat = FMath::Lerp(1.06f, 1.10f, G), Con = FMath::Lerp(1.04f, 1.09f, G); P.ColorSaturation = FVector4(Sat, Sat, Sat, 1.0); P.ColorContrast = FVector4(Con, Con, Con, 1.0); P.VignetteIntensity *= FMath::Lerp(1.0f, 1.4f, G);
	P.bOverride_LocalExposureHighlightContrastScale = P.bOverride_LocalExposureShadowContrastScale = true; P.LocalExposureHighlightContrastScale = FMath::Lerp(1.0f, 0.80f, L); P.LocalExposureShadowContrastScale = FMath::Lerp(1.0f, 0.88f, L); Colours(P, FMath::Clamp(CVarUColour.GetValueOnGameThread(), 0, 7));
}

// The colour profiles of ULTRA (Advanced Graphics, Colors). Only settings of the engine's last step, so none of them costs anything worth measuring
void AMCLitLook::Colours(FPostProcessSettings& P, int32 Which)
{
	struct FTone { float Temp, Tint, Sat, Con, Bloom, Vignette, Grain, Fringe, Light; FVector Dark, Bright; }; // Temp: higher is warmer. Dark, Bright: colour of the shadows and of the light parts; Vignette is added; Light: stops
	static const FTone Tones[] = {
		{ 6500, 0.00f, 1.00f, 1.00f, 1.0f, 0.00f, 0.00f, 0.0f, 0.00f, FVector(1.00, 1.00, 1.00), FVector(1.00, 1.00, 1.00) },  // natural
		{ 6500, 0.00f, 1.28f, 1.07f, 1.1f, 0.00f, 0.00f, 0.0f, 0.05f, FVector(1.00, 1.00, 1.02), FVector(1.01, 1.01, 1.00) },  // vivid
		{ 6500, 0.00f, 0.96f, 1.12f, 1.2f, 0.18f, 0.12f, 0.0f, -0.05f, FVector(0.86, 1.00, 1.12), FVector(1.08, 1.00, 0.90) }, // cinematic: teal shadows, warm light
		{ 8000, 0.02f, 1.10f, 1.03f, 1.5f, 0.10f, 0.00f, 0.0f, 0.05f, FVector(1.03, 0.98, 0.94), FVector(1.08, 1.01, 0.88) },  // golden
		{ 5400, -0.02f, 0.86f, 1.06f, 1.1f, 0.08f, 0.00f, 0.0f, 0.00f, FVector(0.92, 1.00, 1.12), FVector(0.97, 1.01, 1.06) }, // frost
		{ 7000, 0.05f, 1.06f, 0.90f, 3.2f, 0.05f, 0.00f, 0.3f, 0.15f, FVector(1.06, 1.00, 1.10), FVector(1.05, 1.00, 1.02) },  // dream
		{ 6500, 0.00f, 0.00f, 1.22f, 1.0f, 0.30f, 0.30f, 0.0f, 0.00f, FVector(1.00, 1.00, 1.00), FVector(1.00, 1.00, 1.00) },  // noir
		{ 5900, -0.06f, 0.45f, 1.12f, 0.8f, 0.70f, 0.50f, 1.0f, -0.40f, FVector(0.84, 1.03, 0.94), FVector(1.02, 1.00, 0.90) } }; // horror: dark, sick colours, narrow view
	const FTone& T = Tones[Which]; const bool bOn = Which != 0; P.bOverride_WhiteTemp = P.bOverride_WhiteTint = P.bOverride_ColorGainShadows = P.bOverride_ColorGainHighlights = P.bOverride_FilmGrainIntensity = P.bOverride_SceneFringeIntensity = bOn; Mood = T.Light; if (!bOn) return;
	P.WhiteTemp = T.Temp; P.WhiteTint = T.Tint; for (int32 i = 0; i < 3; ++i) { P.ColorSaturation[i] *= T.Sat; P.ColorContrast[i] *= T.Con; } P.ColorGainShadows = FVector4(T.Dark, 1.0); P.ColorGainHighlights = FVector4(T.Bright, 1.0); P.BloomIntensity *= T.Bloom; P.FilmGrainIntensity = T.Grain; P.SceneFringeIntensity = T.Fringe;
	const float Breath = Which == 7 ? 0.10f * FMath::Sin((float)FMath::Fmod(FPlatformTime::Seconds(), 3600.0) * 1.1f) : 0.0f; P.VignetteIntensity = FMath::Max(0.0f, P.VignetteIntensity + T.Vignette + Breath); // horror: the edge of the view breathes
}

void AMCLitLook::Frame(const FMCLitState& S)
{
	const double Now = FPlatformTime::Seconds(); const float Dt = Last > 0.0 ? (float)FMath::Min(Now - Last, 0.25) : 100.0f; Last = Now; const bool bOver = S.Dimension == 0;
	static float WasAngle = S.SunAngle; static int32 Leapt = 0; { const float D = FMath::Abs(FMath::Frac(S.SunAngle - WasAngle + 0.5f) - 0.5f); WasAngle = S.SunAngle; if (D > 0.01f) Leapt = 4; else if (Leapt > 0) --Leapt; } // somebody has set the time. The engine takes the light of the sky anew in a dozen small steps: far water shone white at night for half a second
	{ static IConsoleVariable* const Slice = IConsoleManager::Get().FindConsoleVariable(TEXT("r.SkyLight.RealTimeReflectionCapture.TimeSlice")); static int32 Had = 1; static bool bNow = false; if (Slice && (Leapt > 0) != bNow) { bNow = Leapt > 0; if (bNow) { Had = Slice->GetInt(); Slice->SetWithCurrentPriority(0); } else Slice->SetWithCurrentPriority(Had); } }
	const float A = S.SunAngle * UE_TWO_PI, T = FMath::DegreesToRadians(CVarTilt.GetValueOnGameThread()); const FVector ToSun(FMath::Cos(A), FMath::Sin(A) * FMath::Sin(T), FMath::Sin(A) * FMath::Cos(T)), ToMoon = -ToSun;
	const float Up = (float)ToSun.Z, Day = FMath::SmoothStep(-0.12f, 0.15f, Up), Storm = FMath::Max(S.Rain * 0.6f, S.Thunder), Full = 0.5f + 0.5f * FMath::Cos(S.MoonPhase * UE_PI / 4.0f), Clear = 1.0f - 0.93f * FMath::Max(S.Rain * 0.85f, S.Thunder);
	Dome->SetWorldLocation(S.Eye); const bool bUltra = UltraClasses && MCUltra_On();

	// sun, moon, the violet light of the End
	const bool bSun = bOver && Up > -0.02f, bMoon = bOver && !bSun, bEnd = S.Dimension == 2; const float SunLux = 10.0f;
	const FVector EndSun = FVector(0.45, -0.55, 0.70).GetSafeNormal();
	Sun->SetVisibility(bOver || bEnd); Moon->SetVisibility(bOver); Sun->SetWorldRotation((-(bEnd ? EndSun : ToSun)).Rotation()); Moon->SetWorldRotation((-ToMoon).Rotation());
	Sun->SetIntensity(bEnd ? 0.8f : SunLux * (Up > -0.02f ? Clear : 1.0f)); Sun->SetLightColor(bEnd ? FLinearColor(0.80f, 0.66f, 1.0f) : FLinearColor(1.0f, 0.965f, 0.91f), false); // below the horizon the full sun still colours the air; the ground gets nothing of it
	Moon->SetIntensity((0.36f + 1.00f * Full) * Clear * FMath::SmoothStep(0.0f, 0.12f, -Up)); Moon->SetLightColor(FLinearColor(0.78f, 0.86f, 1.0f), false); Air->SetSkyLuminanceFactor(FMath::Lerp(FLinearColor(0.55f, 0.42f, 0.30f), FMath::Lerp(FLinearColor::White, FLinearColor(1.55f, 0.88f, 0.58f), FMath::Exp(-FMath::Square(Up / 0.16f))), Day) * S.SkyTint);
	const float Far = CVarShadowBlocks.GetValueOnGameThread() * 100.0f; for (UDirectionalLightComponent* L : { Sun.Get(), Moon.Get() }) { L->SetCastShadows((!bUltra || (CVarUGlass.GetValueOnGameThread() && MCUltra_GlassNear() && !UltraWater())) && /* the rays draw ice and glass with their own light; without shadow maps the engine lit them brightly in caves */ (L == Sun ? bSun || bEnd : bMoon)); L->SetDynamicShadowDistanceMovableLight(Far); if (L->ContactShadowLength != CVarContact.GetValueOnGameThread()) { L->ContactShadowLength = CVarContact.GetValueOnGameThread(); L->MarkRenderStateDirty(); } L->SetDynamicShadowCascades(CVarCascades.GetValueOnGameThread()); }
	if (Sun->ForwardShadingPriority != (bMoon ? 0 : 1) || Moon->ForwardShadingPriority != (bMoon ? 1 : 0)) { Sun->SetForwardShadingPriority(bMoon ? 0 : 1); Moon->SetForwardShadingPriority(bMoon ? 1 : 0); } // else Unreal writes a warning over the picture
	LightDir = -(bEnd ? EndSun : bSun ? ToSun : ToMoon);

	// clouds
	const int32 Clouds = bOver ? CVarClouds.GetValueOnGameThread() : 0; static bool bLooked = false; if (Clouds == 3 && !Clouds3->Material && !bLooked) bLooked = true, Clouds3->SetMaterial(LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/EngineSky/VolumetricClouds/m_SimpleVolumetricCloud_Inst.m_SimpleVolumetricCloud_Inst")));
	Clouds3->SetVisibility(Clouds == 3);
	{ // the engine draws these clouds with a sixteenth of the pixels and puts them together over many pictures: at half the resolution one saw them move in steps. Half of the pixels a side, all in every picture, and none for the light of the sky, which had them drawn once more
		static int32 Was = -1; if (Was != (Clouds == 3)) { Was = Clouds == 3; if (auto* V = IConsoleManager::Get().FindConsoleVariable(TEXT("r.VolumetricRenderTarget.Mode"))) V->Set(Was ? 1 : 0, ECVF_SetByCode); if (Was) Clouds3->SetVisibleInRealTimeSkyCaptures(false); }
		if (Clouds == 3 && Clouds3->Material && !Cast<UMaterialInstanceDynamic>(Clouds3->Material.Get())) { UMaterialInstanceDynamic* M = UMaterialInstanceDynamic::Create(Clouds3->Material.Get(), this); TArray<FMaterialParameterInfo> In; TArray<FGuid> Id; M->GetAllScalarParameterInfo(In, Id); for (const auto& P : In) { float V = 0; M->GetScalarParameterValue(P, V); UE_LOG(LogTemp, Log, TEXT("CLOUDS: %s = %g"), *P.Name.ToString(), V); } Clouds3->SetMaterial(M); }
		if (Clouds == 3) if (auto* M = Cast<UMaterialInstanceDynamic>(Clouds3->Material.Get())) { M->SetScalarParameterValue(TEXT("Cloud_GlobalCoverage"), 0.13f + 0.22f * S.Rain); M->SetScalarParameterValue(TEXT("StormClouds"), FMath::Clamp(S.Rain * 0.5f + S.Thunder * 0.5f, 0.0f, 1.0f)); } // more of them than the engine's own setting, and a closed cover when it rains
	}
	if (Clouds == 3) { Clouds3->SetViewSampleCountScale(CVarCloudSamples.GetValueOnGameThread()); Clouds3->SetShadowViewSampleCountScale(CVarCloudSamples.GetValueOnGameThread()); }

	// air and fog
	Air->SetAerialPespectiveViewDistanceScale(FMath::Clamp(9.0f * 512.0f / FMath::Max(64.0f, S.DrawDistance), 2.0f, 12.0f) * (1.0f - 0.95f * Cave)); // far hills in blue haze: a world of 500 blocks looks as deep as a real one of some kilometres
	const bool bShut = S.bBlind || S.Medium >= 2; Air->SetVisibility(bOver && !bShut); Dome->SetVisibility(!bShut); SkyLight->SetVisibility(!bShut); LastDimension = S.Dimension; // blind, or the eye in lava or powder snow: no sky, as in Java; the fog does not cover it
	// Under the ground there is no haze of the day: it got thicker with every block down and laid grey over the caves. In houses and on mountains it stays
	{ const float Want = bOver ? (1.0f - FMath::Square(S.EyeSky)) * FMath::SmoothStep(-6200.0f, -3800.0f, -(float)S.Eye.Z) : 0.0f; Cave = FMath::Lerp(Want, Cave, FMath::Exp(-Dt * 1.5f)); }
	const float Thick = CVarFog.GetValueOnGameThread() * (1.0f - 0.93f * Cave), FarFog = 512.0f / FMath::Max(64.0f, S.DrawDistance); const float Low = bOver ? 1.0f - FMath::SmoothStep(0.05f, 0.45f, FMath::Abs(Up)) : 0.0f; // mist in the morning and in the evening
	Fog->SetWorldLocation(FVector(S.Eye.X, S.Eye.Y, bOver ? 6200.0 : S.Dimension == 1 ? 3200.0 : 5000.0)); Fog->SetVolumetricFog(CVarVolumetric.GetValueOnGameThread() != 0 && !bUltra);
	const FLinearColor DayFog(0.36f, 0.52f, 0.80f), DuskFog(0.60f, 0.24f, 0.10f), NightFog(0.0042f, 0.0065f, 0.012f), RainFog(0.24f, 0.27f, 0.31f); const float Dusk = FMath::Exp(-FMath::Square(Up / 0.16f));
	FLinearColor Haze = FMath::Lerp(NightFog, DayFog * 0.9f, Day); Haze = FMath::Lerp(Haze, DuskFog * 0.42f, Dusk * 0.6f); Haze = FMath::Lerp(Haze, RainFog * FMath::Lerp(0.02f, 1.2f, Day), S.Rain) * (1.0f - 0.45f * S.Thunder); if (bOver) Haze *= S.Haze;
	if (bOver) { Fog->SetFogDensity(Thick * S.Dense * (0.008f + 0.007f * Low + 0.030f * S.Rain) * FMath::Sqrt(FarFog)); Fog->SetFogHeightFalloff(0.035f); Fog->SetFogMaxOpacity(1.0f); Fog->SetStartDistance(600.0f); }
	else if (S.Dimension == 1) { Haze = S.Haze; Fog->SetFogDensity(Thick * (bUltra ? 0.10f : 0.16f) * S.Dense); Fog->SetFogHeightFalloff(0.004f); Fog->SetFogMaxOpacity(1.0f); Fog->SetStartDistance(300.0f); }
	else { Haze = FLinearColor(0.020f, 0.009f, 0.036f) * S.Haze; Fog->SetFogDensity(Thick * 0.02f * S.Dense); Fog->SetFogHeightFalloff(0.05f); Fog->SetFogMaxOpacity(0.30f); Fog->SetStartDistance(1000.0f); }
	Fog->SetFogInscatteringColor(Haze); Fog->SetDirectionalInscatteringColor(bOver ? FMath::Lerp(FLinearColor(0.9f, 0.75f, 0.55f), FLinearColor(1.0f, 0.42f, 0.14f), Dusk) * 0.10f * Day * Clear : FLinearColor::Black); Fog->SetDirectionalInscatteringExponent(6.0f);
	Fog->SetVolumetricFogScatteringDistribution(0.4f); Fog->SetVolumetricFogDistance(12000.0f); Fog->SetVolumetricFogExtinctionScale(bOver ? 1.0f : 0.6f); Fog->SetVolumetricFogEmissive(S.Dimension == 1 ? S.Haze * 0.023f : S.Dimension == 2 ? FLinearColor(0.0006f, 0.0002f, 0.0012f) * S.Haze : FLinearColor::Black);
	Fog->SetSkyAtmosphereAmbientContributionColorScale(FMath::Lerp(FLinearColor::White, FLinearColor(1.02f, 0.70f, 0.40f), bUltra && bOver ? FMath::Clamp(GSandNow * 1.2f, 0.0f, 1.0f) : 0.0f)); if (bUltra && bOver && GSandNow > 0.0f) Fog->SetFogInscatteringColor(Haze * FMath::Lerp(FLinearColor::White, FLinearColor(1.02f, 0.70f, 0.40f), FMath::Clamp(GSandNow * 1.2f, 0.0f, 1.0f))); // a sandstorm colours the haze before the sky too
	if (bUltra && S.Medium == 1 && !S.bBlind && UltraWater()) { Fog->SetFogDensity(0.0f); Fog->SetSecondFogDensity(0.0f); } // the rays know how far the light goes in water
	else if (S.Medium != 0 || S.bBlind) // Java's own fog: even everywhere, its colour as Java shows it, nothing left at its end
	{
		const float Open = FMath::Pow(2.0f, -Exposure); Fog->SetWorldLocation(S.Eye); Fog->SetVolumetricFog(false); Fog->SetFogHeightFalloff(0.001f); Fog->SetFogMaxOpacity(1.0f); Fog->SetSkyAtmosphereAmbientContributionColorScale(FLinearColor::Black); Fog->SetStartDistance(0.0f); Fog->SetFogDensity((S.Medium == 2 ? 150.0f : 38.0f) / FMath::Max(1.0f, S.FogEnd)); /* lava shines through a thinner one */ Fog->SetDirectionalInscatteringColor(FLinearColor::Black);
		Fog->SetFogInscatteringColor(FLinearColor(FMath::Pow(S.FogColor.R, 2.2f), FMath::Pow(S.FogColor.G, 2.2f), FMath::Pow(S.FogColor.B, 2.2f)) * Open * (S.Medium == 1 ? 0.35f : 1.0f) + (S.Medium == 1 && !S.bBlind ? FLinearColor(0.010f, 0.075f, 0.110f) * (Open * (0.15f + 0.85f * S.EyeSky * Day)) : FLinearColor::Black)); // water: Java's deep blue alone is too loud next to real light
	}
	SkyLight->SetIntensity(bOver ? 1.0f : S.Dimension == 1 ? 0.9f : 1.5f); SkyLight->SetVolumetricScatteringIntensity(bOver ? 0.35f : 0.6f);

	// the lens and the northern lights of ULTRA
	{
		const float Wet = bUltra && CVarULens.GetValueOnGameThread() && bOver && S.bRainHere && S.Medium == 0 && S.EyeSky > 0.99f ? S.Rain * (0.55f + 0.45f * S.Thunder) : 0.0f; Drops = FMath::Lerp(Wet, Drops, FMath::Exp(-Dt * (Wet > Drops ? 0.7f : S.bSnowFalls && !S.bRainHere ? 2.5f : 0.25f))); /* where it snows no drops stay */ if (Drops < 0.004f) Drops = 0.0f;
		const bool bIn = S.Medium == 1; if (bIn || !bUltra || !CVarULens.GetValueOnGameThread()) { Drops = bIn ? 0.0f : Drops; Film = 0.0f; } else { if (bWasIn) Film = 1.0f; Film = FMath::Max(0.0f, Film - Dt / 2.6f); if (Film > 0.0f) Drops = FMath::Max(Drops, 0.55f * Film); } bWasIn = bIn;
		const float Sky = bUltra && bOver ? S.Cold * FMath::Square(1.0f - Day) * (1.0f - S.Rain) * CVarUNorth.GetValueOnGameThread() : 0.0f; North = FMath::Lerp(Sky, North, FMath::Exp(-Dt * 0.25f)); if (North < 0.002f) North = 0.0f;
		const float Frost = bUltra && CVarULens.GetValueOnGameThread() ? MCUltra_Fx().Frozen : 0.0f; const bool bEnter = bUltra && MCUltra_Fx().Enter[0].X > 0.5f, bLens = bUltra && (Drops > 0.0f || Film > 0.0f || Frost > 0.0f || bEnter); FWeightedBlendables& B = Post->Settings.WeightedBlendables; if (bLens && !Lens) Lens = Material(EMCLitMaterial::Num); if (bLens && Lens) { if (!B.Array.Num()) B.Array.Add(FWeightedBlendable(1.0f, Lens)); } else if (B.Array.Num()) B.Array.Reset(); GEnterShown = bEnter && Lens ? GEnterShown + 1 : 0; // only while there is something on it: a dry lens costs nothing
	}

	// how far the eye opens: by the light the place has, slowly
	const float Outside = bOver ? (1.0f + 0.35f * Dusk) * FMath::Lerp(0.045f, 1.0f, FMath::Pow(Day, 1.5f)) * (1.0f - 0.55f * Storm) : S.Dimension == 1 ? 0.30f : 0.22f, Seen = FMath::Max3(Outside * FMath::Square(S.EyeSky), FMath::Max(S.EyeBlock * 0.30f, S.NightVision * 0.45f), bUltra ? FMath::Lerp(0.14f, 0.25f, Cave * FMath::Clamp(CVarUCave.GetValueOnGameThread(), 0.0f, 1.0f)) : 0.14f); // the last number: how dark a cave may stay
	const float Night = bOver ? (1.0f - Day) * FMath::Square(S.EyeSky) * (1.0f - S.NightVision) : 0.0f, Want = -0.50f - 0.62f * FMath::Log2(Seen) - CVarNight.GetValueOnGameThread() * Night; Exposure = FMath::Lerp(Want, Exposure, FMath::Exp(-Dt * 1.6f));
	FPostProcessSettings& P = Post->Settings; P.AutoExposureBias = Exposure + CVarExposure.GetValueOnGameThread() + (S.Brightness - 0.5f) * 1.7f + Mood + FMath::Log2(FMath::Max(0.12f, 1.0f - 1.9f * S.Dark)); P.VignetteIntensity = S.bVignette ? 0.18f : 0.0f; const bool bLumen = CVarGI.GetValueOnGameThread() > 0.0f; const bool bVoxels = !bUltra && CVarVoxels.GetValueOnGameThread() != 0 && MCLitVoxel_Has(); P.AmbientOcclusionIntensity = bVoxels || bUltra ? 0.0f : 0.7f; // the trace darkens corners by itself
	{ static IConsoleVariable* Allow = IConsoleManager::Get().FindConsoleVariable(TEXT("r.Lumen.DiffuseIndirect.Allow")); const int32 Is = bLumen && !bVoxels && !bUltra ? 1 : 0; if (Allow && Allow->GetInt() != Is) Allow->Set(Is, ECVF_SetByCode); } // at 0 the engine gives its tables back: 450 MB on the card, made in the first pictures of the title screen and kept until 2026-12-28
	 P.DynamicGlobalIlluminationMethod = bLumen && !bVoxels && !bUltra ? EDynamicGlobalIlluminationMethod::Lumen : EDynamicGlobalIlluminationMethod::None; P.ReflectionMethod = bUltra ? EReflectionMethod::None : bLumen ? EReflectionMethod::Lumen : EReflectionMethod::ScreenSpace; Picture(P, bUltra);

	const float Lift = FMath::Pow(2.6f, 2.0f * S.Brightness - 1.0f); // the option Brightness: Java lifts the dark parts most
	const FVector4f AroundV = (S.Dimension == 1 ? FVector4f(0.125f, 0.125f, 0.125f, 1.0f) : bEnd ? FVector4f(0.030f, 0.022f, 0.042f, 1.0f) : FVector4f(0.0170f, 0.0200f, 0.0270f, 1.0f)) * FVector4f(S.Ambient.R * Lift, S.Ambient.G * Lift, S.Ambient.B * Lift, 1.0f) + FVector4f(0.34f, 0.36f, 0.40f, 0.0f) * S.NightVision + FVector4f(0.25f, 0.28f, 0.36f, 0.0f) * S.Flash; // a little light everywhere
	FVector4f SkyUp, SkySide; FMCLitVoxelFrame Vf;
	{
		FMCLitVoxelFrame V; V.bOn = bVoxels; V.ToSun = -LightDir; V.SkyGate = bOver || bEnd ? 1.0f : 0.0f; V.Glow = 2.2f; const FLinearColor Noon(1.0f, 0.95f, 0.88f), Low2(1.0f, 0.50f, 0.20f); // the sun as the air lets it through, about
		V.SunColor = bEnd ? FLinearColor(0.80f, 0.66f, 1.0f) * Sun->Intensity : bSun ? FMath::Lerp(Low2 * 0.45f, Noon, FMath::SmoothStep(0.02f, 0.45f, Up)) * Sun->Intensity : bMoon ? FLinearColor(0.78f, 0.86f, 1.0f) * Moon->Intensity : FLinearColor::Black;
		V.Zenith = bOver ? FMath::Lerp(FLinearColor(0.004f, 0.006f, 0.012f), FMath::Lerp(FLinearColor(0.52f, 0.72f, 1.08f), FLinearColor(0.42f, 0.40f, 0.56f), Dusk), Day) : bEnd ? FLinearColor(0.05f, 0.03f, 0.09f) * S.Haze : S.Haze * 0.22f; V.Horizon = bOver ? FMath::Lerp(V.Zenith * 1.6f, FLinearColor(1.25f, 0.55f, 0.24f), Dusk * Day * 0.8f) : bEnd ? V.Zenith : S.Haze * 1.07f; if (bOver) { V.Zenith *= S.SkyTint; V.Horizon *= S.SkyTint * S.Haze; const FLinearColor Grey(0.35f, 0.38f, 0.42f); V.Zenith = FMath::Lerp(V.Zenith, Grey * Day, S.Rain); V.Horizon = FMath::Lerp(V.Horizon, Grey * Day, S.Rain); }
		SkyUp = FVector4f(V.Zenith.R, V.Zenith.G, V.Zenith.B, 0); SkySide = FVector4f(V.Horizon.R, V.Horizon.G, V.Horizon.B, 0); MCLitVoxel_Frame(V); Vf = V; Around = FLinearColor(AroundV.X, AroundV.Y, AroundV.Z); Air_ = V.SkyGate > 0 ? FLinearColor((V.Zenith + V.Horizon) * 0.45f) : FLinearColor::Black; if (V.SkyGate <= 0) Around += (V.Zenith + V.Horizon) * 0.3f; SunNow = V.SunColor * (0.45f / PI);
	}
	const FVector4f W0(S.Rain, (bOver || bEnd ? 1.0f : 0.0f) + (bVoxels ? 2.0f : 0.0f), Far, CVarRelief.GetValueOnGameThread()), W1 = AroundV, W2(4.5f * FMath::Pow(Seen, 0.6f), 0.0f, CVarSway.GetValueOnGameThread() * (1.0f + 1.6f * Storm), CVarParallax.GetValueOnGameThread()), W3((FVector3f)-LightDir, bOver && bSun ? Clear * FMath::SmoothStep(0.0f, 0.2f, Up) : 0.0f);
	const FVector4f S0((FVector3f)ToSun, Day), S1((FVector3f)ToMoon, (float)S.MoonPhase), S2(FMath::Max(0.12f, FMath::Min(1.0f, S.Rain * 0.95f + S.Thunder * 0.2f)), Storm, S.Flash, (float)S.Dimension), S3((1.0f - Day) * 0.30f, FMath::Lerp(0.55f, 0.25f, Day), S.CloudHeight, 1.0f);
	const FVector4f W4(S.EdgeStart * 100.0f, S.EdgeEnd * 100.0f, S.Filter, bUltra && UltraWater() ? (S.Medium == 1 ? 2.0f : 1.0f) : 0.0f), S4((float)Clouds, (float)CVarCloudSteps.GetValueOnGameThread(), S.CloudThick, S.CloudFar);
	const FVector4f A2(S.Haze.R, S.Haze.G, S.Haze.B, North), U3(Drops, Film, bUltra && CVarULens.GetValueOnGameThread() ? MCUltra_Fx().Frozen : 0.0f, bUltra ? FLinearColor(Vf.SunColor).GetLuminance() * FMath::Max(0.0f, (float)-LightDir.Z) : 0.0f), W3v = CVarCaustics.GetValueOnGameThread() ? W3 : FVector4f(W3.X, W3.Y, W3.Z, 0.0f); if (!bUltra) { MCUltra_Frame(FMCUltraFrame()); for (FVector4f& M : GMore) M = FVector4f(0, 0, 0, 0); SendValues({ W0, W1, W2, W3v, W4, S0, S1, S2, S3, S4, SkyUp, SkySide, A2, FVector4f(0, 0, 0, 0), FVector4f(0, 0, 0, 0), W1, U3, FVector4f(0, 0, 0, 0), FVector4f(0, 0, 0, 0), FVector4f(0, 0, 0, 0), FVector4f(0, 0, S.bOres ? 1.0f : 0.0f, 0), FVector4f(0, 0, 0, 0), FVector4f(0, 0, 0, 0), FVector4f(0, 0, 0, 0), FVector4f(0, 0, 0, 0) }); return; }

	// ULTRA: the light of sky, haze and biome is that of FABULOUS; the ground gets wet and dries again on its own clock
	const float Step = FMath::Min(Dt, 1.0f); if (bOver && S.Rain > 0.2f) GUltraWet = FMath::Min(1.0f, GUltraWet + Step * S.Rain / FMath::Max(1.0f, CVarUSoak.GetValueOnGameThread())); else GUltraWet = FMath::Max(0.0f, GUltraWet - Step / FMath::Max(1.0f, CVarUDry.GetValueOnGameThread())); if (!bOver) GUltraWet = 0.0f; static float Deep = 0.0f; Deep = !bOver ? 0.0f : S.Rain > 0.2f ? FMath::Min(1.0f, Deep + Step * S.Rain * (1.0f + Storm) / 240.0f) : FMath::Max(0.0f, Deep - Step / 400.0f); // puddles grow as long as it rains
	static const auto* Lamps = IConsoleManager::Get().FindConsoleVariable(TEXT("mc.ultra.lamps")), *LavaOn = IConsoleManager::Get().FindConsoleVariable(TEXT("mc.ultra.lava")); FMCUltraFrame F; F.bOn = true; F.bJump = Leapt > 1; { static float Open = 1.0f; Open = FMath::Lerp(FMath::SmoothStep(0.35f, 0.8f, S.EyeSky), Open, FMath::Exp(-Dt * 3.0f)); F.EyeOpen = Open; } F.ToSun = -LightDir; F.SkyGate = bOver || bEnd ? 1.0f : 0.0f; F.Glow = W2.X; F.Storm = Storm; F.Rain = bOver ? S.Rain : 0.0f; F.Day = Day; F.Dimension = S.Dimension; F.Medium = S.Medium; F.Around = FLinearColor(AroundV.X, AroundV.Y, AroundV.Z);
	const FLinearColor Bolt = FLinearColor(0.6f, 0.7f, 1.0f) * S.Flash; F.SunColor = Vf.SunColor; F.Zenith = Vf.Zenith + Bolt; F.Horizon = Vf.Horizon + Bolt; if (bEnd) { F.SunColor *= 0.72f; F.Zenith = F.Zenith * FLinearColor(2.6f, 1.7f, 3.0f); F.Horizon = F.Horizon * FLinearColor(2.6f, 1.7f, 3.0f); } else if (bMoon) { static const float Moons[8] = { 1.0f, 0.75f, 0.5f, 0.25f, 0.0f, 0.25f, 0.5f, 0.75f }; /* Java's brightness of the moon, by phase */ F.SunColor *= S.bMoonNights ? 0.22f + 1.05f * Moons[S.MoonPhase & 7] : 0.84f; } else if (S.Dimension == 1) F.Around *= 1.3f; /* as bright as FABULOUS, measured */ static float InDark = 0.0f; InDark = FMath::Lerp(bOver && S.Medium == 0 && !S.bSpectator ? 1.0f - FMath::SmoothStep(0.08f, 0.45f, S.EyeSky) : 0.0f, InDark, FMath::Exp(-Dt * 1.2f)); F.Mist = S.Dense * (1.0f + 38.0f * InDark * InDark); /* from the dark one sees the beams that fall in. A tree or the edge of the water is no dark: there the light lay like milk over everything */ F.Sky[0] = S0; F.Sky[1] = S1; F.Sky[2] = S2; F.Sky[3] = S3; F.Sky[4] = S4; F.Sky[5] = A2;
	// the sky of ULTRA: a bow after the rain, the Milky Way, falling stars, the ring round the moon; in Nether and End a richer one. Bolts light the clouds round them
	const float SkyOn = FMath::Clamp(CVarUNorth.GetValueOnGameThread(), 0.0f, 1.0f); { const float WantBow = bOver && Up > 0.03f && S.Rain < 0.75f ? FMath::SmoothStep(0.12f, 0.5f, GUltraWet) * (1.0f - S.Rain) * (1.0f - FMath::SmoothStep(0.45f, 0.72f, Up)) : 0.0f; Bow = FMath::Lerp(WantBow, Bow, FMath::Exp(-Dt * 0.3f)); }
	const FMCUltraFx& Fx = MCUltra_Fx(); const FVector4f S5(Bow * SkyOn, bOver ? SkyOn : 0.0f, bOver ? SkyOn * (1.0f - S.Rain) : 0.0f, SkyOn * (bOver ? S.Cold * (1.0f - S.Rain) : 1.0f)), S6((FVector3f)Fx.ToBolt, bOver ? Fx.Bolt : 0.0f); F.Sky[6] = S5; F.Sky[7] = S6; F.Fx = Fx; F.Far = S.DrawDistance; F.Now = FPlatformTime::Seconds(); F.Ores = S.bOres ? 1.0f : 0.0f; F.Hang = S.bHang ? FMath::Max(0.0f, CVarUWind.GetValueOnGameThread()) : 0.0f; F.Cold = bOver ? S.Cold : 0.0f;
	{ static float Sand = 0.0f; const float Want3 = bOver && S.Medium == 0 ? FMath::Min(Fx.Air[0].Z, 1.0f) : 0.0f; Sand = FMath::Lerp(Want3, Sand, FMath::Exp(-Dt / (Want3 > Sand ? 7.0f : 4.0f))); if (Sand < 0.003f) Sand = 0.0f; F.Sand = GSandNow = Sand; F.Hot = S.Dimension == 1 ? 0.5f : bOver && S.bDry ? Day * (1.0f - S.Rain) * 0.9f : 0.0f; } // rain brings none to a desert, but the wind of it lifts the sand F.CaveDark = bOver ? FMath::Clamp(CVarUCave.GetValueOnGameThread(), 0.0f, 1.0f) * (1.0f - S.NightVision) : 0.0f;
	// behind rain clouds the sun is a wide pale patch: weak soft shadows, more light from everywhere
	if (bOver) { F.SunSoft = 16.0f * FMath::SmoothStep(0.1f, 0.8f, S.Rain); F.SunColor *= 1.0f - 0.55f * S.Rain; if (F.Sand > 0.0f) { const FLinearColor Dust = FLinearColor(Fx.Air[5].X, Fx.Air[5].Y, Fx.Air[5].Z) * (0.56f * Day + 0.01f); F.SunColor *= 1.0f - 0.6f * F.Sand; F.Zenith = FMath::Lerp(F.Zenith, Dust, 0.55f * F.Sand); F.Horizon = FMath::Lerp(F.Horizon, Dust * 1.15f, 0.75f * F.Sand); } F.Zenith *= 1.0f + 0.30f * S.Rain * Day; F.Horizon *= 1.0f + 0.30f * S.Rain * Day; }
	// mist: at sunrise and sunset, a little at night, after rain; not below the ground
	{ const float Want2 = bOver ? (1.0f - Cave) * FMath::Clamp(FMath::Exp(-FMath::Square((Up - 0.06f) / 0.20f)) + 0.35f * (1.0f - Day) + 0.7f * FMath::SmoothStep(0.2f, 0.8f, GUltraWet) * (1.0f - 0.6f * S.Rain) * Day, 0.0f, 1.2f) * FMath::Clamp(S.Dense, 0.7f, 2.0f) : 0.0f; Damp = FMath::Lerp(Want2, Damp, FMath::Exp(-Dt * 0.35f)); F.Fog = Damp; }
	// snow lies down in a minute and a half of snowfall and melts in five
	{ const float Dy = FMath::Min(Dt, 1.0f); if (bOver && S.Rain > 0.2f) GUltraSnow = FMath::Min(1.0f, GUltraSnow + Dy * S.Rain / 90.0f); else GUltraSnow = FMath::Max(0.0f, GUltraSnow - Dy / 300.0f); if (!bOver) GUltraSnow = 0.0f; }
	{
		for (FVector4f& M : GMore) M = FVector4f(0, 0, 0, 0); const FVector EyeB = S.Eye / 100.0, Mod(FMath::Fmod(S.Eye.X, 409600.0) / 100.0, FMath::Fmod(S.Eye.Y, 409600.0) / 100.0, FMath::Fmod(S.Eye.Z, 409600.0) / 100.0); for (int32 i = 0; i < FMath::Min(16, Fx.Push.Num()); ++i) { const FVector P2 = FVector(Fx.Push[i].X, Fx.Push[i].Y, Fx.Push[i].Z) - EyeB + Mod; GMore[i] = FVector4f((FVector3f)P2, (float)Fx.Push[i].W); }
		for (int32 i = 0; i < FMath::Min(8, Fx.Burns.Num()); ++i) { const FVector P2 = Fx.Burns[i].At - EyeB + Mod; GMore[16 + i] = FVector4f((FVector3f)P2, FMath::FloorToFloat(FMath::Clamp(Fx.Burns[i].Strength, 0.0f, 1.0f) * 255.0f) + FMath::Clamp(Fx.Burns[i].Radius / 32.0f, 0.0f, 0.98f)); }
		for (int32 i = 0; i < 3; ++i) GMore[24 + i] = S.PileTiles[i]; for (int32 i = 0, n = 0; i < S.Steps.Num() && n < 12; ++i) { const double Age = FPlatformTime::Seconds() - S.Steps[i].Born; if (Age < 0.0 || Age > 2.4) continue; const FVector P2 = S.Steps[i].At - EyeB + Mod; GMore[32 + n++] = FVector4f((FVector3f)P2, (float)Age + 4.0f * FMath::RoundToFloat(FMath::Clamp(S.Steps[i].Much, 0.07f, 1.0f) * 15.0f)); }
	}
	const FVector4f U4(CVarUSnow.GetValueOnGameThread() ? GUltraSnow : 0.0f, CVarUSnow.GetValueOnGameThread() ? 1.0f : 0.0f, (float)FMath::Min(8, Fx.Burns.Num()), FMath::Clamp(CVarUFine.GetValueOnGameThread(), 0.0f, 1.5f)); static float Laid = 0.0f; { const float To = !bOver || !S.bSkinWeather ? 0.0f : S.bSnowFalls ? S.Rain : S.bDry ? -1.0f : 0.0f; Laid = FMath::Lerp(To, Laid, FMath::Exp(-Dt / (FMath::Abs(To) > FMath::Abs(Laid) ? 12.0f : 25.0f))); } const FVector4f U5(S.bSkinDetail ? 1.0f : 0.0f, S.bSkinWeather ? 1.0f : 0.0f, (S.bOres ? 1.0f : 0.0f) + (bUltra ? 2.0f : 0.0f) /* 2: hairs on wool */, Laid); SkyUp.W = S.bRainHere && S.bSkinWeather ? FMath::Clamp(S.Rain * 1.3f, 0.0f, 1.0f) * FMath::Clamp(CVarUWet.GetValueOnGameThread(), 0.0f, 1.0f) : 0.0f;
	{ // a spyglass focuses; motion blur
		P.bOverride_DepthOfFieldFocalDistance = P.bOverride_DepthOfFieldFstop = P.bOverride_DepthOfFieldSensorWidth = false; if (CVarUFocus.GetValueOnGameThread() && S.Focus > 0.0f) { Focused = Focused <= 0.0f ? S.Focus : FMath::Exp(FMath::Lerp(FMath::Loge(S.Focus), FMath::Loge(Focused), FMath::Exp(-Dt * 6.0f))); P.bOverride_DepthOfFieldFocalDistance = P.bOverride_DepthOfFieldFstop = P.bOverride_DepthOfFieldSensorWidth = true; P.DepthOfFieldFocalDistance = Focused * 100.0f; P.DepthOfFieldFstop = 0.9f; P.DepthOfFieldSensorWidth = 60.0f; } else Focused = 0.0f;
		const float Blur = FMath::Clamp(CVarUBlur.GetValueOnGameThread(), 0.0f, 1.0f); P.MotionBlurAmount = 0.0f; F.Blur = Blur; /* our own (MCUltraBlur.usf): the engine cannot leave out mobs and players */
	}
	F.U0 = FVector4f(GUltraWet * FMath::Clamp(CVarUWet.GetValueOnGameThread(), 0.0f, 1.0f), F.Rain, CVarURelief.GetValueOnGameThread(), FMath::Clamp(CVarUSharp.GetValueOnGameThread(), 0.0f, 1.0f)); F.U1 = FVector4f(FMath::Max(0.0f, CVarUWind.GetValueOnGameThread()) * (bOver ? 1.0f : 0.35f), bOver ? Storm : 0.0f, Lamps && Lamps->GetFloat() > 0.0f ? 1.0f + FMath::Clamp(CVarUFill.GetValueOnGameThread(), 0.0f, 1.0f) : 0.0f, FMath::Clamp(CVarUPuddles.GetValueOnGameThread(), 0.0f, 1.0f)); F.Close = FVector4f(F.U0.Z, W0.W, U4.W, 0.0f); MCUltra_Frame(F);
	SendValues({ W0, W1, FVector4f(W2.X, LavaOn && LavaOn->GetInt() ? 1.0f : 0.0f, W2.Z, W2.W), W3v, W4, S0, S1, S2, S3, S4, SkyUp, SkySide, A2, F.U0, F.U1, FVector4f(0, 0, 0, -F.U1.Z), U3, U4, S5, S6, U5, FVector4f(S.bHang ? FMath::Max(0.0f, CVarUWind.GetValueOnGameThread()) : 0.0f, bOver ? Storm : 0.0f, MCUltra_Range(), 0) /* swinging lanterns; how far the rays go, blocks */, FVector4f(S.bPiles && bOver ? 1.0f : 0.0f, bOver ? FMath::Clamp(CVarUWet.GetValueOnGameThread(), 0.0f, 1.0f) : 0.0f, Deep, 0) /* drifts and leaves; wet rock; how deep the puddles are */, bUltra ? MCUltra_Fx().Enter[0] : FVector4f(0, 0, 0, 0), MCUltra_Fx().Enter[1] /* the arrival in a world */ });
}
