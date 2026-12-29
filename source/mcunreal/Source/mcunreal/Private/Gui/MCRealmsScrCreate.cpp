// Pages where something is typed in: a new Realm, joining one with a code, inviting a player. And the invites that one has got.
#include "Gui/MCRealmsPage.h"

namespace RlmEnter
{
struct FCreate final : FRlmPage
{
	FMCRealmsServerRef Server; bool bSnapshot; TSharedPtr<FRlmBox> Name, About; FCreate(FRlmScreenPtr Main, FMCRealmsServerRef S, bool b) : FRlmPage(Rlm_T(TEXT("mco.selectServer.create")), Main), Server(S), bSnapshot(b) {}
	void Build() override
	{
		TSharedRef<FRlmLinear> C = Rlm_Column(10), F = Foot(10); Layout.Contents->Add(C); TSharedRef<FRlmButton> Go = F->Add(Rlm_Button(Rlm_T(TEXT("gui.continue")), [this] { Create(); })); Go->bActive = false; F->Add(BackButton()); auto Box = [&C](const TCHAR* Key) { const FMCRichText T = Rlm_T(Key); TSharedRef<FRlmBox> B = MakeShared<FRlmBox>(210, 20, T); C->Add(Named(T, B)); return B; }; Name = Box(TEXT("mco.configure.world.name")); About = Box(TEXT("mco.configure.world.description")); Name->Responder = [Go](const FString& V) { Go->bActive = !Blank(V); };
	}
	void SetInitialFocus() override { InitialFocus(Name); }
	void Fill(FMCRealmsServerRef S) { Rlm_SetScreen(RlmScr_ResetForNewRealm(Self(), S, RlmTask_Create(S->Id, Name->Value().TrimStartAndEnd(), About->Value().TrimStartAndEnd()), [To = Back] { RlmMain_RefreshServerList(); Rlm_SetScreen(To); })); }
	void Create() // one for snapshots comes out of an existing one first
	{
		if (Server->IsSnapshot() || !bSnapshot) { Fill(Server); return; } const TSharedRef<bool> Off = MakeShared<bool>(false); Rlm_SetScreen(MakeShared<FRlmAlert>([To = Back, Off] { *Off = true; RlmMain_ResetScreen(To); Rlm_SetScreen(To); }, Rlm_T(TEXT("mco.upload.preparing")), FMCRichText()));
		MCRealms_Call<FMCRealmsServerRef>([S = Server](FMCRealmsClient& C, FMCRealmsFail& F) { return C.CreateSnapshotRealm(S->Id, F); }, [this, Keep = Self(), Off](FMCRealmsServerRef& V, FMCRealmsFail& F) { if (F) { RlmMain_ResetScreen(Back); const FString Why = F.Error.ErrorMessage(); Rlm_SetScreen(RlmScr_Error(Why.IsEmpty() ? Rlm_T(TEXT("mco.errorMessage.initialize.failed")) : Rlm_Lit(Why), Back)); } else if (!*Off) Fill(V); });
	}
};

struct FAskName : FRlmPage // one box, one button, and what came of it below
{
	TSharedPtr<FRlmBox> Box; TSharedPtr<FRlmButton> Go; using FRlmPage::FRlmPage; virtual void Send() = 0; void SetInitialFocus() override { InitialFocus(Box); } void Wait(bool b) { Box->bEditable = !b; Go->bActive = !b; }
	void Lay(const TCHAR* Label, const FMCRichText& Do) { TSharedRef<FRlmLinear> C = Rlm_Column(8); Layout.Contents->Add(C); const FMCRichText T = Rlm_Color(Rlm_T(Label), RlmInk::Grey); Box = MakeShared<FRlmBox>(200, 20, T); C->Add(Named(T, Box.ToSharedRef())); Go = C->Add(Rlm_Button(Do, [this] { Send(); }, 200)); Layout.Footer->Add(BackButton(200)); }
};
struct FJoin final : FAskName
{
	TFunction<void()> Joined; FJoin(FRlmScreenPtr InBack, TFunction<void()> Done) : FAskName(Rlm_T(TEXT("mco.selectServer.joinCode.title")), InBack), Joined(MoveTemp(Done)) { bBands = true; }
	void Build() override { Lay(TEXT("mco.selectServer.joinCode"), Rlm_T(TEXT("mco.selectServer.joinCode.select"))); Box->SetHint(MCRealms_Text(TEXT("mco.selectServer.joinCode.hint"))); Go->bActive = false; Box->Responder = [this](const FString& V) { Go->bActive = !Blank(V); Hush(); }; }
	void Send() override { const FString Code = Box->Value().TrimStartAndEnd(); if (Code.IsEmpty()) return; Wait(true); Say(TEXT("mco.selectServer.joinCode.validating"), -1, Go); AskVoid([Code](FMCRealmsClient& C, FMCRealmsFail& F) { C.RedeemInviteCode(Code, F); }, [this](FMCRealmsFail& F) { if (!Failed(F, TEXT("use an invite code"), nullptr)) { Joined(); return; } Wait(false); Say(TEXT("mco.selectServer.joinCode.invalid"), RlmInk::Red, Go); }); }
};
struct FInvite final : FAskName
{
	FRlmConfigureRef Configure; FMCRealmsServerRef Server; FInvite(FRlmConfigureRef C, FMCRealmsServerRef S) : FAskName(Rlm_T(TEXT("mco.configure.world.buttons.invite")), C), Configure(C), Server(S) {} void Build() override { Lay(TEXT("mco.configure.world.invite.profile.name"), Title); }
	void Send() override
	{
		const FString Who = Box->Value().TrimStartAndEnd(); if (Who.IsEmpty()) { Say(TEXT("mco.configure.world.players.error"), RlmInk::Red, Go); return; } if (Server->Players.ContainsByPredicate([&Who](const FMCRealmsPlayer& P) { return P.Name.Equals(Who, ESearchCase::IgnoreCase); })) { Say(TEXT("mco.configure.world.players.invite.duplicate"), RlmInk::Red, Go); return; }
		Wait(true); Say(TEXT("mco.configure.world.players.inviting"), RlmInk::Grey, Go); Ask<bool>([C = Configure, Id = Server->Id, Who](FMCRealmsClient&, FMCRealmsFail&) { return C->InvitePlayer(Id, Who); }, [this](bool& bOk, FMCRealmsFail&) { Wait(false); if (bOk) OnClose(); else Say(TEXT("mco.configure.world.players.error"), RlmInk::Red, Go); });
	}
};

struct FAnswer final : FRlmIconButton { using FRlmIconButton::FRlmIconButton; void Contents(FRlmG& G) override { DefaultSprite(G); G.L.Sprite(Highlighted() ? Sprite + TEXT("_highlighted") : Sprite, X + W - IconW - 2, Y + (H - IconH) / 2, IconW, IconH); } };
struct FInviteRow final : FRlmEntry
{
	FMCRealmsPendingInvite Of; TSharedPtr<FRlmButton> Yes, No; TArray<TSharedPtr<FRlmString>> Lines;
	FInviteRow(const FMCRealmsPendingInvite& I, TFunction<void(FInviteRow&, bool)> Answer) : Of(I)
	{
		bContainer = true; const FString Age = MCTextString(Rlm_AgeFrom(I.DateMs)); for (const FMCRichText& T : { Rlm_Lit(I.RealmName), Rlm_Color(Rlm_Lit(I.OwnerName), RlmInk::Grey), Rlm_Color(Rlm_Lit(Age), RlmInk::Grey) }) Lines.Add_GetRef(MakeShared<FRlmString>(T))->MaxW = 174;
		for (const bool b : { true, false }) { const FMCRichText T = Rlm_T(b ? TEXT("mco.invites.button.accept") : TEXT("mco.invites.button.reject")); TSharedPtr<FRlmButton>& B = b ? Yes : No; B = MakeShared<FAnswer>(T, [this, Answer, b] { Answer(*this, b); }, FRlmIconButton::EShow::TextAndOffsetIcon, b ? TEXT("pending_invite/accept") : TEXT("pending_invite/reject"), 18, 18, 21, 21); B->Tooltip = T; B->Narration = MCNarrate_Text(TEXT("narrator.select"), { FString::Join(TArray<FString>{ MCNarrate_Text(TEXT("gui.narrate.button"), { MCTextString(T) }), I.RealmName, I.OwnerName, Age }, TEXT(". ")) }); }
	}
	TArray<FRlmPtr> Kids() override { return { Yes, No }; }
	void Draw(FRlmG& G, bool) override { Rlm_PlayerFace(G, CX(), CY(), 32, Of.OwnerId); static constexpr int32 At[] = { 1, 12, 24 }; for (int32 I = 0; I < 3; ++I) { Lines[I]->SetPos(CX() + 38, CY() + At[I]); Lines[I]->Render(G); } Yes->SetPos(CRight() - 58, CYMid() - 10); Yes->Render(G); No->SetPos(CRight() - 29, CYMid() - 10); No->Render(G); }
};
struct FInviteRows final : FRlmList { FInviteRows(int32 InW, const FRlmFrameLayout& F) : FRlmList(false, InW, F.ContentH(), F.HeaderH, 36) {} int32 RowW() const override { return 280; } };
struct FPending final : FRlmPage
{
	bool bKnown = false; using FRlmPage::FRlmPage; void Build() override { RlmMain_RefreshPendingInvites(); Use(MakeShared<FInviteRows>(W, Layout)); Layout.Footer->Add(BackButton(200, TEXT("gui.done"))); }
	void Ready() override { Ask<TArray<FMCRealmsPendingInvite>>([](FMCRealmsClient& C, FMCRealmsFail& F) { return C.PendingInvites(F); }, [this](TArray<FMCRealmsPendingInvite>& V, FMCRealmsFail& F) { bKnown = true; Failed(F, TEXT("list the invites"), nullptr); Rows->ClearEntries(); for (const FMCRealmsPendingInvite& I : V) Rows->AddEntry(MakeShared<FInviteRow>(I, [this](FInviteRow& R, bool b) { Answer(R, b); })); if (!V.Num()) GMCNarrator.SaySystemQueued(MCRealms_Text(TEXT("mco.invites.nopending"))); }); }
	void Answer(FInviteRow& R, bool bYes) { AskVoid([Id = R.Of.Id, bYes](FMCRealmsClient& C, FMCRealmsFail& F) { if (bYes) C.AcceptInvitation(Id, F); else C.RejectInvitation(Id, F); }, [this, Row = StaticCastSharedRef<FRlmEntry>(R.AsShared()), bYes](FMCRealmsFail& F) { if (Failed(F, TEXT("answer an invite"), nullptr)) return; Rows->RemoveEntry(Row); if (bYes) RlmMain_RefreshServerList(); RlmMain_RefreshPendingInvites(); }); }
	void Render(FRlmG& G) override { FRlmPage::Render(G); if (bKnown && Rows && !Rows->Items.Num()) G.L.Centered(Rlm_T(TEXT("mco.invites.nopending")), W / 2, H / 2 - 20, -1); }
};
}
FRlmScreenPtr RlmScr_CreateRealm(FRlmScreenPtr Main, FMCRealmsServerRef Server, bool bSnapshot) { return MakeShared<RlmEnter::FCreate>(MoveTemp(Main), MoveTemp(Server), bSnapshot); }
FRlmScreenPtr RlmScr_JoinWithCode(FRlmScreenPtr Last, TFunction<void()> OnJoin) { return MakeShared<RlmEnter::FJoin>(MoveTemp(Last), MoveTemp(OnJoin)); }
FRlmScreenPtr RlmScr_Invite(FRlmConfigureRef Configure, FMCRealmsServerRef Server) { return MakeShared<RlmEnter::FInvite>(MoveTemp(Configure), MoveTemp(Server)); }
FRlmScreenPtr RlmScr_PendingInvites(FRlmScreenPtr Last, const FMCRichText& Title) { return MakeShared<RlmEnter::FPending>(Title, MoveTemp(Last)); }
