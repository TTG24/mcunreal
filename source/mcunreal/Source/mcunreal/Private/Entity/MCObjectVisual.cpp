#include "Entity/MCObjectVisual.h"

#include "Entity/MCEntityKeys.generated.h"
#include "Entity/MCFlatEntities.h"
#include "Entity/MCEntityGaps.h"
#include "Entity/MCLeashLines.h"
#include "Entity/MCProjectilePose.h"
#include "Net/MCBuffer.h"
#include "World/MCItemModels.h"
#include "World/MCPackItems.h"
#include "Entity/MCEntityStore.h"

// Layer string is "<look.ModelLayer>#main" (entity_poses.txt CASE lines, e.g. arrow#main; pattern MCHand.cpp:149 "player#main").
static std::unique_ptr<mcm::Model> MCObject_MakeModel(const char* Class, const FString& Layer)
{
	return mcm::MakeModel(Class, std::string(TCHAR_TO_UTF8(*Layer)) + "#main");
}

bool FMCObjectVisual::Handles(const FString& Type)
{
	if (Type == TEXT("fishing_bobber") || Type == TEXT("experience_orb")) return true; // No MCProjectile_Look entry; both are on the card's type list
	FMCProjectileLook Look;
	return MCProjectile_Look(Type, Look) && Type != TEXT("falling_block"); // falling_block draws a block model, not a projectile
}

void FMCObjectVisual::Tick(const FMCEntityRecord& R)
{
	const FString& T = R.TypeName;
	if (T == TEXT("arrow") || T == TEXT("spectral_arrow"))
	{
		// AbstractArrow.java:163-169 onSyncedDataUpdated: when IN_GROUND (BOOLEAN, :65, default false :145) updates to true
		// after the first tick with shakeTime expired, shakeTime = 7; the port edge-detects the wire change at 20 Hz.
		const FMCMetaValue* V = R.Metadata.Find(MCKey::AbstractArrow::IN_GROUND);
		const bool bInGround = V && V->IntVal != 0;
		if (!bFirstTick && ShakeTime <= 0 && bInGround && !bWasInGround) ShakeTime = 7;
		bWasInGround = bInGround;
		if (ShakeTime > 0) --ShakeTime; // AbstractArrow.java:192-194 tick
	}
	else if (T == TEXT("evoker_fangs"))
	{
		if (bAttackStarted) --LifeTicks; // EvokerFangs.java:73-75 client tick: lifeTicks-- once the attack started
	}
	else if (T == TEXT("end_crystal"))
	{
		++CrystalTime; // EndCrystal.java:55 tick: time++
	}
	bFirstTick = false; // Entity.java:577, end of tick
}

void FMCObjectVisual::Event(uint8 Id)
{
	if (Id == 4) bAttackStarted = true; // EvokerFangs.java:125-128 handleEntityEvent: id 4 -> clientSideAttackStarted = true
}

