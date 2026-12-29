#include "Gui/MCOptionsExtra.h"
#include "Gui/MCGuiDraw.h"
#include "Misc/Paths.h"
#include "Net/MCFriendsService.h"
#include "Net/MCServerPacks.h"
#include "Player/MCOptions.h"

namespace
{
FMCRichText Say(const TCHAR* Key) { return MCPlainText(MCLang(Key)); } FMCRichText Colored(const FString& S, int32 Color) { FMCRichText T = MCPlainText(S); for (FMCTextRun& R : T) { R.bHasColor = true; R.Color = Color; } return T; } constexpr int32 Gray = 0xAAAAAA, Light = 0xBABABA, Line = 9; bool Over(double Mx, double My, int32 X, int32 Y, int32 W, int32 H) { return Mx >= X && My >= Y && Mx < X + W && My < Y + H; }
}
bool FMCOptionPage::Click(int32 Mx, int32 My) { for (const FMCButton& B : Buttons()) if (B.Hit(Mx, My)) { Focus = -1; Press(B.Id); return true; } return false; }
void FMCOptionPage::Key(int32 Vk, bool bShift, bool) { const TArray<FMCButton> All = Buttons(); if (Vk == MCMenuKey::Esc) Does = Leave; else if (MCMenuKey::Tabs(Vk)) Focus = All[MCMenuKey::Next(All.IndexOfByPredicate([this](const FMCButton& B) { return B.Id == Focus; }), All.Num(), bShift)].Id; else if (MCMenuKey::Presses(Vk) && Focus >= 0) { MCUi_Click(); Press(Focus); } }

// ---- the language
void FMCLanguageScreen::Open() { FMCOptionPage::Open(); Chosen = GMCOptions.Strings.FindRef(TEXT("lang")); if (Chosen.IsEmpty()) Chosen = TEXT("en_us"); Search = FMCEditBox(); Search.Y = 17; Search.W = 200; Search.H = 15; Search.Hint = MCLang(TEXT("gui.language.search")); List = FMCRowList(); bTyping = bMiddle = true; Find(); }
void FMCLanguageScreen::Find() { Shown.Reset(); for (const FMCLanguageRow& R : MCLang_All()) if (Search.Value.IsEmpty() || R.Name.Contains(Search.Value) || R.Region.Contains(Search.Value)) Shown.Add({ R.Code, R.Name + TEXT(" (") + R.Region + TEXT(")") }); List.Rows = Shown.Num(); List.To(List.At); }
void FMCLanguageScreen::Take() { Does = Leave; FString& Now = GMCOptions.Strings.FindOrAdd(TEXT("lang")); if (Chosen.IsEmpty() || Chosen == Now) return; Now = Chosen; GMCOptions.Save(FPaths::ProjectSavedDir() / TEXT("options.txt")); MCLang_Select(Chosen); GMCServerPacks.ApplyPackSounds(); }
TArray<FMCButton> FMCLanguageScreen::Buttons() const { return { MCMenu_Button(0, TEXT("options.font"), GuiW / 2 - 154, GuiH - 28, 150, Focus == 0), MCMenu_Button(1, TEXT("gui.done"), GuiW / 2 + 4, GuiH - 28, 150, Focus == 1) }; }
void FMCLanguageScreen::Press(int32 Id) { if (Id) Take(); else Does = Fonts; }
void FMCLanguageScreen::Draw(FMCGuiList& L, int32 W, int32 H, int32 Mx, int32 My, double NowMs)
{
	GuiW = W; GuiH = H; List.Fit(W, 36, H - 53, 270, 18, Shown.Num()); if (bMiddle) { bMiddle = false; List.To(Row() * 18 + 9 - List.High() / 2.0); } L.MenuBackground(W, H, false); L.Centered(Say(TEXT("options.language.title")), W / 2, 4, -1); Search.X = W / 2 - 100; Search.bFocused = bTyping; Search.Draw(L, NowMs);
	const int32 Hot = List.RowAt(Mx, My), On = Row(); List.Begin(L); for (int32 I = 0; I < Shown.Num(); ++I) if (List.Sees(I)) { if (I == On || I == Hot) List.Mark(L, I, I == On && !bTyping && Focus < 0); L.Centered(MCPlainText(Shown[I].Name), W / 2, List.Y(I) + 5, -1); } List.End(L); L.Centered(Colored(MCLang(TEXT("options.languageAccuracyWarning")).Replace(TEXT("%%"), TEXT("%")), Light), W / 2, H - 45, -1); DrawButtons(L, Mx, My, NowMs);
}
bool FMCLanguageScreen::Click(int32 Mx, int32 My)
{
	if (List.Press(Mx, My)) return true; if (Over(Mx, My, Search.X, Search.Y, Search.W, Search.H)) { bTyping = true; Focus = -1; Search.bFocused = true; Search.Click(Mx, false); return true; } if (const int32 I = List.RowAt(Mx, My); I >= 0) { const bool bAgain = !bTyping && Chosen == Shown[I].Code && FMCBoxInput::Twice(); bTyping = false; Focus = -1; Chosen = Shown[I].Code; if (bAgain) Take(); return true; } return FMCOptionPage::Click(Mx, My);
}
void FMCLanguageScreen::Key(int32 Vk, bool bShift, bool bCtrl)
{
	if (const int32 By = MCMenuKey::Way(Vk)) { if (const int32 I = List.Step(Row(), By); I >= 0) { Chosen = Shown[I].Code; List.Show(I); } bTyping = false; Focus = -1; return; } if (Focus < 0 && (Vk == MCMenuKey::Enter || Vk == MCMenuKey::PadEnter || (Vk == MCMenuKey::Space && !bTyping))) { MCUi_Click(); Take(); return; }
	if (MCMenuKey::Tabs(Vk)) { const int32 At = MCMenuKey::Next(Focus >= 0 ? Focus + 2 : bTyping ? 0 : 1, 4, bShift); bTyping = At == 0; Focus = At - 2 < 0 ? -1 : At - 2; return; } if (bTyping && Vk != MCMenuKey::Esc) { Search.bFocused = true; Search.KeyClip(Vk, bShift, bCtrl); Find(); return; } FMCOptionPage::Key(Vk, bShift, bCtrl); // first the search, then the list, then the buttons
}

