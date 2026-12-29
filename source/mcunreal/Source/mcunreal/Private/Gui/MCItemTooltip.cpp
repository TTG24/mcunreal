// MCItemTooltip.cpp — Q191: item tooltip lines, port of ItemStack.java:865-955 (getTooltipLines + addDetailsToTooltip)
// and of every TooltipProvider component it visits, in source order.
#include "Gui/MCItemTooltip.h"
#include "Net/MCRegistryData.h"
#include "Net/MCProtocol.h" // GMC264TickRateManager.TickRate — the tickrate MobEffectUtil.formatDuration divides by (PotionContents.java:248)
#include "Net/MCConnection.h"  // UMCConnection::HasEnabledFeature — the world's enabled feature flags (MCConnection.h:310)
#include "Sound/MCSoundLoops.h" // MCSound_Connection(): the world's connection, null outside a world (MCSoundLoops.h:31)
#include "World/MCItemModels.h"
#include "Gui/MCTooltip.h"
#include "Gui/MCEffectIcons.h"
#include "Gui/MCItemValues.h"
#include "Gui/MCRichText.h"
#include "Entity/MCFlatEntities.h" // MCPainting_FindVariant: painting variant width/height (MCFlatEntities.h:19-26)
#include "Net/MCTagStore.h"
#include "World/MCMapStore.h"
#include "Generated/MCItemIcons.generated.h"
#include "Generated/MCMenuRules.generated.h" // GBlocks: block names by id
#include "Gui/MCGameScreens.h" // GMCGameScreens.WorldDifficulty: the synced difficulty (MCConnection.cpp:2908) for the peaceful egg line
#include "Entity/MCEntityTypeIds.generated.h" // MCEntityTypes::ResolveEntityTypeName: entity_type net-id -> name (server omits the registry in 26.4)
FString MCEntity_RegistryName(const TCHAR* Registry, int32 Id); // MCConnection.cpp: a synced registry entry by number

using namespace MCItemIcons;

namespace
{
	// ChatFormatting hex colours (ChatFormatting.java).
	const int32 MCIT_C_WHITE = 0xFFFFFF, MCIT_C_GRAY = 0xAAAAAA, MCIT_C_DARK_GRAY = 0x555555;
	const int32 MCIT_C_BLUE = 0x5555FF, MCIT_C_RED = 0xFF5555, MCIT_C_DARK_GREEN = 0x00AA00, MCIT_C_DARK_PURPLE = 0xAA00AA;
	const int32 MCIT_C_YELLOW = 0xFFFF55; // ChatFormatting.YELLOW, painting title style (PaintingVariants.java:131)

	// Rarity.java:11-14 colours: COMMON 0xFFFFFF, UNCOMMON 0xFFFF55, RARE 0x55FFFF, EPIC 0xFF55FF.
	const int32 MCIT_RarityColor[4] = { 0xFFFFFF, 0xFFFF55, 0x55FFFF, 0xFF55FF };

	FMCTextRun MCIT_Run(const FString& Text, int32 Color, bool bItalic = false)
	{
		FMCTextRun R; R.Text = Text; R.Color = Color; R.bHasColor = true; R.bItalic = bItalic; return R;
	}

	FMCTextRun MCIT_RunPlain(const FString& Text) // unstyled run: inherits whatever style the root carries, as Component.literal does
	{
		FMCTextRun R; R.Text = Text; return R;
	}

	// ComponentUtils.mergeStyles root-style merge (ComponentUtils.java:23-34): the style lands on the root,
	// children inherit it unless they carry their own; in the run model that is "fill uncoloured runs, force italic".
	void MCIT_Apply(FMCRichText& Line, int32 Color, bool bItalic)
	{
		for (FMCTextRun& R : Line)
		{
			if (!R.bHasColor) { R.Color = Color; R.bHasColor = true; }
			if (bItalic) R.bItalic = true;
		}
	}

	// TranslatableContents with %s args substituted in order (Component.translatable(key, Object... args)).
	FString MCIT_Lang(const TCHAR* Key, const TArray<FString>& Args)
	{
		FString S = MCLang(Key);
		for (const FString& A : Args)
		{
			const int32 Idx = S.Find(TEXT("%s"), ESearchCase::CaseSensitive);
			if (Idx == INDEX_NONE) break;
			S = S.Left(Idx) + A + S.Mid(Idx + 2);
		}
		return S;
	}

	// TooltipDisplay.shows (TooltipDisplay.java:52-54): !hideTooltip && !hiddenComponents.contains; no component -> DEFAULT shows everything.
	bool MCIT_Shows(const FMCItemValues& V, int32 CompId)
	{
		return !V.bHasTooltipDisplay || (!V.bHideTooltip && !V.HiddenComponents.Contains(CompId));
	}

	// ItemAttributeModifiers.ATTRIBUTE_MODIFIER_FORMAT (ItemAttributeModifiers.java:42): DecimalFormat("#.##", ROOT).
	FString MCIT_Format(double V)
	{
		FString S = FString::Printf(TEXT("%.2f"), V);
		while (S.EndsWith(TEXT("0"))) S.LeftChopInline(1);
		if (S.EndsWith(TEXT("."))) S.LeftChopInline(1);
		return S == TEXT("-0") ? FString(TEXT("0")) : S;
	}

	// StringUtil.formatTickDuration (StringUtil.java:14-21). Tickrate: PotionContents.java:248 passes context.tickRate(),
	// which is level.tickRateManager().tickrate() with a level (Item.java:788-790) — the GMC264TickRateManager replica (MCProtocol.h:386-388), not a fixed 20.
	FString MCIT_FormatTickDuration(int32 Ticks)
	{
		int32 Seconds = FMath::FloorToInt((float)Ticks / GMC264TickRateManager.TickRate); // Mth.floor(ticks / tickrate), float division then floor (StringUtil.java:15)
		int32 Minutes = Seconds / 60;
		Seconds %= 60;
		int32 Hours = Minutes / 60;
		Minutes %= 60;
		return Hours > 0
			? FString::Printf(TEXT("%02d:%02d:%02d"), Hours, Minutes, Seconds)
			: FString::Printf(TEXT("%02d:%02d"), Minutes, Seconds);
	}

	FString MCIT_ItemPath(int32 ItemId) { return (ItemId >= 0 && (uint32)ItemId < GItemCount) ? FString(UTF8_TO_TCHAR(GItemNames[ItemId])) : FString(); }

	// "namespace:path" -> path (BuiltInRegistries keys render as their toString, tooltip code uses the bare path in lang keys).
	FString MCIT_StripNamespace(const FString& Id)
	{
		const int32 Colon = Id.Find(TEXT(":"));
		return Colon != INDEX_NONE ? Id.Mid(Colon + 1) : Id;
	}

	// EntityType.Builder.notInPeaceful() registrations (EntityTypes.java, 39 entries; EntityType.java:601-604
	// flips allowedInPeaceful to false, default true). TypedEntityData.java:201 tests it for the peaceful egg line.
	bool MCIT_NotInPeaceful(int32 EntityTypeId)
	{
		const char* N = MCEntityTypes::ResolveEntityTypeName(EntityTypeId);
		if (!N) return false;
		static const TCHAR* Blocked[] = {
			TEXT("blaze"), TEXT("bogged"), TEXT("breeze"), TEXT("cave_spider"), TEXT("creaking"), TEXT("creeper"),
			TEXT("drowned"), TEXT("elder_guardian"), TEXT("enderman"), TEXT("endermite"), TEXT("evoker"), TEXT("frostbite"),
			TEXT("ghast"), TEXT("giant"), TEXT("guardian"), TEXT("hoglin"), TEXT("husk"), TEXT("illusioner"),
			TEXT("magma_cube"), TEXT("parched"), TEXT("phantom"), TEXT("piglin_brute"), TEXT("pillager"), TEXT("ravager"),
			TEXT("silverfish"), TEXT("skeleton"), TEXT("slime"), TEXT("spider"), TEXT("stray"), TEXT("vex"),
			TEXT("vindicator"), TEXT("warden"), TEXT("witch"), TEXT("wither"), TEXT("wither_skeleton"), TEXT("zoglin"),
			TEXT("zombie"), TEXT("zombie_villager"), TEXT("zombified_piglin")
		};
		const FString Name = UTF8_TO_TCHAR(N);
		for (const TCHAR* B : Blocked) if (Name == B) return true;
		return false;
	}

	// --- Attributes.java:16-67, registration order = wire ids 0-39. Sentiment: 0 POSITIVE, 1 NEUTRAL, 2 NEGATIVE ---
	struct FMCITAttribute { const TCHAR* Path; uint8 Sentiment; };
	const FMCITAttribute MCIT_Attributes[] = {
		{ TEXT("air_drag_modifier"), 0 },              // Attributes.java:16
		{ TEXT("armor"), 0 },                          // :20
		{ TEXT("armor_toughness"), 0 },                // :24
		{ TEXT("attack_damage"), 0 },                  // :28
		{ TEXT("attack_knockback"), 0 },               // :32
		{ TEXT("attack_speed"), 0 },                    // :36
		{ TEXT("below_name_distance"), 0 },             // :40
		{ TEXT("block_break_speed"), 0 },               // :44
		{ TEXT("block_interaction_range"), 0 },         // :48
		{ TEXT("bounciness"), 0 },                      // :52
		{ TEXT("burning_time"), 2 },                    // :56 NEGATIVE
		{ TEXT("camera_distance"), 0 },                 // :60
		{ TEXT("explosion_knockback_resistance"), 0 },  // :64
		{ TEXT("entity_interaction_range"), 0 },        // :68
		{ TEXT("fall_damage_multiplier"), 2 },          // :72 NEGATIVE
		{ TEXT("flying_speed"), 0 },                    // :76
		{ TEXT("follow_range"), 0 },                    // :80
		{ TEXT("friction_modifier"), 0 },               // :84
		{ TEXT("gravity"), 1 },                         // :88 NEUTRAL
		{ TEXT("jump_strength"), 0 },                   // :92
		{ TEXT("knockback_resistance"), 0 },            // :96
		{ TEXT("luck"), 0 },                            // :100
		{ TEXT("max_absorption"), 0 },                  // :104
		{ TEXT("max_health"), 0 },                      // :108
		{ TEXT("mining_efficiency"), 0 },               // :112
		{ TEXT("movement_efficiency"), 0 },             // :116
		{ TEXT("movement_speed"), 0 },                  // :120
		{ TEXT("name_tag_distance"), 0 },               // :124
		{ TEXT("oxygen_bonus"), 0 },                    // :128
		{ TEXT("safe_fall_distance"), 0 },              // :132
		{ TEXT("scale"), 1 },                           // :136 NEUTRAL
		{ TEXT("sneaking_speed"), 0 },                  // :140
		{ TEXT("spawn_reinforcements"), 0 },            // :144
		{ TEXT("step_height"), 0 },                     // :148
		{ TEXT("submerged_mining_speed"), 0 },          // :152
		{ TEXT("sweeping_damage_ratio"), 0 },           // :156
		{ TEXT("tempt_range"), 0 },                     // :160
		{ TEXT("water_movement_efficiency"), 0 },       // :164
		{ TEXT("waypoint_transmit_range"), 1 },         // :168 NEUTRAL
		{ TEXT("waypoint_receive_range"), 1 },          // :172 NEUTRAL
	};

	const TCHAR* MCIT_AttrPath(int32 AttrId)
	{
		return (AttrId >= 0 && AttrId < (int32)UE_ARRAY_COUNT(MCIT_Attributes)) ? MCIT_Attributes[AttrId].Path : TEXT("unknown");
	}

	// Attribute.Sentiment.getStyle (Attribute.java:52-64): POSITIVE increase?BLUE:RED, NEUTRAL GRAY, NEGATIVE increase?RED:BLUE.
	int32 MCIT_SentimentColor(int32 AttrId, bool bIncrease)
	{
		const uint8 Sent = (AttrId >= 0 && AttrId < (int32)UE_ARRAY_COUNT(MCIT_Attributes)) ? MCIT_Attributes[AttrId].Sentiment : 0;
		if (Sent == 1) return MCIT_C_GRAY;
		const bool bPos = Sent == 0;
		return (bPos == bIncrease) ? MCIT_C_BLUE : MCIT_C_RED;
	}

