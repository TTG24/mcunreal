// MCPlain.cpp: see MCPlain.h.
#include "MCPlain.h"
#include "MCTerrainFaces.h"

#include "CommonRenderResources.h"
#include "DataDrivenShaderPlatformInfo.h"
#include "Engine/Texture.h"
#include "GlobalShader.h"
#include "Materials/Material.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "PipelineStateCache.h"
#include "RenderGraphBuilder.h"
#include "RenderGraphUtils.h"
#include "RenderTargetPool.h"
#include "RHIStaticStates.h"
#include "ShaderParameterStruct.h"
#include "TextureResource.h"
#include "UObject/ObjectKey.h"

bool GMCPlain = false;

bool MCPlain_Look(UMaterialInterface* M, FMCPlainLook& O)
{
	struct FBase { FMCPlainLook L; int32 Kind = 0; }; static TMap<FObjectKey, FBase> Bases; if (!M) return false; UMaterial* Base = M->GetMaterial(); if (!Base) return false; const FBase* B = Bases.Find(FObjectKey(Base));
	if (!B)
	{
		FBase N; const FString Name = Base->GetName(); const EBlendMode Mode = Base->GetBlendMode(); // the names of MCWorldMaterialBase (Render/MCChunkActor.cpp) say what it does
		if (Name.StartsWith(TEXT("MC_World"))) { N.Kind = 1; N.L.Flags = (Name.Contains(TEXT("Fading")) ? 1u : 0u) | (Mode == BLEND_Additive ? 2u : 0u) | (Mode == BLEND_Translucent ? 32u : 0u); N.L.bClear = Mode != BLEND_Masked; N.L.bThrough = Name.Contains(TEXT("Through")); N.L.bTwoSided = Base->IsTwoSided(); }
		else if (Mode == BLEND_Modulate) { N.Kind = 2; N.L.Flags = 4; N.L.bClear = true; } // cracks
		else if (Name.Contains(TEXT("EndPortal")) || Name.Contains(TEXT("EndGateway"))) { N.Kind = 3; N.L.Flags = 8; }
		B = &Bases.Add(FObjectKey(Base), N);
	}
	if (!B->Kind) return false; O = B->L; static const FName Atlas(TEXT("Atlas")), Crack(TEXT("DestroyTex")), Stars(TEXT("EndStars")), Cutout(TEXT("Cutout")); UTexture* T = nullptr;
	if (!M->GetTextureParameterValue(FHashedMaterialParameterInfo(B->Kind == 1 ? Atlas : B->Kind == 2 ? Crack : Stars), T) || !T || !T->GetResource()) return false; O.Tex = T->GetResource(); if (T->SRGB) O.Flags |= 16;
	if (B->Kind == 1 && !O.bClear) { float C = 0.5f; M->GetScalarParameterValue(FHashedMaterialParameterInfo(Cutout), C); O.Cut = C; } return true;
}

