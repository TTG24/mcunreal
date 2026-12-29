// MCTabList.cpp — Q12: player list. Citations: PlayerTabOverlay.java (PT), PlayerFaceExtractor.java (PF),
// PlayerInfo.java (PI), ClientPacketListener.java (CPL), ClientboundPlayerInfoUpdatePacket.java (CU),
// ClientboundPlayerInfoRemovePacket.java (CR), ClientboundTabListPacket.java (CT), ByteBufCodecs.java (BB),
// FriendlyByteBuf.java (FB), Utf8String.java (US), GameType.java (GT), RemoteChatSession.java (RC),
// ProfilePublicKey.java (PK) under mc264src.
#include "Gui/MCTabList.h"
#include "Algo/Sort.h" // Algo::StableSort
#include "Gui/MCGuiDraw.h"    // MCGui_Split = Font.split (PT:178, :187)
#include "Gui/MCHud.h"        // GMCHud.bKeepChat: a new configuration of the same connection
#include "Gui/MCNarrator.h"   // GMCNarrator.SaySystemNow (PT:88)
#include "Gui/MCTooltip.h"    // MCLang (PT:88 multiplayer.player.list.narration)
#include "Player/MCOptions.h" // GMCOptions.Get (PT:207 options.getBackgroundColor, Options.java:1543-1545)
#include "Gui/MCGameScreens.h" // GMCGameScreens.Conn — the local player's connection (CPL:1894 player.getUUID check)
#include "Net/MCConnection.h"  // UMCConnection::GetProfileId / JoinGameGameType (CPL:1894-1895)
#include "Gui/MCReportScreens.h" // MCReportUi_Removed
#include "Player/MCPhysics.h"  // GMCPlayer — onGameModeChanged spectator delta zeroing (LocalPlayer.java:1176-1178)

#include "Windows/AllowWindowsPlatformTypes.h"
#include <Windows.h> // LCMapStringEx
#include "Windows/HideWindowsPlatformTypes.h"

// Java String.compareTo: the first UTF-16 character that differs, then the length (FString's own < ignores the case) — PLAYER_COMPARATOR team step (PT:57).
int32 MCJava_Compare(const FString& A, const FString& B)
{
	for (int32 i = 0; i < A.Len() && i < B.Len(); ++i) if (A[i] != B[i]) return (int32)A[i] - (int32)B[i];
	return A.Len() - B.Len();
}

// Character.toUpperCase / toLowerCase of one character, whatever the language of this computer is.
static TCHAR MCTabCase(TCHAR C, bool bUpper)
{
	if (C < 128) return bUpper ? (C >= 'a' && C <= 'z' ? C - 32 : C) : (C >= 'A' && C <= 'Z' ? C + 32 : C);
	WCHAR In = C, Out = C; return LCMapStringEx(LOCALE_NAME_INVARIANT, bUpper ? LCMAP_UPPERCASE : LCMAP_LOWERCASE, &In, 1, &Out, 1, nullptr, nullptr, 0) == 1 ? Out : C;
}

// Java String.compareToIgnoreCase (PT:58): character by character, first the upper case forms, then their lower case forms, at last the length.
// (Java also folds the few cased letters beyond U+FFFF, which are two characters here.)
int32 MCJava_CompareIgnoreCase(const FString& A, const FString& B)
{
	for (int32 i = 0; i < A.Len() && i < B.Len(); ++i)
	{
		if (A[i] == B[i]) continue; const TCHAR UA = MCTabCase(A[i], true), UB = MCTabCase(B[i], true); if (UA == UB) continue;
		const TCHAR LA = MCTabCase(UA, false), LB = MCTabCase(UB, false); if (LA != LB) return (int32)LA - (int32)LB;
	}
	return A.Len() - B.Len();
}

// ARGB.colorFromFloat dup of MCItemDecor.cpp:9-13 (A:313-315, :341-343; statics there are not linkable, and
// MCScreenOverlays.cpp:11 carries its own static copy): each channel = Mth.floor(v * 255.0F).
static int32 MCTabArgbFromFloat(float A, float R, float G, float B)
{
	return ((FMath::FloorToInt(A * 255.0f) & 0xFF) << 24) | ((FMath::FloorToInt(R * 255.0f) & 0xFF) << 16) | ((FMath::FloorToInt(G * 255.0f) & 0xFF) << 8) | (FMath::FloorToInt(B * 255.0f) & 0xFF);
}

