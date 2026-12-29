#include "Entity/MCMobStateA.h"
#include "Entity/MCBabyDims.h"
#include "Render/MCWeather.h"
#include "Entity/MCEntityKeys.generated.h"
#include "Entity/MCEntityStore.h"
#include "Net/MCConnection.h" // UMCConnection for the cat sleeping-player scan (MCMobStateF.cpp:8 precedent)
#include "Sound/MCSoundLoops.h" // MCSound_Connection (MCMobStateF.cpp:10 precedent)
#include "World/MCEnvironment.h"

bool FMCMobStateA::Handles(const FString& Type)
{
	return Type == TEXT("chicken") || Type == TEXT("pig") || Type == TEXT("cow") || Type == TEXT("mooshroom") || Type == TEXT("sheep") || Type == TEXT("wolf") || Type == TEXT("cat") || Type == TEXT("ocelot") || Type == TEXT("fox") || Type == TEXT("rabbit");
}

void FMCMobStateA::Tick(const FMCEntityRecord& R, const FString& Type, bool bOnGround, const FVector& Moved, float WalkSpeed)
{
	(void)Moved; (void)WalkSpeed; // the movement counters belong to FMCLivingVisual::Tick; these ten types need none of it here
	++TickCount; // client Entity.tickCount, the time base of the AnimationStates (Rabbit.java:462-466)
	const auto MetaI = [&R](int32 K) { const FMCMetaValue* V = R.Metadata.Find(K); return V ? V->IntVal : 0; };
	if (Type == TEXT("chicken")) // Chicken.aiStep :117-133, same counters as MCEntityRender.cpp:120-123 with the Java names
	{
		FlapO = Flap; FlapSpeedO = FlapSpeed; // :119-120
		FlapSpeed = FMath::Clamp(FlapSpeed + (bOnGround ? -1.0f : 4.0f) * 0.3f, 0.0f, 1.0f); // :121-122
		if (!bOnGround && Flapping < 1.0f) Flapping = 1.0f; // :123-125
		Flapping *= 0.9f; // :127
		Flap += Flapping * 2.0f; // :133
		Variant = MetaI(MCKey::Chicken::DATA_VARIANT_ID); // ChickenRenderer.java:66
	}
	else if (Type == TEXT("pig")) Variant = MetaI(MCKey::Pig::DATA_VARIANT_ID); // PigRenderer.java:72; the saddle (:71) is Rec.Equip[7], read by the gear layer
	else if (Type == TEXT("cow")) Variant = MetaI(MCKey::Cow::DATA_VARIANT_ID); // CowRenderer.java:51
	else if (Type == TEXT("mooshroom")) Variant = MetaI(MCKey::MushroomCow::DATA_TYPE); // MushroomCowRenderer.java:55
	else if (Type == TEXT("sheep"))
	{
		for (uint8 E : R.Events) if (E == 10) EatTick = 40; // Sheep.java:118-125 handleEntityEvent
		EatTick = FMath::Max(0, EatTick - 1); // Sheep.java:100-106 aiStep client side
		const int32 W = MetaI(MCKey::Sheep::DATA_WOOL_ID); // SheepRenderer.java:34-35: bit 4 sheared, low 4 bits the wool color
		bSheared = (W & 16) != 0; WoolColor = W & 15;
	}
	else if (Type == TEXT("wolf"))
	{
		InterestedO = Interested; // Wolf.java:327-332 tick: interestedAngle eases toward isInterested at 0.4
		Interested += ((MetaI(MCKey::Wolf::DATA_INTERESTED_ID) != 0 ? 1.0f : 0.0f) - Interested) * 0.4f;
		const FVector WP = R.GetRenderPos(); const int32 WX = FMath::FloorToInt32(WP.X), WZ = FMath::FloorToInt32(WP.Z); // Wolf.java:334 isInWaterOrRain (Entity.java:1641-1648), once per tick for wolves only
		const bool bWolfRain = MCEntity_Fluid(R).bInWater || AMCWeatherActor::RainsAt(WX, FMath::FloorToInt32(WP.Y), WZ) || AMCWeatherActor::RainsAt(WX, FMath::FloorToInt32(WP.Y + MCEntity_Box(R).Y), WZ);
		for (uint8 E : R.Events) // Wolf.java:521-532 handleEntityEvent; the server only broadcasts 8 while wet (:311-316)
		{
			if (E == 8) { bShaking = true; Shake = 0.0f; ShakeO = 0.0f; } // :523-526
			else if (E == 56) { bShaking = false; Shake = 0.0f; ShakeO = 0.0f; } // :527-528 cancelShake (:370-374)
		}
		if (bWolfRain) bWet = true; // :334-335 setWet(true) runs client-side too; the server-only arm :336-339 broadcasts 56 and cancels the shake
		else if ((bWet || bShaking) && bShaking) // :340-353 tick; the shake sound (:341-344) and splash particles (:355-365) are handled particle-side (MCEntityParticlesB.cpp TickWolf)
		{
			if (Shake == 0.0f) { (void)R.RandStream.GetFraction(); (void)R.RandStream.GetFraction(); } // :342 the shake-sound pitch consumes nextFloat twice on the first shaking tick; the discards keep the client random stream aligned
			ShakeO = Shake; Shake += 0.05f; // :346-347
			if (ShakeO >= 2.0f) { bWet = false; bShaking = false; ShakeO = 0.0f; Shake = 0.0f; } // :348-353
		}
		const int32 F = MetaI(MCKey::TamableAnimal::DATA_FLAGS_ID); // WolfRenderer.java:37, :43: bit 1 sitting (TamableAnimal.java:142-144), bit 2 tame (:115-117)
		WolfFlags = F; bTame = (F & 4) != 0;
		const FMCMetaValue* Anger = R.Metadata.Find(MCKey::Wolf::DATA_ANGER_END_TIME); // NeutralMob.java:112-119 isAngry
		bAngry = Anger && Anger->LongVal > 0 && Anger->LongVal > FMCEnvironment::Get().GetGameTime();
		const FMCMetaValue* Hp = R.Metadata.Find(MCKey::LivingEntity::DATA_HEALTH_ID);
		Health = Hp && Hp->Floats.Num() ? Hp->Floats[0] : 0.0f; // Wolf.java:538-539 damage ratio for the tail angle
		const FMCMetaValue* Cv = R.Metadata.Find(MCKey::Wolf::DATA_COLLAR_COLOR);
		CollarColor = bTame ? (Cv ? Cv->IntVal : 14) : -1; // WolfRenderer.java:43: untame -> null (-1 here); default RED (Wolf.java:112, :229)
	}
	else if (Type == TEXT("cat"))
	{
		const int32 F = MetaI(MCKey::TamableAnimal::DATA_FLAGS_ID); // CatRenderer.java:35, :40
		bSit = (F & 1) != 0; bTame = (F & 4) != 0;
		const FMCMetaValue* Cv = R.Metadata.Find(MCKey::Cat::DATA_COLLAR_COLOR);
		CollarColor = bTame ? (Cv ? Cv->IntVal : 14) : -1; // CatRenderer.java:40: untame -> null; default RED (Cat.java:87, :213)
		bSprint = (MetaI(MCKey::Entity::DATA_SHARED_FLAGS_ID) & 8) != 0; // CatRenderer.java:34; Entity.java:2801-2806 isSprinting = shared flag 3
		const bool bLie = MetaI(MCKey::Cat::IS_LYING) != 0, bRelax = MetaI(MCKey::Cat::RELAX_STATE_ONE) != 0; // Cat.java:185-194
		LieO = Lie; LieTailO = LieTail; // Cat.java:340-350 updateLieDownAmount, called from handleLieDown (:311, :321)
		if (bLie) { Lie = FMath::Min(1.0f, Lie + 0.15f); LieTail = FMath::Min(1.0f, LieTail + 0.08f); }
		else { Lie = FMath::Max(0.0f, Lie - 0.22f); LieTail = FMath::Max(0.0f, LieTail - 0.13f); }
		RelaxO = Relax; // Cat.java:352-359 updateRelaxStateOneAmount (:322)
		Relax = bRelax ? FMath::Min(1.0f, Relax + 0.1f) : FMath::Max(0.0f, Relax - 0.13f);
		bLyingOnSleeper = false; // Cat.java:323 handleLieDown resets the flag every tick
		if (bLie) // :324 isLying()
		{
			const UMCConnection* Conn = MCSound_Connection();
			const FVector RP = R.GetRenderPos();
			const FVector CP(FMath::FloorToDouble(RP.X), FMath::FloorToDouble(RP.Y), FMath::FloorToDouble(RP.Z)); // :325 blockPosition() = floor of the client position; :327 AABB(catPos).inflate(2,2,2) = [CP-2, CP+3] per axis (the block AABB spans [CP, CP+1])
			auto Sleeper = [&](const FMCEntityRecord& P) // :327-331 a Player whose AABB (0.6 wide x 1.8 tall at its pos, Player.java dimensions) intersects that box and isSleeping()
			{
				const FMCMetaValue* Sp = P.Metadata.Find(MCKey::LivingEntity::SLEEPING_POS_ID); // synced sleeping position, present while in bed (MCHud.cpp:603 precedent: IntVal != 0)
				return Sp && Sp->IntVal != 0 && P.Pos.X + 0.3 >= CP.X - 2.0 && P.Pos.X - 0.3 <= CP.X + 3.0 && P.Pos.Y + 1.8 >= CP.Y - 2.0 && P.Pos.Y <= CP.Y + 3.0 && P.Pos.Z + 0.3 >= CP.Z - 2.0 && P.Pos.Z - 0.3 <= CP.Z + 3.0;
			};
			if (Conn)
			{
				for (const TPair<int32, FMCEntityRecord>& PR : Conn->EntityStore.Entities) if (PR.Value.TypeName.EndsWith(TEXT("player")) && Sleeper(PR.Value)) { bLyingOnSleeper = true; break; } // :327 getEntitiesOfClass(Player.class, box), :330 break on the first sleeping player
				if (!bLyingOnSleeper && Sleeper(Conn->Self)) bLyingOnSleeper = true; // the own player is a Player in the level too but lives in Conn->Self, not the store (MCEntityActor.cpp:831 precedent)
			}
		}
	}
	else if (Type == TEXT("ocelot")) bSprint = (MetaI(MCKey::Entity::DATA_SHARED_FLAGS_ID) & 8) != 0; // OcelotRenderer.java:30; :29 isCrouching is the pose flag the common Extract already sets
	else if (Type == TEXT("fox"))
	{
		FoxFlags = MetaI(MCKey::Fox::DATA_FLAGS_ID); // Fox.java:457-499: bit 1 sitting, 4 crouching, 8 interested, 16 pouncing, 32 sleeping, 64 faceplanted
		InterestedO = Interested; // Fox.java:568-573 tick, same ease as the wolf
		Interested += (((FoxFlags & 8) != 0 ? 1.0f : 0.0f) - Interested) * 0.4f; // Fox.java:621-623 isInterested = flag 8
		CrouchO = Crouch; // Fox.java:575-583 tick: crouchAmount grows 0.2 per tick capped at 5, resets when not crouching
		if ((FoxFlags & 4) != 0) { Crouch += 0.2f; if (Crouch > 5.0f) Crouch = 5.0f; }
		else Crouch = 0.0f;
		Variant = MetaI(MCKey::Fox::DATA_TYPE_ID); // FoxRenderer.java:78
	}
	else if (Type == TEXT("rabbit"))
	{
		for (uint8 E : R.Events) if (E == 1) { JumpDuration = 15; JumpTicks = 0; } // Rabbit.java:444-453 handleEntityEvent (event 1 broadcast by jumpFromGround :170-172)
		if (!bIdleInit) { bIdleInit = true; IdleTimeout = R.RandStream.RandRange(0, 39) + 180; } // Rabbit.java:97 field init random.nextInt(40) + 180
		const bool bLeashed = R.LeashHolder != 0; // Rabbit.java:473-475 shouldPlayIdleAnimation; isNoAi is not on the record and assumed false
		if (IdleTimeout <= 0 && !bLeashed) { IdleTimeout = R.RandStream.RandRange(0, 39) + 180; IdleTilt = { TickCount, true }; } // Rabbit.java:461-463 setupAnimationStates: start(tickCount)
		else if (JumpTicks > 0) { if (!Hop.bOn) Hop = { TickCount, true }; IdleTilt.bOn = false; } // :464-466 startIfStopped + stop
		else { --IdleTimeout; Hop.bOn = false; } // :467-469 stop
		if (JumpTicks != JumpDuration) ++JumpTicks; else if (JumpDuration != 0) { JumpTicks = 0; JumpDuration = 0; } // Rabbit.java:279-289 aiStep
		Variant = MetaI(MCKey::Rabbit::DATA_TYPE_ID); // RabbitRenderer.java:75
	}
}

