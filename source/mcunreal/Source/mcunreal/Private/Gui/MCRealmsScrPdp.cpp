// MCRealmsScrPdp.cpp: RealmsPdpScreen.java (RPS), the "buy a Realm" page: the feature list and the trial/buy footer.
#include "Gui/MCRealmsScreens.h"
#include "Gui/MCGuiDraw.h" // MCGui_Width, MCGui_Split

struct FRlmX_pdp_Screen;

// ---- the components of RPS:27-39 ----
static FMCRichText RlmX_pdp_Title() { return Rlm_T(TEXT("mco.selectServer.purchase")); }                                                                                         // TITLE :27
static FMCRichText RlmX_pdp_TryForFree() { return Rlm_T(TEXT("mco.pdp.tryForFree")); }                                                                                          // TRY_FOR_FREE :28
static FMCRichText RlmX_pdp_TrialTitle() { return Rlm_Underline(Rlm_T(TEXT("mco.pdp.trial.title"))); }                                                                           // TRIAL_TITLE :29 withStyle(UNDERLINE)
static FMCRichText RlmX_pdp_TrialDescription() { return Rlm_T(TEXT("mco.pdp.trial.description")); }                                                                              // TRIAL_DESCRIPTION :30
static FMCRichText RlmX_pdp_FriendsTitle() { return Rlm_Bold(Rlm_T(TEXT("mco.pdp.friends.title"))); }                                                                            // FRIENDS_TITLE :31 withStyle(BOLD)
static FMCRichText RlmX_pdp_FriendsDescription() { return Rlm_T(TEXT("mco.pdp.friends.description")); }                                                                          // FRIENDS_DESCRIPTION :32
static FMCRichText RlmX_pdp_MinigamesTitle() { return Rlm_Bold(Rlm_T(TEXT("mco.pdp.minigames.title"))); }                                                                       // MINIGAMES_TITLE :33 withStyle(BOLD)
static FMCRichText RlmX_pdp_MinigamesDescription() { return Rlm_T(TEXT("mco.pdp.minigames.description")); }                                                                     // MINIGAMES_DESCRIPTION :34
static FMCRichText RlmX_pdp_PrivateTitle() { return Rlm_Bold(Rlm_T(TEXT("mco.pdp.private.title"))); }                                                                           // PRIVATE_SERVER_TITLE :35 withStyle(BOLD)
static FMCRichText RlmX_pdp_PrivateBackups() { return Rlm_T(TEXT("mco.pdp.private.backups")); }                                                                                 // PRIVATE_SERVER_BACKUPS :36
static FMCRichText RlmX_pdp_PrivateEasy() { return Rlm_T(TEXT("mco.pdp.private.easyToManage")); }                                                                               // PRIVATE_SERVER_EASY_TO_MANAGE :37
static FMCRichText RlmX_pdp_PrivateSlots() { return Rlm_T(TEXT("mco.pdp.private.worldSlots")); }                                                                                // PRIVATE_SERVER_WORLD_SLOTS :38
static FMCRichText RlmX_pdp_PrivateSecure() { return Rlm_T(TEXT("mco.pdp.private.secure")); }                                                                                  // PRIVATE_SERVER_SECURE :39

// ---- the links of the footer buttons ----
static FString RlmX_pdp_TrialUrl() { return TEXT("https://aka.ms/startjavarealmstrial"); }                                                                                     // CommonLinks.START_REALMS_TRIAL (CommonLinks.java:26)
static FString RlmX_pdp_BuyUrl() { return TEXT("https://aka.ms/BuyJavaRealms"); }                                                                                              // CommonLinks.BUY_REALMS (CommonLinks.java:27)

static int32 RlmX_pdp_WrapH(const FMCRichText& T) { TArray<FMCRichText> Lines; MCGui_Split(T, 182, Lines); return Lines.Num() * 9; } // Font.wordWrapHeight(T, 182) (Font.java:145-147)
static FString RlmX_pdp_Join(const TArray<FString>& Lines) { return FString::Join(Lines, TEXT("\n")); } // CommonComponents.joinLines (CommonComponents.java:79-85)

