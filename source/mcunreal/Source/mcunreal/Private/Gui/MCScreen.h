// MCScreen.h: the open container: what it holds, where its slots are, and what a click or a key does there. The kinds are in MCMenuKinds, their own parts in MCMenuPages, the picture is drawn by MCScreenWidget.
#pragma once
#include "CoreMinimal.h"
#include "Gui/MCCreativeScreen.h"
#include "Gui/MCEditBox.h"
#include "Gui/MCGuiOps.h"
#include "Gui/MCHudState.h"
#include "Gui/MCMenuKinds.h"
#include "Gui/MCRecipeBookPanel.h"

class UMCConnection;
struct FMCMenuPage;

struct FMCScrMerchantOffer
{
	FMCHudState::FSlot CostA, CostB, Result; bool bHasCostB = false, bOutOfStock = false;
	int32 Uses = 0, MaxUses = 1, Xp = 0, SpecialPriceDiff = 0, Demand = 0; float PriceMultiplier = 0;
};
struct FMCSlotPlace { int32 X, Y, From; const TCHAR* Icon; }; // From: a slot of the player's inventory, or ~ the place in ChestSlots
struct FMCScreenState
{
	uint8 Kind = MC_SCR_CLOSED; int32 ContainerId = 0, MenuTypeId = -1; FMCRichText Title; FString Picture; FIntPoint Size = FIntPoint(176, 166); // Size: of the page
	TArray<FMCSlotPlace> Places; int32 Stored = -1; TSharedPtr<FMCMenuPage> Page;                                                                   // Places: every slot in the order of the server; Stored: how many come before the player's own, -1: only their own
	int32 StateId = 0, LastSentStateId = -1, LastEchoedStateId = -1; FMCHudState::FSlot Carried; TArray<FMCHudState::FSlot> ChestSlots;
	TMap<int32, TArray<FMCHudState::FSlot>> Containers; TMap<int32, int32> ContainersStateId; TMap<int32, TMap<int32, int16>> ContainerData; // by container id: they may arrive before the page opens

	float MouseWinX = 0, MouseWinY = 0, CursorGuiX = 0, CursorGuiY = 0; bool bMouseValid = false, bCursorGuiOverride = false, bShift = false; int32 LastGuiW = 481, LastGuiH = 271; // the mouse in the window and in GUI pixels; Override: a test holds it
	int32 LastClickSlot = -1; bool bDoubleClicked = false, bSkipNextRelease = false; FMCHudState::FSlot LastQuickMoved;

	bool bQuickCrafting = false; int32 QuickCraftingType = 0, QuickCraftingButton = 0, QuickCraftRemaining = 0; TArray<int32> QuickCraftSlots; // a drag that shares out the carried stack, 0 evenly, 1 one each, 2 full stacks
	int32 QuickCraftMenuStatus = 0, QuickCraftMenuType = 0; TArray<int32> QuickCraftMenuSlots;                                                 // the same as the rules see it

	bool bKbFocus = false; int32 KbFocusSlot = -1; mutable bool bSeesEffects = true; // the keyboard is in use, and the slot it stands on; the inventory has room to list the effects
	FMCEditBox AnvilBox; FString AnvilRenameText; bool bAnvilNamed = false;          // what the server knows
	TArray<FMCScrMerchantOffer> MerchantOffers; int32 MerchantSelected = -1, MerchantVillagerLevel = 0, MerchantVillagerXp = 0; bool MerchantShowProgress = false, MerchantCanRestock = false;
	int32 BeaconPrimary = 0, BeaconSecondary = 0;                                    // 1 + the number of the effect, 0 none
	int32 InventoryColumns = 0, MountEntityId = -1;
	FMCRecipeBookPanel Book; bool bCreative = false; FMCCreativeScreen Creative; UMCConnection* Conn = nullptr;
};
extern FMCScreenState GMCScr;

void MCScreen_OpenInventory(); void MCScreen_OpenMenu(int32 ContainerId, int32 MenuTypeId, const FMCRichText& Title); void MCScreen_OpenMount(int32 ContainerId, int32 InventoryColumns, int32 EntityId);
void MCScreen_FitUnknown(int32 Slots); // the items of a page came: one of a mod gets as many slots as it has
void MCScreen_Close(bool bSendPacket, UMCConnection* Conn);
void MCScreen_Tick(class APlayerController* Player, float Seconds); // once a frame

int32 MCScreen_SlotCount(); int32 MCScreen_MenuHalfCount(); FMCHudState::FSlot* MCScreen_GetSlot(int32 Slot); bool MCScreen_SlotGeom(int32 Slot, int32& X, int32& Y);
FIntPoint MCScreen_Corner(); FIntPoint MCScreen_BookButton(); bool MCScreen_HasBook(uint8 Kind); bool MCScreen_BookEscape(); bool MCScreen_BookCovers(); // Covers: there is no room for the page beside the recipe book
int32 MCScreen_KeySlot();                                                            // the slot that the keyboard stands on, -1 none

constexpr int32 MCHitNothing = -999, MCHitOutside = -1000, MCHitPart = -1100, MCHitBookButton = -1700, MCHitBook = -1800; // button n of the page
int32 MCScreen_HitTestSlot();                                                        // what is under the mouse: a slot or one of these
void MCScreen_Click(int32 Hit, int32 Button, int32 Input, UMCConnection* Conn);      // Input: 0 take or lay down, 1 send over, 2 swap, 3 copy, 4 throw, 5 share out, 6 gather
bool MCScreen_Key(const FKey& Key, int32 Vk, TCHAR Letter, bool bShift, bool bCtrl, bool bFirst); // true: used up; bFirst: not a repeat of a held key
void MCScreen_Wheel(double Right, int32 Down);
bool MCScreen_HandleDoublePress(int32 Slot, bool bDouble, bool bShift, int32 Button, UMCConnection* Conn);
void MCScreen_CreativeTick(UMCConnection* Conn);

int32 MCScreen_QuickCraftPlaceCount(int32 Slots, int32 Type, const FMCHudState::FSlot& Item); bool MCScreen_CanItemQuickReplace(int32 Slot, const FMCHudState::FSlot& Item, bool bIgnoreSize);
void MCScreen_QuickCraftMenuReset(); void MCScreen_QuickCraftSetup(bool bEven, bool bOneEach, bool bFull, int32 Button); bool MCScreen_QuickCraftDragAdd(int32 Slot); void MCScreen_QuickCraftToSlots(UMCConnection* Conn);
bool MCScr_IsBundleItem(int32 ItemId); int32 MCBundle_ShownCount(int32 Items);
void MCAnvil_NameChanged();
