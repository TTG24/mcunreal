#include "Gui/MCDebugOptionsScreen.h"
#include "Dom/JsonObject.h"
#include "Gui/MCChat.h"
#include "Gui/MCGuiDraw.h"
#include "Gui/MCHud.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Player/MCOptions.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

FMCDebugLines GMCDebugEntries; FMCDebugLinesPage GMCDebugOptionsScreen;
namespace
{
constexpr int32 High = 20, Wide = 350, Top = 61, Foot = 33, ButtonW = 60, Texts = 0, Pictures = 1; struct FLine { FString Name; int32 Group; bool bHarmless; }; // bHarmless: also shown when the server hides where one is
const TArray<FLine>& Lines() // by group, then by name
{
	static const TArray<FLine> All = []
	{
		TArray<FLine> R; auto Add = [&R](const TCHAR* Names, int32 Group, bool bHarmless) { TArray<FString> N; FString(Names).ParseIntoArray(N, TEXT(" ")); for (FString& S : N) R.Add({ MoveTemp(S), Group, bHarmless }); };
		Add(TEXT("fps tps memory detailed_memory game_version system_specs gpu_utilization simple_performance_impactors chunk_render_stats chunk_source_stats entity_render_stats player_section_position lightmap_texture sound_cache"), Texts, true);
		Add(TEXT("player_position player_speed biome heightmap light_levels local_difficulty day_count looking_at_block_state looking_at_block_tags looking_at_fluid_state looking_at_fluid_tags looking_at_entity looking_at_entity_tags chunk_generation_stats chunk_section_status chunk_load_status entity_spawn_counts particle_render_stats sound_mood post_effects environment_attribute"), Texts, false);
		Add(TEXT("3d_crosshair chunk_borders chunk_section_octree chunk_section_paths chunk_section_visibility entity_hitboxes visualize_block_light_levels visualize_chunks_on_server visualize_collision_boxes visualize_entity_supporting_blocks visualize_environment_attribute visualize_heightmap visualize_sky_light_levels visualize_sky_light_sections visualize_solid_faces visualize_water_levels"), Pictures, false);
		R.Sort([](const FLine& A, const FLine& B) { return A.Group != B.Group ? A.Group < B.Group : A.Name < B.Name; }); return R;
	}(); return All;
}
const TCHAR* const WhenNames[] = { TEXT("alwaysOn"), TEXT("inOverlay"), TEXT("never") }; const TCHAR* const ProfileNames[] = { TEXT("default"), TEXT("performance") }; template <int32 N> int32 IndexIn(const TCHAR* const (&Names)[N], const FString& S) { for (int32 I = 0; I < N; ++I) if (S == Names[I]) return I; return -1; }
FString File() { return FPaths::ProjectSavedDir() / TEXT("debug-profile.json"); } bool Hides() { return GMCHud.bReducedDebug || GMCOptions.Get(TEXT("reducedDebugInfo")) != 0; } FMCRichText Styled(const FString& S, int32 Color) { FMCRichText T = MCPlainText(S); for (FMCTextRun& R : T) { R.bHasColor = true; R.Color = Color; } return T; }
FAutoConsoleCommand SetLine(TEXT("mc.test.f3entry"), TEXT("mc.test.f3entry NAME 0|1|2 - always, with F3, never"), FConsoleCommandWithArgsDelegate::CreateStatic([](const TArray<FString>& A) { if (A.Num() == 2) GMCDebugEntries.SetStatus(A[0], FCString::Atoi(*A[1])); }));
}
bool MCDebugEntryAllowed(const TCHAR* Name, bool bReduced) { return !bReduced || Lines().ContainsByPredicate([Name](const FLine& E) { return E.bHarmless && E.Name == Name; }); }
void FMCDebugLines::Take(int32 InProfile)
{
	Profile = InProfile; Set.Reset(); TArray<FString> Names; FString(Profile == Speed ? TEXT("tps gpu_utilization memory simple_performance_impactors") : TEXT("3d_crosshair game_version tps fps memory system_specs player_position player_section_position simple_performance_impactors")).ParseIntoArray(Names, TEXT(" ")); for (const FString& N : Names) Set.Add(N, WithF3); if (Profile == Speed) Set.Add(TEXT("fps"), Always);
}
void FMCDebugLines::Load() // a file that can't be read is replaced by the usual lines
{
	FString Text; if (!FFileHelper::LoadFileToString(Text, *File())) { Take(Usual); return; } TSharedPtr<FJsonObject> Root; bool bGood = FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Root) && Root.IsValid(); FString Named; const TSharedPtr<FJsonObject>* Mine = nullptr;
	if (bGood && Root->TryGetStringField(TEXT("profile"), Named)) { const int32 P = IndexIn(ProfileNames, Named); if (P >= 0) { Take(P); return; } bGood = false; } Set.Reset(); Profile = Own; if (bGood && Root->TryGetObjectField(TEXT("custom"), Mine)) for (const auto& One : (*Mine)->Values) { FString When, Name(*One.Key); Name.RemoveFromStart(TEXT("minecraft:")); const int32 W = One.Value->TryGetString(When) ? IndexIn(WhenNames, When) : -1; if (W < 0) { bGood = false; break; } Set.Add(Name, W); } if (!bGood) { Take(Usual); Save(); }
}
void FMCDebugLines::Save() const
{
	FString Out; if (Profile != Own) Out = FString::Printf(TEXT("{\"profile\":\"%s\"}"), ProfileNames[Profile]); else { TArray<FString> All; for (const auto& One : Set) All.Add(FString::Printf(TEXT("\"minecraft:%s\":\"%s\""), *One.Key, WhenNames[FMath::Clamp(One.Value, 0, 2)])); Out = TEXT("{\"custom\":{") + FString::Join(All, TEXT(",")) + TEXT("}}"); } FFileHelper::SaveStringToFile(Out, *File());
}
bool FMCDebugLines::AnyAlwaysOn() const { static bool bRead = false; if (!bRead) { bRead = true; GMCDebugEntries.Load(); } for (const auto& One : Set) if (One.Value == Always) return true; return false; }
bool FMCDebugLines::IsEnabledByStatus(const FString& Name) const { const int32 S = GetStatus(Name); return (S == Always || (S == WithF3 && GMCF3Open)) && MCDebugEntryAllowed(*Name, Hides()); }

