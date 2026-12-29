// Shadow, leash and fishing line meshes; see MCEntityDecals.h for the Java cites.
#include "Entity/MCEntityDecals.h"
#include "Render/MCLook.h"

#include "Engine/Engine.h"                      // GEngine->GameViewport->Viewport->GetSizeXY (MCWorldManager.cpp:1244 precedent)
#include "Engine/GameViewportClient.h"          // UGameViewportClient definition for ->Viewport (Engine.h only forward-declares it; MCEntityActor.cpp:88 precedent)
#include "Entity/MCBabyDims.h"                  // MCEntity_IsBaby, MCBabyDims_AgeScale
#include "Entity/MCEntityKeys.generated.h"      // MCKey::Camel::LAST_POSE_CHANGE_TICK
#include "Entity/MCEntityShadow.h"              // MCEntityShadow_Build
#include "Entity/MCEyeHeight.h"                 // Q485b: MCEntity_EyeHeight / MCEntity_TypeEyeHeight — Entity.getEyeHeight
#include "Player/MCOptions.h"                   // entityShadows
#include "Player/MCActions.h"                   // FMCGameplayData::EntitySize (MCActions.cpp:63-73)

void MCDecal_Shadow(const FMCVisualCtx& Ctx, float Radius, float Strength, TFunctionRef<int32(int32, int32, int32)> Brightness, FMCModelMesh& Out)
{
	if (GMCOptions.Get(TEXT("entityShadows")) < 0.5 || MCLook_On()) return; // EntityRenderDispatcher: options.entityShadows
	TArray<FMCShadowQuad> Quads;
	const FMCPhysWorld* W = Ctx.World;
	auto GetStateFn = [&](int32 X, int32 Y, int32 Z) -> uint32 { return W ? W->GetState(X, Y, Z) : 0u; }; // MCPhysics.h:75 GetState member; a named lambda so the TFunctionRef does not dangle
	MCEntityShadow_Build(Ctx.At, Radius, Strength, FVector::DistSquared(Ctx.At, Ctx.CameraPos), GetStateFn, Brightness, Quads); // EntityRenderState.java:24 distanceToCameraSq
	for (const FMCShadowQuad& Q : Quads)
	{
		const int32 B = Out.P.Num();
		const uint8 A = (uint8)(int32)(Q.Alpha * 255.0f); // ShadowFeatureRenderer.java:42 ARGB.white(piece.alpha()), alpha byte
		for (int32 i = 0; i < 4; ++i)
		{
			const FVector V = Q.P[i] + (Ctx.CameraPos - Ctx.At - Q.P[i]) / 2048.0 + FVector(0, 0.002, 0); // VIEW_OFFSET_Z_LAYERING: a little nearer to the camera, else the floor flickers through
			Out.P.Add(FVector(V.X, V.Z, V.Y) * 100.0); // MCVis_Quad mapping, blocks -> uu, entity-relative
			Out.N.Add(FVector(0, 0, 1)); // flat quad on top of the block below, normal up (MC axes (0, 1, 0))
			Out.UV.Add(FVector2D(Q.UV[i].X, 1.0 - Q.UV[i].Y)); // shadow.png UVs from MCEntityShadow.cpp:85-88
			Out.C.Add(FColor(255, 255, 255, A)); // ARGB.white (:42)
			Out.L.Add(FVector2D(240, 240)); // :54 light 15728880 = 15 << 4 | 15 << 20 (LightCoordsUtil.pack)
		}
		Out.T.Append({ B, B + 1, B + 2, B, B + 2, B + 3 }); // :43-46 (x01,z01), (x01,z11), (x11,z11), (x11,z01)
	}
}

