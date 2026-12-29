// MCRealmsScrInvites.cpp: ports of com/mojang/realmsclient/gui/screens: RealmsPendingInvitesScreen.java (RPI) and, from
// gui/screens/configuration, RealmsInviteScreen.java (RIS).
#include "Gui/MCRealmsScreens.h"
#include "MCUnreal.h" // LogMCUnreal, for the LOGGER.error of RPI:44 and RPI:197

// StringUtil.isBlank (StringUtil.java:92-93), ported per file like MCRealmsScrCreate.cpp:7; nothing shared exists in a header.
static bool RlmX_Invites_IsBlank(const FString& S) { return S.TrimStartAndEnd().IsEmpty(); }

// CommonLayouts.labeledElement (CommonLayouts.java:18-23): vertical LinearLayout spacing 4, StringWidget label above the element.
static TSharedRef<FRlmLinear> RlmX_Invites_Labeled(const FMCRichText& Label, const TSharedRef<FRlmWidget>& Element)
{
	TSharedRef<FRlmLinear> L = Rlm_Column(4); // CommonLayouts.java:19
	L->Add(MakeShared<FRlmString>(Label));    // CommonLayouts.java:20
	L->Add(Element);                          // CommonLayouts.java:21
	return L;
}

// RPI:141-153 getCreateNarration, per button: narrator.select(joinForNarration(default, realmName, realmOwnerName, age)); a Button's default
// narration is gui.narrate.button with its own message (Button.java:45-47 with AbstractWidget.java:91-97), and joinForNarration joins with
// ". " (CommonComponents.java:30,66-77). Each button resolves its own default, so each gets its own string.
static FString RlmX_Invites_Narration(const FMCRichText& Msg, const FMCRealmsPendingInvite& I)
{
	const FString Joined = MCNarrate_Text(TEXT("gui.narrate.button"), { MCTextString(Msg) }) + TEXT(". ") + I.RealmName + TEXT(". ") + I.OwnerName + TEXT(". ") + MCTextString(Rlm_AgeFrom(I.DateMs));
	return MCNarrate_Text(TEXT("narrator.select"), { Joined });
}

struct FRlmX_Invites_Screen; // RPI:36, named here for the Entry of RPI:94, the Java inner class that reaches the outer screen

// ---- SpriteIconButton (SpriteIconButton.java) with a WidgetSprites pair (RPI:97-102): builder(..., false) is iconOnly = false, so the display
// state is TEXT_AND_OFFSET_ICON (SpriteIconButton.java:73-75): default sprite, scrolling label, sprite at the offset spot (SpriteIconButton.java:38-49,51-67).
// FRlmIconButton keeps one sprite id, so the "_highlighted" half of the pair is held here.
struct FRlmX_Invites_SpriteButton : FRlmIconButton
{
	FString Hi; // the "_highlighted" id (RPI:98,101); WidgetSprites(s, focused) keeps focused for both states (WidgetSprites.java:10-12,18-24)
	FRlmX_Invites_SpriteButton(const FMCRichText& T, TFunction<void()> P, const FString& InSprite, const FString& InHi)
		: FRlmIconButton(T, MoveTemp(P), EShow::TextAndOffsetIcon, InSprite, 18, 18, 21, 21), Hi(InHi) {} // .sprite(s, 18, 18).size(21, 21) (RPI:127-128); SPRITE_TEXTURE_SIZE 18 (RPI:103), SPRITE_SIZE 21 (RPI:104)
	virtual void Contents(FRlmG& G) override
	{
		DefaultSprite(G);                                                                    // SpriteIconButton.java:40 extractDefaultSprite
		const int32 L = X + 2, R = X + W - IconW - 4, C = X + W / 2;                         // SpriteIconButton.java:52-54
		MCScrollingLabel(G.L, Label(), C, L, R, Y, Y + H, G.Now);                            // SpriteIconButton.java:55-56 acceptScrolling(getMessage, centerX, left, right, ...)
		const FString S = MCWidgetSprite(bActive, Highlighted(), Sprite, Sprite, Hi, Hi);    // ScaledWidgetSprites.java:16-19 via WidgetSprites.java:18-24: get(isActive, isHighlighted)
		G.L.Sprite(S, X + W - IconW - 2, Y + H / 2 - IconH / 2, IconW, IconH);               // SpriteIconButton.java:57-58,66 extractSprite at the offset spot, not centred
	}
};