void FMCMobStateA::Extract(const FString& Type, float Partial, float AgeInTicks, mcm::RenderState& S) const
{
	(void)AgeInTicks; // the renderers copy the AnimationStates verbatim (RabbitRenderer.java:76-77); the models apply them with their own age
	auto L = [Partial](float O, float N) { return O + (N - O) * Partial; }; // Mth.lerp
	if (Type == TEXT("chicken")) { S.flap = L(FlapO, Flap); S.flapSpeed = L(FlapSpeedO, FlapSpeed); S.variant = Variant; } // ChickenRenderer.java:62-67
	else if (Type == TEXT("pig")) S.variant = Variant; // PigRenderer.java:72
	else if (Type == TEXT("cow")) S.variant = Variant; // CowRenderer.java:51
	else if (Type == TEXT("mooshroom")) S.variant = Variant; // MushroomCowRenderer.java:55
	else if (Type == TEXT("sheep")) // SheepRenderer.java:30-37
	{
		S.headEatPositionScale = EatTick <= 0 ? 0.0f : EatTick >= 4 && EatTick <= 36 ? 1.0f : EatTick < 4 ? (EatTick - Partial) / 4.0f : -(EatTick - 40 - Partial) / 4.0f; // Sheep.java:127-135 getHeadEatPositionScale
		S.headEatAngleScale = EatTick > 4 && EatTick <= 36 ? (float)(UE_PI / 5.0) + 0.21991149f * mcm::Mth::sin(((EatTick - 4 - Partial) / 32.0f) * 28.7f) : EatTick > 0 ? (float)(UE_PI / 5.0) : S.xRot * (float)(UE_PI / 180.0); // Sheep.java:137-144 getHeadEatAngleScale; S.xRot is the common Extract's lerped xRot in degrees (:136)
		S.isSheared = bSheared; S.woolColor = WoolColor; // SheepRenderer.java:34-35
	}
	else if (Type == TEXT("wolf")) // WolfRenderer.java:34-45
	{
		S.isAngry = bAngry; S.isSitting = (WolfFlags & 1) != 0; // :36-37
		S.tailAngle = bAngry ? 1.5393804f : bTame ? (0.55f - (40.0f - Health) / 40.0f * 0.4f) * (float)UE_PI : (float)(UE_PI / 5.0); // Wolf.java:534-544 getTailAngle; a tamed wolf's max health is 40 (Wolf.java:432-439)
		S.headRollAngle = L(InterestedO, Interested) * 0.15f * (float)UE_PI; // Wolf.java:393-395 getHeadRollAngle
		S.shakeAnim = L(ShakeO, Shake); // Wolf.java:389-391 getShakeAnim
		S.wetShade = bWet ? FMath::Min(0.75f + L(ShakeO, Shake) / 2.0f * 0.25f, 1.0f) : 1.0f; // Wolf.java:385-387 getWetShade
		S.collarColor = CollarColor; // WolfRenderer.java:43
	}
	else if (Type == TEXT("cat")) // CatRenderer.java:30-41; :33 isCrouching is the pose flag the common Extract already sets (:138)
	{
		S.isSprinting = bSprint; S.isSitting = bSit; // :34-35
		S.lieDownAmount = L(LieO, Lie); S.lieDownAmountTail = L(LieTailO, LieTail); S.relaxStateOneAmount = L(RelaxO, Relax); // Cat.java:361-371 getters
		S.isLyingOnTopOfSleepingPlayer = bLyingOnSleeper; // Cat.java:336-338 getter; the sleeping-player scan runs in Tick (Cat.java:323-333), the extra translate at MCBodyPose.cpp:109
		S.collarColor = CollarColor; // CatRenderer.java:40
	}
	else if (Type == TEXT("ocelot")) S.isSprinting = bSprint; // OcelotRenderer.java:27-31: only :29-30, isSitting is never set (FelineRenderState default false)
	else if (Type == TEXT("fox")) // FoxRenderer.java:68-79; :70 heldItem is an item-display resolver update, nothing on the state
	{
		S.headRollAngle = L(InterestedO, Interested) * 0.11f * (float)UE_PI; // Fox.java:625-627 getHeadRollAngle
		S.isCrouching = (FoxFlags & 4) != 0; S.crouchAmount = L(CrouchO, Crouch); // FoxRenderer.java:72-73; Fox.java:613-615, :629-631
		S.isSleeping = (FoxFlags & 32) != 0; S.isSitting = (FoxFlags & 1) != 0; S.isFaceplanted = (FoxFlags & 64) != 0; S.isPouncing = (FoxFlags & 16) != 0; // Fox.java:457-499, :596-598
		S.variant = Variant; // FoxRenderer.java:78
	}
	else if (Type == TEXT("rabbit")) // RabbitRenderer.java:71-78
	{
		S.jumpCompletion = JumpDuration == 0 ? 0.0f : (float)(JumpTicks + Partial) / (float)JumpDuration; // Rabbit.java:175-177 getJumpCompletion
		S.variant = Variant; // :75
		S.hopAnimationState = Hop; S.idleHeadTiltAnimationState = IdleTilt; // :76-77 copyFrom
	}
	// Renderer fields with no mcm::RenderState counterpart: pig saddle ItemStack (PigRenderer.java:71, Rec.Equip[7], read by the gear layer);
	// mooshroom mushroomModel block display (MushroomCowRenderer.java:56); sheep isJebSheep (SheepRenderer.java:36) and rabbit isToast
	// (RabbitRenderer.java:74) read the custom name at draw time (MCEntityRender.cpp:455 jeb_ wool tint, :372-378 Toast texture); wolf texture
	// (WolfRenderer.java:41) and bodyArmorItem (:44, Rec.Equip, MCAnimalGear.cpp:96-101); cat texture (CatRenderer.java:32, CatVariant asset path).
}