// MCTooltipBox.cpp — Q31: tooltip box. Sources cited per line; layout summary in MCTooltipBox.h.
#include "Gui/MCTooltipBox.h"
#include "Gui/MCGuiDraw.h"    // MCGui_Split: Font.split
#include "Gui/MCTooltip.h"     // MCLang (en_us table), MCLang_ItemName (descriptionId name)
#include "Gui/MCItemDecor.h"   // MCItemDecor_Draw (itemDecorations port)

namespace {

// TooltipRenderUtil.java:8-9 BACKGROUND_SPRITE/FRAME_SPRITE; :31-38 getBackgroundSprite/getFrameSprite:
// style == null -> tooltip/background / tooltip/frame, else style.withPath("tooltip/" + path + "_background"/"_frame").
FString MCTooltip_BackgroundSprite(const FString& Style) { return Style.IsEmpty() ? TEXT("tooltip/background") : FString::Printf(TEXT("tooltip/%s_background"), *Style); }
FString MCTooltip_FrameSprite(const FString& Style) { return Style.IsEmpty() ? TEXT("tooltip/frame") : FString::Printf(TEXT("tooltip/%s_frame"), *Style); }

// TooltipRenderUtil.extractTooltipBackground (:20-28): x0 = x - 3 - 9, y0 = y - 3 - 9 (PADDING = 3 :14, MARGIN = 9 :18),
// paddedWidth/Height = w/h + 3 + 3 + 18; background blitted first, frame second, both stretched to the padded size.
void MCTooltip_DrawBackground(FMCGuiList& L, int32 X, int32 Y, int32 W, int32 H, const FString& Style)
{
	const int32 X0 = X - 3 - 9;                  // :22
	const int32 Y0 = Y - 3 - 9;                  // :23
	const int32 PaddedWidth = W + 3 + 3 + 18;    // :24
	const int32 PaddedHeight = H + 3 + 3 + 18;   // :25
	L.Sprite(MCTooltip_BackgroundSprite(Style), X0, Y0, PaddedWidth, PaddedHeight); // :26 blitSprite(TEXTURED, background sprite, x0, y0, paddedWidth, paddedHeight)
	L.Sprite(MCTooltip_FrameSprite(Style), X0, Y0, PaddedWidth, PaddedHeight);      // :27 blitSprite(TEXTURED, frame sprite, x0, y0, paddedWidth, paddedHeight)
}

// StringSplitter.splitLines(String) (StringSplitter.java:161-182) with LineBreakFinder (:358-401) over plain text:
// accumulate glyph advances from the line start; on overflow break at the last space (codepoint 32), else hard-break
// at the current codepoint; '\n' (10) always breaks. Per-codepoint advance (:40 widthProvider) is approximated by
// Font.width over the single char through the list's Width callback (WidthOf). Only used for the bundle's plain
// translatable description, so no formatting styles are tracked.
TArray<FString> MCTooltip_SplitPlain(const FString& S, int32 MaxWidth, const FMCGuiList&)
{
	TArray<FString> Lines; TArray<FMCRichText> R; if (S.Len()) MCGui_Split(MCPlainText(S), MaxWidth, R); for (const FMCRichText& T : R) Lines.Add(MCTextString(T)); return Lines;
}

// ClientBundleTooltip.java constants: slot sprites (:24-26), progressbar sprites (:21-23), SLOT_SIZE = 24 (:29),
// SLOT_MARGIN = 4 (:28, used as the item offset in extractSlot :160-161), PROGRESSBAR_HEIGHT = 13 (:31).
// Mth.positiveCeilDiv (Mth.java:687-689) = -Math.floorDiv(-input, divisor); slotCount >= 0 here, so (input + 3) / 4.
int32 MCTooltip_BundleSlotCount(const FMCBundleView& View) { return FMath::Min(12, View.Items.Num()); } // :88-90 slotCount = Math.min(12, contents.size())
int32 MCTooltip_BundleGridSizeY(const FMCBundleView& View) { return (MCTooltip_BundleSlotCount(View) + 3) / 4; } // :84-86 gridSizeY = Mth.positiveCeilDiv(slotCount, 4)
int32 MCTooltip_BundleGridHeight(const FMCBundleView& View) { return MCTooltip_BundleGridSizeY(View) * 24; } // :74-76 itemGridHeight = gridSizeY * 24
int32 MCTooltip_BundleContentXOffset(int32 TooltipWidth) { return (TooltipWidth - 96) / 2; } // :78-80 getContentXOffset = (tooltipWidth - 96) / 2, Java int division truncates toward zero

// ClientBundleTooltip.getEmptyBundleDescriptionTextHeight (:189-191): font.split(BUNDLE_EMPTY_DESCRIPTION, 96).size() * 9;
// BUNDLE_EMPTY_DESCRIPTION = translatable("item.minecraft.bundle.empty.description") (:34).
int32 MCTooltip_EmptyDescriptionHeight(const FMCGuiList& L) { return MCTooltip_SplitPlain(MCLang(TEXT("item.minecraft.bundle.empty.description")), 96, L).Num() * 9; }

// ClientBundleTooltip.extractProgressbar (:178-186). Weight is the contents.weight() Fraction as (Num, Den), Den > 0.
void MCTooltip_Bundle_Progressbar(FMCGuiList& L, int32 X, int32 Y, int32 Num, int32 Den)
{
	// :180 blitSprite(TEXTURED, getProgressBarTexture(weight), x + 1, y, getProgressBarFill(weight), 13);
	// getProgressBarTexture (:198-200): weight >= ONE -> full sprite, else fill sprite; weight >= 1 <=> Num >= Den (Den > 0).
	const FString FillSprite = Num >= Den ? TEXT("container/bundle/bundle_progressbar_full") : TEXT("container/bundle/bundle_progressbar_fill"); // :23-24
	const int32 Fill = FMath::Clamp(Num * 94 / Den, 0, 94); // :193-195 getProgressBarFill = Math.clamp(Mth.mulAndTruncate(weight, 94), 0, 94); Mth.java:780-782 Num * 94 / Den, int division truncates
	L.Sprite(FillSprite, X + 1, Y, Fill, 13);               // :180 fill width at x + 1, height 13 (PROGRESSBAR_HEIGHT :31)
	L.Sprite(TEXT("container/bundle/bundle_progressbar_border"), X, Y, 96, 13); // :181 PROGRESSBAR_BORDER (:21) at x, y, 96 x 13 (PROGRESSBAR_WIDTH :32)
	// :182-185 getProgressBarFillText (:206-211): weight == 0 -> BUNDLE_EMPTY_TEXT; weight >= 1 -> BUNDLE_FULL_TEXT; else null.
	FString FillText;
	bool bHasFillText = false;
	if (Num == 0) { FillText = MCLang(TEXT("item.minecraft.bundle.empty")); bHasFillText = true; }        // :32, :207-208
	else if (Num >= Den) { FillText = MCLang(TEXT("item.minecraft.bundle.full")); bHasFillText = true; }  // :31, :209
	if (bHasFillText) L.Centered(MCPlainText(FillText), X + 48, Y + 3, -1); // :183-184 centeredText(font, text, x + 48, y + 3, -1)
}

// ClientBundleTooltip.extractSlot (:150-171). ShownCount = shownItems.size() (the sublist length, :131-134).
void MCTooltip_Bundle_Slot(FMCGuiList& L, int32 DrawX, int32 DrawY, const FMCBundleView& View, int32 SlotNumber, int32 ShownCount)
{
	const int32 VisualOrderIndex = ShownCount - SlotNumber;    // :152 itemVisualOrderIndex = shownItems.size() - slotNumber
	const bool bHasHighlight = VisualOrderIndex == View.Selected; // :153 hasHighlight = itemVisualOrderIndex == contents.getSelectedItemIndex()
	const TPair<int32,int32>& Stack = View.Items[VisualOrderIndex]; // :154 ItemStack item = shownItems.get(itemVisualOrderIndex).create()
	// :155-159: hasHighlight ? SLOT_HIGHLIGHT_BACK : SLOT_BACKGROUND sprite at drawX, drawY, 24 x 24 (:25-26, SLOT_SIZE :29)
	L.Sprite(bHasHighlight ? TEXT("container/bundle/slot_highlight_back") : TEXT("container/bundle/slot_background"), DrawX, DrawY, 24, 24);
	L.Item(Stack.Key, DrawX + 4, DrawY + 4, FMCItemTints(), SlotNumber); // :160-161, :107,:116-117
	// :161 graphics.itemDecorations(font, item, drawX + 4, drawY + 4) (GuiGraphicsExtractor.java:916-927). The view carries only
	// (itemId, count), so Damage/MaxDamage/CooldownPercent stay 0: the durability bar (:930-937) and cooldown overlay (:946-956)
	// never draw, and the count text (:939-944) draws when count != 1.
	MCItemDecor_Draw(L, DrawX + 4, DrawY + 4, Stack.Value, 0, 0, 0.0f);
	if (bHasHighlight) L.Sprite(TEXT("container/bundle/slot_highlight_front"), DrawX, DrawY, 24, 24); // :162-164 front sprite over the item
}

// ClientBundleTooltip.extractSelectedItemTooltip (:196-210): a nested default-positioner tooltip for the selected stack's name.
void MCTooltip_Bundle_SelectedItem(FMCGuiList& L, int32 GuiW, int32 GuiH, int32 X, int32 Y, int32 W, const FMCBundleView& View)
{
	if (View.Selected < 0 || View.Selected >= View.Items.Num()) return; // :197 getSelectedItem (BundleContents.java:121-123): selectedItem == -1 -> null
	//
	// descriptionId lang name (Item.java:391-397) as MCLang_ItemName resolves it.
	const FMCRichText Name = MCPlainText(MCLang_ItemName(View.Items[View.Selected].Key));
	const int32 TextWidth = L.WidthOf(Name);                       // :202 textWidth = font.width(selectedItemName.getVisualOrderText())
	const int32 CenterTooltip = X + W / 2 - 12;                    // :203 centerTooltip = x + w / 2 - 12
	// :204-209 graphics.tooltip(font, List.of(selectedItemNameTooltip), centerTooltip - textWidth / 2, y - 15,
	// DefaultTooltipPositioner.INSTANCE, stack TOOLTIP_STYLE, 0). The stack's tooltip style is not carried in the view: default sprites.
	MCTooltip_Draw(L, GuiW, GuiH, CenterTooltip - TextWidth / 2, Y - 15, TArray<FMCRichText>{ Name });
}

} // namespace

