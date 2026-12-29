#pragma once

#include "Gui/MCGuiOps.h"

// MerchantOffer fields (m264 MerchantOffer.java:30-39); ACount = getCostA count, B == 0 means costB empty (MerchantOffer.java:129-131).
struct FMCTrade
{
	int32 A = 0, ACount = 0, ABaseCount = 0, B = 0, BCount = 0, Result = 0, ResultCount = 0, Uses = 0, MaxUses = 0, Xp = 0, SpecialPrice = 0, Demand = 0;
	float PriceMultiplier = 0;
	bool bOutOfStock = false; // uses >= maxUses (MerchantOffer.java:197-199)
};

struct FMCMerchantScreen
{
	TArray<FMCTrade> Trades;
	int32 Level = 1, Xp = 0, Selected = 0, ScrollOff = 0; // menu.getTraderLevel/getTraderXp (MerchantMenu.java:73-87), selectedOfferIndex starts at 0 (MerchantScreen.java:90-92)
	int32 FutureXp = 0; // menu.getFutureTraderXp, needed for the experience bar result part (MerchantMenu.java:77-79, MerchantScreen.java:182)
	bool bShowProgress = false, bCanRestock = false, bDragging = false; // MerchantMenu.java:233,97; scrolling flag (AbstractScrollArea.java:18)

	void Draw(FMCGuiList& L, int32 Left, int32 Top, int32 MouseX, int32 MouseY, const FMCRichText& Title, TFunctionRef<FString(const FString& Key)> Translate) const;
	int32 TradeAt(int32 MouseX, int32 MouseY, int32 Left, int32 Top) const; // trade button under the mouse, else -1 (selectTrade, MerchantScreen.java:106-112)
	void Wheel(double Delta); // mouseScrolled (AbstractScrollArea.java:28-35)
	bool Drag(int32 MouseX, int32 MouseY, double DY, int32 Left, int32 Top); // updateScrolling/mouseDragged (AbstractScrollArea.java:38-55,70-77)
	static int32 ModifiedCostCount(int32 BaseCount, int32 Demand, float PriceMultiplier, int32 SpecialPrice, int32 MaxStack); // getModifiedCostCount (MerchantOffer.java:123-127)
	int32 MaxScroll() const { return FMath::Max(0, Trades.Num() * 20 - 139); } // maxScrollAmount = contentHeight - height; content = trades * 20 with rowSpacing 0 (AbstractScrollArea.java:83-85, GridLayout.java:13)
};