void FMCDebugLinesPage::Open() { bOpen = true; Search = FMCEditBox(); Search.W = 116; Search.H = 20; Search.Hint = MCLang(TEXT("debug.options.search")); Search.bFocused = true; Pane = FMCScrollPane(); Find(); }
void FMCDebugLinesPage::Find() { Rows.Reset(); int32 Group = -1; for (int32 I = 0; I < Lines().Num(); ++I) { const FLine& E = Lines()[I]; if (!Search.Value.IsEmpty() && !E.Name.Contains(Search.Value)) continue; if (E.Group != Group) Rows.Add(-1 - (Group = E.Group)); Rows.Add(I); } Pane.All = Rows.Num() * High; Pane.To(Pane.At); }
TArray<FMCButton> FMCDebugLinesPage::Buttons() const // Id: 0 to 2 below the list, then three for each row
{
	using D = FMCDebugLines; const int32 X = (GuiW - 308) / 2, Y = GuiH - 26, P = GMCDebugEntries.Profile; TArray<FMCButton> R = { MCMenu_Button(0, TEXT("debug.options.profile.default"), X, Y, 120, false, P != D::Usual), MCMenu_Button(1, TEXT("debug.options.profile.performance"), X + 124, Y, 120, false, P != D::Speed), MCMenu_Button(2, TEXT("gui.done"), X + 248, Y, 60) };
	static const struct { int32 When; const TCHAR* Key; int32 Color; } Three[] = { { D::Never, TEXT("options.off"), 0xFFFFFF }, { D::WithF3, TEXT("debug.entry.overlay"), 0x000055 }, { D::Always, TEXT("debug.entry.always"), 0xDF5050 } };
	for (int32 I = 0; I < Rows.Num(); ++I) if (const int32 At = Pane.First() + I * High; Rows[I] >= 0 && Pane.Sees(At, High)) for (int32 K = 0; K < 3; ++K) { const bool bIs = GMCDebugEntries.GetStatus(Lines()[Rows[I]].Name) == Three[K].When; FMCButton B = MCMenu_Button(3 + I * 3 + Three[K].When, Styled(MCLang(Three[K].Key), bIs ? Three[K].Color : 0xBABABA), Pane.X + Wide - (3 - K) * ButtonW, At, ButtonW, false, !bIs); B.H = 16; R.Add(B); } return R;
}
void FMCDebugLinesPage::Press(int32 Id) { if (Id == 2) bOpen = false; else if (Id < 2) { GMCDebugEntries.Take(Id); GMCDebugEntries.Save(); } else if (const int32 Row = (Id - 3) / 3; Rows.IsValidIndex(Row)) GMCDebugEntries.SetStatus(Lines()[Rows[Row]].Name, (Id - 3) % 3); }

