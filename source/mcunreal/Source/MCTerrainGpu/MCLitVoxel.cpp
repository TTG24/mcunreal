// MCLitVoxel.cpp: see MCLitVoxel.h.
#include "MCLitVoxel.h"

#include "DataDrivenShaderPlatformInfo.h"
#include "GlobalShader.h"
#include "HAL/IConsoleManager.h"
#include "PixelShaderUtils.h"
#include "RenderGraphUtils.h"
#include "RenderTargetPool.h"
#include "SceneRenderTargetParameters.h"
#include "SceneTexturesConfig.h"
#include "SceneView.h"
#include "SceneViewExtension.h"
#include "SystemTextures.h"
#include "FXRenderingUtils.h"

DECLARE_GPU_STAT(MCLitVoxels);
static TAutoConsoleVariable<int32> CVarSteps(TEXT("mc.lit.voxelsteps"), 40, TEXT("voxels a ray passes at most"), ECVF_RenderThreadSafe);
static TAutoConsoleVariable<int32> CVarFilter(TEXT("mc.lit.voxelfilter"), 3, TEXT("passes of smoothing over the neighbours"), ECVF_RenderThreadSafe);

class FMCLitVoxelShader : public FGlobalShader
{
public:
	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_STRUCT_REF(FViewUniformShaderParameters, View)
		SHADER_PARAMETER_RDG_UNIFORM_BUFFER(FSceneTextureUniformParameters, SceneTextures)
		SHADER_PARAMETER_TEXTURE(Texture3D<float4>, VoxColor)
		SHADER_PARAMETER_TEXTURE(Texture3D<float4>, VoxLight)
		SHADER_PARAMETER(FVector3f, VoxOrigin)
		SHADER_PARAMETER(FVector3f, VoxSize)
		SHADER_PARAMETER(FIntVector, VoxShift)
		SHADER_PARAMETER(FVector4f, VoxSun)
		SHADER_PARAMETER(FVector3f, VoxSunColor)
		SHADER_PARAMETER(FVector3f, VoxZenith)
		SHADER_PARAMETER(FVector3f, VoxHorizon)
		SHADER_PARAMETER(FVector4f, VoxSet)
		SHADER_PARAMETER(FVector4f, VoxGlow)
		SHADER_PARAMETER(FVector2f, HalfSize)
		SHADER_PARAMETER(FVector4f, ViewRect)
		SHADER_PARAMETER(FMatrix44f, PrevToClip)
		SHADER_PARAMETER(float, HistoryOk)
		SHADER_PARAMETER(int32, FilterStep)
		SHADER_PARAMETER_RDG_TEXTURE(Texture2D<float4>, Input)
		SHADER_PARAMETER_RDG_TEXTURE(Texture2D<float4>, History)
		SHADER_PARAMETER_RDG_TEXTURE(Texture2D<float4>, InputDepth)
		SHADER_PARAMETER_RDG_TEXTURE(Texture2D<float4>, VelocityTex)
		SHADER_PARAMETER_RDG_TEXTURE_UAV(RWTexture2D<float4>, Out)
		SHADER_PARAMETER_RDG_TEXTURE_UAV(RWTexture2D<float4>, OutN)
	END_SHADER_PARAMETER_STRUCT()
	FMCLitVoxelShader() = default;
	FMCLitVoxelShader(const ShaderMetaType::CompiledShaderInitializerType& I) : FGlobalShader(I) {}
	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& P) { return IsFeatureLevelSupported(P.Platform, ERHIFeatureLevel::SM5); }
};
class FMCLitTraceCS : public FMCLitVoxelShader { public: DECLARE_GLOBAL_SHADER(FMCLitTraceCS); SHADER_USE_PARAMETER_STRUCT(FMCLitTraceCS, FMCLitVoxelShader); };
class FMCLitTemporalCS : public FMCLitVoxelShader { public: DECLARE_GLOBAL_SHADER(FMCLitTemporalCS); SHADER_USE_PARAMETER_STRUCT(FMCLitTemporalCS, FMCLitVoxelShader); };
class FMCLitFilterCS : public FMCLitVoxelShader { public: DECLARE_GLOBAL_SHADER(FMCLitFilterCS); SHADER_USE_PARAMETER_STRUCT(FMCLitFilterCS, FMCLitVoxelShader); };
class FMCLitAddPS : public FGlobalShader
{
public:
	DECLARE_GLOBAL_SHADER(FMCLitAddPS); SHADER_USE_PARAMETER_STRUCT(FMCLitAddPS, FGlobalShader);
	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_STRUCT_INCLUDE(FMCLitVoxelShader::FParameters, Common)
		RENDER_TARGET_BINDING_SLOTS()
	END_SHADER_PARAMETER_STRUCT()
	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& P) { return IsFeatureLevelSupported(P.Platform, ERHIFeatureLevel::SM5); }
};
IMPLEMENT_GLOBAL_SHADER(FMCLitTraceCS, "/MCTerrain/MCLitVoxel.usf", "TraceCS", SF_Compute);
IMPLEMENT_GLOBAL_SHADER(FMCLitTemporalCS, "/MCTerrain/MCLitVoxel.usf", "TemporalCS", SF_Compute);
IMPLEMENT_GLOBAL_SHADER(FMCLitFilterCS, "/MCTerrain/MCLitVoxel.usf", "FilterCS", SF_Compute);
IMPLEMENT_GLOBAL_SHADER(FMCLitAddPS, "/MCTerrain/MCLitVoxel.usf", "AddPS", SF_Pixel);

