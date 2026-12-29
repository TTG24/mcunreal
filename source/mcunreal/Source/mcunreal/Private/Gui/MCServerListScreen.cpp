#include "Gui/MCServerListScreen.h"
#include "Gui/MCGuiDraw.h"
#include "Gui/MCTooltip.h"

namespace { constexpr int32 Grey = 0xFF808080; FMCRichText Say(const TCHAR* Key) { return MCPlainText(MCLang(Key)); } }

TArray<TPair<FMCServerListScreen::EAction, FMCButton>> FMCServerListScreen::Buttons() const
{
	struct FOne { EAction Does; const TCHAR* Key; }; static const FOne All[] = { { EAction::Join, TEXT("selectServer.select") }, { EAction::DirectConnect, TEXT("selectServer.direct") }, { EAction::Add, TEXT("selectServer.add") }, { EAction::Edit, TEXT("selectServer.edit") }, { EAction::Delete, TEXT("selectServer.delete") }, { EAction::Refresh, TEXT("selectServer.refresh") }, { EAction::Back, TEXT("gui.back") } }; const FEntry* E = Now(); TArray<TPair<EAction, FMCButton>> R;
	for (int32 I = 0; I < UE_ARRAY_COUNT(All); ++I) { const bool bUpper = I < 3; FMCButton B; B.W = bUpper ? 100 : 74; B.X = GuiW / 2 - 154 + (bUpper ? I : I - 3) * (B.W + 4); B.Y = GuiH - (bUpper ? 52 : 28); B.Text = Say(All[I].Key); const EAction A = All[I].Does; B.bActive = A == EAction::Join ? E && E->Kind != EKind::Searching : (A != EAction::Edit && A != EAction::Delete) || (E && E->Kind == EKind::Online); R.Emplace(A, B); } return R;
}
FMCServerListScreen::EAction FMCServerListScreen::Swap(int32 I, int32 By) { Servers.Swap(I, I + By); Selected = I + By; ScrollToSelected(); return By > 0 ? EAction::SwapDown : EAction::SwapUp; }