struct FRlmX_pdp_Subtitle { FMCRichText Text; FString Icon; }; // PdpHeaderEntry.Subtitle record :251-252

struct FRlmX_pdp_Abstract : FRlmEntry // AbstractPdpEntry :144-150, ObjectSelectionList.Entry
{
	FMCRichText Title; // :145
	FRlmX_pdp_Abstract(const FMCRichText& InTitle) : Title(InTitle) {} // :147-149
};

struct FRlmX_pdp_Feature : FRlmX_pdp_Abstract // PdpFeatureEntry :152-199
{
	FString Image;                 // :153 FRIENDS_IMAGE :40, MINIGAMES_IMAGE :41, PRIVATE_SERVER_IMAGE :42
	TArray<FMCRichText> Descriptions; // :154 List.of(descriptions)
	FRlmX_pdp_Feature(const FString& InImage, const FMCRichText& InTitle, const TArray<FMCRichText>& InDescriptions)
		: FRlmX_pdp_Abstract(InTitle), Image(InImage), Descriptions(InDescriptions) {} // :156-160
	int32 EntryHeight() const { return FMath::Max(45, TextHeight()) + 16; }            // :162-164 Math.max(45, textHeight()) + 16
	int32 TextHeight() const                                                                                                                                                    // :166-175
	{
		int32 Total = RlmX_pdp_WrapH(Title) + 4; // :167 wordWrapHeight(title, 182) + 4
		for (const FMCRichText& D : Descriptions) { Total += 2; Total += RlmX_pdp_WrapH(D); } // :169-172
		return Total;
	}
	int32 TitleX() const { return CX() + 4 + 80 + 16; }                                                                                                                       // :196-198 getContentX() + 4 + 80 + 16
	virtual void Draw(FRlmG& G, bool) override                                                                                                                                // extractContent :177-186
	{
		const int32 ContentY = CY() + 4;                                                                                                                                      // :179 getContentY() + 4
		G.L.Texture(Image, CX() + 4, ContentY, 0.0, 0.0, 80, 45, 80, 45); // :180 blit(TEXTURED, image, contentX + 4, contentY, 0, 0, 80, 45, 80, 45)
		int32 TextY = FRlmLines::Make(Title, 182).Draw(G.L, false, TitleX(), ContentY) + 4;                                                                                 // :181 textWithWordWrap(..., titleX(), contentY, 182, -1) + 4
		for (const FMCRichText& D : Descriptions) TextY = FRlmLines::Make(D, 182).Draw(G.L, false, TitleX(), TextY) + 2;                                                    // :183-185
	}
	virtual FString Narration() override                                                                                                                                     // :188-194
	{
		TArray<FString> Lines;                                                                                                                                                // :190
		Lines.Add(MCTextString(Title));                                                                                                                                      // :192
		for (const FMCRichText& D : Descriptions) Lines.Add(MCTextString(D));                                                                                                // :193 addAll(descriptions)
		return MCNarrate_Text(TEXT("narrator.select"), { RlmX_pdp_Join(Lines) });                                                                                           // :193
	}
};

