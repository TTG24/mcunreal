#include "Gui/MCGameRulesScreen.h"
#include "Gui/MCGuiDraw.h"
#include "Gui/MCTooltip.h"

namespace
{
enum EGroup { Chat, Drops, Misc, Mobs, Player, Spawning, Updates }; const TCHAR* const Groups[] = { TEXT("chat"), TEXT("drops"), TEXT("misc"), TEXT("mobs"), TEXT("player"), TEXT("spawning"), TEXT("updates") }; constexpr int32 Off = 0, On = 1, Switch = MIN_int32, Any = MAX_int32, FieldX = 173, FieldW = 44;
struct FRule { EGroup Group; const TCHAR* Id; int32 Usual, Least = Switch, Most = Any; bool bCarts = false; bool Turns() const { return Least == Switch; } FString Say(int32 V) const { return Turns() ? LexToString(V != 0) : LexToString(V); } }; // Least = Switch: on or off; bCarts: only with the new minecarts
const FRule Known[] = { // by group, then by name
	{ Chat, TEXT("command_block_output"), On }, { Chat, TEXT("log_admin_commands"), On }, { Chat, TEXT("send_command_feedback"), On }, { Chat, TEXT("show_advancement_messages"), On }, { Chat, TEXT("show_death_messages"), On },
	{ Drops, TEXT("block_drops"), On }, { Drops, TEXT("block_explosion_drop_decay"), On }, { Drops, TEXT("entity_drops"), On }, { Drops, TEXT("mob_drops"), On }, { Drops, TEXT("mob_explosion_drop_decay"), On }, { Drops, TEXT("projectiles_can_break_blocks"), On }, { Drops, TEXT("tnt_explosion_drop_decay"), Off },
	{ Misc, TEXT("allow_entering_nether_using_portals"), On }, { Misc, TEXT("command_blocks_work"), On }, { Misc, TEXT("global_sound_events"), On }, { Misc, TEXT("max_block_modifications"), 32768, 1 }, { Misc, TEXT("max_command_forks"), 65536, 0 }, { Misc, TEXT("max_command_sequence_length"), 65536, 0 }, { Misc, TEXT("max_minecart_speed"), 8, 1, 1000, true }, { Misc, TEXT("reduced_debug_info"), Off }, { Misc, TEXT("spawner_blocks_work"), On }, { Misc, TEXT("tnt_explodes"), On },
	{ Mobs, TEXT("forgive_dead_players"), On }, { Mobs, TEXT("max_entity_cramming"), 24, 0 }, { Mobs, TEXT("mob_griefing"), On }, { Mobs, TEXT("raids"), On }, { Mobs, TEXT("universal_anger"), Off },
	{ Player, TEXT("drowning_damage"), On }, { Player, TEXT("elytra_movement_check"), On }, { Player, TEXT("ender_pearls_vanish_on_death"), On }, { Player, TEXT("fall_damage"), On }, { Player, TEXT("fire_damage"), On }, { Player, TEXT("freeze_damage"), On }, { Player, TEXT("immediate_respawn"), Off }, { Player, TEXT("keep_inventory"), Off }, { Player, TEXT("limited_crafting"), Off }, { Player, TEXT("locator_bar"), On }, { Player, TEXT("natural_health_regeneration"), On }, { Player, TEXT("player_movement_check"), On }, { Player, TEXT("players_nether_portal_creative_delay"), 0, 0 }, { Player, TEXT("players_nether_portal_default_delay"), 80, 0 }, { Player, TEXT("players_sleeping_percentage"), 100, 0 }, { Player, TEXT("pvp"), On }, { Player, TEXT("respawn_radius"), 10, 0 }, { Player, TEXT("spectators_generate_chunks"), On },
	{ Spawning, TEXT("spawn_mobs"), On }, { Spawning, TEXT("spawn_monsters"), On }, { Spawning, TEXT("spawn_patrols"), On }, { Spawning, TEXT("spawn_phantoms"), On }, { Spawning, TEXT("spawn_wandering_traders"), On }, { Spawning, TEXT("spawn_wardens"), On },
	{ Updates, TEXT("advance_time"), On }, { Updates, TEXT("advance_weather"), On }, { Updates, TEXT("fire_spread_radius_around_player"), 128, -1 }, { Updates, TEXT("lava_source_conversion"), Off }, { Updates, TEXT("max_snow_accumulation_height"), 1, 0, 8 }, { Updates, TEXT("random_tick_speed"), 3, 0 }, { Updates, TEXT("spread_vines"), On }, { Updates, TEXT("water_source_conversion"), On } };
constexpr int32 Many = UE_ARRAY_COUNT(Known); FString Say(const FString& Key) { return MCLang(*Key); } FString NameOf(const FRule& R) { return Say(FString(TEXT("gamerule.minecraft.")) + R.Id); } FString GroupName(int32 G) { return Say(FString(TEXT("gamerule.category.minecraft.")) + Groups[G]); }
FString About(const FRule& R) { const FString Key = FString::Printf(TEXT("gamerule.minecraft.%s.description"), R.Id); return MCLang_Has(*Key) ? MCLang(*Key) : FString(); } FMCRichText Colored(const FString& T, int32 Color) { FMCRichText R = MCPlainText(T); for (FMCTextRun& One : R) { One.bHasColor = true; One.Color = Color; } return R; }
bool Read(const FRule& R, const FString& Text, FString& Out) // false: this rule can't be that
{
	if (R.Turns()) { const bool bOn = Text.Equals(TEXT("true"), ESearchCase::CaseSensitive); if (!bOn && !Text.Equals(TEXT("false"), ESearchCase::CaseSensitive)) return false; Out = R.Say(bOn); return true; } const int32 Sign = Text.StartsWith(TEXT("-")); if (Text.Len() <= Sign || Text.Len() > 18) return false; for (int32 I = Sign; I < Text.Len(); ++I) if (Text[I] < '0' || Text[I] > '9') return false; const int64 V = FCString::Atoi64(*Text); if (V < R.Least || V > R.Most) return false; Out = LexToString(V); return true;
}
}
TMap<FString, FString> FMCGameRulesScreen::Changes() const { TMap<FString, FString> R; for (int32 I = 0; I < All.Num(); ++I) if (All[I].Now != All[I].Before) R.Add(Known[I].Id, All[I].Now); return R; }
void FMCGameRulesScreen::Open(bool bInWorld)
{
	bPlayed = bWaits = List.bPlayed = bInWorld; All.Reset(); All.SetNum(Many); for (int32 I = 0; I < Many; ++I) All[I].Now = All[I].Before = Known[I].Say(Known[I].Usual); Search = FMCEditBox(); Search.Y = 17; Search.W = 200; Search.H = 15; Search.Hint = MCLang(TEXT("gui.game_rule.search")); Focus = Typing; List.To(0); List.bHeld = false; Find();
}
void FMCGameRulesScreen::Values(const TMap<FString, FString>& FromServer) // what they are in the world that is played; only the rules that it knows are shown
{
	if (!bWaits) return; bWaits = false; for (int32 I = 0; I < Many; ++I) { const FString Id = Known[I].Id; const FString* V = FromServer.Find(TEXT("minecraft:") + Id); if (!V) V = FromServer.Find(Id); All[I].bThere = V != nullptr; if (V && Read(Known[I], *V, All[I].Now)) All[I].Before = All[I].Now; } Find();
}
void FMCGameRulesScreen::Preset(const TMap<FString, FString>& Changed) { for (int32 I = 0; I < All.Num(); ++I) if (const FString* V = Changed.Find(Known[I].Id)) All[I].Now = *V; Find(); }
void FMCGameRulesScreen::Find()
{
	const FString& Words = Search.Value; auto Has = [&](const FString& In) { return Words.IsEmpty() || In.Contains(Words); }; Rows.Reset(); int32 Group = -1; for (int32 I = 0; I < All.Num(); ++I)
	{
		const FRule& R = Known[I]; FValue& V = All[I]; V.bWrong = false; V.Box = FMCEditBox(); V.Box.W = FieldW; V.Box.H = 20; V.Box.Value = V.Now; V.Box.Cursor = V.Box.Highlight = V.Now.Len(); if (bPlayed ? !V.bThere : R.bCarts && !bMinecartImprovements) continue; if (!Has(R.Id) && !Has(NameOf(R)) && !Has(GroupName(R.Group)) && !Has(About(R))) continue; if (R.Group != Group) Rows.Add({ -1, Group = R.Group }); Rows.Add({ I, Group });
	}
	List.Rows = Rows.Num(); List.To(List.At);
}
TArray<FMCButton> FMCGameRulesScreen::Buttons() const { const int32 X = List.GuiW / 2, Y = List.Bottom + 6; return { MCMenu_Button(Done, TEXT("gui.done"), X - 154, Y, 150, Focus == Done, !All.ContainsByPredicate([](const FValue& V) { return V.bWrong; })), MCMenu_Button(Cancel, TEXT("gui.cancel"), X + 4, Y, 150, Focus == Cancel) }; }
void FMCGameRulesScreen::Press(int32 Id)
{
	if (Id == Cancel) { if (OnCancel) OnCancel(); } else if (Id == Done) { if (Buttons()[0].bActive && OnDone) OnDone(Changes()); } else if (Rows.IsValidIndex(Id) && Rows[Id].Rule >= 0 && Known[Rows[Id].Rule].Turns()) { FString& V = All[Rows[Id].Rule].Now; V = LexToString(V != TEXT("true")); }
}
void FMCGameRulesScreen::Type(TFunctionRef<void(FMCEditBox&)> Do) // into the search, or into the number of a rule
{
	if (Focus == Typing) { const FString Was = Search.Value; Search.bFocused = true; Do(Search); if (Search.Value != Was) { Find(); List.To(0); } return; } const int32 I = Rows.IsValidIndex(Focus) ? Rows[Focus].Rule : -1; if (I < 0 || Known[I].Turns()) return; FValue& V = All[I]; V.Box.bFocused = true; Do(V.Box); V.bWrong = !Read(Known[I], V.Box.Value, V.Now);
}