void FMCDebugLinesPage::Draw(FMCGuiList& L, int32 W, int32 H, int32 Mx, int32 My, double NowMs)
{
	GuiW = W; GuiH = H; Pane.Fit(W / 2 - Wide / 2, Top, Wide, H - Top - Foot, Rows.Num() * High); L.MenuBackground(W, H, true); const FMCRichText Title = MCPlainText(MCLang(TEXT("debug.options.title"))); TArray<FMCRichText> Warning; MCGui_Split(Styled(MCLang(TEXT("debug.options.warning")), 0xDF5050), Wide, Warning);
	const int32 TitleW = L.WidthOf(Title), X = (W - TitleW) / 2, Y = (Top - 28 - Warning.Num() * 9) / 2; L.String(Title, X, Y + 5, -1); Search.X = X + TitleW + 8; Search.Y = Y; Search.Draw(L, NowMs); for (int32 I = 0; I < Warning.Num(); ++I) L.Centered(Warning[I], W / 2, Y + 28 + I * 9, -1);
	const TArray<FMCButton> All = Buttons(); const bool bIn = Pane.Over(Mx, My), bHides = Hides(); FMCButton Why; L.Clip(Pane.X, Top, Pane.X + Wide, Top + Pane.H); for (int32 I = 0; I < Rows.Num(); ++I)
	{
		const int32 At = Pane.First() + I * High; if (!Pane.Sees(At, High)) continue; if (Rows[I] < 0) { FMCRichText T = MCPlainText(MCLang(Rows[I] == -1 - Texts ? TEXT("debug.options.category.text") : TEXT("debug.options.category.renderer"))); for (FMCTextRun& R : T) R.bBold = R.bUnderlined = true; L.Centered(T, W / 2, At + 5, -1); continue; }
		const FString& Name = Lines()[Rows[I]].Name; const bool bMay = MCDebugEntryAllowed(*Name, bHides); FMCRichText T = MCPlainText(Name); if (!bMay) { T = Styled(Name, 0x808080); T[0].bItalic = true; Why = MCMenu_Button(93500 + I, FMCRichText(), Pane.X, At, Wide - 3 * ButtonW); if (bIn && Why.X <= Mx && Mx < Why.X + Why.W && My >= At && My < At + High) { Why.TooltipKey = TEXT("debug.options.notAllowed.tooltip"); MCWidgetTooltip(L, Why, Mx, My, NowMs, W, H); } } L.String(T, Pane.X, At + 5, -1);
	}
	for (int32 I = 3; I < All.Num(); ++I) All[I].Draw(L, bIn ? Mx : -1, bIn ? My : -1, NowMs); L.Unclip(); Pane.Bar(L); for (int32 I = 0; I < 3; ++I) All[I].Draw(L, Mx, My, NowMs);
}
bool FMCDebugLinesPage::Click(double Mx, double My, int32 Button)
{
	if (!bOpen) return false; Search.bFocused = Mx >= Search.X && My >= Search.Y && Mx < Search.X + Search.W && My < Search.Y + Search.H; if (Search.bFocused) { Search.Click(Mx, false); return true; } if (Button || Pane.Press(Mx, My)) return true; const bool bIn = Pane.Over(Mx, My); for (const FMCButton& B : Buttons()) if ((bIn || B.Id < 3) && B.Hit(Mx, My)) { Press(B.Id); break; } return true;
}
bool FMCDebugLinesPage::Key(int32 Vk, bool bShift, bool bCtrl, FString& Clip) { if (!bOpen) return false; if (Vk == MCMenuKey::Esc) { bOpen = false; return true; } if (!Search.bFocused) return false; Search.Key(Vk, bShift, bCtrl, Clip); Find(); return true; }
