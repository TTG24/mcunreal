// MCFriendsScreen.cpp, see MCFriendsScreen.h for the abbreviations.
#include "Gui/MCFriendsScreen.h"
#include "Gui/MCChat.h"          // GMCBootState
#include "Gui/MCGameScreens.h"   // in a world the overlay is a screen of FMCGameScreens
#include "Gui/MCGuiDraw.h"       // MCGui_Split, MCGui_Width
#include "Gui/MCHud.h"           // GMCHud.Toasts
#include "Gui/MCReportScreens.h" // GMCReportUi over the player options
#include "Gui/MCTabList.h"       // MCJava_CompareIgnoreCase
#include "Gui/MCTooltip.h"       // MCLang
#include "Gui/MCWidgets.h"
#include "Net/MCAccount.h"
#include "Net/MCConnection.h"
#include "Net/MCFriendsService.h"
#include "Player/MCOptions.h"
#include "Sound/MCSoundManager.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformApplicationMisc.h"
#include "Misc/Paths.h"

static constexpr int32 GMCFrGray = 0xAAAAAA; // ChatFormatting.GRAY

static FString MCFr_LocalName() // user.getName(): the account, else the name this session plays under
{
	if (MCAccount().IsValid()) return MCAccount().Name; if (GMCGameScreens.Conn) return GMCGameScreens.Conn->GetUsername();
	const IConsoleVariable* V = IConsoleManager::Get().FindConsoleVariable(TEXT("mc.username")); const FString N = V ? V->GetString().TrimStartAndEnd() : FString(); return N.IsEmpty() ? FString(TEXT("Player")) : N;
}
static FGuid MCFr_LocalId() { return MCAccount().IsValid() ? MCAccount().Id : GMCGameScreens.Conn ? GMCGameScreens.Conn->GetProfileId() : FGuid(); }                      // user.getProfileId()
static FString MCFr_Arg(const TCHAR* Key, const FString& A) { return MCLang(Key).Replace(TEXT("%s"), *A, ESearchCase::CaseSensitive); }
static TArray<FMCRichText> MCFr_Split(const FMCRichText& T) { TArray<FMCRichText> L; MCGui_Split(T, 208 - 8, L); return L; } // FocusableTextWidget: maxWidth 208, padding 4 on both sides
static int32 MCFr_TextH(const FMCRichText& T) { TArray<FMCRichText> L; MCGui_Split(T, 208, L); return L.Num() * 9 + 8; }      // its updateHeight splits at the widget's width
static FMCRichText MCFr_Gray(const TCHAR* Key) { FMCRichText R = MCPlainText(MCLang(Key)); for (FMCTextRun& N : R) { N.bHasColor = true; N.Color = GMCFrGray; } return R; }
static FMCRichText MCFr_EmptyState() { return MCFe_WithLink(TEXT("gui.friends.empty_state"), TEXT("gui.friends.empty_state.link"), GMCFrGray, GMCFrGray); } // FT:26-29
static EMCPresence MCFr_PresenceOf(const FGuid& Id) { for (const FMCPresenceDto& P : GMCSocial.Presence()) if (P.Id == Id) return P.Status; return EMCPresence::Offline; }
static FMCRichText MCFr_Status(EMCPresence P, EMCFriendVisibility V) // PSW.statusComponent (:52-68): the colour covers the decorated text
{
	FString S = MCLang(*(TEXT("gui.friends.presence.status.") + FString(MCPresence_Name(P)).ToLower())); if (V != EMCFriendVisibility::Normal) S = MCFr_Arg(V == EMCFriendVisibility::Muted ? TEXT("gui.player_options.status.muted") : TEXT("gui.player_options.status.blocked"), S);
	FMCRichText R = MCPlainText(S); for (FMCTextRun& N : R) { N.bHasColor = true; N.Color = (P == EMCPresence::Offline ? -6250336 : -16711936) & 0xFFFFFF; } return R;
}

// ---- opening ----
void FMCFriendsScreen::Open()
{
	GMCSocial.Start();
	if (GMCBootState == EMCBootState::Playing && GMCGameScreens.Kind != FMCGameScreens::EKind::Friends) GMCGameScreens.Open(FMCGameScreens::EKind::Friends); // in a world the game screens draw it, over the pause screen or nothing
	bOpen = true; Options.bOpen = Link.bOpen = Confirm.bOpen = false;
	if (GMCSocial.IsFriendListEnabled()) { Init(); return; } // confirmFriendsListEnabled: enabled -> onEnabled.run()
	Confirm.Open([this](bool bAccepted)
	{
		if (!bAccepted) { Confirm.bOpen = false; if (OnClose) OnClose(); else bOpen = false; return; } // setScreen(lastScreen)
		if (Confirm.bBusy) return; Confirm.bBusy = true;
		GMCSocial.UpdateSettings(true, true, [this](EMCFriendsResult R)
		{
			Confirm.bBusy = false; if (R != EMCFriendsResult::Success) return; // the toast has said why; the question stays
			GMCSocial.SetFriendListEnabled(true); GMCSocial.SetAllowFriendRequests(true); if (!bOpen || !Confirm.bOpen) return; Confirm.bOpen = false; Init();
		});
	});
}

