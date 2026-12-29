// What the client remembers from tick to tick about monsters: who is about to turn into another, how far a creeper has swollen, when a hoglin strikes.
#pragma once
#include "CoreMinimal.h"
#include "Entity/MCMobMemory.h"

struct FMCMobStateE : FMCMobState
{
	static bool Handles(const FString& Type); // without "minecraft:"
	void Tick(const FMCEntityRecord& R, const FString& Type, bool bOnGround, const FVector& Moved, float WalkSpeed) override;
	void Extract(const FString& Type, float Partial, float Age, mcm::RenderState& S) const override;
private:
	FMCSlide Swells; int32 Strike = 0; bool bTurns = false, bA = false, bB = false; // bTurns: shakes, since it becomes another creature
};
