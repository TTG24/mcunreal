// MCAim.h: what the player looks at.
#pragma once
#include "CoreMinimal.h"
#include "Player/MCBlockInteractor.h"

class UMCConnection;
struct FMCAim
{
	int32 Eid = -1; FString Type; FVector Point = FVector::ZeroVector, Feet = FVector::ZeroVector; FMCBlockHit Block; // an entity, where it was hit and where it stands; or a block
	FIntVector Cell() const { return FIntVector(Block.PosX, Block.PosY, Block.PosZ); }
};
FVector MCAim_Way(float Yaw, float Pitch);
FMCAim MCAim_From(const UMCConnection& C, const FVector& Eye, const FVector& Way);
int32 MCAim_Fluid(const UMCConnection& C, const FVector& Eye, const FVector& Way, double Range, FIntVector& Where); // the first full water (1) or lava (2) before any block, 0 none
bool MCAct_WithinBorder(int32 X, int32 Y, int32 Z);
int32 MCAct_LookedAtEntity(const UMCConnection& C, const FVector& Eye, const FVector& Way); // -1 none
bool MCAct_CollidesWithState(uint32 State, const FIntVector& At, const FBox3d& Box);        // the player as they stand now could not be in this block