struct FRlmX_pdp_HeaderEntry : FRlmX_pdp_Abstract // PdpHeaderEntry :201-253
{
	const FRlmX_pdp_Subtitle* Sub; // :203 @Nullable subtitle
	FRlmX_pdp_HeaderEntry(const FMCRichText& InTitle, const FRlmX_pdp_Subtitle* InSub) : FRlmX_pdp_Abstract(InTitle), Sub(InSub) {} // :205-208
	int32 EntryHeight() const { return TextHeight() + 16; }                                                                                                                 // :222-224
	int32 TextHeight() const                                                                                                                                                // :226-234
	{
		int32 Total = RlmX_pdp_WrapH(Title) + 4; // :227
		if (Sub) { Total += 2; Total += RlmX_pdp_WrapH(Sub->Text); } // :228-231
		return Total;
	}
	int32 TitleX() const { return CXMid() - FMath::Min(182, MCGui_Width(Title)) / 2; } // :247-249 getContentXMiddle() - Math.min(182, font.width(title)) / 2
	virtual void Draw(FRlmG& G, bool) override                                                                                                                             // extractContent :210-220
	{
		int32 TextY = FRlmLines::Make(Title, 182).Draw(G.L, false, TitleX(), CY() + 4) + 4;                                                                               // :212 textWithWordWrap(..., titleX(), getContentY() + 4, 182, -1) + 4
		if (!Sub) return;                                                                                                                                                  // :213
		const int32 SubW = FMath::Min(182, MCGui_Width(Sub->Text)); // Math.min(182, font.width(subTitle))
		const int32 IconX = CXMid() - SubW / 2 - 12, IconY = TextY + (9 - 8) / 2;                                                                                          // :214-215 DESCRIPTION_ICON_SIZE 8 (:202)
		G.L.Sprite(Sub->Icon, IconX, IconY, 8, 8); // :216 blitSprite(TEXTURED, icon, iconX, iconY, 8, 8)
		FRlmLines::Make(Sub->Text, 182).Draw(G.L, false, CXMid() - SubW / 2, TextY);                                                                                       // :217-218 subtitleX, textWithWordWrap
	}
	virtual FString Narration() override                                                                                                                                   // :236-245
	{
		TArray<FString> Lines;                                                                                                                                             // :237-238
		Lines.Add(MCTextString(Title)); // :239
		if (Sub) Lines.Add(MCTextString(Sub->Text));                                                                                                                       // :240-242
		return MCNarrate_Text(TEXT("narrator.select"), { RlmX_pdp_Join(Lines) });                                                                                         // :244
	}
};

struct FRlmX_pdp_List : FRlmList // PdpList :255-292, ObjectSelectionList :257 super(minecraft, width, contentHeight, headerHeight, 45)
{
	FRlmX_pdp_Screen* Screen;
	FRlmX_pdp_Subtitle TrialSubtitle;                                                                                                                                       // the Subtitle the header entry points at, kept here so the pointer stays valid
	FRlmX_pdp_List(FRlmX_pdp_Screen* InScreen, int32 ContentH, int32 HeaderH);                                                                                             // defined below FRlmX_pdp_Screen, whose fields it reads (:256-276)
	void AddHeader(const FMCRichText& T, const FRlmX_pdp_Subtitle* S)                                                                                                      // addHeader :278-281
	{
		const TSharedRef<FRlmX_pdp_HeaderEntry> E = MakeShared<FRlmX_pdp_HeaderEntry>(T, S);                                                                               // :279
		AddEntry(E, E->EntryHeight());                                                                                                                                      // :280 addEntry(entry, entry.entryHeight())
	}
	void AddFeature(const FString& Img, const FMCRichText& T, const TArray<FMCRichText>& D)                                                                               // addFeature :283-286
	{
		const TSharedRef<FRlmX_pdp_Feature> E = MakeShared<FRlmX_pdp_Feature>(Img, T, D);                                                                                 // :284
		AddEntry(E, E->EntryHeight());                                                                                                                                      // :285
	}
	virtual int32 RowW() const override { return 290; }                                                                                                                    // getRowWidth :288-291
};

struct FRlmX_pdp_Screen : FRlmScreen
{
	FRlmScreenPtr Last;                       // :51 lastScreen
	bool bTrial = false;                      // :52 trialAvailable
	TFunction<void()> OpenJoin;               // the openJoinRealmScreen runnable of RealmsHeader (:72)
	TFunction<void()> OpenWhenAvailable;      // :55 @Nullable openRealmsScreenWhenAvailable
	TSharedRef<FRlmFrameLayout> Layout = MakeShared<FRlmFrameLayout>(this);                                                                                              // :53
	TSharedPtr<FRlmHeader> Header;            // :54 made in Init: Rlm_MakeHeader needs this shared pointer, and Self() is barred in a constructor
	TSharedPtr<FRlmX_pdp_List> List;          // :56 @Nullable pdpList
	TSharedPtr<FMCRealmsSubscriptionSet> Data;                                                                                                                           // :57 @Nullable dataSubscription
	bool bRealmsAvailable = false;            // :58
	bool bRedirected = false;                 // :59
	FRlmX_pdp_Screen(FRlmScreenPtr InLast, bool bInTrial, TFunction<void()> InOpenJoin, TFunction<void()> InOpenWhen)
		: FRlmScreen(RlmX_pdp_Title()), Last(MoveTemp(InLast)), bTrial(bInTrial), OpenJoin(MoveTemp(InOpenJoin)), OpenWhenAvailable(MoveTemp(InOpenWhen)) {} // super(TITLE) :68, :69-71

