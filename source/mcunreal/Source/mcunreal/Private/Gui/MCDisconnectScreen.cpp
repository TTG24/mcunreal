#include "Gui/MCDisconnectScreen.h"
#include "Gui/MCGuiDraw.h"
#include "Gui/MCNarrator.h"

int32 FMCDisconnectScreen::ClickId(double Mx, double My) const { for (const FMCButton& B : Buttons) if (B.Hit(Mx, My)) return B.Id; return -1; }
void FMCDisconnectScreen::Draw(FMCGuiList& L, int32 GuiW, int32 GuiH, int32 Mx, int32 My, double NowMs) const
{
	constexpr double LeaveAfterMs = 30000; Buttons.Reset(); auto Add = [this](int32 Id, const TCHAR* Key, int32 W = 200) -> FMCButton& { FMCButton& B = Buttons.AddDefaulted_GetRef(); B.Id = Id; B.W = W; B.Text = MCPlainText(MCLang(Key)); return B; }; TArray<FMCRichText> Lines; if (ReconfigSince >= 0) Add(Back, TEXT("menu.disconnect"), 150).bActive = NowMs - ReconfigSince >= LeaveAfterMs; else { MCGui_Split(Reason, GuiW - 50, Lines); if (BugReportLink.Len()) Add(Report, TEXT("gui.report_to_server")); if (ReportDir.Len()) Add(Folder, TEXT("gui.open_report_dir")); Add(Back, *BackKey); }
	const int32 TextH = ReconfigSince >= 0 ? 0 : Lines.Num() * 9 + 20, High = 29 + TextH + Buttons.Num() * 24; int32 Y = (GuiH - High) / 2 + 10; L.Centered(Title, GuiW / 2, Y, -1); Y += 29; for (const FMCRichText& T : Lines) { L.Centered(T, GuiW / 2, Y, -1); Y += 9; } if (TextH) Y += 12; for (FMCButton& B : Buttons) { B.X = (GuiW - B.W) / 2; B.Y = Y; B.Draw(L, Mx, My, NowMs); Y += 24; }
}
void MCConnect_Draw(FMCGuiList& L, int32 GuiW, int32 GuiH, const FString& StatusKey, double NowMs) { static double Said = -1e9; if (NowMs - Said > 2000) { Said = NowMs; GMCNarrator.SaySystemNow(MCLang(TEXT("narrator.joining"))); } L.Centered(MCPlainText(MCLang(*StatusKey)), GuiW / 2, GuiH / 2 - 50, -1); MCConnect_CancelButton(GuiW, GuiH).Draw(L, 0, 0, NowMs); }
