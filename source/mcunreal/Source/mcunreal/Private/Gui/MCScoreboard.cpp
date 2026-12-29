// MCScoreboard.cpp — Q11: scoreboard/teams store, packet codecs and sidebar drawing.
#include "Gui/MCScoreboard.h"
#include "Gui/MCRichText.h" // MCTextColorParse for the styled number format's colour
#include "Gui/MCTitles.h" // MCTextBackgroundArgb: Options.getBackgroundColor live read (Hud.java:692-693, Options.java:1535-1541)

// TeamColor.textColor RGB values in enum order BLACK..WHITE (TeamColor.java:11-26 -> TextColor constants).
extern const int32 MC_TeamColorRgb[16]; // also the outline colour (MCEntityActor.cpp)
const int32 MC_TeamColorRgb[16] = { 0, 170, 43520, 43690, 11141120, 11141290, 16755200, 11184810, 5592405, 5592575, 5635925, 5636095, 16733525, 16733695, 16777045, 16777215 };

// NumberFormatTypes.OPTIONAL_STREAM_CODEC (NumberFormatTypes.java:16): optional(registry(NUMBER_FORMAT_TYPE).dispatch(...)).
// Registry id is a VarInt (RegistryEntryStreamCodec, ByteBufCodecs.java:804-808); payload per type below.
static void MC_ReadNumberFormat(FMCReader& R, FMCNumberFormat& Out, TFunctionRef<FMCRichText(const FNbtTag&)> Text)
{
	if (!R.ReadBool()) return; // ByteBufCodecs.optional (ByteBufCodecs.java:412-416): absent = false, nothing follows
	const int32 Id = R.ReadVarInt();
	switch (Id)
	{
	case 0: Out.Kind = 1; break; // blank: StreamCodec.unit reads no payload (BlankFormat.java:11-12)
	case 1: // styled: payload = Style tag (StyledFormat.java:18-21, Style.Serializer.TRUSTED_STREAM_CODEC)
	{
		Out.Kind = 2;
		FNbtTag Style;
		FMCNbt_ReadTag(R, Style, false);
		// Style.Serializer keys (Style.java:598-613), same reading as MCRichText.cpp MC_ReadStyle.
		if (const FNbtTag* C = Style.Find(TEXT("color")); C && C->Type == ENbtType::String)
		{
			int32 Rgb = 0;
			if (MCTextColorParse(C->Str, Rgb)) { Out.Style.bHasColor = true; Out.Style.Color = Rgb; } // parse failure = codec error = field unset
		}
		static const TCHAR* Keys[] = { TEXT("bold"), TEXT("italic"), TEXT("underlined"), TEXT("strikethrough"), TEXT("obfuscated") };
		for (int32 i = 0; i < 5; ++i)
		{
			const FNbtTag* B = Style.Find(Keys[i]);
			if (!B || B->Type != ENbtType::Byte) continue;
			switch (i)
			{
			case 0: Out.Style.bBold = B->B != 0; break;
			case 1: Out.Style.bItalic = B->B != 0; break;
			case 2: Out.Style.bUnderlined = B->B != 0; break;
			case 3: Out.Style.bStrikethrough = B->B != 0; break;
			default: Out.Style.bObfuscated = B->B != 0; break;
			}
		}
		break;
	}
	case 2: // fixed: payload = one Component NBT tag (FixedFormat.java:11-14, TRUSTED_STREAM_CODEC)
		Out.Kind = 3;
		{
			FNbtTag T;
			FMCNbt_ReadTag(R, T, true);
			Out.FixedValue = Text(T);
		}
		break;
	default: break; // unknown registry id: byIdOrThrow would crash the client; keep Kind 0 = absent
	}
}

// Scoreboard.removeObjective (Scoreboard.java:203-224): drop the objective, clear display slots pointing at it, drop its score from every player.
static void MC_RemoveObjective(FMCScoreboard& Self, const FString& Name)
{
	Self.Objectives.Remove(Name);
	for (auto It = Self.DisplayObjectives.CreateIterator(); It; ++It)
		if (It.Value() == Name) It.RemoveCurrent(); // :206-211 setDisplayObjective(value, null)
	for (auto& Pair : Self.PlayerScores) Pair.Value.Remove(Name); // :218-220
}

