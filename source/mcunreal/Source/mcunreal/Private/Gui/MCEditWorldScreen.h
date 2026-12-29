// What one can do with an own world, and the question before it is changed for good.
#pragma once
#include "CoreMinimal.h"
#include "Gui/MCEditBox.h"
#include "Gui/MCGuiOps.h"
#include "Gui/MCWidgets.h"
#include "Templates/Function.h"

struct FMCEditWorldScreen
{
	FString Folder; FMCEditBox NameBox; int32 GuiW = 0, GuiH = 0; TFunction<void()> ResetIconAction, OpenFolderAction, BackupAction, OpenBackupFolderAction, OptimizeAction, CancelAction; TFunction<void(const FString&)> SaveAction; TFunction<bool()> HasIcon;
	void Open(const FString& InFolder, const FString& Name); void Draw(FMCGuiList& L, int32 Mx, int32 My, double NowMs); bool Click(int32 Mx, int32 My); bool Key(int32 Vk, bool bShift, bool bCtrl); void Char(TCHAR C) { if (!Focused) NameBox.Char(C); } void Wheel(double) {}
private:
	enum { Name, Icon, World, Backup, Backups, Optimize, Save, Cancel, Num }; int32 Focused = Name; bool bKeyboard = false, bIcon = true; FMCButton Button(int32 I) const; void Press(int32 I); FIntPoint Corner() const { return FIntPoint((GuiW - 200) / 2, (GuiH - 234) / 2); }
};
struct FMCBackupConfirmScreen
{
	FMCRichText Title, Description, Confirmation; bool bShowCheckbox = true, bEraseSelected = false; int32 GuiW = 0, GuiH = 0; TFunction<void()> CancelAction; TFunction<void(bool bBackup, bool bErase)> ProceedAction;
	void Open(int32 W, int32 H, const FMCRichText& InTitle, const FMCRichText& InDesc, const FMCRichText& InConfirm, bool bPrompt); void Draw(FMCGuiList& L, int32 Mx, int32 My, double NowMs); bool Click(int32 Mx, int32 My); bool Key(int32 Vk, bool bShift, bool bCtrl); void Char(TCHAR) {} void Wheel(double) {}
private:
	enum { Erase, Backup, Skip, Cancel, Num }; int32 Focused = -1; bool bKeyboard = false; TArray<FMCRichText> Lines() const; FMCButton Item(int32 I) const; void Press(int32 I);
};