void MCDecal_Leash(const FVector& EntityAt, const FMCLeashState* States, int32 Count, FMCModelMesh& Out)
{
	for (int32 s = 0; s < Count; ++s)
	{
		const FMCLeashState& S = States[s];
		TArray<FMCLineVert> Strip;
		MCLeash_Build(S.Start, S.End, S.bSlack, (float)S.StartBlockLight, (float)S.EndBlockLight, (float)S.StartSkyLight, (float)S.EndSkyLight, Strip); // LeashFeatureRenderer.java:25-44
		const int32 B = Out.P.Num();
		for (const FMCLineVert& V : Strip)
		{
			const FVector R = V.P - EntityAt; // mesh positions relative to the entity, like every other emitter
			Out.P.Add(FVector(R.X, R.Z, R.Y) * 100.0); // MCVis_Quad mapping
			Out.N.Add(FVector(0, 0, 1)); // lights are baked per vertex, the normal only feeds shading
			Out.UV.Add(FVector2D::ZeroVector); // the strip carries no UVs (addVertexPair :46-78)
			Out.C.Add(V.C); // setColor(r, g, b, 1.0F) :76-77 already packed
			Out.L.Add(FVector2D((double)V.BlockLight * 16.0, (double)V.SkyLight * 16.0)); // LightCoordsUtil.pack(block, sky) = block << 4 | sky << 20
		}
		for (int32 i = 0; i + 2 < Strip.Num(); ++i) Out.T.Append({ B + i, B + i + 1, B + i + 2 }); // strip -> triangles, two-sided material
	}
}

void MCDecal_FishingLine(const FVector& HookAt, const FVector& HandPos, const FVector& CameraPos, float ScreenHeight, float FovYRad, const FVector2D& Light, FMCModelMesh& Out)
{
	const FVector HookToHand = HandPos - (HookAt + FVector(0, 0.25, 0)); // FishingHookRenderer.java:147-148 lineOriginOffset
	TArray<FVector> Points;
	MCFishing_Line(HookToHand, Points); // :55-59 stringVertex pairs, 32 hook-relative points in blocks
	float WinW = 1920.0f;
	if (GEngine && GEngine->GameViewport && GEngine->GameViewport->Viewport) WinW = (float)GEngine->GameViewport->Viewport->GetSizeXY().X;
	const float LinePx = FMath::Max(2.5f, WinW / 1920.0f * 2.5f); // Window.java:761-762 getAppropriateLineWidth
	const float BlockPerPx = 2.0f * FMath::Tan(FovYRad * 0.5f) / ScreenHeight; // ScreenHeight px cover 2 * d * tan(fovY / 2) blocks at distance d
	for (int32 i = 0; i + 1 < Points.Num(); i += 2)
	{
		const FVector A = Points[i], Bp = Points[i + 1];                       // :58-59 the two stringVertex points of segment i
		const FVector Mid = (A + Bp) * 0.5;
		const FVector Dir = (Bp - A).GetSafeNormal();                          // :124-130 segment normal feeds setNormal (:131)
		const FVector ToCam = (CameraPos - (HookAt + Mid)).GetSafeNormal();
		const double Dist = FVector::Dist(CameraPos, HookAt + Mid);            // camera distance in blocks
		const FVector Side = FVector::CrossProduct(Dir, ToCam).GetSafeNormal() * (float)(0.5 * LinePx * BlockPerPx * Dist); // camera-facing quad of LinePx pixels at this distance
		const int32 B = Out.P.Num();
		const FVector Q[4] = { A - Side, A + Side, Bp + Side, Bp - Side };
		for (int32 k = 0; k < 4; ++k)
		{
			Out.P.Add(FVector(Q[k].X, Q[k].Z, Q[k].Y) * 100.0); // hook-relative, MCVis_Quad mapping
			Out.N.Add(FVector(Dir.X, Dir.Z, Dir.Y));            // :131 setNormal(pose, nx, ny, nz)
			Out.UV.Add(FVector2D::ZeroVector);
			Out.C.Add(FColor(0, 0, 0, 255));                    // :131 setColor(-16777216) black
			Out.L.Add(Light);
		}
		Out.T.Append({ B, B + 1, B + 2, B, B + 2, B + 3 });
	}
}

namespace
{
	FString MCDStrip(const FString& T) { FString N = T; if (N.StartsWith(TEXT("minecraft:"))) N = N.RightChop(10); return N; }

	bool MCDIsBoat(const FString& T) { return T.EndsWith(TEXT("boat")) || T.EndsWith(TEXT("raft")); } // MCEntityActor.cpp:284 precedent

