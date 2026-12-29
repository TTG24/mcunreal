#include "Entity/MCEntityRender.h"
#include "Render/MCLook.h"
#include "Entity/MCGpuModels.h"
#include "Net/MCRegistryData.h"
#include "MCUnreal.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h" // UWorld (WCtx->GetSubsystem / GetFirstPlayerController at MCEntityRender.cpp:514)
#include "Entity/MCAnimalGear.h"
#include "Entity/MCBabyDims.h"
#include "Entity/MCBodyExtras.h"
#include "Entity/MCBodyPose.h"
#include "Entity/MCEntityDecals.h"
#include "Entity/MCEntityFlames.h"
#include "Entity/MCEntityShadow.h"
#include "Entity/MCEntityEvents.h" // MCKineticHit_Ticks
#include "Entity/MCEntityKeys.generated.h"
#include "Entity/MCHumanoidGear.h"
#include "Entity/MCMobLayers.h"
#include "Entity/MCSwirlLayers.h"
#include "Entity/MCMobStateA.h"
#include "Entity/MCMobStateB.h"
#include "Entity/MCMobStateC.h"
#include "Entity/MCMobStateD.h"
#include "Entity/MCMobStateE.h"
#include "Entity/MCMobStateF.h"
#include "Entity/MCMobStateG.h"
#include "Entity/MCModelDraw.h"
#include "Entity/MCSpearAnim.h"
#include "Entity/MCVisualCtx.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Player/MCActions.h"
#include "Player/MCHand.h"
#include "Player/MCPhysics.h"
#include "ProceduralMeshComponent.h"
#include "Render/MCChunkActor.h"
#include "Render/MCTextureUtil.h"
#include "Sound/MCSoundLoops.h"
#include "World/MCEnvironment.h"
#include "World/MCItemModels.h"
#include "World/MCWorldManager.h"
#include "Net/MCConnection.h"
#include "Camera/PlayerCameraManager.h"
#include "GameFramework/PlayerController.h"
#include "Gui/MCGuiOps.h" // MCTextString for the sheep jeb_ check (SheepRenderer.java:36)

struct FMCEntityLook { const char *Type, *Model, *Layer, *Texture, *BabyModel, *BabyLayer, *BabyTexture; float Shadow; };

FString MCEntity_RegistryName(const TCHAR* Registry, int32 Id); // MCConnection.cpp: names in the order the server synced them

namespace
{
	const FMCEntityLook GLooks[] = {
#include "Entity/MCEntityLooks.generated.inl"
	};


	float RotateIfNecessary(float Base, float Target, float Max) { return Target - FMath::Clamp(mcm::Mth::wrapDegrees(Target - Base), -Max, Max); } // Mth.rotateIfNecessary
	void Unwind(float& Old, float New) { while (New - Old < -180.0f) Old -= 360.0f; while (New - Old >= 180.0f) Old += 360.0f; }
	enum EPoseId { PoseStanding, PoseFlying, PoseSleeping, PoseSwimming, PoseSpin, PoseCrouching }; // Pose ordinals
	enum EArmPose { ArmEmpty, ArmItem, ArmBlock, ArmBow, ArmTrident, ArmCrossbowCharge, ArmCrossbowHold, ArmSpyglass, ArmTootHorn, ArmBrush, ArmSpear }; // HumanoidModel.ArmPose ordinals (MCEntityPoses.generated.cpp:10-35)
	bool ArmIsTwoHanded(int32 P) { return P == ArmBow || P == ArmCrossbowCharge || P == ArmCrossbowHold; } // HumanoidModel.isTwoHanded (MCEntityPoses.generated.cpp:35)
	bool ItemIs(int32 ItemId, const TCHAR* Name) { return ItemId > 0 && MCItemModels::NameOf(ItemId) == Name; }
	bool PiglinLovedItem(int32 ItemId) // ItemTags.PIGLIN_LOVED (VanillaItemTagsProvider.java:88-113, VanillaBlockItemTagsProvider.java:444)
	{
		if (ItemId <= 0) return false;
		static const TCHAR* Names[] = { TEXT("gold_ore"), TEXT("nether_gold_ore"), TEXT("deepslate_gold_ore"), TEXT("gold_block"), TEXT("gilded_blackstone"), TEXT("light_weighted_pressure_plate"), TEXT("gold_ingot"), TEXT("bell"), TEXT("clock"), TEXT("golden_carrot"), TEXT("glistering_melon_slice"), TEXT("golden_apple"), TEXT("enchanted_golden_apple"), TEXT("golden_helmet"), TEXT("golden_chestplate"), TEXT("golden_leggings"), TEXT("golden_boots"), TEXT("golden_horse_armor"), TEXT("golden_nautilus_armor"), TEXT("golden_sword"), TEXT("golden_spear"), TEXT("golden_pickaxe"), TEXT("golden_shovel"), TEXT("golden_axe"), TEXT("golden_hoe"), TEXT("raw_gold"), TEXT("raw_gold_block"), TEXT("golden_dandelion") };
		const FString N = MCItemModels::NameOf(ItemId);
		for (const TCHAR* T : Names) if (N == T) return true;
		return false;
	}
	bool HGearType(const FString& T) // the types MCGear_Humanoid dispatches on (MCHumanoidGear.cpp:376-482)
	{
		static const TCHAR* Names[] = { TEXT("player"), TEXT("mannequin"), TEXT("armor_stand"), TEXT("giant"), TEXT("zombie"), TEXT("husk"), TEXT("drowned"), TEXT("frostbite"), TEXT("zombie_villager"), TEXT("piglin"), TEXT("piglin_brute"), TEXT("zombified_piglin"), TEXT("skeleton"), TEXT("stray"), TEXT("wither_skeleton"), TEXT("parched"), TEXT("bogged"), TEXT("copper_golem"), TEXT("villager"), TEXT("wandering_trader"), TEXT("pillager"), TEXT("vindicator"), TEXT("evoker"), TEXT("illusioner"), TEXT("vex"), TEXT("allay") };
		for (const TCHAR* N : Names) if (T == N) return true;
		return false;
	}
	bool AGearType(const FString& T) // the types MCGear_Animal dispatches on (MCAnimalGear.cpp:174-214)
	{
		static const TCHAR* Names[] = { TEXT("horse"), TEXT("skeleton_horse"), TEXT("zombie_horse"), TEXT("donkey"), TEXT("mule"), TEXT("camel"), TEXT("camel_husk"), TEXT("pig"), TEXT("strider"), TEXT("llama"), TEXT("trader_llama"), TEXT("wolf"), TEXT("nautilus"), TEXT("zombie_nautilus"), TEXT("happy_ghast") };
		for (const TCHAR* N : Names) if (T == N) return true;
		return false;
	}
	int32 DefaultSkinIndex(const FGuid& Uuid) // DefaultPlayerSkin.get(profileId): DEFAULT_SKINS[floorMod(uuid.hashCode(), 18)] (DefaultPlayerSkin.java:40-42)
	{
		const int32 Hash = (int32)(Uuid.A ^ Uuid.B ^ Uuid.C ^ Uuid.D); // java.util.UUID.hashCode xors the int halves of both longs; ReadUUID stores msb>>32, msb, lsb>>32, lsb as A,B,C,D (MCBuffer.h:195-198)
		return ((Hash % 18) + 18) % 18; // Math.floorMod(hash, DEFAULT_SKINS.length = 18) (DefaultPlayerSkin.java:41), same fold as MCActions.cpp:372
	}
}

FString MCEntity_DefaultSkin(const FGuid& Uuid) // picture below textures/entity (here Textures/mob): first 9 slim, next 9 wide (DefaultPlayerSkin.java:12-29)
{
	static const TCHAR* Names[] = { TEXT("alex"), TEXT("ari"), TEXT("efe"), TEXT("kai"), TEXT("makena"), TEXT("noor"), TEXT("steve"), TEXT("sunny"), TEXT("zuri") };
	const int32 K = DefaultSkinIndex(Uuid); return FString::Printf(TEXT("player/%s/%s"), K < 9 ? TEXT("slim") : TEXT("wide"), Names[K % 9]);
}

TUniquePtr<FMCLivingVisual> FMCLivingVisual::Create(const FString& InType)
{
	if (!MCModels_Load()) return nullptr;
	const FString N = InType.Replace(TEXT("minecraft:"), TEXT(""));
	for (const FMCEntityLook& L : GLooks) if (N == L.Type)
	{
		TUniquePtr<FMCLivingVisual> V = MakeUnique<FMCLivingVisual>(); V->Type = N; V->Look = &L; V->ShadowRadius = L.Shadow;
		V->Adult = mcm::MakeModel(L.Model, L.Layer); if (L.BabyModel[0]) V->Baby = mcm::MakeModel(L.BabyModel, L.BabyLayer);
		if (!V->Adult) { UE_LOG(LogMCUnreal, Warning, TEXT("MOBS: %s: no model %hs on %hs"), *N, L.Model, L.Layer); return nullptr; }
		V->bMob = N != TEXT("player") && N != TEXT("mannequin") && N != TEXT("armor_stand");
		if (FMCMobStateA::Handles(N)) V->MobA = MakeUnique<FMCMobStateA>(); // per-mob client state: exactly one of A..G matches the type (the Handles lists partition them, MCMobStateA..G.h)
		else if (FMCMobStateB::Handles(N)) V->MobB = MakeUnique<FMCMobStateB>();
		else if (FMCMobStateC::Handles(N)) V->MobC = MakeUnique<FMCMobStateC>();
		else if (FMCMobStateD::Handles(N)) V->MobD = MakeUnique<FMCMobStateD>();
		else if (FMCMobStateE::Handles(N)) V->MobE = MakeUnique<FMCMobStateE>();
		else if (FMCMobStateF::Handles(N)) V->MobF = MakeUnique<FMCMobStateF>();
		else if (FMCMobStateG::Handles(N)) V->MobG = MakeUnique<FMCMobStateG>();
		return V;
	}
	return nullptr;
}

mcm::Model* FMCLivingVisual::Extra(const char* Class, const char* Layer)
{
	const FString K = FString(Class) + Layer; if (auto* M = Extras.Find(K)) return (*M)->get();
	Owned.Add(MakeUnique<std::unique_ptr<mcm::Model>>(mcm::MakeModel(Class, Layer))); Extras.Add(K, Owned.Last().Get());
	return Owned.Last()->get();
}

