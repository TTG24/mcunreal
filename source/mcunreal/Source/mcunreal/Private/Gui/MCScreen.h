// MCScreen.h — P5INV: container screen state + vanilla click simulation.
//
// Screen models (m264/net/minecraft/world/inventory/):
//   Survival inventory: InventoryMenu.java — CONTAINER_ID = 0 (:16), 46 slots:
//     0 craft result (154,28) :54; 1-4 craft grid (98,18)+(c*18,r*18) :55 +
//     AbstractCraftingMenu.java:29-35; 5-8 armor (39-i, 8+i*18) :57-61;
//     9-35 main (8+x*18, 84+y*18) :63; 36-44 hotbar (8+x*18, 142) top+58
//     (AbstractContainerMenu.java:88-93); 45 offhand (77,62) :64.
//     The inventory menu exists client-side without a server OPEN_SCREEN packet — the
//     server's player starts with containerMenu = InventoryMenu(containerId 0)
//     (ServerPlayer.java ctor); E simply reveals it. Clicks on container 0 are accepted
//     by ServerGamePacketListenerImpl.handleContainerClick (:1982-2013) directly.
//   Chest: ChestMenu.java — menu slots 0..rows*9-1 = chest grid (8+x*18, 18+y*18)
//     :56,:61-67 (addChestGrid), then addStandardInventorySlots(inventory, 8,
//     18 + rows*18 + 13) :57-58 -> 36 player slots (27 main = inv 9..35, 9 hotbar =
//     inv 36..44; NO offhand in chest menus). Container id is server-assigned
//     (incrementing per open chest), reported by ClientboundOpenScreenPacket (0x3D).
//
// Click wire: ServerboundContainerClickPacket (m264 :14-45): containerId VarInt,
//   stateId VarInt, slotNum SHORT (BE), buttonNum BYTE, containerInput enum VarInt
//   (ContainerInput.java: PICKUP=0, QUICK_MOVE=1, SWAP=2, CLONE=3, THROW=4,
//   QUICK_CRAFT=5, PICKUP_ALL=6), changedSlots = map(SHORT, HashedStack) max 128
//   (VarInt count + Short slot + HashedStack each), carriedItem = HashedStack.
//   HashedStack.java:23-28 = optional(ActualItem); EMPTY = bool false.
//   ActualItem :38-47 = VarInt item id + VarInt count + HashedPatchMap
//   (HashedPatchMap.java:16-23 = VarInt addedCount + (VarInt type + INT hash)* +
//   VarInt removedCount + VarInt type*; the hashes come from Net/MCItemHash.cpp).
// StateId semantics: the client does NOT increment on click — it sends the last
//   server-known stateId (MultiPlayerGameMode.handleContainerInput :481-486 sends
//
//   AbstractContainerMenu.setItem :630-632 / initializeContents :635-641). The server
//   compares (ServerGamePacketListenerImpl :1998): mismatch -> broadcastFullState
//   (0x13 with incrementStateId), match -> broadcastChanges (0x15 per changed slot).
//   incrementStateId = (stateId + 1) & 32767 (AbstractContainerMenu.java:834-837).
#pragma once

#include "CoreMinimal.h"
#include "Gui/MCHudState.h"
#include "Gui/MCEnchantScreen.h" // Q78: persistent enchanting-table book state (FMCEnchantScreen)
#include "Gui/MCLoomScreen.h"       // Q80: loom screen struct (FMCLoomScreen, Q38)
#include "Gui/MCStonecutterScreen.h" // Q80: stonecutter screen struct (FMCStonecutterScreen, Q38)
#include "Gui/MCBeaconScreen.h"   // Q82: beacon screen struct (FMCBeaconScreen)
#include "Gui/MCMerchantScreen.h" // Q82: merchant screen struct (FMCMerchantScreen)
#include "Gui/MCMachineScreens.h" // Q84: machine screen structs (FMCDispenserScreen/FMCCrafterScreen/FMCAbstractFurnaceScreen...)
#include "Gui/MCSmallScreens.h"   // Q84: smithing/grindstone/cartography structs (FMCSmithingScreen...)
#include "Gui/MCRecipeBookPanel.h" // Q133: recipe book panel (FMCRecipeBookPanel)
#include "Gui/MCCreativeScreen.h"  // Q134: creative inventory screen state (FMCCreativeScreen)

