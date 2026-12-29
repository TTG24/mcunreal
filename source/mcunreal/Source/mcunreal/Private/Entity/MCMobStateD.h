// Client-side per-tick state and render-state extraction for the sixteen water/ambient/NPC/golem mobs (Q50c4): the counters their entity
// classes advance at 20 Hz (Squid tentacle sway, Allay hold/dance/spin, Bat fly/rest, Copper Golem idle/interaction, Iron Golem attack/flower,
// Villager unhappy counter) and what each renderer's extractRenderState adds on top of FMCLivingVisual::Extract (MCEntityRender.cpp:132).
// One instance per entity; Tick mirrors the Java tick order, Extract runs after the common fields.
#pragma once

#include "CoreMinimal.h"
#include "Entity/MCModelRuntime.h"

struct FMCEntityRecord;

struct FMCMobStateD
{
	static bool Handles(const FString& Type); // "dolphin".."copper_golem" without the "minecraft:" prefix, like MCEntityRender.cpp:109
	void Tick(const FMCEntityRecord& R, const FString& Type, bool bOnGround, const FVector& Moved, float WalkSpeed);
	void Extract(const FString& Type, float Partial, float AgeInTicks, mcm::RenderState& S) const;

private:
	int32 TickCount = 0; // client Entity.tickCount, the time base of AnimationState.start (AnimationState.java:9-11)
	// dolphin, Dolphin.java
	bool bMoving = false; // getDeltaMovement().horizontalDistanceSqr() > 1.0E-7 (DolphinRenderer.java:31), cached because Extract has no record
	// squid and glow_squid, Squid.java
	float TentacleAngle = 0.0f, TentacleAngleO = 0.0f, XBodyRot = 0.0f, XBodyRotO = 0.0f, ZBodyRot = 0.0f, ZBodyRotO = 0.0f; // :39-46, old copies taken in aiStep (:115-118)
	float TentacleMovement = 0.0f, TentacleSpeed = 0.0f; // :43 and :48; the speed is rolled once in the constructor (:55)
	float RotateSpeed = 0.0f; // :49 rotateSpeed, Java field default 0.0F (the constructor :53-56 sets only tentacleSpeed); drives zBodyRot in water (:159)
	bool bSpeedInit = false;
	// fish family
	int32 SalmonVariant = 0;  // Salmon DATA_TYPE (key 17), wire ids SMALL 0 MEDIUM 1 LARGE 2, clamped at sync (Salmon.java:154-163)
	int32 PuffState = 0;      // Pufferfish PUFF_STATE (key 17), default 0 (Pufferfish.java:31, :54)
	int32 TropicalPacked = 0; // TropicalFish DATA_ID_TYPE_VARIANT (key 17): pattern & 0xFFFF | base << 16 | patternColor << 24 (TropicalFish.java:81-83)
	// nautilus family
	int32 ZombieVariant = 0; // ZombieNautilus DATA_VARIANT_ID (key 21, :43-45), passed through to S.variant
	// bat, Bat.java
	bool bResting = false; // wire DATA_ID_FLAGS (key 16, :34-35) bit 1 (isResting :102-104)
	mcm::AnimClock FlyAnim, RestAnim; // flyAnimationState/restAnimationState (:38-39), started by setupAnimationStates (:236-244)
	// allay, Allay.java
	float HoldAnim = 0.0f, HoldAnimO = 0.0f;    // holdingItemAnimationTicks (:98-99), eased in tick (:233-238)
	float DanceAnim = 0.0f, SpinAnim = 0.0f, SpinAnimO = 0.0f; // dancingAnimationTicks/spinningAnimationTicks (:100-102), tick (:240-254)
	bool bHasItem = false; // hasItemInHand (:268-270), main hand from the record
	// villager and wandering_trader, AbstractVillager.java
	int32 UnhappyCounter = 0; // DATA_UNHAPPY_COUNTER (key 18, :57, default 0 :95); Villager.tick decrements it client-side (:255-257)
	// iron_golem, IronGolem.java
	int32 AttackAnim = 0, OfferFlower = 0; // attackAnimationTick/offerFlowerTick (:57-58), set by events (:221-232), decremented by aiStep (:116-122)
	int32 CrackinessLevel = 0; // Crackiness.GOLEM.byFraction ordinal (IronGolem.java:216-218), cached because Extract has no record
	// copper_golem, CopperGolem.java
	int32 CopperState = 0, Weathering = 0, IdleStartTick = 0; // wire state (key 17, :75-77), weather (key 16), idleAnimationStartTick (:81)
	mcm::AnimClock Idle, GetItem, GetNoItem, DropItem, DropNoItem; // the five AnimationStates (:82-86), driven by setupAnimationStates (:324-374)
};