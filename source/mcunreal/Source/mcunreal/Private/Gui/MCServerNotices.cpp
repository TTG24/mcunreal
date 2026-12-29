#include "Gui/MCServerNotices.h"
#include "Gui/MCEditBox.h"
#include "Gui/MCGuiDraw.h"
#include "Gui/MCRowList.h"
#include "Gui/MCTooltip.h"

namespace
{
FMCRichText Say(const TCHAR* Key, bool bBold = false) { FMCRichText T = MCPlainText(MCLang(Key)); for (FMCTextRun& R : T) R.bBold = bBold; return T; } bool Has(const FMCFocusItem& I, double X, double Y) { return X >= I.X && X < I.X + I.W && Y >= I.Y && Y < I.Y + I.H; }
void Bar(FMCGuiList& L, const void* Of, double& Scroll, int32 X, int32 Y, int32 H, int32 Over) { if (Over <= 0) return; const int32 Knob = FMath::Clamp(H * H / (H + Over), 32, FMath::Max(H - 8, 32)); FMCBoxInput::Bar(Of, Scroll, X, Y, H, Over, Knob); L.Sprite(TEXT("widget/scroller_background"), X, Y, 6, H); L.Sprite(TEXT("widget/scroller"), X, Y + (int32)Scroll * (H - Knob) / Over, 6, Knob); }
void Press(FMCGuiList& L, const FMCFocusItem& I, const FMCRichText& Text, bool bFocus, bool bKeys, int32 Mx, int32 My, double NowMs) { FMCButton B; B.X = I.X; B.Y = I.Y; B.W = I.W; B.Text = Text; B.bFocused = bFocus; B.bKeyboard = bKeys; B.Draw(L, Mx, My, NowMs); }
bool Walk(FMCFocusNav& Nav, int32 Vk, bool bShift, int32 W, int32 H) { using namespace MCMenuKey; Nav.ScreenW = W; Nav.ScreenH = H; const int32 Dir = Way(Vk) < 0 ? 0 : Way(Vk) > 0 ? 1 : Vk == Left ? 2 : Vk == Right ? 3 : -1; if (Tabs(Vk)) Nav.Tab(!bShift); else if (Dir >= 0) Nav.Arrow(Dir); else return false; return true; }
}
void FMCLongNotice::OpenWarning() { *this = FMCLongNotice(); Title = Say(TEXT("multiplayerWarning.header"), true); Message = Say(TEXT("multiplayerWarning.message")); TickText = Say(TEXT("multiplayerWarning.check")); for (FMCTextRun& R : TickText) { R.bHasColor = true; R.Color = 0xE0E0E0; } YesText = Say(TEXT("gui.proceed")); NoText = Say(TEXT("gui.back")); }
void FMCLongNotice::OpenRules(const FString& Rules) { *this = FMCLongNotice(); bEscapes = false; Title = Say(TEXT("multiplayer.codeOfConduct.title"), true); Message = MCPlainText(Rules); TickText = Say(TEXT("multiplayer.codeOfConduct.check")); YesText = Say(TEXT("gui.acknowledge")); NoText = Say(TEXT("menu.disconnect")); }
void FMCLongNotice::Lay()
{
	Lines.Reset(); MCGui_Split(Message, GuiW - 108, Lines); const int32 H = FMath::Min(Lines.Num() * 9 + 8, GuiH - 100), Y = (GuiH - H - 94) / 2, Mid = GuiW / 2, W = 21 + MCGui_Width(TickText), Low = Y + H + 49; Box = FIntRect(50, Y + 29, GuiW - 50, Y + 29 + H); Scroll = FMath::Clamp(Scroll, 0.0, (double)Over()); Nav.Items = { { Box.Min.X, Box.Min.Y, Box.Width(), H }, { Mid - W / 2, Low, W, 17 }, { Mid - 154, Low + 25, 150, 20 }, { Mid + 4, Low + 25, 150, 20 } };
}
void FMCLongNotice::Do(int32 I) { if (I == Tick) bTicked = !bTicked; else if (I >= Yes && Answer) { const TFunction<void(bool, bool)> Call = Answer; Call(I == Yes, bTicked); } }
void FMCLongNotice::Draw(FMCGuiList& L, int32 Mx, int32 My, double NowMs)
{
	Lay(); auto Lit = [&](int32 I) { return bKeys ? Nav.Focused == I : Has(Nav.Items[I], Mx, My); }; L.MenuBackground(GuiW, GuiH, false); L.Centered(Title, GuiW / 2, Box.Min.Y - 29, -1); L.Sprite(Lit(Text) ? TEXT("widget/text_field_highlighted") : TEXT("widget/text_field"), Box.Min.X, Box.Min.Y, Box.Width(), Box.Height()); Bar(L, this, Scroll, Box.Max.X, Box.Min.Y, Box.Height(), Over());
	L.Clip(Box.Min.X + 1, Box.Min.Y + 1, Box.Max.X - 1, Box.Max.Y - 1); for (int32 I = 0; I < Lines.Num(); ++I) if (const int32 Y = Box.Min.Y + 4 + I * 9 - (int32)Scroll; Y > Box.Min.Y - 9 && Y < Box.Max.Y) L.String(Lines[I], Box.Min.X + 4, Y, -1); L.Unclip();
	const FMCFocusItem& T = Nav.Items[Tick]; L.Sprite(FString(bTicked ? TEXT("widget/checkbox_selected") : TEXT("widget/checkbox")) + (Lit(Tick) ? TEXT("_highlighted") : TEXT("")), T.X, T.Y, 17, 17); L.String(TickText, T.X + 21, T.Y + 4, -1); Press(L, Nav.Items[Yes], YesText, Nav.Focused == Yes, bKeys, Mx, My, NowMs); Press(L, Nav.Items[No], NoText, Nav.Focused == No, bKeys, Mx, My, NowMs);
}
bool FMCLongNotice::Click(int32 Mx, int32 My) { Lay(); bKeys = false; for (int32 I = 0; I < Nav.Items.Num(); ++I) if (Has(Nav.Items[I], Mx, My)) { Nav.Focused = I; if (I != Text) MCUi_Mark(); Do(I); return true; } return false; }
void FMCLongNotice::Wheel(double Mx, double My, double By) { Lay(); if (Mx >= Box.Min.X && Mx < Box.Max.X + 6 && My >= Box.Min.Y && My < Box.Max.Y) Scroll = FMath::Clamp(Scroll - By * 9, 0.0, (double)Over()); }
void FMCLongNotice::Key(int32 Vk, bool bShift)
{
	Lay(); bKeys = true; if (Vk == MCMenuKey::Esc) { if (bEscapes) Do(No); return; } if (MCMenuKey::Presses(Vk)) { Do(Nav.Focused); return; } const double To = Scroll + 9 * MCMenuKey::Way(Vk); if (Nav.Focused == Text && To != Scroll && To > -9 && To < Over() + 9 && Over()) { const double Was = Scroll; Scroll = FMath::Clamp(To, 0.0, (double)Over()); if (Scroll != Was) return; } Walk(Nav, Vk, bShift, GuiW, GuiH); // the arrows scroll the text first
}

