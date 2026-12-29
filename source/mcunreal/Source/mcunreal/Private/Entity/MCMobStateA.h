// Client-side per-tick state and render-state extraction for the ten animal mobs (Q50c1): the counters their entity classes
// advance at 20 Hz (Chicken.aiStep flap, Wolf.tick shake/interest, Cat.handleLieDown, Fox.tick crouch/interest, Rabbit hop/idle
// AnimationStates) and what each renderer's extractRenderState adds on top of FMCLivingVisual::Extract (MCEntityRender.cpp:132).
// One instance per entity; Tick mirrors the Java tick order, Extract runs after the common fields are set.
#pragma once

#include "CoreMinimal.h"
#include "Entity/MCModelRuntime.h"

struct FMCEntityRecord;

struct FMCMobStateA
{
	static bool Handles(const FString& Type); // "chicken".."rabbit" without the "minecraft:" prefix, like MCEntityRender.cpp:109
	void Tick(const FMCEntityRecord& R, const FString& Type, bool bOnGround, const FVector& Moved, float WalkSpeed);
	void Extract(const FString& Type, float Partial, float AgeInTicks, mcm::RenderState& S) const;

private:
	int32 TickCount = 0;              // client entity tickCount, the time base of AnimationState.start (Rabbit.java:463-465)
	float Flap = 0, FlapO = 0, FlapSpeed = 0, FlapSpeedO = 0, Flapping = 1.0f; // Chicken.java:68-73, :117-133
	int32 Variant = 0;                // cached synched variant id (Chicken DATA_VARIANT_ID etc.), read at Extract time
	int32 EatTick = 0;                // Sheep.eatAnimationTick (Sheep.java:121, :102)
	bool bSheared = false; int32 WoolColor = 0; // cached from Sheep DATA_WOOL_ID (Sheep.java:266, :236-238)
	float Interested = 0, InterestedO = 0; // wolf/fox interestedAngle (Wolf.java:327-332, Fox.java:568-573)
	float Shake = 0, ShakeO = 0; bool bShaking = false, bWet = false; // Wolf.java:115-118, :340-353, :521-532
	bool bAngry = false, bTame = false; float Health = 0; int32 WolfFlags = 0, CollarColor = -1; // cached for tailAngle/collar (Wolf.java:534-543)
	float Lie = 0, LieO = 0, LieTail = 0, LieTailO = 0, Relax = 0, RelaxO = 0; // Cat.java:93-99, :340-358
	bool bLyingOnSleeper = false; // Cat.isLyingOnTopOfSleepingPlayer (Cat.java:97), scanned every tick in handleLieDown (Cat.java:323-333)
	bool bSprint = false, bSit = false; // cat/ocelot: shared flag 3 sprinting (Entity.java:2801-2806), TamableAnimal sitting bit (TamableAnimal.java:142-144)
	float Crouch = 0, CrouchO = 0;    // Fox.crouchAmount (Fox.java:145-146, :575-583)
	int32 FoxFlags = 0;               // cached Fox DATA_FLAGS_ID (Fox.java:457-499)
	int32 JumpTicks = 0, JumpDuration = 0, IdleTimeout = 0; bool bIdleInit = false; // Rabbit.java:97, :104-105, :192-196, :445-452
	mcm::AnimClock Hop, IdleTilt;     // Rabbit.hopAnimationState / idleHeadTiltAnimationState (Rabbit.java:94-95, :460-471)
};