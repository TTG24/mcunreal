// MCRealmsMain.cpp: RealmsMainScreen.java (RMS), RealmsHeader.java, RealmsConfigureWorldScreen.java (RCW), RealmsNotificationsScreen.java (RNS) and the
// functions of MCRealms.h, through which the menu draws and drives the Realms screens. 26.4 is a release, so RMS.isSnapshot is always false: the rows for
// snapshot realms and the compatibility questions of RMS.play cannot come up and are left out.
#include "Gui/MCRealms.h"
#include "Gui/MCRealmsScreens.h"
#include "Entity/MCSkins.h"
#include "Framework/Application/SlateApplication.h"
#include "Gui/MCChat.h" // GMCBootState
#include "Gui/MCGameScreens.h"
#include "Gui/MCGuiDraw.h"
#include "Gui/MCMainMenu.h"
#include "Gui/MCNarrator.h"
#include "Gui/MCPanorama.h"
#include "Gui/MCTooltip.h"
#include "Gui/MCTooltipBox.h"
#include "MCUnreal.h"
#include "Net/MCAccount.h"
#include "Player/MCOptions.h"

static FRlmScreenPtr RlmM_Of(const TWeakPtr<FRlmNode>& S) { return StaticCastSharedPtr<FRlmScreen>(S.Pin()); }
static bool RlmM_InMenu() { return GMCBootState == EMCBootState::Menu; } // an answer that comes after the menu was left opens nothing
struct FRlmM_Tip // WidgetTooltipHolder of a row
{
	FMCRichText Text; double Start = 0; bool bShown = false;
	void Refresh(FRlmG& G, bool bHovered, bool bFocused, const FRlmRect& R)
	{
		if (!Text.Num()) return; const bool bKey = bFocused && Rlm_Keyboard(), bShow = bHovered || bKey; if (bShow && !bShown) Start = G.Now; bShown = bShow; if (!bShow) return; TArray<FMCRichText> Lines; MCGui_Split(Text, 170, Lines); G.Tip(Lines, !bHovered && bKey ? FRlmG::ETip::Widget : FRlmG::ETip::Menu, R, bFocused);
	}
};

// ================================ RealmsHeader.java ================================
struct FRlmM_NoteButton : FRlmIconButton // NotificationButton :92-139
{
	int32 Count = 0; FRlmM_NoteButton(const FMCRichText& T, const FString& InSprite, TFunction<void()> P, const FMCRichText& Tip) : FRlmIconButton(T, MoveTemp(P), EShow::Icon, InSprite, 14, 14, 20, 20) { Tooltip = Tip; }
	virtual void Contents(FRlmG& G) override
	{
		FRlmIconButton::Contents(G); static const TCHAR* const Icons[] = { TEXT("notification/1"), TEXT("notification/2"), TEXT("notification/3"), TEXT("notification/4"), TEXT("notification/5"), TEXT("notification/more") }; if (IsActive() && Count != 0) G.L.Sprite(Icons[FMath::Clamp(Count, 1, 6) - 1], GetX() + GetW() - 5, GetY() - 3, 8, 8);
	}
};
struct FRlmM_Header : FRlmHeader
{
	TWeakPtr<FRlmNode> Screen; TSharedRef<FRlmM_NoteButton> Invites, News; TSharedRef<FRlmButton> Join; FString Link;
	FRlmM_Header(TWeakPtr<FRlmNode> S, TFunction<void()> OpenJoin) : Screen(S),
		Invites(MakeShared<FRlmM_NoteButton>(Rlm_T(TEXT("mco.invites.title")), TEXT("icon/invite"), [S] { Rlm_SetScreen(RlmScr_PendingInvites(RlmM_Of(S), Rlm_T(TEXT("mco.invites.title")))); }, FMCRichText())),
		News(MakeShared<FRlmM_NoteButton>(Rlm_T(TEXT("mco.news")), TEXT("icon/news"), [this] { OpenNews(); }, Rlm_T(TEXT("mco.news")))), Join(Rlm_Button(Rlm_T(TEXT("mco.selectServer.joinRealm")), MoveTemp(OpenJoin))) {}
	virtual TSharedRef<FRlmNode> CreateLayout(TSharedRef<FRlmImage> Logo, int32 HeaderHeight, int32 Gap) override // :50-63
	{
		const int32 Side = (308 - Logo->GetW()) / 2; Join->SetW(FMath::Min(MCGui_Width(Join->Msg) + 16, Side)); const TSharedRef<FRlmLinear> Icons = Rlm_Row(Gap); Icons->Default.Middle(); Icons->Add(Invites); Icons->Add(News);
		const TSharedRef<FRlmLinear> All = Rlm_Row(); All->Default.Middle(); const TSharedRef<FRlmFrame> L = All->Add(MakeShared<FRlmFrame>(Side, HeaderHeight)); L->Add(Join, L->Cell().AlignX(0)); All->Add(Logo, All->Cell().AlignX(0.5f)); const TSharedRef<FRlmFrame> R = All->Add(MakeShared<FRlmFrame>(Side, HeaderHeight)); R->Add(Icons, R->Cell().AlignX(1)); return All;
	}
	virtual void SetPendingInvites(int32 N) override { Invites->Count = N; Invites->Tooltip = Rlm_T(N == 0 ? TEXT("mco.invites.nopending") : TEXT("mco.invites.pending")); }
	virtual void SetNews(const FString& InLink, bool bUnread) override { Link = InLink; News->Count = bUnread ? MAX_int32 : 0; }
	virtual void SetJoinActive(bool b) override { Join->bActive = b; }
	void OpenNews() { if (Link.IsEmpty()) return; const FString At = Link; if (News->Count != 0) { FMCRealmsStored D = MCRealmsStored_Read(); D.bUnreadNews = false; MCRealmsStored_Write(D); News->Count = 0; } FRlmConfirmLink::Now(RlmM_Of(Screen), At); } // :79-90
};
TSharedRef<FRlmHeader> Rlm_MakeHeader(TWeakPtr<FRlmNode> Screen, TFunction<void()> OpenJoinRealm) { return MakeShared<FRlmM_Header>(Screen, MoveTemp(OpenJoinRealm)); }

// ================================ RealmsMainScreen.java ================================
struct FRlmM_Main; static TArray<TWeakPtr<FRlmNode>> GRlmMMains; static bool GRlmMPinged = false;
struct FRlmM_Entry : FRlmEntry { FRlmM_Main* M; bool bServer = false; FString Message; explicit FRlmM_Entry(FRlmM_Main* InM) : M(InM) {} };
struct FRlmM_List : FRlmList // RealmSelectionList :1100-1165
{
	FRlmM_Main* M; explicit FRlmM_List(FRlmM_Main* InM, int32 InW, int32 InH) : FRlmList(true, InW, InH, 0, 36), M(InM) {} virtual int32 RowW() const override { return 300; } virtual void SetSelected(FRlmEntryPtr E) override; void Refresh();
};

struct FRlmM_Main : FRlmScreen
{
	enum class EState : uint8 { None, Loading, NoRealms, List }; FRlmScreenPtr Last; bool bToPdp, bTrial = false, bAsked = false; EState State = EState::None; TSharedPtr<FMCRealmsAvailability> Availability; TSharedPtr<FMCRealmsSubscriptionSet> Data; TSet<FGuid> HandledSeen; double NextInviteMs = 0;
	TSharedPtr<FRlmButton> Play, Back, Renew, Configure, Leave, AddRealm; TSharedPtr<FRlmM_List> List; TArray<FMCRealmsServerRef> Servers; FMCRealmsOnline Online; TArray<FMCRealmsNotification> Notes; TSharedPtr<FRlmHeader> Header; TSharedPtr<FRlmFrameLayout> Layout;
	TArray<TPair<FString, FGuid>> TipPlayers; // the players whose heads the mouse is on, this frame
	FRlmM_Main(bool bFromTitle) : FRlmScreen(Rlm_T(TEXT("menu.online"))), bToPdp(bFromTitle) { Availability = MCRealmsAvailability_Get(); }