	virtual void Init() override // :75-92
	{
		Layout->Clear();                            // :77 layout.removeChildren()
		Layout->HeaderH = 44;                       // :78 layout.setHeaderHeight(44), HEADER_HEIGHT :44
		if (!Header) Header = Rlm_MakeHeader(AsShared(), [this] { if (OpenJoin) OpenJoin(); });                                                                                                            // :72
		Layout->Header->Add(Header->CreateLayout(Rlm_Logo(), 44, 4));                                                                                                                                    // :79 addToHeader(header.createLayout(realmsLogo(), 44, 4))
		InitDataFetcher();                                                                                                                                                    // :80 initDataFetcher(minecraft.realmsDataFetcher())
		const TSharedRef<FRlmX_pdp_List> NewList = MakeShared<FRlmX_pdp_List>(this, Layout->ContentH(), Layout->HeaderH);
		List = NewList; Layout->Contents->Add(NewList);                                                                                                                                            // :81
		const TSharedRef<FRlmLinear> Footer = Layout->Footer->Add(Rlm_Row(8));                                                                                                                         // :82 addToFooter(LinearLayout.horizontal().spacing(8))
		if (bTrial) Footer->Add(MakeShared<FRlmRealmsButton>(RlmX_pdp_TryForFree(), [this] { FRlmConfirmLink::Now(Self(), RlmX_pdp_TrialUrl()); }, 150, 20));                                        // :84 RealmsButton(0, 0, 150, 20, TRY_FOR_FREE, confirmLink(this, START_REALMS_TRIAL))
		else Footer->Add(Rlm_Button(RlmX_pdp_Title(), [this] { FRlmConfirmLink::Now(Self(), RlmX_pdp_BuyUrl()); }));                                                                              // :86 Button.builder(TITLE, confirmLink(this, BUY_REALMS)).build()
		Footer->Add(Rlm_Button(Rlm_T(TEXT("gui.back")), [this] { OnClose(); }));                                                                                                                        // :89 CommonComponents.GUI_BACK
		AddAll(*Layout);                                                                                                                                                                             // :90 layout.visitWidgets(this::addRenderableWidget)
		Reposition();                                                                                                                                                                                 // :91 repositionElements()
	}
	void InitDataFetcher() // initDataFetcher :112-128
	{
		FMCRealmsData& D = FMCRealmsData::Get();                                                                                                                                                    // :112 minecraft.realmsDataFetcher()
		const TSharedRef<FMCRealmsSubscriptionSet> R = MakeShared<FMCRealmsSubscriptionSet>();                                                                                                        // :113 dataFetcher.createSubscription()
		Data = R;                                                                                                                                                                                     // the port has no null subscription: Data is made here
		if (OpenWhenAvailable) R->Subscribe<TArray<FMCRealmsServerRef>>(D.ServerList, [this](const TArray<FMCRealmsServerRef>& New) { bRealmsAvailable = New.Num() > 0; });                         // :114-118 serverList().isEmpty() || availableSnapshotServers().isEmpty(); 26.4 is a release, so the snapshot list is always empty (RealmsDataFetcher.java:34-36)
		R->Subscribe<int32>(D.PendingInvites, [this](const int32& N) { Header->SetPendingInvites(N); });                                                                                            // :121 result.subscribe(pendingInvitesTask, this.header::setPendingInvites)
		R->Subscribe<bool>(D.Trial, [this](const bool& b) { bTrial = b; });                                                                                                                           // :122 trialAvailabilityTask -> this.trialAvailable
		R->Subscribe<FString>(D.News, [this, &D](const FString& Link) { D.UpdateUnreadNews(Link); Header->SetNews(D.NewsLink, D.bUnreadNews); });                                                     // :123-126 newsTask -> newsManager.updateUnreadNews, header.setNews
	}
	virtual void Tick() override // :94-110
	{
		const bool PrevTrial = bTrial;                                                                                                                                                    // :97 previousTrialAvailable
		if (Data) Data->Tick();                                                                                                                                                             // :98-100 dataSubscription.tick()
		if (PrevTrial != bTrial && Rlm_Screen().Get() == this) Rebuild();                                                                                                                     // :102-103 rebuildWidgets
		else if (!bRedirected && bRealmsAvailable && OpenWhenAvailable && Rlm_Screen().Get() == this) { bRedirected = true; OpenWhenAvailable(); }                                            // :105-108
	}
	virtual void Reposition() override { if (List) List->UpdateSize(W, *Layout); Layout->Arrange(); } // :130-137 pdpList.updateSize(width, layout), layout.arrangeElements()
	virtual void OnClose() override { Rlm_SetScreen(Last); }
};