enum EMCScrKind : uint8
{
	MC_SCR_CLOSED = 0,
	MC_SCR_INVENTORY = 1, // InventoryMenu, container id 0
	MC_SCR_CHEST = 2,     // ChestMenu generic_9xN, server-assigned container id
	// CONT2: menuType wire ids from MenuType.java registration order —
	// generic_9x1..9x6=0..5, generic_3x3=6, crafter_3x3=7, jukebox=8, anvil=9,
	// beacon=10, blast_furnace=11, brewing_stand=12, crafting=13, enchantment=14,
	// furnace=15, grindstone=16, hopper=17, lectern=18, loom=19, merchant=20,
	// shulker_box=21, smithing=22, smoker=23, cartography_table=24, stonecutter=25.
	MC_SCR_FURNACE = 3,   // furnace=15: AbstractFurnaceMenu, 3 menu slots + 4 data slots
	MC_SCR_CRAFTING = 4,  // crafting=13: CraftingMenu 3x3, result slot 0 server-computed
	MC_SCR_BREWING = 5,   // brewing_stand=12: BrewingStandMenu, 5 menu slots + 4 data slots
	// CONT3: remaining MenuType screens (wire ids in the comment above).
	MC_SCR_SHULKER = 6,       // shulker_box=21: ShulkerBoxMenu, 27 slots (8+x*18, 18+y*18)
	MC_SCR_HOPPER = 7,        // hopper=17: HopperMenu, 5 slots (44+x*18, 20), inv top 51
	MC_SCR_DISPENSER = 8,     // generic_3x3=6: DispenserMenu/DropperMenu, 9 slots (62+x*18, 17+y*18)
	MC_SCR_CRAFTER = 9,       // crafter_3x3=7: CrafterMenu, grid 0-8 (26+x*18, 17+y*18),
	                          // result slot 45, 10 data slots (0-8 disabled flags, 9 powered)
	MC_SCR_ANVIL = 10,        // anvil=9: AnvilMenu (ItemCombinerScreen), slots 0/1/2 + data 0 cost
	MC_SCR_GRINDSTONE = 11,   // grindstone=16: GrindstoneMenu, slots 0/1/2
	MC_SCR_SMITHING = 12,     // smithing=22: SmithingMenu, slots 0-3 + data 0 error flag
	MC_SCR_STONECUTTER = 13,  // stonecutter=25: StonecutterMenu, slots 0/1 + data 0 recipe index
	MC_SCR_LOOM = 14,         // loom=19: LoomMenu, slots 0-3 + data 0 pattern index
	MC_SCR_CARTOGRAPHY = 15,  // cartography_table=24: CartographyTableMenu, slots 0/1/2
	MC_SCR_ENCHANT = 16,      // enchantment=14: EnchantmentMenu, slots 0/1 + data 0-9
	MC_SCR_BEACON = 17,       // beacon=10: BeaconMenu, payment slot 0 + data 0-2, inv top 137
	MC_SCR_BLAST_FURNACE = 18,// blast_furnace=11: AbstractFurnaceMenu variant
	MC_SCR_SMOKER = 19,       // smoker=23: AbstractFurnaceMenu variant
	MC_SCR_MERCHANT = 20,     // merchant=20: MerchantMenu, slots 0/1/2 + trade list (276x166)
	// Q86: mount screen — not a MenuType screen: opens from its own packet
	// ClientboundMountScreenOpenPacket (GameProtocols.java:184, wire id 0x2B).
	// HorseInventoryMenu / NautilusInventoryMenu (ClientPacketListener.java:1300-1315).
	MC_SCR_MOUNT = 21
};

// CONT3 merchant trade (ClientboundMerchantOffersPacket 0x36 -> MerchantOffer.java:237-248
// wire order): ItemCost A (VarInt item id + VarInt count + exact predicate), ItemStack
// result, OPTIONAL ItemCost B, bool isOutOfStock, int uses, int maxUses, int xp,
// int specialPriceDiff, float priceMultiplier, int demand. We keep what the screen paints.
struct FMCScrMerchantOffer
{
	FMCHudState::FSlot CostA;
	FMCHudState::FSlot Result;
	bool bHasCostB = false;
	FMCHudState::FSlot CostB;
	bool bOutOfStock = false;
	int32 Uses = 0;
	int32 MaxUses = 1;
	int32 Xp = 0;
	int32 SpecialPriceDiff = 0;
	float PriceMultiplier = 0.f; // wire float priceMultiplier (MerchantOffer.java:247)
	int32 Demand = 0;            // wire int demand (MerchantOffer.java:248)
};