	// ItemAttributeModifiers.Display.Default.apply (ItemAttributeModifiers.java:158-212), player base values per the card:
	// base_attack_damage (Item.java:125) = 1, base_attack_speed (Item.java:126 / Attributes.java:9) = 4.
	FMCRichText MCIT_AttrLine(int32 AttrId, double Amount, int32 Op, const FString& ModName = FString())
	{
		FMCRichText Line;
		bool bWithBase = false;
		if (ModName == TEXT("minecraft:base_attack_damage")) { Amount += 1.0; bWithBase = true; }
		else if (ModName == TEXT("minecraft:base_attack_speed")) { Amount += 4.0; bWithBase = true; }
		double Display = Amount;
		if (Op == 1 || Op == 2) Display = Amount * 100.0;        // :167-171 ADD_MULTIPLIED_BASE / ADD_MULTIPLIED_TOTAL
		else if (AttrId == 20) Display = Amount * 10.0;          // :172-174 KNOCKBACK_RESISTANCE
		const TCHAR* OpId = Op == 1 ? TEXT("1") : (Op == 2 ? TEXT("2") : TEXT("0")); // AttributeModifier.java:36-39
		const FString AttrDesc = MCLang(*FString::Printf(TEXT("attribute.name.%s"), MCIT_AttrPath(AttrId)));
		if (bWithBase)
		{
			Line.Add(MCIT_Run(TEXT(" ") + MCIT_Lang(*FString::Printf(TEXT("attribute.modifier.equals.%s"), OpId), { MCIT_Format(Display), AttrDesc }), MCIT_C_DARK_GREEN)); // :180-186 space().append(...).DARK_GREEN
		}
		else if (Amount > 0)
		{
			Line.Add(MCIT_Run(MCIT_Lang(*FString::Printf(TEXT("attribute.modifier.plus.%s"), OpId), { MCIT_Format(Display), AttrDesc }), MCIT_SentimentColor(AttrId, true)));  // :188-193
		}
		else if (Amount < 0)
		{
			Line.Add(MCIT_Run(MCIT_Lang(*FString::Printf(TEXT("attribute.modifier.take.%s"), OpId), { MCIT_Format(-Display), AttrDesc }), MCIT_SentimentColor(AttrId, false))); // :194-199
		}
		return Line; // amount == 0 -> nothing (:200-202)
	}

	// --- Enchantment.java wire order 0-42 (Enchantments.java registration). bMaxLevelOne: getMaxLevel() == 1 ---
	const TCHAR* MCIT_EnchantNames[] = {
		TEXT("protection"), TEXT("fire_protection"), TEXT("feather_falling"), TEXT("blast_protection"), TEXT("projectile_protection"),
		TEXT("respiration"), TEXT("aqua_affinity"), TEXT("thorns"), TEXT("depth_strider"), TEXT("frost_walker"),
		TEXT("binding_curse"), TEXT("soul_speed"), TEXT("swift_sneak"), TEXT("sharpness"), TEXT("smite"),
		TEXT("bane_of_arthropods"), TEXT("knockback"), TEXT("fire_aspect"), TEXT("looting"), TEXT("sweeping_edge"),
		TEXT("efficiency"), TEXT("silk_touch"), TEXT("unbreaking"), TEXT("fortune"), TEXT("power"),
		TEXT("punch"), TEXT("flame"), TEXT("infinity"), TEXT("luck_of_the_sea"), TEXT("lure"),
		TEXT("loyalty"), TEXT("impaling"), TEXT("riptide"), TEXT("lunge"), TEXT("channeling"),
		TEXT("multishot"), TEXT("quick_charge"), TEXT("piercing"), TEXT("density"), TEXT("breach"),
		TEXT("wind_burst"), TEXT("mending"), TEXT("vanishing_curse"),
	};
	bool MCIT_EnchantMaxLevelOne(int32 Id) // Enchantments.java: maxLevel 1 set
	{
		return Id == 6 || Id == 10 || Id == 21 || Id == 26 || Id == 27 || Id == 34 || Id == 35 || Id == 41 || Id == 42;
	}

	// The enchantment registry is sent by the server, so wire ids follow ITS order: name first, then our table's index.
	using FMCITRegName = TFunctionRef<FString(const TCHAR* Registry, int32 Id)>;
	FString MCIT_EnchantName(int32 WireId, FMCITRegName RegName)
	{
		const FString Full = RegName(TEXT("minecraft:enchantment"), WireId);
		if (!Full.IsEmpty()) return Full;
		return WireId >= 0 && WireId < (int32)UE_ARRAY_COUNT(MCIT_EnchantNames) ? FString(TEXT("minecraft:")) + MCIT_EnchantNames[WireId] : FString();
	}
	int32 MCIT_EnchantIndex(const FString& FullName)
	{
		FString N = FullName; N.RemoveFromStart(TEXT("minecraft:"));
		for (int32 i = 0; i < (int32)UE_ARRAY_COUNT(MCIT_EnchantNames); ++i) if (N == MCIT_EnchantNames[i]) return i;
		return -1;
	}

	// Enchantment.getFullname (Enchantment.java:173-186): description copy, curse tag -> RED else GRAY root style,
	// then SPACE + translatable("enchantment.level."+level) when level != 1 || maxLevel != 1 — the unstyled level
	// run inherits the root colour at render, so the whole line carries one colour here.
	FMCRichText MCIT_EnchantLine(int32 Id, int32 Level, FMCITRegName RegName)
	{
		const FString Full = MCIT_EnchantName(Id, RegName);
		if (Full.IsEmpty()) return FMCRichText();
		if (MCReg_Find(TEXT("enchantment"), Full)) return MCReg_EnchantName(Id, Level); // description and max_level of a data pack
		FString Name = MCLang(*(FString(TEXT("enchantment.")) + (Full.Contains(TEXT(":")) ? Full : TEXT("minecraft:") + Full).Replace(TEXT(":"), TEXT(".")).Replace(TEXT("/"), TEXT("."))));
		if (Level != 1 || !MCIT_EnchantMaxLevelOne(MCIT_EnchantIndex(Full)))
		{
			Name += TEXT(" ");
			Name += MCLang(*FString::Printf(TEXT("enchantment.level.%d"), Level));
		}
		FMCRichText Line = MCPlainText(Name);
		const bool bCurse = GMCTags.Has(TEXT("minecraft:enchantment"), TEXT("minecraft:curse"), Id); // :177-180
		MCIT_Apply(Line, bCurse ? MCIT_C_RED : MCIT_C_GRAY, false);
		return Line;
	}

	// ItemEnchantments.addToTooltip (ItemEnchantments.java:58-76): tooltip_order tag first (level > 0 only),
	// then the remaining wire-order entries with NO level check — the filter is tag membership, not "already printed".
	TArray<FMCRichText> MCIT_EnchantLines(const TArray<FMCItemValues::FEnchantment>& Encs, FMCITRegName RegName)
	{
		TArray<FMCRichText> Lines;
		const TArray<int32>* Order = GMCTags.Find(TEXT("minecraft:enchantment"), TEXT("minecraft:tooltip_order")); // :59
		if (Order)
		{
			for (int32 EId : *Order)
			{
				for (const FMCItemValues::FEnchantment& E : Encs)
				{
					if (E.Id == EId && E.Level > 0) { Lines.Add(MCIT_EnchantLine(EId, E.Level, RegName)); break; } // getInt(enchantment) default 0
				}
			}
		}
		for (const FMCItemValues::FEnchantment& E : Encs)
		{
			if (!Order || !Order->Contains(E.Id)) Lines.Add(MCIT_EnchantLine(E.Id, E.Level, RegName));
		}
		return Lines;
	}

	// --- Enchantment attribute effects (Enchantments.java attributeEffects, exact slot-group equality,
	// modifier id "minecraft:enchantment.<name>", Display.attributeModifiers, soul_speed excluded). ---
	struct FMCITEnchantAttr { int32 EnchId, SlotGroup, AttrId, Op; };
	const FMCITEnchantAttr MCIT_EnchantAttrs[] = {
		{ 1, 8, 10, 0 },   // fire_protection: ARMOR BURNING_TIME -0.15*level ADD_VALUE
		{ 3, 8, 12, 0 },   // blast_protection: ARMOR EXPLOSION_KNOCKBACK_RESISTANCE 0.15*level
		{ 5, 7, 28, 0 },   // respiration: HEAD OXYGEN_BONUS 1.0*level
		{ 6, 7, 34, 2 },   // aqua_affinity: HEAD SUBMERGED_MINING_SPEED 4.0*level ADD_MULTIPLIED_TOTAL
		{ 8, 4, 37, 0 },   // depth_strider: FEET WATER_MOVEMENT_EFFICIENCY 0.33333334*level
		{ 12, 5, 31, 0 },  // swift_sneak: LEGS SNEAKING_SPEED 0.15*level
		{ 19, 1, 35, 0 },  // sweeping_edge: MAINHAND SWEEPING_DAMAGE_RATIO level/(level+1)
		{ 20, 1, 24, 0 },  // efficiency: MAINHAND MINING_EFFICIENCY level^2+1
	};
	bool MCIT_EnchantAttrAmount(int32 EnchId, int32 Level, double& OutAmount)
	{
		switch (EnchId)
		{
		case 1: OutAmount = -0.15 * Level; return true;
		case 3: OutAmount = 0.15 * Level; return true;
		case 5: OutAmount = 1.0 * Level; return true;
		case 6: OutAmount = 4.0 * Level; return true;
		case 8: OutAmount = 0.33333334 * Level; return true;
		case 12: OutAmount = 0.15 * Level; return true;
		case 19: OutAmount = (double)Level / (Level + 1.0); return true;
		case 20: OutAmount = (double)(Level * Level + 1); return true;
		default: return false;
		}
	}

	// EquipmentSlotGroup.java:12-23 values() order and serialised names.
	const TCHAR* MCIT_SlotNames[] = {
		TEXT("any"), TEXT("mainhand"), TEXT("offhand"), TEXT("hand"), TEXT("feet"),
		TEXT("legs"), TEXT("chest"), TEXT("head"), TEXT("armor"), TEXT("body"), TEXT("saddle"),
	};

	// --- Potions.java:11-107, wire id = registration index. Num effects (0-2): effect id / duration / amplifier. ---
	struct FMCITPotion { const TCHAR* Name; int32 Num, Eff[2], Dur[2], Amp[2]; };
	const FMCITPotion MCIT_Potions[] = {
		{ TEXT("water"), 0 }, { TEXT("mundane"), 0 }, { TEXT("thick"), 0 }, { TEXT("awkward"), 0 },
		{ TEXT("night_vision"), 1, { 15 }, { 3600 }, { 0 } },
		{ TEXT("night_vision"), 1, { 15 }, { 9600 }, { 0 } },
		{ TEXT("invisibility"), 1, { 13 }, { 3600 }, { 0 } },
		{ TEXT("invisibility"), 1, { 13 }, { 9600 }, { 0 } },
		{ TEXT("leaping"), 1, { 7 }, { 3600 }, { 0 } },
		{ TEXT("leaping"), 1, { 7 }, { 9600 }, { 0 } },
		{ TEXT("leaping"), 1, { 7 }, { 1800 }, { 1 } },
		{ TEXT("fire_resistance"), 1, { 11 }, { 3600 }, { 0 } },
		{ TEXT("fire_resistance"), 1, { 11 }, { 9600 }, { 0 } },
		{ TEXT("swiftness"), 1, { 0 }, { 3600 }, { 0 } },
		{ TEXT("swiftness"), 1, { 0 }, { 9600 }, { 0 } },
		{ TEXT("swiftness"), 1, { 0 }, { 1800 }, { 1 } },
		{ TEXT("slowness"), 1, { 1 }, { 1800 }, { 0 } },
		{ TEXT("slowness"), 1, { 1 }, { 4800 }, { 0 } },
		{ TEXT("slowness"), 1, { 1 }, { 400 }, { 3 } },
		{ TEXT("turtle_master"), 2, { 1, 10 }, { 400, 400 }, { 3, 2 } },
		{ TEXT("turtle_master"), 2, { 1, 10 }, { 800, 800 }, { 3, 2 } },
		{ TEXT("turtle_master"), 2, { 1, 10 }, { 400, 400 }, { 5, 3 } },
		{ TEXT("water_breathing"), 1, { 12 }, { 3600 }, { 0 } },
		{ TEXT("water_breathing"), 1, { 12 }, { 9600 }, { 0 } },
		{ TEXT("healing"), 1, { 5 }, { 1 }, { 0 } },
		{ TEXT("healing"), 1, { 5 }, { 1 }, { 1 } },
		{ TEXT("harming"), 1, { 6 }, { 1 }, { 0 } },
		{ TEXT("harming"), 1, { 6 }, { 1 }, { 1 } },
		{ TEXT("poison"), 1, { 18 }, { 900 }, { 0 } },
		{ TEXT("poison"), 1, { 18 }, { 1800 }, { 0 } },
		{ TEXT("poison"), 1, { 18 }, { 432 }, { 1 } },
		{ TEXT("regeneration"), 1, { 9 }, { 900 }, { 0 } },
		{ TEXT("regeneration"), 1, { 9 }, { 1800 }, { 0 } },
		{ TEXT("regeneration"), 1, { 9 }, { 450 }, { 1 } },
		{ TEXT("strength"), 1, { 4 }, { 3600 }, { 0 } },
		{ TEXT("strength"), 1, { 4 }, { 9600 }, { 0 } },
		{ TEXT("strength"), 1, { 4 }, { 1800 }, { 1 } },
		{ TEXT("weakness"), 1, { 17 }, { 1800 }, { 0 } },
		{ TEXT("weakness"), 1, { 17 }, { 4800 }, { 0 } },
		{ TEXT("luck"), 1, { 25 }, { 6000 }, { 0 } },
		{ TEXT("slow_falling"), 1, { 27 }, { 1800 }, { 0 } },
		{ TEXT("slow_falling"), 1, { 27 }, { 4800 }, { 0 } },
		{ TEXT("wind_charged"), 1, { 35 }, { 3600 }, { 0 } },
		{ TEXT("weaving"), 1, { 36 }, { 3600 }, { 0 } },
		{ TEXT("oozing"), 1, { 37 }, { 3600 }, { 0 } },
		{ TEXT("infested"), 1, { 38 }, { 3600 }, { 0 } },
		{ TEXT("freezing"), 1, { 40 }, { 900 }, { 0 } },
		{ TEXT("freezing"), 1, { 40 }, { 1800 }, { 0 } },
	};