// ---- who made it
TArray<FMCButton> FMCCreditsAndAttributionScreen::Buttons() const { const int32 X = (GuiW - 210) / 2, Y = FMath::Min(63, GuiH - 109); return { MCMenu_Button(0, TEXT("credits_and_attribution.button.credits"), X, Y, 210, Focus == 0), MCMenu_Button(1, TEXT("credits_and_attribution.button.attribution"), X, Y + 28, 210, Focus == 1), MCMenu_Button(2, TEXT("credits_and_attribution.button.licenses"), X, Y + 56, 210, Focus == 2), MCMenu_Button(3, TEXT("gui.done"), GuiW / 2 - 100, GuiH - 26, 200, Focus == 3) }; }
void FMCCreditsAndAttributionScreen::Press(int32 Id) { switch (Id) { case 0: Does = Film; break; case 1: Link = TEXT("https://aka.ms/MinecraftJavaAttribution"); break; case 2: Link = TEXT("https://aka.ms/MinecraftJavaLicenses"); break; default: Does = Leave; } }
void FMCCreditsAndAttributionScreen::Draw(FMCGuiList& L, int32 W, int32 H, int32 Mx, int32 My, double NowMs)
{
	GuiW = W; GuiH = H; L.MenuBackground(W, H, false); L.Centered(Say(TEXT("credits_and_attribution.screen.title")), W / 2, 12, -1); DrawButtons(L, Mx, My, NowMs); if (const int32 Y = FMath::Min(63, H - 109) + 84; MC_PUBLIC && H - 33 - Y >= 20) { L.Centered(MCPlainText(TEXT("Upscaling and Ray Reconstruction: NVIDIA RTX (DLSS), beta")), W / 2, Y, 0xFFA0A0A0); L.Centered(MCPlainText(TEXT("NVIDIA and NVIDIA RTX are trademarks of NVIDIA Corporation")), W / 2, Y + 10, 0xFFA0A0A0); }
}