void FMCLivingVisual::Tick(const FMCEntityRecord& R)
{
	if (R.SwingSerial != SwingSeen) // LivingEntity.SwingState.startIfAble (LivingEntity.java:4096-4118)
	{
		SwingSeen = R.SwingSerial;
		if (!bSwinging || SwingTime > SwingDur / 2 || SwingTime <= 0)
		{
			if (!bSwinging || SwingHand != R.SwingHand || SwingType != R.SwingType || SwingDur != R.SwingTicks) Attack = 0.0f;
			bSwinging = true; SwingHand = R.SwingHand; SwingType = R.SwingType; SwingDur = R.SwingTicks; SwingTime = 0;
		}
	}
	AttackO = Attack; // SwingState.tick (:4120-4136)
	if (bSwinging) { if (SwingDur > 0) Attack = FMath::Min((float)SwingTime / SwingDur, 1.0f); if (SwingTime++ > SwingDur) { bSwinging = false; Attack = 0.0f; } } else Attack = 0.0f;
	Meta = R.Metadata; ++Age; bOnGround = R.bOnGround;
	Rec = R; // the gear emitters read the record every frame (MCGear_Humanoid / MCGear_Animal)
	const bool bUsing = (Int(MCKey::LivingEntity::DATA_LIVING_ENTITY_FLAGS) & 1) != 0; // LivingEntity.isUsingItem (LivingEntity.java:3400-3401), synced data
	if (bUsing != bUsingSeen) { bUsingSeen = bUsing; UseTicks = 0; } else if (bUsing) ++UseTicks; // useItemRemaining counts down from getUseDuration (LivingEntity.java:3508, :3455 via tick :2753)
	PosO = Pos; Pos = R.GetRenderPos(); XRotO = XRot; XRot = R.GetRenderPitch(); HeadO = Head; Head = R.GetRenderHeadYaw(); BodyO = Body; YRot = R.GetRenderYaw(); WalkSpeedO = WalkSpeed; SwimO = Swim;
	FMemory::Memcpy(AO, A, sizeof(A));
	if (bFirst) // the first Tick knows the record's Uuid: the default skin and its model are chosen here
	{
		bFirst = false; PosO = Pos; XRotO = XRot; HeadO = Head; Body = BodyO = YRot; LastStableHead = Head;
	}
	if (Type == TEXT("player") || Type == TEXT("mannequin")) // the skin may arrive or change at any time (PlayerInfo.getSkin, ClientMannequin.java:38-49)
	{
		const FMCMetaValue* V = Type == TEXT("mannequin") ? Rec.Metadata.Find(MCKey::Mannequin::DATA_PROFILE) : nullptr; PlayerSkin = Type == TEXT("player") ? MCSkin_OfPlayer(Rec.Uuid) : V && V->Profile ? MCSkin_OfProfile(*V->Profile) : MCSkin_OfProfile(FMCProfile());
		if (PlayerSkin.bSlim != bSlimSkin && Adult) { bSlimSkin = PlayerSkin.bSlim; Adult = mcm::MakeModel("PlayerModel", bSlimSkin ? "player_slim#main" : "player#main"); } // AvatarRenderer.java:46
	}
	const FVector D = Pos - PosO; const double Flat = D.X * D.X + D.Z * D.Z;

	if (bMob) // BodyRotationControl.clientTick
	{
		if (Flat > 2.5000003E-7f) { Body = YRot; Head = RotateIfNecessary(Head, Body, 75.0f); LastStableHead = Head; HeadStable = 0; }
		else if (FMath::Abs(Head - LastStableHead) > 15.0f) { HeadStable = 0; LastStableHead = Head; Body = RotateIfNecessary(Body, Head, 75.0f); }
		else if (++HeadStable > 10) Body = RotateIfNecessary(Body, Head, 75.0f * (1.0f - FMath::Clamp((HeadStable - 10) / 10.0f, 0.0f, 1.0f)));
	}
	else if (Type == TEXT("armor_stand")) { Body = BodyO = Head = HeadO = YRot; }
	else // LivingEntity.tick + tickHeadTurn
	{
		float Target = Body;
		if (Flat > 0.0025000002f) { const float Walk = (float)FMath::RadiansToDegrees(FMath::Atan2(D.Z, D.X)) - 90.0f, Diff = FMath::Abs(mcm::Mth::wrapDegrees(YRot) - Walk); Target = Diff > 95.0f && Diff < 265.0f ? Walk - 180.0f : Walk; }
		if (Attack > 0.0f) Target = YRot;
		Body += mcm::Mth::wrapDegrees(Target - Body) * 0.3f; const float HD = mcm::Mth::wrapDegrees(YRot - Body); if (FMath::Abs(HD) > 50.0f) Body += HD - FMath::Sign(HD) * 50.0f;
	}
	R.BodyYaw = Body; R.bBodyYaw = true; Unwind(BodyO, Body); Unwind(HeadO, Head); Unwind(XRotO, XRot);

	// WalkAnimationState.update; flying animals count the vertical way too (calculateEntityAnimation)
	const bool bFlyer = Type == TEXT("parrot") || Type == TEXT("bee") || Type == TEXT("allay") || Type == TEXT("vex") || Type == TEXT("ghast") || Type == TEXT("happy_ghast");
	const bool bBaby = Int(Type == TEXT("piglin") ? MCKey::Piglin::DATA_BABY_ID : MCKey::AgeableMob::DATA_BABY_ID) != 0 && Baby;
	const float Dist = (float)(bFlyer ? D.Size() : FMath::Sqrt(Flat)); float Goal = FMath::Min(Dist * 4.0f, 1.0f), Follow = 0.4f, Stride = bBaby ? 3.0f : 1.0f;
	// updateWalkAnimation overrides; the animation states are those of the last tick, the mob's own tick comes later
	if (Type == TEXT("camel") || Type == TEXT("camel_husk")) { Goal = Int(MCKey::Entity::DATA_POSE) == PoseStanding && !(MobC && MobC->CamelDashes()) ? FMath::Min(Dist * 6.0f, 1.0f) : 0.0f; Follow = 0.2f; } // Camel.java:232-242
	else if (Type == TEXT("frog")) Goal = MobB && MobB->FrogJumps() ? 0.0f : FMath::Min(Dist * 25.0f, 1.0f); // Frog.java:224-233
	else if (Type == TEXT("creaking")) { Goal = FMath::Min(Dist * 25.0f, 3.0f); Stride = 1.0f; } // Creaking.java:276-279
	WalkSpeed += (Goal - WalkSpeed) * Follow; WalkPos += WalkSpeed * Stride;
	if (R.Vehicle != 0 || DeathTime > 0) WalkSpeed = WalkSpeedO = WalkPos = 0.0f; // calculateEntityAnimation (LivingEntity.java:2653-2660): a passenger or a dead one stops its walk animation
	R.WalkPos = WalkPos; R.WalkSpeed = WalkSpeed;

	const FMCMetaValue* Hp = Meta.Find(MCKey::LivingEntity::DATA_HEALTH_ID);
	if (Hp && Hp->Floats.Num() && Hp->Floats[0] <= 0.0f && Type != TEXT("armor_stand")) DeathTime = FMath::Min(DeathTime + 1, 20); else DeathTime = 0;
	if (R.HurtTime == 10 && HurtTime < 9) WalkSpeed = 1.5f;
	HurtTime = R.HurtTime;
	const int32 SwimPose = Int(MCKey::Entity::DATA_POSE), SwimFlags = Int(MCKey::Entity::DATA_SHARED_FLAGS_ID); // updateSwimAmount (LivingEntity.java:3460-3466) with isVisuallySwimming (:3641-3643, Drowned.java:273-275)
	bVisualSwim = Type == TEXT("drowned") ? (SwimFlags & 16) != 0 && R.Vehicle == 0 : SwimPose == PoseSwimming || (SwimPose == PoseFlying && (SwimFlags & 128) == 0);
	Swim = FMath::Clamp(Swim + (bVisualSwim ? 0.09f : -0.09f), 0.0f, 1.0f);

	if (MobA) MobA->Tick(R, Type, bOnGround, D, WalkSpeed); // per-mob Tick where the per-type counters were; chicken flap (Chicken.aiStep A0/A1/A2) and the rest live in MCMobStateA..G
	else if (MobB) MobB->Tick(R, Type, bOnGround, D, WalkSpeed);
	else if (MobC) MobC->Tick(R, Type, bOnGround, D, WalkSpeed);
	else if (MobD) MobD->Tick(R, Type, bOnGround, D, WalkSpeed); // squid/glow_squid: the old A[0] += 0.2f is dead (no Extract read it), D::Tick runs the full Squid.aiStep
	else if (MobE) MobE->Tick(R, Type, bOnGround, D, WalkSpeed);
	else if (MobF) MobF->Tick(R, Type, bOnGround, D, WalkSpeed);
	else if (MobG) MobG->Tick(R, Type, bOnGround, D, WalkSpeed);
	if (Type == TEXT("player") || Type == TEXT("mannequin")) A[0] = (Int(MCKey::Entity::DATA_SHARED_FLAGS_ID) & 128) != 0 ? A[0] + 1.0f : 0.0f; // LivingEntity.tick :2851-2855: fallFlyTicks increments while isFallFlying, resets to 0 otherwise; feeds state.fallFlyingTimeInTicks (AvatarRenderer.java:192)
	if (Type == TEXT("creeper")) A[0] = FMath::Clamp(A[0] + (Int(MCKey::Creeper::DATA_IS_IGNITED) ? 1 : Int(MCKey::Creeper::DATA_SWELL_DIR, -1)), 0.0f, 30.0f); // Creeper.tick swell stays common: E::Tick has no counter for it (MCMobStateE.cpp:60-62)
	else if (Type == TEXT("slime") || Type == TEXT("magma_cube")) // AbstractCubeMob.tick: A0 squish, A1 target, A2 was on ground; F::Tick only squishes sulfur_cube
	{
		A[0] += (A[1] - A[0]) * 0.5f; if (bOnGround && A[2] == 0.0f) A[1] = -0.5f; else if (!bOnGround && A[2] != 0.0f) A[1] = 1.0f; A[2] = bOnGround ? 1.0f : 0.0f; A[1] *= Type == TEXT("slime") ? 0.6f : 0.9f;
	}
}

