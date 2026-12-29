// MCRealmsScrCodes.cpp: ports of com/mojang/realmsclient/gui/screens/configuration: RealmsInviteCodesScreen.java (RCS),
// RealmsEditInviteCodeScreen.java (REC) and InviteCodeExpiration.java (ICE). AbstractRealmsCodeScreen.java (ACS) is ported
// again below because the port in MCRealmsScrCreate.cpp is file-local (FRlmX_Create_CodeScreen) and cannot be reused here.
#include "Gui/MCRealmsScreens.h"
#include "MCUnreal.h" // LogMCUnreal, for the LOGGER.error of RCS:163 and REC:163

// ---- InviteCodeExpiration (ICE): the seven values in enum order; index 6 = NEVER, duration -1 = null ----
struct FRlmX_Codes_Expiration { static constexpr int32 Count = 7, Never = 6; }; // ICE:8-15
static const TCHAR* RlmX_Codes_ExpKey(int32 I) // ICE:9-15 the getLabel components
{
	switch (I)
	{
	case 0: return TEXT("mco.configure.world.invite_codes.expiration.30_minutes"); // ICE:9
	case 1: return TEXT("mco.configure.world.invite_codes.expiration.1_hour"); // ICE:10
	case 2: return TEXT("mco.configure.world.invite_codes.expiration.6_hours"); // ICE:11
	case 3: return TEXT("mco.configure.world.invite_codes.expiration.12_hours"); // ICE:12
	case 4: return TEXT("mco.configure.world.invite_codes.expiration.1_day"); // ICE:13
	case 5: return TEXT("mco.configure.world.invite_codes.expiration.7_days"); // ICE:14
	default: return TEXT("mco.configure.world.invite_codes.expiration.never"); // ICE:15
	}
}
static int64 RlmX_Codes_ExpMs(int32 I) // ICE:9-15 the durations in ms; -1 = NEVER's null
{
	switch (I)
	{
	case 0: return 1800000; // ICE:9 Duration.ofMinutes(30)
	case 1: return 3600000; // ICE:10 Duration.ofHours(1)
	case 2: return 21600000; // ICE:11 Duration.ofHours(6)
	case 3: return 43200000; // ICE:12 Duration.ofHours(12)
	case 4: return 86400000; // ICE:13 Duration.ofDays(1)
	case 5: return 604800000; // ICE:14 Duration.ofDays(7)
	default: return -1; // ICE:15 null
	}
}
static FMCRichText RlmX_Codes_ExpLabel(int32 I) { return Rlm_T(RlmX_Codes_ExpKey(I)); } // ICE:25-27 getLabel
// ICE:29-38 resolveExpirationDate: !changed -> current; duration != null ? now.plus(duration) : null (-1 = null)
static int64 RlmX_Codes_ResolveExpirationDate(int64 CurrentMs, int32 Selected, bool bChanged, int64 NowMs)
{
	if (!bChanged) return CurrentMs;                                       // ICE:32-34
	const int64 Dur = RlmX_Codes_ExpMs(Selected);                          // ICE:36
	return Dur >= 0 ? NowMs + Dur : -1;                                    // ICE:37
}
// ICE:40-56 closestTo: the value whose duration is closest to the remaining time
static int32 RlmX_Codes_ClosestTo(int64 ExpirationMs)
{
	const int64 Remaining = ExpirationMs - Rlm_UtcMs();                    // ICE:41 Duration.between(now, expirationDate).toMillis()
	int32 Closest = FRlmX_Codes_Expiration::Never; int64 BestDiff = MAX_int64; // ICE:42-43 closest = NEVER, bestDiff = Long.MAX_VALUE
	for (int32 I = 0; I < FRlmX_Codes_Expiration::Count; ++I)              // ICE:45 for candidate : values()
	{
		const int64 Dur = RlmX_Codes_ExpMs(I);                             // ICE:46 candidate.duration != null
		if (Dur < 0) continue;                                             // ICE:46
		const int64 Diff = FMath::Abs(Dur - Remaining);                    // ICE:47 Math.abs(candidate.duration.toMillis() - remainingMillis)
		if (Diff < BestDiff) { BestDiff = Diff; Closest = I; }             // ICE:48-51
	}
	return Closest;                                                        // ICE:55
}

