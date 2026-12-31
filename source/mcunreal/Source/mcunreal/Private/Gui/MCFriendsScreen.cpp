#include "Gui/MCFriendsScreen.h"
#include "Entity/MCSkins.h"
#include "Gui/MCChat.h"
#include "Gui/MCGameScreens.h"
#include "Gui/MCGuiDraw.h"
#include "Gui/MCHud.h"
#include "Gui/MCReportScreens.h"
#include "Gui/MCTabList.h"
#include "Gui/MCTooltip.h"
#include "Gui/MCWidgets.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformApplicationMisc.h"
#include "Misc/Paths.h"
#include "Net/MCAccount.h"
#include "Net/MCConnection.h"
#include "Net/MCFriendsService.h"
#include "Player/MCOptions.h"
#include "Sound/MCSoundManager.h"

namespace
{
constexpr int32 Wide = 220, Pad = 6, Inner = Wide - 2 * Pad, RowHigh = 29, FaceSize = 26, Btn = 20, Gray = 0xAAAAAA, White = -1, DimWhite = (int32)0xFF808080, Line = 9; enum : int32 { VkTab = 9, VkEnter = 13, VkEsc = 27, VkPaste = 118 };

FString With(const TCHAR* Key, const FString& A) { return MCLang(Key).Replace(TEXT("%s"), *A, ESearchCase::CaseSensitive); }
FMCRichText In(FMCRichText T, int32 Color) { for (FMCTextRun& R : T) { R.bHasColor = true; R.Color = Color; } return T; } FMCRichText Dim(const TCHAR* Key) { return In(MCPlainText(MCLang(Key)), Gray); }
TArray<FMCRichText> Lines(const FMCRichText& T) { TArray<FMCRichText> L; MCGui_Split(T, Inner - 8, L); return L; } int32 HighOf(const FMCRichText& T) { TArray<FMCRichText> L; MCGui_Split(T, Inner, L); return L.Num() * Line + 8; }
FMCRichText NobodyYet() { return MCFe_WithLink(TEXT("gui.friends.empty_state"), TEXT("gui.friends.empty_state.link"), Gray, Gray); }

FString MyName() { if (MCAccount().IsValid()) return MCAccount().Name; if (GMCGameScreens.Conn) return GMCGameScreens.Conn->GetUsername(); const IConsoleVariable* V = IConsoleManager::Get().FindConsoleVariable(TEXT("mc.username")); const FString N = V ? V->GetString().TrimStartAndEnd() : FString(); return N.IsEmpty() ? FString(TEXT("Player")) : N; }
FGuid MyId() { return MCAccount().IsValid() ? MCAccount().Id : GMCGameScreens.Conn ? GMCGameScreens.Conn->GetProfileId() : FGuid(); }
EMCPresence WhereIs(const FGuid& Id) { const auto* P = GMCSocial.Presence().FindByPredicate([&Id](const FMCPresenceDto& D) { return D.Id == Id; }); return P ? P->Status : EMCPresence::Offline; }
FMCRichText State(EMCPresence P, EMCFriendVisibility V) { FString T = MCLang(*(TEXT("gui.friends.presence.status.") + FString(MCPresence_Name(P)).ToLower())); if (V != EMCFriendVisibility::Normal) T = With(V == EMCFriendVisibility::Muted ? TEXT("gui.player_options.status.muted") : TEXT("gui.player_options.status.blocked"), T); return In(MCPlainText(T), P == EMCPresence::Offline ? 0xA0A0A0 : 0x00FF00); }
const TCHAR* Trouble(EMCFriendListState S)
{
	switch (S) { case EMCFriendListState::UpgradeNeeded: return TEXT("gui.friends.error.upgrade_needed"); case EMCFriendListState::ConnectionIssue: return TEXT("gui.friends.error.connection_issue"); case EMCFriendListState::TemporaryUnavailable: return TEXT("gui.friends.error.temporary_unavailable"); case EMCFriendListState::UserMayLackActiveProfile: return TEXT("gui.friends.error.user_may_lack_active_profile"); case EMCFriendListState::Unauthorized: return TEXT("gui.friends.error.unauthorized"); default: return TEXT("gui.friends.error.generic"); }
}
void Frame(FMCGuiList& L, int32 X, int32 Y, int32 W, int32 H, int32 C) { L.Fill(X, Y, X + W, Y + 1, C); L.Fill(X, Y + H - 1, X + W, Y + H, C); L.Fill(X, Y + 1, X + 1, Y + H - 1, C); L.Fill(X + W - 1, Y + 1, X + W, Y + H - 1, C); }
void Face(FMCGuiList& L, const FGuid& Id, int32 X, int32 Y) // a friend is seldom in the player list of this world: then Mojang is asked
{
	FString Of = Id.ToString(); if (Id != MyId() && Id.IsValid() && !GMCHud.Tab.Find(Id)) { FMCProfile P; P.Id = Id; P.bId = true; Of = MCSkin_Head(P); }
	L.Fill(X, Y, X + FaceSize, Y + FaceSize, (int32)0xFF000000); for (const TCHAR* Skin : { TEXT("head:"), TEXT("hat:") }) L.Texture(Skin + Of, X + 1, Y + 1, Skin[1] == 'e' ? 8 : 40, 8, 24, 24, 64, 64);
}
void Empty(FMCEditBox& B) { B.Value.Reset(); B.Cursor = B.Highlight = B.DisplayPos = 0; }
}