	virtual void Init() override // :162-181
	{
		if (!Header) Header = Rlm_MakeHeader(AsShared(), [this] { OpenJoin(); }); Servers.Reset(); List = MakeShared<FRlmM_List>(this, W, H); Play = MakePlay(); Configure = Rlm_Button(Rlm_T(TEXT("mco.selectServer.configure")), [this] { ConfigureClicked(Selected()); }, 100); Renew = Rlm_Button(Rlm_T(TEXT("mco.selectServer.expiredRenew")), [this] { OnRenew(Selected()); }, 100);
		Leave = Rlm_Button(Rlm_T(TEXT("mco.selectServer.leave")), [this] { LeaveClicked(Selected()); }, 100); AddRealm = MakeAdd(); Back = Rlm_Button(Rlm_T(TEXT("gui.back")), [this] { OnClose(); }, 100); UpdateLayout(EState::Loading); UpdateButtons(); CheckAvailability();
	}
	virtual void Reposition() override { if (Layout) { List->UpdateSize(W, *Layout); Layout->Arrange(); } }
	virtual void OnClose() override { Rlm_SetScreen(Last); }
	virtual void Tick() override { CheckAvailability(); const TSharedPtr<FMCRealmsSubscriptionSet> D = Data; if (D) D->Tick(); }
	void CheckAvailability() // availability.thenAcceptAsync(.., screenExecutor) and Result.createErrorScreen (RealmsAvailability.java:73-83)
	{
		if (bAsked || !Availability->bDone || Rlm_Screen().Get() != this) return; bAsked = true; using ET = FMCRealmsAvailability::EType; switch (Availability->Type)
		{
		case ET::Success: InitData(); return;
		case ET::IncompatibleClient: Rlm_SetScreen(RlmScr_ClientOutdated(Last)); return;
		case ET::NeedsParentalConsent: Rlm_SetScreen(RlmScr_ParentalConsent(Last)); return;
		case ET::AuthenticationError: Rlm_SetScreen(RlmScr_Error(Rlm_T(TEXT("mco.error.invalid.session.title")), Rlm_T(TEXT("mco.error.invalid.session.message")), Last)); return;
		default: Rlm_SetScreen(RlmScr_Error(Availability->Fail, Last)); return;
		}
	}

	void UpdateLayout() { UpdateLayout(!Servers.Num() && !Notes.Num() ? EState::NoRealms : EState::List); }
	void UpdateLayout(EState S, bool bForce = false) // :212-223
	{
		if (!bForce && State == S) return; if (Layout) Layout->VisitWidgets([this](const TSharedRef<FRlmWidget>& N) { Remove(N); }); Layout = MakeLayout(S); State = S; AddAll(*Layout); Reposition();
	}
	TSharedRef<FRlmFrameLayout> MakeLayout(EState S) // createLayout :225-245, createFooter :262-288
	{
		const TSharedRef<FRlmFrameLayout> R = MakeShared<FRlmFrameLayout>(this); R->HeaderH = 44; R->Header->Add(Header->CreateLayout(Rlm_Logo(), 44, 4)); const TSharedRef<FRlmGrid> Foot = MakeShared<FRlmGrid>(); Foot->RowGap = Foot->ColGap = 4; FRlmRows Rows(Foot, 3);
		if (S == EState::List) for (const TSharedPtr<FRlmButton>& B : { Play, Configure, Renew, Leave }) Rows.Add(B.ToSharedRef()); Rows.Add(AddRealm.ToSharedRef()); Rows.Add(Back.ToSharedRef()); Foot->Arrange(); R->FooterH = Foot->GetH() + 22; R->Footer->Add(Foot);
		if (S == EState::Loading) R->Contents->Add(MakeShared<FRlmDots>(Rlm_T(TEXT("mco.selectServer.loading")))); else if (S == EState::List) R->Contents->Add(List.ToSharedRef());
		else // createNoRealmsContent :290-302
		{
			const TSharedRef<FRlmLinear> C = Rlm_Column(8); C->Default.Center(); C->Add(MakeShared<FRlmImage>(130, 64, TEXT("textures/gui/realms/no_realms.png"), false, 130, 64)); const TSharedRef<FRlmFocusText> T = C->Add(MakeShared<FRlmFocusText>(Rlm_T(TEXT("mco.selectServer.noRealms")), 4, 308)); T->bAlwaysBorder = false; T->Fill = FRlmFocusText::EFill::OnFocus; R->Contents->Add(C);
		}
		return R;
	}
	TSharedRef<FRlmButton> MakeAdd() { const TFunction<void()> P = [this] { Rlm_SetScreen(RlmScr_Pdp(Self(), bTrial, [Me = Self(), this] { OpenJoin(); })); }; if (bTrial) return MakeShared<FRlmRealmsButton>(Rlm_T(TEXT("mco.selectServer.freeTrial")), P, 100, 20); return Rlm_Button(Rlm_T(TEXT("mco.selectServer.purchase")), P, 100); }
	TSharedRef<FRlmButton> MakePlay() { const FMCRichText T = Rlm_T(TEXT("mco.selectServer.play")); const TFunction<void()> P = [this] { RlmMain_Play(Selected(), Self()); }; if (bTrial) return Rlm_Button(T, P, 100); return MakeShared<FRlmRealmsButton>(T, P, 100, 20); }
	void UpdateButtons() // updateButtonStates :304-329
	{
		if (!Back) return; const FMCRealmsServerRef S = Selected(); const bool bLoading = State == EState::Loading; AddRealm->bActive = !bLoading; Header->SetJoinActive(!bLoading); Play->bActive = S && S->PlayActive(); if (!Play->bActive && S && S->State == EMCRealmsState::Closed) Play->Tooltip = Rlm_T(TEXT("mco.play.button.realm.closed"));
		Renew->bActive = S && S->bExpired && S->IsOwn(); Leave->bActive = S && !S->IsOwn(); Configure->bActive = S && S->IsOwn() && S->State != EMCRealmsState::Uninitialized;
	}
	FMCRealmsServerRef Selected() const;

