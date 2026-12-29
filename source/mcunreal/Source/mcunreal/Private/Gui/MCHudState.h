// MCHudState.h — P5H: client HUD state parsed from 26.4 play-CB packets.
//
// Written by UMCConnection::HandlePlayCb cases (Net/MCConnection.cpp):
//   SET_HEALTH      0x6B  ClientboundSetHealthPacket: float health, varint food, float saturation
//   SET_EXPERIENCE  0x6A  ClientboundSetExperiencePacket: float progress, varint level, varint total
//   SET_HELD_SLOT   0x6C  ClientboundSetHeldSlotPacket: varint slot (26.4 replacement for the removed
//                         ClientboundSetCarriedItemPacket; ClientPacketListener.java:668-674)
//   SET_EQUIPMENT   0x69  ClientboundSetEquipmentPacket: varint eid + slot list (armor pieces only;
//                         item defense values need the item registry — see mc.hud.armor.points note)
//   SET_CONTAINER_CONTENT 0x13 ClientboundContainerSetContentPacket: containerId varint, stateId varint,
//                         varint count + OPTIONAL(ItemStack) per slot, OPTIONAL carried item
//                         (ItemStack.java:125,:172-197; container 0 layout per InventoryMenu.java)
//   SET_DATA         0x14  ClientboundContainerSetDataPacket: containerId varint, id short, value short
//   SET_SLOT         0x15  ClientboundContainerSetSlotPacket: containerId varint, stateId varint,
//                         slot SHORT, OPTIONAL item
//
// Read every frame by UMCHudWidget (Gui/MCHudWidget.cpp).
// Plain global singleton: MCConnection.h is not editable for P5H, so the state cannot live
// on the connection object; the widget is created by MCUnrealPlayerController (owned file).
#pragma once

#include "CoreMinimal.h"
#include "Gui/MCGuiOps.h" // FMCRichText / MCPlainText (book pages)

struct FMCHudState
{
	// --- Parsed from packets ---
	float Health = 20.0f;        // 0x6B float health (0..20; >20 would be absorption — 26.4 wire has none)
	int32 Food = 20;             // 0x6B varint food (0..20)
	float Saturation = 5.0f;     // 0x6B float saturation
	float XpProgress = 0.0f;     // 0x6A float progress (0..1)
	int32 XpLevel = 0;           // 0x6A varint level
	int32 XpTotal = 0;           // 0x6A varint total
	int32 SelectedSlot = 0;      // 0x6C varint slot (0..8)
	bool bHealthEverArrived = false; // hide hearts until the first 0x6B (vanilla shows 10 empty containers)
	bool bFoodEverArrived = false;
	bool bXpEverArrived = false;
	bool bSlotEverArrived = false;

	// --- Client-side replicas of Hud.java state (field names mirror the Java source) ---
	int32 TickCount = 0;             // Hud.java:151 tickCount, ++ per 20 Hz tick (:1126)
	int32 LastHealth = 0;            // Hud.java:169 lastHealth (default 0)
	int32 DisplayHealth = 0;         // Hud.java:170 displayHealth (default 0; snaps 1000 ms after change)
	double LastHealthTimeMs = 0.0;   // Hud.java:171 lastHealthTime (default 0 → first tick snaps displayHealth)
	int64 HealthBlinkTime = 0;       // Hud.java:172 healthBlinkTime (long, default 0)

	// --- Armor (0x69): non-empty FEET/LEGS/CHEST/HEAD slot count for the player's eid ---
	int32 ArmorPieces = 0;

