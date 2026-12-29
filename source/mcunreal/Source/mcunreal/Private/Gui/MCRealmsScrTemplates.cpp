// The ready worlds and minigames to choose from; more of them come as long as there are any.
#include "Gui/MCGuiDraw.h"
#include "Gui/MCRealmsPage.h"

namespace RlmReady
{
const TCHAR* const Creators = TEXT("https://aka.ms/MinecraftRealmsContentCreator"); constexpr int32 Soft = 0xFF808080, LinkInk = 0xFF3366BB; using FWorld = FMCRealmsTemplate;
struct FRow final : FRlmEntry
{
	FWorld Of; TArray<TSharedPtr<FRlmImageButton>> Links; TFunction<void()> Take; // from the right
	FRow(const FWorld& T, FRlmScreen& S, TFunction<void()> InTake) : Of(T), Take(MoveTemp(InTake)) { auto Link = [&](const FString& Url, const FString& Icon, const TCHAR* Key) { if (Url.IsEmpty()) return; const FMCRichText Tip = Rlm_T(Key); Links.Add_GetRef(MakeShared<FRlmImageButton>(15, 15, Icon, Icon + TEXT("_highlighted"), [&S, Url] { FRlmConfirmLink::Now(S.Self(), Url); }, Tip))->Tooltip = Tip; }; Link(T.Link, TEXT("icon/link"), TEXT("mco.template.info.tooltip")); Link(T.Trailer, TEXT("icon/video_link"), TEXT("mco.template.trailer.tooltip")); }
	TArray<FRlmPtr> Parts() override { TArray<FRlmPtr> R; for (const auto& L : Links) R.Add(L); return R; }
	bool MouseClicked(const FRlmMouse& M, bool bDouble) override { if (M.Button) return false; const bool bAgain = bDouble && IsFocused(); List->SetSelected(StaticCastSharedRef<FRlmEntry>(AsShared())); for (const auto& L : Links) if (L->MouseClicked(M, bDouble)) return true; if (bAgain) Take(); return true; }
	void Draw(FRlmG& G, bool) override
	{
		const int32 Px = CX(), Py = CY(), Tx = Px + 65, VersionW = MCGui_Width(Rlm_Lit(Of.Version)); G.L.Texture(Rlm_TemplateTexture(Of.Id, Of.Image, !Of.Image.IsEmpty()), Px + 1, Py + 2, 0, 0, 38, 38, 38, 38); G.L.Sprite(TEXT("widget/slot_frame"), Px, Py + 1, 40, 40); int32 At = CRight() - VersionW - 10; if (Of.Link.IsEmpty()) At -= 20; for (const auto& L : Links) { At -= 15; L->SetPos(At, Py); L->Render(G); At -= 5; }
		G.L.String(Rlm_Lit(Of.Name), Tx, Py + 5, -1); G.L.String(Rlm_Lit(Of.Version), CRight() - VersionW - 5, Py + 5, RlmInk::Grey); G.L.String(Rlm_Lit(Of.Author), Tx, Py + 19, RlmInk::Grey); if (!FRlmPage::Blank(Of.RecommendedPlayers)) G.L.String(Rlm_Lit(Of.RecommendedPlayers), Tx, CBottom() - 9, Soft);
	}
	FString Narration() override { return MCNarrate_Text(TEXT("narrator.select"), { FString::Join(TArray<FString>{ Of.Name, MCRealms_Text(TEXT("mco.template.select.narrate.authors"), { Of.Author }), Of.RecommendedPlayers, MCRealms_Text(TEXT("mco.template.select.narrate.version"), { Of.Version }) }, TEXT("\n")) }); }
};
struct FList final : FRlmList { TFunction<void()> Picked; using FRlmList::FRlmList; int32 RowW() const override { return 300; } void SetSelected(FRlmEntryPtr E) override { FRlmList::SetSelected(E); if (Picked) Picked(); } };
struct FScreen final : FRlmPage
{
	TFunction<void(const FWorld*)> Done; EMCRealmsWorldType Type; TArray<FMCRichText> Notes; FMCRealmsTemplateList Known; TSharedPtr<FRlmButton> Take, Watch, Maker; TArray<FRlmTextLine> Nothing; // Known: the last page that came
	FScreen(const FMCRichText& T, TFunction<void(const FWorld*)> D, EMCRealmsWorldType K, const FMCRealmsTemplateList* From, const TArray<FMCRichText>& N) : FRlmPage(T, nullptr), Done(MoveTemp(D)), Type(K), Notes(N) { if (From) Known = *From; else Known.Size = 10; }
	const FWorld* On() const { return Rows && Rows->Selected ? &static_cast<const FRow&>(*Rows->Selected).Of : nullptr; } void OnClose() override { Done(nullptr); } FString Narration() override { FString S = MCTextString(Title); for (const FMCRichText& N : Notes) S += TEXT("\n") + MCTextString(N); return S; }
	void Head() override { Layout.HeaderH = 33 + Notes.Num() * 13; TSharedRef<FRlmLinear> C = Rlm_Column(4); C->Default.Center(); Layout.Header->Add(C); C->Add(MakeShared<FRlmString>(Title)); for (const FMCRichText& N : Notes) C->Add(MakeShared<FRlmString>(N)); }
	void Build() override
	{
		TSharedRef<FRlmLinear> F = Foot(); auto Button = [&](const TCHAR* Key, TFunction<void()> Do) { return F->Add(Rlm_Button(Rlm_T(Key), MoveTemp(Do), 100)); }; Watch = Button(TEXT("mco.template.button.trailer"), [this] { FRlmConfirmLink::Now(Self(), On()->Trailer); }); Take = Button(TEXT("mco.template.button.select"), [this] { Choose(); }); F->Add(BackButton(100, TEXT("gui.cancel"))); Maker = Button(TEXT("mco.template.button.publisher"), [this] { FRlmConfirmLink::Now(Self(), On()->Link); });
		TSharedRef<FList> L = Use(MakeShared<FList>(true, W, Layout.ContentH(), Layout.HeaderH, 46)); More(Known); L->Picked = [this] { const FWorld* T = On(); Maker->bVisible = T && T->Link.Len(); Watch->bVisible = T && T->Trailer.Len(); Take->bActive = T != nullptr; }; L->Picked();
	}
	void Choose() { if (const FWorld* T = On()) { const FWorld Of = *T; Done(&Of); } } void More(const FMCRealmsTemplateList& P) { for (const FWorld& T : P.Templates) Rows->AddEntry(MakeShared<FRow>(T, *this, [this] { Choose(); })); } void Ready() override { Next(Known); }
	void Next(const FMCRealmsTemplateList& After)
	{
		MCRealms_Call<FMCRealmsTemplateList>([Page = After.Page + 1, Size = After.Size, K = Type](FMCRealmsClient& C, FMCRealmsFail& F) { return C.FetchTemplates(Page, Size, K, F); }, [this, To = TWeakPtr<FRlmList>(Rows), Keep = Self()](FMCRealmsTemplateList& V, FMCRealmsFail& F)
		{
			if (To.Pin() != Rows) return; const bool bNo = Failed(F, TEXT("get the ready worlds"), nullptr); if (!bNo && V.Templates.Num()) { More(V); Next(V); return; } if (Rows->Items.Num()) return; if (bNo) Nothing = Rlm_Decompose(MCRealms_Text(TEXT("mco.template.select.failure")), {}); else Nothing = Rlm_Decompose(MCRealms_Text(TEXT("mco.template.select.none"), { TEXT("%link") }), { { MCRealms_Text(TEXT("mco.template.select.none.linkTitle")), Creators } });
		});
	}
	bool Words(TFunctionRef<bool(const FRlmSegment&, int32 Px, int32 Py, int32 Wide)> F) const { int32 Py = 92; for (const FRlmTextLine& L : Nothing) { int32 Px = W / 2, All = 0; for (const FRlmSegment& S : L) All += MCGui_Width(Rlm_Lit(S.Text)); Px -= All / 2; for (const FRlmSegment& S : L) { const int32 Wide = MCGui_Width(Rlm_Lit(S.Text)); if (F(S, Px, Py, Wide)) return true; Px += Wide; } Py += 13; } return false; } // what stands there when there is nothing to choose
	void Render(FRlmG& G) override { FRlmPage::Render(G); Words([&G](const FRlmSegment& S, int32 Px, int32 Py, int32 Wide) { G.L.String(Rlm_Lit(S.Text), Px, Py, S.IsLink() ? LinkInk : -1); if (S.IsLink() && G.Over(Px, Py - 2, Wide, 10)) G.Tip({ Rlm_Lit(S.LinkUrl) }); return false; }); }
	bool MouseClicked(const FRlmMouse& M, bool bDouble) override { return Words([&](const FRlmSegment& S, int32 Px, int32 Py, int32 Wide) { if (!S.IsLink() || M.X < Px || M.X >= Px + Wide || M.Y < Py - 2 || M.Y >= Py + 8) return false; FRlmConfirmLink::Now(Self(), S.LinkUrl); return true; }) || FRlmPage::MouseClicked(M, bDouble); }
};
}
FRlmScreenPtr RlmScr_SelectTemplate(const FMCRichText& Title, TFunction<void(const FMCRealmsTemplate*)> Callback, EMCRealmsWorldType Type, const FMCRealmsTemplateList* Fetched, const TArray<FMCRichText>& Subtitle) { return MakeShared<RlmReady::FScreen>(Title, MoveTemp(Callback), Type, Fetched, Subtitle); }
