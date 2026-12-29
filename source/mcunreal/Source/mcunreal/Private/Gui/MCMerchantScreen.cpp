#include "Gui/MCMerchantScreen.h"
#include "World/MCPackItems.h"
#include "Gui/MCScreen.h"      // GMCScr: LastGuiW/H tooltip clamps, Conn for registry names (same pattern as MCBeaconScreen.cpp:3)
#include "Gui/MCGuiDraw.h"     // MCGui_Split — Tooltip.splitTooltip (Tooltip.java:148-150)
#include "Gui/MCItemTooltip.h" // MCItemTooltip_Lines — getTooltipFromItem lines (Q191)
#include "Gui/MCTooltipBox.h"  // MCTooltip_Draw (Q87)
#include "Player/MCOptions.h"  // GMCOptions.Get("advancedItemTooltips") (MCScreenWidget.cpp:1547)
#include "Net/MCConnection.h"  // UMCConnection::EntityStore.ResolveRegistryName
#include "Gui/MCItemDecor.h"                   // Q423: MCItemDecor_Draw + bundle weight / cooldown group helpers (FSlot via MCHudState.h)
#include "Gui/MCHud.h"                         // Q423: GMCHud.Cooldowns (also pulls MCItemDecor.h at MCHud.h:16)
#include "World/MCItemModels.h"                // Q423: MCItemModels::NameOf for the cooldown registry-name fallback
#include "Generated/MCItemIcons.generated.h"   // Q423: MCItemIcons::GItemCount/GItemMaxDamage max-damage fallback

// NEXT_LEVEL_XP_THRESHOLDS (VillagerData.java:19); canLevelUp = level >= 1 && level < 5 (VillagerData.java:78-80).
static const int32 MCXpThresholds[5] = { 0, 10, 70, 150, 250 };

// Component.translatable("merchant.title", title, level component) (MerchantScreen.java:138): substitute %s / %N$s placeholders in order.
static FMCRichText MCTitleFormat(const FString& Fmt, const FMCRichText& Title, const FString& Level)
{
	FMCRichText Out;
	FString Lit;
	int32 Next = 0;
	for (int32 i = 0; i < Fmt.Len();)
	{
		if (Fmt[i] == '%' && i + 1 < Fmt.Len())
		{
			int32 Num = 0, J = i + 1;
			bool bNum = false;
			while (J < Fmt.Len() && Fmt[J] >= '0' && Fmt[J] <= '9') { Num = Num * 10 + (Fmt[J] - '0'); bNum = true; ++J; }
			if (J < Fmt.Len() && Fmt[J] == '$') { ++J; }
			if (J < Fmt.Len() && Fmt[J] == 's')
			{
				int32 Idx = bNum ? FMath::Max(0, Num - 1) : Next++;
				if (!Lit.IsEmpty()) { FMCTextRun R; R.Text = Lit; Out.Add(R); Lit.Empty(); }
				if (Idx == 0) { for (const FMCTextRun& R : Title) { Out.Add(R); } }
				else { FMCTextRun R; R.Text = Level; Out.Add(R); }
				i = J + 1;
				continue;
			}
		}
		Lit += Fmt[i];
		++i;
	}
	if (!Lit.IsEmpty()) { FMCTextRun R; R.Text = Lit; Out.Add(R); }
	return Out;
}

// Q423: the full itemDecorations of one offer stack (bar, cooldown, count text; GuiGraphicsExtractor.java:920-956),
// replacing the count-only MCItemCount. Stack = the offer's real stack for damage/components/bundle contents;
// Override plays the Java overrideItemCount role (MerchantScreen.java:295-296, "1" when the count is 1).
static void MCMer_Decorations(FMCGuiList& L, int32 ItemId, int32 Count, int32 ItemX, int32 ItemY, const FMCHudState::FSlot& Stack, const FString& Override)
{
	const int32 MaxD = Stack.MaxDamage > 0 ? Stack.MaxDamage : ((uint32)ItemId < MCItemIcons::GItemCount ? MCItemIcons::GItemMaxDamage[ItemId] : 0); // same fallback as MCScreenWidget.cpp:1831-1832
	int64 WNum = 0, WDen = 1; // Q423: bundle contents weight for the bar (BundleContents.java:73-81)
	if (MCScr_IsBundleItem(ItemId))
		for (const FMCHudState::FMCBundleSlotEntry& BE : Stack.Ext.BundleItems) MCItemBundleEntryWeight(BE, WNum, WDen);
	MCItemDecor_Draw(L, ItemX, ItemY, Count, Stack.Damage, MaxD,
		GMCHud.Cooldowns.Percent(MCItemCooldownGroup(TEXT("minecraft:") + MCItemModels::NameOf(ItemId).Replace(TEXT("minecraft:"), TEXT("")), MCItemCooldownPatchGroup(Stack.Ext.Patch)), GScrPartial),
		Override, (int32)WNum, (int32)WDen); // GGE:920-928; the USE_COOLDOWN group captured like MCActions.cpp:400-404
}

