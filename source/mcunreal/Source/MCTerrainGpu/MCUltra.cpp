// MCUltra.cpp: the passes of ULTRA (MCUltra.h). After the base pass all light on the picture is worked out with rays and written into it; the engine's own lights then pass over those pixels.
#include "MCUltra.h"
#include "MCMat.h"
#include "MCUltraScene.h"
#include "MCModelGpu.h"

#include "DataDrivenShaderPlatformInfo.h"
#include "Engine/Texture2D.h"
#include "FXRenderingUtils.h"
#include "GlobalShader.h"
#include "HAL/IConsoleManager.h"
#include "PixelShaderUtils.h"
#include "PostProcess/PostProcessMaterialInputs.h"
#include "RenderGraphUtils.h"
#include "RenderTargetPool.h"
#include "SceneRenderTargetParameters.h"
#include "SceneTexturesConfig.h"
#include "SceneView.h"
#include "SceneViewExtension.h"
#include "ShaderCompilerCore.h"
#include "SystemTextures.h"
#include "TemporalUpscaler.h"
#include "TextureResource.h"

DEFINE_LOG_CATEGORY_STATIC(LogMCUltraLight, Log, All);
DECLARE_GPU_STAT(MCUltraScene); DECLARE_GPU_STAT(MCUltraSun); DECLARE_GPU_STAT(MCUltraLight); DECLARE_GPU_STAT(MCUltraMirror); DECLARE_GPU_STAT(MCUltraAir); DECLARE_GPU_STAT(MCUltraFinal); DECLARE_GPU_STAT(MCUltraMotes); DECLARE_GPU_STAT(MCUltraWeather); DECLARE_GPU_STAT(MCUltraFall); DECLARE_GPU_STAT(MCUltraMelt);
#define MCV static TAutoConsoleVariable
MCV<int32> CVarOn(TEXT("mc.ultra"), 0, TEXT("1: ULTRA FABULOUS, ray traced light. Needs the realistic look (AMCLitLook) and a card with ray tracing"));
MCV<int32> CVarSun(TEXT("mc.ultra.sun"), 1, TEXT("1: shadows of sun and moon by rays; 0: only Java's sky light says where the sun is"), ECVF_RenderThreadSafe);
MCV<float> CVarSunSize(TEXT("mc.ultra.sunsize"), 0.45f, TEXT("size of the sun for its shadows, degrees: 0 = hard edges"), ECVF_RenderThreadSafe);
MCV<float> CVarGi(TEXT("mc.ultra.gi"), 1.35f, TEXT("strength of light that comes by way of other blocks, with the darkness of corners; 0 = none, only the open sky"), ECVF_RenderThreadSafe);
MCV<int32> CVarBounces(TEXT("mc.ultra.bounces"), 2, TEXT("how often a ray goes on from block to block (1..8)"), ECVF_RenderThreadSafe);
MCV<int32> CVarPath(TEXT("mc.ultra.path"), 0, TEXT("path tracing: 0 no (Java's light fills in after the last bounce), 1 in play, 2 for a still picture: adds up as long as the camera stands still"), ECVF_RenderThreadSafe);
MCV<float> CVarLamps(TEXT("mc.ultra.lamps"), 1.0f, TEXT("strength of lamps, torches and lava followed by rays; 0 = Java's own block light"));
MCV<int32> CVarReflections(TEXT("mc.ultra.reflections"), 2, TEXT("ray traced mirrors: 0 none, 1 water, 2 also metal, polished and wet blocks"), ECVF_RenderThreadSafe);
MCV<int32> CVarGlass(TEXT("mc.ultra.glass"), 1, TEXT("1: stained glass colours the light that falls through it"), ECVF_RenderThreadSafe);
MCV<int32> CVarWater(TEXT("mc.ultra.water"), 1, TEXT("1: water of ULTRA; 0: that of the realistic look"));
MCV<float> CVarWaves(TEXT("mc.ultra.waves"), 1.0f, TEXT("height of the waves"), ECVF_RenderThreadSafe);
MCV<float> CVarCaustics(TEXT("mc.ultra.caustics"), 0.35f, TEXT("strength of the light patterns under water"), ECVF_RenderThreadSafe);
MCV<float> CVarFoam(TEXT("mc.ultra.foam"), 0.8f, TEXT("0: no foam of waves and boats; -1, for tests: the ground under water by our own sum everywhere, also where the picture shows it"), ECVF_RenderThreadSafe);
MCV<float> CVarClear(TEXT("mc.ultra.waterclear"), 1.0f, TEXT("how far one sees in water"), ECVF_RenderThreadSafe);
MCV<int32> CVarLava(TEXT("mc.ultra.lava"), 1, TEXT("1: drifting crust and glowing melt"));
MCV<float> CVarHeat(TEXT("mc.ultra.heat"), 1.0f, TEXT("trembling air over lava"), ECVF_RenderThreadSafe);
MCV<float> CVarShafts(TEXT("mc.ultra.shafts"), 0.45f, TEXT("light shafts of sun and moon"), ECVF_RenderThreadSafe);
MCV<float> CVarHalo(TEXT("mc.ultra.halo"), 1.0f, TEXT("glow in the air round lamps and lava"), ECVF_RenderThreadSafe);
MCV<float> CVarCorners(TEXT("mc.ultra.corners"), 0.75f, TEXT("darkness of corners and joints between blocks in lamp light, 0..1"), ECVF_RenderThreadSafe);
MCV<int32> CVarHalf(TEXT("mc.ultra.half"), 0, TEXT("1: bounced light and lamps are worked out at half the size"), ECVF_RenderThreadSafe);
MCV<int32> CVarLearn(TEXT("mc.ultra.learn"), 1, TEXT("1: remembers which lamps can be reached from where, and sends fewer rays to hidden ones"), ECVF_RenderThreadSafe);
MCV<int32> CVarChess(TEXT("mc.ultra.chess"), 1, TEXT("1: bounced light and lamps for every second pixel in turn, the smoothing over time keeps the others; 0: for all"), ECVF_RenderThreadSafe);
MCV<int32> CVarFrames(TEXT("mc.ultra.frames"), 28, TEXT("over how many pictures the light is smoothed"), ECVF_RenderThreadSafe);
MCV<int32> CVarFilter(TEXT("mc.ultra.filter"), 4, TEXT("passes of smoothing over the neighbours"), ECVF_RenderThreadSafe);

void MCUltra_Quality(int32 Step)
{
	const auto Set = [](const TCHAR* Name, int32 V) { if (IConsoleVariable* C = IConsoleManager::Get().FindConsoleVariable(Name)) if (C->GetInt() != V) C->Set(V, ECVF_SetByCode); }; Step = FMath::Clamp(Step, 1, 3);
	Set(TEXT("mc.ultra.half"), Step == 1 ? 1 : 0); Set(TEXT("mc.ultra.bounces"), Step == 3 ? 2 : 1); // how far the rays go is an option of its own (Render/MCLook.cpp)
}
static FAutoConsoleCommand GUltraQuality(TEXT("mc.ultra.quality"), TEXT("1 fast, 2 balanced, 3 everything"), FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& A) { if (A.Num()) MCUltra_Quality(FCString::Atoi(*A[0])); }));

MCV<int32> CVarRebuild(TEXT("mc.ultra.rebuild"), 0, TEXT("1: Ray Reconstruction of DLSS cleans the light of the rays (Render/MCUpscale.cpp), no smoothing of our own"), ECVF_RenderThreadSafe);
MCV<int32> CVarBounceWish(TEXT("mc.ultra.bouncewish"), 0, TEXT("0: as many as the quality step wants (4 with path tracing), 1..8: so many"), ECVF_RenderThreadSafe);
static float GPace = 1.0f; // share of the wished rays that are shot now, see Pace()
MCV<int32> CVarPace(TEXT("mc.ultra.pace"), 0, TEXT("pictures a second to hold: when the graphics card needs longer, fewer rays a pixel are shot, never less than one; 0: always all"), ECVF_RenderThreadSafe);
MCV<int32> CVarRays(TEXT("mc.ultra.rays"), 1, TEXT("rays for bounced light and lamps a pixel, 1..8: less noise, much slower"), ECVF_RenderThreadSafe);
MCV<float> CVarFarShade(TEXT("mc.ultra.farshade"), 1.0f, TEXT("1: beyond the reach of the rays the sun's shadows of hills and forests come from a map of heights; 0: none there"), ECVF_RenderThreadSafe);
MCV<float> CVarCloudShade(TEXT("mc.ultra.cloudshade"), 0.72f, TEXT("how much of the sun a cloud takes from the land below it; 0: clouds cast no shadow"), ECVF_RenderThreadSafe);
MCV<float> CVarThrift(TEXT("mc.ultra.thrift"), 0.35f, TEXT("fewer rays where the light is even already (from 3 rays a pixel on). 0: all rays everywhere; the larger, the sooner a little noise calls for all of them"), ECVF_RenderThreadSafe);
MCV<float> CVarSwell(TEXT("mc.ultra.swell"), 1.0f, TEXT("real waves on the open sea, higher in a storm; 0 = none"), ECVF_RenderThreadSafe);
MCV<float> CVarFogLow(TEXT("mc.ultra.fog"), 1.0f, TEXT("mist on low ground and water in the morning, in the evening and after rain; 0 = none"), ECVF_RenderThreadSafe);
MCV<int32> CVarMotes(TEXT("mc.ultra.motes"), 1, TEXT("dust, fireflies, embers, smoke, sparks"), ECVF_RenderThreadSafe);
MCV<float> CVarGlare(TEXT("mc.ultra.glare"), 1.0f, TEXT("glare of the sun in the lens; 0 = none"), ECVF_RenderThreadSafe);
MCV<float> CVarThrough(TEXT("mc.ultra.leaflight"), 1.0f, TEXT("light through leaves with the sun behind them"), ECVF_RenderThreadSafe);
FMCUltraFx& MCUltra_Fx() { static FMCUltraFx F; return F; }
MCV<int32> CVarLampWay(TEXT("mc.ultra.lampway"), 54, TEXT("what is saved where many lamps and plants are, bits: 1 few leaves for a ray, 2 leaves stand still for far and thrown back light, 4 one look through the lamps for a pixel, 8 Minecraft's block light after the second bounce, 16 already after the first, 32 fewer rays by the noise of each point in time, not by how it differs from its neighbours, 64 water as it was in 1.0.12: light and depth block by block (to measure)"), ECVF_RenderThreadSafe);
MCV<float> CVarMelt(TEXT("mc.ultra.melt"), 1.0f, TEXT("far land goes over into the sky behind it; 0: it keeps its outline"), ECVF_RenderThreadSafe);
MCV<int32> CVarWeather(TEXT("mc.ultra.weather"), 1, TEXT("rain, snow and dust of thousands of pieces, each of them falls by itself; 0: stripes as in Minecraft"), ECVF_RenderThreadSafe);
bool MCUltra_DrawsWeather() { return MCUltra_On() && CVarWeather.GetValueOnGameThread() != 0; }
bool MCUltra_DrawsBolts() { return MCUltra_On() && CVarMotes.GetValueOnGameThread() != 0; }

static bool GHasRays = false; // render thread's answer is the same: it never changes in a run
bool MCUltra_Supported()
{
	static int32 Known = -1; if (Known >= 0) return Known > 0; const EShaderPlatform P = GMaxRHIShaderPlatform; const TCHAR* Why = nullptr;
	if (!GRHISupportsRayTracing) Why = TEXT("the graphics card, its driver or the graphics interface has no ray tracing (DirectX 12 with DXR 1.1 is needed)"); else if (!GRHISupportsInlineRayTracing || !RHISupportsInlineRayTracing(P)) Why = TEXT("no inline ray tracing (DXR 1.1 and shader model 6.5 are needed)"); else if (GMaxRHIFeatureLevel < ERHIFeatureLevel::SM6) Why = TEXT("shader model 6 is not in use");
	Known = Why ? 0 : 1; GHasRays = !Why; if (Why) { UE_LOG(LogMCUltraLight, Warning, TEXT("ULTRA: not available, FABULOUS is shown instead: %s"), Why); } else UE_LOG(LogMCUltraLight, Log, TEXT("ULTRA: ray tracing is available on %s"), *GRHIAdapterName); return Known > 0;
}
bool MCUltra_On() { return CVarOn.GetValueOnAnyThread() != 0 && MCUltra_Supported(); }

