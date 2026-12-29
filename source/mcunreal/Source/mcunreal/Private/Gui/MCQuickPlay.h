// MCQuickPlay.h - joining straight from the command line (QuickPlay.java, Main.getQuickPlayVariant) and the log of the last played world (QuickPlayLog.java).
//   -quickPlaySingleplayer[=<world folder>]   the newest world without a name
//   -quickPlayMultiplayer=<host[:port]>       -quickPlayRealms=<realm id>       -quickPlayPath=<file for the log, relative to the Saved folder>
// The Java spelling (--name value) works as well.
#pragma once

#include "CoreMinimal.h"

bool MCQuickPlay_IsEnabled();  // one of the three was given
void MCQuickPlay_Connect();    // QuickPlay.connect, instead of the first title screen
bool MCQuickPlay_IsJoining();  // the running join came from here: a failure is titled quickplay.error.title (ConnectScreen.startConnecting)
void MCQuickPlay_JoinOver();

enum class EMCQuickPlayType : uint8 { Singleplayer, Multiplayer, Realms };
void MCQuickPlayLog_SetWorldData(EMCQuickPlayType Type, const FString& Id, const FString& Name); // when a join starts
void MCQuickPlayLog_Login(int32 GameMode); // QuickPlayLog.log, at the login into the world; only writes with -quickPlayPath