// ---- the shaders ----
class FMCPlainBase : public FGlobalShader
{
public:
	#define MC_PAIR(N) SHADER_PARAMETER_SRV(StructuredBuffer<uint4>, TerrainVertices##N) SHADER_PARAMETER_SRV(StructuredBuffer<uint4>, TerrainClusters##N)
	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER(FMatrix44f, PlainToClip)
		SHADER_PARAMETER(FMatrix44f, PlainFromClip)
		SHADER_PARAMETER(FMatrix44f, PlainPlace)
		SHADER_PARAMETER(uint32, PlainFlags)
		SHADER_PARAMETER(float, PlainCut)
		SHADER_PARAMETER(FVector4f, PlainTint)
		SHADER_PARAMETER_TEXTURE(Texture2D, PlainEnv)
		SHADER_PARAMETER_TEXTURE(Texture2D, PlainTex)
		SHADER_PARAMETER_SAMPLER(SamplerState, PlainTexS)
		SHADER_PARAMETER_TEXTURE(Texture2D, PlainSky)
		SHADER_PARAMETER_SRV(StructuredBuffer<FPlainVert>, PlainVerts)
		SHADER_PARAMETER_SRV(StructuredBuffer<uint4>, TerrainVertices)
		SHADER_PARAMETER_SRV(StructuredBuffer<uint4>, TerrainClusters)
		MC_PAIR(0) MC_PAIR(1) MC_PAIR(2) MC_PAIR(3) MC_PAIR(4) MC_PAIR(5) MC_PAIR(6) MC_PAIR(7)
		SHADER_PARAMETER_SRV(StructuredBuffer<uint>, TerrainVisible)
		SHADER_PARAMETER_SRV(StructuredBuffer<uint4>, TerrainShapes)
		SHADER_PARAMETER_SRV(StructuredBuffer<uint3>, TerrainShades)
		SHADER_PARAMETER_SRV(StructuredBuffer<uint4>, TerrainHues)
		SHADER_PARAMETER(FVector4f, TerrainAtlas)
		SHADER_PARAMETER(FIntVector, TerrainOrigin)
		SHADER_PARAMETER(FVector3f, TerrainCamera)
		SHADER_PARAMETER(FVector2f, TerrainFade)
		SHADER_PARAMETER(FIntVector, TerrainEye)
		SHADER_PARAMETER(uint32, TerrainKinds)
		SHADER_PARAMETER_SRV(StructuredBuffer<FMCModelVert>, ModelFixed)
		SHADER_PARAMETER_SRV(StructuredBuffer<FMCModelVert>, ModelFresh)
		SHADER_PARAMETER_SRV(StructuredBuffer<FMCModelPart>, ModelParts)
		SHADER_PARAMETER_SRV(StructuredBuffer<uint2>, ModelQuads)
		SHADER_PARAMETER(uint32, ModelFirstQuad)
		SHADER_PARAMETER(FVector3f, ModelLight0)
		SHADER_PARAMETER(FVector3f, ModelLight1)
	END_SHADER_PARAMETER_STRUCT()
	#undef MC_PAIR
	FMCPlainBase() = default;
	FMCPlainBase(const ShaderMetaType::CompiledShaderInitializerType& I) : FGlobalShader(I) {}
	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& P) { return IsFeatureLevelSupported(P.Platform, ERHIFeatureLevel::SM5); }
};
#define MC_PLAIN(Name, Entry, Freq, Terrain, Sorted, Mesh, Model, Sky) \
	class Name : public FMCPlainBase { public: DECLARE_GLOBAL_SHADER(Name); SHADER_USE_PARAMETER_STRUCT(Name, FMCPlainBase); \
		static void ModifyCompilationEnvironment(const FGlobalShaderPermutationParameters& P, FShaderCompilerEnvironment& E) { FGlobalShader::ModifyCompilationEnvironment(P, E); E.SetDefine(TEXT("PLAIN_TERRAIN"), Terrain); E.SetDefine(TEXT("PLAIN_SORTED"), Sorted); E.SetDefine(TEXT("PLAIN_MESH"), Mesh); E.SetDefine(TEXT("PLAIN_MODEL"), Model); E.SetDefine(TEXT("PLAIN_SKY"), Sky); } }; \
	IMPLEMENT_GLOBAL_SHADER(Name, "/MCTerrain/MCPlain.usf", Entry, Freq);
MC_PLAIN(FMCPlainTerrainVS, "TerrainVS", SF_Vertex, 1, 0, 0, 0, 0)
MC_PLAIN(FMCPlainTerrainPS, "TerrainPS", SF_Pixel, 1, 0, 0, 0, 0)
MC_PLAIN(FMCPlainClearVS, "TerrainVS", SF_Vertex, 1, 1, 0, 0, 0)
MC_PLAIN(FMCPlainClearPS, "TerrainPS", SF_Pixel, 1, 1, 0, 0, 0)
MC_PLAIN(FMCPlainMeshVS, "MeshVS", SF_Vertex, 0, 0, 1, 0, 0)
MC_PLAIN(FMCPlainModelVS, "MeshVS", SF_Vertex, 0, 0, 1, 1, 0)
MC_PLAIN(FMCPlainMeshPS, "MeshPS", SF_Pixel, 0, 0, 1, 0, 0)
MC_PLAIN(FMCPlainSkyVS, "SkyVS", SF_Vertex, 0, 0, 0, 0, 1)
MC_PLAIN(FMCPlainSkyPS, "SkyPS", SF_Pixel, 0, 0, 0, 0, 1)
MC_PLAIN(FMCPlainGlowPS, "GlowPS", SF_Pixel, 0, 0, 0, 0, 1)