int32 FMCMerchantScreen::ModifiedCostCount(int32 BaseCount, int32 Demand, float PriceMultiplier, int32 SpecialPrice, int32 MaxStack)
{
	// demandDiff = max(0, floor(basePrice * demand * priceMultiplier)); int * int then * float (MerchantOffer.java:124-125).
	int32 DemandDiff = FMath::Max(0, FMath::FloorToInt((float)(BaseCount * Demand) * PriceMultiplier));
	return FMath::Clamp(BaseCount + DemandDiff + SpecialPrice, 1, MaxStack); // MerchantOffer.java:126.
}

// The real stack of an offer (0 = cost A, 1 = cost B, 2 = result) with its components, for the tooltip: enchantments, names, damage.
static FMCHudState::FSlot MCMer_OfferStack(int32 Offer, int32 Which)
{
	if (!GMCScr.MerchantOffers.IsValidIndex(Offer)) return FMCHudState::FSlot();
	const FMCScrMerchantOffer& O = GMCScr.MerchantOffers[Offer];
	return Which == 0 ? O.CostA : (Which == 1 ? O.CostB : O.Result);
}

static FMCItemTints MCMer_Tints(int32 Offer, int32 Which) { const FMCHudState::FSlot S = MCMer_OfferStack(Offer, Which); const FMCHudState::FItemExtra& E = S.Ext; return MCPackItem_With(MCItemModels::TintsOf(E.Dye, E.bHasPotion, E.PotionColor, E.FireworkExplosion, E.bFoil, E.BannerPatterns, E.BaseColor), S, false); } // the stack\'s own colours, shine and model