void FMCObjectVisual::Emit(const FMCVisualCtx& Ctx, FMCItemMeshes& Out)
{
	const FString& T = Ctx.Type;
	if (T == TEXT("fishing_bobber"))
	{
		// Card: bobber quad only; the fishing line (FishingHookRenderer.java:48-61) is not part of this struct.
		FMCPose P;
		MCFishing_BobberPose(P, Ctx.Camera); // MCLeashLines.h:49: scale(0.5) then rotate(camera.orientation), FishingHookRenderer.java:39-40
		FVector Pos[4]; FVector2D UV[4];
		MCFishing_BobberQuad(P, Pos, UV); // FishingHookRenderer.java:42-45 verts (x - 0.5, y - 0.5, 0) with uvs (1,1),(1,1),(1,0),(0,0)
		// Color -1 (:104), light state.lightCoords (:42-45,107), normal (0,1,0) (:108), opaque entityCutoutCull (:23).
		MCVis_Quad(Out.FindOrAdd(TEXT("mob/fishing/fishing_hook")), Pos, UV, P.Normal(0.0, 1.0, 0.0), FColor::White, Ctx.Light, true);
		return;
	}
	if (T == TEXT("experience_orb"))
	{
		// ExperienceOrb.java:336-359 getIcon thresholds on the synced value (MCKey::ExperienceOrb::DATA_VALUE).
		const int32 Value = Ctx.Int(MCKey::ExperienceOrb::DATA_VALUE);
		int32 Icon = Value >= 2477 ? 10 : Value >= 1237 ? 9 : Value >= 617 ? 8 : Value >= 307 ? 7 : Value >= 149 ? 6
			: Value >= 73 ? 5 : Value >= 37 ? 4 : Value >= 17 ? 3 : Value >= 7 ? 2 : (Value >= 3 ? 1 : 0);
		TArray<FMCFlatQuad> Quads;
		int32 LightBoost = 0;
		MCOrb_Build(Icon, Ctx.Age, Ctx.Camera, Quads, LightBoost); // UVs, colour wave and camera pose: ExperienceOrbRenderer.java:35-55,73-78
		// getBlockLightLevel = clamp(super + 7, 0, 15) (ExperienceOrbRenderer.java:26-28); sky level unboosted.
		const FVector2D Light(FMath::Clamp((int32)(Ctx.Light.X / 16.0F) + LightBoost, 0, 15) * 16, Ctx.Light.Y);
		for (const FMCFlatQuad& Q : Quads)
		{
			// Q.Color is ARGB with alpha 128 (ExperienceOrbRenderer.java:74), so the int is negative when opaque.
			const FColor C((uint8)(Q.Color >> 16), (uint8)(Q.Color >> 8), (uint8)Q.Color, (uint8)(Q.Color >> 24));
			// entityTranslucent (ExperienceOrbRenderer.java:18); vertex() sets light state.lightCoords and normal (0,1,0) (:73-78).
			MCVis_Quad(Out.FindOrAdd(TEXT("mob/experience/experience_orb|a")), Q.P, Q.UV, Q.N, C, Light, true);
		}
		return;
	}
	FMCProjectileLook Look;
	if (!MCProjectile_Look(T, Look)) return;
	const FVector2D Light = MCVis_Light(Ctx.Light, Look.bFullBright); // fullBright renderers override getBlockLightLevel to 15 (MCVisualCtx.h:27)
	FMCPose P;
	mcm::RenderState State;
	State.partialTicks = Ctx.Partial;
	State.ageInTicks = Ctx.Age; // EntityRenderer.java:168 ageInTicks = tickCount + partialTicks

	if (T == TEXT("arrow") || T == TEXT("spectral_arrow"))
	{
		const float Shake = MCProjectile_ArrowShake((float)ShakeTime, Ctx.Partial); // ArrowRenderer.java:39 state.shake = shakeTime - partialTicks
		if (!Model) Model = MCObject_MakeModel("ArrowModel", Look.ModelLayer);
		MCProjectile_ArrowPose(P, Ctx.YRot, Ctx.XRot); // ArrowRenderer.java:24-25, rotations extracted with partialTicks (:37-38)
		FString Tex = TEXT("mob/projectiles/arrow");
		if (T == TEXT("spectral_arrow")) Tex = TEXT("mob/projectiles/arrow_spectral"); // SpectralArrowRenderer.java:8,16
		else if (Ctx.Int(MCKey::Arrow::ID_EFFECT_COLOR, -1) > 0) Tex = TEXT("mob/projectiles/arrow_tipped"); // TippableArrowRenderer.java:9,16,25 entity.getColor() > 0
		// ArrowModel.java:37-43 setupAnim adds -sin(shake*3)*shake degrees to root zRot when shake > 0; State.shake stays 0 (MCRenderStateFields.inl:214)
		// and the degree value is added to the root after setupAnim, converted to the radians root zRot uses (MCEntityPoses.generated.cpp:1879).
		if (Model) { Model->setupAnim(State); Model->root->zRot += FMath::DegreesToRadians(MCProjectile_ArrowShakeRotDeg(Shake)); MCVis_Part(*Model->root, P, Tex, false, Light, Out); } // opaque (ArrowModel.java:20)
	}
	else if (T == TEXT("trident"))
	{
		if (!Model) Model = MCObject_MakeModel("TridentModel", Look.ModelLayer);
		MCProjectile_TridentPose(P, Ctx.YRot, Ctx.XRot); // ThrownTridentRenderer.java:30-31, rotations with partialTicks (:54-55)
		if (Model) { Model->setupAnim(State); MCVis_Part(*Model->root, P, TEXT("mob/trident/trident"), false, Light, Out); } // ThrownTridentRenderer.java:18,37; opaque entitySolid (TridentModel.java:18)
		if (Model && Ctx.Int(MCKey::ThrownTrident::ID_FOIL) != 0) MCGaps_TridentGlint(*Model->root, P, Light, Out); // ThrownTrident.java:32,104 ID_FOIL (set :45) -> entitySolidGlint (ThrownTridentRenderer.java:32-35)
	}
	else if (!Look.ItemName.IsEmpty() && T != TEXT("firework_rocket"))
	{
		// ThrownItemRenderer.java:35-42: scale then rotate(camera.orientation), item submitted in the GROUND context (:50).
		int32 ItemId = 0; FMCItemTints ItemTint;
		if (const FMCMetaValue* V = Ctx.R ? Ctx.R->Metadata.Find(MCKey::ThrowableItemProjectile::DATA_ITEM_STACK) : nullptr) { ItemId = V->ItemId; ItemTint = MCPackItem_Tints(*V); } // ITEM_STACK wire id (MCEntityStore.h:28-30)
		if (ItemId <= 0) ItemId = MCItemModels::IdOf(Look.ItemName); // Class default item when nothing is synched
		MCProjectile_ThrownItemPose(P, Look.Scale, Ctx.Camera); // ThrownItemRenderer.java:37-38
		if (ItemId > 0) MCItemModels::Emit(ItemId, EMCItemContext::Ground, P, Light, Out, FVector::ZeroVector, 255, &ItemTint);
	}
	else if (T == TEXT("firework_rocket"))
	{
		// FireworkEntityRenderer.java:24-33: rotate(camera), shotAtAngle -> ZP 180, YP 180, XP 90, item in GROUND context (:44).
		int32 ItemId = 0; FMCItemTints ItemTint;
		if (const FMCMetaValue* V = Ctx.R ? Ctx.R->Metadata.Find(MCKey::FireworkRocketEntity::DATA_ID_FIREWORKS_ITEM) : nullptr) { ItemId = V->ItemId; ItemTint = MCPackItem_Tints(*V); } // ITEM_STACK firework stack
		if (ItemId <= 0) ItemId = MCItemModels::IdOf(TEXT("firework_rocket")); // FireworkRocketEntity default item
		MCProjectile_FireworkPose(P, Ctx.Int(MCKey::FireworkRocketEntity::DATA_SHOT_AT_ANGLE) != 0, Ctx.Camera); // FireworkEntityRenderer.java:25-30, :43
		if (ItemId > 0) MCItemModels::Emit(ItemId, EMCItemContext::Ground, P, Light, Out, FVector::ZeroVector, 255, &ItemTint); // Light is Ctx.Light: no fullbright override
	}
	else if (T == TEXT("dragon_fireball"))
	{
		// DragonFireballRenderer.java:30-31 scale(2) then rotate(camera.orientation); custom quad, no model.
		MCProjectile_DragonFireballPose(P, Ctx.Camera);
		FVector Pos[4]; FVector2D UV[4];
		MCProjectile_DragonFireballQuad(P, Pos, UV); // :41-56 verts (x - 0.5, y - 0.25, 0), uvs (0,1),(1,1),(1,0),(0,0)
		// Color -1 (:32), normal (0,1,0) (:56), light fullbright (:23-25), opaque entityCutout (:17).
		MCVis_Quad(Out.FindOrAdd(TEXT("mob/enderdragon/dragon_fireball")), Pos, UV, P.Normal(0.0, 1.0, 0.0), FColor::White, Light, true);
	}
	else if (T == TEXT("leash_knot"))
	{
		if (!Model) Model = MCObject_MakeModel("LeashKnotModel", Look.ModelLayer);
		MCProjectile_LeashKnotPose(P); // LeashKnotRenderer.java:25 scale(-1,-1,1)
		if (Model) { Model->setupAnim(State); MCVis_Part(*Model->root, P, TEXT("mob/lead_knot/lead_knot"), false, Light, Out); } // :14,26; opaque entityCutout (LeashKnotModel.java:17)
	}
	else if (T == TEXT("evoker_fangs"))
	{
		// EvokerFangs.java:138-145 getAnimationProgress: 0 before the attack event, then closes over 20 ticks once lifeTicks - 2 runs out.
		float BiteProgress = 0.0F;
		if (bAttackStarted)
		{
			const int32 Remaining = LifeTicks - 2; // :141 remainingLife = lifeTicks - 2 (LIFE_OFFSET :23)
			BiteProgress = Remaining <= 0 ? 1.0F : 1.0F - ((float)Remaining - Ctx.Partial) / 20.0F; // :142-144, ATTACK_DURATION 20 (:22)
		}
		if (BiteProgress == 0.0F) return; // EvokerFangsRenderer.java:26-27: nothing submitted before the attack
		State.biteProgress = BiteProgress; // EvokerFangsRenderer.java:45; the generated EvokerFangsModel.setupAnim reads it (MCEntityPoses.generated.cpp:3714)
		MCProjectile_EvokerFangsPose(P, Ctx.R ? Ctx.R->Yaw : 0.0F, BiteProgress); // EvokerFangsRenderer.java:29, :44 getYRot() is NOT interpolated
		if (!Model) Model = MCObject_MakeModel("EvokerFangsModel", Look.ModelLayer);
		if (Model) { Model->setupAnim(State); MCVis_Part(*Model->root, P, TEXT("mob/illager/evoker_fangs"), false, Light, Out); } // :15,32; opaque entityCutout (EvokerFangsModel.java:21-22)
	}
	else if (T == TEXT("end_crystal"))
	{
		State.ageInTicks = (float)CrystalTime + Ctx.Partial; // EndCrystalRenderer.java:58: entity.time + partialTicks, not tickCount
		State.showsBottom = Ctx.Int(MCKey::EndCrystal::DATA_SHOW_BOTTOM, 1) != 0; // :59; EndCrystal.java:27-28,50 default true
		if (!Model) Model = MCObject_MakeModel("EndCrystalModel", Look.ModelLayer);
		MCProjectile_EndCrystalPose(P); // EndCrystalRenderer.java:29-30 scale(2), translate(0,-0.5,0)
		if (Model) { Model->setupAnim(State); MCVis_Part(*Model->root, P, TEXT("mob/end_crystal/end_crystal"), false, Light, Out); } // :18,31; opaque entityCutout (EndCrystalModel.java:26); setupAnim reads showsBottom and ageInTicks (MCEntityPoses.generated.cpp:3449-3451)
		// Beam (EndCrystalRenderer.java:33-41): submitted on the entity base pose AFTER popPose (:32), translated by beamOffset (:39).
		const FMCMetaValue* V = Ctx.R ? Ctx.R->Metadata.Find(MCKey::EndCrystal::DATA_BEAM_TARGET) : nullptr;
		if (V && V->IntVal != 0) // OPTIONAL_BLOCK_POS presence flag (EndCrystal.java:24-26,49 default empty)
		{
			int32 BX = 0, BY = 0, BZ = 0;
			FMCReader::UnpackBlockPos(V->LongVal, BX, BY, BZ); // MCBuffer.h:203 X[63:38] Z[37:12] Y[11:0]
			const FVector Off(BX + 0.5 - Ctx.At.X, BY + 0.5 - Ctx.At.Y, BZ + 0.5 - Ctx.At.Z); // :62 Vec3.atCenterOf(beamTarget).subtract(getPosition(partialTicks))
			FMCPose BP;
			BP.Translate(Off.X, Off.Y, Off.Z); // :39 poseStack.translate(beamOffset) on the popped stack
			const float DX = -(float)Off.X, DY = -(float)Off.Y + MCProjectile_EndCrystalBobY(State.ageInTicks), DZ = -(float)Off.Z; // :36-38 deltas, :40 -deltaY + getY(ageInTicks)
			const float HLen = mcm::Mth::sqrt(DX * DX + DZ * DZ); // EnderDragonRenderer.java:137 horizontalLength
			const float Len = mcm::Mth::sqrt(DX * DX + DY * DY + DZ * DZ); // :138 length
			BP.Translate(0.0, 2.0, 0.0); // :140
			BP.Rot(1, (float)(-FMath::Atan2((double)DZ, (double)DX)) - (float)(UE_DOUBLE_PI / 2.0)); // :141 rotate(Axis.YP, radians): -atan2(dZ, dX) - PI/2
			BP.Rot(0, (float)(-FMath::Atan2((double)HLen, (double)DY)) - (float)(UE_DOUBLE_PI / 2.0)); // :142 rotate(Axis.XP, radians): -atan2(hLen, dY) - PI/2
			const float V0 = 0.0F - State.ageInTicks * 0.01F; // :143
			const float V1 = Len / 32.0F - State.ageInTicks * 0.01F; // :144
			const FVector N = BP.Normal(0.0, -1.0, 0.0); // :163,169,175,181 setNormal(pose, 0,-1,0)
			FMCModelMesh& M = Out.FindOrAdd(TEXT("mob/end_crystal/end_crystal_beam|t")); // endCrystalBeam translucent (EnderDragonRenderer.java:29,35); light is the crystal's lightCoords (:40)
			float LastSin = 0.0F, LastCos = 0.75F, LastU = 0.0F; // :150-152
			for (int32 I = 1; I <= 8; ++I) // :154 one quad per segment
			{
				const float S = mcm::Mth::sin(I * (float)(UE_DOUBLE_PI * 2.0) / 8.0F) * 0.75F; // :155
				const float C = mcm::Mth::cos(I * (float)(UE_DOUBLE_PI * 2.0) / 8.0F) * 0.75F; // :156
				const float U = (float)I / 8.0F; // :157
				FVector Pos[4] = { BP.Point(LastSin * 0.2F, LastCos * 0.2F, 0.0F), BP.Point(LastSin, LastCos, Len), BP.Point(S, C, Len), BP.Point(S * 0.2F, C * 0.2F, 0.0F) }; // :158,164,170,176
				FVector2D UV[4] = { FVector2D(LastU, V0), FVector2D(LastU, V1), FVector2D(U, V1), FVector2D(U, V0) }; // :160,166,172,178
				const int32 B = M.P.Num();
				MCVis_Quad(M, Pos, UV, N, FColor::White, Light, true); // outer verts color -1 (:165,171)
				M.C[B] = FColor(0, 0, 0, 255); M.C[B + 3] = FColor(0, 0, 0, 255); // inner verts color -16777216 (:159,177)
				LastSin = S; LastCos = C; LastU = U; // :182-184
			}
		}
	}
	else if (T == TEXT("shulker_bullet"))
	{
		State.yRot = Ctx.YRot; State.xRot = Ctx.XRot; // ShulkerBulletRenderer.java:56-57 interpolated; the generated ShulkerBulletModel.setupAnim reads them (MCEntityPoses.generated.cpp:4674-4675)
		if (!Model) Model = MCObject_MakeModel("ShulkerBulletModel", Look.ModelLayer);
		MCProjectile_ShulkerBulletPose(P, Ctx.Age); // :36-41 tc = state.ageInTicks (= Ctx.Age, not overridden), translate/rotations/scale(-0.5,-0.5,0.5)
		if (Model)
		{
			Model->setupAnim(State);
			MCVis_Part(*Model->root, P, TEXT("mob/shulker/spark"), false, Light, Out); // :19,42 solid pass, opaque entityCutout (ShulkerBulletModel.java:17); fullbright light (:28-30)
			P.Scale(1.5, 1.5, 1.5); // :43 glow pass scale
			// :44-45 order(1).submitModel(entityTranslucent, lightCoords, NO_OVERLAY, 654311423): 0x26FFFFFF -> white tint, alpha 38; order is not representable here.
			FMCModelMesh& Glow = Out.FindOrAdd(TEXT("mob/shulker/spark|a")); MCModel_Emit(*Model->root, P, FColor::White, 38, 0, Glow); while (Glow.L.Num() < Glow.P.Num()) Glow.L.Add(Light); // "|a": vertex alpha is opacity
		}
	}
	else if (T == TEXT("wither_skull"))
	{
		State.isDangerous = Ctx.Int(MCKey::WitherSkull::DATA_DANGEROUS) != 0; // WitherSkullRenderer.java:62; animationPos stays 0 (:63)
		State.yRot = Ctx.YRot; State.xRot = Ctx.XRot; // :64-65 interpolated; the generated SkullModel.setupAnim reads them (MCEntityPoses.generated.cpp:4762-4763)
		if (!Model) Model = MCObject_MakeModel("SkullModel", Look.ModelLayer); // WitherSkullRenderer.java:26 uses SkullModel
		MCProjectile_WitherSkullPose(P); // :44 scale(-1,-1,1)
		if (Model)
		{
			Model->setupAnim(State);
			// :52-54 texture switches on isDangerous; SkullModelBase render type entityTranslucent (SkullModelBase.java:9) -> "|t"; fullbright light (:36-38).
			MCVis_Part(*Model->root, P, State.isDangerous ? TEXT("mob/wither/wither_invulnerable") : TEXT("mob/wither/wither"), true, Light, Out);
		}
	}
	else if (T == TEXT("llama_spit"))
	{
		MCProjectile_LlamaSpitPose(P, Ctx.YRot, Ctx.XRot); // LlamaSpitRenderer.java:25-27, rotations with partialTicks (:39-40)
		if (!Model) Model = MCObject_MakeModel("LlamaSpitModel", Look.ModelLayer);
		if (Model) { Model->setupAnim(State); MCVis_Part(*Model->root, P, TEXT("mob/llama/llama_spit"), false, Light, Out); } // :15,28; opaque entityCutout (LlamaSpitModel.java:16)
	}
	else if (T == TEXT("wind_charge") || T == TEXT("breeze_wind_charge"))
	{
		// WindChargeRenderer.java:24-34: NO pose transform and no light override; the model spins in setupAnim from ageInTicks
		// (MCEntityPoses.generated.cpp:5234-5235). BREEZE_WIND uses Lighting.NONE (EntityRenderPipelineVariant.java:263-268), so the submit is unlit.
		if (!Model) Model = MCObject_MakeModel("WindChargeModel", Look.ModelLayer);
		if (Model) { Model->setupAnim(State); MCGaps_WindCharge(*Model->root, P, Ctx.Age, Light, Out); } // :15,25-33 texture and lightCoords (:30); uv offset :29, RenderTypes.java:720-729
	}
}