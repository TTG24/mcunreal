// Helps to write a command: colours in the box, a list of what could come next, and a line that says what is missing or wrong. In the chat it also completes names.
#pragma once
#include "CoreMinimal.h"
#include "Gui/MCCommandParse.h"
#include "Gui/MCEditBox.h"
#include "Gui/MCGuiOps.h"
#include "Net/MCBuffer.h"

class UMCConnection;

struct FMCCommandHelp
{
	FMCEditBox* Box = nullptr; UMCConnection* Conn = nullptr; bool bChat = false, bOpen = false; FString Refusal; // bChat: only what begins with "/" is a command, and all grows upwards; Refusal: said in red, set by the owner
	TArray<FString> Items; TArray<FMCRichText> Tips; int32 Start = 0, Length = 0;                                 // what can stand in place of this part of the text
	void Attach(FMCEditBox& To, UMCConnection* C, bool bInChat); void Look(); void Read(); void Reset(); void Close(); // Look: the text changed; Read: only colours
	void Answer(FMCReader& R); void Show(bool bSay); void Set(const FString& V);
	bool Key(const FKey& K, bool bShift); bool Click(int32 Mx, int32 My); bool Wheel(int32 Mx, int32 My, double Delta); void Draw(FMCGuiList& L, int32 GuiW, int32 GuiH, int32 Mx, int32 My); // true: it was for the list
private:
	FMCParseResult Parsed; bool bParsed = false, bTurns = false; TArray<FMCRichText> Notes; int32 First = 0, On = 0, AskId = 0, H = 0; FIntPoint Mouse = FIntPoint(-1); FString From; // From: the text that the list is for; bTurns: Tab goes on to the next one
	int32 Slash() const; bool IsCommand() const; int32 Lines() const; FIntRect Area() const; int32 Wide(const FString& S) const; void Pick(int32 I, bool bSay); void Ghost(); void Take(); void Note(); FMCRichText Ink(const FString& Text, int32 Offset) const;
};
