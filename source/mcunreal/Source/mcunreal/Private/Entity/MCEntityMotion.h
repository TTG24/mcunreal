// How dropped items, lit TNT, falling blocks, experience and striders in lava move between two messages of the server.
#pragma once
#include "CoreMinimal.h"
#include "Entity/MCEntityStore.h"
#include "Player/MCBody.h"
#include "Templates/Function.h"

struct FMCEntityMotion // what is remembered from tick to tick
{
	int32 TickCount = 0; FMCMover Mover; double Gravity = 0.04; bool bHorizontalCollision = false, bFirstTick = true;
};
bool MCEntityMotion_Handles(const FString& Type);
void MCEntityMotion_Tick(FMCEntityRecord& E, FMCEntityMotion& M, const FMCPhysWorld& World, TFunctionRef<double()> Chance, TFunctionRef<double()> Bell, const FVector* PlayerEye = nullptr); // PlayerEye: where experience flies to
void MCMotion_Move(FMCEntityRecord& E, FMCEntityMotion& M, const FMCPhysWorld& World, FVector2f Size);                    // by its own speed, until something stops it
void MCMotion_UpdateFluids(const FMCPhysWorld& World, const FVector& Pos, float Width, float Height, FMCMotionFluid& Water, FMCMotionFluid& Lava, float EyeHeight = 0);
