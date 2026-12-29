// Which sound the 26.4 client plays when: packets, the own player's steps/falls/hurt, predicted block and item use,
// entity loops, music and ambience. Playback itself is Sound/MCSoundEngine. Positions are Minecraft coordinates; names may
// carry "minecraft:". Other players and mobs are heard through the server's sound packets, as in vanilla. Game thread only.
#pragma once

#include "CoreMinimal.h"
#include "Sound/MCSoundEngine.h"

class UMCConnection;
struct FMCEntityRecord;

struct FMCBlockSounds
{
	float Volume = 1.0f, Pitch = 1.0f;
	FString Break, Step, Place, Hit, Fall; // empty = none
};
struct FMCBlockSoundState
{
	uint16 Set = 65535;
	uint8 Flags = 0;    // 1 inside step sound, 2 combination step sound, 4 crystal sound, 8 has animateTick
	uint8 FallKind = 0; // 0 normal, 1 hay/bed-like, 2 honey, 3 slime, 4 pointed tip up, 5 powder snow
	float FallReduction = 0.0f;
};
const FMCBlockSoundState& MCBlockSound_State(uint32 StateId);
const FMCBlockSounds& MCBlockSound_Set(uint32 StateId);

namespace MCSoundManager
{
	// --- the basic calls ---
	void Play(const FString& Event, EMCSoundSource Source, const FVector& Pos, float Volume = 1.0f, float Pitch = 1.0f, bool bDistanceDelay = false);
	void PlayPlayer(const FString& Event, float Volume = 1.0f, float Pitch = 1.0f);
	void PlayUi(const FString& Event = TEXT("ui.button.click"), float Pitch = 1.0f, float Volume = 0.25f);
	void PreviewVolume(const FString& Category, float Volume);
	void PlayOnEntity(int32 Eid, const FString& Event, EMCSoundSource Source, float Volume, float Pitch, int64 Seed); // EntityBoundSoundInstance

	// --- packets (Net/MCConnection.cpp) ---
	void OnServerSound(const FString& Event, int32 Source, double X, double Y, double Z, float Volume, float Pitch, int64 Seed);
	void OnLevelEvent(int32 Type, int32 Data, int32 X, int32 Y, int32 Z, bool bGlobal, uint32 StateAtPos);
	void OnBlockUpdate(int32 X, int32 Y, int32 Z, uint32 OldState, uint32 NewState); // finishes a placement of the own player
	void OnEntityAdded(const FMCEntityRecord& E);
	void OnEntityEvent(UMCConnection& C, int32 Eid, uint8 Event);
	void OnOwnHurt(const FString& DamageType);
	void OnTakeItem(const FMCEntityRecord* Item, bool bCollectorSilent);
	void OnGameEvent(int32 Type, float Param);

	// --- the own player's actions (Player/MCActions.cpp) ---
	void BlockBreak(const FIntVector& At, uint32 State);
	void BlockHit(const FIntVector& At, uint32 State);
	void PlayInHead(const FString& Event, float Volume, float Pitch);                       // from no direction
	void PlayFromAfar(const FString& Event, EMCSoundSource Source, const FVector& From, float Volume);
	void StartJukebox(const FIntVector& At, int32 SongId); void EndJukebox(const FIntVector& At);
	void BlockPlace(const FIntVector& At, uint32 State);
	bool BlockUse(const FIntVector& At, uint32 State);              // doors, buttons, levers ... that the client predicts
	void ExpectPlacement(const FIntVector& Clicked, int32 Face, const FString& Event = FString()); // Event: instead of the block's own place sound
	                                                                // a block item was used there; heard when the block appears

	// --- time ---
	void Tick(UMCConnection* C, bool bInPlay);                      // 20 Hz, after the physics tick
	void Frame(const FVector& Camera, float Yaw, float Pitch);      // every frame
	void StopAll();                                                 // leaving a world

	float Rand();                                                   // level.random.nextFloat()
	float RandPitch(float Range = 0.2f);                            // (nextFloat - nextFloat) * Range + 1
	EMCSoundSource SourceOf(const FString& EntityType);
}