	// --- Inventory (0x13/0x14/0x15), container 0 = player inventory.
	// Slot layout per InventoryMenu.java: 0 craft result, 1-4 2x2 crafting grid, 5-8 armor
	// (HEAD=5, CHEST=6, LEGS=7, FEET=8: SLOT_IDS :46), 9-35 main inventory, 36-44 hotbar (inv slot i = 36+i),
	// 45 offhand. Hotbar slot i drawn from Inventory[36+i] (Hud.java:576-580).
	struct FMCBundleSlotEntry // Q254: one bundle_contents element (ItemStackTemplate.java:33 item id + VAR_INT count)
	{
		int32 ItemId = -1;
		int32 Count = 0;
		bool bBees = false; // non-empty bees component -> weight Fraction.ONE (BundleContents.java:79-80, BEEHIVE_WEIGHT :39)
		TArray<FMCBundleSlotEntry> Nested; // the entry's own bundle_contents when it is a bundle (bundle-in-bundle, BundleContents.java:74-77)
		bool operator==(const FMCBundleSlotEntry& O) const { return ItemId == O.ItemId && Count == O.Count && bBees == O.bBees && Nested == O.Nested; }
	};
	struct FItemExtra // item components that change how a stack looks or acts
	{
		uint8 Charged = 0;            // charged_projectiles: 0 none, 1 arrow, 2 firework
		bool bLodestone = false, bLodestoneTarget = false; FString LodestoneDim; FIntVector Lodestone = FIntVector::ZeroValue;
		int32 MapId = -1;
		int32 Dye = -1; bool bFoil = false; // dyed_color and the glint, for the own body in third person
		FString TrimMaterial, TrimPattern; // TRIM holders: trim_material / trim_pattern registry names without "minecraft:" (MC_COMP_TRIM, MCConnection.cpp), for the own body armour trims
		bool bHasPotion = false; int32 PotionId = -1, PotionColor = -1; // POTION_CONTENTS (PotionContents.java:59-67): optional(varint potion) + optional(INT custom color), for the item tint (Potion.java:25-26)
		TArray<int32> FireworkExplosion; // FIREWORK_EXPLOSION colors (Firework.java:26-27), for the firework star tint
		TArray<TPair<FString, int32>> BannerPatterns; int32 BaseColor = -1; // BANNER_PATTERNS layers (pattern name without "minecraft:", DyeColor ordinal 0-15, BannerPatternLayers.java:88-89); BASE_COLOR DyeColor ordinal, -1 none (DataComponents.java:326-328, ShieldSpecialRenderer.java:52); per stack (Q337)
		// writable_book_content / written_book_content pages (Filterable raw value, Filterable.java:33-35; client text filtering off),
		// written_book title (Filterable<stringUtf8(32)>, WrittenBookContent.java:55-56) and author (:57-58). Filled by MCConnection.cpp FMC_InvReadBookContent.
		TArray<FMCRichText> Pages; FString BookTitle, BookAuthor;
		// Q156: raw DataComponentPatch wire bytes (positive/negative counts + entries, DataComponentPatch.java:64-93)
		// captured by FMC_InvReadItemStack; empty when both counts are 0 (:69-71). Compared by ItemStack.isSameItemSameComponents (:645-651).
		TArray<uint8> Patch;
		TSharedPtr<struct FMCPackComps> Pack; // item_model, custom_model_data, ... for item definitions (World/MCPackItems.h)
		// Q254: bundle_contents component (BundleContents.java:33-35 wire codec = list(ItemStackTemplate), kind
		// MC_COMP_ITEM_TEMPLATE_LIST). Filled by MCConnection.cpp. BundleSelected = client-side toggle only
		// (NO_SELECTED_ITEM_INDEX -1, BundleContents.java:38; selectedItem is not in the wire codec :33-35).
		TArray<FMCBundleSlotEntry> BundleItems;
		int32 BundleSelected = -1;
		int32 Instrument = -1; // INSTRUMENT holder (InstrumentItem.java:60-63): registry ordinal 0-7 = holder id - 1 (MCItemValues.cpp:411), -1 absent or holder 0 written in place; goat horn sound (Instruments.java:32-39)
		float CrossbowTime = 1.25f; // CrossbowItem.getChargeDuration (:243-246) in seconds: 1.25 after the CROSSBOW_CHARGE_TIME effects of the stack's enchantments (quick_charge: -0.25 per level, Enchantments.java:963)
		bool operator==(const FItemExtra& O) const { return Charged == O.Charged && MapId == O.MapId && bLodestone == O.bLodestone && Lodestone == O.Lodestone && BookTitle == O.BookTitle && BookAuthor == O.BookAuthor && Patch == O.Patch && BundleItems == O.BundleItems && Pages.Num() == O.Pages.Num() && [&] { for (int32 i = 0; i < Pages.Num(); ++i) if (MCTextString(Pages[i]) != MCTextString(O.Pages[i])) return false; return true; }(); } // BundleSelected excluded: BundleContents.equals (:151) compares items only
	};
	struct FSlot
	{
		int32 Count = 0;      // ItemStack wire: VarInt count, <=0 → empty (ItemStack.java:172-197)
		int32 ItemId = -1;    // wire item id (Generated/MCItemIcons.generated.h GItemNames index); -1 = empty
		int32 Damage = 0;     // "minecraft:damage" component (wire id 3, VARINT)
		int32 MaxDamage = 0;  // "minecraft:max_damage" component (wire id 2, VARINT)
		FString CustomName;   // TASK-LANG2 item 3: "minecraft:custom_name" component (tooltip italic name)
		FItemExtra Ext;
	};
	FSlot Inventory[46];
	FSlot CarriedItem;                    // 0x13 trailing OPTIONAL carried item (cursor)
	int32 ContainerStateId = -1;          // 0x13/0x15 stateId VarInt (diagnostic only; slots applied unconditionally)
	bool bInventoryEverArrived = false;   // first 0x13 gates hotbar icon drawing (vanilla always has 46 slots)

