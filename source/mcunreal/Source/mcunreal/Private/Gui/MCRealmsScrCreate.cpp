// MCRealmsScrCreate.cpp: ports of com/mojang/realmsclient/gui/screens: RealmsCreateRealmScreen.java (RCR),
// AbstractRealmsCodeScreen.java (ACS) and RealmsJoinRealmWithCodeScreen.java (RJC).
#include "Gui/MCRealmsScreens.h"
#include "MCUnreal.h" // LogMCUnreal, for the LOGGER.error of RJC:80

// StringUtil.isBlank (StringUtil.java:92-93): blank when null/empty or every character is whitespace.
static bool RlmX_Create_IsBlank(const FString& S) { return S.TrimStartAndEnd().IsEmpty(); }

// CommonLayouts.labeledElement (CommonLayouts.java:18-23): vertical LinearLayout spacing 4, StringWidget label above the element.
static TSharedRef<FRlmLinear> RlmX_Create_Labeled(const FMCRichText& Label, const TSharedRef<FRlmWidget>& Element)
{
	TSharedRef<FRlmLinear> L = Rlm_Column(4); // CommonLayouts.java:19
	L->Add(MakeShared<FRlmString>(Label));    // CommonLayouts.java:20
	L->Add(Element);                          // CommonLayouts.java:21
	return L;
}

// ---- RealmsCreateRealmScreen (RCR) ----
struct FRlmX_Create_Screen : FRlmScreen
{
	FRlmScreenPtr Main; FMCRealmsServerRef Server; bool bSnapshot; FRlmFrameLayout Layout; // RCR:28-29 lastScreen, layout
	TSharedPtr<FRlmBox> NameBox, DescBox;                                                    // RCR:30-31
	FRlmX_Create_Screen(FRlmScreenPtr InMain, FMCRealmsServerRef InServer, bool bInSnapshot)
		: FRlmScreen(Rlm_T(TEXT("mco.selectServer.create"))), Main(MoveTemp(InMain)), Server(MoveTemp(InServer)), bSnapshot(bInSnapshot), Layout(this) {} // RCR:23,34-38
	virtual void Init() override;
	virtual void SetInitialFocus() override { if (NameBox.IsValid()) InitialFocus(NameBox); } // RCR:59-61
	virtual void Reposition() override { Layout.Arrange(); }                                  // RCR:64-66
	virtual void OnClose() override { Rlm_SetScreen(Main); }                                  // RCR:117-119
	void CreateWorld();                                                                       // RCR:68-95
	void ShowResetWorldScreen(FMCRealmsServerRef ServerParam);                                // RCR:107-114
};

void FRlmX_Create_Screen::Init()
{
	Layout.TitleHeader(Title);                                                                                              // RCR:42 addTitleHeader
	TSharedRef<FRlmLinear> Content = Rlm_Column(10);                                                                       // RCR:43 LinearLayout.vertical().spacing(10)
	Layout.Contents->Add(Content);                                                                                         // RCR:43 addToContents
	const FMCRichText NameLabel = Rlm_T(TEXT("mco.configure.world.name")), DescLabel = Rlm_T(TEXT("mco.configure.world.description")); // RCR:24-25
	TSharedRef<FRlmButton> Create = Rlm_Button(Rlm_T(TEXT("gui.continue")), [this] { CreateWorld(); });                    // RCR:44 GUI_CONTINUE, default width 150
	Create->bActive = false;                                                                                               // RCR:45
	NameBox = MakeShared<FRlmBox>(210, 20, NameLabel);                                                                     // RCR:46 EditBox(font, 210, 20, NAME_LABEL)
	NameBox->Responder = [Create](const FString& V) { Create->bActive = !RlmX_Create_IsBlank(V); };                        // RCR:47 setResponder
	DescBox = MakeShared<FRlmBox>(210, 20, DescLabel);                                                                     // RCR:48 EditBox(font, 210, 20, DESCRIPTION_LABEL)
	Content->Add(RlmX_Create_Labeled(NameLabel, NameBox.ToSharedRef()));                                                  // RCR:49
	Content->Add(RlmX_Create_Labeled(DescLabel, DescBox.ToSharedRef()));                                                  // RCR:50
	TSharedRef<FRlmLinear> Row = Rlm_Row(10);                                                                              // RCR:51 LinearLayout.horizontal().spacing(10)
	Layout.Footer->Add(Row);                                                                                               // RCR:51 addToFooter
	Row->Add(Create);                                                                                                      // RCR:52
	Row->Add(Rlm_Button(Rlm_T(TEXT("gui.back")), [this] { OnClose(); }));                                                 // RCR:53 GUI_BACK
	AddAll(Layout);                                                                                                        // RCR:54 layout.visitWidgets(addRenderableWidget)
	Reposition();                                                                                                          // RCR:55
}