void MCTooltip_PositionDefault(int32 ScreenW, int32 ScreenH, int32 X, int32 Y, int32 TooltipW, int32 TooltipH, int32& OutX, int32& OutY)
{
	int32 RX = X + 12, RY = Y - 12; // DefaultTooltipPositioner.java:17 TooltipRenderUtil.java:11
	if (RX + TooltipW > ScreenW) RX = FMath::Max(RX - 24 - TooltipW, 4); // :20-22 right overflow -> max(result.x - 24 - tooltipWidth, 4)
	const int32 PaddedHeight = TooltipH + 3;                             // :24 paddedHeight = tooltipHeight + 3 (PADDING_BOTTOM = 3, TooltipRenderUtil.java:17)
	if (RY + PaddedHeight > ScreenH) RY = ScreenH - PaddedHeight;        // :25-27 bottom clamp
	OutX = RX; OutY = RY;
}

// MenuTooltipPositioner.getOffset (:39-42): distance = min(abs(mouseY - widgetY), widgetHeight);
// Math.round(Mth.lerp(distance / widgetHeight, widgetHeight - 3, 5.0F)); Mth.lerp(alpha, p0, p1) = p0 + alpha * (p1 - p0)
// (Mth.java:540-542); (float)distance / widgetHeight is float division (:41); Math.round(float) = (int)Math.floor(a + 0.5F).
static int32 MCTooltip_MenuGetOffset(int32 MouseY, int32 WidgetY, int32 WidgetHeight)
{
	const int32 Distance = FMath::Min(FMath::Abs(MouseY - WidgetY), WidgetHeight); // :40
	const float Alpha = (float)Distance / (float)WidgetHeight;                     // :41
	const float End = (float)(WidgetHeight - 3);                                    // :41 lerp p0 = widgetHeight - 3
	return FMath::FloorToInt(End + Alpha * (5.0f - End) + 0.5f);                    // :41 lerp p1 = 5.0F, then Math.round
}