	void InitData() // initDataFetcher :353-405
	{
		FMCRealmsData& D = FMCRealmsData::Get(); const TSharedRef<FMCRealmsSubscriptionSet> R = MakeShared<FMCRealmsSubscriptionSet>(); Data = R;
		R->Subscribe<TArray<FMCRealmsServerRef>>(D.ServerList, [this](const TArray<FMCRealmsServerRef>& New)
		{
			const FRlmPtr Me = AsShared(); Servers = New; MCRealms_SortServers(Servers); RefreshAll(); OpenPdp(); TArray<int64> Own; for (const FMCRealmsServerRef& S : Servers) if (S->IsOwn() && !S->bExpired) Own.Add(S->Id); if (GRlmMPinged || !Own.Num()) return;
			GRlmMPinged = true; MCRealms_CallVoid([Own](FMCRealmsClient& C, FMCRealmsFail& F) { C.SendPingResults(MCRealms_PingAllRegions(C.IsLocal()), Own, F); }, [](FMCRealmsFail& F) { if (F) UE_LOG(LogMCUnreal, Warning, TEXT("REALMS: Could not send ping result to Realms: %s"), *F.Error.LogMessage()); }); // pingRegions :465
		});
		Call<TArray<FMCRealmsNotification>>([](FMCRealmsClient& C, FMCRealmsFail& F) { return C.GetNotifications(F); }, [Me = Self(), this](TArray<FMCRealmsNotification>& New)
		{
			Notes = New; for (const FMCRealmsNotification& N : New) if (N.Kind == FMCRealmsNotification::EKind::InfoPopup) if (const FRlmScreenPtr P = InfoPopup(N)) { if (RlmM_InMenu()) Rlm_SetScreen(P); MarkSeen(N); break; } if (Notes.Num() && State != EState::Loading) RefreshAll();
		});
		R->Subscribe<int32>(D.PendingInvites, [this](const int32& N) { Header->SetPendingInvites(N); const double Ms = MCRealms_NowMs(); if (N > 0 && Ms >= NextInviteMs) { NextInviteMs = Ms + 60000; GMCNarrator.SaySystemNow(MCRealms_Text(TEXT("mco.configure.world.invite.narration"), { FString::FromInt(N) })); } });
		R->Subscribe<bool>(D.Trial, [this](const bool& b) { if (bTrial == b) return; bTrial = b; AddRealm = MakeAdd(); Play = MakePlay(); UpdateLayout(State, true); UpdateButtons(); }); // setTrialAvailable :455
		R->Subscribe<FMCRealmsOnline>(D.OnlinePlayers, [this](const FMCRealmsOnline& O) { Online = O; });
		R->Subscribe<FString>(D.News, [this, &D](const FString& Link) { D.UpdateUnreadNews(Link); Header->SetNews(D.NewsLink, D.bUnreadNews); });
	}
	template <class T> static void Call(TFunction<T(FMCRealmsClient&, FMCRealmsFail&)> Work, TFunction<void(T&)> Done) // callRealmsClient :424-436: not only for the open screen
	{
		MCRealms_Call<T>(MoveTemp(Work), [Done = MoveTemp(Done)](T& V, FMCRealmsFail& F) { if (!F) Done(V); else { UE_LOG(LogMCUnreal, Error, TEXT("REALMS: Failed to execute call to Realms Service: %s"), *F.Error.LogMessage()); } });
	}
	void MarkSeen(const FMCRealmsNotification& N) // :407-422
	{
		if (N.bSeen || HandledSeen.Contains(N.Id)) return; Call<bool>([Id = N.Id](FMCRealmsClient& C, FMCRealmsFail& F) { C.NotificationsSeen({ Id }, F); return true; }, [Me = Self(), this, Id = N.Id](bool&) { HandledSeen.Add(Id); });
	}
	void Dismiss(const FGuid& Id) // :539-547
	{
		Call<bool>([Id](FMCRealmsClient& C, FMCRealmsFail& F) { C.NotificationsDismiss({ Id }, F); return true; }, [Me = Self(), this, Id](bool&) { Notes.RemoveAll([&Id](const FMCRealmsNotification& N) { return N.bDismissable && N.Id == Id; }); RefreshAll(); });
	}
	FRlmScreenPtr InfoPopup(const FMCRealmsNotification& N) // RealmsNotification.InfoPopup.buildScreen
	{
		if (!N.Title.Has()) { UE_LOG(LogMCUnreal, Warning, TEXT("REALMS: Realms info popup had title with no available translation: %s"), *N.Title.Key); return nullptr; } const FRlmScreenPtr Me = Self(); const TFunction<void()> Drop = [Me, this, Id = N.Id] { Dismiss(Id); };
		const TSharedRef<FRlmPopup> P = MakeShared<FRlmPopup>(Me, Rlm_Lit(N.Title.Text(FString()))); P->Image = N.Image; P->Image.RemoveFromStart(TEXT("minecraft:")); P->Message(Rlm_Lit(N.Message.Text(FString())));
		if (N.bUrlButton) P->Button(Rlm_Lit(N.ButtonText.Text(MCLang(TEXT("mco.notification.visitUrl.buttonText.default")))), [Me, Drop, Url = N.Url](FRlmPopup& B) { const FRlmScreenPtr Pop = B.Self(); Rlm_SetScreen(MakeShared<FRlmConfirmLink>([Me, Pop, Url](bool b) { if (b) { Rlm_OpenUri(Url); Rlm_SetScreen(Me); } else Rlm_SetScreen(Pop); }, Url, true)); Drop(); });
		P->Button(Rlm_T(TEXT("gui.ok")), [Drop](FRlmPopup& B) { B.OnClose(); Drop(); }); P->Closed = Drop; return P;
	}
	void RefreshAll() { List->Refresh(); UpdateLayout(); UpdateButtons(); } // refreshListAndLayout
	void OpenPdp() // openPdpIfNoRealms :444-453
	{
		if (!bToPdp) return; bToPdp = false; if (!Servers.Num() && Rlm_Screen().Get() == this) Rlm_SetScreen(RlmScr_Pdp(Last, bTrial, [Me = Self(), this] { OpenJoin(); }, [Me = Self()] { Rlm_SetScreen(Me); }));
	}
	void OnRenew(const FMCRealmsServerRef& S) // :491-503
	{
		if (!S) return; const FString Url = Rlm_ExtendUrl(S->SubscriptionId, MCAccount().Id, S->bExpiredTrial) + (S->SubscriptionId.IsEmpty() || S->bExpiredTrial ? TEXT("") : TEXT("&ref=expiredRealm")); Rlm_SetScreen(MakeShared<FRlmConfirmLink>([Me = Self(), Url](bool b) { if (b) Rlm_OpenUri(Url); else Rlm_SetScreen(Me); }, Url, true));
	}
	void ConfigureClicked(const FMCRealmsServerRef& S) { if (S && S->IsOwn()) Rlm_SetScreen(RlmScr_Configure(Self(), S->Id)); }
	void LeaveClicked(const FMCRealmsServerRef& S) { if (S && !S->IsOwn()) Rlm_SetScreen(RlmPopup_Info(Self(), Rlm_T(TEXT("mco.configure.world.leave.question.line1")), [Me = Self(), this, S](FRlmPopup&) { LeaveServer(S); })); }
	void LeaveServer(const FMCRealmsServerRef& S) // :522-537
	{
		const FRlmScreenPtr Me = Self(); MCRealms_CallVoid([Id = S->Id](FMCRealmsClient& C, FMCRealmsFail& F) { C.UninviteMyself(Id, F); }, [Me](FMCRealmsFail& F) { if (!F) { RlmMain_RefreshServerList(); return; } UE_LOG(LogMCUnreal, Error, TEXT("REALMS: Couldn't configure world: %s"), *F.Error.LogMessage()); if (RlmM_InMenu()) Rlm_SetScreen(RlmScr_Error(F, Me)); }); Rlm_SetScreen(Me);
	}
	void OpenJoin() { const FRlmScreenPtr Now = Rlm_Screen(); if (Now) Rlm_SetScreen(RlmScr_JoinWithCode(Now, [Me = Self(), this] { Rlm_SetScreen(Me); Reset(); })); } // openJoinRealmScreen :583
	void Reset() { if (List) List->SetSelected(nullptr); RlmMain_RefreshServerList(); } // resetScreen :549
	virtual FString Narration() override { const FString T = MCTextString(Title); return State == EState::Loading ? T + TEXT(". ") + MCLang(TEXT("mco.selectServer.loading")) : State == EState::NoRealms ? T + TEXT(". ") + MCLang(TEXT("mco.selectServer.noRealms")) : T; }
	virtual void Render(FRlmG& G) override
	{
		TipPlayers.Reset(); FRlmScreen::Render(G); if (FMCRealmsClient::Get()->IsLocal()) { const FMCRichText T = Rlm_Lit(TEXT("LOCAL!")); MCGui_Splash(G.L, T, W / 2 - 25, 20, -UE_DOUBLE_PI / 9, 1.5, -8388737, false); } // extractEnvironment :700
		if (!TipPlayers.Num() || G.bTip) return; int32 TW = 0; for (const TPair<FString, FGuid>& P : TipPlayers) TW = FMath::Max(TW, MCGui_Width(Rlm_Lit(P.Key))); const FMCRichText Head = Rlm_T(TEXT("mco.onlinePlayers")); TW = FMath::Max(TW + 16, MCGui_Width(Head)); const int32 TH = 10 + TipPlayers.Num() * 12 + 2; int32 X0 = 0, Y0 = 0; // ClientActivePlayersTooltip.java
		MCTooltip_PositionDefault(G.GuiW, G.GuiH, G.Mx, G.My, TW, TH, X0, Y0); G.L.Sprite(TEXT("tooltip/background"), X0 - 12, Y0 - 12, TW + 24, TH + 24); G.L.Sprite(TEXT("tooltip/frame"), X0 - 12, Y0 - 12, TW + 24, TH + 24); G.L.String(Head, X0, Y0, -1); Y0 += 12;
		for (int32 i = 0; i < TipPlayers.Num(); ++i) { const int32 At = Y0 + 2 + i * 12; Rlm_PlayerFace(G, X0 + 2, At, 10, TipPlayers[i].Value); G.L.String(Rlm_Lit(TipPlayers[i].Key), X0 + 14, At + 2, -1); }
	}
};

