// Q92: the small turning mob inside spawners. Per-spawner spin/delay state replicates
// BaseSpawner.clientTick and TrialSpawner.tickClient; Emit draws the SpawnData.entity display
// entity into FMCItemMeshes relative to the block corner with the SpawnerRenderer pose stack.
#pragma once

#include "CoreMinimal.h"
#include "World/MCItemModels.h"

struct FNbtTag;

// BaseSpawner.java:49-53: spawnDelay defaults to 20 (DEFAULT_SPAWN_DELAY), spin and oSpin start at 0.
struct FMCSpinningMobSpin
{
	double Spin = 0.0, OSpin = 0.0;
	int32 SpawnDelay = 20;
};

// One client tick of the spin state. bTrial picks TrialSpawner.tickClient (TrialSpawner.java:250-257)
// over BaseSpawner.clientTick (BaseSpawner.java:75-92). bNearPlayer is isNearPlayer (BaseSpawner.java:71-73,
// :76); bHasDisplayMob is displayEntity != null (BaseSpawner.java:78) or state.hasSpinningMob
// (TrialSpawnerState.java:235-237, spinningMobSpeed >= 0). GameTime/NextMobSpawnsAt/SpinningMobSpeed
// only matter for the trial spawner (TrialSpawner.java:254-256).
void MCSpinningMob_Tick(FMCSpinningMobSpin& St, bool bTrial, bool bNearPlayer, bool bHasDisplayMob,
	int64 GameTime, int64 NextMobSpawnsAt, double SpinningMobSpeed);

// Draws the display entity of SpawnData.entity (bTrial: spawn_data, TrialSpawnerStateData.java:42) with
// FMCLivingVisual at the block corner: translate(0.5, 0.4, 0.5), rotate Y by the lerped spin * 10
// (TrialSpawnerRenderer.java:55), translate(0, -0.2, 0), rotate X -30, scale 0.53125 / max(width, height)
// above 1 (TrialSpawnerRenderer.java:56-60, SpawnerRenderer.java:58-63). Vertices are Unreal units
// relative to the block corner. False when the tag has no entity id or the type has no exported model.
bool MCSpinningMob_Emit(const FNbtTag& SpawnerNbt, bool bTrial, double Spin, double OSpin, float Partial,
	const FVector2D& Light, FMCItemMeshes& Out);