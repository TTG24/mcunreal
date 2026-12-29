// What the client remembers from tick to tick about water animals, bats, allays, villagers and golems, to move them.
#pragma once
#include "CoreMinimal.h"
#include "Entity/MCMobMemory.h"

struct FMCMobStateD : FMCMobState
{
	static bool Handles(const FString& Type); // without "minecraft:"
	void Tick(const FMCEntityRecord& R, const FString& Type, bool bOnGround, const FVector& Moved, float WalkSpeed) override;
	void Extract(const FString& Type, float Partial, float Age, mcm::RenderState& S) const override;
private:
	FMCSlide Turns[3];                                       // squid: arms, tilt, spin; allay: holding, spinning
	float Beat = 0, BeatSpeed = 0, Spin = 0;               // squid: how far one stroke of the arms is, how fast, how fast it turns
	int32 Ticks = 0, Value = 0, Extra = 0, Countdown = 0;  // Value, Extra: what the server says (size, puff, pattern, copper state and age)
	bool bSeen = false, bFlag = false; TMCMoves<5> Moves;
};