// ---- opening ----

void FMCFriendsScreen::Open() // whoever has the list switched off is asked first
{
	GMCSocial.Start(); if (GMCBootState == EMCBootState::Playing && GMCGameScreens.Kind != FMCGameScreens::EKind::Friends) GMCGameScreens.Open(FMCGameScreens::EKind::Friends); Leave(); bOpen = true; if (GMCSocial.IsFriendListEnabled()) { Begin(); return; }
	Confirm.Open([this](bool bYes)
	{
		if (!bYes) { Confirm.bOpen = false; Quit(); return; } if (Confirm.bBusy) return; Confirm.bBusy = true;
		GMCSocial.UpdateSettings(true, true, [this](EMCFriendsResult R) { Confirm.bBusy = false; if (R != EMCFriendsResult::Success) return; GMCSocial.SetFriendListEnabled(true); GMCSocial.SetAllowFriendRequests(true); if (bOpen && Confirm.bOpen) { Confirm.bOpen = false; Begin(); } }); // when it fails a message says why, and the question stays
	});
}
void FMCFriendsScreen::Begin()
{
	for (FTab& T : Tabs) T = FTab(); Now = Friends; bByName = bSearches = bKeys = false; Asked = 0; Asks = EAsk::Empty; Parts.Reset(); Stand(NoPart); const auto Box = [](FMCEditBox& B, int32 W, const TCHAR* Hint) { B = FMCEditBox(); B.W = W; B.H = Btn; B.Hint = MCLang(Hint); B.Width = [](const FString& T) { return MCGui_Width(MCPlainText(T)); }; }; Box(Name, 160, TEXT("gui.friends.enter_nickname")); Box(Search, Inner, TEXT("gui.friends.pending.search")); Fill();
}

// ---- what the lists hold ----

