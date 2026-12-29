// Port of the client-side entity event bytes; see MCEntityEvents.h for the source map.
#include "Entity/MCEntityEvents.h"
#include "Entity/MCEntityKeys.generated.h" // MCKey::Creaking::HOME_POS: the event 66 heart-bound check; MCKey::FishingHook::DATA_HOOKED_ENTITY: event 31
#include "Entity/MCEntityStore.h"    // FMCEntityRecord: event 46 reads the landing Pos (MCEntityEvents.cpp:461)
#include "Gui/MCHud.h"               // GMCHud.bReducedDebug: events 22/23 set the same flag the join packet sets (MCConnection.cpp:5074)
#include "Net/MCConnection.h"        // UMCConnection::EntityStore
#include "Player/MCHand.h"           // GMCHand.UseItemId / FMCItemUse::Kinetic: the event 2 kinetic hit sound
#include "Player/MCPhysics.h"        // GMCPlayer: events 31/69 deltaMovement pushes, event 69 bounding box
#include "Sound/MCSoundLoops.h"      // MCSound_Connection()
#include "Sound/MCSoundManager.h"    // MCSoundManager::Play / SourceOf: the event 2 playLocalSound (KineticWeapon.java:91-93)
#include "World/MCEnvironment.h"     // FMCEnvironment::Get().GetGameTime(): the event 2 kinetic throttle clock (LivingEntity.java:2183)
#include "World/MCItemModels.h"      // MCItemModels::NameOf: wooden_spear picks SPEAR_WOOD_HIT (Item.java:541)

namespace
{
	void AddSound(TArray<FMCEntityAction>& Out, const TCHAR* Name, float Vol, float Pitch, const FVector& Pos)
	{
		FMCEntityAction A; A.Kind = FMCEntityAction::EKind::Sound; A.Name = Name; A.Volume = Vol; A.Pitch = Pitch; A.Pos = Pos;
		Out.Add(MoveTemp(A));
	}

	void AddParticle(TArray<FMCEntityAction>& Out, const TCHAR* Name, const FVector& Pos, const FVector& Vel)
	{
		FMCEntityAction A; A.Kind = FMCEntityAction::EKind::Particle; A.Name = Name; A.Pos = Pos; A.Vel = Vel;
		Out.Add(MoveTemp(A));
	}

	void AddState(TArray<FMCEntityAction>& Out, const TCHAR* Name, int32 Value)
	{
		FMCEntityAction A; A.Kind = FMCEntityAction::EKind::State; A.Name = Name; A.Value = Value;
		Out.Add(MoveTemp(A));
	}

	// Entity.getRandomX(spread)/getZ(spread), Entity.java:3909-3911,3949-3951: pos + (2*nextDouble-1)*bbWidth*spread.
	double RandX(const FVector& Pos, float Width, double Spread, TFunctionRef<double()> R) { return Pos.X + (2.0 * R() - 1.0) * (double)Width * Spread; }
	double RandZ(const FVector& Pos, float Width, double Spread, TFunctionRef<double()> R) { return Pos.Z + (2.0 * R() - 1.0) * (double)Width * Spread; }
	// Entity.getRandomY(), Entity.java:3929-3931: y + nextDouble*bbHeight (getRandomY(spread) same with *spread).
	double RandY(const FVector& Pos, float Height, TFunctionRef<double()> R) { return Pos.Y + R() * (double)Height; }

	// (random.nextFloat() - random.nextFloat()) * 0.2F + 1.0F, LivingEntity.java:2093 (death), Entity.java:1519 playSound vol/pitch 1.0.
	float VaryPitch(TFunctionRef<double()> R) { float A = (float)R(); float B = (float)R(); return (A - B) * 0.2F + 1.0F; }
	// getVoicePitch non-baby branch, LivingEntity.java:2332-2334 (creaking/hoglin/zoglin are never babies).
	float VoicePitch(TFunctionRef<double()> R) { return VaryPitch(R); }

	// The record an entity event refers to: MCParticleHooks.cpp:164-165 passes GMCPlayer.Pos for the own player (bOwn) and the
	// record's GetRenderPos otherwise, so the event 66 pattern matches TypeName + render pos; the own player lives in
	// UMCConnection::Self (MCConnection.h:248), not in EntityStore. bSelf reports the own-player case.
	FMCEntityRecord* MCEventRecord(UMCConnection& EC, const FString& Type, const FVector& Pos, bool& bSelf)
	{
		bSelf = Type == TEXT("player") && GMCPlayer.Pos.Equals(Pos);
		if (bSelf) return &EC.Self;
		const FString FullType = FString(TEXT("minecraft:")) + Type; // the record TypeName carries the namespace
		for (auto& KV : EC.EntityStore.Entities) if (KV.Value.TypeName == FullType && KV.Value.GetRenderPos().Equals(Pos)) return &KV.Value;
		return nullptr;
	}

	// LivingEntity.java:269 lastKineticHitFeedbackTime (client-local, not synced, default -2147483648L): the event 2 throttle lives
	// here keyed by entity id because FMCEntityRecord has no field for it (MCEntityStore.h is not on this card).
	TMap<int32, int64> GMCKineticHitLast;

	// LivingEntity.spawnItemParticles(item, 5), LivingEntity.java:3530-3545: p = (p.x, y1, 0.6) rotated by the look angle
	// (unavailable, no yaw/pitch param) then added to (getX(), getEyeY(), getZ()), so spawn at eye height.
	// Per particle source order: d.x, d.y, y1, p.x, p.z nextFloat calls.
	void ItemBreakParticles(TArray<FMCEntityAction>& Out, const FVector& Pos, float EyeHeight, TFunctionRef<double()> R)
	{
		for (int32 i = 0; i < 5; i++)
		{
			float DX = ((float)R() - 0.5F) * 0.1F;
			float DY = (float)R() * 0.1F + 0.1F;
			float Y1 = -(float)R() * 0.6F - 0.3F;
			float PX = ((float)R() - 0.5F) * 0.3F;
			float PZ = (float)R() * 0.6F;
			AddParticle(Out, TEXT("minecraft:item"), FVector(Pos.X + PX, Pos.Y + EyeHeight + Y1, Pos.Z + PZ), FVector(DX, DY + 0.05F, 0.0));
		}
	}

