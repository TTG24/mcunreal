// A line to write in, and the mouse for everything that is held and dragged.
#pragma once
#include "CoreMinimal.h"
#include "Gui/MCGuiOps.h"
#include "InputCoreTypes.h"

struct FMCEditBox
{
	FString Value, Suggestion, Hint; int32 X = 0, Y = 0, W = 0, H = 0, Cursor = 0, Highlight = 0, DisplayPos = 0, MaxLength = 32, TextColor = -2039584; // Highlight: the other end of what is marked; DisplayPos: the first letter shown
	bool bBordered = true, bFocused = false, bEditable = true, bCanChangeValue = true; double FocusedMs = 0; TFunction<int32(const FString&)> Width; TArray<TFunction<FMCRichText(const FString&, int32)>> Formatters; // bCanChangeValue: false when an arrow key brought the focus here; Formatters: the first that returns something decides how it looks
	void Char(TCHAR C); void Key(int32 Vk, bool bShift, bool bCtrl, FString& Clipboard); void KeyClip(int32 Vk, bool bShift, bool bCtrl); void Click(double MouseX, bool bShift, bool bDouble = false); void Drag(double MouseX); void Draw(FMCGuiList& L, double NowMs) const;
	bool Press(const FKey& K, bool bShift, bool bCtrl);                 // the keys that move, erase, mark and copy; false: not one of them
	bool NavMode() const { return bFocused && !bCanChangeValue; } // the arrows still move the focus
	bool TakeSelection(bool bSelection);                          // Enter or Space begin to write then; true: that key is used up
	int32 DrawnW = 0; mutable bool bWasFocused = false; uint64 SelectionFrame = 0; // of the last picture; the picture in which TakeSelection used a key
private:
	int32 Wide(const FString& S) const; int32 Room() const { return bBordered ? W - 8 : W; } int32 TextX() const { return X + (bBordered ? 4 : 0); } int32 ShownEnd() const; int32 At(double MouseX) const; void Show(int32 Pos); void Go(int32 Pos, bool bMarks); void Insert(const FString& Text); void Erase(int32 To); FString Marked() const { return Value.Mid(FMath::Min(Cursor, Highlight), FMath::Abs(Cursor - Highlight)); }
};

struct FMCBoxInput
{
	static bool Alt(); static bool Shift();
	static void Pressed(double X, double Y);                                         // the left button went down here, before the screen hears of it
	static uint32 PressAt(double& X, double& Y);                                    // where that was, and the number of that press
	static bool Twice();                                                              // it was the second one quickly after the first
	static bool Held();                                                               // still down
	static bool PressedIn(double X0, double Y0, double X1, double Y1);             // still down, and it went down in there
	static bool Press(const void* Box);                                              // a click on this box, a drag may follow; true: the second one quickly after the first
	static bool Dragged(const void* Box, const FMCGuiList& L, double& X, double& Y); // the mouse has moved since, in the space of L; ask in every picture
	static void Bar(const void* Area, double& Scroll, int32 BarX, int32 Y, int32 H, int32 MaxScroll, int32 ScrollerH, int32 BarW = 6); // a scroll bar follows the mouse
};
