#include "Entity/MCMobStateC.h"
#include "Entity/MCEntityKeys.generated.h"
#include "Entity/MCEntityStore.h"
#include "World/MCEnvironment.h"

bool FMCMobStateC::Handles(const FString& Type)
{
	return Type == TEXT("sniffer") || Type == TEXT("camel") || Type == TEXT("camel_husk") || Type == TEXT("horse") || Type == TEXT("donkey") || Type == TEXT("mule") || Type == TEXT("skeleton_horse") || Type == TEXT("zombie_horse") || Type == TEXT("llama") || Type == TEXT("trader_llama") || Type == TEXT("strider") || Type == TEXT("happy_ghast");
}

void FMCMobStateC::Tick(const FMCEntityRecord& R, const FString& Type, bool bOnGround, const FVector& Moved, float WalkSpeed)
{
	(void)Moved; (void)WalkSpeed; // the movement counters belong to FMCLivingVisual::Tick; these twelve types need none of it here
	++TickCount; // client Entity.tickCount, the time base of the AnimationStates (AnimationState.java:9-11)
	const auto MetaI = [&R](int32 K) { const FMCMetaValue* V = R.Metadata.Find(K); return V ? V->IntVal : 0; };
	const auto MetaL = [&R](int32 K) { const FMCMetaValue* V = R.Metadata.Find(K); return V ? V->LongVal : 0; };
	bRidden = R.Passengers.Num() > 0; // entity.isVehicle() (AbstractHorseRenderer.java:18, CamelRenderer.java:51, StriderRenderer.java:56, HappyGhastRenderer.java:52)
	if (Type == TEXT("horse") || Type == TEXT("donkey") || Type == TEXT("mule") || Type == TEXT("skeleton_horse") || Type == TEXT("zombie_horse") || Type == TEXT("llama") || Type == TEXT("trader_llama"))
	{
		if (R.RandStream.RandRange(0, 199) == 0) TailCounter = 1; // AbstractHorse.aiStep :516-518 random.nextInt(200) -> moveTail :497-499; aiStep runs client-side too
		if (TailCounter > 0) { ++TailCounter; if (TailCounter > 8) TailCounter = 0; } // AbstractHorse.tick :568-570, after super.tick() ran aiStep
		Flags = MetaI(MCKey::AbstractHorse::DATA_ID_FLAGS); // wire flags byte :98-102. mouthCounter (:110) and standCounter (:111) are only set server-side (openMouth :643-648 isClientSide guard; setStanding :654-658 via standIfPossible :669-673), so the tick :559-566 counter blocks are no-ops client-side and bits 16/32/64 come straight off the wire
		const bool bEating = (Flags & 16) != 0, bStanding = (Flags & 32) != 0, bMouthOpen = (Flags & 64) != 0; // isEating / isStanding / getFlag(64)
		EatAnimO = EatAnim; // :572
		if (bEating) { EatAnim = EatAnim + ((1.0f - EatAnim) * 0.4f + 0.05f); if (EatAnim > 1.0f) EatAnim = 1.0f; } // :573-577
		else { EatAnim = EatAnim + ((0.0f - EatAnim) * 0.4f - 0.05f); if (EatAnim < 0.0f) EatAnim = 0.0f; } // :578-582
		StandAnimO = StandAnim; // :585
		if (bStanding) { EatAnim = 0.0f; EatAnimO = EatAnim; StandAnim = StandAnim + ((1.0f - StandAnim) * 0.4f + 0.05f); if (StandAnim > 1.0f) StandAnim = 1.0f; } // :586-592
		else { StandAnim = StandAnim + ((0.8f * StandAnim * StandAnim * StandAnim - StandAnim) * 0.6f - 0.05f); if (StandAnim < 0.0f) StandAnim = 0.0f; } // :593-598; allowStandSliding (:594) only feeds getRiddenInput (:731)
		MouthAnimO = MouthAnim; // :601
		if (bMouthOpen) { MouthAnim = MouthAnim + ((1.0f - MouthAnim) * 0.7f + 0.05f); if (MouthAnim > 1.0f) MouthAnim = 1.0f; } // :602-606
		else { MouthAnim = MouthAnim + ((0.0f - MouthAnim) * 0.7f - 0.05f); if (MouthAnim < 0.0f) MouthAnim = 0.0f; } // :607-611
		if (Type == TEXT("horse")) HorseVariantRaw = MetaI(MCKey::Horse::DATA_ID_TYPE_VARIANT); // HorseRenderer.java:91-92; Horse.java:89-91 variant = low byte, :118-120 markings = next byte
		else if (Type == TEXT("llama") || Type == TEXT("trader_llama"))
		{
			LlamaVariant = MetaI(MCKey::Llama::DATA_VARIANT_ID); // LlamaRenderer.java:56 -> Llama.java:142-144
			bHasChest = MetaI(MCKey::AgeableMob::DATA_BABY_ID) == 0 && MetaI(MCKey::AbstractChestedHorse::DATA_ID_CHEST) != 0; // LlamaRenderer.java:57 !isBaby && hasChest; AbstractChestedHorse.java:60-62
		}
		else if (Type == TEXT("donkey") || Type == TEXT("mule")) bHasChest = MetaI(MCKey::AbstractChestedHorse::DATA_ID_CHEST) != 0; // DonkeyRenderer.java:43-46, shared by donkey and mule
	}
	else if (Type == TEXT("camel") || Type == TEXT("camel_husk"))
	{
		const bool bDashNow = MetaI(MCKey::Camel::DASH) != 0; // isDashing = wire DASH (Camel.java:75, :314-316)
		if (bDashSeen && bDashNow != bDashLast) DashCooldown = DashCooldown == 0 ? 55 : DashCooldown; // onSyncedDataUpdated :622-628 (55 = DASH_COOLDOWN_TICKS :61); firstTick is modeled by bDashSeen, wire changes between ticks coalesce into this 20 Hz poll
		bDashSeen = true; bDashLast = bDashNow; bDashing = bDashNow;
		if (bDashing && DashCooldown < 50 && (bOnGround || bRidden)) bDashing = false; // tick :182-184 local setDashing(false); isInLiquid is not on the record
		if (DashCooldown > 0) --DashCooldown; // :186-191, the cooldown == 0 sound is audio only
		if (IdleTimeout <= 0) { IdleTimeout = R.RandStream.RandRange(0, 39) + 80; Idle = { TickCount, true }; } // setupAnimationStates :207-209 random.nextInt(40) + 80, idleAnimationState.start(tickCount)
		else --IdleTimeout; // :210-211
		const int64 LastPose = MetaL(MCKey::Camel::LAST_POSE_CHANGE_TICK); // :76, default 0 (:127); negative while sitting (sitDown :576)
		const int64 PoseTime = FMCEnvironment::Get().GetGameTime() - FMath::Abs(LastPose); // getPoseTime :612-614
		const bool bSitting = LastPose < 0; // isCamelSitting :554-556
		const bool bVisuallySitting = (PoseTime < 0) != bSitting; // isCamelVisuallySitting :558-560
		if (bVisuallySitting)
		{
			SitUp.bOn = false; Dash.bOn = false; // :214-216
			if (bSitting && PoseTime < 40 && PoseTime >= 0) { if (!Sit.bOn) Sit = { TickCount, true }; SitPose.bOn = false; } // isVisuallySittingDown :567-569; :217-219 startIfStopped + stop
			else { Sit.bOn = false; if (!SitPose.bOn) SitPose = { TickCount, true }; } // :220-223
		}
		else
		{
			Sit.bOn = false; SitPose.bOn = false; // :224-226
			if (bDashing) { if (!Dash.bOn) Dash = { TickCount, true }; } else Dash.bOn = false; // dashAnimationState.animateWhen(isDashing) :227 (AnimationState.java:19-25)
			const bool bSitUpAnim = PoseTime < (bSitting ? 40 : 52) && PoseTime >= 0; // isInPoseTransition :562-565 && getPoseTime() >= 0L, fed to sitUpAnimationState.animateWhen :228
			if (bSitUpAnim) { if (!SitUp.bOn) SitUp = { TickCount, true }; } else SitUp.bOn = false;
		}
	}
	else if (Type == TEXT("sniffer"))
	{
		const int32 State = MetaI(MCKey::Sniffer::DATA_STATE); // wire state key 18, enum :463-470 IDLING 0 FEELING_HAPPY 1 SCENTING 2 SNIFFING 3 SEARCHING 4 DIGGING 5 RISING 6
		if (State != SniffState) // onSyncedDataUpdated :172-199 fires on wire changes; the spawn sync and between-tick changes coalesce into this 20 Hz poll
		{
			SniffState = State;
			Digging.bOn = false; Sniffing.bOn = false; Rising.bOn = false; FeelingHappy.bOn = false; Scenting.bOn = false; // resetAnimations :201-207
			if (State == 1) { if (!FeelingHappy.bOn) FeelingHappy = { TickCount, true }; } // FEELING_HAPPY :177-179 startIfStopped (after the reset it always starts)
			else if (State == 2) { if (!Scenting.bOn) Scenting = { TickCount, true }; } // SCENTING :180-182
			else if (State == 3) { if (!Sniffing.bOn) Sniffing = { TickCount, true }; } // SNIFFING :183-184, falls through to SEARCHING/default :185-187 which starts nothing
			else if (State == 5) { if (!Digging.bOn) Digging = { TickCount, true }; } // DIGGING :188-190
			else if (State == 6) { if (!Rising.bOn) Rising = { TickCount, true }; } // RISING :191-193
		}
		// tick :362-372 is sounds and particles only (playSearchingSound, emitDiggingParticles, dropSeed) - nothing on the render state
	}
	else if (Type == TEXT("strider")) bSuffocating = MetaI(MCKey::Strider::DATA_SUFFOCATING) != 0; // StriderRenderer.java:55 -> Strider.java:188-190. The client tick recomputes it from block states (:319-327), which the record does not carry, so the server-synced flag stands in; DATA_BOOST_TIME (key 18) only drives steering (:120-126)
	else if (Type == TEXT("happy_ghast")) bLeashHolder = MetaI(MCKey::HappyGhast::IS_LEASH_HOLDER) != 0; // HappyGhastRenderer.java:53 -> HappyGhast.java:475-477. tick (:410-430) leashHolderTime/serverStillTimeout and aiStep (:433-440) healing are server-only; STAYS_STILL (key 19) only feeds movement control (:81, :537-539)
}

