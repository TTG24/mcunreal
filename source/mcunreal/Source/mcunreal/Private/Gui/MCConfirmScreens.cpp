#include "Gui/MCConfirmScreens.h"
#include "Gui/MCGuiDraw.h"
#include "Gui/MCTooltip.h"
#include "HAL/PlatformApplicationMisc.h"

static constexpr int32 LineH = 9, ButtonH = 20;
FMCRichText FMCNotice::Say(const TCHAR* Key) { return MCPlainText(MCLang(Key)); }
void FMCNotice::Place(FPlan& P, int32 TextH) const { P.TitleY = (GuiH - (TextH + 41 + ButtonH)) / 2; P.TextY = P.TitleY + 17; P.ButtonY = P.TextY + TextH + 24; } // all in the middle
FMCNotice::FPlan FMCNotice::Plan() const
{
	constexpr int32 Most = 15; FPlan P; MCGui_Split(Message, Wrap(), P.Lines); if (P.Lines.Num() > Most) { P.Lines.SetNum(Most); const FMCRichText Dots = MCPlainText(TEXT("...")); FMCRichText& Last = P.Lines.Last(); Last = MCGui_Head(Last, MCGui_Width(Last) - MCGui_Width(Dots)); Last.Append(Dots); } Place(P, P.Lines.Num() * LineH);
	TArray<FChoice> All; Choices(All); int32 X = GuiW + P.Gap; for (const FChoice& C : All) X -= C.W + P.Gap; X /= 2; for (int32 I = 0; I < All.Num(); ++I) { FMCButton B; B.X = X; B.Y = P.ButtonY; B.W = All[I].W; B.Text = All[I].Text; B.bActive = All[I].bActive; B.Id = I; B.bKeyboard = bKeyboardNav; B.bFocused = bKeyboardNav && Nav.Focused == I; X += B.W + P.Gap; P.Buttons.Add(B); } return P;
}
void FMCNotice::DrawParts(FMCGuiList& L, int32 Mx, int32 My, double NowMs) const { const FPlan P = Plan(); L.Centered(Title, GuiW / 2, P.TitleY, -1); int32 Y = P.TextY; for (const FMCRichText& T : P.Lines) { L.Centered(T, GuiW / 2, Y, -1); Y += LineH; } More(L, P, NowMs); for (const FMCButton& B : P.Buttons) B.Draw(L, Mx, My, NowMs); }
bool FMCNotice::Click(int32 Mx, int32 My) { for (const FMCButton& B : Plan().Buttons) if (B.Hit(Mx, My)) { TArray<FChoice> All; Choices(All); if (All[B.Id].Do) All[B.Id].Do(); return true; } return false; } // the choice may make this page go away
static void Fill(FMCFocusNav& N, const FMCNotice& Of) { N.ScreenW = Of.GuiW; N.ScreenH = Of.GuiH; N.Items.Reset(); for (const FMCButton& B : Of.Plan().Buttons) N.Items.Add({ B.X, B.Y, B.W, B.H, B.bActive, B.Id }); }
void FMCNotice::SetInitialFocus() { Fill(Nav, *this); if (bKeyboardNav) Nav.Tab(true); }
bool FMCNotice::Key(int32 Vk, bool bShift)
{
	constexpr int32 Esc = 41, Tab = 9, BackTab = 43, Right = 1073741903, Up = Right + 3; Fill(Nav, *this); bKeyboardNav = true; if (Vk == Esc) return Escape(); if (Vk == Tab || Vk == BackTab) Nav.Tab(Vk == Tab && !bShift); else if (Vk >= Right && Vk <= Up) Nav.Arrow(Up - Vk); else if (Vk == 40 || Vk == 44 || Vk == 88) if (const int32 I = Nav.PressSelection(); I >= 0) { TArray<FChoice> All; Choices(All); if (All[I].Do) All[I].Do(); return true; } return false; // the numbers of the arrows run from right to up
}

void FMCConfirmScreen::Choices(TArray<FChoice>& Out) const { const bool bCan = DelayTicker <= 0; for (const bool b : { true, false }) Out.Add({ b ? Or(YesText, TEXT("gui.yes")) : Or(NoText, TEXT("gui.no")), [C = Callback, b] { if (C) C(b); }, 150, bCan }); }
bool FMCConfirmScreen::Escape() { if (DelayTicker > 0) return false; if (const auto C = Callback) C(false); return true; }