struct FMCScreenState
{
	uint8 Kind = MC_SCR_CLOSED;
	int32 ContainerId = 0;
	int32 MenuTypeId = -1;   // registry(MENU) wire id from OPEN_SCREEN (generic_9x1..6 = 0..5, MenuType.java static order)
	FString Title;           // plaintext extracted from the OPEN_SCREEN title Component NBT
	int32 Rows = 3;          // chest rows (generic_9xN -> N)

	int32 StateId = 0;          // last server-known stateId for the open container
	int32 LastSentStateId = -1; // stateId carried by the most recent click packet
	int32 LastEchoedStateId = -1; // stateId of the most recent 0x13/0x15 echo for this container

	FMCHudState::FSlot Carried; // cursor stack (menu.getCarried(), AbstractContainerMenu.java:169)

	// Menu-only half of the open container screen: chest rows*9, furnace 3, crafting 10,
	// brewing 5 slots (MCScreen_MenuHalfCount). The inventory half (36 slots) mirrors
	// GMCHudState.Inventory live: menu slot MenuHalf+i (i<27) = inv slot 9+i, i>=27 = inv
	// 36+(i-27) (addStandardInventorySlots(inventory, 8, 84) in every one of these menus).
	TArray<FMCHudState::FSlot> ChestSlots;

	// Persistent model of every non-zero container seen on the wire (0x13 full state).
	TMap<int32, TArray<FMCHudState::FSlot>> Containers;
	// Last echoed stateId per container id (0x13/0x15, updated regardless of screen visibility —
	// the menu object and its stateId outlive screens; AbstractContainerMenu.java:196-206).
	TMap<int32, int32> ContainersStateId;
	TMap<int32, int32> ContainerRows;                  // container id -> chest rows
	TMap<int32, TMap<int32, int16>> ContainerData;     // container id -> (0x14 data id -> value)

	// Cursor: raw window-px position written by the PC each tick (APlayerController mouse pos);
	// the screen widget converts to gui px with its own S/DPF (same math as MCHudWidget.cpp).
	float MouseWinX = 0.f, MouseWinY = 0.f;
	bool bMouseValid = false;
	// Optional gui-px cursor override for deterministic gate clicks (mc.inv.cursorx/cursory).
	bool bCursorGuiOverride = false;
	float CursorGuiX = 0.f, CursorGuiY = 0.f;
	// Gui grid size of the last paint (1280x720 -ResX/-ResY -> 481x271 at S=4); used by
	// MCScreen_HitTestSlot to recompute the background origin without widget access.
	int32 LastGuiW = 481, LastGuiH = 271;
	// Shift held (QUICK_MOVE trigger, AbstractContainerScreen.java mouseClicked :338-371).
	bool bShift = false;

	// ---- Q253: survival container click state (AbstractContainerScreen.java :71-85) ----
	int32 LastClickSlot = -1;        // lastClickSlotWidget slot index (-1 none; ACS:71,:343)
	bool bDoubleClicked = false;     // doubleclick = lastClickSlotWidget == slotWidget && doubleClick (ACS:81,:342)
	bool bSkipNextRelease = false;   // skipNextRelease (ACS:79; set true on press tryPickUpItem :386, consumed on release :474-477)
	bool bQuickCrafting = false;     // isQuickCrafting (ACS:76; setQuickCrafting :112-114)
	int32 QuickCraftingType = 0;     // quickCraftingType 0 charitable / 1 greedy / 2 clone (ACS:77,:393-399)
	int32 QuickCraftingButton = 0;   // quickCraftingButton = getContainerClickButton at press (ACS:78,:391)
	TArray<int32> QuickCraftSlots;   // quickCraftSlots menu slot ids added while dragging (ACS:75,:441,:595)
	int32 QuickCraftRemaining = 0;   // quickCraftingRemainder preview (ACS:80; recalculateQuickCraftRemaining :290-308)
	// Menu-side quick-craft state machine mirror (AbstractContainerMenu.java quickcraftStatus/
	// quickcraftSlots/quickcraftType, doClick :338-401, resetQuickCraft :734-737).
	int32 QuickCraftMenuStatus = 0;
	int32 QuickCraftMenuType = 0;
	TArray<int32> QuickCraftMenuSlots;
	FMCHudState::FSlot LastQuickMoved; // lastQuickMoved (ACS:85; updateLastQuickMoved :548-550, BEFORE doClick :540-542)