void FRlmX_Create_Screen::CreateWorld()
{
	if (!Server->IsSnapshot() && bSnapshot) // RCR:69 !server.isSnapshotRealm() && initializeSnapshotRealm
	{
		const TSharedPtr<bool> Canceled = MakeShared<bool>(false); // RCR:70 AtomicBoolean
		const FRlmScreenPtr Last = Main, Me = Self();              // RCR:73 lastScreen; Me keeps this alive like the CompletableFuture holds it
		Rlm_SetScreen(MakeShared<FRlmAlert>([Last, Canceled] { *Canceled = true; RlmMain_ResetScreen(Last); Rlm_SetScreen(Last); }, Rlm_T(TEXT("mco.upload.preparing")), Rlm_Lit(TEXT("")))); // RCR:71-75 AlertScreen, message empty
		// RCR:76-91: supplyAsync + thenAcceptAsync/exceptionallyAsync run on the Minecraft thread with no screen() == this check (only Canceled guards),
		// so this is MCRealms_Call directly, not Ask: the alert screen is the open one while the request runs.
		MCRealms_Call<FMCRealmsServerRef>([Server = Server](FMCRealmsClient& C, FMCRealmsFail& F) { return C.CreateSnapshotRealm(Server->Id, F); }, // RCR:97-105 createSnapshotRealm
			[this, Me, Last, Canceled](FMCRealmsServerRef& Snapshot, FMCRealmsFail& F)
			{
				if (F) // RCR:82-90 exceptionallyAsync: RealmsServiceException -> errorMessage(), anything else -> initialize.failed
				{
					RlmMain_ResetScreen(Last);                                                        // RCR:83
					// RCR:84-87 RCR:84-87:
					const FMCRichText Msg = F.Error.ErrorMessage().IsEmpty() ? Rlm_T(TEXT("mco.errorMessage.initialize.failed")) : Rlm_Lit(F.Error.ErrorMessage());
					Rlm_SetScreen(RlmScr_Error(Msg, Last));                                           // RCR:89 RealmsGenericErrorScreen(errorMessage, lastScreen)
					return;
				}
				if (!*Canceled) ShowResetWorldScreen(Snapshot);                                       // RCR:77-79 thenAcceptAsync
			});
	}
	else ShowResetWorldScreen(Server); // RCR:93
}

void FRlmX_Create_Screen::ShowResetWorldScreen(FMCRealmsServerRef ServerParam)
{
	FRlmTaskRef Task = RlmTask_Create(ServerParam->Id, NameBox->Value().TrimStartAndEnd(), DescBox->Value().TrimStartAndEnd()); // RCR:108 RealmCreationTask(id, name.trim(), motd.trim())
	const FRlmScreenPtr Me = Self(), Last = Main;                                                    // RCR:109 forNewRealm(this, server, task, ...)
	// RCR:110-112: the callback's minecraft.execute is the game thread the task callback already runs on.
	Rlm_SetScreen(RlmScr_ResetForNewRealm(Me, ServerParam, Task, [Last] { RlmMain_RefreshServerList(); Rlm_SetScreen(Last); })); // RCR:111,113
}

