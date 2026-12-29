// MCItemValues.h — Q190: the component values of an item stack that its tooltip shows.
// Source of the bytes: FMCHudState::FSlot::Ext.Patch (raw DataComponentPatch wire bytes,
// DataComponentPatch.java:64-93); component ids are the GCompTypes index (Generated/MCItemIcons.generated.h:5179).
// Patch values win over the item defaults; removed ids (negative entries, DataComponentPatch.java:82-85) delete them.
#pragma once

#include "CoreMinimal.h"
#include "Gui/MCHudState.h"
#include "Gui/MCGuiOps.h"
#include "Net/MCBuffer.h" // FNbtTag by value below (MCBuffer.h:238); TFunctionRef comes from CoreMinimal (Templates/Function.h)
#include "World/Particles/MCFireworkExplosion.h"

struct FMCItemValues
{
	// tooltip_display (TooltipDisplay.java:26-33): BOOL splitLines + BOOL hideTooltip + collection of DataComponentType varints
	bool bHasTooltipDisplay = false;
	bool bSplitLines = true, bHideTooltip = false; // TooltipDisplay.DEFAULT (:35) splitLines=true hideTooltip=false
	TArray<int32> HiddenComponents;                // hidden component type wire ids

	bool bHasCustomName = false; FMCRichText CustomName; // custom_name: one NBT Component (DataComponentPatch NBT_TAGGED)
	bool bHasItemName = false; FMCRichText ItemName;     // item_name: one NBT Component

	bool bHasRarity = false; int32 Rarity = 0; // rarity REG_VARINT (Rarity.java:11-14 COMMON=0 UNCOMMON=1 RARE=2 EPIC=3)

	struct FEnchantment { int32 Id = 0, Level = 0; }; // ItemEnchantments.java:38-40: map = holder varint + VAR_INT level
	bool bHasEnchants = false, bHasStoredEnchants = false;
	TArray<FEnchantment> Enchants, StoredEnchants;

	bool bHasLore = false; TArray<FMCRichText> Lore; // lore: NBT_LIST = VarInt count + N Component tags

	bool bUnbreakable = false; // unbreakable: UNIT

	struct FAttrModifier // ItemAttributeModifiers.java:126-135 Entry: attribute holder varint + modifier Identifier utf + DOUBLE amount + operation varint (AttributeModifier.java:36-39 ADD_VALUE=0) + EquipmentSlotGroup varint (EquipmentSlotGroup.java:13-23 MAINHAND=1 FEET=4 LEGS=5 CHEST=6 HEAD=7) + Display.Type varint (0 DEFAULT, 1 HIDDEN, 2 OVERRIDE -> NBT)
	{
		int32 AttrId = 0; FString ModName; double Amount = 0; int32 Operation = 0, SlotGroup = 0, DisplayType = 0;
	};
	bool bHasAttrModifiers = false;
	TArray<FAttrModifier> AttrModifiers;

	struct FEffect { int32 Id = 0, Amplifier = 0, Duration = 0; }; // MobEffectInstance.java:36-38 + Details :426-443
	bool bHasPotionContents = false;
	int32 PotionId = -1, PotionColor = -1;       // PotionContents.java:59-67: optional(varint Potion) + optional(INT custom colour)
	FString PotionCustomName; bool bHasPotionCustomName = false; // optional(STRING_UTF8) (:66-67)
	TArray<FEffect> PotionEffects;                // list(MobEffectInstance) (:64-65)

	bool bHasPotionDurationScale = false; float PotionDurationScale = 0; // potion_duration_scale: FLOAT
	bool bHasDyedColor = false; int32 DyedColor = 0;   // dyed_color: INT32 (MCConnection.cpp:1843 masks RGB)
	bool bHasTrim = false; int32 TrimMaterial = 0, TrimPattern = 0; // trim: material + pattern registry varints (MCConnection.cpp:1931)
	bool bHasJukeboxPlayable = false; int32 JukeboxSong = 0; // jukebox_playable: REG_VARINT

	bool bHasFireworks = false; int32 FireworkFlight = 0; // Fireworks.java:26-28: VAR_INT flightDuration + list(max 256)
	TArray<FMCFireworkExplosion> Fireworks;                // Shape varint + INT-list + INT-list + BOOL + BOOL
	bool bHasFireworkExplosion = false; FMCFireworkExplosion FireworkExplosion; // firework_explosion: same shape alone (FireworkExplosion.java:40-47)

	struct FBee { int32 EntityType = 0; FNbtTag Data; int32 A = 0, B = 0; }; // bees: list(TYPED_ENTITY varint + NBT + VAR_INT + VAR_INT) (MCConnection.cpp:2000-2012)
	bool bHasBees = false;
	TArray<FBee> Bees;

	struct FContained { int32 ItemId = -1, Count = 0; bool bHasName = false; FMCRichText Name; };
	bool bHasContainer = false; TArray<FContained> Container; // container: the filled places of list(optional(ItemStackTemplate)) (ItemContainerContents.java)
	bool bHasContainerLoot = false; FNbtTag ContainerLoot; // container_loot: one NBT tag
	bool bHasChargedProjectiles = false, bHasBundleContents = false;
	TArray<int32> ChargedProjectiles, BundleContents; // ITEM_TEMPLATE_LIST: VarInt count + per template (item varint + VAR_INT count) (MCConnection.cpp:2018-2029)
	// Q402: per-template custom_name of charged projectiles, parallel to ChargedProjectiles (index i/2).
	// ChargedProjectiles.java:96-101 matches compares item + components; the custom_name (wire id 6) shows in the tooltip names.
	TArray<FMCRichText> ChargedNames;
	TArray<bool> ChargedHasName;