void FMCFriendsScreen::Say(ETab T, const FMCRichText& Words) { Tabs[T].Shows = EShows::Words; Tabs[T].Words = Words; Tabs[T].Rows.Reset(); }
void FMCFriendsScreen::Fill()
{
	SeenList = GMCSocial.ListVersion; SeenDone = GMCSocial.ActionCount; const EMCFriendListState S = GMCSocial.State(); const bool bLoads = S == EMCFriendListState::Loading; for (FTab& T : Tabs) T.Rows.Reset();
	if (S != EMCFriendListState::Success) { for (const ETab T : { Friends, Requests }) if (bLoads) Tabs[T].Shows = EShows::Dots; else Say(T, Dim(Trouble(S))); Asks = bLoads ? EAsk::Sending : EAsk::Off; Name.bFocused = false; Scroll(Tabs[Now].Down); return; }

	const FMCFriendData& D = GMCSocial.Data(); const auto Rows = [this](const TArray<FMCFriendDto>& From, ETab T, FRow::EKind Kind) { TArray<FRow> R; for (const FMCFriendDto& P : From) if (P.Name.ToLower().Contains(Tabs[T].Filter, ESearchCase::CaseSensitive)) { FRow& N = R.AddDefaulted_GetRef(); N.Kind = Kind; N.Id = P.Id; N.Name = P.Name; } return R; }; FTab &F = Tabs[Friends], &Q = Tabs[Requests];
	NameChanged(); F.Rows = Rows(D.Friends, Friends, FRow::Friend); TMap<FGuid, EMCPresence> Where; if (!bByName) for (const FRow& R : F.Rows) Where.Add(R.Id, WhereIs(R.Id)); F.Rows.StableSort([&](const FRow& A, const FRow& B) { if (!bByName) if (const EMCPresence Pa = Where[A.Id], Pb = Where[B.Id]; Pa != Pb) return Pa < Pb; return MCText_CompareLoose(A.Name, B.Name) < 0; }); // who is there comes first
	if (!D.Friends.Num()) F.Shows = EShows::Nobody; else if (!F.Rows.Num()) Say(Friends, Dim(TEXT("gui.friends.search.no_results")));
	else { F.Shows = EShows::List; if (F.Filter.IsEmpty()) { const FMCRichText T = MCFe_WithLink(TEXT("gui.friends.manage_account_footer"), TEXT("gui.friends.empty_state.link"), Gray, Gray); FRow& Foot = F.Rows.AddDefaulted_GetRef(); Foot.Kind = FRow::Foot; Foot.Words = Lines(T); Foot.High = Pad + HighOf(T); } }

	constexpr int32 Many = 15; Asked = D.Incoming.Num(); const int32 All = Asked + D.Outgoing.Num(); const bool bMay = GMCSocial.IsAllowFriendRequests(); if (!bMay || All < Many) { if (bSearches) { bSearches = Search.bFocused = false; Q.Filter.Reset(); Empty(Search); } } else bSearches = true;
	if (!bMay || !All) Say(Requests, Dim(bMay ? TEXT("gui.friends.pending.empty") : TEXT("gui.friends.pending.disabled")));
	else
	{
		const auto Group = [&](const TArray<FMCFriendDto>& L, FRow::EKind Kind, const TCHAR* Key) { const TArray<FRow> R = Rows(L, Requests, Kind); if (!R.Num()) return; FMCRichText T = MCPlainText(MCLang(Key)); for (FMCTextRun& N : T) N.bBold = N.bUnderlined = true; FRow& Title = Q.Rows.AddDefaulted_GetRef(); Title.Kind = FRow::Title; Title.Words = Lines(T); Title.High = HighOf(T); Q.Rows.Append(R); };
		Group(D.Incoming, FRow::Incoming, TEXT("gui.friends.pending.received")); Group(D.Outgoing, FRow::Outgoing, TEXT("gui.friends.pending.sent")); if (Q.Rows.Num()) Q.Shows = EShows::List; else Say(Requests, Dim(TEXT("gui.friends.pending.search.no_results")));
	}
	Scroll(Tabs[Now].Down);
}
void FMCFriendsScreen::SetFilter(int32 T, const FString& Text) { const FString V = Text.TrimStartAndEnd().ToLower(); if (V == Tabs[T].Filter) return; Tabs[T].Filter = V; Fill(); }
void FMCFriendsScreen::NameChanged() { Asks = Name.Value.TrimStartAndEnd().IsEmpty() ? EAsk::Empty : EAsk::Ready; }
void FMCFriendsScreen::SendRequest()
{
	const FString Who = Name.Value.TrimStartAndEnd(); if (Who.IsEmpty()) { Asks = EAsk::Empty; return; } const FMCFriendData& D = GMCSocial.Data(); const auto In_ = [&Who](const TArray<FMCFriendDto>& L) { return L.ContainsByPredicate([&](const FMCFriendDto& P) { return P.Name == Who; }); }; // names are the same in capitals and small letters
	const TCHAR* Why = MyName() == Who ? TEXT("gui.friends.validation.cannot_add_self") : In_(D.Friends) ? TEXT("gui.friends.validation.already_friend") : In_(D.Outgoing) ? TEXT("gui.friends.validation.already_outgoing") : In_(D.Incoming) ? TEXT("gui.friends.validation.already_incoming") : nullptr;
	if (Why) { GMCHud.Toasts.AddSystemToast(MCToastId::FriendSystemNotification, MCPlainText(With(Why, Who)), FMCRichText(), -1.0); Asks = EAsk::Ready; return; } Asks = EAsk::Sending; Name.bFocused = false; GMCSocial.SendRequest(Who, [this](EMCFriendsResult) { Empty(Name); NameChanged(); Tabs[Friends].Filter.Reset(); Fill(); });
}
void FMCFriendsScreen::Answer(int32 Row, EPart With_) // the others wait until this one is through
{
	if (!Tabs[Now].Rows.IsValidIndex(Row)) return; const FGuid Who = Tabs[Now].Rows[Row].Id; for (FRow& R : Tabs[Now].Rows) R.bOff = true; Tabs[Now].Rows[Row].Waits = With_; GMCSocial.Perform(Who, With_ == Accept ? EMCFriendAction::AcceptIncoming : With_ == Reject ? EMCFriendAction::DeclineIncoming : EMCFriendAction::RevokeOutgoing); if (SeenList == GMCSocial.ListVersion) SeenDone = GMCSocial.ActionCount;
}

