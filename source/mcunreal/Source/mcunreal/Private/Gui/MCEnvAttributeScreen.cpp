#include "Gui/MCEnvAttributeScreen.h"
#include "Dom/JsonObject.h"
#include "Gui/MCGuiDraw.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "World/MCEnvironment.h"

FString GMCEnvAttrSelected; FMCEnvironmentPage GMCEnvAttributeScreen;
namespace
{
enum EKind : uint8 { Place, Biome, Timeline, Weather, Flash }; const TCHAR* const None = TEXT("(none)"); TMap<FString, TSet<int32>> Off; // Off: the layers that were taken out
const TArray<FString>& Names()
{
	static const TArray<FString> All = []
	{
		TArray<FString> R; auto Add = [&R](const TCHAR* Of, const TCHAR* Words) { TArray<FString> N; FString(Words).ParseIntoArray(N, TEXT(" ")); for (const FString& S : N) R.Add(FString::Printf(TEXT("minecraft:%s/%s"), Of, *S)); };
		Add(TEXT("audio"), TEXT("ambient_sounds background_music firefly_bush_sounds music_volume"));
		Add(TEXT("gameplay"), TEXT("baby_villager_activity bed_rule bees_stay_in_hive can_pillager_patrol_spawn can_start_raid cat_waking_up_gift_chance creaking_active creature_world_gen_spawn_probability eyeblossom_open fast_lava increased_fire_burnout monsters_burn natural_mob_spawns nether_portal_spawns_piglin piglins_zombify respawn_anchor_works sky_light_level snow_golem_melts straw_bed_rule surface_slime_spawn_chance turtle_egg_hatch_chance villager_activity water_evaporates"));
		Add(TEXT("visual"), TEXT("ambient_light_color ambient_particles block_light_tint cloud_color cloud_fog_end_distance cloud_height default_dripstone_particle fog_color fog_end_distance fog_start_distance has_sky_occluder moon_angle moon_phase night_vision_color sky_color sky_fog_end_distance sky_light_color sky_light_factor star_angle star_brightness sun_angle sunrise_sunset_color water_fog_color water_fog_end_distance water_fog_start_distance")); return R;
	}(); return All;
}
FString Last(const FString& Id) { int32 At; return Id.FindLastChar('/', At) ? Id.Mid(At + 1) : Id; } bool Holds(const TSharedPtr<FJsonObject>& O, const TCHAR* Part, const FString& Id) { const TSharedPtr<FJsonObject>* P = nullptr; return O.IsValid() && O->TryGetObjectField(Part, P) && (*P)->HasField(Id); } TSharedPtr<FJsonObject> In(const TSharedPtr<FJsonObject>& O, const FString& Name) { const TSharedPtr<FJsonObject>* P = nullptr; return O.IsValid() && O->TryGetObjectField(Name, P) ? *P : nullptr; }
TArray<uint8> LayersOf(const FString& Id) // what the value is made of here, from the first to the last
{
	TArray<uint8> R; FString Text; TSharedPtr<FJsonObject> Root; if (!FFileHelper::LoadFileToString(Text, *(FPaths::ProjectContentDir() / TEXT("MCUnreal/Data/mcenv.json"))) || !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Root)) return R; const FMCEnvironment& Env = FMCEnvironment::Get(); const FString Here = Env.DimensionType();
	if (const TSharedPtr<FJsonObject> Dim = In(In(Root, TEXT("dimension_types")), Here)) { if (Holds(Dim, TEXT("attributes"), Id)) R.Add(Place); if (const auto All = In(Root, TEXT("biomes"))) for (const auto& B : All->Values) if (Holds(B.Value->AsObject(), TEXT("attributes"), Id)) { R.Add(Biome); break; } TArray<FString> Lines; Dim->TryGetStringArrayField(TEXT("timelines"), Lines); for (const FString& T : Lines) if (Holds(In(In(Root, TEXT("timelines")), T), TEXT("tracks"), Id)) R.Add(Timeline); if (MCEnvIsWeatherAttr(Id) && Env.HasSkyLight() && Here == TEXT("minecraft:overworld")) R.Add(Weather); }
	const FString Name = Last(Id); if (Name == TEXT("sky_color") || Name == TEXT("sky_light_factor")) R.Add(Flash); return R;
}
}
const TCHAR* MCEnvLayerKindName(uint8 Kind) { static const TCHAR* const All[] = { TEXT("Constant"), TEXT("Biome"), TEXT("Timeline"), TEXT("Time-based"), TEXT("Time-based") }; return All[Kind < UE_ARRAY_COUNT(All) ? Kind : 0]; }
bool MCEnvLayerIsDisabled(const FString& Id, int32 Layer) { const TSet<int32>* S = Off.Find(Id); return S && S->Contains(Layer); } bool MCEnvAnyLayerDisabled(const FString& Id) { const TSet<int32>* S = Off.Find(Id); return S && S->Num(); }
bool MCEnvIsWeatherAttr(const FString& Id) { static const TSet<FString> All = { TEXT("sky_color"), TEXT("fog_color"), TEXT("cloud_color"), TEXT("sky_light_level"), TEXT("sky_light_color"), TEXT("sky_light_factor"), TEXT("star_brightness"), TEXT("sunrise_sunset_color"), TEXT("bees_stay_in_hive") }; return All.Contains(Last(Id)); }
const TCHAR* MCEnvAttrTypeName(const FString& Id)
{
	static const struct { const TCHAR* Name; const TCHAR* Type; } Named[] = { { TEXT("villager_activity"), TEXT("activity") }, { TEXT("baby_villager_activity"), TEXT("activity") }, { TEXT("ambient_particles"), TEXT("ambient_particles") }, { TEXT("ambient_sounds"), TEXT("ambient_sounds") }, { TEXT("background_music"), TEXT("background_music") }, { TEXT("bed_rule"), TEXT("bed_rule") }, { TEXT("straw_bed_rule"), TEXT("bed_rule") }, { TEXT("natural_mob_spawns"), TEXT("mob_spawn_settings") }, { TEXT("moon_phase"), TEXT("moon_phase") }, { TEXT("default_dripstone_particle"), TEXT("particle") }, { TEXT("eyeblossom_open"), TEXT("tri_state") }, { TEXT("cloud_color"), TEXT("argb_color") }, { TEXT("sunrise_sunset_color"), TEXT("argb_color") }, { TEXT("block_light_tint"), TEXT("rgb_color") } };
	static const struct { const TCHAR* End; const TCHAR* Type; } Ends[] = { { TEXT("_color"), TEXT("rgb_color") }, { TEXT("_angle"), TEXT("angle_degrees") }, { TEXT("_distance"), TEXT("float") }, { TEXT("_height"), TEXT("float") }, { TEXT("_factor"), TEXT("float") }, { TEXT("_brightness"), TEXT("float") }, { TEXT("_volume"), TEXT("float") }, { TEXT("_chance"), TEXT("float") }, { TEXT("_probability"), TEXT("float") }, { TEXT("_level"), TEXT("float") } };
	const FString Name = Last(Id); for (const auto& N : Named) if (Name == N.Name) return N.Type; for (const auto& E : Ends) if (Name.EndsWith(E.End)) return E.Type; return TEXT("boolean");
}
int32 MCEnvAttrShape(const FString& Id) { static const TMap<FString, int32> All = { { TEXT("boolean"), 0 }, { TEXT("float"), 1 }, { TEXT("angle_degrees"), 1 }, { TEXT("rgb_color"), 3 }, { TEXT("argb_color"), 4 } }; const int32* S = All.Find(MCEnvAttrTypeName(Id)); return S ? *S : 2; }

