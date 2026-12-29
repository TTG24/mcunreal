// What the client remembers from tick to tick about the dragon, the wither, cubes, witches and raiders.
#pragma once
#include "CoreMinimal.h"
#include "Entity/MCMobMemory.h"

struct FMCMobStateF : FMCMobState
{
	static bool Handles(const FString& Type); // without "minecraft:"
	void Tick(const FMCEntityRecord& R, const FString& Type, bool bOnGround, const FVector& Moved, float WalkSpeed) override;
	void Extract(const FString& Type, float Partial, float Age, mcm::RenderState& S) const override;
private:
	struct FTrack { FVector Now = FVector::ZeroVector, Was = FVector::ZeroVector; void To(const FVector& P, bool bJump) { Was = bJump ? P : Now; Now = P; } FVector At(float T) const { return FMath::Lerp(Was, Now, (double)T); } };
	void Dragon(const FMCEntityRecord& R, const FVector& Moved); void Wither(const FMCEntityRecord& R);
	FMCSlide Flaps, Squish; FTrack Me, Crystal; mcm::RenderState::Sample Path[64]; int32 PathAt = -1, Phase = 10, Dying = 0, CrystalEid = 0, CrystalAge = 0; double EggDistance = 0; // the dragon; Path: height and turn of the last 64 ticks, its neck and tail follow them
	float HeadYaw[2] = {}, HeadPitch[2] = {}, Pull = 0; int32 Value = 0, Told = -2, Size = 1, Eid = 0; bool bHurt = false, bA = false, bB = false; // Pull: where a cube's shape is drawn to
};
