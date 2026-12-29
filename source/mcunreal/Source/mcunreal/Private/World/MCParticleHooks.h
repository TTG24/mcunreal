// Where the client's events turn into particles: LevelEventHandler, handleEntityEvent, item use, lookups the block particles need.
#pragma once

#include "CoreMinimal.h"

class UMCConnection;
struct FMCLevelAction;
struct FMCEntityRecord;

namespace MCParticleHooks
{
	bool LevelEvent(int32 Type, const FIntVector& At, int32 Data, uint32 StateAtPos); // events that need the world; true = the Particle actions of MCLevelEvent_Run are not to be used
	void LevelParticle(int32 Type, const FMCLevelAction& A, const FIntVector& At, uint32 StateAtPos);
	void EntityEvent(UMCConnection& C, int32 Eid, uint8 Event);
	void ItemParticles(const FVector& Feet, float EyeHeight, float YRot, float XRot, int32 ItemId, int32 Count); // LivingEntity.spawnItemParticles
	void OwnItemParticles(int32 ItemId, int32 Count);
	void OwnTick(UMCConnection& C);                                                                              // effect particles of the own player
	void EffectParticles(const FMCEntityRecord& E, const FVector& Pos, float Width, float Height);        // LivingEntity.tickEffects
}

const FString& MCHeldItemName(); // main hand of the own player, "" when empty
bool MCParticlePlayer(UMCConnection& C, const TArray<int32>& Uuid, FVector& Feet); // a player in sight by UUID (four ints)
