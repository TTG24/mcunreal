// Sounds that go on: music, wind, minecarts, bees, portals.
#pragma once

#include "CoreMinimal.h"

class UMCConnection;
class UMCWorldManager;
class FJsonObject;
struct FMCEntityRecord;
struct FMCDice;

namespace MCSoundLoops
{
	void SyncEnvironment(const TSharedPtr<FJsonObject>& Raw); // dimension_types and biomes that the server sent with data (FMCEnvironment::SyncRegistries), attributes as in the registry entries
	void Tick(UMCConnection* C, UMCWorldManager* WM, bool bInPlay); // music always, the rest in play; before FMCSoundEngine::Tick
	void TickMusic(bool bInPlay);
	void EntityAdded(const FMCEntityRecord& E);                     // PostAddEntitySoundInstance: minecarts and bees
	void GuardianAttack(int32 Eid);
	void SnifferDig(int32 Eid);
	float Mood();
	void Reset();
	FString CurrentSong();
	void StopPlaying();
	void SetMusicFrequency();
	void MusicToastIfNeeded();
}
namespace MCBlockAmbience
{
	void Tick(UMCConnection& C, UMCWorldManager* WM, FMCDice& R);
}

FMCDice& MCSound_Random();                                     // the level's random
UMCConnection* MCSound_Connection();                                // null outside a world
bool MCSound_Entity(int32 Eid, FVector& Pos, FVector& Delta, bool& bSilent); // false = removed; knows the own player
bool MCParrot_IsParty(int32 Eid);
FString MCSound_Type(const FString& TypeName);                      // without "minecraft:"
