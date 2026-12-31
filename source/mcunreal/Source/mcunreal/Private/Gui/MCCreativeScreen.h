// The inventory of the creative mode: tabs of all items above the own hotbar.
#pragma once
#include "CoreMinimal.h"
#include "Gui/MCEditBox.h"
#include "Gui/MCGuiOps.h"
#include "Gui/MCHudState.h"

struct FMCCreativeScreen
{
	using FSlot = FMCHudState::FSlot;
	enum ETab : uint8 { BUILDING_BLOCKS, COLORED_BLOCKS, NATURAL_BLOCKS, FUNCTIONAL_BLOCKS, REDSTONE_BLOCKS, HOTBAR, SEARCH, TOOLS_AND_UTILITIES, COMBAT, FOOD_AND_DRINKS, INGREDIENTS, SPAWN_EGGS, OP_BLOCKS, INVENTORY_TAB, NUM_TABS };
	enum EKey : uint8 { EK_CHAT, EK_DIGIT_1, EK_DIGIT_9 = EK_DIGIT_1 + 8, EK_OFFHAND, EK_UP, EK_DOWN, EK_PICK, EK_DROP };
	enum EClickKind : uint8 { CK_NONE, CK_TAB, CK_SCROLLER, CK_CREATIVE_SLOT, CK_INV_SLOT, CK_DESTROY_SLOT, CK_OUTSIDE, CK_PAGE };
	enum EClickInput : uint8 { CI_SWAP, CI_PICKUP, CI_QUICK_MOVE, CI_THROW, CI_CLONE, CI_PICKUP_ALL, CI_SPREAD };
	static constexpr int32 Wide = 195, High = 136, GridW = 9, GridH = 5, Grid = GridW * GridH, Outside = -999, Offhand = 40; // Offhand: its number for a swap
	struct FHit { EClickKind Kind = CK_NONE; int32 Tab = -1, Slot = -1; bool IsSlot() const { return Kind == CK_CREATIVE_SLOT || Kind == CK_INV_SLOT || Kind == CK_DESTROY_SLOT; } };
	struct FPlace { int32 X, Y, Id, Inv; EClickKind Kind; };                      // Inv: its place in the own inventory, -1 none
	struct FCall { int32 SlotId = -1, Button = 0; EClickInput Input = CI_PICKUP; bool bOutside = false; TArray<int32> Over; }; // Over: the places that a drag went over
	TArray<FCall> Calls;                                                         // what the clicks since the last run mean

	bool bOpTab = false, bScrolling = false, bIgnoreTextInput = false, bKeyboardFocus = false, bHasClickedOutside = false, bQuickCrafting = false, bDoubleClick = false, bSkipNextRelease = false; // bIgnoreTextInput: the key did something else already
	int32 Page = 0; // the tabs of mods stand on more pages
	int32 Tab = BUILDING_BLOCKS, FocusedCreativeSlot = -1, LastClickSlot = -1, QuickCraftType = 0, QuickCraftButton = 0, LastQuickMovedItem = -1; float ScrollOffs = 0; TArray<int32> QuickCraftSlots; // dragging over places; type 0 shares, 1 one each, 2 a full stack each
	FMCEditBox Search; TFunction<const TArray<FSlot>&(int32 Tab)> Items; TArray<FSlot> HotbarMenuItems;

	bool CapturesInput() const { return Tab == SEARCH && Search.bFocused; }
	const TArray<FPlace>& Places() const; const FSlot* StackAt(const FPlace& P) const; const FPlace* PlaceOf(int32 Id) const; FHit HitTest(int32 Mx, int32 My, int32 GuiW, int32 GuiH) const; // StackAt: null where nothing is
	void Draw(FMCGuiList& L, int32 GuiW, int32 GuiH, int32 Mx, int32 My, double NowMs); void DrawTooltip(FMCGuiList& L, int32 GuiW, int32 GuiH, int32 Mx, int32 My);
	void SelectTab(int32 T); EClickKind Click(int32 Mx, int32 My, int32 Button, bool bShift, bool bCtrl, bool bDouble, int32 GuiW, int32 GuiH); EClickKind Release(int32 Mx, int32 My, int32 Button, bool bShift, bool bCtrl, int32 GuiW, int32 GuiH);
	bool WheelBundle(int32 Mx, int32 My, double X, double Y, int32 GuiW, int32 GuiH); void Scroll(int32 Mx, int32 My, double ScrollY, int32 GuiW, int32 GuiH); void Drag(int32 Mx, int32 My, int32 GuiW, int32 GuiH);
	bool Key(int32 Key, bool bCtrl, int32 Mx, int32 My, int32 GuiW, int32 GuiH); bool Char(uint16 C); void HotbarLoadOrSave(int32 Index, bool bLoad, bool bSave);
private:
	double TabAnimMs = -1e9; bool bTabAnimPending = false;
	const TArray<FSlot>& Shown() const { return Tab == HOTBAR ? HotbarMenuItems : Items(Tab); } int32 RowsBelow() const { return FMath::DivideAndRoundUp(Shown().Num(), GridW) - GridH; } int32 FirstRow() const { return FMath::Max((int32)(ScrollOffs * RowsBelow() + 0.5f), 0); } bool CanScroll() const { return Tab != INVENTORY_TAB && RowsBelow() > 0; }
	void Wheel(double By) { ScrollOffs = FMath::Clamp(ScrollOffs - (float)(By / RowsBelow()), 0.0f, 1.0f); } bool OnBar(int32 X, int32 Y) const { return Tab != INVENTORY_TAB && X >= 175 && Y >= 18 && X < 189 && Y < 130; } void Do(int32 SlotId, int32 Button, EClickInput Input, bool bOut = false); bool Swap(int32 With, const FHit& At);
};
