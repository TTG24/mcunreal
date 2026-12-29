// MCScreen.cpp — P5INV: container screen state machine + vanilla click simulation.
// See MCScreen.h for the full cite block. The menus (doClick, quickMoveStack, mayPlace ...) are in MCMenuRules.cpp.
// Server side (ServerGamePacketListenerImpl.java:1982-2013): the server trusts the
// client's changedSlots (setRemoteSlotUnsafe :1999-2001) + carried (setRemoteCarried
// :2003), then echoes: stateId mismatch -> broadcastFullState (0x13), match ->
// broadcastChanges (0x15 per changed slot). incrementStateId :834-837 = (id+1)&32767.
// Close-with-carried (GI4): ServerGamePacketListenerImpl.handleContainerClose :1976-1979
// -> ServerPlayer.doCloseContainer -> AbstractContainerMenu.removed -> dropOrPlaceInInventory:
// carried is placed BACK INTO THE INVENTORY (placeItemBackInInventory) while the player is
// connected; only dropped if disconnected/removed. (m264 AbstractContainerMenu.java removed/dropOrPlaceInInventory.)
#include "Gui/MCScreen.h"
#include "Gui/MCRichText.h"
#include "Gui/MCTooltip.h" // MCLang
#include "Sound/MCSoundManager.h"
#include "Gui/MCHudState.h"
#include "Gui/MCMenuRules.h" // the menus themselves: slots, quick move, clicks
#include "Gui/MCHud.h"        // Q86: GMCHud.Vehicle for the E-while-riding gate
#include "Player/MCPhysics.h" // Q133: GMCPlayer.bSpectator — ARBS:147 tryRepeatLastRecipe spectator gate
#include "Net/MCConnection.h"
#include "Net/MCRecipeSync.h" // Q103: synced stonecutter recipe list + loom pattern lists (0x89)
#include "Net/MCRecipeBook.h" // Q133: recipe book store (0x4C/0x4D/0x4E/0x41 fed by MCConnection.cpp)
#include "Gui/MCCreativeStacks.h" // Q134: creative tab item lists + search results
#include "World/MCItemModels.h"   // Q254: MCItemModels::NameOf for the bundle check
#include "Player/MCOptions.h"     // Q134: GMCOptions.operatorItemsTab (Options.java:522, default false)
#include "MCUnreal.h"
#include "Generated/MCContainerSprites.generated.h"
#include "Generated/MCItemIcons.generated.h"

using namespace MCContainerSprites;
using namespace MCItemIcons;

FMCScreenState GMCScr;

static FMCHudState::FSlot MCScrEmpty()
{
	FMCHudState::FSlot S;
	S.Count = 0; S.ItemId = -1; S.Damage = 0; S.MaxDamage = 0;
	return S;
}

// ---- Q133: recipe book helpers (AbstractRecipeBookScreen.java) ----
bool MCScreen_HasBook(uint8 Kind)
{
	// The 5 screens extending AbstractRecipeBookScreen: InventoryScreen, CraftingScreen,
	// AbstractFurnaceScreen (furnace/smoker/blast furnace).
	return Kind == MC_SCR_INVENTORY || Kind == MC_SCR_CRAFTING || Kind == MC_SCR_FURNACE
		|| Kind == MC_SCR_BLAST_FURNACE || Kind == MC_SCR_SMOKER;
}

void MCScreen_BookButtonPos(uint8 Kind, int32 Left, int32 GuiH, int32& OutX, int32& OutY)
{
	// getRecipeBookButtonPosition uses the CURRENT leftPos (ARBS.updateScreenPositions :66-74
	// shifts it while the book is open and not narrow). 20x18 sprite (ARBS:216).
	if (Kind == MC_SCR_INVENTORY) { OutX = Left + 104; OutY = GuiH / 2 - 22; } // InventoryScreen.java:37-39
	else if (Kind == MC_SCR_CRAFTING) { OutX = Left + 5; OutY = GuiH / 2 - 49; } // CraftingScreen.java:26-28
	else { OutX = Left + 20; OutY = GuiH / 2 - 49; } // AbstractFurnaceScreen.java:43-45 (furnace family)
}

void MCScreen_SetBookSetting(int32 BookType, bool bOpen, bool bFiltering)
{
	// The store has no setter (MCRecipeBook.h read-only here): rebuild the 8-byte 0x4E settings
	// body (RecipeBookSettings.java:15-25: 4 TypeSettings of open+filtering BOOLs) with the
	// changed field and feed it back through ReadSettings (MCRecipeBook.cpp:277-285), which also
	// runs RebuildCollections — the same path the server 0x4E takes. The panel Tick syncs bOpen
	// FROM this store (MCRecipeBookPanel.cpp:176-177, RBC:228-230 isOpen), so a toggle without
	// the store update would revert on the next tick.
	FMCWriter W;
	for (int32 i = 0; i < 4; ++i)
	{
		const FMCRecipeBookTypeSettings& St = FMCRecipeBook::BookSettings(i);
		W.WriteBool(i == BookType ? bOpen : St.bOpen);
		W.WriteBool(i == BookType ? bFiltering : St.bFiltering);
	}
	FMCReader R(W.Data.GetData(), W.Data.Num());
	FMCRecipeBook::ReadSettings(R);
}

// Q133: per-open book init (RBC.init :130-141). BookType ordinals RecipeBookType.java:4-7:
// 0 CRAFTING, 1 FURNACE, 2 BLAST_FURNACE, 3 SMOKER. Grid = the screen's crafting grid size
// (InventoryScreen 2x2; CraftingScreen 3x3 = panel default). bFurnaceMenu = furnace family
// (RBC:126 menu instanceof AbstractFurnaceMenu). bOpen seeds from the store settings
// (RBC:137 isVisibleAccordingToBookData :228-230 book.isOpen(type)).
static void MCScr_InitBook(uint8 Kind)
{
	GMCScr.Book = FMCRecipeBookPanel();
	switch (Kind)
	{
	case MC_SCR_INVENTORY: GMCScr.Book.BookType = 0; GMCScr.Book.GridWidth = 2; GMCScr.Book.GridHeight = 2; break;
	case MC_SCR_CRAFTING: GMCScr.Book.BookType = 0; break;
	case MC_SCR_FURNACE: GMCScr.Book.BookType = 1; GMCScr.Book.bFurnaceMenu = true; break;
	case MC_SCR_BLAST_FURNACE: GMCScr.Book.BookType = 2; GMCScr.Book.bFurnaceMenu = true; break;
	case MC_SCR_SMOKER: GMCScr.Book.BookType = 3; GMCScr.Book.bFurnaceMenu = true; break;
	default: break;
	}
	GMCScr.Book.bOpen = FMCRecipeBook::BookSettings(GMCScr.Book.BookType).bOpen;
}

// Q133: SB ServerboundRecipeBookChangeSettingsPacket (GameProtocols.java:116 id 47 = 0x2F):
// VarInt book-type ordinal + bool isOpen + bool isFiltering (RBC.sendUpdateSettings :627-634).
static void MCScr_SendBookSettings(UMCConnection* Conn, int32 BookType, bool bOpen, bool bFiltering)
{
	FMCWriter W;
	W.WriteVarInt(BookType);
	W.WriteBool(bOpen);
	W.WriteBool(bFiltering);
	Conn->SendPlayPacket(0x2F, W.Data);
}

bool MCScreen_BookEscape()
{
	FMCRecipeBookPanel& Book = GMCScr.Book;
	if (!MCScreen_HasBook(GMCScr.Kind) || !Book.bOpen || GMCPlayer.bSpectator) return false;
	if (Book.bOverlay) { Book.bOverlay = false; return true; } // closeOverlay
	if (!Book.bNarrow) return false;
	Book.SetOpen(false); // RecipeBookComponent.setVisible(false), which also tells the server
	const bool bFiltering = Book.FilteringNow() != 0;
	MCScreen_SetBookSetting(Book.BookType, false, bFiltering);
	if (GMCScr.Conn) MCScr_SendBookSettings(GMCScr.Conn, Book.BookType, false, bFiltering);
	return true;
}

// CONT2: menu-only slot count (the ChestSlots half); -1 for closed/inventory.
// CONT3: same for every 26.4 menu (m264 slot-list construction).
int32 MCScreen_MenuHalfCount()
{
	switch (GMCScr.Kind)
	{
	case MC_SCR_CHEST:    return GMCScr.Rows * 9;
	case MC_SCR_FURNACE:  return 3;   // AbstractFurnaceMenu SLOT_COUNT=3
	case MC_SCR_CRAFTING: return 10;  // CraftingMenu: result 1 + grid 9
	case MC_SCR_BREWING:  return 5;   // BrewingStandMenu SLOT_COUNT=5
	case MC_SCR_SHULKER:  return 27;  // ShulkerBoxMenu: 27 container slots (m264 :148+)
	case MC_SCR_HOPPER:   return 5;   // HopperMenu: 5 slots (m264 :82+)
	case MC_SCR_DISPENSER:return 9;   // Generic3x3Menu (DispenserMenu/DropperMenu): 9 slots
	case MC_SCR_CRAFTER:  return 9;   // CrafterMenu: grid 0-8; result = wire slot 45 -> ChestSlots[9]
	case MC_SCR_ANVIL:    return 3;   // AnvilMenu (ItemCombinerMenu): input 0/1 + result 2
	case MC_SCR_GRINDSTONE:return 3;  // GrindstoneMenu: input 0/1 + result 2
	case MC_SCR_SMITHING: return 4;   // SmithingMenu: template 0/base 1/addition 2 + result 3
	case MC_SCR_STONECUTTER:return 2; // StonecutterMenu: input 0 + result 1
	case MC_SCR_LOOM:     return 4;   // LoomMenu: banner 0/dye 1/pattern 2 + result 3
	case MC_SCR_CARTOGRAPHY:return 3; // CartographyTableMenu: map 0/additional 1 + result 2
	case MC_SCR_ENCHANT:  return 2;   // EnchantmentMenu: item 0 + lapis 1
	case MC_SCR_BEACON:   return 1;   // BeaconMenu: payment slot 0 only (SLOT_COUNT=1)
	case MC_SCR_BLAST_FURNACE:return 3; // BlastFurnaceMenu extends AbstractFurnaceMenu
	case MC_SCR_SMOKER:   return 3;   // SmokerMenu extends AbstractFurnaceMenu
	case MC_SCR_MERCHANT: return 3;   // MerchantMenu: costA 0/costB 1 + result 2
	case MC_SCR_MOUNT:    // Q86: saddle + body armor (ArmorSlot x2, HorseInventoryMenu.java:22-41 /
	                      // NautilusInventoryMenu.java:17-30) + horse chest grid cols*3
	                      // (AbstractMountInventoryMenu.java:89-91 getInventorySize = columns*3,
	                      // HorseInventoryMenu.java:43-48); nautilus has no chest slots.
	                      return GMCScr.bNautilus ? 2 : 2 + GMCScr.InventoryColumns * 3;
	default:              return -1;
	}
}

int32 MCScreen_SlotCount()
{
	// InventoryMenu: 46 slots (result 1 + craft 4 + armor 4 + main 27 + hotbar 9 + offhand 1).
	// ChestMenu: rows*9 chest slots + addStandardInventorySlots 36 (no offhand).
	// CONT2: furnace 3+36=39 (AbstractFurnaceMenu.java:64-73), crafting 10+36=46
	// (CraftingMenu.java:40-45), brewing 5+36=41 (BrewingStandMenu.java:44-53).
	if (GMCScr.Kind == MC_SCR_INVENTORY) return 46;
	const int32 MenuHalf = MCScreen_MenuHalfCount();
	if (MenuHalf > 0)
	{
		// CONT3 crafter: grid 0-8 + addStandardInventorySlots(9..44) + NonInteractiveResultSlot
		// at wire slot 45 (CrafterMenu.java:218+) = 46 slots total (MenuHalf 9 + 36 + 1).
		return MenuHalf + 36 + (GMCScr.Kind == MC_SCR_CRAFTER ? 1 : 0);
	}
	return 0;
}

FMCHudState::FSlot* MCScreen_GetSlot(int32 Idx)
{
	if (GMCScr.Kind == MC_SCR_INVENTORY)
	{
		return (Idx >= 0 && Idx < 46) ? &GMCHudState.Inventory[Idx] : nullptr;
	}
	const int32 MenuHalf = MCScreen_MenuHalfCount();
	if (MenuHalf > 0)
	{
		const int32 N = MCScreen_SlotCount();
		if (Idx < 0 || Idx >= N) return nullptr;
		// CONT3 crafter: wire slot 45 (NonInteractiveResultSlot) lives in ChestSlots[9].
		if (GMCScr.Kind == MC_SCR_CRAFTER && Idx == 45)
			return (GMCScr.ChestSlots.Num() > 9) ? &GMCScr.ChestSlots[9] : nullptr;
		if (Idx < MenuHalf) return &GMCScr.ChestSlots[Idx];
		const int32 i = Idx - MenuHalf; // 0..35 inventory half (addStandardInventorySlots)
		if (i < 27) return &GMCHudState.Inventory[9 + i];   // main inventory slots 9..35
		return &GMCHudState.Inventory[36 + (i - 27)];      // hotbar slots 36..44
	}
	return nullptr;
}