	// LivingEntity.makePoofParticles, LivingEntity.java:2160-2168 (Mob 20 via spawnAnim Mob.java:340-346, LivingEntity 60).
	// Per particle: 3 nextGaussian then getRandomX(1.0)/getRandomY()/getRandomZ(1.0) nextDouble calls.
	void PoofParticles(TArray<FMCEntityAction>& Out, const FVector& Pos, float Width, float Height,
		TFunctionRef<double()> NextDouble, TFunctionRef<double()> NextGaussian)
	{
		for (int32 i = 0; i < 20; i++)
		{
			double XA = NextGaussian() * 0.02;
			double YA = NextGaussian() * 0.02;
			double ZA = NextGaussian() * 0.02;
			double PX = RandX(Pos, Width, 1.0, NextDouble) - XA * 10.0;
			double PY = RandY(Pos, Height, NextDouble) - YA * 10.0;
			double PZ = RandZ(Pos, Width, 1.0, NextDouble) - ZA * 10.0;
			AddParticle(Out, TEXT("minecraft:poof"), FVector(PX, PY, PZ), FVector(XA, YA, ZA));
		}
	}

	// Heart/smoke ring around self: Animal.java:236-247 (7 hearts, +0.5, gauss 0.02), TamableAnimal.java:90-102 (7, +0.5, 0.02),
	// Ocelot.java:199-211 (identical), AbstractVillager.java:205-212 (5, +1.0, 0.02), Dolphin.java:297-304 (7, +0.2, gauss 0.01),
	// Allay.java:499-504 (1 heart per call, +0.5, 0.02). Per particle: 3 nextGaussian then 3 nextDouble position calls.
	void RingBurst(TArray<FMCEntityAction>& Out, const FVector& Pos, float Width, float Height, const TCHAR* ParticleName,
		int32 Count, double YOff, double GaussScale, TFunctionRef<double()> NextDouble, TFunctionRef<double()> NextGaussian)
	{
		for (int32 i = 0; i < Count; i++)
		{
			double XA = NextGaussian() * GaussScale;
			double YA = NextGaussian() * GaussScale;
			double ZA = NextGaussian() * GaussScale;
			double PX = RandX(Pos, Width, 1.0, NextDouble);
			double PY = RandY(Pos, Height, NextDouble) + YOff;
			double PZ = RandZ(Pos, Width, 1.0, NextDouble);
			AddParticle(Out, ParticleName, FVector(PX, PY, PZ), FVector(XA, YA, ZA));
		}
	}

	bool IsBoat(const FString& Type) { return Type.EndsWith(TEXT("boat")); }
	bool IsMinecart(const FString& Type) { return Type.EndsWith(TEXT("minecart")); }

	// Non-living types (Entity/Projectile/VehicleEntity chains, no LivingEntity base): everything that is not a Mob or the player.
	bool IsNonLiving(const FString& Type)
	{
		if (IsBoat(Type) || IsMinecart(Type)) return true;
		static const TCHAR* const GMCNonLiving[] = {
			TEXT("arrow"), TEXT("spectral_arrow"), TEXT("trident"), TEXT("snowball"), TEXT("ice_ball"),
			TEXT("egg"), TEXT("ender_pearl"), TEXT("experience_bottle"), TEXT("splash_potion"), TEXT("lingering_potion"),
			TEXT("firework_rocket"), TEXT("fishing_bobber"), TEXT("evoker_fangs"), TEXT("item"), TEXT("experience_orb"),
			TEXT("tnt"), TEXT("end_crystal"), TEXT("lightning_bolt"), TEXT("falling_block"), TEXT("item_frame"),
			TEXT("glow_item_frame"), TEXT("item_display"), TEXT("shulker_bullet"), TEXT("llama_spit"), TEXT("breeze_wind_charge"),
			TEXT("dragon_fireball"), TEXT("fireball"), TEXT("small_fireball"), TEXT("wither_skull"), TEXT("eye_of_ender")
		};
		for (const TCHAR* N : GMCNonLiving) { if (Type == N) return true; }
		return false;
	}

	// Animal chain (Animal.java:236 event 18 hearts): Animal extends AgeableMob; includes TamableAnimal, AbstractHorse branches.
	// Excludes Villager (AgeableMob, not Animal), Squid/Dolphin (AgeableWaterCreature), Allay (PathfinderMob, own 18), golems.
	bool IsAnimal(const FString& Type)
	{
		static const TCHAR* const GMCAnimals[] = {
			TEXT("cow"), TEXT("mooshroom"), TEXT("sheep"), TEXT("pig"), TEXT("chicken"), TEXT("wolf"), TEXT("cat"),
			TEXT("parrot"), TEXT("ocelot"), TEXT("rabbit"), TEXT("fox"), TEXT("goat"), TEXT("armadillo"), TEXT("hoglin"),
			TEXT("horse"), TEXT("donkey"), TEXT("mule"), TEXT("skeleton_horse"), TEXT("zombie_horse"), TEXT("llama"),
			TEXT("trader_llama"), TEXT("camel"), TEXT("panda"), TEXT("polar_bear"), TEXT("strider"), TEXT("frog"),
			TEXT("axolotl"), TEXT("happy_ghast")
		};
		for (const TCHAR* N : GMCAnimals) { if (Type == N) return true; }
		return false;
	}