	// Vec3.yRot (Vec3.java:245-251), same math as MCLYRot in MCLeashLines.cpp:49-53.
	FVector MCYRot(const FVector& V, float Radians) { const float C = FMath::Cos(Radians), S = FMath::Sin(Radians); return FVector(V.X * C + V.Z * S, V.Y, V.Z * C - V.X * S); }

	struct FMCDecalDims { float W = 0.6f, H = 1.8f, Eye = 1.53f; };

	// getBbWidth / getBbHeight / getEyeHeight of the live entity: the EntityTypes table (FMCGameplayData::EntitySize,
	// MCActions.cpp:63-73), babies scaled by getAgeScale, eye per the MCEntityActor.cpp:283-284 / MCParticleHooks.cpp:124 precedents.
	FMCDecalDims MCDDims(const FString& FullType, const FMCEntityRecord* R)
	{
		const FString T = MCDStrip(FullType);
		const FVector2f S = FMCGameplayData::Get().EntitySize(TEXT("minecraft:") + T);
		FMCDecalDims D; D.W = S.X; D.H = S.Y;
		if (R) { const FVector2f B = MCEntity_Box(*R); D.W = B.X; D.H = B.Y; }
		D.Eye = R ? MCEntity_EyeHeight(*R) : MCEntity_TypeEyeHeight(FullType); // getEyeHeight (Entity.java:3588), Q485b table
		return D;
	}

	// getLeashOffset overrides by registry type; default (0, eyeHeight, bbWidth * 0.4) Leashable.java:297-300.
	FVector MCDLeashOffset(const FString& T, const FMCDecalDims& D, bool bBaby, int32 CamelPoseTick)
	{
		if (T == TEXT("allay")) return FVector(0, D.Eye * 0.6f, D.W * 0.1f);                                          // Allay.java:484-485
		if (T == TEXT("bee")) return FVector(0, 0.5f * D.Eye, D.W * 0.2f);                                             // Bee.java:648-649
		if (T == TEXT("llama") || T == TEXT("trader_llama")) return FVector(0, 0.75f * D.Eye, D.W * 0.5f);             // Llama.java:443-444
		if (T == TEXT("ocelot")) return FVector(0, 0.5f * D.Eye, D.W * 0.4f);                                          // Ocelot.java:273-274
		if (T == TEXT("fox")) return FVector(0, 0.55f * D.Eye, D.W * 0.4f);                                            // Fox.java:731-732
		if (T == TEXT("copper_golem")) return FVector(0, 0.75f * D.Eye, 0);                                            // CopperGolem.java:419-420
		if (T == TEXT("iron_golem")) return FVector(0, 0.875f * D.Eye, D.W * 0.4f);                                    // IronGolem.java:326-327
		if (T == TEXT("snow_golem")) return FVector(0, 0.75f * D.Eye, D.W * 0.4f);                                     // SnowGolem.java:198-199
		if (T == TEXT("parrot")) return FVector(0, 0.5f * D.Eye, D.W * 0.4f);                                          // Parrot.java:459-460
		if (T == TEXT("pig") || T == TEXT("rabbit") || T == TEXT("wolf") || T == TEXT("strider")) return FVector(0, 0.6f * D.Eye, D.W * 0.4f); // Pig.java:258-259, Rabbit.java:456-457, Wolf.java:659-660, Strider.java:451-452
		if (T == TEXT("sulfur_cube")) return FVector(0, D.H / 2.0f, 0);                                                // SulfurCube.java:986-987 bbHeight / 2.0F
		if (T == TEXT("happy_ghast")) return FVector::ZeroVector;                                                      // HappyGhast.java:498-499 Vec3.ZERO
		if (MCDIsBoat(T)) return FVector(0, 0.88f * D.H, 0.64f * D.W);                                                 // AbstractBoat.java:379-380
		if (T == TEXT("camel") || T == TEXT("camel_husk"))                                                             // Camel.java:538-541 + getBodyAnchorAnimationYOffset :501-534;
		{                                                                                                              // game time is not synched, so transition frames use the steady state:
			const float Scale = bBaby ? 0.6f : 1.0f;                                                                   // getAgeScale Camel.java:497-498
			const double AgeSitYOffset = bBaby ? 0.09375 : 0.375;                                                      // :502
			double BaseSit = (double)D.H - AgeSitYOffset;                                                              // :503 dimensions.height() - ageSitYOffset
			const float SitH = Scale * 1.43f;                                                                          // :504 sittingHeightDifference
			const float Bottom = SitH - (SitH - Scale * 0.2f);                                                         // :505-506 bottomPoint = scale * 0.2
			if (CamelPoseTick < 0) BaseSit += Bottom;                                                                  // :530-531 isSitting (LAST_POSE_CHANGE_TICK < 0, :554-555) && !isInTransition
			return FVector(0, (float)(BaseSit - 0.2f * Scale), D.W * 0.56f);                                          // :541
		}
		return FVector(0, D.Eye, D.W * 0.4f);
	}

