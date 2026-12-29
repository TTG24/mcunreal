#include "Gui/MCSpectatorGui.h"
#include "Gui/MCHud.h"
#include "Gui/MCTitles.h"
#include "Gui/MCTooltip.h"
#include "Net/MCConnection.h"
#include "Player/MCOptions.h"

extern const int32 MC_TeamColorRgb[16];

namespace
{
// The menu of whoever only watches: nine places, of which the last two leave and turn the page. Each entry goes to a player or opens a list.
struct FEntry { FMCRichText Name; const TCHAR* Icon = nullptr; FGuid Face; int32 Plate = -1; bool bOn = true, bGoes = false; TArray<FEntry> Opens; FMCRichText Asks; }; // Face: a player's head as the picture, Plate: the colour of a team behind it; bGoes: takes one there; Opens, Asks: the list behind it and what it asks
struct FMenu { TArray<FEntry> All; FMCRichText Asks; int32 Page = 0, On = -1; bool bOpen = false; double Ms = 0; } Menu; // Ms: when it was last used
constexpr int32 PerPage = 6, Next = 7, Close = 8, Watching = 3;
FMCRichText Say(const TCHAR* Key) { return MCPlainText(MCLang(*(FString(TEXT("spectatorMenu.")) + Key))); }
double Now() { return FPlatformTime::Seconds() * 1000; }
float Seen() { constexpr double Stays = 5000, Fades = 2000; return (float)FMath::Clamp((Menu.Ms + Stays - Now()) / Fades, 0.0, 1.0); }

TArray<FEntry> People(TArray<const FMCTabList::FEntry*> From)
{
	From.RemoveAll([](const FMCTabList::FEntry* E) { return !E || E->GameMode == Watching; }); From.Sort([](const FMCTabList::FEntry& A, const FMCTabList::FEntry& B) { return A.Id < B.Id; }); TArray<FEntry> Out; for (const FMCTabList::FEntry* E : From) { FEntry& N = Out.AddDefaulted_GetRef(); N.Name = MCPlainText(E->Name); N.Face = E->Id; N.bGoes = true; } return Out;
}
FEntry List(const TCHAR* Name, const TCHAR* Icon, const TCHAR* Asks, TArray<FEntry> Of) { FEntry E; E.Name = Say(Name); E.Icon = Icon; E.Asks = Say(Asks); E.Opens = MoveTemp(Of); E.bOn = E.Opens.Num() > 0; return E; }
void Open()
{
	TArray<const FMCTabList::FEntry*> Everybody; for (const auto& E : GMCHud.Tab.Entries) if (E.bListed) Everybody.Add(&E); TArray<FEntry> Teams; for (const auto& P : GMCHud.Score.Teams)
	{
		const FMCPlayerTeam& T = P.Value; TArray<const FMCTabList::FEntry*> Of; for (const FString& Name : T.Players) Of.Add(GMCHud.Tab.Entries.FindByPredicate([&Name](const FMCTabList::FEntry& E) { return E.Name == Name; })); FEntry E; E.Opens = People(Of); if (!E.Opens.Num()) continue; E.Name = T.DisplayName; E.Asks = Say(TEXT("teleport.prompt")); E.Plate = T.ColorId; E.Face = E.Opens[FMath::RandHelper(E.Opens.Num())].Face; Teams.Add(MoveTemp(E));
	}
	Menu = FMenu(); Menu.All = { List(TEXT("teleport"), TEXT("spectator/teleport_to_player"), TEXT("teleport.prompt"), People(Everybody)), List(TEXT("team_teleport"), TEXT("spectator/teleport_to_team"), TEXT("team_teleport.prompt"), MoveTemp(Teams)) }; Menu.Asks = Say(TEXT("root.prompt")); Menu.bOpen = true; Menu.Ms = Now();
}
bool At(int32 Slot, FEntry& Out) // what is in that place
{
	const int32 I = Slot + Menu.Page * PerPage; auto Turns = [&](const TCHAR* Name, const TCHAR* Icon, bool bOn) { Out = FEntry(); Out.Name = Say(Name); Out.Icon = Icon; Out.bOn = bOn; return true; };
	if (Slot == Close) return Turns(TEXT("close"), TEXT("spectator/close"), true); if (Slot == Next) return Turns(TEXT("next_page"), TEXT("spectator/scroll_right"), I < Menu.All.Num()); if (Slot == 0 && Menu.Page > 0) return Turns(TEXT("previous_page"), TEXT("spectator/scroll_left"), true); if (!Menu.All.IsValidIndex(I)) return false; Out = Menu.All[I]; return true;
}
void Pick(UMCConnection& C, int32 Slot) // once to choose, once more to do it
{
	FEntry E; if (!At(Slot, E)) return; if (Menu.On != Slot || !E.bOn) { Menu.On = Slot; return; } if (Slot == Close) { Menu.bOpen = false; return; } if (Slot == Next) { ++Menu.Page; return; } if (Slot == 0 && Menu.Page > 0) { --Menu.Page; return; }
	if (E.bGoes) { constexpr int32 SpectateEntity = 0x40; FMCWriter W; W.WriteUUID(E.Face); C.SendPlayPacket(SpectateEntity, W.Data); return; } Menu.All = MoveTemp(E.Opens); Menu.Asks = E.Asks; Menu.On = -1; Menu.Page = 0;
}
FString KeyName(int32 Slot) { const FMCKeyMapping* K = GMCOptions.FindKey(*FString::Printf(TEXT("key.hotbar.%d"), Slot + 1)); const FString N = !K ? FString() : K->Key.IsEmpty() ? K->DefaultKey : K->Key; FString Short = N; return Short.RemoveFromStart(TEXT("key.keyboard.")) && Short.Len() == 1 ? Short.ToUpper() : N.IsEmpty() ? N : MCLang(*N); }
}

