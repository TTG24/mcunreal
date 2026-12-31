#include "Gui/MCPauseScreen.h"
#include "Net/MCShadow.h"
#include "Gui/MCGameScreens.h"
#include "Gui/MCHud.h"
#include "Gui/MCReportScreens.h"
#include "Gui/MCTooltip.h"
#include "Net/MCConnection.h"
#include "Net/MCFriendsService.h"
#include "Net/MCServerPacks.h"
#include "Net/MCTagStore.h"

static FMCDialogData GPauseDialog; // what the server's button opens
static bool ServerButton() // one dialog of the server, its own list of them, or its links
{
	UMCConnection* C = GMCGameScreens.Conn; const auto* All = C ? C->Registries.Find(TEXT("minecraft:dialog")) : nullptr; if (!All) return false; GPauseDialog = FMCDialogData(); auto Read = [&](const FNbtTag& T) { return FMCDialogData::Read(T, &C->Registries, GPauseDialog); }; auto Named = [&](const TCHAR* Name) { return All->FindByPredicate([Name](const TPair<FString, FNbtTag>& I) { return I.Key == Name; }); };
	if (const TArray<int32>* Ids = GMCTags.Find(TEXT("minecraft:dialog"), TEXT("minecraft:pause_screen_additions")); Ids && Ids->Num()) { if (Ids->Num() == 1) return All->IsValidIndex((*Ids)[0]) && Read((*All)[(*Ids)[0]].Value); const auto* Many = Named(TEXT("minecraft:custom_options")); return Many && Read(Many->Value); } if (!C->ServerLinks.Num()) return false; if (const auto* Links = Named(TEXT("minecraft:server_links"))) return Read(Links->Value);
	FMCDialogData& D = GPauseDialog; auto Say = [](const TCHAR* Key) { return MCPlainText(MCLang(Key)); }; D.bLinks = true; D.Title = Say(TEXT("menu.server_links.title")); D.ButtonTitle = Say(TEXT("menu.server_links")); D.Columns = 1; D.GridW = 310; FMCDialogButton& Back = D.Foot.AddDefaulted_GetRef(); Back.Label = Say(TEXT("gui.back")); Back.W = 200; return true;
}

void FMCPauseScreen::Layout(int32 GuiW, int32 GuiH)
{
	constexpr int32 Wide = 204, Half = 98, Icon = 20, Step = 24; const bool bServer = ServerButton(), bOthers = GMCGameScreens.Conn != nullptr; const int32 X = (GuiW - Wide) / 2; int32 Y = 50 + (GuiH - (bServer ? 190 : 166) - (MCShadow_HasList() ? 24 : 0)) / 4; Items.Reset(); auto Add = [&](EMCPauseAction A, int32 Off, int32 W, const TCHAR* Key, const TCHAR* Picture = nullptr, int32 Size = 0) -> FMCButton& { FMCButton& B = Items.Add_GetRef({ A, Picture, Size }).Button; B.Id = (int32)A; B.X = X + Off; B.Y = Y; B.W = W; if (Picture) B.TooltipKey = Key; else B.Text = MCPlainText(MCLang(Key)); return B; };
	using E = EMCPauseAction; Add(E::ReturnToGame, 0, Wide, TEXT("menu.returnToGame")); Y += Step; Add(E::Advancements, 0, Half, TEXT("gui.advancements")); Add(E::Stats, Wide - Half, Half, TEXT("gui.stats")); Y += Step; Add(E::Friends, 56, Icon, TEXT("gui.friends.open.tooltip"), TEXT("friends/friends"), 16); Add(E::PlayerReporting, 80, Icon, bOthers ? TEXT("menu.other_players") : TEXT("menu.other_players.no_players"), TEXT("pause_menu/other_players"), 16).bActive = bOthers; Add(E::ReportBugs, 104, Icon, TEXT("menu.reportBugs"), TEXT("pause_menu/bug"), 13); Add(E::SendFeedback, 128, Icon, TEXT("menu.sendFeedback"), TEXT("pause_menu/feedback"), 20); Y += Step;
	if (bServer) { FMCButton& B = Add(E::Custom, 0, Wide, TEXT("menu.custom_options.tooltip")); B.Text = GPauseDialog.ButtonTitle; B.TooltipKey = TEXT("menu.custom_options.tooltip"); Y += Step; } if (MCShadow_HasList()) { Add(E::Mods, 0, Wide, TEXT("Mods")).Text = MCPlainText(TEXT("Mods")); Y += Step; } Add(E::Options, 0, Half, TEXT("menu.options")); Add(E::WorldOptions, Wide - Half, Half, TEXT("options.worldOptions.button")); Y += Step; Add(E::Disconnect, 0, Wide, GMCServerPacks.ServerKey == MCOwnWorldKey() ? TEXT("menu.returnToMenu") : TEXT("menu.disconnect"));
	Nav.ScreenW = GuiW; Nav.ScreenH = GuiH; Nav.Items.Reset(); for (const FItem& I : Items) Nav.Items.Add({ I.Button.X, I.Button.Y, I.Button.W, I.Button.H, I.Button.bActive, I.Button.Id });
}
void FMCPauseScreen::Draw(FMCGuiList& L, int32 GuiW, int32 GuiH, int32 Mx, int32 My, double NowMs, TFunctionRef<FString(const FString&)> Lang)
{
	L.MenuBackground(GuiW, GuiH); L.Centered(MCPlainText(Lang(TEXT("menu.game"))), GuiW / 2, 40, -1); for (int32 I = 0; I < Items.Num(); ++I)
	{
		FMCButton& B = Items[I].Button; B.bKeyboard = bKeyboardNav; B.bFocused = bKeyboardNav && Nav.Focused == I; if (Items[I].Does == EMCPauseAction::Disconnect) MCReportUi_DrawDraftButton(L, B, true, Mx, My, NowMs); else B.Draw(L, Mx, My, NowMs); if (!Items[I].Icon) continue; const int32 S = Items[I].IconSize; L.Sprite(Items[I].Icon, B.X + (B.W - S) / 2, B.Y + (B.H - S) / 2, S, S);
		if (Items[I].Does == EMCPauseAction::Friends) if (const int32 Asked = GMCSocial.IsFriendListEnabled() ? GMCSocial.Data().Incoming.Num() : 0) L.Sprite(Asked > 5 ? FString(TEXT("notification/more")) : FString::Printf(TEXT("notification/%d"), Asked), B.X + B.W - 5, B.Y - 3, 8, 8); // so many want to be friends
	}
	for (const FItem& I : Items) MCWidgetTooltip(L, I.Button, Mx, My, NowMs, GuiW, GuiH);
}
int32 FMCPauseScreen::Click(double Mx, double My) { bKeyboardNav = false; for (int32 I = 0; I < Items.Num(); ++I) if (Items[I].Button.Hit(Mx, My)) { Nav.Focused = I; const EMCPauseAction A = Items[I].Does; if (A == EMCPauseAction::Custom) GMCGameScreens.ShowDialog(GPauseDialog); return (int32)A; } return (int32)EMCPauseAction::None; }