// ---- the screen texts ----
static FMCRichText RlmX_Codes_Title() { return Rlm_T(TEXT("mco.configure.world.buttons.invite_codes")); } // RCS:29 TITLE
static FMCRichText RlmX_Codes_Loading() { return Rlm_T(TEXT("mco.configure.world.invite_codes.loading")); } // RCS:30 LOADING_TEXT
static FMCRichText RlmX_Codes_Copy() { return Rlm_T(TEXT("mco.configure.world.invite_codes.copy")); } // RCS:31 COPY_LABEL, also REC:33
static FMCRichText RlmX_Codes_Delete() { return Rlm_T(TEXT("mco.configure.world.invite_codes.delete")); } // RCS:32 DELETE_LABEL, also REC:34
static FMCRichText RlmX_Codes_Edit() { return Rlm_T(TEXT("mco.configure.world.invite_codes.edit")); } // RCS:33 EDIT_LABEL
static FMCRichText RlmX_Codes_Create() { return Rlm_T(TEXT("mco.configure.world.invite_codes.create")); } // RCS:34 CREATE_LABEL
static FMCRichText RlmX_Codes_EditTitle() { return Rlm_T(TEXT("mco.configure.world.invite_codes.edit.title")); } // REC:30 TITLE
static FMCRichText RlmX_Codes_ActiveLabel() { return Rlm_T(TEXT("mco.configure.world.invite_codes.edit.active")); } // REC:31 ACTIVE_LABEL
static FMCRichText RlmX_Codes_ExpirationLabel() { return Rlm_T(TEXT("mco.configure.world.invite_codes.edit.expiration_date")); } // REC:32 EXPIRATION_DATE_LABEL
// REC:35-38 NEVER_EXPIRES_LABEL = translatable("...edit.expires", {NEVER.getLabel()}).withColor(-6250336)
static FMCRichText RlmX_Codes_NeverExpires() { return Rlm_Color(Rlm_T(TEXT("mco.configure.world.invite_codes.edit.expires"), { MCTextString(RlmX_Codes_ExpLabel(FRlmX_Codes_Expiration::Never)) }), -6250336); }

struct FRlmX_Codes_List; struct FRlmX_Codes_Screen; struct FRlmX_Codes_EditScreen; struct FRlmX_Codes_EditSlider;

// ---- AbstractRealmsCodeScreen (ACS), as ported in MCRealmsScrCreate.cpp:94-114 ----
struct FRlmX_Codes_CodeScreen : FRlmScreen
{
	FRlmFrameLayout Layout; // ACS:13 protected final layout
	FRlmX_Codes_CodeScreen(const FMCRichText& InTitle) : FRlmScreen(InTitle), Layout(this) {} // ACS:15-17
	virtual void Reposition() override { Layout.Arrange(); } // ACS:20-22 repositionElements
	virtual bool ShouldRenderListBackgroundAndSeparators() { return true; } // ACS:41-43
	virtual void Background(FRlmG& G) override // ACS:25-30 extractMenuBackground
	{
		FRlmScreen::Background(G); // ACS:26 super.extractMenuBackground(0, 0, width, height)
		if (ShouldRenderListBackgroundAndSeparators()) G.L.Texture(TEXT("textures/gui/menu_list_background.png"), 0, Layout.HeaderH, 0, 0, W, Layout.ContentH(), 32, 32); // ACS:12,28
	}
	virtual void Render(FRlmG& G) override // ACS:33-39 extractRenderState
	{
		FRlmScreen::Render(G); // ACS:34 super.extractRenderState
		if (ShouldRenderListBackgroundAndSeparators())
		{
			G.L.Texture(TEXT("textures/gui/header_separator.png"), 0, Layout.HeaderH - 2, 0, 0, W, 2, 32, 2); // ACS:36 Screen.HEADER_SEPARATOR
			G.L.Texture(TEXT("textures/gui/footer_separator.png"), 0, H - Layout.FooterH, 0, 0, W, 2, 32, 2); // ACS:37 Screen.FOOTER_SEPARATOR
		}
	}
};

// ---- RCS:295-322 InviteCodeSelectionList.Entry ----
struct FRlmX_Codes_Entry : FRlmEntry
{
	FMCRealmsInviteCode Code; // RCS:296 inviteCode
	FRlmX_Codes_Entry(const FMCRealmsInviteCode& InCode) : Code(InCode) {} // RCS:298-300
	virtual bool MouseClicked(const FRlmMouse& M, bool bDouble) override // RCS:302-310 mouseClicked
	{
		if (M.Button == 0) { List->SetSelected(StaticCastSharedRef<FRlmEntry>(AsShared())); return true; } // RCS:304-306 RCS:304-306
		return false; // RCS:308
	}
	virtual void Draw(FRlmG& G, bool bHovered) override // RCS:312-316 extractContent
	{
		const int32 TextY = CYMid() - 4; // RCS:314 getContentYMiddle() - 9 / 2; Java int division 9/2 = 4
		G.L.String(Rlm_Lit(Code.Code), CX() + 8, TextY, -1); // RCS:315 text(font, code, getContentX() + 8, textY, -1)
	}
	virtual FString Narration() override { return MCRealms_Text(TEXT("narrator.select"), { Code.Code }); } // RCS:318-321 getNarration
};

