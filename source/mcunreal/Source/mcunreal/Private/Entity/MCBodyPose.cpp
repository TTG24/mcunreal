#include "Entity/MCBodyPose.h"
#include "Entity/MCBabyDims.h"
#include "Entity/MCEntityKeys.generated.h"
#include "Entity/MCEntityStore.h"
#include "Entity/MCHumanoidGear.h" // MCGear_IsSkull
#include "Player/MCPhysics.h"
#include "Net/MCConnection.h"
#include "Sound/MCSoundLoops.h"
#include "World/MCBlockRegistry.h"
#include "Gui/MCGuiOps.h"
#include "Gui/MCHud.h"
#include "World/MCEnvironment.h"

namespace
{
	float MCBody_FlipDegrees(const FString& Type) // getFlipDegrees: default 90 (LivingEntityRenderer.java:187-189); the three overrides return 180 (SpiderRenderer.java:24-26, SilverfishRenderer.java:17-19, EndermiteRenderer.java:17-19)
	{
		return Type == TEXT("spider") || Type == TEXT("cave_spider") || Type == TEXT("silverfish") || Type == TEXT("endermite") ? 180.0f : 90.0f;
	}

	bool MCBody_IsShaking(const FString& Type, const mcm::RenderState& S, const FMCEntityRecord& R) // isShaking overrides; the LivingEntityRenderer.java:151-153 default is isFullyFrozen. Self-contained from R.Metadata, same formulas as MCMobStateE.cpp:23-35 (zoglin has no S.isConverting there, MCMobStateE.cpp:50-51)
	{
		const auto MetaI = [&R](int32 K) { const FMCMetaValue* V = R.Metadata.Find(K); return V ? V->IntVal : 0; };
		const bool bFrozen = MetaI(MCKey::Entity::DATA_TICKS_FROZEN) >= 140; // Entity.isFullyFrozen (Entity.java:2926-2932)
		const bool bOverworld = FMCEnvironment::Get().Float(TEXT("minecraft:gameplay/piglins_zombify")) != 0.0f; // PIGLINS_ZOMBIFY, everywhere but in the Nether (AbstractPiglin.java:103-107, Hoglin.java:295-299)
		if (Type == TEXT("skeleton") || Type == TEXT("stray") || Type == TEXT("wither_skeleton") || Type == TEXT("bogged") || Type == TEXT("parched"))
			return Type == TEXT("skeleton") ? MetaI(MCKey::Skeleton::DATA_STRAY_CONVERSION_ID) != 0 : bFrozen; // AbstractSkeletonRenderer.java:31-33 returns state.isShaking; Skeleton.java:43-45 the stray-conversion bool, AbstractSkeleton.java:205-207 the rest isFullyFrozen
		if (Type == TEXT("zombie") || Type == TEXT("husk") || Type == TEXT("drowned") || Type == TEXT("frostbite"))
			return bFrozen || MetaI(MCKey::Zombie::DATA_DROWNED_CONVERSION_ID) != 0 || MetaI(MCKey::Zombie::DATA_FROSTBITE_CONVERSION_ID) != 0; // AbstractZombieRenderer.java:30-32 super || state.isConverting; Zombie.java:179-185 the two ConversionTrackers (Frostbite.java:40 extends RangedZombie -> Zombie)
		if (Type == TEXT("zombie_villager"))
			return bFrozen || MetaI(MCKey::ZombieVillager::DATA_CONVERTING_ID) != 0; // ZombieVillagerRenderer.java:58-60; ZombieVillager.java:195-197 isConverting is the synced bool
		if (Type == TEXT("piglin") || Type == TEXT("piglin_brute"))
			return bFrozen || (MetaI(MCKey::AbstractPiglin::DATA_IMMUNE_TO_ZOMBIFICATION) == 0 && (MetaI(MCKey::Mob::DATA_MOB_FLAGS_ID) & 1) == 0 && bOverworld); // PiglinRenderer.java:55-57; AbstractPiglin.java:103-107 !immune && !isNoAi (MOB flag 1, Mob.java:1334-1336) && zombify
		if (Type == TEXT("hoglin") || Type == TEXT("zoglin"))
			return bFrozen || (MetaI(MCKey::Hoglin::DATA_IMMUNE_TO_ZOMBIFICATION) == 0 && (MetaI(MCKey::Mob::DATA_MOB_FLAGS_ID) & 1) == 0 && bOverworld); // HoglinRenderer.java:25-27 covers hoglin and zoglin (ZoglinRenderer extends HoglinRenderer); Hoglin.java:295-299
		if (Type == TEXT("strider"))
			return bFrozen || S.isSuffocating; // StriderRenderer.java:59-61 super || state.isSuffocating (set MCMobStateC.cpp:120)
		return bFrozen; // no override: zombified_piglin, villager and every other type keep the LivingEntityRenderer.java:151-153 default
	}

