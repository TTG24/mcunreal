// Short pages of Realms that only say or ask something.
#include "Gui/MCGuiDraw.h"
#include "Gui/MCRealmsPage.h"
#include "Net/MCProtocol.h"

namespace RlmNotice
{
const TCHAR* const Privacy = TEXT("https://aka.ms/MinecraftGDPR"); const TCHAR* const Terms = TEXT("https://aka.ms/MinecraftRealmsTerms"); constexpr int32 RowH = 13, Row0 = 40;

struct FOld final : FRlmPage { explicit FOld(FRlmScreenPtr B) : FRlmPage(Rlm_Color(Rlm_T(TEXT("mco.client.incompatible.title")), RlmInk::Red), B) {} void Build() override { Layout.Contents->Add(MakeShared<FRlmText>(MCNarrate_Rich(TEXT("mco.client.outdated.stable.version"), { Rlm_Color(Rlm_Lit(MC_VERSION_NAME), RlmInk::Red) }), MAX_int32, true)); Layout.Footer->Add(BackButton(200)); } };
struct FConsent final : FRlmScreen // a child's account: the parents have to allow it
{
	FRlmScreenPtr Back; FMCRichText Says = Rlm_T(TEXT("mco.account.privacy.information")); TSharedPtr<FRlmText> Text; TSharedRef<FRlmLinear> All = Rlm_Column(15); explicit FConsent(FRlmScreenPtr B) : FRlmScreen(FMCRichText()), Back(B) { All->Default.Center(); } void OnClose() override { Rlm_SetScreen(Back); } FString Narration() override { return MCTextString(Says); }
	void Init() override { All->Clear(); Text = All->Add(MakeShared<FRlmText>(Says, MAX_int32, true)); TSharedRef<FRlmLinear> R = All->Add(Rlm_Row(8)); R->Add(Rlm_Button(Rlm_T(TEXT("mco.account.privacy.info.button")), [this] { FRlmConfirmLink::Now(Self(), Privacy); })); R->Add(Rlm_Button(Rlm_T(TEXT("gui.back")), [this] { OnClose(); })); AddAll(*All); Reposition(); } void Reposition() override { Text->SetMaxW(W - 15); All->Arrange(); FRlmFrame::CenterIn(*All, { 0, 0, W, H }); }
};
struct FTrouble final : FRlmScreen
{
	FRlmScreenPtr Then; FMCRichText Why; FRlmLines Lines; FTrouble(const FMCRichText& T, const FMCRichText& M, FRlmScreenPtr N) : FRlmScreen(T), Then(N), Why(Rlm_Color(M, 0xDF5050)) {} void OnClose() override { Rlm_SetScreen(Then); } FString Narration() override { return MCTextString(Title) + TEXT(". ") + MCTextString(Why); }
	void Init() override { Add(MakeShared<FRlmButton>(Rlm_T(TEXT("gui.ok")), [this] { OnClose(); }, 200, 20, W / 2 - 100, H - 52)); Lines = FRlmLines::Make(Why, W * 3 / 4); } void Render(FRlmG& G) override { FRlmScreen::Render(G); G.L.Centered(Title, W / 2, 80, -1); Lines.Draw(G.L, true, W / 2, 100); }
};
struct FAskYes final : FRlmScreen
{
	TFunction<void(bool)> Said; FMCRichText More; FAskYes(TFunction<void(bool)> F, const FMCRichText& A, const FMCRichText& B) : FRlmScreen(A), Said(MoveTemp(F)), More(B) {} FString Narration() override { return MCTextString(Title) + TEXT(". ") + MCTextString(More); }
	void Init() override { for (const bool b : { true, false }) Add(MakeShared<FRlmButton>(Rlm_T(b ? TEXT("gui.yes") : TEXT("gui.no")), [this, b] { Said(b); }, 100, 20, W / 2 + (b ? -105 : 5), Row0 + 9 * RowH)); } void Render(FRlmG& G) override { FRlmScreen::Render(G); G.L.Centered(Title, W / 2, Row0 + 3 * RowH, -1); G.L.Centered(More, W / 2, Row0 + 5 * RowH, -1); }
};
struct FTerms final : FRlmScreen
{
	FRlmScreenPtr Back; FMCRealmsServerRef Server; FMCRichText Text = Rlm_T(TEXT("mco.terms.sentence.1")), Link = Rlm_Underline(Rlm_T(TEXT("mco.terms.sentence.2"))); FRlmRect LinkAt; FTerms(FRlmScreenPtr B, FMCRealmsServerRef S) : FRlmScreen(Rlm_T(TEXT("mco.terms.title"))), Back(B), Server(S) {}
	void OnClose() override { Rlm_SetScreen(Back); } FString Narration() override { return MCTextString(Title) + TEXT(". ") + MCTextString(Text) + TEXT(" ") + MCTextString(Link); }
	void Init() override
	{
		const int32 Py = Row0 + 12 * RowH, Wide = W / 4 - 2; Add(MakeShared<FRlmButton>(Rlm_T(TEXT("mco.terms.buttons.agree")), [this] { AskVoid([](FMCRealmsClient& C, FMCRealmsFail& F) { C.AgreeToTos(F); }, [this](FMCRealmsFail& F) { if (F) { UE_LOG(LogMCUnreal, Error, TEXT("Realms: could not agree to the terms")); return; } const FRlmScreenPtr To = Back; Rlm_SetScreen(RlmScr_LongTask(To, { RlmTask_ServerDetails(To, Server) })); }); }, Wide, 20, W / 4, Py)); Add(MakeShared<FRlmButton>(Rlm_T(TEXT("mco.terms.buttons.disagree")), [this] { OnClose(); }, Wide, 20, W / 2 + 4, Py)); LinkAt = { W / 2 - 120 + MCGui_Width(Text) + 4, Row0 + 5 * RowH, MCGui_Width(Link), 10 };
	}
	bool MouseClicked(const FRlmMouse& M, bool bDouble) override { if (M.Button || !LinkAt.Has((int32)M.X, (int32)M.Y)) return FRlmScreen::MouseClicked(M, bDouble); Rlm_Copy(Terms); Rlm_OpenUri(Terms); return true; }
	void Render(FRlmG& G) override { FRlmScreen::Render(G); G.L.Centered(Title, W / 2, 17, -1); G.L.String(Text, W / 2 - 120, LinkAt.Y, -1); G.L.String(Link, LinkAt.X, LinkAt.Y, LinkAt.Has(G.MouseX(), G.MouseY()) ? 0xFF6C71C4 : 0xFF3366BB); }
};
FRlmScreenPtr Popup(FRlmScreenPtr Behind, const FMCRichText& Title, const FMCRichText& Message, TFunction<void(FRlmPopup&)> Go, bool bAsks = true) { const TSharedRef<FRlmPopup> P = MakeShared<FRlmPopup>(MoveTemp(Behind), Title); P->Message(Message).Button(Rlm_T(bAsks ? TEXT("gui.continue") : TEXT("gui.ok")), MoveTemp(Go)); if (bAsks) P->Button(Rlm_T(TEXT("gui.cancel")), [](FRlmPopup& S) { S.OnClose(); }); return P; }
FMCRichText Warning() { return Rlm_Color(Rlm_T(TEXT("mco.warning")), RlmInk::Red); }
}
using namespace RlmNotice;
FRlmScreenPtr RlmScr_ClientOutdated(FRlmScreenPtr Last) { return MakeShared<FOld>(MoveTemp(Last)); }
FRlmScreenPtr RlmScr_ParentalConsent(FRlmScreenPtr Last) { return MakeShared<FConsent>(MoveTemp(Last)); }
FRlmScreenPtr RlmScr_Error(const FMCRealmsFail& F, FRlmScreenPtr Next) { return RlmScr_Error(Rlm_T(TEXT("mco.errorMessage.realmsService.realmsError"), { LexToString(F.Error.ErrorCode()) }), Rlm_Lit(F.Error.ErrorMessage()), MoveTemp(Next)); }
FRlmScreenPtr RlmScr_Error(const FMCRichText& Message, FRlmScreenPtr Next) { return RlmScr_Error(Rlm_T(TEXT("mco.errorMessage.generic")), Message, MoveTemp(Next)); }
FRlmScreenPtr RlmScr_Error(const FMCRichText& Title, const FMCRichText& Message, FRlmScreenPtr Next) { return MakeShared<FTrouble>(Title, Message, MoveTemp(Next)); }
FRlmScreenPtr RlmScr_Confirm(TFunction<void(bool)> Callback, const FMCRichText& Title1, const FMCRichText& Title2) { return MakeShared<FAskYes>(MoveTemp(Callback), Title1, Title2); }
FRlmScreenPtr RlmScr_Terms(FRlmScreenPtr Last, FMCRealmsServerRef Server) { return MakeShared<FTerms>(MoveTemp(Last), MoveTemp(Server)); }
FRlmScreenPtr RlmPopup_Custom(FRlmScreenPtr Behind, const FMCRichText& Title, const FMCRichText& Message, TFunction<void(FRlmPopup&)> Go) { return Popup(MoveTemp(Behind), Title, Message, MoveTemp(Go)); }
FRlmScreenPtr RlmPopup_Info(FRlmScreenPtr Behind, const FMCRichText& Message, TFunction<void(FRlmPopup&)> Go) { return Popup(MoveTemp(Behind), Rlm_Color(Rlm_T(TEXT("mco.info")), 0x7D87BE), Message, MoveTemp(Go)); }
FRlmScreenPtr RlmPopup_Warning(FRlmScreenPtr Behind, const FMCRichText& Message, TFunction<void(FRlmPopup&)> Go) { return Popup(MoveTemp(Behind), Warning(), Message, MoveTemp(Go)); }
FRlmScreenPtr RlmPopup_WarningOk(FRlmScreenPtr Behind, const FMCRichText& Message, TFunction<void(FRlmPopup&)> Go) { return Popup(MoveTemp(Behind), Warning(), Message, MoveTemp(Go), false); }
