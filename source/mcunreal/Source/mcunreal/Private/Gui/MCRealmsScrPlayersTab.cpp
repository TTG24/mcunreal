// MCRealmsScrPlayersTab.cpp: port of com/mojang/realmsclient/gui/screens/configuration/RealmsPlayersTab.java (RPT), the players tab of RealmsConfigureWorldScreen.
#include "Gui/MCRealmsScreens.h"
#include "Gui/MCGuiDraw.h" // MCGui_Width, the font.width of the button widths (RPT:185,198,211)
#include "MCUnreal.h" // LogMCUnreal, for the LOGGER.error of RPT:225,239,253

struct FRlmX_PlayersTab_Tab; // the Java inner classes reach the outer tab through RealmsPlayersTab.this (RPT:82-317); every body that reads it sits below the tab's definition

// CommonComponents.joinForNarration joins with ". " (CommonComponents.java:30,66-77, as MCRealmsScrInvites.cpp:20)
static FString RlmX_PlayersTab_Join(const TArray<FString>& Parts) { return FString::Join(Parts, TEXT(". ")); }
// AbstractWidget.java:91-97: a button's default narration is translatable("gui.narrate.button", message), what defaultNarrationSupplier.get() gives (Button.java:46)
static FString RlmX_PlayersTab_Default(const FMCRichText& Msg) { return MCNarrate_Text(TEXT("gui.narrate.button"), { MCTextString(Msg) }); }

// ---- HeaderEntry (RPT:85-128), a ContainerObjectSelectionList.Entry with one FocusableTextWidget (RPT:126-127) ----
struct FRlmX_PlayersTab_Header : FRlmEntry
{
	FRlmX_PlayersTab_Tab* Tab; TSharedPtr<FRlmFocusText> Widget; FString Cache = TEXT(""); // :86 cachedNumberOfInvites starts ""
	FRlmX_PlayersTab_Header(FRlmX_PlayersTab_Tab* InTab) : Tab(InTab) // :89-95
	{
		bContainer = true; // ContainerObjectSelectionList.Entry (RPT:82-83): mouse and focus go to the kids
		Widget = MakeShared<FRlmFocusText>(Rlm_Underline(Rlm_T(TEXT("mco.configure.world.invited.number"), { TEXT("") }))); // :90-91 translatable(..., [""]).withStyle(UNDERLINE), builder defaults, padding 4 (MCRealmsUi.cpp:125)
		Widget->bAlwaysBorder = false; Widget->Fill = FRlmFocusText::EFill::OnFocus; // :92 alwaysShowBorder(false), :93 backgroundFill(ON_FOCUS)
	}
	virtual TArray<FRlmPtr> Kids() override { TArray<FRlmPtr> R; R.Add(Widget); return R; } // children() and narratables() (:119-127)
	virtual void Draw(FRlmG& G, bool) override; // extractContent (:97-113), below the tab: it reads Tab->Server and Tab->List
};

// ---- InvitedObjectSelectionList (RPT:130-163) ----
struct FRlmX_PlayersTab_List : FRlmList
{
	FRlmX_PlayersTab_Tab* Tab;
	FRlmX_PlayersTab_List(FRlmX_PlayersTab_Tab* InTab, int32 InW, int32 InH); // :133-135, below the tab: it reads Configure->HeaderHeight()
	virtual int32 RowW() const override { return 300; } // getRowWidth (:159-162)
	virtual void DrawBackground(FRlmG&) override {} // extractListBackground is empty (:151-153)
	virtual void DrawSeparators(FRlmG&) override {} // extractListSeparators is empty (:155-157)
	void UpdateList() { ClearEntries(); PopulateList(); } // updateList (:137-140)
	void PopulateList(); // populateList (:142-149), below the tab
};

