// MCRealmsScrBackup.cpp: ports of com/mojang/realmsclient/gui/screens/configuration: RealmsBackupInfoScreen.java (RBI) and
// RealmsBackupScreen.java (RBS).
#include "Gui/MCRealmsScreens.h"
#include "Gui/MCGuiDraw.h" // MCGui_Width, for the button widths of RBS:186,194
#include "MCUnreal.h"      // LogMCUnreal, for the LOGGER.error of RBS:114

// Integer.parseInt (Integer.java): an optional sign, then one or more digits, and the value fits an int; anything else throws.
static bool RlmX_Backup_ParseInt(const FString& S, int32& Out)
{
	int32 At = 0; const bool bNeg = !S.IsEmpty() && S[0] == TEXT('-');
	if (!S.IsEmpty() && (S[0] == TEXT('-') || S[0] == TEXT('+'))) At = 1;
	if (At >= S.Len()) return false;
	int64 V = 0;
	for (; At < S.Len(); ++At)
	{
		if (S[At] < TEXT('0') || S[At] > TEXT('9')) return false;
		V = V * 10 + (S[At] - TEXT('0'));
		if (V > 2147483648LL) return false;
	}
	Out = bNeg ? (int32)(-V) : (int32)V;
	return bNeg ? V <= 2147483648LL : V <= 2147483647LL;
}

// RBI:69-75 gameModeMetadata: GAME_MODES = SURVIVAL, CREATIVE, ADVENTURE (RealmsSlotOptionsScreen.java:29); the short display name is
// translatable("selectWorld.gameMode." + name) (GameType.java:18-20,41,62-64); a parse or range error is caught and gives UNKNOWN (RBI:18).
static FMCRichText RlmX_Backup_GameMode(const FString& Value)
{
	const TCHAR* const Names[] = { TEXT("survival"), TEXT("creative"), TEXT("adventure") };
	int32 V = 0;
	if (RlmX_Backup_ParseInt(Value, V) && V >= 0 && V < 3) return Rlm_T(*(FString(TEXT("selectWorld.gameMode.")) + Names[V]));
	return Rlm_T(TEXT("mco.backup.unknown"));
}

// RBI:61-67 gameDifficultyMetadata: DIFFICULTIES = PEACEFUL, EASY, NORMAL, HARD (RealmsSlotOptionsScreen.java:27); the display name is
// translatable("options.difficulty." + key) (Difficulty.java:11-14,30-32); a parse or range error is caught and gives UNKNOWN.
static FMCRichText RlmX_Backup_Difficulty(const FString& Value)
{
	const TCHAR* const Names[] = { TEXT("peaceful"), TEXT("easy"), TEXT("normal"), TEXT("hard") };
	int32 V = 0;
	if (RlmX_Backup_ParseInt(Value, V) && V >= 0 && V < 4) return Rlm_T(*(FString(TEXT("options.difficulty.")) + Names[V]));
	return Rlm_T(TEXT("mco.backup.unknown"));
}

// RBI:77-83 parseWorldType: WorldType.valueOf(value.toUpperCase(Locale.ROOT)).getDisplayName(), a throw falls back to UNKNOWN
// (RealmsServer.java:333-350); MCRealms_WorldTypeText translates the same "mco.backup.entry.worldType.*" keys.
static FMCRichText RlmX_Backup_WorldType(const FString& Value)
{
	const TCHAR* const Names[] = { TEXT("NORMAL"), TEXT("MINIGAME"), TEXT("ADVENTUREMAP"), TEXT("EXPERIENCE"), TEXT("INSPIRATION"), TEXT("UNKNOWN") }; // RealmsServer.java:334-339
	for (int32 i = 0; i < 6; ++i)
		if (Value.Equals(Names[i], ESearchCase::IgnoreCase)) return Rlm_Lit(MCRealms_WorldTypeText((EMCRealmsWorldType)i)); // toUpperCase(ROOT) then valueOf equals a case-insensitive match on the ASCII names
	return Rlm_Lit(MCRealms_WorldTypeText(EMCRealmsWorldType::Unknown)); // :81 the exception gives UNKNOWN.getDisplayName()
}