void FMCMerchantScreen::Draw(FMCGuiList& L, int32 Left, int32 Top, int32 MouseX, int32 MouseY, const FMCRichText& Title, TFunctionRef<FString(const FString& Key)> Translate) const
{
	// extractBackground: villager GUI texture, 276x166 from 512x256 (MerchantScreen.java:67,156).
	L.Texture(TEXT("textures/gui/container/villager.png"), Left, Top, 0, 0, 276, 166, 512, 256);
	// Out-of-stock sprite over the selected trade when it is exhausted (MerchantScreen.java:157-167).
	if (Trades.Num() > 0 && Trades.IsValidIndex(Selected) && Trades[Selected].bOutOfStock)
	{
		L.Sprite(TEXT("container/villager/out_of_stock"), Left + 83 + 99, Top + 35, 28, 21); // MerchantScreen.java:166.
	}

	// Trade area container at leftPos + 5, topPos + 18 (MerchantScreen.java:101,219); width 88 + reserve (spacing 1 + scroller 6) = 95 (MerchantScreen.java:214, ScrollableLayout.java:99,274-276).
	const int32 AreaTop = Top + 18;
	const int32 SbX = Left + 5 + 95 - 6; // scrollBarX = right - scrollbarWidth (AbstractScrollArea.java:105-107).

	// Widgets first: trade buttons, each 88x20 stacked with rowSpacing 0 (ScrollableLayout.java:187-191, MerchantScreen.java:233).
	FMCHudState::FSlot HoverTipStack; // extractTooltip target of the hovered button (MerchantScreen.java:301-312)
	bool bHasHoverTip = false;
	L.Clip(Left + 5, AreaTop, Left + 5 + 95, AreaTop + 139);
	for (int32 i = 0; i < Trades.Num(); ++i)
	{
		const FMCTrade& T = Trades[i];
		int32 By = AreaTop - ScrollOff + i * 20; // content y = area top + verticalOffset = -(int)scrollAmount (ScrollableLayout.java:263-272).
		if (By + 20 < AreaTop || By > AreaTop + 139) { continue; } // child visibility filter (ScrollableLayout.java:188).
		const int32 Bx = Left + 5; // SELL_ITEM_1_X = 5 inside the button (MerchantScreen.java:49,267).
		// extractDefaultSprite: highlighted when hovered (mouse input), alpha 1 -> ARGB white (AbstractButton.java:43-51, AbstractWidget.java:223-230).
		const bool bHover = MouseX >= Bx && MouseX < Bx + 88 && MouseY >= By && MouseY < By + 20 && MouseY >= AreaTop && MouseY < AreaTop + 139;
		L.Sprite(bHover ? TEXT("widget/button_highlighted") : TEXT("widget/button"), Bx, By, 88, 20, -1);
		// extractTooltip (MerchantScreen.java:302-312): hovered button -> costA left of x+20,
		// costB between x+30 and x+50 (when not empty), result right of x+65.
		if (bHover)
		{
			MCGui_RequestCursor(EMCCursor::PointingHand); // handleCursor (AW:77-81 via AB:34): TradeOfferButton is a Button, always active -> hand when hovered (MerchantScreen.java:229-233).
			if (MouseX < Bx + 20)
			{
				HoverTipStack = MCMer_OfferStack(i, 0); HoverTipStack.ItemId = T.A; HoverTipStack.Count = T.ACount; // getCostA = modified count (MerchantOffer.java:119-121)
				bHasHoverTip = true;
			}
			else if (MouseX < Bx + 50 && MouseX > Bx + 30 && T.B != 0)
			{
				HoverTipStack = MCMer_OfferStack(i, 1); HoverTipStack.ItemId = T.B; HoverTipStack.Count = T.BCount; // getCostB unmodified (MerchantOffer.java:129-131)
				bHasHoverTip = true;
			}
			else if (MouseX > Bx + 65)
			{
				HoverTipStack = MCMer_OfferStack(i, 2); HoverTipStack.ItemId = T.Result; HoverTipStack.Count = T.ResultCount;
				bHasHoverTip = true;
			}
		}
		// Label is CommonComponents.EMPTY -> no text op (MerchantScreen.java:233).
		const int32 DecorY = By + 1; // decorHeight = getY() + 1 (MerchantScreen.java:266).
		L.Item(T.A, Bx + 5, DecorY, MCMer_Tints(i, 0)); // fakeItem costA at SELL_ITEM_1_X (MerchantScreen.java:267,291).
		if (T.ABaseCount == T.ACount)
		{
			// Q423: full itemDecorations of costA (MerchantScreen.java:292-293), no override.
			MCMer_Decorations(L, T.A, T.ACount, Bx + 5, DecorY, MCMer_OfferStack(i, 0), FString());
		}
		else
		{
			// Discount: full decorations of baseCostA, then costA 14px right, each with override "1" when its count is 1 (MerchantScreen.java:294-296).
			MCMer_Decorations(L, T.A, T.ABaseCount, Bx + 5, DecorY, MCMer_OfferStack(i, 0), T.ABaseCount == 1 ? FString(TEXT("1")) : FString());
			MCMer_Decorations(L, T.A, T.ACount, Bx + 5 + 14, DecorY, MCMer_OfferStack(i, 0), T.ACount == 1 ? FString(TEXT("1")) : FString());
			L.Sprite(TEXT("container/villager/discount_strikethrough"), Bx + 5 + 7, DecorY + 12, 9, 2); // MerchantScreen.java:297.
		}
		if (T.B != 0) // costB empty check (MerchantScreen.java:269-272).
		{
			L.Item(T.B, Bx + 35, DecorY, MCMer_Tints(i, 1)); // SELL_ITEM_2_X = 35 (MerchantScreen.java:50,270).
			MCMer_Decorations(L, T.B, T.BCount, Bx + 35, DecorY, MCMer_OfferStack(i, 1), FString()); // Q423: full itemDecorations of costB (MerchantScreen.java:271).
		}
		// extractButtonArrows: 10x9 at x + 35 + 20, decorHeight + 3 (MerchantScreen.java:280-286).
		L.Sprite(T.bOutOfStock ? TEXT("container/villager/trade_arrow_out_of_stock") : TEXT("container/villager/trade_arrow"), Bx + 35 + 20, DecorY + 3, 10, 9);
		L.Item(T.Result, Bx + 68, DecorY, MCMer_Tints(i, 2)); // BUY_ITEM_X = 68 (MerchantScreen.java:51,275-276).
		MCMer_Decorations(L, T.Result, T.ResultCount, Bx + 68, DecorY, MCMer_OfferStack(i, 2), FString()); // Q423: full itemDecorations of the result (MerchantScreen.java:276).
		// extractTooltip (MerchantScreen.java:301-324) feeds the tooltip system, no list ops.
	}

	// Scrollbar after the children (ScrollableLayout.java:194); scroller height 27, not resizing (MerchantScreen.java:56,214, AbstractScrollArea.java:99-103).
	// isOverScrollbar: x in [scrollBarX, scrollBarX + scrollbarWidth], y in [getY(), getBottom()) (AbstractScrollArea.java:75-77).
	L.Unclip();
	const bool bOverScrollbar = MouseX >= SbX && MouseX <= SbX + 6 && MouseY >= AreaTop && MouseY < AreaTop + 139;
	if (MaxScroll() > 0)
	{
		// scrollBarY = max(y, (int)scrollAmount * (height - scrollerHeight) / maxScroll + y), int division (AbstractScrollArea.java:109-113).
		const int32 ScrollerY = FMath::Max(AreaTop, ScrollOff * (139 - 27) / MaxScroll() + AreaTop);
		L.Sprite(TEXT("container/villager/scroller"), SbX, ScrollerY, 6, 27); // MerchantScreen.java:38,214, AbstractScrollArea.java:127-133.
		if (bOverScrollbar) MCGui_RequestCursor(bDragging ? EMCCursor::ResizeNS : EMCCursor::PointingHand); // extractScrollbar (AS:130-132): scrollable + over scroller -> resize NS while dragging, else hand.
	}
	else
	{
		L.Sprite(TEXT("container/villager/scroller_disabled"), SbX, AreaTop, 6, 27); // MerchantScreen.java:39,214, AbstractScrollArea.java:119-125.
		if (bOverScrollbar) MCGui_RequestCursor(EMCCursor::NotAllowed); // extractScrollbar (AS:119-124): not scrollable, disabled sprite set (MerchantScreen.java:214) -> not allowed over the scroller.
	}

	// extractLabels, drawn under pose translate(leftPos, topPos) (AbstractContainerScreen.java:190-193); colour -12566464, no shadow (MerchantScreen.java:141-148).
	if (Level > 0 && Level <= 5 && bShowProgress) // MerchantScreen.java:137 also requires menu.showProgressBar().
	{
		// Title with level: "merchant.title" formatted with the screen title and "merchant.level.N" (MerchantScreen.java:137-141).
		FMCRichText T = MCTitleFormat(Translate(TEXT("merchant.title")), Title, Translate(FString::Printf(TEXT("merchant.level.%d"), Level)));
		L.String(T, Left + 49 + 276 / 2 - L.WidthOf(T) / 2, Top + 6, -12566464, false); // startX = 49 + imageWidth/2 - totalWidth/2.
	}
	else
	{
		L.String(Title, Left + 49 + 276 / 2 - L.WidthOf(Title) / 2, Top + 6, -12566464, false); // MerchantScreen.java:143.
	}
	FMCRichText TradesLabel = MCPlainText(Translate(TEXT("merchant.trades"))); // TRADES_LABEL (MerchantScreen.java:60).
	L.String(TradesLabel, Left + 5 - L.WidthOf(TradesLabel) / 2 + 48, Top + 6, -12566464, false); // MerchantScreen.java:147-148.

	// extractProgressBar, only when offers exist and showProgressBar (MerchantScreen.java:195-198).
	if (Trades.Num() > 0 && bShowProgress && Level < 5)
	{
		L.Sprite(TEXT("container/villager/experience_bar_background"), Left + 136, Top + 16, 102, 5); // PROGRESS_BAR_X/Y, 102x5 (MerchantScreen.java:47-48,175).
		const int32 MinXp = (Level >= 1 && Level < 5) ? MCXpThresholds[Level - 1] : 0; // VillagerData.getMinXpPerLevel (VillagerData.java:70-72).
		if (Xp >= MinXp && Level >= 1 && Level < 5)
		{
			const float Mult = 102.0f / (float)(MCXpThresholds[Level] - MinXp); // getMaxXpPerLevel - min, float division (MerchantScreen.java:179, VillagerData.java:74-76).
			const int32 W = FMath::Min(FMath::FloorToInt(Mult * (float)(Xp - MinXp)), 102); // Mth.floor of float, capped at 102 (MerchantScreen.java:180).
			L.SpriteRegion(TEXT("container/villager/experience_bar_current"), 102, 5, 0, 0, Left + 136, Top + 16, W, 5); // MerchantScreen.java:181.
			if (FutureXp > 0) // result part of the bar (MerchantScreen.java:182-186).
			{
				const int32 FW = FMath::Min(FMath::FloorToInt(FutureXp * Mult), 102 - W);
				L.SpriteRegion(TEXT("container/villager/experience_bar_result"), 102, 5, W, 0, Left + 136 + W, Top + 16, FW, 5);
			}
		}
	}
	// Deprecated tooltip on hovering the out-of-stock sprite while canRestock (MerchantScreen.java:200-205):
	// isHovering(186, 35, 22, 21) is leftPos/topPos-relative (AbstractContainerScreen.isHovering).
	if (Trades.Num() > 0 && Trades.IsValidIndex(Selected) && Trades[Selected].bOutOfStock && bCanRestock
		&& MouseX >= Left + 185 && MouseX < Left + 186 + 23 && MouseY >= Top + 34 && MouseY < Top + 35 + 22)
	{
		TArray<FMCRichText> DepLines;
		MCGui_Split(MCPlainText(Translate(TEXT("merchant.deprecated"))), 170, DepLines); // DEPRECATED_TOOLTIP (MerchantScreen.java:61)
		MCTooltip_Draw(L, GMCScr.LastGuiW, GMCScr.LastGuiH, MouseX, MouseY, DepLines, FString(), DepLines.Num());
	}
	// Deferred item tooltip of the hovered trade button (setTooltipForNextFrame with the ItemStack,
	// MerchantScreen.java:305-311); drawn last like the screen tooltip pass (Screen.java:118-124).
	if (bHasHoverTip && HoverTipStack.ItemId >= 0)
	{
		const bool bAdvanced = GMCOptions.Get(TEXT("advancedItemTooltips")) != 0.0; // Options.java advancedItemTooltips
		auto RegName = [](const TCHAR* Registry, int32 Id) -> FString
		{
			return GMCScr.Conn ? GMCScr.Conn->EntityStore.ResolveRegistryName(Registry, Id) : FString(); // MCEntityStore.h:143
		};
		const TArray<FMCRichText> RawLines = MCItemTooltip_Lines(HoverTipStack, bAdvanced, false, RegName); // getTooltipFromItem lines
		TArray<FMCRichText> TipLines;
		int32 TitleLines = 0;
		for (const FMCRichText& RawLine : RawLines)
		{
			TArray<FMCRichText> Out;
			MCGui_SplitLine(RawLine, 170, Out); // Tooltip.splitTooltip (:148-150)
			if (!TitleLines) TitleLines = Out.Num(); // linesBeforeExtraSpace = wrapped title lines (Tooltip.java:81,:92-99)
			TipLines.Append(Out);
		}
		MCTooltip_Draw(L, GMCScr.LastGuiW, GMCScr.LastGuiH, MouseX, MouseY, TipLines, FString(), TitleLines);
	}
}