// ---- PendingInvitationSelectionList (RPI:214-239) ----
struct FRlmX_Invites_List : FRlmList
{
	FRlmX_Invites_List(int32 InW, int32 InH, int32 InY) : FRlmList(false, InW, InH, InY, 36) {} // super(minecraft, width, layout.getContentHeight(), layout.getHeaderHeight(), 36) (RPI:217-225); ITEM_HEIGHT 36 (RPI:215); bObjects false = ContainerObjectSelectionList (RPI:214)
	virtual int32 RowW() const override { return 280; }                 // getRowWidth (RPI:227-230)
	bool HasPendingInvites() const { return Items.Num() == 0; }         // RPI:232-234: the name misleads, it is true when getItemCount() == 0, i.e. when there are NO invites
	void RemoveInvitation(const FRlmEntryPtr& E) { RemoveEntry(E); }    // removeInvitation (RPI:236-238)
};

// ---- Entry (RPI:94-212), a ContainerObjectSelectionList.Entry: the two buttons are the children (RPI:138,155-163) ----
struct FRlmX_Invites_Entry : FRlmEntry
{
	FMCRealmsPendingInvite Invite;                                        // RPI:106 pendingInvite
	FRlmX_Invites_List* Lst;                                              // RPI:116,202: the list the Java inner class reaches through the outer screen
	FRlmX_Invites_Screen* Owner;                                          // RPI:186-210: handleInvitation asks through the outer screen
	TSharedPtr<FRlmString> RealmName, RealmOwnerName, InviteDate;         // RPI:110-112
	TSharedPtr<FRlmX_Invites_SpriteButton> Accept, Reject;                // RPI:108-109
	FRlmX_Invites_Entry(const FMCRealmsPendingInvite& InInvite, FRlmX_Invites_List* InLst, FRlmX_Invites_Screen* InOwner)
		: Invite(InInvite), Lst(InLst), Owner(InOwner) // RPI:114-115
	{
		bContainer = true;                                             // ContainerObjectSelectionList.Entry (RPI:94): mouse and focus go to the kids
		const int32 MaxW = Lst->RowW() - 32 - 32 - 42;                 // RPI:116 getRowWidth() - 32 - 32 - 42 = 174
		RealmName = MakeShared<FRlmString>(Rlm_Lit(Invite.RealmName));                                   // RPI:117 literal(realmName).setMaxWidth
		RealmName->MaxW = MaxW;
		RealmOwnerName = MakeShared<FRlmString>(Rlm_Color(Rlm_Lit(Invite.OwnerName), -6250336));         // RPI:118-119 literal(realmOwnerName).withColor(-6250336)
		RealmOwnerName->MaxW = MaxW;
		InviteDate = MakeShared<FRlmString>(Rlm_Color(Rlm_AgeFrom(Invite.DateMs), -6250336));           // RPI:120-124 mergeStyles(convertToAgePresentationFromInstant, Style.EMPTY.withColor(-6250336))
		InviteDate->MaxW = MaxW;
		const FMCRichText AcceptMsg = Rlm_T(TEXT("mco.invites.button.accept")), RejectMsg = Rlm_T(TEXT("mco.invites.button.reject")); // RPI:95-96
		Accept = MakeShared<FRlmX_Invites_SpriteButton>(AcceptMsg, [this] { HandleInvitation(true); }, TEXT("pending_invite/accept"), TEXT("pending_invite/accept_highlighted"));     // RPI:97-99,126-131 builder(ACCEPT_INVITE, v -> handleInvitation(true), false)
		Reject = MakeShared<FRlmX_Invites_SpriteButton>(RejectMsg, [this] { HandleInvitation(false); }, TEXT("pending_invite/reject"), TEXT("pending_invite/reject_highlighted"));   // RPI:100-102,132-137
		Accept->Narration = RlmX_Invites_Narration(AcceptMsg, Invite); // RPI:125,129 createNarration(narration), narration = getCreateNarration(pendingInvite)
		Accept->Tooltip = AcceptMsg;                                   // RPI:130 withTootip (SpriteIconButton.java:96-99 Tooltip.create(message))
		Reject->Narration = RlmX_Invites_Narration(RejectMsg, Invite); // RPI:135
		Reject->Tooltip = RejectMsg;                                   // RPI:136
	}
	virtual TArray<FRlmPtr> Kids() override { TArray<FRlmPtr> R; R.Add(Accept); R.Add(Reject); return R; } // children() and narratables() (RPI:155-163)
	virtual void Draw(FRlmG& G, bool) override;                           // extractContent (RPI:166-182), defined below
	void HandleInvitation(bool bAccept);                                  // RPI:184-211, defined below: it needs the complete screen
};

