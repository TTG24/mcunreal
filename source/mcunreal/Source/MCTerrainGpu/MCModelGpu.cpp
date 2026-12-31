// MCModelGpu.cpp: see MCModelGpu.h.
#include "MCModelGpu.h"
#include "MCPlain.h"
#include "MCUltra.h"

#include "DataDrivenShaderPlatformInfo.h"
#include "MaterialDomain.h"
#include "Materials/Material.h"
#include "Materials/MaterialRenderProxy.h"
#include "MeshDrawShaderBindings.h"
#include "MeshMaterialShader.h"
#include "PrimitiveSceneProxy.h"
#include "PrimitiveUniformShaderParameters.h"
#include "RHIResourceUtils.h"
#include "SceneInterface.h"
#include "SceneManagement.h"
#include "SceneView.h"
#include "ShaderParameterUtils.h"
#include "TextureResource.h"

struct FMCModelBuffer
{
	FBufferRHIRef Buffer; FShaderResourceViewRHIRef View;
	void Fill(FRHICommandListBase& R, const TCHAR* Name, const void* Data, int32 Num, int32 Stride, bool bStays)
	{
		const uint32 Bytes = FMath::Max(1, Num) * Stride; Buffer = R.CreateBuffer(FRHIBufferCreateDesc::CreateStructured(Name, Bytes, Stride).AddUsage((bStays ? EBufferUsageFlags::Static : EBufferUsageFlags::Volatile) | EBufferUsageFlags::ShaderResource).SetInitialState(ERHIAccess::SRVMask));
		void* To = R.LockBuffer(Buffer, 0, Bytes, RLM_WriteOnly); if (Num) FMemory::Memcpy(To, Data, (SIZE_T)Num * Stride); else FMemory::Memzero(To, Bytes); R.UnlockBuffer(Buffer); View = R.CreateShaderResourceView(Buffer, FRHIViewDesc::CreateBufferSRV().SetTypeFromBuffer(Buffer));
	}
};

// Render thread. The boxes that stay, and what the last frame brought.
class FMCModelScene
{
public:
	struct FDraw { const FMaterialRenderProxy* Material; int32 First, Num; bool bShaded = false; bool bPlain = false; FMCPlainLook Look; FVector4f Sheet = FVector4f(0, 0, 0, 0); }; bool bRays = false; ~FMCModelScene() { MCUltra_ModelsGone(this); } // ULTRA
	TArray<FMCGpuModelVertex> Fixed; bool bFixedNew = true, bLit = false; FMCModelBuffer FixedB, FreshB, PartsB, QuadsB, BeforeB, FreshBeforeB; TArray<FMCGpuModelPart> Last; TArray<FDraw> Draws; FVector3f Light0, Light1; FMaterialRelevance Relevance;
	void Take(FRHICommandListImmediate& R, const FMCGpuModelFrame& F, const TArray<FUintVector2>& Quads, TArray<FDraw>&& InDraws)
	{
		if (bFixedNew) { bFixedNew = false; FixedB.Fill(R, TEXT("MCModel.Fixed"), Fixed.GetData(), Fixed.Num(), sizeof(FMCGpuModelVertex), true); }
		Draws = MoveTemp(InDraws); Light0 = F.Light0; Light1 = F.Light1; if (bLit && bRays && MCUltra_WantsModels()) { TArray<FMCRayDraw> Shaded; for (const FDraw& D : Draws) if (D.bShaded) Shaded.Add({ D.First, D.Num, D.Sheet }); MCUltra_Models(this, F.Origin, Fixed, F.Parts, F.Fresh, Quads, Shaded, F.Cut); if (F.bMobs) MCUltra_Me(F.Origin, F.Me); /* also when it is empty: in third person with no mob near the body of the first person stayed behind, and water showed the player twice (until 2026-12-27) */ } else MCUltra_ModelsGone(this); if (!Draws.Num()) return;
		FreshB.Fill(R, TEXT("MCModel.Fresh"), F.Fresh.GetData(), F.Fresh.Num(), sizeof(FMCGpuModelVertex), false); if (bLit) // where every part was in the last frame
		{
			TArray<FMCGpuModelPart> Was = F.Parts; const bool bSame = F.Before.Num() != F.Parts.Num() && Last.Num() == F.Parts.Num(); for (int32 i = 0; i < Was.Num(); ++i) { const int32 At = bSame ? i : F.Before.IsValidIndex(i) ? F.Before[i] : -1; if (Last.IsValidIndex(At)) Was[i] = Last[At]; }
			if (F.FreshBefore.Num() == F.Fresh.Num()) FreshBeforeB.Fill(R, TEXT("MCModel.FreshBefore"), F.FreshBefore.GetData(), F.FreshBefore.Num(), 12, false); else { TArray<FVector3f> Same; Same.Reserve(F.Fresh.Num()); for (const FMCGpuModelVertex& V : F.Fresh) Same.Add(V.P); FreshBeforeB.Fill(R, TEXT("MCModel.FreshBefore"), Same.GetData(), Same.Num(), 12, false); }
			BeforeB.Fill(R, TEXT("MCModel.Before"), Was.GetData(), Was.Num(), sizeof(FMCGpuModelPart), false); Last = F.Parts;
		}
		PartsB.Fill(R, TEXT("MCModel.Parts"), F.Parts.GetData(), F.Parts.Num(), sizeof(FMCGpuModelPart), false); QuadsB.Fill(R, TEXT("MCModel.Quads"), Quads.GetData(), Quads.Num(), 8, false);
	}
};
static_assert(sizeof(FMCGpuModelVertex) == 32 && sizeof(FMCGpuModelPart) == 64, "the layout of MCModelVertexFactory.ush");

