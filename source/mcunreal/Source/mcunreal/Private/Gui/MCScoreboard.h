// MCScoreboard.h — Q11: scoreboard and teams.
// Store: m264/net/minecraft/world/scores/{Scoreboard,Objective,PlayerTeam,DisplaySlot,ScoreHolder,Score,PlayerScoreEntry,TeamColor}.java,
// wire codecs: m264/net/minecraft/network/protocol/game/Clientbound{SetObjective,SetDisplayObjective,SetScore,ResetScore,SetPlayerTeam}Packet.java,
// handlers: c264/net/minecraft/client/multiplayer/ClientPacketListener.java:2047-2148,
// number formats: m264/net/minecraft/network/chat/numbers, drawing: c264/net/minecraft/client/gui/Hud.java:414-428 + 655-698.
#pragma once

#include "CoreMinimal.h"
#include "Templates/Function.h"
#include "Gui/MCGuiOps.h"
#include "Net/MCBuffer.h"

// NumberFormat (CM/network/chat/numbers). Wire: bool present + VarInt registry id of NUMBER_FORMAT_TYPE
// (bootstrap order blank=0, styled=1, fixed=2, NumberFormatTypes.java:19-23) + type payload.
struct FMCNumberFormat
{
	uint8 Kind = 0;             // 0 = absent (Optional.empty), 1 blank, 2 styled, 3 fixed
	FMCRichText FixedValue;     // FixedFormat.value component (FixedFormat.java:10)
	FMCTextRun Style;           // StyledFormat.style as one run's style (StyledFormat.java:17); Text replaced by the score at draw
};

// NumberFormat.format of the chosen format (PlayerScoreEntry.formatValue :18-20 -> the format types):
// Kind 0 = StyledFormat.NO_STYLE (StyledFormat.java:28) -> literal(Integer.toString(value)) with the empty style (:33-35),
// 1 blank -> empty (BlankFormat.java:25-28), 2 styled -> the value as one styled run, 3 fixed -> FixedValue copy (FixedFormat.java:23-26).
FMCRichText MC_FormatScoreValue(const FMCNumberFormat& Fmt, int32 Value);

// Client-side Objective (Objective.java:14-24); criteria is DUMMY client-side (ClientPacketListener.java:2052).
struct FMCObjective
{
	FMCRichText DisplayName;        // Objective.java:17 Component
	int32 RenderType = 0;           // ObjectiveCriteria.RenderType ordinal: INTEGER=0, HEARTS=1 (ObjectiveCriteria.java:117-119)
	FMCNumberFormat NumberFormat;   // Objective.java:21 @Nullable
};

// Score (Score.java:9-13): value, @Nullable display, @Nullable numberFormat.
struct FMCPlayerScore
{
	int32 Value = 0;                // Score.java:10
	FMCRichText Display;            // Score.java:12 @Nullable Component; bHasDisplay = non-null
	bool bHasDisplay = false;
	FMCNumberFormat NumberFormat;   // Score.java:13 @Nullable; bHasNumberFormat = non-null
	bool bHasNumberFormat = false;
};

// PlayerTeam (PlayerTeam.java:17-32), defaults from the constructor (:34-41).
struct FMCPlayerTeam
{
	FString Name;                   // PlayerTeam.java:20
	FMCRichText DisplayName;        // PlayerTeam.java:22, literal(name) at creation (:38)
	FMCRichText Prefix;             // PlayerTeam.java:23 playerPrefix, CommonComponents.EMPTY default (:36)
	FMCRichText Suffix;             // PlayerTeam.java:24 playerSuffix, EMPTY default (:37)
	bool bAllowFriendlyFire = true; // PlayerTeam.java:25
	bool bSeeFriendlyInvisibles = true; // PlayerTeam.java:26
	int32 NameTagVisibility = 0;    // Team.Visibility ordinal, ALWAYS=0 (Team.java:63-67)
	int32 CollisionRule = 0;        // Team.CollisionRule ordinal, ALWAYS=0 (Team.java:37-41)
	int32 ColorId = -1;             // TeamColor ordinal 0-15 (TeamColor.java:11-26), -1 = Optional.empty (PlayerTeam.java:29)
	TArray<FString> Players;        // PlayerTeam.java:21, a HashSet server-side (:19)
};

using FTeam = FMCPlayerTeam;

struct FMCScoreboard
{
	TMap<FString, FMCObjective> Objectives;                    // Scoreboard.java:30 objectivesByName
	TMap<int32, FString> DisplayObjectives;                    // Scoreboard.java:33 displayObjectives, keyed by DisplaySlot id 0-18 (DisplaySlot.java:7-25)
	TMap<FString, TMap<FString, FMCPlayerScore>> PlayerScores; // Scoreboard.java:32 playerScores: holder -> objective name -> score
	TMap<FString, FMCPlayerTeam> Teams;                        // Scoreboard.java:34 teamsByName
	TMap<FString, FString> TeamOfPlayer;                       // Scoreboard.java:35 teamsByPlayer: holder -> team name

	void ReadObjective(FMCReader& R, TFunctionRef<FMCRichText(const FNbtTag&)> Text);
	void ReadDisplay(FMCReader& R);
	void ReadScore(FMCReader& R, TFunctionRef<FMCRichText(const FNbtTag&)> Text);
	void ReadResetScore(FMCReader& R);
	void ReadTeam(FMCReader& R, TFunctionRef<FMCRichText(const FNbtTag&)> Text);
	void Reset() { Objectives.Reset(); DisplayObjectives.Reset(); PlayerScores.Reset(); Teams.Reset(); TeamOfPlayer.Reset(); }
	const FMCPlayerTeam* TeamOf(const FString& Holder) const { const FString* T = TeamOfPlayer.Find(Holder); return T ? Teams.Find(*T) : nullptr; } // Scoreboard.getPlayersTeam (:283-285)
	FMCRichText NameWithTeam(const FString& Holder, const FMCRichText& Name) const;
	void DrawSidebar(FMCGuiList& L, int32 GuiW, int32 GuiH, const FString& Me) const;
};