struct FRlmM_Server : FRlmM_Entry // ServerEntry :1171-1314, Entry :805-955
{
	FMCRealmsServerRef S; FRlmM_Tip Tip;
	FRlmM_Server(FRlmM_Main* InM, FMCRealmsServerRef InS) : FRlmM_Entry(InM), S(InS) { bServer = true; if (!S->IsOwn() && S->NeedsDowngrade()) Tip.Text = Rlm_T(TEXT("mco.snapshot.friendsRealm.downgrade"), { S->ActiveVersion }); }
	bool New() const { return S->State == EMCRealmsState::Uninitialized; }
	void Status(FRlmG& G, const TCHAR* Sprite, const FMCRichText& Text) const { const int32 X0 = CRight() - 17, Y0 = CY() + 2; G.L.Sprite(Sprite, X0, Y0, 10, 28); if (List->MouseOver(G.MouseX(), G.MouseY()) && G.MouseX() >= X0 && G.MouseX() <= X0 + 10 && G.MouseY() >= Y0 && G.MouseY() <= Y0 + 28) G.Tip({ Text }); } // :839
	void StatusLights(FRlmG& G) const // :811
	{
		if (S->bExpired) Status(G, TEXT("realm_status/expired"), Rlm_T(TEXT("mco.selectServer.expired"))); else if (S->State == EMCRealmsState::Closed) Status(G, TEXT("realm_status/closed"), Rlm_T(TEXT("mco.selectServer.closed")));
		else if (S->IsOwn() && S->DaysLeft < 7) Status(G, TEXT("realm_status/expires_soon"), S->DaysLeft <= 0 ? Rlm_T(TEXT("mco.selectServer.expires.soon")) : S->DaysLeft == 1 ? Rlm_T(TEXT("mco.selectServer.expires.day")) : Rlm_T(TEXT("mco.selectServer.expires.days"), { FString::FromInt(S->DaysLeft) }));
		else if (S->State == EMCRealmsState::Open) Status(G, TEXT("realm_status/open"), Rlm_T(TEXT("mco.selectServer.open")));
	}
	static void Clamped(FRlmG& G, const FString& T, int32 X0, int32 Y0, int32 MaxX, int32 Color) // :896
	{
		const int32 Room = MaxX - X0; const FMCRichText R = Rlm_Lit(T); if (MCGui_Width(R) > Room) G.L.String(Rlm_Lit(MCTextString(MCGui_Head(R, Room - MCGui_Width(Rlm_Lit(TEXT("... "))))) + TEXT("...")), X0, Y0, Color); else G.L.String(R, X0, Y0, Color);
	}
	bool Players(FRlmG& G) const // extractOnlinePlayers :1216
	{
		const TArray<FGuid>* P = M->Online.Find(S->Id); const int32 N = P ? P->Num() : 0; if (N <= 0) return false; const int32 End = CRight() - 21, Y0 = CBottom() - 11, From = End - (9 * N + 3 * (N - 1)); for (int32 i = 0; i < N; ++i) Rlm_PlayerFace(G, From + 12 * i, Y0, 9, (*P)[i]);
		if (G.MouseX() < From || G.MouseX() > End || G.MouseY() < Y0 || G.MouseY() > Y0 + 9) return false; for (const FGuid& Id : *P) { const FMCRealmsPlayer* K = S->Players.FindByPredicate([&Id](const FMCRealmsPlayer& Q) { return Q.Id == Id; }); FMCProfile Pr; Pr.Id = Id; Pr.bId = true; const FString Looked = MCSkin_ProfileName(Pr); M->TipPlayers.Emplace(!Looked.IsEmpty() ? Looked : K ? K->Name : FString(), Id); } return true;
	}
	virtual void Draw(FRlmG& G, bool bHovered) override // extractContent :1190
	{
		if (New()) { G.L.Sprite(TEXT("icon/new_realm"), CX() - 5, CYMid() - 10, 40, 20); G.L.String(Rlm_T(TEXT("mco.selectServer.uninitialized")), CX() + 38, CYMid() - 4, -8388737); return; }
		Rlm_PlayerFace(G, CX(), CY(), 32, S->OwnerId); const int32 TX = CX() + 38, Y1 = CY() + 1, Y2 = Y1 + 11, Y3 = Y1 + 22; const FMCRichText V = Rlm_VersionText(S->ActiveVersion, S->IsCompatible()); const int32 VX = CRight() - MCGui_Width(V) - 20;
		if (S->bName) Clamped(G, S->Name, TX, Y1, VX, -1); if (V.Num() && !S->IsMinigame()) G.L.String(V, VX, Y1, -8355712);
		if (S->IsMinigame() && !S->MinigameName.IsEmpty()) G.L.String(Rlm_Color(MCNarrate_Rich(TEXT("mco.selectServer.minigameName"), { Rlm_Color(Rlm_Lit(S->MinigameName), 0xAAAAAA) }), -171), TX, Y2, -1); // extractSecondLine :863
		else
		{
			int32 GX = CX(); if (S->GameMode >= 0 && S->GameMode < 4) { const FMCRichText T = Rlm_GameModeText(S->GameMode, S->bHardcore); GX = CRight() - MCGui_Width(T) - 20; G.L.String(T, GX, Y2, -8355712); } if (S->bHardcore) { GX -= 10; G.L.Sprite(TEXT("hud/heart/hardcore_full"), GX, Y2, 8, 8); } Clamped(G, S->Motd, TX, Y2, GX, -8355712); // extractGameMode :918
		}
		if (!S->IsOwn()) G.L.String(Rlm_Lit(S->Owner), TX, Y3, -8355712); else if (S->bExpired) G.L.String(Rlm_T(S->bExpiredTrial ? TEXT("mco.selectServer.expiredTrial") : TEXT("mco.selectServer.expiredList")), TX, Y3, -2142128);
		StatusLights(G); if (!Players(G)) Tip.Refresh(G, bHovered, IsFocused(), { CX(), CY(), CW(), CH() });
	}
	void PlayRealm() { const FMCRealmsServerRef K = S; const FRlmScreenPtr Main = M->Self(); Rlm_Click(); RlmMain_Play(K, Main); } void Create() { const FMCRealmsServerRef K = S; const FRlmScreenPtr Main = M->Self(); Rlm_Click(); Rlm_SetScreen(RlmScr_CreateRealm(Main, K, K->IsSnapshot())); }
	virtual bool MouseClicked(const FRlmMouse& Mo, bool bDouble) override { if (Mo.Button != 0) return false; if (New()) Create(); else if (S->PlayActive() && bDouble && IsFocused()) PlayRealm(); return true; }
	virtual bool KeyPressed(const FRlmKey& K) override { if (K.Selection()) { if (New()) { Create(); return true; } if (S->PlayActive()) { PlayRealm(); return true; } } return FRlmM_Entry::KeyPressed(K); }
	virtual FString Narration() override { return New() ? MCNarrate_Text(TEXT("gui.narrate.button"), { MCLang(TEXT("mco.selectServer.uninitialized")) }) : MCNarrate_Text(TEXT("narrator.select"), { S->bName ? S->Name : FString(TEXT("unknown server")) }); }
};

struct FRlmM_LinkButton : FRlmButton { TFunction<bool()> Lit; using FRlmButton::FRlmButton; virtual void Contents(FRlmG& G) override { G.L.Sprite(MCButtonSprite(bActive, Highlighted() || (Lit && Lit())), GetX(), GetY(), GetW(), GetH()); MCScrollingLabelOverContents(G.L, Label(), GetX(), GetY(), GetW(), GetH(), 2, G.Now); } }; // setOverrideRenderHighlightedSprite
struct FRlmM_Note : FRlmM_Entry // NotificationMessageEntry :963-1063
{
	TSharedRef<FRlmGrid> Grid = MakeShared<FRlmGrid>(); TSharedPtr<FRlmFrame> Frame; TSharedPtr<FRlmText> Text; TSharedPtr<FRlmButton> Cross; TSharedPtr<FRlmM_LinkButton> Open; TArray<TSharedRef<FRlmWidget>> All; int32 LastW = -1;
	FRlmM_Note(FRlmM_Main* InM, int32 TextH, const FString& T, const FMCRealmsNotification& N) : FRlmM_Entry(InM)
	{
		Message = T; FRlmCell C; Grid->Add(MakeShared<FRlmImage>(20, 20, TEXT("icon/info"), true), 0, 0, FRlmCell(C).PadLeft(7).PadTop(7)); Grid->Add(MakeShared<FRlmSpacer>(40, 0), 0, 0); Frame = Grid->Add(MakeShared<FRlmFrame>(0, TextH), 0, 1, FRlmCell(C).PadTop(7)); Text = Frame->Add(MakeShared<FRlmText>(Rlm_Lit(T), MAX_int32, true), Frame->Cell().Align(0.5f, 0)); Grid->Add(MakeShared<FRlmSpacer>(40, 0), 0, 2);
		if (N.bDismissable) { Cross = Grid->Add(MakeShared<FRlmImageButton>(14, 14, TEXT("widget/cross_button"), TEXT("widget/cross_button_highlighted"), [InM, Id = N.Id] { InM->Dismiss(Id); }), 0, 2, FRlmCell(C).AlignX(1).PadTop(7).PadRight(7)); Cross->Tooltip = Rlm_T(TEXT("mco.notification.dismiss")); }
		Open = Grid->Add(MakeShared<FRlmM_LinkButton>(Rlm_Lit(N.ButtonText.Text(MCLang(TEXT("mco.notification.visitUrl.buttonText.default")))), [InM, Url = N.Url] { FRlmConfirmLink::Now(InM->Self(), Url); }), 1, 1, FRlmCell(C).Center().Pad(4)); Open->Lit = [this] { return IsFocused() && Rlm_Keyboard(); }; Grid->VisitWidgets([this](const TSharedRef<FRlmWidget>& K) { All.Add(K); });
	}
	virtual bool KeyPressed(const FRlmKey& K) override { const FRlmPtr Me = AsShared(); return Open->KeyPressed(K) || (Cross && Cross->KeyPressed(K)) || FRlmM_Entry::KeyPressed(K); }
	virtual void Draw(FRlmG& G, bool) override { Grid->SetPos(CX(), CY()); if (LastW != W) { Frame->MinW = W - 80; Text->SetMaxW(W - 80); Grid->Arrange(); LastW = W; } for (const TSharedRef<FRlmWidget>& K : All) K->Render(G); }
	virtual bool MouseClicked(const FRlmMouse& Mo, bool bDouble) override { const FRlmPtr Me = AsShared(); return (Cross && Cross->MouseClicked(Mo, bDouble)) || Open->MouseClicked(Mo, bDouble) || FRlmM_Entry::MouseClicked(Mo, bDouble); }
	virtual FString Narration() override { return Message; } virtual TArray<FRlmPtr> Parts() override { TArray<FRlmPtr> R; for (const TSharedRef<FRlmWidget>& K : All) R.Add(K); return R; }
};