struct FMCModelUserData : public FOneFrameResource { FRHIShaderResourceView *Fixed = nullptr, *Fresh = nullptr, *Parts = nullptr, *Quads = nullptr, *Before = nullptr, *FreshBefore = nullptr; uint32 First = 0; FVector3f Light0, Light1; };

class FMCModelVertexFactory : public FVertexFactory
{
	DECLARE_VERTEX_FACTORY_TYPE(FMCModelVertexFactory);
public:
	explicit FMCModelVertexFactory(ERHIFeatureLevel::Type L) : FVertexFactory(L) {}
	virtual void InitRHI(FRHICommandListBase&) override
	{
		FVertexStream None; None.VertexBuffer = nullptr; None.Stride = 0; None.Offset = 0; None.VertexStreamUsage = EVertexStreamUsage::ManualFetch; check(Streams.Num() == 0); Streams.Add(None);
		FVertexDeclarationElementList Elements; InitDeclaration(Elements);
	}
	// the same mark as the terrain's materials, see FMCTerrainVertexFactory
	static bool ShouldCompilePermutation(const FVertexFactoryShaderPermutationParameters& P) { return IsFeatureLevelSupported(P.Platform, ERHIFeatureLevel::SM5) && ((P.MaterialParameters.MaterialDomain == MD_Surface && P.MaterialParameters.bIsUsedWithVirtualHeightfieldMesh) || P.MaterialParameters.bIsSpecialEngineMaterial); }
	static void ModifyCompilationEnvironment(const FVertexFactoryShaderPermutationParameters&, FShaderCompilerEnvironment& E) { E.SetDefine(TEXT("VF_MC_MODEL"), 1); }
	static void ValidateCompiledResult(const FVertexFactoryType*, EShaderPlatform, const FShaderParameterMap&, TArray<FString>&) {}
};

class FMCModelVFParameters : public FVertexFactoryShaderParameters
{
	DECLARE_TYPE_LAYOUT(FMCModelVFParameters, NonVirtual);
public:
	void Bind(const FShaderParameterMap& M) { Fixed.Bind(M, TEXT("ModelFixed")); Fresh.Bind(M, TEXT("ModelFresh")); Parts.Bind(M, TEXT("ModelParts")); Quads.Bind(M, TEXT("ModelQuads")); Before.Bind(M, TEXT("ModelBefore")); FreshBefore.Bind(M, TEXT("ModelFreshBefore")); First.Bind(M, TEXT("ModelFirstQuad")); Light0.Bind(M, TEXT("ModelLight0")); Light1.Bind(M, TEXT("ModelLight1")); }
	void GetElementShaderBindings(const FSceneInterface*, const FSceneView*, const FMeshMaterialShader*, const EVertexInputStreamType, ERHIFeatureLevel::Type, const FVertexFactory*, const FMeshBatchElement& E, FMeshDrawSingleShaderBindings& B, FVertexInputStreamArray&) const
	{
		const FMCModelUserData* D = (const FMCModelUserData*)E.UserData; B.Add(Fixed, D->Fixed); B.Add(Fresh, D->Fresh); B.Add(Parts, D->Parts); B.Add(Quads, D->Quads); B.Add(Before, D->Before); B.Add(FreshBefore, D->FreshBefore); B.Add(First, D->First); B.Add(Light0, D->Light0); B.Add(Light1, D->Light1);
	}
private:
	LAYOUT_FIELD(FShaderResourceParameter, Fixed); LAYOUT_FIELD(FShaderResourceParameter, Fresh); LAYOUT_FIELD(FShaderResourceParameter, Parts); LAYOUT_FIELD(FShaderResourceParameter, Quads); LAYOUT_FIELD(FShaderResourceParameter, Before); LAYOUT_FIELD(FShaderResourceParameter, FreshBefore); LAYOUT_FIELD(FShaderParameter, First); LAYOUT_FIELD(FShaderParameter, Light0); LAYOUT_FIELD(FShaderParameter, Light1);
};
IMPLEMENT_TYPE_LAYOUT(FMCModelVFParameters);
IMPLEMENT_VERTEX_FACTORY_PARAMETER_TYPE(FMCModelVertexFactory, SF_Vertex, FMCModelVFParameters);
IMPLEMENT_VERTEX_FACTORY_TYPE(FMCModelVertexFactory, "/MCTerrain/MCModelVertexFactory.ush", EVertexFactoryFlags::UsedWithMaterials | EVertexFactoryFlags::SupportsDynamicLighting);

