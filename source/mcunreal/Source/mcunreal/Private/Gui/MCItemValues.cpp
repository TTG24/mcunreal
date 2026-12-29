// MCItemValues.cpp — Q190: tooltip component values of an item stack.
// Components that no tooltip line needs are read over by MCItemHash_Component (Net/MCItemHash.cpp); the others here follow
// the Java codecs named per component (CM/core/component/DataComponentPatch.java, CM/world/item/component,
// CM/world/item/enchantment/ItemEnchantments.java, CM/world/item/alchemy/PotionContents.java).
#include "Gui/MCItemValues.h"
#include "Entity/MCSkins.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Net/MCItemHash.h" // MCItemHash_Component / MCItemHash_PredicateNbt
#include "Net/MCBuffer.h" // FMCReader, FNbtTag, FMCNbt_ReadTag
#include "Net/MCRegistryData.h" // MCReg_ReadHolder
#include "Generated/MCItemIcons.generated.h" // GCompTypes / GCompTypeCount / GItemNames / GItemCount
using namespace MCItemIcons; // EMCCompKind MC_COMP_* + GCompTypes live in this namespace (MCItemIcons.generated.h:35), same as MCConnection.cpp:33

static bool FMCIVSkipComp(FMCReader& R, const FString& Name) { int32 H = 0; bool bExact = true; return MCItemHash_Component(R, Name, H, bExact); } // reads one component value over
static bool FMCIVSkipPatch(FMCReader& R); // forward: nested ItemStackTemplate patches (ItemStackTemplate.java:35)

// Book contents are classified MC_COMP_NBT_TAGGED but are NOT NBT on the wire (MCConnection.cpp:1786-1821):
// writable_book_content = list(100) of Filterable<stringUtf8> (WritableBookContent.java:21-23);
// written_book_content = Filterable title + author STRING_UTF8 + VAR_INT generation +
// list() of Filterable<Component NBT> + BOOL resolved (WrittenBookContent.java:54-66).
// Filterable = raw value then optional filtered value (BOOL flag + value, Filterable.java:21-23).
static bool FMCIVReadBook(FMCReader& R, const FString& Name, FMCItemValues& Out)
{
	if (Name == TEXT("writable_book_content"))
	{
		const int32 N = FMath::Min(R.ReadVarInt(), 100); // list(100) (WritableBookContent.java:22)
		for (int32 i = 0; i < N; ++i)
		{
			R.ReadUtf(); // Filterable raw page (Filterable.java:22); pages already live in FSlot.Ext.Pages
			if (R.ReadBool()) R.ReadUtf(); // optional filtered
		}
		return true;
	}
	Out.bHasWrittenBook = true;
	Out.BookTitle = R.ReadUtf(); // Filterable title raw (WrittenBookContent.java:55-56, stringUtf8(32))
	if (R.ReadBool()) R.ReadUtf(); // optional filtered title
	Out.BookAuthor = R.ReadUtf(); // author STRING_UTF8 (:57-58)
	Out.BookGeneration = R.ReadVarInt(); // generation VAR_INT (:59-60)
	const int32 N = R.ReadVarInt(); // list() of Filterable<Component> (:61-62), no max
	for (int32 i = 0; i < N; ++i)
	{
		FNbtTag T;
		if (!FMCNbt_ReadTag(R, T, true)) return false; // raw Component (ComponentSerialization.STREAM_CODEC)
		if (R.ReadBool()) { FNbtTag F; if (!FMCNbt_ReadTag(R, F, true)) return false; } // optional filtered Component
	}
	R.ReadBool(); // resolved BOOL (:63-64)
	return true;
}

// One DataComponentPatch (DataComponentPatch.java:64-93): VarInt positiveCount + VarInt negativeCount;
// positive entries = VarInt type id + payload; negative entries = type id only (:82-85).
static bool FMCIVSkipPatch(FMCReader& R)
{
	const int32 PosCount = R.ReadVarInt();
	const int32 NegCount = R.ReadVarInt();
	for (int32 i = 0; i < PosCount; ++i)
	{
		const int32 TypeId = R.ReadVarInt();
		if (TypeId < 0 || TypeId >= (int32)GCompTypeCount) return false;
		if (!FMCIVSkipComp(R, FString(UTF8_TO_TCHAR(GCompTypes[TypeId].Name)))) return false;
	}
	for (int32 i = 0; i < NegCount; ++i) R.ReadVarInt();
	return true;
}

// Walk an ItemStackTemplate patch (ItemStackTemplate.java:30-37) and capture its custom_name entry
// (wire id 6, MCItemIcons.generated.h:5186). Used for sulfur_cube_content (SulfurCubeContent.java:25-30)
// and charged projectile templates (ChargedProjectiles.java:96-119), both of which show getHoverName().
static bool FMCIVReadTemplatePatch(FMCReader& R, TFunctionRef<FMCRichText(const FNbtTag&)> Text, FMCRichText& OutName, bool& OutHas)
{
	const int32 PosCount = R.ReadVarInt();
	const int32 NegCount = R.ReadVarInt();
	for (int32 i = 0; i < PosCount; ++i)
	{
		const int32 TypeId = R.ReadVarInt();
		if (TypeId < 0 || TypeId >= (int32)GCompTypeCount) return false;
		if (TypeId == 6) // custom_name: one NBT Component
		{
			FNbtTag T;
			if (!FMCNbt_ReadTag(R, T, true)) return false;
			OutHas = true;
			OutName = Text(T);
		}
		else if (!FMCIVSkipComp(R, FString(UTF8_TO_TCHAR(GCompTypes[TypeId].Name)))) return false;
	}
	for (int32 i = 0; i < NegCount; ++i) R.ReadVarInt();
	return true;
}