FRlmScreenPtr RlmScr_CreateRealm(FRlmScreenPtr Main, FMCRealmsServerRef Server, bool bSnapshot)
{
	return MakeShared<FRlmX_Create_Screen>(MoveTemp(Main), MoveTemp(Server), bSnapshot);
}

// ---- AbstractRealmsCodeScreen (ACS) ----
struct FRlmX_Create_CodeScreen : FRlmScreen
{
	FRlmFrameLayout Layout; // ACS:13 protected final layout
	FRlmX_Create_CodeScreen(const FMCRichText& InTitle) : FRlmScreen(InTitle), Layout(this) {} // ACS:15-17
	virtual void Reposition() override { Layout.Arrange(); }                                  // ACS:20-22
	virtual bool ShouldRenderListBackgroundAndSeparators() { return true; }                   // ACS:41-43
	virtual void Background(FRlmG& G) override                                                // ACS:25-30 extractMenuBackground
	{
		FRlmScreen::Background(G);                                                            // ACS:26 super.extractMenuBackground(0, 0, width, height)
		if (ShouldRenderListBackgroundAndSeparators()) G.L.Texture(TEXT("textures/gui/menu_list_background.png"), 0, Layout.HeaderH, 0, 0, W, Layout.ContentH(), 32, 32); // ACS:12,28
	}
	virtual void Render(FRlmG& G) override                                                    // ACS:33-39 extractRenderState
	{
		FRlmScreen::Render(G);                                                                // ACS:34 super.extractRenderState
		if (ShouldRenderListBackgroundAndSeparators())
		{
			G.L.Texture(TEXT("textures/gui/header_separator.png"), 0, Layout.HeaderH - 2, 0, 0, W, 2, 32, 2);   // ACS:36 Screen.HEADER_SEPARATOR
			G.L.Texture(TEXT("textures/gui/footer_separator.png"), 0, H - Layout.FooterH, 0, 0, W, 2, 32, 2);   // ACS:37 Screen.FOOTER_SEPARATOR
		}
	}
};

// ---- RealmsJoinRealmWithCodeScreen (RJC) ----
struct FRlmX_Create_JoinScreen : FRlmX_Create_CodeScreen
{
	FRlmScreenPtr Last; TFunction<void()> OnJoin;                                    // RJC:26-27
	TSharedPtr<FRlmBox> JoinCode; TSharedPtr<FRlmButton> JoinButton;                 // RJC:28-29
	FMCRichText Message; bool bHasMessage = false;                                   // RJC:30 @Nullable Component message
	FRlmX_Create_JoinScreen(FRlmScreenPtr InLast, TFunction<void()> InOnJoin)
		: FRlmX_Create_CodeScreen(Rlm_T(TEXT("mco.selectServer.joinCode.title"))), Last(MoveTemp(InLast)), OnJoin(MoveTemp(InOnJoin)) {} // RJC:20,32-36
	virtual void Init() override;
	virtual void SetInitialFocus() override { if (JoinCode.IsValid()) InitialFocus(JoinCode); } // RJC:57-61
	virtual void Render(FRlmG& G) override;
	virtual void OnClose() override { Rlm_SetScreen(Last); }                         // RJC:104-106
	void JoinRealm();                                                                // RJC:63-77
	void JoinFailure();                                                              // RJC:79-88
	void ShowMessage(const FMCRichText& M);                                          // RJC:90-93
};

