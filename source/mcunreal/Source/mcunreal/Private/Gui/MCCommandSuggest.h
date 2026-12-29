// MCCommandSuggest.h — Q33: command completion list above the chat field.
// Port of c264/net/minecraft/client/gui/components/CommandSuggestions.java, SuggestionsList inner class (:453-663),
// chat configuration from ChatScreen.java:68 (lineStartOffset 1, suggestionLineLimit 10, anchorToBottom, fillColor -805306368).
// Wire formats: m264/net/minecraft/network/protocol/game/ClientboundCommandSuggestionsPacket.java and
// ServerboundCommandSuggestionPacket.java.
#pragma once

#include "CoreMinimal.h"
#include "Templates/Function.h"
#include "Gui/MCGuiOps.h"
#include "Net/MCBuffer.h"

struct FMCCommandSuggest
{
	// ClientboundCommandSuggestionsPacket.java:17 record(int id, int start, int length, List<Entry> suggestions)
	int32 Id = 0;
	int32 Start = 0, Length = 0;   // :17 suggestion range; toSuggestions (:56-59) gives every entry StringRange.between(start, start + length)
	TArray<FString> Items;         // Entry.text (:61-64), insertion order = wire order
	TArray<FMCRichText> Tips;      // Entry.tooltip (:65-66), optional Component; empty FMCRichText = no tooltip
	mutable int32 Offset = 0;      // SuggestionsList.offset (CommandSuggestions.java:457)
	mutable int32 Current = 0;     // SuggestionsList.current (:458)
	mutable bool bTabCycles = false;   // SuggestionsList.tabCycles (:460), set true by useSuggestion (:650)
	mutable int32 LastMouseX = 0, LastMouseY = 0; // SuggestionsList.lastMouse (:459), tracked per frame (:482-485)
	mutable int32 RectW = 1;       // cached list rect width for Click/Scroll, set by Draw (:160, :468)

	static constexpr int32 LineLimit = 10;          // ChatScreen.java:68 suggestionLineLimit
	static constexpr int32 LineStartOffset = 1;    // ChatScreen.java:68 lineStartOffset
	static constexpr int32 LineHeight = 12;        // CommandSuggestions.java:57 LINE_HEIGHT
	static constexpr int32 FillColor = -805306368; // ChatScreen.java:68 fillColor (0xD0000000)

	void Read(FMCReader& R, TFunctionRef<FMCRichText(const FNbtTag&)> Text);
	void Ask(const FString& Command, TArray<uint8>& OutBody);
	void Cycle(int32 Dir); // SuggestionsList.cycle (CommandSuggestions.java:608-621)
	FString Apply(const FString& Value, int32& OutCursor) const; // useSuggestion (:641-651) applied to the Current entry
	void Draw(FMCGuiList& L, int32 X, int32 GuiH, int32 MouseX, int32 MouseY) const; // SuggestionsList.extractRenderState (:476-546)

	void Select(int32 Index) const; // SuggestionsList.select (:623-639), minus input.setSuggestion and the narrator
	// SuggestionsList.mouseClicked (:548-566) + useSuggestion (:641-651): returns the new input value, unchanged on a miss.
	FString Click(const FString& Value, int32 X, int32 MX, int32 MY, int32 GuiH, int32& OutCursor) const;
	// SuggestionsList.mouseScrolled (:568-577); Delta already clamped to [-1, 1] by CommandSuggestions.mouseScrolled (:141).
	void Scroll(int32 X, int32 MX, int32 MY, int32 GuiH, double Delta) const;
};