	// LivingEntityRenderer.setupRotations (:155-185), the common part every type calls (or replaces). BodyRot is by value: the shake wobble at :156-158 also feeds the sleeping angle at :177.
	void MCBody_SetupRotations(const FString& Type, const mcm::RenderState& S, const FMCEntityRecord& R, FMCPose& P, float BodyRot, float EntityScale)
	{
		if (MCBody_IsShaking(Type, S, R)) BodyRot += (float)(FMath::Cos(FMath::FloorToFloat(S.ageInTicks) * 3.25f) * UE_DOUBLE_PI * 0.4); // :156-158 Math.cos(Mth.floor(ageInTicks) * 3.25F) * PI * 0.4F; the radians value lands in a degrees rotation, vanilla quirk ported as-is
		const bool bSleeping = S.pose == 2; // Pose.SLEEPING ordinal 2 (EPoseId, MCEntityRender.cpp:51); :160, :175 hasPose(Pose.SLEEPING)
		if (!bSleeping) P.Deg(YP, 180.0f - BodyRot); // :160-162
		if (S.deathTime > 0.0f)
		{
			float Fall = FMath::Min(FMath::Sqrt((S.deathTime - 1.0f) / 20.0f * 1.6f), 1.0f); // :164-169 sqrt clamped to 1
			P.Deg(ZP, Fall * MCBody_FlipDegrees(Type)); // :171 fall * getFlipDegrees()
		}
		else if (S.isAutoSpinAttack) { P.Deg(XP, -90.0f - S.xRot); P.Deg(YP, S.ageInTicks * -75.0f); } // :172-174, LIVING_ENTITY_FLAGS & 4 (LivingEntity.java:3257)
		else if (bSleeping) { const int32 D = S.bedOrientation; P.Deg(YP, D == 3 ? 90.0f : D == 4 ? 0.0f : D == 2 ? 270.0f : D == 5 ? 180.0f : BodyRot); P.Deg(ZP, MCBody_FlipDegrees(Type)); P.Deg(YP, 270.0f); } // :175-180, sleepDirectionToRotation (:141-149); no bed = bodyRot
		else if (S.isUpsideDown) { P.Translate(0, (MCEntity_Box(R).Y + 0.1f) / EntityScale, 0); P.Deg(ZP, 180.0f); } // :181-184; boundingBoxHeight = entity.getBbHeight() (EntityRenderer.java:169-170), MCEntity_Box is the project's hitbox stand-in (MCBabyDims.h:33)
	}

	float MCBody_Gaussian(const FMCEntityRecord& R) // RandomSource.nextGaussian (EndermanRenderer.java:33); Box-Muller from the record's per-entity stream, the renderer's own RandomSource has no synced seed
	{
		const float U1 = FMath::Max(R.RandStream.GetFraction(), 1.0e-7f), U2 = R.RandStream.GetFraction();
		return FMath::Sqrt(-2.0f * FMath::Loge(U1)) * FMath::Cos(2.0f * UE_DOUBLE_PI * U2);
	}
}