void FMCEnvironmentPage::Open() { bOpen = true; Tab = Values; bOnList = false; for (FMCRowList& One : Lists) { One = FMCRowList(); One.bPlayed = true; } Search = FMCEditBox(); Search.H = 15; Search.Hint = TEXT("Search"); Search.bFocused = true; Find(); }
void FMCEnvironmentPage::Find() { Rows = { None }; Rows.Append(Names().FilterByPredicate([this](const FString& N) { return Search.Value.IsEmpty() || N.Contains(Search.Value); })); Fit(); }
void FMCEnvironmentPage::Fit() { const int32 W = FMath::Min(GuiW - 20, 310); Search.X = (GuiW - W) / 2; Search.Y = 27; Search.W = W; Lists[Values].Fit(GuiW, 45, GuiH - 33, W, 15, Rows.Num()); Lists[Layers].Fit(GuiW, 27, GuiH - 33, W, 25, Kinds.Num()); }
void FMCEnvironmentPage::Turn(int32 To) { if (To == Tab) return; MCUi_Mark(); Tab = To; Release(); Search.bFocused = bOnList = false; if (Tab == Layers) Kinds = GMCEnvAttrSelected.IsEmpty() ? TArray<uint8>() : LayersOf(GMCEnvAttrSelected); Fit(); }
int32 FMCEnvironmentPage::TabAt(double Mx, double My) const { const int32 I = FMath::FloorToInt32((Mx - TabX()) / FMath::Max(1, TabW())); return My >= 0 && My < 24 && I >= 0 && I < Tabs ? I : -1; }
FMCButton FMCEnvironmentPage::Done() const { return MCMenu_Button(0, TEXT("gui.done"), GuiW / 2 - 75, GuiH - 26, 150); }
FMCButton FMCEnvironmentPage::Layer(int32 I) const { const FMCRowList& R = Lists[Layers]; return MCMenu_Button(I, MCPlainText(MCLang(TEXT("options.generic_value"), { FString::Printf(TEXT("%d. %s"), I, MCEnvLayerKindName(Kinds[I])), MCLang(MCEnvLayerIsDisabled(GMCEnvAttrSelected, I) ? TEXT("options.off") : TEXT("options.on")) })), R.X() + 2, R.Y(I) + 2, R.RowW - 4); }