	// --- Air (client-computed; 26.4 play CBs carry no air-sync packet for the local player) ---
	int32 AirTicks = 300;        // Player air supply, decays 1/tick with eye in water, refills otherwise
	int32 MaxAirTicks = 300;
	bool bEyeInWater = false;    // block at eye position is water (drives bursting sprite + empty delay)
};

extern FMCHudState GMCHudState;

// Reset to join-time defaults (called when the connection joins/rejoins).
void MCHudResetState();

// Advance the 20 Hz replica (Hud.tick → tickPlayerHealth, Hud.java:1151-1171):
// TickCount++, damage/heal blink windows, displayHealth 1000 ms lag.
// The blink and lag only start while the damage cooldown runs.
void MCHudTick20Hz(bool bDamageCooldown);

// Hud.java:749: healthBlinkTime > tickCount && (healthBlinkTime - tickCount) / 3 % 2 == 1
bool MCHudIsBlinking();

// Exact replica of java.util.Random's 48-bit LCG (Hud.java:751 re-seeds per render with
// tickCount * 312871; :832/:891 nextInt(2), :940 nextInt(3)).
//   seed = (s ^ 0x5DEECE66D) & 0xFFFFFFFFFFFF
//   next(bits): seed = (seed * 0x5DEECE66D + 0xB) & mask; return (int)(seed >>> (48 - bits))
//   nextInt(bound): r = next(31); power-of-2 → (bound * r) >> 31; else r % bound
// (JDK power-of-2 path matched exactly; generic path matches the JDK u % bound result —
// the JDK's rejection loop is dead code for r >= 0.)
struct FMCHudJRandom
{
	uint64 Seed = 0;
	void SetSeed(int32 S) { Seed = ((uint64)(int64)S ^ 0x5DEECE66DLL) & 0xFFFFFFFFFFFFULL; }
	int32 Next(int32 Bits)
	{
		Seed = (Seed * 0x5DEECE66DULL + 0xBULL) & 0xFFFFFFFFFFFFULL;
		return (int32)(Seed >> (48 - Bits));
	}
	int32 NextInt(int32 Bound)
	{
		const int32 R = Next(31);
		if ((Bound & (Bound - 1)) == 0)
			return (int32)(((int64)Bound * (int64)R) >> 31);
		return R % Bound;
	}
};