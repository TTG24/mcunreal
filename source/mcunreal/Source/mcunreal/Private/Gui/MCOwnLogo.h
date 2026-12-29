// MCOwnLogo.h: our own name where Java shows its logos. MCUnreal is not an official product and must not look like one: no Minecraft logo on the title and end screens, no Mojang Studios picture while loading
// (Minecraft usage guidelines; e-mail of Mojang Enforcement, 2026-12-28). Letters of the game's font, no picture.
#pragma once
#include "CoreMinimal.h"
#include "Gui/MCGuiOps.h"
#define MCUNREAL_WINDOW_TITLE TEXT("MCUnreal, unofficial client for Minecraft ")
inline void MCOwnLogo_Draw(FMCGuiList& L, int32 MidX, double Top, double Scale, int32 Color, bool bUnder = true) // the name is 8 x Scale high
{
	FMCTextRun A, B; A.Text = TEXT("MC"); A.bBold = true; B.Text = TEXT("Unreal"); B.bHasColor = true; B.Color = 0x9FD8FF; FMCRichText R; R.Add(A); R.Add(B);
	L.Pivot(MidX, Top, Scale, Scale); L.String(R, MidX - L.WidthOf(R) / 2, (int32)Top, Color); L.Restore();
	if (bUnder) L.Centered(MCPlainText(TEXT("Unofficial client for Minecraft: Java Edition")), MidX, (int32)(Top + 8 * Scale + 5), Color);
}
