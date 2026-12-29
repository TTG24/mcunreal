// MCRealmsScrReset.cpp: port of com/mojang/realmsclient/gui/screens/RealmsResetWorldScreen.java (RWS). R = java-src/c264.
#include "Gui/MCRealmsScreens.h"
#include "MCUnreal.h" // LogMCUnreal, for the LOGGER.error of RWS:150

struct FRlmX_Reset_Fetched // the four WorldTemplatePaginatedList of RWS:61-64; Java sets all four together at :143-148, so they travel as one answer
{
	FMCRealmsTemplateList Normal, Adventure, Experience, Inspiration;
};

struct FRlmX_Reset_FrameButton : FRlmButton // RWS:257-284 private class FrameButton extends Button
{
	FString Image; // RWS:262 private final Identifier image
	FRlmX_Reset_FrameButton(const FMCRichText& T, TFunction<void()> Press, const FString& InImage) : FRlmButton(T, MoveTemp(Press), 60, 69), Image(InImage) {} // RWS:264-267 super(0, 0, 60, 60 + 9, text, onPress, DEFAULT_NARRATION); DEFAULT_NARRATION (Button.java:17) is the default narration "gui.narrate.button" (AbstractWidget.java:95-97) = FRlmButton::Narration empty
	virtual void Contents(FRlmG& G) override // RWS:270-283 extractContents
	{
		const bool bHi = Highlighted(); // RWS:271-272 isHighlighted() = Highlighted() (AbstractWidget.java:223-230)
		const int32 Color = bHi ? -7434610 : -1; // RWS:272-275 color = -1, highlighted ARGB.colorFromFloat(1.0F, 0.56F, 0.56F, 0.56F) = 0xFF8E8E8E, Mth.floor(0.56 * 255) = 142 (as MCRealmsScrWorldsTab.cpp:86); opaque, so negative
		const int32 BX = GetX(), BY = GetY(); // RWS:277 RWS:277-278
		G.L.Texture(Image, BX + 2, BY + 2, 0, 0, 56, 56, 56, 56, Color); // RWS:279 blit(TEXTURED, image, x + 2, y + 2, 0.0F, 0.0F, 56, 56, 56, 56, 56, 56, color); FRAME_WIDTH = 2 (:260), IMAGE_SIZE = 56 (:261)
		G.L.Sprite(TEXT("widget/slot_frame"), BX, BY, 60, 60, Color); // RWS:280 blitSprite(TEXTURED, SLOT_FRAME_SPRITE, x, y, 60, 60, color); SLOT_FRAME_SPRITE = "widget/slot_frame" (:258), FRAME_SIZE = 60 (:259)
		G.L.Centered(Msg, BX + 28, BY - 14, bHi ? -6250336 : -1); // RWS:281-282 textColor = isHighlighted ? -6250336 : -1; centeredText(font, getMessage(), x + 28, y - 14, textColor); getMessage() is the raw message (AbstractWidget.java:210-212); -6250336 = 0xFFA0A0A0
	}
};

struct FRlmX_Reset_Screen : FRlmScreen // RWS:36 extends RealmsScreen
{
	FRlmScreenPtr Last;              // RWS:51 private final Screen lastScreen
	FMCRealmsServerRef Server;       // RWS:52 private final RealmsServer serverData
	int32 Slot;                      // RWS:65 public final int slot
	FMCRichText SubTitle;            // RWS:53 private final Component subtitle
	FMCRichText ResetTaskTitle;      // RWS:54 private final Component resetTaskTitle
	FRlmTaskRef Creation;            // RWS:66 private final @Nullable RealmCreationTask; the empty shared pointer is the Java null
	TFunction<void()> ResetRunnable; // RWS:67 private final Runnable resetWorldRunnable
	FRlmFrameLayout Layout;          // RWS:68 , HeaderAndFooterLayout.java:11,21-23
	FMCRealmsTemplateList Templates, AdventureMaps, Experiences, Inspirations; // RWS:61-64 @Nullable, set together by the fetch of RWS:143-148
	bool bFetched = false;           // RWS:138-151 the lists stay null (the screens fetch on their own) until all four fetches succeeded
	FRlmX_Reset_Screen(FRlmScreenPtr InLast, FMCRealmsServerRef InServer, int32 InSlot, const FMCRichText& InTitle, const FMCRichText& InSubTitle, const FMCRichText& InResetTaskTitle, FRlmTaskRef InCreation, TFunction<void()> InReset)
		: FRlmScreen(InTitle), Last(MoveTemp(InLast)), Server(MoveTemp(InServer)), Slot(InSlot), SubTitle(InSubTitle), ResetTaskTitle(InResetTaskTitle), Creation(MoveTemp(InCreation)), ResetRunnable(MoveTemp(InReset)), Layout(this) {} // RWS:82-100 super(title) and the field stores; the 7-arg constructor of :70-80 passes null for realmCreationTask
	virtual void Init() override;                    // RWS:127-217, defined below
	virtual void Reposition() override { Layout.Arrange(); } // RWS:219-222 repositionElements: layout.arrangeElements()
	virtual FString Narration() override;            // RWS:224-227, defined below
	virtual void OnClose() override;                 // RWS:229-232, defined below
	void FetchTemplates();                           // RWS:133-153, defined below
	void TemplateSelection(const FMCRealmsTemplate* T); // RWS:234-241, defined below
	void RunResetTasks(FRlmTaskRef ResetTask);       // RWS:243-255, defined below
};