class FMCUltraShader : public FGlobalShader
{
public:
	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_STRUCT_REF(FViewUniformShaderParameters, View)
		SHADER_PARAMETER_RDG_UNIFORM_BUFFER(FSceneTextureUniformParameters, SceneTextures)
		SHADER_PARAMETER_RDG_BUFFER_SRV(RaytracingAccelerationStructure, Tlas)
		SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<uint4>, Inst)
		SHADER_PARAMETER_SRV(StructuredBuffer<uint>, OrderList)
		SHADER_PARAMETER_SRV_ARRAY(StructuredBuffer<uint4>, Verts, [FMCUltraScene::MaxPools])
		SHADER_PARAMETER_SRV(StructuredBuffer<uint4>, TerrainShapes)
		SHADER_PARAMETER_SRV(StructuredBuffer<uint3>, TerrainShades)
		SHADER_PARAMETER_SRV(StructuredBuffer<uint4>, TerrainHues)
		SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<uint>, LightCells)
		SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<uint>, LightList)
		SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<float4>, Lights)
		SHADER_PARAMETER(FIntVector, LightCorner)
		SHADER_PARAMETER(FIntVector, LightDim)
		SHADER_PARAMETER_TEXTURE(Texture2D<float4>, Atlas)
		SHADER_PARAMETER_SAMPLER(SamplerState, AtlasSampler)
		SHADER_PARAMETER_TEXTURE(Texture2D<float4>, Classes)
		SHADER_PARAMETER(FVector3f, Eye)
		SHADER_PARAMETER(float, RtRange)
		SHADER_PARAMETER(FVector4f, Sun)
		SHADER_PARAMETER(FVector3f, SunColor)
		SHADER_PARAMETER(FVector3f, Zenith)
		SHADER_PARAMETER(FVector3f, Horizon)
		SHADER_PARAMETER(FVector3f, Around)
		SHADER_PARAMETER(FVector4f, Set0)
		SHADER_PARAMETER(FVector4f, Set1)
		SHADER_PARAMETER(FVector4f, Set2)
		SHADER_PARAMETER(FVector4f, Set3)
		SHADER_PARAMETER(FVector4f, Set4)
		SHADER_PARAMETER(FVector4f, Set5)
		SHADER_PARAMETER(FVector4f, Set6)
		SHADER_PARAMETER_ARRAY(FVector4f, SkyS, [8])
		SHADER_PARAMETER(FVector4f, Set7)
		SHADER_PARAMETER(FVector4f, Set8)
		SHADER_PARAMETER(FVector4f, Set9)
		SHADER_PARAMETER(FVector4f, Set10)
		SHADER_PARAMETER(uint32, LampWay)
		SHADER_PARAMETER_ARRAY(FVector4f, Bio, [2])
		SHADER_PARAMETER(FVector4f, BioStyle)
		SHADER_PARAMETER_ARRAY(FVector4f, Held, [4])
		SHADER_PARAMETER_ARRAY(FVector4f, HeldCol, [4])
		SHADER_PARAMETER_TEXTURE(Texture2D<float4>, OpenTex)
		SHADER_PARAMETER_TEXTURE(Texture2D<float4>, SheetTex)
		SHADER_PARAMETER_TEXTURE(Texture2D<float>, HighTex)
		SHADER_PARAMETER_TEXTURE(Texture2D<float4>, MadeTex)
		SHADER_PARAMETER_TEXTURE(Texture2D<float4>, ReliefTex)
		SHADER_PARAMETER_TEXTURE(Texture2D<float4>, PileTex)
		SHADER_PARAMETER(FVector4f, Close)
		SHADER_PARAMETER_ARRAY(FVector4f, Push, [16])
		SHADER_PARAMETER_ARRAY(FVector4f, Calm, [4])
		SHADER_PARAMETER_ARRAY(FVector4f, Stir, [16])
		SHADER_PARAMETER(FIntVector4, Num)
		SHADER_PARAMETER(FIntVector4, MoteNum)
		SHADER_PARAMETER(FIntVector4, AirNum)
		SHADER_PARAMETER_ARRAY(FVector4f, AirW, [6])
		SHADER_PARAMETER_ARRAY(FVector4f, Flash, [2])
		SHADER_PARAMETER_ARRAY(FVector4f, FlashCol, [2])
		SHADER_PARAMETER_TEXTURE(Texture2D<float4>, LandMap)
		SHADER_PARAMETER_RDG_TEXTURE(Texture2D<float4>, Ripple)
		SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<float4>, Puffs)
		SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<float4>, Motes)
		SHADER_PARAMETER_RDG_BUFFER_UAV(RWStructuredBuffer<float4>, MoteOut)
		SHADER_PARAMETER(FVector2f, Size)
		SHADER_PARAMETER(float, Scale)
		SHADER_PARAMETER(FVector4f, ViewRect)
		SHADER_PARAMETER(FMatrix44f, PrevToClip)
		SHADER_PARAMETER(float, HistoryOk)
		SHADER_PARAMETER(float, HistoryMost)
		SHADER_PARAMETER(int32, FilterStep)
		SHADER_PARAMETER_RDG_TEXTURE(Texture2D<float4>, Input)
		SHADER_PARAMETER_RDG_TEXTURE(Texture2D<float4>, Input2)
		SHADER_PARAMETER_RDG_TEXTURE(Texture2D<float4>, Input3)
		SHADER_PARAMETER_RDG_TEXTURE(Texture2D<float4>, Input4)
		SHADER_PARAMETER_RDG_TEXTURE(Texture2D<float4>, History)
		SHADER_PARAMETER_RDG_TEXTURE(Texture2D<float4>, InputDepth)
		SHADER_PARAMETER_RDG_TEXTURE(Texture2D<float4>, HistoryDepth)
		SHADER_PARAMETER_RDG_TEXTURE(Texture2D<float4>, VelocityTex)
		SHADER_PARAMETER_RDG_BUFFER_UAV(RWStructuredBuffer<uint>, LampSeen)
		SHADER_PARAMETER_RDG_TEXTURE_UAV(RWTexture2D<float4>, Out)
		SHADER_PARAMETER_RDG_TEXTURE_UAV(RWTexture2D<float4>, Out2)
	END_SHADER_PARAMETER_STRUCT()
	FMCUltraShader() = default;
	FMCUltraShader(const ShaderMetaType::CompiledShaderInitializerType& I) : FGlobalShader(I) {}
	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& P) { return IsFeatureLevelSupported(P.Platform, ERHIFeatureLevel::SM6) && RHISupportsInlineRayTracing(P.Platform); }
	static void Plain(FShaderCompilerEnvironment& E) { E.SetDefine(TEXT("MC_RAYS"), 0); E.SetDefine(TEXT("MATERIAL_SKY_ATMOSPHERE"), 1); }
	static void Rays(FShaderCompilerEnvironment& E) { E.SetDefine(TEXT("MC_RAYS"), 1); E.CompilerFlags.Add(CFLAG_InlineRayTracing); }
};
#define MC_ULTRA_SHADER(Name, Entry, bRays, bKeepA) class Name : public FMCUltraShader { public: DECLARE_GLOBAL_SHADER(Name); SHADER_USE_PARAMETER_STRUCT(Name, FMCUltraShader); \
	static void ModifyCompilationEnvironment(const FGlobalShaderPermutationParameters& P, FShaderCompilerEnvironment& E) { FGlobalShader::ModifyCompilationEnvironment(P, E); E.SetDefine(TEXT("MC_KEEP_A"), bKeepA); E.SetDefine(TEXT("MC_LAMPS"), FCStringAnsi::Strcmp(Entry, "LightCS") == 0 || FCStringAnsi::Strcmp(Entry, "ForgetCS") == 0); if (bRays) Rays(E); else Plain(E); } }; \
	IMPLEMENT_GLOBAL_SHADER(Name, "/MCTerrain/MCUltraRT.usf", Entry, SF_Compute);
MC_ULTRA_SHADER(FMCUltraSunCS, "SunCS", 1, 0)
MC_ULTRA_SHADER(FMCUltraLightCS, "LightCS", 1, 0)
MC_ULTRA_SHADER(FMCUltraForgetCS, "ForgetCS", 1, 0)
MC_ULTRA_SHADER(FMCUltraMoteCS, "MoteCS", 1, 0)
MC_ULTRA_SHADER(FMCUltraWeatherCS, "WeatherCS", 1, 0)
MC_ULTRA_SHADER(FMCUltraRippleCS, "RippleCS", 0, 0)
MC_ULTRA_SHADER(FMCUltraMirrorCS, "MirrorCS", 1, 0)
MC_ULTRA_SHADER(FMCUltraAirCS, "AirCS", 1, 0)
MC_ULTRA_SHADER(FMCUltraFinalCS, "FinalCS", 1, 0)
MC_ULTRA_SHADER(FMCUltraTemporalCS, "TemporalCS", 0, 0)
MC_ULTRA_SHADER(FMCUltraAirTemporalCS, "TemporalCS", 0, 1)
MC_ULTRA_SHADER(FMCUltraFilterCS, "FilterCS", 0, 0)
MC_ULTRA_SHADER(FMCUltraSumCS, "SumCS", 1, 0)

class FMCUltraPixelShader : public FGlobalShader
{
public:
	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_STRUCT_INCLUDE(FMCUltraShader::FParameters, Common)
		RENDER_TARGET_BINDING_SLOTS()
	END_SHADER_PARAMETER_STRUCT()
	FMCUltraPixelShader() = default;
	FMCUltraPixelShader(const ShaderMetaType::CompiledShaderInitializerType& I) : FGlobalShader(I) {}
	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& P) { return FMCUltraShader::ShouldCompilePermutation(P); }
	static void ModifyCompilationEnvironment(const FGlobalShaderPermutationParameters& P, FShaderCompilerEnvironment& E) { FGlobalShader::ModifyCompilationEnvironment(P, E); FMCUltraShader::Plain(E); }
};
class FMCUltraOutPS : public FMCUltraPixelShader { public: DECLARE_GLOBAL_SHADER(FMCUltraOutPS); SHADER_USE_PARAMETER_STRUCT(FMCUltraOutPS, FMCUltraPixelShader); };
class FMCUltraMovedPS : public FMCUltraPixelShader { public: DECLARE_GLOBAL_SHADER(FMCUltraMovedPS); SHADER_USE_PARAMETER_STRUCT(FMCUltraMovedPS, FMCUltraPixelShader); };
static bool GDepthSaid = false; class FMCUltraDepthPS : public FMCUltraPixelShader { public: DECLARE_GLOBAL_SHADER(FMCUltraDepthPS); SHADER_USE_PARAMETER_STRUCT(FMCUltraDepthPS, FMCUltraPixelShader); };
class FMCUltraMoteVS : public FMCUltraPixelShader { public: DECLARE_GLOBAL_SHADER(FMCUltraMoteVS); SHADER_USE_PARAMETER_STRUCT(FMCUltraMoteVS, FMCUltraPixelShader); };
class FMCUltraMotePS : public FMCUltraPixelShader { public: DECLARE_GLOBAL_SHADER(FMCUltraMotePS); SHADER_USE_PARAMETER_STRUCT(FMCUltraMotePS, FMCUltraPixelShader); };
IMPLEMENT_GLOBAL_SHADER(FMCUltraMoteVS, "/MCTerrain/MCUltraRT.usf", "MoteVS", SF_Vertex);
IMPLEMENT_GLOBAL_SHADER(FMCUltraMotePS, "/MCTerrain/MCUltraRT.usf", "MotePS", SF_Pixel);
static void DrawMotes(FRDGBuilder& G, FMCUltraPixelShader::FParameters* O, const TShaderMapRef<FMCUltraMoteVS>& Vs, const TShaderMapRef<FMCUltraMotePS>& Ps, const FIntRect& Rect, int32 All)
{
	G.AddPass(RDG_EVENT_NAME("Motes %d", All), O, ERDGPassFlags::Raster, [O, Vs, Ps, Rect, All](FRDGAsyncTask, FRHICommandList& R)
	{
		R.SetViewport((float)Rect.Min.X, (float)Rect.Min.Y, 0.0f, (float)Rect.Max.X, (float)Rect.Max.Y, 1.0f); FGraphicsPipelineStateInitializer I; R.ApplyCachedRenderTargets(I); I.BlendState = TStaticBlendState<CW_RGB, BO_Add, BF_One, BF_InverseSourceAlpha>::GetRHI(); I.RasterizerState = TStaticRasterizerState<FM_Solid, CM_None>::GetRHI(); I.DepthStencilState = TStaticDepthStencilState<false, CF_Always>::GetRHI(); I.PrimitiveType = PT_TriangleList;
		I.BoundShaderState.VertexDeclarationRHI = GEmptyVertexDeclaration.VertexDeclarationRHI; I.BoundShaderState.VertexShaderRHI = Vs.GetVertexShader(); I.BoundShaderState.PixelShaderRHI = Ps.GetPixelShader(); SetGraphicsPipelineState(R, I, 0); SetShaderParameters(R, Vs, Vs.GetVertexShader(), *O); SetShaderParameters(R, Ps, Ps.GetPixelShader(), *O); R.SetStreamSource(0, nullptr, 0); R.DrawPrimitive(0, 2, All);
	});
}
IMPLEMENT_GLOBAL_SHADER(FMCUltraOutPS, "/MCTerrain/MCUltraRT.usf", "OutPS", SF_Pixel);
IMPLEMENT_GLOBAL_SHADER(FMCUltraMovedPS, "/MCTerrain/MCUltraRT.usf", "MovedPS", SF_Pixel);
IMPLEMENT_GLOBAL_SHADER(FMCUltraDepthPS, "/MCTerrain/MCUltraRT.usf", "DepthPS", SF_Pixel);