	// ---- Q319: keyboard slot focus + double-press (ACS:574-582, getFocusedSlotWidget :652-659) ----
	bool bKbFocus = false;         // getLastInputType().isKeyboard() stand-in (ACS:653): a key edge sets it, a mouse press clears it
	mutable bool bSeesEffects = true; // showsActiveEffects of the inventory screens (InventoryScreen.java:63-65), from the last draw
	int32 KbFocusSlot = -1;        // focused slot: Tab-walk / last-clicked-slot stand-in for the focus path (ACS:657-658)
	int32 LastKeyPressSlot = -1;   // lastKeyPressedSlotWidget (ACS:580)
	int32 LastKeyPressKey = -1;    // lastKeyPressed (ACS:581): 0 Space, 1 Tab, 2 Up, 3 Down, 4 Left, 5 Right
	double LastKeyPressTime = 0.0; // lastKeyPressTime in ms (ACS:579; Util.getMillis)
	bool bKbDoublePress = false;   // doubleKeyPress (ACS:576; consumed by handleDoublePress on release :625-628)

	// ---- CONT3 per-screen state ----
	// Anvil rename EditBox (AnvilScreen.java :1120-1140 onNameChanged -> ServerboundRenameItemPacket
	// 0x31 whenever slot 0 holds an item). Synced from cvar mc.inv.rename each tick.
	FString AnvilRenameText;      // AnvilMenu.itemName: the name sent last
	FMCEditBox AnvilBox;          // AnvilScreen.name (AnvilScreen.java:32-47)
	FString AnvilSlotSeen;        // the item of slot 0 the box was filled from (slotChanged :128-137)
	bool bAnvilNamed = false;     // itemName is null until the first rename
	// Q78: enchanting table book animation state (EnchantmentScreen.java :38-44 fields;
	// :88 containerTick -> tickBook). Filled from GMCScr data slots each 20 Hz tick in
	// MCScreenWidget.cpp; Draw reads the animation values (Flip/Open/FlipT/FlipA).
	FMCEnchantScreen Enchant;
	// Merchant (MerchantScreen.java :1690-1721): offer list from ClientboundMerchantOffers 0x36,
	// selected trade index (-1 none), scroll offset, villager level/xp for the XP bar.
	TArray<FMCScrMerchantOffer> MerchantOffers;
	int32 MerchantSelected = -1;
	int32 MerchantScroll = 0;
	int32 MerchantVillagerLevel = 0;
	int32 MerchantVillagerXp = 0;
	bool MerchantShowProgress = false; // 0x36 showProgress bool (ClientboundMerchantOffersPacket.java:36) -> menu.showProgressBar (MerchantMenu.java:233-235)
	bool MerchantCanRestock = false;    // 0x36 canRestock bool (:37) -> menu.canRestock (MerchantMenu.java:97-99)
	// Q80: stonecutter recipe list + loom pattern list screens (Q38 structs), kept persistent
	// for the scroll amount (SS:48 recipeArea; LS:67,156,183 kept across rebuilds). Selected
	// recipe/pattern index lives in ContainerData cid:0 (SM:89-91; LM:202-204).
	FMCStonecutterScreen Stonecutter;
	FMCLoomScreen Loom;
	double DragPrevY = 0; // Q80: previous paint's gui cursor Y, for the drag-scroll DY (ASA:38-55)
	// Beacon client-side selection (BeaconScreen.java :1234-1247 tier buttons set primary/
	// secondary locally; Confirm sends ServerboundSetBeaconPacket 0x35). Encoded value =
	// MobEffects registry id + 1 (BeaconMenu.java encodeEffect), 0 = none.
	int32 BeaconPrimary = 0;
	int32 BeaconSecondary = 0;
	// Q82: finished screen structs for the beacon + merchant screens. Filled from the fields
	// above before every paint/hit-test/click (MCScreen_FillBeacon / MCScreen_FillMerchant in
	// MCScreen.cpp); the structs own the button rects, selection latching and drawing
	// (BeaconScreen.java / MerchantScreen.java). GMCScr.MerchantScroll mirrors
	// GMCScr.Merchant.ScrollOff (pixel offset, AbstractScrollArea.java:20-26).
	FMCBeaconScreen Beacon;
	FMCMerchantScreen Merchant;
	// Q84: smithing screen struct kept persistent for the cycling empty-slot icon state
	// (SmithingScreen.java:110-117 containerTick advances the icon Ticks/IconIndex at 20 Hz;
	// MCScreenWidget.cpp NativeTick). Filled from the menu slots + data slot 0 each paint.
	FMCSmithingScreen Smithing;
	// Q133: recipe book panel for the 5 book screens (AbstractRecipeBookScreen.java :44
	// recipeBookComponent; screens = inventory, crafting table, furnace, smoker, blast furnace).
	// BookType: 0 crafting (inventory/crafting screens), 1 furnace, 2 blast furnace, 3 smoker
	// (RecipeBookType.java:4-7 ordinals). bOpen syncs from FMCRecipeBook::BookSettings in Tick
	// (RecipeBookComponent.java:228-230 isOpen). Only the 5 kinds use it; other screens keep it idle.
	FMCRecipeBookPanel Book;
	// Q133: useMaxItems reads GMCScr.bShift (PC shift bindings :1235-1236 keep it current):
	// RecipeButton.onPress (RecipeButton.java:55-57 input.hasShiftDown()) and
	// AbstractRecipeBookScreen.java:141-143 tryRepeatLastRecipe(event.hasShiftDown()).
	// ---- Q134: creative inventory (CreativeModeInventoryScreen.java) ----
	// bCreative = the open MC_SCR_INVENTORY screen is the creative one: chosen at open when
	// the player has infinite materials (Minecraft.java:2045-2056 E key -> CreativeModeInventoryScreen;
	// Player.java:1305-1307 hasInfiniteMaterials = abilities.instabuild). Swapped both ways while
	// open by containerTick (CMIS.java:277-279 creative -> survival, InventoryScreen.java:25-34
	// survival -> creative); MCScreen_CreativeTick below.
	bool bCreative = false;
	// Persistent creative screen state. Creative.Tab mirrors the static selectedTab (CMIS.java:96)
	// and survives close/reopen. Items is bound by MCScreen_OpenInventory to MCScreen_CreativeItems
	// (MCCreativeStacks.h) before the first Draw.
	FMCCreativeScreen Creative;
	// ---- Q86: mount screen state (ClientboundMountScreenOpenPacket, wire id 0x2B) ----
	// Connection for the E-while-riding OPEN_INVENTORY send + screen close packet
	// (vanilla this.connection, AbstractContainerScreen.java:563-565). Mirrored from
	// UMCScreenWidget::NativeTick each frame; P has no global screen connection.
	class UMCConnection* Conn = nullptr;
	int32 InventoryColumns = 0; // horse chest columns (0 = nautilus / no chest rows;
	                             // AbstractMountInventoryScreen.java:29-31 chest sprite only when cols>0)
	int32 MountEntityId = -1;   // the mount's entity id (packet field 3, fixed 4-byte BE;
	                             // ClientboundMountScreenOpenPacket.java:22-26) — used to
	                             // look up the entity for the title + slot-active predicates
	bool bNautilus = false;     // true = NautilusInventoryMenu, false = HorseInventoryMenu
	                             // (ClientPacketListener.java:1306-1313 instanceof branch)
};

