// MCGuiTest.cpp: mc.test.ui writes what the GUI draws in one frame to the log, for tests that look for buttons and texts (dev/tests/uikit.py). In drawing order, GUI pixels:
//   MCUI BEGIN W H   |   MCUI S <sprite> X Y W H <0|1 inside its clip>   |   MCUI T X Y W <0|1> <text>   |   MCUI I <item id> X Y   |   MCUI B (a blur: what came before lies under the open screen)   |   MCUI END
// MCGui_Paint calls MCGui_TestDump; nothing happens there until the command was given.
#include "Gui/MCGuiDraw.h"
#include "MCUnreal.h"
#include "Containers/Ticker.h"
#include "HAL/IConsoleManager.h"

static uint64 GMCGtFrame = 0; static int32 GMCGtLeft = 0; static TArray<FString> GMCGtLines; // the frame being collected (0 = the next one that paints), paints still wanted

void MCGui_TestDump(const FMCGuiList& L, int32 GuiW, int32 GuiH)
{
	if (!GMCGtLeft || (GMCGtFrame && GMCGtFrame != GFrameCounter)) return;
	if (!GMCGtFrame) { GMCGtFrame = GFrameCounter; GMCGtLines.Reset(); GMCGtLines.Add(FString::Printf(TEXT("BEGIN %d %d"), GuiW, GuiH)); }
	for (const FMCGuiOp& O : L.Ops)
	{
		const double SX = O.Scale, SY = O.ScaleY != 0 ? O.ScaleY : O.Scale, X = O.OX + SX * O.X, Y = O.OY + SY * O.Y;
		const auto Seen = [&O](double CX, double CY) { return !O.bClip || (CX >= O.CX0 && CX < O.CX1 && CY >= O.CY0 && CY < O.CY1) ? 1 : 0; };
		if (O.Kind == FMCGuiOp::EKind::Blur) GMCGtLines.Add(TEXT("B"));
		else if (O.Kind == FMCGuiOp::EKind::Sprite) GMCGtLines.Add(FString::Printf(TEXT("S %s %d %d %d %d %d"), *O.Id, FMath::RoundToInt32(X), FMath::RoundToInt32(Y), FMath::RoundToInt32(SX * O.W), FMath::RoundToInt32(SY * O.H), Seen(X + SX * O.W / 2, Y + SY * O.H / 2)));
		else if (O.Kind == FMCGuiOp::EKind::Item) GMCGtLines.Add(FString::Printf(TEXT("I %d %d %d"), O.ItemId, FMath::RoundToInt32(X), FMath::RoundToInt32(Y)));
		else if (O.Kind == FMCGuiOp::EKind::Text)
		{
			const FString T = MCTextString(O.Text).Replace(TEXT("\n"), TEXT(" ")).Replace(TEXT("\r"), TEXT(" ")); if (T.TrimStartAndEnd().IsEmpty()) continue; const double W = SX * MCGui_Width(O.Text);
			GMCGtLines.Add(FString::Printf(TEXT("T %d %d %d %d %s"), FMath::RoundToInt32(X), FMath::RoundToInt32(Y), FMath::RoundToInt32(W), Seen(X + W / 2, Y + SY * 4), *T));
		}
	}
}

static FAutoConsoleCommand GMCGtCommand(TEXT("mc.test.ui"), TEXT("mc.test.ui - logs every sprite and text of the next drawn frame."), FConsoleCommandDelegate::CreateLambda([]
{
	if (GMCGtLeft) return; GMCGtLeft = 1; GMCGtFrame = 0;
	FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([](float)
	{
		if (!GMCGtFrame || GMCGtFrame == GFrameCounter) return true; // several widgets paint one frame: wait until it is over
		for (const FString& S : GMCGtLines) UE_LOG(LogMCUnreal, Log, TEXT("MCUI %s"), *S);
		UE_LOG(LogMCUnreal, Log, TEXT("MCUI END")); GMCGtLines.Reset(); GMCGtLeft = 0; return false;
	}));
}));