	// MobEffects.java:16-105 attribute modifiers: effect id -> (attribute id, base amount, operation).
	// MobEffect.AttributeTemplate.create (:203-207): amount * (amplifier + 1).
	struct FMCITEffectAttr { int32 EffId, AttrId, Op; double Base; };
	const FMCITEffectAttr MCIT_EffectAttrs[] = {
		{ 0, 26, 2, 0.2 },    // speed: MOVEMENT_SPEED ADD_MULTIPLIED_TOTAL
		{ 1, 26, 2, -0.15 },  // slowness
		{ 2, 5, 2, 0.1 },     // haste: ATTACK_SPEED
		{ 3, 5, 2, -0.1 },    // mining_fatigue
		{ 4, 3, 0, 3.0 },     // strength: ATTACK_DAMAGE ADD_VALUE
		{ 7, 29, 0, 1.0 },    // jump_boost: SAFE_FALL_DISTANCE
		{ 13, 38, 2, -1.0 },  // invisibility: WAYPOINT_TRANSMIT_RANGE
		{ 17, 3, 0, -4.0 },   // weakness
		{ 20, 23, 0, 4.0 },   // health_boost: MAX_HEALTH
		{ 21, 22, 0, 4.0 },   // absorption: MAX_ABSORPTION
		{ 25, 21, 0, 1.0 },   // luck: LUCK
		{ 26, 21, 0, -1.0 },  // unluck
	};

	// MobEffectCategory.java:5-14 tooltip formatting: BENEFICIAL and NEUTRAL both BLUE, HARMFUL RED.
	// NEUTRAL = { 23 glowing, 30 bad_omen, 33 trial_omen, 34 raid_omen } (MobEffects.java:92,107-108,112-113,115-117).
	int32 MCIT_EffectCategoryColor(int32 EffId, bool bBeneficial)
	{
		const bool bNeutral = EffId == 23 || EffId == 30 || EffId == 33 || EffId == 34;
		return (!bBeneficial && !bNeutral) ? MCIT_C_RED : MCIT_C_BLUE;
	}

	// PotionContents.addPotionTooltip (PotionContents.java:175-234) + MobEffectUtil.formatDuration (:16-23).
	// Effects carry (id, amplifier, duration); duration -1 = infinite (MobEffectInstance.isInfiniteDuration).
	// DurationScale defaults to 1.0 (PotionContents.java:247-249), tickrate from the level's TickRateManager (Item.java:788-790).
	TArray<FMCRichText> MCIT_PotionTooltip(const TArray<FMCItemValues::FEffect>& Effects, float DurationScale)
	{
		TArray<FMCRichText> Lines;
		struct FMCITMod { int32 AttrId, Op; double Amount; };
		TArray<FMCITMod> Mods;
		if (Effects.Num() == 0)
		{
			FMCRichText L = MCPlainText(MCLang(TEXT("effect.none"))); // PotionContents.java:47 NO_EFFECT
			MCIT_Apply(L, MCIT_C_GRAY, false);
			Lines.Add(L);
		}
		for (const FMCItemValues::FEffect& E : Effects)
		{
			const FMCEffectInfo* Info = MCEffect_Info(E.Id);
			if (!Info) continue;
			FMCRichText Line = MCPlainText(MCLang(*FString::Printf(TEXT("effect.minecraft.%s"), Info->Name))); // :196-199
			if (E.Amplifier > 0) // :206-209 potion.withAmplifier + potion.potency.<amp>
			{
				const FString Inner = MCTextString(Line);
				Line = MCPlainText(MCIT_Lang(TEXT("potion.withAmplifier"), { Inner, MCLang(*FString::Printf(TEXT("potion.potency.%d"), E.Amplifier)) }));
			}
			if (E.Duration == -1 || E.Duration > 20) // :211-216 !endsWithin(20): endsWithin = !infinite && duration <= 20
			{
				const FString DurText = E.Duration == -1
					? MCLang(TEXT("effect.duration.infinite"))                                        // MobEffectUtil.java:18-19
					: MCIT_FormatTickDuration(FMath::FloorToInt((float)((double)E.Duration * DurationScale))); // Mth.floor(duration * scale) :21
				Line = MCPlainText(MCIT_Lang(TEXT("potion.withDuration"), { MCTextString(Line), DurText }));
			}
			MCIT_Apply(Line, MCIT_EffectCategoryColor(E.Id, Info->bBeneficial), false); // :217 category.getTooltipFormatting()
			Lines.Add(Line);
			for (const FMCITEffectAttr& A : MCIT_EffectAttrs)
			{
				if (A.EffId == E.Id) Mods.Add({ A.AttrId, A.Op, A.Base * (E.Amplifier + 1) }); // MobEffect.java:157-159 createModifiers
			}
		}
		if (Mods.Num() > 0)
		{
			Lines.Add(FMCRichText()); // :221 CommonComponents.EMPTY
			FMCRichText H = MCPlainText(MCLang(TEXT("potion.whenDrank")));
			MCIT_Apply(H, MCIT_C_DARK_PURPLE, false);
			Lines.Add(H);
			for (const FMCITMod& M : Mods)
			{
				double Display = (M.Op == 1 || M.Op == 2) ? M.Amount * 100.0 : M.Amount; // :226-229
				const TCHAR* OpId = M.Op == 1 ? TEXT("1") : (M.Op == 2 ? TEXT("2") : TEXT("0"));
				const FString AttrDesc = MCLang(*FString::Printf(TEXT("attribute.name.%s"), MCIT_AttrPath(M.AttrId)));
				if (M.Amount > 0) // :230-233 BLUE
				{
					Lines.Add(MCPlainText(MCIT_Lang(*FString::Printf(TEXT("attribute.modifier.plus.%s"), OpId), { MCIT_Format(Display), AttrDesc })));
					MCIT_Apply(Lines.Last(), MCIT_C_BLUE, false);
				}
				else if (M.Amount < 0) // :234-238 RED
				{
					Display *= -1.0;
					Lines.Add(MCPlainText(MCIT_Lang(*FString::Printf(TEXT("attribute.modifier.take.%s"), OpId), { MCIT_Format(Display), AttrDesc })));
					MCIT_Apply(Lines.Last(), MCIT_C_RED, false);
				}
				// amount == 0 -> nothing (:239-241)
			}
		}
		return Lines;
	}

	// --- TropicalFish.java:296-348 ---
	// Pattern ordinals :30-41: KOB=0 SUNSTREAK=1 SNOOPER=2 DASHER=3 BRINELY=4 SPOTTY=5 FLOPPER=6 STRIPEY=7
	// GLITTER=8 BLOCKFISH=9 BETTY=10 CLAYFISH=11.
	const TCHAR* MCIT_TropicalPatterns[] = {
		TEXT("kob"), TEXT("sunstreak"), TEXT("snooper"), TEXT("dasher"), TEXT("brinely"), TEXT("spotty"),
		TEXT("flopper"), TEXT("stripey"), TEXT("glitter"), TEXT("blockfish"), TEXT("betty"), TEXT("clayfish"),
	};
	// DyeColor ordinals 0-15 (DyeColor.java).
	const TCHAR* MCIT_DyeNames[] = {
		TEXT("white"), TEXT("orange"), TEXT("magenta"), TEXT("light_blue"), TEXT("yellow"), TEXT("lime"), TEXT("pink"), TEXT("gray"),
		TEXT("light_gray"), TEXT("cyan"), TEXT("purple"), TEXT("blue"), TEXT("brown"), TEXT("green"), TEXT("red"), TEXT("black"),
	};
	// COMMON_VARIANTS (TropicalFish.java:47-70), in order: pattern / base colour / pattern colour.
	struct FMCITVariant { int32 Pattern, Base, PatternColor; };
	const FMCITVariant MCIT_TropicalCommon[] = {
		{ 7, 1, 7 }, { 6, 7, 7 }, { 6, 7, 11 }, { 11, 0, 7 }, { 1, 11, 7 }, { 0, 1, 0 },
		{ 5, 6, 3 }, { 9, 10, 4 }, { 11, 0, 14 }, { 5, 0, 4 }, { 8, 0, 7 }, { 11, 0, 1 },
		{ 3, 9, 6 }, { 4, 5, 3 }, { 10, 14, 0 }, { 2, 7, 14 }, { 9, 14, 0 }, { 6, 0, 4 },
		{ 0, 14, 0 }, { 1, 7, 0 }, { 3, 9, 4 }, { 6, 4, 4 },
	};

	// --- BannerPatternLayers / TrimMaterial / TrimPattern / JukeboxSong / Instrument wire tables ---
	const TCHAR* MCIT_BannerPatterns[] = {
		TEXT("base"), TEXT("square_bottom_left"), TEXT("square_bottom_right"), TEXT("square_top_left"), TEXT("square_top_right"),
		TEXT("stripe_bottom"), TEXT("stripe_top"), TEXT("stripe_left"), TEXT("stripe_right"), TEXT("stripe_center"),
		TEXT("stripe_middle"), TEXT("stripe_downright"), TEXT("stripe_downleft"), TEXT("small_stripes"), TEXT("cross"),
		TEXT("straight_cross"), TEXT("triangle_bottom"), TEXT("triangle_top"), TEXT("triangles_bottom"), TEXT("triangles_top"),
		TEXT("diagonal_left"), TEXT("diagonal_up_right"), TEXT("diagonal_up_left"), TEXT("diagonal_right"), TEXT("circle"),
		TEXT("rhombus"), TEXT("half_vertical"), TEXT("half_horizontal"), TEXT("half_vertical_right"), TEXT("half_horizontal_bottom"),
		TEXT("border"), TEXT("gradient"), TEXT("gradient_up"), TEXT("bricks"), TEXT("curly_border"), TEXT("globe"),
		TEXT("creeper"), TEXT("skull"), TEXT("flower"), TEXT("mojang"), TEXT("piglin"), TEXT("flow"), TEXT("guster"),
	};
	// TrimMaterial.java wire 0-10: name + description colour.
	struct FMCITTrimMaterial { const TCHAR* Name; int32 Color; };
	const FMCITTrimMaterial MCIT_TrimMaterials[] = {
		{ TEXT("quartz"), 14931140 }, { TEXT("iron"), 15527148 }, { TEXT("netherite"), 6445145 }, { TEXT("redstone"), 9901575 },
		{ TEXT("copper"), 11823181 }, { TEXT("gold"), 14594349 }, { TEXT("emerald"), 1155126 }, { TEXT("diamond"), 7269586 },
		{ TEXT("lapis"), 4288151 }, { TEXT("amethyst"), 10116294 }, { TEXT("resin"), 16545810 },
	};
	// TrimPattern.java wire 0-17.
	const TCHAR* MCIT_TrimPatterns[] = {
		TEXT("sentry"), TEXT("dune"), TEXT("coast"), TEXT("wild"), TEXT("ward"), TEXT("eye"), TEXT("vex"), TEXT("tide"),
		TEXT("snout"), TEXT("rib"), TEXT("spire"), TEXT("wayfinder"), TEXT("shaper"), TEXT("silence"), TEXT("raiser"),
		TEXT("host"), TEXT("flow"), TEXT("bolt"),
	};
	// JukeboxSongs.java wire 0-22.
	const TCHAR* MCIT_JukeboxSongs[] = {
		TEXT("13"), TEXT("cat"), TEXT("blocks"), TEXT("chirp"), TEXT("far"), TEXT("mall"), TEXT("mellohi"), TEXT("stal"),
		TEXT("strad"), TEXT("ward"), TEXT("11"), TEXT("wait"), TEXT("pigstep"), TEXT("otherside"), TEXT("5"),
		TEXT("relic"), TEXT("precipice"), TEXT("creator"), TEXT("creator_music_box"), TEXT("tears"), TEXT("lava_chicken"),
		TEXT("bounce"), TEXT("flurry"),
	};
	// Instruments.java wire 0-7.
	const TCHAR* MCIT_Instruments[] = {
		TEXT("ponder_goat_horn"), TEXT("sing_goat_horn"), TEXT("seek_goat_horn"), TEXT("feel_goat_horn"),
		TEXT("admire_goat_horn"), TEXT("call_goat_horn"), TEXT("yearn_goat_horn"), TEXT("dream_goat_horn"),
	};