// RBI:50-59 checkForSpecificMetadata
static FMCRichText RlmX_Backup_Value(const FString& Key, const FString& Value)
{
	const bool bGame = Key.Find(TEXT("game"), ESearchCase::IgnoreCase) != INDEX_NONE;
	if (bGame && Key.Find(TEXT("mode"), ESearchCase::IgnoreCase) != INDEX_NONE) return RlmX_Backup_GameMode(Value);             // :52-53
	if (bGame && Key.Find(TEXT("difficulty"), ESearchCase::IgnoreCase) != INDEX_NONE) return RlmX_Backup_Difficulty(Value);     // :54-55
	return Key.Equals(TEXT("world_type"), ESearchCase::CaseSensitive) ? RlmX_Backup_WorldType(Value) : Rlm_Lit(Value); // :57 key.equals("world_type") is case-sensitive on the raw key
}

// RBI:130-144 translateKey, the switch of the BackupInfoListEntry; the constants are RBI:101-111.
static FMCRichText RlmX_Backup_KeyText(const FString& Key)
{
	if (Key.Equals(TEXT("template_name"), ESearchCase::CaseSensitive)) return Rlm_T(TEXT("mco.backup.entry.templateName"));
	if (Key.Equals(TEXT("game_difficulty"), ESearchCase::CaseSensitive)) return Rlm_T(TEXT("mco.backup.entry.gameDifficulty"));
	if (Key.Equals(TEXT("name"), ESearchCase::CaseSensitive)) return Rlm_T(TEXT("mco.backup.entry.name"));
	if (Key.Equals(TEXT("game_server_version"), ESearchCase::CaseSensitive)) return Rlm_T(TEXT("mco.backup.entry.gameServerVersion"));
	if (Key.Equals(TEXT("uploaded"), ESearchCase::CaseSensitive)) return Rlm_T(TEXT("mco.backup.entry.uploaded"));
	if (Key.Equals(TEXT("enabled_packs"), ESearchCase::CaseSensitive)) return Rlm_T(TEXT("mco.backup.entry.enabledPack"));
	if (Key.Equals(TEXT("description"), ESearchCase::CaseSensitive)) return Rlm_T(TEXT("mco.backup.entry.description"));
	if (Key.Equals(TEXT("game_mode"), ESearchCase::CaseSensitive)) return Rlm_T(TEXT("mco.backup.entry.gameMode"));
	if (Key.Equals(TEXT("seed"), ESearchCase::CaseSensitive)) return Rlm_T(TEXT("mco.backup.entry.seed"));
	if (Key.Equals(TEXT("world_type"), ESearchCase::CaseSensitive)) return Rlm_T(TEXT("mco.backup.entry.worldType"));
	return Rlm_T(TEXT("mco.backup.entry.undefined")); // :142 default -> UNDEFINED
}

// ---- RBI:100-150 BackupInfoListEntry, an ObjectSelectionList.Entry: not a container ----
struct FRlmX_Backup_InfoEntry : FRlmEntry
{
	FString Key, Value;                 // RBI:112-113 key, value
	FMCRichText KeyText, ValueText;     // RBI:114-115 keyComponent, valueComponent
	FRlmX_Backup_InfoEntry(const FString& InKey, const FString& InValue) : Key(InKey), Value(InValue) // RBI:117-122
	{
		KeyText = RlmX_Backup_KeyText(Key);       // RBI:120
		ValueText = RlmX_Backup_Value(Key, Value); // RBI:121 checkForSpecificMetadata(key, value)
	}
	virtual void Draw(FRlmG& G, bool) override // extractContent (RBI:124-128)
	{
		G.L.String(KeyText, CX(), CY(), -6250336);      // RBI:126 getContentX, getContentY, -6250336
		G.L.String(ValueText, CX(), CY() + 12, -1);     // RBI:127 getContentY + 12, -1
	}
	virtual FString Narration() override { return MCNarrate_Text(TEXT("narrator.select"), { Key + TEXT(" ") + Value }); } // getNarration (RBI:146-149): this.key + " " + this.value
};

