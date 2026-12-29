// The rules of a world: for one that is being made, and for the one that is played.
#pragma once
#include "CoreMinimal.h"
#include "Gui/MCEditBox.h"
#include "Gui/MCRowList.h"

struct FMCGameRulesScreen
{
	bool bMinecartImprovements = false; TFunction<void(const TMap<FString, FString>&)> OnDone; TFunction<void()> OnCancel; void Open(bool bInWorld); void Values(const TMap<FString, FString>& FromServer); void Preset(const TMap<FString, FString>& Changed); bool HasPendingChanges() const { return Changes().Num() > 0; }
	void Draw(FMCGuiList& L, int32 W, int32 H, int32 Mx, int32 My, double NowMs); bool Click(double Mx, double My); bool Key(int32 Vk, bool bShift, bool bCtrl, FString& Clip); void Char(TCHAR C); void Drag(double My, double By) { List.Drag(My, By); } void Release() { List.bHeld = false; } void Wheel(double By) { List.Wheel(By); }
private:
	enum { Nothing = -1, Typing = -2, Done = -3, Cancel = -4 }; struct FRow { int32 Rule = -1, Group = 0; }; struct FValue { FString Now, Before; FMCEditBox Box; bool bWrong = false, bThere = true; }; // a row is a rule or the heading of a group
	TArray<FValue> All; TArray<FRow> Rows; FMCEditBox Search; FMCRowList List; int32 Focus = Typing; bool bPlayed = false, bWaits = false; // Focus: a row or one of the four above
	TMap<FString, FString> Changes() const; TArray<FMCButton> Buttons() const; void Find(); void Press(int32 Id); void Type(TFunctionRef<void(FMCEditBox&)> Do); void Tip(FMCGuiList& L, int32 Rule, int32 W, int32 H, int32 Mx, int32 My) const; void Waits(FMCGuiList& L, int32 W, int32 H, double NowMs) const;
};