bool MCScreen_SlotGeom(int32 Idx, int32& OutX, int32& OutY)
{
	if (GMCScr.Kind == MC_SCR_INVENTORY)
	{
		if (Idx < 0 || Idx >= 46) return false;
		const FCInvSlotGeom& G = GInvSlotGeom[Idx];
		OutX = G.X; OutY = G.Y;
		return true;
	}
	const int32 MenuHalf = MCScreen_MenuHalfCount();
	if (MenuHalf <= 0) return false;
	const int32 N = MCScreen_SlotCount();
	if (Idx < 0 || Idx >= N) return false;

	// CONT3 crafter: NonInteractiveResultSlot at (134,35) (CrafterMenu.java:218+).
	if (GMCScr.Kind == MC_SCR_CRAFTER && Idx == 45) { OutX = 134; OutY = 35; return true; }

	// Inventory half — identical for chest and CONT2 menus: addStandardInventorySlots
	// (chest top = 18+rows*18+13, ChestMenu.java:57-58; furnace/crafting/brewing top = 84,
	// AbstractFurnaceMenu.java:72 / CraftingMenu.java:45 / BrewingStandMenu.java:53);
	// main 27 rows at (top), hotbar at top+58 (AbstractContainerMenu.java:88-93).
	// CONT3 inventory-half tops (m264): hopper addStandardInventorySlots(8,51) (HopperMenu),
	// beacon 137 (BeaconMenu), merchant x=108 top=84 (MerchantMenu), everything else 84.
	if (Idx >= MenuHalf)
	{
		const int32 i = Idx - MenuHalf;
		const int32 InvX = (GMCScr.Kind == MC_SCR_MERCHANT) ? 108 : (GMCScr.Kind == MC_SCR_BEACON) ? 36 : 8; // BeaconMenu addStandardInventorySlots(36, 137)
		int32 Top = 84;
		if (GMCScr.Kind == MC_SCR_CHEST) Top = 18 + GMCScr.Rows * 18 + 13;
		else if (GMCScr.Kind == MC_SCR_HOPPER) Top = 51;
		else if (GMCScr.Kind == MC_SCR_BEACON) Top = 137;
		if (i < 27) { OutX = InvX + (i % 9) * 18; OutY = Top + (i / 9) * 18; }
		else        { OutX = InvX + (i - 27) * 18; OutY = Top + 58; }
		return true;
	}

	switch (GMCScr.Kind)
	{
	case MC_SCR_CHEST:
		// addChestGrid(container, 8, 18): (8+x*18, 18+y*18), ChestMenu.java:56,:61-67
		{
			const int32 x = Idx % 9, y = Idx / 9;
			OutX = 8 + x * 18; OutY = 18 + y * 18;
			return true;
		}
	case MC_SCR_FURNACE: case MC_SCR_BLAST_FURNACE: case MC_SCR_SMOKER:
		// AbstractFurnaceMenu.java:64-71: 0 ingredient (56,17), 1 fuel (56,53), 2 result (116,35)
		if (Idx == 0) { OutX = 56;  OutY = 17; return true; }
		if (Idx == 1) { OutX = 56;  OutY = 53; return true; }
					  { OutX = 116; OutY = 35; return true; }
	case MC_SCR_CRAFTING:
		// CraftingMenu.java:40-41: result (124,35); grid addCraftingGridSlots(30,17),
		// slot = x + y*3 at (30+x*18, 17+y*18) (AbstractCraftingMenu.java).
		if (Idx == 0) { OutX = 124; OutY = 35; return true; }
		{
			const int32 gi = Idx - 1;
			OutX = 30 + (gi % 3) * 18; OutY = 17 + (gi / 3) * 18;
			return true;
		}
	case MC_SCR_BREWING:
		// BrewingStandMenu.java:44-52: 0 (56,51), 1 (79,58), 2 (102,51), 3 ingredient (79,17), 4 fuel (17,17)
		switch (Idx)
		{
		case 0: OutX = 56;  OutY = 51; return true;
		case 1: OutX = 79;  OutY = 58; return true;
		case 2: OutX = 102; OutY = 51; return true;
		case 3: OutX = 79;  OutY = 17; return true;
		default:OutX = 17;  OutY = 17; return true;
		}
	case MC_SCR_DISPENSER:
		// Generic3x3Menu (DispenserMenu/DropperMenu, m264): grid addChestGrid-style (62,17):
		// slot x + y*3 at (62 + x*18, 17 + y*18).
		{
			const int32 x = Idx % 3, y = Idx / 3;
			OutX = 62 + x * 18; OutY = 17 + y * 18;
			return true;
		}
	case MC_SCR_CRAFTER:
		// CrafterMenu.java:218+: grid 0-8 at (26+x*18, 17+y*18).
		{
			const int32 x = Idx % 9, y = Idx / 9;
			OutX = 26 + x * 18; OutY = 17 + y * 18;
			return true;
		}
	case MC_SCR_HOPPER:
		// HopperMenu.java:82+: 5 slots in a row at (44+x*18, 20).
		{ OutX = 44 + Idx * 18; OutY = 20; return true; }
	case MC_SCR_SHULKER:
		// ShulkerBoxMenu: 27 slots at (8+x*18, 18+y*18).
		{
			const int32 x = Idx % 9, y = Idx / 9;
			OutX = 8 + x * 18; OutY = 18 + y * 18;
			return true;
		}
	case MC_SCR_ANVIL:
		// AnvilMenu (ItemCombinerMenu): input 0 (27,47), input 1 (76,47), result 2 (134,47).
		if (Idx == 0) { OutX = 27;  OutY = 47; return true; }
		if (Idx == 1) { OutX = 76;  OutY = 47; return true; }
					  { OutX = 134; OutY = 47; return true; }
	case MC_SCR_GRINDSTONE:
		// GrindstoneMenu: input 0 (49,19), input 1 (49,40), result 2 (129,34).
		if (Idx == 0) { OutX = 49;  OutY = 19; return true; }
		if (Idx == 1) { OutX = 49;  OutY = 40; return true; }
					  { OutX = 129; OutY = 34; return true; }
	case MC_SCR_SMITHING:
		// SmithingMenu: template 0 (8,48), base 1 (26,48), addition 2 (44,48), result 3 (98,48).
		if (Idx == 3) { OutX = 98; OutY = 48; return true; }
		{ OutX = 8 + Idx * 18; OutY = 48; return true; }
	case MC_SCR_STONECUTTER:
		// StonecutterMenu: input 0 (20,33), result 1 (143,33).
		if (Idx == 0) { OutX = 20;  OutY = 33; return true; }
					  { OutX = 143; OutY = 33; return true; }
	case MC_SCR_LOOM:
		// LoomMenu: banner 0 (13,26), dye 1 (33,26), pattern 2 (23,45), result 3 (143,57).
		switch (Idx)
		{
		case 0: OutX = 13;  OutY = 26; return true;
		case 1: OutX = 33;  OutY = 26; return true;
		case 2: OutX = 23;  OutY = 45; return true;
		default:OutX = 143; OutY = 57; return true;
		}
	case MC_SCR_CARTOGRAPHY:
		// CartographyTableMenu: map 0 (15,15), additional 1 (15,52), result 2 (145,39).
		if (Idx == 0) { OutX = 15;  OutY = 15; return true; }
		if (Idx == 1) { OutX = 15;  OutY = 52; return true; }
					  { OutX = 145; OutY = 39; return true; }
	case MC_SCR_ENCHANT:
		// EnchantmentMenu: item 0 (15,47), lapis 1 (35,47).
		if (Idx == 0) { OutX = 15; OutY = 47; return true; }
					  { OutX = 35; OutY = 47; return true; }
	case MC_SCR_BEACON:
		// BeaconMenu: payment slot 0 (136,110).
		{ OutX = 136; OutY = 110; return true; }
	case MC_SCR_MERCHANT:
		// MerchantMenu: costA 0 (136,37), costB 1 (162,37), result 2 (220,37).
		if (Idx == 0) { OutX = 136; OutY = 37; return true; }
		if (Idx == 1) { OutX = 162; OutY = 37; return true; }
					  { OutX = 220; OutY = 37; return true; }
	case MC_SCR_MOUNT:
		// Q86: saddle (8,18) + body armor (8,36) (HorseInventoryMenu.java:22-29 /
		// NautilusInventoryMenu.java:18-25 addSlotAt); horse chest slots from index 2 at
		// (80+x*18, 18+y*18) with x = (idx-2)%cols, y = (idx-2)/cols (HorseInventoryMenu.java:43-47).
		// Nautilus MenuHalf = 2 so Idx >= 2 never reaches here; horse cols = 0 likewise.
		if (Idx == 0) { OutX = 8; OutY = 18; return true; }
		if (Idx == 1) { OutX = 8; OutY = 36; return true; }
		{
			const int32 ci = Idx - 2;
			const int32 x = ci % GMCScr.InventoryColumns, y = ci / GMCScr.InventoryColumns;
			OutX = 80 + x * 18; OutY = 18 + y * 18;
			return true;
		}
	}
	return false;
}

// Q82: fill FMCBeaconScreen from GMCScr. Levels = beacon data slot 0 (BeaconMenu.java:124-126
//
// (BeaconMenu.java:163-165). Selection = GMCScr encoded fields (MobEffects registry id + 1,
// 0 = none, BeaconMenu.encodeEffect BeaconMenu.java:128-130) -> struct registry ids (-1 = null).
// ServerPrimary/ServerSecondary are latched by FMCBeaconScreen::Click(Confirm), not by fill.
void MCScreen_FillBeacon()
{
	const TMap<int32, int16>* Data = GMCScr.ContainerData.Find(GMCScr.ContainerId);
	GMCScr.Beacon.Levels = Data ? (int32)Data->FindRef(0) : 0;
	const FMCHudState::FSlot* Pay = MCScreen_GetSlot(0);
	GMCScr.Beacon.bHasPayment = (Pay != nullptr && Pay->Count > 0);
	GMCScr.Beacon.Primary = GMCScr.BeaconPrimary > 0 ? GMCScr.BeaconPrimary - 1 : -1;
	GMCScr.Beacon.Secondary = GMCScr.BeaconSecondary > 0 ? GMCScr.BeaconSecondary - 1 : -1;
}

// Q82: fill FMCMerchantScreen from GMCScr. Offers come from ClientboundMerchantOffers 0x36
// (decoder MCConnection.cpp:3542+); menu slot order costA 0 / costB 1 / result 2
// (MerchantMenu.java). Level/Xp/showProgress/canRestock from the 0x36 tail
// (ClientboundMerchantOffersPacket.java:34-37); selectedOfferIndex starts at 0
// (MerchantScreen.java:90-92); ScrollOff mirrors GMCScr.MerchantScroll (pixels).
void MCScreen_FillMerchant()
{
	FMCMerchantScreen& M = GMCScr.Merchant;
	if (M.Trades.Num() != GMCScr.MerchantOffers.Num()) M.Trades.SetNum(GMCScr.MerchantOffers.Num());
	for (int32 i = 0; i < GMCScr.MerchantOffers.Num(); ++i)
	{
		const FMCScrMerchantOffer& O = GMCScr.MerchantOffers[i];
		FMCTrade& T = M.Trades[i];
		T.A = O.CostA.ItemId;
		T.ABaseCount = O.CostA.Count; // wire sends baseCostA first (MerchantOffer.java:238-249 writeToStream)
		// getModifiedCostCount clamps to the cost item's max stack (MerchantOffer.java:123-127).
		T.ACount = FMCMerchantScreen::ModifiedCostCount(O.CostA.Count, O.Demand, O.PriceMultiplier, O.SpecialPriceDiff, MCMenu_MaxStack(O.CostA));
		T.B = O.bHasCostB ? O.CostB.ItemId : 0; // B == 0 means costB empty (MerchantOffer.java:129-131)
		T.BCount = O.bHasCostB ? O.CostB.Count : 0;
		T.Result = O.Result.ItemId;
		T.ResultCount = O.Result.Count;
		T.Uses = O.Uses;
		T.MaxUses = O.MaxUses;
		T.Xp = O.Xp;
		T.SpecialPrice = O.SpecialPriceDiff;
		T.Demand = O.Demand;                       // wire demand (MerchantOffer.java:248)
		T.PriceMultiplier = O.PriceMultiplier;     // wire priceMultiplier (:247)
		T.bOutOfStock = O.bOutOfStock;
	}
	M.Level = GMCScr.MerchantVillagerLevel; // menu.getTraderLevel (MerchantMenu.java:73-87)
	M.Xp = GMCScr.MerchantVillagerXp;
	M.bShowProgress = GMCScr.MerchantShowProgress; // menu.showProgressBar (MerchantMenu.java:233-235)
	M.bCanRestock = GMCScr.MerchantCanRestock;     // menu.canRestock (:97-99)
	M.Selected = GMCScr.MerchantSelected >= 0 ? GMCScr.MerchantSelected : 0;
	M.ScrollOff = GMCScr.MerchantScroll;
	// getFutureTraderXp (MerchantMenu.java:77-79): tradeContainer.futureXp — updateSellItem
	// (MerchantContainer.java:100-119): buyA (slot 0, else slot 1) empty -> 0; else the offer
	// matched to the payment slots (selection hint first), xp when found and not out of stock.
	// Client mirror: payment slots non-empty and the hinted (selected) trade matches -> its xp.
	const FMCHudState::FSlot* PayA = MCScreen_GetSlot(0);
	const FMCHudState::FSlot* PayB = MCScreen_GetSlot(1);
	const bool bHasBuy = (PayA && PayA->Count > 0) || (PayB && PayB->Count > 0); // :92-100
	M.FutureXp = (bHasBuy && M.Trades.IsValidIndex(M.Selected) && !M.Trades[M.Selected].bOutOfStock)
		? M.Trades[M.Selected].Xp : 0; // :112-118 offer.getXp() else 0
}