int32 FMCMerchantScreen::TradeAt(int32 MouseX, int32 MouseY, int32 Left, int32 Top) const
{
	// Widget click on a trade button selects it (MerchantScreen.java:85,106-112); plain rectangle test.
	for (int32 i = 0; i < Trades.Num(); ++i)
	{
		const int32 Bx = Left + 5;
		const int32 By = Top + 18 - ScrollOff + i * 20;
		if (MouseX >= Bx && MouseX < Bx + 88 && MouseY >= By && MouseY < By + 20 && MouseY >= Top + 18 && MouseY < Top + 18 + 139) { return i; }
	}
	return -1;
}

void FMCMerchantScreen::Wheel(double Delta)
{
	// mouseScrolled: only when scrollable; scrollAmount -= scrollY * scrollRate(20), clamped (AbstractScrollArea.java:28-35,66-68, MerchantScreen.java:214).
	if (MaxScroll() <= 0) { return; }
	ScrollOff = (int32)FMath::Clamp((double)ScrollOff - Delta * 20.0, 0.0, (double)MaxScroll());
}

bool FMCMerchantScreen::Drag(int32 MouseX, int32 MouseY, double DY, int32 Left, int32 Top)
{
	const int32 AreaTop = Top + 18;
	const int32 SbX = Left + 5 + 95 - 6;
	if (bDragging)
	{
		// mouseDragged: clamp to ends, else scrollAmount += dy * max(1, maxScroll) / max(1, height - scrollerHeight) (AbstractScrollArea.java:38-55).
		if (MouseY < AreaTop) { ScrollOff = 0; }
		else if (MouseY > AreaTop + 139) { ScrollOff = MaxScroll(); }
		else
		{
			const double Max = (double)FMath::Max(1, MaxScroll());
			ScrollOff = (int32)(ScrollOff + DY * (Max / (double)FMath::Max(1, 139 - 27)));
			ScrollOff = FMath::Clamp(ScrollOff, 0, MaxScroll()); // setScrollAmount clamps (AbstractScrollArea.java:66-68).
		}
		return true;
	}
	// updateScrolling: start drag when scrollable and the click is over the scrollbar (AbstractScrollArea.java:70-77).
	if (MaxScroll() > 0 && MouseX >= SbX && MouseX <= SbX + 6 && MouseY >= AreaTop && MouseY < AreaTop + 139)
	{
		bDragging = true;
		return true;
	}
	return false;
}