// Pages that a server can show: texts, things to fill in and buttons.
#pragma once
#include "CoreMinimal.h"
#include "Gui/MCGuiOps.h"
#include "Net/MCBuffer.h"
#include "Net/MCRecipeBook.h"

struct FMCAction // what a button or a text does
{
	enum EDoes : uint8 { Nothing, OpenUrl, Run, Suggest, ShowDialog, Page, Copy, Custom, RunFilled, CustomFilled }; EDoes Does = Nothing; FString Text; TOptional<FNbtTag> Tag; // Text: the address, command, words or name; Tag: the dialog, or what goes with it; Filled: with what was filled in
	static FMCAction Read(const FNbtTag& T); static void WriteCustom(FMCWriter& W, const FString& Id, const FNbtTag* Tag);
};
struct FMCDialogButton { FMCRichText Label, Tip; int32 W = 150; FMCAction Act; };
struct FMCDialogPart
{
	enum EKind : uint8 { Unknown, Text, Item, Tick, Slider, Choice, Line, Lines }; struct FOption { FString Id; FMCRichText Shown; }; EKind Kind = Unknown; FMCRichText Says; int32 W = 200, H = 0; bool bLabel = true; FString Key, First; // Says: the text, or the label; First: what stands in it at first; H 0: as it needs
	int32 Thing = -1, Count = 1, SaysW = 200; bool bCount = true, bTip = true; // a thing, with a text beside it
	bool bOn = false; FString IfOn = TEXT("true"), IfOff = TEXT("false"), Format = TEXT("options.generic_value"); float From = 0, To = 0, Start = 0, Step = 0; TArray<FOption> Options; int32 Chosen = 0, MostLetters = 32, MostLines = 0; // Step 0: any number; MostLines 0: as many as one likes
};
struct FMCDialogData
{
	enum EAfter : uint8 { Close, Stay, Wait }; FMCRichText Title, ButtonTitle; bool bEscapes = true, bPause = true, bLinks = false; EAfter After = Close; TArray<FMCDialogPart> Parts; TArray<FMCDialogButton> Grid, Foot; int32 Columns = 2, GridW = 150; // After: what becomes of the page when a button was pressed; bLinks: the grid is the list of links that the server sent; Foot: the last one is also Escape
	using FRegistries = FMCRecipeBook::FRegistries; static bool Read(const FNbtTag& T, const FRegistries* Regs, FMCDialogData& Out); static bool FromServer(FMCReader& R, const FRegistries* Regs, FMCDialogData& Out, bool bByNumber); // Read: also the name of one that is known
};