// One positive patch entry: capture the components this card needs, skip the rest.
static bool FMCIVReadEntry(FMCReader& R, int32 TypeId, TFunctionRef<FMCRichText(const FNbtTag&)> Text, FMCItemValues& Out)
{
	if (TypeId < 0 || TypeId >= (int32)GCompTypeCount) return false;
	const FString Name = FString(UTF8_TO_TCHAR(GCompTypes[TypeId].Name));
	// Wire forms the kinds of the generated table do not describe
	if (Name == TEXT("intangible_projectile")) { Out.bIntangibleProjectile = true; return FMCIVSkipComp(R, Name); } // one NBT tag (no network codec of its own)
	if (Name == TEXT("can_break")) { Out.bHasCanBreak = true; return MCItemHash_PredicateNbt(R, Out.CanBreak); }
	if (Name == TEXT("can_place_on")) { Out.bHasCanPlaceOn = true; return MCItemHash_PredicateNbt(R, Out.CanPlaceOn); }
	if (Name == TEXT("trim")) { Out.bHasTrim = true; Out.TrimMaterial = MCReg_ReadHolder(TEXT("trim_material"), R); Out.TrimPattern = MCReg_ReadHolder(TEXT("trim_pattern"), R); return true; }
	if (Name == TEXT("instrument")) { Out.bHasInstrument = true; Out.Instrument = MCReg_ReadHolder(TEXT("instrument"), R); return true; }
	if (Name == TEXT("jukebox_playable")) { Out.bHasJukeboxPlayable = true; Out.JukeboxSong = MCReg_ReadHolder(TEXT("jukebox_song"), R); return true; }
	if (Name == TEXT("painting/variant")) { Out.bHasPaintingVariant = true; Out.PaintingVariantId = MCReg_ReadHolder(TEXT("painting_variant"), R); return true; }
	if (Name == TEXT("container")) // list(256) of optional(ItemStackTemplate) (ItemContainerContents.java)
	{
		Out.bHasContainer = true;
		for (int32 N = FMath::Min(R.ReadVarInt(), 256); N > 0; --N)
		{
			if (!R.ReadBool()) continue;
			FMCItemValues::FContained& C = Out.Container.AddDefaulted_GetRef(); C.ItemId = R.ReadVarInt(); C.Count = R.ReadVarInt();
			if (!FMCIVReadTemplatePatch(R, Text, C.Name, C.bHasName)) return false;
		}
		return true;
	}
	switch (GCompTypes[TypeId].Kind)
	{
	case MC_COMP_UNIT:
		if (Name == TEXT("unbreakable")) Out.bUnbreakable = true;
		return true;
	case MC_COMP_VARINT:
	{
		const int32 Val = R.ReadVarInt();
		if (Name == TEXT("damage")) { Out.bHasDamage = true; Out.Damage = Val; }
		else if (Name == TEXT("max_damage")) { Out.bHasMaxDamage = true; Out.MaxDamage = Val; }
		else if (Name == TEXT("map_id")) { Out.bHasMapId = true; Out.MapId = Val; }
		else if (Name == TEXT("ominous_bottle_amplifier")) { Out.bHasOminousBottle = true; Out.OminousAmplifier = Val; }
		return true;
	}
	case MC_COMP_BOOL: R.ReadBool(); return true; // enchantment_glint_override etc.
	case MC_COMP_FLOAT:
		if (Name == TEXT("potion_duration_scale")) { Out.bHasPotionDurationScale = true; Out.PotionDurationScale = R.ReadFloat(); }
		else R.ReadFloat();
		return true;
	case MC_COMP_INT32:
	{
		const int32 Val = R.ReadInt();
		if (Name == TEXT("dyed_color")) { Out.bHasDyedColor = true; Out.DyedColor = Val & 0xFFFFFF; } // RGB mask as MCConnection.cpp:1843
		return true;
	}
	case MC_COMP_IDENT: R.ReadUtf(); return true; // item_model / tooltip_style
	case MC_COMP_REG_VARINT:
	{
		if (Name != TEXT("rarity") && !Name.StartsWith(TEXT("tropical_fish/"))) return FMCIVSkipComp(R, Name);
		const int32 Val = R.ReadVarInt();
		if (Name == TEXT("rarity")) { Out.bHasRarity = true; Out.Rarity = Val; }
		else if (Name == TEXT("tropical_fish/pattern")) { Out.bHasTropicalFish = true; Out.TropicalPattern = Val; }
		else if (Name == TEXT("tropical_fish/base_color")) { Out.bHasTropicalFish = true; Out.TropicalBaseColor = Val; }
		else if (Name == TEXT("tropical_fish/pattern_color")) { Out.bHasTropicalFish = true; Out.TropicalPatternColor = Val; }
		return true;
	}
	case MC_COMP_NBT_TAGGED:
		if (Name == TEXT("writable_book_content") || Name == TEXT("written_book_content")) return FMCIVReadBook(R, Name, Out);
	{
		FNbtTag T;
		if (!FMCNbt_ReadTag(R, T, true)) return false;
		if (Name == TEXT("custom_name")) { Out.bHasCustomName = true; Out.CustomName = Text(T); } // ItemStack.java:836-842
		else if (Name == TEXT("item_name")) { Out.bHasItemName = true; Out.ItemName = Text(T); }
		else if (Name == TEXT("container_loot")) { Out.bHasContainerLoot = true; Out.ContainerLoot = MoveTemp(T); }
		return true;
	}
	case MC_COMP_NBT_LIST: // lore: VarInt count + N Component tags
	{
		const int32 N = R.ReadVarInt();
		Out.bHasLore = true;
		for (int32 i = 0; i < N; ++i)
		{
			FNbtTag T;
			if (!FMCNbt_ReadTag(R, T, true)) return false;
			Out.Lore.Add(Text(T));
		}
		return true;
	}
	case MC_COMP_ENCH_MAP: // ItemEnchantments.java:38-40: VarInt count + (holder varint + VAR_INT level) pairs
	{
		const int32 N = R.ReadVarInt();
		const bool bStored = Name == TEXT("stored_enchantments");
		if (bStored) Out.bHasStoredEnchants = true; else Out.bHasEnchants = true;
		TArray<FMCItemValues::FEnchantment>& Dest = bStored ? Out.StoredEnchants : Out.Enchants;
		for (int32 i = 0; i < N; ++i)
		{
			FMCItemValues::FEnchantment E;
			E.Id = R.ReadVarInt(); E.Level = R.ReadVarInt();
			Dest.Add(E);
		}
		return true;
	}
	case MC_COMP_ATTRMOD: // ItemAttributeModifiers.java:126-135 Entry
	{
		const int32 N = R.ReadVarInt();
		Out.bHasAttrModifiers = true;
		for (int32 i = 0; i < N; ++i)
		{
			FMCItemValues::FAttrModifier M;
			M.AttrId = R.ReadVarInt();       // attribute holder varint
			M.ModName = R.ReadUtf();         // modifier Identifier (AttributeModifier.java:22-30)
			M.Amount = R.ReadDouble();
			M.Operation = R.ReadVarInt();    // AttributeModifier.Operation (AttributeModifier.java:36-39)
			M.SlotGroup = R.ReadVarInt();    // EquipmentSlotGroup (EquipmentSlotGroup.java:13-23)
			M.DisplayType = R.ReadVarInt();  // Display.Type: 0 DEFAULT, 1 HIDDEN, 2 OVERRIDE -> NBT
			if (M.DisplayType == 2) { FNbtTag T; if (!FMCNbt_ReadTag(R, T, true)) return false; }
			Out.AttrModifiers.Add(M);
		}
		return true;
	}
	case MC_COMP_TOOLTIP_DISPLAY: // TooltipDisplay.java:26-33
	{
		Out.bHasTooltipDisplay = true;
		Out.bSplitLines = R.ReadBool();
		Out.bHideTooltip = R.ReadBool();
		const int32 N = R.ReadVarInt();
		for (int32 i = 0; i < N; ++i) Out.HiddenComponents.Add(R.ReadVarInt());
		return true;
	}
	case MC_COMP_POTION: // PotionContents.java:59-67
	{
		Out.bHasPotionContents = true;
		if (R.ReadBool()) Out.PotionId = R.ReadVarInt(); // optional(varint Potion)
		if (R.ReadBool()) Out.PotionColor = R.ReadInt(); // optional(INT custom colour)
		const int32 N = R.ReadVarInt();
		for (int32 i = 0; i < N; ++i) // list(MobEffectInstance); Details recursion (MobEffectInstance.java:426-443)
		{
			FMCItemValues::FEffect E;
			E.Id = R.ReadVarInt();
			for (;;)
			{
				E.Amplifier = R.ReadVarInt(); E.Duration = R.ReadVarInt();
				R.ReadBool(); R.ReadBool(); R.ReadBool();
				if (!R.ReadBool()) break; // optional sub-Details absent
			}
			Out.PotionEffects.Add(E);
		}
		if (R.ReadBool()) { Out.bHasPotionCustomName = true; Out.PotionCustomName = R.ReadUtf(); } // optional(STRING_UTF8)
		return true;
	}
	case MC_COMP_STEW: // SuspiciousStewEffects.java:30-32,:66-68
	{
		const int32 N = R.ReadVarInt();
		Out.bHasStewEffects = true;
		for (int32 i = 0; i < N; ++i) { const int32 Effect = R.ReadVarInt(), Ticks = R.ReadVarInt(); Out.StewEffects.Add(TPair<int32, int32>(Effect, Ticks)); } // one read per statement: C++ does not fix the order of arguments
		return true;
	}
	case MC_COMP_BEE_LIST: // Bees.java: list(entity type varint + NBT + VAR_INT + VAR_INT)
	{
		const int32 N = R.ReadVarInt();
		Out.bHasBees = true;
		for (int32 i = 0; i < N; ++i)
		{
			FMCItemValues::FBee B;
			B.EntityType = R.ReadVarInt();
			if (!FMCNbt_ReadTag(R, B.Data, true)) return false;
			B.A = R.ReadVarInt(); B.B = R.ReadVarInt();
			Out.Bees.Add(MoveTemp(B));
		}
		return true;
	}
	case MC_COMP_BANNER_PATTERNS: // BannerPatternLayers.java:30-32,:88-89
	{
		const int32 N = R.ReadVarInt();
		Out.bHasBannerPatterns = true;
		for (int32 i = 0; i < N; ++i)
		{
			const int32 Pattern = MCReg_ReadHolder(TEXT("banner_pattern"), R);
			const int32 Dye = R.ReadVarInt(); Out.BannerPatterns.Add(TPair<int32, int32>(Pattern, Dye));
		}
		return true;
	}
	case MC_COMP_BLOCK_STATE: // BlockItemStateProperties.java:28-33 map(STRING_UTF8, STRING_UTF8)
	{
		const int32 N = R.ReadVarInt();
		Out.bHasBlockState = true;
		for (int32 i = 0; i < N; ++i) { const FString K = R.ReadUtf(), V = R.ReadUtf(); Out.BlockState.Add(K, V); }
		return true;
	}
	case MC_COMP_FIREWORKS: // Fireworks.java:26-28
	{
		Out.bHasFireworks = true;
		Out.FireworkFlight = R.ReadVarInt();
		for (int32 N = FMath::Min(R.ReadVarInt(), 256); N > 0; --N)
		{
			FMCFireworkExplosion X;
			X.Shape = R.ReadVarInt();
			for (int32 L = FMath::Min(R.ReadVarInt(), 4096); L > 0; --L) X.Colors.Add(R.ReadInt());
			for (int32 L = FMath::Min(R.ReadVarInt(), 4096); L > 0; --L) X.FadeColors.Add(R.ReadInt());
			X.bTrail = R.ReadBool(); X.bTwinkle = R.ReadBool();
			Out.Fireworks.Add(MoveTemp(X));
		}
		return true;
	}
	case MC_COMP_FIREWORK_EXP: // FireworkExplosion.java:40-47
	{
		Out.bHasFireworkExplosion = true;
		Out.FireworkExplosion.Shape = R.ReadVarInt();
		const int32 L = R.ReadVarInt(); for (int32 j = 0; j < L; ++j) Out.FireworkExplosion.Colors.Add(R.ReadInt());
		const int32 E = R.ReadVarInt(); for (int32 j = 0; j < E; ++j) Out.FireworkExplosion.FadeColors.Add(R.ReadInt());
		Out.FireworkExplosion.bTrail = R.ReadBool(); Out.FireworkExplosion.bTwinkle = R.ReadBool();
		return true;
	}
	case MC_COMP_PROFILE: // ResolvableProfile.java:36-40: either(GAME_PROFILE uuid+name | Partial optional name)
	{
		FMCProfile P; P.Read(R); Out.bHasProfile = true; Out.ProfileName = P.Name; Out.bDynamicProfile = P.Dynamic();
		return true;
	}
	case MC_COMP_POT_DECORATIONS: // PotDecorations.java:35-43: 4 x optional(ItemStackTemplate)
	{
		Out.bHasPotDecorations = true;
		for (int32 i = 0; i < 4; ++i)
			if (R.ReadBool())
			{
				Out.PotDecorations[i].bPresent = true;
				Out.PotDecorations[i].ItemId = R.ReadVarInt(); // ItemStackTemplate.java:30-33 item varint
				Out.PotDecorations[i].Count = R.ReadVarInt();  // VAR_INT count (:33)
				if (!FMCIVSkipPatch(R)) return false;
			}
		return true;
	}
	case MC_COMP_ITEM_TEMPLATE_LIST: // charged_projectiles / bundle_contents
	{
		const int32 N = R.ReadVarInt();
		const bool bCharged = Name == TEXT("charged_projectiles");
		if (bCharged) Out.bHasChargedProjectiles = true; else Out.bHasBundleContents = true;
		TArray<int32>& Dest = bCharged ? Out.ChargedProjectiles : Out.BundleContents;
		for (int32 i = 0; i < N; ++i)
		{
			Dest.Add(R.ReadVarInt()); // template item varint
			Dest.Add(R.ReadVarInt()); // VAR_INT count
			if (bCharged) // ChargedProjectiles.java:96-101 matches by item + components; :108-113 getDisplayName shows the template custom_name
			{
				FMCRichText TN;
				bool bHasName = false;
				if (!FMCIVReadTemplatePatch(R, Text, TN, bHasName)) return false;
				Out.ChargedNames.Add(MoveTemp(TN));
				Out.ChargedHasName.Add(bHasName);
			}
			else if (!FMCIVSkipPatch(R)) return false;
		}
		return true;
	}
	case MC_COMP_ITEM_TEMPLATE: // sulfur_cube_content (wire 81): ItemStackTemplate.java:30-37 item varint + VAR_INT count + patch
	{
		const int32 ItemId = R.ReadVarInt();
		R.ReadVarInt(); // VAR_INT count
		if (Name == TEXT("sulfur_cube_content")) // SulfurCubeContent.java:25-30: translatable(...content, create().getHoverName())
		{
			Out.bHasSulfurCube = true;
			Out.SulfurItemId = ItemId;
			return FMCIVReadTemplatePatch(R, Text, Out.SulfurName, Out.bHasSulfurName); // getHoverName = custom_name if present
		}
		return FMCIVSkipPatch(R);
	}
	case MC_COMP_TYPED_ENTITY: // entity_data (61) / block_entity_data (63): EntityType varint + NBT tag
	{
		const int32 Type = R.ReadVarInt();
		FNbtTag T;
		if (!FMCNbt_ReadTag(R, T, true)) return false;
		if (Name == TEXT("entity_data")) { Out.bHasEntityData = true; Out.EntityDataTypeId = Type; } // TypedEntityData.java:198-205 uses the type only
		else { Out.bHasBlockEntityData = true; Out.BlockEntityData = MoveTemp(T); } // Spawner.java:29-38 reads SpawnData.entity.id
		return true;
	}
	case MC_COMP_SIGN_TEXT: // SignText.java:39-49: fixedSizeList(4) NBT (no count prefix) + optional(BOOL + 4 NBT) + DyeColor varint + BOOL glow
	{
		FMCItemValues::FSignText ST;
		for (int32 i = 0; i < 4; ++i) { FNbtTag T; if (!FMCNbt_ReadTag(R, T, true)) return false; ST.Messages[i] = Text(T); }
		if (R.ReadBool()) for (int32 i = 0; i < 4; ++i) { FNbtTag T; if (!FMCNbt_ReadTag(R, T, true)) return false; ST.Filtered[i] = Text(T); }
		else for (int32 i = 0; i < 4; ++i) ST.Filtered[i] = ST.Messages[i]; // load() (:68-72) filteredMessages.orElse(messages)
		ST.Color = R.ReadVarInt();
		ST.bGlow = R.ReadBool();
		if (Name == TEXT("sign_text_front")) { Out.bHasSignFront = true; Out.SignFront = MoveTemp(ST); } // ItemStack.java:910
		else { Out.bHasSignBack = true; Out.SignBack = MoveTemp(ST); } // ItemStack.java:911
		return true;
	}
	}
	return FMCIVSkipComp(R, Name); // everything else
}

