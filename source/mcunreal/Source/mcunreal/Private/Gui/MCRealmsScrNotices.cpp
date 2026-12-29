// MCRealmsScrNotices.cpp: ports of com/mojang/realmsclient/gui/screens: RealmsClientOutdatedScreen.java (RCO), RealmsParentalConsentScreen.java (RPC),
// RealmsGenericErrorScreen.java (RGE), RealmsConfirmScreen.java (RCF), RealmsTermsScreen.java (RTS) and RealmsPopups.java (RP).
#include "Gui/MCRealmsScreens.h"
#include "Net/MCProtocol.h"
#include "Gui/MCGuiDraw.h" // MCGui_Width, font.width of RTS:94,97
#include "MCUnreal.h" // LogMCUnreal, for the LOGGER.error of RTS:67

// SharedConstants.getCurrentVersion().name(): the project is client 26.4 (MCRealmsClient.cpp:216, MCHudWidget.cpp:54).
static const TCHAR* const RlmX_Notices_Version = MC_VERSION_NAME;
// SharedConstants.getCurrentVersion().stable(): a stable release (MCWorldListScreen.cpp:13, MCRealmsClient.cpp:216 Is-Prerelease false).
static const bool RlmX_Notices_Stable = true;
static FString RlmX_Notices_Gdpr() { return TEXT("https://aka.ms/MinecraftGDPR"); }          // CommonLinks.GDPR (CommonLinks.java:9)
static FString RlmX_Notices_TermsUrl() { return TEXT("https://aka.ms/MinecraftRealmsTerms"); } // CommonLinks.REALMS_TERMS (CommonLinks.java:28)
static int32 RlmX_Notices_Row(int32 I) { return 40 + I * 13; }                                // RealmsScreen.row (RealmsScreen.java:28-30)

// ---- RealmsClientOutdatedScreen (RCO) ----
// RCO:13 INCOMPATIBLE_TITLE, red -65536 = 0xFFFF0000.
static FMCRichText RlmX_Notices_IncompatibleTitle() { return Rlm_Color(Rlm_T(TEXT("mco.client.incompatible.title")), -65536); }
// RCO:14 INCOMPATIBLE_CLIENT_VERSION = literal(version name) red.
static FMCRichText RlmX_Notices_ClientVersion() { return Rlm_Color(Rlm_Lit(RlmX_Notices_Version), -65536); }
// RCO:18-20 OUTDATED_STABLE_VERSION.
static FMCRichText RlmX_Notices_StableVersion() { return MCNarrate_Rich(TEXT("mco.client.outdated.stable.version"), { RlmX_Notices_ClientVersion() }); }
// RCO:15-17 UNSUPPORTED_SNAPSHOT_VERSION.
static FMCRichText RlmX_Notices_SnapshotVersion() { return MCNarrate_Rich(TEXT("mco.client.unsupported.snapshot.version"), { RlmX_Notices_ClientVersion() }); }

struct FRlmX_Notices_Outdated : FRlmScreen
{
	FRlmScreenPtr Last;      // RCO:21 lastScreen
	FRlmFrameLayout Layout;  // RCO:22 HeaderAndFooterLayout(this), 33/33 defaults (HeaderAndFooterLayout.java)
	FRlmX_Notices_Outdated(FRlmScreenPtr InLast) : FRlmScreen(RlmX_Notices_IncompatibleTitle()), Last(MoveTemp(InLast)), Layout(this) {} // RCO:24-27
	virtual void Init() override;
	virtual void Reposition() override { Layout.Arrange(); } // RCO:39-41 repositionElements = layout.arrangeElements()
	virtual void OnClose() override { Rlm_SetScreen(Last); } // RCO:44-46
	static FMCRichText ErrorMessage() { return RlmX_Notices_Stable ? RlmX_Notices_StableVersion() : RlmX_Notices_SnapshotVersion(); } // RCO:48-50
};

void FRlmX_Notices_Outdated::Init()
{
	Layout.TitleHeader(Title);                                                                                          // RCO:31 addTitleHeader(INCOMPATIBLE_TITLE)
	Layout.Contents->Add(MakeShared<FRlmText>(ErrorMessage(), MAX_int32, true));                                        // RCO:32 MultiLineTextWidget(...).setCentered(true), no max width (MultiLineTextWidget.java:17-19)
	Layout.Footer->Add(Rlm_Button(Rlm_T(TEXT("gui.back")), [this] { OnClose(); }, 200));                               // RCO:33 GUI_BACK width(200) -> onClose
	AddAll(Layout);                                                                                                     // RCO:34 visitWidgets(addRenderableWidget)
	Reposition();                                                                                                       // RCO:35
}