FRlmX_pdp_List::FRlmX_pdp_List(FRlmX_pdp_Screen* InScreen, int32 ContentH, int32 HeaderH) : FRlmList(true, InScreen->W, ContentH, HeaderH, 45), Screen(InScreen) // :256-257 super(minecraft, width, layout.getContentHeight(), layout.getHeaderHeight(), 45)
{
	if (Screen->bTrial)                                                                                                                                                    // :258
	{
		TrialSubtitle.Text = RlmX_pdp_TrialDescription();                                                                                                                   // TRIAL_DESCRIPTION :30
		TrialSubtitle.Icon = TEXT("icon/trial_available");                                                                                                                   // TRIAL_AVAILABLE_SPRITE :43
		AddHeader(RlmX_pdp_TrialTitle(), &TrialSubtitle);                                                                                                                     // :259-261 addHeader
	}
	else AddHeader(RlmX_pdp_TrialTitle(), nullptr);                                                                                                                          // :263 addHeader(TRIAL_TITLE, null)
	AddFeature(TEXT("textures/gui/realms/friends.png"), RlmX_pdp_FriendsTitle(), { RlmX_pdp_FriendsDescription() });                                                         // :266 addFeature(FRIENDS_IMAGE :40, FRIENDS_TITLE, FRIENDS_DESCRIPTION)
	AddFeature(TEXT("textures/gui/realms/minigames.png"), RlmX_pdp_MinigamesTitle(), { RlmX_pdp_MinigamesDescription() });                                                   // :267 addFeature(MINIGAMES_IMAGE :41, MINIGAMES_TITLE, MINIGAMES_DESCRIPTION)
	TArray<FMCRichText> Private;                                                                                                                                             // :268-275 the four descriptions of the private server feature
	Private.Add(RlmX_pdp_PrivateBackups());                                                                                                                                  // PRIVATE_SERVER_BACKUPS :36
	Private.Add(RlmX_pdp_PrivateEasy());                                                                                                                                    // PRIVATE_SERVER_EASY_TO_MANAGE :37
	Private.Add(RlmX_pdp_PrivateSlots());                                                                                                                                   // PRIVATE_SERVER_WORLD_SLOTS :38
	Private.Add(RlmX_pdp_PrivateSecure());                                                                                                                                  // PRIVATE_SERVER_SECURE :39
	AddFeature(TEXT("textures/gui/realms/private_server.png"), RlmX_pdp_PrivateTitle(), Private);                                                                            // :268-275 addFeature(PRIVATE_SERVER_IMAGE :42, PRIVATE_SERVER_TITLE, ...)
}

FRlmScreenPtr RlmScr_Pdp(FRlmScreenPtr Last, bool bTrial, TFunction<void()> OpenJoin, TFunction<void()> OpenWhenAvailable)
{
	return MakeShared<FRlmX_pdp_Screen>(MoveTemp(Last), bTrial, MoveTemp(OpenJoin), MoveTemp(OpenWhenAvailable)); // new RealmsPdpScreen :61-73
}