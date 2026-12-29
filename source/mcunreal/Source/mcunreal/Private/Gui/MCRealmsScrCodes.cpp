// Codes with which others can join a Realm: the list of them, and changing one.
#include "Gui/MCRealmsPage.h"

namespace RlmCodes
{
constexpr int32 Most = 5, Wide = 308, Never = 6; struct FLasts { const TCHAR* Key; int64 Minutes; }; const FLasts Lasts[] = { { TEXT("30_minutes"), 30 }, { TEXT("1_hour"), 60 }, { TEXT("6_hours"), 360 }, { TEXT("12_hours"), 720 }, { TEXT("1_day"), 1440 }, { TEXT("7_days"), 10080 }, { TEXT("never"), -1 } };
FMCRichText Words(const FString& Key, const TArray<FString>& Args = {}) { return Rlm_T(*(TEXT("mco.configure.world.invite_codes.") + Key), Args); } FString LastsText(int32 I) { return MCTextString(Words(FString(TEXT("expiration.")) + Lasts[I].Key)); }
int32 Nearest(int64 Until) { if (Until < 0) return Never; const int64 Left = Until - Rlm_UtcMs(); int32 Best = 0; for (int32 I = 1; I < Never; ++I) if (FMath::Abs(Lasts[I].Minutes * 60000 - Left) < FMath::Abs(Lasts[Best].Minutes * 60000 - Left)) Best = I; return Best; }

struct FRow final : FRlmEntry
{
	FMCRealmsInviteCode Code; explicit FRow(const FMCRealmsInviteCode& C) : Code(C) {} void Draw(FRlmG& G, bool) override { G.L.String(Rlm_Lit(Code.Code), CX() + 8, CYMid() - 4, -1); } FString Narration() override { return MCRealms_Text(TEXT("narrator.select"), { Code.Code }); }
	bool MouseClicked(const FRlmMouse& M, bool) override { if (M.Button) return false; List->SetSelected(StaticCastSharedRef<FRlmEntry>(AsShared())); return true; }
};
struct FRows final : FRlmList { TFunction<void()> Chosen; FRows(int32 InW, const FRlmFrameLayout& F) : FRlmList(true, InW, F.ContentH(), F.HeaderH, 28) {} int32 RowW() const override { return Wide; } void SetSelected(FRlmEntryPtr E) override { FRlmList::SetSelected(E); if (Chosen) Chosen(); } };

struct FCodes final : FRlmPage
{
	int64 Realm; TArray<FMCRealmsInviteCode> All; bool bKnown = false, bBusy = false, bHeld = false; TSharedPtr<FRlmButton> Copy, Remove, Edit, Make, Leave; // bHeld: nobody can leave while the server changes something
	FCodes(FRlmScreenPtr InBack, int64 InRealm) : FRlmPage(Rlm_T(TEXT("mco.configure.world.buttons.invite_codes")), InBack), Realm(InRealm) { bBands = true; }
	const FMCRealmsInviteCode* One() const { return Rows && Rows->Selected ? &static_cast<const FRow&>(*Rows->Selected).Code : nullptr; }
	void Lights() { if (!Copy) return; Copy->bActive = Remove->bActive = Edit->bActive = !bBusy && One(); Make->bActive = !bBusy && bKnown && All.Num() < Most; Leave->bActive = !bHeld; if (Rows) Rows->bActive = !bBusy; }
	void Head() override
	{
		TSharedRef<FRlmLinear> C = Rlm_Column(8); C->Default.Center(); Layout.Header->Add(C); C->Add(MakeShared<FRlmString>(bKnown ? Words(TEXT("title"), { LexToString(All.Num()), LexToString(Most) }) : Title)); Layout.HeaderH = 33; if (bKnown && !All.Num()) Layout.HeaderH += C->Add(MakeShared<FRlmText>(Rlm_Color(Words(TEXT("subtitle"), { LexToString(Most) }), RlmInk::Grey), Wide, true))->GetH();
	}
	void Build() override
	{
		TSharedRef<FRlmLinear> C = Rlm_Column(8), Up = Rlm_Row(8), Low = Rlm_Row(8); Layout.FooterH = 64; Layout.Footer->Add(C); C->Add(Up); C->Add(Low); Copy = Up->Add(Rlm_Button(Words(TEXT("copy")), [this] { if (One()) Rlm_Copy(One()->Code); }, 97)); Remove = Up->Add(Rlm_Button(Words(TEXT("delete")), [this] { if (One()) Change([Code = One()->Code](FMCRealmsClient& S, FMCRealmsFail& F) { S.DeleteInviteCode(Code, F); }, TEXT("delete an invite code")); }, 97)); Edit = Up->Add(Rlm_Button(Words(TEXT("edit")), [this] { if (One()) Rlm_SetScreen(RlmScr_EditInviteCode(Self(), Realm, *One())); }, 97));
		Make = Low->Add(Rlm_Button(Words(TEXT("create")), [this] { Change([Id = Realm](FMCRealmsClient& S, FMCRealmsFail& F) { S.CreateInviteCode(Id, true, -1, F); }, TEXT("create an invite code")); })); Leave = Low->Add(BackButton()); if (!bKnown) { Layout.Contents->Add(MakeShared<FRlmDots>(Words(TEXT("loading")))); return; } TSharedRef<FRows> L = Use(MakeShared<FRows>(W, Layout)); for (const FMCRealmsInviteCode& I : All) L->AddEntry(MakeShared<FRow>(I)); L->Chosen = [this] { Lights(); };
	}
	void Ready() override { Lights(); if (!bKnown) Fetch(); }
	void Fetch()
	{
		bBusy = true; if (Rows) Rows->SetSelected(nullptr); Lights(); Ask<TArray<FMCRealmsInviteCode>>([Id = Realm](FMCRealmsClient& S, FMCRealmsFail& F) { return S.InviteCodes(Id, F); }, [this](TArray<FMCRealmsInviteCode>& V, FMCRealmsFail& F) { bBusy = false; Lights(); if (Failed(F, TEXT("get the invite codes"), bKnown ? Self() : Back)) return; All = MoveTemp(V); bKnown = true; Rebuild(); MCNarrate_Input(EMCNarrationTrigger::System); });
	}
	void Change(TFunction<void(FMCRealmsClient&, FMCRealmsFail&)> Work, const TCHAR* What) { bBusy = bHeld = true; Lights(); AskVoid(MoveTemp(Work), [this, What](FMCRealmsFail& F) { bBusy = bHeld = false; Lights(); if (!Failed(F, What, Self())) Fetch(); }); }
	FString Narration() override { return MCTextString(Title) + (bKnown ? FString() : TEXT(". ") + MCTextString(Words(TEXT("loading")))); } void OnClose() override { if (!bHeld) FRlmPage::OnClose(); }
};

struct FEdit final : FRlmPage
{
	int64 Realm; FMCRealmsInviteCode Code; bool bOn, bMoved = false; int32 Time; TSharedPtr<FRlmCycle> Switch; TSharedPtr<FRlmSlider> Slider; TArray<TSharedPtr<FRlmButton>> Buttons; // bMoved: another time was chosen
	struct FTime final : FRlmSlider { using FRlmSlider::FRlmSlider; bool KeyPressed(const FRlmKey& K) override { constexpr int32 Left = 1073741904, Right = 1073741903; if (!S.bCanChangeValue || (K.Vk != Left && K.Vk != Right)) return FRlmSlider::KeyPressed(K); SetValue(FMath::Clamp(S.Value + (K.Vk == Left ? -1.0 : 1.0) / Never, 0.0, 1.0)); return true; } }; // one step for a key
	FEdit(FRlmScreenPtr InBack, int64 InRealm, const FMCRealmsInviteCode& C) : FRlmPage(Words(TEXT("edit.title")), InBack), Realm(InRealm), Code(C), bOn(C.bEnabled), Time(Nearest(C.ExpirationMs)) { bBands = true; }
	void Lights(bool b) { Switch->bActive = b; Slider->bActive = b && bOn; for (const auto& B : Buttons) B->bActive = b; }
	void Build() override
	{
		TSharedRef<FRlmLinear> C = Rlm_Column(8), Left = Rlm_Column(4); Layout.Contents->Add(C); TSharedRef<FRlmGrid> Top = C->Add(MakeShared<FRlmGrid>()), Low = MakeShared<FRlmGrid>(); Top->RowGap = Top->ColGap = Low->RowGap = Low->ColGap = 8; Top->Add(Left, 0, 0, FRlmCell().Middle()); const FString Until = Code.ExpirationMs < 0 ? LastsText(Never) : Rlm_LocalDate(Code.ExpirationMs, true);
		for (const FMCRichText& T : { Rlm_Lit(Code.Code), Rlm_Color(Words(TEXT("edit.expires"), { Until }), RlmInk::Grey) }) Left->Add(MakeShared<FRlmString>(T))->MaxW = 200; Top->Add(MakeShared<FRlmSpacer>(200, 0), 1, 0); Switch = Top->Add(Rlm_OnOff(Words(TEXT("edit.active")), bOn, [this](bool b) { bOn = b; Slider->bActive = b; }, 100), 0, 1, FRlmCell().Middle());
		Slider = C->Add(TSharedRef<FRlmSlider>(MakeShared<FTime>(Wide, 20, (double)Time / Never, [this](double V) { return Rlm_T(TEXT("options.generic_value"), { MCTextString(Words(TEXT("edit.expiration_date"))), LastsText(FMath::RoundToInt32(V * Never)) }); }, [this](double V) { const int32 I = FMath::RoundToInt32(V * Never); bMoved |= I != Time; Time = I; Slider->S.Value = (double)I / Never; })));
		Layout.FooterH = 64; Low->Default.Center(); Layout.Footer->Add(Low); FRlmRows Of(Low, 2); Of.Add(Rlm_Button(Words(TEXT("copy")), [this] { Rlm_Copy(Code.Code); })); Buttons = { Of.Add(Rlm_Button(Words(TEXT("delete")), [this] { Change([C2 = Code.Code](FMCRealmsClient& S, FMCRealmsFail& F) { S.DeleteInviteCode(C2, F); }, TEXT("delete an invite code")); })), Of.Add(Rlm_Button(Rlm_T(TEXT("gui.done")), [this] { Save(); })), Of.Add(BackButton()) };
	}
	void Ready() override { Lights(true); } void OnClose() override { if (Buttons.Last()->bActive) FRlmPage::OnClose(); }
	void Save() { if (bOn == Code.bEnabled && !bMoved) { FRlmPage::OnClose(); return; } const int64 Until = !bMoved ? Code.ExpirationMs : Time == Never ? -1 : Rlm_UtcMs() + Lasts[Time].Minutes * 60000; Change([Id = Realm, C = Code.Code, b = bOn, Until](FMCRealmsClient& S, FMCRealmsFail& F) { S.UpdateInviteCode(Id, C, b, Until, F); }, TEXT("change an invite code")); }
	void Change(TFunction<void(FMCRealmsClient&, FMCRealmsFail&)> Work, const TCHAR* What) { Lights(false); AskVoid(MoveTemp(Work), [this, What](FMCRealmsFail& F) { Lights(true); if (Failed(F, What, Self())) return; const FRlmScreenPtr To = Back; Rlm_SetScreen(To); static_cast<FCodes&>(*To).Fetch(); }); }
};
}
FRlmScreenPtr RlmScr_InviteCodes(FRlmConfigureRef Configure, FMCRealmsServerRef Server) { return MakeShared<RlmCodes::FCodes>(Configure, Server->Id); }
FRlmScreenPtr RlmScr_EditInviteCode(FRlmScreenPtr Codes, int64 Realm, const FMCRealmsInviteCode& Code) { return MakeShared<RlmCodes::FEdit>(MoveTemp(Codes), Realm, Code); }