// ---- where everything lies ----

int32 FMCFriendsScreen::Content() const { const FTab& T = Tabs[Now]; switch (T.Shows) { case EShows::Dots: return 28; case EShows::Words: return HighOf(T.Words); case EShows::Nobody: return 56 + HighOf(NobodyYet()); default: break; } int32 H = 0; for (const FRow& R : T.Rows) H += R.High; return H; }
FMCFriendsScreen::FPart& FMCFriendsScreen::Add(EPart Id, int32 X, int32 Y, int32 W, int32 H, int32 Row) { FPart& P = Parts.AddDefaulted_GetRef(); P.Id = Id; P.Row = Row; P.X = X; P.Y = Y; P.W = W; P.H = H; return P; }
void FMCFriendsScreen::Lay()
{
	const int32 X = Left(), Y = Top(); Parts.Reset(); Add(TabFriends, X, 19, Wide / 2, Btn); Add(TabRequests, X + Wide / 2, 19, Wide / 2, Btn); const auto Icon = [this](EPart Id, int32 At, int32 Down, const TCHAR* Sprite, const FString& Tip) -> FPart& { FPart& P = Add(Id, At, Down, Btn, Btn); P.Icon = Sprite; P.Tip = Tip; return P; };
	if (Now == Friends)
	{
		static const TCHAR* const Icons[] = { TEXT("friends/presence_none"), TEXT("friends/presence_limited"), TEXT("friends/presence_all") }; static const TCHAR* const Names[] = { TEXT("none"), TEXT("limited"), TEXT("all") }; const int32 How = FMath::Clamp((int32)GMCOptions.Get(TEXT("sharePresence")), 0, 2); const FString Key = FString(TEXT("options.sharePresence.")) + Names[How];
		Add(OwnName, X + Pad + 31, Y + 8, MCGui_Width(MCPlainText(MyName())), Line).Tip = TEXT("chat.copy"); Icon(Share, X + 194, Y + 7, Icons[How], MCLang(*(Key + TEXT(".name"))) + TEXT("\n") + MCLang(*(Key + TEXT(".description")))); Icon(Sort, X + Pad, Y + 38, bByName ? TEXT("friends/sort_alphabetical") : TEXT("friends/sort_presence"), bByName ? TEXT("gui.friends.sort.alphabetical") : TEXT("gui.friends.sort.presence"));
		Name.bEditable = Asks == EAsk::Empty || Asks == EAsk::Ready; Name.X = X + 30; Name.Y = Y + 38; Add(NameBox, Name.X, Name.Y, Name.W, Btn).bWorks = Name.bEditable; FPart& P = Icon(Ask, X + 194, Y + 38, TEXT("friends/send_request"), Asks == EAsk::Sending ? TEXT("gui.loading") : TEXT("gui.friends.send_request")); P.IconSize = 15; P.bLoads = Asks == EAsk::Sending; P.bWorks = Asks == EAsk::Ready && GMCSocial.State() == EMCFriendListState::Success;
	}
	else if (bSearches) { Search.X = X + Pad; Search.Y = Y + 5; Add(SearchBox, Search.X, Search.Y, Search.W, Btn); }
	Scroll(Tabs[Now].Down); const FTab& T = Tabs[Now]; int32 At = ListTop() - (int32)T.Down; if (T.Shows == EShows::Nobody) Add(WebLink, X + Pad, At + FMath::Max(ListHigh() - Content(), 0) / 2 + 56, Inner, HighOf(NobodyYet())); if (T.Shows == EShows::List) for (int32 I = 0; I < T.Rows.Num(); ++I) { LayRow(I, At); At += T.Rows[I].High; }
}
void FMCFriendsScreen::LayRow(int32 I, int32 Y)
{
	const FRow& R = Tabs[Now].Rows[I]; const int32 X = Left() + Pad, By = Y + (RowHigh - Btn) / 2; const auto Button = [&](EPart Id, int32 At, const TCHAR* Icon, const TCHAR* Lit, int32 Size, const TCHAR* Tip) { FPart& P = Add(Id, X + At, By, Btn, Btn, I); P.Icon = Icon; P.Lit = Lit; P.IconSize = Size; P.bLoads = R.Waits == Id; P.bWorks = !R.bOff; P.Tip = P.bLoads ? TEXT("gui.loading") : Tip; };
	switch (R.Kind)
	{
	case FRow::Friend: Add(Profile, X + 1, Y + 2, 24, 24, I).Tip = TEXT("gui.friends.player_options"); break; case FRow::Foot: Add(WebLink, X, Y + Pad, Inner, R.High - Pad, I); break; case FRow::Outgoing: Button(Cancel, Inner - 20, TEXT("friends/cancel"), nullptr, 12, TEXT("gui.friends.cancel_request")); break;
	case FRow::Incoming: Button(Accept, Inner - 44, TEXT("friends/accept"), TEXT("friends/accept_highlighted"), 18, TEXT("gui.friends.accept.tooltip")); Button(Reject, Inner - 20, TEXT("friends/reject"), TEXT("friends/reject_highlighted"), 18, TEXT("gui.friends.decline.tooltip")); break; default: break;
	}
}

