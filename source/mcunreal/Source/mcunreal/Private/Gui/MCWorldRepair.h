// MCWorldRepair.h - opening, backing up, upgrading, optimizing and recovering the player's worlds: WorldOpenFlows.java, OptimizeWorldScreen.java, RecoverWorldDataScreen.java,
// FileFixerProgressScreen.java, FileFixerAbortedScreen.java and the backup of EditWorldScreen.java. The bundled server refuses --forceUpgrade in this version, so the work is done by Java's own
// classes out of the server's jar in a helper process (the Java source is in the .cpp). It takes the world's session lock, so it never works on an open world; nothing here deletes a world.
#pragma once

#include "CoreMinimal.h"
#include "Gui/MCGuiOps.h"

// openWorld: reads the world, asks for recovery, backup and upgrade as Java does, then DoLoad(bSafeMode). OnCancel = where the player came from.
void MCWorldRepair_OpenWorld(const FString& Folder, TFunction<void(bool)> DoLoad, TFunction<void()> OnCancel);
void MCWorldRepair_Backup(const FString& Folder, TFunction<void(bool)> Done); // makeBackupAndShowToast: the zip in backups/, the waiting screen and the toast
void MCWorldRepair_Optimize(const FString& Folder, const FString& Name, bool bBackup, bool bErase, TFunction<void()> Done); // Done = returnToScreen

struct FMCRecreateData // recreateWorldData
{
	FString Name, Seed, GameMode, LevelType, Extra; // Extra: the flat layers ("...;biome") or the single biome
	bool bStructures = true, bBonusChest = false, bAllowCommands = false, bHardcore = false, bOldCustomized = false; int32 Difficulty = 2;
	TArray<FString> EnabledPacks, DisabledPacks; TMap<FString, FString> GameRules;
};
void MCWorldRepair_Recreate(const FString& Folder, TFunction<void(const FMCRecreateData*)> Done); // null = it could not be read
void MCWorldRepair_Create(const FString& Folder, const TArray<FString>& Values, TFunction<void(bool)> Done); // level.dat and generator settings of a new world: name, game mode, difficulty, hardcore, commands, seed, structures, bonus chest, preset, biome, enabled packs, disabled packs

void MCWorldRepair_Confirm(const FMCRichText& Title, const FMCRichText& Text, const TCHAR* Yes, const TCHAR* No, TFunction<void(bool)> Done); // a ConfirmScreen over the menu
void MCWorldRepair_Notice(const FMCRichText& Title, const FMCRichText& Text, const TCHAR* Ok, TFunction<void()> Done); // an AlertScreen over the menu
void MCWorldRepair_AccessFailure(const FString& Folder); // SystemToast.onWorldAccessFailure
void MCWorldRepair_DeleteFailure(const FString& Folder); // SystemToast.onWorldDeleteFailure

bool MCWorldRepair_IsOpen();
bool MCWorldRepair_Busy(); // the helper works on a world: no other change may start
void MCWorldRepair_Draw(FMCGuiList& L, int32 GuiW, int32 GuiH, int32 Mx, int32 My, double NowMs); // with its background
bool MCWorldRepair_Click(int32 Mx, int32 My);
void MCWorldRepair_Key(int32 Vk, bool bShift, bool bCtrl); // Vk as MCMenu_Vk
void MCWorldRepair_Tick();
void MCWorldRepair_Shutdown(); // the game ends: a running upgrade is cancelled the clean way

FMCRichText MCRichArgs(const TCHAR* Key, const TArray<FMCRichText>& Args, const FMCTextRun& Style = FMCTextRun()); // Component.translatable(key, args) with styled arguments
void MCGui_TitleBackground(FMCGuiList& L, int32 From); // the shared screens drawn before a world is open