class FMCUltraBlurCS : public FGlobalShader
{
public:
	DECLARE_GLOBAL_SHADER(FMCUltraBlurCS); SHADER_USE_PARAMETER_STRUCT(FMCUltraBlurCS, FGlobalShader);
	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_STRUCT_REF(FViewUniformShaderParameters, View)
		SHADER_PARAMETER_STRUCT_INCLUDE(FSceneTextureShaderParameters, SceneTextures)
		SHADER_PARAMETER_RDG_TEXTURE(Texture2D<float4>, Picture)
		SHADER_PARAMETER_SAMPLER(SamplerState, PictureS)
		SHADER_PARAMETER(FVector4f, InRect)
		SHADER_PARAMETER(FVector4f, OutRect)
		SHADER_PARAMETER(FVector2f, InSize)
		SHADER_PARAMETER(FVector4f, GRect)
		SHADER_PARAMETER(float, Much)
		SHADER_PARAMETER(float, Longest)
		SHADER_PARAMETER_RDG_TEXTURE_UAV(RWTexture2D<float4>, Out)
	END_SHADER_PARAMETER_STRUCT()
	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& P) { return IsFeatureLevelSupported(P.Platform, ERHIFeatureLevel::SM6); }
};
IMPLEMENT_GLOBAL_SHADER(FMCUltraBlurCS, "/MCTerrain/MCUltraBlur.usf", "BlurCS", SF_Compute);

BEGIN_SHADER_PARAMETER_STRUCT(FMCMeltParameters, ) // MCUltraMelt.usf
	SHADER_PARAMETER_STRUCT_REF(FViewUniformShaderParameters, View)
	SHADER_PARAMETER_STRUCT_INCLUDE(FSceneTextureShaderParameters, SceneTextures)
	SHADER_PARAMETER_RDG_TEXTURE(Texture2D<float4>, Picture)
	SHADER_PARAMETER_RDG_TEXTURE(Texture2D<float4>, Past)
	SHADER_PARAMETER_RDG_TEXTURE(Texture2D<float4>, Gain)
	SHADER_PARAMETER_RDG_TEXTURE(Texture2D<float4>, Wide)
	SHADER_PARAMETER_SAMPLER(SamplerState, PastS)
	SHADER_PARAMETER_RDG_TEXTURE_UAV(RWTexture2D<float4>, Out)
	SHADER_PARAMETER(FVector4f, GRect)
	SHADER_PARAMETER(FVector2f, MapSize)
	SHADER_PARAMETER(float, PastOk)
	SHADER_PARAMETER(FVector4f, Air)
	SHADER_PARAMETER(FVector4f, Edge)
	SHADER_PARAMETER(FVector4f, Ref)
	SHADER_PARAMETER(FVector4f, RefWas)
	SHADER_PARAMETER(FVector4f, Mist)
	SHADER_PARAMETER(FVector4f, MistSun)
	SHADER_PARAMETER(FVector4f, ToSun)
END_SHADER_PARAMETER_STRUCT()
BEGIN_SHADER_PARAMETER_STRUCT(FMCMeltDraw, )
	SHADER_PARAMETER_STRUCT_INCLUDE(FMCMeltParameters, Common)
	RENDER_TARGET_BINDING_SLOTS()
END_SHADER_PARAMETER_STRUCT()
class FMCSkyMapCS : public FGlobalShader { public: DECLARE_GLOBAL_SHADER(FMCSkyMapCS); using FParameters = FMCMeltParameters; SHADER_USE_PARAMETER_STRUCT(FMCSkyMapCS, FGlobalShader); static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& P) { return IsFeatureLevelSupported(P.Platform, ERHIFeatureLevel::SM6); } };
class FMCSkyGainCS : public FGlobalShader { public: DECLARE_GLOBAL_SHADER(FMCSkyGainCS); using FParameters = FMCMeltParameters; SHADER_USE_PARAMETER_STRUCT(FMCSkyGainCS, FGlobalShader); static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& P) { return IsFeatureLevelSupported(P.Platform, ERHIFeatureLevel::SM6); } };
class FMCSkyWideCS : public FGlobalShader { public: DECLARE_GLOBAL_SHADER(FMCSkyWideCS); using FParameters = FMCMeltParameters; SHADER_USE_PARAMETER_STRUCT(FMCSkyWideCS, FGlobalShader); static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& P) { return IsFeatureLevelSupported(P.Platform, ERHIFeatureLevel::SM6); } };
class FMCMeltPS : public FGlobalShader { public: DECLARE_GLOBAL_SHADER(FMCMeltPS); using FParameters = FMCMeltDraw; SHADER_USE_PARAMETER_STRUCT(FMCMeltPS, FGlobalShader); static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& P) { return IsFeatureLevelSupported(P.Platform, ERHIFeatureLevel::SM6); } };
IMPLEMENT_GLOBAL_SHADER(FMCSkyGainCS, "/MCTerrain/MCUltraMelt.usf", "GainCS", SF_Compute);
IMPLEMENT_GLOBAL_SHADER(FMCSkyWideCS, "/MCTerrain/MCUltraMelt.usf", "WideCS", SF_Compute);
IMPLEMENT_GLOBAL_SHADER(FMCSkyMapCS, "/MCTerrain/MCUltraMelt.usf", "SkyCS", SF_Compute);
IMPLEMENT_GLOBAL_SHADER(FMCMeltPS, "/MCTerrain/MCUltraMelt.usf", "MeltPS", SF_Pixel);

FRHITexture* MCHeights_Texture(FRHICommandListImmediate& R); // MCTerrainGpu.cpp
struct FMCUltraPast { TRefCountPtr<IPooledRenderTarget> Color, Depth; }; // what a smoothed picture was in the last frame

static void SendReady(FRHICommandListImmediate& R, FMCUltraScene& World, bool bGone); static UTexture2D *GRain = nullptr, *GOpen = nullptr, *GSheet = nullptr, *GPileMap = nullptr;
class FMCUltraExtension : public FSceneViewExtensionBase
{
public:
	FMCUltraFrame Frame; FMCUltraScene World; FTextureRHIRef Atlas, Classes, MadeTex, ReliefTex; FMCUltraPast Light, Mirror, Air; FMatrix WasToClip = FMatrix::Identity; FVector WasEye = FVector::ZeroVector; FRotator WasTurn = FRotator::ZeroRotator; uint32 WasFrame = 0; int32 WasPath = 0; FCriticalSection Lock; FMCUltraStats Told; TRefCountPtr<FRDGPooledBuffer> Seen, SeenFor; // what was learnt about the lamps, and for which list of them
	bool bOn = false; // game thread
	TRefCountPtr<IPooledRenderTarget> RippleWas; double RippleClock = 0.0, RippleLast = 0.0, RippleStirred = 0.0;
	FMCUltraExtension(const FAutoRegister& R) : FSceneViewExtensionBase(R) {}
	virtual void SetupViewFamily(FSceneViewFamily&) override {} virtual void SetupView(FSceneViewFamily&, FSceneView&) override {} virtual void BeginRenderViewFamily(FSceneViewFamily&) override {}
	virtual bool IsActiveThisFrame_Internal(const FSceneViewExtensionContext&) const override { return bOn; }
	virtual void SubscribeToPostProcessingPass(EPostProcessingPass Pass, const FSceneView& View, FPostProcessingPassDelegateArray& Out, bool) override { if (Pass == EPostProcessingPass::BeforeDOF && Frame.bOn && !View.bIsSceneCapture && Frame.Dimension == 0 && !Frame.Medium && Frame.Far > 1.0f && CVarMelt.GetValueOnRenderThread() > 0.0f) Out.Add(FPostProcessingPassDelegate::CreateRaw(this, &FMCUltraExtension::Melt)); if (Pass != EPostProcessingPass::MotionBlur || !Frame.bOn || View.bIsSceneCapture) return; if (Frame.Blur > 0.01f) Out.Add(FPostProcessingPassDelegate::CreateRaw(this, &FMCUltraExtension::Blur)); Out.Add(FPostProcessingPassDelegate::CreateRaw(this, &FMCUltraExtension::Fall)); }
	// Far land goes over into the sky behind it (MCUltraMelt.usf)
	TRefCountPtr<IPooledRenderTarget> SkyMap, SkyWide; uint32 SkyFrame = 0; FLinearColor SkyRef = FLinearColor::Black;
	FScreenPassTexture Melt(FRDGBuilder& G, const FSceneView& View, const FPostProcessMaterialInputs& In)
	{
		FScreenPassTexture Pic = FScreenPassTexture::CopyFromSlice(G, In.GetInput(EPostProcessMaterialInput::SceneColor)); if (!Pic.IsValid()) return Pic; RDG_EVENT_SCOPE_STAT(G, MCUltraMelt, "MCUltraMelt"); const FGlobalShaderMap* Map = GetGlobalShaderMap(View.GetFeatureLevel()); const FIntRect R = Pic.ViewRect; const FIntPoint Size(256, 48);
		const bool bPast = SkyMap && SkyFrame + 30 >= GFrameNumberRenderThread; const FRDGTextureRef Was = bPast ? G.RegisterExternalTexture(SkyMap) : GSystemTextures.GetBlackDummy(G), Now = G.CreateTexture(FRDGTextureDesc::Create2D(Size, PF_FloatRGBA, FClearValueBinding::None, TexCreate_ShaderResource | TexCreate_UAV), TEXT("MCUltra.SkyMap"));
		const FRDGTextureRef WideWas = bPast && SkyWide ? G.RegisterExternalTexture(SkyWide) : GSystemTextures.GetBlackDummy(G), WideNow = G.CreateTexture(FRDGTextureDesc::Create2D(FIntPoint(3, 1), PF_A32B32G32R32F, FClearValueBinding::None, TexCreate_ShaderResource | TexCreate_UAV), TEXT("MCUltra.SkyWide")); const FVector4f &W0 = Frame.Fx.Air[0], &W1 = Frame.Fx.Air[1], &W5 = Frame.Fx.Air[5]; const float Much = CVarMelt.GetValueOnRenderThread(); const bool bStorm = CVarWeather.GetValueOnRenderThread() != 0;
		const float Sand = bStorm ? W0.Z * (0.0075f + 0.0095f * W0.W) : 0.0f, Snow = bStorm ? FMath::Min(W0.Y * W1.W, 1.8f) * (0.0018f + 0.0068f * W0.W * W0.W) : 0.0f, Wet = bStorm ? W0.X * W1.W * (0.0024f + 0.0042f * W0.W) : 0.0f, Thick = Sand + Snow + Wet; // for each block; rain and thunder let one see less far than they did
		const FLinearColor Base(W1.X, W1.Y, W1.Z), Dust(W5.X, W5.Y, W5.Z), Of = (Dust * Sand + Base * (1.12f * Snow) + Base * (0.92f * Wet)) * (1.0f / FMath::Max(Thick, 1e-6f)), Sky0 = Frame.Zenith * 0.45f + Frame.Horizon * 0.55f, Ref = Frame.Zenith * 0.35f + Frame.Horizon * 0.55f, RefWas = bPast ? SkyRef : Ref; SkyRef = Ref; const FVector ToSun = Frame.ToSun.GetSafeNormal();
		const double EyeZ = View.ViewMatrices.GetViewOrigin().Z / 100.0; const float Roof = FMath::Max(40.0f, Frame.Sky[3].Z - (float)EyeZ); const FRDGTextureRef Gain = G.CreateTexture(FRDGTextureDesc::Create2D(FIntPoint(1, Size.Y), PF_FloatRGBA, FClearValueBinding::None, TexCreate_ShaderResource | TexCreate_UAV), TEXT("MCUltra.SkyGain"));
		const auto Fill = [&](FMCMeltParameters* P) { P->View = View.ViewUniformBuffer; P->SceneTextures = In.SceneTextures; P->Picture = Pic.Texture; P->Past = Was; P->Gain = GSystemTextures.GetWhiteDummy(G); P->Wide = WideWas; P->PastS = TStaticSamplerState<SF_Bilinear, AM_Wrap, AM_Clamp, AM_Clamp>::GetRHI(); P->GRect = FVector4f(R.Min.X, R.Min.Y, R.Width(), R.Height()); P->MapSize = FVector2f(Size); P->PastOk = bPast ? 1.0f : 0.0f; P->Air = FVector4f(Frame.Far, Roof, Thick * Much, Frame.EyeOpen); P->Edge = FVector4f(Frame.Far * 0.70f, Frame.Far * 0.985f, 0, 0); P->Ref = FVector4f(Ref.R, Ref.G, Ref.B, 0); P->RefWas = FVector4f(RefWas.R, RefWas.G, RefWas.B, 0); const FLinearColor M = Of * Sky0 * 0.80f, Ms = Of * Frame.SunColor; P->Mist = FVector4f(M.R, M.G, M.B, 0); P->MistSun = FVector4f(Ms.R, Ms.G, Ms.B, 0); P->ToSun = FVector4f((FVector3f)ToSun, 0); };
		{ auto* P = G.AllocParameters<FMCMeltParameters>(); Fill(P); P->Out = G.CreateUAV(Gain); FComputeShaderUtils::AddPass(G, RDG_EVENT_NAME("Sky now"), TShaderMapRef<FMCSkyGainCS>(Map), P, FIntVector(1, Size.Y, 1)); }
		{ auto* P = G.AllocParameters<FMCMeltParameters>(); Fill(P); P->Gain = Gain; P->Out = G.CreateUAV(Now); FComputeShaderUtils::AddPass(G, RDG_EVENT_NAME("Sky around"), TShaderMapRef<FMCSkyMapCS>(Map), P, FComputeShaderUtils::GetGroupCount(Size, 8)); } G.QueueTextureExtraction(Now, &SkyMap);
		{ auto* P = G.AllocParameters<FMCMeltParameters>(); Fill(P); P->Past = Now; P->Gain = Gain; P->Picture = GSystemTextures.GetBlackDummy(G); P->Out = G.CreateUAV(WideNow); FComputeShaderUtils::AddPass(G, RDG_EVENT_NAME("Sky curve"), TShaderMapRef<FMCSkyWideCS>(Map), P, FIntVector(3, 1, 1)); } G.QueueTextureExtraction(WideNow, &SkyWide); SkyFrame = GFrameNumberRenderThread;
		FRDGTextureDesc D = Pic.Texture->Desc; D.Flags |= TexCreate_RenderTargetable | TexCreate_ShaderResource; FRDGTextureRef To = Pic.Texture; if (!EnumHasAnyFlags(Pic.Texture->Desc.Flags, TexCreate_RenderTargetable)) { To = G.CreateTexture(D, TEXT("MCUltra.Melt")); AddCopyTexturePass(G, Pic.Texture, To); }
		auto* P = G.AllocParameters<FMCMeltDraw>(); Fill(&P->Common); P->Common.Picture = GSystemTextures.GetBlackDummy(G); P->Common.Past = Now; P->Common.Wide = WideNow; P->RenderTargets[0] = FRenderTargetBinding(To, ERenderTargetLoadAction::ELoad); FPixelShaderUtils::AddFullscreenPass(G, Map, RDG_EVENT_NAME("Melt"), TShaderMapRef<FMCMeltPS>(Map), P, R, TStaticBlendState<CW_RGB, BO_Add, BF_One, BF_InverseSourceAlpha>::GetRHI()); return FScreenPassTexture(To, R);
	}
	// Rain, snow and dust, fireflies, pollen, sparks go over the picture in its full size. What floats in the air has no motion of its own in the picture: TSR drew a trail of dots behind every speck as soon as one moved. Before that TSR and DLSS took them for noise: what is thin and elsewhere in every picture was smoothed away, and only a few streaks were left
	FMCUltraPixelShader::FParameters* Falling[2] = {}; int32 FallingNum[2] = {}; /* small things, weather */ uint32 FallingFrame = 0; FIntPoint FallingFrom = FIntPoint::ZeroValue;
	FScreenPassTexture Fall(FRDGBuilder& G, const FSceneView& View, const FPostProcessMaterialInputs& In)
	{
		FScreenPassTexture Pic = FScreenPassTexture::CopyFromSlice(G, In.GetInput(EPostProcessMaterialInput::SceneColor)); if (!Pic.IsValid() || !(Falling[0] || Falling[1]) || FallingFrame != GFrameNumberRenderThread) return Pic; RDG_EVENT_SCOPE_STAT(G, MCUltraFall, "MCUltraFall"); const FIntRect R = Pic.ViewRect; const FGlobalShaderMap* Map = GetGlobalShaderMap(View.GetFeatureLevel());
		if (!EnumHasAnyFlags(Pic.Texture->Desc.Flags, TexCreate_RenderTargetable)) { FRDGTextureDesc D = Pic.Texture->Desc; D.Flags |= TexCreate_RenderTargetable | TexCreate_ShaderResource; const FRDGTextureRef T = G.CreateTexture(D, TEXT("MCUltra.Fall")); AddCopyTexturePass(G, Pic.Texture, T); Pic.Texture = T; }
		for (int32 k = 0; k < 2; ++k) if (auto* O = Falling[k]) { Falling[k] = nullptr; O->Common.ViewRect = FVector4f(R.Min.X, R.Min.Y, R.Width(), R.Height()); O->Common.Scale = (float)FallingFrom.X / R.Width(); O->Common.FilterStep = 99; O->RenderTargets[0] = FRenderTargetBinding(Pic.Texture, ERenderTargetLoadAction::ELoad); DrawMotes(G, O, TShaderMapRef<FMCUltraMoteVS>(Map), TShaderMapRef<FMCUltraMotePS>(Map), R, FallingNum[k]); } return Pic;
	}
	FScreenPassTexture Blur(FRDGBuilder& G, const FSceneView& View, const FPostProcessMaterialInputs& In)
	{
		const FScreenPassTexture Pic = FScreenPassTexture::CopyFromSlice(G, In.GetInput(EPostProcessMaterialInput::SceneColor)); if (!Pic.IsValid()) return Pic; const FIntRect R = Pic.ViewRect, Raw = UE::FXRenderingUtils::GetRawViewRectUnsafe(View); FRDGTextureDesc D = Pic.Texture->Desc; D.Flags |= TexCreate_UAV | TexCreate_ShaderResource | TexCreate_RenderTargetable; D.Extent = R.Size(); const FRDGTextureRef T = G.CreateTexture(D, TEXT("MCUltra.Blur"));
		auto* P = G.AllocParameters<FMCUltraBlurCS::FParameters>(); P->View = View.ViewUniformBuffer; P->SceneTextures = In.SceneTextures; P->Picture = Pic.Texture; P->PictureS = TStaticSamplerState<SF_Bilinear, AM_Clamp, AM_Clamp>::GetRHI(); P->InRect = FVector4f(R.Min.X, R.Min.Y, R.Width(), R.Height()); P->OutRect = FVector4f(0, 0, R.Width(), R.Height()); P->InSize = FVector2f(Pic.Texture->Desc.Extent); P->GRect = FVector4f(Raw.Min.X, Raw.Min.Y, Raw.Width(), Raw.Height());
		P->Much = Frame.Blur * 0.45f * FMath::Clamp((1.0f / 60.0f) / FMath::Max(View.Family->Time.GetDeltaWorldTimeSeconds(), 1.0f / 400.0f), 0.3f, 4.0f); P->Longest = 0.03f * FMath::Clamp(Frame.Blur, 0.0f, 1.0f); P->Out = G.CreateUAV(T); FComputeShaderUtils::AddPass(G, RDG_EVENT_NAME("MCUltraBlur"), TShaderMapRef<FMCUltraBlurCS>(GetGlobalShaderMap(View.GetFeatureLevel())), P, FComputeShaderUtils::GetGroupCount(R.Size(), 8)); return FScreenPassTexture(T, FIntRect(FIntPoint(0, 0), R.Size()));
	}
	virtual int32 GetPriority() const override { return -100; } // after the terrain's own extension, which takes the depth without the water

