// What the client remembers from tick to tick about animals to ride: horses and their kin, llamas, camels, striders, happy ghasts; and about sniffers.
#pragma once
#include "CoreMinimal.h"
#include "Entity/MCMobMemory.h"

struct FMCMobStateC : FMCMobState
{
	static bool Handles(const FString& Type); // without "minecraft:"
	bool Stands() const override { return Moves.Clock[3].bOn; }
	void Tick(const FMCEntityRecord& R, const FString& Type, bool bOnGround, const FVector& Moved, float WalkSpeed) override;
	void Extract(const FString& Type, float Partial, float Age, mcm::RenderState& S) const override;
private:
	FMCSlide Eats, Rears, Chews; TMCMoves<7> Moves; mcm::AnimClock Fidgets; int32 Ticks = 0, Variant = 0, Tail = 0, Rests = 0, Waits = 0; bool bRidden = false, bFlag = false, bDashed = false, bSeen = false; // Rests: until a camel can dash again; Waits: until it moves an ear
};