// ---- RCS:268-294 InviteCodeSelectionList ----
struct FRlmX_Codes_List : FRlmList
{
	FRlmX_Codes_Screen* Screen; // RCS:268 RealmsInviteCodesScreen.this
	FRlmX_Codes_List(FRlmX_Codes_Screen* InScreen, const TArray<FMCRealmsInviteCode>& CodesList, int32 InW, int32 InH, int32 InY)
		: FRlmList(true, InW, InH, InY, 28), Screen(InScreen) // RCS:269-276 super(minecraft, width, contentHeight, headerHeight, 28)
	{
		for (const FMCRealmsInviteCode& C : CodesList) AddEntry(MakeShared<FRlmX_Codes_Entry>(C)); // RCS:277 forEach
	}
	const FMCRealmsInviteCode* GetSelectedCode() const // RCS:280-283 getSelectedCode
	{
		if (!Selected.IsValid()) return nullptr; // RCS:282 selected == null ? null
		return &static_cast<FRlmX_Codes_Entry*>(Selected.Get())->Code; // RCS:282 selected.inviteCode
	}
	virtual void SetSelected(FRlmEntryPtr E) override; // RCS:285-288, defined after FRlmX_Codes_Screen
	virtual int32 RowW() const override { return 308; } // RCS:290-293 getRowWidth
};

// ---- RCS:27 RealmsInviteCodesScreen ----
struct FRlmX_Codes_Screen : FRlmX_Codes_CodeScreen
{
	FRlmScreenPtr Configure; int64 RealmId; // RCS:42-43 configureScreen, realmId
	TSharedPtr<FRlmButton> CopyB, EditB, DeleteB, CreateB, BackB; // RCS:44-48 @Nullable buttons
	TSharedPtr<FRlmX_Codes_List> List; // RCS:49 @Nullable inviteCodeList
	TArray<FMCRealmsInviteCode> Codes; bool bFetched = false; // RCS:50-51 inviteCodes, fetchedInviteCodes
	FRlmX_Codes_Screen(FRlmConfigureRef InConfigure, FMCRealmsServerRef InServer)
		: FRlmX_Codes_CodeScreen(RlmX_Codes_Title()), Configure(InConfigure), RealmId(InServer->Id) {} // RCS:29,53-57 super(TITLE); realmId = serverData.id
	virtual void Init() override; // RCS:60-101
	virtual void Reposition() override { FRlmX_Codes_CodeScreen::Reposition(); if (List.IsValid()) List->UpdateSize(W, Layout); } // RCS:174-180 super + updateSize(width, layout)
	virtual bool ShouldRenderListBackgroundAndSeparators() override { return !List.IsValid(); } // RCS:182-185 inviteCodeList == null
	virtual FString Narration() override { return bFetched ? FRlmX_Codes_CodeScreen::Narration() : MCTextString(Title) + TEXT(". ") + MCTextString(RlmX_Codes_Loading()); } // RCS:187-192 joinForNarration joins with ". " (CommonComponents.java:30,66-76)
	virtual void OnClose() override { if (!BackB.IsValid() || BackB->bActive) Rlm_SetScreen(Configure); } // RCS:194-199
	void UpdateButtonStates(); // RCS:117-134
	void SetControlsActive(bool b); // RCS:136-160
	void HandleFailure(const FMCRealmsFail& F, const FRlmScreenPtr& ErrReturn, const TCHAR* Msg); // RCS:162-172
	void FetchInviteCodes(); // RCS:103-115
	void RefreshInviteCodes(); // RCS:260-266
	void OnCopy(); // RCS:201-208
	void OnDelete(); // RCS:210-229
	void OnCreate(); // RCS:231-249
	void OnEdit(); // RCS:251-258
};