void FMCGameRulesScreen::Waits(FMCGuiList& L, int32 W, int32 H, double NowMs) const
{
	const int32 Y = FMath::Min(66, H - 61), At = (int32)(NowMs / 300) % 4, Big = At == 3 ? 1 : At; FString Dots = TEXT("o o o"); Dots[Big * 2] = 'O'; L.Centered(MCPlainText(MCLang(TEXT("editGamerule.inGame.downloadingGamerules"))), W / 2, Y + 2, -1); L.Centered(MCPlainText(Dots), W / 2, Y + 17, 0xFF808080);
}
void FMCGameRulesScreen::Tip(FMCGuiList& L, int32 Rule, int32 W, int32 H, int32 Mx, int32 My) const
{
	const FRule& R = Known[Rule]; TArray<FMCRichText> T = { Colored(R.Id, 0xFFFF55) }; if (const FString D = About(R); !D.IsEmpty()) { TArray<FMCRichText> More; MCGui_Split(MCPlainText(D), 150, More); T.Append(More); } T.Add(Colored(MCLang(TEXT("editGamerule.default"), { R.Say(R.Usual) }), 0xAAAAAA)); MCTooltip_Draw(L, W, H, Mx, My, T);
}
void FMCGameRulesScreen::Draw(FMCGuiList& L, int32 W, int32 H, int32 Mx, int32 My, double NowMs)
{
	List.Fit(W, 36, H - 33, 220, 24, bWaits ? 0 : Rows.Num()); L.MenuBackground(W, H, bPlayed); L.Centered(MCPlainText(MCLang(TEXT("editGamerule.title"))), W / 2, 4, -1); Search.X = (W - Search.W) / 2; Search.bFocused = Focus == Typing; Search.Draw(L, NowMs); for (const FMCButton& B : Buttons()) B.Draw(L, Mx, My, NowMs); if (bWaits) { Waits(L, W, H, NowMs); return; }
	const int32 X = List.X(), Over = List.RowAt(Mx, My); const bool bIn = My >= List.Top && My < List.Bottom; List.Begin(L); for (int32 I = 0; I < Rows.Num(); ++I) if (List.Sees(I))
	{
		const int32 Y = List.Y(I) + 2; if (Rows[I].Rule < 0) { FMCRichText T = Colored(GroupName(Rows[I].Group), 0xFFFF55); for (FMCTextRun& R : T) R.bBold = R.bUnderlined = true; L.Centered(T, X + 110, Y + 6, -1); continue; } const FRule& R = Known[Rows[I].Rule]; FValue& V = All[Rows[I].Rule];
		TArray<FMCRichText> Name; MCGui_Split(MCPlainText(NameOf(R)), 170, Name); if (Name.Num() == 1) L.String(Name[0], X + 2, Y + 5, -1); else for (int32 K = 0; K < FMath::Min(2, Name.Num()); ++K) L.String(Name[K], X + 2, Y + K * 10, -1);
		if (R.Turns()) MCMenu_Button(I, V.Now == TEXT("true") ? TEXT("options.on") : TEXT("options.off"), X + FieldX, Y, FieldW, Focus == I).Draw(L, bIn ? Mx : -1, bIn ? My : -1, NowMs); else { V.Box.X = X + FieldX; V.Box.Y = Y; V.Box.bFocused = Focus == I; V.Box.TextColor = V.bWrong ? 0xFFFF0000 : FMCEditBox().TextColor; V.Box.Draw(L, NowMs); }
	}
	List.End(L); if (Over >= 0 && Rows[Over].Rule >= 0) Tip(L, Rows[Over].Rule, W, H, Mx, My);
}
bool FMCGameRulesScreen::Click(double Mx, double My)
{
	if (List.Press(Mx, My)) return true; if (Mx >= Search.X && My >= Search.Y && Mx < Search.X + Search.W && My < Search.Y + Search.H) { Focus = Typing; Search.bFocused = true; Search.Click(Mx, false); return true; } if (const int32 I = List.RowAt(Mx, My); I >= 0)
	{
		const int32 X = List.X() + FieldX, Y = List.Y(I) + 2; if (Rows[I].Rule < 0 || Mx < X || Mx >= X + FieldW || My < Y || My >= Y + 20) return true; Focus = I; if (Known[Rows[I].Rule].Turns()) { MCUi_Mark(); Press(I); } else { FMCEditBox& B = All[Rows[I].Rule].Box; B.bFocused = true; B.Click(Mx, false); } return true;
	}
	for (const FMCButton& B : Buttons()) if (B.Hit(Mx, My)) { Press(B.Id); return true; } return false;
}
bool FMCGameRulesScreen::Key(int32 Vk, bool bShift, bool bCtrl, FString& Clip)
{
	if (Vk == MCMenuKey::Esc) { Press(Cancel); return true; } if (MCMenuKey::Tabs(Vk)) { TArray<int32> Way = { Typing }; if (!bWaits) for (int32 I = 0; I < Rows.Num(); ++I) if (Rows[I].Rule >= 0) Way.Add(I); Way.Append({ Done, Cancel }); Focus = Way[MCMenuKey::Next(Way.Find(Focus), Way.Num(), bShift)]; List.Show(Focus); return true; }
	const bool bTurns = Rows.IsValidIndex(Focus) && Rows[Focus].Rule >= 0 && Known[Rows[Focus].Rule].Turns(); if (Focus <= Done || bTurns) { if (MCMenuKey::Presses(Vk)) Press(Focus); return true; } Type([&](FMCEditBox& B) { B.Key(Vk, bShift, bCtrl, Clip); }); return true;
}
void FMCGameRulesScreen::Char(TCHAR C) { Type([C](FMCEditBox& B) { B.Char(C); }); }