class FMCModelIndexBuffer : public FIndexBuffer
{
public:
	virtual void InitRHI(FRHICommandListBase& R) override
	{
		TArray<uint16> I; I.Reserve(GMCModelDraw * 6); for (int32 q = 0; q < GMCModelDraw; ++q) for (const int32 c : { 0, 1, 2, 0, 2, 3 }) I.Add((uint16)(q * 4 + c));
		IndexBufferRHI = UE::RHIResourceUtils::CreateIndexBufferFromArray(R, TEXT("MCModel.Indices"), EBufferUsageFlags::Static, MakeConstArrayView(I));
	}
};
static TGlobalResource<FMCModelIndexBuffer> GMCModelIndices;
FRHIBuffer* MCModel_Indices() { return GMCModelIndices.IndexBufferRHI; }
void MCModel_PlainList(const FMCPlainModels& M, TArray<FMCPlainModel>& Out) { const FMCModelScene& S = *M.Scene; if (S.FixedB.View && S.FreshB.View && S.PartsB.View && S.QuadsB.View) for (const FMCModelScene::FDraw& D : S.Draws) if (D.bPlain && D.Look.Tex && D.Look.Tex->TextureRHI) Out.Add({ S.FixedB.View, S.FreshB.View, S.PartsB.View, S.QuadsB.View, S.Light0, S.Light1, D.First, D.Num, D.Look }); }

class FMCModelProxy final : public FPrimitiveSceneProxy
{
public:
	FMCModelProxy(const UMCModelGpuComponent* C, const TSharedPtr<FMCModelScene, ESPMode::ThreadSafe>& S) : FPrimitiveSceneProxy(C, TEXT("MCModels")), Data(S), Factory(GetScene().GetFeatureLevel()) { bVerifyUsedMaterials = false; bAlwaysHasVelocity = C->bMoves; } // the materials change with what is in view
	virtual void CreateRenderThreadResources(FRHICommandListBase& R) override { Factory.InitResource(R); }
	virtual void DestroyRenderThreadResources() override { Factory.ReleaseResource(); }
	virtual SIZE_T GetTypeHash() const override { static size_t U; return reinterpret_cast<size_t>(&U); }
	virtual uint32 GetMemoryFootprint() const override { return sizeof(*this); }
	virtual bool CanBeOccluded() const override { return false; }
	virtual FPrimitiveViewRelevance GetViewRelevance(const FSceneView* V) const override
	{
		FPrimitiveViewRelevance R; R.bDrawRelevance = IsShown(V) && Data->Draws.Num() > 0; R.bShadowRelevance = Data->bLit && Data->Draws.Num() > 0 && IsShadowCast(V); R.bDynamicRelevance = true; R.bRenderInMainPass = ShouldRenderInMainPass(); Data->Relevance.SetPrimitiveViewRelevance(R); R.bVelocityRelevance = bAlwaysHasVelocity && R.bOpaque && R.bRenderInMainPass; return R;
	}
	virtual void GetDynamicMeshElements(const TArray<const FSceneView*>& Views, const FSceneViewFamily& Family, uint32 Visibility, FMeshElementCollector& Collector) const override
	{
		for (int32 v = 0; v < Views.Num(); ++v) if (Visibility & (1 << v)) for (const FMCModelScene::FDraw& D : Data->Draws) for (int32 At = 0; At < D.Num; At += GMCModelDraw)
		{
			const int32 N = FMath::Min(GMCModelDraw, D.Num - At); FMeshBatch& B = Collector.AllocateMesh(); B.VertexFactory = &Factory; B.MaterialRenderProxy = D.Material; B.ReverseCulling = IsLocalToWorldDeterminantNegative(); B.Type = PT_TriangleList; B.DepthPriorityGroup = SDPG_World; B.bCanApplyViewModeOverrides = true; B.bWireframe = Family.EngineShowFlags.Wireframe; B.CastShadow = Data->bLit; B.bUseForDepthPass = true;
			FMeshBatchElement& E = B.Elements[0]; E.IndexBuffer = &GMCModelIndices; E.FirstIndex = 0; E.NumPrimitives = N * 2; E.MinVertexIndex = 0; E.MaxVertexIndex = N * 4 - 1; E.PrimitiveIdMode = PrimID_ForceZero; E.PrimitiveUniformBuffer = GetUniformBuffer();
			FMCModelUserData& U = Collector.AllocateOneFrameResource<FMCModelUserData>(); U.Fixed = Data->FixedB.View; U.Fresh = Data->FreshB.View; U.Parts = Data->PartsB.View; U.Quads = Data->QuadsB.View; U.Before = Data->BeforeB.View ? Data->BeforeB.View : Data->PartsB.View; U.FreshBefore = Data->FreshBeforeB.View ? Data->FreshBeforeB.View : Data->FreshB.View; U.First = D.First + At; U.Light0 = Data->Light0; U.Light1 = Data->Light1; E.UserData = &U; Collector.AddMesh(v, B);
		}
	}
private:
	TSharedPtr<FMCModelScene, ESPMode::ThreadSafe> Data; FMCModelVertexFactory Factory;
};