FRlmScreenPtr RlmScr_ClientOutdated(FRlmScreenPtr Last)
{
	return MakeShared<FRlmX_Notices_Outdated>(MoveTemp(Last));
}

// ---- RealmsParentalConsentScreen (RPC) ----
struct FRlmX_Notices_Consent : FRlmScreen
{
	FRlmScreenPtr Last;                                  // RPC:20 lastScreen
	FMCRichText Message;                                 // RPC:17 MESSAGE
	TSharedPtr<FRlmText> TextWidget;                     // RPC:21 @Nullable textWidget
	TSharedRef<FRlmLinear> Layout;                       // RPC:19 LinearLayout.vertical()
	FRlmX_Notices_Consent(FRlmScreenPtr InLast)
		: FRlmScreen(Rlm_Lit(TEXT(""))), Last(MoveTemp(InLast)), Message(Rlm_T(TEXT("mco.account.privacy.information"))), Layout(Rlm_Column(15)) {} // RPC:17,23-26; GameNarrator.NO_TITLE = CommonComponents.EMPTY (GameNarrator.java:16); spacing 15 (RPC:18,30)
	virtual void Init() override;
	virtual void Reposition() override;
	virtual void OnClose() override { Rlm_SetScreen(Last); } // RPC:42-44
	virtual FString Narration() override { return MCTextString(Message); } // RPC:57-59 getNarrationMessage = MESSAGE
};

void FRlmX_Notices_Consent::Init()
{
	Layout->Default.AlignX(0.5f);                                                                                      // RPC:30 defaultCellSetting().alignHorizontallyCenter()
	TextWidget = MakeShared<FRlmText>(Message, MAX_int32, true);                                                      // RPC:31 MultiLineTextWidget(MESSAGE).setCentered(true)
	Layout->Add(TextWidget.ToSharedRef());                                                                             // RPC:32 addChild(textWidget)
	const TSharedRef<FRlmLinear> Row = Layout->Add(Rlm_Row(8));                                                       // RPC:33 LinearLayout.horizontal().spacing(8)
	Row->Add(Rlm_Button(Rlm_T(TEXT("mco.account.privacy.info.button")), [this] { FRlmConfirmLink::Now(Self(), RlmX_Notices_Gdpr()); })); // RPC:34-35 ConfirmLinkScreen.confirmLink(this, GDPR), trusted (ConfirmLinkScreen.java)
	Row->Add(Rlm_Button(Rlm_T(TEXT("gui.back")), [this] { OnClose(); }));                                             // RPC:36 GUI_BACK -> onClose
	AddAll(*Layout);                                                                                                   // RPC:37
	Reposition();                                                                                                      // RPC:38
}

void FRlmX_Notices_Consent::Reposition()
{
	if (TextWidget.IsValid()) TextWidget->SetMaxW(W - 15); // RPC:48-50 setMaxWidth(width - 15)
	Layout->Arrange();                                                                                                 // RPC:52
	FRlmFrame::CenterIn(*Layout, { 0, 0, W, H });                                                                      // RPC:53 FrameLayout.centerInRectangle(layout, getRectangle())
}

FRlmScreenPtr RlmScr_ParentalConsent(FRlmScreenPtr Last)
{
	return MakeShared<FRlmX_Notices_Consent>(MoveTemp(Last));
}

// ---- RealmsGenericErrorScreen (RGE) ----
struct FRlmX_Notices_Error : FRlmScreen
{
	FRlmScreenPtr Next;    // RGE:19 nextScreen
	FMCRichText Detail;    // RGE:20 detail
	FRlmLines Split;       // RGE:21 splitDetail, MultiLineLabel.EMPTY until init
	FRlmX_Notices_Error(const FMCRichText& InTitle, const FMCRichText& InMessage, FRlmScreenPtr InNext)
		: FRlmScreen(InTitle), Next(MoveTemp(InNext)), Detail(Rlm_Color(InMessage, -2142128)) {} // RGE:35-39; mergeStyles(detail, Style.EMPTY.withColor(-2142128)) = the colour -2142128
	virtual void Init() override;
	virtual void OnClose() override { Rlm_SetScreen(Next); } // RGE:48-50
	virtual FString Narration() override { return MCTextString(Title) + TEXT(". ") + MCTextString(Detail); } // RGE:53-55 joinForNarration(super title, detail), separator ". " (CommonComponents.java:30,66-77)
	virtual void Render(FRlmG& G) override;
};

