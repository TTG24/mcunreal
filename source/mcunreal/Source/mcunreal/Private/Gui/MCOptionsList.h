// The settings on a page: rows with one or two of them, headings between. A setting is a button that goes through its values, or a slider.
#pragma once
#include "CoreMinimal.h"
#include "Gui/MCGuiOps.h"
#include "Gui/MCRowList.h"

struct FMCOption;
struct FMCOptionsList
{
	struct FRow { FString Left, Right, Header; bool bBig = false; }; struct FOwn { FString Text, Tip; bool bActive = true; double Slider = -1; }; // FOwn: something that is no setting, its name begins with @; Slider: where it stands, -1: a button
	struct FCell { FString Key; FMCOption* Option = nullptr; const FOwn* Own = nullptr; int32 X = 0, Y = 0, W = 0; bool bActive = true, bCycle = true; bool Has(int32 Mx, int32 My) const { return Mx >= X && My >= Y && Mx < X + W && My < Y + 20; } };
	TArray<FRow> Rows; TMap<FString, FOwn> Others; TFunction<void(const FString&)> OnChanged, OnPress; TFunction<void(double)> OnSlide; FString FocusKey; bool bHighContrastAvailable = true, bFocusArmed = false; // FocusKey: what the keys have chosen; bFocusArmed: and left and right move it
	void Layout(int32 W, int32 H) { GuiW = W; Pane.BarAt = W / 2 + 163; Pane.Fit(0, 33, W, H - 66, High()); } void Draw(FMCGuiList& L, int32 Mx, int32 My, double NowMs); void DrawCell(FMCGuiList& L, const FCell& C, int32 Mx, int32 My, double NowMs) const; bool Click(int32 Mx, int32 My, bool bShift); void Press(const FCell& C, int32 Mx, int32 By); void Step(const FCell& C, int32 By); void Drag(int32 Mx, int32 My, double By); void Letgo() { Pane.bHeld = false; Held.Key.Empty(); } void Release(); void Wheel(double By, int32 Mx, int32 My); void Show(const FCell& C) { Pane.Show(C.Y - 2, 25, 2); }
	double GetScroll() const { return Pane.At; } void SetScroll(double To) { Pane.At = FMath::Max(0.0, To); } bool Over(int32 My) const { return My >= Pane.Y && My < Pane.Y + Pane.H; } TArray<FCell> Cells() const; FCell Cell(const FString& Key, int32 X, int32 Y, int32 W) const;
private:
	int32 GuiW = 0; FMCScrollPane Pane; FCell Held; int32 RowHigh(int32 I) const { return Rows[I].Header.IsEmpty() ? 25 : I ? 36 : 18; } int32 High() const { int32 H = 4; for (int32 I = 0; I < Rows.Num(); ++I) H += RowHigh(I); return H; } void Slide(const FCell& C, int32 Mx);
};
FString MCGenericLabel(const FString& Name, const FString& Value); FString MCOptionValueText(const FMCOption& O);
double MCOptionToSlider(const FMCOption& O); double MCOptionFromSlider(const FMCOption& O, double Slider); bool MCOptionStep(const FMCOption& O, int32 Dir, double& NewValue);
bool MCOptionIsCycle(const FMCOption& O); int32 MCOptionCycleCount(const FMCOption& O); bool MCOptionCycle(const FString& Key, int32 By); FString MCOptionTooltipKey(const FString& Name, const FMCOption& O); bool MCOptionRowActive(const FMCOptionsList& List, const FString& Key);
TArray<FString> MCSound_Devices(); void MCSound_Reload();
