// Shows a page of the server, and the one that waits for its answer.
#pragma once
#include "CoreMinimal.h"
#include "Gui/MCConfirmScreens.h"
#include "Gui/MCEditBox.h"
#include "Gui/MCMultiLineBox.h"
#include "Net/MCDialog.h"
#include "Templates/Function.h"

struct FMCTextActs;
struct FMCDialogScreen
{
	FMCDialogData Data; bool bWarns = false; TFunction<void(const FString&)> RunCommand, OpenUrl; TFunction<void(const FString& Id, const FNbtTag* Tag)> SendCustom; TFunction<void(const FNbtTag&)> OpenDialog; TFunction<void()> Leave, Wait, Disconnect, Stays; // bWarns: the page that says it comes from the server, not from the game; Stays: one came back from there
	void Open(FMCDialogData In, const TArray<FMCDialogButton>& Links); void Draw(FMCGuiList& L, int32 W, int32 H, int32 Mx, int32 My, double NowMs); bool Click(int32 Mx, int32 My, bool bShift); void Wheel(double Mx, double My, double By); void Drag(double Mx); void Release(); void Key(int32 Vk, bool bShift, bool bCtrl); void Char(TCHAR C);
private:
	struct FRow { FMCEditBox Line; FMCMultiLineBox Lines; FMCSlider Slide; TArray<FMCRichText> Said; FIntRect At; FIntPoint Text; bool bOn = false, bPrivate = false; int32 Chosen = 0; }; // Said, Text: the lines that are read, and where they stand; Links: what they do when clicked
	TArray<FRow> Rows; TArray<FMCButton> Buttons; FMCConfirmScreen Warning; FMCFocusNav Nav; FIntRect Pane; FIntPoint Sign; int32 GuiW = 0, GuiH = 0, BodyH = 0; double Scroll = 0; bool bKeys = false; // Nav: the sign, the rows, the buttons; Buttons: first the grid, then the foot
	void Lay(); void Run(FMCAction Act, FMCDialogData::EAfter After); void Press(int32 Stop, bool bShift); FString Value(int32 I, FNbtTag& Tag) const; float Number(int32 I) const; void Label(int32 I); void Focus(int32 Stop); void Look(int32 I, const FString& Was); TSharedPtr<const FMCTextActs> LinkAt(int32 I, double Mx, double My) const; const FMCDialogButton& Of(int32 Button) const { return Button < Data.Grid.Num() ? Data.Grid[Button] : Data.Foot[Button - Data.Grid.Num()]; }
};
struct FMCWaitScreen : FMCNotice // after five seconds one may go back
{
	TFunction<void()> Leave; void Begin() { Ticks = 0; Title = Say(TEXT("gui.waitingForResponse.title")); } void Tick() { ++Ticks; }
protected:
	int32 Ticks = 0; int32 Left() const { return FMath::Max(0, 5 - Ticks / 20); } virtual void Choices(TArray<FChoice>& Out) const override; virtual void Place(FPlan& P, int32) const override { P.TitleY = 12; P.ButtonY = FMath::Min(63, GuiH - 20); } virtual bool Escape() override { if (Left()) return false; if (Leave) Leave(); return true; }
};