// ---- what the game reports
void FMCTelemetryInfoScreen::Open() { FMCOptionPage::Open(); bMoreAllowed = GMCSocial.ExtraTelemetryAvailable(); bMore = bMoreAllowed && GMCOptions.Get(TEXT("telemetryOptInExtra")) != 0; Pane = FMCScrollPane(); }
TArray<FMCTelemetryInfoScreen::FLine> FMCTelemetryInfoScreen::Lines(int32 Wide, int32& High) const
{
	static const TCHAR* const Always = TEXT("user_id client_id minecraft_session_id game_version operating_system platform client_modded launcher_name event_timestamp_utc opt_in"); static const TCHAR* const InWorld = TEXT(" world_session_id server_modded server_type server_session_id");
	static const struct { const TCHAR* Name; bool bWorld, bExtra; const TCHAR* Own; } Reports[] = { { TEXT("graphics_capabilities"), false, false, TEXT("backend_name backend_failure_message backend_failure_reason backend_failure_missing_capabilities") }, { TEXT("world_loaded"), true, false, TEXT("game_mode realms_map_content") }, { TEXT("world_unloaded"), true, false, TEXT("seconds_since_load ticks_since_load") }, { TEXT("performance_metrics"), true, true, TEXT("frame_rate_samples render_time_samples used_memory_samples number_of_samples render_distance dedicated_memory_kb") }, { TEXT("world_load_times"), true, true, TEXT("world_load_time_ms new_world") }, { TEXT("advancement_made"), true, true, TEXT("advancement_id advancement_game_time") }, { TEXT("game_load_times"), false, true, TEXT("load_time_total_time_ms load_time_pre_window_ms load_time_bootstrap_ms load_time_loading_overlay_ms") } };
	TArray<FLine> Out; int32 Y = 0; auto Put = [&](const FMCRichText& T, bool bMiddle) { TArray<FMCRichText> Split; MCGui_Split(T, bMiddle ? Wide - 64 : Wide, Split); for (FMCRichText& One : Split) { Out.Add({ MoveTemp(One), Y, bMiddle }); Y += Line; } };
	for (const auto& R : Reports)
	{
		if (Y) Y += Line; const bool bOff = R.bExtra && !bMore; auto Text = [bOff](const FString& S) { return bOff ? Colored(S, Gray) : MCPlainText(S); }; auto Of = [](const TCHAR* Kind, const FString& Name, const TCHAR* Part) { return MCLang(*FString::Printf(TEXT("telemetry.%s.%s.%s"), Kind, *Name, Part)); };
		Put(Text(MCLang(!R.bExtra ? TEXT("telemetry.event.required") : bOff ? TEXT("telemetry.event.optional.disabled") : TEXT("telemetry.event.optional"), { Of(TEXT("event"), R.Name, TEXT("title")) })), true); Put(Colored(Of(TEXT("event"), R.Name, TEXT("description")), Gray), true); Y += 4;
		FMCRichText Head = Text(MCLang(TEXT("telemetry_info.property_title"))); for (FMCTextRun& One : Head) One.bUnderlined = true; Put(Head, false); Y += 2; TArray<FString> Parts; (FString(Always) + (R.bWorld ? InWorld : TEXT("")) + TEXT(" ") + R.Own).ParseIntoArray(Parts, TEXT(" ")); for (const FString& P : Parts) Put(Text(Of(TEXT("property"), P, TEXT("title"))), false);
	}
	High = Y; return Out;
}
TArray<FMCButton> FMCTelemetryInfoScreen::Buttons() const { const int32 X = GuiW / 2 - 154, X2 = X + 158, Y = bMoreAllowed ? TickY + 21 : GuiH - 26; return { MCMenu_Button(0, TEXT("telemetry_info.button.privacy_statement"), X, TopY, 150, Focus == 0), MCMenu_Button(1, TEXT("telemetry_info.button.give_feedback"), X2, TopY, 150, Focus == 1), MCMenu_Button(2, TEXT("telemetry_info.button.show_data"), X, Y, 150, Focus == 2), MCMenu_Button(3, TEXT("gui.done"), X2, Y, 150, Focus == 3) }; }
void FMCTelemetryInfoScreen::Press(int32 Id) { switch (Id) { case 0: Link = TEXT("http://go.microsoft.com/fwlink/?LinkId=521839"); break; case 1: Link = MC_PUBLIC ? TEXT("https://mcunreal.sommnas.org/feedback") : TEXT("https://aka.ms/javafeedback?ref=game"); break; case 2: Does = Folder; break; default: Does = Leave; } }
void FMCTelemetryInfoScreen::Tick() { bMore = !bMore; GMCOptions.Set(TEXT("telemetryOptInExtra"), bMore ? 1.0 : 0.0); }
void FMCTelemetryInfoScreen::Draw(FMCGuiList& L, int32 W, int32 H, int32 Mx, int32 My, double NowMs)
{
	GuiW = W; GuiH = H; constexpr int32 Top = 81; const int32 Wide = W - 40; int32 High = 0; const TArray<FLine> Text = Lines(Wide - 8, High); TArray<FMCRichText> About; MCGui_Split(Colored(MCLang(TEXT("telemetry_info.screen.description")), Light), W - 16, About); const int32 Y = FMath::Max(0, (Top + 1 - 37 - About.Num() * Line) / 2); TopY = Y + 17 + About.Num() * Line; TickY = H - 45; Pane.Fit(20, Top, Wide + 6, H - Top - (bMoreAllowed ? 50 : 33), High + 8);
	L.MenuBackground(W, H, false); L.Centered(Say(TEXT("telemetry_info.screen.title")), W / 2, Y, -1); for (int32 I = 0; I < About.Num(); ++I) L.Centered(About[I], W / 2, Y + 13 + I * Line, -1); L.Sprite(Pane.Over(Mx, My) ? TEXT("widget/text_field_highlighted") : TEXT("widget/text_field"), 20, Top, Wide, Pane.H); L.Clip(21, Top + 1, 19 + Wide, Top + Pane.H - 1);
	for (const FLine& One : Text) if (const int32 At = Pane.First() + 4 + One.Y; Pane.Sees(At, Line)) { if (One.bMiddle) L.Centered(One.Text, W / 2, At, -1); else L.String(One.Text, 24, At, -1); } L.Unclip(); Pane.Bar(L); if (bMoreAllowed)
	{
		TArray<FMCRichText> Words; MCGui_Split(Colored(MCLang(TEXT("telemetry_info.opt_in.description")), 0xE0E0E0), W - 61, Words); int32 Widest = 0; for (const FMCRichText& One : Words) Widest = FMath::Max(Widest, L.WidthOf(One)); TickW = Widest + 21; TickX = (W - TickW) / 2; const int32 Rows = FMath::Min(2, Words.Num()); L.Sprite(FString(TEXT("widget/checkbox")) + (bMore ? TEXT("_selected") : TEXT("")) + (Over(Mx, My, TickX, TickY, TickW, 18) ? TEXT("_highlighted") : TEXT("")), TickX, TickY, 17, 17); for (int32 I = 0; I < Rows; ++I) L.String(Words[I], TickX + 21, TickY + 8 - Rows * Line / 2 + I * Line, -1);
	}
	DrawButtons(L, Mx, My, NowMs);
}
bool FMCTelemetryInfoScreen::Click(int32 Mx, int32 My) { if (Pane.Press(Mx, My)) return true; if (bMoreAllowed && Over(Mx, My, TickX, TickY, TickW, 18)) { MCUi_Mark(); Tick(); return true; } return FMCOptionPage::Click(Mx, My); }
void FMCTelemetryInfoScreen::Key(int32 Vk, bool bShift, bool bCtrl) { if (const int32 By = MCMenuKey::Way(Vk)) Pane.To(Pane.At + By * Line); else FMCOptionPage::Key(Vk, bShift, bCtrl); }