void MCBody_Pose(const FString& Type, const mcm::RenderState& S, const FMCEntityRecord& R, FMCPose& P)
{
	if (Type == TEXT("ender_dragon")) // EnderDragonRenderer.java:28 extends EntityRenderer, so submit :48-55 REPLACES the whole LivingEntityRenderer sequence: no bed translate, no entity scale, no setupRotations
	{
		const float YR = S.getHistoricalPos(7).YRot; // :49 state.getHistoricalPos(7).yRot()
		const float ROT2 = (float)(S.getHistoricalPos(5).y() - S.getHistoricalPos(10).y()); // :50 (float)(getHistoricalPos(5).y() - getHistoricalPos(10).y())
		P.Deg(YP, -YR); // :51 rotateDegrees(Axis.YP, -yr)
		P.Deg(XP, ROT2 * 10.0f); // :52 rotateDegrees(Axis.XP, rot2 * 10.0F)
		P.Translate(0, 0, 1); // :53
		P.Scale(-1, -1, 1); // :54
		P.Translate(0, -1.501f, 0); // :55
		return;
	}
	// LivingEntityRenderer.submit :74-89 in Java order.
	if (S.pose == 2 && S.bedOrientation >= 2) // :76-82 the sleeper lies towards the head end of the bed
	{
		const double Head = S.eyeHeight - 0.1f; const int32 D = S.bedOrientation;
		P.Translate(-(D == 4 ? -1 : D == 5 ? 1 : 0) * Head, 0, -(D == 2 ? -1 : D == 3 ? 1 : 0) * Head);
	}
	const float EntScale = S.scale; // :84-85 state.scale = entity.getScale() (:267), the synced scale attribute
	P.Scale(EntScale, EntScale, EntScale);
	const FMCEntityFluid Fluid = MCEntity_Fluid(R); const bool bInWater = Fluid.bInWater; // state.isInWater = entity.isInWater() (:277); S.isInWater is never set by the extractors
	const float BodyRot = S.bodyRot;
	if (Type == TEXT("pufferfish")) P.Translate(0, mcm::Mth::cos(S.ageInTicks * 0.05f) * 0.08f, 0); // PufferfishRenderer.java:55-57 translate BEFORE super
	if (Type == TEXT("armor_stand")) { P.Deg(YP, 180.0f - BodyRot); if (S.wiggle < 5.0f) P.Deg(YP, mcm::Mth::sin(S.wiggle / 1.5f * UE_DOUBLE_PI) * 3.0f); } // ArmorStandRenderer.java:73-78 REPLACES super; wiggle = gameTime - lastHit + pt (:65), Extract pins it to 100 (MCEntityRender.cpp:196) so the wobble never fires
	else if (Type == TEXT("squid") || Type == TEXT("glow_squid")) { P.Translate(0, S.isBaby ? 0.25 : 0.5, 0); P.Deg(YP, 180.0f - BodyRot); P.Deg(XP, S.xBodyRot); P.Deg(YP, S.zBodyRot); P.Translate(0, S.isBaby ? -0.6 : -1.2, 0); } // SquidRenderer.java:34-40 REPLACES super; xBodyRot/zBodyRot set MCMobStateD.cpp:138-139
	else if (Type == TEXT("player") || Type == TEXT("mannequin")) // AvatarRenderer.setupRotations (:256-280), each branch calls super first
	{
		if (S.isFallFlying)
		{
			MCBody_SetupRotations(Type, S, R, P, BodyRot, EntScale); // :260 super
			const float FS = FMath::Clamp(S.fallFlyingTimeInTicks * S.fallFlyingTimeInTicks / 100.0f, 0.0f, 1.0f); // :261 fallFlyingScale (AvatarRenderState.java:33-35); fallFlyingTimeInTicks set in Extract from the A[0] fallFlyTicks counter
			if (!S.isAutoSpinAttack) P.Deg(XP, FS * (-90.0f - S.xRot)); // :262-264
			if (S.shouldApplyFlyingYRot) P.Rot(YP, S.flyingYRot); // :266-268 rotate RADIANS; both fields set in Extract (AvatarRenderer.java:191-204)
		}
		else if (S.swimAmount > 0.0f)
		{
			MCBody_SetupRotations(Type, S, R, P, BodyRot, EntScale); // :270 super
			const float TX = bInWater ? -90.0f - S.xRot : -90.0f; // :271 targetXRot = state.isInWater ? -90 - xRot : -90
			P.Deg(XP, mcm::Mth::lerp(S.swimAmount, 0.0f, TX)); // :272-273 Mth.lerp(swimAmount, 0, targetXRot)
			if (S.isVisuallySwimming) P.Translate(0, -1.0, 0.3); // :274-276
		}
		else MCBody_SetupRotations(Type, S, R, P, BodyRot, EntScale); // :278 super
	}
	else
	{
		MCBody_SetupRotations(Type, S, R, P, Type == TEXT("shulker") ? BodyRot + 180.0f : BodyRot, EntScale); // :86 super; ShulkerRenderer.java:74-75 passes bodyRot + 180
		if (Type == TEXT("cat") && S.lieDownAmount > 0.0f) { P.Translate(0.4f * S.lieDownAmount, 0.15f * S.lieDownAmount, 0.1f * S.lieDownAmount); P.Deg(ZP, mcm::Mth::rotLerp(S.lieDownAmount, 0.0f, 90.0f)); if (S.isLyingOnTopOfSleepingPlayer) P.Translate(0.15f * S.lieDownAmount, 0, 0); } // CatRenderer.java:43-53
		else if (Type == TEXT("cod")) { P.Deg(YP, 4.3f * mcm::Mth::sin(0.6f * S.ageInTicks)); if (!bInWater) { P.Translate(0.1f, 0.1f, -0.1f); P.Deg(ZP, 90.0f); } } // CodRenderer.java:29-37
		else if (Type == TEXT("salmon")) { const float Amp = bInWater ? 1.0f : 1.3f, Ang = bInWater ? 1.0f : 1.7f; P.Deg(YP, Amp * 4.3f * mcm::Mth::sin(Ang * 0.6f * S.ageInTicks)); if (!bInWater) { P.Translate(0.2f, 0.1f, 0); P.Deg(ZP, 90.0f); } } // SalmonRenderer.java:40-55
		else if (Type == TEXT("tropical_fish")) { P.Deg(YP, 4.3f * mcm::Mth::sin(0.6f * S.ageInTicks)); if (!bInWater) { P.Translate(0.2f, 0.1f, 0); P.Deg(ZP, 90.0f); } } // TropicalFishRenderer.java:67-75
		else if (Type == TEXT("drowned") && S.swimAmount > 0.0f) { const float RX = mcm::Mth::lerp(S.swimAmount, 0.0f, -10.0f - S.xRot), PY = MCEntity_Box(R).Y / 2.0f / EntScale; P.Translate(0, PY, 0); P.Deg(XP, RX); P.Translate(0, -PY, 0); } // DrownedRenderer.java:42-50 rotateAround(Axis.XP.rotationDegrees(rotationX), 0, bbHeight / 2 / entityScale, 0) = translate(pivot), rotate, translate(-pivot)
		else if (Type == TEXT("fox") && (S.isPouncing || S.isFaceplanted)) P.Deg(XP, -S.xRot); // FoxRenderer.java:47-52
		else if (Type == TEXT("iron_golem") && !(S.walkAnimationSpeed < 0.01f)) P.Deg(ZP, 6.5f * mcm::Mth::triangleWave(S.walkAnimationPos + 6.0f, 13.0f)); // IronGolemRenderer.java:49-57 triangleWave(walkAnimationPos + 6, 13) * 6.5
		else if (Type == TEXT("panda")) // PandaRenderer.java:88-143
		{
			if (S.rollTime > 0.0f)
			{
				const float RT = S.rollTime - (float)mcm::Mth::floor(S.rollTime); // :89 Mth.frac(rollTime)
				const int32 RP = mcm::Mth::floor(S.rollTime), NRP = RP + 1; // :90-91 Mth.floor(rollTime), nextRollPos
				const float Y = S.isBaby ? 0.3f : 0.8f; // :93
				auto Angle = [RT](float A, float B, int32 N, float Thresh) { return N < Thresh ? mcm::Mth::lerp(RT, A, B) : A; }; // getAngle (:146-148) nextRollPos < threshold ? lerp : thisAngle
				if (RP < 8) { const float A = Angle(90.0f * RP / 7.0f, 90.0f * NRP / 7.0f, NRP, 8.0f); P.Translate(0, (Y + 0.2f) * (A / 90.0f), 0); P.Deg(XP, -A); } // :94-99
				else if (RP < 16) { const float A = Angle(90.0f + 90.0f * ((RP - 8.0f) / 7.0f), 90.0f + 90.0f * ((NRP - 8.0f) / 7.0f), NRP, 16.0f); P.Translate(0, Y + 0.2f + (Y - 0.2f) * (A - 90.0f) / 90.0f, 0); P.Deg(XP, -A); } // :100-106 internalRollCounter = (rollPos - 8) / 7
				else if (RP < 24) { const float A = Angle(180.0f + 90.0f * ((RP - 16.0f) / 7.0f), 180.0f + 90.0f * ((NRP - 16.0f) / 7.0f), NRP, 24.0f); P.Translate(0, Y + Y * (270.0f - A) / 90.0f, 0); P.Deg(XP, -A); } // :107-113
				else if (RP < 32) { const float A = Angle(270.0f + 90.0f * ((RP - 24.0f) / 7.0f), 270.0f + 90.0f * ((NRP - 24.0f) / 7.0f), NRP, 32.0f); P.Translate(0, Y * ((360.0f - A) / 90.0f), 0); P.Deg(XP, -A); } // :114-120, :114 rollPos < 32 is an int compare
			}
			if (S.sitAmount > 0.0f) { P.Translate(0, 0.8f * S.sitAmount, 0); P.Deg(XP, mcm::Mth::lerp(S.sitAmount, S.xRot, S.xRot + 90.0f)); P.Translate(0, -1.0f * S.sitAmount, 0); if (S.isScared) { P.Deg(YP, (float)(FMath::Cos(S.ageInTicks * 1.25f) * UE_DOUBLE_PI * 0.05)); if (S.isBaby) P.Translate(0, 0.8, 0.55); } } // :124-136; :130 Math.cos radians value fed to rotateDegrees, vanilla quirk; isScared is always false (MCMobStateB.cpp:176)
			if (S.lieOnBackAmount > 0.0f) { const float Y = S.isBaby ? 0.5f : 1.3f; P.Translate(0, Y * S.lieOnBackAmount, 0); P.Deg(XP, mcm::Mth::lerp(S.lieOnBackAmount, S.xRot, S.xRot + 180.0f)); } // :138-143
		}
		else if (Type == TEXT("phantom")) P.Deg(XP, S.xRot); // PhantomRenderer.java:40-43 super then rotate XP(xRot)
		if (Type == TEXT("shulker")) // ShulkerRenderer.java:76 rotateAround(state.attachFace.getOpposite().getRotation(), 0, 0.5, 0); attachFace is the synced Direction ordinal, default DOWN = 0 (MCMobStateG.cpp:157)
		{
			P.Translate(0, 0.5, 0);
			switch (S.attachFace ^ 1) // getOpposite flips bit 0: DOWN(0)<->UP(1), NORTH(2)<->SOUTH(3), WEST(4)<->EAST(5) (Direction.java:32-37)
			{
			case 0: P.Deg(XP, 180.0); break; // DOWN rotationX(PI) (Direction.java:146)
			case 1: break; // UP identity (:147)
			case 2: P.Deg(XP, 90.0); P.Deg(ZP, 180.0); break; // NORTH rotationXYZ(PI/2, 0, PI) (:148); joml rotationXYZ = qx*qy*qz = Rx*Ry*Rz, right-multiplied in that order
			case 3: P.Deg(XP, 90.0); break; // SOUTH rotationX(PI/2) (:149)
			case 4: P.Deg(XP, 90.0); P.Deg(ZP, 90.0); break; // WEST rotationXYZ(PI/2, 0, PI/2) (:150)
			default: P.Deg(XP, 90.0); P.Deg(ZP, -90.0); break; // EAST rotationXYZ(PI/2, 0, -PI/2) (:151)
			}
			P.Translate(0, -0.5, 0);
		}
	}

	P.Scale(-1, -1, 1); // LivingEntityRenderer.java:87
	if (Type == TEXT("creeper")) { float g = S.swelling; const float Wob = 1.0f + mcm::Mth::sin(g * 100.0f) * g * 0.01f; g = FMath::Clamp(g, 0.0f, 1.0f); g *= g; g *= g; const float s = (1.0f + g * 0.4f) * Wob; P.Scale(s, (1.0f + g * 0.1f) / Wob, s); } // CreeperRenderer.java:20-29, unchanged from the old MCEntityRender.cpp block
	else if (Type == TEXT("slime") || Type == TEXT("magma_cube")) { if (Type == TEXT("slime")) { P.Scale(0.999, 0.999, 0.999); P.Translate(0, 0.001, 0); } const float Sz = S.size, W = 1.0f / (S.squish / (Sz * 0.5f + 1.0f) + 1.0f); P.Scale(W * Sz, 1.0f / W * Sz, W * Sz); } // SlimeRenderer.java:20-23 downscaleSlightly (:24-28) then AbstractCubeMobRenderer.scale (:19-22) applySizeAndSquish (:30-35)
	else if (Type == TEXT("sulfur_cube")) // SulfurCubeRenderer.scale and applySizeAndSquish, unchanged
	{
		P.Scale(0.999, 0.999, 0.999); P.Translate(0, 0.001, 0);
		const float Sz = S.size, W = 1.0f / ((R.Equip[6].IsEmpty() || MCGear_IsSkull(R.Equip[6]) ? S.squish / (Sz * 0.5f + 1.0f) : 0.0f) + 1.0f); P.Scale(W * Sz, 1.0f / W * Sz, W * Sz);
		if (S.fuseRemainingTicks < 10.0f && S.fuseRemainingTicks > 0.0f) { float g = FMath::Clamp(1.0f - S.fuseRemainingTicks / 10.0f, 0.0f, 1.0f); g *= g; g *= g; const float s = 1.0f + g * 0.3f; P.Scale(s, s, s); }
		const float Down = S.isBaby ? 1.0f : 0.5f; P.Scale(Down, Down, Down); P.Translate(0, (S.isBaby ? 1.24f : 0.98f) - (S.isInvisible ? 0.0f : 1.0f) / 16.0f, 0);
	}
	else if (Type == TEXT("wither")) { float Sc = 2.0f; if (S.invulnerableTicks > 0.0f) Sc -= S.invulnerableTicks / 220.0f * 0.5f; P.Scale(Sc, Sc, Sc); } // WitherBossRenderer.java:35-42; invulnerableTicks from the synced DATA_ID_INV key (MCMobStateF.cpp:83, :157)
	else if (Type == TEXT("phantom")) { const float Sz = 1.0f + 0.15f * S.size; P.Scale(Sz, Sz, Sz); P.Translate(0, 1.3125, 0.1875); } // PhantomRenderer.java:34-38, unchanged
	else if (Type == TEXT("player") || Type == TEXT("mannequin")) P.Scale(0.9375, 0.9375, 0.9375); // AvatarRenderer.java:137-140 scale 0.9375
	P.Translate(0, -1.501, 0); // LivingEntityRenderer.java:89
}