void FRlmX_Create_JoinScreen::Init()
{
	Layout.TitleHeader(Title);                                                                                     // RJC:40 addTitleHeader(TITLE)
	const FMCRichText Label = Rlm_Color(Rlm_T(TEXT("mco.selectServer.joinCode")), -6250336);                      // RJC:21 withColor(-6250336)
	TSharedRef<FRlmLinear> Content = Rlm_Column(8);                                                                // RJC:41 LinearLayout.vertical().spacing(8)
	Layout.Contents->Add(Content);                                                                                  // RJC:41 addToContents
	JoinCode = MakeShared<FRlmBox>(200, 20, Label);                                                                // RJC:42 EditBox(font, 200, 20, JOIN_CODE_LABEL)
	JoinCode->SetHint(MCTextString(Rlm_T(TEXT("mco.selectServer.joinCode.hint"))));                               // RJC:22,43 setHint(JOIN_CODE_HINT)
	Content->Add(RlmX_Create_Labeled(Label, JoinCode.ToSharedRef()));                                             // RJC:44
	JoinButton = Content->Add(Rlm_Button(Rlm_T(TEXT("mco.selectServer.joinCode.select")), [this] { JoinRealm(); }, 200)); // RJC:23,45 width(200)
	JoinButton->bActive = false;                                                                                    // RJC:46
	JoinCode->Responder = [this](const FString& V) { if (JoinButton.IsValid()) JoinButton->bActive = !RlmX_Create_IsBlank(V); bHasMessage = false; }; // RJC:47-50
	Layout.Footer->Add(Rlm_Button(Rlm_T(TEXT("gui.back")), [this] { OnClose(); }, 200));                          // RJC:51 GUI_BACK width(200)
	AddAll(Layout);                                                                                                 // RJC:52
	Reposition();                                                                                                   // RJC:53
}

void FRlmX_Create_JoinScreen::JoinRealm()
{
	if (JoinCode.IsValid() && JoinButton.IsValid()) // RJC:64
	{
		const FString Code = JoinCode->Value().TrimStartAndEnd(); // RJC:65 getValue().trim()
		if (!RlmX_Create_IsBlank(Code))                           // RJC:66
		{
			JoinCode->bEditable = false;                          // RJC:67 setEditable(false)
			JoinButton->bActive = false;                          // RJC:68
			ShowMessage(Rlm_Color(Rlm_T(TEXT("mco.selectServer.joinCode.validating")), -1)); // RJC:24,69 withColor(-1)
			// RJC:70-74: runAsync then thenRunAsync/exceptionally on the screenExecutor; AskVoid runs Done only while this screen is open, the screen() == this check of RJC:71,82.
			AskVoid([Code](FMCRealmsClient& C, FMCRealmsFail& F) { C.RedeemInviteCode(Code, F); }, [this](FMCRealmsFail& F) { if (F) JoinFailure(); else OnJoin(); });
		}
	}
}

void FRlmX_Create_JoinScreen::JoinFailure()
{
	UE_LOG(LogMCUnreal, Error, TEXT("Couldn't redeem invite code")); // RJC:80 LOGGER.error("Couldn't redeem invite code", exception)
	if (JoinCode.IsValid() && JoinButton.IsValid())                  // RJC:82 screen() == this && joinCode != null && joinButton != null
	{
		JoinCode->bEditable = true;                                                                                   // RJC:83 setEditable(true)
		JoinButton->bActive = !RlmX_Create_IsBlank(JoinCode->Value());                                               // RJC:84
		ShowMessage(Rlm_Color(Rlm_T(TEXT("mco.selectServer.joinCode.invalid")), -65536));                            // RJC:25,85 withColor(-65536)
	}
}

void FRlmX_Create_JoinScreen::ShowMessage(const FMCRichText& M)
{
	Message = M; bHasMessage = true;            // RJC:91
	GMCNarrator.SaySystemNow(MCTextString(M));  // RJC:92 minecraft.getNarrator().saySystemNow(message)
}

void FRlmX_Create_JoinScreen::Render(FRlmG& G)
{
	FRlmX_Create_CodeScreen::Render(G); // RJC:97 super.extractRenderState
	if (bHasMessage && JoinButton.IsValid()) G.L.Centered(Message, W / 2, JoinButton->GetY() + JoinButton->GetH() + 8, -1); // RJC:98-99 centeredText
}

FRlmScreenPtr RlmScr_JoinWithCode(FRlmScreenPtr Last, TFunction<void()> OnJoin)
{
	return MakeShared<FRlmX_Create_JoinScreen>(MoveTemp(Last), MoveTemp(OnJoin));
}