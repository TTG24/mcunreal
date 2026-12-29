// While the player sleeps: the chat stays open, with a button to get up.
#pragma once
#include "CoreMinimal.h"
#include "Gui/MCWidgets.h"

class UMCConnection;
struct FMCInBedScreen
{
	FMCButton LeaveBed; UMCConnection* Conn = nullptr;
	void Layout(int32 W, int32 H); void Draw(FMCGuiList& L, int32 Mx, int32 My, double NowMs) const { LeaveBed.Draw(L, Mx, My, NowMs); } bool Click(double Mx, double My) const; bool KeyEnter(); void KeyEscape() const { WakeUp(); } void WakeUp() const; // KeyEnter: says what was typed, and goes on sleeping
	bool PlayerWokeUp(FString& Left) const; // what was typed and not sent: the chat opens with it
};
