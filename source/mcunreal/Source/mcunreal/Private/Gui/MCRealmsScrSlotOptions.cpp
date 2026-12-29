// MCRealmsScrSlotOptions.cpp: port of com/mojang/realmsclient/gui/screens/configuration/RealmsSlotOptionsScreen.java (RSO).
#include "Gui/MCRealmsScreens.h"

// RSO:27 DIFFICULTIES = PEACEFUL, EASY, NORMAL, HARD in this order; the display name is translatable("options.difficulty." + key) (Difficulty.java:11-14,30-32).
static const TCHAR* const RlmX_SlotOptions_Difficulty[] = { TEXT("peaceful"), TEXT("easy"), TEXT("normal"), TEXT("hard") };
// RSO:29 GAME_MODES = SURVIVAL, CREATIVE, ADVENTURE in this order; the short display name is translatable("selectWorld.gameMode." + name) (GameType.java:18-20,41,62-64).
static const TCHAR* const RlmX_SlotOptions_GameMode[] = { TEXT("survival"), TEXT("creative"), TEXT("adventure") };

// ---- RSO:25-227 RealmsSlotOptionsScreen ----
struct FRlmX_SlotOptions_Screen : FRlmScreen
{
	FRlmConfigureRef Parent;            // RSO:38 parentScreen
	FMCRealmsSlot TheSlot;              // RSO:39 slot
	EMCRealmsWorldType WorldType;       // RSO:40 worldType
	FString DefaultName;                // RSO:41 defaultSlotName
	int32 SpawnProtection = 0;          // RSO:42
	bool bForceGameMode = false;        // RSO:43
	int32 Difficulty = 2, GameMode = 0; // RSO:44-45 the difficulty and the game mode as their index in the RSO:27,29 lists
	FString WorldName;                  // RSO:46
	bool bWarning = false;              // RSO:47 @Nullable warningHeader != null
	FMCRichText Warning;                // RSO:77-79 the warning component, kept for the narration of RSO:149
	FRlmFrameLayout Layout;             // RSO:37 , HeaderAndFooterLayout.java:11,21-23
	TSharedPtr<FRlmSlider> Slider;      // RSO:48,107 @Nullable SettingsSlider spawnProtectionButton
	FRlmX_SlotOptions_Screen(FRlmConfigureRef InParent, const FMCRealmsSlot& InSlot, EMCRealmsWorldType InType, int32 ActiveSlot)
		: FRlmScreen(Rlm_T(TEXT("mco.configure.world.buttons.options"))), Parent(MoveTemp(InParent)), TheSlot(InSlot), WorldType(InType), Layout(this) // RSO:30,50-53 super(TITLE)
	{
		Difficulty = InSlot.Options.Difficulty >= 0 && InSlot.Options.Difficulty < UE_ARRAY_COUNT(RlmX_SlotOptions_Difficulty) ? InSlot.Options.Difficulty : 2; // RSO:57 findByIndex(DIFFICULTIES, difficulty, 2) (RSO:136-138)
		GameMode = InSlot.Options.GameMode >= 0 && InSlot.Options.GameMode < UE_ARRAY_COUNT(RlmX_SlotOptions_GameMode) ? InSlot.Options.GameMode : 0; // RSO:58 findByIndex(GAME_MODES, gameMode, 0)
		DefaultName = FMCRealmsOptions::DefaultSlotName(ActiveSlot); // RSO:59 slot.options.getDefaultSlotName(activeSlot) (RealmsWorldOptions.java:117-119)
		SetWorldName(TheSlot.Options.GetSlotName(ActiveSlot));       // RSO:60 setWorldName(slot.options.getSlotName(activeSlot)) (RealmsWorldOptions.java:109-115)
		if (WorldType == EMCRealmsWorldType::Normal) { SpawnProtection = TheSlot.Options.SpawnProtection; bForceGameMode = TheSlot.Options.bForceGameMode; } // RSO:61-64
		else { SpawnProtection = 0; bForceGameMode = false; }        // RSO:65-66
	}
	virtual void Init() override;                    // RSO:71-124
	virtual void Reposition() override { Layout.Arrange(); } // RSO:127-129 repositionElements: layout.arrangeElements
	virtual void OnClose() override { Rlm_SetScreen(Parent); } // RSO:132-134 onClose: gui.setScreen(parentScreen)
	virtual FString Narration() override;            // RSO:146-150, defined below
	void SetWorldName(const FString& V);             // RSO:152-158, defined below
	void SaveSettings();                             // RSO:160-194, defined below
};

void FRlmX_SlotOptions_Screen::SetWorldName(const FString& V) // RSO:152-158 setWorldName
{
	WorldName = V.Equals(DefaultName, ESearchCase::CaseSensitive) ? FString() : V; // RSO:153-157: the default slot name stores the empty string
}