// ---- REC:28 RealmsEditInviteCodeScreen ----
struct FRlmX_Codes_EditScreen : FRlmX_Codes_CodeScreen
{
	FRlmScreenPtr Parent; int64 RealmId; FMCRealmsInviteCode Code; // REC:45-47 parentScreen, realmId, inviteCode
	bool bActive; int32 Expiration; bool bExpirationChanged = false; // REC:48-50
	TSharedPtr<FRlmCycle> ActiveB; TSharedPtr<FRlmX_Codes_EditSlider> Slider; // REC:51-52 @Nullable
	TSharedPtr<FRlmButton> DeleteB, SaveB, BackB; // REC:53-55 @Nullable
	FRlmX_Codes_EditScreen(FRlmScreenPtr InParent, int64 InRealm, const FMCRealmsInviteCode& InCode)
		: FRlmX_Codes_CodeScreen(RlmX_Codes_EditTitle()), Parent(MoveTemp(InParent)), RealmId(InRealm), Code(InCode),
		  bActive(InCode.bEnabled), Expiration(InCode.ExpirationMs >= 0 ? RlmX_Codes_ClosestTo(InCode.ExpirationMs) : FRlmX_Codes_Expiration::Never) {} // REC:30,57-64; ExpirationMs -1 = expirationDate() == null
	virtual void Init() override; // REC:67-91
	virtual void OnClose() override { if (!BackB.IsValid() || BackB->bActive) Rlm_SetScreen(Parent); } // REC:170-175
	FRlmX_Codes_Screen* CodesScreen() { return static_cast<FRlmX_Codes_Screen*>(Parent.Get()); } // REC:45 parentScreen is a RealmsInviteCodesScreen
	FMCRichText ExpiresLabel() const { return Code.ExpirationMs >= 0 ? Rlm_Color(Rlm_T(TEXT("mco.configure.world.invite_codes.edit.expires"), { Rlm_LocalDate(Code.ExpirationMs, true) }), -6250336) : RlmX_Codes_NeverExpires(); } // REC:122-130; DATE_FORMAT = ofLocalizedDateTime(SHORT) (REC:39, Util.java:516-517) -> date and time
	void ApplyExpiration(double V); // REC:190-199 applyValue
	void SetActiveControl(bool bValue); // REC:93-98 setActive
	void SetControlsActive(bool b); // REC:100-120
	void HandleFailure(const FMCRealmsFail& F, const TCHAR* Msg); // REC:162-168
	void OnCopy(); // REC:132-134
	void OnDelete(); // REC:136-143
	void OnSave(); // REC:145-160
};

// ---- REC:177-216 ExpirationSlider ----
struct FRlmX_Codes_EditSlider : FRlmSlider
{
	FRlmX_Codes_EditScreen* Screen; // REC:177-216 the inner class; RealmsEditInviteCodeScreen.this at :181,187,196
	FRlmX_Codes_EditSlider(int32 InWidth, FRlmX_Codes_EditScreen* InScreen)
		: FRlmSlider(InWidth, 20, (double)InScreen->Expiration / (double)(FRlmX_Codes_Expiration::Count - 1), // REC:181 super(0, 0, width, 20, EMPTY, ordinal / (values.length - 1))
			[InScreen](double) { return Rlm_T(TEXT("options.generic_value"), { MCTextString(RlmX_Codes_ExpirationLabel()), MCTextString(RlmX_Codes_ExpLabel(InScreen->Expiration)) }); }, // REC:187 updateMessage: setMessage(optionNameValue(EXPIRATION_DATE_LABEL, expiration.getLabel()))
			[InScreen](double V) { InScreen->ApplyExpiration(V); }), // REC:190-199 applyValue
		  Screen(InScreen) {}
	virtual bool KeyPressed(const FRlmKey& K) override // REC:201-211 keyPressed
	{
		if (S.bCanChangeValue && (K.Vk == 1073741904 || K.Vk == 1073741903)) // REC:203 canChangeValue && (isLeft || isRight); VK_LEFT 1073741904, VK_RIGHT 1073741903
		{
			const int32 Dir = K.Vk == 1073741904 ? -1 : 1; // REC:204 direction = isLeft() ? -1 : 1
			const int32 Index = FMath::Clamp(Screen->Expiration + Dir, 0, FRlmX_Codes_Expiration::Count - 1); // REC:205 Math.clamp(ordinal + direction, 0, len - 1)
			SetValue((double)Index / (double)(FRlmX_Codes_Expiration::Count - 1)); // REC:206 setValue(sliderValue(index)); REC:213-215
			return true; // REC:207
		}
		return FRlmSlider::KeyPressed(K); // REC:209 super.keyPressed(event)
	}
};

