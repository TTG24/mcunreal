#include "Gui/MCSocialScreen.h"
#include "Gui/MCGuiDraw.h"
#include "Gui/MCHud.h"
#include "Gui/MCReportScreens.h"

namespace { constexpr int32 TabTop = 19, Box = 47, Wide = 220, RowW = 208, RowH = 29, TabW[] = { 74, 73, 73 }; const FString Plain(const TCHAR* Key) { return MCLang(Key); } bool Over(double Mx, double My, int32 X, int32 Y, int32 W, int32 H) { return Mx >= X && My >= Y && Mx < X + W && My < Y + H; } }
void FMCSocialScreen::Open() { Page = All; Chosen.Invalidate(); Search = FMCEditBox(); Search.W = 185; Search.H = 20; Search.Hint = Plain(TEXT("gui.player_interactions.search")); Pane = FMCScrollPane(); Met.Reset(); Options.bOpen = false; }
void FMCSocialScreen::Escape() { if (GMCReportUi.IsOpen()) GMCReportUi.Escape(); else if (Options.bOpen) Options.Key(MCMenuKey::Esc, false, false); else if (OnClose) { const TFunction<void()> Leave = OnClose; Leave(); } }
void FMCSocialScreen::Turn(int32 To) { if (To != Page) MCUi_Mark(); Page = To; Met.Reset(); Pane.To(0); }

TArray<FMCSocialScreen::FOne> FMCSocialScreen::Everyone(int32 Of) const // on the first page also those who have left, from the tab list and from the chat
{
	TArray<FOne> R; TSet<FGuid> Have; if (LocalId.IsValid()) Have.Add(LocalId); auto Add = [&](const FGuid& Id, const FString& Name, bool bHat, bool bGone) { bool bHad = false; Have.Add(Id, &bHad); if (!bHad) R.Add({ Id, Name, bHat, bGone }); }; for (const FMCTabList::FEntry& E : GMCHud.Tab.Entries) if (Of == All || (Of == Muted ? Hidden : Blocked).Contains(E.Id)) Add(E.Id, E.Name, E.bShowHat, false); if (Of != All) return R;
	for (const auto& S : GMCHud.Tab.Seen) Add(S.Key, S.Value.Name, S.Value.bShowHat, true); const FMCChatLog& Log = MCReport_Context().Log; for (int32 I = Log.End(); I >= Log.Start(); --I) if (const FMCLoggedMessage* M = Log.Lookup(I); M && M->bPlayer && M->Sig.Num()) Add(M->Sender, M->Name, true, true); for (const auto& S : Met) Add(S.Key, S.Value, true, true); return R;
}
void FMCSocialScreen::Find() // who fits the search: first those a report was begun for, last the figures of the server and names that no player can have
{
	for (const FMCTabList::FEntry& E : GMCHud.Tab.Entries) Met.FindOrAdd(E.Id, E.Name); const FString Words = Search.Value.TrimStartAndEnd(); Rows = Everyone(Page).FilterByPredicate([&](const FOne& O) { return Words.IsEmpty() || O.Name.Contains(Words); });
	auto Rank = [this](const FOne& O) { const TCHAR C = O.Name.IsEmpty() ? ' ' : O.Name[0]; const bool bReal = C == '_' || (C < 128 && FChar::IsAlnum(C)), bFigure = (O.Id.B >> 12 & 15) == 2; return (MCReport_Context().HasDraftFor(O.Id) ? 0 : bFigure ? 8 : 4) + (bReal ? 0 : 2) + (!bByName && O.bGone ? 1 : 0); }; Rows.StableSort([&](const FOne& A, const FOne& B) { const int32 Ra = Rank(A), Rb = Rank(B); return Ra != Rb ? Ra < Rb : MCText_CompareLoose(A.Name, B.Name) < 0; }); Pane.Fit(X(), Box + 32, Wide, GuiH - 97, Rows.Num() * RowH + 3);
}
FMCButton FMCSocialScreen::Sort() const { FMCButton B = MCMenu_Button(91531, FMCRichText(), X() + 6, Box + 5, 20); B.TooltipKey = bByName ? TEXT("gui.friends.sort.alphabetical") : TEXT("gui.friends.sort.presence"); return B; }
int32 FMCSocialScreen::TabAt(double Mx, double My) const { int32 Tx = X(); for (int32 I = 0; I < Pages; Tx += TabW[I++]) if (Over(Mx, My, Tx, TabTop, TabW[I], 20)) return I; return -1; }
int32 FMCSocialScreen::RowAt(double Mx, double My) const { if (Pane.Over(Mx, My)) for (int32 I = 0; I < Rows.Num(); ++I) if (Over(Mx, My, X() + 6, RowY(I), RowW, RowH)) return I; return -1; }