// ---- RBI:85-98 BackupInfoList, an ObjectSelectionList: bObjects true ----
struct FRlmX_Backup_InfoList : FRlmList
{
	FRlmX_Backup_InfoList(int32 InW, int32 InH, int32 InY, const FMCRealmsBackup& B) : FRlmList(true, InW, InH, InY, 36) // super(minecraft, width, layout.getContentHeight(), layout.getHeaderHeight(), 36) (RBI:86-93)
	{
		for (const TPair<FString, FString>& KV : B.Changes) AddEntry(MakeShared<FRlmX_Backup_InfoEntry>(KV.Key, KV.Value)); // RBI:94-96: the changeList != null check is always true here, forEach(addEntry) in the HashMap order
	}
};

// ---- RBI:16-151 RealmsBackupInfoScreen ----
struct FRlmX_Backup_InfoScreen : FRlmScreen
{
	FRlmScreenPtr Last;                     // RBI:19 lastScreen
	FMCRealmsBackup Backup;                 // RBI:20 backup
	FRlmFrameLayout Layout;                 // RBI:21 , HeaderAndFooterLayout.java
	TSharedPtr<FRlmX_Backup_InfoList> List; // RBI:22 @Nullable backupInfoList
	FRlmX_Backup_InfoScreen(FRlmScreenPtr InLast, const FMCRealmsBackup& InBackup) : FRlmScreen(Rlm_T(TEXT("mco.backup.info.title"))), Last(MoveTemp(InLast)), Backup(InBackup), Layout(this) {} // RBI:17,24-28 super(TITLE)
	virtual void Init() override;           // RBI:30-37
	virtual void Reposition() override { if (List.IsValid()) List->UpdateSize(W, Layout); Layout.Arrange(); } // repositionElements (RBI:39-43): updateSize then arrangeElements
	virtual void OnClose() override { Rlm_SetScreen(Last); } // onClose (RBI:45-48): setScreen(lastScreen)
};

void FRlmX_Backup_InfoScreen::Init()
{
	Layout.TitleHeader(Title); // RBI:32 addTitleHeader(TITLE, font); Title is the RBI:17 constant
	List = MakeShared<FRlmX_Backup_InfoList>(W, Layout.ContentH(), Layout.HeaderH, Backup); // RBI:33 , RBI:86-93
	Layout.Contents->Add(List.ToSharedRef());                                                                     // RBI:33 layout.addToContents
	Layout.Footer->Add(Rlm_Button(Rlm_T(TEXT("gui.back")), [this] { OnClose(); }));                               // RBI:34 GUI_BACK (CommonComponents.java), the default width 150
	Reposition();                                                                                                 // RBI:35
	AddAll(Layout);                                                                                               // RBI:36 layout.visitWidgets(addRenderableWidget)
}

FRlmScreenPtr RlmScr_BackupInfo(FRlmScreenPtr Last, const FMCRealmsBackup& Backup)
{
	return MakeShared<FRlmX_Backup_InfoScreen>(MoveTemp(Last), Backup); // RBI:24-28
}

// ---- RBS:37, named here for the Entry of RBS:171, the Java inner class that reaches the outer screen ----
struct FRlmX_Backup_Screen;