// ---- RCS:60-101 init ----
void FRlmX_Codes_Screen::Init()
{
	Layout.Clear(); // RCS:61 layout.removeChildren()
	TSharedRef<FRlmLinear> Header = Rlm_Column(8); // RCS:62 addToHeader(LinearLayout.vertical().spacing(8))
	Header->Default.AlignX(0.5f); // RCS:63 defaultCellSetting().alignHorizontallyCenter()
	Layout.Header->Add(Header); // RCS:62
	const FMCRichText HeaderTitle = bFetched ? Rlm_T(TEXT("mco.configure.world.invite_codes.title"), { FString::FromInt(Codes.Num()), TEXT("5") }) : Title; // RCS:64-66 fetched ? translatable(title, {size, 5}) : getTitle()
	Header->Add(MakeShared<FRlmString>(HeaderTitle)); // RCS:67
	int32 HeaderH = 33; // RCS:68
	if (bFetched && Codes.Num() == 0) // RCS:69 fetchedInviteCodes && inviteCodes.isEmpty()
	{
		TSharedRef<FRlmText> Subtitle = Header->Add(MakeShared<FRlmText>(Rlm_Color(Rlm_T(TEXT("mco.configure.world.invite_codes.subtitle"), { TEXT("5") }), -6250336), 308, true)); // RCS:70-74 subtitle.withColor(-6250336).setCentered(true).setMaxWidth(308)
		HeaderH += Subtitle->GetH(); // RCS:75 headerHeight += subtitle.getHeight()
	}
	Layout.HeaderH = HeaderH; // RCS:78 setHeaderHeight
	TSharedRef<FRlmLinear> Footer = Rlm_Column(8); // RCS:79 addToFooter(LinearLayout.vertical().spacing(8))
	Layout.Footer->Add(Footer); // RCS:79
	TSharedRef<FRlmLinear> ActionRow = Rlm_Row(8); // RCS:80 footer.addChild(LinearLayout.horizontal().spacing(8))
	Footer->Add(ActionRow); // RCS:80
	CopyB = ActionRow->Add(MakeShared<FRlmButton>(RlmX_Codes_Copy(), [this] { OnCopy(); }, 97)); // RCS:81 copyButton width(97)
	DeleteB = ActionRow->Add(MakeShared<FRlmButton>(RlmX_Codes_Delete(), [this] { OnDelete(); }, 97)); // RCS:82 deleteButton width(97)
	EditB = ActionRow->Add(MakeShared<FRlmButton>(RlmX_Codes_Edit(), [this] { OnEdit(); }, 97)); // RCS:83 editButton width(97)
	TSharedRef<FRlmLinear> ManageRow = Rlm_Row(8); // RCS:84 footer.addChild(LinearLayout.horizontal().spacing(8))
	Footer->Add(ManageRow); // RCS:84
	CreateB = ManageRow->Add(MakeShared<FRlmButton>(RlmX_Codes_Create(), [this] { OnCreate(); }, 150)); // RCS:85 createButton width(150)
	BackB = ManageRow->Add(MakeShared<FRlmButton>(Rlm_T(TEXT("gui.back")), [this] { OnClose(); }, 150)); // RCS:86 backButton, CommonComponents.GUI_BACK
	Layout.FooterH = 64; // RCS:87 setFooterHeight(64)
	if (bFetched) List = Layout.Contents->Add(MakeShared<FRlmX_Codes_List>(this, Codes, W, Layout.ContentH(), Layout.HeaderH)); // RCS:88 RCS:88-89
	else { List = nullptr; Layout.Contents->Add(MakeShared<FRlmDots>(RlmX_Codes_Loading())); } // RCS:90 RCS:90-93
	UpdateButtonStates(); // RCS:95
	AddAll(Layout); // RCS:96 visitWidgets(addRenderableWidget)
	Reposition(); // RCS:97 repositionElements
	if (!bFetched) FetchInviteCodes(); // RCS:98-100
}

void FRlmX_Codes_List::SetSelected(FRlmEntryPtr E)
{
	FRlmList::SetSelected(E); // RCS:286 super.setSelected(entry)
	Screen->UpdateButtonStates(); // RCS:287 updateButtonStates
}

void FRlmX_Codes_Screen::FetchInviteCodes()
{
	SetControlsActive(false); // RCS:104 setControlsActive(false)
	const FRlmScreenPtr ErrReturn = bFetched ? Self() : Configure; // RCS:105 errorReturnScreen = fetched ? this : configureScreen
	Ask<TArray<FMCRealmsInviteCode>>(
		[Realm = RealmId](FMCRealmsClient& C, FMCRealmsFail& F) { return C.InviteCodes(Realm, F); }, // RCS:106-107 client.inviteCodes(realmId)
		[this, ErrReturn](TArray<FMCRealmsInviteCode>& V, FMCRealmsFail& F)
		{
			if (F) { HandleFailure(F, ErrReturn, TEXT("Couldn't get invite codes")); return; } // RCS:107 handleFailure(exception, "Couldn't get invite codes", errorReturnScreen)
			Codes = MoveTemp(V); // RCS:110 inviteCodes = result.inviteCodes()
			bFetched = true; // RCS:111 fetchedInviteCodes = true
			Rebuild(); // RCS:112 rebuildWidgets
			MCNarrate_Input(EMCNarrationTrigger::System); // RCS:113 scheduleNarration
		});
}

