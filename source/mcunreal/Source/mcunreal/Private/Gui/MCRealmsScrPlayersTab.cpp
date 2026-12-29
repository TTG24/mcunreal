// Who may join a Realm, and who runs it with one.
#include "Gui/MCGuiDraw.h"
#include "Gui/MCRealmsPage.h"

namespace RlmPlayers
{
struct FTab;
struct FHead final : FRlmEntry
{
	TSharedRef<FRlmFocusText> Text; explicit FHead(int32 N) : Text(MakeShared<FRlmFocusText>(Rlm_Underline(Rlm_T(TEXT("mco.configure.world.invited.number"), { LexToString(N) })))) { bContainer = true; Text->bAlwaysBorder = false; Text->Fill = FRlmFocusText::EFill::OnFocus; }
	TArray<FRlmPtr> Kids() override { return { Text }; } void Draw(FRlmG& G, bool) override { Text->SetPos(List->RowLeft() + (List->RowW() - Text->GetW()) / 2, Y + (H - Text->GetH()) / 2); Text->Render(G); }
};
struct FRow final : FRlmEntry
{
	FTab& Tab; FGuid Who; TSharedPtr<FRlmIconButton> Raise, Lower, Remove; FRow(FTab& T, const FMCRealmsPlayer& P); FMCRealmsPlayer* Of() const; void SetOp(bool b); void Ask(); TSharedPtr<FRlmIconButton> Op() const { const FMCRealmsPlayer* P = Of(); return P && P->bOperator ? Lower : Raise; } TArray<FRlmPtr> Kids() override { return { Op(), Remove }; }
	void Draw(FRlmG& G, bool) override
	{
		const FMCRealmsPlayer* P = Of(); if (!P) return; const int32 M = CYMid(); Rlm_PlayerFace(G, CX(), M - 16, 32, P->Id); G.L.String(Rlm_Lit(P->Name), CX() + 40, M - 4, !P->bAccepted ? RlmInk::Grey : P->bOnline ? 0xFF00FF00 : 0xFFFFFFFF); Raise->bVisible = !P->bOperator; Lower->bVisible = P->bOperator; int32 At = CRight(); for (const auto& B : { Remove, Op() }) { At -= B->GetW(); B->SetPos(At, M - 10); B->Render(G); At -= 8; }
	}
};
struct FList final : FRlmList { using FRlmList::FRlmList; int32 RowW() const override { return 300; } void DrawBackground(FRlmG&) override {} void DrawSeparators(FRlmG&) override {} };
struct FTab final : FRlmConfigTab
{
	FRlmConfigureRef Configure; FMCRealmsServerRef Server; TSharedRef<FList> List; int32 Tall() const { return Configure->ContentHeight() - 36; }
	FTab(FRlmConfigureRef C, FMCRealmsServerRef S) : Configure(C), Server(S), List(MakeShared<FList>(false, C->W, C->ContentHeight() - 36, C->HeaderHeight(), 36))
	{
		Title = Rlm_T(TEXT("mco.configure.world.players.title")); Layout->RowGap = Layout->ColGap = 8; Layout->Add(List, 0, 0, FRlmCell().Center()); TSharedRef<FRlmLinear> R = Layout->Add(Rlm_Row(8), 1, 0, FRlmCell().Center().BottomSide()); R->Add(Rlm_Button(Rlm_T(TEXT("mco.configure.world.buttons.invite")), [this] { Rlm_SetScreen(RlmScr_Invite(Configure, Server)); })); R->Add(Rlm_Button(Rlm_T(TEXT("mco.configure.world.buttons.invite_codes")), [this] { Rlm_SetScreen(RlmScr_InviteCodes(Configure, Server)); })); UpdateData(S);
	}
	void DoLayout(const FRlmRect& R) override { List->UpdateSize(Configure->W, Tall(), List->GetX(), List->GetY()); FRlmGridTab::DoLayout(R); }
	void UpdateData(FMCRealmsServerRef S) override { Server = S; List->ClearEntries(); const TSharedRef<FHead> Head = MakeShared<FHead>(S->Players.Num()); List->AddEntry(Head, 9 + Head->Text->Padding * 2); for (const FMCRealmsPlayer& P : S->Players) List->AddEntry(MakeShared<FRow>(*this, P)); }
};
FMCRealmsPlayer* FRow::Of() const { return Tab.Server->Players.FindByPredicate([this](const FMCRealmsPlayer& P) { return P.Id == Who; }); }
FRow::FRow(FTab& T, const FMCRealmsPlayer& P) : Tab(T), Who(P.Id)
{
	bContainer = true; const FString Name = MCNarrate_Text(TEXT("mco.invited.player.narration"), { P.Name }), Plain = MCRealms_Text(TEXT("mco.configure.world.invites.normal.tooltip")), IsOp = MCRealms_Text(TEXT("mco.configure.world.invites.ops.tooltip"));
	auto Button = [&](const FString& Text, const TCHAR* Icon, TFunction<void()> Do, const FString& Turns) { TSharedRef<FRlmIconButton> B = MakeShared<FRlmIconButton>(Rlm_Lit(Text), MoveTemp(Do), FRlmIconButton::EShow::TextAndOffsetIcon, FString(TEXT("player_list/")) + Icon, 8, 7, 16 + MCGui_Width(Rlm_Lit(Text))); B->Narration = Name + TEXT(". ") + MCNarrate_Text(TEXT("gui.narrate.button"), { Text }); if (Turns.Len()) B->Narration += TEXT(". ") + MCNarrate_Text(TEXT("narration.cycle_button.usage.focused"), { Turns }); return B; };
	Raise = Button(Plain, TEXT("make_operator"), [this] { SetOp(true); }, IsOp); Lower = Button(IsOp, TEXT("remove_operator"), [this] { SetOp(false); }, Plain); Remove = Button(MCRealms_Text(TEXT("mco.configure.world.invites.remove.tooltip")), TEXT("remove_player"), [this] { Ask(); }, FString());
}
void FRow::SetOp(bool b)
{
	MCRealms_Call<TSet<FString>>([Id = Tab.Server->Id, P = Who, b](FMCRealmsClient& C, FMCRealmsFail& F) { return C.Op(Id, P, b, F); }, [this, Me = AsShared(), Keep = Tab.AsShared()](TSet<FString>& Ops, FMCRealmsFail& F) { if (F) { UE_LOG(LogMCUnreal, Error, TEXT("Realms: could not change who runs it")); return; } for (FMCRealmsPlayer& P : Tab.Server->Players) P.bOperator = Ops.Contains(P.Name); SetFocusedKid(Op()); });
}
void FRow::Ask()
{
	const FMCRealmsPlayer* P = Of(); if (!P) return; Rlm_SetScreen(RlmScr_Confirm([this, Me = AsShared(), Keep = Tab.AsShared()](bool bYes)
	{
		if (bYes) { MCRealms_CallVoid([Id = Tab.Server->Id, G = Who](FMCRealmsClient& C, FMCRealmsFail& F) { C.Uninvite(Id, G, F); }, [](FMCRealmsFail& F) { if (F) UE_LOG(LogMCUnreal, Error, TEXT("Realms: could not take an invite back")); }); Tab.Server->Players.RemoveAll([this](const FMCRealmsPlayer& O) { return O.Id == Who; }); Tab.UpdateData(Tab.Server); } Rlm_SetScreen(Tab.Configure);
	}, Rlm_T(TEXT("mco.question")), Rlm_T(TEXT("mco.configure.world.uninvite.player"), { P->Name })));
}
}
FRlmConfigTabRef RlmTab_Players(FRlmConfigureRef Configure, FMCRealmsServerRef S) { return MakeShared<RlmPlayers::FTab>(MoveTemp(Configure), MoveTemp(S)); }
