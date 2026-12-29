// What is heard, in words, with arrows to where it comes from.
#pragma once
#include "CoreMinimal.h"
#include "Gui/MCGuiOps.h"

struct FMCSubtitles
{
	void Play(const FMCRichText& Text, const FVector& Pos, float Range, double NowMs, bool bLooping = false); // Range: how far it can be heard
	void Draw(FMCGuiList& L, int32 GuiW, int32 GuiH, double NowMs, const FVector& Listener, const FVector& Forward, const FVector& Up); void Reset() { Lines.Empty(); }
private:
	struct FHeard { FVector At; double Ms; }; struct FLine { FMCRichText Text; FString Key; float Range = 0; bool bLoops = false; TArray<FHeard> From; }; TArray<FLine> Lines; // one line for all places it came from
};