// ---- drawing ----

void FMCFriendsScreen::Draw(FMCGuiList& L, int32 ScreenW, int32 ScreenH, int32 Mx, int32 My, double Ms)
{
	GuiW = ScreenW; GuiH = ScreenH; if (Confirm.bOpen) { Confirm.Draw(L, GuiW, GuiH, Mx, My, Ms); return; } if (Link.bOpen) { Link.Draw(L, GuiW, GuiH, Mx, My, Ms); return; } if (SeenList != GMCSocial.ListVersion) Fill(); else if (SeenDone != GMCSocial.ActionCount) { SeenDone = GMCSocial.ActionCount; for (FTab& T : Tabs) for (FRow& R : T.Rows) R.bOff |= R.Kind != FRow::Friend; } if (Options.bOpen) { Options.Draw(L, GuiW, GuiH, Mx, My, Ms); return; }
	Lay(); const int32 X = Left(), Y = Top(), Mid = X + Wide / 2; FTab& T = Tabs[Now]; const int32 From = ListTop(), To = From + ListHigh(); const bool bInList = My >= From && My < To; const auto Stands = [&](const FPart& P) { return P.Id == On && WhoOf(P) == OnWho; }; const auto Lit = [&](const FPart& P) { return bKeys ? Stands(P) : P.In(Mx, My); };
	const auto Icon = [&](const FPart& P) { FMCSpriteButton B; B.Set(91630 + P.Id, P.X, P.Y, Btn, P.Icon, P.Lit, P.IconSize, P.IconSize, nullptr); B.B.bActive = P.bWorks; B.bLoading = P.bLoads; B.B.bKeyboard = bKeys; B.B.bFocused = bKeys && Stands(P); B.Draw(L, Mx, My, Ms); };

	L.Sprite(TEXT("friends/background"), X - 8, Y - 8, Wide + 16, High() + 17); if (Head()) L.Sprite(TEXT("friends/background_light"), X, Y, Wide, Now == Friends ? 33 : Head() - 2); L.Centered(MCPlainText(MCLang(TEXT("gui.friends.title"))), GuiW / 2, 6, White);
	if (Now == Friends)
	{
		const int32 NameX = X + Pad + 31; Face(L, MyId(), X + Pad, Y + 4); L.String(MCPlainText(MyName()), NameX, Y + 8, White); L.String(State(GMCSocial.PublicPresence(), EMCFriendVisibility::Normal), NameX, Y + 19, White); L.Sprite(TEXT("friends/list_separator_top"), X, Y + 33, Wide, 2); Name.Draw(L, Ms);
	}
	else if (bSearches) { Search.Draw(L, Ms); L.Sprite(TEXT("friends/list_separator_top"), X, Y + 30, Wide, 2); }
	for (const FPart& P : Parts) if (P.Row < 0) switch (P.Id)
	{
	case TabFriends: case TabRequests:
	{
		const bool bThis = P.Id == TabFriends + Now, bLit = Lit(P); const FMCRichText Words = MCPlainText(P.Id == TabFriends ? MCLang(TEXT("gui.friends.tab_friends")) : With(TEXT("gui.friends.requests_count"), FString::FromInt(Asked))); L.Sprite(bThis ? bLit ? TEXT("friends/tab_focused") : TEXT("friends/tab_selected") : bLit ? TEXT("friends/tab_highlighted") : TEXT("friends/tab"), P.X, P.Y, P.W, P.H);
		if (bThis) { const int32 W = FMath::Min(L.WidthOf(Words), P.W - 4), Ux = P.X + (P.W - W) / 2; L.Fill(Ux, P.Y + 18, Ux + W, P.Y + 19, White); } MCScrollingLabel(L, Words, P.X + P.W / 2, P.X + 1, P.X + P.W - 1, P.Y + !bThis, P.Y + P.H, Ms); break;
	}
	case OwnName: if (Lit(P)) L.Fill(P.X, P.Y + P.H, P.X + P.W, P.Y + P.H + 1, White); break; default: if (P.Icon) Icon(P); break;
	}

	L.Clip(X, From, X + Wide, To); int32 At = From - (int32)T.Down; if (T.Shows != EShows::List) At += FMath::Max(ListHigh() - Content(), 0) / 2;
	if (T.Shows == EShows::Dots) { static const TCHAR* const Dots[] = { TEXT("O o o"), TEXT("o O o"), TEXT("o o O"), TEXT("o O o") }; L.Centered(MCPlainText(MCLang(Now == Friends ? TEXT("gui.friends.loading_friends") : TEXT("gui.friends.loading_requests"))), Mid, At + 2, White); L.Centered(MCPlainText(Dots[(int64)(Ms / 300) % 4]), Mid, At + 17, DimWhite); }
	else if (T.Shows == EShows::Words) MCFe_Centered(L, Lines(T.Words), Mid, At + 4, White); else if (T.Shows == EShows::Nobody) { L.Sprite(TEXT("friends/illustrations_00"), Mid - 64, At, 128, 48); MCFe_Centered(L, Lines(NobodyYet()), Mid, At + 60, White); }
	else for (const FRow& R : T.Rows)
	{
		const int32 Ry = At, Rx = X + Pad, Nx = Rx + 31; At += R.High; if (Ry >= To || At <= From) continue; if (R.Kind >= FRow::Title) { MCFe_Centered(L, R.Words, Mid, Ry + (R.Kind == FRow::Foot ? Pad : 0) + 4, White); continue; }
		const bool bFriend = R.Kind == FRow::Friend; const int32 Ny = Ry + (RowHigh - (bFriend ? 20 : 9)) / 2 + 1; Face(L, R.Id, Rx, Ry + 1); L.String(MCPlainText(R.Name), Nx, Ny, White); if (!bFriend) continue;
		const bool bStands = On == Profile && OnWho == R.Id, bOver = !bKeys && bInList && Mx >= Rx && Mx < Rx + Inner && My >= Ry && My < Ry + RowHigh; if (bOver || (bKeys && bStands)) { const bool bOnFace = bKeys || (Mx >= Rx + 1 && Mx < Rx + 25 && My >= Ry + 2 && My < Ry + 26); L.Fill(Rx + 1, Ry + 2, Rx + 25, Ry + 26, (int32)0xA0909090); L.Sprite(bOnFace ? TEXT("friends/profile_highlighted") : TEXT("friends/profile"), Rx + 1, Ry + 2, 24, 24); }
		const FMCRichText S = State(WhereIs(R.Id), GMCSocial.Visibility(R.Id)); const int32 Room = Inner - 33; if (L.WidthOf(S) <= Room) L.String(S, Nx, Ny + 11, White); else MCScrollingLabel(L, S, Nx + Room / 2, Nx, Nx + Room, Ny + 11, Ny + 20, Ms); if (bStands || bOver) Frame(L, Rx - 1, Ry, 209, 28, bStands ? White : DimWhite);
	}
	for (const FPart& P : Parts) if (P.Row >= 0 && P.Icon && P.Y < To && P.Y + P.H > From) Icon(P); L.Unclip();

	if (const int32 Far = Most(); Far > 0) { const int32 LH = ListHigh(), Bar = FMath::Clamp(LH * LH / Content(), 32, FMath::Max(LH - 8, 32)); if (!CoversBackground()) FMCBoxInput::Bar(&Tabs[Now].Down, T.Down, X + 214, From, LH, Far, Bar); L.Sprite(TEXT("widget/scroller_background"), X + 214, From, 6, LH); L.Sprite(TEXT("widget/scroller"), X + 214, From + (int32)T.Down * (LH - Bar) / Far, 6, Bar); }
	for (const FPart& P : Parts) if (!P.Tip.IsEmpty() && (P.Row < 0 || (P.Y < To && P.Y + P.H > From && (bInList || bKeys)))) { FMCButton B; B.Id = 91640 + P.Id + P.Row * 16; B.X = P.X; B.Y = P.Y; B.W = P.W; B.H = P.H; B.TooltipKey = P.Tip; B.bKeyboard = bKeys; B.bFocused = bKeys && Stands(P); MCWidgetTooltip(L, B, Mx, My, Ms, GuiW, GuiH); } // over everything
}