// ---- Q134: creative inventory (CreativeModeInventoryScreen.java, CMIS) ----
// hasPermissions (CMIS.java:222-224): player.canUseGameMasterBlocks() (Player.java:1849-1851 =
// instabuild && permission level >= 2, Permissions.COMMANDS_GAMEMASTER) && options.operatorItemsTab
// (Options.java:522 createBoolean(..., false) — GMCOptions, default off).
static bool MCScreen_CreativeHasPerms()
{
	return GMCScr.Conn && GMCScr.Conn->IsInstabuild() && GMCScr.Conn->IsGameMaster()
		&& GMCOptions.Get(TEXT("operatorItemsTab")) > 0.5;
}

// menu.items supplier (ItemPickerMenu.java:962): CATEGORY tab -> MCCreative_Items; SEARCH tab ->
// refreshSearchResults (CMIS.java:524-549) cached by search text; INVENTORY tab -> empty (showTab
// clears menu.items, CMIS.java:601). Static cache: the callback must return a reference.
static TArray<FMCHudState::FSlot> MCScreen_CreativeSearchCache;
static FString MCScreen_CreativeSearchText;
static const TArray<FMCHudState::FSlot>& MCScreen_CreativeItems(int32 Tab)
{
	if (Tab == FMCCreativeScreen::SEARCH)
	{
		static bool bFilled = false; // the empty text gives every item, also the first time
		if (!bFilled || MCScreen_CreativeSearchText != GMCScr.Creative.Search.Value)
		{
			bFilled = true; MCScreen_CreativeSearchText = GMCScr.Creative.Search.Value;
			MCScreen_CreativeSearchCache = MCCreative_Search(GMCScr.Creative.Search.Value);
		}
		return MCScreen_CreativeSearchCache;
	}
	if (Tab == FMCCreativeScreen::INVENTORY_TAB)
	{
		static const TArray<FMCHudState::FSlot> Empty;
		return Empty;
	}
	return MCCreative_Items(Tab);
}

// Screen init (CMIS.java:161-219): runs on every open (E key builds a new screen) and on the
// survival -> creative containerTick swap (InventoryScreen.java:27-33). selectedTab is static
// (CMIS.java:96) and survives close/reopen; reset to the default tab when it should not display
// (:214-216 — OP_BLOCKS without permissions has empty display items, CreativeModeTabs.java:1683-1690).
static void MCScreen_CreativeInit()
{
	FMCCreativeScreen& C = GMCScr.Creative;
	C.Items = [](int32 T) -> const TArray<FMCHudState::FSlot>& { return MCScreen_CreativeItems(T); };
	C.bOpTab = MCScreen_CreativeHasPerms();
	if (!C.bOpTab && C.Tab == FMCCreativeScreen::OP_BLOCKS)
		C.Tab = FMCCreativeScreen::BUILDING_BLOCKS; // :214-216 CreativeModeTabs.getDefaultTab()
	C.SelectTab(C.Tab); // :218 selectTab(selectedTab) — refills menu.items, resets scroll/search
}

void MCScreen_CreativeTick(UMCConnection* Conn)
{
	// containerTick swap both ways while MC_SCR_INVENTORY is open:
	// creative -> survival: CMIS.java:277 CMIS.java:277-279
	// survival -> creative: InventoryScreen.java:25 InventoryScreen.java:25-34
	if (!Conn || GMCScr.Kind != MC_SCR_INVENTORY) return;
	const bool bInsta = Conn->IsInstabuild(); // Player.java:1305-1307 hasInfiniteMaterials
	GMCScr.Creative.bOpTab = MCScreen_CreativeHasPerms();
	if (bInsta == GMCScr.bCreative) return;
	GMCScr.bCreative = bInsta;
	if (bInsta) MCScreen_CreativeInit();
	else MCScr_InitBook(MC_SCR_INVENTORY); // Q133: the new InventoryScreen runs RBC.init (InventoryScreen.java:17-22)
	UE_LOG(LogMCUnreal, Log, TEXT("MCScreen: game mode changed while inventory open -> %s"),
		bInsta ? TEXT("creative") : TEXT("survival"));
}

void MCScreen_OpenInventory()
{
	// Q86: E while riding a HasCustomInventoryScreen mount sends the player command
	// OPEN_INVENTORY instead of revealing the local inventory (Minecraft.java:2045-2056
	// keyInventory consumeClick: gameMode.isServerControlledInventory() ->
	// MultiPlayerGameMode.java:540-542
	// player.isPassenger() && getVehicle() instanceof HasCustomInventoryScreen;
	// LocalPlayer.java:414-416 sendOpenInventory -> ServerboundPlayerCommandPacket(this,
	// Action.OPEN_INVENTORY), ordinal 5 in ServerboundPlayerCommandPacket.java:60-68).
	// Server: ServerGamePacketListenerImpl.java:1784-1788 -> vehicle.openCustomInventoryScreen:
	// horses/nautilus answer with ClientboundMountScreenOpenPacket 0x2B (ServerPlayer.java:1451-1474);
	// chest boats open a plain chest instead (AbstractChestBoat.java:96-102 player.openMenu -> OPEN_SCREEN).
	// HasCustomInventoryScreen implementors, every subclass checked: AbstractHorse.java:83
	// (horse, donkey + mule via AbstractChestedHorse.java:32, skeleton_horse, zombie_horse, llama,
	// trader_llama via Llama.java:66, camel, camel_husk via Camel.java:59),
	// AbstractNautilus.java:62 (nautilus, zombie_nautilus via Nautilus.java:24),
	// AbstractChestBoat.java:31 (chest_boat via ChestBoat.java:9, chest_raft via ChestRaft.java:9).
	// Vehicle = GMCHud.Vehicle (set from PLAY_CB_SET_PASSENGERS, MCHud.cpp:239-251; -1 = none).
	if (GMCScr.Conn && GMCHud.Vehicle >= 0)
	{
		const FMCEntityRecord* Veh = GMCScr.Conn->EntityStore.Find(GMCHud.Vehicle);
		const FString VT = Veh ? Veh->TypeName.Replace(TEXT("minecraft:"), TEXT("")) : FString();
		if (VT == TEXT("horse") || VT == TEXT("donkey") || VT == TEXT("mule")
			|| VT == TEXT("skeleton_horse") || VT == TEXT("zombie_horse")
			|| VT == TEXT("llama") || VT == TEXT("trader_llama")
			|| VT == TEXT("camel") || VT == TEXT("camel_husk")
			|| VT == TEXT("nautilus") || VT == TEXT("zombie_nautilus")
			|| VT.EndsWith(TEXT("_chest_boat")) || VT.EndsWith(TEXT("_chest_raft")))
		{
			GMCScr.Conn->SendPlayerCommand(UMCConnection::CMD_OPEN_INVENTORY);
			UE_LOG(LogMCUnreal, Log, TEXT("MCScreen: E while riding entity %d (%s) -> player command OPEN_INVENTORY (Minecraft.java:2045-2056)"),
				GMCHud.Vehicle, *VT);
			return;
		}
	}
	// The inventory menu exists on the server from spawn (ServerPlayer ctor containerMenu =
	// InventoryMenu, CONTAINER_ID = 0 InventoryMenu.java:16); no OPEN_SCREEN packet is sent —
	// E just reveals it (InventoryScreen opened client-side by MultiPlayerGameMode).
	GMCScr.Kind = MC_SCR_INVENTORY;
	GMCScr.ContainerId = 0;
	GMCScr.MenuTypeId = -1;
	GMCScr.Rows = 0;
	// Q134: the E key opens the creative screen when the player has infinite materials
	// (Minecraft.java:2045-2056; Player.java:1305-1307 hasInfiniteMaterials = abilities.instabuild),
	// the survival InventoryScreen otherwise. displayOperatorCreativeTab = options.operatorItemsTab
	// (InventoryScreen.java:31 / Minecraft.java:2050-2055).
	GMCScr.bCreative = GMCScr.Conn && GMCScr.Conn->IsInstabuild();
	// 26.4 title: InventoryScreen.java:19 passes Component.translatable("container.crafting")
	// ("Crafting") to super; :20 overrides titleLabelX = 97 (drawn by the widget at Top+6).
	// Creative: CMIS.java:92 TITLE = translatable("container.creative_inventory").
	GMCScr.Title = GMCScr.bCreative ? MCLang(TEXT("container.creative_inventory")) : TEXT("Crafting");
	// Seed from the last echoed stateId for container 0 (0x13/0x15, visibility-independent);
	// GMCHudState.ContainerStateId is clobbered by non-zero container echoes, so use the map.
	GMCScr.StateId = GMCScr.ContainersStateId.FindRef(0);
	GMCScr.LastSentStateId = -1;
	GMCScr.LastEchoedStateId = -1;
	GMCScr.ChestSlots.Reset();
	GMCScr.Carried = GMCHudState.CarriedItem; // cursor persists across menus (vanilla: menu.getCarried)
	MCScr_InitBook(MC_SCR_INVENTORY); // Q133: RBC.init :130-141 runs on every screen open
	if (GMCScr.bCreative) MCScreen_CreativeInit(); // Q134: CMIS.init :161-219 on the creative open
	UE_LOG(LogMCUnreal, Log, TEXT("MCScreen: open inventory (container 0, stateId %d, carried %d x id %d, creative %d)"),
		GMCScr.StateId, GMCScr.Carried.Count, GMCScr.Carried.ItemId, GMCScr.bCreative ? 1 : 0);
}

void MCScreen_OpenChest(int32 ContainerId, int32 MenuTypeId, const FString& Title)
{
	// generic_9x1..generic_9x6 = registry(MENU) ids 0..5 (MenuType.java static registration
	// order; registry VarInt id per ByteBufCodecs.java:665-673). rows = id + 1.
	int32 Rows = 3;
	if (MenuTypeId >= 0 && MenuTypeId <= 5) Rows = MenuTypeId + 1;
	GMCScr.Kind = MC_SCR_CHEST;
	GMCScr.ContainerId = ContainerId;
	GMCScr.MenuTypeId = MenuTypeId;
	GMCScr.Rows = Rows;
	// Run 10 (21:33:09Z): Paper 26.4 sends an EMPTY title tag for the chest (INV OPEN_SCREEN
	// title=""), leaving the panel title-less (TASK-LANG2 item 6, LANG_GL3_chest2.png). Vanilla
	// chest screen title is translatable("container.chest") = "Chest" (MCLang key present; jar
	// ChestBlockEntity.class carries the key). Fall back: chest menu (generic_9x3 = registry
	// id 2) -> "Chest", any other menu type -> "Inventory".
	GMCScr.Title = Title;
	if (GMCScr.Title.IsEmpty())
		GMCScr.Title = (MenuTypeId == 2) ? TEXT("Chest") : TEXT("Inventory");
	// stateId seeds from the last echoed value for this container (ContainersStateId, updated
	// on every 0x13/0x15 regardless of visibility); a truly fresh menu starts at 0
	// (AbstractContainerMenu ctor :84 stateId=0) — FindRef default.
	GMCScr.StateId = GMCScr.ContainersStateId.FindRef(ContainerId);
	GMCScr.LastSentStateId = -1;
	GMCScr.LastEchoedStateId = -1;
	GMCScr.ChestSlots.SetNum(Rows * 9);
	for (FMCHudState::FSlot& S : GMCScr.ChestSlots) S = MCScrEmpty();
	// Mirror any cached wire state for this container id (0x13 seen before OPEN_SCREEN).
	if (const TArray<FMCHudState::FSlot>* Cached = GMCScr.Containers.Find(ContainerId))
	{
		for (int32 i = 0; i < Rows * 9 && i < Cached->Num(); ++i) GMCScr.ChestSlots[i] = (*Cached)[i];
	}
	GMCScr.Carried = GMCHudState.CarriedItem;
	UE_LOG(LogMCUnreal, Log, TEXT("MCScreen: open chest containerId=%d menuTypeId=%d rows=%d title=\"%s\""),
		ContainerId, MenuTypeId, Rows, *Title);
}