FVector MCBody_Offset(const FString& Type, const mcm::RenderState& S, const FMCEntityRecord& R)
{
	FVector O = FVector::ZeroVector;
	if (Type == TEXT("player") || Type == TEXT("mannequin")) { if (S.isCrouching) O.Y = S.scale * -2.0 / 16.0; } // AvatarRenderer.java:69 AvatarRenderer.java:69-72, :211-213
	else if (Type == TEXT("enderman") && S.isCreepy) { const double D = 0.02 * S.scale; O.X = MCBody_Gaussian(R) * D; O.Z = MCBody_Gaussian(R) * D; } // EndermanRenderer.java:29-37 d = 0.02 * state.scale, two nextGaussian on X and Z
	else if (Type == TEXT("shulker")) O = FVector(S.offsetX, S.offsetY, S.offsetZ); // ShulkerRenderer.java:29-31 state.renderOffset = getRenderPosition(partialTicks), the teleport interpolation offset (MCMobStateG.cpp:161)
	return O; // MC block units, added to At (MCEntityActor.cpp:642 scales by 100)
}

bool MCBody_IsUpsideDown(const FString& Type, const FMCEntityRecord& R)
{
	if (Type == TEXT("player")) // AvatarRenderer.java:282-288: cape shown -> player uses isPlayerUpsideDown (:290-292, the PROFILE name); the isModelPartShown(CAPE) model-part setting is client-side, never synced, treated as shown
	{
		const FMCTabList::FEntry* Prof = GMCHud.Tab.Known(R.Uuid); // the player list carries the profile names, same precedent as MCEntityActor.cpp:526
		return Prof && (Prof->Name == TEXT("Dinnerbone") || Prof->Name == TEXT("Grumm")); // isUpsideDownName (LivingEntityRenderer.java:233-235)
	}
	const FMCMetaValue* VName = R.Metadata.Find(MCKey::Entity::DATA_CUSTOM_NAME); // Entity.java:269, present == hasCustomName (:3422)
	const FString Name = VName && VName->Rich ? MCTextString(*VName->Rich) : FString(); // customName.getString(11) (:230)
	return Name == TEXT("Dinnerbone") || Name == TEXT("Grumm"); // EntityRenderer.isEntityUpsideDown (:228-235); mannequin is an AvatarlikeEntity but not a Player, so it takes the super path (:284)
}
bool MCBody_BedPosition(const FMCEntityRecord& R, FVector& Out)
{
	const FMCMetaValue* V = R.Metadata.Find(MCKey::LivingEntity::SLEEPING_POS_ID); const UMCConnection* C = MCSound_Connection(); if (!V || !V->IntVal || !C) return false;
	int32 X, Y, Z; FMCReader::UnpackBlockPos(V->LongVal, X, Y, Z); uint32 Id = C->GetBlockStateAt(X, Y, Z); const FMCBlockState* St = GMCBlockRegistry.GetState(Id); if (!St || !St->Name.EndsWith(TEXT("_bed"))) return false;
	if (St->Name == TEXT("straw_bed") && St->Props.FindRef(TEXT("part")) == TEXT("head")) // StrawBedBlock.getSleepHeight (:63-78): the height of the foot half
	{
		const FString F = St->Props.FindRef(TEXT("facing")); Id = C->GetBlockStateAt(X + (F == TEXT("west") ? 1 : F == TEXT("east") ? -1 : 0), Y, Z + (F == TEXT("north") ? 1 : F == TEXT("south") ? -1 : 0));
		const FMCBlockState* Foot = GMCBlockRegistry.GetState(Id); if (!Foot || Foot->Name != St->Name || Foot->Props.FindRef(TEXT("part")) != TEXT("foot")) return false;
	}
	const FMCVoxelShape& Sh = FMCPhysicsData::Get().Outline(Id); if (Sh.IsEmpty()) return false; // AbstractBedBlock.getSleepHeight (:71-78)
	Out = FVector(X + 0.5, Y + Sh.C[1].Last() + 0.125, Z + 0.5); return true;
}

int32 MCBody_BedOrientation(const FMCEntityRecord& R) // LivingEntity.getBedOrientation (:3851-3854) + AbstractBedBlock.getBedOrientation (:52-55): Direction ordinal, 0 = null
{
	const FMCMetaValue* V = R.Metadata.Find(MCKey::LivingEntity::SLEEPING_POS_ID); const UMCConnection* C = MCSound_Connection(); if (!V || !V->IntVal || !C) return 0;
	int32 X, Y, Z; FMCReader::UnpackBlockPos(V->LongVal, X, Y, Z); const FMCBlockState* St = GMCBlockRegistry.GetState(C->GetBlockStateAt(X, Y, Z)); if (!St || !St->Name.EndsWith(TEXT("_bed"))) return 0;
	const FString* F = St->Props.Find(TEXT("facing")); return !F ? 0 : *F == TEXT("north") ? 2 : *F == TEXT("south") ? 3 : *F == TEXT("west") ? 4 : 5;
}