// getPlayerInfos (PT:93-95): listed players sorted by PLAYER_COMPARATOR (:55-58), limit 80 (:94).
static TArray<const FMCTabList::FEntry*> MCTabGetInfos(const FMCTabList& Tab, TFunctionRef<FString(const FString&)> TeamName)
{
	TArray<const FMCTabList::FEntry*> Infos;
	for (const FMCTabList::FEntry& E : Tab.Entries) if (E.bListed) Infos.Add(&E); // CPL:2401-2403 getListedOnlinePlayers = listedPlayers
	Algo::StableSort(Infos, [&](const FMCTabList::FEntry* A, const FMCTabList::FEntry* B) // Java's sorted() is stable (TimSort)
	{
		if (A->ListOrder != B->ListOrder) return A->ListOrder > B->ListOrder; // :55 comparingInt(-getTabListOrder())
		const int32 SpecA = A->GameMode == 3 ? 1 : 0, SpecB = B->GameMode == 3 ? 1 : 0; // :56 SPECTATOR ? 1 : 0 (GT:21)
		if (SpecA != SpecB) return SpecA < SpecB;
		const int32 TeamC = MCJava_Compare(TeamName(A->Name), TeamName(B->Name)); // :57 mapOrDefault(getTeam, getName, "")
		if (TeamC != 0) return TeamC < 0;
		return MCJava_CompareIgnoreCase(A->Name, B->Name) < 0; // :58 compareToIgnoreCase
	});
	if (Infos.Num() > 80) Infos.SetNum(80); // :94 limit(80L)
	return Infos;
}

// PlayerTabOverlay.extractPingIcon (:251-268): sprite by latency thresholds, blitSprite(TEXTURED, sprite, xo + slotWidth - 11, yo, 10, 8) (:267).
static void MCDrawPingIcon(FMCGuiList& L, int32 SlotWidth, int32 X, int32 Y, const FMCTabList::FEntry& Info)
{
	const TCHAR* Sprite;
	if (Info.Latency < 0) Sprite = TEXT("icon/ping_unknown");       // :253-254, PING_UNKNOWN_SPRITE :41
	else if (Info.Latency < 150) Sprite = TEXT("icon/ping_5");      // :255-256, PING_5_SPRITE :46
	else if (Info.Latency < 300) Sprite = TEXT("icon/ping_4");      // :257-258, PING_4_SPRITE :45
	else if (Info.Latency < 600) Sprite = TEXT("icon/ping_3");      // :259-260, PING_3_SPRITE :44
	else if (Info.Latency < 1000) Sprite = TEXT("icon/ping_2");     // :261-262, PING_2_SPRITE :43
	else Sprite = TEXT("icon/ping_1");                              // :263-264, PING_1_SPRITE :42
	L.Sprite(Sprite, X + SlotWidth - 11, Y, 10, 8); // :267
}