bool FMCItemValues::Read(const FMCHudState::FSlot& S, TFunctionRef<FMCRichText(const FNbtTag&)> Text)
{
	*this = FMCItemValues();
	const TArray<uint8>& Patch = S.Ext.Patch;
	if (Patch.Num())
	{
		FMCReader R(Patch.GetData(), Patch.Num());
		const int32 PosCount = R.ReadVarInt(); // DataComponentPatch.java:67
		const int32 NegCount = R.ReadVarInt(); // :68
		for (int32 i = 0; i < PosCount; ++i)
		{
			const int32 TypeId = R.ReadVarInt();
			if (!FMCIVReadEntry(R, TypeId, Text, *this)) return false;
		}
		for (int32 i = 0; i < NegCount; ++i) RemovedIds.Add(R.ReadVarInt()); // :82-85 negative entries carry the type only
	}
	// Defaults for components the patch does not carry: removed ids delete the default too
	// (DataComponentPatch.java getFromPatchAndPrototype; wire ids per GCompTypes, MCItemIcons.generated.h:5179).
	const FString DefaultName = S.ItemId >= 0 && S.ItemId < (int32)GItemCount ? FString(UTF8_TO_TCHAR(GItemNames[S.ItemId])) : FString();
	MCItemDefaultComponents(DefaultName, *this); // prototype default ids + default values (discs, horns, ominous, fireworks)
	for (const int32 Id : RemovedIds) DefaultCompIds.RemoveSingle(Id); // negative patch entries delete prototype defaults too
	if (RemovedIds.Contains(67)) bHasJukeboxPlayable = false;
	if (RemovedIds.Contains(64)) bHasInstrument = false;
	if (RemovedIds.Contains(66)) bHasOminousBottle = false;
	if (RemovedIds.Contains(72)) bHasFireworks = false;
	if (!bHasAttrModifiers && !RemovedIds.Contains(16)) // 16 = attribute_modifiers (MCItemIcons.generated.h:5196)
	{
		MCItemDefaultAttrModifiers(DefaultName, AttrModifiers);
		bHasAttrModifiers = AttrModifiers.Num() > 0;
	}
	if (!bHasRarity && !RemovedIds.Contains(12)) // 12 = rarity (MCItemIcons.generated.h:5192)
	{
		bHasRarity = true;
		Rarity = MCItemDefaultRarity(DefaultName);
	}
	return true;
}