void FMCLivingVisual::Extract(float Pt, mcm::RenderState& S) // EntityRenderer / LivingEntityRenderer.extractRenderState
{
	using mcm::Mth; auto L = [Pt](float O, float N) { return O + (N - O) * Pt; };
	S.ageInTicks = Age + Pt; S.partialTicks = Pt; S.isBaby = Baby && Int(Type == TEXT("piglin") ? MCKey::Piglin::DATA_BABY_ID : MCKey::AgeableMob::DATA_BABY_ID) != 0;
	const float HeadRot = Mth::rotLerp(Pt, HeadO, Head); S.bodyRot = Mth::rotLerp(Pt, BodyO, Body); S.yRot = Mth::wrapDegrees(HeadRot - S.bodyRot); S.xRot = L(XRotO, XRot);
	S.scale = Rec.Scale(); S.isAutoSpinAttack = (Int(MCKey::LivingEntity::DATA_LIVING_ENTITY_FLAGS) & 4) != 0; S.bedOrientation = MCBody_BedOrientation(Rec);
	if (S.bedOrientation) { const FMCBabyDims* Dim = S.isBaby ? MCBabyDims_Find(Type) : nullptr; S.eyeHeight = (Dim ? Dim->EyeHeight : 1.62f) * S.scale; } // getEyeHeight(Pose.STANDING); only players and villagers sleep in beds
	S.isUpsideDown = MCBody_IsUpsideDown(Type, Rec); if (S.isUpsideDown) { S.xRot *= -1.0f; S.yRot *= -1.0f; } // EntityRenderer.java:247-251: isUpsideDown = isEntityUpsideDown(entity), then xRot *= -1 and yRot *= -1; the name check lives in MCBody_IsUpsideDown (LivingEntityRenderer.java:228-235, AvatarRenderer.java:282-292)
	if (DeathTime == 0) { S.walkAnimationPos = WalkPos - WalkSpeed * (S.isBaby ? 3.0f : 1.0f) * (1.0f - Pt); S.walkAnimationSpeed = FMath::Min(L(WalkSpeedO, WalkSpeed), 1.0f); }
	S.pose = Int(MCKey::Entity::DATA_POSE); S.isCrouching = S.pose == PoseCrouching; S.swimAmount = L(SwimO, Swim); S.isInvisible = (Int(MCKey::Entity::DATA_SHARED_FLAGS_ID) & 32) != 0; S.isFallFlying = (Int(MCKey::Entity::DATA_SHARED_FLAGS_ID) & 128) != 0;
	S.hasRedOverlay = HurtTime > 0 || DeathTime > 0; S.deathTime = DeathTime > 0 ? DeathTime + Pt : 0.0f; S.ageScale = S.isBaby ? 0.5f : 1.0f; S.mainArm = 1; // humanoid types override it from the wire below
	{ float D = Attack - AttackO; if (D < 0.0f) D += 1.0f; S.swingAnimation = AttackO + D * Pt; if (bSwinging) { S.swingHand = SwingHand; S.swingType = SwingType; } } // getSwingAnimation, getCurrentSwing
	const bool bMobAggressive = bMob && (Int(MCKey::Mob::DATA_MOB_FLAGS_ID) & 4) != 0; S.isAggressive = bMobAggressive;

	if (Type == TEXT("creeper")) { S.swelling = L(AO[0], A[0]) / 28.0f; S.isPowered = Int(MCKey::Creeper::DATA_IS_POWERED) != 0; } // CreeperRenderer.java:44-48 stays common (MCMobStateE.cpp:60-62)
	else if (Type == TEXT("slime") || Type == TEXT("magma_cube")) { S.size = Int(MCKey::AbstractCubeMob::ID_SIZE, 1); S.squish = L(AO[0], A[0]); }
	else if (Type == TEXT("enderman")) S.isCreepy = Int(MCKey::Enderman::DATA_CREEPY) != 0, S.carriedBlockEmpty = Int(MCKey::Enderman::DATA_CARRY_STATE) == 0; // stays common (MCMobStateE.cpp:62)
	else if (Type == TEXT("armor_stand"))
	{
		const int32 F = Int(MCKey::ArmorStand::DATA_CLIENT_FLAGS); S.yRot = Mth::rotLerp(Pt, BodyO, Body); S.showArms = (F & 4) != 0; S.showBasePlate = (F & 8) == 0; S.isSmall = (F & 1) != 0; S.wiggle = 100.0f;
		auto Rot = [this](int32 K, mcm::Vector3f& V) { if (const FMCMetaValue* M = Meta.Find(K); M && M->Floats.Num() == 3) V = { M->Floats[0], M->Floats[1], M->Floats[2] }; };
		Rot(MCKey::ArmorStand::DATA_HEAD_POSE, S.stand_headPose); Rot(MCKey::ArmorStand::DATA_BODY_POSE, S.stand_bodyPose); Rot(MCKey::ArmorStand::DATA_LEFT_ARM_POSE, S.stand_leftArmPose); Rot(MCKey::ArmorStand::DATA_RIGHT_ARM_POSE, S.stand_rightArmPose); Rot(MCKey::ArmorStand::DATA_LEFT_LEG_POSE, S.stand_leftLegPose); Rot(MCKey::ArmorStand::DATA_RIGHT_LEG_POSE, S.stand_rightLegPose);
	}
	else if (Type == TEXT("phantom")) { S.size = Int(MCKey::Phantom::ID_SIZE); S.flapTime = Age + Pt; }
	else if (Type == TEXT("ghast")) S.isCharging = Int(MCKey::Ghast::DATA_IS_CHARGING) != 0;
	else if (Type == TEXT("bat")) { const bool bRest = (Int(MCKey::Bat::DATA_ID_FLAGS) & 1) != 0; S.isResting = bRest; (bRest ? S.restAnimationState : S.flyAnimationState) = { 0, true }; }
	else if (Type == TEXT("player") || Type == TEXT("mannequin")) // AvatarRenderer.extractFlightData (:191-204), the elytra rotation inputs
	{
		S.fallFlyingTimeInTicks = A[0] + Pt; // :192 getFallFlyingTicks() + partialTicks; A[0] is the fallFlyTicks counter in Tick (LivingEntity.java:2851-2855)
		const float YawRad = HeadRot * (float)(UE_DOUBLE_PI / 180.0); // :193 entity.getViewVector(partialTicks): HeadRot is the lerped yHeadRot the view vector uses
		const double LX = -FMath::Sin(YawRad), LZ = FMath::Cos(YawRad); // calculateViewVector (Entity.java:2012-2019) horizontal (-sin(yaw), cos(yaw)); the cos(xRot) factor cancels under horizontal().normalize()
		const double MX = Rec.Delta.X, MZ = Rec.Delta.Z; // :194 deltaMovementOnPreviousTick().lerp(getDeltaMovement(), partialTicks): the record carries no previous-tick delta, Rec.Delta stands in
		if (MX * MX + MZ * MZ > 1.0E-5 && LX * LX + LZ * LZ > 1.0E-5) // :195 both horizontalDistanceSqr() > 1.0E-5F
		{
			S.shouldApplyFlyingYRot = true; // :196
			const double MH = FMath::Sqrt(MX * MX + MZ * MZ), LH = FMath::Sqrt(LX * LX + LZ * LZ); // :197 horizontal().normalize() on both
			const double Dot = (MX / MH) * (LX / LH) + (MZ / MH) * (LZ / LH); // :197 movement.horizontal().normalize().dot(lookAngle.horizontal().normalize())
			const double Sign = MX * LZ - MZ * LX; // :198 movement.x * lookAngle.z - movement.z * lookAngle.x
			S.flyingYRot = (float)(FMath::Sign((float)Sign) * FMath::Acos(FMath::Min(1.0, FMath::Abs(Dot)))); // :199 Math.signum(sign) * Math.acos(min(1, |dot|)), radians
		}
		else { S.shouldApplyFlyingYRot = false; S.flyingYRot = 0.0f; } // :201-202
	}

	// Gear-side extraction for the humanoid types: HumanoidMobRenderer.java:50-88, AvatarRenderer.java:74-184, IllagerRenderer.java:17-26, PiglinRenderer.java:49-52,
	// AbstractSkeletonRenderer.java:24-38, DrownedRenderer.java:52-55, AbstractZombieRenderer.java:24-28, AllayRenderer.java:30-31, VexRenderer.java:35, CopperGolemRenderer.java:60
	if (HGearType(Type))
	{
		S.wornHeadAnimationPos = S.walkAnimationPos;; if (Rec.Vehicle != 0 && Rec.VehicleWalkPos >= 0.0f) S.wornHeadAnimationPos = Rec.VehicleWalkPos; // LivingEntityRenderer.extractRenderState :261-265: vehicle walk anim when riding, else own
		S.isPassenger = Rec.Vehicle != 0; // LivingEntityRenderer: state.isPassenger = entity.isPassenger()
		S.isVisuallySwimming = bVisualSwim; // Drowned.java:273-275, else Entity.java:2813-2815 || LivingEntity.java:3641-3643
		if (Type != TEXT("villager") && Type != TEXT("wandering_trader")) // VillagerRenderer.java:47-52 does not call extractArmedEntityRenderState
		{
			if (Type == TEXT("player") || Type == TEXT("mannequin")) { const FMCMetaValue* Hv = Rec.Metadata.Find(MCKey::Avatar::DATA_PLAYER_MAIN_HAND); S.mainArm = Hv && Hv->IntVal == 0 ? 0 : 1; } /* the server only sends it when it is not the right one: a missing value was read as left until 2026-12-27, and every right-handed player hit with the left arm in third person */ // Avatar.java:53-55: HUMANOID_ARM 0=LEFT 1=RIGHT
			else if (Type != TEXT("armor_stand")) S.mainArm = (Int(MCKey::Mob::DATA_MOB_FLAGS_ID) & 2) != 0 ? 0 : 1; // Mob.java:1350-1351: isLeftHanded (MOB_FLAG_LEFTHANDED=2 :104); ArmorStand.java:599-601 is always RIGHT
			const bool bRight = S.mainArm == 1;
			S.rightHandEmpty = (bRight ? Rec.Equip[0] : Rec.Equip[1]).IsEmpty(); S.leftHandEmpty = (bRight ? Rec.Equip[1] : Rec.Equip[0]).IsEmpty(); S.mainHandEmpty = Rec.Equip[0].IsEmpty(); // ArmedEntityRenderState.java:28-30, :56-57: getItemHeldByArm + getMainHandItemStack
		}
		const bool bState = Type == TEXT("player") || Type == TEXT("mannequin") || Type == TEXT("armor_stand") || Type == TEXT("giant") || Type == TEXT("zombie") || Type == TEXT("husk") || Type == TEXT("drowned") || Type == TEXT("frostbite") || Type == TEXT("zombie_villager") || Type == TEXT("piglin") || Type == TEXT("piglin_brute") || Type == TEXT("zombified_piglin") || Type == TEXT("skeleton") || Type == TEXT("stray") || Type == TEXT("wither_skeleton") || Type == TEXT("parched") || Type == TEXT("bogged"); // extractHumanoidRenderState: HumanoidMobRenderer.java:57-88, AvatarRenderer.java:157, ArmorStandRenderer.java:53, GiantMobRenderer.java:33
		if (bState)
		{
			const int32 LF = Int(MCKey::LivingEntity::DATA_LIVING_ENTITY_FLAGS);
			S.isUsingItem = (LF & 1) != 0; S.useItemHand = (LF & 2) != 0 ? 1 : 0; // LivingEntity.java:3400-3405: flag bit 1 = using item, bit 2 = off hand
			S.ticksUsingItem = S.isUsingItem ? (float)UseTicks + Pt : 0.0f; // getTicksUsingItem (:3581-3582): (useDuration - useItemRemaining) + pt = elapsed ticks + partial
			S.maxCrossbowChargeDuration = 25.0f; // :78 CrossbowItem.getChargeDuration = floor(1.25F * 20) = 25; remote records carry no enchantments (CrossbowItem.java:243-246)
			S.ticksSinceKineticHitFeedback = MCKineticHit_Ticks(Rec.Eid, Pt); // LivingEntityRenderer.java:279
			const bool bUndead = Type == TEXT("zombie") || Type == TEXT("husk") || Type == TEXT("drowned") || Type == TEXT("frostbite") || Type == TEXT("zombie_villager") || Type == TEXT("giant") || Type == TEXT("zombified_piglin"); // UndeadRenderState.java:8-10: the main hand's stack for either arm
			for (int32 SwArm = 0; SwArm < 2; ++SwArm) if (const FMCEquipItem& SwIt = Rec.Equip[bUndead || SwArm == S.mainArm ? 0 : 1]; !SwIt.IsEmpty()) MCSpearAnim::ThirdPersonHandSway(SwArm, MCSpear_Of(MCItemModels::NameOf(SwIt.ItemId)), S, S.spearSway[SwArm]); // HumanoidModel.java:372, :417 getUseItemStackForArm
			float Sv = 1.0f; if (S.isFallFlying) { float V = (float)Rec.Delta.SizeSquared(); V /= 0.2f; Sv = V * (V * V); if (Sv < 1.0f) Sv = 1.0f; } S.speedValue = Sv; // HumanoidMobRenderer.java:65-74 elytra speed
		}
		auto ItemAtArm = [this, &S](int32 Arm) -> const FMCEquipItem& { return Rec.Equip[Arm == S.mainArm ? 0 : 1]; }; // getItemHeldByArm: the mainArm's hand or the off hand (HumanoidMobRenderer.java:40)
		auto SpearPose = [this, &S, ItemAtArm](int32 Arm) // HumanoidMobRenderer.usesSpearPose (:44-48)
		{
			if (bSwinging && SwingType == mcm::SwingAnimationType::STAB && mcm::asArm(SwingHand, S.mainArm) == Arm) return true;
			const FMCEquipItem& It = ItemAtArm(Arm); return !It.IsEmpty() && MCSpear_Of(MCItemModels::NameOf(It.ItemId)) != nullptr; // ItemTags.SPEARS
		};
		auto BaseArmPose = [SpearPose](int32 Arm) { return SpearPose(Arm) ? (int32)ArmSpear : (int32)ArmEmpty; }; // HumanoidMobRenderer.getArmPose (:39-42)
		if (Type == TEXT("player") || Type == TEXT("mannequin")) // AvatarRenderer.getArmPose (:74-84) + per-hand pose (:86-131)
		{
			const FMCEquipItem& MainIt = Rec.Equip[0], &OffIt = Rec.Equip[1];
			auto UseAnim = [](int32 ItemId) // ItemUseAnimation -> ArmPose (AvatarRenderer.java:95-128)
			{
				switch (FMCItemUse::Of(ItemId).Use)
				{
				case FMCItemUse::Block: return (int32)ArmBlock;
				case FMCItemUse::Bow: return (int32)ArmBow;
				case FMCItemUse::Spear: return (int32)ArmSpear;
				case FMCItemUse::Trident: return (int32)ArmTrident;
				case FMCItemUse::Crossbow: return (int32)ArmCrossbowCharge;
				case FMCItemUse::Spyglass: return (int32)ArmSpyglass;
				case FMCItemUse::TootHorn: return (int32)ArmTootHorn;
				case FMCItemUse::Brush: return (int32)ArmBrush;
				default: return (int32)ArmItem;
				}
			};
			auto HandPose = [&](const FMCEquipItem& It, int32 Hand) // Hand 0 = main, 1 = off (AvatarRenderer.java:86-131)
			{
				if (It.IsEmpty()) return (int32)ArmEmpty; // :87-89
				if (!bSwinging && ItemIs(It.ItemId, TEXT("crossbow")) && It.Charged > 0) return (int32)ArmCrossbowHold; // :91-93 !isSwinging && item.is(CROSSBOW) && CrossbowItem.isCharged (charged_projectiles, MCConnection.cpp:2358); checked before the use-item check
				if (S.isUsingItem && S.useItemHand == Hand && UseTicks > 0) return UseAnim(It.ItemId); // :95: getUsedItemHand() == hand && getUseItemRemainingTicks() > 0; remaining is not synced, the flag stands in
				if (SpearPose(mcm::asArm(Hand, S.mainArm))) return (int32)ArmSpear; // :130 usesSpearPose
				return (int32)ArmItem; // :130
			};
			int32 MainPose = HandPose(MainIt, 0), OffPose = HandPose(OffIt, 1);
			if (ArmIsTwoHanded(MainPose)) OffPose = OffIt.IsEmpty() ? (int32)ArmEmpty : (int32)ArmItem; // :79-81 isTwoHanded(mainHandPose)
			S.rightArmPose = S.mainArm == 1 ? MainPose : OffPose; S.leftArmPose = S.mainArm == 0 ? MainPose : OffPose; // :83 getMainArm() == arm ? mainHandPose : offHandPose
		}
		else if (Type == TEXT("skeleton") || Type == TEXT("stray") || Type == TEXT("wither_skeleton") || Type == TEXT("parched") || Type == TEXT("bogged")) // AbstractSkeletonRenderer.java:24-38
		{
			S.leftArmPose = BaseArmPose(0); S.rightArmPose = BaseArmPose(1); // HumanoidMobRenderer.extractRenderState :53-54
			S.isHoldingBow = ItemIs(Rec.Equip[0].ItemId, TEXT("bow")); // :28 getMainHandItem().is(Items.BOW); isShaking (:27) is not read by any project model
			if (S.isAggressive && S.isHoldingBow) { if (S.mainArm == 0) S.leftArmPose = (int32)ArmBow; else S.rightArmPose = (int32)ArmBow; } // :35-38 BOW_AND_ARROW on the main arm
		}
		else if (Type == TEXT("drowned")) // DrownedRenderer.getArmPose (:52-55) on top of AbstractZombieRenderer.java:24-28 (isConverting is not read by any project model)
		{
			S.leftArmPose = BaseArmPose(0); S.rightArmPose = BaseArmPose(1);
			const FMCEquipItem& It = ItemAtArm(S.mainArm);
			if (S.isAggressive && ItemIs(It.ItemId, TEXT("trident"))) { if (S.mainArm == 0) S.leftArmPose = (int32)ArmTrident; else S.rightArmPose = (int32)ArmTrident; } // THROW_TRIDENT on the main arm
		}
		else if (Type == TEXT("piglin") || Type == TEXT("piglin_brute")) // PiglinRenderer.java:49-52
		{
			S.leftArmPose = BaseArmPose(0); S.rightArmPose = BaseArmPose(1); // HumanoidMobRenderer.extractRenderState :53-54; ZombifiedPiglinRenderer.java:48-51 sets only isAggressive
			S.isBrute = Type == TEXT("piglin_brute"); // :49
			const bool bMelee = !Rec.Equip[0].IsEmpty() && (FMCGameplayData::Get().Item(Rec.Equip[0].ItemId).Flags & FMCItemInfo::HasTool) != 0; // AbstractPiglin.isHoldingMeleeWeapon (:126-128): main-hand item has the TOOL component
			int32 Ap; // PiglinArmPose: ATTACKING_WITH_MELEE_WEAPON 0, CROSSBOW_HOLD 1, CROSSBOW_CHARGE 2, ADMIRING_ITEM 3, DANCING 4, DEFAULT 5 (MCEntityPoses.generated.cpp:28)
			if (Type == TEXT("piglin_brute")) Ap = S.isAggressive && bMelee ? 0 : 5; // PiglinBrute.java:101-103
			else if (Int(MCKey::Piglin::DATA_IS_DANCING) != 0) Ap = 4; // Piglin.java:309-321 isDancing
			else if (PiglinLovedItem(Rec.Equip[1].ItemId)) Ap = 3; // PiglinAi.isLovedItem(getOffhandItem()) (:478-480)
			else if (S.isAggressive && bMelee) Ap = 0;
			else Ap = Int(MCKey::Piglin::DATA_IS_CHARGING_CROSSBOW) != 0 ? 2 : 5; // CROSSBOW_HOLD needs the charged component, which is not synced (Piglin.java:309-321)
			S.armPose = Ap; S.maxCrossbowChageDuration = 25.0f; // PiglinRenderer.java:50-51: the typo field is what PiglinModel reads (MCEntityPoses.generated.cpp:1346); floor(1.25 * 20) = 25
		}
		else if (Type == TEXT("giant") || Type == TEXT("zombie") || Type == TEXT("husk") || Type == TEXT("frostbite") || Type == TEXT("zombie_villager") || Type == TEXT("zombified_piglin")) { S.leftArmPose = BaseArmPose(0); S.rightArmPose = BaseArmPose(1); } // HumanoidMobRenderer.java:53-54, no getArmPose override (GiantMobRenderer.java:33, ZombieVillagerRenderer.java:51-55, AbstractZombieRenderer.java:24-28); armor_stand keeps the stand_* poses, villagers/vex/allay/copper golem keep EMPTY (their renderers never set the arm poses)
	}
	if (Type == TEXT("pillager") || Type == TEXT("vindicator") || Type == TEXT("evoker") || Type == TEXT("illusioner")) // IllagerRenderer.extractRenderState (:17-26): a MobRenderer, no extractHumanoidRenderState
	{
		const int32 LF = Int(MCKey::LivingEntity::DATA_LIVING_ENTITY_FLAGS);
		S.ticksUsingItem = (LF & 1) != 0 ? (float)UseTicks + Pt : 0.0f; // :24 + LivingEntity.getTicksUsingItem (:3581-3582)
		const bool bCharging = Type == TEXT("pillager") && Int(MCKey::Pillager::IS_CHARGING_CROSSBOW) != 0;
		const bool bCasting = (Type == TEXT("evoker") || Type == TEXT("illusioner")) && Int(MCKey::SpellcasterIllager::DATA_SPELL_CASTING_ID) > 0; // SpellcasterIllager entityData > 0; EvokerRenderer.java:45, IllusionerRenderer.java:53
		const bool bCelebrating = (Type == TEXT("vindicator") || Type == TEXT("evoker")) && Int(MCKey::Raider::IS_CELEBRATING) != 0; // Raider.java IS_CELEBRATING (synced key 16)
		S.isCastingSpell = bCasting;
		int32 Ap; // AbstractIllager.IllagerArmPose: CROSSED 0, ATTACKING 1, SPELLCASTING 2, BOW_AND_ARROW 3, CROSSBOW_HOLD 4, CROSSBOW_CHARGE 5, CELEBRATING 6, NEUTRAL 7 (MCEntityPoses.generated.cpp:12)
		if (Type == TEXT("pillager")) Ap = bCharging ? 5 : ItemIs(Rec.Equip[0].ItemId, TEXT("crossbow")) || ItemIs(Rec.Equip[1].ItemId, TEXT("crossbow")) ? 4 : S.isAggressive ? 1 : 7; // Pillager.java:129-137; isHolding checks main or off hand (LivingEntity.java:2254-2260)
		else if (Type == TEXT("vindicator")) Ap = S.isAggressive ? 1 : bCelebrating ? 6 : 0; // Vindicator.java:106-112
		else if (Type == TEXT("evoker")) Ap = bCasting ? 2 : bCelebrating ? 6 : 0; // SpellcasterIllager.java:51-57
		else Ap = bCasting ? 2 : S.isAggressive ? 3 : 0; // Illusioner.java:193-199
		S.armPose = Ap; // IllagerRenderer.java:22
		S.maxCrossbowChargeDuration = Ap == 5 ? 25.0f : 0.0f; // :23 CrossbowItem.getChargeDuration = 25 without enchantments (CrossbowItem.java:243-246)
	}
	S.bodyItemEmpty = Rec.Equip[6].IsEmpty(); // HappyGhastRenderer.java:51 bodyItem, EquipmentSlot.BODY
	if (Type == TEXT("allay")) S.isDancing = Int(MCKey::Allay::DATA_DANCING) != 0; // AllayRenderer.java:31 (Allay DATA_DANCING, synced key 16); vex and copper golem set nothing more (VexRenderer.java:35, CopperGolemRenderer.java:60)
	if (MobA) MobA->Extract(Type, Pt, S.ageInTicks, S); // per-mob Extract last: the renderers' extractRenderState additions run after every common field (MCMobStateA..G.h)
	else if (MobB) MobB->Extract(Type, Pt, S.ageInTicks, S);
	else if (MobC) MobC->Extract(Type, Pt, S.ageInTicks, S);
	else if (MobD) MobD->Extract(Type, Pt, S.ageInTicks, S); // bat: D::Extract replaces the common {0, true} clock approximation above with the real AnimationStates
	else if (MobE) MobE->Extract(Type, Pt, S.ageInTicks, S);
	else if (MobF) MobF->Extract(Type, Pt, S.ageInTicks, S);
	else if (MobG) MobG->Extract(Type, Pt, S.ageInTicks, S); // phantom adds its id * 3 flap offset on top of S.flapTime set above; armor_stand only adds isMarker
}