void FRlmX_Reset_Screen::Init() // RWS:127-217 init
{
	const TSharedRef<FRlmLinear> Header = Rlm_Column();                                     // RWS:129 LinearLayout.vertical()
	Header->Default.Pad(3);                                                                 // RWS:130 defaultCellSetting().padding(9 / 3); Java int division 9 / 3 = 3
	Header->Default.AlignX(0.5f);                                                           // RWS:131-132 both addChild(..., LayoutSettings::alignHorizontallyCenter)
	Layout.Header->Add(Header);                                                             // RWS:129 layout.addToHeader(header)
	Header->Add(MakeShared<FRlmString>(Title));                                             // RWS:131 RWS:131
	Header->Add(MakeShared<FRlmString>(SubTitle));                                          // RWS:132 RWS:132
	FetchTemplates();                                                                       // RWS:133-153 RWS:133-153
	const TSharedRef<FRlmGrid> Grid = MakeShared<FRlmGrid>();                               // RWS:154
	Grid->Default.PadX(16);                                                                 // RWS:156 helper.defaultCellSetting().paddingHorizontal(16); RowHelper.defaultCellSetting is the grid's (GridLayout.java:230-232) and its addChild(widget, span) uses it (:201-203)
	FRlmRows Helper(Grid, 3);                                                               // RWS:155 grid.createRowHelper(3)
	Layout.Contents->Add(Grid);                                                             // RWS:154 layout.addToContents(grid)
	Helper.Add(MakeShared<FRlmX_Reset_FrameButton>(Rlm_T(TEXT("mco.reset.world.generate")), [this] { Rlm_CreateWorld(Last, Self(), Slot, Server, Creation); }, TEXT("textures/gui/realms/new_world.png"))); // RWS:157-164 GENERATE_NEW_WORLD (:42), NEW_WORLD_LOCATION (:58), press = RealmsCreateWorldFlow.createWorld(minecraft, lastScreen, this, slot, serverData, realmCreationTask)
	Helper.Add(MakeShared<FRlmX_Reset_FrameButton>(Rlm_T(TEXT("mco.upload.select.world.title")), [this] { Rlm_SetScreen(RlmScr_SelectUpload(Creation, Server->Id, Slot, Self(), Slot)); }, TEXT("textures/gui/realms/upload.png"))); // RWS:165-172 RealmsSelectFileToUploadScreen.TITLE = translatable("mco.upload.select.world.title") (RealmsSelectFileToUploadScreen.java:20), UPLOAD_LOCATION (:55), press
	Helper.Add(MakeShared<FRlmX_Reset_FrameButton>(Rlm_T(TEXT("mco.reset.world.template")), [this] { Rlm_SetScreen(RlmScr_SelectTemplate(Rlm_T(TEXT("mco.reset.world.template")), [this, Me = Self()](const FMCRealmsTemplate* T) { TemplateSelection(T); }, EMCRealmsWorldType::Normal, bFetched ? &Templates : nullptr)); }, TEXT("textures/gui/realms/survival_spawn.png"))); // RWS:173-182 WORLD_TEMPLATES_TITLE (:47), SURVIVAL_SPAWN_LOCATION (:57), press :61, :143-148
	Helper.Add(MakeShared<FRlmSpacer>(0, 16), 3);                                           // RWS:183 SpacerElement.height(16) SpacerElement.java:27-29
	Helper.Add(MakeShared<FRlmX_Reset_FrameButton>(Rlm_T(TEXT("mco.reset.world.adventure")), [this] { Rlm_SetScreen(RlmScr_SelectTemplate(Rlm_T(TEXT("mco.reset.world.adventure")), [this, Me = Self()](const FMCRealmsTemplate* T) { TemplateSelection(T); }, EMCRealmsWorldType::AdventureMap, bFetched ? &AdventureMaps : nullptr)); }, TEXT("textures/gui/realms/adventure.png"))); // RWS:184-193 ADVENTURES_TITLE (:48), ADVENTURE_MAP_LOCATION (:56), ADVENTUREMAP, adventuremaps
	Helper.Add(MakeShared<FRlmX_Reset_FrameButton>(Rlm_T(TEXT("mco.reset.world.experience")), [this] { Rlm_SetScreen(RlmScr_SelectTemplate(Rlm_T(TEXT("mco.reset.world.experience")), [this, Me = Self()](const FMCRealmsTemplate* T) { TemplateSelection(T); }, EMCRealmsWorldType::Experience, bFetched ? &Experiences : nullptr)); }, TEXT("textures/gui/realms/experience.png"))); // RWS:194-203 EXPERIENCES_TITLE (:49), EXPERIENCE_LOCATION (:59), EXPERIENCE, experiences
	Helper.Add(MakeShared<FRlmX_Reset_FrameButton>(Rlm_T(TEXT("mco.reset.world.inspiration")), [this] { Rlm_SetScreen(RlmScr_SelectTemplate(Rlm_T(TEXT("mco.reset.world.inspiration")), [this, Me = Self()](const FMCRealmsTemplate* T) { TemplateSelection(T); }, EMCRealmsWorldType::Inspiration, bFetched ? &Inspirations : nullptr)); }, TEXT("textures/gui/realms/inspiration.png"))); // RWS:204-213 INSPIRATION_TITLE (:50), INSPIRATION_LOCATION (:60), INSPIRATION, inspirations
	Layout.Footer->Add(Rlm_Button(Rlm_T(TEXT("gui.back")), [this] { OnClose(); }));          // RWS:214 layout.addToFooter(Button.builder(CommonComponents.GUI_BACK CommonComponents.java:18
	AddAll(Layout);                                                                          // RWS:215 layout.visitWidgets(this::addRenderableWidget)
	Reposition();                                                                            // RWS:216 repositionElements()
}