// ClientboundSetObjectivePacket (ClientboundSetObjectivePacket.java:43-51): Utf name, Byte method (0 add, 1 remove, 2 change, :24-26),
// then for method 0/2 only: Component displayName, RenderType (readEnum = VarInt ordinal, FriendlyByteBuf.java:380-382), optional NumberFormat.
void FMCScoreboard::ReadObjective(FMCReader& R, TFunctionRef<FMCRichText(const FNbtTag&)> Text)
{
	const FString Name = R.ReadUtf();
	const int32 Method = R.ReadByte();
	FMCObjective Obj;
	if (Method == 0 || Method == 2) // :46-50: payload read only for add/change; every other method byte leaves displayName/renderType/numberFormat at their empty defaults
	{
		FNbtTag Display;
		FMCNbt_ReadTag(R, Display, true); // ComponentSerialization.TRUSTED_STREAM_CODEC (:48)
		Obj.DisplayName = Text(Display);
		Obj.RenderType = R.ReadVarInt(); // :49
		MC_ReadNumberFormat(R, Obj.NumberFormat, Text); // :50
	}
	if (Method == 0) Objectives.Add(Name, Obj); // handler ClientPacketListener.java:2050-2054 addObjective (vanilla throws on a duplicate name; we overwrite)
	else if (Method == 1) MC_RemoveObjective(*this, Name); // :2057 removeObjective
	else if (Method == 2) { if (FMCObjective* O = Objectives.Find(Name)) *O = Obj; } // :2058-2064 setRenderType/setDisplayName/setNumberFormat on the existing objective
}

// ClientboundSetDisplayObjectivePacket (ClientboundSetDisplayObjectivePacket.java:30-33): VarInt slot id + Utf name ("" = null, :47-49).
void FMCScoreboard::ReadDisplay(FMCReader& R)
{
	int32 Slot = R.ReadVarInt(); // readById(DisplaySlot.BY_ID) (:31); ByIdMap.continuous ZERO strategy: out of range -> values()[0] = LIST (ByIdMap.java:71-74, DisplaySlot.java:7)
	if (Slot < 0 || Slot > 18) Slot = 0; // DisplaySlot ids 0-18 (DisplaySlot.java:7-25)
	const FString Name = R.ReadUtf(); // :32
	// Handler ClientPacketListener.java:2100-2105: null objective name clears the slot (Scoreboard.setDisplayObjective :226-228 puts null).
	if (Name.IsEmpty()) DisplayObjectives.Remove(Slot);
	else DisplayObjectives.Add(Slot, Name);
}

// ClientboundSetScorePacket (ClientboundSetScorePacket.java:20-28): Utf owner, Utf objective, VAR_INT score,
// TRUSTED_OPTIONAL display (bool + Component NBT, ComponentSerialization.java:41-43), optional NumberFormat.
void FMCScoreboard::ReadScore(FMCReader& R, TFunctionRef<FMCRichText(const FNbtTag&)> Text)
{
	const FString Owner = R.ReadUtf();
	const FString ObjectiveName = R.ReadUtf();
	FMCPlayerScore PS;
	PS.Value = R.ReadVarInt(); // ByteBufCodecs.VAR_INT (:24)
	if (R.ReadBool()) { FNbtTag T; FMCNbt_ReadTag(R, T, true); PS.Display = Text(T); PS.bHasDisplay = true; } // :25 TRUSTED_OPTIONAL_STREAM_CODEC
	MC_ReadNumberFormat(R, PS.NumberFormat, Text); // :26 NumberFormatTypes.OPTIONAL_STREAM_CODEC (the bool presence is the Kind field)
	PS.bHasNumberFormat = PS.NumberFormat.Kind != 0;
	if (!Objectives.Contains(ObjectiveName)) return; // handler ClientPacketListener.java:2071-2081: unknown objective = warn, score ignored
	PlayerScores.FindOrAdd(Owner).Add(ObjectiveName, PS); // :2073-2078 getOrCreatePlayerScore(forceWritable) + set/display/numberFormatOverride
}

// ClientboundResetScorePacket (ClientboundResetScorePacket.java:22-25): Utf owner + readNullable(Utf) = bool + Utf when present.
void FMCScoreboard::ReadResetScore(FMCReader& R)
{
	const FString Owner = R.ReadUtf();
	const bool bHasObjective = R.ReadBool(); // readNullable (FriendlyByteBuf.java:162-164)
	const FString ObjectiveName = bHasObjective ? R.ReadUtf() : FString();
	// Handler ClientPacketListener.java:2084-2098.
	if (!bHasObjective) { PlayerScores.Remove(Owner); return; } // :2089 resetAllPlayerScores (Scoreboard.java:163-168)
	if (!Objectives.Contains(ObjectiveName)) return; // :2091-2096: unknown objective = warn, ignored
	// resetSinglePlayerScore (Scoreboard.java:170-186): remove the score; drop the player entry when no scores are left.
	if (TMap<FString, FMCPlayerScore>* Scores = PlayerScores.Find(Owner))
	{
		Scores->Remove(ObjectiveName);
		if (Scores->IsEmpty()) PlayerScores.Remove(Owner); // :178-182
	}
}