FString FMCLivingVisual::BaseTexture(const mcm::RenderState& S) const
{
	FString T = S.isBaby ? Look->BabyTexture : Look->Texture;
	auto Variant = [&](const TCHAR* Registry, int32 Key, const TCHAR* Prefix) // data-driven variants: textures follow <prefix><id>[_baby], or what the variant of a data pack says
	{
		if (const FMCMetaValue* V = Meta.Find(Key)) if (const FNbtTag* D = MCReg_At(Registry + 10, V->IntVal)) { FString Asset = MCReg_Str(D, S.isBaby ? TEXT("baby_asset_id") : TEXT("asset_id")); if (Asset.IsEmpty()) Asset = MCReg_Str(D, TEXT("asset_id")); /* a frog has no young one */ if (!Asset.IsEmpty()) { T = MCReg_EntityTexture(Asset); return; } }
		if (const FMCMetaValue* V = Meta.Find(Key)) { const FString Id = MCEntity_RegistryName(Registry, V->IntVal).Replace(TEXT("minecraft:"), TEXT("")); const FString N = FString(Prefix) + Id + (S.isBaby ? TEXT("_baby") : TEXT("")); if (!Id.IsEmpty() && MCMob_TextureExists(N)) T = N; }
	};
	auto Pick = [&](int32 V, std::initializer_list<const TCHAR*> Names) { if (V >= 0 && V < (int32)Names.size()) { const FString N = FString(Names.begin()[V]) + (S.isBaby ? TEXT("_baby") : TEXT("")); if (MCMob_TextureExists(N)) T = N; } };
	if (Type == TEXT("player") || Type == TEXT("mannequin")) // DefaultPlayerSkin.get: entity/player/<slim|wide>/<name> (DefaultPlayerSkin.java:12-29); MCMob_Material reads the name under the mob/ texture root (MCModelDraw.cpp:28)
	{
		T = PlayerSkin.Body.StartsWith(TEXT("mob/")) ? PlayerSkin.Body.Mid(4) : PlayerSkin.Body;
	}
	else if (Type == TEXT("pig")) Variant(TEXT("minecraft:pig_variant"), MCKey::Pig::DATA_VARIANT_ID, TEXT("pig/pig_"));
	else if (Type == TEXT("cow")) Variant(TEXT("minecraft:cow_variant"), MCKey::Cow::DATA_VARIANT_ID, TEXT("cow/cow_"));
	else if (Type == TEXT("chicken")) Variant(TEXT("minecraft:chicken_variant"), MCKey::Chicken::DATA_VARIANT_ID, TEXT("chicken/chicken_"));
	else if (Type == TEXT("cat") && !Meta.Contains(MCKey::Cat::DATA_VARIANT_ID)) T = S.isBaby ? TEXT("cat/cat_black_baby") : TEXT("cat/cat_black"); // Cat.java:86 default, not sent while unchanged
	else if (Type == TEXT("cat")) Variant(TEXT("minecraft:cat_variant"), MCKey::Cat::DATA_VARIANT_ID, TEXT("cat/cat_"));
	else if (Type == TEXT("frog")) Variant(TEXT("minecraft:frog_variant"), MCKey::Frog::DATA_VARIANT_ID, TEXT("frog/frog_"));
	else if (Type == TEXT("wolf"))
	{
		const FString Id = !Meta.Contains(MCKey::Wolf::DATA_VARIANT_ID) ? FString(TEXT("pale")) : MCEntity_RegistryName(TEXT("minecraft:wolf_variant"), Int(MCKey::Wolf::DATA_VARIANT_ID)).Replace(TEXT("minecraft:"), TEXT("")), B = Id.IsEmpty() || Id == TEXT("pale") ? FString(TEXT("wolf/wolf")) : TEXT("wolf/wolf_") + Id;
		const FMCMetaValue* Anger = Meta.Find(MCKey::Wolf::DATA_ANGER_END_TIME); // NeutralMob.java:112-119 isAngry; default -1L
		const bool bAngry = Anger && Anger->LongVal > 0 && Anger->LongVal > FMCEnvironment::Get().GetGameTime();
		const TCHAR* Suffix = (Int(MCKey::TamableAnimal::DATA_FLAGS_ID) & 4) ? TEXT("_tame") : bAngry ? TEXT("_angry") : TEXT(""); // Wolf.java:153-161 getTexture: tame, else angry, else wild
		const FString N = B + Suffix + (S.isBaby ? TEXT("_baby") : TEXT("")); if (MCMob_TextureExists(N)) T = N;
		if (const FNbtTag* D = Meta.Contains(MCKey::Wolf::DATA_VARIANT_ID) ? MCReg_At(TEXT("wolf_variant"), Int(MCKey::Wolf::DATA_VARIANT_ID)) : nullptr) // WolfVariant.AssetInfo
		{
			const FString Asset = MCReg_Str(MCReg_Get(D, S.isBaby ? TEXT("baby_assets") : TEXT("assets")), Suffix[0] ? Suffix + 1 : TEXT("wild")); if (!Asset.IsEmpty()) T = MCReg_EntityTexture(Asset);
		}
	}
	else if (Type == TEXT("axolotl")) Pick(Int(MCKey::Axolotl::DATA_VARIANT), { TEXT("axolotl/axolotl_lucy"), TEXT("axolotl/axolotl_wild"), TEXT("axolotl/axolotl_gold"), TEXT("axolotl/axolotl_cyan"), TEXT("axolotl/axolotl_blue") });
	else if (Type == TEXT("rabbit"))
	{
		const FMCMetaValue* VName = Meta.Find(MCKey::Entity::DATA_CUSTOM_NAME); // the name is on the record (MCEntityStore.h:42 Rich), same wire read as the jeb_ sheep (:450-451)
		const bool bToast = VName && VName->Rich && MCTextString(*VName->Rich) == TEXT("Toast"); // RabbitRenderer.java:74 isToast = checkMagicName(entity, "Toast"); MobRenderer.java:24-26 plain getString comparison
		if (bToast) { const TCHAR* N = S.isBaby ? TEXT("rabbit/rabbit_toast_baby") : TEXT("rabbit/rabbit_toast"); if (MCMob_TextureExists(N)) T = N; } // RabbitRenderer.java:15-16, :58-61: Toast -> rabbit_toast(_baby).png ahead of the variant map; both pngs exist under Content/MCUnreal/Textures/mob/rabbit
		else Pick(Int(MCKey::Rabbit::DATA_TYPE_ID) == 99 ? 6 : Int(MCKey::Rabbit::DATA_TYPE_ID), { TEXT("rabbit/rabbit_brown"), TEXT("rabbit/rabbit_white"), TEXT("rabbit/rabbit_black"), TEXT("rabbit/rabbit_white_splotched"), TEXT("rabbit/rabbit_gold"), TEXT("rabbit/rabbit_salt"), TEXT("rabbit/rabbit_caerbannog") });
	}
	else if (Type == TEXT("horse")) Pick(Int(MCKey::Horse::DATA_ID_TYPE_VARIANT) & 255, { TEXT("horse/horse_white"), TEXT("horse/horse_creamy"), TEXT("horse/horse_chestnut"), TEXT("horse/horse_brown"), TEXT("horse/horse_black"), TEXT("horse/horse_gray"), TEXT("horse/horse_darkbrown") });
	else if (Type == TEXT("llama") || Type == TEXT("trader_llama")) Pick(Int(MCKey::Llama::DATA_VARIANT_ID), { TEXT("llama/llama_creamy"), TEXT("llama/llama_white"), TEXT("llama/llama_brown"), TEXT("llama/llama_gray") });
	else if (Type == TEXT("parrot")) Pick(Int(MCKey::Parrot::DATA_VARIANT_ID), { TEXT("parrot/parrot_red_blue"), TEXT("parrot/parrot_blue"), TEXT("parrot/parrot_green"), TEXT("parrot/parrot_yellow_blue"), TEXT("parrot/parrot_grey") });
	else if (Type == TEXT("fox"))
	{
		static const TCHAR* Idle[] = { TEXT("fox/fox"), TEXT("fox/fox_snow") }; static const TCHAR* Sleep[] = { TEXT("fox/fox_sleep"), TEXT("fox/fox_snow_sleep") }; // FoxRenderer.java:20-26
		const TCHAR* const* Tab = (Int(MCKey::Fox::DATA_FLAGS_ID) & 32) ? Sleep : Idle; // Fox.java:115 FLAG_SLEEPING = 32; FoxRenderer.java:60
		const int32 V = FMath::Clamp(Int(MCKey::Fox::DATA_TYPE_ID), 0, 1);
		const FString N = FString(Tab[V]) + (S.isBaby ? TEXT("_baby") : TEXT("")); if (MCMob_TextureExists(N)) T = N;
	}
	else if (Type == TEXT("mooshroom")) Pick(Int(MCKey::MushroomCow::DATA_TYPE), { TEXT("cow/mooshroom_red"), TEXT("cow/mooshroom_brown") });
	else if (Type == TEXT("ghast") && S.isCharging) T = TEXT("ghast/ghast_shooting");
	else if (Type == TEXT("shulker")) { static const TCHAR* C[] = { TEXT("white"), TEXT("orange"), TEXT("magenta"), TEXT("light_blue"), TEXT("yellow"), TEXT("lime"), TEXT("pink"), TEXT("gray"), TEXT("light_gray"), TEXT("cyan"), TEXT("purple"), TEXT("blue"), TEXT("brown"), TEXT("green"), TEXT("red"), TEXT("black") }; const int32 V = Int(MCKey::Shulker::DATA_COLOR_ID, 16); if (V >= 0 && V < 16) T = FString(TEXT("shulker/shulker_")) + C[V]; }
	else if (Type == TEXT("bee"))
	{
		const FMCMetaValue* Anger = Meta.Find(MCKey::Bee::DATA_ANGER_END_TIME); // NeutralMob.java:112-119 isAngry; default -1L (Bee.java:166)
		const bool bAngry = Anger && Anger->LongVal > 0 && Anger->LongVal > FMCEnvironment::Get().GetGameTime(), bNectar = (Int(MCKey::Bee::DATA_FLAGS_ID) & 8) != 0; // Bee.java:104 FLAG_HAS_NECTAR
		const FString N = FString(bAngry ? (bNectar ? TEXT("bee/bee_angry_nectar") : TEXT("bee/bee_angry")) : (bNectar ? TEXT("bee/bee_nectar") : TEXT("bee/bee"))) + (S.isBaby ? TEXT("_baby") : TEXT("")); // BeeRenderer.java:25-37
		if (MCMob_TextureExists(N)) T = N;
	}
	else if (Type == TEXT("panda"))
	{
		static const TCHAR* G[] = { TEXT("panda/panda"), TEXT("panda/panda_lazy"), TEXT("panda/panda_worried"), TEXT("panda/panda_playful"), TEXT("panda/panda_brown"), TEXT("panda/panda_weak"), TEXT("panda/panda_aggressive") }; // PandaRenderer.java:19-36
		static const TCHAR* B[] = { TEXT("panda/panda_baby"), TEXT("panda/lazy_panda_baby"), TEXT("panda/worried_panda_baby"), TEXT("panda/playful_panda_baby"), TEXT("panda/brown_panda_baby"), TEXT("panda/weak_panda_baby"), TEXT("panda/aggressive_panda_baby") }; // PandaRenderer.java:37-54
		const int32 V = FMath::Clamp(Int(MCKey::Panda::MAIN_GENE_ID), 0, 6); // genes NORMAL..AGGRESSIVE; getOrDefault NORMAL (PandaRenderer.java:63)
		const FString N = FString(S.isBaby ? B[V] : G[V]); if (MCMob_TextureExists(N)) T = N;
	}
	else if (Type == TEXT("wither")) { const int32 IT = FMath::FloorToInt(S.invulnerableTicks); if (IT > 0 && (IT > 80 || (IT / 5) % 2 != 1) && MCMob_TextureExists(TEXT("wither/wither_invulnerable"))) T = TEXT("wither/wither_invulnerable"); } // WitherBossRenderer.java:26-29: Mth.floor(state.invulnerableTicks), Java int division
	else if (Type == TEXT("strider") && Int(MCKey::Strider::DATA_SUFFOCATING) != 0) { const TCHAR* N = S.isBaby ? TEXT("strider/strider_cold_baby") : TEXT("strider/strider_cold"); if (MCMob_TextureExists(N)) T = N; } // StriderRenderer.java:35-41; Strider.java:132 default false
	else if (Type == TEXT("vex") && (Int(MCKey::Vex::DATA_FLAGS_ID) & 1) != 0 && MCMob_TextureExists(TEXT("illager/vex_charging"))) T = TEXT("illager/vex_charging"); // VexRenderer.java:25-27; Vex.java:51 FLAG_IS_CHARGING = 1
	else if (Type == TEXT("copper_golem"))
	{
		static const TCHAR* CG[] = { TEXT("copper_golem/copper_golem"), TEXT("copper_golem/copper_golem_exposed"), TEXT("copper_golem/copper_golem_weathered"), TEXT("copper_golem/copper_golem_oxidized") }; // CopperGolemOxidationLevels.java:9-40
		const TCHAR* N = CG[FMath::Clamp(Int(MCKey::CopperGolem::DATA_WEATHER_STATE), 0, 3)]; // default UNAFFECTED (CopperGolem.java:172)
		if (MCMob_TextureExists(N)) T = N;
	}
	else if (Type == TEXT("zombie_nautilus"))
	{
		const FMCMetaValue* V = Meta.Find(MCKey::ZombieNautilus::DATA_VARIANT_ID); const FString Id = V ? MCEntity_RegistryName(TEXT("minecraft:zombie_nautilus_variant"), V->IntVal).Replace(TEXT("minecraft:"), TEXT("")) : FString();
		if (Id == TEXT("warm") && MCMob_TextureExists(TEXT("nautilus/zombie_nautilus_coral"))) T = TEXT("nautilus/zombie_nautilus_coral"); if (const FString Asset = V ? MCReg_Str(MCReg_At(TEXT("zombie_nautilus_variant"), V->IntVal), TEXT("asset_id")) : FString(); !Asset.IsEmpty()) T = MCReg_EntityTexture(Asset); // ZombieNautilusRenderer.java:69-71; default zombie_nautilus NORMAL (ZombieNautilusVariants.java:26-27)
	}
	else if (Type == TEXT("tropical_fish")) { const TCHAR* N = (Int(MCKey::TropicalFish::DATA_ID_TYPE_VARIANT) & 65535) >= 256 ? TEXT("fish/tropical_b") : TEXT("fish/tropical_a"); if (MCMob_TextureExists(N)) T = N; } // TropicalFishRenderer.java:33-38: LARGE patterns 256-261 on tropical_b, rest on tropical_a
	return T;
}