// ---- RealmsPendingInvitesScreen (RPI:36-92) ----
struct FRlmX_Invites_Screen : FRlmScreen
{
	FRlmScreenPtr Last;                          // RPI:39 lastScreen
	FRlmFrameLayout Layout;                      // RPI:48 , HeaderAndFooterLayout.java:11,21-23
	TSharedPtr<FRlmX_Invites_List> List;         // RPI:49 pendingInvitationSelectionList
	bool bFetched = false;                       // RPI:89 pendingInvites.isDone()
	FRlmX_Invites_Screen(FRlmScreenPtr InLast, const FMCRichText& InTitle) : FRlmScreen(InTitle), Last(MoveTemp(InLast)), Layout(this) {} // RPI:51-54
	virtual void Init() override;                // RPI:57-71
	virtual void Reposition() override { Layout.Arrange(); if (List.IsValid()) List->UpdateSize(W, Layout); } // repositionElements (RPI:74-79)
	virtual void Render(FRlmG& G) override;      // extractRenderState (RPI:87-92)
	virtual void OnClose() override { Rlm_SetScreen(Last); } // onClose (RPI:82-84)
};

void FRlmX_Invites_Screen::Init()
{
	RlmMain_RefreshPendingInvites(); // RPI:58 RealmsMainScreen.refreshPendingInvites()
	Layout.TitleHeader(Title);       // RPI:59 addTitleHeader(title, font)
	List = MakeShared<FRlmX_Invites_List>(W, Layout.ContentH(), Layout.HeaderH); // RPI:60 , RPI:217-225
	Layout.Contents->Add(List.ToSharedRef());                                                      // RPI:60
	// RPI:40-47 starts the request in the field initializer, before init(); AsShared() needs the built shared_ptr, so the fetch starts here and
	// Ask's answer is the RPI:61-67 thenAcceptAsync(screenExecutor): Done runs only while this screen is open, like the screenExecutor.
	Ask<TArray<FMCRealmsPendingInvite>>(
		[](FMCRealmsClient& C, FMCRealmsFail& F) { return C.PendingInvites(F); }, // RPI:42 RealmsClient.getOrCreate().pendingInvites().pendingInvites()
		[this](TArray<FMCRealmsPendingInvite>& V, FMCRealmsFail& F)
		{
			bFetched = true;                                                                                              // RPI:89 isDone(), true after the catch below too
			if (F) UE_LOG(LogMCUnreal, Error, TEXT("Couldn't list invites"));                                                  // RPI:43-45 LOGGER.error, and List.of() comes back as the empty V
			List->ClearEntries();                                                                                         // RPI:63 replaceEntries(entries)
			for (const FMCRealmsPendingInvite& I : V) List->AddEntry(MakeShared<FRlmX_Invites_Entry>(I, List.Get(), this)); // RPI:62-63 map
			if (!List->Items.Num()) GMCNarrator.SaySystemQueued(MCTextString(Rlm_T(TEXT("mco.invites.nopending"))));     // RPI:64-66,38 saySystemQueued(NO_PENDING_INVITES_TEXT)
		});
	Layout.Footer->Add(Rlm_Button(Rlm_T(TEXT("gui.done")), [this] { OnClose(); }, 200)); // RPI:68 GUI_DONE (CommonComponents.java:10), width(200)
	AddAll(Layout);                                           // RPI:69 layout.visitWidgets(addRenderableWidget)
	Reposition();                                             // RPI:70
}

void FRlmX_Invites_Screen::Render(FRlmG& G)
{
	FRlmScreen::Render(G);                                                                                           // RPI:88 super.extractRenderState
	// RPI:89-91: hasPendingInvites() is getItemCount() == 0 (RPI:232-234), the name misleads: the text shows when the fetch is done and the list is empty.
	if (bFetched && List.IsValid() && List->HasPendingInvites()) G.L.Centered(Rlm_T(TEXT("mco.invites.nopending")), W / 2, H / 2 - 20, -1); // RPI:38,90 centeredText(NO_PENDING_INVITES_TEXT, width/2, height/2 - 20, -1)
}