// ClientPacketListener.handlePlayerInfoUpdate (:1862-1882) applied to this struct's store.
void FMCTabList::ReadUpdate(FMCReader& R, TFunctionRef<FMCRichText(const FNbtTag&)> Text)
{
	// CU:79 input.readEnumSet(Action): writeFixedBitSet(mask, 8) = ceil(8/8) = 1 byte, BitSet.valueOf little-endian (FB:104-127, :529-533); bit i = action ordinal i (CU:115-140 ids 0..7).
	const uint8 ActionBits = R.ReadUByte();
	auto Has = [ActionBits](int32 Idx) { return ((ActionBits >> Idx) & 1) != 0; };
	const int32 Count = R.ReadVarInt(); // CU:80 ByteBufCodecs.list() (BB:485-487) = readCount(Integer.MAX_VALUE) (BB:446-457) = plain VarInt count
	for (int32 i = 0; i < Count; ++i)
	{
		const FGuid Id = R.ReadUUID(); // CU:68 entryCodec readUUID (:62)

		// Payloads are read in EnumSet iteration order = ordinal order (CU:64-66, :70-72).
		FString Name, SkinTex, SkinSig;
		if (Has(0)) // ADD_PLAYER (CU:115-123)
		{
			Name = R.ReadUtf(64); // PLAYER_NAME = stringUtf8(16) (BB:255): VarInt byte length + UTF-8 (US:10-31); lenient clamp instead of Java's throw
			const int32 PropCount = R.ReadVarInt(); // GAME_PROFILE_PROPERTIES readCount(input, 16) (BB:229-231)
			for (int32 p = 0; p < PropCount; ++p)
			{
				const FString PName = R.ReadUtf(256);  // BB:235 Utf8String.read(input, 64)
				const FString PValue = R.ReadUtf();    // BB:236 Utf8String.read(input, 32767)
				const FString PSig = R.ReadBool() ? R.ReadUtf(4096) : FString(); // BB:237 signature readNullable(Utf8String.read(in, 1024))
				if (PName == TEXT("textures")) { SkinTex = PValue; SkinSig = PSig; } // card: SkinTexture = the "textures" property value (multimap put, BB:239: last wins)
			}
		}
		FMCChatKey ChatKey; if (Has(1) && R.ReadBool()) // INITIALIZE_CHAT (CU:124-128): readNullable(RemoteChatSession.Data)
		{
			ChatKey.Session = R.ReadUUID(); ChatKey.Expires = R.ReadLong(); const int32 KeyLen = R.ReadVarInt(); ChatKey.Key = R.ReadBytes(KeyLen); const int32 SigLen = R.ReadVarInt(); ChatKey.LastSig = R.ReadBytes(SigLen);
		}
		int32 GameMode = 0;
		if (Has(2)) GameMode = FMath::Clamp(R.ReadVarInt(), 0, 3); // UPDATE_GAME_MODE (CU:130): GameType.STREAM_CODEC = enumCodec VarInt id, out-of-range ZERO -> index 0 (GT:25; BB:653-658; ids GT:18-21)
		bool bListed = false;
		if (Has(3)) bListed = R.ReadBool();  // UPDATE_LISTED (CU:132)
		int32 Latency = 0;
		if (Has(4)) Latency = R.ReadVarInt(); // UPDATE_LATENCY (CU:133)
		bool bHasDisplay = false;
		FMCRichText Display;
		if (Has(5)) // UPDATE_DISPLAY_NAME (CU:134-138): readNullable(ComponentSerialization.TRUSTED_STREAM_CODEC) = bool + one NBT tag
		{
			bHasDisplay = R.ReadBool();
			if (bHasDisplay)
			{
				FNbtTag Tag;
				if (FMCNbt_ReadTag(R, Tag, true)) Display = Text(Tag);
			}
		}
		int32 ListOrder = 0;
		if (Has(6)) ListOrder = R.ReadVarInt(); // UPDATE_LIST_ORDER (CU:139)
		bool bHat = false;
		if (Has(7)) bHat = R.ReadBool(); // UPDATE_HAT (CU:140)

		// CPL:1865-1870 newEntries (CU:105-107): ADD_PLAYER creates PlayerInfo via putIfAbsent — an existing player keeps its old profile.
		if (Has(0) && Find(Id) == nullptr)
		{
			FEntry& E = Entries.AddDefaulted_GetRef();
			E.Id = Id;
			E.Name = Name;                // CPL:1866
			E.SkinTexture = SkinTex; E.SkinSignature = SkinSig;
			E.GameMode = 0;               // PI:18 gameMode = GameType.DEFAULT_MODE = SURVIVAL
			E.Latency = 0;                // PI:19
			E.ListOrder = 0;              // PI:24 tabListOrder
			E.bListed = false;            // listedPlayers only via UPDATE_LISTED (CPL:1900-1905)
			E.bShowHat = true;            // PI:21 showHat = true
			E.bHasDisplay = false;        // PI:20 tabListDisplayName null
			Discovered.Add(Name, Id); // CPL:1869 getPlayerSocialManager().addPlayer(info) -> SocialInteractionsScreen.onAddPlayer
		}
		FEntry* E = nullptr;
		for (FEntry& Candidate : Entries) if (Candidate.Id == Id) { E = &Candidate; break; }
		if (E && Has(1)) { const bool bGood = ChatKey.Has() && GMCSignedChat.Accept(ChatKey, Id); E->Chat = bGood ? MoveTemp(ChatKey) : FMCChatKey(); E->Chat.LastSig.Reset(); } // initializeChatSession
		if (E == nullptr) continue; // CPL:1873-1875: update for unknown player is ignored (warn)
		if (Has(2))
		{
			// CPL:1893-1896: mode differs and the entry is the local player -> player.onGameModeChanged(entry.gameMode())
			if (E->GameMode != GameMode && GMCGameScreens.Conn && GMCGameScreens.Conn->GetProfileId() == Id)
			{
				GMCGameScreens.Conn->JoinGameGameType = (uint8)GameMode; GMCPlayer.bSpectator = GameMode == 3; // the CHANGE_GAME_MODE game-event hook (MCConnection.cpp:3399)
				if (GameMode == 3) GMCPlayer.Delta.Y = 0.0; // LocalPlayer.onGameModeChanged (:1175-1179): SPECTATOR zeroes the delta Y
			}
			E->GameMode = GameMode; // CPL:1898 info.setGameMode(entry.gameMode())
		}
		if (Has(3)) E->bListed = bListed;         // CPL:1900-1905 listedPlayers add/remove
		if (Has(4)) E->Latency = Latency;         // CPL:1908 setLatency
		if (Has(5)) { E->bHasDisplay = bHasDisplay; if (bHasDisplay) E->Display = Display; } // CPL:1910-1911 setTabListDisplayName (nullable)
		if (Has(6)) E->ListOrder = ListOrder;     // CPL:1916-1917 setTabListOrder
		if (Has(7)) E->bShowHat = bHat;           // CPL:1913-1914 setShowHat
	}
}