void FRlmM_List::SetSelected(FRlmEntryPtr E) { FRlmList::SetSelected(E); M->UpdateButtons(); }
void FRlmM_List::Refresh() // refreshEntries :1115
{
	const TSharedPtr<FRlmM_Entry> Was = StaticCastSharedPtr<FRlmM_Entry>(Selected); ClearEntries();
	for (const FMCRealmsNotification& N : M->Notes) if (N.Kind == FMCRealmsNotification::EKind::VisitUrl) { const FString T = N.Message.Text(MCLang(TEXT("mco.notification.visitUrl.message.default"))); const int32 TH = FRlmLines::Make(Rlm_Lit(T), RowW() - 80).Lines.Num() * 9; const TSharedRef<FRlmM_Note> E = MakeShared<FRlmM_Note>(M, TH, T, N); AddEntry(E, 38 + TH); if (Was && !Was->bServer && Was->Message == T) SetSelected(E); M->MarkSeen(N); break; }
	for (const FMCRealmsServerRef& S : M->Servers) { const TSharedRef<FRlmM_Server> E = MakeShared<FRlmM_Server>(M, S); AddEntry(E); if (Was && Was->bServer && static_cast<FRlmM_Server*>(Was.Get())->S->Id == S->Id) SetSelected(E); }
}
FMCRealmsServerRef FRlmM_Main::Selected() const { const FRlmM_Entry* E = List ? static_cast<FRlmM_Entry*>(List->Selected.Get()) : nullptr; return E && E->bServer ? static_cast<const FRlmM_Server*>(E)->S : nullptr; }

static FRlmScreenPtr RlmM_NewMain(bool bFromTitle) { const TSharedRef<FRlmM_Main> S = MakeShared<FRlmM_Main>(bFromTitle); GRlmMMains.RemoveAll([](const TWeakPtr<FRlmNode>& K) { return !K.IsValid(); }); GRlmMMains.Add(S); return S; }
FRlmScreenPtr RlmScr_Main() { return RlmM_NewMain(false); }
void RlmMain_ResetScreen(const FRlmScreenPtr& Main) { if (Main && GRlmMMains.ContainsByPredicate([&Main](const TWeakPtr<FRlmNode>& K) { return K.Pin() == Main; })) static_cast<FRlmM_Main*>(Main.Get())->Reset(); }
void RlmMain_RefreshPendingInvites() { FMCRealmsData::Get().PendingInvites.Reset(); }
void RlmMain_RefreshServerList() { FMCRealmsData::Get().ServerList.Reset(); }
void RlmMain_Play(FMCRealmsServerRef Server, FRlmScreenPtr Cancel, bool) { if (Server) Rlm_SetScreen(RlmScr_LongTask(Cancel, { RlmTask_ServerDetails(Cancel, Server) })); } // play :597

// ================================ RealmsConfigureWorldScreen.java ================================
struct FRlmM_Configure; static TArray<TWeakPtr<FRlmNode>> GRlmMConfigures;
struct FRlmM_Configure : FRlmConfigure
{
	bool bRegions = false, bSub = false, bTier = false, bChanged = false; TArray<FMCRealmsRegionData> Regions; FMCRealmsSubscription Sub; FMCRealmsTier Tier; FMCRealmsClientRef Client = FMCRealmsClient::Get();
	FRlmTabManager Tabs; TSharedPtr<FRlmButton> Play; TSharedPtr<FRlmTabBar> Bar; TArray<TSharedPtr<FRlmConfigTab>> Real; TSharedPtr<FRlmFrameLayout> Layout; FRlmM_Configure() : FRlmConfigure(FMCRichText()) {}
	static TSharedRef<FRlmM_Configure> Make(FRlmScreenPtr Main, int64 Id) { const TSharedRef<FRlmM_Configure> S = MakeShared<FRlmM_Configure>(); S->LastScreen = Main; S->ServerId = Id; S->Layout = MakeShared<FRlmFrameLayout>(&S.Get()); GRlmMConfigures.RemoveAll([](const TWeakPtr<FRlmNode>& K) { return !K.IsValid(); }); GRlmMConfigures.Add(S); return S; }

	FRlmConfigTab* RealTab(const FRlmTabPtr& T) const { for (const TSharedPtr<FRlmConfigTab>& R : Real) if (T && R == T) return R.Get(); return nullptr; }
	virtual void Init() override // :85-127
	{
		if (!Server) FetchServerData(ServerId); if (!bRegions) FetchRegions(); if (!bSub) FetchSubscription(); if (!bTier) FetchTier(); Layout->Clear(); Real.Reset(); Tabs.Current = nullptr;
		Tabs.AddWidget = [this](const TSharedRef<FRlmWidget>& N) { Add(N); }; Tabs.RemoveWidget = [this](const TSharedRef<FRlmWidget>& N) { Remove(N); }; Tabs.OnSelected = [this](FRlmTabPtr T) { if (FRlmConfigTab* R = RealTab(T)) if (Server) R->OnSelected(Server); }; Tabs.OnDeselected = [this](FRlmTabPtr T) { if (FRlmConfigTab* R = RealTab(T)) if (Server) R->OnDeselected(Server); };
		const FMCRichText Loading = Rlm_T(TEXT("mco.configure.world.loading")); TArray<FRlmTabPtr> Wait; for (int32 i = 0; i < 4; ++i) Wait.Add(MakeShared<FRlmLoadingTab>(TabTitle(i), Loading)); Bar = MakeShared<FRlmTabBar>(&Tabs, W, Wait); Bar->Buttons[3]->bActive = false; Add(Bar.ToSharedRef());
		const TSharedRef<FRlmLinear> Foot = Layout->Footer->Add(Rlm_Row(8)); Play = Foot->Add(MakeShared<FRlmRealmsButton>(Rlm_T(TEXT("mco.selectServer.play")), [this] { const FRlmScreenPtr Me = Self(); const FMCRealmsServerRef S = Server; OnClose(); RlmMain_Play(S, Me); }, 150, 20)); Play->bActive = false; Foot->Add(Rlm_Button(Rlm_T(TEXT("gui.back")), [this] { OnClose(); }));
		Layout->VisitWidgets([this](const TSharedRef<FRlmWidget>& N) { N->TabGroup = 1; Add(N); }); Bar->Select(0, false); Reposition(); if (Server && bRegions && bSub) Fetched();
	}
	static FMCRichText TabTitle(int32 i) { static const TCHAR* const K[] = { TEXT("mco.configure.worlds.title"), TEXT("mco.configure.world.players.title"), TEXT("mco.configure.world.subscription.tab"), TEXT("mco.configure.world.settings.title") }; return Rlm_T(K[i]); }
	virtual int32 ContentHeight() const override { return Layout->ContentH(); } virtual int32 HeaderHeight() const override { return Layout->HeaderH; }
	virtual void Reposition() override { if (!Bar) return; Bar->ArrangeBar(W); const FRlmRect B = Bar->Rect(); const int32 Top = B.Y + B.H; Tabs.SetArea({ 0, Top, W, H - Layout->FooterH - Top }); Layout->HeaderH = Top; Layout->Arrange(); } // :158
	void UpdateButtons() { if (!Server || !Play) return; Play->bActive = Server->PlayActive(); if (!Play->bActive && Server->State == EMCRealmsState::Closed) Play->Tooltip = Rlm_T(TEXT("mco.play.button.realm.closed")); }
	virtual void Render(FRlmG& G) override { FRlmScreen::Render(G); G.L.Texture(TEXT("textures/gui/footer_separator.png"), 0, H - Layout->FooterH - 2, 0, 0, W, 2, 32, 2); }
	virtual bool KeyPressed(const FRlmKey& K) override { const FRlmPtr Me = AsShared(); const TSharedPtr<FRlmTabBar> B = Bar; return (B && B->KeyPressed(K)) || FRlmScreen::KeyPressed(K); }
	virtual void Background(FRlmG& G) override { MCPanorama_Draw(G.L, W, H); G.L.Blur(W, H); const int32 T = Layout->HeaderH; G.L.Texture(TEXT("textures/gui/tab_header_background.png"), 0, 0, 0, 0, W, T, 16, 16); G.L.Texture(TEXT("textures/gui/menu_background.png"), 0, T, 0, 0, W, H, 32, 32); } // extractMenuBackground :190
	virtual void OnClose() override { const FRlmPtr Me = AsShared(); if (FRlmConfigTab* T = RealTab(Tabs.Current)) if (Server) T->OnDeselected(Server); Rlm_SetScreen(LastScreen); if (bChanged) RlmMain_ResetScreen(LastScreen); } // :196
	void DropTabs() { Real.Reset(); Tabs.Current = nullptr; Bar = nullptr; ClearFocus(); ClearWidgets(); bInit = false; } // nobody can come back to this screen: its tabs hold it and it holds them