// ---- RBS:171-299 Entry, a ContainerObjectSelectionList.Entry: the buttons are the children (RBS:257-265) ----
struct FRlmX_Backup_Entry : FRlmEntry
{
	FRlmX_Backup_Screen* Scr;                                  // RBS:184,192,211,238-251: the inner class reaches the outer screen
	int32 Index;                                               // the position in Scr->Backups, Java' RBS:211
	TSharedPtr<FRlmButton> Restore, Changes;                   // RBS:174-175 @Nullable restoreButton, changesButton
	FRlmX_Backup_Entry(FRlmX_Backup_Screen* InScr, int32 InIndex); // RBS:178-199, defined below: it needs the complete screen
	static void AddToChangeList(FMCRealmsBackup& B, const FString& Key); // RBS:227-235, defined below
	FString NarrationFor(const FMCRichText& Msg) const;        // RBS:201-208, defined below
	void PopulateChangeList(FMCRealmsBackup& B);               // RBS:210-225, defined below
	void RestoreClicked();                                     // RBS:237-255, defined below
	void RestoreConfirmed();                                   // RBS:247-252, defined below
	virtual TArray<FRlmPtr> Kids() override { TArray<FRlmPtr> R; if (Changes.IsValid()) R.Add(Changes.ToSharedRef()); if (Restore.IsValid()) R.Add(Restore.ToSharedRef()); return R; } // children() (RBS:257-260) and narratables() (RBS:262-265); the order of the adds, RBS:189 then RBS:197
	virtual void Draw(FRlmG& G, bool) override;                // extractContent (RBS:267-298), defined below
};

// ---- RBS:152-169 BackupObjectSelectionList, a ContainerObjectSelectionList: bObjects false ----
struct FRlmX_Backup_List : FRlmList
{
	FRlmX_Backup_List(int32 InW, int32 InH, int32 InY) : FRlmList(false, InW, InH, InY, 36) {} // super(minecraft, width, layout.getContentHeight(), layout.getHeaderHeight(), 36) (RBS:155-163); ITEM_HEIGHT 36 (RBS:153)
	virtual int32 RowW() const override { return 300; }        // getRowWidth (RBS:165-168)
};

// ---- RBS:37-300 RealmsBackupScreen ----
struct FRlmX_Backup_Screen : FRlmScreen
{
	FRlmConfigureRef Last;                  // RBS:47 lastScreen (RealmsConfigureWorldScreen)
	FMCRealmsServerRef Server;              // RBS:53 serverData
	int32 SlotId;                           // RBS:51 slotId
	TArray<FMCRealmsBackup> Backups;        // RBS:48 backups; the entries mutate the Changes and bUploaded of these very objects (RBS:230-233) and the info screen is opened with them (RBS:184)
	FRlmFrameLayout Layout;                 // RBS:50
	TSharedPtr<FRlmX_Backup_List> List;     // RBS:49 @Nullable backupList
	TSharedPtr<FRlmButton> Download;        // RBS:52 @Nullable downloadButton
	bool bNoBackups = false;                // RBS:54 noBackups
	FRlmX_Backup_Screen(FRlmConfigureRef InLast, FMCRealmsServerRef InServer, int32 InSlot)
		: FRlmScreen(Rlm_T(TEXT("mco.configure.world.backup"))), Last(MoveTemp(InLast)), Server(MoveTemp(InServer)), SlotId(InSlot), Layout(this) {} // RBS:39,56-61 super(TITLE)
	virtual void Init() override;           // RBS:63-74
	virtual void Render(FRlmG& G) override; // extractRenderState (RBS:76-84), defined below
	virtual void Reposition() override { Layout.Arrange(); if (List.IsValid()) List->UpdateSize(W, Layout); } // repositionElements (RBS:86-92): arrangeElements first, then updateSize
	virtual void OnClose() override { Rlm_SetScreen(Last); } // onClose (RBS:120-123): setScreen(lastScreen)
	void Fetch();                           // fetchRealmsBackups (RBS:94-118), defined below
	void DownloadClicked();                 // RBS:125-150, defined below
	void DownloadConfirmed();               // RBS:132-148, defined below
};

