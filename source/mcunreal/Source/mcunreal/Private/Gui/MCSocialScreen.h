// The players of the server: who is here, whose messages are hidden, and the way to the page of one of them.
#pragma once
#include "CoreMinimal.h"
#include "Gui/MCEditBox.h"
#include "Gui/MCPlayerOptionsScreen.h"
#include "Gui/MCRowList.h"

struct FMCSocialScreen
{
	TSet<FGuid> Hidden, Blocked; FGuid LocalId; FMCPlayerOptionsScreen Options; TFunction<void()> OnClose; bool IsHidden(const FGuid& Id) const { return Hidden.Contains(Id); } // LocalId: the player's own, never in the list
	void Open(); void Escape(); void Draw(FMCGuiList& L, int32 W, int32 H, int32 Mx, int32 My, double NowMs); bool Click(double Mx, double My, int32 Button); void Wheel(double By); void Drag(double Mx, double My, double By); void Release() { Pane.bHeld = false; } bool Key(int32 Vk, bool bShift, bool bCtrl); void Char(TCHAR C);
private:
	enum { All, Muted, Shut, Pages }; struct FOne { FGuid Id; FString Name; bool bHat = true, bGone = false; }; int32 Page = All, GuiW = 0, GuiH = 0; bool bByName = false; FMCEditBox Search; FMCScrollPane Pane; TMap<FGuid, FString> Met; FGuid Chosen; TArray<FOne> Rows; // Met: who was here since the page was opened; Shut: blocked
	int32 X() const { return GuiW / 2 - 110; } int32 RowY(int32 I) const { return Pane.First() + 3 + I * 29; } TArray<FOne> Everyone(int32 Of) const; void Find(); void Turn(int32 To); int32 TabAt(double Mx, double My) const; int32 RowAt(double Mx, double My) const; void DrawTabs(FMCGuiList& L, int32 Mx, int32 My, double NowMs) const; void DrawRow(FMCGuiList& L, int32 I, bool bOver, bool bFace) const; FMCButton Sort() const;
};