void FRlmX_Codes_Screen::UpdateButtonStates()
{
	const bool bHasSelection = List.IsValid() && List->GetSelectedCode() != nullptr; // RCS:118 inviteCodeList != null && getSelectedCode() != null
	if (CopyB.IsValid()) CopyB->bActive = bHasSelection; // RCS:119-121
	if (EditB.IsValid()) EditB->bActive = bHasSelection; // RCS:123-125
	if (DeleteB.IsValid()) DeleteB->bActive = bHasSelection; // RCS:127-129
	if (CreateB.IsValid()) CreateB->bActive = bFetched && Codes.Num() < 5; // RCS:131-132 fetched && size < MAX_INVITE_CODES (RCS:35)
}

void FRlmX_Codes_Screen::SetControlsActive(bool b)
{
	if (List.IsValid()) List->bActive = b; // RCS:137-138 inviteCodeList.active
	if (b) { UpdateButtonStates(); return; } // RCS:141-142
	if (CopyB.IsValid()) CopyB->bActive = false; // RCS:144-145
	if (EditB.IsValid()) EditB->bActive = false; // RCS:148-149
	if (DeleteB.IsValid()) DeleteB->bActive = false; // RCS:152-153
	if (CreateB.IsValid()) CreateB->bActive = false; // RCS:156-157
}

void FRlmX_Codes_Screen::HandleFailure(const FMCRealmsFail& F, const FRlmScreenPtr& ErrReturn, const TCHAR* Msg)
{
	UE_LOG(LogMCUnreal, Error, TEXT("%s"), Msg); // RCS:163 LOGGER.error(message, exception); the screenExecutor guard is Ask's Rlm_IsCurrent
	SetControlsActive(true); // RCS:165
	if (BackB.IsValid()) BackB->bActive = true; // RCS:166-167 backButton.active = true
	Rlm_SetScreen(RlmScr_Error(F, ErrReturn)); // RCS:170
}

void FRlmX_Codes_Screen::RefreshInviteCodes()
{
	if (List.IsValid()) List->SetSelected(nullptr); // RCS:261-262 inviteCodeList.setSelected(null) -> updateButtonStates
	FetchInviteCodes(); // RCS:265
}

void FRlmX_Codes_Screen::OnCopy()
{
	if (!List.IsValid()) return; // RCS:202 inviteCodeList != null
	const FMCRealmsInviteCode* Selected = List->GetSelectedCode(); // RCS:203 getSelectedCode()
	if (Selected) Rlm_Copy(Selected->Code); // RCS:204-205 setClipboard(selected.code())
}

void FRlmX_Codes_Screen::OnDelete()
{
	if (!List.IsValid()) return; // RCS:211
	const FMCRealmsInviteCode* Selected = List->GetSelectedCode(); // RCS:212
	if (!Selected) return; // RCS:213
	const FString CodeText = Selected->Code; // selected.code() at RCS:219
	SetControlsActive(false); // RCS:214
	if (BackB.IsValid()) BackB->bActive = false; // RCS:215-217
	AskVoid([CodeText](FMCRealmsClient& C, FMCRealmsFail& F) { C.DeleteInviteCode(CodeText, F); }, // RCS:219 client.deleteInviteCode(selected.code())
		[this](FMCRealmsFail& F)
		{
			if (F) { HandleFailure(F, Self(), TEXT("Couldn't delete invite code")); return; } // RCS:219 handleFailure(exception, "Couldn't delete invite code", this)
			if (BackB.IsValid()) BackB->bActive = true; // RCS:221-223 thenRun: backButton.active = true
			RefreshInviteCodes(); // RCS:225 refreshInviteCodes
		});
}

void FRlmX_Codes_Screen::OnCreate()
{
	if (!bFetched || Codes.Num() >= 5) return; // RCS:232 fetchedInviteCodes && size < MAX_INVITE_CODES (RCS:35)
	SetControlsActive(false); // RCS:233
	if (BackB.IsValid()) BackB->bActive = false; // RCS:234-236
	AskVoid([Realm = RealmId](FMCRealmsClient& C, FMCRealmsFail& F) { C.CreateInviteCode(Realm, true, -1, F); }, // RCS:238 RCS:238-239
		[this](FMCRealmsFail& F)
		{
			if (F) { HandleFailure(F, Self(), TEXT("Couldn't create invite code")); return; } // RCS:239 handleFailure(exception, "Couldn't create invite code", this)
			if (BackB.IsValid()) BackB->bActive = true; // RCS:242-244 thenRun: backButton.active = true
			RefreshInviteCodes(); // RCS:246 refreshInviteCodes
		});
}

