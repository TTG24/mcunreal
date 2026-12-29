// What the client remembers from tick to tick about bees, parrots, turtles, pandas, polar bears, goats, frogs, axolotls and armadillos.
#pragma once
#include "CoreMinimal.h"
#include "Entity/MCMobMemory.h"

struct FMCMobStateB : FMCMobState
{
	static bool Handles(const FString& Type); // without "minecraft:"
	void Tick(const FMCEntityRecord& R, const FString& Type, bool bOnGround, const FVector& Moved, float WalkSpeed) override;
	void Extract(const FString& Type, float Partial, float Age, mcm::RenderState& S) const override;
	bool Stands() const override { return Moves.On == 0; }
private:
	FMCSlide T[4]; TMCMoves<7> Moves; mcm::AnimClock Floats; // what each means stands where it is used
	int32 Ticks = 0, Variant = 0, Flags = 0, Count = 0, State = 0; float Beat = 1, Yaw = 0, Pitch = 0; bool bGround = false, bWet = false, bA = false, bB = false;
};
