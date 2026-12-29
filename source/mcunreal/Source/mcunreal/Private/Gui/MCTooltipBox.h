// Where the box beside the mouse finds room, and the pictures in it for bundles and maps.
#pragma once

#include "CoreMinimal.h"
#include "Gui/MCGuiOps.h"

struct FMCBundleView { TArray<TPair<int32,int32>> Items; int32 WeightNum = 0, WeightDen = 1, Selected = -1; };

struct FMCWidgetRect { int32 X = 0, Y = 0, W = 0, H = 0; };

void MCTooltip_PositionDefault(int32 ScreenW, int32 ScreenH, int32 X, int32 Y, int32 TooltipW, int32 TooltipH, int32& OutX, int32& OutY);
void MCTooltip_PositionMenu(const FMCWidgetRect& Rect, int32 ScreenW, int32 ScreenH, int32 X, int32 Y, int32 TooltipW, int32 TooltipH, int32& OutX, int32& OutY);
void MCTooltip_PositionBelowOrAbove(const FMCWidgetRect& Rect, int32 ScreenW, int32 ScreenH, int32 TooltipW, int32 TooltipH, int32& OutX, int32& OutY);

void MCTooltip_Draw(FMCGuiList& L, int32 GuiW, int32 GuiH, int32 MouseX, int32 MouseY, const TArray<FMCRichText>& Lines, const FString& Style = FString(), int32 LinesBeforeExtraSpace = 0);
void MCTooltip_DrawBundle(FMCGuiList& L, int32 GuiW, int32 GuiH, int32 MouseX, int32 MouseY, const TArray<FMCRichText>& Lines, const FMCBundleView& View, const FString& Style = FString(), int32 LinesBeforeExtraSpace = 0);
void MCTooltip_For(FMCGuiList& L, int32 GuiW, int32 GuiH, const FMCWidgetRect& R, const FIntPoint* Mouse, const TArray<FMCRichText>& Lines); // for a button: at the mouse, or below or above it when a key chose it