FString FRlmX_SlotOptions_Screen::Narration() // RSO:146-150 getNarrationMessage
{
	if (!bWarning) return FRlmScreen::Narration();                                            // RSO:147-148 warningHeader == null -> super.getNarrationMessage
	return MCTextString(Title) + TEXT(". ") + MCTextString(Warning);                          // RSO:149 joinForNarration(title, warningHeader.getMessage()); the separator ". " (CommonComponents.java:66-77)
}

void FRlmX_SlotOptions_Screen::Init() // RSO:71-124
{
	const TSharedRef<FRlmLinear> Header = Rlm_Column(8);                                     // RSO:72 LinearLayout.vertical().spacing(8)
	Header->Default.AlignX(0.5f);                                                            // RSO:73 header.defaultCellSetting().alignHorizontallyCenter()
	Layout.Header->Add(Header);                                                              // RSO:72 layout.addToHeader(header)
	Header->Add(MakeShared<FRlmString>(Title));                                              // RSO:74 RSO:74
	switch (WorldType)                                                                       // RSO:76-81
	{
	case EMCRealmsWorldType::AdventureMap: Warning = Rlm_Color(Rlm_T(TEXT("mco.configure.world.edit.subscreen.adventuremap")), -65536); bWarning = true; break; // RSO:77 withColor(-65536)
	case EMCRealmsWorldType::Inspiration: Warning = Rlm_Color(Rlm_T(TEXT("mco.configure.world.edit.subscreen.inspiration")), -65536); bWarning = true; break;  // RSO:78
	case EMCRealmsWorldType::Experience: Warning = Rlm_Color(Rlm_T(TEXT("mco.configure.world.edit.subscreen.experience")), -65536); bWarning = true; break;    // RSO:79
	default: break;                                                                          // RSO:80 default -> null
	}
	if (bWarning)
	{
		Layout.HeaderH = 41 + 9 + 8;                                                         // RSO:83 layout.setHeaderHeight(41 + 9 + 8)
		Header->Add(MakeShared<FRlmString>(Warning));                                        // RSO:84 warningHeader
	}
	const TSharedRef<FRlmGrid> Grid = MakeShared<FRlmGrid>();                                // RSO:87
	Grid->RowGap = Grid->ColGap = 8;                                                         // RSO:87 spacing(8)
	Grid->Default.AlignX(0.5f);                                                              // RSO:88 contentGrid.defaultCellSetting().alignHorizontallyCenter()
	FRlmRows Rows(Grid, 2);                                                                  // RSO:89 contentGrid.createRowHelper(2)
	Layout.Contents->Add(Grid);                                                              // RSO:87 layout.addToContents(contentGrid)
	const TSharedRef<FRlmBox> NameBox = MakeShared<FRlmBox>(150, 20, Rlm_T(TEXT("mco.configure.world.edit.slot.name"))); // RSO:90 EditBox(font, 0, 0, 150, 20, null, WORLD_NAME_EDIT_LABEL) (EditBox.java:77-78), RSO:31
	NameBox->SetValue(WorldName);                                                            // RSO:91 RSO:91
	NameBox->Responder = [this](const FString& V) { SetWorldName(V); };                       // RSO:92 setResponder(this::setWorldName)
	const TSharedRef<FRlmLinear> LabelRow = Rlm_Column(4);                                   // RSO:93 CommonLayouts.labeledElement (CommonLayouts.java:19-21): vertical, spacing 4 (LABEL_SPACING :9)
	LabelRow->Add(MakeShared<FRlmString>(Rlm_T(TEXT("mco.configure.world.edit.slot.name")))); // RSO:93 , RSO:31
	LabelRow->Add(NameBox);                                                                  // RSO:93 the element itself
	Rows.Add(LabelRow, 2);                                                                   // RSO:93 rowHelper.addChild(..., 2)
	const TSharedRef<FRlmCycle> DiffBtn = Rows.Add(MakeShared<FRlmCycle>(Rlm_T(TEXT("options.difficulty")), 4, Difficulty, // RSO:94-98 rowHelper.addChild(CycleButton.builder(Difficulty::getDisplayName, difficulty).withValues(DIFFICULTIES).create(0, 0, 150, 20, DIFFICULTY_BUTTON, ...)), RSO:34
		[](int32 V) { return Rlm_T(*(FString(TEXT("options.difficulty.")) + RlmX_SlotOptions_Difficulty[V])); }, // RSO:95 Difficulty.java:30-32
		[this](int32 V) { Difficulty = V; }));                                               // RSO:97 (var1x, value)
	const TSharedRef<FRlmCycle> GameBtn = Rows.Add(MakeShared<FRlmCycle>(Rlm_T(TEXT("selectWorld.gameMode")), 3, GameMode, // RSO:99-103 rowHelper.addChild(...).withValues(GAME_MODES).create(0, 0, 150, 20, GAME_MODE_BUTTON, ...), RSO:33
		[](int32 V) { return Rlm_T(*(FString(TEXT("selectWorld.gameMode.")) + RlmX_SlotOptions_GameMode[V])); },  // RSO:100 GameType.java:41
		[this](int32 V) { GameMode = V; }));                                                 // RSO:102 (var1x, value)
	const TSharedRef<FRlmCycle> ForceBtn = Rows.Add(Rlm_OnOff(Rlm_T(TEXT("mco.configure.world.forceGameMode")), bForceGameMode, [this](bool V) { bForceGameMode = V; })); // RSO:104-106 rowHelper.addChild(CycleButton.onOffBuilder(forceGameMode).create(...)) (CycleButton.java:88-91), FORCE_GAME_MODE_BUTTON (RSO:35)
	Slider = Rows.Add(MakeShared<FRlmSlider>(150, 20, (FMath::Clamp((double)SpawnProtection, 0.0, 16.0) - 0.0) / (16.0 - 0.0), // RSO:107 RSO:107 , RSO:200-204:
		[this](double)                                                                        // RSO:216-225 updateMessage
		{
			const FMCRichText ValueText = SpawnProtection == 0 ? Rlm_T(TEXT("options.off")) : Rlm_Lit(FString::Printf(TEXT("%d"), SpawnProtection)); // RSO:220-222 OPTION_OFF (CommonComponents.java:9) or literal(String.valueOf(spawnProtection))
			return Rlm_T(TEXT("options.generic_value"), { MCTextString(Rlm_T(TEXT("mco.configure.world.spawnProtection"))), MCTextString(ValueText) }); // RSO:217-219 optionNameValue (CommonComponents.java:62-64), SPAWN_PROTECTION_TEXT (RSO:32)
		},
		[this](double V)
		{
			if (Slider.IsValid() && Slider->bActive) SpawnProtection = (int32)(0.0 + (16.0 - 0.0) * FMath::Clamp(V, 0.0, 1.0)); // RSO:209-213 applyValue: only while active, (int)Mth.lerp(clamp(value, 0, 1), min, max); Mth.lerp = a + (b - a) * p, (int) truncates
		}));
	if (WorldType != EMCRealmsWorldType::Normal) { Slider->bActive = false; ForceBtn->bActive = false; } // RSO:108-111 spawnProtectionButton.active = false, forceGameModeButton.active = false
	if (TheSlot.IsHardcore()) { DiffBtn->bActive = false; GameBtn->bActive = false; ForceBtn->bActive = false; } // RSO:113-117 slot.isHardcore(): difficulty, gameType and forceGameMode buttons inactive
	const TSharedRef<FRlmLinear> Footer = Rlm_Row(8);                                        // RSO:119 LinearLayout.horizontal().spacing(8)
	Layout.Footer->Add(Footer);                                                              // RSO:119 layout.addToFooter(footer)
	Footer->Add(Rlm_Button(Rlm_T(TEXT("gui.continue")), [this] { SaveSettings(); }));        // RSO:120 Button.builder(GUI_CONTINUE CommonComponents.java:17
	Footer->Add(Rlm_Button(Rlm_T(TEXT("gui.cancel")), [this] { OnClose(); }));               // RSO:121 Button.builder(GUI_CANCEL CommonComponents.java:11
	AddAll(Layout);                                                                          // RSO:122 layout.visitWidgets(this::addRenderableWidget)
	Reposition();                                                                            // RSO:123 repositionElements
}