// ---- PlayerEntry (RPT:165-317): the three sprite icon buttons are the children and the narratables (RPT:282-290) ----
struct FRlmX_PlayersTab_Entry : FRlmEntry
{
	FRlmX_PlayersTab_Tab* Tab; int32 Index; // :175 playerInfo; :182 index = serverData.players.indexOf(playerInfo), the list position the entry was made from
	TSharedPtr<FRlmIconButton> MakeOpButton, RemoveOpButton, RemoveButton; // :176-178
	FRlmX_PlayersTab_Entry(FRlmX_PlayersTab_Tab* InTab, int32 InIndex); // :180-218, below the tab: it reads Tab->Server
	void Op(bool bOp); // :221-243 op and deop, below the tab
	void Uninvite(); // :245-265, below the tab
	void UpdateOps(const TSet<FString>& Ops); // :267-271, below the tab
	void UpdateOpButtons(); // :273-276, below the tab
	TSharedPtr<FRlmIconButton> ActiveOp() const { return MakeOpButton->bVisible ? MakeOpButton : RemoveOpButton; } // :278-281 activeOpButton()
	virtual TArray<FRlmPtr> Kids() override { TArray<FRlmPtr> R; R.Add(ActiveOp()); R.Add(RemoveButton); return R; } // children() and narratables() (:282-290)
	virtual void Draw(FRlmG& G, bool) override; // extractContent (:292-316), below the tab
};

// ---- RealmsPlayersTab (RPT:32-318) extends GridLayoutTab implements RealmsConfigurationTab ----
struct FRlmX_PlayersTab_Tab : FRlmConfigTab
{
	FRlmConfigureRef Configure; FMCRealmsServerRef Server; TSharedPtr<FRlmX_PlayersTab_List> List; // :37-41 configurationScreen, serverData, invitedList; the font comes from the screen and is not needed here
	FRlmX_PlayersTab_Tab(FRlmConfigureRef InConfigure, FMCRealmsServerRef InServer) : Configure(MoveTemp(InConfigure)), Server(MoveTemp(InServer)) // :43-47
	{
		Title = Rlm_T(TEXT("mco.configure.world.players.title")); // TITLE (:34); FRlmM_Configure sets the same on it (MCRealmsMain.cpp:270,291)
		Layout->RowGap = 8; Layout->ColGap = 8; // :48 layout.spacing(8), PADDING 8 (:36)
		FRlmRows Rows(Layout, 1); // :48 createRowHelper(1)
		List = MakeShared<FRlmX_PlayersTab_List>(this, Configure->W, ListHeight()); // :49-52
		Rows.Add(List.ToSharedRef(), 1, FRlmCell().Center()); // :51 alignVerticallyTop() (YA 0, the cell default) .alignHorizontallyCenter()
		const TSharedRef<FRlmLinear> Actions = Rows.Add(Rlm_Row(8), 1, FRlmCell().Center().BottomSide()); // :53 LinearLayout.horizontal().spacing(8), alignVerticallyBottom().alignHorizontallyCenter()
		const FMCRealmsServerRef LinkServer = Server; // :56,:61 the two buttons read the constructor parameter serverData, which updateData does not reassign, as MCRealmsScrSubscriptionTab.cpp:39
		Actions->Add(Rlm_Button(Rlm_T(TEXT("mco.configure.world.buttons.invite")), [this, LinkServer] { Rlm_SetScreen(RlmScr_Invite(Configure, LinkServer)); })); // :54-59 Button.builder(translatable("mco.configure.world.buttons.invite"), v ->
		Actions->Add(Rlm_Button(Rlm_T(TEXT("mco.configure.world.buttons.invite_codes")), [this, LinkServer] { Rlm_SetScreen(RlmScr_InviteCodes(Configure, LinkServer)); })); // :60-62, RealmsInviteCodesScreen.TITLE = translatable("mco.configure.world.buttons.invite_codes") (RealmsInviteCodesScreen.java:29)
		UpdateData(Server); // :63
	}
	int32 ListHeight() const { return Configure->ContentHeight() - 20 - 16; } // calculateListHeight (:66-68)
	virtual void DoLayout(const FRlmRect& R) override { List->UpdateSize(Configure->W, ListHeight(), List->GetX(), List->GetY()); FRlmGridTab::DoLayout(R); } // :70-74 updateSizeAndPosition(width, calculateListHeight(), list.getX(), list.getY()), then super.doLayout
	virtual void UpdateData(FMCRealmsServerRef S) override { Server = S; List->UpdateList(); } // :76-80 serverData = data; invitedList.updateList(serverData)
};

// ---- the bodies that read the tab, below its definition ----