	// supportQuadLeash of the leashee: AbstractHorse.java:198-199 true, Llama.java:416-417 false (TraderLlama extends Llama),
	// Sniffer.java:153-154 true, AbstractBoat.java:384-385 true, Leashable.java:271-272 default false.
	bool MCDLeasheeQuad(const FString& T)
	{
		if (T == TEXT("llama") || T == TEXT("trader_llama")) return false;
		return T == TEXT("horse") || T == TEXT("skeleton_horse") || T == TEXT("zombie_horse") || T == TEXT("donkey") || T == TEXT("mule")
			|| T == TEXT("camel") || T == TEXT("camel_husk") || T == TEXT("sniffer") || MCDIsBoat(T);
	}

	// getQuadLeashOffsets of the leashee: Leashable.java:275-277 default (0, 0.5, 0.5, 0.5); the overrides per type.
	void MCDLeasheeQuadOffsets(const FString& T, const FMCDecalDims& D, FVector Out[4])
	{
		double FrontOffset = 0.0, FrontBack = 0.5, LeftRight = 0.5, Height = 0.5;
		if (T == TEXT("horse") || T == TEXT("skeleton_horse")) { FrontOffset = 0.04; FrontBack = 0.52; LeftRight = 0.23; Height = 0.87; }        // AbstractHorse.java:203-204
		else if (T == TEXT("donkey") || T == TEXT("mule")) { FrontOffset = 0.04; FrontBack = 0.41; LeftRight = 0.18; Height = 0.73; }            // AbstractChestedHorse.java:178-179
		else if (T == TEXT("zombie_horse")) { FrontOffset = 0.04; FrontBack = 0.41; LeftRight = 0.18; Height = 0.73; }                          // ZombieHorse.java:191-192
		else if (T == TEXT("camel") || T == TEXT("camel_husk")) { FrontOffset = 0.02; FrontBack = 0.48; LeftRight = 0.25; Height = 0.82; }      // Camel.java:405-406 (CamelHusk extends Camel)
		else if (T == TEXT("sniffer")) { FrontOffset = -0.01; FrontBack = 0.63; LeftRight = 0.38; Height = 1.15; }                             // Sniffer.java:158-159
		else if (MCDIsBoat(T)) { FrontOffset = 0.0; FrontBack = 0.64; LeftRight = 0.382; Height = 0.88; }                                     // AbstractBoat.java:389-390
		MCLeash_QuadOffsets(FrontOffset, FrontBack, LeftRight, Height, D.W, D.H, Out);
	}
}

