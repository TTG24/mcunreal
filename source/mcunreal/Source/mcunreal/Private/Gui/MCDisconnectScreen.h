// Why the connection ended, and the page while it is made.
#pragma once
#include "CoreMinimal.h"
#include "Gui/MCGuiOps.h"
#include "Gui/MCTooltip.h"
#include "Gui/MCWidgets.h"

struct FMCDisconnectScreen
{
	FMCRichText Title, Reason; FString BackKey = TEXT("gui.toMenu"), BugReportLink, ReportDir; bool bBackToServerList = false, bLeaving = false, bLeavingLocal = false; int32 LeaveFrames = 0; double ReconfigSince = -1; // ReconfigSince: the server only sets things up anew since then, and one can leave after a while
	enum { Back = 0, Report = 1, Folder = 2 }; void Draw(FMCGuiList& L, int32 GuiW, int32 GuiH, int32 Mx, int32 My, double NowMs) const; bool Click(double Mx, double My) const { return ClickId(Mx, My) == Back; } int32 ClickId(double Mx, double My) const; // which button, -1 none
private:
	mutable TArray<FMCButton> Buttons;
};
inline FMCButton MCConnect_CancelButton(int32 GuiW, int32 GuiH) { FMCButton B; B.X = GuiW / 2 - 100; B.Y = GuiH / 4 + 132; B.Text = MCPlainText(MCLang(TEXT("gui.cancel"))); return B; }
void MCConnect_Draw(FMCGuiList& L, int32 GuiW, int32 GuiH, const FString& StatusKey, double NowMs);
