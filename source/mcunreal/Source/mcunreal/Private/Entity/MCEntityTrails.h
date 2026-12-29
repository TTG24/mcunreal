// What creatures and things leave behind while they are there: bubbles, smoke, dust, sparks. Once a tick for every entity.
#pragma once
#include "CoreMinimal.h"

struct FMCEntityRecord;
class UMCConnection;

struct FMCTrailMemory // of one entity, between ticks
{
	int32 Age = 0, Phase = -1, PhaseAge = 0, Count = 0, Fuse = -1; float Shake = -1; // Phase: pose or state it is in, PhaseAge: ticks since then; Count: whatever the kind counts; Shake: a wet dog, below 0 not
	bool bWet = false, bSoaked = false, bStood = false, bBegan = false; FVector Was = FVector::ZeroVector;
};
namespace MCEntityTrails
{
	void Tick(const FMCEntityRecord& E, const FString& Type, const FVector2f& Size, bool bSprints, UMCConnection& C, FMCTrailMemory& M);
	void Effects(const FMCEntityRecord& E, const FVector& Pos, const FVector2f& Size); // the swirls of potion effects
	void OwnTick(UMCConnection& C);                                                     // those of the player
	void Crumbs(const FVector& Feet, float Eye, float Yaw, float Pitch, int32 ItemId, int32 Count); // of an item that is eaten or breaks, before the face
	void OwnCrumbs(int32 ItemId, int32 Count);
}