	// Holds the speed: when the card needs longer for a picture than wished, a pixel gets fewer rays, and they come back when there is time. Down fast, up slowly, and a dead band between: nobody should see it breathe
	static void Pace()
	{
		const int32 Wish = CVarPace.GetValueOnRenderThread(); static float Ms = 0.0f; if (Wish <= 0) { GPace = 1.0f; return; } const float Now = FPlatformTime::ToMilliseconds(RHIGetGPUFrameCycles(0)); if (Now <= 0.01f || Now > 400.0f) return; Ms = Ms <= 0.0f ? Now : FMath::Lerp(Ms, Now, 0.12f);
		const float Want = 1000.0f / Wish, Least = 1.0f / FMath::Clamp(CVarRays.GetValueOnRenderThread(), 1, 8); if (Ms > Want * 0.98f) GPace *= FMath::Clamp(1.0f - 0.10f * (Ms / Want - 0.98f), 0.94f, 0.999f); else if (Ms < Want * 0.84f) GPace *= 1.004f; GPace = FMath::Clamp(GPace, Least, 1.0f);
	}

	virtual void PostRenderBasePassDeferred_RenderThread(FRDGBuilder& G, FSceneView& View, const FRenderTargetBindingSlots& Targets, TRDGUniformBufferRef<FSceneTextureUniformParameters> SceneBefore) override
	{
		if (!Frame.bOn || !Atlas || !Classes || View.bIsSceneCapture || !Targets[0].GetTexture() || !Targets.DepthStencil.GetTexture()) return; Pace(); const FGlobalShaderMap* Map = GetGlobalShaderMap(View.GetFeatureLevel()); const FVector Eye = View.ViewMatrices.GetViewOrigin();
		{ RDG_EVENT_SCOPE_STAT(G, MCUltraScene, "MCUltraScene"); World.Update(G, Eye / 100.0, 0.0f); SendReady(G.RHICmdList, World, !CVarWater.GetValueOnRenderThread()); } { FScopeLock L(&Lock); const FMCUltraStats W = Told; Told = World.Stats; Told.WorstMs = FMath::Max(W.WorstMs, Told.FrameMs); Told.WorstTake = FMath::Max(W.WorstTake, Told.TakeMs); Told.WorstBuild = FMath::Max(W.WorstBuild, Told.BuildMs); } if (!World.Tlas) return;

		const FIntRect Rect = UE::FXRenderingUtils::GetRawViewRectUnsafe(View); const FIntPoint Full = Rect.Size(); const int32 Path = CVarPath.GetValueOnRenderThread(); const bool bStill = Path == 2, bRebuild = CVarRebuild.GetValueOnRenderThread() != 0 && !bStill && View.Family && View.Family->GetTemporalUpscalerInterface() && FStringView(View.Family->GetTemporalUpscalerInterface()->GetDebugName()).Contains(TEXTVIEW("RR")); /* only when it really runs in this picture: else one saw the bare rays */ const int32 Div = CVarHalf.GetValueOnRenderThread() && !bStill ? 2 : 1; const FIntPoint Half(FMath::DivideAndRoundUp(Full.X, Div), FMath::DivideAndRoundUp(Full.Y, Div)), HalfA(FMath::DivideAndRoundUp(Full.X, 2), FMath::DivideAndRoundUp(Full.Y, 2));
		const FRDGTextureRef Black = GSystemTextures.GetBlackDummy(G); auto* With = G.AllocParameters<FSceneTextureUniformParameters>(); *With = *SceneBefore->GetParameters().GetContents(); FRDGTexture *ModelTarget = nullptr, *NormalTarget = nullptr, *ColorTarget = nullptr; // a copy of the engine's textures with the targets of the base pass in it (MCLitVoxel.cpp)
		for (int32 i = 1; i < MaxSimultaneousRenderTargets; ++i) if (FRDGTexture* T = Targets[i].GetTexture()) { const FStringView N(T->Name); if (N == TEXT("GBufferA")) { With->GBufferATexture = T; NormalTarget = T; } else if (N == TEXT("GBufferB")) { With->GBufferBTexture = T; ModelTarget = T; } else if (N == TEXT("GBufferC")) { With->GBufferCTexture = T; ColorTarget = T; } else if (N == TEXT("GBufferD")) With->GBufferDTexture = T; }
		if (!GDepthSaid) { GDepthSaid = true; UE_LOG(LogTemp, Log, TEXT("ULTRA: depth of the base pass %s, of the scene %s, same %d"), Targets.DepthStencil.GetTexture()->Name, With->SceneDepthTexture ? With->SceneDepthTexture->Name : TEXT("-"), Targets.DepthStencil.GetTexture() == With->SceneDepthTexture); }
		if (!ModelTarget) return; With->SceneDepthTexture = Targets.DepthStencil.GetTexture(); const TRDGUniformBufferRef<FSceneTextureUniformParameters> Scene = G.CreateUniformBuffer(With);

		const bool bMoved = !Eye.Equals(WasEye, 0.5) || !View.ViewRotation.Equals(WasTurn, 0.01) || WasPath != Path; const bool bPast = WasFrame + 1 >= GFrameNumberRenderThread && !(bStill && bMoved) && !Frame.bJump; const FMCUltraFrame& F = Frame; const FVector3f EyeRay = FVector3f(Eye / 100.0 - FVector(World.Origin));
		const float Wind = F.U1.X, Medium = F.Medium == 1 ? 1.0f : 0.0f;
		FRDGTextureRef Velocity = UE::FXRenderingUtils::GetSceneVelocityTexture(View); if (Velocity && !Velocity->HasBeenProduced()) Velocity = nullptr;
		FRHITexture* Land = GRain && GRain->GetResource() ? GRain->GetResource()->TextureRHI.GetReference() : nullptr; if (!Land) Land = GBlackTexture->TextureRHI;
		FRHITexture* const High = MCHeights_Texture(G.RHICmdList); const auto Fill = [&](FMCUltraShader::FParameters* P, FIntPoint Size)
		{
			P->View = View.ViewUniformBuffer; P->SceneTextures = Scene; P->Tlas = World.Tlas; P->Inst = World.Instances; P->OrderList = World.OrderSRV; for (int32 i = 0; i < FMCUltraScene::MaxPools; ++i) P->Verts[i] = World.PoolSRV[i]; P->TerrainShapes = MCFaces::Shapes(); P->TerrainShades = MCFaces::Shades(); P->TerrainHues = MCFaces::Hues(); P->LightCells = World.LightCells; P->LightList = World.LightList; P->Lights = World.Lights; P->LightCorner = World.LightCorner * 8 - World.Origin; P->LightDim = FMCUltraScene::LightDim;
			P->Atlas = Atlas; P->AtlasSampler = TStaticSamplerState<SF_Trilinear>::GetRHI(); P->Classes = Classes; P->Eye = EyeRay; P->RtRange = World.Range; P->Sun = FVector4f((FVector3f)F.ToSun, FMath::DegreesToRadians(CVarSunSize.GetValueOnRenderThread() + F.SunSoft)); P->SunColor = FVector3f(F.SunColor); P->Zenith = FVector3f(F.Zenith); P->Horizon = FVector3f(F.Horizon); P->Around = FVector3f(F.Around);
			P->Set0 = FVector4f(1.0f, F.Glow, F.SkyGate, (float)(GFrameNumberRenderThread & 1023)); P->Set1 = FVector4f(F.Storm, F.Rain, CVarGi.GetValueOnRenderThread(), (float)(CVarBounceWish.GetValueOnRenderThread() > 0 ? FMath::Min(8, CVarBounceWish.GetValueOnRenderThread()) : Path ? FMath::Max(4, CVarBounces.GetValueOnRenderThread()) : FMath::Clamp(CVarBounces.GetValueOnRenderThread(), 1, 8))); P->Set2 = FVector4f(Path ? 1.0f : 0.0f, CVarLamps.GetValueOnRenderThread(), Wind, (float)F.Dimension);
			const float Mist = F.Dimension == 0 ? 0.0013f + 0.0042f * (1.0f - FMath::SmoothStep(0.05f, 0.5f, (float)FMath::Abs(F.ToSun.Z))) + 0.006f * F.Rain : 0.004f; P->Set3 = FVector4f(CVarShafts.GetValueOnRenderThread() * Mist * FMath::Clamp(F.Mist, 0.5f, 70.0f), F.Medium ? 48.0f : 128.0f, CVarHalo.GetValueOnRenderThread() * (F.Dimension == 1 ? 0.0011f : 0.0026f), Medium);
			P->Set4 = FVector4f(CVarWaves.GetValueOnRenderThread(), CVarCaustics.GetValueOnRenderThread(), CVarFoam.GetValueOnRenderThread(), CVarWater.GetValueOnRenderThread() ? FMath::Max(0.05f, CVarClear.GetValueOnRenderThread()) : 0.0f); P->Set5 = FVector4f((float)CVarReflections.GetValueOnRenderThread(), CVarHeat.GetValueOnRenderThread(), (float)CVarGlass.GetValueOnRenderThread(), (float)CVarLava.GetValueOnRenderThread()); P->Set6 = FVector4f(CVarCorners.GetValueOnRenderThread(), CVarChess.GetValueOnRenderThread() && Path != 2 && !bRebuild && !CVarHalf.GetValueOnRenderThread() ? 1.0f : 0.0f, CVarLearn.GetValueOnRenderThread() ? 1.0f : 0.0f, F.CaveDark); for (int32 i = 0; i < 8; ++i) P->SkyS[i] = F.Sky[i];
			P->Set7 = FVector4f(F.Dimension == 0 ? CVarSwell.GetValueOnRenderThread() * (0.16f + 0.34f * F.Storm) : 0.0f, F.Fog * CVarFogLow.GetValueOnRenderThread(), CVarMotes.GetValueOnRenderThread() ? 1.0f : 0.0f, 63.0f - World.Origin.Z); P->Set8 = FVector4f(CVarGlare.GetValueOnRenderThread(), bRebuild ? 1.0f : 0.0f, CVarThrough.GetValueOnRenderThread(), 0.0f); P->LandMap = Land; P->Ripple = Black; P->MoteNum = FIntVector4(CVarMotes.GetValueOnRenderThread() ? 640 + (F.Fx.Bio[0].A > 0 || F.Fx.Bio[1].A > 0 || F.Fx.Birds > 0 || F.Fx.Butterflies > 0 ? 1664 : 0) : 0, World.bGlass && CVarWater.GetValueOnRenderThread() ? 1 : 0, FMath::Clamp(FMath::RoundToInt32(16.0f * FMath::Clamp(CVarRays.GetValueOnRenderThread(), 1, 8) * GPace), 16, 128), FMath::Min(F.Fx.Hands.Num(), 4)); P->LampWay = (uint32)CVarLampWay.GetValueOnRenderThread(); P->Set10 = FVector4f(F.Ores, CVarThrift.GetValueOnRenderThread(), CVarCloudShade.GetValueOnRenderThread(), High && F.Dimension != 1 ? CVarFarShade.GetValueOnRenderThread() : 0.0f); P->Set9 = FVector4f(F.Hang, F.Sand, F.Hot, F.Cold); { const bool bAir = CVarWeather.GetValueOnRenderThread() && F.Dimension == 0; for (int32 i = 0; i < 6; ++i) P->AirW[i] = bAir ? F.Fx.Air[i] : FVector4f(0, 0, 0, 0); const FVector4f &W0 = P->AirW[0], &W2 = P->AirW[2]; const float Many = P->AirW[5].W; const auto N = [Many](float K, float Most) { return K > 0.01f ? FMath::CeilToInt32(Most * FMath::Min(K, 1.6f) * Many) : 0; }; P->AirNum = FIntVector4(N(W0.X, 24000.0f), N(W0.Y, 26000.0f), N(W0.Z, 15000.0f), N(W2.W, 1500.0f)); P->AirNum.X = P->AirNum.X / 4 * 4; } for (int32 i = 0; i < 2; ++i) P->Bio[i] = FVector4f(F.Fx.Bio[i].R, F.Fx.Bio[i].G, F.Fx.Bio[i].B, F.Fx.Bio[i].A); P->BioStyle = FVector4f(F.Fx.Style[0], F.Fx.Style[1], F.Fx.Birds, F.Fx.Butterflies); { FRHITexture* Op = GOpen && GOpen->GetResource() ? GOpen->GetResource()->TextureRHI.GetReference() : nullptr; P->OpenTex = Op ? Op : GBlackTexture->TextureRHI.GetReference(); FRHITexture* Sh = GSheet && GSheet->GetResource() ? GSheet->GetResource()->TextureRHI.GetReference() : nullptr; P->SheetTex = Sh ? Sh : GBlackTexture->TextureRHI.GetReference(); P->MadeTex = MadeTex ? MadeTex.GetReference() : GBlackTexture->TextureRHI.GetReference(); { FRHITexture* Pl = GPileMap && GPileMap->GetResource() ? GPileMap->GetResource()->TextureRHI.GetReference() : nullptr; P->PileTex = Pl ? Pl : GBlackTexture->TextureRHI.GetReference(); } P->ReliefTex = ReliefTex ? ReliefTex.GetReference() : GBlackTexture->TextureRHI.GetReference(); P->Close = ReliefTex ? FVector4f(F.Close.X, F.Close.Y, F.Close.Z, 2.0f / (float)View.ViewMatrices.GetProjectionMatrix().M[1][1] / Full.Y) : FVector4f(0, 0, 0, 0); P->HighTex = High ? High : GBlackTexture->TextureRHI.GetReference(); } for (int32 i = 0; i < P->MoteNum.W; ++i) { const auto& Hd = F.Fx.Hands[i]; P->Held[i] = FVector4f(FVector3f(Hd.At - FVector(World.Origin)), Hd.Level); P->HeldCol[i] = FVector4f(Hd.Color.R, Hd.Color.G, Hd.Color.B, (float)Hd.Alive); }
			const FMCUltraFx& X = F.Fx; P->Num = FIntVector4(FMath::Min(X.Push.Num(), 16), FMath::Min(X.Calm.Num(), 4), FMath::Min(X.Stir.Num(), 16), CVarMotes.GetValueOnRenderThread() ? FMath::Min(X.Puffs.Num(), 384) : 0); const FVector EyeB = Eye / 100.0, Mod(FMath::Fmod(Eye.X, 409600.0) / 100.0, FMath::Fmod(Eye.Y, 409600.0) / 100.0, FMath::Fmod(Eye.Z, 409600.0) / 100.0); const auto As = [&](const FVector4& V, bool bFlat) { return FVector4f((float)(V.X - EyeB.X + Mod.X), (float)(V.Y - EyeB.Y + Mod.Y), bFlat ? (float)V.Z : (float)(V.Z - EyeB.Z + Mod.Z), (float)V.W); };
			for (int32 i = 0; i < P->Num.X; ++i) P->Push[i] = As(X.Push[i], false); for (int32 i = 0; i < P->Num.Y; ++i) P->Calm[i] = As(X.Calm[i], false); for (int32 i = 0; i < P->Num.Z; ++i) P->Stir[i] = As(X.Stir[i], true);
			for (int32 i = 0; i < 2; ++i) { const auto& L = X.Flash[i]; P->Flash[i] = FVector4f(FVector3f(L.At - FVector(World.Origin)), L.Size); P->FlashCol[i] = FVector4f(L.Color.R, L.Color.G, L.Color.B, L.Reach); }
			P->Size = FVector2f(Size); P->Scale = (float)Full.X / Size.X; P->ViewRect = FVector4f(Rect.Min.X, Rect.Min.Y, Full.X, Full.Y); P->PrevToClip = FMatrix44f(FTranslationMatrix(Eye - WasEye) * WasToClip); P->HistoryOk = 0.0f; P->HistoryMost = bStill ? 4096.0f : (float)FMath::Clamp(CVarFrames.GetValueOnRenderThread(), 1, 128); P->Input = P->Input2 = P->Input3 = P->Input4 = P->History = P->InputDepth = P->HistoryDepth = P->VelocityTex = Black; if (Velocity) P->VelocityTex = Velocity; P->FilterStep = 1;
		};
		const auto Make = [&](FIntPoint Size, const TCHAR* Name, EPixelFormat Format = PF_FloatRGBA) { return G.CreateTexture(FRDGTextureDesc::Create2D(Size, Format, FClearValueBinding::None, TexCreate_ShaderResource | TexCreate_UAV), Name); };
		const auto Go = [&](auto Shader, const TCHAR* Name, FIntPoint Size, FMCUltraShader::FParameters* P) { FComputeShaderUtils::AddPass(G, RDG_EVENT_NAME("%s", Name), Shader, P, FComputeShaderUtils::GetGroupCount(Size, 8)); };
		const auto New = [&](FIntPoint Size) { auto* P = G.AllocParameters<FMCUltraShader::FParameters>(); Fill(P, Size); return P; };
		const auto Over = [&](auto Shader, const TCHAR* Name, FMCUltraPast& Past, FRDGTextureRef Now, FRDGTextureRef Depth, FIntPoint Size) // over time
		{
			auto* P = New(Size); P->Input = Now; P->InputDepth = Depth; if (bPast && Past.Color && Past.Depth && Past.Color->GetDesc().Extent == Size && Past.Depth->GetDesc().Extent == Size) { P->HistoryOk = 1.0f; P->History = G.RegisterExternalTexture(Past.Color); P->HistoryDepth = G.RegisterExternalTexture(Past.Depth); }
			const FRDGTextureRef T = Make(Size, TEXT("MCUltra.Smooth")), Kept = &Past == &Air ? Depth : Make(Size, TEXT("MCUltra.Fast")); P->Out = G.CreateUAV(T); if (Kept != Depth) P->Out2 = G.CreateUAV(Kept); Go(Shader, Name, Size, P); G.QueueTextureExtraction(T, &Past.Color); G.QueueTextureExtraction(Kept, &Past.Depth); return T;
		};

		FRDGTextureRef SunT = Make(Full, TEXT("MCUltra.Sun"), PF_A32B32G32R32F); /* a holds the depth in the sea: in half floats it had steps of a whole block */ { RDG_EVENT_SCOPE_STAT(G, MCUltraSun, "MCUltraSun"); auto* P = New(Full); P->Out = G.CreateUAV(SunT); if (!CVarSun.GetValueOnRenderThread()) P->RtRange = 0.0f; Go(TShaderMapRef<FMCUltraSunCS>(Map), TEXT("Sun"), Full, P); }
		FRDGTextureRef LightT, LightD;
		{
			RDG_EVENT_SCOPE_STAT(G, MCUltraLight, "MCUltraLight"); LightD = Make(Half, TEXT("MCUltra.Rays"));
			const int32 Spots = FMCUltraScene::LightDim.X * FMCUltraScene::LightDim.Y * FMCUltraScene::LightDim.Z * FMCUltraScene::LampsACell; const bool bNewSeen = !Seen.IsValid(); const FRDGBufferRef SeenB = bNewSeen ? G.CreateBuffer(FRDGBufferDesc::CreateStructuredDesc(4, Spots), TEXT("MCUltra.LampSeen")) : G.RegisterExternalBuffer(Seen); if (bNewSeen) Seen = G.ConvertToExternalBuffer(SeenB);
			if (bNewSeen) { AddClearUAVPass(G, G.CreateUAV(SeenB), 0u); } else { auto* Q = New(Half); Q->LampSeen = G.CreateUAV(SeenB); FComputeShaderUtils::AddPass(G, RDG_EVENT_NAME("Forget"), TShaderMapRef<FMCUltraForgetCS>(Map), Q, FIntVector(FMath::DivideAndRoundUp(Spots, 64), 1, 1)); }
			auto* P = New(Half); if (!bRebuild && !bStill && bPast && Light.Color && Light.Depth && Light.Color->GetDesc().Extent == Half && Light.Depth->GetDesc().Extent == Half) { P->HistoryOk = 1.0f; P->History = G.RegisterExternalTexture(Light.Color); P->HistoryDepth = G.RegisterExternalTexture(Light.Depth); } /* RaysNeeded */ P->LampSeen = G.CreateUAV(SeenB); P->Input2 = SunT; P->Out = G.CreateUAV(LightD); Go(TShaderMapRef<FMCUltraLightCS>(Map), TEXT("Rays"), Half, P); if (bRebuild) { LightT = LightD; Light = FMCUltraPast(); } else LightT = Over(TShaderMapRef<FMCUltraTemporalCS>(Map), TEXT("Smooth"), Light, LightD, LightD, Half);
			if (!bStill && !bRebuild) for (int32 i = 0; i < FMath::Clamp(CVarFilter.GetValueOnRenderThread(), 0, 6); ++i) { P = New(Half); P->Input = LightT; P->InputDepth = LightD; P->FilterStep = 1 << i; LightT = Make(Half, TEXT("MCUltra.Filter")); P->Out = G.CreateUAV(LightT); Go(TShaderMapRef<FMCUltraFilterCS>(Map), TEXT("Neighbours"), Half, P); }
		}
		FRDGTextureRef MirrorT = Black; if (CVarReflections.GetValueOnRenderThread() > 1)
		{
			RDG_EVENT_SCOPE_STAT(G, MCUltraMirror, "MCUltraMirror"); const FRDGTextureRef Raw = Make(Full, TEXT("MCUltra.Mirror")); auto* P = New(Full); P->Out = G.CreateUAV(Raw); Go(TShaderMapRef<FMCUltraMirrorCS>(Map), TEXT("Mirror"), Full, P);
			if (bRebuild) { MirrorT = Raw; Mirror = FMCUltraPast(); } else MirrorT = Over(TShaderMapRef<FMCUltraTemporalCS>(Map), TEXT("Smooth"), Mirror, Raw, Raw, Full); if (!bStill && !bRebuild) for (int32 i = 0; i < 2; ++i) { P = New(Full); P->Input = MirrorT; P->InputDepth = Raw; P->FilterStep = 1 << i; MirrorT = Make(Full, TEXT("MCUltra.MirrorFilter")); P->Out = G.CreateUAV(MirrorT); Go(TShaderMapRef<FMCUltraFilterCS>(Map), TEXT("Neighbours"), Full, P); }
		} else Mirror = FMCUltraPast();
		FRDGTextureRef AirT = Black, AirD = Black; if (CVarShafts.GetValueOnRenderThread() > 0 || CVarHalo.GetValueOnRenderThread() > 0 || CVarHeat.GetValueOnRenderThread() > 0)
		{
			RDG_EVENT_SCOPE_STAT(G, MCUltraAir, "MCUltraAir"); const FRDGTextureRef Raw = Make(HalfA, TEXT("MCUltra.Air")), Depth = Make(HalfA, TEXT("MCUltra.AirDepth")); auto* P = New(HalfA); P->Out = G.CreateUAV(Raw); P->Out2 = G.CreateUAV(Depth); Go(TShaderMapRef<FMCUltraAirCS>(Map), TEXT("Air"), HalfA, P); AirD = Depth; AirT = Over(TShaderMapRef<FMCUltraAirTemporalCS>(Map), TEXT("Smooth"), Air, Raw, Depth, HalfA);
		}
		FRDGTextureRef Last, Wet;
		{
			RDG_EVENT_SCOPE_STAT(G, MCUltraFinal, "MCUltraFinal"); const FRDGTextureRef SumT = Make(Full, TEXT("MCUltra.Sum"), PF_A32B32G32R32F); auto* P = New(Full); P->Input = LightT; P->InputDepth = LightD; P->Input2 = SunT; P->Input3 = MirrorT; P->Input4 = Targets[0].GetTexture(); P->FilterStep = Half.X << 16 | Half.Y; P->Out = G.CreateUAV(SumT); Go(TShaderMapRef<FMCUltraSumCS>(Map), TEXT("Sum"), Full, P);
			// the surface of stirred water: steps of 1/60 s, only while something moves in it
			const double Now = F.Now; FRDGTextureRef RippleT = nullptr; if (F.Fx.Stir.Num()) RippleStirred = Now; if (Now - RippleStirred < 13.0 && RippleStirred > 0.0)
			{
				if (Now - RippleLast > 0.5 || !RippleWas) { RippleT = Make(FIntPoint(512, 512), TEXT("MCUltra.Ripple"), PF_A32B32G32R32F); AddClearUAVPass(G, G.CreateUAV(RippleT), 0.0f); RippleClock = Now; } else RippleT = G.RegisterExternalTexture(RippleWas);
				for (int32 n = 0; n < 4 && RippleClock + 1.0 / 60.0 <= Now; ++n) { RippleClock += 1.0 / 60.0; auto* R = New(FIntPoint(512, 512)); R->Input = RippleT; RippleT = Make(FIntPoint(512, 512), TEXT("MCUltra.Ripple"), PF_A32B32G32R32F); R->Out = G.CreateUAV(RippleT); Go(TShaderMapRef<FMCUltraRippleCS>(Map), TEXT("Ripples"), FIntPoint(512, 512), R); } RippleClock = FMath::Max(RippleClock, Now - 1.0 / 30.0); RippleLast = Now; G.QueueTextureExtraction(RippleT, &RippleWas);
			}
			Last = Make(Full, TEXT("MCUltra.Last"), PF_A32B32G32R32F); Wet = Make(Full, TEXT("MCUltra.Wet"), PF_A32B32G32R32F); P = New(Full); P->Input = SumT; P->Input2 = AirT; P->Input3 = LightT; P->Input4 = LightD; P->InputDepth = AirD; P->FilterStep = HalfA.X << 16 | HalfA.Y; P->Out = G.CreateUAV(Last); P->Out2 = G.CreateUAV(Wet); if (RippleT) { P->Ripple = RippleT; P->Set8.W = 1.0f; } Go(TShaderMapRef<FMCUltraFinalCS>(Map), TEXT("Final"), Full, P);
			auto* O = G.AllocParameters<FMCUltraPixelShader::FParameters>(); Fill(&O->Common, Full); O->Common.SceneTextures = nullptr; O->Common.Input = Last; O->RenderTargets[0] = FRenderTargetBinding(Targets[0].GetTexture(), ERenderTargetLoadAction::ELoad); O->RenderTargets[1] = FRenderTargetBinding(ModelTarget, ERenderTargetLoadAction::ELoad);
			FPixelShaderUtils::AddFullscreenPass(G, Map, RDG_EVENT_NAME("Out"), TShaderMapRef<FMCUltraOutPS>(Map), O, Rect, TStaticBlendState<CW_RGB, BO_Add, BF_One, BF_Zero, BO_Add, BF_One, BF_Zero, CW_ALPHA, BO_Add, BF_One, BF_Zero, BO_Add, BF_One, BF_Zero>::GetRHI());
			if (CVarWater.GetValueOnRenderThread()) { O = G.AllocParameters<FMCUltraPixelShader::FParameters>(); Fill(&O->Common, Full); O->Common.SceneTextures = nullptr; O->Common.Input = Last; O->Common.Input2 = Wet; O->Common.VelocityTex = Black; if (Velocity && NormalTarget && ColorTarget) { O->RenderTargets[0] = FRenderTargetBinding(Velocity, ERenderTargetLoadAction::ELoad); O->RenderTargets[1] = FRenderTargetBinding(NormalTarget, ERenderTargetLoadAction::ELoad); O->RenderTargets[2] = FRenderTargetBinding(ModelTarget, ERenderTargetLoadAction::ELoad); O->RenderTargets[3] = FRenderTargetBinding(ColorTarget, ERenderTargetLoadAction::ELoad); } else if (Velocity) O->RenderTargets[0] = FRenderTargetBinding(Velocity, ERenderTargetLoadAction::ELoad); if (Velocity) FPixelShaderUtils::AddFullscreenPass(G, Map, RDG_EVENT_NAME("WaterMoves"), TShaderMapRef<FMCUltraMovedPS>(Map), O, Rect);
				O = G.AllocParameters<FMCUltraPixelShader::FParameters>(); Fill(&O->Common, Full); O->Common.SceneTextures = nullptr; O->Common.Input = Last; O->Common.Input2 = Wet; O->RenderTargets.DepthStencil = FDepthStencilBinding(Targets.DepthStencil.GetTexture(), ERenderTargetLoadAction::ELoad, ERenderTargetLoadAction::ELoad, FExclusiveDepthStencil::DepthWrite_StencilWrite); FPixelShaderUtils::AddFullscreenPass(G, Map, RDG_EVENT_NAME("WaterDepth"), TShaderMapRef<FMCUltraDepthPS>(Map), O, Rect, nullptr, nullptr, TStaticDepthStencilState<true, CF_Always>::GetRHI()); }
		}
		Falling[0] = Falling[1] = nullptr; if (CVarMotes.GetValueOnRenderThread() || CVarGlare.GetValueOnRenderThread() > 0.0f) // small things in the air, over everything
		{
			RDG_EVENT_SCOPE_STAT(G, MCUltraMotes, "MCUltraMotes"); auto* P = New(Full); const int32 NumPuffs = P->Num.W, All = P->MoteNum.X + NumPuffs + 6; TArray<FVector4f> Data; Data.SetNumZeroed(FMath::Max(3, NumPuffs * 3)); for (int32 i = 0; i < NumPuffs; ++i) { const auto& U = F.Fx.Puffs[i]; Data[i * 3] = FVector4f(FVector3f(U.At - FVector(World.Origin)), U.Size); Data[i * 3 + 1] = FVector4f(U.Color.R, U.Color.G, U.Color.B, U.Color.A); Data[i * 3 + 2] = FVector4f(U.Axis, U.Kind + FMath::Clamp(U.Seed, 0.0f, 0.99f)); }
			P->Puffs = G.CreateSRV(CreateStructuredBuffer(G, TEXT("MCUltra.Puffs"), 16, Data.Num(), Data.GetData(), Data.Num() * 16)); const FRDGBufferRef Made = G.CreateBuffer(FRDGBufferDesc::CreateStructuredDesc(16, All * 3), TEXT("MCUltra.Motes")); P->MoteOut = G.CreateUAV(Made); FComputeShaderUtils::AddPass(G, RDG_EVENT_NAME("Motes"), TShaderMapRef<FMCUltraMoteCS>(Map), P, FIntVector(FMath::DivideAndRoundUp(All, 64), 1, 1));
			auto* O = G.AllocParameters<FMCUltraPixelShader::FParameters>(); Fill(&O->Common, Full); O->Common.SceneTextures = nullptr; O->Common.Input = Last; O->Common.Motes = G.CreateSRV(Made); Falling[0] = O; FallingNum[0] = All; FallingFrom = Full; FallingFrame = GFrameNumberRenderThread; // drawn in Fall
		}
		if (F.Dimension == 0 && !F.Medium && (F.Fx.Air[0].X > 0.01f || F.Fx.Air[0].Y > 0.01f || F.Fx.Air[0].Z > 0.01f || F.Fx.Air[2].W > 0.01f)) // rain, snow, dust
		{
			RDG_EVENT_SCOPE_STAT(G, MCUltraWeather, "MCUltraWeather"); auto* P = New(Full); const int32 All = P->AirNum.X + P->AirNum.X / 8 + P->AirNum.Y + P->AirNum.Z + P->AirNum.W; if (All > 0)
			{
				const FRDGBufferRef Made = G.CreateBuffer(FRDGBufferDesc::CreateStructuredDesc(16, All * 3), TEXT("MCUltra.Weather")); P->MoteOut = G.CreateUAV(Made); FComputeShaderUtils::AddPass(G, RDG_EVENT_NAME("Weather"), TShaderMapRef<FMCUltraWeatherCS>(Map), P, FIntVector(FMath::DivideAndRoundUp(All, 64), 1, 1));
				auto* O = G.AllocParameters<FMCUltraPixelShader::FParameters>(); Fill(&O->Common, Full); O->Common.SceneTextures = nullptr; O->Common.Input = Last; O->Common.Motes = G.CreateSRV(Made); Falling[1] = O; FallingNum[1] = All; FallingFrom = Full; FallingFrame = GFrameNumberRenderThread; // drawn in Fall, after the picture has been made large
			}
		}
		WasToClip = View.ViewMatrices.GetTranslatedViewProjectionMatrix(); WasEye = Eye; WasTurn = View.ViewRotation; WasFrame = GFrameNumberRenderThread; WasPath = Path;
	}
};
static bool GSeesGlass = true; static double GGlassLast = 0.0; void MCUltra_SeesGlass(bool b) { if (b) GGlassLast = FPlatformTime::Seconds(); GSeesGlass = b || FPlatformTime::Seconds() - GGlassLast < 4.0; }
bool MCUltra_GlassNear() { return GSeesGlass; }
static bool GUltraWants = false; static TSharedPtr<FMCUltraExtension, ESPMode::ThreadSafe> GUltra; static TArray<TWeakPtr<FMCUltraTerrain, ESPMode::ThreadSafe>> GUltraTerrains; // render thread: also those that came before ULTRA was switched on