// ClientboundPlayerInfoRemovePacket (:13-15): UUIDUtil list; CPL.handlePlayerInfoRemove (:1850-1860): map + listedPlayers remove.
void FMCTabList::ReadRemove(FMCReader& R)
{
	const int32 Count = R.ReadVarInt(); // UUIDUtil.STREAM_CODEC.apply(ByteBufCodecs.list()) (CR:14) = VarInt count
	for (int32 i = 0; i < Count; ++i)
	{
		const FGuid Id = R.ReadUUID(); // CR:14 profileIds element
		for (int32 j = Entries.Num() - 1; j >= 0; --j) if (Entries[j].Id == Id) { if (FEntry* S = Seen.Find(Id)) *S = Entries[j]; /* Java keeps the same PlayerInfo object */ Entries.RemoveAt(j); } // CPL:1855-1858 playerInfoMap.remove +
	}
}

// ClientboundTabListPacket (:11-17): header, footer — each one Component NBT tag (TRUSTED_STREAM_CODEC).
void FMCTabList::ReadHeaderFooter(FMCReader& R, TFunctionRef<FMCRichText(const FNbtTag&)> Text)
{
	FNbtTag HeaderTag, FooterTag;
	if (!FMCNbt_ReadTag(R, HeaderTag, true)) return;  // CT:12-13
	if (!FMCNbt_ReadTag(R, FooterTag, true)) return;  // CT:14-15
	Header = Text(HeaderTag);
	Footer = Text(FooterTag);
	// CPL.handleTabListCustomisation (:1837-1841): empty-string components become null.
	bHasHeader = !MCTextString(Header).IsEmpty(); // :1839 header().getString().isEmpty() ? null : header
	bHasFooter = !MCTextString(Footer).IsEmpty(); // :1840
}