// CONT2: shared open path for furnace / crafting / brewing (MenuType wire ids 15/13/12).
// MenuHalf = menu-only slot count; title fallback per MCLang keys (container.furnace /
// container.crafting / container.brewing) used only when the wire title tag is truly
// missing/empty (CONT2 JOB 0a: Paper 26.4 DOES send the translatable compound).
static void MCScreen_OpenSimpleMenu(int32 ContainerId, int32 MenuTypeId, const FString& Title,
	EMCScrKind Kind, int32 MenuHalf, const TCHAR* FallbackTitle)
{
	GMCScr.Kind = Kind;
	GMCScr.ContainerId = ContainerId;
	GMCScr.MenuTypeId = MenuTypeId;
	GMCScr.Rows = 0;
	GMCScr.Title = Title;
	if (GMCScr.Title.IsEmpty()) GMCScr.Title = FallbackTitle;
	GMCScr.StateId = GMCScr.ContainersStateId.FindRef(ContainerId);
	GMCScr.LastSentStateId = -1;
	GMCScr.LastEchoedStateId = -1;
	// CONT3 crafter: ChestSlots[9] = NonInteractiveResultSlot (wire slot 45).
	const int32 ChestHalf = MenuHalf + (Kind == MC_SCR_CRAFTER ? 1 : 0);
	GMCScr.ChestSlots.SetNum(ChestHalf);
	for (FMCHudState::FSlot& S : GMCScr.ChestSlots) S = MCScrEmpty();
	// Mirror any cached wire state for this container id (0x13 seen before OPEN_SCREEN).
	if (const TArray<FMCHudState::FSlot>* Cached = GMCScr.Containers.Find(ContainerId))
	{
		for (int32 i = 0; i < MenuHalf && i < Cached->Num(); ++i) GMCScr.ChestSlots[i] = (*Cached)[i];
		if (Kind == MC_SCR_CRAFTER && Cached->Num() > 45) GMCScr.ChestSlots[9] = (*Cached)[45];
	}
	// CONT3 per-screen state resets.
	GMCScr.AnvilRenameText.Reset(); GMCScr.AnvilBox = FMCEditBox(); GMCScr.AnvilBox.bEditable = false; GMCScr.AnvilBox.bBordered = false; GMCScr.AnvilSlotSeen.Reset(); GMCScr.bAnvilNamed = false; GMCScr.bKbFocus = false; GMCScr.KbFocusSlot = -1;
	// Q80: fresh layout per open — stonecutter recipeArea starts at 0 (SS:135-142); the loom
	// pattern list likewise (LS:67,156,183 keeps the scroll across rebuilds, a new screen starts fresh).
	GMCScr.Stonecutter.ScrollAmount = 0;
	GMCScr.Loom.ScrollAmount = 0;
	GMCScr.Stonecutter.bScrolling = false;
	GMCScr.Loom.bScrolling = false;
	GMCScr.MerchantOffers.Reset();
	GMCScr.MerchantSelected = -1;
	GMCScr.MerchantScroll = 0; GMCScr.Loom.ScrollAmount = 0; // a new LoomScreen starts at the top (LoomScreen.java:67)
	GMCScr.MerchantVillagerLevel = 0;
	GMCScr.MerchantVillagerXp = 0;
	GMCScr.MerchantShowProgress = false; // 0x36 tail (ClientboundMerchantOffersPacket.java:36-37)
	GMCScr.MerchantCanRestock = false;
	// Q82: fresh merchant struct per open — trade list rebuilt by MCScreen_FillMerchant from
	// 0x36; selectedOfferIndex starts at 0 (MerchantScreen.java:90-92), scroll fresh (ASA).
	GMCScr.Merchant = FMCMerchantScreen();
	if (Kind == MC_SCR_BEACON)
	{
		// BeaconScreen.dataChanged (BeaconScreen.java): primary/secondary decode from data
		// slots 1/2; broadcastFullState may have delivered them before OPEN_SCREEN.
		const TMap<int32, int16>* Data = GMCScr.ContainerData.Find(ContainerId);
		GMCScr.BeaconPrimary = Data ? Data->FindRef(1) : 0;
		GMCScr.BeaconSecondary = Data ? Data->FindRef(2) : 0;
	}
	else { GMCScr.BeaconPrimary = 0; GMCScr.BeaconSecondary = 0; }
	// Q82: fresh beacon struct per open; Primary/Secondary derive from the decoded encoded
	// fields via MCScreen_FillBeacon (selection is client-side only, BeaconScreen.java:1234-1247).
	GMCScr.Beacon = FMCBeaconScreen();
	// Q84: fresh smithing struct per open — cycling icon Ticks restart at 0 (CSB:17), like a
	// freshly constructed SmithingScreen (SM:59-61).
	GMCScr.Smithing = FMCSmithingScreen();
	if (MCScreen_HasBook(Kind)) MCScr_InitBook(Kind); // Q133: crafting table / furnace / blast furnace / smoker (RBC.init :130-141)
	GMCScr.Carried = GMCHudState.CarriedItem;
	UE_LOG(LogMCUnreal, Log, TEXT("MCScreen: open menu kind=%d containerId=%d menuTypeId=%d menuHalf=%d title=\"%s\""),
		(int32)Kind, ContainerId, MenuTypeId, MenuHalf, *GMCScr.Title);
}

// Q86: mount screen open (ClientboundMountScreenOpenPacket, wire 0x2B —
// GameProtocols.java:184 CLIENTBOUND_MOUNT_SCREEN_OPEN; fields containerId VarInt,
// inventoryColumns VarInt, entityId fixed 4-byte BE, ClientboundMountScreenOpenPacket.java:22-26).
void MCScreen_OpenMount(int32 ContainerId, int32 InventoryColumns, int32 EntityId)
{
	// ClientPacketListener.handleMountScreenOpen (ClientPacketListener.java:1300-1315):
	// entity = level.getEntity(packet.entityId()); menu = entity instanceof AbstractNautilus
	// ? NautilusInventoryMenu : HorseInventoryMenu over SimpleContainer(
	// AbstractMountInventoryMenu.getInventorySize(columns) = columns*3, :89-91);
	// screen = HorseInventoryScreen (:1302-1305) or NautilusInventoryScreen (:1306-1313).
	GMCScr.Kind = MC_SCR_MOUNT;
	GMCScr.ContainerId = ContainerId;
	GMCScr.MenuTypeId = -1; // not a MenuType screen — opened by 0x2B, never by OPEN_SCREEN
	GMCScr.Rows = 0;
	// Columns: vanilla getInventoryColumns is 0 for horse-like mounts without a chest grid
	// (ServerPlayer.java:1457), 3 llamas / 5 chest horses (Horse.java getInventoryColumns);
	// clamp guards the SetNum/modulo against a negative wire value.
	GMCScr.InventoryColumns = InventoryColumns > 0 ? InventoryColumns : 0;
	GMCScr.MountEntityId = EntityId;
	// instanceof AbstractNautilus branch (ClientPacketListener.java:1306; Nautilus.java:24 /
	// ZombieNautilus.java:37). The mount entity is synced (spawn precedes the mount packet);
	// unknown entity falls back to the horse menu like a missing nautilus check would.
	const FMCEntityRecord* Ent = GMCScr.Conn ? GMCScr.Conn->EntityStore.Find(EntityId) : nullptr;
	FString TypeName = Ent ? Ent->TypeName : FString(); TypeName.RemoveFromStart(TEXT("minecraft:"));
	GMCScr.bNautilus = (TypeName == TEXT("nautilus") || TypeName == TEXT("zombie_nautilus"));
	// Title = entity getDisplayName() (HorseInventoryScreen.java:18 / NautilusInventoryScreen.java:15);
	// the custom name, else the type's translated name.
	const FMCMetaValue* OwnName = Ent ? Ent->Metadata.Find(2) : nullptr; // Entity DATA_CUSTOM_NAME
	GMCScr.Title = OwnName && OwnName->Rich ? MCTextString(*OwnName->Rich) : MCLang(*(TEXT("entity.minecraft.") + TypeName));
	// stateId seeds from the last echoed value for this container (server initMenu broadcasts
	// full state right after 0x2B; AbstractContainerMenu ctor stateId=0).
	GMCScr.StateId = GMCScr.ContainersStateId.FindRef(ContainerId);
	GMCScr.LastSentStateId = -1;
	GMCScr.LastEchoedStateId = -1;
	// Menu half: saddle + body ArmorSlots (HorseInventoryMenu.java:22-41 /
	// NautilusInventoryMenu.java:17-30) + horse chest grid columns*3 (HorseInventoryMenu.java:43-48).
	const int32 MenuHalf = GMCScr.bNautilus ? 2 : 2 + GMCScr.InventoryColumns * 3;
	GMCScr.ChestSlots.SetNum(MenuHalf);
	for (FMCHudState::FSlot& S : GMCScr.ChestSlots) S = MCScrEmpty();
	// Mirror any cached wire state for this container id (0x13 seen before 0x2B).
	if (const TArray<FMCHudState::FSlot>* Cached = GMCScr.Containers.Find(ContainerId))
	{
		for (int32 i = 0; i < MenuHalf && i < Cached->Num(); ++i) GMCScr.ChestSlots[i] = (*Cached)[i];
	}
	GMCScr.Carried = GMCHudState.CarriedItem; // cursor persists across menus (menu.getCarried)
	UE_LOG(LogMCUnreal, Log, TEXT("MCScreen: open mount containerId=%d columns=%d entity=%d (%s) menuHalf=%d"),
		ContainerId, GMCScr.InventoryColumns, EntityId, *GMCScr.Title, MenuHalf);
}

// Q135: lectern (MenuType wire id 18, LecternMenu.java): the book view is a full-screen HUD screen
// (GMCHud.OpenLecternBook), not a container panel — GMCScr.Kind stays MC_SCR_CLOSED so
// UMCScreenWidget::NativePaint's early-out (MCScreenWidget.cpp:588) keeps it from painting a panel
// over the book. LecternMenu: 1 slot (book at slot 0, :29-35), 1 data slot (page, :36), no title bar.
static void MCScreen_OpenLectern(int32 ContainerId, int32 MenuTypeId, const FString& Title)
{
	GMCScr.Kind = MC_SCR_CLOSED;
	GMCScr.ContainerId = ContainerId;
	GMCScr.MenuTypeId = MenuTypeId;
	GMCScr.Rows = 0;
	GMCScr.Title = Title;
	GMCScr.StateId = GMCScr.ContainersStateId.FindRef(ContainerId); // same stateId seeding as the other opens (AbstractContainerMenu ctor :84)
	GMCScr.LastSentStateId = -1;
	GMCScr.LastEchoedStateId = -1;
	GMCScr.ChestSlots.SetNum(0); // the panel never draws; SyncLectern reads GMCScr.Containers directly
	GMCScr.Carried = GMCHudState.CarriedItem; // cursor persists across menus (menu.getCarried), as every other open
	GMCHud.CloseBook(); // setScreen replaces any open screen (Gui.java screen stack)
	GMCHud.OpenLecternBook(ContainerId);
	UE_LOG(LogMCUnreal, Log, TEXT("MCScreen: open lectern containerId=%d menuTypeId=%d title=\"%s\""),
		ContainerId, MenuTypeId, *Title);
}

