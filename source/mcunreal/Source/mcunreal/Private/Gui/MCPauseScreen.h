// The menu while playing.
#pragma once
#include "CoreMinimal.h"
#include "Gui/MCFocusNav.h"
#include "Gui/MCGuiOps.h"
#include "Gui/MCWidgets.h"
#include "Templates/Function.h"

enum class EMCPauseAction : uint8 { None, ReturnToGame, Advancements, Stats, SendFeedback, ReportBugs, Options, PlayerReporting, Disconnect, Friends, WorldOptions, Custom, Mods }; // Custom: something that the server added
struct FMCPauseScreen
{
	FMCFocusNav Nav; bool bKeyboardNav = false; void Layout(int32 GuiW, int32 GuiH); void Draw(FMCGuiList& L, int32 GuiW, int32 GuiH, int32 Mx, int32 My, double NowMs, TFunctionRef<FString(const FString&)> Lang); int32 Click(double Mx, double My); // an EMCPauseAction
private:
	struct FItem { EMCPauseAction Does; const TCHAR* Icon; int32 IconSize; FMCButton Button; }; TArray<FItem> Items; // an icon in place of words
};