void FRlmX_Invites_Entry::Draw(FRlmG& G, bool) // extractContent (RPI:166-182)
{
	const int32 x = CX(), y = CY(), textX = x + 38;                              // RPI:167-169; TEXT_LEFT 38 (RPI:105)
	Rlm_PlayerFace(G, x, y, 32, Invite.OwnerId);                                  // RPI:170 extractPlayerFace(graphics, x, y, 32, realmOwnerUuid)
	RealmName->SetPos(textX, y + 1); RealmName->Render(G);                        // RPI:171-172
	RealmOwnerName->SetPos(textX, y + 12); RealmOwnerName->Render(G);             // RPI:173-174
	InviteDate->SetPos(textX, y + 24); InviteDate->Render(G);                     // RPI:175-176
	const int32 buttonY = y + CH() / 2 - 10;                                      // RPI:177 y + getContentHeight()/2 - 10
	Accept->SetPos(x + CW() - 16 - 42, buttonY); Accept->Render(G);               // RPI:178-179
	Reject->SetPos(x + CW() - 8 - 21, buttonY); Reject->Render(G);                // RPI:180-181
}

void FRlmX_Invites_Entry::HandleInvitation(bool bAccept) // RPI:184-211
{
	const FString Id = Invite.Id;                                  // RPI:185 invitationId()
	// RPI:186-199 supplyAsync(ioPool) accept/rejectInvitation; a RealmsServiceException is logged and becomes result false, and UE gives every
	// failure as FMCRealmsFail, so the log is here in the answer. RPI:200-210 thenAcceptAsync(screenExecutor) is AskVoid: Done runs only while
	// this screen is open, like the screenExecutor. Me keeps the entry alive until the answer is done, like the Java lambda holds this.
	Owner->AskVoid([Id, bAccept](FMCRealmsClient& C, FMCRealmsFail& F) { if (bAccept) C.AcceptInvitation(Id, F); else C.RejectInvitation(Id, F); },
		[this, Me = StaticCastSharedRef<FRlmEntry>(AsShared()), bAccept](FMCRealmsFail& F)
		{
			if (F) { UE_LOG(LogMCUnreal, Error, TEXT("Couldn't handle invite")); return; } // RPI:196-199,201: result false logs and nothing else runs
			Lst->RemoveInvitation(Me);                             // RPI:202 removeInvitation(this); FRlmList::RemoveEntry already repositions (MCRealmsUi.cpp:181), like AbstractSelectionList.java:409-412
			if (bAccept) RlmMain_RefreshServerList();              // RPI:203-205 serverListUpdateTask.reset()
			RlmMain_RefreshPendingInvites();                       // RPI:208 pendingInvitesTask.reset()
		});
}

FRlmScreenPtr RlmScr_PendingInvites(FRlmScreenPtr Last, const FMCRichText& Title)
{
	return MakeShared<FRlmX_Invites_Screen>(MoveTemp(Last), Title); // RPI:51-54
}

// ---- RealmsInviteScreen (RIS:18-104) ----
struct FRlmX_Invites_InviteScreen : FRlmScreen
{
	FRlmConfigureRef Configure; // RIS:28 configureScreen
	FMCRealmsServerRef ServerData; // RIS:27 serverData
	FRlmFrameLayout Layout; // RIS:24
	TSharedPtr<FRlmBox> ProfileName; // RIS:25 @Nullable EditBox profileName
	TSharedPtr<FRlmButton> InviteButton; // RIS:26 @Nullable Button inviteButton
	FMCRichText Message; bool bHasMessage = false; // RIS:29 @Nullable Component message
	FRlmX_Invites_InviteScreen(FRlmConfigureRef InConfigure, FMCRealmsServerRef InServer)
		: FRlmScreen(Rlm_T(TEXT("mco.configure.world.buttons.invite"))), Configure(MoveTemp(InConfigure)), ServerData(MoveTemp(InServer)), Layout(this) {} // RIS:19,31-35 super(TITLE)
	virtual void Init() override; // RIS:38-47
	virtual void Reposition() override { Layout.Arrange(); } // RIS:49-52 repositionElements is arrangeElements only
	virtual void SetInitialFocus() override { if (ProfileName.IsValid()) InitialFocus(ProfileName); } // RIS:54-59 setInitialFocus(profileName)
	virtual void Render(FRlmG& G) override; // RIS:97-103
	virtual void OnClose() override { Rlm_SetScreen(Configure); } // RIS:92-94 onClose -> setScreen(configureScreen)
	void OnInvite(); // RIS:61-85
	void ShowMessage(const FMCRichText& M); // RIS:87-90
};

