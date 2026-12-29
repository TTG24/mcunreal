// The credits, and the poem before them when the dragon is beaten.
#pragma once
#include "CoreMinimal.h"
#include "Gui/MCGuiOps.h"

struct FMCWinScreen
{
	bool bFinished = false; bool Open(bool bInPoem, const FString& EndPoemPath, const FString& CreditsPath, const FString& PostCreditsPath, const FString& PlayerName); void Tick(double Ticks, double Height); void Draw(double Width, double Height, FMCGuiList& L); void Key(int32 Code, bool bPressed); bool IsPauseScreen() const { return !bPoem; }
private:
	struct FLine { FMCRichText Text; bool bMiddle = false; }; TArray<FLine> Lines; bool bPoem = false, bBack = false, bFast = false; TSet<int32> Boosts; double Scroll = 0; // bBack: upwards; Boosts: keys that make fast faster
	void Poem(const FString& Path, const FString& Player); void Credits(const FString& Path); void Gap(int32 N) { Lines.AddDefaulted(N); }
};