// PlayerTabOverlay.reset (:346-349): header = footer = null. Entries live in the connection's playerInfoMap in Java
// (CPL:1855); this struct owns the store, so Reset also clears it (disconnect wipes the list).
void FMCTabList::Reset()
{
	bHasHeader = false; // PT:347
	bHasFooter = false; // PT:348
	Entries.Empty(); if (!GMCHud.bKeepChat) Seen.Empty(); // seenPlayers goes with the connection, but stays through a new configuration (CPL:897); the discovered names stay (PlayerSocialManager)
	MCReportUi_Removed(); // the screens go with the connection: an unfinished report becomes the draft (AbstractReportScreen.removed)
	HealthStates.Empty(); // healthStates is dropped when the list is hidden (PT:82-85); a reset disconnects, so wipe it too
}

const FMCTabList::FEntry* FMCTabList::Find(const FGuid& Id) const
{
	for (const FEntry& E : Entries) if (E.Id == Id) return &E;
	return nullptr;
}

// PlayerTabOverlay.setVisible (:82-91): at every change clear healthStates (:84); when the list shows, narrate
// multiplayer.player.list.narration with the listed names joined by ", " (:87-88).
void FMCTabList::SetVisible(bool bNow, TFunctionRef<FString(const FString&)> TeamName, TFunctionRef<FMCRichText(const FEntry&)> Decorate)
{
	if (bVisible == bNow) return; // :83 this.visible != visible
	HealthStates.Empty();         // :84 healthStates.clear()
	bVisible = bNow;              // :85
	if (!bNow) return;
	// :87 ComponentUtils.formatList(getPlayerInfos(), Component.literal(", "), getNameForDisplay)
	const TArray<const FEntry*> Infos = MCTabGetInfos(*this, TeamName); // getPlayerInfos (:93-95)
	FString Joined;
	for (int32 i = 0; i < Infos.Num(); ++i)
	{
		if (i > 0) Joined += TEXT(", ");                              // the formatList separator literal(", ") (:87)
		Joined += MCTextString(Decorate(*Infos[i]));                  // getNameForDisplay (:72-80) as its plain text
	}
	// :88 narrator().saySystemNow(Component.translatable("multiplayer.player.list.narration", [players]));
	// each %s takes the next arg in order, the same substitution as MCHud.cpp:658-668
	FString Msg = MCLang(TEXT("multiplayer.player.list.narration"));
	const int32 Slot = Msg.Find(TEXT("%s"), ESearchCase::CaseSensitive);
	if (Slot != INDEX_NONE) Msg = Msg.Left(Slot) + Joined + Msg.RightChop(Slot + 2);
	GMCNarrator.SaySystemNow(Msg);
}