// ---------------------------------------------------------------- defaults ----------------------------------------------------------------

// Default attribute modifiers by item name. Tools/weapons: Items.java:1574-1624 baselines +
// ToolMaterial.java:21-27 attackDamageBonus + ToolMaterial.java:54-67 (ATTACK_DAMAGE/ATTACK_SPEED,
// ADD_VALUE, MAINHAND, modifier ids Item.java:125-126). Armour: Items.java:1637-1696 humanoidArmor +
// ArmorMaterial.java:25-37 + ArmorMaterials.java:12-38 defense/toughness/knockback.
bool MCItemDefaultAttrModifiers(const FString& ItemName, TArray<FMCItemValues::FAttrModifier>& Out)
{
	const FString N = ItemName.ToLower();
	struct FKindBase { const char* Suffix; float Dmg, Speed; };
	// Shared baselines: sword/shovel/pickaxe identical for every material; axe/hoe per material (AxeHoe below).
	static const FKindBase Kinds[] = { { "sword", 3.0f, -2.4f }, { "shovel", 1.5f, -3.0f }, { "pickaxe", 1.0f, -2.8f }, { "axe", 0.0f, 0.0f }, { "hoe", 0.0f, 0.0f }, { "spear", 0.0f, 0.0f } }; // Items.java:1574-1624
	struct FAMBase { const char* Mat; const char* Kind; float Dmg, Speed; };
	static const FAMBase AxeHoe[] = { // axe/hoe baselines per material (Items.java:1583-1624)
		{ "wood", "axe", 6.0f, -3.2f }, { "copper", "axe", 7.0f, -3.2f }, { "stone", "axe", 7.0f, -3.2f }, { "gold", "axe", 6.0f, -3.0f }, { "iron", "axe", 6.0f, -3.1f }, { "diamond", "axe", 5.0f, -3.0f }, { "netherite", "axe", 5.0f, -3.0f },
		{ "wood", "hoe", 0.0f, -3.0f }, { "copper", "hoe", -1.0f, -2.0f }, { "stone", "hoe", -1.0f, -2.0f }, { "gold", "hoe", 0.0f, -3.0f }, { "iron", "hoe", -2.0f, -1.0f }, { "diamond", "hoe", -3.0f, 0.0f }, { "netherite", "hoe", -4.0f, 0.0f } };
	struct FMatBonus { const char* Mat; float Bonus; };
	static const FMatBonus Bonuses[] = { { "wood", 0.0f }, { "stone", 1.0f }, { "copper", 1.0f }, { "iron", 2.0f }, { "diamond", 3.0f }, { "gold", 0.0f }, { "netherite", 4.0f } }; // ToolMaterial.java:21-27
	auto AddWeapon = [&Out](double Dmg, double Speed)
	{
		FMCItemValues::FAttrModifier M;
		M.AttrId = 3; M.ModName = TEXT("minecraft:base_attack_damage"); M.Amount = Dmg; M.Operation = 0; M.SlotGroup = 1; M.DisplayType = 0; // attack_damage, ADD_VALUE, MAINHAND
		Out.Add(M);
		M.AttrId = 5; M.ModName = TEXT("minecraft:base_attack_speed"); M.Amount = Speed; // attack_speed
		Out.Add(M);
		return true;
	};
	if (N == TEXT("mace")) return AddWeapon(5.0, -3.4f);    // MaceItem.java:39-44
	if (N == TEXT("trident")) return AddWeapon(8.0, -2.9f); // TridentItem.java:40-45
	struct FSpear { const char* Mat; float Duration; };
	static const FSpear Spears[] = { { "wood", 0.65f }, { "stone", 0.75f }, { "copper", 0.85f }, { "iron", 0.95f }, { "gold", 0.95f }, { "diamond", 1.05f }, { "netherite", 1.15f } }; // Items.java:2440-2458
	for (const FKindBase& K : Kinds)
	{
		const FString Suffix = UTF8_TO_TCHAR(K.Suffix);
		if (!N.EndsWith(Suffix)) continue;
		FString Mat = N.Left(N.Len() - Suffix.Len()); // "wooden_sword" -> "wooden", "golden_axe" -> "golden"
		if (!Mat.RemoveFromEnd(TEXT("_"))) continue; // "sword" alone or "...pickaxe" for "axe"
		if (Mat == TEXT("wooden")) Mat = TEXT("wood");
		else if (Mat == TEXT("golden")) Mat = TEXT("gold");
		float Dmg = K.Dmg, Speed = K.Speed;
		if (Suffix == TEXT("axe") || Suffix == TEXT("hoe")) // axe/hoe vary per material
			for (const FAMBase& AB : AxeHoe)
				if (Mat == UTF8_TO_TCHAR(AB.Mat) && Suffix == UTF8_TO_TCHAR(AB.Kind)) { Dmg = AB.Dmg; Speed = AB.Speed; }
		float Bonus = 0.0f;
		for (const FMatBonus& MB : Bonuses)
			if (Mat == UTF8_TO_TCHAR(MB.Mat)) { Bonus = MB.Bonus; break; }
		if (Suffix == TEXT("spear")) for (const FSpear& Sp : Spears) if (Mat == UTF8_TO_TCHAR(Sp.Mat)) Speed = 1.0f / Sp.Duration - 4.0f; // Item.java:556-575
		return AddWeapon(Dmg + Bonus, Speed); // ToolMaterial.java:54-67
	}
	// Armour pieces (Items.java:1637-1696 humanoidArmor; defense table ArmorMaterials.java:12-38 boots/legs/chest/helm).
	struct FArmorMat { const char* Mat; int Boots, Legs, Chest, Helm; float Toughness, Knockback; };
	static const FArmorMat Armors[] = {
		{ "leather", 1, 2, 3, 1, 0.0f, 0.0f }, { "copper", 1, 3, 4, 2, 0.0f, 0.0f }, { "chainmail", 1, 4, 5, 2, 0.0f, 0.0f }, { "iron", 2, 5, 6, 2, 0.0f, 0.0f },
		{ "gold", 1, 3, 5, 2, 0.0f, 0.0f }, { "diamond", 3, 6, 8, 3, 2.0f, 0.0f }, { "turtle", 2, 5, 6, 2, 0.0f, 0.0f }, { "netherite", 3, 6, 8, 3, 3.0f, 0.1f } };
	struct FArmorType { const char* Suffix; int SlotGroup; };
	static const FArmorType Types[] = { { "helmet", 7 }, { "chestplate", 6 }, { "leggings", 5 }, { "boots", 4 } }; // slot group HEAD=7 CHEST=6 LEGS=5 FEET=4 (EquipmentSlotGroup.java:17-20)
	for (const FArmorType& T : Types)
	{
		const FString Suffix = UTF8_TO_TCHAR(T.Suffix);
		if (!N.EndsWith(Suffix)) continue;
		FString Mat = N.Left(N.Len() - Suffix.Len()); Mat.RemoveFromEnd(TEXT("_")); if (Mat == TEXT("golden")) Mat = TEXT("gold");
		for (const FArmorMat& A : Armors)
		{
			if (Mat != UTF8_TO_TCHAR(A.Mat)) continue;
			const int Defense = Suffix == TEXT("helmet") ? A.Helm : Suffix == TEXT("chestplate") ? A.Chest : Suffix == TEXT("leggings") ? A.Legs : A.Boots;
			// ArmorMaterial.java:25-37: ARMOR + ARMOR_TOUGHNESS (+ KNOCKBACK_RESISTANCE when > 0), same modifier id "armor.<type>" (:29-31).
			FMCItemValues::FAttrModifier M;
			M.AttrId = 1; // armor
			M.ModName = FString::Printf(TEXT("minecraft:armor.%s"), *Suffix); // ArmorType names helmet/chestplate/leggings/boots (ArmorType.java:8-11)
			M.Amount = Defense; M.Operation = 0; M.SlotGroup = T.SlotGroup; M.DisplayType = 0;
			Out.Add(M);
			M.AttrId = 2; // armor_toughness
			M.Amount = A.Toughness; // armor_toughness reuses the same modifier id (ArmorMaterial.java:30-31)
			Out.Add(M);
			if (A.Knockback > 0.0f) { M.AttrId = 20; M.Amount = A.Knockback; Out.Add(M); } // knockback_resistance, netherite only (ArmorMaterials.java:36-37)
			return true;
		}
	}
	// Animal armour: ArmorType.BODY (ArmorMaterials.java makeDefense, last value).
	struct FBody { const char* Mat; int Defense; float Toughness, Knockback; };
	static const FBody Bodies[] = { { "leather", 3, 0.0f, 0.0f }, { "copper", 4, 0.0f, 0.0f }, { "iron", 5, 0.0f, 0.0f }, { "golden", 7, 0.0f, 0.0f }, { "diamond", 11, 2.0f, 0.0f }, { "netherite", 19, 3.0f, 0.1f }, { "wolf", 11, 0.0f, 0.0f } };
	FString Mat = N;
	if (Mat.RemoveFromEnd(TEXT("_horse_armor")) || Mat.RemoveFromEnd(TEXT("_nautilus_armor")) || (N == TEXT("wolf_armor") && Mat.RemoveFromEnd(TEXT("_armor"))))
		for (const FBody& B : Bodies)
		{
			if (Mat != UTF8_TO_TCHAR(B.Mat)) continue;
			FMCItemValues::FAttrModifier M; M.ModName = TEXT("minecraft:armor.body"); M.Operation = 0; M.SlotGroup = 9; M.DisplayType = 0; // BODY
			M.AttrId = 1; M.Amount = B.Defense; Out.Add(M);
			M.AttrId = 2; M.Amount = B.Toughness; Out.Add(M);
			if (B.Knockback > 0.0f) { M.AttrId = 20; M.Amount = B.Knockback; Out.Add(M); }
			return true;
		}
	return false; // not a tool or armour piece: no default attribute modifiers
}

