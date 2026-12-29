// A page with text boxes and buttons: the mouse presses them, Tab and the arrows go from one to the next, what is typed goes into the box that has the focus.
#pragma once
#include "CoreMinimal.h"
#include "Gui/MCEditBox.h"
#include "Gui/MCRowList.h"

struct FMCFormPage
{
	struct FPart { int32 Id = 0; FMCEditBox* Box = nullptr; FMCButton Button; }; // Button: where it is and what it says when the mouse rests on it, also for a box
	virtual ~FMCFormPage() {} virtual void Draw(FMCGuiList& L, int32 W, int32 H, int32 Mx, int32 My, double NowMs) = 0; virtual bool Click(double Mx, double My, bool bShift); virtual bool Key(int32 Vk, bool bShift, bool bCtrl); virtual void Char(TCHAR C); virtual void Wheel(double Mx, double My, double By);
protected:
	int32 GuiW = 0, GuiH = 0, Focus = -1; bool bKeys = false; // Focus: the Id of a part; bKeys: the keys chose it
	virtual TArray<FPart> Parts() = 0; virtual void Press(int32 Id, int32 By) = 0; virtual void Typed(int32 Id) { } virtual void Leave() = 0; virtual void EnterIn(int32 Id) { } virtual bool Turns(int32 Id) const { return false; } // By: 1, or -1 for backwards; EnterIn: Enter in a box; Turns: the wheel changes it
	FPart Button(int32 Id, const FString& Text, int32 X, int32 Y, int32 W, bool bActive = true, const FString& Tip = FString()) const; FPart Box(int32 Id, FMCEditBox& B, int32 X, int32 Y, int32 W) const; void DrawParts(FMCGuiList& L, int32 Mx, int32 My, double NowMs, bool bTips = true); static void Put(FMCEditBox& B, const FString& Text, int32 Most = 32); FMCEditBox* BoxOf(int32 Id);
};
struct FMCTabBar // the tabs at the top of a page
{
	int32 GuiW = 0, Num = 3; int32 All() const { return FMath::Min(400, GuiW) - 28; } int32 W() const { return (All() / Num + 1) / 2 * 2; } int32 X() const { return ((GuiW - All()) / 2 + 1) / 2 * 2; } int32 At(double Mx, double My) const { const int32 I = FMath::FloorToInt32((Mx - X()) / FMath::Max(1, W())); return My >= 0 && My < 24 && I >= 0 && I < Num ? I : -1; } void Draw(FMCGuiList& L, const TArray<FMCRichText>& Names, int32 On, int32 Mx, int32 My, double NowMs) const;
};