void FRlmX_Reset_Screen::FetchTemplates() // RWS:133-153; the new Thread is the Ask: Work on a worker thread, Done on the game thread
{
	MCRealms_Call<FRlmX_Reset_Fetched>( // minecraft.execute: also when another screen is open by then
		[](FMCRealmsClient& C, FMCRealmsFail& F) // RWS:136 RealmsClient.getOrCreate(); the four fetches of :139-142 are in one try (:138), the first failure skips the rest
		{
			FRlmX_Reset_Fetched R;
			R.Normal = C.FetchTemplates(1, 10, EMCRealmsWorldType::Normal, F);      // RWS:139 client.fetchWorldTemplates(1, 10, RealmsServer.WorldType.NORMAL)
			if (!F) R.Adventure = C.FetchTemplates(1, 10, EMCRealmsWorldType::AdventureMap, F); // RWS:140 ADVENTUREMAP
			if (!F) R.Experience = C.FetchTemplates(1, 10, EMCRealmsWorldType::Experience, F);  // RWS:141 EXPERIENCE
			if (!F) R.Inspiration = C.FetchTemplates(1, 10, EMCRealmsWorldType::Inspiration, F); // RWS:142 INSPIRATION
			return R;
		},
		[this, W = TWeakPtr<FRlmNode>(AsShared())](FRlmX_Reset_Fetched& V, FMCRealmsFail& F)
		{
			const TSharedPtr<FRlmNode> Keep = W.Pin(); if (!Keep) return;
			if (F) { UE_LOG(LogMCUnreal, Error, TEXT("REALMS: Couldn't fetch templates in reset world")); return; } // RWS:149-151 catch (RealmsServiceException e): LOGGER.error("Couldn't fetch templates in reset world", e), the lists stay null
			Templates = V.Normal; AdventureMaps = V.Adventure; Experiences = V.Experience; Inspirations = V.Inspiration; bFetched = true; // RWS:143-148 minecraft.execute sets the four fields
		});
}