static FIntVector Wrap(const FIntVector& P, const FIntVector& S) { const auto M = [](int32 A, int32 B) { return ((A % B) + B) % B; }; return FIntVector(M(P.X, S.X), M(P.Y, S.Y), M(P.Z, S.Z)); }
// Render thread: the box, the light of this frame, the last picture.
class FMCLitVoxelExtension : public FSceneViewExtensionBase
{
public:
	FMCLitVoxelFrame Frame; FTextureRHIRef Color, Light; FIntVector Corner = FIntVector::ZeroValue, Size = FIntVector::ZeroValue; TRefCountPtr<IPooledRenderTarget> Was, WasDepth; FMatrix WasToClip = FMatrix::Identity; FVector WasEye = FVector::ZeroVector; uint32 WasFrame = 0;
	FMCLitVoxelExtension(const FAutoRegister& R) : FSceneViewExtensionBase(R) {}
	virtual void SetupViewFamily(FSceneViewFamily&) override {} virtual void SetupView(FSceneViewFamily&, FSceneView&) override {} virtual void BeginRenderViewFamily(FSceneViewFamily&) override {}
	virtual bool IsActiveThisFrame_Internal(const FSceneViewExtensionContext&) const override { return bOn; } bool bOn = false, bFilled = false; // game thread