void FRlmX_Notices_Error::Init()
{
	Add(MakeShared<FRlmButton>(Rlm_T(TEXT("gui.ok")), [this] { OnClose(); }, 200, 20, W / 2 - 100, H - 52)); // RGE:43 GUI_OK bounds(width/2-100, height-52, 200, 20) -> onClose
	Split = FRlmLines::Make(Detail, W * 3 / 4);                                                        // RGE:44 MultiLineLabel.create(font, detail, width * 3 / 4)
}

void FRlmX_Notices_Error::Render(FRlmG& G)
{
	FRlmScreen::Render(G);                                                    // RGE:59 super.extractRenderState
	G.L.Centered(Title, W / 2, 80, -1);                                       // RGE:60 centeredText(title, width/2, 80, -1)
	Split.Draw(G.L, true, W / 2, 100, 9, -1);                                 // RGE:62 splitDetail.visitLines(CENTER, width/2, 100, 9)
}

FRlmScreenPtr RlmScr_Error(const FMCRealmsFail& F, FRlmScreenPtr Next)
{
	// RGE:23-26,66-70 forServiceError: title "mco.errorMessage.realmsService.realmsError" with the errorCode, detail the errorMessage
	const FMCRichText ErrTitle = Rlm_T(TEXT("mco.errorMessage.realmsService.realmsError"), { LexToString(F.Error.ErrorCode()) }); // RGE:68-69 errorDetails.errorCode()
	return MakeShared<FRlmX_Notices_Error>(ErrTitle, Rlm_Lit(F.Error.ErrorMessage()), MoveTemp(Next)); // RGE:69 errorMessage()
}

FRlmScreenPtr RlmScr_Error(const FMCRichText& Message, FRlmScreenPtr Next)
{
	return RlmScr_Error(Rlm_T(TEXT("mco.errorMessage.generic")), Message, MoveTemp(Next)); // RGE:18,27-29 GENERIC_TITLE
}

FRlmScreenPtr RlmScr_Error(const FMCRichText& Title, const FMCRichText& Message, FRlmScreenPtr Next)
{
	return MakeShared<FRlmX_Notices_Error>(Title, Message, MoveTemp(Next)); // RGE:31-33
}

// ---- RealmsConfirmScreen (RCF) ----
struct FRlmX_Notices_Confirm : FRlmScreen
{
	TFunction<void(bool)> Callback; // RCF:11 callback
	FMCRichText Title2;             // RCF:13 title2; title1 is the FRlmScreen Title (RCF:16 super(title1))
	FRlmX_Notices_Confirm(TFunction<void(bool)> InCallback, const FMCRichText& InTitle1, const FMCRichText& InTitle2)
		: FRlmScreen(InTitle1), Callback(MoveTemp(InCallback)), Title2(InTitle2) {} // RCF:15-20
	virtual void Init() override;
	virtual void Render(FRlmG& G) override;
	virtual FString Narration() override { return MCTextString(Title) + TEXT(". ") + MCTextString(Title2); } // RCF:36-38 joinForNarration(title1, title2)
};

void FRlmX_Notices_Confirm::Init()
{
	Add(MakeShared<FRlmButton>(Rlm_T(TEXT("gui.yes")), [this] { Callback(true); }, 100, 20, W / 2 - 105, RlmX_Notices_Row(9)));  // RCF:24 GUI_YES bounds(width/2-105, row(9), 100, 20)
	Add(MakeShared<FRlmButton>(Rlm_T(TEXT("gui.no")), [this] { Callback(false); }, 100, 20, W / 2 + 5, RlmX_Notices_Row(9)));   // RCF:25 GUI_NO bounds(width/2+5, row(9), 100, 20)
}

void FRlmX_Notices_Confirm::Render(FRlmG& G)
{
	FRlmScreen::Render(G);                                     // RCF:30 super.extractRenderState
	G.L.Centered(Title, W / 2, RlmX_Notices_Row(3), -1);       // RCF:31 centeredText(title1, width/2, row(3), -1)
	G.L.Centered(Title2, W / 2, RlmX_Notices_Row(5), -1);      // RCF:32 centeredText(title2, width/2, row(5), -1)
}

FRlmScreenPtr RlmScr_Confirm(TFunction<void(bool)> Callback, const FMCRichText& Title1, const FMCRichText& Title2)
{
	return MakeShared<FRlmX_Notices_Confirm>(MoveTemp(Callback), Title1, Title2);
}