mcm::Model* FMCLivingVisual::BodyModel(const mcm::RenderState& S)
{
	auto Entry = [&](const TCHAR* Registry, int32 Key) -> FString // variant entry name the server synced; empty when the record has no id (MCEntity_RegistryName, MCConnection.cpp:3469)
	{
		const FMCMetaValue* V = Meta.Find(Key); if (const FNbtTag* D = V ? MCReg_At(Registry + 10, V->IntVal) : nullptr) return MCReg_Str(D, TEXT("model")); // ModelAndTexture: "cold", "warm", or nothing for the normal one
		return V ? MCEntity_RegistryName(Registry, V->IntVal).Replace(TEXT("minecraft:"), TEXT("")) : FString();
	};
	mcm::Model* Own = S.isBaby ? Baby.get() : Adult.get();
	if (Type == TEXT("pig")) return !S.isBaby && Entry(TEXT("minecraft:pig_variant"), MCKey::Pig::DATA_VARIANT_ID) == TEXT("cold") ? Extra("ColdPigModel", "cold_pig#main") : Own; // PigRenderer.java:41-50: COLD adult ColdPigModel cold_pig, baby always BabyPigModel pig_baby; default pig_temperate NORMAL (PigVariants.java:28-30)
	if (Type == TEXT("cow"))
	{
		const FString V = Entry(TEXT("minecraft:cow_variant"), MCKey::Cow::DATA_VARIANT_ID);
		if (V == TEXT("warm")) return Extra("CowModel", S.isBaby ? "warm_cow_baby#main" : "warm_cow#main"); // CowRenderer.java:32 WARM
		if (V == TEXT("cold")) return Extra("CowModel", S.isBaby ? "cold_cow_baby#main" : "cold_cow#main"); // CowRenderer.java:34 COLD; NORMAL cow/cow_baby (:30), default cow_temperate (CowVariants.java:28-30)
		return Own;
	}
	if (Type == TEXT("chicken")) return !S.isBaby && Entry(TEXT("minecraft:chicken_variant"), MCKey::Chicken::DATA_VARIANT_ID) == TEXT("cold") ? Extra("ColdChickenModel", "cold_chicken#main") : Own; // ChickenRenderer.java:30-43: COLD adult ColdChickenModel cold_chicken, baby BabyChickenModel chicken_baby; default chicken_temperate (ChickenVariants.java:28-30)
	if (Type == TEXT("salmon")) { const int32 V = Int(MCKey::Salmon::DATA_TYPE, 1); return V == 0 ? Extra("SalmonModel", "salmon_small#main") : V == 2 ? Extra("SalmonModel", "salmon_large#main") : Own; } // SalmonRenderer: SMALL/MEDIUM/LARGE on salmon_small/salmon/salmon_large layers; DATA_TYPE default MEDIUM id 1 (Salmon.java:75, :155-159)
	if (Type == TEXT("pufferfish")) { const int32 Puff = Int(MCKey::Pufferfish::PUFF_STATE); return Puff == 0 ? Extra("PufferfishSmallModel", "pufferfish_small#main") : Puff == 1 ? Extra("PufferfishMidModel", "pufferfish_medium#main") : Own; } // PufferfishRenderer.java:42-46; default puff 0 (Pufferfish.java:54)
	if (Type == TEXT("tropical_fish")) return (Int(MCKey::TropicalFish::DATA_ID_TYPE_VARIANT) & 65535) >= 256 ? Extra("TropicalFishLargeModel", "tropical_fish_large#main") : Own; // TropicalFishRenderer.java:55-59: LARGE patterns 256-261 (TropicalFish.java:285-290) on TropicalFishLargeModel, rest (unknown ids decode to KOB, SMALL) on SmallModel; default packed 0 (TropicalFish.java:100)
	if (Type == TEXT("zombie_nautilus")) return Entry(TEXT("minecraft:zombie_nautilus_variant"), MCKey::ZombieNautilus::DATA_VARIANT_ID) == TEXT("warm") ? Extra("ZombieNautilusCoralModel", "zombie_nautilus_coral#main") : Own; // ZombieNautilusRenderer.java:51-60: WARM coral entry on ZombieNautilusCoralModel; default zombie_nautilus NORMAL (ZombieNautilusVariants.java:26-27)
	return Own;
}