FRlmX_Backup_Entry::FRlmX_Backup_Entry(FRlmX_Backup_Screen* InScr, int32 InIndex) : Scr(InScr), Index(InIndex) // RBS:178-179
{
	bContainer = true; // ContainerObjectSelectionList.Entry (RBS:171): mouse and focus go to the kids
	FMCRealmsBackup& B = Scr->Backups[Index]; // the Backup of the list itself, the object the info screen is opened with (RBS:184)
	PopulateChangeList(B);                    // RBS:180
	const FMCRichText Tip = Rlm_T(TEXT("mco.backup.changes.tooltip")); // RBS:41 HAS_CHANGES_TOOLTIP
	if (!B.Changes.IsEmpty()) // RBS:181: populateChangeList filled it
	{
		Changes = MakeShared<FRlmButton>(Tip, [this] { Rlm_SetScreen(RlmScr_BackupInfo(Scr->Self(), Scr->Backups[Index])); }, 8 + MCGui_Width(Tip)); // RBS:182-188 builder(HAS_CHANGES_TOOLTIP, var2 ->
		Changes->Narration = NarrationFor(Tip); // RBS:187 .createNarration(this::narrationForBackupEntry)
	}
	if (!Scr->Server->bExpired) // RBS:192: no restore button on an expired realm
	{
		Restore = MakeShared<FRlmButton>(Rlm_T(TEXT("mco.backup.button.restore")), [this] { RestoreClicked(); }, 8 + MCGui_Width(Tip)); // RBS:40,193-194 RESTORE_TOOLTIP; Java measures it with the width of HAS_CHANGES_TOOLTIP, ported as it is
		Restore->Narration = NarrationFor(Restore->Msg); // RBS:195 .createNarration(this::narrationForBackupEntry)
	}
}

void FRlmX_Backup_Entry::AddToChangeList(FMCRealmsBackup& B, const FString& Key) // RBS:227-235
{
	if (Key.Contains(TEXT("uploaded"), ESearchCase::CaseSensitive)) // RBS:228
	{
		FMCRealmsBackup::Put(B.Changes, Key, Rlm_LocalDate(B.LastModifiedMs, true)); // RBS:229-230 changeList.put(key, SHORT_DATE_FORMAT.format(lastModifiedDate())); SHORT_DATE_FORMAT is ofLocalizedDateTime(SHORT) (Util.java:516-518), date and time
		B.bUploaded = true; // RBS:231 uploadedVersion = true
	}
	else
	{
		const FString* V = B.Meta(Key); // RBS:233
		FMCRealmsBackup::Put(B.Changes, Key, V ? *V : FString());
	}
}

FString FRlmX_Backup_Entry::NarrationFor(const FMCRichText& Msg) const // RBS:201-208 narrationForBackupEntry
{
	// joinForNarration joins with ". " (CommonComponents.java:30,66-77); the default narration supplier is the Button's own
	// gui.narrate.button with its message (Button.java:45-47 with AbstractWidget.java:91-97).
	return MCNarrate_Text(TEXT("mco.backup.narration"), { Rlm_LocalDate(Scr->Backups[Index].LastModifiedMs, true) }) + TEXT(". ") + MCNarrate_Text(TEXT("gui.narrate.button"), { MCTextString(Msg) }); // RBS:204 the age argument is the formatted date (RBS:239)
}

void FRlmX_Backup_Entry::PopulateChangeList(FMCRealmsBackup& B) // RBS:210-225
{
	if (Index == Scr->Backups.Num() - 1) return; // RBS:212: the oldest backup has nothing to compare with
	const FMCRealmsBackup& Older = Scr->Backups[Index + 1]; // RBS:213 backups.get(index + 1)
	for (const TPair<FString, FString>& KV : B.Metadata) // RBS:215 for (String key : backup.metadata.keySet())
	{
		const FString* Old = Older.Meta(KV.Key); // olderBackup.metadata.containsKey(key) (RBS:216)
		if (!KV.Key.Contains(TEXT("uploaded"), ESearchCase::CaseSensitive) && Old)
		{
			if (!Old->Equals(KV.Value, ESearchCase::CaseSensitive)) AddToChangeList(B, KV.Key); // RBS:217-219: only when the value differs
		}
		else AddToChangeList(B, KV.Key); // RBS:216,220-221: "uploaded" key or the older backup has no such key
	}
}