void FMCConfirmLinkScreen::Open(int32 W, int32 H, const FString& InUrl, bool bInTrusted) { FMCNotice::Open(W, H); Url = InUrl; bTrusted = bInTrusted; Message = MCPlainText(MCLang(bTrusted ? TEXT("chat.link.confirmTrusted") : TEXT("chat.link.confirm")) + TEXT(" ") + Url); YesText = Say(bTrusted ? TEXT("chat.link.open") : TEXT("gui.yes")); NoText = Say(bTrusted ? TEXT("gui.cancel") : TEXT("gui.no")); }
void FMCConfirmLinkScreen::Choices(TArray<FChoice>& Out) const { Out.Add({ YesText, OnOpen, 100 }); Out.Add({ Say(TEXT("chat.copy")), [U = Url, C = OnCopy] { FPlatformApplicationMisc::ClipboardCopy(*U); if (C) C(); }, 100 }); Out.Add({ NoText, OnNo, 100 }); }
void FMCConfirmLinkScreen::Place(FPlan& P, int32 TextH) const { FMCNotice::Place(P, bTrusted ? TextH : TextH + 17); }
void FMCConfirmLinkScreen::More(FMCGuiList& L, const FPlan& P, double) const { if (bTrusted) return; FMCRichText T = Say(TEXT("chat.link.warning")); for (FMCTextRun& R : T) { R.bHasColor = true; R.Color = 0xFFCCCC; } L.Centered(T, GuiW / 2, P.TextY + P.Lines.Num() * LineH + 8, -1); }

void FMCAlertScreen::Place(FPlan& P, int32 TextH) const { P.TitleY = 70; P.TextY = 90; P.ButtonY = FMath::Clamp(P.TextY + TextH + 12, GuiH / 6 + 96, GuiH - 24); }

FMCGenericWaitingScreen FMCGenericWaitingScreen::CreateWaitingWithoutButton(const FMCRichText& T, const FMCRichText& M) { FMCGenericWaitingScreen S; S.Title = T; S.Message = M; S.bShowButton = false; return S; }
FMCGenericWaitingScreen FMCGenericWaitingScreen::CreateWaiting(const FMCRichText& T, const FMCRichText& Label, const TFunction<void()>& Done) { FMCGenericWaitingScreen S; S.Title = T; S.ButtonLabel = Label; S.ButtonCallback = Done; return S; }
FMCGenericWaitingScreen FMCGenericWaitingScreen::CreateCompleted(const FMCRichText& T, const FMCRichText& M, const FMCRichText& Label, const TFunction<void()>& Done) { FMCGenericWaitingScreen S = CreateWaiting(T, Label, Done); S.Message = M; S.bShowLoadingDots = false; S.bCloseOnEscape = true; S.DisableButtonTicks = 20; return S; }
void FMCGenericWaitingScreen::Place(FPlan& P, int32 TextH) const { P.TitleY = 80; P.TextY = bShowLoadingDots ? 132 : 120; P.ButtonY = FMath::Min(120 + FMath::Max(TextH + LineH, 45), GuiH - 40); }
void FMCGenericWaitingScreen::More(FMCGuiList& L, const FPlan&, double NowMs) const { static const TCHAR* const Turn[] = { TEXT("O o o"), TEXT("o O o"), TEXT("o o O"), TEXT("o O o") }; if (bShowLoadingDots) L.Centered(MCPlainText(Turn[(int64)(NowMs / 300) % 4]), GuiW / 2, 120, 0xFFA0A0A0); }
bool FMCGenericWaitingScreen::Escape() { if (!bCloseOnEscape || !bShowButton || !bButtonActive) return false; if (const auto C = ButtonCallback) C(); return true; }

void FMCNoticeWithLinkScreen::Choices(TArray<FChoice>& Out) const { Out.Add({ Say(TEXT("chat.link.open")), OnOpen, 120 }); Out.Add({ Say(TEXT("gui.copy_link_to_clipboard")), [U = Uri] { FPlatformApplicationMisc::ClipboardCopy(*U); }, 120 }); Out.Add({ Say(TEXT("gui.back")), OnBack, 120 }); }
void FMCNoticeWithLinkScreen::Place(FPlan& P, int32 TextH) const { P.Gap = 5; P.TitleY = (GuiH - (TextH + 29 + ButtonH)) / 2; P.TextY = P.TitleY + 19; P.ButtonY = P.TextY + TextH + 10; }