void MCTooltip_PositionMenu(const FMCWidgetRect& Rect, int32 ScreenW, int32 ScreenH, int32 X, int32 Y, int32 TooltipW, int32 TooltipH, int32& OutX, int32& OutY)
{
	int32 RX = X + 12, RY = Y; // MenuTooltipPositioner.java:23 :12
	if (RX + TooltipW > ScreenW - 5) RX = FMath::Max(X - 12 - TooltipW, 9); // :24-26 right overflow vs screenWidth - 5 (MARGIN = 5, :11); clamp 9 is the literal at :26
	RY += 3;                                                                // :28 result.y += 3
	const int32 PaddedHeight = TooltipH + 3 + 3;                            // :29 paddedHeight = tooltipHeight + 3 + 3
	const int32 LowestPossibleY = (Rect.Y + Rect.H) + 3 + MCTooltip_MenuGetOffset(0, 0, Rect.H); // :30-31 screenRectangle.bottom() + 3 + getOffset(0, 0, height); bottom = y + height (ScreenRectangle.java:88-90)
	const int32 MaxY = ScreenH - 5;                                         // :32 maxY = screenHeight - 5
	if (LowestPossibleY + PaddedHeight <= MaxY) RY += MCTooltip_MenuGetOffset(RY, Rect.Y, Rect.H);            // :33-34 getOffset(result.y, screenRectangle.top(), height)
	else RY -= PaddedHeight + MCTooltip_MenuGetOffset(RY, Rect.Y + Rect.H, Rect.H); // :35-36 above the widget instead
	OutX = RX; OutY = RY;
}