	// The server sends these registries itself, so a number means the server's order; the tables above are only for when it has not yet.
	FString MCIT_Holder(const TCHAR* Registry, int32 Id, const TCHAR* const* Table, int32 Num)
	{
		FString N = MCEntity_RegistryName(Registry, Id); if (N.RemoveFromStart(TEXT("minecraft:")) || !N.IsEmpty()) return N;
		return FString(Id >= 0 && Id < Num ? Table[Id] : Table[0]);
	}

	// FireworkExplosion.java:56-58 DEFAULT_COLOR_TINTS in DyeColor order; :112-115 getColorName.
	const int32 MCIT_FireworkTints[] = {
		15790320, 15435844, 12801229, 6719955, 14602026, 4312372, 14188952, 4408131,
		11250603, 2651799, 8073150, 2437522, 5320730, 3887386, 11743532, 1973019,
	};
	FString MCIT_FireworkColorName(int32 Tint)
	{
		for (int32 i = 0; i < 16; ++i)
		{
			if (MCIT_FireworkTints[i] == Tint) return MCLang(*FString::Printf(TEXT("item.minecraft.firework_star.%s"), MCIT_DyeNames[i]));
		}
		return MCLang(TEXT("item.minecraft.firework_star.custom_color")); // :64 CUSTOM_COLOR_NAME
	}
	// FireworkExplosion.java:121-127 shapes.
	const TCHAR* MCIT_FireworkShapes[] = { TEXT("small_ball"), TEXT("large_ball"), TEXT("star"), TEXT("creeper"), TEXT("burst") };
	FMCRichText MCIT_FireworkShapeName(int32 Shape)
	{
		const TCHAR* Name = (Shape >= 0 && Shape < 5) ? MCIT_FireworkShapes[Shape] : TEXT("small_ball");
		return MCPlainText(MCLang(*FString::Printf(TEXT("item.minecraft.firework_star.shape.%s"), Name)));
	}
	// FireworkExplosion.addAdditionalTooltip (:80-98): colour / fade / trail / twinkle lines, all GRAY.
	void MCIT_FireworkAdditional(const FMCFireworkExplosion& E, TArray<FMCRichText>& Lines)
	{
		if (E.Colors.Num() > 0)
		{
			FString S; // :100-110 appendColors: ", "-joined colour names onto an empty GRAY root
			for (int32 i = 0; i < E.Colors.Num(); ++i) { if (i > 0) S += TEXT(", "); S += MCIT_FireworkColorName(E.Colors[i]); }
			FMCRichText L = MCPlainText(S);
			MCIT_Apply(L, MCIT_C_GRAY, false);
			Lines.Add(L);
		}
		if (E.FadeColors.Num() > 0)
		{
			FString S = MCLang(TEXT("item.minecraft.firework_star.fade_to")) + TEXT(" "); // :85-89 fade_to + SPACE, GRAY root
			for (int32 i = 0; i < E.FadeColors.Num(); ++i) { if (i > 0) S += TEXT(", "); S += MCIT_FireworkColorName(E.FadeColors[i]); }
			FMCRichText L = MCPlainText(S);
			MCIT_Apply(L, MCIT_C_GRAY, false);
			Lines.Add(L);
		}
		if (E.bTrail)   { FMCRichText L = MCPlainText(MCLang(TEXT("item.minecraft.firework_star.trail")));   MCIT_Apply(L, MCIT_C_GRAY, false); Lines.Add(L); } // :91-93
		if (E.bTwinkle) { FMCRichText L = MCPlainText(MCLang(TEXT("item.minecraft.firework_star.flicker"))); MCIT_Apply(L, MCIT_C_GRAY, false); Lines.Add(L); } // :95-97
	}
	bool MCIT_FireworkEqual(const FMCFireworkExplosion& A, const FMCFireworkExplosion& B) // Fireworks.java:49 current.equals
	{
		return A.Shape == B.Shape && A.bTrail == B.bTrail && A.bTwinkle == B.bTwinkle
			&& A.Colors == B.Colors && A.FadeColors == B.FadeColors;
	}

	// AdventureModePredicate.computeTooltip (:109-121): the blocks of all predicates (names or "#tag"), each once, DARK_GRAY; a predicate without blocks -> only UNKNOWN_USE (:35, GRAY)
	TArray<FMCRichText> MCIT_PredicateLines(const FNbtTag& Predicates)
	{
		TArray<FMCRichText> Lines; TArray<FString> Blocks; bool bAny = false;
		for (const TUniquePtr<FNbtTag>& P : Predicates.List)
		{
			const FNbtTag* B = P ? P->Find(TEXT("blocks")) : nullptr; if (!B) { bAny = true; continue; }
			if (B->Type == ENbtType::String) Blocks.Add(B->Str); else for (const TUniquePtr<FNbtTag>& E : B->List) if (E) Blocks.Add(E->Str);
		}
		if (bAny) { FMCRichText L = MCPlainText(MCLang(TEXT("item.canUse.unknown"))); MCIT_Apply(L, MCIT_C_GRAY, false); Lines.Add(L); return Lines; }
		TArray<FString> Seen;
		auto AddBlock = [&](const FString& FullId) // :114-118 .distinct() on the blocks, getName().withStyle(DARK_GRAY)
		{
			if (FullId.IsEmpty() || Seen.Contains(FullId)) return; Seen.Add(FullId);
			FMCRichText L = MCPlainText(MCLang(*FString::Printf(TEXT("block.minecraft.%s"), *MCIT_StripNamespace(FullId)))); MCIT_Apply(L, MCIT_C_DARK_GRAY, false); Lines.Add(L);
		};
		for (const FString& B : Blocks)
		{
			if (!B.StartsWith(TEXT("#"))) { AddBlock(B); continue; }
			if (const TArray<int32>* Ids = GMCTags.Find(TEXT("minecraft:block"), B.Mid(1))) for (const int32 Id : *Ids) if (Id >= 0 && Id < (int32)UE_ARRAY_COUNT(MCMenuRulesGen::GBlocks)) AddBlock(FString(TEXT("minecraft:")) + UTF8_TO_TCHAR(MCMenuRulesGen::GBlocks[Id]));
		}
		return Lines;
	}
}

