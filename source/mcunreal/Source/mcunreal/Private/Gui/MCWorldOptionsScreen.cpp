#include "Gui/MCWorldOptionsScreen.h"
#include "Gui/MCGuiDraw.h"
#include "Net/MCOwnServer.h"
#include "Player/MCOptions.h"

namespace
{
constexpr int32 Top = 33, Half = 150, Full = 308; FMCRichText Heading(const TCHAR* Key) { FMCRichText T = MCPlainText(MCLang(Key)); for (FMCTextRun& R : T) R.bBold = R.bUnderlined = true; return T; }
FString Pair(const TCHAR* Name, const FString& Value) { return MCLang(TEXT("options.generic_value"), { MCLang(Name), Value }); } FString OnOff(const TCHAR* Name, bool bOn) { return Pair(Name, MCLang(bOn ? TEXT("options.on") : TEXT("options.off"))); } FString HowHard(int32 D) { static const TCHAR* const Keys[] = { TEXT("options.difficulty.peaceful"), TEXT("options.difficulty.easy"), TEXT("options.difficulty.normal"), TEXT("options.difficulty.hard") }; return MCLang(Keys[D & 3]); } FString ModeText(const TCHAR* Name, int32 M) { return Pair(Name, MCLang(*FString::Printf(TEXT("selectWorld.gameMode.%s"), MCOwnWorld::ModeName(M)))); }
}
void FMCWorldOptionsScreen::Open(const FMCWorldSettings& Is, bool bOwnWorld, bool bOnlyOneLife, int32 Rights)
{
	Was = Now = Is; bOwn = bOwnWorld; bOneLife = bOnlyOneLife; Level = Rights; bClosed = bWrongPort = false; Focus = -1; Pane = FMCScrollPane(); Ask = FMCPopupPage(); Box = FMCEditBox(); Box.W = Half; Box.H = 20; if (Was.bShared) Box.Value = LexToString(Was.Port); else Now.Port = Was.Port = MCOwnWorld::FreePort(); PortTip = MCLang(TEXT("lanServer.port")); Settle(true);
}
void FMCWorldOptionsScreen::Escape() { if (Ask.bOpen) Ask.bOpen = false; else bClosed = true; }
void FMCWorldOptionsScreen::Settle(bool bGuestsToo) // one choice rules out another
{
	if (bGuestsToo) Now.bGuests = Now.bShared && Now.bCommands && Was.bGuests; if (!Now.bCommands) Now.OwnMode = Now.Mode = Was.Mode; Now.bForced = bOneLife || !Now.bShared || (!Now.bGuests && Was.bForced);
}
bool FMCWorldOptionsScreen::May(EPart P) const // can it be pressed
{
	switch (P)
	{
	case Mode: case OwnMode: return Now.bCommands && !bOneLife; case Commands: return !bOneLife || Level >= 4; case Difficulty: case Lock: return (bOwn || Level >= 2) && !Was.bLocked; case Rules: return bOwn ? Was.bCommands && !bOneLife : Level >= 2; case Port: return Now.bShared; case Guests: return Now.bShared && Now.bCommands && !MCOwnServer::IsPaper(); case Forced: return Now.bShared && !Now.bGuests && !bOneLife; case Apply: return Changed(); default: return true;
	}
}
bool FMCWorldOptionsScreen::Changed() const
{
	if (bOwn && Now.bShared && bWrongPort) return false; if (Now.Difficulty != Was.Difficulty || Now.bLocked != Was.bLocked) return true; return bOwn && (Now.Mode != Was.Mode || Now.OwnMode != Was.OwnMode || Now.bCommands != Was.bCommands || Now.bShared != Was.bShared || Now.bGuests != Was.bGuests || Now.bForced != Was.bForced || (Now.bShared && Now.Port != Was.Port));
}
void FMCWorldOptionsScreen::Fit() { Pane.Fit(GuiW / 2 - 172, Top, 344, GuiH - 2 * Top, bOwn ? 218 : 81); Box.X = GuiW / 2 + 4; Box.Y = Pane.First() + 166; Box.bEditable = Now.bShared; Box.Hint = Now.bShared ? LexToString(Now.Port) : MCLang(TEXT("lanServer.port")); Box.bFocused = bOwn && Focus == Port && Now.bShared; Box.TextColor = bWrongPort ? 0xFFD50450 : FMCEditBox().TextColor; }
TArray<FMCButton> FMCWorldOptionsScreen::Parts() const // everything that can be pressed, from the first to the last
{
	const int32 X = GuiW / 2 - 154, X2 = X + Half + 8, Y = Pane.First() + 29; TArray<FMCButton> R; auto Add = [&](EPart P, const FString& Text, int32 Px, int32 Py, int32 W, const TCHAR* Tip = nullptr) { FMCButton B = MCMenu_Button(P, MCPlainText(Text), Px, Py, W, Focus == P, May(P)); if (Tip) B.TooltipKey = Tip; R.Add(B); };
	const TCHAR* const NoMode = bOneLife ? TEXT("options.worldOptions.game_mode.disabled.tooltip") : !Now.bCommands ? TEXT("options.worldOptions.game_mode.disabled.operator.tooltip") : nullptr; const TCHAR* const NoHard = May(Difficulty) ? nullptr : !bOwn && Level < 2 ? TEXT("options.worldOptions.difficulty.disabled.operator.tooltip") : bOneLife ? TEXT("options.worldOptions.difficulty.disabled.hardcore.tooltip") : TEXT("options.worldOptions.difficulty.disabled.locked.tooltip"); const TCHAR* const NoRules = May(Rules) ? nullptr : bOwn && bOneLife ? TEXT("editGamerule.inGame.disabled.hardcore.tooltip") : TEXT("editGamerule.inGame.disabled.tooltip");
	if (bOwn) { Add(Mode, ModeText(TEXT("options.worldOptions.game_mode"), Now.Mode), X, Y, Full, NoMode ? NoMode : TEXT("options.worldOptions.game_mode.tooltip")); Add(OwnMode, ModeText(TEXT("options.worldOptions.personal_game_mode"), Now.OwnMode), X, Y + 24, Full, NoMode ? NoMode : TEXT("options.worldOptions.personal_game_mode.tooltip")); Add(Commands, OnOff(TEXT("selectWorld.allowCommands"), Now.bCommands), X, Y + 48, Half, May(Commands) ? TEXT("options.worldOptions.allow_commands.tooltip") : TEXT("options.worldOptions.allow_commands.disabled.tooltip")); }
	const int32 HardX = bOwn ? X2 : X, HardY = bOwn ? Y + 48 : Y; Add(Difficulty, Pair(TEXT("options.difficulty"), HowHard(Now.Difficulty)), HardX, HardY, 130, NoHard); Add(Lock, FString(), HardX + 130, HardY, 20); Add(Rules, MCLang(TEXT("editGamerule.inGame.button")), bOwn ? X : X2, bOwn ? Y + 72 : Y, Half, NoRules); Add(Limits, MCLang(TEXT("restrictions_screen.button")), HardX, HardY + 24, Half);
	if (bOwn)
	{
		const int32 Y2 = Y + 137; Add(Shared, OnOff(TEXT("menu.multiplayerOptions.lan"), Now.bShared), X, Y2, Half, Now.bShared ? TEXT("menu.multiplayerOptions.network.lan.tooltip") : TEXT("menu.multiplayerOptions.network.off.tooltip")); Add(Port, FString(), X2, Y2, Half); R.Last().TooltipText = MCPlainText(PortTip);
		Add(Guests, OnOff(TEXT("options.worldOptions.guest.command_access"), Now.bGuests), X, Y2 + 24, Half, !Now.bShared ? TEXT("options.worldOptions.guest.command_access.disabled.scope.tooltip") : !Now.bCommands ? TEXT("options.worldOptions.guest.command_access.disabled.commands.tooltip") : TEXT("options.worldOptions.guest.command_access.tooltip"));
		Add(Forced, OnOff(TEXT("options.worldOptions.guest.force_game_mode"), Now.bForced), X2, Y2 + 24, Half, bOneLife ? TEXT("options.worldOptions.guest.force_game_mode.off.hardcore.tooltip") : !Now.bShared ? TEXT("options.worldOptions.guest.force_game_mode.off.scope.tooltip") : Now.bGuests ? TEXT("options.worldOptions.guest.force_game_mode.off.commands.tooltip") : Was.bForced ? TEXT("options.worldOptions.guest.force_game_mode.on.tooltip") : TEXT("options.worldOptions.guest.force_game_mode.off.tooltip"));
	}
	Add(Apply, MCLang(TEXT("menu.multiplayerOptions.applyChanges")), X, GuiH - 27, Half); Add(Cancel, MCLang(TEXT("gui.cancel")), X2, GuiH - 27, Half); return R;
}
void FMCWorldOptionsScreen::ReadPort()
{
	const FString Text = Box.Value.TrimStartAndEnd(); const TCHAR* Wrong = nullptr; int32 V = 0; bWrongPort = false; if (Text.IsEmpty()) Now.Port = MCOwnWorld::FreePort(); else if (!Text.IsNumeric() || !LexTryParseString(V, *Text) || V < 1024 || V > 65535) Wrong = TEXT("lanServer.port.invalid"); else if (!(Was.bShared && V == Was.Port) && MCOwnWorld::FreePort(V) != V) Wrong = TEXT("lanServer.port.unavailable"); else Now.Port = V; bWrongPort = Wrong != nullptr; PortTip = Wrong ? MCLang(Wrong, { TEXT("1024"), TEXT("65535") }) : MCLang(TEXT("lanServer.port"));
}
void FMCWorldOptionsScreen::Typed(TFunctionRef<void()> Do) { const FString Before = Box.Value; Do(); if (Box.Value != Before) ReadPort(); }
void FMCWorldOptionsScreen::Finish() { Ask.bOpen = false; if (OnApply) OnApply(Was, Now); bClosed = true; }
void FMCWorldOptionsScreen::Press(int32 P, int32 By)
{
	auto Turn = [By](int32& V) { V = (V + By) & 3; }; switch (P)
	{
	case Mode: Turn(Now.Mode); break; case OwnMode: Turn(Now.OwnMode); break; case Difficulty: Turn(Now.Difficulty); break; case Lock: Now.bLocked = !Now.bLocked; break; case Commands: Now.bCommands = !Now.bCommands; Settle(true); break; case Guests: Now.bGuests = !Now.bGuests; Settle(false); break; case Forced: Now.bForced = !Now.bForced; break; case Rules: if (OnRules) OnRules(); break; case Limits: if (OnLimits) OnLimits(); break;
	case Shared: Now.bShared = !Now.bShared; Box.Value = Now.bShared && Was.bShared ? LexToString(Was.Port) : FString(); Box.Cursor = Box.Highlight = Box.DisplayPos = 0; ReadPort(); Settle(true); break; case Cancel: bClosed = true; break;
	case Apply: if (Now.bLocked == Was.bLocked) { Finish(); break; } Ask = FMCPopupPage(); Ask.bOver = true; Ask.Title = MCPlainText(MCLang(TEXT("difficulty.lock.title"))); Ask.Messages = { MCPlainText(MCLang(TEXT("difficulty.lock.question"), { HowHard(Now.Difficulty) })) }; Ask.Choices = { { MCPlainText(MCLang(TEXT("gui.yes"))), [this] { Finish(); } }, { MCPlainText(MCLang(TEXT("gui.no"))), [this] { Ask.bOpen = false; } } }; Ask.OnClose = [this] { Ask.bOpen = false; }; Ask.bOpen = true; break; default: break; // a locked difficulty stays: asked first
	}
}