void FMCLivingVisual::Layers(const mcm::RenderState& S, TArray<FLayerDraw>& Out)
{
	mcm::Model* Self = BodyModel(S); const FColor W = FColor::White; // the layers get the body model the type's renderer picks from the state
	auto Eyes = [&](const TCHAR* T) { Out.Add({ Self, T, W, false, true }); };
	if (Type == TEXT("sheep"))
	{
		static const int32 Tints[16] = { -393218, -425955, -3715395, -12930086, -75715, -8337633, -816214, -12103854, -6447721, -15295332, -7785800, -12827478, -8170446, -10585066, -5231066, -14869215 }; // CommonColors.TEXTURE_TINT_COLORS (CommonColors.java:22-39), white..black
		auto SheepColor = [&](int32 Dye) -> int32 { return Dye == 0 ? -1644826 : (-16777216 | (FMath::Clamp((int32)FMath::FloorToFloat(((Tints[Dye] >> 16) & 0xFF) * 0.75f), 0, 255) << 16) | (FMath::Clamp((int32)FMath::FloorToFloat(((Tints[Dye] >> 8) & 0xFF) * 0.75f), 0, 255) << 8) | FMath::Clamp((int32)FMath::FloorToFloat((Tints[Dye] & 0xFF) * 0.75f), 0, 255)); }; // ColorLerper.java:24-26 SHEEP_COLORS = zipMap(DyeColor.values, TEXTURE_TINT_COLORS, getModifiedColor 0.75F); :43-51 white -> -1644826, else ARGB.color(255, clamp(floor(c * 0.75)))
		const FMCMetaValue* VName = Meta.Find(MCKey::Entity::DATA_CUSTOM_NAME);
		const bool bJeb = VName && VName->Rich && MCTextString(*VName->Rich) == TEXT("jeb_"); // SheepRenderer.java:36 state.isJebSheep = checkMagicName(entity, "jeb_")
		int32 WoolARGB = SheepColor(S.woolColor >= 0 && S.woolColor < 16 ? S.woolColor : 0); // out of range reads as white, DyeColor.byId default
		if (bJeb) // SheepRenderState.java:13-15 getWoolColor: jeb -> ColorLerper.getLerpedColor(Type.SHEEP, ageInTicks), else SHEEP.getColor(woolColor)
		{
			const int32 TickCount = mcm::Mth::floor(S.ageInTicks), Value = TickCount / 25; // ColorLerper.java:32-33: Mth.floor(tick) (Mth.java:68-70); tickCount / colorDuration, SHEEP colorDuration 25 (ColorLerper.java:55); Java int division truncates toward zero
			const int32 C1 = SheepColor(Value % 16), C2 = SheepColor((Value + 1) % 16); // ColorLerper.java:34-36: c1 = value % colorCount, c2 = (value + 1) % colorCount, colorCount = DyeColor.values().length = 16 (:55)
			const float SubStep = ((float)(TickCount % 25) + (S.ageInTicks - (float)TickCount)) / 25.0f; // ColorLerper.java:37: (tickCount % colorDuration + Mth.frac(tick)) / colorDuration; Mth.frac(f) = f - floor(f) (Mth.java:308-310)
			auto Lerp = [](float A, int32 P0, int32 P1) -> int32 { return P0 + (int32)FMath::FloorToFloat(A * (float)(P1 - P0)); }; // Mth.lerpInt (Mth.java:531-533): p0 + floor(alpha * (p1 - p0))
			WoolARGB = Lerp(SubStep, C1 >> 24 & 0xFF, C2 >> 24 & 0xFF) << 24 | Lerp(SubStep, C1 >> 16 & 0xFF, C2 >> 16 & 0xFF) << 16 | Lerp(SubStep, C1 >> 8 & 0xFF, C2 >> 8 & 0xFF) << 8 | Lerp(SubStep, C1 & 0xFF, C2 & 0xFF); // ARGB.srgbLerp (ARGB.java:251-256): per-channel lerpInt, packed with ARGB.color
		}
		if (!S.isInvisible && (bJeb || S.woolColor != 0) && !S.isBaby) Out.Add({ Extra("SheepFurModel", "sheep#wool_undercoat"), TEXT("sheep/sheep_wool_undercoat"), FColor((uint8)(WoolARGB >> 16 & 0xFF), (uint8)(WoolARGB >> 8 & 0xFF), (uint8)(WoolARGB & 0xFF), (uint8)(WoolARGB >> 24 & 0xFF)), false, false }); // SheepWoolUndercoatLayer.java:32-33: not invisible, jeb or non-white wool, adult; tint state.getWoolColor(), alpha 1; layer added before the wool (SheepRenderer.java:18-19)
		if (!S.isSheared) Out.Add({ S.isBaby ? Extra("BabySheepModel", "sheep_baby#wool") : Extra("SheepFurModel", "sheep#wool"), S.isBaby ? TEXT("sheep/sheep_wool_baby") : TEXT("sheep/sheep_wool"), FColor((uint8)(WoolARGB >> 16 & 0xFF), (uint8)(WoolARGB >> 8 & 0xFF), (uint8)(WoolARGB & 0xFF)), false, false }); // SheepWoolLayer.java:54 state.getWoolColor()
	}
	else if (Type == TEXT("slime")) Out.Add({ Extra("SlimeModel", "slime#outer"), TEXT("slime/slime"), W, true, false });
	else if (Type == TEXT("spider") || Type == TEXT("cave_spider")) Eyes(TEXT("spider/spider_eyes"));
	else if (Type == TEXT("enderman")) Eyes(TEXT("enderman/enderman_eyes"));
	else if (Type == TEXT("phantom")) Eyes(TEXT("phantom/phantom_eyes"));
	else if (Type == TEXT("drowned")) Out.Add({ S.isBaby ? Extra("BabyDrownedModel", "drowned_baby#outer") : Extra("DrownedModel", "drowned#outer"), S.isBaby ? TEXT("zombie/drowned_outer_layer_baby") : TEXT("zombie/drowned_outer_layer"), W, false, false });
	else if (Type == TEXT("stray")) Out.Add({ Extra("SkeletonModel", "stray#outer"), TEXT("skeleton/stray_overlay"), W, false, false });
	else if (Type == TEXT("bogged")) Out.Add({ Extra("SkeletonModel", "bogged#outer"), TEXT("skeleton/bogged_overlay"), W, false, false });
	else if (Type == TEXT("frostbite") && !S.isBaby) Out.Add({ Extra("FrostbiteModel", "frostbite#outer"), TEXT("zombie/frostbite_outer_layer"), W, false, false }); // FrostbiteOuterLayer.java:14, :30-31: adults only, FrostbiteModel on FROSTBITE_OUTER_LAYER (ModelLayers.java:119), tint -1 (none = white), alpha 1
	else if (Type == TEXT("cat") && (Int(MCKey::TamableAnimal::DATA_FLAGS_ID) & 4)) Out.Add({ S.isBaby ? Extra("BabyCatModel", "cat_baby#collar") : Extra("AdultCatModel", "cat#collar"), S.isBaby ? TEXT("cat/cat_collar_baby") : TEXT("cat/cat_collar"), GMCDye[Int(MCKey::Cat::DATA_COLLAR_COLOR, 14) & 15], false, false });
	else if (Type == TEXT("villager") || Type == TEXT("zombie_villager")) // VillagerProfessionLayer: biome type, then profession
	{
		const FMCMetaValue* V = Meta.Find(Type == TEXT("villager") ? MCKey::Villager::DATA_VILLAGER_DATA : MCKey::ZombieVillager::DATA_VILLAGER_DATA); const FString P = Type + TEXT("/");
		static const TCHAR* Types[] = { TEXT("desert"), TEXT("jungle"), TEXT("plains"), TEXT("savanna"), TEXT("snow"), TEXT("swamp"), TEXT("taiga") };
		static const TCHAR* Prof[] = { TEXT("none"), TEXT("armorer"), TEXT("butcher"), TEXT("cartographer"), TEXT("cleric"), TEXT("farmer"), TEXT("fisherman"), TEXT("fletcher"), TEXT("leatherworker"), TEXT("librarian"), TEXT("mason"), TEXT("nitwit"), TEXT("shepherd"), TEXT("toolsmith"), TEXT("weaponsmith") };
		const int32 Ty = V && V->IntArr.Num() == 3 ? V->IntArr[0] : 2, Pr = V && V->IntArr.Num() == 3 ? V->IntArr[1] : 0; const FString TyT = P + (S.isBaby ? TEXT("baby/") : TEXT("type/")) + Types[FMath::Clamp(Ty, 0, 6)];
		// hat kinds from the villager section of the .png.mcmeta files (client-26.4.jar assets/minecraft/textures/entity/...); 0 NONE, 1 PARTIAL, 2 FULL (VillagerMetadataSection.java:16-18), absent section reads NONE (:10)
		static const uint8 THat[7] = { 2, 0, 0, 0, 2, 0, 0 }; // villager/type: desert.png.mcmeta and snow.png.mcmeta say full; jungle/plains/savanna/swamp/taiga have no villager section
		static const uint8 PHat[15] = { 0, 0, 1, 0, 0, 2, 2, 2, 0, 2, 0, 0, 2, 0, 0 }; // villager/profession: butcher partial; farmer, fisherman, fletcher, librarian, shepherd full; none.png has no mcmeta -> NONE for the rest
		static const uint8 ZTHat[7] = { 0, 0, 0, 0, 0, 0, 0 }; // zombie_villager/type has no .png.mcmeta files at all -> NONE
		static const uint8 ZPHat[15] = { 0, 0, 1, 0, 0, 2, 2, 2, 0, 2, 0, 0, 2, 0, 0 }; // zombie_villager/profession: the same mcmeta values as villager/profession
		const int32 TyI = FMath::Clamp(Ty, 0, 6);
		const uint8 TypeHat = Type == TEXT("villager") ? THat[TyI] : ZTHat[TyI], ProfHat = Pr >= 0 && Pr < 15 ? (Type == TEXT("villager") ? PHat[Pr] : ZPHat[Pr]) : 0; // getHatData(:91-104) of the type and profession holders; an unknown profession key has no texture -> NONE
		const bool bTypeHatVisible = ProfHat == 0 || (ProfHat == 1 && TypeHat != 2); // VillagerProfessionLayer.java:65-66: profession hat NONE, or PARTIAL and the type hat not FULL
		auto NoHat = [&](const char* Cl, const FString& Ly) -> mcm::Model* // the *_NO_HAT layers bake the body mesh minus the head subtree: VillagerModel.java:66-70, BabyVillagerModel.java:17-21, ZombieVillagerModel.java:61-66, BabyZombieVillagerModel.java:56-61 clearChild("head").clearRecursively()
		{
			mcm::Model* M = Extra(Cl, TCHAR_TO_UTF8(*Ly));
			auto Hide = [&](auto&& Self, mcm::ModelPart* Q) -> void { Q->visible = false; for (auto& C : Q->Children) Self(Self, C.get()); };
			if (M && M->root) if (mcm::ModelPart* H = M->root->Find("head")) Hide(Hide, H);
			return M;
		};
		mcm::Model* TypeModel = Self; // VillagerProfessionLayer.java:63,67-68: the type layer goes on the no-hat model (VILLAGER_NO_HAT / VILLAGER_BABY_NO_HAT / ZOMBIE_VILLAGER_NO_HAT / ZOMBIE_VILLAGER_BABY_NO_HAT, VillagerRenderer.java:27-28, ZombieVillagerRenderer.java:37-38) unless the type hat is visible
		if (!bTypeHatVisible) TypeModel = NoHat(S.isBaby ? (Type == TEXT("villager") ? "BabyVillagerModel" : "BabyZombieVillagerModel") : (Type == TEXT("villager") ? "VillagerModel" : "ZombieVillagerModel"), Type + (S.isBaby ? TEXT("_baby") : TEXT("")) + TEXT("#main"));
		if (MCMob_TextureExists(TyT)) Out.Add({ TypeModel, TyT, W, false, false });
		if (!S.isBaby && Pr > 0 && Pr < 15) // VillagerProfessionLayer.java:69: not NONE, adult; on the parent model with the hat (:71)
		{
			const FString PT = P + TEXT("profession/") + Prof[Pr];
			if (MCMob_TextureExists(PT)) Out.Add({ Self, PT, W, false, false });
			if (Pr != 11) // nitwit gets no profession_level layer (:72-77)
			{
				static const TCHAR* Lvl[] = { TEXT("stone"), TEXT("iron"), TEXT("gold"), TEXT("emerald"), TEXT("diamond") }; // LEVEL_LOCATIONS map 1..5 (VillagerProfessionLayer.java:29-35)
				const int32 L = V && V->IntArr.Num() == 3 ? FMath::Clamp(V->IntArr[2], 1, 5) : 1; // Math.clamp(villagerData.level(), 1, 5) (:74); IntArr[2] is the synced level (VillagerData.java:36-44), VillagerData keeps level >= 1 (:47)
				const FString LT = P + TEXT("profession_level/") + Lvl[L - 1];
				if (MCMob_TextureExists(LT)) Out.Add({ Self, LT, W, false, false });
			}
		}
	}
}