void FMCFriendsScreen::Init()
{
	Page = PAGE_FRIENDS; SortBy = 0; bSearchBar = false; Filter[0].Reset(); Filter[1].Reset(); Scroll[0] = Scroll[1] = 0; FocusCode = -1; bKeyboard = false; Hits.Reset(); Requests = 0; Rows[0].Reset(); Rows[1].Reset();
	const TFunction<int32(const FString&)> Width = [](const FString& S) { return MCGui_Width(MCPlainText(S)); };
	AddBox = FMCEditBox(); AddBox.W = 160; AddBox.H = 20; AddBox.Hint = MCLang(TEXT("gui.friends.enter_nickname")); AddBox.Width = Width; // width - 48 (AFW:42)
	SearchBox = FMCEditBox(); SearchBox.W = 208; SearchBox.H = 20; SearchBox.Hint = MCLang(TEXT("gui.friends.pending.search")); SearchBox.Width = Width; // PT:62-64
	Add = EAdd::EmptyInput; Refresh();
}

void FMCFriendsScreen::Refresh()
{
	SeenVersion = GMCSocial.ListVersion; SeenAction = GMCSocial.ActionCount; const EMCFriendListState S = GMCSocial.State();
	const auto Say = [this](int32 T, const FMCRichText& R) { View[T] = EView::Text; Text[T] = R; Rows[T].Reset(); };
	if (S == EMCFriendListState::Loading) { View[0] = View[1] = EView::Loading; Rows[0].Reset(); Rows[1].Reset(); Add = EAdd::Sending; AddBox.bFocused = false; }
	else if (S != EMCFriendListState::Success)
	{
		const TCHAR* Key = S == EMCFriendListState::UpgradeNeeded ? TEXT("gui.friends.error.upgrade_needed") : S == EMCFriendListState::ConnectionIssue ? TEXT("gui.friends.error.connection_issue")
			: S == EMCFriendListState::TemporaryUnavailable ? TEXT("gui.friends.error.temporary_unavailable") : S == EMCFriendListState::UserMayLackActiveProfile ? TEXT("gui.friends.error.user_may_lack_active_profile")
			: S == EMCFriendListState::Unauthorized ? TEXT("gui.friends.error.unauthorized") : TEXT("gui.friends.error.generic");
		Say(0, MCFr_Gray(Key)); Say(1, MCFr_Gray(Key)); Add = EAdd::Disabled; AddBox.bFocused = false;
	}
	else // populateLists
	{
		const FMCFriendData& D = GMCSocial.Data(); Rows[0].Reset(); Rows[1].Reset();
		const auto Matches = [this](int32 T, const FString& N) { return N.ToLower().Contains(Filter[T], ESearchCase::CaseSensitive); };
		if (!D.Friends.Num()) View[0] = EView::Empty;
		else
		{
			for (const FMCFriendDto& F : D.Friends) if (Matches(0, F.Name)) { FRow R; R.Id = F.Id; R.Name = F.Name; Rows[0].Add(R); }
			const bool bPresence = SortBy == 0; Rows[0].StableSort([&](const FRow& A, const FRow& B) { if (bPresence) { const EMCPresence PA = MCFr_PresenceOf(A.Id), PB = MCFr_PresenceOf(B.Id); if (PA != PB) return PA < PB; } return MCJava_CompareIgnoreCase(A.Name, B.Name) < 0; }); // FLO:33-34
			if (!Rows[0].Num()) Say(0, MCFr_Gray(TEXT("gui.friends.search.no_results")));
			else
			{
				View[0] = EView::List; if (Filter[0].IsEmpty()) { FRow R; R.Kind = FRow::Footer; const FMCRichText T = MCFe_WithLink(TEXT("gui.friends.manage_account_footer"), TEXT("gui.friends.empty_state.link"), GMCFrGray, GMCFrGray); R.Lines = MCFr_Split(T); R.H = 6 + MCFr_TextH(T); Rows[0].Add(R); } // paddingTop 6 (AFT:104-106)
			}
		}
		Add = AddBox.Value.TrimStartAndEnd().IsEmpty() ? EAdd::EmptyInput : EAdd::Ready;
		Requests = D.Incoming.Num(); const auto HideSearch = [this] { if (bSearchBar) { bSearchBar = false; Filter[1].Reset(); SearchBox.Value.Reset(); SearchBox.Cursor = SearchBox.Highlight = SearchBox.DisplayPos = 0; SearchBox.bFocused = false; } };
		if (!GMCSocial.IsAllowFriendRequests()) { Say(1, MCFr_Gray(TEXT("gui.friends.pending.disabled"))); HideSearch(); }
		else if (!D.Incoming.Num() && !D.Outgoing.Num()) { Say(1, MCFr_Gray(TEXT("gui.friends.pending.empty"))); HideSearch(); }
		else
		{
			if (D.Incoming.Num() + D.Outgoing.Num() < 15) HideSearch(); else bSearchBar = true; // SEARCH_BAR_REQUEST_THRESHOLD (PT:88-93)
			const auto Group = [&](const TArray<FMCFriendDto>& L, FRow::EKind K, const TCHAR* Key)
			{
				TArray<FRow> G; for (const FMCFriendDto& F : L) if (Matches(1, F.Name)) { FRow R; R.Kind = K; R.Id = F.Id; R.Name = F.Name; G.Add(R); } if (!G.Num()) return;
				FRow H; H.Kind = FRow::Header; FMCRichText T = MCPlainText(MCLang(Key)); for (FMCTextRun& N : T) N.bBold = N.bUnderlined = true; H.Lines = MCFr_Split(T); H.H = MCFr_TextH(T); Rows[1].Add(H); Rows[1].Append(G);
			};
			Group(D.Incoming, FRow::Incoming, TEXT("gui.friends.pending.received")); Group(D.Outgoing, FRow::Outgoing, TEXT("gui.friends.pending.sent"));
			if (Rows[1].Num()) View[1] = EView::List; else Say(1, MCFr_Gray(TEXT("gui.friends.pending.search.no_results")));
		}
	}
	SetScroll(Scroll[Page]); // refreshScrollAmount
}