void MCTooltip_PositionBelowOrAbove(const FMCWidgetRect& Rect, int32 ScreenW, int32 ScreenH, int32 TooltipW, int32 TooltipH, int32& OutX, int32& OutY)
{
	int32 RX = Rect.X + 3;                       // BelowOrAboveWidgetTooltipPositioner.java:19 result.x = screenRectangle.left() + 3
	int32 RY = (Rect.Y + Rect.H) + 3 + 1;        // :20 result.y = screenRectangle.bottom() + 3 + 1
	if (RY + TooltipH + 3 > ScreenH) RY = Rect.Y - TooltipH - 3 - 1; // :21-23 no room below -> above the widget
	if (RX + TooltipW > ScreenW) RX = FMath::Max((Rect.X + Rect.W) - TooltipW - 3, 4); // :25-27 right overflow -> max(screenRectangle.right() - tooltipWidth - 3, 4)
	OutX = RX; OutY = RY;
}

int32 MCTooltip_BundleHeight(const FMCBundleView& View, const FMCGuiList& L)
{
	// ClientBundleTooltip.java:50-53 getHeight: contents.isEmpty() ? getEmptyBundleBackgroundHeight(font) : backgroundHeight()
	if (View.Items.Num() == 0) return MCTooltip_EmptyDescriptionHeight(L) + 13 + 8; // :66-68 descHeight + 13 + 8
	return MCTooltip_BundleGridHeight(View) + 13 + 8;                                // :70-72 backgroundHeight = itemGridHeight + 13 + 8
}