BEGIN_SHADER_PARAMETER_STRUCT(FMCPlainPass, )
	RENDER_TARGET_BINDING_SLOTS()
END_SHADER_PARAMETER_STRUCT()
BEGIN_SHADER_PARAMETER_STRUCT(FMCPlainGlowPass, )
	RDG_TEXTURE_ACCESS(Shapes, ERHIAccess::SRVGraphics)
	RENDER_TARGET_BINDING_SLOTS()
END_SHADER_PARAMETER_STRUCT()

struct FMCPlainItem { int32 Order = 0; float Far = 0.0f; int32 Kind = 0, At = 0; }; // Kind 0 mesh, 1 model, 2 terrain

struct FMCPlainPainter // the state of one pass
{
	FRHICommandList& R; const FGlobalShaderMap* Map; FMCPlainBase::FParameters P; int32 Was = -1; TShaderRef<FMCPlainBase> Vs, Ps;
	FMCPlainPainter(FRHICommandList& InR) : R(InR), Map(GetGlobalShaderMap(GMaxRHIFeatureLevel)) {}
	template <class V, class F> void Use(int32 Key, FRHIBlendState* Blend, FRHIRasterizerState* Raster, FRHIDepthStencilState* Depth) // only when it changes
	{
		if (Was == Key) return; Was = Key; TShaderMapRef<V> S(Map); TShaderMapRef<F> T(Map); FGraphicsPipelineStateInitializer I; R.ApplyCachedRenderTargets(I); I.BlendState = Blend; I.RasterizerState = Raster; I.DepthStencilState = Depth; I.PrimitiveType = PT_TriangleList;
		I.BoundShaderState.VertexDeclarationRHI = GEmptyVertexDeclaration.VertexDeclarationRHI; I.BoundShaderState.VertexShaderRHI = S.GetVertexShader(); I.BoundShaderState.PixelShaderRHI = T.GetPixelShader(); SetGraphicsPipelineState(R, I, 0); Vs = S; Ps = T;
	}
	void Set() { SetShaderParameters(R, Vs, Vs.GetVertexShader(), P); SetShaderParameters(R, Ps, Ps.GetPixelShader(), P); }
	template <class V> void Mesh(const FMCPlainLook& L)
	{
		FRHIBlendState* Bl = L.Flags & 64 ? TStaticBlendState<>::GetRHI() : L.Flags & 128 ? TStaticBlendState<CW_NONE>::GetRHI() : L.Flags & 4 ? TStaticBlendState<CW_RGB, BO_Add, BF_DestColor, BF_SourceColor>::GetRHI() : L.Flags & 2 ? TStaticBlendState<CW_RGB, BO_Add, BF_One, BF_One>::GetRHI() : L.bClear ? TStaticBlendState<CW_RGB, BO_Add, BF_SourceAlpha, BF_InverseSourceAlpha>::GetRHI() : TStaticBlendState<>::GetRHI();
		FRHIRasterizerState* Ra = L.bTwoSided ? TStaticRasterizerState<FM_Solid, CM_None>::GetRHI() : TStaticRasterizerState<FM_Solid, CM_CW>::GetRHI(); FRHIDepthStencilState* De = L.Flags & 128 ? TStaticDepthStencilState<true, CF_DepthNearOrEqual>::GetRHI() : L.bThrough ? TStaticDepthStencilState<false, CF_Always>::GetRHI() : L.bClear ? TStaticDepthStencilState<false, CF_DepthNearOrEqual>::GetRHI() : TStaticDepthStencilState<true, CF_DepthNearOrEqual>::GetRHI();
		Use<V, FMCPlainMeshPS>((std::is_same_v<V, FMCPlainModelVS> ? 64 : 128) | (L.Flags & 4 ? 1 : L.Flags & 2 ? 2 : L.bClear ? 3 : 0) | (L.bTwoSided ? 4 : 0) | (L.bThrough ? 8 : 0) | (L.Flags & 128 ? 16 : 0) | (L.Flags & 64 ? 32 : 0), Bl, Ra, De); P.PlainFlags = L.Flags; P.PlainCut = L.Cut; P.PlainTint = L.Tint; P.PlainTex = L.Tex->TextureRHI;
	}
	void Terrain(const FMCPlainTerrain& T, FRHITexture* Atlas)
	{
		if (T.bSorted) Use<FMCPlainClearVS, FMCPlainClearPS>(1024, TStaticBlendState<CW_RGB, BO_Add, BF_SourceAlpha, BF_InverseSourceAlpha>::GetRHI(), TStaticRasterizerState<FM_Solid, CM_CW>::GetRHI(), TStaticDepthStencilState<true, CF_DepthNearOrEqual>::GetRHI()); // it writes depth, as in Java: rain behind water is not seen
		else Use<FMCPlainTerrainVS, FMCPlainTerrainPS>(1025, TStaticBlendState<>::GetRHI(), TStaticRasterizerState<FM_Solid, CM_CW>::GetRHI(), TStaticDepthStencilState<true, CF_DepthNearOrEqual>::GetRHI());
		P.TerrainVertices = T.Verts; P.TerrainClusters = T.Clusters; P.TerrainVisible = T.Visible; P.TerrainShapes = MCFaces::Shapes(); P.TerrainShades = MCFaces::Shades(); P.TerrainHues = MCFaces::Hues(); P.TerrainAtlas = T.Atlas; P.TerrainOrigin = T.Origin; P.TerrainCamera = T.Camera; P.TerrainFade = T.Fade; P.TerrainEye = T.Eye; P.TerrainKinds = T.Kinds; P.PlainTex = Atlas;
		#define MC_PAIR(N) P.TerrainVertices##N = T.Blocks[N]; P.TerrainClusters##N = T.Blocks[N + 8];
		MC_PAIR(0) MC_PAIR(1) MC_PAIR(2) MC_PAIR(3) MC_PAIR(4) MC_PAIR(5) MC_PAIR(6) MC_PAIR(7)
		#undef MC_PAIR
		Set(); R.DrawIndexedPrimitiveIndirect(MCTerrain_Indices(), T.Args, 0);
	}
	void Model(const FMCPlainModel& M, const FMatrix44f& Place)
	{
		Mesh<FMCPlainModelVS>(M.Look); P.PlainPlace = Place; P.ModelFixed = M.Fixed; P.ModelFresh = M.Fresh; P.ModelParts = M.Parts; P.ModelQuads = M.Quads; P.ModelLight0 = M.Light0; P.ModelLight1 = M.Light1;
		for (int32 At = 0; At < M.Num; At += GMCModelDraw) { const int32 N = FMath::Min(GMCModelDraw, M.Num - At); P.ModelFirstQuad = M.First + At; Set(); R.DrawIndexedPrimitive(MCModel_Indices(), 0, 0, N * 4, 0, N * 2, 1); }
	}
	void Draw(const FMCPlainDraw& D, FRHIShaderResourceView* Verts, FRHIBuffer* Indices, int32 NumVerts) { Mesh<FMCPlainMeshVS>(D.Look); P.PlainPlace = D.Place; P.PlainVerts = Verts; Set(); R.DrawIndexedPrimitive(Indices, 0, 0, NumVerts, D.First, D.Num / 3, 1); }
};