void FMCEnvironmentPage::Draw(FMCGuiList& L, int32 W, int32 H, int32 Mx, int32 My, double NowMs)
{
	GuiW = W; GuiH = H; Fit(); L.MenuBackground(W, H, true); const int32 Tw = TabW(), Tx = TabX(), OverTab = TabAt(Mx, My); const TCHAR* const Line = TEXT("textures/gui/header_separator.png"); L.Texture(Line, 0, 22, 0, 0, Tx, 2, 32, 2); L.Texture(Line, Tx + Tabs * Tw, 22, 0, 0, W, 2, 32, 2);
	for (int32 I = 0; I < Tabs; ++I) { const int32 X = Tx + I * Tw; const bool bOn = I == Tab; const FMCRichText Name = MCPlainText(I == Values ? TEXT("Attributes") : TEXT("Layers")); L.Sprite(FString(TEXT("widget/tab")) + (bOn ? TEXT("_selected") : TEXT("")) + (I == OverTab ? TEXT("_highlighted") : TEXT("")), X, 0, Tw, 24); if (bOn) { L.Texture(TEXT("textures/gui/menu_background.png"), X + 2, 2, 0, 0, Tw - 4, 22, 32, 32); const int32 Under = FMath::Min(L.WidthOf(Name), Tw - 4); L.Fill(X + (Tw - Under) / 2, 22, X + (Tw + Under) / 2, 23, -1); } MCScrollingLabel(L, Name, X + Tw / 2, X + 1, X + Tw - 1, bOn ? 0 : 3, 24, NowMs); }
	FMCRowList& R = List(); const int32 Over = R.RowAt(Mx, My); if (Tab == Values) Search.Draw(L, NowMs); R.Begin(L); for (int32 I = 0; I < R.Rows; ++I) if (R.Sees(I))
	{
		if (Tab == Layers) { Layer(I).Draw(L, Over < 0 ? -1 : Mx, Over < 0 ? -1 : My, NowMs); continue; } const bool bOn = Rows[I] == (GMCEnvAttrSelected.IsEmpty() ? FString(None) : GMCEnvAttrSelected); if (bOn || I == Over) R.Mark(L, I, bOn && bOnList); FMCRichText Name = MCPlainText(Rows[I]); if (const int32 Room = R.RowW - 14; L.WidthOf(Name) > Room) { const FMCRichText Dots = MCPlainText(TEXT("...")); Name = MCGui_Head(Name, FMath::Max(0, Room - L.WidthOf(Dots))); Name.Append(Dots); } L.String(Name, R.X() + 7, R.Y(I) + 4, -1);
	}
	R.End(L); Done().Draw(L, Mx, My, NowMs);
}
bool FMCEnvironmentPage::Click(double Mx, double My, int32 Button)
{
	if (!bOpen) return false; Search.bFocused = Tab == Values && Mx >= Search.X && My >= Search.Y && Mx < Search.X + Search.W && My < Search.Y + Search.H; bOnList = false; if (Search.bFocused) { Search.Click(Mx, false); return true; } if (Button || List().Press(Mx, My)) return true; if (const int32 T = TabAt(Mx, My); T >= 0) Turn(T); else if (Done().Hit(Mx, My)) bOpen = false;
	else if (const int32 I = List().RowAt(Mx, My); I >= 0) { if (Tab == Values) { bOnList = true; GMCEnvAttrSelected = I ? Rows[I] : FString(); } else if (Layer(I).Hit(Mx, My)) { TSet<int32>& S = Off.FindOrAdd(GMCEnvAttrSelected); if (!S.Remove(I)) S.Add(I); } } return true;
}
bool FMCEnvironmentPage::Key(int32 Vk, bool bShift, bool bCtrl, FString& Clip) { if (!bOpen) return false; if (Vk == MCMenuKey::Esc) { bOpen = false; return true; } if (bCtrl && MCMenuKey::Tabs(Vk)) { Turn(1 - Tab); return true; } if (bCtrl && Vk >= '0' && Vk <= '9') { Turn(Vk == '1' ? Values : Layers); return true; } if (Tab != Values || !Search.bFocused) return false; Search.Key(Vk, bShift, bCtrl, Clip); Find(); return true; }
