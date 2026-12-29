// Writing on a sign.
#pragma once
#include "CoreMinimal.h"
#include "Gui/MCGuiOps.h"

class UMCConnection;
struct FMCSignScreen
{
	FString Lines[4], Wood; int32 Line = 0, Cursor = 0, Selection = 0, TextColor = 0xFFE0E0E0, Frame = 0, GuiWidth = 0; bool bHanging = false, bFront = false, bOnDone = false; // Frame: 0 on a wall, 1 on a pole; Selection: the other end of what is marked; bOnDone: the focus is on the button
	bool bOpen = false; FIntVector Place = FIntVector::ZeroValue; void Open(const UMCConnection& C, const FIntVector& Where, bool bInFront); void Close(); void Press(int32 GuiW, int32 GuiH, double X, double Y); void Type(int32 Vk, bool bShift, bool bCtrl); bool OutOfReach(const UMCConnection& C, const FVector& Eye) const; // Close: the server gets the words
	void SetInitialFocus() { bOnDone = false; Focus(0); } bool Click(double Mx, double My, int32 GuiH); void DragTo(double Mx, int32 GuiH) { Move(PosAt(Mx, GuiH), true); } void Char(TCHAR C); void Key(int32 Vk, bool bShift, bool bCtrl); // Vk: a number of Windows
	void Draw(FMCGuiList& L, int32 GuiW, int32 GuiH, TFunctionRef<FString(const FString& Key)> Translate) const; static int32 SignTextColor(int32 Dye, bool bGlowing);
private:
	FIntRect LineRect(int32 I, int32 GuiW, int32 GuiH) const; int32 PosAt(double Mx, int32 GuiH) const; void Focus(int32 I); void Move(int32 To, bool bMarks); void Insert(const FString& S); void Erase(int32 To); FString Marked() const;
};