// ClientboundSetPlayerTeamPacket (ClientboundSetPlayerTeamPacket.java:59-84): Utf name, Byte method
// (0 add, 1 remove, 2 change, 3 join, 4 leave, :25-29); Parameters when method 0/2 (:74-77, shouldHaveParameters :96-98);
// player list when method 0/3/4 (:78-81, shouldHavePlayerList :92-95).
void FMCScoreboard::ReadTeam(FMCReader& R, TFunctionRef<FMCRichText(const FNbtTag&)> Text)
{
	const FString Name = R.ReadUtf();
	const int32 Method = R.ReadByte();
	FMCPlayerTeam* Team;
	if (Method == 0) // getTeamAction ADD (:103-108) -> addPlayerTeam creates or returns the existing team (Scoreboard.java:229-238)
	{
		FMCPlayerTeam& T = Teams.FindOrAdd(Name);
		T.Name = Name;
		Team = &T;
	}
	else
	{
		Team = Teams.Find(Name);
		if (!Team) return; // handler ClientPacketListener.java:2110-2116: unknown team = warn, packet ignored
	}
	if (Method == 0 || Method == 2) // Parameters.STREAM_CODEC (Parameters.java:117-128), applied by the handler (:2118-2129)
	{
		FNbtTag T;
		FMCNbt_ReadTag(R, T, true); Team->DisplayName = Text(T); // displayName (:118-119)
		FMCNbt_ReadTag(R, T, true); Team->Prefix = Text(T);      // playerPrefix (:120-121)
		FMCNbt_ReadTag(R, T, true); Team->Suffix = Text(T);      // playerSuffix (:122-123)
		int32 V = R.ReadVarInt();                                // nameTagVisibility, Visibility.STREAM_CODEC = enumCodec VarInt id (Team.java:70)
		Team->NameTagVisibility = (V >= 0 && V <= 3) ? V : 0;    // enumCodec default ZERO strategy -> values()[0] = ALWAYS (ByteBufCodecs.java:653-655, ByIdMap.java:71-74)
		V = R.ReadVarInt();                                      // collisionRule, CollisionRule.STREAM_CODEC (Team.java:44)
		Team->CollisionRule = (V >= 0 && V <= 3) ? V : 0;
		if (R.ReadBool())                                        // optional(TeamColor) (Parameters.java:124-125)
		{
			const int32 C = R.ReadVarInt();                      // TeamColor.STREAM_CODEC = enumCodec VarInt id (TeamColor.java:29)
			Team->ColorId = (C >= 0 && C <= 15) ? C : 0;         // out of range -> BLACK (ZERO strategy)
		}
		const int32 Options = R.ReadByte();                      // options byte (Parameters.java:126-127)
		Team->bAllowFriendlyFire = (Options & 1) != 0;           // unpackOptions (PlayerTeam.java:186-189)
		Team->bSeeFriendlyInvisibles = (Options & 2) != 0;
	}
	if (Method == 0 || Method == 3 || Method == 4) // getPlayerAction (:110-116): 0/3 ADD, 4 REMOVE
	{
		const int32 Count = R.ReadVarInt(); // list codec: VarInt count (ByteBufCodecs.java:452-465 readCount; negative = no elements)
		TArray<FString> Players;
		Players.Reserve(FMath::Max(Count, 0));
		for (int32 i = 0; i < Count; ++i) Players.Add(R.ReadUtf()); // PLAYER_LIST_STREAM_CODEC = STRING_UTF8 list (:21)
		if (Method == 4)
		{
			for (const FString& P : Players) // handler :2135-2137 removePlayerFromTeam(player, team)
			{
				if (const FString* T = TeamOfPlayer.Find(P); T && *T == Name) // Scoreboard.java:255-262 throws when the player is on another team; we skip
				{
					TeamOfPlayer.Remove(P);
					Team->Players.RemoveSingle(P);
				}
			}
		}
		else
		{
			for (const FString& P : Players) // addPlayerToTeam (Scoreboard.java:240-246): leaves the old team first, set add = no duplicates
			{
				if (const FString* Old = TeamOfPlayer.Find(P); Old && *Old != Name)
					if (FMCPlayerTeam* OT = Teams.Find(*Old)) OT->Players.RemoveSingle(P); // removePlayerFromTeam(player) (:264-271) cleans the old team's set
				TeamOfPlayer.Add(P, Name);
				if (!Team->Players.Contains(P)) Team->Players.Add(P);
			}
		}
	}
	if (Method == 1) // handler :2140-2142 removePlayerTeam (Scoreboard.java:248-254)
	{
		for (const FString& P : Team->Players) TeamOfPlayer.Remove(P);
		Teams.Remove(Name);
	}
}