int32 MCDecal_LeashStates(const FMCVisualCtx& Ctx, const FString& HolderType, const FVector& HolderAt, float HolderYaw, TFunctionRef<FVector2D(const FVector&)> LightAt, FMCLeashState Out[4], const FVector* RopeHoldOverride, const FVector* HolderEyeOverride)
{
	const FString TLeash = MCDStrip(Ctx.Type), THolder = MCDStrip(HolderType);
	if (THolder.IsEmpty()) return 0; // EntityRenderer.java:187 getLeashHolder() != null, else :236 leashStates = null
	const FMCDecalDims De = MCDDims(Ctx.Type, Ctx.R), Dh = MCDDims(HolderType, nullptr); // the holder is not the synched entity; adults only
	const bool bBaby = Ctx.R && MCEntity_IsBaby(*Ctx.R, TLeash);
	// EntityRenderer.java:190 getLeashOffset(partialTicks)
	const FVector AttachOffset = MCDLeashOffset(TLeash, De, bBaby, Ctx.Int(MCKey::Camel::LAST_POSE_CHANGE_TICK, 0));
	// EntityRenderer.java:197-198 quadConnection = roper.supportQuadLeashAsHolder() && leashable.supportQuadLeash()
	const bool bHolderQuad = THolder == TEXT("ghast") || THolder == TEXT("happy_ghast"); // Ghast.java:172-173, HappyGhast.java:488-489 true, Entity.java:3987-3988 default false
	const bool bLeasheeQuad = MCDLeasheeQuad(TLeash);
	FVector EntityQuad[4], HolderQuad[4];
	MCDLeasheeQuadOffsets(TLeash, De, EntityQuad); // EntityRenderer.java:210 getQuadLeashOffsets
	if (THolder == TEXT("happy_ghast")) MCLeash_QuadOffsets(-0.03125, 0.4375, 0.46875, 0.03125, Dh.W, Dh.H, HolderQuad); // HappyGhast.java:493-494 getQuadLeashHolderOffsets
	else MCLeash_QuadOffsets(0.0, 0.5, 0.5, 0.0, Dh.W, Dh.H, HolderQuad); // Entity.java:3983-3984 default
	// getRopeHoldPosition overrides (EntityRenderer.java:229), default Entity.java:3997-3998 pos + (0, eyeHeight * 0.7, 0)
	FVector RopeHoldPos = HolderAt + FVector(0, Dh.Eye * 0.7f, 0);
	const float YawRad = HolderYaw * (float)(3.141592653589793 / 180.0);
	if (THolder == TEXT("leash_knot")) RopeHoldPos = HolderAt + FVector(0, 0.2, 0);                                                                       // LeashFenceKnotEntity.java:161-162
	else if (THolder == TEXT("villager") || THolder == TEXT("wandering_trader")) RopeHoldPos = HolderAt + MCYRot(FVector(0, Dh.H - 1.0, 0.2), -YawRad);  // AbstractVillager.java:299-302 (WanderingTrader extends AbstractVillager)
	else if (THolder == TEXT("player") || THolder == TEXT("mannequin")) RopeHoldPos = HolderAt + MCYRot(FVector(-0.22f, Dh.H - 1.0, 0.07f), -YawRad);    // Player.java:1887-1913 standing branch: xOff 0.22 * (RIGHT ? -1 : 1) :1888 (holder main hand not synched here, right arm assumed), yOff = bbHeight - 1.0 :1911, zOff 0.07 not crouching :1912
	if (RopeHoldOverride) RopeHoldPos = *RopeHoldOverride; // the own player: LocalPlayer.getRopeHoldPosition (c264 LocalPlayer.java:1204-1214) overrides Player, computed by the caller
	// EntityRenderer.java:191-196 lights at both floored eye positions (BlockPos.containing(getEyePosition))
	const FVector EyeAt = Ctx.At + FVector(0, De.Eye, 0), HolderEyeAt = HolderEyeOverride ? *HolderEyeOverride : HolderAt + FVector(0, Dh.Eye, 0);
	const FVector2D StartLight = LightAt(FVector(FMath::Floor(EyeAt.X), FMath::Floor(EyeAt.Y), FMath::Floor(EyeAt.Z)));
	const FVector2D EndLight = LightAt(FVector(FMath::Floor(HolderEyeAt.X), FMath::Floor(HolderEyeAt.Y), FMath::Floor(HolderEyeAt.Z)));
	// EntityRenderer.java:189/208/225-228: Ctx.YRot / HolderYaw are already interpolated, so old = new and partial 0
	return MCLeash_Extract(Out, Ctx.At, Ctx.YRot, Ctx.YRot, 0.0f, AttachOffset, bLeasheeQuad, EntityQuad, HolderAt, HolderYaw, HolderYaw, bHolderQuad, HolderQuad,
		RopeHoldPos, (int32)StartLight.X, (int32)EndLight.X, (int32)StartLight.Y, (int32)EndLight.Y);
}