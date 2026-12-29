// Sounds that live over time: loops tied to entities, music, biome / underwater / bubble ambience (MCSoundLoops.cpp) and
// Block.animateTick sounds around the player (MCBlockAmbience.cpp). Used by MCSoundManager only.
#pragma once

#include "CoreMinimal.h"

class UMCConnection;
class UMCWorldManager;
class FJsonObject;
struct FMCEntityRecord;
struct FMCWeaRandom;

namespace MCSoundLoops
{
	void SyncEnvironment(const TSharedPtr<FJsonObject>& Raw); // dimension_types and biomes that the server sent with data (FMCEnvironment::SyncRegistries), attributes as in the registry entries
	void Tick(UMCConnection* C, UMCWorldManager* WM, bool bInPlay); // music always, the rest in play; before FMCSoundEngine::Tick
	void TickMusic(bool bInPlay); // MusicManager.tick also runs while the game is paused
	void EntityAdded(const FMCEntityRecord& E);                     // PostAddEntitySoundInstance: minecarts and bees
	void GuardianAttack(int32 Eid);
	void SnifferDig(int32 Eid);
	float Mood(); // LocalPlayer.getCurrentMood
	void Reset();
	FString CurrentSong();       // MusicManager.getCurrentMusicTranslationKey (MusicManager.java:147-149), e.g. "music.menu"; empty when no song plays
	void StopPlaying();          // MusicManager.stopPlaying (MusicManager.java:102-110): stop the current song, hide the toast, nextSongDelay = getNextSongDelay(situational) + 100; called on respawn dimension change (ClientPacketListener.handleRespawn :1221-1223)
	void SetMusicFrequency();    // MusicManager.setMinutesBetweenSongs (MusicManager.java:151-154): nextSongDelay = getNextSongDelay(situational), called from the musicFrequency option callback (Options.java:995)
	void MusicToastIfNeeded();   // MusicManager.showNowPlayingToastIfNeeded (MusicManager.java:89-94), called from the master/music slider change (Options.java:1358-1359)
}
namespace MCBlockAmbience
{
	void Tick(UMCConnection& C, UMCWorldManager* WM, FMCWeaRandom& R); // ClientLevel.animateTick, sounds only
}

FMCWeaRandom& MCSound_Random();                                     // the level's random
UMCConnection* MCSound_Connection();                                // null outside a world
bool MCSound_Entity(int32 Eid, FVector& Pos, FVector& Delta, bool& bSilent); // false = removed; knows the own player
bool MCParrot_IsParty(int32 Eid);                                    // Parrot.isPartyParrot: a jukebox plays within 3.46 blocks (MCSoundManager.cpp)
FString MCSound_Type(const FString& TypeName);                      // without "minecraft:"