// Default rarity by item name: items registered with .rarity(...) in Items.java; everything else is COMMON
// (Rarity.java:11-14 COMMON=0 UNCOMMON=1 RARE=2 EPIC=3; Item.Properties.rarity sets the component, Item.java:445-447).
int32 MCItemDefaultRarity(const FString& ItemName)
{
	const FString N = ItemName.ToLower();
	static const TArray<FString> Epic = { TEXT("heavy_core"), TEXT("dragon_egg"), TEXT("command_block"), TEXT("barrier"), TEXT("light"), TEXT("repeating_command_block"), TEXT("chain_command_block"), TEXT("structure_void"), TEXT("elytra"), TEXT("structure_block"), TEXT("jigsaw"), TEXT("test_block"), TEXT("test_instance_block"), TEXT("command_block_minecart"), TEXT("dragon_head"), TEXT("knowledge_book"), TEXT("debug_stick"), TEXT("mace"), TEXT("silence_armor_trim_smithing_template") }; // Items.java:268,948,991,1027,1029,1089,1092,1103,1500,1532,1534,1539,1542,2348,2289,2468,2475,2214,2808
	static const TArray<FString> Rare = { TEXT("beacon"), TEXT("enchanted_golden_apple"), TEXT("wither_skeleton_skull"), TEXT("nether_star"), TEXT("enchanted_book"), TEXT("trident"), TEXT("music_disc_creator"), TEXT("music_disc_lava_chicken"), TEXT("music_disc_other_side"), TEXT("music_disc_pigstep"), TEXT("skull_banner_pattern"), TEXT("mojang_banner_pattern"), TEXT("flow_banner_pattern"), TEXT("guster_banner_pattern"), TEXT("ward_armor_trim_smithing_template"), TEXT("eye_armor_trim_smithing_template"), TEXT("vex_armor_trim_smithing_template"), TEXT("spire_armor_trim_smithing_template") }; // Items.java:993,1705,2257,2304,2321,2553,2495,2507,2531,2540,2605,2612,2632,2640,2781,2784,2787,2799
	static const TArray<FString> Uncommon = { TEXT("sniffer_egg"), TEXT("conduit"), TEXT("chainmail_helmet"), TEXT("chainmail_chestplate"), TEXT("chainmail_leggings"), TEXT("chainmail_boots"), TEXT("recovery_compass"), TEXT("experience_bottle"), TEXT("skeleton_skull"), TEXT("player_head"), TEXT("zombie_head"), TEXT("creeper_head"), TEXT("piglin_head"), TEXT("totem_of_undying"), TEXT("netherite_upgrade_smithing_template"), TEXT("disc_fragment_5"), TEXT("nautilus_shell"), TEXT("heart_of_the_sea"), TEXT("dragon_breath"), TEXT("creeper_banner_pattern"), TEXT("piglin_banner_pattern"), TEXT("goat_horn"), TEXT("echo_shard"), TEXT("ominous_bottle"), TEXT("music_disc_13"), TEXT("music_disc_cat"), TEXT("music_disc_blocks"), TEXT("music_disc_bounce"), TEXT("music_disc_chirp"), TEXT("music_disc_creator_music_box"), TEXT("music_disc_far"), TEXT("music_disc_flurry"), TEXT("music_disc_mall"), TEXT("music_disc_mellohi"), TEXT("music_disc_stal"), TEXT("music_disc_strad"), TEXT("music_disc_ward"), TEXT("music_disc_11"), TEXT("music_disc_wait"), TEXT("music_disc_relic"), TEXT("music_disc_5"), TEXT("music_disc_tears"), TEXT("music_disc_precipice"), TEXT("sentry_armor_trim_smithing_template"), TEXT("dune_armor_trim_smithing_template"), TEXT("coast_armor_trim_smithing_template"), TEXT("wild_armor_trim_smithing_template"), TEXT("tide_armor_trim_smithing_template"), TEXT("snout_armor_trim_smithing_template"), TEXT("rib_armor_trim_smithing_template"), TEXT("wayfinder_armor_trim_smithing_template"), TEXT("shaper_armor_trim_smithing_template"), TEXT("raiser_armor_trim_smithing_template"), TEXT("host_armor_trim_smithing_template"), TEXT("flow_armor_trim_smithing_template"), TEXT("bolt_armor_trim_smithing_template"), TEXT("angler_pottery_sherd"), TEXT("archer_pottery_sherd"), TEXT("arms_up_pottery_sherd"), TEXT("blade_pottery_sherd"), TEXT("brewer_pottery_sherd"), TEXT("burn_pottery_sherd"), TEXT("danger_pottery_sherd"), TEXT("explorer_pottery_sherd"), TEXT("flow_pottery_sherd"), TEXT("friend_pottery_sherd"), TEXT("guster_pottery_sherd"), TEXT("heart_pottery_sherd"), TEXT("heartbreak_pottery_sherd"), TEXT("howl_pottery_sherd"), TEXT("miner_pottery_sherd"), TEXT("mourner_pottery_sherd"), TEXT("plenty_pottery_sherd"), TEXT("prize_pottery_sherd"), TEXT("scrape_pottery_sherd"), TEXT("sheaf_pottery_sherd"), TEXT("shelter_pottery_sherd"), TEXT("skull_pottery_sherd"), TEXT("snort_pottery_sherd") }; // Items.java:1132,1190,1654-1663,1984,2197,2248,2263,2270,2280,2296,2387,2462,2548,2560,2568,2598,2625,2658,2763,2917,2480-2546,2766-2820,2823-2889
	if (Epic.Contains(N)) return 3;
	if (Rare.Contains(N)) return 2;
	if (Uncommon.Contains(N)) return 1;
	return 0;
}