void MCTooltip_Bundle_DrawImage(FMCGuiList& L, int32 GuiW, int32 GuiH, int32 X, int32 Y, int32 W, const FMCBundleView& View)
{
	// ClientBundleTooltip.extractImage (:87-94): DataResult weight; on error nothing draws (Den <= 0 plays the error role here),
	// empty contents -> extractEmptyBundleTooltip, else extractBundleWithItemsTooltip.
	if (View.WeightDen <= 0) return; // :89-93 if (!weight.isError())
	const int32 ContentXOffset = MCTooltip_BundleContentXOffset(W); // :78-80 getContentXOffset(tooltipWidth) = (tooltipWidth - 96) / 2
	if (View.Items.Num() == 0) // :91 contents.isEmpty()
	{
		const int32 Left = X + ContentXOffset; // :97
		// :98 extractEmptyBundleDescriptionText (:212-215)
		// GuiGraphicsExtractor.java:316-322: one text per font.split line at (x, y), y += 9 per line, dropShadow = true (:317 -> :321).
		const TArray<FString> DescLines = MCTooltip_SplitPlain(MCLang(TEXT("item.minecraft.bundle.empty.description")), 96, L); // :34, Font.java:149-151 split(input, maxWidth)
		int32 TextY = Y;
		for (const FString& Line : DescLines) { L.String(MCPlainText(Line), Left, TextY, -5592406, true); TextY += 9; } // :318-319 text(font, line, x, y, col, dropShadow); y += 9
		// :99 extractProgressbar(left, y + getEmptyBundleDescriptionTextHeight(font) + 4, font, graphics, Fraction.ZERO)
		MCTooltip_Bundle_Progressbar(L, Left, Y + DescLines.Num() * 9 + 4, 0, 1); // descHeight = split size * 9 (:189-191); Fraction.ZERO = (0, 1)
		return;
	}
	// extractBundleWithItemsTooltip (:101-127)
	const int32 Size = View.Items.Num();
	const bool bIsOverflowing = Size > 12; // :103
	// :104 shownItems = getShownItems(getNumberOfItemsToShow()) (:131-134): lastToDisplay = Math.min(size, amountOfItemsToShow), sublist(0, lastToDisplay).
	// BundleContents.getNumberOfItemsToShow (BundleContents.java:87-93).
	const int32 AvailableToShow = Size > 12 ? 11 : 12;   // :88
	const int32 OnNonFullRow = Size % 4;                 // :89
	const int32 EmptySpace = OnNonFullRow == 0 ? 0 : 4 - OnNonFullRow; // :90 emptySpaceOnNonFullRow
	const int32 ShownCount = FMath::Min(Size, AvailableToShow - EmptySpace); // :91 + ClientBundleTooltip.java:132 Math.min(...)
	const int32 XStartPos = X + ContentXOffset + 96;     // :105
	const int32 YStartPos = Y + MCTooltip_BundleGridSizeY(View) * 24; // :106
	int32 SlotNumber = 1;                                // :107
	for (int32 RowNumber = 1; RowNumber <= MCTooltip_BundleGridSizeY(View); ++RowNumber) // :108 rowNumber <= gridSizeY
	{
		for (int32 ColumnNumber = 1; ColumnNumber <= 4; ++ColumnNumber) // :109 columnNumber <= 4 (four slots per row; GRID_WIDTH = 96 = 4 * 24, :30)
		{
			const int32 DrawX = XStartPos - ColumnNumber * 24; // :110
			const int32 DrawY = YStartPos - RowNumber * 24;     // :111
			if (bIsOverflowing && ColumnNumber * RowNumber == 1) // :112 + shouldRenderSurplusText (:140-142): isOverflowing && column * row == 1
			{
				// extractCount (:173-176)
				// hiddenItemCount = getAmountOfHiddenItems (:145-147): sum of the counts of the stacks past shownItems.
				int32 HiddenCount = 0;
				for (int32 I = ShownCount; I < Size; ++I) HiddenCount += View.Items[I].Value;
				L.Centered(MCPlainText(FString::Printf(TEXT("+%d"), HiddenCount)), DrawX + 12, DrawY + 10, -1);
			}
			else if (ShownCount >= SlotNumber) // :113 + shouldRenderItemSlot (:144-146): shownItems.size() >= slotNumber
			{
				MCTooltip_Bundle_Slot(L, DrawX, DrawY, View, SlotNumber, ShownCount); // :114 extractSlot(slotNumber, drawX, drawY, shownItems, slotNumber, font, graphics)
				++SlotNumber; // :115 slotNumber++
			}
		}
	}
	MCTooltip_Bundle_SelectedItem(L, GuiW, GuiH, X, Y, W, View); // :117 extractSelectedItemTooltip(font, graphics, x, y, w)
	// :118 extractProgressbar(x + getContentXOffset(w), y +
	MCTooltip_Bundle_Progressbar(L, X + ContentXOffset, Y + MCTooltip_BundleGridHeight(View) + 4, View.WeightNum, View.WeightDen);
}

