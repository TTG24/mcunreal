// Pages for own worlds that need work: from another version, broken, to be copied, upgraded or made anew. The work itself does a helper program.
#pragma once
#include "CoreMinimal.h"
#include "Gui/MCGuiOps.h"

struct FMCRecreateData // what a new world like an old one needs. Extra: the layers of a flat one ("...;biome"), or the only biome
{
	FString Name, Seed, GameMode, LevelType, Extra; int32 Difficulty = 2; bool bStructures = true, bBonusChest = false, bAllowCommands = false, bHardcore = false, bOldCustomized = false; TArray<FString> EnabledPacks, DisabledPacks; TMap<FString, FString> GameRules;
};
void MCWorldRepair_OpenWorld(const FString& Folder, TFunction<void(bool bSafe)> Load, TFunction<void()> Back); // asks whatever has to be asked before; Safe: without the player's data packs
void MCWorldRepair_Backup(const FString& Folder, TFunction<void(bool bOk)> Then); // a zip in backups/
void MCWorldRepair_Optimize(const FString& Folder, const FString& Name, bool bBackup, bool bErase, TFunction<void()> Done);
void MCWorldRepair_Recreate(const FString& Folder, TFunction<void(const FMCRecreateData*)> Then); // null: it cannot be read
void MCWorldRepair_Create(const FString& Folder, const TArray<FString>& Values, TFunction<void(bool bOk)> Then); // Values: name, game mode, difficulty, hardcore, commands, seed, structures, bonus chest, kind, biome, packs that are on, packs that are off

void MCWorldRepair_Confirm(const FMCRichText& Title, const FMCRichText& Text, const TCHAR* Yes, const TCHAR* No, TFunction<void(bool)> Then); void MCWorldRepair_Notice(const FMCRichText& Title, const FMCRichText& Text, const TCHAR* Ok, TFunction<void()> Then); void MCWorldRepair_AccessFailure(const FString& Folder); void MCWorldRepair_DeleteFailure(const FString& Folder);
bool MCWorldRepair_IsOpen(); bool MCWorldRepair_Busy(); void MCWorldRepair_Tick(); void MCWorldRepair_Shutdown(); // Busy: the helper works on a world, nothing else may
void MCWorldRepair_Draw(FMCGuiList& L, int32 W, int32 H, int32 Mx, int32 My, double Ms); bool MCWorldRepair_Click(int32 Mx, int32 My); void MCWorldRepair_Key(int32 Vk, bool bShift, bool bCtrl);

FMCRichText MCRichArgs(const TCHAR* Key, const TArray<FMCRichText>& Args, const FMCTextRun& Style = FMCTextRun()); // a text of the language file with others put in
void MCGui_TitleBackground(FMCGuiList& L, int32 From); // a page of the game over the title: its background becomes that of the menus