void MCSpectatorGui_Slot(UMCConnection& C, int32 Slot) { if (!Menu.bOpen) { Open(); return; } Menu.Ms = Now(); Pick(C, Slot); }
void MCSpectatorGui_Action(UMCConnection& C) { if (!Menu.bOpen) Open(); else { Menu.Ms = Now(); if (Menu.On >= 0) Pick(C, Menu.On); } }
bool MCSpectatorGui_Wheel(UMCConnection& C, int32 Wheel) { if (!Menu.bOpen) return false; FEntry E; for (int32 S = Menu.On - Wheel; Wheel && S >= 0 && S <= Close; S -= Wheel) if (At(S, E) && E.bOn) { Menu.On = S; Menu.Ms = Now(); break; } return true; } // jumps over what cannot be chosen
void MCSpectatorGui_Draw(FMCGuiList& L, int32 W, int32 H, UMCConnection&)
{
	if (!Menu.bOpen) return; const float A = Seen(); if (A <= 0) { Menu.bOpen = false; return; } const int32 X0 = W / 2 - 91, Y = FMath::FloorToInt32(H - 22 * A), Alpha = FMath::FloorToInt32(A * 255) << 24, White = Alpha | 0xFFFFFF; L.Sprite(TEXT("hud/hotbar"), X0, Y, 182, 22, White); if (Menu.On >= 0) L.Sprite(TEXT("hud/hotbar_selection"), X0 - 1 + Menu.On * 20, Y - 1, 24, 23, White);
	FEntry E; for (int32 S = 0; S <= Close; ++S) if (At(S, E))
	{
		const int32 X = X0 + 3 + S * 20, V = E.bOn ? 255 : 63, Grey = Alpha | V << 16 | V << 8 | V; if (E.Icon) L.Sprite(E.Icon, X, Y + 3, 16, 16, Grey); else { if (E.Plate >= 0) L.Fill(X + 1, Y + 4, X + 15, Y + 18, 0xFF000000 | MC_TeamColorRgb[E.Plate & 15]); for (const auto& [Part, U] : { TPair<const TCHAR*, int32>(TEXT("head"), 8), { TEXT("hat"), 40 } }) L.Texture(FString::Printf(TEXT("%s:%s"), Part, *E.Face.ToString()), X + 2, Y + 5, U, 8, 12, 12, 64, 64, White); }
		if (E.bOn) { const FMCRichText Key = MCPlainText(KeyName(S)); L.String(Key, X + 17 - L.WidthOf(Key), Y + 12, White); }
	}
	const FMCRichText Line = At(Menu.On, E) && Menu.On >= 0 ? E.Name : Menu.Asks; MCText_OnPlate(L, Line, (W - L.WidthOf(Line)) / 2, H - 35, White);
}