void MCUltra_Register(const TSharedPtr<FMCUltraTerrain, ESPMode::ThreadSafe>& T) { for (const auto& W : GUltraTerrains) if (W.Pin() == T) return; GUltraTerrains.Add(T); }
bool MCUltra_WantsModels() { return GUltraWants; }
static uint32 Pack16(float F) { return (uint32)FMath::Clamp(FMath::RoundToInt32((F + 16.0f) * 2048.0f), 0, 65535); }
void MCUltra_ModelsGone(const void* From) { if (GUltra) GUltra->World.Moving.Remove(From); }
static uint32 PackSheet(const FVector2f& T) { return T.X < 0 ? ~0u : (uint32)FMath::Clamp(FMath::RoundToInt32(T.X * 16.0f), 0, 65534) | (uint32)FMath::Clamp(FMath::RoundToInt32(T.Y * 16.0f), 0, 65535) << 16; } // sixteenths of a texel; all bits: no picture
void MCUltra_Models(const void* From, const FVector& O, const TArray<FMCGpuModelVertex>& Fixed, const TArray<FMCGpuModelPart>& Parts, const TArray<FMCGpuModelVertex>& Fresh, const TArray<FUintVector2>& Quads, const TArray<FMCRayDraw>& Lit, const TArray<FMCGpuModelVertex>& Cut)
{
	if (!GUltra) return; FMCUltraScene::FSmall& W = GUltra->World.Moving.FindOrAdd(From); W.Pos.Reset(); W.Verts.Reset(); W.bNew = true; const FVector Eye = GUltra->WasEye, B(FMath::FloorToDouble(Eye.X / 100.0), FMath::FloorToDouble(Eye.Y / 100.0), FMath::FloorToDouble(Eye.Z / 100.0)); W.Base = FIntVector((int32)B.X, (int32)B.Y, (int32)B.Z); const FVector3f Off = FVector3f(O / 100.0 - B);
	for (const FMCRayDraw& Range : Lit) for (int32 i = Range.First; i < Range.First + Range.Num; ++i)
	{
		const FUintVector2& Q = Quads[i]; const int32 First = Q.X & 0x7fffffff; const bool bFresh = Q.X >> 31; if (bFresh ? !Fresh.IsValidIndex(First + 3) || (Fresh[First].Light >> 23 & 5) : !Parts.IsValidIndex(Q.Y) || !Fixed.IsValidIndex(First + 3) || Parts[Q.Y].Lift != 0.0f || (Parts[Q.Y].Pad & 256)) continue; // no layers over the skin, no hats with holes in them: the box of an empty hat kept all light from the head
		const auto Put = [&](int32 k) { if (bFresh) return Fresh[First + k].P * 0.01f + Off; const FMCGpuModelPart& M = Parts[Q.Y]; const FVector4f V(Fixed[First + k].P, 1.0f); return FVector3f(Dot4(M.X, V), Dot4(M.Y, V), Dot4(M.Z, V)) * 0.01f + Off; }; const FVector3f A = Put(0); if (A.SizeSquared() > 64.0f * 64.0f) continue;
		const uint32 Tint = bFresh ? Fresh[First].Color : Parts[Q.Y].Tint, Light = bFresh ? Fresh[First].Light & 0xffff : Parts[Q.Y].Light & 0xffff, Hue = bFresh ? (Fresh[First].Light >> 16) & 127 : Parts[Q.Y].Pad & 127;
		for (int32 k = 0; k < 4; ++k) { const FVector3f P = k ? Put(k) : A, D = P - A; W.Pos.Add(P); FMCGpuVertex& G = W.Verts.AddDefaulted_GetRef(); G.PosXY = Pack16(D.X) | Pack16(D.Z) << 16; G.PosZLight = Pack16(D.Y) | Light << 16; G.Color = (Tint & 0xffffff) | (255u - Hue) << 24; const FVector2f Uv = bFresh ? Fresh[First + k].UV : Fixed[First + k].UV; G.UV = Range.Sheet.Z > 0 ? PackSheet(FVector2f(Range.Sheet.X + FMath::Clamp(Uv.X, 0.0f, 1.0f) * Range.Sheet.Z, Range.Sheet.Y + FMath::Clamp(Uv.Y, 0.0f, 1.0f) * Range.Sheet.W)) : ~0u; }
	}
	for (int32 i = 0; i + 3 < Cut.Num() && W.Pos.Num() < 4 * 60000; i += 4) // pictures with holes (dropped items), cut out along their pixels
	{
		const FVector3f A = Cut[i].P * 0.01f + Off; if (A.SizeSquared() > 48.0f * 48.0f) continue; for (int32 k = 0; k < 4; ++k) { const FMCGpuModelVertex& V = Cut[i + k]; const FVector3f P = V.P * 0.01f + Off, D = P - A; W.Pos.Add(P); FMCGpuVertex& G = W.Verts.AddDefaulted_GetRef(); G.PosXY = Pack16(D.X) | Pack16(D.Z) << 16; G.PosZLight = Pack16(D.Y) | (V.Light & 0xffff) << 16; G.Color = (V.Color & 0xffffff) | (255u - ((V.Light >> 16) & 127)) << 24; G.UV = PackSheet(V.UV); }
	}
	W.NumSolid = W.Pos.Num() / 4;
}
void MCUltra_Me(const FVector& O, const TArray<FMCGpuModelVertex>& Q)
{
	if (!GUltra) return; FMCUltraScene::FSmall& W = GUltra->World.Me; W.Pos.Reset(); W.Verts.Reset(); W.bNew = true; const FVector Eye = GUltra->WasEye, B(FMath::FloorToDouble(Eye.X / 100.0), FMath::FloorToDouble(Eye.Y / 100.0), FMath::FloorToDouble(Eye.Z / 100.0)); W.Base = FIntVector((int32)B.X, (int32)B.Y, (int32)B.Z); const FVector3f Off = FVector3f(O / 100.0 - B);
	for (int32 i = 0; i + 3 < Q.Num(); i += 4) { const FVector3f A = Q[i].P * 0.01f + Off; if (A.SizeSquared() > 400.0f) continue; for (int32 k = 0; k < 4; ++k) { const FMCGpuModelVertex& V = Q[i + k]; const FVector3f P = V.P * 0.01f + Off, D = P - A; W.Pos.Add(P); FMCGpuVertex& G = W.Verts.AddDefaulted_GetRef(); G.PosXY = Pack16(D.X) | Pack16(D.Z) << 16; G.PosZLight = Pack16(D.Y) | (V.Light & 0xffff) << 16; G.Color = (V.Color & 0xffffff) | (255u - ((V.Light >> 16) & 127)) << 24; G.UV = PackSheet(V.UV); } } W.NumSolid = W.Pos.Num() / 4;
}
void MCUltra_Near(FIntVector Base, TArray<FMCUltraCorner>&& Quads, int32 NumSolid)
{
	if (!GUltra) return; ENQUEUE_RENDER_COMMAND(MCUltraNear)([U = GUltra, Base, Quads = MoveTemp(Quads), NumSolid](FRHICommandListImmediate&)
	{
		FMCUltraScene::FSmall& W = U->World.Near; W.Base = Base; W.NumSolid = NumSolid; W.bNew = true; W.Pos.Reset(Quads.Num()); W.Verts.Reset(Quads.Num());
		for (int32 i = 0; i < Quads.Num(); ++i) { const FMCUltraCorner& C = Quads[i]; const FVector3f D = C.P - Quads[i & ~3].P; W.Pos.Add(C.P); FMCGpuVertex& G = W.Verts.AddDefaulted_GetRef(); G.PosXY = Pack16(D.X) | Pack16(D.Z) << 16; G.PosZLight = Pack16(D.Y) | (uint32)C.Block << 16 | (uint32)C.Sky << 24; G.UV = i / 4 < NumSolid ? PackSheet(C.UV) : (uint32)FMath::Clamp(FMath::RoundToInt32(C.UV.X * 16.0f), 0, 65535) | (uint32)FMath::Clamp(FMath::RoundToInt32(C.UV.Y * 16.0f), 0, 65535) << 16; G.Color = (uint32)C.Tint.R | (uint32)C.Tint.G << 8 | (uint32)C.Tint.B << 16 | (255u - FMath::Min<uint32>(C.Hue, 127)) << 24; }
	});
}
void MCUltra_Shines(FIntVector Base, TArray<FMCUltraShine>&& Lamps)
{
	if (!GUltra) return; ENQUEUE_RENDER_COMMAND(MCUltraShines)([U = GUltra, Base, Lamps = MoveTemp(Lamps)](FRHICommandListImmediate&) { TArray<FMCUltraLight> L; L.Reserve(Lamps.Num()); for (const FMCUltraShine& S : Lamps) L.Add({ FVector4f(S.At, S.Level), FVector4f(S.Hue.R, S.Hue.G, S.Hue.B, 0.0f), FVector4f(S.Half, (float)S.Alive) }); U->World.NearShines(Base, MoveTemp(L)); });
}
static void MakeUltra() { if (!GUltra) GUltra = FSceneViewExtensions::NewExtension<FMCUltraExtension>(); }

