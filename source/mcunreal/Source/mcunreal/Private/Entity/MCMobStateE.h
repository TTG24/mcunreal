// Client-side per-tick state and render-state extraction for the twenty hostile mobs (Q50c5): the counters their entity
// classes advance at 20 Hz (hoglin/zoglin attackAnimationRemainingTicks) and what each renderer's extractRenderState adds on
// top of FMCLivingVisual::Extract (MCEntityRender.cpp:132): the zombie-family and piglin/hoglin isConverting, the skeleton
// family isShaking, the bogged isSheared and the base LivingEntityRenderer isFullyFrozen. One instance per entity; Tick
// mirrors the Java tick order, Extract runs after the common fields are set.
#pragma once

#include "CoreMinimal.h"
#include "Entity/MCModelRuntime.h"

struct FMCEntityRecord;

struct FMCMobStateE
{
	static bool Handles(const FString& Type); // the Q50c5 types without the "minecraft:" prefix, like MCEntityRender.cpp:109
	void Tick(const FMCEntityRecord& R, const FString& Type, bool bOnGround, const FVector& Moved, float WalkSpeed);
	void Extract(const FString& Type, float Partial, float AgeInTicks, mcm::RenderState& S) const;

private:
	int32 AttackAnim = 0;    // Hoglin.attackAnimationRemainingTicks (Hoglin.java:238-240, Zoglin.java:279-281), 10 on attack (HoglinBase.java:12)
	bool bConverting = false; // cached synced zombification/conversion state, see the per-type comments in the .cpp
	bool bShaking = false;   // AbstractSkeletonRenderer.java:27: skeleton the stray-conversion bool, the rest isFullyFrozen
	bool bSheared = false;   // Bogged.java DATA_SHEARED (BoggedRenderer.java:27-30)
	bool bFrozen = false;    // Entity.isFullyFrozen: synced DATA_TICKS_FROZEN >= 140 (Entity.java:2926-2932)
};