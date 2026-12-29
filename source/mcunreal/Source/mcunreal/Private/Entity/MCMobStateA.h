// What the client remembers from tick to tick about farm animals, wolves, cats, foxes and rabbits.
#pragma once
#include "CoreMinimal.h"
#include "Entity/MCMobMemory.h"

struct FMCMobStateA : FMCMobState
{
	static bool Handles(const FString& Type); // without "minecraft:"
	void Tick(const FMCEntityRecord& R, const FString& Type, bool bOnGround, const FVector& Moved, float WalkSpeed) override;
	void Extract(const FString& Type, float Partial, float Age, mcm::RenderState& S) const override;
private:
	FMCSlide T[3]; mcm::AnimClock Hops, Tilts;                                                              // what each means stands where it is used
	int32 Ticks = 0, Variant = 0, Flags = 0, Count = 0, Span = 0, Collar = -1; float Beat = 1, Health = 0; bool bA = false, bB = false, bShakes = false;
};
