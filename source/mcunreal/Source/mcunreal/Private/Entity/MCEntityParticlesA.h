#pragma once
#include "CoreMinimal.h"

struct FMCEntityRecord;
class UMCConnection;

// Per-entity state between ticks (Q50g). Client-local counters only; caller owns one of these per entity.
struct FMCEntityParticlesA
{
	bool bSeen = false;            // first tick seen: spawn-time bursts (llama_spit), fuse init (minecart_tnt)
	int32 InGroundTime = 0;        // AbstractArrow.inGroundTime client copy (AbstractArrow.java:209)
	int32 Life = 0;                // FireworkRocketEntity.life (FireworkRocketEntity.java:171)
	int32 LifeTicks = 22;          // EvokerFangs.lifeTicks init (EvokerFangs.java:28)
	int32 DragonDeathTime = 0;     // EnderDragon.dragonDeathTime (EnderDragon.java:503)
	int32 DragonPhaseTime = 0;     // DragonDeathPhase.time / DragonSittingFlamingPhase.flameTicks (client-local)
	int32 LastPhase = 10;          // last seen EnderDragon phase (DATA_PHASE 16), for phase-time reset
	int32 TntFuse = -1;            // PrimedTnt local fuse / MinecartTNT.fuse init -1 (MinecartTNT.java:35)
	int32 GrowlTime = 100;         // EnderDragon.growlTime init 100 (EnderDragon.java:85)
	bool bWasInWater = false;      // water-entry edge for Entity.doWaterSplashEffect (Entity.java:1718-1722)
	bool bFangsStarted = false;    // EvokerFangs.clientSideAttackStarted (entity event 4)
	FVector LastPos = FVector::ZeroVector; bool bLast = false; // position() after the previous tick
};

// Ports every client-side level.addParticle / addAlwaysVisibleParticle in tick()/aiStep()/baseTick()
// for projectile/item/vehicle/boss classes plus Entity/LivingEntity. Type = registry name w/o "minecraft:".
void MCEntityParticlesA_Tick(const FMCEntityRecord& E, const FString& Type, const FVector& Pos, const FVector& PosO, const FVector2f& Size, bool bSprintFlag, UMCConnection& C, FMCEntityParticlesA& St);