void FRlmX_Reset_Screen::TemplateSelection(const FMCRealmsTemplate* T) // RWS:234-241 templateSelectionCallback(@Nullable WorldTemplate template)
{
	Rlm_SetScreen(Self());                                                                                              // RWS:235
	if (T) RunResetTasks(RlmTask_ResetTemplate(*T, Server->Id, ResetTaskTitle, ResetRunnable));                         // RWS:236-238 template != null -> ResettingTemplateWorldTask.java:11-14
	RlmMain_RefreshServerList();                                                                                         // RWS:240 RealmsMainScreen.refreshServerList()
}

void FRlmX_Reset_Screen::RunResetTasks(FRlmTaskRef ResetTask) // RWS:243-255 runResetTasks(LongRunningTask resetTask)
{
	TArray<FRlmTaskRef> Tasks;                                                                                           // RWS:244
	if (Creation) Tasks.Add(Creation);                                                                                   // RWS:245-247 realmCreationTask != null ->
	if (Slot != Server->ActiveSlot) Tasks.Add(RlmTask_SwitchSlot(Server->Id, Slot, [] {}));                             // RWS:249-251 slot ! SwitchSlotTask.java:16-20
	Tasks.Add(ResetTask);                                                                                                // RWS:253
	Rlm_SetScreen(RlmScr_LongTask(Last, Tasks));                                                                         // RWS:254 RWS:254
}

FString FRlmX_Reset_Screen::Narration() // RWS:224-227 getNarrationMessage
{
	return MCTextString(Title) + TEXT(". ") + MCTextString(SubTitle); // RWS:226 CommonComponents.joinForNarration([getTitle(), subtitle]); the separator ". " (CommonComponents.java:66-77, as MCRealmsScrSlotOptions.cpp:50)
}

void FRlmX_Reset_Screen::OnClose() // RWS:229-232 onClose
{
	Rlm_SetScreen(Last); // RWS:231
}

FRlmScreenPtr RlmScr_ResetForNewRealm(FRlmScreenPtr Last, FMCRealmsServerRef S, FRlmTaskRef Creation, TFunction<void()> Reset) // MCRealmsScreens.h:100
{
	return MakeShared<FRlmX_Reset_Screen>(MoveTemp(Last), S, S->ActiveSlot, Rlm_T(TEXT("mco.selectServer.create")), Rlm_Color(Rlm_T(TEXT("mco.selectServer.create.subtitle")), -6250336), Rlm_T(TEXT("mco.create.world.reset.title")), Creation, MoveTemp(Reset)); // RWS:102-115 forNewRealm: slot = serverData.activeSlot (:108), CREATE_REALM_TITLE (:38), CREATE_REALM_SUBTITLE withColor(-6250336) (:39), CREATE_WORLD_RESET_TASK_TITLE (:45, :111)
}

FRlmScreenPtr RlmScr_ResetForEmptySlot(FRlmScreenPtr Last, int32 Slot, FMCRealmsServerRef S, TFunction<void()> Reset) // MCRealmsScreens.h:101
{
	return MakeShared<FRlmX_Reset_Screen>(MoveTemp(Last), S, Slot, Rlm_T(TEXT("mco.configure.world.switch.slot")), Rlm_Color(Rlm_T(TEXT("mco.configure.world.switch.slot.subtitle")), -6250336), Rlm_T(TEXT("mco.create.world.reset.title")), FRlmTaskRef(), MoveTemp(Reset)); // RWS:117-119 forEmptySlot: CREATE_WORLD_TITLE (:40), CREATE_WORLD_SUBTITLE withColor(-6250336) (:41), CREATE_WORLD_RESET_TASK_TITLE (:45, :118); the 7-arg constructor passes null for realmCreationTask (:79)
}

FRlmScreenPtr RlmScr_ResetForSlot(FRlmScreenPtr Last, FMCRealmsServerRef S, TFunction<void()> Reset) // MCRealmsScreens.h:102
{
	return MakeShared<FRlmX_Reset_Screen>(MoveTemp(Last), S, S->ActiveSlot, Rlm_T(TEXT("mco.reset.world.title")), Rlm_Color(Rlm_T(TEXT("mco.reset.world.warning")), -65536), Rlm_T(TEXT("mco.reset.world.resetting.screen.title")), FRlmTaskRef(), MoveTemp(Reset)); // RWS:121-125 forResetSlot: slot = serverData.activeSlot (:123), RESET_WORLD_TITLE (:43), RESET_WORLD_SUBTITLE withColor(-65536) (:44), RESET_WORLD_RESET_TASK_TITLE (:46, :124); null creation task via the 7-arg constructor (:79)
}