// PlayerTabOverlay.extractContents (:111-249), driven by extractRenderState (:98-109). GuiH is unused: the Java
// layout only reads screenWidth (:107, :172-175). The scoreboard objective column is the MCTabScore pair
// (widthForScore :161-170, score/hearts per row :227-233 + :270-336).
void FMCTabList::Draw(FMCGuiList& L, int32 GuiW, int32 GuiH, bool bShowHeads, const FMCScoreboard& Board, const FString* ListObjectiveName, int32 GuiTicks, TFunctionRef<FString(const FString& Name)> TeamName, TFunctionRef<FMCRichText(const FEntry&)> Decorate) const
{
	// extractRenderState (:99-100) DisplaySlot.java:8
	const FMCObjective* DisplayObjective = ListObjectiveName ? Board.Objectives.Find(*ListObjectiveName) : nullptr;
	// getPlayerInfos (:93-95): listed players sorted by PLAYER_COMPARATOR (:55-58), limit 80.
	const TArray<const FEntry*> Infos = MCTabGetInfos(*this, TeamName);

	// getNameForDisplay (:72-76) + maxNameWidth pass and the per-player score fields (:116-145).
	const int32 SpacerWidth = L.WidthOf(MCPlainText(TEXT(" "))); // :116 spacerWidth = font.width(" ")
	TArray<FMCRichText> Names;
	TArray<int32> EntryScores;        // :123 playerScore (ScoreDisplayEntry.score, :144)
	TArray<FMCRichText> EntryFormatted; // :124 formattedPlayerScore (null when scoreInfo == null or renderType == HEARTS)
	TArray<bool> EntryHasFormatted;
	TArray<int32> EntryScoreWidths;   // :125 playerScoreWidth = font.width(formattedPlayerScore) (:137), else 0
	int32 MaxNameWidth = 0;
	FMCNumberFormat PlayerListDefault; // :135 numberFormatOrDefault(StyledFormat.PLAYER_LIST_DEFAULT) (Objective.java:73-75)
	PlayerListDefault.Kind = 2;
	PlayerListDefault.Style.bHasColor = true;
	PlayerListDefault.Style.Color = 16777045; // StyledFormat.java:30 PLAYER_LIST_DEFAULT = Style.EMPTY.withColor(ChatFormatting.YELLOW); YELLOW RGB (ChatFormatting.java:22, code 'e' = 0xFFFF55)
	for (const FEntry* Info : Infos)
	{
		FMCRichText PlayerName;
		PlayerName = Decorate(*Info); // the caller builds the team-formatted name when there is no display name
		// decorateName (:78-80) spectator italic is the caller's Decorate job.
		Names.Add(PlayerName);
		MaxNameWidth = FMath::Max(MaxNameWidth, L.WidthOf(PlayerName)); // :122 font.width(playerName)
		int32 PlayerScore = 0;           // :123
		FMCRichText FormattedScore;      // :124 null Component
		bool bHasFormattedScore = false; // formattedPlayerScore != null (:281)
		int32 PlayerScoreWidth = 0;      // :125
		if (DisplayObjective) // :126 displayObjective != null
		{
			const FMCPlayerScore* ScoreInfo = nullptr; // :127-128 getPlayerScoreInfo(ScoreHolder.fromGameProfile(profile), objective): Scoreboard.java:160-163, holder name = profile.name() (ScoreHolder.java:49-54)
			if (const TMap<FString, FMCPlayerScore>* ForPlayer = Board.PlayerScores.Find(Info->Name)) ScoreInfo = ForPlayer->Find(ListObjectiveName ? *ListObjectiveName : FString());
			if (ScoreInfo) PlayerScore = ScoreInfo->Value; // :129-131 scoreInfo.value()
			if (DisplayObjective->RenderType != 1) // :133 renderType != HEARTS (ObjectiveCriteria.java:117-119)
			{
				if (ScoreInfo) // :134-138 formatValue(objectiveDefaultFormat) (ReadOnlyScoreInfo.java:15-17): override wins, else objective format, else PLAYER_LIST_DEFAULT
				{
					const FMCNumberFormat& Fmt = ScoreInfo->bHasNumberFormat ? ScoreInfo->NumberFormat : (DisplayObjective->NumberFormat.Kind != 0 ? DisplayObjective->NumberFormat : PlayerListDefault);
					switch (Fmt.Kind)
					{
					case 1: break; // BlankFormat.format = Component.empty() (BlankFormat.java:30-32)
					case 2: { FMCTextRun R = Fmt.Style; R.Text = FString::FromInt(PlayerScore); FormattedScore.Add(R); } break; // StyledFormat.format = literal(value).withStyle(style) (StyledFormat.java:33-35)
					case 3: FormattedScore = Fmt.FixedValue; break; // FixedFormat.format = value.copy() (FixedFormat.java:29-31)
					default: break; // Kind 0 cannot reach here: the chain always ends at PlayerListDefault
					}
					bHasFormattedScore = true; // scoreInfo != null: formattedPlayerScore non-null, even when blank
					PlayerScoreWidth = L.WidthOf(FormattedScore); // :137 font.width(formattedPlayerScore)
				}
				// :140 maxScoreWidth accumulation happens in MCTabScore_Width below
			}
		}
		EntryScores.Add(PlayerScore);           // :144 ScoreDisplayEntry
		EntryFormatted.Add(FormattedScore);
		EntryHasFormatted.Add(bHasFormattedScore);
		EntryScoreWidths.Add(PlayerScoreWidth);
	}
	// healthStates pruning (:147-150): drop states of players no longer listed.
	if (!HealthStates.IsEmpty())
	{
		TSet<FGuid> PlayerIds;
		for (const FEntry* Info : Infos) PlayerIds.Add(Info->Id); // :148 playerInfos -> profile.id() set
		for (auto It = HealthStates.CreateIterator(); It; ++It) if (!PlayerIds.Contains(It.Key())) It.RemoveCurrent(); // :149 removeIf
	}

	const int32 Slots = Infos.Num();  // :152
	int32 Rows = Slots;               // :153
	int32 Cols;
	for (Cols = 1; Rows > 20; Rows = (Slots + Cols - 1) / Cols) Cols++; // :155-158, int division truncates as in Java
	int32 MaxScoreWidth = 0;
	int32 WidthForScore = 0; // :161-170: HEARTS -> 90, else maxScoreWidth, else 0 with no objective (MCTabScore.cpp)
	MCTabScore_Width(DisplayObjective != nullptr, DisplayObjective && DisplayObjective->RenderType == 1, SpacerWidth, EntryScoreWidths, MaxScoreWidth, WidthForScore);
	const int32 SlotWidth = FMath::Min(Cols * ((bShowHeads ? 9 : 0) + MaxNameWidth + WidthForScore + 13), GuiW - 50) / Cols; // :172, showHead = onlineMode (:160)
	const int32 Xxo = GuiW / 2 - (SlotWidth * Cols + (Cols - 1) * 5) / 2; // :173
	int32 Yyo = 10;                   // :174
	int32 MaxLineWidth = SlotWidth * Cols + (Cols - 1) * 5; // :175

	// Header (:176-183): font.split(header, screenWidth - 50), widen maxLineWidth per line.
	TArray<FMCRichText> HeaderLines;
	if (bHasHeader)
	{
		MCGui_Split(Header, GuiW - 50, HeaderLines); // :178 Font.split (StringSplitter.splitLines): a word wider than the limit breaks inside the word
		for (const FMCRichText& Line : HeaderLines) MaxLineWidth = FMath::Max(MaxLineWidth, L.WidthOf(Line)); // :180-182
	}
	// Footer (:185-192).
	TArray<FMCRichText> FooterLines;
	if (bHasFooter)
	{
		MCGui_Split(Footer, GuiW - 50, FooterLines); // :187 font.split, same mid-word breaking as the header
		for (const FMCRichText& Line : FooterLines) MaxLineWidth = FMath::Max(MaxLineWidth, L.WidthOf(Line)); // :189-191
	}

	const int32 BgInvisible = INT_MIN; // :195, :206, :241 Integer.MIN_VALUE fill colour
	if (!HeaderLines.IsEmpty()) // :194 headerLines != null
	{
		L.Fill(GuiW / 2 - MaxLineWidth / 2 - 1, Yyo - 1, GuiW / 2 + MaxLineWidth / 2 + 1, Yyo + HeaderLines.Num() * 9, BgInvisible); // :195
		for (const FMCRichText& Line : HeaderLines) // :197-201
		{
			const int32 LineWidth = L.WidthOf(Line); // :198
			L.String(Line, GuiW / 2 - LineWidth / 2, Yyo, -1); // :199 graphics.text(font, line, x, y, -1)
			Yyo += 9; // :200
		}
		Yyo++; // :203
	}

	L.Fill(GuiW / 2 - MaxLineWidth / 2 - 1, Yyo - 1, GuiW / 2 + MaxLineWidth / 2 + 1, Yyo + Rows * 9, BgInvisible); // :206
	// :207 options.getBackgroundColor(553648127) (Options.java:1543-1545): backgroundForChatOnly keeps the passed
	// default, else textBackgroundOpacity black via ARGB.colorFromFloat; the same option read as the chat's (MCHudChat.cpp:1454-1457).
	const int32 Background = GMCOptions.Get(TEXT("backgroundForChatOnly")) != 0.0 ? 553648127 : MCTabArgbFromFloat((float)GMCOptions.Get(TEXT("textBackgroundOpacity")), 0, 0, 0);

	for (int32 i = 0; i < Slots; i++) // :209
	{
		const int32 Col = i / Rows;  // :210 (Rows > 0 whenever Slots > 0, so the loop body never divides by zero)
		const int32 Row = i % Rows;  // :211
		int32 Xox = Xxo + Col * SlotWidth + Col * 5; // :212
		const int32 Yoy = Yyo + Row * 9;             // :213
		L.Fill(Xox, Yoy, Xox + SlotWidth, Yoy + 8, Background); // :214
		if (i < Infos.Num()) // :215 always true (Slots == playerInfos.size()), kept for fidelity
		{
			const FEntry* Info = Infos[i];       // :216
			const FMCRichText& PlayerName = Names[i]; // :217 entriesToDisplay.get(i).name
			if (bShowHeads) // :219 showHead = onlineMode (:160)
			{
				// :220-221 flip = playerByUUID != null && AvatarRenderer.isPlayerUpsideDown(playerByUUID);
				// isPlayerUpsideDown (AvatarRenderer.java:290-292) = isUpsideDownName(gameProfile.name()),
				// case-sensitive "Dinnerbone"/"Grumm" (LivingEntityRenderer.java:233-235). The entry carries the profile name;
				// everyone listed is in the level, so the playerByUUID != null gate always holds.
				const bool bFlip = Info->Name == TEXT("Dinnerbone") || Info->Name == TEXT("Grumm");
				// PF:37-53 blit(TEXTURED, texture, x, y, 8, skinHeadV=8+(flip?8:0), 8, 8, skinHeadHeight=8*(flip?-1:1), ..., 64, 64, -1):
				// head region u=8 v=8 (PF:12-15, :20-21); flipped: v=16 at the top down to v=8 ("headf:"/"hatf:" ids, MCGuiDraw.cpp:1238-1240).
				L.Texture(FString::Printf(TEXT("%s:%s"), bFlip ? TEXT("headf") : TEXT("head"), *Info->Id.ToString()), Xox, Yoy, 8, 8, 8, 8, 64, 64, -1); // :222 PlayerFaceExtractor.extractRenderState(..., xo, yo, 8, showHat, flip, -1)
				if (Info->bShowHat) // PF:50-52 extractHat: same region with u=40 (PF:16-17, :58-60), flipped the same way (:58-59)
					L.Texture(FString::Printf(TEXT("%s:%s"), bFlip ? TEXT("hatf") : TEXT("hat"), *Info->Id.ToString()), Xox, Yoy, 40, 8, 8, 8, 64, 64, -1);
				Xox += 9; // :223
			}
			// :226 graphics.text(font, name, xo, yo, spectator ? -1862270977 : -1) (GT:21 SPECTATOR = 3)
			L.String(PlayerName, Xox, Yoy, Info->GameMode == 3 ? -1862270977 : -1);
			if (DisplayObjective && Info->GameMode != 3) // :227 displayObjective != null && gameMode != SPECTATOR (GT:21)
			{
				const int32 Left = Xox + MaxNameWidth + 1; // :228 left = xo + maxNameWidth + 1
				const int32 Right = Left + WidthForScore;  // :229 right = left + widthForScore
				if (Right - Left > 5) // :230
					MCTabScore_Draw(L, Yoy, Left, Right, EntryScores[i], EntryFormatted[i], EntryHasFormatted[i], EntryScoreWidths[i], DisplayObjective->RenderType == 1, Info->Id, HealthStates, GuiTicks); // :231 extractTablistScore(displayObjective, yo, displayInfo, left, right, profile.id(), graphics) (:270-284)
			}
			MCDrawPingIcon(L, SlotWidth, Xox - (bShowHeads ? 9 : 0), Yoy, *Info); // :235 extractPingIcon(graphics, slotWidth, xo - (showHead ? 9 : 0), yo, info)
		}
	}

	if (!FooterLines.IsEmpty()) // :239 footerLines != null
	{
		Yyo += Rows * 9 + 1; // :240
		L.Fill(GuiW / 2 - MaxLineWidth / 2 - 1, Yyo - 1, GuiW / 2 + MaxLineWidth / 2 + 1, Yyo + FooterLines.Num() * 9, BgInvisible); // :241
		for (const FMCRichText& Line : FooterLines) // :243-247
		{
			const int32 LineWidth = L.WidthOf(Line); // :244
			L.String(Line, GuiW / 2 - LineWidth / 2, Yyo, -1); // :245
			Yyo += 9; // :246
		}
	}
}