void FRlmX_Backup_Entry::RestoreClicked() // RBS:237-255
{
	const FMCRealmsBackup& B = Scr->Backups[Index];
	const FMCRichText Age = Rlm_AgeFrom(B.LastModifiedMs); // RBS:238 RealmsUtil.convertToAgePresentationFromInstant(lastModified)
	const FMCRichText Msg = Rlm_T(TEXT("mco.configure.world.restore.question.line1"), { Rlm_LocalDate(B.LastModifiedMs, true), MCTextString(Age) }); // RBS:239-240 translatable with the formatted date and the age
	// Me keeps the entry alive until the answer is done, like the Java lambda holds this.
	Rlm_SetScreen(RlmPopup_Warning(Scr->Self(), Msg, [this, Me = StaticCastSharedRef<FRlmEntry>(AsShared())](FRlmPopup&) { RestoreConfirmed(); })); // RBS:241-254 warningPopupScreen (RealmsPopups.java:32-38)
}

void FRlmX_Backup_Entry::RestoreConfirmed() // RBS:247-252
{
	const FRlmConfigureRef NewScreen = Scr->Last->NewScreen(); // RBS:248 lastScreen.getNewScreen() (RealmsConfigureWorldScreen.java:422-426)
	Rlm_SetScreen(RlmScr_LongTask(NewScreen, { RlmTask_Restore(Scr->Backups[Index], Scr->Server->Id, NewScreen) })); // RBS:251
}

void FRlmX_Backup_Entry::Draw(FRlmG& G, bool) // extractContent (RBS:267-298)
{
	const FMCRealmsBackup& B = Scr->Backups[Index];
	const int32 Mid = CYMid();                       // RBS:269 getContentYMiddle
	const int32 Y1 = Mid - 9 - 2, Y2 = Mid + 2;      // RBS:270-271 firstLineYPos, secondLineYPos
	const int32 Color = B.bUploaded ? -8388737 : -1; // RBS:272 uploadedVersion ? -8388737 : -1
	G.L.String(Rlm_T(TEXT("mco.backup.entry"), { MCTextString(Rlm_AgeFrom(B.LastModifiedMs)) }), CX(), Y1, Color);            // RBS:273-279 translatable("mco.backup.entry", convertToAgePresentationFromInstant(lastModified))
	G.L.String(Rlm_Lit(Rlm_LocalDate(B.LastModifiedMs, true)), CX(), Y2, -11776948);                                          // RBS:280-282 SHORT_DATE_FORMAT.format(lastModifiedDate()), -11776948
	int32 IconX = 0;                                 // RBS:283 iconXOffet
	const int32 IconY = CYMid() - 10;                // RBS:284 iconYPos
	if (Restore.IsValid())                           // RBS:285-290
	{
		IconX += Restore->GetW() + 8;                // RBS:286
		Restore->SetPos(CRight() - IconX, IconY);    // RBS:287-288 setX(getContentRight() - iconXOffet), setY
		Restore->Render(G);                          // RBS:289 extractRenderState
	}
	if (Changes.IsValid())                           // RBS:292-297
	{
		IconX += Changes->GetW() + 8;                // RBS:293
		Changes->SetPos(CRight() - IconX, IconY);    // RBS:294-295
		Changes->Render(G);                          // RBS:296
	}
}

void FRlmX_Backup_Screen::Init()
{
	Layout.TitleHeader(Title); // RBS:65 addTitleHeader(TITLE, font); Title is the RBS:39 constant
	List = MakeShared<FRlmX_Backup_List>(W, Layout.ContentH(), Layout.HeaderH); // RBS:66 , RBS:155-163
	Layout.Contents->Add(List.ToSharedRef());                                                       // RBS:66 layout.addToContents
	const TSharedRef<FRlmLinear> Row = Rlm_Row(8);                                                  // RBS:67 LinearLayout.horizontal().spacing(8)
	Layout.Footer->Add(Row);                                                                        // RBS:67 layout.addToFooter(footer)
	Download = Row->Add(Rlm_Button(Rlm_T(TEXT("mco.backup.button.download")), [this] { DownloadClicked(); })); // RBS:43,68 DOWNLOAD_LATEST
	Download->bActive = false;                                                                      // RBS:69 active = false
	Row->Add(Rlm_Button(Rlm_T(TEXT("gui.back")), [this] { OnClose(); }));                            // RBS:70 GUI_BACK (CommonComponents.java)
	AddAll(Layout);                                                                                  // RBS:71 layout.visitWidgets(addRenderableWidget)
	Reposition();                                                                                    // RBS:72
	Fetch();                                                                                         // RBS:73
}