void FMCLivingVisual::EmitParts(const mcm::RenderState& S, const FMCPose& P, FVector2D& EL, TFunctionRef<void(mcm::Model*, const FString&, const FColor&, bool, bool, uint8)> Draw, FMCItemMeshes& Gear)
{
	mcm::Model* M = BodyModel(S); // the body model the type's renderer picks from the state (pig/cow/chicken variant, salmon size, pufferfish puff, tropical fish size, zombie nautilus variant); the Look pair otherwise
	FMCVisualCtx FC; FC.R = &Rec; FC.Type = Type; if (MCFlame_IsBurning(FC) || Type == TEXT("wither") || Type == TEXT("magma_cube") || Type == TEXT("vex") || Type == TEXT("allay") || Type == TEXT("blaze")) EL.X = 240.0; // EntityRenderer.java:58-60 getBlockLightLevel: the block light of a burning entity is 15 (240 = 15 x 16); always 15: WitherBossRenderer.java:22-24, MagmaCubeRenderer.java:17-19, VexRenderer.java:21-23, AllayRenderer.java:37-39, BlazeRenderer.java:17-19
	else if (Type == TEXT("glow_squid")) EL.X = FMath::Max(EL.X, 16.0 * (int32)(15.0f * FMath::Clamp(1.0f - Int(MCKey::GlowSquid::DATA_DARK_TICKS_REMAINING) / 10.0f, 0.0f, 1.0f))); // GlowSquidRenderer.java:23-26
	if (Type == TEXT("illusioner")) if (mcm::ModelPart* Hat = M && M->root ? M->root->Lookup("hat") : nullptr) Hat->visible = true; // IllusionerRenderer.java:38
	// LivingEntityRenderer.submit + setupRotations; the body is drawn only when visible, the layers and the gear always
	const float White = Type == TEXT("creeper") && (int32)(S.swelling * 10.0f) % 2 != 0 ? FMath::Clamp(S.swelling, 0.5f, 1.0f) : 0.0f; // CreeperRenderer.getWhiteOverlayProgress; codes 1..15 in the world shader
	const uint8 Overlay = S.hasRedOverlay ? 179 : White > 0.0f ? (uint8)(White * 15.0f) : 255; // OverlayTexture red row: 0xB2FF0000
	FColor Tint = FColor::White;
	if (Type == TEXT("tropical_fish")) // TropicalFishRenderer.getModelTint (:63-65) = state.baseColor = TEXTURE_TINT_COLORS pick of the packed variant's base color (:48)
	{
		static const int32 Tints[16] = { -393218, -425955, -3715395, -12930086, -75715, -8337633, -816214, -12103854, -6447721, -15295332, -7785800, -12827478, -8170446, -10585066, -5231066, -14869215 }; // CommonColors.TEXTURE_TINT_COLORS (CommonColors.java:22-39), white..black
		const int32 Dye = (Int(MCKey::TropicalFish::DATA_ID_TYPE_VARIANT) >> 16) & 0xFF, ARGB = Dye < 16 ? Tints[Dye] : Tints[0]; // DyeColor.byId: out of range -> first entry, ZERO strategy (ByteBufCodecs.java:653-655)
		Tint = FColor((uint8)(ARGB >> 16 & 0xFF), (uint8)(ARGB >> 8 & 0xFF), (uint8)(ARGB & 0xFF), (uint8)(ARGB >> 24 & 0xFF)); // GMCDye's convention: first arg is the Java R byte (MCModelDraw.cpp:10)
	}
	else if (Type == TEXT("wolf") && S.wetShade != 1.0f) { const uint8 Wet = (uint8)FMath::FloorToInt32(S.wetShade * 255.0f); Tint = FColor(Wet, Wet, Wet); } // WolfRenderer.java:21-24 ARGB.colorFromFloat
	if (Type == TEXT("ender_dragon") && S.deathTime > 0.0f) // EnderDragonRenderer.java:57-61: entityCutoutDissolve(dragon, dragon_exploding) (:33) with ARGB.white(alpha = 1 - deathTime / 200) (:58), NO_OVERLAY (:60)
	{
		const int32 J = FMath::Clamp((int32)((1.0f - S.deathTime / 200.0f) * 255.0f), 0, 255);
		// core/entity.fsh DISSOLVE: a pixel is discarded while the vertex alpha is below the mask's alpha; done here on the picture itself, renewed when the step changes
		static TArray<uint8> Skin, Mask; static int32 DW = 0, DH = 0, LastJ = -1;
		if (Skin.Num() == 0)
		{
			TArray<uint8> PngA, PngB; int32 MW = 0, MH = 0; const FString Dir = FPaths::ProjectContentDir() / TEXT("MCUnreal/Textures/mob/enderdragon/");
			if (!FFileHelper::LoadFileToArray(PngA, *(Dir + TEXT("dragon.png"))) || !FFileHelper::LoadFileToArray(PngB, *(Dir + TEXT("dragon_exploding.png"))) || !MCDecodePngToBGRA(PngA, DW, DH, Skin) || !MCDecodePngToBGRA(PngB, MW, MH, Mask) || MW != DW || MH != DH) Skin.Init(0, 4);
		}
		if (LastJ != J && Skin.Num() > 4)
		{
			LastJ = J; TArray<FColor> Px; Px.SetNumUninitialized(DW * DH);
			for (int32 i = 0; i < DW * DH; ++i) Px[i] = FColor(Skin[i * 4 + 2], Skin[i * 4 + 1], Skin[i * 4], J < Mask[i * 4 + 3] ? 0 : Skin[i * 4 + 3]);
			MCWorldTexture_Set(TEXT("mob/enderdragon/dragon_dissolve"), DW, DH, Px);
		}
		if (!S.isInvisible) Draw(M, Skin.Num() > 4 ? TEXT("enderdragon/dragon_dissolve") : TEXT("enderdragon/dragon"), FColor::White, false, false, 255); // the body is submitted only when isBodyVisible (LivingEntityRenderer.java:137-139)
	}
	else if (!S.isInvisible || Type == TEXT("illusioner")) Draw(M, BaseTexture(S), Tint, Type == TEXT("sulfur_cube"), false, Overlay); /* SulfurCubeModel.java:16 entityTranslucent */ // LivingEntityRenderer.submit :93-98 (IllusionerRenderer.java:75-77 isBodyVisible is always true); the dragon's overlayCoords is OverlayTexture.pack(0.0F, hasRedOverlay) (EnderDragonRenderer.java:56, :63), the same red row as :470
	else M->setupAnim(S); // the body model still needs its pose for the gear; of the layers below only the eyes (EyesLayer) are drawn on an invisible mob (RenderLayer.java:31, SlimeOuterLayer.java:30, SheepWoolLayer.java:39)
	TArray<FLayerDraw> Ls; Layers(S, Ls); for (const FLayerDraw& L : Ls) if (!S.isInvisible || L.bFullBright) Draw(L.Model, L.Texture, L.Tint, L.bTranslucent, L.bFullBright, Overlay);
	if (Type == TEXT("ender_dragon")) Draw(M, TEXT("enderdragon/dragon_eyes"), FColor::White, false, true, 255); // EnderDragonRenderer.java:66: the eyes are submitted ALWAYS (dying or not) with RenderTypes.eyes (:34, full bright) and NO_OVERLAY

	// Gear: one FMCItemMeshes from the type's emitter, uploaded after the body sections
	auto ExtraModel = [this](const char* Cl, const char* Ly) // must outlive C (TFunctionRef)
	{
		const FString L = UTF8_TO_TCHAR(Ly);
		if (bSlimSkin && FString(Cl) == TEXT("PlayerModel") && L.StartsWith(TEXT("player#"))) // AvatarRenderer.java:50: the armor set is slimSteve ? PLAYER_SLIM_ARMOR : PLAYER_ARMOR
			return Extra("PlayerModel", TCHAR_TO_UTF8(*FString(TEXT("player_slim")) + L.Mid(6))); // Mid(6) keeps the "#": player_slim#helmet..boots are exported in mcentities.bin
		return Extra(Cl, Ly);
	};
	FMCGearCtx C = { Type, S, M, P, Rec.Equip, EL, Overlay, ExtraModel, &PlayerSkin }; // EL: state.lightCoords with the burning block light 15 (EntityRenderer.java:243, :58-60)
	if (HGearType(Type)) MCGear_Humanoid(C, Gear);
	else if (AGearType(Type)) MCGear_Animal(C, Rec, Gear);
	MCGear_Swirl(C, Gear); MCGear_MobLayers(C, Rec, Gear); // the card-listed per-mob layers in the renderers' order (MCMobLayers.h); it dispatches on C.Type internally, unknown types fall through
	MCGear_BodyExtras(C, Rec, Gear); // AvatarRenderer.java:55,60-62: ArrowLayer / ParrotOnShoulder / SpinAttackEffect / BeeStinger after the mob layers; player/mannequin only (MCBodyExtras.cpp:99), other types fall through
}