	virtual void PostRenderBasePassDeferred_RenderThread(FRDGBuilder& G, FSceneView& View, const FRenderTargetBindingSlots& Targets, TRDGUniformBufferRef<FSceneTextureUniformParameters> SceneBefore) override
	{
		if (!Frame.bOn || !Color || !Light || View.bIsSceneCapture || !Targets[0].GetTexture()) return; RDG_EVENT_SCOPE_STAT(G, MCLitVoxels, "MCLitVoxelTrace"); RDG_GPU_STAT_SCOPE(G, MCLitVoxels); const FGlobalShaderMap* Map = GetGlobalShaderMap(View.GetFeatureLevel());
		const FIntRect Rect = UE::FXRenderingUtils::GetRawViewRectUnsafe(View); const FIntPoint Half(FMath::DivideAndRoundUp(Rect.Width(), 2), FMath::DivideAndRoundUp(Rect.Height(), 2)); const FVector Eye = View.ViewMatrices.GetViewOrigin(); const FRDGTextureRef Black = GSystemTextures.GetBlackDummy(G);
		// what the engine hands over here was made before the base pass and knows no GBuffer: a copy with the targets of the base pass in it
		auto* With = G.AllocParameters<FSceneTextureUniformParameters>(); *With = *SceneBefore->GetParameters().GetContents(); for (int32 i = 1; i < MaxSimultaneousRenderTargets; ++i) if (FRDGTexture* T = Targets[i].GetTexture()) { const FStringView N(T->Name); if (N == TEXT("GBufferA")) With->GBufferATexture = T; else if (N == TEXT("GBufferB")) With->GBufferBTexture = T; else if (N == TEXT("GBufferC")) With->GBufferCTexture = T; else if (N == TEXT("GBufferD")) With->GBufferDTexture = T; }
		if (Targets.DepthStencil.GetTexture()) With->SceneDepthTexture = Targets.DepthStencil.GetTexture(); const TRDGUniformBufferRef<FSceneTextureUniformParameters> Scene = G.CreateUniformBuffer(With);
		const FRDGTextureDesc Desc = FRDGTextureDesc::Create2D(Half, PF_FloatRGBA, FClearValueBinding::None, TexCreate_ShaderResource | TexCreate_UAV); const bool bWas = Was && WasDepth && WasFrame + 1 >= GFrameNumberRenderThread && Was->GetDesc().Extent == Half;
		const auto Fill = [&](FMCLitVoxelShader::FParameters* P)
		{
			P->View = View.ViewUniformBuffer; P->SceneTextures = Scene; P->VoxColor = Color; P->VoxLight = Light; P->VoxOrigin = FVector3f(FVector(Corner) - Eye / 100.0); P->VoxSize = FVector3f(Size); P->VoxShift = Wrap(Corner, Size); P->VoxSun = FVector4f((FVector3f)Frame.ToSun, Frame.SunColor.GetMax() > 0 ? 1.0f : 0.0f); P->VoxSunColor = FVector3f(Frame.SunColor); P->VoxZenith = FVector3f(Frame.Zenith); P->VoxHorizon = FVector3f(Frame.Horizon);
			P->VoxSet = FVector4f(Frame.BlockLight, Frame.SkyGate, (float)(GFrameNumberRenderThread & 1023), (float)CVarSteps.GetValueOnRenderThread()); P->VoxGlow = FVector4f(Frame.Glow, FMath::Clamp(0.25f / FMath::Max(View.Family->Time.GetDeltaWorldTimeSeconds(), 0.001f), 10.0f, 40.0f), 0, 0); P->HalfSize = FVector2f(Half); P->ViewRect = FVector4f(Rect.Min.X, Rect.Min.Y, Rect.Width(), Rect.Height());
			P->PrevToClip = FMatrix44f(FTranslationMatrix(Eye - WasEye) * WasToClip); P->HistoryOk = bWas ? 1.0f : 0.0f; P->Input = P->History = P->InputDepth = P->VelocityTex = Black; P->FilterStep = 1;
		};
		const auto Run = [&](auto Shader, const TCHAR* Name, FMCLitVoxelShader::FParameters* P) { const FRDGTextureRef T = G.CreateTexture(Desc, TEXT("MCLit.Voxel")); P->Out = G.CreateUAV(T); FComputeShaderUtils::AddPass(G, RDG_EVENT_NAME("%s", Name), Shader, P, FComputeShaderUtils::GetGroupCount(Half, 8)); return T; };
		auto* P = G.AllocParameters<FMCLitVoxelShader::FParameters>(); Fill(P); const FRDGTextureRef Places = G.CreateTexture(Desc, TEXT("MCLit.VoxelPlaces")); P->OutN = G.CreateUAV(Places); const FRDGTextureRef Rays = Run(TShaderMapRef<FMCLitTraceCS>(Map), TEXT("Trace"), P);
		P = G.AllocParameters<FMCLitVoxelShader::FParameters>(); Fill(P); P->Input = Rays; if (FRDGTextureRef V = UE::FXRenderingUtils::GetSceneVelocityTexture(View); V && V->HasBeenProduced()) P->VelocityTex = V; if (bWas) { P->History = G.RegisterExternalTexture(Was); P->InputDepth = G.RegisterExternalTexture(WasDepth); } FRDGTextureRef Now = Run(TShaderMapRef<FMCLitTemporalCS>(Map), TEXT("Temporal"), P);
		G.QueueTextureExtraction(Now, &Was); G.QueueTextureExtraction(Places, &WasDepth); WasToClip = View.ViewMatrices.GetTranslatedViewProjectionMatrix(); WasEye = Eye; WasFrame = GFrameNumberRenderThread;
		for (int32 i = 0; i < CVarFilter.GetValueOnRenderThread(); ++i) { P = G.AllocParameters<FMCLitVoxelShader::FParameters>(); Fill(P); P->Input = Now; P->InputDepth = Places; P->FilterStep = 1 << i; Now = Run(TShaderMapRef<FMCLitFilterCS>(Map), TEXT("Filter"), P); }
		auto* Last = G.AllocParameters<FMCLitAddPS::FParameters>(); Fill(&Last->Common); Last->Common.Input = Now; Last->Common.InputDepth = Places; Last->RenderTargets[0] = FRenderTargetBinding(Targets[0].GetTexture(), ERenderTargetLoadAction::ELoad);
		FPixelShaderUtils::AddFullscreenPass(G, Map, RDG_EVENT_NAME("Add"), TShaderMapRef<FMCLitAddPS>(Map), Last, Rect, TStaticBlendState<CW_RGB, BO_Add, BF_One, BF_One>::GetRHI());
	}
};
static TSharedPtr<FMCLitVoxelExtension, ESPMode::ThreadSafe> GVoxels;

