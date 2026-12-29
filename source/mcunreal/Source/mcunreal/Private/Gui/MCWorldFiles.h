// The folders with the player's own worlds.
#pragma once
#include "CoreMinimal.h"
#include "Gui/MCWorldListScreen.h"

namespace MCWorldFiles
{
	FString Root(); FString Dir(const FString& Folder); // all worlds; one of them
	bool Read(const FString& Folder, FMCWorldListScreen::FEntry& Out); // false: its level.dat cannot be read
	bool All(TArray<FMCWorldListScreen::FEntry>& Out); // the one played last comes first; false: the folder cannot be read
	bool InUse(const FString& Folder); // a server or another program has it open
	bool Rename(const FString& Folder, const FString& Name); bool Delete(const FString& Folder);
	void CopyInto(const FString& From, const FString& To); // everything in the folder From
}
bool MCWorld_AllowCommands(const FString& Dir); void MCWorld_SetAllowCommands(const FString& Dir, bool bAllowed); // may the player use commands in this world