void MCScreen_OpenMenu(int32 ContainerId, int32 MenuTypeId, const FString& Title)
{
	// MenuType.java
	// generic_3x3=6, crafter_3x3=7, jukebox=8, anvil=9, beacon=10, blast_furnace=11,
	// brewing_stand=12, crafting=13, enchantment=14, furnace=15, grindstone=16, hopper=17,
	// lectern=18, loom=19, merchant=20, shulker_box=21, smithing=22, smoker=23,
	// cartography_table=24, stonecutter=25.
	switch (MenuTypeId)
	{
	case 6:  MCScreen_OpenSimpleMenu(ContainerId, MenuTypeId, Title, MC_SCR_DISPENSER, 9, TEXT("Dispenser")); break;
	case 7:  MCScreen_OpenSimpleMenu(ContainerId, MenuTypeId, Title, MC_SCR_CRAFTER, 9, TEXT("Crafter")); break;
	case 9:  MCScreen_OpenSimpleMenu(ContainerId, MenuTypeId, Title, MC_SCR_ANVIL, 3, TEXT("Repair")); break;
	case 10: MCScreen_OpenSimpleMenu(ContainerId, MenuTypeId, Title, MC_SCR_BEACON, 1, TEXT("Beacon")); break;
	case 11: MCScreen_OpenSimpleMenu(ContainerId, MenuTypeId, Title, MC_SCR_BLAST_FURNACE, 3, TEXT("Blast Furnace")); break;
	case 12: MCScreen_OpenSimpleMenu(ContainerId, MenuTypeId, Title, MC_SCR_BREWING, 5, TEXT("Brewing Stand")); break;
	case 13: MCScreen_OpenSimpleMenu(ContainerId, MenuTypeId, Title, MC_SCR_CRAFTING, 10, TEXT("Crafting")); break;
	case 14: MCScreen_OpenSimpleMenu(ContainerId, MenuTypeId, Title, MC_SCR_ENCHANT, 2, TEXT("Enchant")); break;
	case 15: MCScreen_OpenSimpleMenu(ContainerId, MenuTypeId, Title, MC_SCR_FURNACE, 3, TEXT("Furnace")); break;
	case 16: MCScreen_OpenSimpleMenu(ContainerId, MenuTypeId, Title, MC_SCR_GRINDSTONE, 3, TEXT("Grindstone")); break;
	case 17: MCScreen_OpenSimpleMenu(ContainerId, MenuTypeId, Title, MC_SCR_HOPPER, 5, TEXT("Hopper")); break;
	case 18: MCScreen_OpenLectern(ContainerId, MenuTypeId, Title); break; // Q135: lectern -> full-screen book view (LecternScreen.java), no container panel
	case 19: MCScreen_OpenSimpleMenu(ContainerId, MenuTypeId, Title, MC_SCR_LOOM, 4, TEXT("Loom")); break;
	case 20: MCScreen_OpenSimpleMenu(ContainerId, MenuTypeId, Title, MC_SCR_MERCHANT, 3, TEXT("Trade")); break;
	case 21: MCScreen_OpenSimpleMenu(ContainerId, MenuTypeId, Title, MC_SCR_SHULKER, 27, TEXT("Shulker Box")); break;
	case 22: MCScreen_OpenSimpleMenu(ContainerId, MenuTypeId, Title, MC_SCR_SMITHING, 4, TEXT("Smithing Table")); break;
	case 23: MCScreen_OpenSimpleMenu(ContainerId, MenuTypeId, Title, MC_SCR_SMOKER, 3, TEXT("Smoker")); break;
	case 24: MCScreen_OpenSimpleMenu(ContainerId, MenuTypeId, Title, MC_SCR_CARTOGRAPHY, 3, TEXT("Cartography Table")); break;
	case 25: MCScreen_OpenSimpleMenu(ContainerId, MenuTypeId, Title, MC_SCR_STONECUTTER, 2, TEXT("Stonecutter")); break;
	default: MCScreen_OpenChest(ContainerId, MenuTypeId, Title); break;
	}
}

void MCScreen_Close(bool bSendPacket, UMCConnection* Conn)
{
	if (GMCScr.Kind == MC_SCR_CLOSED) return;
	const int32 WasKind = GMCScr.Kind;
	const int32 Cid = GMCScr.ContainerId;
	const FMCHudState::FSlot Carried = GMCScr.Carried;
	if (bSendPacket && Conn)
	{
		// ServerboundContainerClosePacket: containerId VarInt (m264 :14-45); vanilla
		// player.closeContainer (ServerPlayer.java:1493-1496) -> handleContainerClose
		// (ServerGamePacketListenerImpl.java:1976-1979). Server-side, carried is placed
		// back into the inventory (AbstractContainerMenu.removed -> dropOrPlaceInInventory).
		Conn->SendContainerClose(Cid);
		UE_LOG(LogMCUnreal, Log, TEXT("MCScreen: close containerId=%d sent (kind %d); carried %d x id %d -> server places it back in inventory (AbstractContainerMenu.removed)"),
			Cid, WasKind, Carried.Count, Carried.ItemId);
		if (Cid == 0) GMCHudState.CarriedItem = Carried;
	}
	GMCScr.Kind = MC_SCR_CLOSED; MCScreen_QuickCraftMenuReset();
	GMCScr.Carried = MCScrEmpty();
}

// CONT3: registry-id lookup by item name (no registry data client-side; scan is fine —
// called once per menu-button click).
static int32 MCScr_ItemIdByName(const TCHAR* Name)
{
	for (int32 i = 0; i < (int32)GItemCount; ++i)
		if (FString(UTF8_TO_TCHAR(GItemNames[i])) == Name) return i;
	return -1;
}

// Q103: the static GStonecutterRecipes[38] approximation is gone — the stonecutter recipe
// list now comes from the synced ClientboundUpdateRecipesPacket (FMCRecipeSync::StonecutterFor,
// ~ StonecutterMenu.setupRecipeList, StonecutterMenu.java:137-145). The MCScreen.h externs
// (GStonecutterRecipes/GStonecutterRecipeCount) have no remaining users.

// Q82: struct selection (MobEffect registry ids, -1 = null) -> GMCScr encoded fields
// (registry id + 1, 0 = none; BeaconMenu.encodeEffect BeaconMenu.java:128-130).
static void MCScr_BeaconWriteBack()
{
	GMCScr.BeaconPrimary = GMCScr.Beacon.Primary >= 0 ? GMCScr.Beacon.Primary + 1 : 0;
	GMCScr.BeaconSecondary = GMCScr.Beacon.Secondary >= 0 ? GMCScr.Beacon.Secondary + 1 : 0;
}

// CONT3 menu-button dispatch (encoded codes from MCScreen_HitTestSlot). Vanilla
// semantics per screen (m264 source cited inline). Returns after handling — menu
// buttons never run slot doClick.
void MCScreen_FillEnchant(FMCEnchantScreen& E, UMCConnection* Conn); // MCScreenWidget.cpp
static void MCScr_MenuButton(int32 Code, int32 Button, UMCConnection* Conn)
{
	if (Code <= -1100 && Code >= -1103)
	{
		// EnchantmentScreen buttons (EnchantmentScreen.java init :14+i*19, onPress ->
		// EnchantmentMenu.clickMenuButton m264 :1893-1913): lapis count >= id+1,
		// costs[id] > 0 (data slot id), item present, enough levels; with infinite
		// materials neither lapis nor levels. The same question as the drawn button's.
		const int32 Idx = -1100 - Code;
		const TMap<int32, int16>* Data = GMCScr.ContainerData.Find(GMCScr.ContainerId);
		const int32 Cost = Data ? Data->FindRef(Idx) : 0;
		FMCHudState::FSlot* ItemSlot = MCScreen_GetSlot(0);
		FMCHudState::FSlot* LapisSlot = MCScreen_GetSlot(1);
		const int32 Lapis = LapisSlot ? LapisSlot->Count : 0;
		FMCEnchantScreen Now; MCScreen_FillEnchant(Now, Conn);
		if (!ItemSlot || ItemSlot->Count <= 0 || !Now.CanPress(Idx))
		{
			UE_LOG(LogMCUnreal, Log, TEXT("MCScreen: enchant button %d rejected client-side (cost %d, lapis %d, item %d)"),
				Idx, Cost, Lapis, ItemSlot ? ItemSlot->Count : -1);
			return;
		}
		Conn->SendContainerButtonClick(GMCScr.ContainerId, Idx);
		UE_LOG(LogMCUnreal, Log, TEXT("MCScreen: enchant button %d sent (ServerboundContainerButtonClick)"), Idx);
		return;
	}
	if (Code <= -1200 && Code >= -1299)
	{
		// StonecutterScreen recipe buttons -> StonecutterMenu.clickMenuButton (m264
		// :111-122): already selected -> no packet; else client-predict data slot 0
		// = buttonId + ServerboundContainerButtonClick. Q103: Idx (index in the synced
		// recipe list for the current input, StonecutterFor) bounds-checked against
		// recipesForInput.size() (isValidRecipeIndex, StonecutterMenu.java:124-126).
		const int32 Idx = -1200 - Code;
		const FMCHudState::FSlot* ScInput = MCScreen_GetSlot(0); // SM:60 input slot
		const TArray<int32> ScList = FMCRecipeSync::StonecutterFor((ScInput != nullptr && ScInput->Count > 0) ? ScInput->ItemId : -1);
		if (Idx < 0 || Idx >= ScList.Num()) return;
		TMap<int32, int16>& Data = GMCScr.ContainerData.FindOrAdd(GMCScr.ContainerId);
		if (Data.Num() > 0 && Data.FindRef(0) == Idx) return;
		Data.FindOrAdd(0) = (int16)Idx; MCMenu_ButtonResult(); MCSoundManager::PlayUi(TEXT("ui.stonecutter.select_recipe"));
		Conn->SendContainerButtonClick(GMCScr.ContainerId, Idx);
		UE_LOG(LogMCUnreal, Log, TEXT("MCScreen: stonecutter recipe %d selected (data 0 predicted + button packet)"), Idx);
		return;
	}
	if (Code <= -1300 && Code >= -1399)
	{
		// LoomScreen pattern buttons -> LoomMenu.clickMenuButton (LoomMenu.java:125-133):
		// data slot 0 = buttonId + setupResultSlot + ServerboundContainerButtonClick.
		// Q103: Idx (index in the selectable pattern list) bounded by
		// selectablePatterns.size() (LoomMenu.java:126); the list is empty unless banner
		// AND dye are filled (LoomMenu.slotsChanged :153,191-195).
		const int32 Idx = -1300 - Code;
		FMCHudState::FSlot* LmBanner = MCScreen_GetSlot(0); // LM:64 banner slot
		FMCHudState::FSlot* LmDye = MCScreen_GetSlot(1);    // LM:70 dye slot
		FMCHudState::FSlot* LmPattern = MCScreen_GetSlot(2); // LM:76 pattern slot
		const int32 LmCount = (LmBanner != nullptr && LmBanner->Count > 0 && LmDye != nullptr && LmDye->Count > 0)
			? FMCRecipeSync::LoomPatternsFor((LmPattern != nullptr && LmPattern->Count > 0) ? LmPattern->ItemId : -1, LmPattern != nullptr && LmPattern->Count > 0 ? &LmPattern->Ext.Patch : nullptr).Num()
			: 0;
		if (Idx < 0 || Idx >= LmCount) return;
		GMCScr.ContainerData.FindOrAdd(GMCScr.ContainerId).FindOrAdd(0) = (int16)Idx; MCMenu_ButtonResult(); MCSoundManager::PlayUi(TEXT("ui.loom.select_pattern"));
		Conn->SendContainerButtonClick(GMCScr.ContainerId, Idx);
		UE_LOG(LogMCUnreal, Log, TEXT("MCScreen: loom pattern %d selected (data 0 predicted + button packet)"), Idx);
		return;
	}
	if (Code == -1401)
	{
		// BeaconScreen confirm (BeaconScreen.java :1290-1298): active when hasPayment &&
		// primary != null (FMCBeaconScreen::CanConfirm) -> Click latches ServerPrimary/
		// ServerSecondary, then SendSetBeacon + closeContainer. Wire encoding (BeaconMenu.
		// encodeEffect :128-130): null -> 0, else registry id + 1.
		MCScreen_FillBeacon();
		GMCScr.Beacon.Click(FMCBeaconScreen::EHit::Confirm, GMCScr.Beacon.Primary);
		if (GMCScr.Beacon.CanConfirm())
		{
			const auto BeaconEnc = [](int32 Effect) { return Effect >= 0 ? Effect + 1 : 0; };
			MCSoundManager::PlayUi();
			Conn->SendSetBeacon(BeaconEnc(GMCScr.Beacon.ServerPrimary), BeaconEnc(GMCScr.Beacon.ServerSecondary));
			UE_LOG(LogMCUnreal, Log, TEXT("MCScreen: beacon confirm sent (primary %d secondary %d) + close"),
				GMCScr.Beacon.ServerPrimary, GMCScr.Beacon.ServerSecondary);
			MCScreen_Close(true, Conn);
		}
		return;
	}
	if (Code == -1402) { MCSoundManager::PlayUi(); MCScreen_Close(true, Conn); return; } // beacon cancel: closeContainer
	if (Code == -1403)
	{
		// BeaconUpgradePowerButton onPress (BeaconScreen.java): isPrimary=false,
		// effect=primary -> secondary = primary; the hidden button carries the dummy SPEED
		// effect when no primary is chosen (BeaconScreen.java:95).
		MCScreen_FillBeacon();
		GMCScr.Beacon.Click(FMCBeaconScreen::EHit::Upgrade, GMCScr.Beacon.Primary >= 0 ? GMCScr.Beacon.Primary : 0);
		MCScr_BeaconWriteBack();
		MCSoundManager::PlayUi();
		UE_LOG(LogMCUnreal, Log, TEXT("MCScreen: beacon upgrade -> secondary %d (client-side)"), GMCScr.BeaconSecondary);
		return;
	}
	if (Code <= -1410 && Code >= -1416)
	{
		// BeaconPowerButton tier buttons (BeaconScreen.init :1180-1230): encoded effect
		// values (MobEffects registry id + 1): SPEED=1 HASTE=3 RESISTANCE=11 JUMP_BOOST=8
		// STRENGTH=5 REGENERATION=10. onPress (:1234-1247) -> FMCBeaconScreen::Click:
		// primary buttons (tiers 0-2, indices 0-4) set Primary (clearing Secondary when it
		// equals the effect); the REGENERATION button (index 5) is secondary.
		static const int32 Enc[] = { 1, 3, 11, 8, 5, 10 };
		const int32 C = -1410 - Code;
		if (C < 0 || C > 5) return;
		MCSoundManager::PlayUi();
		const int32 Effect = Enc[C] - 1; // registry id (encoded = registry id + 1)
		MCScreen_FillBeacon();
		GMCScr.Beacon.Click(C < 5 ? FMCBeaconScreen::EHit::Primary : FMCBeaconScreen::EHit::Secondary, Effect);
		MCScr_BeaconWriteBack();
		UE_LOG(LogMCUnreal, Log, TEXT("MCScreen: beacon tier button %d effect %d -> primary %d secondary %d (client-side)"),
			C, Enc[C], GMCScr.BeaconPrimary, GMCScr.BeaconSecondary);
		return;
	}
	if (Code <= -1500 && Code >= -1599)
	{
		// MerchantScreen trade rows -> MerchantScreen.selectTrade (m264 MerchantScreen.java):
		// selectedOfferIndex = index; setSelectionHint; tryMoveItems (old costA/costB back
		// to inventory — approximated below); SendSelectTrade(index).
		const int32 Idx = -1500 - Code;
		if (Idx < 0 || Idx >= GMCScr.MerchantOffers.Num()) return;
		GMCScr.MerchantSelected = Idx; MCSoundManager::PlayUi();
		GMCScr.Merchant.Selected = Idx; // Q82: struct mirror (selection highlight, MerchantScreen.java:1690-1695)
		// tryMoveItems (MerchantMenu.java:177-203): old costA/costB stacks back to inventory
		// 3..38 (moveItemStackTo(stack, 3, 39, true)); a failed move aborts the whole method (:181-183,190-192).
		for (int32 S = 0; S < 2; ++S)
		{
			FMCHudState::FSlot* Pay = MCScreen_GetSlot(S);
			if (Pay && Pay->Count > 0)
			{
				FMCHudState::FSlot Moved = *Pay;
				if (!MCMenu_MoveItemStackTo(Moved, 3, 39, true)) { MCMenu_SlotsChanged(); Conn->SendSelectTrade(Idx); return; }
				*Pay = Moved.Count > 0 ? Moved : MCScrEmpty(); // setItem(0/1, oldCost) keeps the leftover (:185,194)
			}
		}
		// Both payment slots empty -> auto fill from the inventory (MerchantMenu.java:197-201
		// + moveFromInventoryToPaymentSlot :205-222): slots 3..38 that pass the cost's test, until the payment stack is full.
		FMCHudState::FSlot* Pay0 = MCScreen_GetSlot(0);
		FMCHudState::FSlot* Pay1 = MCScreen_GetSlot(1);
		if (Pay0 && Pay1 && Pay0->Count <= 0 && Pay1->Count <= 0 && Idx < GMCScr.MerchantOffers.Num())
		{
			const FMCScrMerchantOffer& Offer = GMCScr.MerchantOffers[Idx];
			for (int32 S = 0; S < 2; ++S)
			{
				const FMCHudState::FSlot& Cost = S == 0 ? Offer.CostA : Offer.CostB;
				if (S == 1 && !Offer.bHasCostB) break; // costB.ifPresent (:200)
				FMCHudState::FSlot* Pay = (S == 0) ? Pay0 : Pay1;
				for (int32 Inv = 3; Inv < 39; ++Inv) // :206
				{
					FMCHudState::FSlot* InvSlot = MCScreen_GetSlot(Inv);
					if (!InvSlot || !MCMenu_CostTest(Cost, *InvSlot)) continue; // :207-208 cost.test
					const FMCHudState::FSlot Cur = Pay->Count > 0 ? *Pay : MCScrEmpty();
					if (Pay->Count > 0 && !MCMenu_SameItem(*InvSlot, *Pay)) continue; // isSameItemSameComponents (:210)
					const int32 MaxStack = MCMenu_MaxStack(*InvSlot);
					const int32 MoveCount = FMath::Min(MaxStack - Cur.Count, InvSlot->Count); // :211-212
					FMCHudState::FSlot NewPay = *InvSlot; // the new payment stack is the inventory item (:213)
					NewPay.Count = Cur.Count + MoveCount; // copyWithCount(cur + moveCount)
					InvSlot->Count -= MoveCount; // inventoryItem.shrink (:214)
					if (InvSlot->Count <= 0) *InvSlot = MCScrEmpty();
					*Pay = NewPay; // tradeContainer.setItem (:215)
					if (NewPay.Count >= MaxStack) break; // :216-218
				}
			}
		}
		MCMenu_SlotsChanged(); // MerchantContainer.updateSellItem
		Conn->SendSelectTrade(Idx);
		UE_LOG(LogMCUnreal, Log, TEXT("MCScreen: trade %d selected (ServerboundSelectTrade)"), Idx);
		return;
	}
	if (Code == -1600)
	{
		// AnvilScreen rename EditBox (AnvilScreen.java: onNameChanged -> when slot 0 has
		// an item, ServerboundRenameItem(text)). Keyboard focus is not modelled; the gate
		// drives mc.inv.rename and MCScreenWidget syncs it. Clicking the field sends the
		// current text — same packet vanilla sends on every keystroke.
		if (GMCScr.AnvilBox.bEditable) { GMCScr.AnvilBox.bFocused = true; GMCScr.AnvilBox.Click(GMCScr.CursorGuiX, false); }
		return;
	}
}