	// Q402: sign_text_front / sign_text_back (wire 119/120). SignText.java:39-49 STREAM_CODEC:
	// fixedSizeList(4) Component NBT (no count prefix) + optional(BOOL + fixedSizeList(4) NBT) + DyeColor varint + BOOL glow.
	// load() (:68-72): filteredMessages defaults to messages when the optional flag is absent.
	struct FSignText { FMCRichText Messages[4], Filtered[4]; int32 Color = 0; bool bGlow = false; };
	bool bHasSignFront = false, bHasSignBack = false;
	FSignText SignFront, SignBack;

	// Q402: entity_data (wire 61, MC_COMP_TYPED_ENTITY): EntityType registry varint + NBT.
	// TypedEntityData.java:198-205 peaceful check uses the entity TYPE only.
	bool bHasEntityData = false; int32 EntityDataTypeId = 0;

	// Q402: block_entity_data (wire 63, MC_COMP_TYPED_ENTITY): type varint + full NBT tag.
	// Spawner.java:29-38 reads SpawnData.entity.id from it for the tooltip.
	bool bHasBlockEntityData = false; FNbtTag BlockEntityData;

	// Q402: sulfur_cube_content (wire 81, MC_COMP_ITEM_TEMPLATE): item varint + VAR_INT count + patch.
	// SulfurCubeContent.java:25-30 uses ItemStackTemplate.create().getHoverName() -> capture the patch custom_name (id 6).
	bool bHasSulfurCube = false; int32 SulfurItemId = -1;
	bool bHasSulfurName = false; FMCRichText SulfurName;

	bool bHasWrittenBook = false; FString BookTitle, BookAuthor; int32 BookGeneration = 0; // WrittenBookContent.java:54-66: Filterable title + author STRING_UTF8 + VAR_INT generation + pages + resolved
	bool bHasMapId = false; int32 MapId = 0;        // map_id: VARINT
	bool bHasInstrument = false; int32 Instrument = 0; // instrument: REG_VARINT
	bool bHasBannerPatterns = false; TArray<TPair<int32, int32>> BannerPatterns; // BannerPatternLayers.java:30-32,:88-89: list(pattern varint + DyeColor varint)

	struct FPotSlot { bool bPresent = false; int32 ItemId = -1, Count = 0; };
	bool bHasPotDecorations = false; FPotSlot PotDecorations[4]; // PotDecorations.java:35-43: 4 x optional(ItemStackTemplate)

	bool bHasBlockState = false; TMap<FString, FString> BlockState; // block_state: map(STRING_UTF8, STRING_UTF8) (BlockItemStateProperties.java:28-33)
	bool bHasTropicalFish = false; int32 TropicalPattern = -1, TropicalBaseColor = -1, TropicalPatternColor = -1; // tropical_fish/pattern, /base_color, /pattern_color: REG_VARINT
	bool bHasPaintingVariant = false; int32 PaintingVariantId = -1; // painting/variant: a number of MCReg_ReadHolder; -2 and below: written in place
	bool bHasOminousBottle = false; int32 OminousAmplifier = 0;   // ominous_bottle_amplifier: VARINT
	bool bHasStewEffects = false; TArray<TPair<int32, int32>> StewEffects; // SuspiciousStewEffects.java:30-32,:66-68: list(effect varint + VAR_INT duration)
	bool bHasProfile = false; FString ProfileName; bool bDynamicProfile = false; // profile: ResolvableProfile.java:36-40 either(GAME_PROFILE uuid+name utf | Partial optional name)
	bool bIntangibleProjectile = false;             // intangible_projectile: UNIT

	bool bHasDamage = false, bHasMaxDamage = false; int32 Damage = 0, MaxDamage = 0; // damage / max_damage: VARINT
	bool bHasCanBreak = false, bHasCanPlaceOn = false; FNbtTag CanBreak, CanPlaceOn; // can_break / can_place_on (AdventureModePredicate.java) as MCItemHash_PredicateNbt gives them: a list of predicates

	TArray<int32> RemovedIds; // negative patch entries: deleted component type wire ids (DataComponentPatch.java:82-85)
	FString DefaultSong, DefaultInstrument; // names of the item type's own song / horn sound, set when the stack carries none
	TArray<int32> DefaultCompIds; // prototype default component ids (base 12 + per-item additions, MCItemDefaultComponents in MCItemValues.cpp)

	// Parse S.Ext.Patch; Text turns a wire Component NBT tag into FMCRichText. Returns false on a truncated patch.
	bool Read(const FMCHudState::FSlot& S, TFunctionRef<FMCRichText(const FNbtTag&)> Text);
};

// Default attribute modifiers of an item with no attribute_modifiers patch entry, by item name.
// Tools/weapons: Items.java:1574-1624 baselines + ToolMaterial.java:21-27 attackDamageBonus + :54-67 MAINHAND ADD_VALUE.
// Armour: Items.java:1637-1695 humanoidArmor + ArmorMaterial.java:25-37 + ArmorMaterials.java:12-38 defense/toughness.
bool MCItemDefaultAttrModifiers(const FString& ItemName, TArray<FMCItemValues::FAttrModifier>& Out);
// Default rarity by item name (Rarity.java:11-14; Items.java rarity(...) registrations, see MCItemValues.cpp list).
int32 MCItemDefaultRarity(const FString& ItemName);
// Fills Out.DefaultCompIds with the item prototype's component ids: base 12 (DataComponents.java:459-471
// COMMON_ITEM_COMPONENTS + Item.java:400-403 DISPENSE_BEHAVIOR) + per-item additions (Items.java registrations)
// + default VALUES for components whose tooltip line the patch never carries (discs, horns, ominous, fireworks).
void MCItemDefaultComponents(const FString& ItemName, FMCItemValues& Out);