void MCUltra_Frame(const FMCUltraFrame& F)
{
	if (!F.bOn && !GUltra) return; MakeUltra(); const bool bWas = GUltra->bOn; GUltra->bOn = F.bOn; if (!F.bOn && !bWas) return;
	ENQUEUE_RENDER_COMMAND(MCUltraFrame)([U = GUltra, F](FRHICommandListImmediate&) { GUltraWants = F.bOn; U->Frame = F; U->World.Terrains = GUltraTerrains; if (!F.bOn) { U->World.Clear(); U->Light = U->Mirror = U->Air = FMCUltraPast(); FScopeLock L(&U->Lock); U->Told = FMCUltraStats(); } });
}
void MCUltra_Textures(UTexture2D* Atlas, UTexture2D* Classes, UTexture2D* Relief)
{
	if (!Atlas || !Classes || !MCUltra_Supported()) return; MakeUltra(); ENQUEUE_RENDER_COMMAND(MCUltraTextures)([U = GUltra, A = Atlas->GetResource(), C = Classes->GetResource(), Md = MCLit_Made()->GetResource(), Rl = Relief ? Relief->GetResource() : nullptr](FRHICommandListImmediate&) { U->ReliefTex = Rl ? Rl->TextureRHI : nullptr; U->MadeTex = Md ? Md->TextureRHI : nullptr; U->Atlas = A ? A->TextureRHI : nullptr; U->Classes = C ? C->TextureRHI : nullptr; });
}
FMCUltraStats MCUltra_Stats() { if (!GUltra) return {}; FScopeLock L(&GUltra->Lock); const FMCUltraStats S = GUltra->Told; GUltra->Told.WorstMs = GUltra->Told.WorstTake = GUltra->Told.WorstBuild = 0; return S; }
void MCUltra_Release() { if (GUltra) { GUltra->bOn = false; ENQUEUE_RENDER_COMMAND(MCUltraRelease)([U = GUltra](FRHICommandListImmediate&) { U->World.Clear(); U->Light = U->Mirror = U->Air = FMCUltraPast(); U->Atlas.SafeRelease(); U->MadeTex.SafeRelease(); U->ReliefTex.SafeRelease(); U->Classes.SafeRelease(); GUltraTerrains.Empty(); GMCUltraTables.Reset(); }); GUltra.Reset(); } }