FRlmX_PlayersTab_List::FRlmX_PlayersTab_List(FRlmX_PlayersTab_Tab* InTab, int32 InW, int32 InH)
	: FRlmList(false, InW, InH, InTab->Configure->HeaderHeight(), 36), Tab(InTab) {} // :133-135 super(minecraft, width, height, configurationScreen.getHeaderHeight(), 36); PLAYER_ENTRY_HEIGHT 36 (:131); bObjects false = ContainerObjectSelectionList (MCRealmsUi.h:260)

void FRlmX_PlayersTab_List::PopulateList() // populateList (:142-149)
{
	const TSharedRef<FRlmX_PlayersTab_Header> Head = MakeShared<FRlmX_PlayersTab_Header>(Tab); // :143
	AddEntry(Head, 9 + Head->Widget->Padding * 2); // :144 addEntry(entry, entry.height(9)); height(lineHeight) = lineHeight + padding * 2 (:115-117), padding 4 (MCRealmsUi.cpp:125)
	for (int32 i = 0; i < Tab->Server->Players.Num(); ++i) AddEntry(MakeShared<FRlmX_PlayersTab_Entry>(Tab, i)); // :146-148 a PlayerEntry per player, the default height 36 (:131,134)
}

void FRlmX_PlayersTab_Header::Draw(FRlmG& G, bool) // extractContent (:98-113)
{
	const FString N = LexToString(Tab->Server->Players.Num()); // :99 players != null ? Integer.toString(size) : "0"; a UE array is never null, so the count
	if (N != Cache) { Cache = N; Widget->SetMsg(Rlm_Underline(Rlm_T(TEXT("mco.configure.world.invited.number"), { N }))); } // :100-105 setMessage(translatable(..., [n]).withStyle(UNDERLINE)), only when the count changed
	Widget->SetPos(Tab->List->RowLeft() + Tab->List->RowW() / 2 - Widget->GetW() / 2, Y + H / 2 - Widget->GetH() / 2); // :107-111 getRowLeft() + getRowWidth() / 2 - widget.getWidth() / 2, getY() + getHeight() / 2 - widget.getHeight() / 2
	Widget->Render(G); // :112 extractRenderState
}

FRlmX_PlayersTab_Entry::FRlmX_PlayersTab_Entry(FRlmX_PlayersTab_Tab* InTab, int32 InIndex) : Tab(InTab), Index(InIndex) // :180-182 index = serverData.players.indexOf(playerInfo), the entry is made from the list position
{
	bContainer = true; // ContainerObjectSelectionList.Entry (RPT:82-83)
	const FMCRichText Normal = Rlm_T(TEXT("mco.configure.world.invites.normal.tooltip")), OpTip = Rlm_T(TEXT("mco.configure.world.invites.ops.tooltip")), RemoveTip = Rlm_T(TEXT("mco.configure.world.invites.remove.tooltip")); // :167-169 NORMAL_USER_TEXT, OP_TEXT, REMOVE_TEXT
	const FString Name = Tab->Server->Players.IsValidIndex(InIndex) ? Tab->Server->Players[InIndex].Name : FString(); // :189,202,213 playerInfo.name
	// builder(TEXT, action, false) is iconOnly = false, so TEXT_AND_OFFSET_ICON (SpriteIconButton.java:73-75, as MCRealmsScrInvites.cpp:29-31); .sprite(SPRITE, 8, 7) (:170,184,197,210), .width(16 + font.width(TEXT)) (:185,198,211), height the Button default 20 (Button.java:15)
	MakeOpButton = MakeShared<FRlmIconButton>(Normal, [this] { Op(true); }, FRlmIconButton::EShow::TextAndOffsetIcon, TEXT("player_list/make_operator"), 8, 7, 16 + MCGui_Width(Normal)); // :183-185, MAKE_OP_SPRITE (:170)
	MakeOpButton->Narration = RlmX_PlayersTab_Join({ MCNarrate_Text(TEXT("mco.invited.player.narration"), { Name }), RlmX_PlayersTab_Default(Normal), MCNarrate_Text(TEXT("narration.cycle_button.usage.focused"), { MCTextString(OpTip) }) }); // :186-194 createNarration(joinForNarration(player, default, usage.focused[OP_TEXT]))
	RemoveOpButton = MakeShared<FRlmIconButton>(OpTip, [this] { Op(false); }, FRlmIconButton::EShow::TextAndOffsetIcon, TEXT("player_list/remove_operator"), 8, 7, 16 + MCGui_Width(OpTip)); // :196-198 builder(OP_TEXT, deop, false), REMOVE_OP_SPRITE (:171)
	RemoveOpButton->Narration = RlmX_PlayersTab_Join({ MCNarrate_Text(TEXT("mco.invited.player.narration"), { Name }), RlmX_PlayersTab_Default(OpTip), MCNarrate_Text(TEXT("narration.cycle_button.usage.focused"), { MCTextString(Normal) }) }); // :199-208 usage.focused[NORMAL_USER_TEXT]
	RemoveButton = MakeShared<FRlmIconButton>(RemoveTip, [this] { Uninvite(); }, FRlmIconButton::EShow::TextAndOffsetIcon, TEXT("player_list/remove_player"), 8, 7, 16 + MCGui_Width(RemoveTip)); // :209-211 builder(REMOVE_TEXT, uninvite, false), REMOVE_PLAYER_SPRITE (:172)
	RemoveButton->Narration = RlmX_PlayersTab_Join({ MCNarrate_Text(TEXT("mco.invited.player.narration"), { Name }), RlmX_PlayersTab_Default(RemoveTip) }); // :212-217 joinForNarration(player, default), no usage part
	UpdateOpButtons(); // :218
}