struct FMCPlainWork // all a frame needs until its passes have run
{
	FMCPlainFrame F; TArray<FMCPlainTerrain> Terrain; TArray<FMCPlainModel> Models; TArray<FMatrix44f> ModelPlace; TArray<FMCPlainItem> Solid, Clear, Glow; FBufferRHIRef Verts, Indices; FShaderResourceViewRHIRef VertsSRV; FTexture* Atlas = nullptr;
	void Fill(FMCPlainPainter& T) const { T.P.PlainToClip = FMatrix44f(F.ToClip); T.P.PlainFromClip = FMatrix44f(F.ToClip.Inverse()); T.P.PlainEnv = F.Env->TextureRHI; T.P.PlainSky = F.Sky ? F.Sky->TextureRHI : GBlackTexture->TextureRHI; T.P.PlainTexS = TStaticSamplerState<SF_Point, AM_Clamp, AM_Clamp>::GetRHI(); }
	void Paint(FMCPlainPainter& T, const TArray<FMCPlainItem>& Items) const { for (const FMCPlainItem& I : Items) if (I.Kind == 2) T.Terrain(Terrain[I.At], Atlas->TextureRHI); else if (I.Kind == 1) T.Model(Models[I.At], ModelPlace[I.At]); else T.Draw(F.Draws[I.At], VertsSRV, Indices, F.Verts.Num()); }
};

