// Starts right into a world or onto a server, when the launcher asks for it.
#pragma once

#include "CoreMinimal.h"

bool MCQuickPlay_IsEnabled();  // one of the three was given
void MCQuickPlay_Connect();
bool MCQuickPlay_IsJoining();
void MCQuickPlay_JoinOver();

enum class EMCQuickPlayType : uint8 { Singleplayer, Multiplayer, Realms };
void MCQuickPlayLog_SetWorldData(EMCQuickPlayType Type, const FString& Id, const FString& Name); // when a join starts
void MCQuickPlayLog_Login(int32 GameMode); // QuickPlayLog.log, at the login into the world; only writes with -quickPlayPath
