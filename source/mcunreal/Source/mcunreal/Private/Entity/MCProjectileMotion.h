// How arrows, thrown things, fireballs, rockets and the like fly between two messages of the server.
#pragma once
#include "CoreMinimal.h"
#include "Entity/MCEntityMotion.h"
#include "Templates/Function.h"

bool MCProjectileMotion_Handles(const FString& Type);
void MCProjectileMotion_Tick(FMCEntityRecord& E, FMCEntityMotion& M, const FMCPhysWorld& World, TFunctionRef<double()> Chance, TFunctionRef<double()> Bell, const FVector* PlayerEye = nullptr); // PlayerEye: where a loyal trident returns to
bool MCProjectileMotion_Hit(int32 Eid); // it met something in its last tick
void MCProjectileMotion_Forget(int32 Eid);