void MCPlain_Render(FRHICommandListImmediate& R, FRHITexture* Target, FMCPlainFrame& In)
{
	if (!Target || !In.Env || !In.Env->TextureRHI || In.Size.X < 8 || In.Size.Y < 8) return; FRDGBuilder G(R, RDG_EVENT_NAME("MCPlain")); FMCPlainWork& W = *G.AllocObject<FMCPlainWork>(); W.F = MoveTemp(In); const FMCPlainFrame& F = W.F;
	MCTerrain_PlainCull(G, F); for (const FMCPlainBlocks& B : F.Blocks) MCTerrain_PlainList(B, F.Eye, W.Terrain); for (const FMCPlainModels& M : F.Models) { const int32 Was = W.Models.Num(); MCModel_PlainList(M, W.Models); for (int32 i = Was; i < W.Models.Num(); ++i) { W.ModelPlace.Add(FMatrix44f(FTranslationMatrix(M.Place - F.Eye))); const bool bC = W.Models[i].Look.bClear; (bC ? W.Clear : W.Solid).Add({ M.Order, 0.0f, 1, i }); } }
	for (int32 i = 0; i < W.Terrain.Num(); ++i) (W.Terrain[i].bSorted ? W.Clear : W.Solid).Add({ -1, 0.0f, 2, i }); for (int32 i = 0; i < F.Draws.Num(); ++i) (F.Draws[i].Look.Flags & 64 ? W.Glow : F.Draws[i].Look.bClear ? W.Clear : W.Solid).Add({ F.Draws[i].Order, F.Draws[i].Far, 0, i });
	W.Atlas = F.Atlas; if (!F.Atlas || !W.Atlas->TextureRHI) W.Atlas = GBlackTexture;
	W.Solid.StableSort([](const FMCPlainItem& A, const FMCPlainItem& B) { return A.Kind > B.Kind; }); // the blocks first: they hide the most
	W.Clear.StableSort([](const FMCPlainItem& A, const FMCPlainItem& B) { return A.Order != B.Order ? A.Order < B.Order : A.Far > B.Far; });
	if (F.Verts.Num())
	{
		const uint32 Vb = F.Verts.Num() * sizeof(FMCPlainVertex), Ib = F.Indices.Num() * 4;
		W.Verts = R.CreateBuffer(FRHIBufferCreateDesc::CreateStructured(TEXT("MCPlain.Verts"), Vb, sizeof(FMCPlainVertex)).AddUsage(EBufferUsageFlags::Volatile | EBufferUsageFlags::ShaderResource).SetInitialState(ERHIAccess::SRVMask)); FMemory::Memcpy(R.LockBuffer(W.Verts, 0, Vb, RLM_WriteOnly), F.Verts.GetData(), Vb); R.UnlockBuffer(W.Verts); W.VertsSRV = R.CreateShaderResourceView(W.Verts, FRHIViewDesc::CreateBufferSRV().SetTypeFromBuffer(W.Verts));
		W.Indices = R.CreateBuffer(FRHIBufferCreateDesc::CreateIndex<uint32>(TEXT("MCPlain.Indices"), F.Indices.Num()).AddUsage(EBufferUsageFlags::Volatile).SetInitialState(ERHIAccess::VertexOrIndexBuffer)); FMemory::Memcpy(R.LockBuffer(W.Indices, 0, Ib, RLM_WriteOnly), F.Indices.GetData(), Ib); R.UnlockBuffer(W.Indices);
	}
	const FRDGTextureRef Color = RegisterExternalTexture(G, Target, TEXT("MCPlain.Window")), Depth = G.CreateTexture(FRDGTextureDesc::Create2D(F.Size, PF_DepthStencil, FClearValueBinding::DepthFar, TexCreate_DepthStencilTargetable | TexCreate_ShaderResource), TEXT("MCPlain.Depth"));
	const auto Pass = [&](const TCHAR* Name, bool bFirst)
	{
		FMCPlainPass* P = G.AllocParameters<FMCPlainPass>(); P->RenderTargets[0] = FRenderTargetBinding(Color, bFirst ? ERenderTargetLoadAction::ENoAction : ERenderTargetLoadAction::ELoad); P->RenderTargets.DepthStencil = FDepthStencilBinding(Depth, bFirst ? ERenderTargetLoadAction::EClear : ERenderTargetLoadAction::ELoad, ERenderTargetLoadAction::ENoAction, FExclusiveDepthStencil::DepthWrite_StencilNop);
		G.AddPass(RDG_EVENT_NAME("MCPlain%s", Name), P, ERDGPassFlags::Raster, [&W, bFirst](FRHICommandList& R)
		{
			R.SetViewport(0, 0, 0.0f, W.F.Size.X, W.F.Size.Y, 1.0f); FMCPlainPainter T(R); W.Fill(T); W.Paint(T, bFirst ? W.Solid : W.Clear);
			if (bFirst) { T.Use<FMCPlainSkyVS, FMCPlainSkyPS>(2048, TStaticBlendState<>::GetRHI(), TStaticRasterizerState<FM_Solid, CM_None>::GetRHI(), TStaticDepthStencilState<false, CF_DepthNearOrEqual>::GetRHI()); T.Set(); R.DrawPrimitive(0, 1, 1); } // only where nothing solid is
		});
	};
	Pass(TEXT("Solid"), true); MCTerrain_PlainDepth(G, Depth, F); if (W.Clear.Num()) Pass(TEXT("Clear"), false);
	if (W.Glow.Num()) // glowing creatures: their shapes into a picture of their own, seen through walls, and its edges over the whole
	{
		const FRDGTextureRef Shapes = G.CreateTexture(FRDGTextureDesc::Create2D(F.Size, PF_B8G8R8A8, FClearValueBinding::Transparent, TexCreate_RenderTargetable | TexCreate_ShaderResource), TEXT("MCPlain.Shapes"));
		FMCPlainPass* A = G.AllocParameters<FMCPlainPass>(); A->RenderTargets[0] = FRenderTargetBinding(Shapes, ERenderTargetLoadAction::EClear); G.AddPass(RDG_EVENT_NAME("MCPlainShapes"), A, ERDGPassFlags::Raster, [&W](FRHICommandList& R) { R.SetViewport(0, 0, 0.0f, W.F.Size.X, W.F.Size.Y, 1.0f); FMCPlainPainter T(R); W.Fill(T); W.Paint(T, W.Glow); });
		FMCPlainGlowPass* B = G.AllocParameters<FMCPlainGlowPass>(); B->Shapes = Shapes; B->RenderTargets[0] = FRenderTargetBinding(Color, ERenderTargetLoadAction::ELoad);
		G.AddPass(RDG_EVENT_NAME("MCPlainGlow"), B, ERDGPassFlags::Raster, [&W, Shapes](FRHICommandList& R) { R.SetViewport(0, 0, 0.0f, W.F.Size.X, W.F.Size.Y, 1.0f); FMCPlainPainter T(R); W.Fill(T); T.Use<FMCPlainSkyVS, FMCPlainGlowPS>(4096, TStaticBlendState<CW_RGB, BO_Add, BF_SourceAlpha, BF_InverseSourceAlpha>::GetRHI(), TStaticRasterizerState<FM_Solid, CM_None>::GetRHI(), TStaticDepthStencilState<false, CF_Always>::GetRHI()); T.P.PlainTex = Shapes->GetRHI(); T.Set(); R.DrawPrimitive(0, 1, 1); });
	}
	G.Execute(); FRDGBuilder::TickPoolElements(); // Unreal's renderer would do this: old buffers and pictures are given back
}