TArray<FMCRichText> MCItemTooltip_Lines(const FMCHudState::FSlot& S, bool bAdvanced, bool bCreative, TFunctionRef<FString(const TCHAR* Registry, int32 Id)> RegName, bool bHasPlayer)
{
	FMCItemValues V;
	V.Read(S, [](const FNbtTag& Tag) { return MCRichText_FromNbt(Tag, [](const FString& Key, const FString&) { return MCLang(*Key); }); });

	TArray<FMCRichText> Lines;
	// ItemStack.java:866-869: hideTooltip on a non-creative flag -> no lines. The OP_NBT_WARNING branch is dead:
	// shouldPrintOpWarning is false (Item.java:383-385) and the BlockItem override (:180-188) needs a player.
	if (!bCreative && V.bHasTooltipDisplay && V.bHideTooltip) return Lines;
	auto Shows = [&V](int32 CompId) { return MCIT_Shows(V, CompId); };
	const FString Path = MCIT_ItemPath(S.ItemId);

	// --- getStyledHoverName (ItemStack.java:836-843): rarity colour on the root, italic only for a real CUSTOM_NAME ---
	// getHoverName (:810-813) = getCustomName() (:815-830) ?: getItemName() (:832-834) = item.getName(stack).
	// Item.getName (Item.java:352-354) = the ITEM_NAME component, whose per-item default is the translatable
	// descriptionId (Item.Properties.finalizeInitializer, Item.java:735-746). The getName overrides dispatch first:
	// PotionItem (:65-67) / TippedArrowItem (:21-24) on POTION_CONTENTS, CompassItem (:73-75) on LODESTONE_TRACKER,
	// PlayerHeadItem (:15-18) on a PROFILE with a name; ShieldItem (:12-15) BASE_COLOR is not carried by the wire.
	FMCRichText Hover;
	bool bItalic = false;
	if (V.bHasCustomName) { Hover = V.CustomName; bItalic = true; }                       // :816-819
	else if (!S.CustomName.IsEmpty()) { Hover = MCPlainText(S.CustomName); bItalic = true; } // the cvar path carries the same component
	else if (V.bHasWrittenBook && !V.BookTitle.TrimStartAndEnd().IsEmpty()) { Hover = MCPlainText(V.BookTitle); } // :821-827 title literal, NOT italic
	else if (V.bHasPotionContents && (Path == TEXT("potion") || Path == TEXT("splash_potion") || Path == TEXT("lingering_potion") || Path == TEXT("tipped_arrow")))
	{
		// PotionContents.getName (:129-132): suffix = custom name, else the potion's name, else "empty";
		// the prefix is the item's descriptionId + ".effect." (PotionItem.java:67 / TippedArrowItem.java:23).
		FString Suffix;
		if (V.bHasPotionCustomName) Suffix = V.PotionCustomName;
		else if (V.PotionId >= 0 && V.PotionId < (int32)UE_ARRAY_COUNT(MCIT_Potions)) Suffix = MCIT_Potions[V.PotionId].Name;
		else Suffix = TEXT("empty");
		Hover = MCPlainText(MCLang(*FString::Printf(TEXT("item.minecraft.%s.effect.%s"), *Path, *Suffix)));
	}
	else if (Path == TEXT("compass") && S.Ext.bLodestone) // CompassItem.java:73-75; Ext.bLodestone mirrors LODESTONE_TRACKER (MCHudState.h:57)
	{
		Hover = MCPlainText(MCLang(TEXT("item.minecraft.lodestone_compass"))); // :23 LODESTONE_COMPASS_NAME
	}
	else if (Path == TEXT("player_head") && V.bHasProfile && !V.ProfileName.IsEmpty()) // PlayerHeadItem.java:15-18: profile.name().isPresent()
	{
		// descriptionId is the block prefix for registerBlock items (Items.java:2259-2264): "block.minecraft.player_head.named".
		Hover = MCPlainText(MCIT_Lang(TEXT("block.minecraft.player_head.named"), { V.ProfileName }));
	}
	else if (V.bHasItemName) Hover = V.ItemName;                                           // Item.java:352-354 explicit ITEM_NAME component
	else Hover = MCPlainText(MCLang_ItemName(S.ItemId));                                   // ITEM_NAME default = translatable descriptionId

	int32 Rarity = V.bHasRarity ? V.Rarity : MCItemDefaultRarity(Path);                    // :990 getOrDefault(RARITY, COMMON)
	if (Rarity < 0 || Rarity > 3) Rarity = 0;
	if (V.bHasEnchants && V.Enchants.Num() > 0)                                            // :1015-1017 isEnchanted, :995-999 bump
	{
		if (Rarity == 0 || Rarity == 1) Rarity = 2;
		else if (Rarity == 2) Rarity = 3;
	}
	MCIT_Apply(Hover, MCIT_RarityColor[Rarity], bItalic);
	Lines.Add(Hover);

	// --- ItemStack.java:885 Item.appendHoverText; only DiscFragmentItem, HangingEntityItem, SmithingTemplateItem override ---
	if (Path == TEXT("disc_fragment_5")) // DiscFragmentItem.java:14-23: getDisplayName = translatable(descriptionId + ".desc") GRAY
	{
		FMCRichText L = MCPlainText(MCLang(TEXT("item.minecraft.disc_fragment_5.desc")));
		MCIT_Apply(L, MCIT_C_GRAY, false);
		Lines.Add(L);
	}
	// --- HangingEntityItem.appendHoverText (:84-96); 110 = painting/variant wire id (MCItemIcons.generated.h:5290) ---
	if (Path == TEXT("painting") && Shows(110))
	{
		if (V.bHasPaintingVariant) // :88-89 variant != null
		{
			FString VarName, VarKey; // VarKey: painting.minecraft.kebab.title
			int32 VarW = 1, VarH = 1;
			if (V.PaintingVariantId != -1) // -2 and below: written in place, its data is found by the name like the one of a data pack
			{
				const FString Full = V.PaintingVariantId < -1 ? MCReg_DirectName(TEXT("painting_variant"), V.PaintingVariantId) : RegName(TEXT("minecraft:painting_variant"), V.PaintingVariantId); // own local: one network read per call
				VarName = Full; VarKey = Full.Contains(TEXT(":")) ? Full.Replace(TEXT(":"), TEXT(".")) : TEXT("minecraft.") + Full;
				VarName.RemoveFromStart(TEXT("minecraft:"));
				const FMCFlatPaintingVariant* Row = VarName.IsEmpty() ? nullptr : MCPainting_FindVariant(VarName); // sizes per PaintingVariants.java:64-116
				if (Row) { VarW = Row->Width; VarH = Row->Height; }
			}
			if (!VarName.IsEmpty())
			{
				const FNbtTag* PaintData = MCReg_Find(TEXT("painting_variant"), VarName); // a data pack gives title and author itself, both optional
				if (PaintData)
				{
					for (const TCHAR* K : { TEXT("title"), TEXT("author") }) if (MCReg_Get(PaintData, K)) Lines.Add(MCReg_Text(PaintData, K));
				}
				else
				{
				FMCRichText Title = MCPlainText(MCLang(*FString::Printf(TEXT("painting.%s.title"), *VarKey))); // :90 title(), YELLOW (PaintingVariants.java:131)
				MCIT_Apply(Title, MCIT_C_YELLOW, false);
				Lines.Add(Title);
				// :91 author(): GRAY (PaintingVariants.java:132), absent for WITHER/EARTH/WIND/WATER/FIRE (:84,90-93 pass hasAuthor false)
				if (VarName != TEXT("wither") && VarName != TEXT("earth") && VarName != TEXT("wind") && VarName != TEXT("water") && VarName != TEXT("fire"))
				{
					FMCRichText Author = MCPlainText(MCLang(*FString::Printf(TEXT("painting.%s.author"), *VarKey)));
					MCIT_Apply(Author, MCIT_C_GRAY, false);
					Lines.Add(Author);
				}
				}
			}
			FMCRichText Dims = MCPlainText(MCIT_Lang(TEXT("painting.dimensions"), { FString::FromInt(VarW), FString::FromInt(VarH) })); // :92, plain: no style
			Lines.Add(Dims);
		}
		else if (bCreative) // :93-94: no variant and creative -> TOOLTIP_RANDOM_VARIANT (:26 GRAY)
		{
			FMCRichText L = MCPlainText(MCLang(TEXT("painting.random")));
			MCIT_Apply(L, MCIT_C_GRAY, false);
			Lines.Add(L);
		}
	}
	if (Path.Contains(TEXT("smithing_template"))) // SmithingTemplateItem.java:152-162 appendHoverText
	{
		const bool bArmor = Path.Contains(TEXT("armor_trim_smithing_template"));
		FMCRichText Suffix = MCPlainText(MCLang(TEXT("item.minecraft.smithing_template"))); // :23-26 SUFFIX GRAY
		MCIT_Apply(Suffix, MCIT_C_GRAY, false);
		Lines.Add(Suffix);
		Lines.Add(FMCRichText()); // :154 CommonComponents.EMPTY
		FMCRichText AppliesTitle = MCPlainText(MCLang(TEXT("item.minecraft.smithing_template.applies_to"))); // :19-22 GRAY
		MCIT_Apply(AppliesTitle, MCIT_C_GRAY, false);
		Lines.Add(AppliesTitle);
		FMCRichText Applies = MCPlainText(MCLang(bArmor ? TEXT("item.minecraft.smithing_template.armor_trim.applies_to") // :27-30
			: TEXT("item.minecraft.smithing_template.netherite_upgrade.applies_to"))); // :41-44, BLUE
		MCIT_Apply(Applies, MCIT_C_BLUE, false);
		FMCRichText AppliesLine;
		AppliesLine.Add(MCIT_RunPlain(TEXT(" "))); // :157 space().append(appliesTo): the space is unstyled
		for (const FMCTextRun& R : Applies) AppliesLine.Add(R);
		Lines.Add(AppliesLine);
		FMCRichText IngredientsTitle = MCPlainText(MCLang(TEXT("item.minecraft.smithing_template.ingredients"))); // :15-18 GRAY
		MCIT_Apply(IngredientsTitle, MCIT_C_GRAY, false);
		Lines.Add(IngredientsTitle);
		FMCRichText Ingredients = MCPlainText(MCLang(bArmor ? TEXT("item.minecraft.smithing_template.armor_trim.ingredients") // :31-34
			: TEXT("item.minecraft.smithing_template.netherite_upgrade.ingredients"))); // :45-48, BLUE
		MCIT_Apply(Ingredients, MCIT_C_BLUE, false);
		FMCRichText IngredientsLine;
		IngredientsLine.Add(MCIT_RunPlain(TEXT(" ")));
		for (const FMCTextRun& R : Ingredients) IngredientsLine.Add(R);
		Lines.Add(IngredientsLine);
	}

	// --- :886 TROPICAL_FISH_PATTERN, TropicalFish.Pattern.addToTooltip (:330-347), styles { ITALIC, GRAY } ---
	if (V.bHasTropicalFish && Shows(96))
	{
		const int32 Pattern = V.TropicalPattern >= 0 ? V.TropicalPattern : 0;    // DEFAULT_VARIANT KOB (:45)
		const int32 Base = V.TropicalBaseColor >= 0 ? V.TropicalBaseColor : 0;   // WHITE
		const int32 PatColor = V.TropicalPatternColor >= 0 ? V.TropicalPatternColor : 0; // WHITE
		int32 Common = INDEX_NONE;
		for (int32 i = 0; i < (int32)UE_ARRAY_COUNT(MCIT_TropicalCommon); ++i)
		{
			const FMCITVariant& CV = MCIT_TropicalCommon[i];
			if (CV.Pattern == Pattern && CV.Base == Base && CV.PatternColor == PatColor) { Common = i; break; } // :332-333 indexOf
		}
		if (Common != INDEX_NONE) // :334-337 predefined name
		{
			FMCRichText L = MCPlainText(MCLang(*FString::Printf(TEXT("entity.minecraft.tropical_fish.predefined.%d"), Common))); // :77-79
			MCIT_Apply(L, MCIT_C_GRAY, true);
			Lines.Add(L);
		}
		else // :338-346 type name line + colour line
		{
			const TCHAR* PatName = (Pattern >= 0 && Pattern < 12) ? MCIT_TropicalPatterns[Pattern] : MCIT_TropicalPatterns[0];
			FMCRichText L = MCPlainText(MCLang(*FString::Printf(TEXT("entity.minecraft.tropical_fish.type.%s"), PatName))); // :305
			MCIT_Apply(L, MCIT_C_GRAY, true);
			Lines.Add(L);
			const TCHAR* BaseName = (Base >= 0 && Base < 16) ? MCIT_DyeNames[Base] : MCIT_DyeNames[0];
			const TCHAR* PatColorName = (PatColor >= 0 && PatColor < 16) ? MCIT_DyeNames[PatColor] : MCIT_DyeNames[0];
			FString ColorStr = MCLang(*FString::Printf(TEXT("color.minecraft.%s"), BaseName));
			if (Base != PatColor) { ColorStr += TEXT(", "); ColorStr += MCLang(*FString::Printf(TEXT("color.minecraft.%s"), PatColorName)); }
			FMCRichText CL = MCPlainText(ColorStr);
			MCIT_Apply(CL, MCIT_C_GRAY, true);
			Lines.Add(CL);
		}
	}

	// --- :887 INSTRUMENT, InstrumentComponent.java:22-25 mergeStyles(description, GRAY) ---
	if (V.bHasInstrument && Shows(64))
	{
		const FString Name = !V.DefaultInstrument.IsEmpty() ? V.DefaultInstrument : MCIT_Holder(TEXT("minecraft:instrument"), V.Instrument, MCIT_Instruments, UE_ARRAY_COUNT(MCIT_Instruments));
		const FNbtTag* HornData = MCReg_Find(TEXT("instrument"), Name); FMCRichText L = HornData ? MCReg_Text(HornData, TEXT("description")) : MCPlainText(MCLang(*FString::Printf(TEXT("instrument.minecraft.%s"), *Name)));
		MCIT_Apply(L, MCIT_C_GRAY, false);
		Lines.Add(L);
	}

	// --- :888 MAP_ID, MapId.java:17-49 (postProcessing not carried -> null throughout) ---
	if (V.bHasMapId && Shows(49))
	{
		const FMCMap* MapData = MCMap_Find(V.MapId); // context.mapData(this)
		if (!MapData)
		{
			FMCRichText L = MCPlainText(MCLang(TEXT("filled_map.unknown"))); // :22-25
			MCIT_Apply(L, MCIT_C_GRAY, false);
			Lines.Add(L);
		}
		else
		{
			if (!V.bHasCustomName && S.CustomName.IsEmpty()) // :28-31 components.get(CUSTOM_NAME) == null
			{
				FMCRichText L = MCPlainText(MCIT_Lang(TEXT("filled_map.id"), { FString::FromInt(V.MapId) }));
				MCIT_Apply(L, MCIT_C_GRAY, false);
				Lines.Add(L);
			}
			if (MapData->bLocked) // :32-35 data.locked || postProcessing == LOCK (impossible here)
			{
				FMCRichText L = MCPlainText(MCLang(TEXT("filled_map.locked")));
				MCIT_Apply(L, MCIT_C_GRAY, false);
				Lines.Add(L);
			}
			if (bAdvanced) // :36-47: scaleToAdd = (postProcessing == SCALE ? 1 : 0) = 0
			{
				const int32 Scale = FMath::Min((int32)MapData->Scale, 4);
				FMCRichText L1 = MCPlainText(MCIT_Lang(TEXT("filled_map.scale"), { FString::FromInt(1 << Scale) }));
				MCIT_Apply(L1, MCIT_C_GRAY, false);
				Lines.Add(L1);
				FMCRichText L2 = MCPlainText(MCIT_Lang(TEXT("filled_map.level"), { FString::FromInt(Scale), TEXT("4") }));
				MCIT_Apply(L2, MCIT_C_GRAY, false);
				Lines.Add(L2);
			}
		}
	}

	// --- :889 BEES, Bees.java:24-26: no isEmpty check ---
	if (V.bHasBees && Shows(80))
	{
		FMCRichText L = MCPlainText(MCIT_Lang(TEXT("container.beehive.bees"), { FString::FromInt(V.Bees.Num()), TEXT("3") }));
		MCIT_Apply(L, MCIT_C_GRAY, false);
		Lines.Add(L);
	}

	// --- :890 CONTAINER_LOOT, SeededContainerLoot.java:14,24-26: UNKNOWN_CONTENTS, plain, unconditional ---
	if (V.bHasContainerLoot && Shows(83)) Lines.Add(MCPlainText(MCLang(TEXT("item.container.loot_table.unknown"))));

	// --- :891 CONTAINER, ItemContainerContents.java:175-193: the first five filled places (count, hover name), then "and N more" in italics ---
	if (V.bHasContainer && Shows(78))
	{
		for (int32 I = 0; I < FMath::Min(V.Container.Num(), 5); ++I)
		{
			const FMCItemValues::FContained& C = V.Container[I];
			Lines.Add(MCPlainText(MCIT_Lang(TEXT("item.container.item_count"), { FString::FromInt(C.Count), C.bHasName ? MCTextString(C.Name) : MCLang_ItemName(C.ItemId) })));
		}
		if (V.Container.Num() > 5) { FMCRichText L = MCPlainText(MCIT_Lang(TEXT("item.container.more_items"), { FString::FromInt(V.Container.Num() - 5) })); for (FMCTextRun& Run : L) Run.bItalic = true; Lines.Add(L); }
	}

	// --- :892 BANNER_PATTERNS, BannerPatternLayers.java:38-43: first min(size, 6) layers, GRAY ---
	if (V.bHasBannerPatterns && Shows(75))
	{
		const int32 N = FMath::Min(V.BannerPatterns.Num(), 6);
		for (int32 i = 0; i < N; ++i)
		{
			const int32 Pat = V.BannerPatterns[i].Key, Dye = V.BannerPatterns[i].Value;
			const FString PatName = MCIT_Holder(TEXT("minecraft:banner_pattern"), Pat, MCIT_BannerPatterns, UE_ARRAY_COUNT(MCIT_BannerPatterns));
			const TCHAR* DyeName = (Dye >= 0 && Dye < 16) ? MCIT_DyeNames[Dye] : MCIT_DyeNames[0];
			FMCRichText L = MCPlainText(MCLang(*(MCReg_PatternKey(PatName) + TEXT(".") + DyeName))); // Layer.description :92-95
			MCIT_Apply(L, MCIT_C_GRAY, false);
			Lines.Add(L);
		}
	}

	// --- :893 POT_DECORATIONS, PotDecorations.java:52-61: EMPTY line then front, left, right, back ---
	if (V.bHasPotDecorations && Shows(77))
	{
		bool bAny = false;
		for (int32 i = 0; i < 4; ++i) { if (V.PotDecorations[i].bPresent) bAny = true; }
		if (bAny) // :54 !equals(EMPTY)
		{
			Lines.Add(FMCRichText()); // :55 CommonComponents.EMPTY
			const int32 Sides[4] = { 3, 1, 2, 0 }; // :56-59 front, left, right, back (wire indices: back=0 left=1 right=2 front=3)
			for (int32 i = 0; i < 4; ++i)
			{
				const FMCItemValues::FPotSlot& Side = V.PotDecorations[Sides[i]];
				if (!Side.bPresent || Side.ItemId < 0) continue; // :63-65 ifPresent
				FMCRichText L = MCPlainText(MCLang_ItemName(Side.ItemId)); // create().getHoverName().plainCopy()
				MCIT_Apply(L, MCIT_C_GRAY, false);
				Lines.Add(L);
			}
		}
	}

	// --- :894 WRITTEN_BOOK_CONTENT, WrittenBookContent.java:156-163 ---
	if (V.bHasWrittenBook && Shows(58))
	{
		if (!V.BookAuthor.TrimStartAndEnd().IsEmpty()) // :158-160
		{
			FMCRichText L = MCPlainText(MCIT_Lang(TEXT("book.byAuthor"), { V.BookAuthor }));
			MCIT_Apply(L, MCIT_C_GRAY, false);
			Lines.Add(L);
		}
		FMCRichText L = MCPlainText(MCLang(*FString::Printf(TEXT("book.generation.%d"), V.BookGeneration))); // :162
		MCIT_Apply(L, MCIT_C_GRAY, false);
		Lines.Add(L);
	}

	// --- :895 CHARGED_PROJECTILES, ChargedProjectiles.java:91-126 ---
	if (V.bHasChargedProjectiles && Shows(52) && V.ChargedProjectiles.Num() > 0)
	{
		int32 Idx = 0;
		const int32 Total = V.ChargedProjectiles.Num() / 2; // (item, count) pairs
		while (Idx < Total)
		{
			const int32 Pid = V.ChargedProjectiles[Idx * 2], PNum = V.ChargedProjectiles[Idx * 2 + 1], T = Idx;
			const bool bTName = T < V.ChargedHasName.Num() && V.ChargedHasName[T];
			const FString TName = bTName ? MCTextString(V.ChargedNames[T]) : FString();
			int32 Count = 0;
			while (Idx + Count < Total) // :96-101 matches: item + components (a differing custom_name splits the group)
			{
				const int32 T2 = Idx + Count, P2 = V.ChargedProjectiles[T2 * 2];
				const FString N2 = (T2 < V.ChargedHasName.Num() && V.ChargedHasName[T2]) ? MCTextString(V.ChargedNames[T2]) : FString();
				if (P2 != Pid || V.ChargedProjectiles[T2 * 2 + 1] != PNum || N2 != TName) break;
				++Count;
			}
			if (Count == 1) // :116-117 single: getDisplayName (ItemStack.java:1035-1045) as the translatable argument
			{
				int32 PRarity = MCItemDefaultRarity(MCIT_ItemPath(Pid)); // :990: the synthetic stack carries no rarity component
				if (PRarity < 0 || PRarity > 3) PRarity = 0;
				FMCRichText NameRuns;
				if (bTName && !TName.IsEmpty()) // :1036-1039 has(CUSTOM_NAME) -> italic; :1041-1043 brackets + rarity color on the root
				{
					NameRuns.Add(MCIT_RunPlain(TEXT("[")));
					for (const FMCTextRun& R : V.ChargedNames[T]) NameRuns.Add(R);
					NameRuns.Add(MCIT_RunPlain(TEXT("]")));
					MCIT_Apply(NameRuns, MCIT_RarityColor[PRarity], true);
				}
				else NameRuns = MCPlainText(FString::Printf(TEXT("[%s]"), *MCLang_ItemName(Pid))); // no CUSTOM_NAME -> getItemName, no italic
				const FString Fmt = MCLang(TEXT("item.minecraft.crossbow.projectile.single"));
				const int32 Sp = Fmt.Find(TEXT("%s"), ESearchCase::CaseSensitive);
				FMCRichText Single;
				if (Sp != INDEX_NONE)
				{
					if (Sp > 0) Single.Add(MCIT_RunPlain(Fmt.Left(Sp)));
					for (const FMCTextRun& R : NameRuns) Single.Add(R);
					if (Sp + 2 < Fmt.Len()) Single.Add(MCIT_RunPlain(Fmt.Mid(Sp + 2)));
				}
				else Single.Add(MCIT_RunPlain(Fmt)); // no placeholder: the argument is dropped, as in TranslatableContents
				Lines.Add(Single);
			}
			else // :118-119 multiple(count, hoverName): hoverName = custom name if present else item name (ItemStack.java:810-813)
			{
				Lines.Add(MCPlainText(MCIT_Lang(TEXT("item.minecraft.crossbow.projectile.multiple"), { FString::FromInt(Count), (bTName && !TName.IsEmpty()) ? TName : MCLang_ItemName(Pid) })));
			}
			// :122-125: default display, player null, TooltipFlag.NORMAL, "  " prefix, whole line GRAY
			FMCHudState::FSlot PS;
			PS.ItemId = Pid;
			PS.Count = 1;
			if (bTName) PS.CustomName = TName; // the template stack carries its custom_name into the sub-tooltip
			const TArray<FMCRichText> Sub = MCItemTooltip_Lines(PS, false, false, RegName, false); // ChargedProjectiles.java:124 player null
			for (const FMCRichText& L : Sub)
			{
				FMCRichText PL;
				PL.Add(MCIT_Run(TEXT("  "), MCIT_C_GRAY, false)); // literal("  ") under the GRAY root
				for (const FMCTextRun& R : L)
				{
					FMCTextRun RR = R;
					if (!RR.bHasColor) { RR.Color = MCIT_C_GRAY; RR.bHasColor = true; } // children inherit GRAY unless styled
					PL.Add(RR);
				}
				Lines.Add(PL);
			}
			Idx += Count;
		}
	}

	// --- :896 FIREWORKS, Fireworks.java:36-73 ---
	if (V.bHasFireworks && Shows(72))
	{
		if (V.FireworkFlight > 0) // :38-40
		{
			FMCRichText L = MCPlainText(MCIT_Lang(TEXT("item.minecraft.firework_rocket.flight_duration"), { FString::FromInt(V.FireworkFlight) }));
			MCIT_Apply(L, MCIT_C_GRAY, false);
			Lines.Add(L);
		}
		int32 Idx = 0;
		while (Idx < V.Fireworks.Num())
		{
			const FMCFireworkExplosion& Cur = V.Fireworks[Idx];
			int32 Count = 1;
			while (Idx + Count < V.Fireworks.Num() && MCIT_FireworkEqual(Cur, V.Fireworks[Idx + Count])) ++Count; // :45-56 group equal explosions
			FMCRichText ShapeName = MCIT_FireworkShapeName(Cur.Shape); // :64 shape.getName()
			if (Count == 1) // :65-66 single_star GRAY
			{
				FMCRichText L = MCPlainText(MCIT_Lang(TEXT("item.minecraft.firework_rocket.single_star"), { MCTextString(ShapeName) }));
				MCIT_Apply(L, MCIT_C_GRAY, false);
				Lines.Add(L);
			}
			else // :67-68 multiple_stars(count, shapeName) GRAY
			{
				FMCRichText L = MCPlainText(MCIT_Lang(TEXT("item.minecraft.firework_rocket.multiple_stars"), { FString::FromInt(Count), MCTextString(ShapeName) }));
				MCIT_Apply(L, MCIT_C_GRAY, false);
				Lines.Add(L);
			}
			TArray<FMCRichText> Add; // :71 addAdditionalTooltip with a "  " prefix and NO withStyle on the whole line
			MCIT_FireworkAdditional(Cur, Add);
			for (const FMCRichText& L : Add)
			{
				FMCRichText PL;
				PL.Add(MCIT_RunPlain(TEXT("  ")));
				for (const FMCTextRun& R : L) PL.Add(R);
				Lines.Add(PL);
			}
			Idx += Count;
		}
	}

	// --- :897 FIREWORK_EXPLOSION, FireworkExplosion.java:74-78: shape GRAY line + additional lines, no prefix ---
	if (V.bHasFireworkExplosion && Shows(71))
	{
		FMCRichText ShapeLine = MCIT_FireworkShapeName(V.FireworkExplosion.Shape);
		MCIT_Apply(ShapeLine, MCIT_C_GRAY, false);
		Lines.Add(ShapeLine);
		MCIT_FireworkAdditional(V.FireworkExplosion, Lines);
	}

	// --- :898 POTION_CONTENTS, PotionContents.java:247-249: duration scale defaults to 1.0F, tickrate 20 ---
	if (V.bHasPotionContents && Shows(54))
	{
		const float Scale = V.bHasPotionDurationScale ? V.PotionDurationScale : 1.0F;
		const TArray<FMCRichText> PL = MCIT_PotionTooltip(V.PotionEffects, Scale);
		for (const FMCRichText& L : PL) Lines.Add(L);
	}

	// --- :899 JUKEBOX_PLAYABLE, JukeboxPlayable.java:32-35 mergeStyles(song.description(), GRAY) ---
	if (V.bHasJukeboxPlayable && Shows(67))
	{
		const FString Song = !V.DefaultSong.IsEmpty() ? V.DefaultSong : MCIT_Holder(TEXT("minecraft:jukebox_song"), V.JukeboxSong, MCIT_JukeboxSongs, UE_ARRAY_COUNT(MCIT_JukeboxSongs));
		const FNbtTag* SongData = MCReg_Find(TEXT("jukebox_song"), Song); FMCRichText L = SongData ? MCReg_Text(SongData, TEXT("description")) : MCPlainText(MCLang(*FString::Printf(TEXT("jukebox_song.minecraft.%s"), *Song)));
		MCIT_Apply(L, MCIT_C_GRAY, false);
		Lines.Add(L);
	}

	// --- :900 TRIM, ArmorTrim.java:27-37 ---
	if (V.bHasTrim && Shows(59))
	{
		FMCRichText Title = MCPlainText(MCLang(TEXT("item.minecraft.smithing_template.upgrade"))); // :27-30 UPGRADE_TITLE GRAY
		MCIT_Apply(Title, MCIT_C_GRAY, false);
		Lines.Add(Title);
		int32 Mat = (V.TrimMaterial >= 0 && V.TrimMaterial < (int32)UE_ARRAY_COUNT(MCIT_TrimMaterials)) ? V.TrimMaterial : 0;
		FString MatId = MCEntity_RegistryName(TEXT("minecraft:trim_material"), V.TrimMaterial); MatId.RemoveFromStart(TEXT("minecraft:"));
		if (MatId.IsEmpty()) MatId = MCIT_TrimMaterials[Mat].Name;
		for (int32 i = 0; i < (int32)UE_ARRAY_COUNT(MCIT_TrimMaterials); ++i) if (MatId == MCIT_TrimMaterials[i].Name) Mat = i; // the colour
		const FString PatId = MCIT_Holder(TEXT("minecraft:trim_pattern"), V.TrimPattern, MCIT_TrimPatterns, UE_ARRAY_COUNT(MCIT_TrimPatterns));
		const FNbtTag *MatData = MCReg_Find(TEXT("trim_material"), MatId), *PatData = MCReg_Find(TEXT("trim_pattern"), PatId); FMCRichText MatText = MatData ? MCReg_Text(MatData, TEXT("description")) : FMCRichText();
		const int32 MatColor = !MatData ? MCIT_TrimMaterials[Mat].Color : MatText.Num() && MatText[0].bHasColor ? MatText[0].Color : -1; // copyWithStyle takes the style of the material's description; -1: none
		FMCRichText PatLine; // :34 space().append(pattern.description().copyWithStyle(material))
		PatLine.Add(MCIT_RunPlain(TEXT(" ")));
		FMCRichText PatName = PatData ? MCReg_Text(PatData, TEXT("description")) : MCPlainText(MCLang(*FString::Printf(TEXT("trim_pattern.minecraft.%s"), *PatId)));
		if (MatColor != -1) MCIT_Apply(PatName, MatColor, false);
		for (const FMCTextRun& R : PatName) PatLine.Add(R);
		Lines.Add(PatLine);
		FMCRichText MatLine; // :35 space().append(material.description())
		MatLine.Add(MCIT_RunPlain(TEXT(" ")));
		FMCRichText MatName = MatData ? MatText : MCPlainText(MCLang(*FString::Printf(TEXT("trim_material.minecraft.%s"), *MatId)));
		if (MatColor != -1) MCIT_Apply(MatName, MatColor, false);
		for (const FMCTextRun& R : MatName) MatLine.Add(R);
		Lines.Add(MatLine);
	}

	// --- :901 STORED_ENCHANTMENTS + :902 ENCHANTMENTS, ItemEnchantments.java:58-76 ---
	if (V.bHasStoredEnchants && Shows(46) && V.StoredEnchants.Num() > 0)
	{
		const TArray<FMCRichText> EL = MCIT_EnchantLines(V.StoredEnchants, RegName);
		for (const FMCRichText& L : EL) Lines.Add(L);
	}
	if (V.bHasEnchants && Shows(13) && V.Enchants.Num() > 0)
	{
		const TArray<FMCRichText> EL = MCIT_EnchantLines(V.Enchants, RegName);
		for (const FMCRichText& L : EL) Lines.Add(L);
	}

	// --- :903 DYED_COLOR, DyedItemColor.java:84-91 ---
	if (V.bHasDyedColor && Shows(48))
	{
		if (bAdvanced)
		{
			FMCRichText L = MCPlainText(MCIT_Lang(TEXT("item.color"), { FString::Printf(TEXT("#%06X"), V.DyedColor) }));
			MCIT_Apply(L, MCIT_C_GRAY, false);
			Lines.Add(L);
		}
		else
		{
			FMCRichText L = MCPlainText(MCLang(TEXT("item.dyed")));
			MCIT_Apply(L, MCIT_C_GRAY, true); // GRAY ITALIC
			Lines.Add(L);
		}
	}

	// --- :904 PROFILE, ResolvableProfile.java:95,130-132: Dynamic -> DYNAMIC_TOOLTIP GRAY, Static renders nothing.
	// The wire keeps neither the uuid nor the partial/full split (MCConnection.cpp), so the Dynamic branch is ported. ---
	if (V.bHasProfile && V.bDynamicProfile && Shows(73)) // a full profile adds no line (ResolvableProfile.Static.addToTooltip)
	{
		FMCRichText L = MCPlainText(MCLang(TEXT("component.profile.dynamic")));
		MCIT_Apply(L, MCIT_C_GRAY, false);
		Lines.Add(L);
	}

	// --- :905 LORE, ItemLore.java:23,30,44-46: LORE_STYLE = DARK_PURPLE + italic merged per line ---
	if (V.bHasLore && Shows(11))
	{
		for (const FMCRichText& L : V.Lore)
		{
			FMCRichText RL = L;
			MCIT_Apply(RL, MCIT_C_DARK_PURPLE, true);
			Lines.Add(RL);
		}
	}

	// --- :906 SULFUR_CUBE_CONTENT, SulfurCubeContent.java:25-30: translatable(...content, create().getHoverName()) ITALIC GRAY ---
	if (V.bHasSulfurCube && Shows(81))
	{
		const FString ContentName = (V.bHasSulfurName && !MCTextString(V.SulfurName).IsEmpty()) ? MCTextString(V.SulfurName) : MCLang_ItemName(V.SulfurItemId); // getHoverName (:810-813)
		FMCRichText L = MCPlainText(MCIT_Lang(TEXT("entity.minecraft.sulfur_cube.content"), { ContentName }));
		MCIT_Apply(L, MCIT_C_GRAY, true); // :28-29 withStyle(ITALIC, GRAY)
		Lines.Add(L);
	}

	// --- :907 addAttributeTooltips, ItemStack.java:965-982: the only gate is shows(ATTRIBUTE_MODIFIERS) ---
	if (Shows(16))
	{
		for (int32 G = 0; G < 11; ++G) // EquipmentSlotGroup.values() order (:12-23)
		{
			bool bFirst = true;
			auto EmitHeader = [&Lines, G]()
			{
				Lines.Add(FMCRichText()); // :972 CommonComponents.EMPTY
				FMCRichText H = MCPlainText(MCLang(*FString::Printf(TEXT("item.modifiers.%s"), MCIT_SlotNames[G]))); // :973 GRAY
				MCIT_Apply(H, MCIT_C_GRAY, false);
				Lines.Add(H);
			};
			// ItemStack.forEachModifier (:1023-1027): own modifiers first, exact slot-group equality
			// (ItemAttributeModifiers.java:61-67); DisplayType 1 HIDDEN skipped (:970), 2 OVERRIDE renders as default.
			for (const FMCItemValues::FAttrModifier& M : V.AttrModifiers)
			{
				if (M.SlotGroup != G || M.DisplayType == 1) continue;
				if (bFirst) { EmitHeader(); bFirst = false; }
				Lines.Add(MCIT_AttrLine(M.AttrId, M.Amount, M.Operation, M.ModName)); // :977 tooltip.apply
			}
			// then enchantment modifiers (EnchantmentHelper.forEachModifier :376-382), Display.attributeModifiers.
			for (const FMCItemValues::FEnchantment& E : V.Enchants)
			{
				if (const FNbtTag* D = MCReg_Find(TEXT("enchantment"), MCIT_EnchantName(E.Id, RegName))) // EnchantmentAttributeEffect.java:20-29, definition().slots().contains(slot)
				{
					const FNbtTag *Slots = D->Find(TEXT("slots")), *Fx = MCReg_Get(D, TEXT("effects.minecraft:attributes")); bool bHere = false; if (!Slots || !Fx) continue;
					for (const TUniquePtr<FNbtTag>& Sl : Slots->List) bHere |= Sl && Sl->Str == MCIT_SlotNames[G]; if (!bHere) continue;
					for (const TUniquePtr<FNbtTag>& X : Fx->List)
					{
						FString Attr = MCReg_Str(X.Get(), TEXT("attribute")), Operation = MCReg_Str(X.Get(), TEXT("operation")); Attr.RemoveFromStart(TEXT("minecraft:")); int32 AttrId = -1; for (int32 i = 0; i < (int32)UE_ARRAY_COUNT(MCIT_Attributes); ++i) if (Attr == MCIT_AttrPath(i)) AttrId = i; if (AttrId < 0) continue;
						if (bFirst) { EmitHeader(); bFirst = false; } Lines.Add(MCIT_AttrLine(AttrId, MCReg_Level(X->Find(TEXT("amount")), E.Level), Operation == TEXT("add_multiplied_base") ? 1 : Operation == TEXT("add_multiplied_total") ? 2 : 0));
					}
					continue;
				}
				const int32 EIdx = MCIT_EnchantIndex(MCIT_EnchantName(E.Id, RegName));
				for (const FMCITEnchantAttr& EA : MCIT_EnchantAttrs)
				{
					if (EA.EnchId != EIdx || EA.SlotGroup != G) continue;
					double Amount = 0;
					MCIT_EnchantAttrAmount(EIdx, E.Level, Amount);
					if (bFirst) { EmitHeader(); bFirst = false; }
					Lines.Add(MCIT_AttrLine(EA.AttrId, Amount, EA.Op));
					break;
				}
			}
		}
	}

	// --- :908-909 unit components, addUnitComponentToTooltip (:957-963): has && shows ---
	if (V.bIntangibleProjectile && Shows(22))
	{
		FMCRichText L = MCPlainText(MCLang(TEXT("item.intangible"))); // :110 INTANGIBLE_TOOLTIP GRAY
		MCIT_Apply(L, MCIT_C_GRAY, false);
		Lines.Add(L);
	}
	if (V.bUnbreakable && Shows(4))
	{
		FMCRichText L = MCPlainText(MCLang(TEXT("item.unbreakable"))); // :104-110 UNBREAKABLE_TOOLTIP BLUE
		MCIT_Apply(L, MCIT_C_BLUE, false);
		Lines.Add(L);
	}

	// --- :910-911 SIGN_TEXT_FRONT/BACK, SignText.createTooltip (:163-171): EMPTY renders nothing; else title GRAY
	// (FRONT_TEXT :50 / BACK_TEXT :51, translatable GRAY) then literal("  ").append(each RAW message) (:167-168).
	// EMPTY (:52-53) = 4 empty messages both sides, DyeColor.BLACK (=15), no glow; equals (:141-148) compares all of it. ---
	if ((V.bHasSignFront && Shows(119)) || (V.bHasSignBack && Shows(120)))
	{
		auto SignLines = [&Lines](const FMCItemValues::FSignText& ST, const TCHAR* TitleKey)
		{
			bool bEmpty = ST.Color == 15 && !ST.bGlow;
			for (int32 i = 0; i < 4 && bEmpty; ++i) bEmpty = MCTextString(ST.Messages[i]).IsEmpty() && MCTextString(ST.Filtered[i]).IsEmpty();
			if (bEmpty) return;
			FMCRichText Title = MCPlainText(MCLang(TitleKey));
			MCIT_Apply(Title, MCIT_C_GRAY, false);
			Lines.Add(Title);
			for (int32 i = 0; i < 4; ++i) // :167-168 literal("  ") unstyled, then the message's own runs
			{
				FMCRichText L;
				L.Add(MCIT_RunPlain(TEXT("  ")));
				for (const FMCTextRun& R : ST.Messages[i]) L.Add(R);
				Lines.Add(L);
			}
		};
		if (V.bHasSignFront) SignLines(V.SignFront, TEXT("sign.front_text"));
		if (V.bHasSignBack) SignLines(V.SignBack, TEXT("sign.back_text"));
	}

	// --- :912 OMINOUS_BOTTLE_AMPLIFIER, OminousBottleAmplifier.java:36-39: BAD_OMEN, 120000 ticks, amplifier = value ---
	if (V.bHasOminousBottle && Shows(66))
	{
		TArray<FMCItemValues::FEffect> Eff;
		FMCItemValues::FEffect E;
		E.Id = 30;
		E.Amplifier = V.OminousAmplifier;
		E.Duration = 120000;
		Eff.Add(E);
		const TArray<FMCRichText> PL = MCIT_PotionTooltip(Eff, 1.0F);
		for (const FMCRichText& L : PL) Lines.Add(L);
	}

	// --- :913 SUSPICIOUS_STEW_EFFECTS, SuspiciousStewEffects.java:46-56: creative gate only, one addPotionTooltip call ---
	if (V.bHasStewEffects && Shows(56) && bCreative)
	{
		TArray<FMCItemValues::FEffect> Eff;
		for (const TPair<int32, int32>& Entry : V.StewEffects)
		{
			FMCItemValues::FEffect E;
			E.Id = Entry.Key;
			E.Amplifier = 0;
			E.Duration = Entry.Value;
			Eff.Add(E);
		}
		const TArray<FMCRichText> PL = MCIT_PotionTooltip(Eff, 1.0F);
		for (const FMCRichText& L : PL) Lines.Add(L);
	}

	// --- :914 BLOCK_STATE, BlockItemStateProperties.java:69-75: only honey_level renders ---
	if (V.bHasBlockState && Shows(79))
	{
		const FString* Honey = V.BlockState.Find(TEXT("honey_level"));
		if (Honey)
		{
			FMCRichText L = MCPlainText(MCIT_Lang(TEXT("container.beehive.honey"), { *Honey, TEXT("5") }));
			MCIT_Apply(L, MCIT_C_GRAY, false);
			Lines.Add(L);
		}
	}

	// --- :915 ENTITY_DATA, TypedEntityData.java:198-205: peaceful world + !isAllowedInPeaceful -> RED ---
	if (V.bHasEntityData && Shows(61) && GMCGameScreens.WorldDifficulty == 0 && MCIT_NotInPeaceful(V.EntityDataTypeId)) // Difficulty.PEACEFUL = 0 (Difficulty.java:11-14)
	{
		FMCRichText L = MCPlainText(MCLang(TEXT("item.spawn_egg.peaceful")));
		MCIT_Apply(L, MCIT_C_RED, false);
		Lines.Add(L);
	}

	// --- :916-919 spawner / trial spawner BLOCK_ENTITY_DATA: Spawner.appendHoverText(data, builder, "SpawnData") (Spawner.java:18-38) ---
	if ((Path == TEXT("spawner") || Path == TEXT("trial_spawner")) && Shows(63)) // :916-919; a null component still reaches appendHoverText (:30-31 null -> desc branch)
	{
		FString EntityId;
		if (V.bHasBlockEntityData)
		if (const TUniquePtr<FNbtTag>* SD = V.BlockEntityData.Compound.Find(TEXT("SpawnData"))) // :32-33 getCompound("SpawnData").flatMap
		{
			const FNbtTag* SDT = SD->Get();
			if (SDT && SDT->Type == ENbtType::Compound)
			if (const TUniquePtr<FNbtTag>* Ent = SDT->Compound.Find(TEXT("entity"))) // :34 getCompound("entity")
			{
				const FNbtTag* EntT = Ent->Get();
				if (EntT && EntT->Type == ENbtType::Compound)
				if (const TUniquePtr<FNbtTag>* Id = EntT->Compound.Find(TEXT("id"))) // :35 et.read("id", EntityType.CODEC): the id string
				{
					if (Id->Get() && Id->Get()->Type == ENbtType::String) EntityId = Id->Get()->Str;
				}
			}
		}
		if (!EntityId.IsEmpty()) // :36-38: translatable(type.getDescriptionId()).GRAY; a missing/invalid id flatMaps to null
		{
			FMCRichText L = MCPlainText(MCLang(*FString::Printf(TEXT("entity.minecraft.%s"), *MCIT_StripNamespace(EntityId))));
			MCIT_Apply(L, MCIT_C_GRAY, false);
			Lines.Add(L);
		}
		else // :22-25: EMPTY + desc1 GRAY + CommonComponents.space().append(desc2 BLUE)
		{
			Lines.Add(FMCRichText());
			FMCRichText D1 = MCPlainText(MCLang(TEXT("block.minecraft.spawner.desc1")));
			MCIT_Apply(D1, MCIT_C_GRAY, false);
			Lines.Add(D1);
			FMCRichText D2;
			D2.Add(MCIT_RunPlain(TEXT(" ")));
			const FMCRichText D2Text = MCPlainText(MCLang(TEXT("block.minecraft.spawner.desc2")));
			for (const FMCTextRun& R : D2Text) D2.Add(R); // desc2 runs carry their own BLUE style in Java (:24 .withStyle(BLUE)); apply on the text runs
			FMCRichText D2Blue = D2;
			MCIT_Apply(D2Blue, MCIT_C_BLUE, false);
			Lines.Add(D2Blue);
		}
	}

	// --- :921-926 CAN_BREAK + :928-933 CAN_PLACE_ON ---
	if (V.bHasCanBreak && Shows(15))
	{
		Lines.Add(FMCRichText()); // :923 EMPTY
		FMCRichText H = MCPlainText(MCLang(TEXT("item.canBreak"))); // :33 CAN_BREAK_HEADER GRAY
		MCIT_Apply(H, MCIT_C_GRAY, false);
		Lines.Add(H);
		const TArray<FMCRichText> PL = MCIT_PredicateLines(V.CanBreak);
		for (const FMCRichText& L : PL) Lines.Add(L);
	}
	if (V.bHasCanPlaceOn && Shows(14))
	{
		Lines.Add(FMCRichText()); // :930 EMPTY
		FMCRichText H = MCPlainText(MCLang(TEXT("item.canPlace"))); // :34 CAN_PLACE_HEADER GRAY
		MCIT_Apply(H, MCIT_C_GRAY, false);
		Lines.Add(H);
		const TArray<FMCRichText> PL = MCIT_PredicateLines(V.CanPlaceOn);
		for (const FMCRichText& L : PL) Lines.Add(L);
	}

	// --- :935-945 advanced tooltips ---
	if (bAdvanced)
	{
		// :936-938 isDamaged && shows(DAMAGE): ItemStack.java:425-443. The wire's S.MaxDamage/S.Damage are the
		// item-default components; has() in Java covers those too. The durability line is PLAIN (no style).
		const int32 Max = V.bHasMaxDamage ? V.MaxDamage : S.MaxDamage;
		const int32 Damage = FMath::Clamp(V.bHasDamage ? V.Damage : S.Damage, 0, Max);
		const bool bDamageable = (V.bHasMaxDamage || S.MaxDamage > 0) && !V.bUnbreakable && (V.bHasDamage || S.Damage > 0);
		if (bDamageable && Damage > 0 && Shows(3))
		{
			Lines.Add(MCPlainText(MCIT_Lang(TEXT("item.durability"), { FString::FromInt(Max - Damage), FString::FromInt(Max) })));
		}
		// :940 literal(BuiltInRegistries.ITEM.getKey(item).toString()) DARK_GRAY — the raw "namespace:path"
		FString RegId = RegName(TEXT("minecraft:item"), S.ItemId);
		if (RegId.IsEmpty() && S.ItemId > 0) RegId = TEXT("minecraft:") + MCItemModels::NameOf(S.ItemId); // items are a built in registry: the server never sends their names
		if (!RegId.IsEmpty())
		{
			FMCRichText L = MCPlainText(RegId);
			MCIT_Apply(L, MCIT_C_DARK_GRAY, false);
			Lines.Add(L);
		}
		// :941-944 components.size() = prototype defaults merged with the patch (PatchedDataComponentMap.java:188-196).
		// V.DefaultCompIds holds the prototype ids (MCItemValues.cpp MCItemDefaultComponents, RemovedIds already applied);
		// the wire flags add the patch-carried ids Java would also see. Wire ids per GCompTypes (MCItemIcons.generated.h:5179).
		TArray<int32> CompIds = V.DefaultCompIds;
		auto AddId = [&CompIds](int32 Id) { if (!CompIds.Contains(Id)) CompIds.Add(Id); };
		if (V.bHasCustomName) AddId(6);
		if (V.bHasItemName) AddId(9);
		if (V.bHasRarity) AddId(12);
		if (V.bHasEnchants) AddId(13);
		if (V.bHasStoredEnchants) AddId(46);
		if (V.bHasLore) AddId(11);
		if (V.bUnbreakable) AddId(4);
		if (V.bHasAttrModifiers) AddId(16);
		if (V.bHasTooltipDisplay) AddId(18);
		if (V.bIntangibleProjectile) AddId(22);
		if (V.bHasDyedColor) AddId(48);
		if (V.bHasMapId) AddId(49);
		if (V.bHasChargedProjectiles) AddId(52);
		if (V.bHasBundleContents) AddId(53);
		if (V.bHasPotionContents) AddId(54);
		if (V.bHasPotionDurationScale) AddId(55);
		if (V.bHasStewEffects) AddId(56);
		if (V.bHasWrittenBook) AddId(58);
		if (V.bHasTrim) AddId(59);
		if (V.bHasInstrument) AddId(64);
		if (V.bHasOminousBottle) AddId(66);
		if (V.bHasJukeboxPlayable) AddId(67);
		if (V.bHasFireworkExplosion) AddId(71);
		if (V.bHasFireworks) AddId(72);
		if (V.bHasProfile) AddId(73);
		if (V.bHasBannerPatterns) AddId(75);
		if (V.bHasPotDecorations) AddId(77);
		if (V.bHasContainer) AddId(78);
		if (V.bHasBlockState) AddId(79);
		if (V.bHasBees) AddId(80);
		if (V.bHasContainerLoot) AddId(83);
		if (V.bHasCanBreak) AddId(15);
		if (V.bHasCanPlaceOn) AddId(14);
		if (V.bHasDamage || S.Damage > 0) AddId(3);
		if (V.bHasMaxDamage || S.MaxDamage > 0) AddId(2);
		if (V.bHasTropicalFish) { AddId(96); if (V.TropicalBaseColor >= 0) AddId(97); if (V.TropicalPatternColor >= 0) AddId(98); } // pattern + optional colours
		if (V.bHasSignFront) AddId(119); // Q402: sign_text_front / sign_text_back (MCItemIcons.generated.h:5299-5300)
		if (V.bHasSignBack) AddId(120);
		if (V.bHasEntityData) AddId(61); // entity_data (:5241)
		if (V.bHasBlockEntityData) AddId(63); // block_entity_data (:5243)
		if (V.bHasSulfurCube) AddId(81); // sulfur_cube_content (:5261)
		const int32 CompCount = CompIds.Num();
		if (CompCount > 0)
		{
			FMCRichText L = MCPlainText(MCIT_Lang(TEXT("item.components"), { FString::FromInt(CompCount) }));
			MCIT_Apply(L, MCIT_C_DARK_GRAY, false);
			Lines.Add(L);
		}
	}
	// :947-949 DISABLED_ITEM_TOOLTIP = translatable("item.disabled") RED (ItemStack.java:152), gated on player != null.
	// Item.requiredFeatures is VANILLA_SET for every item (Item.java:395 default; block items copy block.requiredFeatures
	// at Items.java:2985 and no block overrides it), so isEnabled = the world's features contain "minecraft:vanilla"
	// (FeatureElement.java:15-17 isSubsetOf; the synced set is UMCConnection::EnabledFeatures, MCConnection.cpp:1600-1608).
	if (bHasPlayer)
	{
		const UMCConnection* Conn = MCSound_Connection(); // null outside a world = Java's player == null (:947)
		if (Conn && !Conn->HasEnabledFeature(TEXT("minecraft:vanilla")))
		{
			FMCRichText L = MCPlainText(MCLang(TEXT("item.disabled")));
			MCIT_Apply(L, MCIT_C_RED, false);
			Lines.Add(L);
		}
	}
	// Dead here, ported as no-ops: :951-954 OP warning (shouldPrintOpWarning false), MAP_POST_PROCESSING (not carried -> null).

	return Lines;
}