// ---- RealmsTermsScreen (RTS) ----
struct FRlmX_Notices_Terms : FRlmScreen
{
	FRlmScreenPtr Last;      // RTS:27 lastScreen
	FMCRealmsServerRef Server; // RTS:28 realmsServer
	bool bOnLink = false;    // RTS:29 onLink
	FMCRichText StaticText;  // RTS:24 TERMS_STATIC_TEXT
	FMCRichText LinkText;    // RTS:25-26 TERMS_LINK_TEXT = space().append(sentence.2 underlined)
	FRlmX_Notices_Terms(FRlmScreenPtr InLast, FMCRealmsServerRef InServer)
		: FRlmScreen(Rlm_T(TEXT("mco.terms.title"))), Last(MoveTemp(InLast)), Server(MoveTemp(InServer)), // RTS:23,31-35 TITLE
		  StaticText(Rlm_T(TEXT("mco.terms.sentence.1"))), LinkText(Rlm_Add(Rlm_Lit(TEXT(" ")), Rlm_Underline(Rlm_T(TEXT("mco.terms.sentence.2"))))) {}
	virtual void Init() override;
	virtual bool KeyPressed(const FRlmKey& K) override { if (K.Escape()) { Rlm_SetScreen(Last); return true; } return FRlmScreen::KeyPressed(K); } // RTS:51-58
	virtual bool MouseClicked(const FRlmMouse& M, bool bDouble) override; // RTS:72-80
	virtual FString Narration() override { return MCTextString(Title) + TEXT(". ") + MCTextString(StaticText) + TEXT(" ") + MCTextString(LinkText); } // RTS:83-87 joinForNarration(title, static) + SPACE + link
	virtual void Render(FRlmG& G) override;
	void AgreedToTos(); // RTS:60-69
};

void FRlmX_Notices_Terms::Init()
{
	const int32 ColW = W / 4 - 2;                                                                                                          // RTS:39 columnWidth = width / 4 - 2
	Add(MakeShared<FRlmButton>(Rlm_T(TEXT("mco.terms.buttons.agree")), [this] { AgreedToTos(); }, ColW, 20, W / 4, RlmX_Notices_Row(12))); // RTS:40-42 bounds(width/4, row(12), columnWidth, 20)
	Add(MakeShared<FRlmButton>(Rlm_T(TEXT("mco.terms.buttons.disagree")), [this] { Rlm_SetScreen(Last); }, ColW, 20, W / 2 + 4, RlmX_Notices_Row(12))); // RTS:43-47 bounds(width/2+4, row(12), columnWidth, 20)
}

void FRlmX_Notices_Terms::AgreedToTos()
{
	// RTS:60-69: client.agreeToTos() on the worker (the card's Ask rule for RealmsClient calls), on failure only LOGGER.error, the screen stays.
	AskVoid([this](FMCRealmsClient& C, FMCRealmsFail& F) { C.AgreeToTos(F); }, // RTS:61-64 RealmsClient.getOrCreate().agreeToTos()
		[this](FMCRealmsFail& F)
		{
			if (F) { UE_LOG(LogMCUnreal, Error, TEXT("Couldn't agree to TOS")); return; } // RTS:65-68 catch RealmsServiceException
			const FRlmScreenPtr ToScreen = Last;                                                                                          // RTS:65 this.lastScreen
			Rlm_SetScreen(RlmScr_LongTask(ToScreen, { RlmTask_ServerDetails(ToScreen, Server) }));                                         // RTS:65
		});
}

bool FRlmX_Notices_Terms::MouseClicked(const FRlmMouse& M, bool bDouble)
{
	if (M.Button == 0 && bOnLink) // RTS:73 event.isLeftMouse() && onLink
	{
		Rlm_Copy(RlmX_Notices_TermsUrl());  // RTS:74 keyboardHandler.setClipboard(REALMS_TERMS)
		Rlm_OpenUri(RlmX_Notices_TermsUrl()); // RTS:75 Blaze3D.openUri(REALMS_TERMS)
		return true;
	}
	return FRlmScreen::MouseClicked(M, bDouble); // RTS:77 super.mouseClicked
}