void FRlmX_Invites_InviteScreen::Init()
{
	Layout.TitleHeader(Title); // RIS:39 addTitleHeader(TITLE, font); Title is the RIS:19 constant
	TSharedRef<FRlmLinear> Content = Rlm_Column(8); // RIS:40 LinearLayout.vertical().spacing(8)
	Layout.Contents->Add(Content); // RIS:40
	const FMCRichText NameLabel = Rlm_Color(Rlm_T(TEXT("mco.configure.world.invite.profile.name")), -6250336); // RIS:20 NAME_LABEL withColor(-6250336)
	ProfileName = MakeShared<FRlmBox>(200, 20, Rlm_T(TEXT("mco.configure.world.invite.profile.name"))); // RIS:41 EditBox(font, 200, 20, translatable(...)): plain, not the coloured label
	Content->Add(RlmX_Invites_Labeled(NameLabel, ProfileName.ToSharedRef())); // RIS:42 CommonLayouts.labeledElement(font, profileName, NAME_LABEL)
	InviteButton = Content->Add(Rlm_Button(Title, [this] { OnInvite(); }, 200)); // RIS:19,43 Button.builder(TITLE, this::onInvite).width(200)
	Layout.Footer->Add(Rlm_Button(Rlm_T(TEXT("gui.back")), [this] { OnClose(); }, 200)); // RIS:44 GUI_BACK (CommonComponents.java:18) width(200)
	AddAll(Layout); // RIS:45 layout.visitWidgets(addRenderableWidget)
	Reposition(); // RIS:46
}

void FRlmX_Invites_InviteScreen::OnInvite() // RIS:61-85
{
	if (InviteButton.IsValid() && ProfileName.IsValid()) // RIS:62
	{
		if (RlmX_Invites_IsBlank(ProfileName->Value())) ShowMessage(Rlm_Color(Rlm_T(TEXT("mco.configure.world.players.error")), -65536)); // RIS:22,63-64 NO_SUCH_PLAYER_ERROR_TEXT
		else if (ServerData->Players.ContainsByPredicate([this](const FMCRealmsPlayer& P) { return P.Name.Equals(ProfileName->Value(), ESearchCase::IgnoreCase); })) ShowMessage(Rlm_Color(Rlm_T(TEXT("mco.configure.world.players.invite.duplicate")), -65536)); // RIS:23,65-66 anyMatch equalsIgnoreCase on the raw value
		else
		{
			const int64 ServerId = ServerData->Id; // RIS:68 serverData.id
			const FString Name = ProfileName->Value().TrimStartAndEnd(); // RIS:69 getValue().trim()
			InviteButton->bActive = false; // RIS:70 inviteButton.active = false
			ProfileName->bEditable = false; // RIS:71 setEditable(false)
			ShowMessage(Rlm_Color(Rlm_T(TEXT("mco.configure.world.players.inviting")), -6250336)); // RIS:21,72 INVITING_PLAYER_TEXT
			// RIS:73-82 supplyAsync(ioPool) of configureScreen.invitePlayer, then thenAcceptAsync(screenExecutor): FRlmM_Configure::InvitePlayer
			// (MCRealmsMain.cpp:314-318) is built for the Work of an Ask, it logs and posts its own state changes. Me keeps this screen alive
			// past Rlm_SetScreen, like the Java lambda holds this.
			Ask<bool>([Cfg = Configure, ServerId, Name](FMCRealmsClient&, FMCRealmsFail&) { return Cfg->InvitePlayer(ServerId, Name); },
				[this, Me = Self()](bool& Ok, FMCRealmsFail&)
				{
					if (Ok) Rlm_SetScreen(Configure); // RIS:74-75 setScreen(configureScreen)
					else ShowMessage(Rlm_Color(Rlm_T(TEXT("mco.configure.world.players.error")), -65536)); // RIS:22,76-78 else NO_SUCH_PLAYER_ERROR_TEXT
					ProfileName->bEditable = true; // RIS:80 setEditable(true), on both paths
					InviteButton->bActive = true; // RIS:81 active = true
				});
		}
	}
}

void FRlmX_Invites_InviteScreen::ShowMessage(const FMCRichText& M)
{
	Message = M; bHasMessage = true; // RIS:88
	GMCNarrator.SaySystemNow(MCTextString(M)); // RIS:89 narrator.saySystemNow(message)
}

void FRlmX_Invites_InviteScreen::Render(FRlmG& G)
{
	FRlmScreen::Render(G); // RIS:99 super.extractRenderState
	if (bHasMessage && InviteButton.IsValid()) G.L.Centered(Message, W / 2, InviteButton->GetY() + InviteButton->GetH() + 8, -1); // RIS:100-101 centeredText(message, width/2, getY()+getHeight()+8, -1)
}

FRlmScreenPtr RlmScr_Invite(FRlmConfigureRef Configure, FMCRealmsServerRef Server)
{
	return MakeShared<FRlmX_Invites_InviteScreen>(Configure, MoveTemp(Server)); // RIS:31-35
}