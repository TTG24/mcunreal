// The settings of a Realm: name, how far one sees, where it runs, open or closed.
#include "Gui/MCOptionsList.h"
#include "Gui/MCRealmsPage.h"
#include "Player/MCOptions.h"

namespace RlmSettings
{
constexpr int32 Wide = 212, LongestName = 32; using FRange = FMCRealmsRange;
struct FFar final : FRlmSlider // a number of chunks
{
	FRange Of; int32 Had; static FMCOption Option(const FRange& R, int32 V) { FMCOption O; O.Type = FMCOption::Int; O.Value = V; O.Min = R.Min; O.Max = R.Max; return O; } static int32 At(const FRange& R, double S) { return (int32)MCOptionFromSlider(Option(R, 0), S); } int32 Now() const { return At(Of, S.Value); }
	FFar(const FRange& R, const TCHAR* Tip) : FRlmSlider(Wide, 20, MCOptionToSlider(Option(R, R.bCurrent ? R.Current : R.Default)), [R](double V) { return Rlm_T(TEXT("options.chunks"), { LexToString(At(R, V)) }); }, nullptr), Of(R), Had(R.bCurrent ? R.Current : R.Default) { Tooltip = Rlm_T(Tip); }
	bool KeyPressed(const FRlmKey& K) override { constexpr int32 Left = 1073741904, Right = 1073741903; if (K.Selection()) { S.bCanChangeValue = !S.bCanChangeValue; return true; } if (!S.bCanChangeValue || (K.Vk != Left && K.Vk != Right)) return false; SetValue(MCOptionToSlider(Option(Of, FMath::Clamp(Now() + (K.Vk == Left ? -1 : 1), Of.Min, Of.Max)))); return true; }
};
struct FTab final : FRlmConfigTab
{
	FRlmConfigureRef Configure; FMCRealmsServerRef Server; TArray<FMCRealmsRegionData> Regions; FMCRealmsRegionPref Where; bool bGoodName = true; TSharedPtr<FRlmScrollLayout> Scroll; TSharedPtr<FRlmBox> Name, About; TSharedPtr<FFar> Sees, Runs; TSharedPtr<FRlmString> WhereText; TSharedPtr<FRlmImage> WhereIcon; TSharedPtr<FRlmButton> Door;
	FTab(FRlmConfigureRef C, FMCRealmsServerRef S, const FMCRealmsTier* Tier, const TArray<FMCRealmsRegionData>& Q) : Configure(C), Server(S), Regions(Q)
	{
		TSharedRef<FRlmLinear> All = Rlm_Column(); All->Default.Pad(8); Scroll = Layout->Add(MakeShared<FRlmScrollLayout>(All, C->ContentHeight()), 0, 0); auto Named = [&All](const TCHAR* Key, const TSharedRef<FRlmNode>& Of) { TSharedRef<FRlmLinear> L = Rlm_Column(4); L->Add(MakeShared<FRlmString>(Rlm_T(Key))); L->Add(Of); All->Add(L); }; auto Box = [&Named](const TCHAR* Key) { TSharedRef<FRlmBox> B = MakeShared<FRlmBox>(Wide, 20, Rlm_T(Key)); B->SetMaxLength(LongestName); Named(Key, B); return B; };
		Name = Box(TEXT("mco.configure.world.name")); About = Box(TEXT("mco.configure.world.description")); Name->B.Formatters.Add([this](const FString& T, int32) { return bGoodName ? FMCRichText() : Rlm_Color(Rlm_Lit(T), 0xDF5050); }); Name->Responder = [this](const FString& V) { bGoodName = V.Len() && V == V.TrimStartAndEnd(); Name->Tooltip = bGoodName ? FMCRichText() : Rlm_T(TEXT("mco.configure.world.name.validation.whitespace")); };
		if (Tier) { Sees = MakeShared<FFar>(Tier->Render, TEXT("mco.configure.world.renderDistance.tooltip")); Named(TEXT("mco.configure.world.renderDistance"), Sees.ToSharedRef()); Runs = MakeShared<FFar>(Tier->Simulation, TEXT("mco.configure.world.simulationDistance.tooltip")); Named(TEXT("mco.configure.world.simulationDistance"), Runs.ToSharedRef()); }
		TSharedRef<FRlmLinear> R = Rlm_Column(); TSharedRef<FRlmEqual> Line = R->Add(MakeShared<FRlmEqual>(Wide, 9)); WhereText = Line->Add(MakeShared<FRlmString>(192, 9, FMCRichText())); WhereIcon = Line->Add(MakeShared<FRlmImage>(10, 8, MCRealms_QualityIcon(5), true)); R->Add(Rlm_Button(Rlm_T(TEXT("mco.configure.world.buttons.region_preference")), [this] { Rlm_SetScreen(RlmScr_Region(Configure, [this](const FMCRealmsRegionPref& P) { Place(P); }, Regions, Where)); }, Wide)); Named(TEXT("mco.configure.world.region_preference"), R);
		Door = All->Add(Rlm_Button(FMCRichText(), [this] { if (Server->State != EMCRealmsState::Open) { if (Save()) Configure->OpenTheWorld(false); return; } Rlm_SetScreen(RlmPopup_Custom(Configure, Rlm_T(TEXT("mco.configure.world.close.question.title")), Rlm_T(TEXT("mco.configure.world.close.question.line1")), [this](FRlmPopup&) { if (Save()) Configure->CloseTheWorld(); })); }, Wide)); UpdateData(S);
	}
	void DoLayout(const FRlmRect& R) override { Scroll->Arrange(); Scroll->SetMaxH(R.H - 2); FRlmGridTab::DoLayout(R); } void OnSelected(FMCRealmsServerRef S) override { UpdateData(S); } void OnDeselected(FMCRealmsServerRef) override { Save(); }
	void Place(const FMCRealmsRegionPref& P)
	{
		enum { NearPlayers, NearOwner, Chosen }; Where = P; const FMCRealmsRegionData* D = Regions.FindByPredicate([&P](const FMCRealmsRegionData& O) { return P.Region && O.Region == P.Region; }); WhereIcon->Id = MCRealms_QualityIcon(D ? D->Quality : 5); WhereIcon->bVisible = P.Preference == Chosen; WhereText->SetMsg(Rlm_Color(Rlm_T(P.Preference == Chosen && P.Region ? P.Region->Key : P.Preference == NearPlayers ? TEXT("realms.configuration.region_preference.automatic_player") : TEXT("realms.configuration.region_preference.automatic_owner")), 0xAAAAAA));
	}
	void UpdateData(FMCRealmsServerRef S) override { Server = S; if (S->RegionPref.Preference == 2 && !S->RegionPref.Region && Regions.Num()) S->RegionPref.Region = Regions[0].Region; Door->SetMsg(Rlm_T(S->State == EMCRealmsState::Open ? TEXT("mco.configure.world.buttons.close") : TEXT("mco.configure.world.buttons.open"))); Name->SetValue(S->bName ? S->Name : FString()); About->SetValue(S->Motd); Place(S->RegionPref); }
	bool Save()
	{
		const FString N = Name->Value().TrimStartAndEnd(); const int32 A = Sees ? Sees->Now() : 0, B = Runs ? Runs->Now() : 0; const bool bA = Sees && A != Sees->Had, bB = Runs && B != Runs->Had; if (Server->bName && N.Equals(Server->Name) && About->Value().Equals(Server->Motd) && Where == Server->RegionPref && !bA && !bB) return true;
		if (!Configure->SaveSettings(N, About->Value(), Where, bA ? &A : nullptr, bB ? &B : nullptr)) return false; if (Sees) Sees->Had = A; if (Runs) Runs->Had = B; return true;
	}
};
}
FRlmConfigTabRef RlmTab_Settings(FRlmConfigureRef Configure, FMCRealmsServerRef S, const FMCRealmsTier* Tier, const TArray<FMCRealmsRegionData>& Quality) { return MakeShared<RlmSettings::FTab>(MoveTemp(Configure), MoveTemp(S), Tier, Quality); }