void FRlmX_Codes_Screen::OnEdit()
{
	if (!List.IsValid()) return; // RCS:252
	const FMCRealmsInviteCode* Selected = List->GetSelectedCode(); // RCS:253
	if (Selected) Rlm_SetScreen(RlmScr_EditInviteCode(Self(), RealmId, *Selected)); // RCS:255
}

// ---- REC:67-91 init ----
void FRlmX_Codes_EditScreen::Init()
{
	Layout.TitleHeader(RlmX_Codes_EditTitle()); // REC:68 addTitleHeader(TITLE, font)
	TSharedRef<FRlmLinear> Content = Rlm_Column(8); // REC:69 addToContents(LinearLayout.vertical().spacing(8))
	Content->Default.AlignX(0.0f); // REC:70 defaultCellSetting().alignHorizontallyLeft()
	Layout.Contents->Add(Content); // REC:69
	TSharedRef<FRlmGrid> Top = MakeShared<FRlmGrid>(); // REC:71 REC:71
	Top->RowGap = 8; Top->ColGap = 8; // REC:71 .spacing(8)
	Content->Add(Top); // REC:71
	TSharedRef<FRlmLinear> CodeColumn = Rlm_Column(4); // REC:72 topRow.addChild(LinearLayout.vertical().spacing(4), 0, 0, cell)
	Top->Add(CodeColumn, 0, 0, FRlmCell().Middle()); // REC:72 at (0, 0), alignVerticallyMiddle
	CodeColumn->Default.AlignX(0.0f); // REC:73 defaultCellSetting().alignHorizontallyLeft()
	{
		TSharedRef<FRlmString> CodeText = MakeShared<FRlmString>(Rlm_Lit(Code.Code)); // REC:74
		CodeText->MaxW = 200; // REC:74 setMaxWidth(200)
		CodeColumn->Add(CodeText); // REC:74
		TSharedRef<FRlmString> ExpiresText = MakeShared<FRlmString>(ExpiresLabel()); // REC:75
		ExpiresText->MaxW = 200; // REC:75 setMaxWidth(200)
		CodeColumn->Add(ExpiresText); // REC:75
	}
	Top->Add(MakeShared<FRlmSpacer>(200, 0), 1, 0); // REC:76 topRow.addChild(SpacerElement.width(200), 1, 0); SpacerElement.java:23-25
	ActiveB = Rlm_OnOff(RlmX_Codes_ActiveLabel(), bActive, [this](bool bNew) { SetActiveControl(bNew); }, 100); // REC:77 CycleButton.onOffBuilder(active).create(0, 0, 100, 20, ACTIVE_LABEL, ...setActive)
	Top->Add(ActiveB.ToSharedRef(), 0, 1, FRlmCell().Middle()); // REC:78 topRow.addChild(activeButton, 0, 1, cell.alignVerticallyMiddle())
	Slider = MakeShared<FRlmX_Codes_EditSlider>(308, this); // REC:79 REC:79
	Content->Add(Slider.ToSharedRef()); // REC:79
	TSharedRef<FRlmGrid> Footer = MakeShared<FRlmGrid>(); // REC:80 REC:80
	Footer->RowGap = 8; Footer->ColGap = 8; // REC:80 .spacing(8)
	Footer->Default.AlignX(0.5f); // REC:81 defaultCellSetting().alignHorizontallyCenter()
	Layout.Footer->Add(Footer); // REC:80
	FRlmRows Rows(Footer, 2); // REC:82 footer.createRowHelper(2)
	Rows.Add(MakeShared<FRlmButton>(RlmX_Codes_Copy(), [this] { OnCopy(); }, 150)); // REC:83 copyButton width(150)
	DeleteB = Rows.Add(MakeShared<FRlmButton>(RlmX_Codes_Delete(), [this] { OnDelete(); }, 150)); // REC:84 deleteButton width(150)
	SaveB = Rows.Add(MakeShared<FRlmButton>(Rlm_T(TEXT("gui.done")), [this] { OnSave(); }, 150)); // REC:85 saveButton, CommonComponents.GUI_DONE
	BackB = Rows.Add(MakeShared<FRlmButton>(Rlm_T(TEXT("gui.back")), [this] { OnClose(); }, 150)); // REC:86 backButton, CommonComponents.GUI_BACK
	Layout.FooterH = 64; // REC:87 setFooterHeight(64)
	SetControlsActive(true); // REC:88
	AddAll(Layout); // REC:89 visitWidgets(addRenderableWidget)
	Reposition(); // REC:90 repositionElements
}

