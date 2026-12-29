// Client world level events: c264/net/minecraft/client/renderer/LevelEventHandler.java (levelEvent + globalLevelEvent,
// every case) turned into plain actions the orchestrator consumes (sound manager plays Sound/GlobalSound/Jukebox,
// particle engine spawns Particle by Name, BlockBreak carries the block state id from ClientboundLevelEventPacket data).
// Constants: m264/world/level/block/LevelEvent.java:13-105. Sound names: m264/sounds/SoundEvents.java. Particle names:
// m264/core/particles/ParticleTypes.java. Positions/velocities are Minecraft block coordinates (1.0 = 1 block).
#pragma once

#include "CoreMinimal.h"

struct FMCLevelAction
{
	enum class EKind : uint8 { Sound, Particle, BlockBreak, GlobalSound, Jukebox, JukeboxStop };
	EKind Kind;
	FString Name;        // sound event id / particle id / item id for ITEM particles; empty for BlockBreak
	FVector Pos, Vel;    // spawn position and velocity (block coords)
	float Volume = 1.0f, Pitch = 1.0f;
	int32 State = 0;     // BlockBreak: block state id (Block.stateById input); Jukebox: jukebox song network id
	FString Extra;       // per-particle options the struct has no field for (color, rotation, dist, delay, ...)
};

// levelEvent switch, LevelEventHandler.java:87-588. Random calls happen in source order: NextDouble = random.nextFloat()/
// nextDouble() ([0,1), nextInt(n) = (int32)(NextDouble()*n)), NextGaussian = random.nextGaussian().
void MCLevelEvent_Run(int32 Type, const FIntVector& Pos, int32 Data, TFunctionRef<double()> NextDouble, TFunctionRef<double()> NextGaussian, TArray<FMCLevelAction>& Out);

// globalLevelEvent switch, LevelEventHandler.java:67-85 (cases 1023/1028/1038 only).
void MCLevelEvent_GlobalRun(int32 Type, const FIntVector& Pos, TArray<FMCLevelAction>& Out);