// PotionContents.getColorOptional (PotionContents.java:134-152) over the potion's own effects, then the custom ones: the mean of the
// effect colours (MobEffects.java, registration order) weighted by level. -1 = no visible effect, the item's default colour stands.
int32 MCPotion_Color(int32 PotionId, const TArray<FIntPoint>& Custom)
{
	static const int32 Colors[] = { 3402751, 9154528, 14270531, 4866583, 16762624, 16262179, 11101546, 16646020, 5578058, 13458603, 9520880, 16750848, 10017472, 16185078, 2039587, 12779366, 5797459, 4738376, 8889187, 7561558, 16284963, 2445989, 16262179, 9740385, 13565951, 5882118, 12624973, 15978425, 1950417, 8954814, 745784, 4521796, 2696993, 1484454, 14565464, 12438015, 7891290, 10092451, 9214860, 65518, 10415854 };
	int32 Rd = 0, Gr = 0, Bl = 0, Weight = 0;
	auto Add = [&](int32 Effect, int32 Amp) { if (Effect < 0 || Effect >= (int32)UE_ARRAY_COUNT(Colors)) return; const int32 C = Colors[Effect], W = Amp + 1; Rd += W * (C >> 16 & 255); Gr += W * (C >> 8 & 255); Bl += W * (C & 255); Weight += W; };
	if (PotionId >= 0 && PotionId < (int32)UE_ARRAY_COUNT(MCIT_Potions)) for (int32 i = 0; i < MCIT_Potions[PotionId].Num; ++i) Add(MCIT_Potions[PotionId].Eff[i], MCIT_Potions[PotionId].Amp[i]);
	for (const FIntPoint& E : Custom) Add(E.X, E.Y);
	return Weight ? (Rd / Weight) << 16 | (Gr / Weight) << 8 | (Bl / Weight) : -1;
}