void FMCRestrictionsScreen::Open(int32 ChatShown, bool bAccountForbids, bool bFriendsOnly)
{
	constexpr int32 Red = 0xFF5555, Green = 0x55FF55, Yellow = 0xFFFF55; Parts.Reset(); Scroll = 0; Nav = FMCFocusNav(); auto Why = [this](const FString& Key, EGo Does) { FPart P; P.Text = Say(*(TEXT("chat_restriction.") + Key), true); for (FMCTextRun& R : P.Text) { R.bHasColor = true; R.Color = Red; } P.Button = Say(*(TEXT("chat_restriction.") + (Does == EGo::Account ? Key : FString(TEXT("chat_disabled_by_options"))) + TEXT(".action"))); P.Does = Does; Parts.Add(MoveTemp(P)); };
	if (ChatShown) Why(ChatShown == 2 ? TEXT("chat_and_commands_disabled_by_options") : TEXT("chat_disabled_by_options"), EGo::ChatOptions); if (bAccountForbids) Why(TEXT("disabled_by_profile"), EGo::Account);
	const bool bPlayers = !ChatShown && !bAccountForbids, bGame = ChatShown != 2; struct FLine { const TCHAR* What; bool bCan; }; FPart Can; for (const FLine& O : { FLine{ TEXT("send_messages"), bPlayers }, { TEXT("send_commands"), bGame }, { TEXT("receive_system_messages"), bGame }, { TEXT("receive_player_messages"), bPlayers } })
	{
		const bool bSome = O.bCan && bFriendsOnly && FString(O.What) == TEXT("receive_player_messages"); FMCTextRun R; R.Text = (Can.Text.Num() ? TEXT("\n") : TEXT("")) + MCLang(*(FString(TEXT("restrictions_screen.permission.")) + O.What + (bSome ? TEXT(".friends_only") : O.bCan ? TEXT(".allowed") : TEXT(".denied")))); R.bHasColor = true; R.Color = bSome ? Yellow : O.bCan ? Green : Red; Can.Text.Add(R);
	}
	Parts.Add(MoveTemp(Can));
}
void FMCRestrictionsScreen::Lay()
{
	int32 Y = 0; for (FPart& P : Parts) { if (&P == &Parts.Last() && Parts.Num() > 1) Y += 10; P.Lines.Reset(); MCGui_Split(P.Text, 242, P.Lines); P.Y = Y; Y += P.Lines.Num() * 9 + 8 + (P.Button.Num() ? 20 : 0); } BodyH = Y; const int32 H = FMath::Min(Y, GuiH - 66), Mid = GuiW / 2, Top = FMath::Min(63, GuiH - 33 - H); Pane = FIntRect(Mid - 135, Top, Mid + 135, Top + H); Scroll = FMath::Clamp(Scroll, 0.0, (double)FMath::Max(0, BodyH - H)); Nav.Items.Reset();
	for (int32 I = 0; I < Parts.Num(); ++I) { const FPart& P = Parts[I]; const int32 At = Top + P.Y - (int32)Scroll, High = P.Lines.Num() * 9 + 8; Nav.Items.Add({ Mid - 125, At, 250, High, true, -1 - I }); if (P.Button.Num()) Nav.Items.Add({ Mid - 100, At + High, 200, 20, true, I }); } Nav.Items.Add({ Mid - 154, GuiH - 26, 150, 20, true, 100 }); Nav.Items.Add({ Mid + 4, GuiH - 26, 150, 20, true, 101 }); // the payload: a text, its button, the two below
}
bool FMCRestrictionsScreen::Do(int32 I) { const int32 P = Nav.Items.IsValidIndex(I) ? Nav.Items[I].Payload : -1; if (P < 0) return false; if (P == 100) { if (OpenSettings) OpenSettings(); } else if (P == 101) { if (Back) Back(); } else if (Go) { const TFunction<void(EGo)> Call = Go; Call(Parts[P].Does); } return true; }
void FMCRestrictionsScreen::Draw(FMCGuiList& L, int32 Mx, int32 My, double NowMs)
{
	Lay(); L.MenuBackground(GuiW, GuiH, false); L.Centered(Say(TEXT("restrictions_screen.title")), GuiW / 2, 12, -1); L.Clip(Pane.Min.X, Pane.Min.Y, Pane.Max.X, Pane.Max.Y); for (int32 I = 0; I < Nav.Items.Num(); ++I)
	{
		const FMCFocusItem& N = Nav.Items[I]; const bool bOn = Nav.Focused == I; if (N.Payload == 100) L.Unclip(); if (N.Payload >= 0) { Press(L, N, N.Payload < 100 ? Parts[N.Payload].Button : Say(N.Payload == 100 ? TEXT("options.online.xboxSettings") : TEXT("gui.done")), bOn, bKeys, Mx, My, NowMs); continue; }
		if (bOn && bKeys) { L.Fill(N.X, N.Y, N.X + N.W, N.Y + N.H, 0xFFFFFFFF); L.Fill(N.X + 1, N.Y + 1, N.X + N.W - 1, N.Y + N.H - 1, 0xFF000000); } int32 Y = N.Y + 4; for (const FMCRichText& T : Parts[-1 - N.Payload].Lines) { L.Centered(T, GuiW / 2, Y, -1); Y += 9; }
	}
	Bar(L, this, Scroll, Pane.Max.X - 6, Pane.Min.Y, Pane.Height(), BodyH - Pane.Height());
}
bool FMCRestrictionsScreen::Click(int32 Mx, int32 My) { Lay(); bKeys = false; for (int32 I = 0; I < Nav.Items.Num(); ++I) if (const FMCFocusItem& N = Nav.Items[I]; Has(N, Mx, My) && (N.Payload >= 100 || (My >= Pane.Min.Y && My < Pane.Max.Y))) { Nav.Focused = I; Do(I); return true; } return false; }
void FMCRestrictionsScreen::Wheel(double Mx, double My, double By) { Lay(); if (Pane.Contains(FIntPoint((int32)Mx, (int32)My))) Scroll = FMath::Clamp(Scroll - By * 10, 0.0, (double)FMath::Max(0, BodyH - Pane.Height())); }
bool FMCRestrictionsScreen::Key(int32 Vk, bool bShift) { Lay(); bKeys = true; if (Vk == MCMenuKey::Esc) { if (Back) Back(); return true; } if (MCMenuKey::Presses(Vk)) return Do(Nav.Focused); Walk(Nav, Vk, bShift, GuiW, GuiH); return false; }
