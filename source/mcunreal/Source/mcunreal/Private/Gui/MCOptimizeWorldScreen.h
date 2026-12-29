// How far the upgrade of an own world is.
#pragma once
#include "CoreMinimal.h"
#include "Gui/MCGuiOps.h"
#include "Gui/MCWidgets.h"

struct FMCOptimizeDimension { FString Id; float Progress = 0; };
struct FMCOptimizeWorldState { FMCRichText Title, Status; int32 TotalChunks = 0, Converted = 0, Skipped = 0; float TotalProgress = 0; TArray<FMCOptimizeDimension> Dimensions; };
struct FMCOptimizeWorldScreen
{
	int32 GuiW = 0, GuiH = 0; bool bOnCancel = false; FMCOptimizeWorldState State; TFunction<void(bool)> OnCancel; void Open(int32 W, int32 H) { GuiW = W; GuiH = H; } void Draw(FMCGuiList& L, int32 Mx, int32 My, double NowMs) const; bool Click(int32 Mx, int32 My);
private:
	FMCButton Cancel() const;
};
