// What Realms is, for those who have none yet.
#include "Gui/MCGuiDraw.h"
#include "Gui/MCRealmsPage.h"

namespace RlmOffer
{
const TCHAR* const TryUrl = TEXT("https://aka.ms/startjavarealmstrial"); const TCHAR* const BuyUrl = TEXT("https://aka.ms/BuyJavaRealms"); constexpr int32 TextW = 182, PictureW = 80, PictureH = 45;
struct FRow final : FRlmEntry
{
	FString Picture; TArray<FMCRichText> Texts; FRow(const FString& P, const TArray<FMCRichText>& T) : Picture(P), Texts(T) {} // no picture: the words are in the middle, an icon before the second line
	int32 Tall() const { int32 Sum = 2 + 2 * Texts.Num(); for (const FMCRichText& T : Texts) Sum += FRlmLines::Make(T, TextW).Lines.Num() * 9; return 16 + (Picture.IsEmpty() ? Sum : FMath::Max(PictureH, Sum)); }
	void Draw(FRlmG& G, bool) override
	{
		int32 Py = CY() + 4; if (Picture.Len()) G.L.Texture(Picture, CX() + 4, Py, 0, 0, PictureW, PictureH, PictureW, PictureH); for (int32 I = 0; I < Texts.Num(); ++I) { const int32 Px = Picture.Len() ? CX() + PictureW + 20 : CXMid() - FMath::Min(TextW, MCGui_Width(Texts[I])) / 2; if (I && Picture.IsEmpty()) G.L.Sprite(TEXT("icon/trial_available"), Px - 12, Py, 8, 8); Py = FRlmLines::Make(Texts[I], TextW).Draw(G.L, false, Px, Py) + (I ? 2 : 4); }
	}
	FString Narration() override { return MCNarrate_Text(TEXT("narrator.select"), { FString::JoinBy(Texts, TEXT("\n"), [](const FMCRichText& T) { return MCTextString(T); }) }); }
};
struct FList final : FRlmList { using FRlmList::FRlmList; int32 RowW() const override { return 290; } };
struct FScreen final : FRlmPage
{
	bool bTrial, bAny = false, bGone = false; TFunction<void()> Join, Open; TSharedPtr<FRlmHeader> Top; TSharedPtr<FMCRealmsSubscriptionSet> Data; // Open: there is a Realm now
	FScreen(FRlmScreenPtr B, bool b, TFunction<void()> J, TFunction<void()> O) : FRlmPage(Rlm_T(TEXT("mco.selectServer.purchase")), B), bTrial(b), Join(MoveTemp(J)), Open(MoveTemp(O)) {} static FMCRichText Say_(const TCHAR* Key) { return Rlm_T(*(FString(TEXT("mco.pdp.")) + Key)); }
	void Head() override
	{
		constexpr int32 Tall = 44; Layout.HeaderH = Tall; if (!Top) Top = Rlm_MakeHeader(AsShared(), [this] { if (Join) Join(); }); Layout.Header->Add(Top->CreateLayout(Rlm_Logo(), Tall, 4)); FMCRealmsData& D = FMCRealmsData::Get(); Data = MakeShared<FMCRealmsSubscriptionSet>(); if (Open) Data->Subscribe<TArray<FMCRealmsServerRef>>(D.ServerList, [this](const TArray<FMCRealmsServerRef>& All) { bAny = All.Num() > 0; });
		Data->Subscribe<int32>(D.PendingInvites, [this](const int32& N) { Top->SetPendingInvites(N); }); Data->Subscribe<bool>(D.Trial, [this](const bool& b) { bTrial = b; }); Data->Subscribe<FString>(D.News, [this, &D](const FString& Link) { D.UpdateUnreadNews(Link); Top->SetNews(D.NewsLink, D.bUnreadNews); });
	}
	void Build() override
	{
		Use(MakeShared<FList>(true, W, Layout.ContentH(), Layout.HeaderH, 45)); auto Add = [this](const TCHAR* Picture, const TArray<FMCRichText>& T) { const TSharedRef<FRow> R = MakeShared<FRow>(Picture, T); Rows->AddEntry(R, R->Tall()); }; TArray<FMCRichText> First{ Rlm_Underline(Say_(TEXT("trial.title"))) }; if (bTrial) First.Add(Say_(TEXT("trial.description"))); Add(TEXT(""), First); Add(TEXT("textures/gui/realms/friends.png"), { Rlm_Bold(Say_(TEXT("friends.title"))), Say_(TEXT("friends.description")) }); Add(TEXT("textures/gui/realms/minigames.png"), { Rlm_Bold(Say_(TEXT("minigames.title"))), Say_(TEXT("minigames.description")) });
		Add(TEXT("textures/gui/realms/private_server.png"), { Rlm_Bold(Say_(TEXT("private.title"))), Say_(TEXT("private.backups")), Say_(TEXT("private.easyToManage")), Say_(TEXT("private.worldSlots")), Say_(TEXT("private.secure")) }); TSharedRef<FRlmLinear> F = Foot(); if (bTrial) F->Add(TSharedRef<FRlmButton>(MakeShared<FRlmRealmsButton>(Say_(TEXT("tryForFree")), [this] { FRlmConfirmLink::Now(Self(), TryUrl); }))); else F->Add(Rlm_Button(Title, [this] { FRlmConfirmLink::Now(Self(), BuyUrl); })); F->Add(BackButton());
	}
	void Tick() override { const bool Had = bTrial; if (Data) Data->Tick(); if (Rlm_Screen().Get() != this) return; if (Had != bTrial) Rebuild(); else if (bAny && Open && !bGone) { bGone = true; Open(); } }
};
}
FRlmScreenPtr RlmScr_Pdp(FRlmScreenPtr Last, bool bTrial, TFunction<void()> OpenJoin, TFunction<void()> OpenWhenAvailable) { return MakeShared<RlmOffer::FScreen>(MoveTemp(Last), bTrial, MoveTemp(OpenJoin), MoveTemp(OpenWhenAvailable)); }