void FRlmX_PlayersTab_Entry::Op(bool bOp) // :221-243: op (:221-231) and deop (:233-243) differ only in the call and the button that gets the focus
{
	if (!Tab->Server->Players.IsValidIndex(Index)) return;
	const FGuid Profile = Tab->Server->Players[Index].Id; // :222,:236 selectedInvite = players.get(index).uuid, read at the click
	const int64 Realm = Tab->Server->Id; // :224,:238 serverData.id, read when posted, as MCRealmsScrSubscriptionTab.cpp:87
	MCRealms_Call<TSet<FString>>( // thenAcceptAsync(.., minecraft): also when another screen is open by then
		[Realm, Profile, bOp](FMCRealmsClient& C, FMCRealmsFail& F) { return C.Op(Realm, Profile, bOp, F); }, // :224 client.op / :238 client.deop on a worker thread; MCRealmsClient.h:140 merges both into Op
		[this, bOp, Me = StaticCastSharedRef<FRlmEntry>(AsShared()), Keep = Tab->AsShared()](TSet<FString>& Ops, FMCRealmsFail& F) // :226-230,:240-242; bOp picks the error text and the focused button below thenAcceptAsync on the game thread, answered only while the configure screen is open; Me keeps the entry alive like the Java lambda holds this
		{
			if (F) { if (bOp) { UE_LOG(LogMCUnreal, Error, TEXT("Couldn't op the user")); } else { UE_LOG(LogMCUnreal, Error, TEXT("Couldn't deop the user")); } return; } // :225,:239 LOGGER.error; a failed future skips thenAccept, so a failed call skips the work below
			UpdateOps(Ops); // :231,:241 updateOps(ops)
			UpdateOpButtons(); // :232,:242
			SetFocusedKid(bOp ? RemoveOpButton : MakeOpButton); // :233 setFocused(removeOpButton) after op, :242 setFocused(makeOpButton) after deop
		});
}