// ---- Q253: survival container quick-craft / double-click helpers (AbstractContainerScreen.java
// + AbstractContainerMenu.java), defined just above MCScreen_Click. ----
bool MCScr_IsBundleItem(int32 ItemId)
{
	// BundleMouseActions.java:25 matches = stack item in ItemTags.BUNDLES; all 17 bundle items
	// share the registry suffix (Generated/MCItemIcons.generated.h:2920-2936).
	return MCItemModels::NameOf(ItemId).EndsWith(TEXT("bundle"));
}

int32 MCScreen_QuickCraftPlaceCount(int32 SlotsSize, int32 Type, const FMCHudState::FSlot& Item)
{
	// getQuickCraftPlaceCount (AbstractContainerMenu.java:746-753): type 0 = Mth.floor(count/size)
	// (float division, truncated), 1 = 1, 2 = the item's own max stack size.
	switch (Type)
	{
	case 0: return SlotsSize > 0 ? FMath::TruncToInt((float)Item.Count / (float)SlotsSize) : Item.Count;
	case 1: return 1;
	case 2: return MCMenu_MaxStack(Item);
	default: return Item.Count;
	}
}

bool MCScreen_CanItemQuickReplace(int32 SlotIdx, const FMCHudState::FSlot& Item, bool bIgnoreSize)
{
	// canItemQuickReplace (AbstractContainerMenu.java:739-744): empty slot -> true; same item ->
	// slot count + (ignoreSize ? 0 : item count) <= the item's max stack size.
	FMCHudState::FSlot* Slot = MCScreen_GetSlot(SlotIdx);
	if (!Slot || Slot->Count <= 0) return true;
	return MCMenu_SameItem(Item, *Slot) && Slot->Count + (bIgnoreSize ? 0 : Item.Count) <= MCMenu_MaxStack(Item);
}

void MCScreen_QuickCraftMenuReset()
{
	// resetQuickCraft (AbstractContainerMenu.java:734-737)
	GMCScr.QuickCraftMenuStatus = 0;
	GMCScr.QuickCraftMenuSlots.Reset();
}

void MCScreen_QuickCraftSetup(bool bCharitable, bool bGreedy, bool bCloning, int32 Button)
{
	// setupQuickCrafting (AbstractContainerScreen.java:389-400): start a drag-spread; no packet is
	// sent here — the QUICK_CRAFT packets go out on release (quickCraftToSlots :701-712).
	GMCScr.bQuickCrafting = true;
	GMCScr.QuickCraftingButton = Button;
	GMCScr.QuickCraftSlots.Reset();
	if (bGreedy) GMCScr.QuickCraftingType = 1;        // right mouse (:393-394)
	else if (bCloning) GMCScr.QuickCraftingType = 2; // keyPickItem + infinite materials (:395-396)
	else if (bCharitable) GMCScr.QuickCraftingType = 0; // left mouse (:397-398)
}

bool MCScreen_QuickCraftDragAdd(int32 SlotIdx)
{
	// mouseDragged (AbstractContainerScreen.java:438-447) + shouldAddSlotToQuickCraft (:691-698).
	if (!GMCScr.bQuickCrafting || GMCScr.Carried.Count <= 0) return false;
	if (GMCScr.Carried.Count <= GMCScr.QuickCraftSlots.Num() && GMCScr.QuickCraftingType != 2) return false; // :694
	if (!MCScreen_CanItemQuickReplace(SlotIdx, GMCScr.Carried, true)) return false; // :695
	if (!MCMenu_MayPlace(SlotIdx, GMCScr.Carried)) return false; // slot.mayPlace(carried)
	if (GMCScr.QuickCraftSlots.Contains(SlotIdx)) return false; // quickCraftSlots is a Set (:441 add returns false)
	GMCScr.QuickCraftSlots.Add(SlotIdx);
	MCScreen_QuickCraftRecalc(); // recalculateQuickCraftRemaining (:442)
	return true;
}

void MCScreen_QuickCraftRecalc()
{
	// recalculateQuickCraftRemaining (AbstractContainerScreen.java:290-308) — preview number only.
	if (GMCScr.Carried.Count <= 0 || !GMCScr.bQuickCrafting) return;
	if (GMCScr.QuickCraftingType == 2) { GMCScr.QuickCraftRemaining = MCMenu_MaxStack(GMCScr.Carried); return; } // :293-294 clone: full max
	int32 Rem = GMCScr.Carried.Count; // :296
	for (int32 Idx : GMCScr.QuickCraftSlots)
	{
		FMCHudState::FSlot* Slot = MCScreen_GetSlot(Idx);
		const int32 Carry = (Slot && Slot->Count > 0) ? Slot->Count : 0; // :300-301
		const int32 MaxS = MCMenu_SlotMax(Idx, GMCScr.Carried); // :302
		const int32 NewCount = FMath::Min(MCScreen_QuickCraftPlaceCount(GMCScr.QuickCraftSlots.Num(), GMCScr.QuickCraftingType, GMCScr.Carried) + Carry, MaxS); // :303
		Rem -= NewCount - Carry; // :304
	}
	GMCScr.QuickCraftRemaining = Rem;
}

void MCScreen_QuickCraftToSlots(UMCConnection* Conn)
{
	// quickCraftToSlots (AbstractContainerScreen.java:701-712): header-0 packet, one header-1 packet
	// per dragged slot, header-2 packet; getQuickcraftMask(header, type) = header | type << 2
	// (AbstractContainerMenu.java:722-724), carried in Button. Each MCScreen_Click sends its own
	// ServerboundContainerClickPacket, like vanilla slotClicked -> handleContainerInput per slot.
	const int32 Type = GMCScr.QuickCraftingType;
	const int32 Mask0 = (0 & 3) | ((Type & 3) << 2);
	const int32 Mask1 = (1 & 3) | ((Type & 3) << 2);
	const int32 Mask2 = (2 & 3) | ((Type & 3) << 2);
	MCScreen_Click(-999, Mask0, 5, Conn);
	for (int32 Idx : GMCScr.QuickCraftSlots) MCScreen_Click(Idx, Mask1, 5, Conn);
	MCScreen_Click(-999, Mask2, 5, Conn);
	GMCScr.QuickCraftSlots.Reset(); // :711
}