void FRlmX_Codes_EditScreen::ApplyExpiration(double V)
{
	const int32 Last = FRlmX_Codes_Expiration::Count - 1; // REC:192 values.length - 1
	const int32 Index = FMath::Clamp(FMath::RoundToInt((float)(V * (double)Last)), 0, Last); // REC:192 Math.clamp((int)Math.round(value * (len - 1)), 0, len - 1)
	Slider->S.Value = (double)Index / (double)Last; // REC:194 , REC:213-215
	if (Index != Expiration) { Expiration = Index; bExpirationChanged = true; } // REC:195-197 selectedExpiration != expiration
}

void FRlmX_Codes_EditScreen::SetActiveControl(bool bValue)
{
	bActive = bValue; // REC:94
	if (Slider.IsValid()) Slider->bActive = bValue; // REC:95-96 expirationSlider.active = value
}

void FRlmX_Codes_EditScreen::SetControlsActive(bool b)
{
	if (ActiveB.IsValid()) ActiveB->bActive = b; // REC:101-102
	if (Slider.IsValid()) Slider->bActive = b && bActive; // REC:105-106 expirationSlider.active = controlsActive && this.active
	if (DeleteB.IsValid()) DeleteB->bActive = b; // REC:109-110
	if (SaveB.IsValid()) SaveB->bActive = b; // REC:113-114
	if (BackB.IsValid()) BackB->bActive = b; // REC:117-118
}

void FRlmX_Codes_EditScreen::HandleFailure(const FMCRealmsFail& F, const TCHAR* Msg)
{
	UE_LOG(LogMCUnreal, Error, TEXT("%s"), Msg); // REC:163 LOGGER.error(message, exception); the screenExecutor guard is Ask's Rlm_IsCurrent
	SetControlsActive(true); // REC:165
	Rlm_SetScreen(RlmScr_Error(F, Self())); // REC:166
}

void FRlmX_Codes_EditScreen::OnCopy() { Rlm_Copy(Code.Code); } // REC:132-133 setClipboard(inviteCode.code())

void FRlmX_Codes_EditScreen::OnDelete()
{
	SetControlsActive(false); // REC:137
	const FString CodeText = Code.Code; // REC:138
	AskVoid([CodeText](FMCRealmsClient& C, FMCRealmsFail& F) { C.DeleteInviteCode(CodeText, F); }, // REC:138 client.deleteInviteCode(inviteCode.code())
		[this](FMCRealmsFail& F)
		{
			if (F) { HandleFailure(F, TEXT("Couldn't delete invite code")); return; } // REC:138 handleFailure(exception, "Couldn't delete invite code")
			Rlm_SetScreen(Parent); // REC:140 setScreen(parentScreen)
			CodesScreen()->RefreshInviteCodes(); // REC:141 parentScreen.refreshInviteCodes()
		});
}

void FRlmX_Codes_EditScreen::OnSave()
{
	if (bActive == Code.bEnabled && !bExpirationChanged) { Rlm_SetScreen(Parent); return; } // REC:146-147 nothing changed -> setScreen(parentScreen)
	SetControlsActive(false); // REC:149
	const int64 Now = Rlm_UtcMs(); // REC:150 Instant.now()
	const int64 ExpMs = RlmX_Codes_ResolveExpirationDate(Code.ExpirationMs, Expiration, bExpirationChanged, Now); // REC:150 resolveExpirationDate(expirationDate, expiration, expirationChanged, now)
	const bool bOn = bActive; // REC:152 this.active
	const FString CodeText = Code.Code; // REC:152
	AskVoid([Realm = RealmId, CodeText, bOn, ExpMs](FMCRealmsClient& C, FMCRealmsFail& F) { C.UpdateInviteCode(Realm, CodeText, bOn, ExpMs, F); }, // REC:151-152 client.updateInviteCode(realmId, code, active, expirationDate)
		[this](FMCRealmsFail& F)
		{
			if (F) { HandleFailure(F, TEXT("Couldn't update invite code")); return; } // REC:153 handleFailure(exception, "Couldn't update invite code")
			Rlm_SetScreen(Parent); // REC:156 setScreen(parentScreen)
			CodesScreen()->RefreshInviteCodes(); // REC:157 parentScreen.refreshInviteCodes()
		});
}

// ---- the two screens of MCRealmsScreens.h:110-111 ----
FRlmScreenPtr RlmScr_InviteCodes(FRlmConfigureRef Configure, FMCRealmsServerRef Server)
{
	return MakeShared<FRlmX_Codes_Screen>(MoveTemp(Configure), MoveTemp(Server)); // RCS:53 RCS:53-57
}

FRlmScreenPtr RlmScr_EditInviteCode(FRlmScreenPtr Codes, int64 Realm, const FMCRealmsInviteCode& Code)
{
	return MakeShared<FRlmX_Codes_EditScreen>(MoveTemp(Codes), Realm, Code); // REC:57 REC:57-64
}