void FRlmX_PlayersTab_Entry::Uninvite() // :245-265
{
	if (Index >= 0 && Index < Tab->Server->Players.Num()) // :246 the Java bounds check
	{
		const FGuid Profile = Tab->Server->Players[Index].Id; // :247 playerInfo.uuid, read when the confirm screen is made
		const FString Name = Tab->Server->Players[Index].Name; // :261 playerInfo.name in the message
		Rlm_SetScreen(RlmScr_Confirm(
			[this, Me = StaticCastSharedRef<FRlmEntry>(AsShared()), Keep = Tab->AsShared(), Profile](bool b) // :248-259 the result lambda; Rlm_SetScreen drops the old screen (MCRealmsUi.cpp:17), so Me and Keep hold the entry and the tab, with it the configure screen, alive until the callback runs, like the Java lambda holds this
			{
				if (b)
				{
					const int64 Realm = Tab->Server->Id; // :252 serverData.id
					MCRealms_CallVoid([Realm, Profile](FMCRealmsClient& C, FMCRealmsFail& F) { C.Uninvite(Realm, Profile, F); }, // :251-252 runAsync(client -> client.uninvite(serverData.id, playerInfo.uuid)), fire and forget
						[](FMCRealmsFail& F) { if (F) UE_LOG(LogMCUnreal, Error, TEXT("Couldn't uninvite user")); }); // :253 LOGGER.error("Couldn't uninvite user", e)
					if (Tab->Server->Players.IsValidIndex(Index)) Tab->Server->Players.RemoveAt(Index);
					Tab->UpdateData(Tab->Server); // :255 updateData(serverData)
				}
				Rlm_SetScreen(Tab->Configure); // :258 minecraft.gui.setScreen(configurationScreen), whatever the result
			},
			Rlm_T(TEXT("mco.question")), Rlm_T(TEXT("mco.configure.world.uninvite.player"), { Name }))); // :260-261 QUESTION_TITLE (:35) = translatable("mco.question")
	}
}

void FRlmX_PlayersTab_Entry::UpdateOps(const TSet<FString>& Ops) // :267-271
{
	for (FMCRealmsPlayer& P : Tab->Server->Players) { P.bOperator = false; for (const FString& S : Ops) if (S.Equals(P.Name, ESearchCase::CaseSensitive)) { P.bOperator = true; break; } } // :269 ops.ops().contains(playerInfo.name); List.contains is case-sensitive, TSet has no predicate lookup and TSet::Contains is case-insensitive, so the set is scanned by hand
}

void FRlmX_PlayersTab_Entry::UpdateOpButtons() // :273-276
{
	const bool bOp = Tab->Server->Players.IsValidIndex(Index) && Tab->Server->Players[Index].bOperator; // :274
	MakeOpButton->bVisible = !bOp; RemoveOpButton->bVisible = bOp; // :274-275 makeOpButton.setVisible(!operator), removeOpButton.setVisible(!makeOpButton.isVisible())
}

void FRlmX_PlayersTab_Entry::Draw(FRlmG& G, bool) // extractContent (:293-316)
{
	if (!Tab->Server->Players.IsValidIndex(Index)) return; // :295
	const FMCRealmsPlayer& P = Tab->Server->Players[Index];
	const int32 Col = !P.bAccepted ? -6250336 : P.bOnline ? -16711936 : -1; // :294-301 the invitation colour; the opaque ARGB ints are negative, never tested with >= 0
	const int32 SkinY = CYMid() - 16; // :303 getContentYMiddle() - 16, SKIN_FACE_SIZE 32 (:166)
	Rlm_PlayerFace(G, CX(), SkinY, 32, P.Id); // :304 RealmsUtil.extractPlayerFace(graphics, getContentX(), skinYPos, 32, uuid)
	const int32 TextY = CYMid() - 9 / 2; // :305 getContentYMiddle() - 9 / 2
	G.L.String(Rlm_Lit(P.Name), CX() + 8 + 32, TextY, Col); // :306 graphics.text(font, name, getContentX() + 8 + 32, textYPos, inviteColor)
	const int32 IconY = CYMid() - 10; // :307
	const int32 RemoveX = CRight() - RemoveButton->GetW(); // :308 getContentRight() - removeButton.getWidth()
	RemoveButton->SetPos(RemoveX, IconY); RemoveButton->Render(G); // :309-310 setPosition + extractRenderState
	const int32 OpX = RemoveX - ActiveOp()->GetW() - 8; // :311 removeButtonXPos - activeOpButton().getWidth() - 8
	MakeOpButton->SetPos(OpX, IconY); MakeOpButton->Render(G); // :312-313
	RemoveOpButton->SetPos(OpX, IconY); RemoveOpButton->Render(G); // :314-315 Render returns early while !bVisible (MCRealmsUi.cpp:97), :274-275 keep the two exclusive
}

FRlmConfigTabRef RlmTab_Players(FRlmConfigureRef Configure, FMCRealmsServerRef S) { return MakeShared<FRlmX_PlayersTab_Tab>(MoveTemp(Configure), MoveTemp(S)); }