void FRlmX_Backup_Screen::Render(FRlmG& G)
{
	FRlmScreen::Render(G); // RBS:78 super.extractRenderState
	if (bNoBackups && List.IsValid()) G.L.Centered(Rlm_T(TEXT("mco.backup.nobackups")), W / 2, List->GetY() + List->GetH() / 2 - 9 / 2, -1); // RBS:42,79-83: width/2 - font.width(NO_BACKUPS_LABEL)/2, backupList.getY() + getHeight()/2 - 9/2
}

void FRlmX_Backup_Screen::Fetch() // fetchRealmsBackups (RBS:94-118)
{
	const int64 Realm = Server->Id; // RBS:101 serverData.id
	// RBS:95-117 the Thread with RealmsClient.getOrCreate().backupsFor is an Ask: Work on a worker thread, Done on the game thread and only
	// while this screen is open. The RealmsServiceException of RBS:113-115 is any FMCRealmsFail: it is logged and the backups stay empty.
	Ask<TArray<FMCRealmsBackup>>(
		[Realm](FMCRealmsClient& C, FMCRealmsFail& F) { return C.BackupsFor(Realm, F); }, // RBS:101 client.backupsFor(serverData.id).backups()
		[this](TArray<FMCRealmsBackup>& V, FMCRealmsFail& F)
		{
			if (F) { UE_LOG(LogMCUnreal, Error, TEXT("Couldn't request backups")); return; } // RBS:113-115 LOGGER.error; RBS:102-111 never runs
			Backups = MoveTemp(V);                                          // RBS:103
			bNoBackups = Backups.IsEmpty();                                 // RBS:104 noBackups = backups.isEmpty()
			if (!bNoBackups && Download.IsValid()) Download->bActive = true; // RBS:105-107 downloadButton.active = true
			if (List.IsValid()) // RBS:109-111
			{
				List->ClearEntries(); // replaceEntries
				for (int32 i = 0; i < Backups.Num(); ++i) List->AddEntry(MakeShared<FRlmX_Backup_Entry>(this, i)); // RBS:110 map
			}
		});
}

void FRlmX_Backup_Screen::DownloadClicked() // RBS:125-150
{
	Rlm_SetScreen(RlmPopup_Info(Self(), Rlm_T(TEXT("mco.configure.world.restore.download.question.line1")), [this, Me = Self()](FRlmPopup&) { DownloadConfirmed(); })); // RBS:126-131 infoPopupScreen(this, translatable(...), var1 -> ...)
}

void FRlmX_Backup_Screen::DownloadConfirmed() // RBS:132-148
{
	const FRlmConfigureRef NewScreen = Last->NewScreen(); // RBS:136 lastScreen.getNewScreen() (RealmsConfigureWorldScreen.java:422-426)
	FString Name = Server->bName ? Server->Name : FString(); // RBS:141-142 Objects.requireNonNullElse(serverData.name, "")
	Name += FString::Printf(TEXT(" (%s)"), *Server->Slot(Server->ActiveSlot).Options.GetSlotName(Server->ActiveSlot)); // RBS:142 " (" + slots.get(activeSlot).options.getSlotName(activeSlot) + ")"
	Rlm_SetScreen(RlmScr_LongTask(NewScreen, { RlmTask_Download(Server->Id, SlotId, Name, Self()) })); // RBS:135 RBS:135-147 , DownloadTask.java:22-27
}

FRlmScreenPtr RlmScr_Backups(FRlmConfigureRef Last, FMCRealmsServerRef Server, int32 Slot)
{
	return MakeShared<FRlmX_Backup_Screen>(MoveTemp(Last), MoveTemp(Server), Slot); // RBS:56-61
}