void MCTooltip_Draw(FMCGuiList& L, int32 GuiW, int32 GuiH, int32 MouseX, int32 MouseY, const TArray<FMCRichText>& Lines, const FString& Style, int32 LinesBeforeExtraSpace)
{
	const bool bHasExtraSpace = LinesBeforeExtraSpace > 0 && LinesBeforeExtraSpace < Lines.Num(); // :1243 hasExtraSpace = linesBeforeExtraSpace > 0 && linesBeforeExtraSpace < lines.size()
	const int32 LastLineBeforeExtraSpace = LinesBeforeExtraSpace - 1; // :1244 lastLineBeforeExtraSpace = linesBeforeExtraSpace - 1
	int32 TextWidth = 0;                        // :1245
	int32 TempHeight = bHasExtraSpace ? 0 : -2; // :1246
	for (const FMCRichText& Line : Lines) TextWidth = FMath::Max(TextWidth, L.WidthOf(Line)); // :1248-1252 max line width; ClientTextTooltip.getWidth = font.width (ClientTextTooltip.java:16-18)
	for (const FMCRichText& Line : Lines) TempHeight += 10;              // :1253-1255 tempHeight + :20-22
	const int32 W = TextWidth; // :1257
	const int32 H = TempHeight; // :1258
	int32 X, Y;
	MCTooltip_PositionDefault(GuiW, GuiH, MouseX, MouseY, W, H, X, Y); // :1259-1261, :1075, :1111
	// :1262
	MCTooltip_DrawBackground(L, X, Y, W, H, Style); // :1263 TooltipRenderUtil.extractTooltipBackground(this, x, y, w, h, style)
	int32 LocalY = Y;                                // :1264
	for (int32 I = 0; I < Lines.Num(); ++I)
	{
		L.String(Lines[I], X, LocalY, -1, true); // :1266-1267, :24-27
		LocalY += 10 + (bHasExtraSpace && I == LastLineBeforeExtraSpace ? 2 : 0); // :1267 localY += line.getHeight(font) + (hasExtraSpace && i == lastLineBeforeExtraSpace ? 2 : 0)
	}
	// :1269-1276 second pass line.extractImage(font, x, localY, w, h, this): ClientTextTooltip leaves the default no-op
	// (ClientTooltipComponent.java:33-35). A bundle component mixed into the same tooltip is drawn by MCTooltip_Bundle_DrawImage.
}

void MCTooltip_DrawBundle(FMCGuiList& L, int32 GuiW, int32 GuiH, int32 MouseX, int32 MouseY, const TArray<FMCRichText>& Lines, const FMCBundleView& View, const FString& Style, int32 LinesBeforeExtraSpace)
{
	// setTooltipForNextFrame (:1148-1152): the component goes in at clamp(linesBeforeExtraSpace, 1, size), or 0 without any line; then tooltip() (:1234-1282).
	const int32 At = Lines.Num() == 0 ? 0 : FMath::Clamp(LinesBeforeExtraSpace, 1, Lines.Num());
	const int32 Count = Lines.Num() + 1, BundleH = MCTooltip_BundleHeight(View, L);
	const bool bExtra = LinesBeforeExtraSpace > 0 && LinesBeforeExtraSpace < Count;
	int32 W = 96, H = (bExtra ? 0 : -2) + BundleH + Lines.Num() * 10; // getWidth 96 (ClientBundleTooltip.java:56-58)
	for (const FMCRichText& Line : Lines) W = FMath::Max(W, L.WidthOf(Line));
	int32 X, Y, ImageY = 0;
	MCTooltip_PositionDefault(GuiW, GuiH, MouseX, MouseY, W, H, X, Y);
	MCTooltip_DrawBackground(L, X, Y, W, H, Style);
	int32 LocalY = Y;
	for (int32 I = 0; I < Count; ++I)
	{
		if (I == At) ImageY = LocalY;
		else L.String(Lines[I < At ? I : I - 1], X, LocalY, -1, true);
		LocalY += (I == At ? BundleH : 10) + (bExtra && I == LinesBeforeExtraSpace - 1 ? 2 : 0);
	}
	MCTooltip_Bundle_DrawImage(L, GuiW, GuiH, X, ImageY, W, View); // pictures after all the texts (:1274-1279)
}