void FMCFriendsScreen::SetFilter(int32 Tab, const FString& Value) { const FString V = Value.TrimStartAndEnd(); if (!Filter[Tab].Equals(V, ESearchCase::IgnoreCase)) { Filter[Tab] = V.ToLower(); Refresh(); } }
void FMCFriendsScreen::AddChanged() { Add = AddBox.Value.TrimStartAndEnd().IsEmpty() ? EAdd::EmptyInput : EAdd::Ready; SetFilter(0, AddBox.Value); }

void FMCFriendsScreen::SendRequest()
{
	const FString Name = AddBox.Value.TrimStartAndEnd(); if (Name.IsEmpty()) { Add = EAdd::EmptyInput; return; }
	const FMCFriendData& D = GMCSocial.Data(); const auto Has = [&](const TArray<FMCFriendDto>& L) { return L.ContainsByPredicate([&](const FMCFriendDto& F) { return F.Name.Equals(Name, ESearchCase::IgnoreCase); }); };
	const FString Why = MCFr_LocalName().Equals(Name, ESearchCase::IgnoreCase) ? MCLang(TEXT("gui.friends.validation.cannot_add_self")) : Has(D.Friends) ? MCFr_Arg(TEXT("gui.friends.validation.already_friend"), Name) // getInvalidInputReason (AFW:88-101)
		: Has(D.Outgoing) ? MCFr_Arg(TEXT("gui.friends.validation.already_outgoing"), Name) : Has(D.Incoming) ? MCFr_Arg(TEXT("gui.friends.validation.already_incoming"), Name) : FString();
	if (!Why.IsEmpty()) { GMCHud.Toasts.AddSystemToast(MCToastId::FriendSystemNotification, MCPlainText(Why), FMCRichText(), -1.0); Add = EAdd::Ready; return; }
	Add = EAdd::Sending; AddBox.bFocused = false;
	GMCSocial.SendRequest(Name, [this](EMCFriendsResult) { AddBox.Value.Reset(); AddBox.Cursor = AddBox.Highlight = AddBox.DisplayPos = 0; AddChanged(); Refresh(); });
}

int32 FMCFriendsScreen::ContentHeight() const
{
	const EView V = View[Page]; if (V == EView::Loading) return 28; if (V == EView::Text) return MCFr_TextH(Text[Page]); if (V == EView::Empty) return 48 + 8 + MCFr_TextH(MCFr_EmptyState()); // LoadingDotsWidget 2 + 9 + 6 + 9 + 2; FT.showEmpty
	int32 H = 0; for (const FRow& R : Rows[Page]) H += R.H; return H;
}

