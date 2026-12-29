#include "Gui/MCLoadingOverlay.h"
#include "Gui/MCOwnLogo.h"

void FMCLoadingOverlay::Draw(FMCGuiList& L, int32 GuiW, int32 GuiH, double NowMs, float Progress, bool bDark)
{
	constexpr double InMs = 500, HoldMs = 1000, OutMs = 1000; if (!bActive) return; CurrentProgress = FMath::Clamp(FMath::Lerp(CurrentProgress, Progress, 1 - (float)FMath::Pow(0.85, FMath::Max(NowMs - LastMs, 0.0) / 50)), 0.0f, 1.0f); LastMs = NowMs; if (FadeOutStart < 0 && Progress >= 1 && (!bFadeIn || NowMs - FadeInStart >= HoldMs)) FadeOutStart = NowMs;
	const double Gone = FadeOutStart < 0 ? 0 : (NowMs - FadeOutStart) / OutMs; if (Gone >= 2) { bActive = false; return; } // first the bar goes, then the page
	const float Page = Gone >= 1 ? (float)(2 - Gone) : bFadeIn ? (float)FMath::Clamp((NowMs - FadeInStart) / InMs, 0.0, 1.0) : 1, Bar = (float)FMath::Clamp(1 - Gone, 0.0, 1.0); auto Ink = [](uint32 Rgb, float A) { return (int32)((uint32)FMath::Clamp(FMath::CeilToInt32(A * 255), 0, 255) << 24 | Rgb); }; constexpr uint32 Night = 0x10162C, White = 0xFFFFFF; L.Fill(0, 0, GuiW, GuiH, Ink(bDark ? 0 : Night, Gone >= 1 ? Page : FMath::Max(Page, 0.15f)));
	const double Size = FMath::Min(GuiW * 0.75, (double)GuiH) / 4, Dots = FMath::Max(2.0, Size / 12); const int32 Mid = GuiW / 2; MCOwnLogo_Draw(L, Mid, GuiH / 2 - 4 * Dots, Dots, Ink(White, Page)); if (Bar <= 0) return;
	const int32 Half = (int32)(Size * 2), X0 = Mid - Half, X1 = Mid + Half, Y0 = (int32)(GuiH * 0.8325) - 5, Y1 = Y0 + 10, C = Ink(White, Bar); L.Fill(X0 + 1, Y0, X1 - 1, Y0 + 1, C); L.Fill(X0 + 1, Y1 - 1, X1 - 1, Y1, C); L.Fill(X0, Y0, X0 + 1, Y1, C); L.Fill(X1 - 1, Y0, X1, Y1, C); L.Fill(X0 + 2, Y0 + 2, X0 + FMath::Max(2, FMath::CeilToInt32((X1 - X0 - 2) * CurrentProgress)), Y1 - 2, C);
}
