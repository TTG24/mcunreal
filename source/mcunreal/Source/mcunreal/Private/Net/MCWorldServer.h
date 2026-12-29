// The server program behind the player's own worlds: it is started with a world, and stopped when the world is left.
#pragma once
#include "CoreMinimal.h"

struct FMCWorldStart // a world to open; the empty ones are left as the world has them
{
	FString Folder, Name, Seed, Mode, Difficulty, Type, Generator; int32 Hardcore = -1, Structures = -1; bool bChest = false, bSafe = false; TArray<FString> PacksOn, PacksOff; TMap<FString, FString> Rules; // Generator: the line of a flat world; bSafe: without the world's own data packs
};
void MCWorldServer_Start(const FMCWorldStart& What); void MCWorldServer_Tick(); void MCWorldServer_Kill(); // Kill waits until the world is saved
bool MCMenu_OwnServerRunning(); void MCMenu_StopOwnServer(); bool MCMenu_OwnServerEnd(int32& OutCode, FString& OutLog); // OwnServerEnd: true once it has ended
bool MCMenu_ServerFiles(FString& OutJava, FString& OutClasspath); // what is needed to run it
void MCWorldServer_DrawLoading(struct FMCGuiList& L, int32 GuiW, int32 GuiH, double NowMs); void MCWorldServer_TickLoading(); extern FString GMCMenuJoinFolder; // JoinFolder: the world that is being played
