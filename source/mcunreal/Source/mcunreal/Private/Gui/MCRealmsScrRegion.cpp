// Where in the world a Realm should run.
#include "Gui/MCRealmsPage.h"

namespace RlmRegion
{
enum { NearPlayers, NearOwner, Chosen };
struct FRow final : FRlmEntry
{
	FMCRealmsRegionPref Of; FMCRichText Name; int32 Quality; TFunction<void()> Done; FRow(const FMCRealmsRegionPref& P, int32 Q, TFunction<void()> D) : Of(P), Name(Rlm_T(P.Region ? P.Region->Key : P.Preference == NearPlayers ? TEXT("realms.configuration.region_preference.automatic_player") : TEXT("realms.configuration.region_preference.automatic_owner"))), Quality(Q), Done(MoveTemp(D)) {}
	FString Narration() override { return MCRealms_Text(TEXT("narrator.select"), { MCTextString(Name) }); } void Draw(FRlmG& G, bool) override { G.L.String(Name, CX() + 5, CY() + 2, -1); if (Of.Region) G.L.Sprite(MCRealms_QualityIcon(Quality), CRight() - 18, CY() + 2, 10, 8); }
	void Take() { Rlm_Click(); const TFunction<void()> D = Done; D(); } bool MouseClicked(const FRlmMouse& M, bool bDouble) override { if (M.Button) return false; List->SetSelected(StaticCastSharedRef<FRlmEntry>(AsShared())); if (bDouble) Take(); return true; } bool KeyPressed(const FRlmKey& K) override { if (!K.Selection()) return FRlmEntry::KeyPressed(K); Take(); return true; }
};
struct FList final : FRlmList { TFunction<void()> Picked; using FRlmList::FRlmList; void SetSelected(FRlmEntryPtr E) override { FRlmList::SetSelected(E); if (Picked) Picked(); } };
struct FScreen final : FRlmPage
{
	TFunction<void(const FMCRealmsRegionPref&)> Apply; TArray<FMCRealmsRegionData> Known; FMCRealmsRegionPref Now; TSharedPtr<FRlmButton> Done;
	FScreen(FRlmScreenPtr B, TFunction<void(const FMCRealmsRegionPref&)> A, const TArray<FMCRealmsRegionData>& Q, const FMCRealmsRegionPref& P) : FRlmPage(Rlm_T(TEXT("mco.configure.world.region_preference.title")), B), Apply(MoveTemp(A)), Known(Q), Now(P) {}
	void Finish() { Apply(Now); OnClose(); }
	void Build() override
	{
		TSharedRef<FRlmLinear> F = Foot(); Done = F->Add(Rlm_Button(Rlm_T(TEXT("gui.done")), [this] { Finish(); })); F->Add(BackButton(150, TEXT("gui.cancel"))); TSharedRef<FList> L = Use(MakeShared<FList>(true, W, Layout.ContentH(), Layout.HeaderH, 16)); auto Add = [&](int32 How, const FMCRealmsRegion* R, int32 Q) { L->AddEntry(MakeShared<FRow>(FMCRealmsRegionPref{ How, R }, Q, [this] { Finish(); })); if (L->Items.Last() && static_cast<FRow&>(*L->Items.Last()).Of == Now) L->SetSelected(L->Items.Last()); };
		Add(NearPlayers, nullptr, 0); Add(NearOwner, nullptr, 0); for (const FMCRealmsRegionData& D : Known) if (D.Region) Add(Chosen, D.Region, D.Quality); L->Picked = [this] { if (Rows->Selected) Now = static_cast<FRow&>(*Rows->Selected).Of; Done->bActive = Rows->Selected.IsValid(); }; L->Picked();
	}
};
}
FRlmScreenPtr RlmScr_Region(FRlmScreenPtr Parent, TFunction<void(const FMCRealmsRegionPref&)> Apply, const TArray<FMCRealmsRegionData>& Quality, const FMCRealmsRegionPref& Current) { return MakeShared<RlmRegion::FScreen>(MoveTemp(Parent), MoveTemp(Apply), Quality, Current); }
