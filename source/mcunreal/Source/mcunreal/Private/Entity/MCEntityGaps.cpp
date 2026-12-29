#include "Entity/MCEntityGaps.h"

// MCModel_Emit with the two diffuse lights forced to full (Li = 1.0): the BREEZE_WIND pipeline variant uses
// Lighting.NONE (EntityRenderPipelineVariant.java:263-268), so WindChargeRenderer.java:29's breezeWind submit is unlit.
static void MCGaps_EmitUnlit(const mcm::ModelPart& P, FMCPose Ps, FMCModelMesh& O)
{
	if (!P.visible) return;
	Ps.Translate(P.x / 16.0, P.y / 16.0, P.z / 16.0);
	if (P.zRot != 0) Ps.Rot(ZP, P.zRot); if (P.yRot != 0) Ps.Rot(YP, P.yRot); if (P.xRot != 0) Ps.Rot(XP, P.xRot);
	if (P.xScale != 1 || P.yScale != 1 || P.zScale != 1) Ps.Scale(P.xScale, P.yScale, P.zScale);
	if (!P.skipDraw) for (const mcm::Polygon& G : P.Def->Faces)
	{
		const FVector N = Ps.Normal(G.Normal[0], G.Normal[1], G.Normal[2]);
		const int32 B = O.P.Num();
		for (const mcm::Vertex& V : G.V) { const FVector W = Ps.Point(V.x / 16.0, V.y / 16.0, V.z / 16.0); O.P.Add(FVector(W.X, W.Z, W.Y) * 100.0); O.N.Add(FVector(N.X, N.Z, N.Y)); O.UV.Add(FVector2D(V.u, 1.0 - V.v)); O.C.Add(FColor(255, 255, 255, 255)); }
		O.T.Append({ B, B + 1, B + 2, B, B + 2, B + 3 });
	}
	for (auto& C : P.Children) MCGaps_EmitUnlit(*C, Ps, O);
}

void MCGaps_WindCharge(const mcm::ModelPart& Root, const FMCPose& P, float AgeInTicks, const FVector2D& Light, FMCItemMeshes& Out)
{
	FMCModelMesh& M = Out.FindOrAdd(TEXT("mob/projectiles/wind_charge|t")); // WindChargeModel render type entityTranslucent (WindChargeModel.java:21)
	const int32 N0 = M.UV.Num();
	MCGaps_EmitUnlit(Root, P, M); while (M.L.Num() < M.P.Num()) M.L.Add(Light); // WindChargeRenderer.java:15,25-33 texture and state.lightCoords (:30)
	const float UOff = FMath::Fmod(AgeInTicks * 0.03F, 1.0F); // WindChargeRenderer.java:29 xOffset(ageInTicks) % 1.0F, xOffset = t * 0.03 (:37-39)
	for (int32 i = N0; i < M.UV.Num(); ++i) M.UV[i].X += UOff; // RenderTypes.java:725 OffsetTextureTransform(uOffset, vOffset), vOffset 0.0F (WindChargeRenderer.java:29)
}

void MCGaps_TridentGlint(const mcm::ModelPart& Root, const FMCPose& P, const FVector2D& Light, FMCItemMeshes& Out)
{
	// ThrownTridentRenderer.java:32-35: isFoil submits with RenderTypes.entitySolidGlint (solid plus animated glint);
	// "|g" is this pipeline's additive pass over the picture (MCItemModels.h:12), the closest expressible match.
	FMCModelMesh& M = Out.FindOrAdd(TEXT("mob/trident/trident|g"));
	MCModel_Emit(Root, P, FColor::White, 255, 0, M);
	while (M.L.Num() < M.P.Num()) M.L.Add(Light); // state.lightCoords, same as the solid pass (ThrownTridentRenderer.java:33,37)
}