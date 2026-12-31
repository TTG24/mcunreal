// Which key does what.
#pragma once
#include "CoreMinimal.h"
#include "Gui/MCRowList.h"
#include "InputCoreTypes.h"
#include "Templates/Function.h"

struct FMCKeyBindsScreen
{
	int32 SelectedKey = INDEX_NONE; TFunction<void()> OnChanged; // SelectedKey: the action that waits for its new key
	void Layout(int32 W, int32 H); void Draw(FMCGuiList& L, int32 Mx, int32 My, double NowMs); bool Click(double Mx, double My, int32 Button); bool KeyPressed(const FKey& Key); void Wheel(double By) { List.Wheel(By); } void Drag(int32 Mx, int32 My, double dY) { List.Drag(My, dY); } void Release() { List.bHeld = false; }
private:
	FMCRowList List; TArray<FString> All; TArray<int32> Rows; int32 GuiH = 0; void Set(const FString& Name); // Rows: the number of the action, or -1 - the group whose name stands here
};