// ---- the atlas ----
UTexture2D* MCUltra_Rain() // 128 x 128 cells of 4 blocks: R rain falls here, G snow, B open sea, A swamp
{
	if (!GRain) { GRain = UTexture2D::CreateTransient(128, 128, PF_B8G8R8A8, TEXT("MCUltraRain")); GRain->SRGB = false; GRain->Filter = TF_Nearest; GRain->NeverStream = true; GRain->AddToRoot(); FTexture2DMipMap& M = GRain->GetPlatformData()->Mips[0]; { FColor* C = (FColor*)M.BulkData.Lock(LOCK_READ_WRITE); for (int32 i = 0; i < 128 * 128; ++i) C[i] = FColor(255, 0, 0, 0); } M.BulkData.Unlock(); GRain->UpdateResource(); } return GRain;
}
UTexture2D* MCUltra_Sheet() { if (!GSheet) { GSheet = UTexture2D::CreateTransient(GMCSheetW, GMCSheetH, PF_B8G8R8A8, TEXT("MCUltraSheet")); GSheet->SRGB = false; GSheet->Filter = TF_Nearest; GSheet->NeverStream = true; GSheet->AddToRoot(); FTexture2DMipMap& M = GSheet->GetPlatformData()->Mips[0]; FMemory::Memzero(M.BulkData.Lock(LOCK_READ_WRITE), (int64)GMCSheetW * GMCSheetH * 4); M.BulkData.Unlock(); GSheet->UpdateResource(); } return GSheet; }
static UTexture2D* GReady = nullptr;
UTexture2D* MCUltra_Ready() // R8, 128 x 128 chunks, 255 = the rays have the water of this chunk; everywhere else the water of the realistic look is drawn (far away, and near by while the world is still coming in)
{
	if (!GReady) { GReady = UTexture2D::CreateTransient(128, 128, PF_G8, TEXT("MCUltraReady")); GReady->SRGB = false; GReady->Filter = TF_Nearest; GReady->NeverStream = true; GReady->AddToRoot(); FTexture2DMipMap& M = GReady->GetPlatformData()->Mips[0]; FMemory::Memset(M.BulkData.Lock(LOCK_READ_WRITE), 0, 128 * 128); M.BulkData.Unlock(); GReady->UpdateResource(); } return GReady;
}
static void SendReady(FRHICommandListImmediate& R, FMCUltraScene& World, bool bGone) // render thread
{
	static TArray<uint8> Was; TArray<uint8> Now; Now.SetNumZeroed(128 * 128); if (!bGone) World.WaterColumns(Now); if (Was == Now) return; const FTextureResource* T = GReady ? GReady->GetResource() : nullptr; if (!T || !T->TextureRHI) return;
	R.UpdateTexture2D(T->TextureRHI, 0, FUpdateTextureRegion2D(0, 0, 0, 0, 128, 128), 128, Now.GetData()); Was = MoveTemp(Now);
}
static UTexture2D* Blank(int32 W, int32 H, EPixelFormat Format, const TCHAR* Name) // a texture the game writes into, all zero at first
{
	UTexture2D* T = UTexture2D::CreateTransient(W, H, Format, Name); T->SRGB = false; if (Format == PF_A32B32G32R32F) T->CompressionSettings = TC_HDR; T->Filter = TF_Nearest; T->NeverStream = true; T->AddToRoot(); FTexture2DMipMap& M = T->GetPlatformData()->Mips[0]; FMemory::Memset(M.BulkData.Lock(LOCK_READ_WRITE), 0, (SIZE_T)W * H * GPixelFormats[Format].BlockBytes); M.BulkData.Unlock(); T->UpdateResource(); MCMat::Drop(T); return T;
}
static void Write(UTexture2D* T, int32 X, int32 Y, int32 W, int32 H, const void* From, int32 Pitch, int32 Each) // From: the first texel of the piece in the whole map
{
	auto* R = new FUpdateTextureRegion2D(X, Y, 0, 0, W, H); uint8* Copy = (uint8*)FMemory::Malloc(W * Each * H); for (int32 y = 0; y < H; ++y) FMemory::Memcpy(Copy + y * W * Each, (const uint8*)From + y * Pitch, W * Each); T->UpdateTextureRegions(0, 1, R, W * Each, Each, Copy, [](uint8* D, const FUpdateTextureRegion2D* Q) { FMemory::Free(D); delete Q; });
}
UTexture2D* MCUltra_Tracks() { static UTexture2D* T = Blank(2048, 2048, PF_B8G8R8A8, TEXT("MCUltraTracks")); return T; } // 64 x 64 blocks round the camera at 32 pixels a block. R: how deep the track is, G: height in blocks & 255, B: what was pushed up there
void MCUltra_TrackTile(const FColor* Map, int32 X, int32 Y) { Write(MCUltra_Tracks(), X * 64, Y * 64, 64, 64, Map + (Y * 2048 + X) * 64, 2048 * 4, 4); } // two by two blocks of it have changed
UTexture2D* MCUltra_Loose() { static UTexture2D* T = Blank(128, 288, PF_A32B32G32R32F, TEXT("MCUltraLoose")); return T; } // the loose leaves (MCUltraPile.ush)
void MCUltra_LooseRow(const FVector4f* Map, int32 Row) { for (int32 k = 0; k < 3; ++k) Write(MCUltra_Loose(), 0, Row + k * 96, 128, 1, Map + (Row + k * 96) * 128, 0, 16); }
UTexture2D* MCUltra_Open() // RGBA8, 128 x 128, a cell a block (MCUltra.ush MCOpenSky)
{
	UTexture2D*& T = GOpen; if (!T) { T = UTexture2D::CreateTransient(128, 128, PF_B8G8R8A8, TEXT("MCUltraOpen")); T->SRGB = false; T->Filter = TF_Nearest; T->NeverStream = true; T->AddToRoot(); FTexture2DMipMap& M = T->GetPlatformData()->Mips[0]; FMemory::Memset(M.BulkData.Lock(LOCK_READ_WRITE), 0, 128 * 128 * 4); M.BulkData.Unlock(); T->UpdateResource(); } return T;
}
void MCUltra_OpenRows(const FColor* Map, int32 Row, int32 Rows)
{
	auto* R = new FUpdateTextureRegion2D(0, Row, 0, 0, 128, Rows); uint8* Copy = (uint8*)FMemory::Malloc(128 * 4 * Rows); FMemory::Memcpy(Copy, Map + Row * 128, 128 * 4 * Rows); MCUltra_Open()->UpdateTextureRegions(0, 1, R, 128 * 4, 4, Copy, [](uint8* D, const FUpdateTextureRegion2D* Q) { FMemory::Free(D); delete Q; });
}
static UTexture2D* GLitter = nullptr;
UTexture2D* MCUltra_Litter() // RGBA8, 128 x 128, a cell a block: R how many leaves lie there, G height of the ground & 255, B their sort (MCUltra.ush MCLeaves)
{
	if (!GLitter) { GLitter = UTexture2D::CreateTransient(128, 128, PF_B8G8R8A8, TEXT("MCUltraLitter")); GLitter->SRGB = false; GLitter->Filter = TF_Nearest; GLitter->NeverStream = true; GLitter->AddToRoot(); FTexture2DMipMap& M = GLitter->GetPlatformData()->Mips[0]; FMemory::Memzero(M.BulkData.Lock(LOCK_READ_WRITE), 128 * 128 * 4); M.BulkData.Unlock(); GLitter->UpdateResource(); } return GLitter;
}
void MCUltra_LitterRows(const FColor* Map, int32 Row, int32 Rows)
{
	auto* R = new FUpdateTextureRegion2D(0, Row, 0, 0, 128, Rows); uint8* Copy = (uint8*)FMemory::Malloc(128 * 4 * Rows); FMemory::Memcpy(Copy, Map + Row * 128, 128 * 4 * Rows); MCUltra_Litter()->UpdateTextureRegions(0, 1, R, 128 * 4, 4, Copy, [](uint8* D, const FUpdateTextureRegion2D* Q) { FMemory::Free(D); delete Q; });
}
UTexture2D* MCUltra_PileMap() // RGBA8, 128 x 128, a cell a block (MCUltraPile.ush)
{
	if (!GPileMap) { GPileMap = UTexture2D::CreateTransient(128, 128, PF_B8G8R8A8, TEXT("MCUltraPiles")); GPileMap->SRGB = false; GPileMap->Filter = TF_Nearest; GPileMap->NeverStream = true; GPileMap->AddToRoot(); FTexture2DMipMap& M = GPileMap->GetPlatformData()->Mips[0]; FMemory::Memzero(M.BulkData.Lock(LOCK_READ_WRITE), 128 * 128 * 4); M.BulkData.Unlock(); GPileMap->UpdateResource(); } return GPileMap;
}
void MCUltra_PileRows(const FColor* Map, int32 Row, int32 Rows)
{
	auto* R = new FUpdateTextureRegion2D(0, Row, 0, 0, 128, Rows); uint8* Copy = (uint8*)FMemory::Malloc(128 * 4 * Rows); FMemory::Memcpy(Copy, Map + Row * 128, 128 * 4 * Rows); MCUltra_PileMap()->UpdateTextureRegions(0, 1, R, 128 * 4, 4, Copy, [](uint8* D, const FUpdateTextureRegion2D* Q) { FMemory::Free(D); delete Q; });
}
void MCUltra_RainMap(TArray<FColor>&& Cells)
{
	if (Cells.Num() != 128 * 128) return; static FUpdateTextureRegion2D All(0, 0, 0, 0, 128, 128); uint8* Copy = (uint8*)FMemory::Malloc(Cells.Num() * 4); FMemory::Memcpy(Copy, Cells.GetData(), Cells.Num() * 4); MCUltra_Rain()->UpdateTextureRegions(0, 1, &All, 128 * 4, 4, Copy, [](uint8* D, const FUpdateTextureRegion2D*) { FMemory::Free(D); });
}