	// TamableAnimal.java:105 event 6/7 (wolf, cat, parrot via ShoulderRidingEntity).
	bool IsTamable(const FString& Type) { return Type == TEXT("wolf") || Type == TEXT("cat") || Type == TEXT("parrot"); }
	// AbstractHorse.java:897 event 6/7 (horse family).
	bool IsHorse(const FString& Type)
	{
		return Type == TEXT("horse") || Type == TEXT("donkey") || Type == TEXT("mule") || Type == TEXT("skeleton_horse")
			|| Type == TEXT("zombie_horse") || Type == TEXT("llama") || Type == TEXT("trader_llama") || Type == TEXT("camel");
	}
	// Villager.java:691 + WanderingTrader (AbstractVillager chain).
	bool IsVillager(const FString& Type) { return Type == TEXT("villager") || Type == TEXT("wandering_trader"); }
}

float MCKineticHit_Ticks(int32 Eid, float Partial)
{
	const int64* Last = GMCKineticHitLast.Find(Eid);
	return !Last || *Last < 0 ? 0.0f : (float)(FMCEnvironment::Get().GetGameTime() - *Last) + Partial;
}

void MCEntityEvent_Run(const FString& Type, uint8 Event, const FVector& Pos, float Width, float Height, float EyeHeight,
	TFunctionRef<double()> NextDouble, TFunctionRef<double()> NextGaussian, TArray<FMCEntityAction>& Out)
{
	// ClientPacketListener.java:1134-1151: these three never reach entity.handleEntityEvent.
	if (Event == 21)
	{
		// GuardianAttackSoundInstance looping sound (GuardianAttackSoundInstance.java:14-38): the real port is the loop
		// MCSoundLoops::GuardianAttack (MCSoundLoops.cpp:59-70, started at :383), which MCSoundManager.cpp:221 runs
		// before this function on the sound path; this one shot at base values only covers consumers that bypass it.
		AddSound(Out, TEXT("minecraft:entity.guardian.attack"), 1.0F, 1.0F, Pos);
		return;
	}
	if (Event == 35)
	{
		// ClientPacketListener.java:1138-1147: totem tracking emitter (30 ticks) + TOTEM_USE local sound (silent unknown).
		AddParticle(Out, TEXT("minecraft:totem_of_undying"), Pos, FVector::ZeroVector);
		AddSound(Out, TEXT("minecraft:item.totem.use"), 1.0F, 1.0F, Pos);
		if (Type == TEXT("player")) AddState(Out, TEXT("itemActivation"), 1); // displayItemActivation, :1145-1147
		return;
	}
	if (Event == 63)
	{
		// SnifferSoundInstance (SnifferSoundInstance.java:16-22): SNIFFER_DIGGING, volume/pitch 1.0.
		AddSound(Out, TEXT("minecraft:entity.sniffer.digging"), 1.0F, 1.0F, Pos);
		return;
	}

	const bool bLiving = !IsNonLiving(Type);
	// Mob.java:349 applies to the Mob class only: the player (extends LivingEntity) and the armor stand
	// (ArmorStand.java:19 extends LivingEntity, not Mob) are excluded.
	const bool bMob = bLiving && Type != TEXT("player") && Type != TEXT("armor_stand");

	// --- type-specific overrides (run before the chain fallbacks) ---
	if (Event == 32 && Type == TEXT("armor_stand"))
	{
		// ArmorStand.java:348-356: ARMOR_STAND_HIT vol 0.3 pitch 1.0 + lastHit = game time; the state Tick records it into R.ArmLastHit
		// (MCMobStateG.cpp armor_stand branch) and ArmorStandRenderer.java:65 wiggle reads it at Extract.
		AddSound(Out, TEXT("minecraft:entity.armor_stand.hit"), 0.3F, 1.0F, Pos);
		AddState(Out, TEXT("lastHit"), 1);
		return;
	}
	if (Event == 15 && Type == TEXT("witch"))
	{
		// Witch.java:177-196: random.nextInt(35)+10 WITCH particles; nextInt(n) = (int32)(nextDouble()*n).
		int32 Count = 10 + (int32)(NextDouble() * 35.0);
		for (int32 i = 0; i < Count; i++)
		{
			double PX = Pos.X + NextGaussian() * 0.13;
			double PY = Pos.Y + (double)Height + 0.5 + NextGaussian() * 0.13; // boundingBox.maxY + 0.5
			double PZ = Pos.Z + NextGaussian() * 0.13;
			AddParticle(Out, TEXT("minecraft:witch"), FVector(PX, PY, PZ), FVector::ZeroVector);
		}
		return;
	}
	if (Event == 16 && Type == TEXT("zombie_villager"))
	{
		// ZombieVillager.java:214-229: ZOMBIE_VILLAGER_CURE at eye height, vol 1.0+nextFloat, pitch nextFloat*0.7+0.3.
		// Locals keep the source's left-to-right random evaluation order.
		float CureVol = 1.0F + (float)NextDouble();
		float CurePitch = (float)NextDouble() * 0.7F + 0.3F;
		FVector CurePos = FVector(Pos.X, Pos.Y + EyeHeight, Pos.Z);
		AddSound(Out, TEXT("minecraft:entity.zombie_villager.cure"), CureVol, CurePitch, CurePos);
		return;
	}
	if (Event == 17 && Type == TEXT("firework_rocket"))
	{
		// FireworkRocketEntity.java:266-273: client createFireworks burst; explosion count comes from the firework item data.
		AddState(Out, TEXT("fireworkExplode"), 1);
		return;
	}
	if (Event == 31 && Type == TEXT("fishing_bobber"))
	{
		// FishingHook.java:491-493: hookedIn != null -> pullEntity (:503-508): delta = (owner pos - hook pos) * 0.1 added to the
		// hooked entity's deltaMovement; hookedIn = DATA_HOOKED_ENTITY (key 8) - 1, 0 = none (FishingHook.java:123,134-136,294-296).
		// The card: pull only when the hooked entity is the own player, which can simulate movement on the client (Entity.java:3745-3748).
		// Owner pos = owner.getX()/getY()/getZ() (synced): the bobber's ObjectData is the owner id (MCEntityActor.cpp:643-644 pattern).
		if (UMCConnection* EC = MCSound_Connection())
		{
			bool bSelf = false;
			if (FMCEntityRecord* E = MCEventRecord(*EC, Type, Pos, bSelf))
			{
				const FMCMetaValue* Hooked = E->Metadata.Find(MCKey::FishingHook::DATA_HOOKED_ENTITY);
				if (Hooked && Hooked->IntVal > 0 && Hooked->IntVal - 1 == EC->JoinGamePlayerId)
				{
					const bool bOwnOwner = E->ObjectData == EC->JoinGamePlayerId;
					const FMCEntityRecord* Owner = bOwnOwner ? &EC->Self : EC->EntityStore.Find(E->ObjectData); // owner != null check, :504-505
					if (Owner)
					{
						const FVector OP = bOwnOwner ? GMCPlayer.Pos : Owner->Pos; // the own player's synced position is GMCPlayer.Pos
						GMCPlayer.Delta.X += (OP.X - E->Pos.X) * 0.1; // :506-507 Vec3(owner - this).scale(0.1) -> addDeltaMovement
						GMCPlayer.Delta.Y += (OP.Y - E->Pos.Y) * 0.1;
						GMCPlayer.Delta.Z += (OP.Z - E->Pos.Z) * 0.1;
					}
				}
			}
		}
		AddState(Out, TEXT("fishBite"), 1);
		return;
	}
	if (Event == 0 && Type == TEXT("arrow"))
	{
		// Arrow.java:123-140: colored ENTITY_EFFECT burst at getRandomX(0.5)/getRandomY/getRandomZ(0.5), vel 0; the tint
		// from the record's ID_EFFECT_COLOR metadata (Arrow.java:24, default -1 :72) is applied by the consumer (MCParticleHooks.cpp:155-158).
		for (int32 i = 0; i < 20; i++)
		{
			double PX = RandX(Pos, Width, 0.5, NextDouble);
			double PY = RandY(Pos, Height, NextDouble);
			double PZ = RandZ(Pos, Width, 0.5, NextDouble);
			AddParticle(Out, TEXT("minecraft:entity_effect"), FVector(PX, PY, PZ), FVector::ZeroVector);
		}
		return;
	}
	if (Event == 3 && (Type == TEXT("snowball") || Type == TEXT("ice_ball")))
	{
		// ThrowableBallProjectile.java:45-53: 8 item particles (getParticle = ITEM of the thrown stack, :40-42) at pos, vel 0.
		for (int32 i = 0; i < 8; i++) AddParticle(Out, TEXT("minecraft:item"), Pos, FVector::ZeroVector);
		return;
	}
	if (Event == 3 && Type == TEXT("egg"))
	{
		// ThrownEgg.java:38-58: 8 item particles when the stack is non-empty (unknown here), vel (nextFloat-0.5)*0.08
		// per axis in double math; no super call, other ids do nothing.
		for (int32 i = 0; i < 8; i++)
		{
			double VX = (NextDouble() - 0.5) * 0.08;
			double VY = (NextDouble() - 0.5) * 0.08;
			double VZ = (NextDouble() - 0.5) * 0.08;
			AddParticle(Out, TEXT("minecraft:item"), Pos, FVector(VX, VY, VZ));
		}
		return;
	}
	if (Type == TEXT("snowball") || Type == TEXT("ice_ball") || Type == TEXT("egg"))
	{
		// ThrowableBallProjectile.java:45-53 / ThrownEgg.java:38-58 have no super call: ids other than 3 do nothing
		// (not even the Entity base 53).
		return;
	}
	if (IsBoat(Type) && (Event == 71 || Event == 72))
	{
		// AbstractBoat.java:331-347: dragDown -> addDeltaMovement(0,-0.7,0); else setDeltaMovement(x,0.6,z).
		if (Event == 71) { FMCEntityAction A; A.Kind = FMCEntityAction::EKind::State; A.Name = TEXT("bubbleColumnDown"); A.Value = 1; A.Vel = FVector(0.0, -0.7, 0.0); Out.Add(MoveTemp(A)); }
		else { FMCEntityAction A; A.Kind = FMCEntityAction::EKind::State; A.Name = TEXT("bubbleColumnUp"); A.Value = 1; A.Vel = FVector(0.0, 0.6, 0.0); Out.Add(MoveTemp(A)); }
		return;
	}
	if (Type == TEXT("spawner_minecart"))
	{
		// MinecartSpawner.java:65-67 -> BaseSpawner.java:251-259: id 1 client-side resets spawnDelay to minSpawnDelay
		// (spawner data, not passed); no super call, so other ids do nothing.
		if (Event == 1) AddState(Out, TEXT("spawnDelay"), 1);
		return;
	}
	if (Event == 70 && Type == TEXT("tnt_minecart"))
	{
		// MinecartTNT.java:139-144 -> primeFuse (MinecartTNT.java:147-149): fuse = 80.
		AddState(Out, TEXT("fuse"), 80);
		// super.handleEntityEvent(id) runs after; only id 53 (Entity base) could act, handled below.
	}
	if (Event == 8 && Type == TEXT("wolf"))
	{
		// Wolf.java:522-528: isShaking = true, shakeAnim = 0, shakeAnimO = 0.
		AddState(Out, TEXT("isShaking"), 1);
		AddState(Out, TEXT("shakeAnim"), 0);
		AddState(Out, TEXT("shakeAnimO"), 0);
		return;
	}
	if (Event == 56 && Type == TEXT("wolf"))
	{
		// Wolf.java:529-530 -> cancelShake (Wolf.java:370-374).
		AddState(Out, TEXT("isShaking"), 0);
		AddState(Out, TEXT("shakeAnim"), 0);
		AddState(Out, TEXT("shakeAnimO"), 0);
		return;
	}
	if (Event == 58 && Type == TEXT("goat")) { AddState(Out, TEXT("isLoweringHead"), 1); return; } // Goat.java:274-278
	if (Event == 59 && Type == TEXT("goat")) { AddState(Out, TEXT("isLoweringHead"), 0); return; } // Goat.java:279-280
	if (Event == 1 && Type == TEXT("rabbit"))
	{
		// Rabbit.java:445-450: sprint particle (Entity.spawnSprintParticle, Entity.java:1768-1786: block particle at
		// (x + (nextDouble-0.5)*width, y+0.1, z + (nextDouble-0.5)*width)); the block state under the feet
		// (getOnPosLegacy = getOnPos(0.2F), Entity.java:1073-1075/1085-1094), the RenderShape.INVISIBLE gate and
		// vel (movement.x*-4, 1.5, movement.z*-4) are applied by the consumer (MCParticleHooks.cpp:159-162)
		// + jumpDuration = 15, jumpTicks = 0.
		double SprintX = Pos.X + (NextDouble() - 0.5) * (double)Width;
		double SprintZ = Pos.Z + (NextDouble() - 0.5) * (double)Width;
		AddParticle(Out, TEXT("minecraft:block"), FVector(SprintX, Pos.Y + 0.1, SprintZ), FVector(0.0, 1.5, 0.0));
		AddState(Out, TEXT("jumpDuration"), 15);
		AddState(Out, TEXT("jumpTicks"), 0);
		return;
	}
	if (Event == 10 && Type == TEXT("sheep")) { AddState(Out, TEXT("eatAnimationTick"), 40); return; } // Sheep.java:119-122
	if (Event == 19 && Type == TEXT("squid")) { AddState(Out, TEXT("tentacleMovement"), 0); return; } // Squid.java:215-218
	if (Event == 64 && Type == TEXT("armadillo"))
	{
		// Armadillo.java:221-226: peekReceivedClient = true + ARMADILLO_PEEK local sound vol/pitch 1.0.
		AddState(Out, TEXT("peekReceivedClient"), 1);
		AddSound(Out, TEXT("minecraft:entity.armadillo.peek"), 1.0F, 1.0F, Pos);
		return;
	}
	if (Event == 45 && Type == TEXT("fox"))
	{
		// Fox.java:281-304: if the mouth item is non-empty (item data not passed), 8 item particles; direction is
		// ((nextFloat-0.5)*0.1, nextFloat*0.1+0.1, 0) rotated by the fox look angle (unavailable), spawned at pos + look/2.
		for (int32 i = 0; i < 8; i++)
		{
			float DX = ((float)NextDouble() - 0.5F) * 0.1F;
			float DY = (float)NextDouble() * 0.1F + 0.1F;
			AddParticle(Out, TEXT("minecraft:item"), Pos, FVector(DX, DY + 0.05F, 0.0));
		}
		return;
	}
	if (Event == 4)
	{
		// Attack-sound overrides: IronGolem.java:221-228, Ravager.java:255-258, Zoglin.java:269-273, Hoglin.java:228-232,
		// Creaking.java:333-335, Warden.java:304-308, EvokerFangs.java:125-134.
		if (Type == TEXT("iron_golem"))
		{
			AddState(Out, TEXT("attackAnimationTick"), 10);
			AddSound(Out, TEXT("minecraft:entity.iron_golem.attack"), 1.0F, 1.0F, Pos); // playSound(event) = vol/pitch 1.0, Entity.java:1529-1532
		}
		else if (Type == TEXT("ravager"))
		{
			AddState(Out, TEXT("attackTick"), 10);
			AddSound(Out, TEXT("minecraft:entity.ravager.attack"), 1.0F, 1.0F, Pos);
		}
		else if (Type == TEXT("zoglin"))
		{
			AddState(Out, TEXT("attackAnimationRemainingTicks"), 10);
			AddSound(Out, TEXT("minecraft:entity.zoglin.attack"), 1.0F, VoicePitch(NextDouble), Pos); // makeSound -> getVoicePitch, non-baby
		}
		else if (Type == TEXT("hoglin"))
		{
			AddState(Out, TEXT("attackAnimationRemainingTicks"), 10);
			AddSound(Out, TEXT("minecraft:entity.hoglin.attack"), 1.0F, VoicePitch(NextDouble), Pos);
		}
		else if (Type == TEXT("creaking"))
		{
			AddState(Out, TEXT("attackAnimationRemainingTicks"), 15);
			AddSound(Out, TEXT("minecraft:entity.creaking.attack"), 1.0F, VoicePitch(NextDouble), Pos); // playAttackSound, Creaking.java:417-419
		}
		else if (Type == TEXT("warden"))
		{
			// Warden.java:305-307: roarAnimationState.stop(), attackAnimationState.start(tickCount).
			AddState(Out, TEXT("roarAnimationState"), 0);
			AddState(Out, TEXT("attackAnimationState"), 1);
		}
		else if (Type == TEXT("evoker_fangs"))
		{
			// EvokerFangs.java:126-134: clientSideAttackStarted = true + EVOKER_FANGS_ATTACK pitch nextFloat*0.2+0.85.
			AddState(Out, TEXT("clientSideAttackStarted"), 1);
			AddSound(Out, TEXT("minecraft:entity.evoker_fangs.attack"), 1.0F, (float)NextDouble() * 0.2F + 0.85F, Pos);
		}
		// No other type handles 4 (LivingEntity/Entity bases ignore it); ravager/zoglin/hoglin/creaking super calls act on nothing.
	}
	if (Event == 11 && Type == TEXT("iron_golem")) { AddState(Out, TEXT("offerFlowerTick"), 400); return; } // IronGolem.java:229-230
	if (Event == 34 && Type == TEXT("iron_golem")) { AddState(Out, TEXT("offerFlowerTick"), 0); return; } // IronGolem.java:231-232
	if (Event == 39 && Type == TEXT("ravager")) { AddState(Out, TEXT("stunnedTick"), 40); return; } // Ravager.java:259-260
	if (Event == 69 && Type == TEXT("ravager"))
	{
		// Ravager.java:261-263: addRoarParticleEffects (:269-278, 40 POOF at bounding-box center, vel nextGaussian*0.2)
		// + applyRoarKnockbackClient (:241-245): strongKnockback (:247-252) on every living entity whose bounding box meets
		// getBoundingBox().inflate(4.0) and passes ROAR_TARGET_ON_CLIENT (:51: not a Ravager, isAlive, isLocalInstanceAuthoritative —
		// on the client only the own player, Entity.java:3722-3729); push = addDeltaMovement (Entity.java:1959-1963).
		double CX = Pos.X;
		double CY = Pos.Y + (double)Height * 0.5; // getBoundingBox().getCenter() approximation
		for (int32 i = 0; i < 40; i++)
		{
			double VX = NextGaussian() * 0.2;
			double VY = NextGaussian() * 0.2;
			double VZ = NextGaussian() * 0.2;
			AddParticle(Out, TEXT("minecraft:poof"), FVector(CX, CY, Pos.Z), FVector(VX, VY, VZ));
		}
		if (!GMCPlayer.bDead) // ROAR_TARGET_ON_CLIENT isAlive filter, :51; on the client only the own player is authoritative (:3722-3729)
		{
			const double HW = (double)Width * 0.5 + 4.0, HH = (double)Height * 0.5 + 4.0; // AABB.inflate(4.0) around the center
			const FBox3d RBox(FVector(CX - HW, CY - HH, Pos.Z - HW), FVector(CX + HW, CY + HH, Pos.Z + HW));
			if (GMCPlayer.Bounds().Intersect(RBox)) // getEntitiesOfClass AABB intersection test (TBox::Intersect, AABB.java:241-247)
			{
				const double XD = GMCPlayer.Pos.X - Pos.X, ZD = GMCPlayer.Pos.Z - Pos.Z; // :248-249 entity.getX()
				const double DD = FMath::Max(XD * XD + ZD * ZD, 0.001); // :250 Math.max(xd * xd + zd * zd, 0.001)
				GMCPlayer.Delta.X += XD / DD * 4.0; GMCPlayer.Delta.Y += 0.2; GMCPlayer.Delta.Z += ZD / DD * 4.0; // :251 entity.push(xd / dd * 4.0, 0.2, zd / dd * 4.0)
			}
		}
		AddState(Out, TEXT("roarKnockback"), 1);
		return;
	}
	if (Event == 66 && Type == TEXT("creaking"))
	{
		// Creaking.java:330-332: invulnerabilityAnimationRemainingTicks = 8 + playHurtSound: getHurtSound (:426-429) is
		// CREAKING_SWAY (entity.creaking.sway, SoundEvents.java:336) when heart-bound = getHomePos() != null (:105-107),
		// else GENERIC_HURT; makeSound volume = getSoundVolume (1.0), pitch = getVoicePitch non-baby branch. HOME_POS is
		// OPTIONAL_BLOCK_POS (Creaking.java:60); the presence flag rides in IntVal (MCEntityStore.cpp:568, MCEntityFlames.cpp:14).
		AddState(Out, TEXT("invulnerabilityAnimationRemainingTicks"), 8);
		bool bHeartBound = false;
		const FString HurtFullType = FString(TEXT("minecraft:")) + Type; // the record TypeName carries the namespace (event 46 pattern below)
		if (const UMCConnection* EC = MCSound_Connection()) for (const auto& KV : EC->EntityStore.Entities)
			if (KV.Value.TypeName == HurtFullType && KV.Value.GetRenderPos().Equals(Pos)) { const FMCMetaValue* H = KV.Value.Metadata.Find(MCKey::Creaking::HOME_POS); bHeartBound = H && H->IntVal != 0; break; }
		AddSound(Out, bHeartBound ? TEXT("minecraft:entity.creaking.sway") : TEXT("minecraft:entity.generic.hurt"), 1.0F, VoicePitch(NextDouble), Pos);
		return;
	}
	if (Event == 61 && Type == TEXT("warden")) { AddState(Out, TEXT("tendrilAnimation"), 10); return; } // Warden.java:309-310
	if (Event == 62 && Type == TEXT("warden")) { AddState(Out, TEXT("sonicBoomAnimationState"), 1); return; } // Warden.java:311-312
	if (IsVillager(Type) && (Event == 12 || Event == 13 || Event == 14 || Event == 42))
	{
		// Villager.java:691-702 + AbstractVillager.addParticlesAroundSelf (:205-212): 5 particles at getRandomY()+1.0.
		const TCHAR* ParticleName = Event == 12 ? TEXT("minecraft:heart") : Event == 13 ? TEXT("minecraft:angry_villager")
			: Event == 14 ? TEXT("minecraft:happy_villager") : TEXT("minecraft:splash");
		RingBurst(Out, Pos, Width, Height, ParticleName, 5, 1.0, 0.02, NextDouble, NextGaussian);
		return;
	}
	if (Event == 18 && Type == TEXT("allay"))
	{
		// Allay.java:489-497: 3x spawnHeartParticle (:499-504), same formula as the animal heart ring.
		RingBurst(Out, Pos, Width, Height, TEXT("minecraft:heart"), 3, 0.5, 0.02, NextDouble, NextGaussian);
		return;
	}
	if (Event == 38 && Type == TEXT("dolphin"))
	{
		// Dolphin.java:289-295: addParticlesAroundSelf(HAPPY_VILLAGER) (:297-304): 7 particles, +0.2, gauss 0.01.
		RingBurst(Out, Pos, Width, Height, TEXT("minecraft:happy_villager"), 7, 0.2, 0.01, NextDouble, NextGaussian);
		return;
	}
	if ((Event == 7 || Event == 6) && (IsTamable(Type) || IsHorse(Type)))
	{
		// TamableAnimal.java:105-112 / AbstractHorse.java:897-905: 7 taming particles, HEART on success (7), SMOKE otherwise (6).
		RingBurst(Out, Pos, Width, Height, Event == 7 ? TEXT("minecraft:heart") : TEXT("minecraft:smoke"), 7, 0.5, 0.02, NextDouble, NextGaussian);
		return;
	}
	if ((Event == 41 || Event == 40) && Type == TEXT("ocelot"))
	{
		// Ocelot.java:189-197: trusting particles, HEART (41) / SMOKE (40), spawnTrustingParticles (:199-211).
		RingBurst(Out, Pos, Width, Height, Event == 41 ? TEXT("minecraft:heart") : TEXT("minecraft:smoke"), 7, 0.5, 0.02, NextDouble, NextGaussian);
		return;
	}
	if (Event == 18 && IsAnimal(Type))
	{
		// Animal.java:236-247: 7 HEART particles at getRandomY()+0.5, vel nextGaussian*0.02.
		RingBurst(Out, Pos, Width, Height, TEXT("minecraft:heart"), 7, 0.5, 0.02, NextDouble, NextGaussian);
		return;
	}

	// --- LivingEntity.java:2085-2154 base ---
	if (bLiving)
	{
		if (Event == 2)
		{
			// onKineticHit (LivingEntity.java:2182-2190): throttled by lastKineticHitFeedbackTime (:269, client-local, default
			// -2147483648L): when gameTime - last > 10, last = gameTime; then the used item's KINETIC_WEAPON hit sound plays
			// locally (KineticWeapon.java:91-93 playLocalSound vol/pitch 1.0, causer position, causer sound source).
			// Client useItem is the hand item while using (LivingEntity.java:3504-3513): own player -> GMCHand, others -> the
			// record's main hand (getUsedItemHand defaults to MAINHAND). Only the seven spears carry KINETIC_WEAPON (Items.java:2438-2459).
			if (UMCConnection* EC = MCSound_Connection())
			{
				bool bSelf = false;
				if (FMCEntityRecord* E = MCEventRecord(*EC, Type, Pos, bSelf))
				{
					const int64 GT = FMCEnvironment::Get().GetGameTime();
					int64& Last = GMCKineticHitLast.FindOrAdd(bSelf ? EC->JoinGamePlayerId : E->Eid, -2147483648LL); // the field default, LivingEntity.java:269
					if (GT - Last > 10)
					{
						Last = GT;
						const int32 UseId = bSelf ? (GMCHand.bUsing ? GMCHand.UseItemId : -1) : E->Equip[0].ItemId;
						if (UseId > 0 && (FMCItemUse::Of(UseId).Flags & FMCItemUse::Kinetic))
						{
							// Item.java:541: material == ToolMaterial.WOOD -> SPEAR_WOOD_HIT (item.spear_wood.hit), else SPEAR_HIT (item.spear.hit), SoundEvents.java:1033,1036
							const bool bWood = MCItemModels::NameOf(UseId) == TEXT("wooden_spear"); // Items.java:2440 is the only WOOD-material spear
							MCSoundManager::Play(bWood ? TEXT("minecraft:item.spear_wood.hit") : TEXT("minecraft:item.spear.hit"), MCSoundManager::SourceOf(Type), Pos, 1.0F, 1.0F);
						}
					}
				}
			}
			AddState(Out, TEXT("kineticHitFeedback"), 1);
			return;
		}
		if (Event == 3)
		{
			// LivingEntity.java:2090-2100: death sound (per-type registry "entity.<type>.death", LivingEntity.java:1695
			// defaults to entity.generic.death for types without an override), volume getSoundVolume (1.0),
			// pitch (nextFloat-nextFloat)*0.2+1.0; non-players then setHealth(0) + die.
			FString DeathName = FString::Printf(TEXT("minecraft:entity.%s.death"), *Type);
			float DeathPitch = VaryPitch(NextDouble);
			AddSound(Out, *DeathName, 1.0F, DeathPitch, Pos);
			if (Type != TEXT("player")) AddState(Out, TEXT("die"), 1); // setHealth(0.0F) + die(generic), :2096-2099
			return;
		}
		if (Event == 46)
		{
			// LivingEntity.java:2101-2114: 128 PORTAL particles, d = i/127.0 (:2105), positions lerp along the last
			// move Mth.lerp(d, xo, getX()) (:2109-2111); per particle 3 nextFloat (vel, :2106-2108) then 3 nextDouble.
			// xo/yo/zo = pos at tick start (Entity.commonTick setOldPosAndRot, Entity.java:520-531); the passed Pos is
			// GetRenderPos (MCParticleHooks.cpp:125), the old pos while a teleport interpolates (MCConnection.cpp:3699-3702).
			// The record's Pos is the landing spot, so it supplies the far endpoint; the own player has PrevPos == Pos
			// after GMCPlayer.Place (MCPhysics.cpp:422-426) and collapses like Java's snapTo path (ClientPacketListener.java:762-770).
			FVector TrailTo = Pos;
			const FString FullType = FString(TEXT("minecraft:")) + Type;
			if (const UMCConnection* EC = MCSound_Connection()) for (const auto& KV : EC->EntityStore.Entities)
				if (KV.Value.TypeName == FullType && KV.Value.GetRenderPos().Equals(Pos)) { TrailTo = KV.Value.Pos; break; }
			for (int32 i = 0; i < 128; i++)
			{
				const double D = i / 127.0; // :2105 double division
				float XA = ((float)NextDouble() - 0.5F) * 0.2F;
				float YA = ((float)NextDouble() - 0.5F) * 0.2F;
				float ZA = ((float)NextDouble() - 0.5F) * 0.2F;
				double PX = Pos.X + (TrailTo.X - Pos.X) * D + (NextDouble() - 0.5) * (double)Width * 2.0; // Mth.lerp + :2109 jitter
				double PY = Pos.Y + (TrailTo.Y - Pos.Y) * D + NextDouble() * (double)Height; // :2110
				double PZ = Pos.Z + (TrailTo.Z - Pos.Z) * D + (NextDouble() - 0.5) * (double)Width * 2.0; // :2111
				AddParticle(Out, TEXT("minecraft:portal"), FVector(PX, PY, PZ), FVector(XA, YA, ZA)); // :2112
			}
			return;
		}
		if (Event == 47 || Event == 48 || Event == 49 || Event == 50 || Event == 51 || Event == 52 || Event == 65 || Event == 68)
		{
			// LivingEntity.java:2115-2132,2142-2150 -> breakItem (LivingEntity.java:1464-1474): the item's BREAK_SOUND
			// component plays vol 0.8 pitch 0.8+nextFloat*0.4 (item data not passed); 5 item particles always spawn
			// when the slot is non-empty (emptiness unknown). Slot ids: 47 main=0 48 off=1 49 head=2 50 chest=3
			// 51 legs=4 52 feet=5 65 body=6 68 saddle=7.
			int32 Slot = Event == 47 ? 0 : Event == 48 ? 1 : Event == 49 ? 2 : Event == 50 ? 3
				: Event == 51 ? 4 : Event == 52 ? 5 : Event == 65 ? 6 : 7;
			ItemBreakParticles(Out, Pos, EyeHeight, NextDouble);
			AddState(Out, TEXT("brokeItem"), Slot);
			return;
		}
		if (Event == 54)
		{
			// LivingEntity.java:2133-2135 -> HoneyBlock.showJumpParticles (HoneyBlock.java:142-153): 10 block particles
			// (honey block state) at pos, vel 0, client-side only.
			for (int32 i = 0; i < 10; i++) AddParticle(Out, TEXT("minecraft:block"), Pos, FVector::ZeroVector);
			return;
		}
		if (Event == 55)
		{
			// swapHandItems (LivingEntity.java:2136-2137,2192-2196): swap the main-hand (Equip[0]) and off-hand (Equip[1]) items
			// of the record; the own player's record is EC.Self (MCConnection.h:248).
			if (UMCConnection* EC = MCSound_Connection())
			{
				bool bSelf = false;
				if (FMCEntityRecord* E = MCEventRecord(*EC, Type, Pos, bSelf)) { const FMCEquipItem T = E->Equip[0]; E->Equip[0] = E->Equip[1]; E->Equip[1] = T; }
			}
			AddState(Out, TEXT("swapHands"), 1);
			return;
		}
		if (Event == 60) { PoofParticles(Out, Pos, Width, Height, NextDouble, NextGaussian); return; } // LivingEntity.java:2139-2140
		if (Event == 67)
		{
			// makeDrownParticles (LivingEntity.java:2145-2146,2170-2180): 8 BUBBLE particles at (x + triangle(0,1),
			// eyeY + triangle, z + triangle(0,1)); triangle(mean,spread) = mean + spread*(nextDouble-nextDouble),
			// RandomSource.java:59-61. Particle velocity is the entity delta movement (not passed).
			for (int32 i = 0; i < 8; i++)
			{
				double OX = NextDouble() - NextDouble();
				double OY = NextDouble() - NextDouble();
				double OZ = NextDouble() - NextDouble();
				AddParticle(Out, TEXT("minecraft:bubble"), FVector(Pos.X + OX, Pos.Y + EyeHeight + OY, Pos.Z + OZ), FVector::ZeroVector);
			}
			return;
		}
	}

	// --- Mob.java:349-355: id 20 spawnAnim, client-side -> makePoofParticles (Mob.java:340-346) ---
	if (Event == 20 && bMob)
	{
		PoofParticles(Out, Pos, Width, Height, NextDouble, NextGaussian);
		return;
	}

	// --- player-only (Player.java:425-435) and client-player-only (LocalPlayer.java:516-536) ---
	if (Type == TEXT("player"))
	{
		if (Event == 9) { AddState(Out, TEXT("stopUsingItem"), 1); return; } // completeUsingItem, LivingEntity.java:3548-3564 client release
		// setReducedDebugInfo (Player.java:428-431,1754-1756) sets the same flag the join packet sets (MCConnection.cpp:5074 ->
		// GMCHud.bReducedDebug); MCHudWidget.cpp:74 feeds it to MCDebugText (MCDebugText.cpp:154 isAllowed), so F3 then hides its
		// coordinates. Only the own player's flag is read (Minecraft.java:2892 showOnlyReducedInfo
		// player's event carries GMCPlayer.Pos (MCParticleHooks.cpp:165).
		if (Event == 22) { if (GMCPlayer.Pos.Equals(Pos)) GMCHud.bReducedDebug = true; AddState(Out, TEXT("reducedDebugInfo"), 1); return; } // Player.java:430-431
		if (Event == 23) { if (GMCPlayer.Pos.Equals(Pos)) GMCHud.bReducedDebug = false; AddState(Out, TEXT("reducedDebugInfo"), 0); return; } // Player.java:428-429
		if (Event >= 24 && Event <= 28) // LocalPlayer.java:518-531: permission sets, 0 none 1 moderator 2 gamemaster 3 admin 4 owner
		{
			AddState(Out, TEXT("permissionLevel"), Event - 24);
			return;
		}
	}

	// --- Entity.java:2742-2747 base: id 53 honey slide particles ---
	if (Event == 53)
	{
		// HoneyBlock.showSlideParticles (HoneyBlock.java:138-153): 5 block particles at pos, vel 0, client-side only.
		for (int32 i = 0; i < 5; i++) AddParticle(Out, TEXT("minecraft:block"), Pos, FVector::ZeroVector);
		return;
	}
}