// ---- drawing ----
void FMCFriendsScreen::Draw(FMCGuiList& L, int32 ScreenW, int32 ScreenH, int32 Mx, int32 My, double NowMs)
{
	GuiW = ScreenW; GuiH = ScreenH;
	if (Confirm.bOpen) { Confirm.Draw(L, GuiW, GuiH, Mx, My, NowMs); return; } if (Link.bOpen) { Link.Draw(L, GuiW, GuiH, Mx, My, NowMs); return; }
	if (SeenVersion != GMCSocial.ListVersion) Refresh(); // the update listener (FriendsListActions.addFriendListUpdateListener)
	else if (SeenAction != GMCSocial.ActionCount) { SeenAction = GMCSocial.ActionCount; for (int32 T = 0; T < 2; ++T) for (FRow& R : Rows[T]) if (R.Kind != FRow::Friend) R.bDisabled = true; } // startFriendAction (FOS:365-368)
	if (Options.bOpen) { Options.Draw(L, GuiW, GuiH, Mx, My, NowMs); return; }

	const int32 CX = ContentX(), TY = TabY(), TH = TabH(); Hits.Reset(); TArray<FMCButton> Tips; // the tooltips draw over everything
	const auto Hit = [&](int32 Code, int32 X, int32 Y, int32 W, int32 H, bool bActive, int32 Row = -1) { FHit N; N.Code = Code; N.Row = Row; N.X = X; N.Y = Y; N.W = W; N.H = H; N.bActive = bActive; Hits.Add(N); };
	const auto Focused = [&](int32 Code, const FGuid& Id = FGuid()) { return FocusCode == Code && FocusId == Id; };
	const auto Over = [&](int32 Code, int32 X, int32 Y, int32 W, int32 H, const FGuid& Id = FGuid()) { return bKeyboard ? Focused(Code, Id) : Mx >= X && My >= Y && Mx < X + W && My < Y + H; }; // isHighlighted
	const auto Tip = [&](int32 Id, int32 X, int32 Y, int32 W, int32 H, const FString& Key, bool bFocus) { FMCButton B; B.Id = 91640 + Id; B.X = X; B.Y = Y; B.W = W; B.H = H; B.TooltipKey = Key; B.bKeyboard = bKeyboard; B.bFocused = bKeyboard && bFocus; Tips.Add(B); };
	const auto Outline = [&](int32 X, int32 Y, int32 W, int32 H, int32 C) { L.Fill(X, Y, X + W, Y + 1, C); L.Fill(X, Y + H - 1, X + W, Y + H, C); L.Fill(X, Y + 1, X + 1, Y + H - 1, C); L.Fill(X + W - 1, Y + 1, X + W, Y + H - 1, C); };

	L.Sprite(TEXT("friends/background"), CX - 8, TY - 8, 220 + 16, TH + 16 + 1);                                                       // FOS:166-173
	if (Page == PAGE_FRIENDS) L.Sprite(TEXT("friends/background_light"), CX, TY, 220, 33); else if (bSearchBar) L.Sprite(TEXT("friends/background_light"), CX, TY, 220, HeaderH() - 2); // FT:154-164; PT:131-144
	L.Centered(MCPlainText(MCLang(TEXT("gui.friends.title"))), GuiW / 2, (21 - 9) / 2, -1);
	for (int32 T = 0; T < 2; ++T) // FOTB:27-57
	{
		const int32 X = CX + T * 110, Y = 19; const bool bSel = Page == T, bHi = Over(E_TAB0 + T, X, Y, 110, 20);
		L.Sprite(bSel ? (bHi ? TEXT("friends/tab_focused") : TEXT("friends/tab_selected")) : (bHi ? TEXT("friends/tab_highlighted") : TEXT("friends/tab")), X, Y, 110, 20);
		const FMCRichText Label = MCPlainText(T == 0 ? MCLang(TEXT("gui.friends.tab_friends")) : MCFr_Arg(TEXT("gui.friends.requests_count"), FString::FromInt(Requests)));
		if (bSel) { const int32 UW = FMath::Min(L.WidthOf(Label), 110 - 4), UL = X + (110 - UW) / 2; L.Fill(UL, Y + 18, UL + UW, Y + 19, -1); }
		MCScrollingLabel(L, Label, X + 55, X + 1, X + 109, Y + (bSel ? 0 : 1), Y + 20, NowMs); Hit(E_TAB0 + T, X, Y, 110, 20, true);
	}
	const auto Icon = [&](FMCSpriteButton& S, int32 Code, bool bActive, bool bLoading, const FGuid& Id = FGuid(), int32 Row = -1)
	{
		S.B.bActive = bActive; S.bLoading = bLoading; S.B.bKeyboard = bKeyboard; S.B.bFocused = bKeyboard && Focused(Code, Id); S.Draw(L, Mx, My, NowMs); Hit(Code, S.B.X, S.B.Y, S.B.W, S.B.H, bActive && !bLoading, Row);
	};
	const auto Face = [&](const FGuid& Id, int32 X, int32 Y) { L.Fill(X, Y, X + 26, Y + 26, -16777216); L.Texture(TEXT("head:") + Id.ToString(), X + 1, Y + 1, 8, 8, 24, 24, 64, 64); L.Texture(TEXT("hat:") + Id.ToString(), X + 1, Y + 1, 40, 8, 24, 24, 64, 64); }; // PlayerFaceWidget(24, 1)
	if (Page == PAGE_FRIENDS)
	{
		const FMCRichText Name = MCPlainText(MCFr_LocalName()); const int32 FX = CX + 6, FY = TY + 4, NX = FX + 31, NY = FY + 4, NW = L.WidthOf(Name); // PPW: face, 5 of padding, name 1 below the top of the centred block
		Face(MCFr_LocalId(), FX, FY); L.String(Name, NX, NY, -1); if (Over(E_NAME, NX, NY, NW, 9)) L.Fill(NX, NY + 9, NX + NW, NY + 10, -1); Hit(E_NAME, NX, NY, NW, 9, true); Tip(0, NX, NY, NW, 9, TEXT("chat.copy"), Focused(E_NAME));
		L.String(MCFr_Status(GMCSocial.PublicPresence(), EMCFriendVisibility::Normal), NX, NY + 11, -1); // applyOwnPresence each tick (FOS:140-145)
		static const TCHAR* Shares[3] = { TEXT("none"), TEXT("limited"), TEXT("all") }; const TCHAR* Share = Shares[FMath::Clamp((int32)GMCOptions.Get(TEXT("sharePresence")), 0, 2)]; const FString ShareSprite = FString(TEXT("friends/presence_")) + Share, ShareKey = FString(TEXT("options.sharePresence.")) + Share;
		FMCSpriteButton Presence; Presence.Set(91631, CX + 194, FY + 3, 20, *ShareSprite, nullptr, 16, 16, nullptr); Icon(Presence, E_PRESENCE, true, false); // EqualSpacingLayout: the button at the right end
		Tip(1, CX + 194, FY + 3, 20, 20, MCLang(*(ShareKey + TEXT(".name"))) + TEXT("\n") + MCLang(*(ShareKey + TEXT(".description"))), Focused(E_PRESENCE)); // PresenceSharing.java:26-28
		L.Sprite(TEXT("friends/list_separator_top"), CX, FY + 29, 220, 2); const int32 RY = TY + 38; // FT:66-69
		FMCSpriteButton Sort; Sort.Set(91632, CX + 6, RY, 20, SortBy == 0 ? TEXT("friends/sort_presence") : TEXT("friends/sort_alphabetical"), nullptr, 16, 16, nullptr); Icon(Sort, E_SORT, true, false);
		Tip(2, CX + 6, RY, 20, 20, SortBy == 0 ? TEXT("gui.friends.sort.presence") : TEXT("gui.friends.sort.alphabetical"), Focused(E_SORT));
		const bool bEdit = Add == EAdd::EmptyInput || Add == EAdd::Ready; AddBox.bEditable = bEdit; AddBox.X = CX + 30; AddBox.Y = RY; AddBox.Draw(L, NowMs); Hit(E_EDIT, AddBox.X, RY, AddBox.W, 20, bEdit);
		FMCSpriteButton Send; Send.Set(91633, CX + 194, RY, 20, TEXT("friends/send_request"), nullptr, 15, 15, nullptr); Icon(Send, E_ADD, Add == EAdd::Ready && GMCSocial.State() == EMCFriendListState::Success, Add == EAdd::Sending);
		Tip(3, CX + 194, RY, 20, 20, Add == EAdd::Sending ? TEXT("gui.loading") : TEXT("gui.friends.send_request"), Focused(E_ADD));
	}
	else if (bSearchBar) { SearchBox.X = CX + 6; SearchBox.Y = TY + 5; SearchBox.Draw(L, NowMs); Hit(E_SEARCH, SearchBox.X, SearchBox.Y, SearchBox.W, 20, true); L.Sprite(TEXT("friends/list_separator_top"), CX, TY + 30, 220, 2); }

	SetScroll(Scroll[Page]); const int32 Top = ListTop(), LH = ListH(), CH = ContentHeight(), Mid = CX + 110; const bool bInList = My >= Top && My < Top + LH;
	L.Clip(CX, Top, CX + 220, Top + LH); int32 Y = Top - (int32)Scroll[Page]; if (View[Page] != EView::List && CH < LH) Y += (int32)(0.5f * (LH - CH)); // alignVerticallyMiddle
	if (View[Page] == EView::Loading) // LoadingDotsWidget (:24-32)
	{
		static const TCHAR* Frames[4] = { TEXT("O o o"), TEXT("o O o"), TEXT("o o O"), TEXT("o O o") };
		L.Centered(MCPlainText(MCLang(Page == PAGE_FRIENDS ? TEXT("gui.friends.loading_friends") : TEXT("gui.friends.loading_requests"))), Mid, Y + 2, -1); L.Centered(MCPlainText(Frames[(int64)(NowMs / 300.0) % 4]), Mid, Y + 28 - 9 - 2, -8355712);
	}
	else if (View[Page] == EView::Text) MCFe_Centered(L, MCFr_Split(Text[Page]), Mid, Y + 4, -1);
	else if (View[Page] == EView::Empty) { L.Sprite(TEXT("friends/illustrations_00"), Mid - 64, Y, 128, 48); const FMCRichText T = MCFr_EmptyState(); MCFe_Centered(L, MCFr_Split(T), Mid, Y + 56 + 4, -1); Hit(E_LINK, CX + 6, Y + 56, 208, MCFr_TextH(T), true); }
	else for (int32 i = 0; i < Rows[Page].Num(); ++i)
	{
		const FRow& R = Rows[Page][i]; const int32 X = CX + 6, RY = Y; Y += R.H; const bool bVisible = RY < Top + LH && RY + R.H > Top;
		if (R.Kind == FRow::Header || R.Kind == FRow::Footer) { const int32 TextY = RY + (R.Kind == FRow::Footer ? 6 : 0) + 4; if (bVisible) MCFe_Centered(L, R.Lines, Mid, TextY, -1); if (R.Kind == FRow::Footer) Hit(E_LINK, X, TextY - 4, 208, R.H - 6, true, i); continue; }
		const bool bHover = !bKeyboard && bInList && Mx >= X && Mx < X + 208 && My >= RY && My < RY + 29; const int32 FY = RY + (29 - 26) / 2, NX = X + 31, InfoH = R.Kind == FRow::Friend ? 20 : 9, NY = RY + (29 - InfoH) / 2 + 1; // AFE:131-143
		if (R.Kind == FRow::Friend) Hit(E_PROFILE, X + 1, FY + 1, 24, 24, true, i);
		if (bVisible) { Face(R.Id, X, FY); L.String(MCPlainText(R.Name), NX, NY, -1); }
		if (R.Kind == FRow::Friend)
		{
			if (!bVisible) continue; const bool bFocus = FocusCode == E_PROFILE && FocusId == R.Id;
			if (bHover || (bKeyboard && bFocus)) { L.Fill(X + 1, FY + 1, X + 25, FY + 25, -1601138544); L.Sprite(bKeyboard || (Mx >= X + 1 && Mx < X + 25 && My >= FY + 1 && My < FY + 25) ? TEXT("friends/profile_highlighted") : TEXT("friends/profile"), X + 1, FY + 1, 24, 24); Tip(10 + i, X + 1, FY + 1, 24, 24, TEXT("gui.friends.player_options"), bFocus); } // FE:115-124
			const FMCRichText S = MCFr_Status(MCFr_PresenceOf(R.Id), GMCSocial.Visibility(R.Id)); const int32 SW = L.WidthOf(S), Max = X + 208 - NX - 2; if (SW <= Max) L.String(S, NX, NY + 11, -1); else MCScrollingLabel(L, S, NX + Max / 2, NX, NX + Max, NY + 11, NY + 20, NowMs); // FE:126-130
			if (bFocus) Outline(X - 1, RY, 209, 28, -1); else if (bHover) Outline(X - 1, RY, 209, 28, -8355712);
			continue;
		}
		const bool bUse = !R.bDisabled; const int32 BY = RY + (29 - 20) / 2;
		const auto RowIcon = [&](int32 Code, int32 BX, const TCHAR* Sprite, const TCHAR* Hi, int32 Size, const TCHAR* TipKey, bool bLoading) { FMCSpriteButton S; S.Set(91634, BX, BY, 20, Sprite, Hi, Size, Size, nullptr); if (!bVisible) { Hit(Code, BX, BY, 20, 20, bUse && !bLoading, i); return; } Icon(S, Code, bUse, bLoading, R.Id, i); if (bInList || bKeyboard) Tip(1000 + i * 2 + (Code == E_ACCEPT), BX, BY, 20, 20, bLoading ? TEXT("gui.loading") : TipKey, Focused(Code, R.Id)); };
		if (R.Kind == FRow::Incoming) { RowIcon(E_ACCEPT, X + 208 - 44, TEXT("friends/accept"), TEXT("friends/accept_highlighted"), 18, TEXT("gui.friends.accept.tooltip"), R.Loading == 1); RowIcon(E_REJECT, X + 208 - 20, TEXT("friends/reject"), TEXT("friends/reject_highlighted"), 18, TEXT("gui.friends.decline.tooltip"), R.Loading == 2); } // IE:91-105
		else RowIcon(E_CANCEL, X + 208 - 20, TEXT("friends/cancel"), nullptr, 12, TEXT("gui.friends.cancel_request"), R.Loading == 1); // OE:58-65
	}
	L.Unclip();
	if (const int32 Max = MaxScroll(); Max > 0) // AbstractScrollArea.java:99-140, scrollbarSpacing 0
	{
		const int32 BarH = FMath::Clamp((int32)((float)(LH * LH) / (float)CH), 32, FMath::Max(LH - 8, 32)), BarY = FMath::Max(Top, (int32)Scroll[Page] * (LH - BarH) / Max + Top);
		if (!CoversBackground()) FMCBoxInput::Bar(&Scroll[Page], Scroll[Page], CX + 214, Top, LH, Max, BarH); // the held bar (:38-55)
		L.Sprite(TEXT("widget/scroller_background"), CX + 214, Top, 6, LH); L.Sprite(TEXT("widget/scroller"), CX + 214, BarY, 6, BarH);
	}
	for (const FMCButton& B : Tips) MCWidgetTooltip(L, B, Mx, My, NowMs, GuiW, GuiH);
}

