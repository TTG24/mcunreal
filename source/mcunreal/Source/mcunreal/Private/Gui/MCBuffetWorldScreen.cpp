#include "Gui/MCBuffetWorldScreen.h"
#include "Gui/MCGuiDraw.h"

namespace
{
constexpr int32 Wide = 220, Top = 40, Foot = 33; const TCHAR* const Known = TEXT("plains sunflower_plains snowy_plains ice_spikes meadow cherry_grove desert badlands eroded_badlands wooded_badlands savanna savanna_plateau windswept_savanna swamp mangrove_swamp mushroom_fields beach snowy_beach stony_shore river frozen_river ") // land and water
	TEXT("forest flower_forest birch_forest old_growth_birch_forest dappled_forest dark_forest pale_garden taiga snowy_taiga old_growth_pine_taiga old_growth_spruce_taiga jungle sparse_jungle bamboo_jungle windswept_hills windswept_gravelly_hills windswept_forest grove snowy_slopes frozen_peaks jagged_peaks stony_peaks ") // woods and hills
	TEXT("ocean deep_ocean warm_ocean lukewarm_ocean deep_lukewarm_ocean cold_ocean deep_cold_ocean frozen_ocean deep_frozen_ocean dripstone_caves lush_caves deep_dark sulfur_caves ice_caves nether_wastes warped_forest crimson_forest soul_sand_valley basalt_deltas the_end end_highlands end_midlands small_end_islands end_barrens the_void"); // seas, caves, the Nether and the End
const TArray<FString>& Names() { static const TArray<FString> All = [] { TArray<FString> A; FString(Known).ParseIntoArray(A, TEXT(" ")); return A; }(); return All; }
}
bool MCBiome_Exists(const FString& Id) { FString Name = Id; Name.RemoveFromStart(TEXT("minecraft:"), ESearchCase::CaseSensitive); return Names().ContainsByPredicate([&](const FString& B) { return B.Equals(Name, ESearchCase::CaseSensitive); }); }

void FMCBuffetWorldScreen::Open(const FString& Biome)
{
	Search = FMCEditBox(); Search.Y = 18; Search.W = 200; Search.H = 15; Search.Hint = MCLang(TEXT("createWorld.customize.buffet.search")); List.To(0); List.bHeld = false; Focus = -1; Find(); const FString Now = Biome.IsEmpty() ? TEXT("minecraft:plains") : Biome; Row = Shown.IndexOfByPredicate([&](const FBiome& B) { return B.Id == Now; });
}
void FMCBuffetWorldScreen::Find() // those with the words of the search in their name, in the order of the alphabet
{
	Shown.Reset(); Row = -1; for (const FString& N : Names()) { FBiome B; B.Id = TEXT("minecraft:") + N; const FString Key = TEXT("biome.minecraft.") + N; B.Name = MCLang_Has(*Key) ? MCLang(*Key) : B.Id; if (Search.Value.IsEmpty() || B.Name.Contains(Search.Value)) Shown.Add(MoveTemp(B)); } Shown.StableSort([](const FBiome& A, const FBiome& B) { return FText::FromString(A.Name).CompareTo(FText::FromString(B.Name)) < 0; });
}
void FMCBuffetWorldScreen::Take(int32 I) { if (!Shown.IsValidIndex(I)) return; Row = I; List.Show(I); }
TArray<FMCButton> FMCBuffetWorldScreen::Buttons() const { const int32 X = List.GuiW / 2, Y = List.Bottom + 6; return { MCMenu_Button(Done, TEXT("gui.done"), X - 154, Y, 150, Focus == Done, Row >= 0), MCMenu_Button(Cancel, TEXT("gui.cancel"), X + 4, Y, 150, Focus == Cancel) }; }
void FMCBuffetWorldScreen::Press(int32 Id) { if (Id == Done && Shown.IsValidIndex(Row) && OnDone) OnDone(FString(Shown[Row].Id)); if (Id == Cancel && OnCancel) OnCancel(); }

void FMCBuffetWorldScreen::Draw(FMCGuiList& L, int32 W, int32 H, int32 Mx, int32 My, double NowMs)
{
	List.Fit(W, Top, H - Foot, Wide, 15, Shown.Num()); L.MenuBackground(W, H, false); L.Centered(MCPlainText(MCLang(TEXT("createWorld.customize.buffet.title"))), W / 2, 6, -1); Search.X = (W - Search.W) / 2; Search.bFocused = Focus == Typing; Search.Draw(L, NowMs); const int32 Over = List.RowAt(Mx, My); List.Begin(L);
	for (int32 I = 0; I < Shown.Num(); ++I) if (List.Sees(I)) { if (I == Row || I == Over) List.Mark(L, I, I == Row && Focus == Choosing); L.String(MCPlainText(Shown[I].Name), List.X() + 7, List.Y(I) + 4, -1); } List.End(L); for (const FMCButton& B : Buttons()) B.Draw(L, Mx, My, NowMs);
}
bool FMCBuffetWorldScreen::Click(double Mx, double My)
{
	if (List.Press(Mx, My)) return true; if (Mx >= Search.X && My >= Search.Y && Mx < Search.X + Search.W && My < Search.Y + Search.H) { Focus = Typing; Search.bFocused = true; Search.Click(Mx, false); return true; } if (const int32 I = List.RowAt(Mx, My); I >= 0) { Focus = Choosing; Take(I); return true; } for (const FMCButton& B : Buttons()) if (B.Hit(Mx, My)) { Press(B.Id); return true; } return false;
}
bool FMCBuffetWorldScreen::Key(int32 Vk, bool bShift, bool bCtrl, FString& Clip)
{
	using namespace MCMenuKey; if (Vk == Esc) { Press(Cancel); return true; } if (Tabs(Vk)) { Focus = Next(Focus, Parts, bShift); if (Focus == Choosing && Row < 0) Take(bShift ? Shown.Num() - 1 : 0); return true; } if (Focus == Choosing) { if (const int32 By = Way(Vk)) Take(List.Step(Row, By)); }
	else if (Focus == Typing) { const FString Was = Search.Value; Search.bFocused = true; Search.Key(Vk, bShift, bCtrl, Clip); if (Search.Value != Was) Find(); } else if (Presses(Vk)) Press(Focus); return true;
}
void FMCBuffetWorldScreen::Char(TCHAR C) { if (Focus != Typing) return; const FString Was = Search.Value; Search.bFocused = true; Search.Char(C); if (Search.Value != Was) Find(); }