	template <class T> void Fetch(const TCHAR* What, TFunction<T(FMCRealmsClient&, FMCRealmsFail&)> Work, TFunction<void(T&)> Done, bool bOnlyHere = false) // RealmsUtil.supplyAsync + openScreenAndLogOnFailure
	{
		MCRealms_Call<T>(MoveTemp(Work), [Me = Self(), this, What, bOnlyHere, Done = MoveTemp(Done)](T& V, FMCRealmsFail& F) { if (!F) { Done(V); return; } UE_LOG(LogMCUnreal, Error, TEXT("REALMS: %s: %s"), What, *F.Error.LogMessage()); if (RlmM_InMenu() && (!bOnlyHere || RlmMain_AsConfigure(Rlm_Screen()))) Rlm_SetScreen(RlmScr_Error(F, LastScreen)); });
	}
	void FetchRegions() { Fetch<TArray<FMCRealmsRegionData>>(TEXT("Couldn't get realms region data"), [](FMCRealmsClient& C, FMCRealmsFail& F) { return C.GetPreferredRegions(F); }, [this](TArray<FMCRealmsRegionData>& R) { Regions = R; bRegions = true; Fetched(); }); }
	virtual void FetchServerData(int64 Realm) override { Fetch<FMCRealmsServerRef>(TEXT("Couldn't get own world"), [Realm](FMCRealmsClient& C, FMCRealmsFail& F) { return C.GetOwnRealm(Realm, F); }, [this](FMCRealmsServerRef& S) { Server = S; Fetched(); }); }
	void FetchSubscription() { Fetch<FMCRealmsSubscription>(TEXT("Couldn't get subscription"), [Id = ServerId](FMCRealmsClient& C, FMCRealmsFail& F) { return C.SubscriptionFor(Id, F); }, [this](FMCRealmsSubscription& S) { Sub = S; bSub = true; Fetched(); }, true); }
	void FetchTier() { Fetch<FMCRealmsTier>(TEXT("Couldn't get Realm tier configuration"), [Id = ServerId](FMCRealmsClient& C, FMCRealmsFail& F) { return C.GetTier(Id, F); }, [this](FMCRealmsTier& T) { Tier = T; bTier = true; Fetched(); }); }
	void Fetched() // onRealmsDataFetched :252-294
	{
		if (!Server || !bRegions || !bSub || !bTier) return; const FRlmConfigureRef Me = StaticCastSharedRef<FRlmConfigure>(AsShared()); TArray<FMCRealmsRegionData> Quality; for (const FMCRealmsRegionData& R : Regions) if (R.Region && FCString::Strcmp(R.Region->Name, TEXT("INVALID_REGION")) != 0) { FMCRealmsRegionData* Had = Quality.FindByPredicate([&R](const FMCRealmsRegionData& Q) { return Q.Region == R.Region; }); if (Had) Had->Quality = R.Quality; else Quality.Add(R); }
		const int32 At = Bar ? Bar->CurrentIndex() : -1; if (Bar) Remove(Bar); TArray<TSharedPtr<FRlmConfigTab>> New; New.Add(RlmTab_Worlds(Me, Server)); New.Add(RlmTab_Players(Me, Server)); New.Add(RlmTab_Subscription(Me, Server, Sub)); New.Add(RlmTab_Settings(Me, Server, &Tier, Quality));
		TArray<FRlmTabPtr> All; for (int32 i = 0; i < 4; ++i) { New[i]->Title = TabTitle(i); All.Add(New[i]); } Bar = MakeShared<FRlmTabBar>(&Tabs, W, All); Add(Bar.ToSharedRef()); SetFocusedKid(Bar); const TArray<TSharedPtr<FRlmConfigTab>> Old = Real; Real.Append(New); if (At != -1) Bar->Select(At, false); Real = New;
		Bar->Buttons[3]->bActive = !Server->bExpired; Bar->Buttons[3]->Tooltip = Server->bExpired ? Rlm_T(TEXT("mco.configure.world.settings.expired")) : FMCRichText(); UpdateButtons(); Reposition();
	}

	virtual void SaveSlotSettings(const FMCRealmsSlot& In) override // :296-321; the request is made while the game waits, as in Java
	{
		const FRlmScreenPtr Me = Self(); FMCRealmsSlot New = In; const FMCRealmsSlot Old = Server->Slot(Server->ActiveSlot); New.Options.TemplateId = Old.Options.TemplateId; New.Options.TemplateImage = Old.Options.TemplateImage; New.Options.bTemplateImage = Old.Options.bTemplateImage; FMCRealmsFail F;
		if (Server->ActiveSlot != New.SlotId) F.Set(FMCRealmsError::Custom(500, TEXT("mco.errorMessage.realmsService.configurationError"))); else FMCRealmsClient::Get()->UpdateSlot(Server->Id, New.SlotId, New.Options, New.Settings, F);
		if (F) { UE_LOG(LogMCUnreal, Error, TEXT("REALMS: Couldn't save slot settings: %s"), *F.Error.LogMessage()); Rlm_SetScreen(RlmScr_Error(F, Me)); return; }
		Server->Slots.Add(Server->ActiveSlot, New); if (New.Options.GameMode != Old.Options.GameMode || New.IsHardcore() != Old.IsHardcore()) RlmMain_RefreshServerList(); StateChanged(); Rlm_SetScreen(Me);
	}
	virtual bool SaveSettings(const FString& Name, const FString& Desc, const FMCRealmsRegionPref& Pref, const int32* RenderDistance, const int32* SimulationDistance) override // :323-378
	{
		const FRlmScreenPtr Me = Self(); const FString D = Desc.TrimStartAndEnd().IsEmpty() ? FString() : Desc, N = Name.TrimStartAndEnd().IsEmpty() ? FString() : Name; FMCRealmsRegionPref P = Pref; if (P.Preference != 2) P.Region = nullptr;
		const bool bConfig = !Server->bName || !N.Equals(Server->Name, ESearchCase::CaseSensitive) || !D.Equals(Server->Motd, ESearchCase::CaseSensitive) || !(P == Server->RegionPref); if (!bConfig && !RenderDistance && !SimulationDistance) return true;
		const FMCRealmsClientRef C = FMCRealmsClient::Get(); FMCRealmsFail F; if (bConfig) { const FMCRealmsSlot S = Server->Slot(Server->ActiveSlot); C->UpdateConfiguration(Server->Id, N, D, P, S.SlotId, S.Options, S.Settings, F); }
		if (!F && RenderDistance) C->UpdateRenderDistance(Server->Id, *RenderDistance, F); if (!F && SimulationDistance) C->UpdateSimulationDistance(Server->Id, *SimulationDistance, F);
		if (F) { UE_LOG(LogMCUnreal, Error, TEXT("REALMS: Couldn't save settings: %s"), *F.Error.LogMessage()); Rlm_SetScreen(RlmScr_Error(F, Me)); return false; }
		if (bConfig) { Server->RegionPref = P; Server->Name = Name; Server->bName = true; Server->Motd = D; } StateChanged(); Rlm_SetScreen(Me); return true;
	}
	virtual void OpenTheWorld(bool bJoin) override { const FRlmScreenPtr Known = NewScreenWithKnownData(Server); Rlm_SetScreen(RlmScr_LongTask(NewScreen(), { RlmTask_Open(Server, Known, bJoin) })); }
	virtual void CloseTheWorld() override { const FRlmScreenPtr Known = NewScreenWithKnownData(Server); Rlm_SetScreen(RlmScr_LongTask(NewScreen(), { RlmTask_Close(Server, Known) })); }
	virtual void StateChanged() override { bChanged = true; const TArray<TSharedPtr<FRlmConfigTab>> A = Real; for (const TSharedPtr<FRlmConfigTab>& T : A) T->UpdateData(Server); } // :392
	virtual bool InvitePlayer(int64 Realm, const FString& Name) override // :403; RealmsInviteScreen calls it on a worker thread, so what it changes is posted and is done before the caller's own answer
	{
		FMCRealmsFail F; const TArray<FMCRealmsPlayer> Players = Client->Invite(Realm, Name, F); FMCRealmsServerRef Fresh; if (!F && !Server) Fresh = Client->GetOwnRealm(Realm, F); if (F) { UE_LOG(LogMCUnreal, Error, TEXT("REALMS: Couldn't invite user: %s"), *F.Error.LogMessage()); return false; }
		const TFunction<void()> Set = [Me = Self(), this, Players, Fresh] { if (Server) Server->Players = Players; else Server = Fresh; StateChanged(); }; if (IsInGameThread()) Set(); else MCRealms_Post([Set] { Set(); }); return true;
	}
	virtual TSharedRef<FRlmConfigure> NewScreen() override { const TSharedRef<FRlmM_Configure> S = Make(LastScreen, ServerId); S->bChanged = bChanged; return S; }
	virtual TSharedRef<FRlmConfigure> NewScreenWithKnownData(FMCRealmsServerRef K) override { const TSharedRef<FRlmM_Configure> S = Make(LastScreen, ServerId); S->Server = K; S->Regions = Regions; S->bRegions = bRegions; S->bChanged = bChanged; return S; }
};
FRlmConfigureRef RlmScr_Configure(FRlmScreenPtr Main, int64 ServerId) { return FRlmM_Configure::Make(Main, ServerId); }
FRlmConfigure* RlmMain_AsConfigure(const FRlmScreenPtr& S) { return S && GRlmMConfigures.ContainsByPredicate([&S](const TWeakPtr<FRlmNode>& K) { return K.Pin() == S; }) ? static_cast<FRlmConfigure*>(S.Get()) : nullptr; }