// ---- input ----
void FMCFriendsScreen::SetPage(int32 P) { if (P == Page) return; Page = P; AddBox.bFocused = SearchBox.bFocused = false; } // TabManager; each tab keeps its own scroll area
void FMCFriendsScreen::Focus(int32 Code, const FGuid& Id) { FocusCode = Code; FocusId = Id; AddBox.bFocused = Code == E_EDIT; SearchBox.bFocused = Code == E_SEARCH; }
void FMCFriendsScreen::ScrollTo(const FHit& H) { if (H.Row < 0) return; const int32 Top = ListTop(); if (H.Y < Top) SetScroll(Scroll[Page] - (Top - H.Y) - 4); else if (H.Y + H.H > Top + ListH()) SetScroll(Scroll[Page] + (H.Y + H.H - Top - ListH()) + 4); }

void FMCFriendsScreen::Press(const FHit& H)
{
	FRow* R = Rows[Page].IsValidIndex(H.Row) ? &Rows[Page][H.Row] : nullptr; const FGuid Id = R ? R->Id : FGuid();
	const auto Act = [&](EMCFriendAction A, int32 Which) { const FGuid Player = Id; for (FRow& O : Rows[Page]) O.bDisabled = true; R->Loading = Which; GMCSocial.Perform(Player, A); if (SeenVersion == GMCSocial.ListVersion) SeenAction = GMCSocial.ActionCount; }; // switchToLoadingAfterPress, then startFriendAction greys the rest
	switch (H.Code)
	{
	case E_TAB0: case E_TAB1: SetPage(H.Code - E_TAB0); break;
	case E_NAME: FPlatformApplicationMisc::ClipboardCopy(*MCFr_LocalName()); break;
	case E_PRESENCE: GMCOptions.Set(TEXT("sharePresence"), ((int32)GMCOptions.Get(TEXT("sharePresence")) + 1) % 3); GMCOptions.Save(FPaths::ProjectSavedDir() / TEXT("options.txt")); break;
	case E_SORT: SortBy = 1 - SortBy; Refresh(); break;
	case E_ADD: SendRequest(); break;
	case E_PROFILE: if (R) Options.Open(R->Id, R->Name); break; // openPlayerOptions (FOS:257-303)
	case E_ACCEPT: if (R) Act(EMCFriendAction::AcceptIncoming, 1); break;
	case E_REJECT: if (R) Act(EMCFriendAction::DeclineIncoming, 2); break;
	case E_CANCEL: if (R) Act(EMCFriendAction::RevokeOutgoing, 1); break;
	case E_LINK: Link.Open(MCLinks::PrivacySettings, true); break;
	default: break;
	}
}