void FRlmX_SlotOptions_Screen::SaveSettings() // RSO:160-194 saveSettings
{
	const int32 DifficultyId = Difficulty; // RSO:161 findIndex(DIFFICULTIES, this.difficulty, 2) (RSO:140-143): the value is its index in the list
	const int32 GameModeId = GameMode;     // RSO:162 findIndex(GAME_MODES, this.gameMode, 0)
	FMCRealmsOptions O;                    // RSO:170-172,181 RSO:170-172,181-189 , RealmsWorldOptions.java:26-31
	if (WorldType != EMCRealmsWorldType::AdventureMap && WorldType != EMCRealmsWorldType::Experience && WorldType != EMCRealmsWorldType::Inspiration) // RSO:163-165
	{
		O.SpawnProtection = SpawnProtection; O.bForceGameMode = bForceGameMode; // RSO:171
	}
	else
	{
		O.SpawnProtection = TheSlot.Options.SpawnProtection; O.bForceGameMode = TheSlot.Options.bForceGameMode; // RSO:182,185
	}
	O.Difficulty = DifficultyId; O.GameMode = GameModeId; O.SlotName = WorldName; O.Version = TheSlot.Options.Version; O.Compatibility = TheSlot.Options.Compatibility; // RSO:171,186-188
	FMCRealmsSlot NewSlot = TheSlot; NewSlot.Options = O; // RSO:168-175,179 RSO:168-175,179-190
	Parent->SaveSlotSettings(NewSlot);    // RSO:166-167,177-178 parentScreen.saveSlotSettings(...)
}

FRlmScreenPtr RlmScr_SlotOptions(FRlmConfigureRef Parent, const FMCRealmsSlot& Slot, EMCRealmsWorldType Type, int32 ActiveSlot)
{
	return MakeShared<FRlmX_SlotOptions_Screen>(MoveTemp(Parent), Slot, Type, ActiveSlot); // RSO:50-51
}