// ================================ RealmsNotificationsScreen.java ================================
static struct FRlmM_Icons { TSharedPtr<FMCRealmsAvailability> Valid; TSharedPtr<FMCRealmsSubscriptionSet> Data; int32 Config = 0, Invites = 0; bool bNew = true, bTrial = false, bNews = false, bUnseen = false; int64 DrawnAt = -10, TickedAt = -1; } GRlmMIcons; static int64 GRlmMTick = 0; // Config: 0 none, 1 onlyNotifications, 2 showAll
static void RlmM_IconsTick(bool bAppeared) // added, init, tick :62-98
{
	FRlmM_Icons& I = GRlmMIcons; FMCRealmsData& D = FMCRealmsData::Get(); if (I.bNew) { I.bNew = false; I.Valid = MCRealmsAvailability_Get(); I.Data = nullptr; I.Config = 0; I.Invites = 0; } if (bAppeared) { D.Notifications.Reset(); if (I.Data) I.Data->ForceUpdate(); }
	const int32 Want = !I.Valid->bDone || I.Valid->Type != FMCRealmsAvailability::EType::Success ? 0 : GMCOptions.Get(TEXT("realmsNotifications")) != 0 ? 2 : 1;
	if (Want != I.Config)
	{
		I.Config = Want; I.Data = nullptr; if (Want) { const TSharedRef<FMCRealmsSubscriptionSet> S = MakeShared<FMCRealmsSubscriptionSet>(); I.Data = S; if (Want == 2) { S->Subscribe<int32>(D.PendingInvites, [](const int32& N) { GRlmMIcons.Invites = N; }); S->Subscribe<bool>(D.Trial, [](const bool& b) { GRlmMIcons.bTrial = b; }); S->Subscribe<FString>(D.News, [&D](const FString& L) { D.UpdateUnreadNews(L); GRlmMIcons.bNews = D.bUnreadNews; }); }
		S->Subscribe<TArray<FMCRealmsNotification>>(D.Notifications, [](const TArray<FMCRealmsNotification>& A) { GRlmMIcons.bUnseen = A.ContainsByPredicate([](const FMCRealmsNotification& N) { return !N.bSeen; }); }); }
	}
	if (const TSharedPtr<FMCRealmsSubscriptionSet> S = I.Data) S->Tick();
}
void MCRealms_DrawTitleIcons(FMCGuiList& L, int32 GuiW, int32 GuiH, double) // extractIcons :120-147
{
	FRlmM_Icons& I = GRlmMIcons; const bool bAppeared = GRlmMTick - I.DrawnAt > 4; I.DrawnAt = GRlmMTick; if (I.TickedAt != GRlmMTick || bAppeared) { I.TickedAt = GRlmMTick; RlmM_IconsTick(bAppeared); } if (!I.Valid || !I.Valid->bDone || I.Valid->Type != FMCRealmsAvailability::EType::Success) return;
	const int32 Y = GuiH / 4 + 98; int32 R = GuiW / 2 + 97; if (I.bUnseen) { L.Sprite(TEXT("icon/unseen_notification"), R - 12, Y + 3, 10, 10); R -= 16; } if (I.Config != 2) return;
	if (I.bNews) { L.Sprite(TEXT("icon/news"), R - 14, Y + 1, 14, 14); R -= 16; } if (I.Invites) { L.Sprite(TEXT("icon/invite"), R - 14, Y + 1, 14, 14); R -= 16; } if (I.bTrial) L.Sprite(TEXT("icon/trial_available"), R - 10, Y + 4, 8, 8);
}