void FMCMobStateC::Extract(const FString& Type, float Partial, float AgeInTicks, mcm::RenderState& S) const
{
	(void)AgeInTicks; // the renderers copy the AnimationStates verbatim (CamelRenderer.java:53-57, SnifferRenderer.java:29-33); the models apply them with their own age
	auto L = [Partial](float O, float N) { return O + (N - O) * Partial; }; // Mth.lerp, as in the getEatAnim/getStandAnim/getMouthAnim getters (AbstractHorse.java:843-853)
	if (Type == TEXT("horse") || Type == TEXT("donkey") || Type == TEXT("mule") || Type == TEXT("skeleton_horse") || Type == TEXT("zombie_horse")) // AbstractHorseRenderer.java:14-23 (UndeadHorseRenderer.java:15 adds no fields of its own)
	{
		S.isRidden = bRidden; // :18
		S.eatAnimation = L(EatAnimO, EatAnim); // :19
		S.standAnimation = L(StandAnimO, StandAnim); // :20
		S.feedingAnimation = L(MouthAnimO, MouthAnim); // :21
		S.animateTail = TailCounter > 0; // :22
		if (Type == TEXT("horse")) { S.variant = HorseVariantRaw & 0xFF; S.markings = (HorseVariantRaw & 0xFF00) >> 8; } // HorseRenderer.java:91-92; Horse.java:89-91, :118-120 (Variant/Markings ordinals == the wire ids)
		else if (Type == TEXT("donkey") || Type == TEXT("mule")) S.hasChest = bHasChest; // DonkeyRenderer.java:43-46; DonkeyRenderState adds only hasChest
	}
	else if (Type == TEXT("llama") || Type == TEXT("trader_llama")) // LlamaRenderer.java:54-60; AgeableMobRenderer.java has no extractRenderState, so no horse-family eat/stand/mouth/tail fields here
	{
		S.variant = LlamaVariant; // :56; Llama.Variant ids == ordinals 0-3 (Llama.java:493-497), default CREAMY 0
		S.hasChest = bHasChest; // :57, adult-gated in Tick
		S.isTraderLlama = Type == TEXT("trader_llama"); // :59; Llama.java:83-85 false, TraderLlama.java:36-38 true
	}
	else if (Type == TEXT("camel") || Type == TEXT("camel_husk")) // CamelRenderer.java:44-58 extractAdditionalState; CamelHuskRenderer.java:27-30 calls the same into the same state
	{
		S.isRidden = bRidden; // :51
		S.jumpCooldown = FMath::Max((float)DashCooldown - Partial, 0.0f); // :52 with :60-62 max(getJumpCooldown() - partialTicks, 0); Camel.java:342-344
		S.sitAnimationState = Sit; S.sitPoseAnimationState = SitPose; S.sitUpAnimationState = SitUp; S.idleAnimationState = Idle; S.dashAnimationState = Dash; // :53-57 copyFrom
	}
	else if (Type == TEXT("sniffer")) // SnifferRenderer.java:26-34
	{
		S.isSearching = SniffState == 4; // :28 -> Sniffer.java:127-129 state == SEARCHING
		S.diggingAnimationState = Digging; S.sniffingAnimationState = Sniffing; S.risingAnimationState = Rising; S.feelingHappyAnimationState = FeelingHappy; S.scentingAnimationState = Scenting; // :29-33 copyFrom
	}
	else if (Type == TEXT("strider")) // StriderRenderer.java:52-57
	{
		S.isSuffocating = bSuffocating; // :55
		S.isRidden = bRidden; // :56
	}
	else if (Type == TEXT("happy_ghast")) // HappyGhastRenderer.java:49-54; AgeableMobRenderer.java has no extractRenderState
	{
		S.isRidden = bRidden; // :52
		S.isLeashHolder = bLeashHolder; // :53
	}
	// Renderer fields with no mcm::RenderState counterpart, all ItemStacks drawn by the gear layer from Rec.Equip:
	// EquineRenderState.saddle (AbstractHorseRenderer.java:16 -> Rec.Equip[7]) and bodyArmorItem (:17, HorseRenderer.java:93 -> Rec.Equip[6]);
	// LlamaRenderState.bodyItem (LlamaRenderer.java:58 -> Rec.Equip[6]); CamelRenderState.saddle (CamelRenderer.java:50 -> Rec.Equip[7]);
	// StriderRenderState.saddle (StriderRenderer.java:54 -> Rec.Equip[7]); HappyGhastRenderState.bodyItem (HappyGhastRenderer.java:51 -> Rec.Equip[6]).
}