// ---- mouse and keys ----

void FMCFriendsScreen::Stand(EPart Id, const FGuid& Who) { On = Id; OnWho = Who; Name.bFocused = Id == NameBox; Search.bFocused = Id == SearchBox; }
void FMCFriendsScreen::Show(const FPart& P) { if (P.Row < 0) return; const int32 From = ListTop(), To = From + ListHigh(); if (P.Y < From) Scroll(Tabs[Now].Down - (From - P.Y) - 4); else if (P.Y + P.H > To) Scroll(Tabs[Now].Down + (P.Y + P.H - To) + 4); }
void FMCFriendsScreen::Press(FPart P)
{
	switch (P.Id)
	{
	case TabFriends: case TabRequests: if (Now != P.Id - TabFriends) { Now = P.Id - TabFriends; Name.bFocused = Search.bFocused = false; } break; case OwnName: FPlatformApplicationMisc::ClipboardCopy(*MyName()); break; case Sort: bByName = !bByName; Fill(); break; case Ask: SendRequest(); break; case WebLink: Link.Open(MCLinks::PrivacySettings, true); break;
	case Share: GMCOptions.Set(TEXT("sharePresence"), ((int32)GMCOptions.Get(TEXT("sharePresence")) + 1) % 3); GMCOptions.Save(FPaths::ProjectSavedDir() / TEXT("options.txt")); break; case Profile: if (Tabs[Now].Rows.IsValidIndex(P.Row)) Options.Open(Tabs[Now].Rows[P.Row].Id, Tabs[Now].Rows[P.Row].Name); break; case Accept: case Reject: case Cancel: Answer(P.Row, P.Id); break; default: break;
	}
}
bool FMCFriendsScreen::Click(double Dx, double Dy, int32 Button)
{
	const int32 Mx = (int32)Dx, My = (int32)Dy; if (Button) return false; if (Confirm.bOpen) return Confirm.Click(Mx, My); if (Link.bOpen) return Link.Click(Mx, My); if (Options.bOpen) return Options.Click(Mx, My); bKeys = false; const int32 From = ListTop(), To = From + ListHigh(); const bool bInList = My >= From && My < To;
	const FPart* Hit = Parts.FindByPredicate([&](const FPart& P) { return P.bWorks && !P.bLoads && P.In(Mx, My) && ((P.Row < 0 && P.Id != WebLink) || bInList); });
	if (Hit)
	{
		const FPart P = *Hit; if (P.Id == NameBox || P.Id == SearchBox) { Stand(P.Id); FMCEditBox& B = P.Id == NameBox ? Name : Search; B.bCanChangeValue = true; B.Click(Dx, false); return true; }
		if (P.Id == WebLink) { Stand(NoPart); if (!MCFe_LinkAt(P.Row < 0 ? Lines(NobodyYet()) : Tabs[Now].Rows[P.Row].Words, Left() + Wide / 2, P.Y + 4, Mx, My)) return true; } else Stand(P.Id, WhoOf(P)); MCSoundManager::PlayUi(); Press(P); return true; // only the link itself in the text does something
	}
	if (bInList) for (const FPart& P : Parts) if (P.Id == Profile && Mx >= P.X - 1 && Mx < P.X - 1 + Inner && My >= P.Y - 2 && My < P.Y + 27) { Stand(Profile, WhoOf(P)); return true; }
	Stand(NoPart); const int32 X = Left() - 8, Y = Top() - 8; if (Mx >= X && Mx < X + Wide + 16 && My >= Y && My < Y + High() + 16) return false; Quit(); return true; // beside the page
}
void FMCFriendsScreen::Drag(double Mx, double My, double DY) { if (Reporting()) GMCReportUi.Drag(Mx, My, DY); }
void FMCFriendsScreen::Release() { if (Reporting()) GMCReportUi.Release(); }
void FMCFriendsScreen::Wheel(double By) { if (Reporting()) GMCReportUi.Wheel(By); else if (!CoversBackground() && Most() && MCGui_MouseIn(Left(), ListTop(), Left() + Wide, ListTop() + ListHigh())) Scroll(Tabs[Now].Down - By * 10); }
void FMCFriendsScreen::Char(TCHAR C) { if (Reporting()) GMCReportUi.Char(C); if (CoversBackground()) return; if (FMCEditBox* B = Typed()) { B->Char(C); if (B == &Name) NameChanged(); SetFilter(B == &Name ? Friends : Requests, B->Value); } }

