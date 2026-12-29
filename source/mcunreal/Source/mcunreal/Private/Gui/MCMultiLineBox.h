// A field with several lines to write in: books, signs, commands.
#pragma once
#include "CoreMinimal.h"
#include "Gui/MCGuiOps.h"
#include "Templates/Function.h"

struct FMCMultiLineBox
{
	struct FLine { int32 Begin = 0, End = 0; };
	FString Value; int32 X = 0, Y = 0, W = 0, H = 0, Cursor = 0, SelectCursor = 0, MaxLength = MAX_int32, LineLimit = MAX_int32, SplitWidth = -1, TextColor = -2039584, CursorColor = -3092272; double ScrollAmount = 0, FocusedMs = 0; // SelectCursor: the other end of what is marked; SplitWidth: how wide the lines were made
	bool bFocused = false, bSelecting = false, bShadow = true, bBackground = true; TArray<FLine> Lines; TFunction<int32(const FString&)> Width;
	void SetValue(const FString& V, bool bAllowOverflow); void InsertText(const FString& Input); void Char(TCHAR C); void Key(int32 Vk, bool bShift, bool bCtrl, FString& Clipboard); void Click(double MouseX, double MouseY, bool bShift, bool bDouble = false); void Drag(double MouseX, double MouseY); void Draw(FMCGuiList& L, double NowMs);
private:
	bool bOnBar = false; int32 Wide(int32 A, int32 B) const { return Width && B > A ? Width(Value.Mid(A, B - A)) : 0; } TArray<FLine> Split(const FString& S) const; bool Take(const FString& New, int32 To, bool bAnyway); int32 LineOf(int32 Pos) const; void Go(int32 Pos); void Aim(double MouseX, double MouseY); int32 Overflow() const; int32 Thumb() const; FLine Marked() const { return { FMath::Min(Cursor, SelectCursor), FMath::Max(Cursor, SelectCursor) }; }
};