void FMCSocialScreen::DrawTabs(FMCGuiList& L, int32 Mx, int32 My, double NowMs) const
{
	static const TCHAR* const Pictures[] = { TEXT("friends/tab"), TEXT("friends/tab_highlighted"), TEXT("friends/tab_selected"), TEXT("friends/tab_focused") }; const FString Names[] = { MCLang(TEXT("gui.player_interactions.tab_all"), { LexToString(Everyone(All).Num()) }), Plain(TEXT("gui.player_interactions.tab_muted")), Plain(TEXT("gui.player_interactions.tab_blocked")) }; const int32 Hot = TabAt(Mx, My); int32 Tx = X();
	for (int32 I = 0; I < Pages; Tx += TabW[I++]) { const bool bOn = I == Page; const FMCRichText Name = MCPlainText(Names[I]); L.Sprite(Pictures[bOn * 2 + (I == Hot)], Tx, TabTop, TabW[I], 20); if (bOn) { const int32 W = FMath::Min(L.WidthOf(Name), TabW[I] - 4), From = Tx + (TabW[I] - W) / 2; L.Fill(From, TabTop + 18, From + W, TabTop + 19, -1); } MCScrollingLabel(L, Name, Tx + TabW[I] / 2, Tx + 1, Tx + TabW[I] - 1, TabTop + !bOn, TabTop + 20, NowMs); }
}
void FMCSocialScreen::DrawRow(FMCGuiList& L, int32 I, bool bOver, bool bFace) const
{
	const FOne& O = Rows[I]; const int32 Fx = X() + 7, Y = RowY(I), Fy = Y + 2; const FString Id = O.Id.ToString(); auto Head = [&](int32 Color) { L.Fill(Fx, Fy, Fx + 24, Fy + 24, Color); }; L.Fill(Fx - 1, Fy - 1, Fx + 25, Fy + 25, 0xFF000000); L.Texture(TEXT("head:") + Id, Fx, Fy, 8, 8, 24, 24, 64, 64, -1); if (O.bHat) L.Texture(TEXT("hat:") + Id, Fx, Fy, 40, 8, 24, 24, 64, 64, -1); if (O.bGone) Head(0xBE000000); if (bOver) { Head(0xA0909090); L.Sprite(bFace ? TEXT("friends/profile_highlighted") : TEXT("friends/profile"), Fx, Fy, 24, 24); }
	FString State = Plain(O.bGone ? TEXT("gui.friends.presence.status.offline") : TEXT("gui.friends.presence.status.online")); if (Hidden.Contains(O.Id)) State = MCLang(TEXT("gui.player_options.status.muted"), { State }); else if (Blocked.Contains(O.Id)) State = MCLang(TEXT("gui.player_options.status.blocked"), { State }); L.String(MCPlainText(O.Name), Fx + 30, Y + 5, -1); L.String(MCPlainText(State), Fx + 30, Y + 16, O.bGone ? 0xFFA0A0A0 : 0xFF00FF00);
	const bool bChosen = Chosen.IsValid() && Chosen == O.Id; if (!bChosen && !bOver) return; const int32 C = bChosen ? 0xFFFFFFFF : 0xFF808080, X0 = X() + 5, X1 = X() + 214, Y1 = Y + 28; L.Fill(X0, Y, X1, Y + 1, C); L.Fill(X0, Y1 - 1, X1, Y1, C); L.Fill(X0, Y, X0 + 1, Y1, C); L.Fill(X1 - 1, Y, X1, Y1, C);
}
void FMCSocialScreen::Draw(FMCGuiList& L, int32 W, int32 H, int32 Mx, int32 My, double NowMs)
{
	GuiW = W; GuiH = H; if (GMCReportUi.IsOpen()) { GMCReportUi.Draw(L, W, H, Mx, My, NowMs); return; } if (Options.bOpen) { Options.Draw(L, W, H, Mx, My, NowMs); return; } Find(); const int32 Cx = X(), High = H - 65; const FMCButton S = Sort(); L.Sprite(TEXT("friends/background"), Cx - 8, Box - 8, Wide + 16, High + 17); L.Sprite(TEXT("friends/background_light"), Cx, Box, Wide, 30); L.Centered(MCPlainText(Plain(TEXT("gui.player_interactions.title"))), W / 2, 6, -1); DrawTabs(L, Mx, My, NowMs);
	L.Sprite(TEXT("widget/button"), S.X, S.Y, 20, 20); L.Sprite(bByName ? TEXT("friends/sort_alphabetical") : TEXT("friends/sort_presence"), S.X + 2, S.Y + 2, 16, 16); Search.X = S.X + 23; Search.Y = S.Y; Search.Draw(L, NowMs); L.Sprite(TEXT("friends/list_separator_top"), Cx, Box + 30, Wide, 2);
	const FString Site = Plain(TEXT("gui.player_interactions.empty_blocked.link")); const int32 Hot = RowAt(Mx, My); const bool bFace = Hot >= 0 && Over(Mx, My, Cx + 7, RowY(Hot) + 2, 24, 24); L.Clip(Cx, Pane.Y, Cx + Wide, Pane.Y + Pane.H); for (int32 I = 0; I < Rows.Num(); ++I) if (Pane.Sees(RowY(I), RowH)) DrawRow(L, I, I == Hot, I == Hot && bFace); if (Page == Shut && Rows.Num() && Search.Value.IsEmpty()) L.Centered(MCPlainText(MCLang(TEXT("gui.player_interactions.manage_account_footer"), { Site })), W / 2, RowY(Rows.Num()) + 6, 0xFFAAAAAA); L.Unclip();
	static const TCHAR* const Empty[] = { TEXT("gui.player_interactions.empty"), TEXT("gui.player_interactions.empty_muted"), TEXT("gui.player_interactions.empty_blocked") }; if (!Rows.Num()) L.Centered(MCPlainText(MCLang(Everyone(Page).Num() ? TEXT("gui.player_interactions.search.no_results") : Empty[Page], { Site })), W / 2, Pane.Y + (Pane.H - 9) / 2, 0xFFAAAAAA); Pane.Bar(L); if (bFace) { FMCButton T = MCMenu_Button(91532, FMCRichText(), Cx + 7, RowY(Hot) + 2, 24); T.H = 24; T.TooltipKey = TEXT("gui.friends.player_options"); MCWidgetTooltip(L, T, Mx, My, NowMs, W, H); } MCWidgetTooltip(L, S, Mx, My, NowMs, W, H);
}
bool FMCSocialScreen::Click(double Mx, double My, int32 Button)
{
	if (GMCReportUi.Watch()) return GMCReportUi.Click(Mx, My, Button); if (Options.bOpen) return Options.Click(Mx, My, Button); if (const int32 T = TabAt(Mx, My); T >= 0) { Turn(T); return true; } if (Sort().Hit(Mx, My)) { bByName = !bByName; return true; } Search.bFocused = Over(Mx, My, Search.X, Search.Y, Search.W, Search.H); if (Search.bFocused) { Search.Click(Mx, false); return true; }
	if (Button) return false; if (Pane.Press(Mx, My)) return true; if (const int32 I = RowAt(Mx, My); I >= 0) { Chosen = Rows[I].Id; if (Over(Mx, My, X() + 7, RowY(I) + 2, 24, 24)) { MCUi_Mark(); const FOne O = Rows[I]; Options.Open(O.Id, O.Name); } return true; } if (Over(Mx, My, X() - 8, Box - 8, Wide + 16, GuiH - 49)) return false; Escape(); return true; // beside the page: away
}
void FMCSocialScreen::Wheel(double By) { if (GMCReportUi.Watch()) GMCReportUi.Wheel(By); else if (!Options.bOpen) Pane.Wheel(By); }
void FMCSocialScreen::Drag(double Mx, double My, double By) { if (GMCReportUi.Watch()) GMCReportUi.Drag(Mx, My, By); else if (!Options.bOpen) Pane.Drag(My, By); }
bool FMCSocialScreen::Key(int32 Vk, bool bShift, bool bCtrl)
{
	if (GMCReportUi.Watch()) return GMCReportUi.Key(Vk, bShift, bCtrl); if (Options.bOpen) return Options.Key(Vk, bShift, bCtrl); if (Vk == 'P') { if (!Search.bFocused) Escape(); return !Search.bFocused; } if (bCtrl && Vk >= '0' && Vk <= '9') { Turn(Vk == '0' ? Pages - 1 : FMath::Min(Vk - '1', Pages - 1)); return true; } if (MCMenuKey::Tabs(Vk)) { Turn(MCMenuKey::Next(Page, Pages, bShift)); return true; } if (!Search.bFocused) return false; Search.KeyClip(Vk, bShift, bCtrl); return true;
}
void FMCSocialScreen::Char(TCHAR C) { if (GMCReportUi.Watch()) GMCReportUi.Char(C); else if (!Options.bOpen && Search.bFocused) Search.Char(C); }
