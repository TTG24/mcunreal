// MCTooltipBox.h — Q31: the item tooltip box. Port of c264/net/minecraft/client/gui/screens/inventory/tooltip/*.java
// (TooltipRenderUtil, DefaultTooltipPositioner, MenuTooltipPositioner, BelowOrAboveWidgetTooltipPositioner,
// ClientTextTooltip, ClientBundleTooltip) and GuiGraphicsExtractor.java tooltip extraction (:1234-1279 tooltip(), :916-927 itemDecorations).
#pragma once

#include "CoreMinimal.h"
#include "Gui/MCGuiOps.h"

// Bundle tooltip contents (m264 BundleContents.java): Items = items() stack pairs (itemId, count) (:100-102);
// WeightNum/WeightDen = weight() Fraction (:109-111, normalised with Den > 0; Den <= 0 plays the DataResult error role, :89-90);
// Selected = getSelectedItemIndex (:117-119, NO_SELECTED_ITEM_INDEX = -1, :38).
struct FMCBundleView { TArray<TPair<int32,int32>> Items; int32 WeightNum = 0, WeightDen = 1, Selected = -1; };

// Widget rectangle for the menu positioners: c264 ScreenRectangle.java:8-11 record(position, width, height),
// top()/left() = position (:84-93), bottom()/right() = position + height/width (:88-97).
struct FMCWidgetRect { int32 X = 0, Y = 0, W = 0, H = 0; };

// DefaultTooltipPositioner.java:16-27 positionTooltip. MouseX/MouseY are the xo/yo handed to the positioner by tooltip().
void MCTooltip_PositionDefault(int32 ScreenW, int32 ScreenH, int32 X, int32 Y, int32 TooltipW, int32 TooltipH, int32& OutX, int32& OutY);
// MenuTooltipPositioner.java:21-41 positionTooltip against the hovered widget rectangle.
void MCTooltip_PositionMenu(const FMCWidgetRect& Rect, int32 ScreenW, int32 ScreenH, int32 X, int32 Y, int32 TooltipW, int32 TooltipH, int32& OutX, int32& OutY);
// BelowOrAboveWidgetTooltipPositioner.java:17-30 positionTooltip against the widget rectangle.
void MCTooltip_PositionBelowOrAbove(const FMCWidgetRect& Rect, int32 ScreenW, int32 ScreenH, int32 TooltipW, int32 TooltipH, int32& OutX, int32& OutY);

// ClientBundleTooltip.getWidth (:56-58) is always 96; getHeight (:50-53): empty -> empty-description height + 13 + 8 (:66-68),
// else item grid height + 13 + 8 (:70-76). The description height needs the font (split lines * 9, :189-191), hence L.
int32 MCTooltip_BundleHeight(const FMCBundleView& View, const FMCGuiList& L);
// ClientBundleTooltip.extractImage (:87-94) body drawn at (X, Y) inside a tooltip of width W; GuiW/GuiH feed the
// nested selected-item tooltip (:196-210). Compose after the text lines when mixing text + bundle in one tooltip.
void MCTooltip_Bundle_DrawImage(FMCGuiList& L, int32 GuiW, int32 GuiH, int32 X, int32 Y, int32 W, const FMCBundleView& View);

// GuiGraphicsExtractor.tooltip (:1234-1279): size from the lines (ClientTextTooltip height 10 each, :1246-1255),
// DefaultTooltipPositioner, background + frame (TooltipRenderUtil.java:20-28), then each line's text at x, localY.
// LinesBeforeExtraSpace (:1241-1244, 0 from the plain setters, e.g. :1075): a 2 px gap is inserted after that line index.
void MCTooltip_Draw(FMCGuiList& L, int32 GuiW, int32 GuiH, int32 MouseX, int32 MouseY, const TArray<FMCRichText>& Lines, const FString& Style = FString(), int32 LinesBeforeExtraSpace = 0);
// The text lines with the bundle component between title and the rest: width at least 96, height MCTooltip_BundleHeight, DefaultTooltipPositioner,
// background, then extractImage at (x, y) — the sole component, so localY = y (:1264, :1269-1271).
void MCTooltip_DrawBundle(FMCGuiList& L, int32 GuiW, int32 GuiH, int32 MouseX, int32 MouseY, const TArray<FMCRichText>& Lines, const FMCBundleView& View, const FString& Style = FString(), int32 LinesBeforeExtraSpace = 0);