FMCRichText FMCScoreboard::NameWithTeam(const FString& Holder, const FMCRichText& Name) const
{
	// PlayerTeam.formatNameForTeam (PlayerTeam.java:154-157): no :139-142
	// = applyColor(empty().append(prefix).append(name).append(suffix)), applyColor (:82-85) sets the team's TextColor on the root.
	const FMCPlayerTeam* Team = TeamOf(Holder);
	if (!Team) return Name;
	FMCRichText Out;
	Out.Append(Team->Prefix);
	Out.Append(Name);
	Out.Append(Team->Suffix);
	if (Team->ColorId >= 0) // color.ifPresent -> withColor(teamColor.textColor())
	{
		const int32 Color = MC_TeamColorRgb[Team->ColorId & 15];
		for (FMCTextRun& R : Out) if (!R.bHasColor) { R.bHasColor = true; R.Color = Color; } // runs with their own colour keep it, the rest inherit the root colour
	}
	return Out;
}

// Q70: shared number-format code (was the inline switch in DrawSidebar). PlayerScoreEntry.formatValue
// (PlayerScoreEntry.java:18-20): the override or the passed default formats the value.
FMCRichText MC_FormatScoreValue(const FMCNumberFormat& Fmt, int32 Value)
{
	FMCRichText Out;
	const FString Num = FString::FromInt(Value);
	switch (Fmt.Kind)
	{
	case 1: break; // BlankFormat.format = Component.empty() (BlankFormat.java:25-28)
	case 2: { FMCTextRun R = Fmt.Style; R.Text = Num; Out.Add(R); } break; // StyledFormat.format (StyledFormat.java:33-35)
	case 3: Out = Fmt.FixedValue; break; // FixedFormat.format = value.copy() (FixedFormat.java:23-26)
	default: { FMCTextRun R; R.Text = Num; Out.Add(R); } break; // Kind 0 = StyledFormat.NO_STYLE: plain literal (StyledFormat.java:28,33-35)
	}
	return Out;
}

// One sidebar row after Hud.java:667-674 mapping.
struct FMCEntry
{
	FString Owner;
	int32 Value = 0;
	FMCRichText Name;
	FMCRichText Score;
	int32 ScoreWidth = 0;
};