bool FMCFriendsScreen::Click(double DMx, double DMy, int32 Button)
{
	const int32 Mx = (int32)DMx, My = (int32)DMy; if (Button != 0) return false;
	if (Confirm.bOpen) return Confirm.Click(Mx, My); if (Link.bOpen) return Link.Click(Mx, My); if (Options.bOpen) return Options.Click(Mx, My);
	bKeyboard = false; const int32 Top = ListTop(), LH = ListH();
	for (const FHit& H : TArray<FHit>(Hits))
	{
		const bool bRow = H.Row >= 0 || H.Code == E_LINK; if (!H.bActive || Mx < H.X || My < H.Y || Mx >= H.X + H.W || My >= H.Y + H.H || (bRow && (My < Top || My >= Top + LH))) continue;
		const FGuid Id = Rows[Page].IsValidIndex(H.Row) ? Rows[Page][H.Row].Id : FGuid();
		if (H.Code == E_EDIT || H.Code == E_SEARCH) { Focus(H.Code, FGuid()); FMCEditBox& B = H.Code == E_EDIT ? AddBox : SearchBox; B.bCanChangeValue = true; B.Click(DMx, false); return true; }
		if (H.Code == E_LINK) // the text widget takes the focus; only the link does something
		{
			Focus(-1, FGuid()); const bool bEmpty = H.Row < 0; const TArray<FMCRichText> T = bEmpty ? MCFr_Split(MCFr_EmptyState()) : Rows[Page][H.Row].Lines;
			if (MCFe_LinkAt(T, ContentX() + 110, H.Y + 4, Mx, My)) { MCSoundManager::PlayUi(); Press(H); } return true;
		}
		Focus(H.Code, Id); MCSoundManager::PlayUi(); Press(H); return true;
	}
	if (My >= Top && My < Top + LH) for (const FHit& H : Hits) if (H.Code == E_PROFILE && Mx >= H.X - 1 && Mx < H.X + 207 && My >= H.Y - 2 && My < H.Y + 27) { Focus(E_PROFILE, Rows[Page][H.Row].Id); return true; } // FE.mouseClicked (:78-88): the entry focuses its button
	Focus(-1, FGuid()); const int32 X0 = ContentX() - 8, Y0 = TabY() - 8;
	if (Mx < X0 || My < Y0 || Mx >= X0 + 236 || My >= Y0 + TabH() + 16) { if (OnClose) OnClose(); else bOpen = false; return true; } // FOS:196-201
	return false;
}

