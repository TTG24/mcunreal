// MCTextActs.h: words that do something when they are clicked, or say more when the mouse is on them. Every run of a text carries its own (FMCTextRun::Acts), so they stay with it however the text is cut into lines.
#pragma once
#include "CoreMinimal.h"
#include "Gui/MCGuiOps.h"
#include "Net/MCBuffer.h"

class UMCConnection;
struct FMCEditBox;
struct FMCTextActs
{
	enum EClick : uint8 { Nothing, Run, Suggest, OpenUrl, OpenFile, ShowDialog, Custom, ToPage, Copy };
	enum EHover : uint8 { Silent, Words, Item, Entity };
	uint8 Click = Nothing, Hover = Silent; FString Target; int32 Page = 0; FNbtTag Data; bool bData = false;          // Target: the command, the address, the text to copy or the name of an own action; Data: what goes with it
	FMCRichText Said; FString Thing, Uuid; int32 Count = 1; FNbtTag Parts;                                          // Said: words, or the name of the entity; Thing: the item or the kind of entity; Parts: the item's components
	FString Insertion; bool bInserts = false;                                                                        // Shift and a click put this into the chat box
};
TSharedPtr<const FMCTextActs> MCText_ActsAt(const FMCRichText& Line, double X);                                                // X from the left end of the line
void MCText_Explain(FMCGuiList& L, const FMCTextActs& A, int32 GuiW, int32 GuiH, int32 Mx, int32 My);            // draws what it says
void MCText_Follow(const FMCTextActs& A, UMCConnection* C, FMCEditBox* Box);                                      // does what a click does; Box: where a suggested command goes
void MCCommand_FromLink(const FString& Command, UMCConnection* C);                                                 // a command that somebody else wrote: asks first when it needs more than usual
