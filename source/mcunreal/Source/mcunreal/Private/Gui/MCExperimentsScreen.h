// Features that Minecraft is still trying out: the page that turns them on, the warning before a world with them, and what stands behind it.
#pragma once
#include "CoreMinimal.h"
#include "Gui/MCRowList.h"

struct FMCExpPack { FString Id, Title, Description, MissingFlags; bool bSelected = false; }; // MissingFlags: what it needs that is still being tried out
struct FMCExperimentsScreen
{
	TFunction<void(const TArray<FMCExpPack>&)> OnDone; TFunction<void()> OnCancel; void Open(const TArray<FMCExpPack>& Packs); void Draw(FMCGuiList& L, int32 W, int32 H, int32 Mx, int32 My, double NowMs); bool Click(double Mx, double My); bool Key(int32 Vk, bool bShift, bool bCtrl, FString& Clip); void Char(TCHAR) { } void Drag(double My, double By) { Pane.Drag(My, By); } void Release() { Pane.bHeld = false; } void Wheel(double By) { Pane.Wheel(By); }
private:
	TArray<FMCExpPack> All; FMCScrollPane Pane; int32 Focus = -1, SwitchX = 0, GuiW = 0, GuiH = 0; TArray<FMCButton> Buttons() const; void Press(int32 Id); // the buttons: one for each pack, then Done and Cancel
};
struct FMCConfirmExperimentsScreen
{
	TFunction<void(bool)> OnResult; TFunction<void()> OnDetails; void Open(const TArray<FMCExpPack>&) { Focus = -1; } void Draw(FMCGuiList& L, int32 W, int32 H, int32 Mx, int32 My, double NowMs); bool Click(double Mx, double My); void Wheel(double) { } bool Key(int32 Vk, bool bShift, bool bCtrl, FString& Clip); void Char(TCHAR) { }
private:
	enum { Details, Proceed, Back, Many }; int32 Focus = -1; TArray<FMCButton> Row; void Press(int32 Id);
};
struct FMCConfirmDetailsScreen
{
	TFunction<void()> OnBack; void Open(const TArray<FMCExpPack>& Packs); void Draw(FMCGuiList& L, int32 W, int32 H, int32 Mx, int32 My, double NowMs); bool Click(double Mx, double My); void Wheel(double By) { List.Wheel(By); } bool Key(int32 Vk, bool bShift, bool bCtrl, FString& Clip); void Char(TCHAR) { }
private:
	TArray<FMCExpPack> All; FMCRowList List; FMCButton Back; int32 Row = -1; bool bOnList = false, bOnBack = false;
};
