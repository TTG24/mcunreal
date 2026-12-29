#include "Entity/MCMobStateD.h"
#include "Entity/MCEntityKeys.generated.h"
#include "Entity/MCEntityStore.h"

bool FMCMobStateD::Handles(const FString& Type)
{
	return Type == TEXT("dolphin") || Type == TEXT("squid") || Type == TEXT("glow_squid") || Type == TEXT("cod") || Type == TEXT("salmon") || Type == TEXT("pufferfish") || Type == TEXT("tropical_fish") || Type == TEXT("nautilus") || Type == TEXT("zombie_nautilus") || Type == TEXT("bat") || Type == TEXT("allay") || Type == TEXT("villager") || Type == TEXT("wandering_trader") || Type == TEXT("iron_golem") || Type == TEXT("snow_golem") || Type == TEXT("copper_golem");
}

void FMCMobStateD::Tick(const FMCEntityRecord& R, const FString& Type, bool bOnGround, const FVector& Moved, float WalkSpeed)
{
	(void)bOnGround; (void)Moved; (void)WalkSpeed; // the movement counters belong to FMCLivingVisual::Tick; these sixteen types need none of it here
	++TickCount; // client Entity.tickCount, the time base of the AnimationStates (AnimationState.java:9-11)
	const auto MetaI = [&R](int32 K) { const FMCMetaValue* V = R.Metadata.Find(K); return V ? V->IntVal : 0; };
	if (Type == TEXT("dolphin")) bMoving = R.Delta.X * R.Delta.X + R.Delta.Z * R.Delta.Z > 1.0E-7; // DolphinRenderer.java:31 getDeltaMovement().horizontalDistanceSqr() > 1.0E-7; the rest of Dolphin.tick (:235-286) is moistness (keys 18/19) and bubbles, nothing on the render state
	else if (Type == TEXT("squid") || Type == TEXT("glow_squid")) // Squid.java aiStep :113-176; GlowSquid.aiStep (:83-91) only decrements darkTicks (key 18), which feeds getBlockLightLevel (GlowSquidRenderer.java:23-26), not the render state
	{
		if (!bSpeedInit) { TentacleSpeed = 1.0f / (R.RandStream.GetFraction() + 1.0f) * 0.2f; bSpeedInit = true; } // constructor :55 random.nextFloat(), once per entity
		for (uint8 E : R.Events) if (E == 19) TentacleMovement = 0.0f; // handleEntityEvent :215-221, broadcast by the server wrap (:129)
		TentacleAngleO = TentacleAngle; XBodyRotO = XBodyRot; ZBodyRotO = ZBodyRot; // :115-116 (oldTentacleMovement :117 is written but never read; oldTentacleAngle is what TentacleAngleO stands for)
		TentacleMovement += TentacleSpeed; // :119
		if ((double)TentacleMovement > UE_DOUBLE_PI * 2.0) TentacleMovement = (float)(UE_DOUBLE_PI * 2.0); // :120-122 the client clamp (float promoted to double for the test); the server wrap/rerandomize/broadcast (:124-129) is server-side
		const FMCEntityFluid SqFluid = MCEntity_Fluid(R); // the isInWater check for Squid.java:133, called once per Tick for squid/glow_squid
		if (SqFluid.bInWater) // :133-160 in-water branch
		{
			if (TentacleMovement < (float)UE_PI) // :134 tentacleMovement < (float)Math.PI
			{
				const float TS = TentacleMovement / (float)UE_PI; // :135 tentacleScale, float division
				TentacleAngle = (float)(mcm::Mth::sin((double)(TS * TS * (float)UE_PI)) * (float)UE_PI * 0.25f); // :136 Mth.sin takes double (MCModelRuntime.h:40); the float product promotes for the call, result casts back to float
				if (TS > 0.75f) RotateSpeed = 1.0f; // :137-142; setDeltaMovement(movementVector) at :138-140 is motion (the server AI goal vector), not render state
				else RotateSpeed *= 0.8f; // :143-144
			}
			else
			{
				TentacleAngle = 0.0f; // :147; setDeltaMovement(getDeltaMovement().scale(0.9)) at :148-150 is motion
				RotateSpeed *= 0.99f; // :152
			}
			const FVector Mv = R.Delta; // :155 getDeltaMovement; horizontalMovement = sqrt(x^2 + z^2) (:156)
			const float XDGr = -(float)FMath::Atan2(FMath::Sqrt(Mv.X * Mv.X + Mv.Z * Mv.Z), Mv.Y) * (180.0f / (float)UE_PI); // :160 -(float)Mth.atan2(horizontalMovement, y) in degrees, float multiply after the cast
			// :157-158 yBodyRot eases toward -(float)atan2(x, z) degrees at 0.1 then setYRot(yBodyRot): the common tracker already owns yBodyRot (MCEntityRender.cpp:92-97 BodyRotationControl) and the server runs the same :157 easing whose yRot is wire-synced
			ZBodyRot += (float)UE_PI * RotateSpeed * 1.5f; // :159 (float)PI * rotateSpeed * 1.5F
			XBodyRot += (XDGr - XBodyRot) * 0.1f; // :160
		}
		else // :161-175 out-of-water branch; the server gravity (:163-172) is server-side
		{
			TentacleAngle = mcm::Mth::abs(mcm::Mth::sin((double)TentacleMovement)) * (float)UE_DOUBLE_PI * 0.25f; // :162
			XBodyRot += (-90.0f - XBodyRot) * 0.02f; // :174; zBodyRot is only updated in the in-water branch (:159)
		}
	}
	else if (Type == TEXT("cod")) { /* CodRenderer.java has no extractRenderState and Cod.java has no client counters; the wobble is the common Render (MCEntityRender.cpp:328) */ }
	else if (Type == TEXT("salmon")) SalmonVariant = R.Metadata.Contains(MCKey::Salmon::DATA_TYPE) ? MetaI(MCKey::Salmon::DATA_TYPE) : 1; /* default MEDIUM */ // SalmonRenderer.java:29 -> getVariant (Salmon.java:108-110), wire ids clamped 0-2 at sync (:161-163)
	else if (Type == TEXT("pufferfish")) PuffState = MetaI(MCKey::Pufferfish::PUFF_STATE); // PufferfishRenderer.java:52 -> getPuffState (Pufferfish.java:57-59); the state changes are server-only (tick :98-117 isClientSide guard)
	else if (Type == TEXT("tropical_fish")) TropicalPacked = MetaI(MCKey::TropicalFish::DATA_ID_TYPE_VARIANT); // the packed int (TropicalFish.java:46, :81-83), default KOB/WHITE/WHITE = 0 (:45)
	else if (Type == TEXT("nautilus") || Type == TEXT("zombie_nautilus")) // both extend AbstractNautilus (ZombieNautilus.java:37, no tick override), so the dash cooldown is shared
	{
		// the client dashCooldown (AbstractNautilus.java:79, default 0): tick :305-306 decrements it (the dash-ready sound at :307-309 is audio,
		// as in the ridden port MCMountRide.cpp:128); onSyncedDataUpdated :365-371 sets it to DASH_COOLDOWN_TICKS 40 (:75) when the synced DASH
		// (key 20) changes after the first tick (firstTick, Entity.java:258/:577). The cache stands in for onSyncedDataUpdated like the villager
		// (:80); bSpeedInit/PuffState/SalmonVariant are repurposed here (the nautilus family never reaches the squid/fish branches, one instance per entity)
		const int32 NasDash = MetaI(MCKey::AbstractNautilus::DASH);
		if (!bSpeedInit) { bSpeedInit = true; PuffState = NasDash; } // :366 the first-tick sync is ignored
		else if (NasDash != PuffState) { PuffState = NasDash; if (SalmonVariant == 0) SalmonVariant = 40; } // :367 dashCooldown == 0 ? 40 : dashCooldown
		if (SalmonVariant > 0) --SalmonVariant; // :305-306
		if (Type == TEXT("zombie_nautilus")) ZombieVariant = MetaI(MCKey::ZombieNautilus::DATA_VARIANT_ID); // ZombieNautilusRenderer.java:81; ZombieNautilus.java:43-45, no client tick of its own
	}
	else if (Type == TEXT("bat")) // Bat.java tick :116-126 -> setupAnimationStates :236-244; the resting position snap (:118-123) is movement, the common Tick owns it
	{
		bResting = (MetaI(MCKey::Bat::DATA_ID_FLAGS) & 1) != 0; // isResting :102-104, wire DATA_ID_FLAGS (key 16, :34-35)
		if (bResting) { FlyAnim.bOn = false; if (!RestAnim.bOn) RestAnim = { TickCount, true }; } // :238-239 fly.stop + rest.startIfStopped(tickCount)
		else { RestAnim.bOn = false; if (!FlyAnim.bOn) FlyAnim = { TickCount, true }; } // :241-242 rest.stop + fly.startIfStopped(tickCount)
	}
	else if (Type == TEXT("allay")) // Allay.java tick :230-254, client branch
	{
		bHasItem = !R.Equip[0].IsEmpty(); // hasItemInHand :268-270, main hand; record slot 0
		HoldAnimO = HoldAnim; // :233
		HoldAnim = FMath::Clamp(HoldAnim + (bHasItem ? 1.0f : -1.0f), 0.0f, 5.0f); // :234-238 Math.clamp(holdingItemAnimationTicks \pm 1, 0, 5)
		const bool bDancing = MetaI(MCKey::Allay::DATA_DANCING) != 0; // isDancing, wire key 16; the common Extract already sets S.isDancing (MCEntityRender.cpp:261)
		if (bDancing)
		{
			++DanceAnim; // :241
			SpinAnimO = SpinAnim; // :242
			const bool bSpinning = FMath::Fmod(DanceAnim, 55.0f) < 15.0f; // isSpinning :398-401 dancingAnimationTicks % 55.0F < 15.0F, read after the increment
			SpinAnim = FMath::Clamp(SpinAnim + (bSpinning ? 1.0f : -1.0f), 0.0f, 15.0f); // :243-249 spinning++ or spinning--, then Math.clamp(_, 0, 15)
		}
		else { DanceAnim = 0.0f; SpinAnim = 0.0f; SpinAnimO = 0.0f; } // :250-254
	}
	else if (Type == TEXT("villager") || Type == TEXT("wandering_trader"))
	{
		const int32 Wire = MetaI(MCKey::AbstractVillager::DATA_UNHAPPY_COUNTER); // key 18 (AbstractVillager.java:57)
		if (Wire != UnhappyCounter) UnhappyCounter = Wire; // adopt the wire value; the server Villager.tick (:255-257) decrements and resyncs every tick, so the wire tracks it and between-tick changes coalesce into this 20 Hz poll
		else if (Type == TEXT("villager") && UnhappyCounter > 0) --UnhappyCounter; // Villager.tick :255-257 runs client-side too; WanderingTrader has no tick override, so its counter is wire-only
	}
	else if (Type == TEXT("iron_golem")) // IronGolem.java
	{
		for (uint8 E : R.Events) // handleEntityEvent :221-232
		{
			if (E == 4) AttackAnim = 10;        // :222-224
			else if (E == 11) OfferFlower = 400; // :225-226
			else if (E == 34) OfferFlower = 0;   // :227-228
		}
		if (AttackAnim > 0) --AttackAnim;   // aiStep :116-118, runs client-side
		if (OfferFlower > 0) --OfferFlower; // :120-122
		const float Fraction = R.Health() / 100.0f; // getCrackiness :216-218 getHealth()/getMaxHealth(), MAX_HEALTH 100.0 (:92)
		CrackinessLevel = Fraction < 0.25f ? 3 : Fraction < 0.5f ? 2 : Fraction < 0.75f ? 1 : 0; // Crackiness.GOLEM.byFraction (Crackiness.java:6, :18-26): HIGH 3, MEDIUM 2, LOW 1, NONE 0 (ordinals :36-41)
	}
	else if (Type == TEXT("snow_golem")) { /* SnowGolemRenderer.java:32-39 sets only the headBlock BlockDisplay (CARVED_PUMPKIN when hasPumpkin, wire key 16); SnowGolemRenderState has no RenderState fields */ }
	else if (Type == TEXT("copper_golem")) // CopperGolem.java; tick :203-212 client branch calls setupAnimationStates when !isNoAi, the record carries no noAi flag so it always runs
	{
		CopperState = MetaI(MCKey::CopperGolem::COPPER_GOLEM_STATE); // wire key 17 (:75-77), ids == ordinals IDLE 0 .. DROPPING_NO_ITEM 4 (CopperGolemState.java:10-14)
		Weathering = MetaI(MCKey::CopperGolem::DATA_WEATHER_STATE); // wire key 16, UNAFFECTED 0 .. OXIDIZED 3 (WeatheringCopper.java:84-88)
		switch (CopperState) // setupAnimationStates :324-374
		{
		case 0: // IDLE :326-341
			GetNoItem.bOn = false; GetItem.bOn = false; DropItem.bOn = false; DropNoItem.bOn = false; // :327-330 stop the four interaction states
			if (IdleStartTick == TickCount) Idle = { TickCount, true }; // :331-332 idleAnimationState.start(tickCount)
			else if (IdleStartTick == 0) IdleStartTick = TickCount + R.RandStream.RandRange(200, 239); // :333-334 random.nextInt(200, 240)
			if (TickCount == IdleStartTick + 10) IdleStartTick = 0; // :337-340 playHeadSpinSound is audio only
			break;
		case 1: // GETTING_ITEM :342-349
			Idle.bOn = false; IdleStartTick = 0; GetNoItem.bOn = false; DropItem.bOn = false; DropNoItem.bOn = false; // :343-347
			if (!GetItem.bOn) GetItem = { TickCount, true }; // :348 startIfStopped(tickCount)
			break;
		case 2: // GETTING_NO_ITEM :350-357
			Idle.bOn = false; IdleStartTick = 0; GetItem.bOn = false; DropNoItem.bOn = false; DropItem.bOn = false; // :351-355
			if (!GetNoItem.bOn) GetNoItem = { TickCount, true }; // :356
			break;
		case 3: // DROPPING_ITEM :358-365
			Idle.bOn = false; IdleStartTick = 0; GetItem.bOn = false; GetNoItem.bOn = false; DropNoItem.bOn = false; // :359-363
			if (!DropItem.bOn) DropItem = { TickCount, true }; // :364
			break;
		case 4: // DROPPING_NO_ITEM :366-373
			Idle.bOn = false; IdleStartTick = 0; GetItem.bOn = false; GetNoItem.bOn = false; DropItem.bOn = false; // :367-371
			if (!DropNoItem.bOn) DropNoItem = { TickCount, true }; // :372
			break;
		default: break; // an out-of-range wire value matches no Java case, so nothing changes
		}
	}
}