// Prototype default component ids per item name + default VALUES for components the wire patch never carries.
// Java: ItemStack.components = PatchedDataComponentMap = prototype defaults merged with the patch (ItemStack.java:941,
// PatchedDataComponentMap.java:188-196); the wire only sends the patch (DataComponentPatch.java:64-93).
// The lists come from the game itself: Data/mcitemdefaults.txt (Tools/java/DumpItemDefaults.java), one line per item: name, ids, default song, default instrument.
void MCItemDefaultComponents(const FString& ItemName, FMCItemValues& Out)
{
	struct FDef { TArray<int32> Ids; FString Song, Horn; };
	static const TMap<FString, FDef> Defs = []
	{
		TMap<FString, FDef> M; TArray<FString> Lines; FFileHelper::LoadFileToStringArray(Lines, *(FPaths::ProjectContentDir() / TEXT("MCUnreal/Data/mcitemdefaults.txt")));
		for (const FString& L : Lines)
		{
			TArray<FString> C, Ids; L.ParseIntoArray(C, TEXT("\t"), false); if (C.Num() < 4) continue;
			FDef& D = M.Add(C[0]); D.Song = C[2]; D.Horn = C[3]; C[1].ParseIntoArray(Ids, TEXT(",")); for (const FString& Id : Ids) D.Ids.Add(FCString::Atoi(*Id));
		}
		return M;
	}();
	FString N = ItemName.ToLower(); N.RemoveFromStart(TEXT("minecraft:"));
	const FDef* D = Defs.Find(N); if (!D) return;
	Out.DefaultCompIds = D->Ids;
	if (!D->Song.IsEmpty() && !Out.bHasJukeboxPlayable) { Out.bHasJukeboxPlayable = true; Out.DefaultSong = D->Song; }
	if (!D->Horn.IsEmpty() && !Out.bHasInstrument) { Out.bHasInstrument = true; Out.DefaultInstrument = D->Horn; }
	if (D->Ids.Contains(66) && !Out.bHasOminousBottle) { Out.bHasOminousBottle = true; Out.OminousAmplifier = 0; }
	if (D->Ids.Contains(72) && !Out.bHasFireworks) { Out.bHasFireworks = true; Out.FireworkFlight = 1; } // Fireworks(1, List.of())
}