void FMCServerListScreen::Row(FMCGuiList& L, int32 I, FIntPoint M, double NowMs)
{
	const FEntry& E = Servers[I]; const int32 X = List.X() + 2, Y = List.Y(I) + 2, Tx = X + 35; if (E.Kind == EKind::Searching) { static const TCHAR* const Dots[] = { TEXT("O o o"), TEXT("o O o"), TEXT("o o O"), TEXT("o O o") }; L.Centered(Say(TEXT("lanServer.scanning")), X + 150, Y + 2, -1); L.Centered(MCPlainText(Dots[(int64)NowMs / 300 % 4]), X + 150, Y + 17, Grey); return; }
	if (E.Kind == EKind::Lan) { L.String(Say(TEXT("lanServer.title")), Tx, Y + 1, -1); L.String(E.Motd, Tx, Y + 12, Grey); L.String(MCPlainText(E.Address), Tx, Y + 23, Grey); return; }
	L.String(MCPlainText(E.Name), Tx, Y + 1, -1); TArray<FMCRichText> Says; MCGui_Split(E.Motd, 267, Says); for (int32 N = 0; N < FMath::Min(2, Says.Num()); ++N) L.String(Says[N], Tx, Y + 12 + 9 * N, Grey); L.Texture(E.IconKey.IsEmpty() ? FString(TEXT("textures/misc/unknown_server.png")) : E.IconKey, X, Y, 0, 0, 32, 32, 32, 32);
	const int32 Bars = E.Ping < 150 ? 5 : E.Ping < 300 ? 4 : E.Ping < 600 ? 3 : E.Ping < 1000 ? 2 : 1, Phase = ((int64)NowMs / 100 + I * 2) % 8, Sx = X + 286; FString Icon = TEXT("server_list/"), Tip; switch (E.State) { case Answered: Icon += FString::Printf(TEXT("ping_%d"), Bars); Tip = MCLang(TEXT("multiplayer.status.ping"), { LexToString(E.Ping) }); break; case OtherVersion: Icon += TEXT("incompatible"); Tip = MCLang(TEXT("multiplayer.status.incompatible")); break; case Silent: Icon += TEXT("unreachable"); Tip = MCLang(TEXT("multiplayer.status.no_connection")); break; default: Icon += E.State == Asking ? FString::Printf(TEXT("pinging_%d"), 1 + FMath::Min(Phase, 8 - Phase)) : FString(TEXT("ping_1")); Tip = MCLang(TEXT("multiplayer.status.pinging")); } // the bars go up and down while it asks
	L.Sprite(Icon, Sx, Y, 10, 8); FMCRichText Right = E.State == OtherVersion ? E.Version : E.PlayerCount; if (E.State == OtherVersion) for (FMCTextRun& R : Right) { R.bHasColor = true; R.Color = 0xFF5555; } const int32 Wide = L.WidthOf(Right); L.String(Right, Sx - 5 - Wide, Y + 1, Grey);
	if (M.Y >= Y && M.Y <= Y + 8) { if (M.X >= Sx && M.X <= Sx + 10) Tooltip = { MCPlainText(Tip) }; else if (E.State >= OtherVersion && M.X >= Sx - 5 - Wide && M.X <= Sx - 5) Tooltip = E.PlayerNames; } if (List.RowAt(M.X, M.Y) != I) return;
	const FIntPoint In(M.X - X, M.Y - Y); const bool bIn = In.X >= 0 && In.X < 32 && In.Y >= 0 && In.Y < 32; auto Sign = [&](const TCHAR* Name, bool bOn) { L.Sprite(FString(TEXT("server_list/")) + Name + (bIn && bOn ? TEXT("_highlighted") : TEXT("")), X, Y, 32, 32); }; L.Fill(X, Y, X + 32, Y + 32, 0xA0909090); Sign(TEXT("join"), In.X >= 16); if (Movable(I, -1)) Sign(TEXT("move_up"), In.X < 16 && In.Y < 16); if (Movable(I, 1)) Sign(TEXT("move_down"), In.X < 16 && In.Y >= 16);
}
void FMCServerListScreen::Draw(FMCGuiList& L, int32 Mx, int32 My, double NowMs)
{
	Fit(); Tooltip.Reset(); L.Centered(Say(TEXT("multiplayer.title")), GuiW / 2, 12, -1); List.Begin(L); const int32 Over = List.RowAt(Mx, My); for (int32 I = 0; I < Servers.Num(); ++I) if (List.Sees(I)) { if (I == Selected || I == Over) List.Mark(L, I, I == Selected && bFocus); Row(L, I, My >= List.Top && My < List.Bottom ? FIntPoint(Mx, My) : FIntPoint(-1000, -1000), NowMs); } List.End(L); for (const auto& B : Buttons()) B.Value.Draw(L, Mx, My, NowMs);
}
FMCServerListScreen::EAction FMCServerListScreen::Click(int32 Mx, int32 My, bool bDouble)
{
	Fit(); bFocus = My >= List.Top && My < List.Bottom; if (List.Press(Mx, My)) return EAction::None; const int32 I = List.RowAt(Mx, My); if (I < 0) { for (const auto& B : Buttons()) if (B.Value.Hit(Mx, My)) return B.Key; return EAction::None; }
	Selected = I; if (Servers[I].Kind == EKind::Online) if (const FIntPoint In(Mx - List.X() - 2, My - List.Y(I) - 2); In.X >= 0 && In.X < 32 && In.Y >= 0 && In.Y < 32) { if (In.X >= 16) return EAction::Join; if (const int32 By = In.Y < 16 ? -1 : 1; Movable(I, By)) return Swap(I, By); } return bDouble && Servers[I].Kind != EKind::Searching ? EAction::Join : EAction::None;
}
FMCServerListScreen::EAction FMCServerListScreen::Key(int32 Vk, bool bShift, bool)
{
	if (Vk == MCMenuKey::Esc) return EAction::Close; if (Vk == MCMenuKey::F5) return EAction::Refresh; if (MCMenuKey::Presses(Vk)) return Now() && Now()->Kind != EKind::Searching ? EAction::Join : EAction::None; const int32 By = MCMenuKey::Way(Vk); if (!By) return EAction::None; if (bShift && Now() && Movable(Selected, By)) return Swap(Selected, By); Fit(); Selected = List.Step(Selected, By); bFocus = Selected >= 0; ScrollToSelected(); return By > 0 ? EAction::SelectDown : EAction::SelectUp;
}