void FRlmX_Notices_Terms::Render(FRlmG& G)
{
	FRlmScreen::Render(G);                                                            // RTS:91 super.extractRenderState
	G.L.Centered(Title, W / 2, 17, -1);                                                // RTS:92 centeredText(title, width/2, 17, -1)
	G.L.String(StaticText, W / 2 - 120, RlmX_Notices_Row(5), -1);                     // RTS:93 graphics.text(static, width/2-120, row(5), -1)
	const int32 FirstW = MCGui_Width(StaticText);                                      // RTS:94 font.width(TERMS_STATIC_TEXT)
	const int32 X1 = W / 2 - 121 + FirstW;                                             // RTS:95 width/2 - 121 + firstPartWidth (Java draws at -120, tests at -121; kept as it is)
	const int32 Y1 = RlmX_Notices_Row(5);                                              // RTS:96
	const int32 X2 = X1 + MCGui_Width(LinkText) + 1;                                   // RTS:97 x1 + font.width(TERMS_LINK_TEXT) + 1
	const int32 Y2 = Y1 + 1 + 9;                                                       // RTS:98 y1 + 1 + 9
	bOnLink = G.MouseX() >= X1 && G.MouseX() <= X2 && G.MouseY() >= Y1 && G.MouseY() <= Y2; // RTS:99 onLink = mouseX/y inside the link box
	G.L.String(LinkText, W / 2 - 120 + FirstW, RlmX_Notices_Row(5), bOnLink ? -9670204 : -13408581); // RTS:100 graphics.text(link, width/2-120+firstPartWidth, row(5), onLink ? -9670204 : -13408581)
}

FRlmScreenPtr RlmScr_Terms(FRlmScreenPtr Last, FMCRealmsServerRef Server)
{
	return MakeShared<FRlmX_Notices_Terms>(MoveTemp(Last), MoveTemp(Server));
}

// ---- RealmsPopups (RP) ----
// RP:10-11 COLOR_INFO = 8226750, INFO title.
static FMCRichText RlmX_Notices_InfoTitle() { return Rlm_Color(Rlm_T(TEXT("mco.info")), 8226750); }
// RP:12 WARNING title, red -65536.
static FMCRichText RlmX_Notices_WarningTitle() { return Rlm_Color(Rlm_T(TEXT("mco.warning")), -65536); }

FRlmScreenPtr RlmPopup_Custom(FRlmScreenPtr Behind, const FMCRichText& Title, const FMCRichText& Message, TFunction<void(FRlmPopup&)> OnContinue)
{
	const TSharedPtr<FRlmPopup> P = MakeShared<FRlmPopup>(MoveTemp(Behind), Title);                                // RP:17 PopupScreen.Builder(backgroundScreen, popupTitle)
	P->Message(Message);                                                                                           // RP:18 addMessage(popupMessage)
	P->Button(Rlm_T(TEXT("gui.continue")), OnContinue);                                                            // RP:19 GUI_CONTINUE -> onContinue
	P->Button(Rlm_T(TEXT("gui.cancel")), [](FRlmPopup& S) { S.OnClose(); });                                      // RP:20 GUI_CANCEL -> PopupScreen::onClose
	return P;
}

FRlmScreenPtr RlmPopup_Info(FRlmScreenPtr Behind, const FMCRichText& Message, TFunction<void(FRlmPopup&)> OnContinue)
{
	const TSharedPtr<FRlmPopup> P = MakeShared<FRlmPopup>(MoveTemp(Behind), RlmX_Notices_InfoTitle());             // RP:25 Builder(backgroundScreen, INFO)
	P->Message(Message);                                                                                           // RP:26
	P->Button(Rlm_T(TEXT("gui.continue")), OnContinue);                                                            // RP:27
	P->Button(Rlm_T(TEXT("gui.cancel")), [](FRlmPopup& S) { S.OnClose(); });                                      // RP:28
	return P;
}

FRlmScreenPtr RlmPopup_Warning(FRlmScreenPtr Behind, const FMCRichText& Message, TFunction<void(FRlmPopup&)> OnContinue)
{
	const TSharedPtr<FRlmPopup> P = MakeShared<FRlmPopup>(MoveTemp(Behind), RlmX_Notices_WarningTitle());          // RP:33 Builder(backgroundScreen, WARNING)
	P->Message(Message);                                                                                           // RP:34
	P->Button(Rlm_T(TEXT("gui.continue")), OnContinue);                                                            // RP:35
	P->Button(Rlm_T(TEXT("gui.cancel")), [](FRlmPopup& S) { S.OnClose(); });                                      // RP:36
	return P;
}

FRlmScreenPtr RlmPopup_WarningOk(FRlmScreenPtr Behind, const FMCRichText& Message, TFunction<void(FRlmPopup&)> OnContinue)
{
	const TSharedPtr<FRlmPopup> P = MakeShared<FRlmPopup>(MoveTemp(Behind), RlmX_Notices_WarningTitle());          // RP:41 Builder(backgroundScreen, WARNING)
	P->Message(Message);                                                                                           // RP:41 addMessage(popupMessage)
	P->Button(Rlm_T(TEXT("gui.ok")), OnContinue);                                                                  // RP:41 GUI_OK -> onContinue, the only button
	return P;
}