void FMCMobStateD::Extract(const FString& Type, float Partial, float AgeInTicks, mcm::RenderState& S) const
{
	(void)AgeInTicks; // the cod wobble (MCEntityRender.cpp:328) and the iron golem triangle wave (:329) already read it in the common Extract
	const auto L = [Partial](float O, float N) { return O + (N - O) * Partial; }; // Mth.lerp
	if (Type == TEXT("dolphin")) { S.isMoving = bMoving; } // DolphinRenderer.java:31; holding (:30) is an ItemStackRenderState field, not in RenderState -> Rec.Equip[0]
	else if (Type == TEXT("squid") || Type == TEXT("glow_squid")) // SquidRenderer.java:27-32; GlowSquidRenderer.java adds nothing
	{
		S.tentacleAngle = L(TentacleAngleO, TentacleAngle); // :29
		S.xBodyRot = L(XBodyRotO, XBodyRot); // :30
		S.zBodyRot = L(ZBodyRotO, ZBodyRot); // :31
	}
	else if (Type == TEXT("cod")) { /* no extractRenderState in CodRenderer.java; the wobble is common (MCEntityRender.cpp:328) */ }
	else if (Type == TEXT("salmon")) S.variant = SalmonVariant; // SalmonRenderer.java:29; Java default MEDIUM=1 (Salmon.java:159), wire clamped 0-2 at sync (:161-163)
	else if (Type == TEXT("pufferfish")) S.puffState = PuffState; // PufferfishRenderer.java:52
	else if (Type == TEXT("tropical_fish")) // TropicalFishRenderer.java:45-50
	{
		static const int32 Tint[16] = { -393218, -425955, -3715395, -12930086, -75715, -8337633, -816214, -12103854, -6447721, -15295332, -7785800, -12827478, -8170446, -10585066, -5231066, -14869215 }; // CommonColors.TEXTURE_TINT_COLORS (CommonColors.java:22-39), DyeColor id order (DyeColor.java:23-38); ARGB ints are negative when opaque, never test >= 0
		S.pattern = TropicalPacked & 0xFFFF; // :47 getPattern (TropicalFish.java:93-95) is the raw packedId fed to Pattern.byId, KOB default 0 (:45)
		S.baseColor = Tint[FMath::Clamp((TropicalPacked >> 16) & 0xFF, 0, 15)]; // :48 getBaseColor (:85-87) DyeColor.byId, byte wraps to a signed Java id
		S.patternColor = Tint[FMath::Clamp((TropicalPacked >> 24) & 0xFF, 0, 15)]; // :49 getPatternColor (:89-91)
	}
	else if (Type == TEXT("nautilus") || Type == TEXT("zombie_nautilus"))
	{
		// NautilusRenderer.java:50-54 sets only the ItemStack fields (saddle :52 / bodyArmorItem :53 -> Rec.Equip[7]/[6]); the client dashCooldown
		// (SalmonVariant, ticked above) is exposed as the jump cooldown through getJumpCooldown (AbstractNautilus.java:360-362), the camel
		// precedent MCMobStateC.cpp:110 (CamelRenderer.java:52 with :60-62)
		S.jumpCooldown = FMath::Max((float)SalmonVariant - Partial, 0.0f);
		if (Type == TEXT("zombie_nautilus")) S.variant = ZombieVariant; // ZombieNautilusRenderer.java:81 getVariant().value(), wire id passthrough; registry resolution belongs to BaseTexture/Layers
	}
	else if (Type == TEXT("bat")) // BatRenderer.java:24-29; these clocks override the common {0,true} approximation (MCEntityRender.cpp:157) since this Extract runs after FMCLivingVisual::Extract
	{
		S.isResting = bResting; // :26
		S.flyAnimationState = FlyAnim;        // :27
		S.restAnimationState = RestAnim;      // :28
	}
	else if (Type == TEXT("allay")) // AllayRenderer.java:28-35; armed (:30) and isDancing (:31) are covered by the common Extract (MCEntityRender.cpp:160-161, :261)
	{
		S.isSpinning = FMath::Fmod(DanceAnim, 55.0f) < 15.0f; // :32 -> isSpinning (Allay.java:398-401), DanceAnim is 0 while not dancing so 0%55 < 15 reads true, ported faithfully
		S.spinningProgress = L(SpinAnimO, SpinAnim) / 15.0f;  // :33 -> getSpinningProgress (:403-404)
		S.holdingAnimationProgress = L(HoldAnimO, HoldAnim) / 5.0f; // :34 -> getHoldingItemAnimationProgress (:394-395)
	}
	else if (Type == TEXT("villager")) { S.isUnhappy = UnhappyCounter > 0; } // VillagerRenderer.java:50; heldItem (:49) and villagerData (:51) are not RenderState fields; the profession layers read the wire directly (MCEntityRender.cpp:308-316)
	else if (Type == TEXT("wandering_trader")) { S.isUnhappy = UnhappyCounter > 0; } // WanderingTraderRenderer.java:32; heldItem (:31) -> Rec.Equip[0]; no villagerData, fixed texture (:13)
	else if (Type == TEXT("iron_golem")) // IronGolemRenderer.java:36-47
	{
		S.attackTicksRemaining = AttackAnim > 0 ? (float)AttackAnim - Partial : 0.0f; // :38 getAttackAnimationTick() > 0.0F ? tick - partialTicks : 0.0F, the getter returns an int (IronGolem.java:234-236)
		S.offerFlowerTick = OfferFlower; // :39 getOfferFlowerTick (:282-284)
		S.crackiness = CrackinessLevel;  // :46 getCrackiness (:216-218), Crackiness.Level ordinal
		// flowerBlock (:40-44) is a POPPY BlockDisplay, not a RenderState field
	}
	else if (Type == TEXT("snow_golem")) { /* SnowGolemRenderer.java:32-39 sets only the headBlock BlockDisplay (CARVED_PUMPKIN when hasPumpkin, wire key 16) */ }
	else if (Type == TEXT("copper_golem")) // CopperGolemRenderer.java:58-76; armed (:60) is covered by the common Extract (MCEntityRender.cpp:160-161)
	{
		S.weathering = Weathering;        // :61
		S.copperGolemState = CopperState; // :62
		S.idleAnimationState = Idle;                  // :63 copyFrom
		S.interactionGetItem = GetItem;               // :64
		S.interactionGetNoItem = GetNoItem;           // :65
		S.interactionDropItem = DropItem;             // :66
		S.interactionDropNoItem = DropNoItem;         // :67
		// blockOnAntenna (:68-75) is a BlockDisplay; the antenna item is the SADDLE slot (CopperGolem.java:87) -> Rec.Equip[7]
	}
}