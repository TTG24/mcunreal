// Client-side per-tick particles of the mobs and projectiles the entity classes make (m264 world/entity: monster, animal, boss, npc, ambient, Mob, AgeableMob).
// Entity.java / LivingEntity.java particles are done elsewhere (MCParticleHooks). Called every 20 Hz per entity on the client.
#pragma once

#include "CoreMinimal.h"

class UMCConnection;
struct FMCEntityRecord;

// State between ticks, per entity.
struct FMCEntityParticlesB
{
	int32 TickCount = 0;             // this.tickCount as the client sees it
	int32 BreezeTrailTick = 0;       // Breeze.jumpTrailStartedTick (Breeze.java:158)
	int32 LastPose = -1;             // last synced pose seen (Warden animation states start on pose change, Warden.java:346-360)
	int32 PoseStartTick = 0;         // tick the current pose started at (AnimationState.startTick)
	bool bCubeWasOnGround = false;   // AbstractCubeMob.wasOnGround (AbstractCubeMob.java:51,145)
	float GuardAttackTime = 0;       // Guardian.clientSideAttackTime (Guardian.java:230-232)
	bool bWolfWet = false;           // Wolf.isWet (Wolf.java:57, non-synced; the client sets it from water and rain too)
	bool bWolfShaking = false;       // Wolf.isShaking (non-synced; client sets it on entity event 8, Wolf.java:311-315)
	float WolfShakeAnim = 0;         // Wolf.shakeAnim (Wolf.java:59)
	float WolfShakeAnimO = 0;        // Wolf.shakeAnimO (Wolf.java:60)
	int32 RavagerStunTick = 0;       // Ravager.stunnedTick (:88, not synced; client sets it via entity event 39, Ravager.java:259-260)
	bool bSeen = false;              // first call: initialise from the record
};

// Type without "minecraft:". Pos/PosO = this/previous tick position. Size = width, height.
void MCEntityParticlesB_Tick(const FMCEntityRecord& E, const FString& Type, const FVector& Pos, const FVector& PosO, const FVector2f& Size, bool bSprintFlag, UMCConnection& C, FMCEntityParticlesB& St);