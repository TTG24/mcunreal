// Long notices: the warning before playing on servers, the rules of a server, and why one cannot chat.
#pragma once
#include "CoreMinimal.h"
#include "Gui/MCFocusNav.h"
#include "Gui/MCGuiOps.h"
#include "Gui/MCWidgets.h"
#include "Templates/Function.h"

struct FMCLongNotice // a text that may scroll, a tick, yes and no
{
	int32 GuiW = 427, GuiH = 240; TFunction<void(bool bYes, bool bTicked)> Answer; void OpenWarning(); void OpenRules(const FString& Text); // OpenRules: only a button closes it
	void Draw(FMCGuiList& L, int32 Mx, int32 My, double NowMs); bool Click(int32 Mx, int32 My); void Wheel(double Mx, double My, double By); void Key(int32 Vk, bool bShift = false);
private:
	enum { Text, Tick, Yes, No }; FMCRichText Title, Message, TickText, YesText, NoText; bool bTicked = false, bEscapes = true, bKeys = false; double Scroll = 0; FMCFocusNav Nav; TArray<FMCRichText> Lines; FIntRect Box; int32 Over() const { return FMath::Max(0, Lines.Num() * 9 + 8 - Box.Height()); } void Lay(); void Do(int32 I); // Over: how much of the text does not fit
};
struct FMCRestrictionsScreen // what is switched off in the chat, by whom, and what still works
{
	enum class EGo : uint8 { ChatOptions, Account }; int32 GuiW = 427, GuiH = 240; TFunction<void()> Back, OpenSettings; TFunction<void(EGo)> Go;
	void Open(int32 ChatShown, bool bAccountForbids, bool bFriendsOnly); void Draw(FMCGuiList& L, int32 Mx, int32 My, double NowMs); bool Click(int32 Mx, int32 My); void Wheel(double Mx, double My, double By); bool Key(int32 Vk, bool bShift = false); // ChatShown: the option - all, only what the game says, nothing
private:
	struct FPart { FMCRichText Text, Button; EGo Does = EGo::ChatOptions; TArray<FMCRichText> Lines; int32 Y = 0; }; TArray<FPart> Parts; FMCFocusNav Nav; bool bKeys = false; double Scroll = 0; int32 BodyH = 0; FIntRect Pane; void Lay(); bool Do(int32 I); // the last part says what works
};