void MCLitVoxel_Frame(const FMCLitVoxelFrame& F)
{
	if (F.bOn && !GVoxels) GVoxels = FSceneViewExtensions::NewExtension<FMCLitVoxelExtension>(); if (!GVoxels) return; GVoxels->bOn = F.bOn; ENQUEUE_RENDER_COMMAND(MCLitVoxelFrame)([V = GVoxels, F](FRHICommandListImmediate&) { V->Frame = F; });
}
void MCLitVoxel_Box(FIntVector Corner, FIntVector Size)
{
	if (!GVoxels) GVoxels = FSceneViewExtensions::NewExtension<FMCLitVoxelExtension>();
	ENQUEUE_RENDER_COMMAND(MCLitVoxelBox)([V = GVoxels, Corner, Size](FRHICommandListImmediate& R)
	{
		V->Corner = Corner; if (V->Color && V->Size == Size) return; V->Size = Size; TArray<uint8> Zero; Zero.SetNumZeroed(Size.X * Size.Y * Size.Z * 4); const FUpdateTextureRegion3D All(0, 0, 0, 0, 0, 0, Size.X, Size.Y, Size.Z);
		for (FTextureRHIRef* T : { &V->Color, &V->Light }) { *T = R.CreateTexture(FRHITextureCreateDesc::Create3D(TEXT("MCLit.Voxels"), Size, PF_B8G8R8A8).SetFlags(ETextureCreateFlags::ShaderResource).SetInitialState(ERHIAccess::SRVMask)); R.UpdateTexture3D(*T, 0, All, Size.X * 4, Size.X * Size.Y * 4, Zero.GetData()); }
	});
}
void MCLitVoxel_Put(FIntVector At, FIntVector Size, TArray<FColor>&& Color, TArray<FColor>&& Light)
{
	if (!GVoxels) return; GVoxels->bFilled = true; ENQUEUE_RENDER_COMMAND(MCLitVoxelPut)([V = GVoxels, At, Size, Color = MoveTemp(Color), Light = MoveTemp(Light)](FRHICommandListImmediate& R)
	{
		if (!V->Color) return; for (int32 z = 0; z < Size.Z; z += 16) { const FIntVector P = Wrap(At + FIntVector(0, 0, z), V->Size); const FUpdateTextureRegion3D To(P.X, P.Y, P.Z, 0, 0, 0, Size.X, Size.Y, 16); const int32 From = z * Size.X * Size.Y; R.UpdateTexture3D(V->Color, 0, To, Size.X * 4, Size.X * Size.Y * 4, (const uint8*)&Color[From]); R.UpdateTexture3D(V->Light, 0, To, Size.X * 4, Size.X * Size.Y * 4, (const uint8*)&Light[From]); }
	});
}
void MCLitVoxel_Clear() { if (!GVoxels) return; GVoxels->bFilled = false; ENQUEUE_RENDER_COMMAND(MCLitVoxelClear)([V = GVoxels](FRHICommandListImmediate&) { V->Color.SafeRelease(); V->Light.SafeRelease(); V->Size = FIntVector::ZeroValue; }); }
bool MCLitVoxel_Has() { return GVoxels && GVoxels->bFilled; }
void MCLitVoxel_Release() { if (!GVoxels) return; GVoxels->bOn = false; GVoxels.Reset(); }
