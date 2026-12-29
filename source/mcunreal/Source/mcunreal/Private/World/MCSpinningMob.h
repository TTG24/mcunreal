// The small creature that turns inside a spawner.
#pragma once
#include "CoreMinimal.h"
#include "World/MCItemModels.h"

struct FNbtTag;
struct FMCSpinningMobSpin { double Spin = 0, OSpin = 0; int32 SpawnDelay = 20; };
void MCSpinningMob_Tick(FMCSpinningMobSpin& St, bool bTrial, bool bNearPlayer, bool bHasDisplayMob, int64 GameTime, int64 NextMobSpawnsAt, double SpinningMobSpeed);
bool MCSpinningMob_Emit(const FNbtTag& SpawnerNbt, bool bTrial, double Spin, double OSpin, float Partial, const FVector2D& Light, FMCItemMeshes& Out);
