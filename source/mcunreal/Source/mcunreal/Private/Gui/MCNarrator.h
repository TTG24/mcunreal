// Reads aloud what is on the screen and in the chat.
#pragma once
#include "CoreMinimal.h"
#include "Gui/MCGuiOps.h"
#include "Templates/Function.h"

struct FMCNarrator
{
	enum { StatusOff, StatusAll, StatusChat, StatusSystem }; // the setting
	void SayChatQueued(const FString& S); void SaySystemChatQueued(const FString& S); void SaySystemQueued(const FString& S); void SaySystemNow(const FString& S); // Queued: after what is being said; Now: instead of it
	void UpdateNarratorStatus(int32 Status); bool IsActive() const; // the setting changed: says so; whether there is a voice at all
};
extern FMCNarrator GMCNarrator;

enum class EMCNarrated : uint8 { Title, Position, Hint, Usage }; enum class EMCNarrationTrigger : uint8 { System, Keyboard, Mouse };
FString MCNarrate_Text(const TCHAR* Key, const TArray<FString>& Args); FMCRichText MCNarrate_Rich(const TCHAR* Key, const TArray<FMCRichText>& Args);

struct FMCNarrationCollector // what there is to say, in order; Collect gives only what is new
{
	struct FEntry { EMCNarrated Type; int32 Depth; FString Text; int32 Generation = -1; bool bNarrated = false; }; TArray<FEntry> Entries; int32 Generation = 0; FString Collect(bool bForce);
};
struct FMCNarrationOutput
{
	FMCNarrationCollector* To = nullptr; int32 Depth = 0; EMCNarrationTrigger Trigger = EMCNarrationTrigger::System; FMCNarrationOutput Nest() const { FMCNarrationOutput O = *this; ++O.Depth; return O; } // Nest: for a thing inside of another
	void Add(EMCNarrated Type, const FString& Text) const; void ListPosition(int32 Index, int32 Count, const TCHAR* Key = TEXT("narrator.position.list")) const; void GridPosition(int32 Index, int32 Count, int32 Columns) const; void GroupUsage(int32 Count, const TCHAR* Key, int32 Axis = 0) const; // Axis: 0 any, 1 left and right, 2 up and down
};
struct FMCNarratable { int32 Id = 0; bool bFocused = false, bHovered = false; TFunction<void(const FMCNarrationOutput&)> Update; };
FMCNarratable MCNarrate_Button(int32 Id, const FString& Label, const FString& Tooltip, bool bFocused, bool bHovered); FMCNarratable MCNarrate_Checkbox(int32 Id, const FString& Label, const FString& Tooltip, bool bSelected, bool bFocused, bool bHovered); FMCNarratable MCNarrate_Slider(int32 Id, const FString& Label, const FString& Tooltip, bool bFocused, bool bHovered, bool bCanChange = true);
FMCNarratable MCNarrate_Box(int32 Id, const FString& Label, const FString& Value, bool bFocused, bool bHovered); FMCNarratable MCNarrate_Message(int32 Id, const FString& Text, bool bFocused, bool bHovered);

void MCNarrate_Screen(const FString& Screen, const FString& Title, double NowMs, TFunctionRef<void(TArray<FMCNarratable>&)> Widgets, bool bNavigation = true); // call it in every picture of a screen
void MCNarrate_Input(EMCNarrationTrigger By); bool MCNarrate_LastWasKeyboard(); // Input: something was pressed or changed, say it soon