bool FMCFriendsScreen::Key(int32 Vk, bool bShift, bool bCtrl)
{
	if (Confirm.bOpen) return Confirm.Key(Vk, bShift); if (Link.bOpen) return Link.Key(Vk, bShift); if (Options.bOpen) return Options.Typed(Vk, bShift, bCtrl); enum { Right = 1073741903, Left_, Down_, Up_ }; const bool bEnter = Vk == VkEnter || Vk == 40 || Vk == 88; const auto GoTo = [this](int32 T) { FPart P; P.Id = (EPart)(TabFriends + T); Press(P); return true; };
	if (bCtrl && Vk == VkTab) return GoTo(1 - Now); if (bCtrl && Vk >= '0' && Vk <= '9') return GoTo(Vk == '1' ? Friends : Requests); if (Vk == VkEsc || Vk == 41 || Vk == 1) { Quit(); return true; }
	if (FMCEditBox* B = Typed(); B && Vk != VkTab && Vk != Down_ && Vk != Up_)
	{
		if (bEnter && B == &Name) { if (Asks == EAsk::Ready && GMCSocial.State() == EMCFriendListState::Success) { MCSoundManager::PlayUi(); SendRequest(); } return true; } FString Clip; if (Vk == VkPaste) FPlatformApplicationMisc::ClipboardPaste(Clip); const FString Had = Clip; B->Key(bEnter ? VkEnter : Vk, bShift, bCtrl, Clip); if (Vk != VkPaste && Clip != Had) FPlatformApplicationMisc::ClipboardCopy(*Clip);
		if (B == &Name) NameChanged(); SetFilter(B == &Name ? Friends : Requests, B->Value); return true;
	}
	FMCFocusNav Nav; Nav.ScreenW = GuiW; Nav.ScreenH = GuiH; for (int32 I = 0; I < Parts.Num(); ++I) { const FPart& P = Parts[I]; if (P.Id == On && WhoOf(P) == OnWho) Nav.Focused = I; Nav.Items.Add({ P.X, P.Y, P.W, P.H, P.bWorks && !P.bLoads, I }); } bKeys = true;
	if (bEnter || Vk == 44) { if (const int32 I = Nav.PressSelection(); Parts.IsValidIndex(I)) { MCSoundManager::PlayUi(); Press(Parts[I]); } return true; } if (Vk == VkTab) Nav.Tab(!bShift); else if (Vk >= Right && Vk <= Up_) Nav.Arrow(3 - (Vk - Right)); else return false;
	if (!Parts.IsValidIndex(Nav.Focused)) { Stand(NoPart); return true; } const FPart P = Parts[Nav.Focused]; Stand(P.Id, WhoOf(P)); Show(P); return true;
}