bool MCScreen_HandleDoublePress(int32 SlotIdx, bool bDouble, bool bShift, int32 Button, UMCConnection* Conn)
{
	// handleDoublePress (AbstractContainerScreen.java:489-512). SlotIdx < 0 = no slot widget.
	if (SlotIdx < 0 || !bDouble || Button != 0) return false; // :490 slotWidget != null && isDoublePress && button == 0
	if (!MCMenu_CanTakeForPickAll(SlotIdx)) return false;  // canTakeItemForPickAll(EMPTY, slot) (:490)
	if (!bShift)
	{
		MCScreen_Click(SlotIdx, 0, 6, Conn); // PICKUP_ALL — collect all matching (:492-493)
	}
	else if (GMCScr.LastQuickMoved.Count > 0) // :494 lastQuickMoved non-empty
	{
		// :495-505: shift double-press QUICK_MOVE-loops every slot holding the last quick-moved item.
		const int32 MenuHalf = MCScreen_MenuHalfCount(); // -1 for the inventory screen (single container)
		const int32 N = MCScreen_SlotCount();
		const bool bSrcChest = MenuHalf > 0 && SlotIdx < MenuHalf; // target.container == clicked slot's container (:500)
		for (int32 i = 0; i < N; ++i)
		{
			FMCHudState::FSlot* Tgt = MCScreen_GetSlot(i);
			if (!Tgt || Tgt->Count <= 0) continue; // target.hasItem() (:499)
			if (MenuHalf > 0 && (i < MenuHalf) != bSrcChest) continue; // container match (:500)
			if (!MCScreen_CanItemQuickReplace(i, GMCScr.LastQuickMoved, true)) continue; // :501
			MCScreen_Click(i, 0, 1, Conn); // QUICK_MOVE (:502)
		}
	}
	return true;
}

void MCScreen_Click(int32 SlotNum, int32 Button, int32 Input, UMCConnection* Conn)
{
	if (GMCScr.Kind == MC_SCR_CLOSED || !Conn) return;
	if (Input != 2 && Input != 4) GMCScr.AnvilBox.bFocused = false; // the clicked slot takes the focus; a click in the box gives it back

	// ---- Q133: recipe book (AbstractRecipeBookScreen.java) — before the -1100 dispatch since
	// -1700/-1800 sort below it. ARBS.mouseClicked :156-165: the book consumes every click while
	// a book screen is open (overlay / magnifier / widgets / narrow consume; outside-bg-and-book
	// falls through to the slot logic below with the shifted leftPos).
	if (MCScreen_HasBook(GMCScr.Kind))
	{
		GMCScr.Book.SearchBox.bFocused = false; // the clicked widget takes the focus; a click in the box gives it back
		// keyRepeatRecipeOrTrade is the R key (Options.java:666, scancode 21), so no mouse button repeats; NativeTick polls the key.
		// ARBS.slotClicked :184-187 -> RBC.slotClicked :275-283: a crafting-slot click clears
		// lastPlacedRecipe + ghostSlots. isCraftingSlot: furnace family slots 0/1/2 (FRBC:34-38),
		// inventory result 0 + grid 1-4, crafting table result 0 + grid 1-9 (CRBC:40-42).
		if (SlotNum >= 0)
		{
			const bool bCraft = (GMCScr.Kind == MC_SCR_FURNACE || GMCScr.Kind == MC_SCR_BLAST_FURNACE || GMCScr.Kind == MC_SCR_SMOKER)
				? (SlotNum <= 2) : (GMCScr.Kind == MC_SCR_INVENTORY ? (SlotNum <= 4) : (SlotNum <= 9));
			if (bCraft) { GMCScr.Book.LastPlacedRecipe = -1; GMCScr.Book.Ghosts.Reset(); }
		}
		if (SlotNum == -1700)
		{
			// Q133 narrow + visible: the whole widget pass is skipped (ARBS:81-85) so the button
			// is not even drawn, and mouseClicked :163 consumes every click — the button is dead.
			if (GMCScr.LastGuiW < 379 && GMCScr.Book.bOpen) return;
			// Toggle button (ARBS.initButton :45-59): press -> toggleVisibility (RBC:224-226)
			// -> setVisible :233-245 (book.setOpen :239 + sendUpdateSettings :244).
			const bool bNew = !GMCScr.Book.bOpen;
			GMCScr.Book.SetOpen(bNew);
			const bool bFiltering = GMCScr.Book.FilteringNow() != 0;
			MCScreen_SetBookSetting(GMCScr.Book.BookType, bNew, bFiltering);
			MCScr_SendBookSettings(Conn, GMCScr.Book.BookType, bNew, bFiltering);
			MCSoundManager::PlayUi(TEXT("ui.button.click"), 1.0f); // widget click: AbstractWidget.mouseClicked :130 -> playDownSound -> forUI (AbstractWidget.java:177-183), Ui source, vol 0.25 (PlayUi default)
			return;
		}
		if (SlotNum == -1800)
		{
			// RBC.mouseClicked :441-468 (overlay first, magnifier focus, then ACS widget
			// dispatch: recipe buttons / tabs / search box / filter / page arrows).
			if (GMCPlayer.bSpectator) return; // RBC:442
			const FMCRecipeBookPanel::EClick Res = GMCScr.Book.Click((int32)GMCScr.CursorGuiX, (int32)GMCScr.CursorGuiY, Button == 1);
			if (Res == FMCRecipeBookPanel::EClick::PlaceRecipe)
			{
				// RBC.tryPlaceRecipe :475-486: gameMode.handlePlaceRecipe(containerId, recipe,
				// useMaxItems) -> ServerboundPlaceRecipePacket (GameProtocols.java:108 id 39 = 0x27):
				// VarInt containerId + VarInt RecipeDisplayId + bool useMaxItems. useMaxItems =
				// shift at click time (RecipeButton.java:55 RecipeButton.java:55-57
				// GMCScr.bShift, MCUnrealPlayerController.cpp:1216).
				FMCWriter W;
				W.WriteVarInt(GMCScr.ContainerId);
				W.WriteVarInt(GMCScr.Book.ClickedRecipe);
				W.WriteBool(Input == 1);
				Conn->SendPlayPacket(0x27, W.Data);
				if (!GMCScr.Book.bOpen) // narrow place closes the book (RBC:482-484 -> setVisible -> :244)
				{
					const bool bFiltering = GMCScr.Book.FilteringNow() != 0;
					MCScreen_SetBookSetting(GMCScr.Book.BookType, false, bFiltering);
					MCScr_SendBookSettings(Conn, GMCScr.Book.BookType, false, bFiltering);
				}
			}
			else if (Res == FMCRecipeBookPanel::EClick::ToggleFilter)
			{
				// Filter button onPress (RBC:164-172): toggleFiltering (:516-520 local override)
				// + sendUpdateSettings (:627-634). The panel already flipped FilterOverride.
				const bool bFiltering = GMCScr.Book.FilteringNow() != 0;
				MCScreen_SetBookSetting(GMCScr.Book.BookType, GMCScr.Book.bOpen, bFiltering);
				MCScr_SendBookSettings(Conn, GMCScr.Book.BookType, GMCScr.Book.bOpen, bFiltering);
			}
			return; // ARBS:159-161: RBC.mouseClicked true -> consumed
		}
		// Q133 ARBS:163 — narrow + visible book: super.mouseClicked is never reached, so this
		// click is consumed whole (slots, hotbar, outside-bg -999, everything).
		if (GMCScr.LastGuiW < 379 && GMCScr.Book.bOpen) return;
	}

	// CONT3 menu buttons (encoded negative codes) take priority over slot logic.
	if (SlotNum <= -1100)
	{
		MCScr_MenuButton(SlotNum, Button, Conn);
		return;
	}

	// Q254 gap6: BundleMouseActions.java:54-58 onSlotClicked — QUICK_MOVE or SWAP on a bundle
	// unselects its preselected item (:68-70 -> :60-66: local BundleItem.toggleSelectedItem(-1)
	// + ServerboundSelectBundleItemPacket, GameProtocols.java:66 id 3 = 0x03; body VarInt slotId +
	// VarInt index, ServerboundSelectBundleItemPacket.java:20-23). Runs before the click packet:
	// ACS.slotClicked :539 slotWidget.clickSlot precedes :545 handleContainerInput.
	if ((Input == 1 || Input == 2) && SlotNum >= 0)
	{
		if (FMCHudState::FSlot* BSlot = MCScreen_GetSlot(SlotNum); BSlot && BSlot->Count > 0 && MCScr_IsBundleItem(BSlot->ItemId))
		{
			BSlot->Ext.BundleSelected = -1; // BundleContents.Mutable.toggleSelectedItem (:254-256): -1 always clears
			FMCWriter W; W.WriteVarInt(SlotNum); W.WriteVarInt(-1);
			Conn->SendPlayPacket(0x03, W.Data);
		}
	}

	const int32 N = MCScreen_SlotCount();
	TArray<FMCHudState::FSlot> Before;
	Before.SetNum(N);
	for (int32 i = 0; i < N; ++i)
	{
		FMCHudState::FSlot* S = MCScreen_GetSlot(i);
		Before[i] = S ? *S : MCScrEmpty();
	}
	const int32 PrevCarriedCount = GMCScr.Carried.Count;

	// CONT3 crafter slot-state toggle (CrafterScreen.slotClicked m264 :2380-2400 +
	// CrafterMenu.setSlotState): runs BEFORE doClick, empty grid slot only. PICKUP on a
	// disabled slot -> enable; PICKUP on an enabled slot with an empty cursor -> disable;
	// SWAP on a disabled slot with a non-empty hotbar slot -> enable. Client prediction:
	// data slot = enabled ? 0 : 1 + ServerboundContainerSlotStateChanged (0x14). The
	// normal click packet is still sent below (super.slotClicked runs doClick anyway).
	if (GMCScr.Kind == MC_SCR_CRAFTER && SlotNum >= 0 && SlotNum <= 8 && (Input == 0 || Input == 2))
	{
		FMCHudState::FSlot* Slot = MCScreen_GetSlot(SlotNum);
		if (Slot && Slot->Count <= 0)
		{
			const int32 Cur = GMCScr.ContainerData.FindRef(GMCScr.ContainerId).FindRef(SlotNum);
			const bool bDisabled = (Cur == 1);
			int32 NewState = -1; // -1 no toggle, 0 enable, 1 disable
			if (Input == 0)
			{
				if (bDisabled) NewState = 0;
				else if (GMCScr.Carried.Count <= 0) NewState = 1;
			}
			else if (bDisabled && ((Button >= 0 && Button < 9 && GMCHudState.Inventory[36 + Button].Count > 0) || (Button == 40 && GMCHudState.Inventory[45].Count > 0))) // 40 = the off hand
				NewState = 0;
			if (NewState >= 0)
			{
				GMCScr.ContainerData.FindOrAdd(GMCScr.ContainerId).FindOrAdd(SlotNum) = (int16)NewState;
				Conn->SendContainerSlotStateChanged(SlotNum, GMCScr.ContainerId, NewState == 0); MCSoundManager::PlayPlayer(TEXT("ui.button.click"), 0.4f, NewState == 0 ? 1.0f : 0.75f); // CrafterScreen.updateSlotState: player.playSound(UI_BUTTON_CLICK, 0.4F, enabled ? 1.0F : 0.75F) (CrafterScreen.java:84-88) — Players source, not forUI
				UE_LOG(LogMCUnreal, Log, TEXT("MCScreen: crafter slot %d -> %s (data prediction + 0x14)"),
					SlotNum, NewState == 0 ? TEXT("enabled") : TEXT("disabled"));
			}
		}
	}

	// slotClicked (AbstractContainerScreen.java:540-542): updateLastQuickMoved runs before the click; :548-550 copies the clicked slot's item or EMPTY.
	if (Input == 1 && SlotNum >= 0) { const FMCHudState::FSlot* From = MCScreen_GetSlot(SlotNum); GMCScr.LastQuickMoved = From && From->Count > 0 ? *From : MCScrEmpty(); }
	MCMenu_DoClick(SlotNum, Button, Input, Conn); // AbstractContainerMenu.clicked; the packet follows in every case (:481-486)

	// changedSlots diff (MultiPlayerGameMode.handleContainerInput :456-489): snapshot ->
	// clicked() local sim -> diff -> (slot idx -> HashedStack of the NEW item).
	TArray<TPair<int32, FMCHudState::FSlot>> Changed;
	for (int32 i = 0; i < N; ++i)
	{
		FMCHudState::FSlot* S = MCScreen_GetSlot(i);
		const FMCHudState::FSlot After = S ? *S : MCScrEmpty();
		if (!MCMenu_Matches(Before[i], After)) Changed.Add(MakeTuple(i, After));
	}

	GMCScr.LastSentStateId = GMCScr.StateId; // client sends menu.getStateId() — NO increment (:481-486)
	Conn->SendContainerClick(GMCScr.ContainerId, GMCScr.StateId, SlotNum, (int8)Button, Input, Changed, GMCScr.Carried);

	FString ChangedStr;
	for (const TPair<int32, FMCHudState::FSlot>& P : Changed)
	{
		if (ChangedStr.Len() > 0) ChangedStr += TEXT(",");
		ChangedStr += FString::Printf(TEXT("%d:%dx%d"), P.Key, P.Value.Count, P.Value.ItemId);
	}
	UE_LOG(LogMCUnreal, Log, TEXT("MCScreen: click cid=%d stateId=%d(slotSent) slot=%d button=%d input=%d changed=[%s] carried=%dx%d (pre-click carried %d)"),
		GMCScr.ContainerId, GMCScr.StateId, SlotNum, Button, Input, *ChangedStr, GMCScr.Carried.Count, GMCScr.Carried.ItemId, PrevCarriedCount);
}

