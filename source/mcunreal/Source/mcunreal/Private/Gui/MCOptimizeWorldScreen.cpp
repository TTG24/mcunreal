// MCOptimizeWorldScreen.cpp — Q225: OptimizeWorldScreen.java (CL/gui/screens/worldselection).
#include "Gui/MCOptimizeWorldScreen.h"
#include "Gui/MCTooltip.h" // MCLang(const TCHAR*) (MCTooltip.h:28)

namespace
{
	// Component.translatable(key, args): each %s takes the next arg in order (TranslatableContents.java; same port as MCDialogInput.cpp:11-21).
	FString MCOW_LangArgs(const TCHAR* Key, const TArray<FString>& Args)
	{
		FString S = MCLang(Key);
		for (const FString& A : Args)
		{
			const int32 I = S.Find(TEXT("%s"), ESearchCase::CaseSensitive);
			if (I == INDEX_NONE) break;
			S = S.Left(I) + A + S.RightChop(I + 2);
		}
		return S;
	}

	// DIMENSION_COLORS (OptimizeWorldScreen.java:35-42): overworld -13408734, nether -10075085, end -8943531,
	// defaultReturnValue -2236963; the keys are the Level identifiers (Level.java:95-97).
	int32 MCOwDimColor(const FString& Id)
	{
		if (Id == TEXT("minecraft:overworld")) return -13408734;
		if (Id == TEXT("minecraft:the_nether")) return -10075085;
		if (Id == TEXT("minecraft:the_end")) return -8943531;
		return -2236963;
	}
}

void FMCOptimizeWorldScreen::Open(int32 W, int32 H)
{
	GuiW = W; GuiH = H;
	CancelText = MCPlainText(MCLang(TEXT("gui.cancel")));                     // CommonComponents.GUI_CANCEL (OptimizeWorldScreen.java:106; CommonComponents.java:11)
	CancelButton.W = 200; CancelButton.H = 20;                                // bounds(..., 200, 20) (OptimizeWorldScreen.java:109)
	CancelButton.Text = CancelText;
}

void FMCOptimizeWorldScreen::Draw(FMCGuiList& L, int32 Mx, int32 My, double NowMs) const
{
	L.MenuBackground(GuiW, GuiH, false);                                      // Screen.extractBackground: opened from the main-menu edit-world pages (MCMainMenu.cpp:648-659), not an in-world screen (Screen.java:446-456,480-500)
	L.Centered(State.Title, GuiW / 2, 20, -1);                                // graphics.centeredText(font, title, width / 2, 20, -1) (OptimizeWorldScreen.java:138)
	const int32 X0 = GuiW / 2 - 150, X1 = GuiW / 2 + 150;                     // x0, x1 (:139-140)
	const int32 Y0 = GuiH / 4 + 100;                                          // y0 = height / 4 + 100 (:141)
	const int32 Y1 = Y0 + 10;                                                 // y1 = y0 + 10 (:142)
	L.Centered(State.Status, GuiW / 2, Y0 - 9 - 2, -6250336);                 // centeredText(upgrader.getStatus(), width / 2, y0 - 9 - 2, -6250336) (:143)
	if (State.TotalChunks > 0)                                                // :144
	{
		L.Fill(X0 - 1, Y0 - 1, X1 + 1, Y1 + 1, -16777216);                    // graphics.fill(x0 - 1, y0 - 1, x1 + 1, y1 + 1, -16777216) (:145)
		L.String(MCPlainText(MCOW_LangArgs(TEXT("optimizeWorld.info.converted"), { LexToString(State.Converted) })), X0, 40, -6250336);                       // text(converted at (x0, 40), -6250336) (:146)
		L.String(MCPlainText(MCOW_LangArgs(TEXT("optimizeWorld.info.skipped"), { LexToString(State.Skipped) })), X0, 40 + 9 + 3, -6250336);                  // text(skipped at (x0, 40 + 9 + 3)) (:147)
		L.String(MCPlainText(MCOW_LangArgs(TEXT("optimizeWorld.info.total"), { LexToString(State.TotalChunks) })), X0, 40 + (9 + 3) * 2, -6250336);          // text(total at (x0, 40 + (9 + 3) * 2)) (:148)
		int32 Progress = 0;
		for (const FMCOptimizeDimension& D : State.Dimensions)                // for (ResourceKey<Level> :151
		{
			const int32 Length = FMath::FloorToInt(D.Progress * (double)(X1 - X0)); // :152
			L.Fill(X0 + Progress, Y0, X0 + Progress + Length, Y1, MCOwDimColor(D.Id)); // graphics.fill(x0 + progress, y0, x0 + progress + length, y1, colour) (:153)
			Progress += Length;                                               // progress += length (:154)
		}
		const int32 TotalProgress = State.Converted + State.Skipped;          // :157
		L.Centered(MCPlainText(MCOW_LangArgs(TEXT("optimizeWorld.progress.counter"), { LexToString(TotalProgress), LexToString(State.TotalChunks) })), GuiW / 2, Y0 + 2 * 9 + 2, -6250336);  // centeredText(counter at (width / 2, y0 + 2 * 9 + 2)) (:158,160)
		const int32 Percentage = FMath::FloorToInt(State.TotalProgress * 100.0f); // Mth.floor(getTotalProgress() * 100.0F) (:159)
		L.Centered(MCPlainText(MCOW_LangArgs(TEXT("optimizeWorld.progress.percentage"), { LexToString(Percentage) })), GuiW / 2, Y0 + (Y1 - Y0) / 2 - 9 / 2, -6250336); // centeredText(percentage at (width / 2, y0 + (y1 - y0) / 2 - 9 / 2)) (:159,161); int division
	}
	FMCButton BtnCancel = CancelButton; BtnCancel.X = GuiW / 2 - 100; BtnCancel.Y = GuiH / 4 + 150; BtnCancel.Draw(L, Mx, My, NowMs); // bounds(width / 2 - 100, height / 4 + 150, 200, 20) (:109)
}

bool FMCOptimizeWorldScreen::Click(int32 Mx, int32 My)
{
	FMCButton BtnCancel = CancelButton; BtnCancel.X = GuiW / 2 - 100; BtnCancel.Y = GuiH / 4 + 150; // bounds (OptimizeWorldScreen.java:109)
	if (BtnCancel.Hit(Mx, My))                                                // mouseClicked: isActive && areCoordinatesInRectangle (AbstractWidget.java:122-125)
	{
		if (OnCancel) OnCancel(false);                                        // :107-108
		return true;
	}
	return false;
}