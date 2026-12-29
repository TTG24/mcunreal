// Teams, goals and scores, as the server tells them; the list at the right edge.
#pragma once

#include "CoreMinimal.h"
#include "Templates/Function.h"
#include "Gui/MCGuiOps.h"
#include "Net/MCBuffer.h"

struct FMCNumberFormat
{
	uint8 Kind = 0;
	FMCRichText FixedValue;
	FMCTextRun Style;
};

FMCRichText MC_FormatScoreValue(const FMCNumberFormat& Fmt, int32 Value);

struct FMCObjective
{
	FMCRichText DisplayName;
	int32 RenderType = 0;
	FMCNumberFormat NumberFormat;
};

struct FMCPlayerScore
{
	int32 Value = 0;
	FMCRichText Display;
	bool bHasDisplay = false;
	FMCNumberFormat NumberFormat;
	bool bHasNumberFormat = false;
};

struct FMCPlayerTeam
{
	FString Name;
	FMCRichText DisplayName;
	FMCRichText Prefix;
	FMCRichText Suffix;
	bool bAllowFriendlyFire = true;
	bool bSeeFriendlyInvisibles = true;
	int32 NameTagVisibility = 0;
	int32 CollisionRule = 0;
	int32 ColorId = -1;
	TArray<FString> Players;
};

using FTeam = FMCPlayerTeam;

struct FMCScoreboard
{
	TMap<FString, FMCObjective> Objectives;
	TMap<int32, FString> DisplayObjectives;
	TMap<FString, TMap<FString, FMCPlayerScore>> PlayerScores;
	TMap<FString, FMCPlayerTeam> Teams;
	TMap<FString, FString> TeamOfPlayer;

	void ReadObjective(FMCReader& R, TFunctionRef<FMCRichText(const FNbtTag&)> Text);
	void ReadDisplay(FMCReader& R);
	void ReadScore(FMCReader& R, TFunctionRef<FMCRichText(const FNbtTag&)> Text);
	void ReadResetScore(FMCReader& R);
	void ReadTeam(FMCReader& R, TFunctionRef<FMCRichText(const FNbtTag&)> Text);
	void Reset() { Objectives.Reset(); DisplayObjectives.Reset(); PlayerScores.Reset(); Teams.Reset(); TeamOfPlayer.Reset(); }
	const FMCPlayerTeam* TeamOf(const FString& Holder) const { const FString* T = TeamOfPlayer.Find(Holder); return T ? Teams.Find(*T) : nullptr; }
	FMCRichText NameWithTeam(const FString& Holder, const FMCRichText& Name) const;
	void DrawSidebar(FMCGuiList& L, int32 GuiW, int32 GuiH, const FString& Me) const;
};