int32 MCScreen_HitTestSlot(int32& OutSlotX, int32& OutSlotY)
{
	OutSlotX = 0; OutSlotY = 0;
	if (GMCScr.Kind == MC_SCR_CLOSED) return -1000;
	const int32 N = MCScreen_SlotCount();
	// Background size: inventory bg 176x166 (InventoryScreen.java:73-79); chest
	// generic_54 top 176x(rows*18+17) + bottom 176x96 -> imgH = 114 + rows*18
	// (ContainerScreen.java:16,imageHeight; generic_54.png split at y=126).
	// CONT3 per-screen bg sizes (m264 screens): beacon 230x219 (BeaconScreen),
	// merchant 276x166 (villager.png crop, MerchantScreen), hopper 176x133
	// (HopperScreen), shulker 176x167 (ShulkerBoxScreen); everything else 176x166.
	int32 ImgW = 176, ImgH = 166;
	switch (GMCScr.Kind)
	{
	case MC_SCR_CHEST:    ImgH = 114 + GMCScr.Rows * 18; break;
	case MC_SCR_BEACON:   ImgW = 230; ImgH = 219; break;
	case MC_SCR_MERCHANT: ImgW = 276; break;
	case MC_SCR_HOPPER:   ImgH = 133; break;
	case MC_SCR_SHULKER:  ImgH = 167; break;
	default: break;
	}
	int32 Left = (GMCScr.LastGuiW - ImgW) / 2;  // AbstractContainerScreen.java:92,:118-119
	const int32 Top = (GMCScr.LastGuiH - ImgH) / 2;
	const float CX = GMCScr.CursorGuiX, CY = GMCScr.CursorGuiY;

	// Q133: recipe book hit codes (the 5 AbstractRecipeBookScreen kinds). Widgets take
	// priority (ARBS.initButton :47-56 addWidget(book) + toggle button; ACS.mouseClicked
	// :338-371 dispatches widgets before the slot/-999 logic).
	if (MCScreen_HasBook(GMCScr.Kind))
	{
		const bool bNarrow = GMCScr.LastGuiW < 379; // RBC:134 widthTooNarrow = screenWidth < 379
		if (GMCScr.Book.bOpen && !bNarrow)
			Left = 177 + (GMCScr.LastGuiW - ImgW - 200) / 2; // ARBS.updateScreenPositions :67-68
		int32 BtnX = 0, BtnY = 0;
		MCScreen_BookButtonPos(GMCScr.Kind, Left, GMCScr.LastGuiH, BtnX, BtnY);
		// Toggle button 20x18 (ARBS:216) — always present, closes over slots and bg.
		if (CX >= (float)BtnX && CX < (float)(BtnX + 20) && CY >= (float)BtnY && CY < (float)(BtnY + 18))
		{ OutSlotX = BtnX - Left; OutSlotY = BtnY - Top; return -1700; }
		if (GMCScr.Book.bOpen)
		{
			// Book panel rect (Left-147..Left, RBC.hasClickedOutside :528) + tab strip
			// (PanelX-30..PanelX, RBC:529 tabBar.isMouseOver; tabs 35x27 at PanelX-30,
			// PanelY+3+T*27, panel Click :547-551). Narrow: the panel centers over the bg
			// (PanelX = (GuiW-147)/2, RBC:147) — its rect consumes; everything else still
			// returns slot codes here but Click consumes them all (ARBS:163 narrow+visible).
			const bool bOnBook = CX > (float)(Left - 147) && CX < (float)Left && CY > (float)Top && CY < (float)(Top + 166);
			const bool bOnTab = CX >= (float)(GMCScr.Book.PanelX - 30) && CX < (float)GMCScr.Book.PanelX
				&& CY >= (float)GMCScr.Book.PanelY && CY < (float)(GMCScr.Book.PanelY + 166);
			const bool bOnPanel = bNarrow
				? (CX >= (float)GMCScr.Book.PanelX && CX < (float)(GMCScr.Book.PanelX + 147)
					&& CY >= (float)GMCScr.Book.PanelY && CY < (float)(GMCScr.Book.PanelY + 166))
				: false;
			if (bOnBook || bOnTab || bOnPanel)
			{ OutSlotX = GMCScr.Book.PanelX - Left; OutSlotY = GMCScr.Book.PanelY - Top; return -1800; }
			// Else: shifted-bg slot tests below (ARBS:178-181 AND semantics — outside bg AND
			// outside book/tab still reaches the -999/-1000 paths).
		}
	}

	if (CX < Left || CY < Top || CX >= Left + ImgW || CY >= Top + ImgH)
	{
		OutSlotX = Left; OutSlotY = Top;
		return -1000; // outside background entirely -> click routes to slotIndex -999
	}

	// CONT3 menu buttons (never overlap slot rects) take priority over slots.
	auto bHover = [&](int32 X, int32 Y, int32 W, int32 H)
	{
		return CX >= (float)(Left + X) && CX < (float)(Left + X + W)
			&& CY >= (float)(Top + Y) && CY < (float)(Top + Y + H);
	};
	switch (GMCScr.Kind)
	{
	case MC_SCR_ENCHANT:
		// Q78: routed through FMCEnchantScreen::ButtonAt (MCEnchantScreen.cpp:64-73;
		// ES:74 buttons at left+60, top+14+i*19, 108x19); encoded code unchanged (-1100 - i).
		{
			const int32 Btn = GMCScr.Enchant.ButtonAt(Left, Top, CX, CY);
			if (Btn >= 0)
			{ OutSlotX = 60; OutSlotY = 14 + Btn * 19; return -1100 - Btn; }
		}
		break;
	case MC_SCR_STONECUTTER:
	{
		// Q80: routed through FMCStonecutterScreen::Hit (MCStonecutterScreen.cpp:48-58; SS:95-97
		// 16x18 buttons, area left+52 top+15, cell y = areaY - (int)scrollAmount + row*18). Hit
		// returns -1 for the already-selected recipe (clickMenuButton false, SM:111-114) —
		// MCScr_MenuButton skips those anyway. OutSlotY = the drawn (visible) cell.
		const int32 Btn = GMCScr.Stonecutter.Hit(Left, Top, (int32)CX, (int32)CY);
		if (Btn >= 0)
		{ OutSlotX = 52 + (Btn % 4) * 16; OutSlotY = 15 + (Btn / 4) * 18 - (int32)GMCScr.Stonecutter.ScrollAmount; return -1200 - Btn; }
		break;
	}
	case MC_SCR_LOOM:
	{
		// Q80: routed through FMCLoomScreen::Hit (MCLoomScreen.cpp:56-66; LS:174-176 14x14 pattern
		// buttons, area left+60 top+13). 32 patterns in tag order — PatternSprites is filled lazily
		// by the widget paint pass, so Hit sees the full list whenever a screen is painted.
		const int32 Btn = GMCScr.Loom.Hit(Left, Top, (int32)CX, (int32)CY);
		if (Btn >= 0)
		{ OutSlotX = 60 + (Btn % 4) * 14; OutSlotY = 13 + (Btn / 4) * 14 - (int32)GMCScr.Loom.ScrollAmount; return -1300 - Btn; }
		break;
	}
	case MC_SCR_BEACON:
	{
		// Q82: routed through FMCBeaconScreen::Hit (MCBeaconScreen.cpp; BeaconScreen.java init
		// :1180-1230 — tier buttons 22x22 at the MCBeaconBtnX/Y positions, upgrade (168,47),
		// confirm (164,107), cancel (190,107); tier < levels gate + CanConfirm inside Hit).
		// Encoded codes unchanged: tier button i -> -1410 - i (button order SPEED HASTE
		// RESISTANCE JUMP STRENGTH REGEN, m264 BeaconBlockEntity.java:54-59), upgrade -1403,
		// confirm -1401, cancel -1402.
		MCScreen_FillBeacon();
		static const int32 BtnX[] = { 53, 77, 53, 77, 65, 144 };
		static const int32 BtnY[] = { 22, 22, 47, 47, 72, 47 };
		static const int32 BtnEnc[] = { 1, 3, 11, 8, 5, 10 }; // encoded effect = registry id + 1
		int32 Eff = -1;
		const FMCBeaconScreen::EHit H = GMCScr.Beacon.Hit(Left, Top, (double)CX, (double)CY, Eff);
		if (H == FMCBeaconScreen::EHit::None) break;
		if (H == FMCBeaconScreen::EHit::Primary || H == FMCBeaconScreen::EHit::Secondary)
		{
			for (int32 i = 0; i < 6; ++i)
				if (BtnEnc[i] == Eff + 1)
				{ OutSlotX = BtnX[i]; OutSlotY = BtnY[i]; return -1410 - i; }
			break;
		}
		if (H == FMCBeaconScreen::EHit::Upgrade) { OutSlotX = 168; OutSlotY = 47; return -1403; }
		if (H == FMCBeaconScreen::EHit::Confirm) { OutSlotX = 164; OutSlotY = 107; return -1401; }
		OutSlotX = 190; OutSlotY = 107; return -1402;
	}
	case MC_SCR_MERCHANT:
	{
		// Q82: routed through FMCMerchantScreen::TradeAt (MCMerchantScreen.cpp; selectTrade
		// MerchantScreen.java:106-112 — trade buttons 88x20 at left+5, top+18, pitch 20,
		// scroll offset subtracted).
		MCScreen_FillMerchant();
		const int32 T = GMCScr.Merchant.TradeAt((int32)CX, (int32)CY, Left, Top);
		if (T >= 0)
		{ OutSlotX = 5; OutSlotY = 18 - GMCScr.Merchant.ScrollOff + T * 20; return -1500 - T; }
		break;
	}
	case MC_SCR_ANVIL:
		// AnvilScreen rename EditBox bg (left+59, top+20) 110x16; visible/clickable
		// when slot 0 has an item.
		{
			FMCHudState::FSlot* S0 = MCScreen_GetSlot(0);
			if (S0 && S0->Count > 0 && bHover(59, 20, 110, 16))
			{ OutSlotX = 59; OutSlotY = 20; return -1600; }
		}
		break;
	default: break;
	}

	// Slot hover: SlotWidget rect = (slot.x+leftPos-1, slot.y+topPos-1, 18, 18)
	// (SlotWidget.java:47); isHovering with 1px slop (AbstractContainerScreen.java:527-533:
	// xm >= left-1 && xm < left+w+1) -> hit band [Left+X-2, Left+X+18).
	for (int32 i = 0; i < N; ++i)
	{
		int32 X, Y;
		if (!MCScreen_SlotGeom(i, X, Y)) continue;
		const float RX = (float)(Left + X), RY = (float)(Top + Y);
		if (CX >= RX - 2.f && CX < RX + 18.f && CY >= RY - 2.f && CY < RY + 18.f)
		{
			OutSlotX = X; OutSlotY = Y;
			return i;
		}
	}
	OutSlotX = Left; OutSlotY = Top;
	return -999; // inside the background, not on a slot (AbstractContainerScreen.java:433-435)
}

void MCAnvil_NameChanged()
{
	const FMCHudState::FSlot* S0 = MCScreen_GetSlot(0); if (!S0 || S0->Count <= 0 || !GMCScr.Conn) return;
	FString Name = GMCScr.AnvilBox.Value; if (S0->CustomName.IsEmpty() && Name == MCLang_ItemName(S0->ItemId)) Name.Reset(); // :66-68 the own name of the item is no new name
	if (Name.Len() > 50 || (GMCScr.bAnvilNamed && Name.Equals(GMCScr.AnvilRenameText, ESearchCase::CaseSensitive))) return; // AnvilMenu.setItemName (:279-301)
	GMCScr.AnvilRenameText = Name; GMCScr.bAnvilNamed = true; MCMenu_AnvilNamed(); GMCScr.Conn->SendRenameItem(Name);
}

void MCAnvil_Tick()
{
	const FMCHudState::FSlot* S0 = MCScreen_GetSlot(0); const bool bHas = S0 && S0->Count > 0; FMCEditBox& B = GMCScr.AnvilBox;
	const FString Seen = bHas ? FString::Printf(TEXT("%d %d %d "), S0->ItemId, S0->Count, S0->Damage) + S0->CustomName : FString(); if (Seen == GMCScr.AnvilSlotSeen) return;
	GMCScr.AnvilSlotSeen = Seen; B.MaxLength = 50; B.bBordered = false; B.Value = bHas ? (S0->CustomName.IsEmpty() ? MCLang_ItemName(S0->ItemId) : MCTextString(MCRichText_FromLegacy(S0->CustomName, FMCTextRun()))) : FString();
	B.Cursor = B.Highlight = B.Value.Len(); B.DisplayPos = 0; B.bEditable = bHas; if (!bHas) B.bFocused = false; else if (!GMCScr.bKbFocus) B.bFocused = true; // :132-134 only after the mouse
	MCAnvil_NameChanged(); // setValue calls the responder
}