extern FMCScreenState GMCScr;

// Q82: fill the finished beacon/merchant structs from GMCScr (data slots, wire offers,
// encoded selection). Defined in MCScreen.cpp; called from the widget paint pass, the
// hit-test and MCScr_MenuButton before each use.
void MCScreen_FillBeacon();
void MCScreen_FillMerchant();

// CONT3: vanilla stonecutter recipe result names (MCScreen.cpp, GStonecutterRecipes;
// index = menu data slot 0). The widget paints each button's icon via the item
// name -> GItemNames scan.
extern const TCHAR* const GStonecutterRecipes[];
// Element count (the array decl above is unbounded, so sizeof only works in MCScreen.cpp).
extern const int32 GStonecutterRecipeCount;

// Menu slot count for the open screen (46 inventory; rows*9+36 chest).
int32 MCScreen_SlotCount();
// Slot accessor (menu-slot index); nullptr when out of range. Chest inventory half
// aliases GMCHudState.Inventory so 0x13/0x15 updates to the player inventory show up live.
FMCHudState::FSlot* MCScreen_GetSlot(int32 Idx);
// Q254: BundleMouseActions.java:25 matches = the stack item is in ItemTags.BUNDLES
// (all 17 bundle items share the registry suffix; same test as the tooltip gate MCScreenWidget.cpp:1620).
bool MCScr_IsBundleItem(int32 ItemId);
// Menu slot -> gui px offset relative to the 176-wide background origin.
// Inventory: GInvSlotGeom table. Chest: (8+x*18, 18+y*18) for the chest half,
// (8+x*18, 18+rows*18+13+y*18) / hotbar +58 for the inventory half (ChestMenu.java:56-58).
bool MCScreen_SlotGeom(int32 Idx, int32& OutX, int32& OutY);
// Open the survival inventory (E key; container 0, no server packet — see header).
// Q86: while riding a HasCustomInventoryScreen mount the same E key sends
// ServerboundPlayerCommandPacket OPEN_INVENTORY instead (Minecraft.java:2045-2056 ->
// MultiPlayerGameMode.java:540-542 isServerControlledInventory -> LocalPlayer.java:414-416
// sendOpenInventory), which the server routes to vehicle.openCustomInventoryScreen.
void MCScreen_OpenInventory();
// Q134: creative-inventory game-mode swap check, called every tick while MC_SCR_INVENTORY is open.
// containerTick: creative screen -> survival InventoryScreen when !hasInfiniteMaterials
// (CreativeModeInventoryScreen.java:277-279); survival -> creative when hasInfiniteMaterials
// (InventoryScreen.java:25-34). hasInfiniteMaterials = Conn->IsInstabuild() (Player.java:1305-1307).
void MCScreen_CreativeTick(class UMCConnection* Conn);
// Open a chest screen from ClientboundOpenScreenPacket (0x3D).
void MCScreen_OpenChest(int32 ContainerId, int32 MenuTypeId, const FString& Title);
// Q86: open a mount screen from ClientboundMountScreenOpenPacket (0x2B): containerId,
// inventoryColumns, entityId (ClientboundMountScreenOpenPacket.java:22-26). Menu =
// HorseInventoryMenu (saddle + body armor + cols*3 chest slots, AbstractMountInventoryMenu.java)
// or NautilusInventoryMenu (saddle + body armor only, NautilusInventoryMenu.java:17-31).
void MCScreen_OpenMount(int32 ContainerId, int32 InventoryColumns, int32 EntityId);
// OPEN_SCREEN dispatch by registry(MENU) wire id — 0..5 chest (generic_9xN), 6
// dispenser/dropper, 7 crafter, 9 anvil, 10 beacon, 11 blast furnace, 12 brewing
// stand, 13 crafting table, 14 enchantment, 15 furnace, 16 grindstone, 17 hopper,
// 19 loom, 20 merchant, 21 shulker box, 22 smithing, 23 smoker, 24 cartography,
// 25 stonecutter. Anything else falls back to the chest path.
void MCScreen_OpenMenu(int32 ContainerId, int32 MenuTypeId, const FString& Title);
// CONT2: menu-only slot count for the open screen (chest rows*9, furnace 3, crafting
// 10, brewing 5; -1 for closed/inventory). The inventory half (36 slots) always
// aliases GMCHudState.Inventory: menu slot MenuHalf+i (i<27) = inv 9+i, i>=27 = inv
// 36+(i-27) — every one of these menus uses addStandardInventorySlots(inventory, 8, 84).
int32 MCScreen_MenuHalfCount();
// Close the open screen. bSendPacket -> ServerboundContainerClosePacket(containerId)
// (vanilla player.closeContainer, AbstractContainerScreen.java:563-565,:720-727).
void MCScreen_Close(bool bSendPacket, class UMCConnection* Conn);
// Simulate a vanilla click (MCMenu_DoClick, MCMenuRules.cpp), update the local model + carried item,
// diff changedSlots (MultiPlayerGameMode.handleContainerInput :456-489) and send
// ServerboundContainerClickPacket. Input: 0=PICKUP 1=QUICK_MOVE 2=SWAP.
// SlotNum -999 = click outside the background (AbstractContainerScreen.java:433-435).
// CONT3 menu-button codes (negative, from MCScreen_HitTestSlot) dispatch to the
// screen-specific widget action instead of a slot click:
//   -1100 - i : enchantment option button i (0..2) -> ServerboundContainerButtonClick
//   -1200 - i : stonecutter recipe button i -> data-slot-0 prediction + button click
//   -1300 - i : loom pattern button i -> data-slot-0 prediction + button click
//   -1401/-1402/-1403 : beacon confirm / cancel / upgrade buttons; -1410 - c : beacon
//                tier effect button c (client-side primary/secondary selection only)
//   -1500 - i : merchant trade row i -> ServerboundSelectTradePacket (0x34)
//   -1600 : anvil rename text field (focus; rename itself is driven by mc.inv.rename)
// Q133 recipe-book codes (the 5 AbstractRecipeBookScreen kinds only):
//   -1700 : recipe book toggle button (AbstractRecipeBookScreen.java:45-59 initButton)
//   -1800 : recipe book panel click (RecipeBookComponent.mouseClicked :441-468)
void MCScreen_Click(int32 SlotNum, int32 Button, int32 Input, class UMCConnection* Conn);
// Q253: survival container click helpers (AbstractContainerScreen.java + AbstractContainerMenu.java).
int32 MCScreen_QuickCraftPlaceCount(int32 SlotsSize, int32 Type, const FMCHudState::FSlot& Item); // getQuickCraftPlaceCount (ACM:746-753)
bool MCScreen_CanItemQuickReplace(int32 SlotIdx, const FMCHudState::FSlot& Item, bool bIgnoreSize); // canItemQuickReplace (ACM:739-744)
void MCScreen_QuickCraftMenuReset();                   // resetQuickCraft (ACM:734-737)
void MCScreen_QuickCraftSetup(bool bCharitable, bool bGreedy, bool bCloning, int32 Button); // setupQuickCrafting (ACS:389-400)
bool MCScreen_QuickCraftDragAdd(int32 SlotIdx);        // mouseDragged (ACS:438-447) + shouldAddSlotToQuickCraft (:691-698); true when added
void MCScreen_QuickCraftRecalc();                      // recalculateQuickCraftRemaining (ACS:290-308)
void MCScreen_QuickCraftToSlots(class UMCConnection* Conn); // quickCraftToSlots (ACS:701-712): header 0 + per-slot + header 2 QUICK_CRAFT packets
bool MCScreen_HandleDoublePress(int32 SlotIdx, bool bDouble, bool bShift, int32 Button, class UMCConnection* Conn); // handleDoublePress (ACS:489-512)
// Q133: HasBook = the 5 screens with a recipe book (inventory, crafting, furnace, blast
// furnace, smoker — AbstractRecipeBookScreen subclasses). BookButtonPos = the green button
// rect from getRecipeBookButtonPosition with the CURRENT leftPos (book open shifts it).
// SetBookSetting = store-side mirror of RBC.setVisible/toggleFiltering (RBC:239,516-520):
// the store has no setter (MCRecipeBook.h is read-only here), so the 8-byte settings body
// is rebuilt with the changed field and fed back through FMCRecipeBook::ReadSettings
// (MCRecipeBook.cpp:277-285), which is what the panel Tick syncs bOpen from (:176-177).
void MCAnvil_NameChanged();       // AnvilScreen.onNameChanged (:62-74) after every change of the box
void MCAnvil_Tick();              // AnvilScreen.slotChanged: slot 0 fills the box, makes it editable and focuses it
bool MCScreen_HasBook(uint8 Kind);
void MCScreen_BookButtonPos(uint8 Kind, int32 Left, int32 GuiH, int32& OutX, int32& OutY);
void MCScreen_SetBookSetting(int32 BookType, bool bOpen, bool bFiltering);
bool MCScreen_BookEscape(); // Escape that the open recipe book takes for itself (AbstractRecipeBookScreen.java:125-133); true = the screen stays open
// Hit-test: menu slot index under gui cursor (1px slop, AbstractContainerScreen.java
// isHovering :527-533), or -999 when inside the background but not on a slot, or
// -1000 when outside the background entirely. OutBgX/Y = background origin for -999.
// CONT3: menu buttons (enchant options, stonecutter/loom recipe rows, beacon buttons,
// merchant trade rows, anvil text field) take priority over slots when the cursor is
// inside their rect and return the encoded negative codes documented on MCScreen_Click.
int32 MCScreen_HitTestSlot(int32& OutSlotX, int32& OutSlotY);