bool FMCLivingVisual::ShulkerRenderPosition(FVector& Out) const
{
	return MobG && MobG->ShulkerRenderPosition(Rec.Scale(), Out);
}

int32 FMCLivingVisual::Copies(const mcm::RenderState& S) const { return Type == TEXT("illusioner") && S.isInvisible ? 4 : 1; } // IllusionerRenderer.java:56-73
void FMCLivingVisual::CopyPose(const mcm::RenderState& S, int32 I, float Pt, FMCPose& P) const // :61-65
{
	if (Copies(S) == 1) return;
	const FVector O = Rec.Illusions ? Rec.Illusions->At(I, Pt) : FVector::ZeroVector;
	P.Translate(O.X + mcm::Mth::cos(I + S.ageInTicks * 0.5f) * 0.025, O.Y + mcm::Mth::cos(I + S.ageInTicks * 0.75f) * 0.0125, O.Z + mcm::Mth::cos(I + S.ageInTicks * 0.7f) * 0.025);
}

FVector FMCLivingVisual::Render(UProceduralMeshComponent* Mesh, float Pt, const FVector2D& Light)
{
	mcm::RenderState S; Extract(Pt, S);
	const FVector At = PosO + (Pos - PosO) * Pt + MCBody_Offset(Type, S, Rec) + (Rec.Vehicle && MCSound_Connection() ? MCSound_Connection()->EntityStore.CartOffset(Rec.Vehicle, Pt) : FVector::ZeroVector); int32 Sec = 0; // + the getRenderOffset overrides (AvatarRenderer.java:69-72, EndermanRenderer.java:29-37, ShulkerRenderer.java:29-31) in MCBodyPose.cpp; At stays in MC block units (MCEntityActor.cpp:642)
	FVector2D EL = Light; const FVector WorldAt(At.X * 100.0, At.Z * 100.0, At.Y * 100.0); const bool bGpu = MCGpuModels::On() && !Mesh->bRenderCustomDepth; int32 Lay = 0; // a mob with an outline stays in its own component, which the outline pass marks
	{
		// LivingEntityRenderer.submit + setupRotations; the body is drawn only when visible, the layers and the gear always
		FMCItemMeshes Meshes; // the gear emitters' meshes, uploaded after the body sections
		for (int32 Cp = 0; Cp < Copies(S); ++Cp)
		{
		FMCPose P; CopyPose(S, Cp, Pt, P); MCBody_Pose(Type, S, Rec, P); EL = Light; // the whole pose stack, 1:1 in Java order (LivingEntityRenderer.java:74-89) plus every setupRotations/scale override, in MCBodyPose.cpp
		EmitParts(S, P, EL, [&](mcm::Model* Md, const FString& Tex, const FColor& Tint, bool bTranslucent, bool bFull, uint8 Overlay)
		{
			UMaterialInterface* Mat = Md ? MCMob_Material(Tex, bTranslucent) : nullptr; if (!Mat) return;
			Md->setupAnim(S); if (bGpu && !bTranslucent) { MCGpuModels::Model(*Md->root, P, Tint, Overlay, Lay++ * 0.0015, bFull ? FVector2D(240, 240) : EL, Mat, WorldAt); return; }
			FMCModelMesh O; MCModel_Emit(*Md->root, P, Tint, Overlay, Lay++ * 0.0015, O); // layers share the skin's faces; equal depth would show their transparent texels
			if (!O.P.Num()) return;
			TArray<FVector2D> UV1; UV1.Init(bFull ? FVector2D(240, 240) : EL, O.P.Num()); // EL carries the burning-entity block light 15 (EntityRenderer.java:58-60)
			Mesh->CreateMeshSection(Sec, O.P, O.T, O.N, O.UV, UV1, {}, {}, O.C, TArray<FProcMeshTangent>(), false); Mesh->SetMaterial(Sec++, MCLook_For(Mat, true));
		}, Meshes);
		}
	// Decals for living entities into the same collection: shadow (EntityRenderer.extractShadowPieces :319-334). The leash is drawn by AMCEntityActor::DrawLeash.
	// MCEntityDecals.h offers no fire decal; the fishing line is hook-only.
	UWorld* WCtx = Mesh->GetWorld(); UMCWorldManager* WM = WCtx ? WCtx->GetSubsystem<UMCWorldManager>() : nullptr;
	const APlayerController* PC = WCtx ? WCtx->GetFirstPlayerController() : nullptr;
	if (ShadowRadius > 0.0f && WM && PC && PC->PlayerCameraManager && !S.isInvisible) // the isInvisible gate is EntityRenderer.java:285
	{
		static FMCPhysWorld DecalWorld; if (!DecalWorld.GetState) DecalWorld.GetState = [](int32 X, int32 Y, int32 Z) -> uint32 { const UMCConnection* C2 = MCSound_Connection(); return C2 ? C2->GetBlockStateAt(X, Y, Z) : 0; }; // McWorldView precedent (MCEntityActor.cpp:304-312)
		const FVector Cam = PC->PlayerCameraManager->GetCameraLocation() / 100.0; const bool bSky = FMCEnvironment::Get().HasSkyLight();
		FMCVisualCtx X; X.R = &Rec; X.Type = Type; X.At = At; X.YRot = YRot; X.XRot = XRot; X.Age = S.ageInTicks; X.Partial = Pt; X.Light = EL; // EL carries the burning-entity block light 15 (EntityRenderer.java:58-60)
		X.World = &DecalWorld; X.CameraPos = FVector(Cam.X, Cam.Z, Cam.Y); // the DrawThing camera header (MCEntityActor.cpp:477-478)
		const bool bCube = Type == TEXT("slime") || Type == TEXT("magma_cube") || Type == TEXT("sulfur_cube"); // LivingEntityRenderer.getShadowRadius: x scale (age scale), cubes x size
		const float Radius = MCEntityShadow_Radius(Type, S.isBaby, bCube ? (float)FMath::Max(1, Int(MCKey::AbstractCubeMob::ID_SIZE, 1)) : Type == TEXT("pufferfish") ? (float)Int(MCKey::Pufferfish::PUFF_STATE) : S.scale * (S.isBaby ? MCBabyDims_AgeScale(Type) : 1.0f)); // LivingEntityRenderer.java:237-239 state.scale, MobRenderer.java:20-22 ageScale
		MCDecal_Shadow(X, Radius, 1.0f, [&](int32 BX, int32 BY, int32 BZ) { return FMath::Max((int32)WM->GetBlockLight(BX, BY, BZ), bSky ? (int32)WM->GetSkyLight(BX, BY, BZ) : 0); }, Meshes.FindOrAdd(TEXT("misc/shadow|a"))); // Strength 1.0f is the default getShadowStrength (EntityRenderer.java:42); brightness getMaxLocalRawBrightness 0-15 (EntityRenderer.java:324), AMCEntityActor.cpp:459-461
	}
	if (PC && PC->PlayerCameraManager) // EntityRenderDispatcher.java:167-168: submitFlame with the camera rotation when renderState.displayFireAnimation
	{
		FMCVisualCtx FX; FX.R = &Rec; FX.Type = Type; FX.At = At; FX.Age = S.ageInTicks; FX.Partial = Pt; // the DrawThing ctx header (MCEntityActor.cpp:481-483)
		if (MCFlame_Display(FX)) // Entity.java:3366-3368 displayFireAnimation
		{
			const FVector2f Box = MCEntity_Box(Rec); // state.boundingBoxWidth/Height = getBbWidth/getBbHeight (EntityRenderer.java:169-170)
			MCFlame_Emit(FX, Box.X, Box.Y, PC->PlayerCameraManager->GetCameraRotation().Yaw - 90.0f, Meshes); // MC camera yaw = UE yaw - 90 (the look vector pair MCEntityRender.cpp:213)
		}
	}
	Sections = MCItemModels::Upload(Mesh, Meshes, Sections, Sec, bGpu ? &WorldAt : nullptr); // Upload creates one section per texture from Sec on and clears the rest up to Sections (MCItemModels.h:22-23)
	}
	return At;
}

bool FMCLivingVisual::EmitTo(const FMCPose& Outer, float Partial, const FVector2D& Light, FMCItemMeshes& Out, const float* PortraitRot)
{
	mcm::RenderState S; Extract(Partial, S);
	if (PortraitRot) { S.bodyRot = PortraitRot[0]; S.yRot = PortraitRot[1]; S.xRot = PortraitRot[2]; S.scale = 1.0f; } // EntityPortraitWidget.java:64-72, :104-107
	FVector2D EL = Light; int32 Part = 0;
	for (int32 Cp = 0; Cp < Copies(S); ++Cp)
	{
	FMCPose BP; CopyPose(S, Cp, Partial, BP); MCBody_Pose(Type, S, Rec, BP); EL = Light; // the entity's own pose stack, 1:1 in Java order (LivingEntityRenderer.java:74-89, MCBodyPose.cpp)
	FMCPose P; // P = Outer * BP; Java PoseStack multiplies on the right, the product MCSpinningMob_Emit used to do inline
	double BM[3][4]; FMemory::Memcpy(BM, BP.M, sizeof(BM));
	for (int32 i = 0; i < 3; ++i) for (int32 j = 0; j < 4; ++j)
		P.M[i][j] = Outer.M[i][0] * BM[0][j] + Outer.M[i][1] * BM[1][j] + Outer.M[i][2] * BM[2][j] + (j == 3 ? Outer.M[i][3] : 0.0);
	EmitParts(S, P, EL, [&](mcm::Model* Md, const FString& Tex, const FColor& Tint, bool bTranslucent, bool bFull, uint8 Overlay)
	{
		if (!Md) return;
		Md->setupAnim(S);
		FMCModelMesh& Dst = Out.FindOrAdd(TEXT("mob/") + Tex + (bTranslucent ? TEXT("|t") : TEXT(""))); // key = png below Textures, "|t" suffix = translucent (MCItemModels.h:12)
		MCModel_Emit(*Md->root, P, Tint, Overlay, Part++ * 0.0015, Dst); // the mesh may already hold another mob; same small lift per layer as Render
		while (Dst.L.Num() < Dst.P.Num()) Dst.L.Add(bFull ? FVector2D(240, 240) : EL); // full bright layers get light 240,240; EL carries the burning-entity block light 15 (EntityRenderer.java:58-60)
	}, Out);
	}
	return true;
}
