// Teams, goals and scores, as the server tells them; the list at the right edge.
#pragma once
#include "CoreMinimal.h"
#include "Gui/MCGuiOps.h"
#include "Net/MCBuffer.h"

using FMCTextOf = TFunctionRef<FMCRichText(const FNbtTag&)>;
struct FMCNumberFormat { uint8 Kind = 0; FMCRichText FixedValue; FMCTextRun Style; }; FMCRichText MC_FormatScoreValue(const FMCNumberFormat& Fmt, int32 Value); // Kind 0: no number, 1: in this style, 2: always this text
struct FMCObjective { FMCRichText DisplayName; int32 RenderType = 0; FMCNumberFormat NumberFormat; }; // RenderType 1: hearts
struct FMCPlayerScore { int32 Value = 0; bool bHasDisplay = false, bHasNumberFormat = false; FMCRichText Display; FMCNumberFormat NumberFormat; }; // Display: shown in place of the name
struct FMCPlayerTeam { FString Name; FMCRichText DisplayName, Prefix, Suffix; TArray<FString> Players; int32 NameTagVisibility = 0, CollisionRule = 0, ColorId = -1; bool bAllowFriendlyFire = true, bSeeFriendlyInvisibles = true; };
struct FMCScoreboard
{
	TMap<FString, FMCObjective> Objectives; TMap<int32, FString> DisplayObjectives; TMap<FString, TMap<FString, FMCPlayerScore>> PlayerScores; TMap<FString, FMCPlayerTeam> Teams; TMap<FString, FString> TeamOfPlayer; // DisplayObjectives: which goal is shown at which place; PlayerScores: by whom, then by which goal
	void ReadObjective(FMCReader& R, FMCTextOf Text); void ReadDisplay(FMCReader& R); void ReadScore(FMCReader& R, FMCTextOf Text); void ReadResetScore(FMCReader& R); void ReadTeam(FMCReader& R, FMCTextOf Text); void Reset() { *this = {}; }
	const FMCPlayerTeam* TeamOf(const FString& Holder) const { const FString* Name = TeamOfPlayer.Find(Holder); return Name ? Teams.Find(*Name) : nullptr; } FMCRichText NameWithTeam(const FString& Holder, const FMCRichText& Name) const; void DrawSidebar(FMCGuiList& L, int32 GuiW, int32 GuiH, const FString& Me) const;
};