void FMCWorldOptionsScreen::Draw(FMCGuiList& L, int32 W, int32 H, int32 Mx, int32 My, double NowMs)
{
	GuiW = W; GuiH = H; Fit(); const TArray<FMCButton> All = Parts(); const bool bIn = Pane.Over(Mx, My) && !Ask.bOpen; const int32 Hx = Ask.bOpen ? -1 : Mx, Hy = Ask.bOpen ? -1 : My; L.MenuBackground(W, H, true); L.Texture(TEXT("textures/gui/inworld_menu_list_background.png"), 0, Top, 0, Pane.At, W, Pane.H, 32, 32); L.Centered(MCPlainText(MCLang(TEXT("options.worldOptions.title"))), W / 2, 12, -1);
	L.Clip(Pane.X, Top, Pane.X + Pane.W, H - Top); L.Centered(Heading(TEXT("options.worldOptions.general.title")), W / 2, Pane.First() + 12, -1); if (bOwn) { L.Centered(Heading(TEXT("options.worldOptions.multiplayer.title")), W / 2, Pane.First() + 149, -1); Box.Draw(L, NowMs); }
	for (const FMCButton& B : All) if (B.Id < Apply && B.Id != Port) { if (B.Id != Lock) { B.Draw(L, bIn ? Mx : -1, bIn ? My : -1, NowMs); continue; } const bool bHot = B.bFocused || (bIn && Mx >= B.X && My >= B.Y && Mx < B.X + 20 && My < B.Y + 20); L.Sprite(FString(Now.bLocked ? TEXT("widget/locked_button") : TEXT("widget/unlocked_button")) + (!B.bActive ? TEXT("_disabled") : bHot ? TEXT("_highlighted") : TEXT("")), B.X, B.Y, 20, 20); }
	L.Unclip(); Pane.Bar(L); for (const FMCButton& B : All) if (B.Id >= Apply) B.Draw(L, Hx, Hy, NowMs); L.Texture(TEXT("textures/gui/inworld_header_separator.png"), 0, Top - 2, 0, 0, W, 2, 32, 2); L.Texture(TEXT("textures/gui/inworld_footer_separator.png"), 0, H - Top, 0, 0, W, 2, 32, 2); if (Ask.bOpen) Ask.Draw(L, W, H, Mx, My, NowMs); else if (bIn) for (const FMCButton& B : All) MCWidgetTooltip(L, B, Mx, My, NowMs, W, H);
}
bool FMCWorldOptionsScreen::Click(double Mx, double My, bool bShift)
{
	if (Ask.bOpen) return Ask.Click((int32)Mx, (int32)My); Focus = -1; if (Pane.Press(Mx, My)) return true; const bool bIn = Pane.Over(Mx, My); for (const FMCButton& B : Parts()) { if (B.Id < Apply && !bIn) continue; if (B.Id == Port) { if (!B.bActive || Mx < B.X || My < B.Y || Mx >= B.X + B.W || My >= B.Y + B.H) continue; Focus = Port; Fit(); Box.Click(Mx, bShift); return true; } if (B.Hit(Mx, My)) { Press(B.Id, bShift ? -1 : 1); return true; } } return false;
}
void FMCWorldOptionsScreen::Wheel(double Mx, double My, double By) // scrolls the page; where there is nothing to scroll it can turn what is under the mouse
{
	if (Ask.bOpen || By == 0) return; if (Pane.Most()) { Pane.Wheel(By); return; } if (MCOptions_WheelCycles() && Pane.Over(Mx, My)) for (const FMCButton& B : Parts()) if (B.bActive && B.Id != Lock && B.Id != Rules && B.Id != Limits && B.Id != Port && Mx >= B.X && My >= B.Y && Mx < B.X + B.W && My < B.Y + B.H) { Press(B.Id, By > 0 ? -1 : 1); return; }
}
bool FMCWorldOptionsScreen::Key(int32 Vk, bool bShift, bool bCtrl)
{
	if (Ask.bOpen) return Ask.Key(Vk, bShift); if (Vk == MCMenuKey::Esc) { Escape(); return true; } if (MCMenuKey::Tabs(Vk)) { TArray<FMCButton> Way = Parts().FilterByPredicate([](const FMCButton& B) { return B.bActive; }); const FMCButton To = Way[MCMenuKey::Next(Way.IndexOfByPredicate([this](const FMCButton& B) { return B.Id == Focus; }), Way.Num(), bShift)]; Focus = To.Id; if (Focus < Apply) Pane.Show(To.Y, To.H, 10); Fit(); return true; }
	if (Focus == Port) { Typed([&] { Box.KeyClip(Vk, bShift, bCtrl); }); return true; } if (!MCMenuKey::Presses(Vk) || Focus < 0 || !May((EPart)Focus)) return false; MCUi_Click(); Press(Focus, bShift ? -1 : 1); return true;
}
void FMCWorldOptionsScreen::Char(TCHAR C) { if (Focus == Port && !Ask.bOpen) Typed([&] { Box.Char(C); }); }
