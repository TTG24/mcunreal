// Client-side per-tick state and render-state extraction for the twelve mount/beast mobs (Q50c3): the counters their entity
// classes advance at 20 Hz (AbstractHorse tail/eat/stand/mouth anims, Camel dash cooldown + five AnimationStates, Sniffer
// state-driven AnimationStates) and what each renderer's extractRenderState adds on top of FMCLivingVisual::Extract
// (MCEntityRender.cpp:132). One instance per entity; Tick mirrors the Java tick order, Extract runs after the common fields.
#pragma once

#include "CoreMinimal.h"
#include "Entity/MCModelRuntime.h"

struct FMCEntityRecord;

struct FMCMobStateC
{
	bool CamelDashes() const { return Dash.bOn; } // Camel.dashAnimationState.isStarted()
	static bool Handles(const FString& Type); // "sniffer".."happy_ghast" without the "minecraft:" prefix, like MCEntityRender.cpp:109
	void Tick(const FMCEntityRecord& R, const FString& Type, bool bOnGround, const FVector& Moved, float WalkSpeed);
	void Extract(const FString& Type, float Partial, float AgeInTicks, mcm::RenderState& S) const;

private:
	int32 TickCount = 0; // client Entity.tickCount, the time base of AnimationState.start (AnimationState.java:9-11)
	// equine family (horse/donkey/mule/skeleton_horse/zombie_horse/llama/trader_llama), AbstractHorse.java
	int32 TailCounter = 0; // :112, set by moveTail (:497-499) from aiStep (:516-518), which runs client-side too
	int32 Flags = 0;       // cached wire flags byte (DATA_ID_FLAGS key 18): eating 16, standing 32, open mouth 64 (:98-102)
	float EatAnim = 0.0f, EatAnimO = 0.0f, StandAnim = 0.0f, StandAnimO = 0.0f, MouthAnim = 0.0f, MouthAnimO = 0.0f; // :117-122, eased in tick (:572-612)
	bool bRidden = false;  // entity.isVehicle() (AbstractHorseRenderer.java:18), cached because Extract has no record
	int32 HorseVariantRaw = 0; // Horse DATA_ID_TYPE_VARIANT (Horse.java:41): low byte the variant, next byte the markings (:89-91, :118-120)
	int32 LlamaVariant = 0;    // Llama DATA_VARIANT_ID (Llama.java:69, :142-144), ids == ordinals 0-3 (:493-497)
	bool bHasChest = false;    // donkey/mule/llama chest (AbstractChestedHorse.java:60-62); LlamaRenderer.java:57 gates it on adult
	// camel, Camel.java
	int32 DashCooldown = 0; // :86, exposed as getJumpCooldown (:342-344)
	int32 IdleTimeout = 0;  // :87, setupAnimationStates (:207-212)
	bool bDashing = false;  // wire DASH (key 19, :75, :314-316), locally cleared in tick (:182-184)
	bool bDashSeen = false, bDashLast = false; // edge tracking for the onSyncedDataUpdated cooldown bump (:622-628)
	mcm::AnimClock Sit, SitPose, SitUp, Idle, Dash; // sit/sitPose/sitUp/idle/dash AnimationStates (:77-81)
	// sniffer, Sniffer.java
	int32 SniffState = -1; // cached wire DATA_STATE (key 18); -1 = not yet seen, so the first read plays the spawn sync
	mcm::AnimClock Digging, Sniffing, Rising, FeelingHappy, Scenting; // stopped/started by onSyncedDataUpdated (:172-207)
	// strider, Strider.java
	bool bSuffocating = false; // wire DATA_SUFFOCATING (key 19, :132, :188-190)
	// happy ghast, HappyGhast.java
	bool bLeashHolder = false; // wire IS_LEASH_HOLDER (key 18, :74, :475-477)
};