UTexture2D* MCUltra_Tables(const TArray<FMCLitRect>& Sprites, const TArray<FColor>& Px, int32 AW, int32 AH)
{
	TSharedPtr<FMCUltraTables, ESPMode::ThreadSafe> T = MakeShared<FMCUltraTables, ESPMode::ThreadSafe>(); T->W = AW; T->H = AH; const int32 TW = AW / 16, TH = AH / 16; T->Tile.SetNumZeroed(TW * TH); T->Alive.SetNumZeroed(TW * TH); TArray<FColor> Table; Table.Init(FMCLitSprite().Pack(), TW * TH);
	for (const FMCLitRect& S : Sprites)
	{
		FMCLitSprite M = MCLit_Sprite(S.Name); M.bBig = S.W != 16 || S.H != 16; const FString& N = S.Name; const auto Has = [&N](std::initializer_list<const TCHAR*> L) { for (const TCHAR* X : L) if (N.Contains(X)) return true; return false; };
		const bool bBlock = Has({ TEXT("azalea_side"), TEXT("azalea_top"), TEXT("block"), TEXT("stem"), TEXT("hanging_roots_"), TEXT("mangrove_roots"), TEXT("muddy"), TEXT("dead_bush_") }) && !Has({ TEXT("melon_stem"), TEXT("pumpkin_stem"), TEXT("bamboo_stem") }); int32 Way = 0;
		if (M.Kind == EMCLitKind::Leaves) Way = Has({ TEXT("vine"), TEXT("lichen") }) ? 4 : 1; else if (Has({ TEXT("carrots"), TEXT("potatoes"), TEXT("beetroots"), TEXT("wheat_stage"), TEXT("melon_stem"), TEXT("pumpkin_stem"), TEXT("torchflower_crop"), TEXT("pitcher_crop") })) Way = 5; else if (Has({ TEXT("sugar_cane"), TEXT("kelp"), TEXT("bamboo_stalk"), TEXT("twisting_vines"), TEXT("weeping_vines"), TEXT("hanging_moss"), TEXT("dripleaf_stem") })) Way = 4; // stand on each other: all move alike
		else if (M.Kind == EMCLitKind::Plant || Has({ TEXT("torchflower"), TEXT("sweet_berry"), TEXT("lilac"), TEXT("peony"), TEXT("sunflower"), TEXT("large_fern"), TEXT("dry_grass"), TEXT("eyeblossom") })) Way = N.EndsWith(TEXT("_top")) || N.EndsWith(TEXT("_front")) || N.EndsWith(TEXT("_back")) ? 3 : 2;
		const uint8 Alive = M.Glow < 0.3f ? 0 : M.Kind == EMCLitKind::Lava || N == TEXT("magma") ? 3 : Has({ TEXT("redstone") }) ? 6 : Has({ TEXT("sea_lantern"), TEXT("end_rod") }) ? 0 : Has({ TEXT("jack_o_lantern"), TEXT("torch"), TEXT("candle") }) ? 1 : Has({ TEXT("lantern") }) ? 5 : Has({ TEXT("fire"), TEXT("front_on") }) && !Has({ TEXT("vault"), TEXT("firefly") }) ? 2 : Has({ TEXT("portal"), TEXT("crying"), TEXT("anchor"), TEXT("vault"), TEXT("awake"), TEXT("bloom"), TEXT("emissive"), TEXT("beacon") }) ? 4 : 0;
		if (bBlock) Way = 0; if (Way && M.Kind != EMCLitKind::Leaves) { M.Kind = EMCLitKind::Plant; M.Relief = 0; M.Metal = 0; } if (Way == 0 && (M.Kind == EMCLitKind::Plant)) Way = 0; FColor K = M.Pack(); if (M.Kind == EMCLitKind::Leaves || M.Kind == EMCLitKind::Plant) K.B = (uint8)((K.B & 0x0f) | Way << 4);
		for (int32 y = S.Y / 16; y < FMath::Min(TH, FMath::DivideAndRoundUp(S.Y + S.H, 16)); ++y) for (int32 x = S.X / 16; x < FMath::Min(TW, FMath::DivideAndRoundUp(S.X + S.W, 16)); ++x)
		{
			bool bHole = false; for (int32 b = 0; b < 16 && !bHole; ++b) for (int32 a = 0; a < 16; ++a) { const int32 X = x * 16 + a, Y = y * 16 + b; if (X >= S.X && X < S.X + S.W && Y >= S.Y && Y < S.Y + S.H && Px[Y * AW + X].A < 128) { bHole = true; break; } }
			T->Tile[y * TW + x] = (uint8)((bHole ? 1 : 0) | (M.Glow >= 0.3f ? 2 : 0) | (M.Kind == EMCLitKind::Lava ? 4 : 0) | Way << 4); T->Alive[y * TW + x] = Alive; Table[(TH - 1 - y) * TW + x] = K;
		}
	}
	UTexture2D* C = UTexture2D::CreateTransient(TW, TH, PF_B8G8R8A8, TEXT("MCUltraClasses")); C->SRGB = false; C->Filter = TF_Nearest; C->NeverStream = true; C->AddToRoot(); FTexture2DMipMap& M = C->GetPlatformData()->Mips[0]; FMemory::Memcpy(M.BulkData.Lock(LOCK_READ_WRITE), Table.GetData(), Table.Num() * 4); M.BulkData.Unlock(); C->UpdateResource(); MCMat::Drop(C);
	ENQUEUE_RENDER_COMMAND(MCUltraTables)([T](FRHICommandListImmediate&) { GMCUltraTables = T; }); return C;
}