// ================================ MCRealms.h ================================
static FRlmMouse GRlmMDown; static bool GRlmMHeld = false; static double GRlmMAnchorX = 0, GRlmMAnchorY = 0, GRlmMX = 0, GRlmMY = 0; // Minecraft.setLastInputType, MouseHandler.hasMovedAwayFromInputTypeAnchor
static void RlmM_Input(bool bKeys) { Rlm_SetKeyboard(bKeys); GRlmMAnchorX = GRlmMX; GRlmMAnchorY = GRlmMY; }
void MCRealms_Open() { Rlm_SetScreen(RlmM_NewMain(true)); }
bool MCRealms_IsOpen()
{
	if (!Rlm_Screen() || GMCMenuDisconnectOpen || Rlm_CreatingWorld()) return false; if (GMCBootState == EMCBootState::Menu) return true;
	return GMCBootState == EMCBootState::Joining && RlmJoin_InRealm() && !GMCMenuCodeOfConductOpen && (GMCGameScreens.Kind == FMCGameScreens::EKind::None || GMCGameScreens.Kind == FMCGameScreens::EKind::Connect); // the screen of the connect task stays until the server lets us in; its questions take its place
}
void MCRealms_Draw(FMCGuiList& L, int32 GuiW, int32 GuiH, int32 Mx, int32 My, double NowMs)
{
	Rlm_Size(GuiW, GuiH); const FRlmScreenPtr S = Rlm_Screen(); if (!S) return; if (S->W != GuiW || S->H != GuiH) S->Resize(GuiW, GuiH); S->Update(Mx, My); FRlmG G{ L, GuiW, GuiH, Mx, My, NowMs }; S->DrawAll(G);
}
bool MCRealms_Click(int32 Mx, int32 My, int32 Button)
{
	const FRlmScreenPtr S = Rlm_Screen(); if (!S) return false; GRlmMX = Mx; GRlmMY = My; RlmM_Input(false); static double LastMs = 0; static int32 LastButton = -1; static TWeakPtr<FRlmNode> LastOn; const double Ms = MCRealms_NowMs(); const bool bDouble = LastButton == Button && LastOn.Pin() == S && Ms - LastMs < 250; LastMs = Ms; LastButton = Button; LastOn = S; // MouseHandler.java:98-105
	GRlmMDown = { (double)Mx, (double)My, Button, FSlateApplication::IsInitialized() && FSlateApplication::Get().GetModifierKeys().IsShiftDown() }; GRlmMHeld = true; S->MouseClicked(GRlmMDown, bDouble); MCNarrate_Input(EMCNarrationTrigger::Mouse); return true;
}
void MCRealms_Release(int32 Mx, int32 My) { if (!GRlmMHeld) return; GRlmMHeld = false; GRlmMDown.X = Mx; GRlmMDown.Y = My; if (const FRlmScreenPtr S = Rlm_Screen()) S->MouseReleased(GRlmMDown); }
void MCRealms_Scroll(double Mx, double My, double ScrollY) { if (const FRlmScreenPtr S = Rlm_Screen()) { S->MouseScrolled(Mx, My, ScrollY); MCNarrate_Input(EMCNarrationTrigger::Mouse); } }
void MCRealms_Drag(double Mx, double My, double DX, double DY)
{
	const FRlmScreenPtr S = Rlm_Screen(); if (!S) return; GRlmMX = Mx; GRlmMY = My; if (Rlm_Keyboard() && FMath::Square(Mx - GRlmMAnchorX) + FMath::Square(My - GRlmMAnchorY) > 49) RlmM_Input(false); if (GRlmMHeld && (DX != 0 || DY != 0)) { GRlmMDown.X = Mx; GRlmMDown.Y = My; S->MouseDragged(GRlmMDown, DX, DY); }
}
void MCRealms_Key(int32 Vk, bool bShift, bool bCtrl)
{
	const FRlmScreenPtr S = Rlm_Screen(); if (!S) return; const FRlmKey K{ Vk, bShift, bCtrl }; if (Vk == 9 || (!S->CapturesInput() && (K.Selection() || (Vk >= 1073741903 && Vk <= 1073741906)))) RlmM_Input(true); S->KeyPressed(K); MCNarrate_Input(EMCNarrationTrigger::Keyboard); // KeyboardHandler.java:478-490
}
void MCRealms_Char(TCHAR C) { if (const FRlmScreenPtr S = Rlm_Screen()) S->CharTyped(C); }
void MCRealms_Tick()
{
	MCRealms_Answers(); RlmJoin_Tick(); if (GMCBootState == EMCBootState::Playing) GRlmMIcons.bNew = true; // the next title page is a new one
	static double Last = 0, Due = 0; const double Now = FPlatformTime::Seconds(); Due = Last > 0 ? FMath::Min(Due + (Now - Last), 0.5) : 0; Last = Now; for (; Due >= 0.05; Due -= 0.05) { ++GRlmMTick; if (const FRlmScreenPtr S = Rlm_Screen(); S && !GMCMenuDisconnectOpen && !Rlm_CreatingWorld() && GMCBootState != EMCBootState::Playing) S->Tick(); }
	if (!Rlm_Screen() && !RlmJoin_InRealm() && !GMCMenuDisconnectOpen && GRlmMConfigures.Num()) { const TArray<TWeakPtr<FRlmNode>> A = MoveTemp(GRlmMConfigures); GRlmMConfigures.Reset(); for (const TWeakPtr<FRlmNode>& K : A) if (const TSharedPtr<FRlmNode> S = K.Pin()) { static_cast<FRlmM_Configure*>(S.Get())->DropTabs(); GRlmMConfigures.Add(K); } GRlmMConfigures.RemoveAll([](const TWeakPtr<FRlmNode>& K) { return !K.IsValid(); }); }
}
void MCRealms_Close() { Rlm_SetScreen(nullptr); }

void MCRealms_QuickPlay(const FString& RealmId) // QuickPlay.joinRealmsWorld :110-134
{
	GMCMenuScreen = EMCMenuScreen::Title; static const TCHAR* const Title = TEXT("quickplay.error.title"); FString Digits = RealmId; if (Digits.StartsWith(TEXT("-")) || Digits.StartsWith(TEXT("+"))) Digits.RightChopInline(1); bool bGood = Digits.Len() > 0 && Digits.Len() <= 19; for (const TCHAR C : Digits) bGood &= C >= '0' && C <= '9'; if (bGood && Digits.Len() == 19) bGood = Digits <= TEXT("9223372036854775807"); // Long.parseLong
	if (!bGood) { RlmJoin_Failed(Title, TEXT("quickplay.error.invalid_identifier"), TEXT("gui.toRealms"), RlmScr_Main()); return; } const int64 Id = FCString::Atoi64(*RealmId);
	MCRealms_Call<TArray<FMCRealmsServerRef>>([](FMCRealmsClient& C, FMCRealmsFail& F) { return C.ListRealms(F); }, [Id](TArray<FMCRealmsServerRef>& All, FMCRealmsFail& F)
	{
		if (!RlmM_InMenu()) return; if (F) { RlmJoin_Failed(Title, TEXT("quickplay.error.realm_connect"), TEXT("gui.toTitle"), nullptr); return; } const FMCRealmsServerRef* S = All.FindByPredicate([Id](const FMCRealmsServerRef& K) { return K->Id == Id; });
		if (!S) RlmJoin_Failed(Title, TEXT("quickplay.error.realm_permission"), TEXT("gui.toRealms"), RlmScr_Main()); else RlmMain_Play(*S, nullptr);
	});
}
bool MCRealms_InRealm() { return RlmJoin_InRealm(); }
void MCRealms_ReturnFromRealm() { RlmJoin_Left(); }

// ---- tests: mc.test.realms logs what is on the open Realms screen, mc.test.realms wheel X Y N turns the wheel ----
static void RlmM_Dump(const FRlmPtr& N, int32 Lo, int32 Hi)
{
	const FRlmRect R = N->Rect(); const FString D = N->Describe(); const int32 Mid = R.Y + R.H / 2; if (!D.IsEmpty() && R.W > 0) UE_LOG(LogMCUnreal, Log, TEXT("RLMUI %d %d %d %d %d %s"), R.X, R.Y, R.W, R.H, Mid >= Lo && Mid < Hi ? 1 : 0, *D.Replace(TEXT("\n"), TEXT(" | ")));
	if (N->Clips()) { Lo = FMath::Max(Lo, R.Y); Hi = FMath::Min(Hi, R.Y + R.H); } for (const FRlmPtr& K : N->Parts()) if (K) RlmM_Dump(K, Lo, Hi);
}
static FAutoConsoleCommand GRlmMTest(TEXT("mc.test.realms"), TEXT("mc.test.realms [wheel X Y N] - logs the widgets of the open Realms screen, or turns the mouse wheel over it."), FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& A)
{
	if (A.Num() == 4 && A[0] == TEXT("wheel")) { MCRealms_Scroll(FCString::Atod(*A[1]), FCString::Atod(*A[2]), FCString::Atod(*A[3])); return; } int32 W = 0, H = 0; const FRlmScreenPtr S = MCRealms_IsOpen() ? Rlm_Screen() : nullptr; if (S) { W = S->W; H = S->H; }
	UE_LOG(LogMCUnreal, Log, TEXT("RLMUI BEGIN %dx%d %s"), W, H, S ? *(TEXT("realms ") + S->Narration().Replace(TEXT("\n"), TEXT(" | "))) : GMCMenuDisconnectOpen ? TEXT("disconnected") : Rlm_CreatingWorld() ? TEXT("createworld") : TEXT("none"));
	if (S) for (const FRlmPtr& K : S->Children) RlmM_Dump(K, 0, H);
	else if (GMCMenuDisconnectOpen) { int32 X0 = MAX_int32, Y0 = MAX_int32, X1 = -1, Y1 = -1; for (int32 Y = 0; Y < 400; Y += 2) for (int32 X = 0; X < 700; X += 2) if (GMCMenuDisconnect.ClickId(X, Y) == 0) { X0 = FMath::Min(X0, X); Y0 = FMath::Min(Y0, Y); X1 = FMath::Max(X1, X); Y1 = FMath::Max(Y1, Y); } UE_LOG(LogMCUnreal, Log, TEXT("RLMUI 0 0 1 1 0 off %s"), *MCTextString(GMCMenuDisconnect.Reason)); if (X1 >= 0) UE_LOG(LogMCUnreal, Log, TEXT("RLMUI %d %d %d %d 1 on %s"), X0, Y0, X1 - X0, Y1 - Y0, *MCLang(*GMCMenuDisconnect.BackKey)); }
	UE_LOG(LogMCUnreal, Log, TEXT("RLMUI END"));
}));
