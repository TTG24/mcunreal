#include "Gui/MCOptimizeWorldScreen.h"
#include "Gui/MCTooltip.h"

FMCButton FMCOptimizeWorldScreen::Cancel() const { FMCButton B; B.X = GuiW / 2 - 100; B.Y = GuiH / 4 + 150; B.Text = MCPlainText(MCLang(TEXT("gui.cancel"))); B.bFocused = B.bKeyboard = bOnCancel; return B; }
bool FMCOptimizeWorldScreen::Click(int32 Mx, int32 My) { if (!Cancel().Hit(Mx, My)) return false; if (OnCancel) OnCancel(false); return true; }
void FMCOptimizeWorldScreen::Draw(FMCGuiList& L, int32 Mx, int32 My, double NowMs) const
{
	constexpr int32 Wide = 300, High = 10, Grey = 0xFFA0A0A0; const int32 Mid = GuiW / 2, X = Mid - Wide / 2, Y = GuiH / 4 + 100; L.MenuBackground(GuiW, GuiH, false); L.Centered(State.Title, Mid, 20, -1); L.Centered(State.Status, Mid, Y - 11, Grey); if (State.TotalChunks > 0)
	{
		static const TPair<const TCHAR*, uint32> Inks[] = { { TEXT("minecraft:overworld"), 0xFF336622 }, { TEXT("minecraft:the_nether"), 0xFF664433 }, { TEXT("minecraft:the_end"), 0xFF778855 } }; const TTuple<const TCHAR*, int32> Counts[] = { { TEXT("optimizeWorld.info.converted"), State.Converted }, { TEXT("optimizeWorld.info.skipped"), State.Skipped }, { TEXT("optimizeWorld.info.total"), State.TotalChunks } }; int32 Row = 40; for (const auto& C : Counts) { L.String(MCPlainText(MCLang(C.Get<0>(), { LexToString(C.Get<1>()) })), X, Row, Grey); Row += 12; }
		L.Fill(X - 1, Y - 1, X + Wide + 1, Y + High + 1, 0xFF000000); int32 At = X; for (const FMCOptimizeDimension& D : State.Dimensions) { uint32 Ink = 0xFFDDDDDD; for (const auto& I : Inks) if (D.Id == I.Key) Ink = I.Value; const int32 Part = FMath::FloorToInt32(D.Progress * Wide); L.Fill(At, Y, At + Part, Y + High, (int32)Ink); At += Part; }
		L.Centered(MCPlainText(MCLang(TEXT("optimizeWorld.progress.percentage"), { LexToString(FMath::FloorToInt32(State.TotalProgress * 100)) })), Mid, Y + 1, Grey); L.Centered(MCPlainText(MCLang(TEXT("optimizeWorld.progress.counter"), { LexToString(State.Converted + State.Skipped), LexToString(State.TotalChunks) })), Mid, Y + 20, Grey);
	} Cancel().Draw(L, Mx, My, NowMs);
}