UMCModelGpuComponent::UMCModelGpuComponent() { PrimaryComponentTick.bCanEverTick = false; SetCollisionEnabled(ECollisionEnabled::NoCollision); CastShadow = false; bUseAsOccluder = false; TranslucencySortPriority = -1; Scene = MakeShared<FMCModelScene, ESPMode::ThreadSafe>(); } // shadows lie on solid ground: before the water above it
void UMCModelGpuComponent::BeginDestroy() { ENQUEUE_RENDER_COMMAND(MCModelsGone)([S = MoveTemp(Scene)](FRHICommandListImmediate&) {}); Scene.Reset(); Super::BeginDestroy(); }
int32 UMCModelGpuComponent::AddFixed(const TArray<FMCGpuModelVertex>& Q) { const int32 At = NumFixed; NumFixed += Q.Num(); ENQUEUE_RENDER_COMMAND(MCModelsFixed)([S = Scene, Q](FRHICommandListImmediate&) { S->Fixed.Append(Q); S->bFixedNew = true; }); return At; }
void UMCModelGpuComponent::Show(FMCGpuModelFrame&& F)
{
	TArray<FUintVector2> Quads; TArray<FMCModelScene::FDraw> Draws; FMaterialRelevance Rel; const EShaderPlatform Platform = GetScene() ? GetScene()->GetShaderPlatform() : GMaxRHIShaderPlatform;
	for (auto& K : F.Quads) if (K.Key && K.Value.Num()) { Draws.Add({ K.Key->GetRenderProxy(), Quads.Num(), K.Value.Num(), !K.Key->GetShadingModels().IsUnlit() }); if (const FVector4f* At = F.Sheet.Find(K.Key)) Draws.Last().Sheet = *At; if (GMCPlain) Draws.Last().bPlain = MCPlain_Look(K.Key, Draws.Last().Look); Quads.Append(K.Value); Rel |= K.Key->GetRelevance_Concurrent(Platform); } F.Quads.Empty();
	Last = { F.Parts.Num(), Quads.Num(), Draws.Num(), NumFixed / 4 };
	ENQUEUE_RENDER_COMMAND(MCModelsShow)([S = Scene, F = MoveTemp(F), Quads = MoveTemp(Quads), Draws = MoveTemp(Draws), Rel](FRHICommandListImmediate& R) mutable { S->Relevance = Rel; S->Take(R, F, Quads, MoveTemp(Draws)); });
}
void UMCModelGpuComponent::Plain(FMCPlainFrame& F) const { if (Scene && Last.Draws) F.Models.Add({ Scene, GetComponentLocation(), TranslucencySortPriority }); }
void UMCModelGpuComponent::SetLit(bool bLit, bool bShadow) { bMoves = bLit; SetCastShadow(bLit && bShadow); MarkRenderStateDirty(); ENQUEUE_RENDER_COMMAND(MCModelsLit)([S = Scene, bLit, bShadow](FRHICommandListImmediate&) { S->bLit = bLit; S->bRays = bLit && bShadow; }); }
FPrimitiveSceneProxy* UMCModelGpuComponent::CreateSceneProxy() { return Scene ? new FMCModelProxy(this, Scene) : nullptr; }
FBoxSphereBounds UMCModelGpuComponent::CalcBounds(const FTransform& T) const { return FBoxSphereBounds(FBox(FVector(-5e5), FVector(5e5))).TransformBy(T); }