void FMCScoreboard::DrawSidebar(FMCGuiList& L, int32 GuiW, int32 GuiH, const FString& Me) const
{
	// extractScoreboardSidebar (Hud.java:414-428): the local player's team colour picks a sidebar.team.* display objective, else SIDEBAR.
	const FMCObjective* DisplayObjective = nullptr;
	const FString* ObjectiveName = nullptr; // the display slot's objective name, needed to look scores up by name
	if (const FMCPlayerTeam* Team = TeamOf(Me); Team && Team->ColorId >= 0) // :416-421
	{
		const int32 SlotId = 3 + Team->ColorId; // TeamColor.displaySlot: TEAM_BLACK(3)..TEAM_WHITE(18) (TeamColor.java:11-26, DisplaySlot.java:10-25)
		if (const FString* ObjName = DisplayObjectives.Find(SlotId))
			if (const FMCObjective* O = Objectives.Find(*ObjName)) { DisplayObjective = O; ObjectiveName = ObjName; }
	}
	if (!DisplayObjective)
	{
		if (const FString* ObjName = DisplayObjectives.Find(1)) // DisplaySlot.SIDEBAR = 1 (DisplaySlot.java:8)
			if (const FMCObjective* O = Objectives.Find(*ObjName)) { DisplayObjective = O; ObjectiveName = ObjName; }
	}
	if (!DisplayObjective) return; // :423-427: no objective, nothing drawn (graphics.nextStratum has no list-model counterpart)

	// displayScoreboardSidebar (Hud.java:655-698). Entries: listPlayerScores filtered by !isHidden, SCORE_DISPLAY_ORDER, limit 15 (:663-666).
	FMCNumberFormat SidebarDefault; // objective.numberFormatOrDefault(StyledFormat.SIDEBAR_DEFAULT) (:657, Objective.java:73-75)
	SidebarDefault.Kind = 2;
	SidebarDefault.Style.bHasColor = true;
	SidebarDefault.Style.Color = 16733525; // StyledFormat.SIDEBAR_DEFAULT = Style.EMPTY.withColor(ChatFormatting.RED) (StyledFormat.java:33), red RGB per TeamColor table

	TArray<FMCEntry> Entries;
	for (const auto& Pair : PlayerScores) // Scoreboard.listPlayerScores(objective) (:150-160)
	{
		const FMCPlayerScore* PS = Pair.Value.Find(*ObjectiveName);
		if (!PS) continue;
		if (Pair.Key.StartsWith(TEXT("#"))) continue; // PlayerScoreEntry.isHidden (PlayerScoreEntry.java:12-14)
		FMCEntry E;
		E.Owner = Pair.Key;
		E.Value = PS->Value;
		E.Name = NameWithTeam(Pair.Key, PS->bHasDisplay ? PS->Display : MCPlainText(Pair.Key)); // ownerName (:16-18) + formatNameForTeam (Hud.java:670-671)
		// scoreString = score.formatValue(objectiveScoreFormat) (PlayerScoreEntry.java:18-20): override wins, else objective format, else sidebar default.
		const FMCNumberFormat& Fmt = PS->bHasNumberFormat ? PS->NumberFormat : (DisplayObjective->NumberFormat.Kind != 0 ? DisplayObjective->NumberFormat : SidebarDefault);
		E.Score = MC_FormatScoreValue(Fmt, PS->Value);
		E.ScoreWidth = L.WidthOf(E.Score); // :673
		Entries.Add(MoveTemp(E));
	}
	// SCORE_DISPLAY_ORDER (Hud.java:119-121): value descending, then owner String.CASE_INSENSITIVE_ORDER ascending.
	Entries.Sort([](const FMCEntry& A, const FMCEntry& B)
	{
		if (A.Value != B.Value) return A.Value > B.Value; // Comparator.reversed()
		const int32 N = FMath::Min(A.Owner.Len(), B.Owner.Len());
		for (int32 i = 0; i < N; ++i)
		{
			const TCHAR CA = FChar::ToUpper(A.Owner[i]), CB = FChar::ToUpper(B.Owner[i]);
			if (CA != CB) return CA < CB; // CASE_INSENSITIVE_ORDER compares Character.toUpperCase per char
		}
		return A.Owner.Len() < B.Owner.Len(); // shorter string first when one is a prefix of the other
	});
	if (Entries.Num() > 15) Entries.SetNum(15); // .limit(15L) (:666)

	const int32 ObjectiveDisplayNameWidth = L.WidthOf(DisplayObjective->DisplayName); // :676
	const int32 SpacerWidth = L.WidthOf(MCPlainText(TEXT(": "))); // :677, SPACER = ": " (:127)
	int32 BiggestWidth = ObjectiveDisplayNameWidth; // :678
	for (const FMCEntry& E : Entries)
		BiggestWidth = FMath::Max(BiggestWidth, L.WidthOf(E.Name) + (E.ScoreWidth > 0 ? SpacerWidth + E.ScoreWidth : 0)); // :680-682

	const int32 Width = BiggestWidth; // :684
	const int32 EntriesCount = Entries.Num();
	const int32 Height = EntriesCount * 9; // :686
	const int32 Bottom = GuiH / 2 + Height / 3; // :687, Java int division truncates toward zero
	const int32 Left = GuiW - Width - 3; // :689
	const int32 Right = GuiW - 3 + 2; // :690
	const int32 BackgroundColor = MCTextBackgroundArgb(0.3F); // options.getBackgroundColor(0.3F) (H:692, Options.java:1535-1541 live: backgroundForChatOnly keeps 0.3F, else textBackgroundOpacity)
	const int32 HeaderBackgroundColor = MCTextBackgroundArgb(0.4F); // :693, same with 0.4F
	const int32 HeaderY = Bottom - EntriesCount * 9; // :694
	L.Fill(Left - 2, HeaderY - 9 - 1, Right, HeaderY - 1, HeaderBackgroundColor); // :695
	L.Fill(Left - 2, HeaderY - 1, Right, Bottom, BackgroundColor); // :696
	L.String(DisplayObjective->DisplayName, Left + Width / 2 - ObjectiveDisplayNameWidth / 2, HeaderY - 9, -1, false); // :697, shadow false
	for (int32 i = 0; i < EntriesCount; ++i) // :699-704
	{
		const FMCEntry& E = Entries[i];
		const int32 Y = Bottom - (EntriesCount - i) * 9; // :701
		L.String(E.Name, Left, Y, -1, false); // :702
		L.String(E.Score, Right - E.ScoreWidth, Y, -1, false); // :703
	}
}