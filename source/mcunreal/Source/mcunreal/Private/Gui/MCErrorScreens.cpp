#include "Gui/MCErrorScreens.h"
#include "Gui/MCGuiDraw.h"
#include "Gui/MCNarrator.h"
#include "Gui/MCOptionsList.h"
#include "Gui/MCOwnLogo.h"
#include "Gui/MCTooltip.h"
#include "Player/MCOptions.h"

FMCAlertScreen GMCMenuSafeModeFailed; FMCErrorScreen GMCMenuError; FMCDatapackLoadFailureScreen GMCMenuDatapackFailure; FMCOutOfMemoryScreen GMCMenuOutOfMemory; FMCAccessibilityOnboardingScreen GMCMenuOnboarding; bool GMCMenuSafeModeFailedOpen = false, GMCMenuErrorOpen = false, GMCMenuDatapackFailureOpen = false, GMCMenuOutOfMemoryOpen = false, GMCMenuOnboardingOpen = false;

void FMCAccessibilityOnboardingScreen::Open(int32 W, int32 H) { GuiW = W; GuiH = H; Since = 0; bLeaving = bFinished = false; FadeAlpha = 1; MCGui_Split(MCPlainText(MCLang(TEXT("accessibility.onboarding.screen.title"))), 374, Lines); if (const FMCOption* O = GMCOptions.Find(TEXT("narrator"))) NarratorText = MCPlainText(MCGenericLabel(MCLang(*O->Caption), MCOptionValueText(*O))); }
void FMCAccessibilityOnboardingScreen::Tick(double NowMs) // only the second half of the time shows it
{
	constexpr double InMs = 2000, OutMs = 1000; if (!Since) Since = NowMs; const double T = (NowMs - Since) / (bLeaving ? OutMs : InMs); FadeAlpha = FMath::Clamp((bLeaving ? 1 - T : T) * 2 - 1, 0.0, 1.0); if (!bLeaving || T < 1 || bFinished) return; bFinished = true; if (OnFinished) OnFinished(); if (OnClose) OnClose();
}
TArray<FMCButton> FMCAccessibilityOnboardingScreen::Buttons(int32& TextY) const // two next to each other
{
	constexpr int32 CellW = 158, CellH = 28; const int32 TextH = Lines.Num() * 9 + 16; TextY = FMath::Min(120, GuiH - 33 - TextH - 2 * CellH - 8) + 8; TArray<FMCButton> Out; const FMCRichText Texts[] = { NarratorText, MCPlainText(MCLang(TEXT("options.sounds"))), MCPlainText(MCLang(TEXT("accessibility.onboarding.accessibility.button"))), MCPlainText(MCLang(TEXT("options.language"))), MCPlainText(MCLang(TEXT("gui.continue"))) };
	for (int32 I = 0; I <= Go; ++I) { FMCButton B; B.Id = I; B.W = 150; B.Text = Texts[I]; B.X = I == Go ? (GuiW - B.W) / 2 : GuiW / 2 - CellW + I % 2 * CellW + 4; B.Y = I == Go ? GuiH - 26 : TextY - 8 + TextH + 8 + I / 2 * CellH; B.bActive = I != Narrator || GMCNarrator.IsActive(); B.Alpha = FadeAlpha; Out.Add(B); } return Out;
}
void FMCAccessibilityOnboardingScreen::Draw(FMCGuiList& L, int32 Mx, int32 My, double NowMs) const
{
	struct FIcon { const TCHAR* Name; int32 Size; }; static const FIcon Icons[] = { {}, { TEXT("icon/music_notes"), 16 }, { TEXT("icon/accessibility"), 15 }, { TEXT("icon/language"), 15 }, {} }; const int32 Ink = MCFadeWhite(FadeAlpha); int32 Y; const TArray<FMCButton> All = Buttons(Y); L.MenuBackground(GuiW, GuiH, false); for (const FMCRichText& T : Lines) { L.Centered(T, GuiW / 2, Y + 4, Ink); Y += 9; }
	for (const FMCButton& B : All) { const FIcon& I = Icons[B.Id]; if (!I.Name) { B.Draw(L, Mx, My, NowMs); continue; } FMCButton Plain = B; Plain.Text.Reset(); Plain.Draw(L, Mx, My, NowMs); const int32 Right = B.X + B.W - I.Size; FMCRichText T = B.Text; if (FadeAlpha < 1) for (FMCTextRun& R : T) { R.bHasColor = true; R.Color = Ink & 0xFFFFFF; } MCScrollingLabel(L, T, B.X + B.W / 2, B.X + 2, Right - 4, B.Y, B.Y + B.H, NowMs); L.Sprite(I.Name, Right - 2, B.Y + (B.H - I.Size) / 2, I.Size, I.Size, Ink); } MCOwnLogo_Draw(L, GuiW / 2, 30, 4.0, -1);
}
bool FMCAccessibilityOnboardingScreen::Click(int32 Mx, int32 My) { int32 Y; for (const FMCButton& B : Buttons(Y)) if (B.Hit(Mx, My)) { const TFunction<void()> Do[] = { OnNarrator, OnSound, OnAccessibility, OnLanguage, [this] { Leave(); } }; if (Do[B.Id]) Do[B.Id](); return true; } return false; }
bool FMCAccessibilityOnboardingScreen::Key(int32 Vk) { constexpr int32 Esc = 41; if (Vk != Esc) return false; Leave(); return true; }