void FMCFriendsScreen::Drag(double Mx, double My, double DY) { if (Reporting()) GMCReportUi.Drag(Mx, My, DY); }
void FMCFriendsScreen::Release() { if (Reporting()) GMCReportUi.Release(); }
void FMCFriendsScreen::Wheel(double ScrollY) { if (Reporting()) GMCReportUi.Wheel(ScrollY); else if (!CoversBackground() && MaxScroll() > 0 && MCGui_MouseIn(ContentX(), ListTop(), ContentX() + 220, ListTop() + ListH())) SetScroll(Scroll[Page] - ScrollY * 10.0); }

bool FMCFriendsScreen::Key(int32 Vk, bool bShift, bool bCtrl)
{
	if (Confirm.bOpen) return Confirm.Key(Vk, bShift); if (Link.bOpen) return Link.Key(Vk, bShift); if (Options.bOpen) return Options.Key(Vk, bShift, bCtrl);
	if (bCtrl && Vk >= 48 && Vk <= 57) { SetPage(FMath::Clamp(((Vk - 48 - 1) % 10 + 10) % 10, 0, 1)); return true; } // TabNavigationBar.keyPressed (:228-253), only with control held
	if (bCtrl && Vk == 9) { SetPage(1 - Page); return true; }
	if (Vk == 27 || Vk == 41 || Vk == 1) { if (OnClose) OnClose(); else bOpen = false; return true; }
	if (FMCEditBox* B = FocusedBox(); B && Vk != 9)
	{
		if ((Vk == 13 || Vk == 40 || Vk == 88) && B == &AddBox) { if (Add == EAdd::Ready && GMCSocial.State() == EMCFriendListState::Success) { MCSoundManager::PlayUi(); SendRequest(); } return true; } // AFW:44-55
		if (Vk == 1073741905 || Vk == 1073741906) {} // up and down leave the box
		else
		{
			FString Clip; if (Vk == 118) FPlatformApplicationMisc::ClipboardPaste(Clip); const FString Had = Clip; B->Key(Vk == 40 ? 13 : Vk, bShift, bCtrl, Clip); if (Vk != 118 && Clip != Had) FPlatformApplicationMisc::ClipboardCopy(*Clip);
			if (B == &AddBox) AddChanged(); else SetFilter(1, SearchBox.Value); return true;
		}
	}
	FMCFocusNav Nav; Nav.ScreenW = GuiW; Nav.ScreenH = GuiH; for (int32 i = 0; i < Hits.Num(); ++i) { const FHit& H = Hits[i]; const FGuid Id = Rows[Page].IsValidIndex(H.Row) ? Rows[Page][H.Row].Id : FGuid(); if (H.Code == FocusCode && Id == FocusId) Nav.Focused = i; Nav.Items.Add({ H.X, H.Y, H.W, H.H, H.bActive, i }); }
	bKeyboard = true;
	if (Vk == 13 || Vk == 40 || Vk == 44 || Vk == 88) { const int32 i = Nav.PressSelection(); if (Hits.IsValidIndex(i)) { MCSoundManager::PlayUi(); Press(FHit(Hits[i])); } return true; }
	if (Vk == 9) Nav.Tab(!bShift); else if (Vk >= 1073741903 && Vk <= 1073741906) Nav.Arrow(3 - (Vk - 1073741903)); else return false;
	if (!Hits.IsValidIndex(Nav.Focused)) { Focus(-1, FGuid()); return true; }
	const FHit H = Hits[Nav.Focused]; Focus(H.Code, Rows[Page].IsValidIndex(H.Row) ? Rows[Page][H.Row].Id : FGuid()); ScrollTo(H); return true;
}

void FMCFriendsScreen::Char(TCHAR C) { if (Reporting()) GMCReportUi.Char(C); if (CoversBackground()) return; if (FMCEditBox* B = FocusedBox()) { B->Char(C); if (B == &AddBox) AddChanged(); else SetFilter(1, SearchBox.Value); } }
