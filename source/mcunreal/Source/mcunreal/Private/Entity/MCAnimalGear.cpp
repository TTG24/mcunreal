// MCGear_Animal: ports of c264 ER/layers/{SimpleEquipmentLayer, LlamaDecorLayer, WolfArmorLayer, HorseMarkingLayer,
// RopesLayer, WolfCollarLayer, EquipmentLayerRenderer}.java plus the addLayer blocks of PigRenderer, StriderRenderer,
// HorseRenderer, UndeadHorseRenderer, DonkeyRenderer, CamelRenderer, CamelHuskRenderer, LlamaRenderer, WolfRenderer,
// NautilusRenderer, ZombieNautilusRenderer, HappyGhastRenderer. ER = S/c264/net/minecraft/client.
#include "Entity/MCAnimalGear.h"

#include "Entity/MCArmorLooks.h"
#include "Entity/MCEntityKeys.generated.h"
#include "Entity/MCVisualCtx.h"

namespace
{
	// SynchedEntityData.get(key): IntVal when the key was sent, else the entity's default (MCEntityStore.h:66).
	int32 MCGInt(const FMCEntityRecord& R, int32 Key, int32 Def)
	{
		const FMCMetaValue* V = R.Metadata.Find(Key);
		return V ? V->IntVal : Def;
	}

	// DyedItemColor.getOrDefault(stack, 0) (DyedItemColor.java:30-33): dyed -> ARGB.opaque(rgb) (ARGB.java:276-278),
	// undyed -> 0. MCArmor_Layers takes -1 as "no dye" (EquipmentLayerRenderer.java:73,110); black dye 0x000000
	// becomes 0xFF000000, a real tint (never test opaque ARGB with >= 0).
	int32 MCDye(const FMCEquipItem& E) { return E.Dye != -1 ? E.Dye | (int32)0xFF000000 : -1; }

	// Equipment asset of a body item: carpets and harnesses use the item name as the asset itself
	// (EquipmentAssets.java:23 "<color>_carpet", :26 "<color>_harness"; items registered Items.java:1474-1483,
	// ItemIds.java:474), everything else through MCArmor_AssetOfItem (saddle, horse/nautilus/wolf armour).
	FString MCAssetOf(const FString& ItemName)
	{
		if (ItemName.EndsWith(TEXT("_carpet")) || ItemName.EndsWith(TEXT("_harness"))) return ItemName;
		return MCArmor_AssetOfItem(ItemName);
	}

	// EquipmentLayerRenderer.renderLayers :80-90 on an already-posed gear model: one draw per row, per-row dye
	// tint (getColorForLayer :106-114), color 0 skipped (:82), armorCutoutNoCull (:86) -> never translucent.
	void MCGearLayers(const FMCGearCtx& C, const mcm::Model& M, const FString& Asset, const TCHAR* LayerType, int32 Dye, FMCItemMeshes& Out)
	{
		TArray<FMCArmorLayer> Layers;
		MCArmor_Layers(Asset, LayerType, Dye, Layers);
		double Lift = 0; // layers share their faces; equal depth would flicker
		for (const FMCArmorLayer& L : Layers)
		{
			Lift += 0.0015;
			if (L.Tint.A == 0) continue; // :82 color == 0 -> skip the layer
			MCVis_Part(*M.root, C.Pose, TEXT("mob/") + L.Texture, L.bTranslucent, C.Light, Out, L.Tint, C.Overlay, Lift);
		}
	}

	// SimpleEquipmentLayer.java:58-76: item from the slot; empty item or no asset -> nothing draws (:59-60);
	// babies only when a baby model exists (:60-61); the gear model is posed with the state (:61-66).
	void MCGear_Equip(const FMCGearCtx& C, const FMCEntityRecord& R, int32 Slot, const TCHAR* LayerType,
		const char* AdultClass, const char* AdultLayer, const char* BabyClass, const char* BabyLayer, FMCItemMeshes& Out)
	{
		const FMCEquipItem& E = R.Equip[Slot]; // slot 6 body, 7 saddle (MCEntityStore.h:85)
		if (E.IsEmpty()) return;               // :59-60 equippable == null / empty stack
		const FString Asset = MCAssetOf(MCItemModels::NameOf(E.ItemId));
		if (Asset.IsEmpty()) return;           // :60 assetId().isEmpty()
		mcm::Model* M = nullptr;
		if (C.S.isBaby)
		{
			if (!BabyClass) return;            // :60 (!isBaby || babyModel != null)
			M = C.Model(BabyClass, BabyLayer); // :61 model = isBaby ? babyModel : adultModel
		}
		else M = C.Model(AdultClass, AdultLayer);
		if (!M) return; // layer not exported by MakeModel (MCModelRuntime.h:188)
		M->setupAnim(C.S);
		MCGearLayers(C, *M, Asset, LayerType, MCDye(E), Out);
	}

	// HorseMarkingLayer.java:56-68 on the renderer's body model (HorseRenderer.java:55): marking texture from the
	// variant's high byte (Horse.java:118-119), Markings.byId WRAP % 5 (Markings.java:13, ByIdMap.java:75);
	// NONE (:19-20) and invisible entities skip (:58); entityTranslucent (:64).
	void MCGear_HorseMarkings(const FMCGearCtx& C, const FMCEntityRecord& R, FMCItemMeshes& Out)
	{
		const int32 V = MCGInt(R, MCKey::Horse::DATA_ID_TYPE_VARIANT, 0); // Horse.java:41,62 default 0
		const int32 Mark = ((V & 0xFF00) >> 8) % 5;                       // Horse.java:118-119; mask keeps V >= 0 so % is Mth.positiveModulo
		if (Mark == 0 || C.S.isInvisible) return;                         // :19-20 NONE -> INVISIBLE_TEXTURE, :58 skip
		static const TCHAR* MarkTex[] = { nullptr, TEXT("white"), TEXT("whitefield"), TEXT("whitedots"), TEXT("blackdots") }; // :21-40
		const FString Tex = FString(TEXT("mob/horse/horse_markings_")) + MarkTex[Mark] + (C.S.isBaby ? FString(TEXT("_baby")) : FString()); // :56-57 baby variant
		if (C.Body) MCVis_Part(*C.Body->root, C.Pose, Tex, true, C.Light, Out, FColor::White, C.Overlay, 0.0015); // :61 getParentModel(), :64 translucent
	}

	// WolfRenderer.java:17-18: WolfArmorLayer then WolfCollarLayer.
	void MCGear_Wolf(const FMCGearCtx& C, const FMCEntityRecord& R, FMCItemMeshes& Out)
	{
		const FMCEquipItem& E = R.Equip[6]; // WolfRenderer.java:44 bodyArmorItem = getBodyArmorItem()
		if (!E.IsEmpty() && !C.S.isBaby)    // WolfArmorLayer.java:55 (wolf_armor asset armadillo_scute is never empty)
		{
			const FString Asset = MCAssetOf(MCItemModels::NameOf(E.ItemId)); // MCArmorLooks.cpp:169
			if (!Asset.IsEmpty())
			{
				mcm::Model* M = C.Model("AdultWolfModel", "wolf_armor#main"); // :41 WOLF_ARMOR (ModelLayers.java:286)
				if (M)
				{
					M->setupAnim(C.S);
					MCGearLayers(C, *M, Asset, TEXT("wolf_body"), MCDye(E), Out); // :58 WOLF_BODY
					// :68, :81-85 crackiness overlay: Crackiness.WOLF_ARMOR level (Crackiness.java:7,36-40 ordinals
					// NONE 0, LOW 1, MEDIUM 2, HIGH 3); the item's damage is not on the wire, C.S.crackiness carries the level.
					static const TCHAR* CrackTex[] = { nullptr, TEXT("mob/wolf/wolf_armor_crackiness_low"), TEXT("mob/wolf/wolf_armor_crackiness_medium"), TEXT("mob/wolf/wolf_armor_crackiness_high") }; // :28-35
					const int32 Lvl = C.S.crackiness;
					if (Lvl >= 1 && Lvl <= 3) MCVis_Part(*M->root, C.Pose, CrackTex[Lvl], false, C.Light, Out, FColor::White, C.Overlay, 0.0045); // :82 != NONE; wolfArmorCracks is a nonOit entity cutout (RenderTypes.java:134-141)
				}
			}
		}
		// WolfCollarLayer.java:32-39: tame wolves only (WolfRenderer.java:43 collarColor null when untame;
		// TamableAnimal.java:115-116 flags bit 2), invisible skips (:33). DyeColor.byId ZERO strategy
		// (DyeColor.java:42, ByteBufCodecs.java:653-654, ByIdMap.java:71-73): out of range -> WHITE.
		const int32 Tame = MCGInt(R, MCKey::TamableAnimal::DATA_FLAGS_ID, 0);
		if ((Tame & 4) != 0 && !C.S.isInvisible && C.Body)
		{
			const int32 CollarId = MCGInt(R, MCKey::Wolf::DATA_COLLAR_COLOR, 14); // Wolf.java:112,229 default RED
			const int32 Dye = (CollarId >= 0 && CollarId < 16) ? CollarId : 0;
			const FString Tex = C.S.isBaby ? FString(TEXT("mob/wolf/wolf_collar_baby")) : FString(TEXT("mob/wolf/wolf_collar")); // :16-17, :35
			MCVis_Part(*C.Body->root, C.Pose, Tex, false, C.Light, Out, GMCDye[Dye], C.Overlay, 0.0015); // :38 entityCutout; TEXTURE_TINT_COLORS == DyeColor.textureDiffuseColor (CommonColors.java:22-39)
		}
	}

	// LlamaDecorLayer.java:41-49 (LlamaRenderer.java:42): an adult with a carpet draws the carpet on the adult
	// decor model (:43-44); otherwise trader llamas draw the trader decor with an empty stack, no dye (:45-48,
	// baby -> trader_llama_baby + baby model, :47, :60).
	void MCGear_Llama(const FMCGearCtx& C, const FMCEntityRecord& R, FMCItemMeshes& Out)
	{
		mcm::RenderState S = C.S;
		S.hasChest = !C.S.isBaby && MCGInt(R, MCKey::AbstractChestedHorse::DATA_ID_CHEST, 0) != 0; // LlamaRenderer.java:57; LlamaModel.java:85-86
		const FMCEquipItem& E = R.Equip[6]; // LlamaRenderer.java:58 bodyItem = getBodyArmorItem()
		if (!E.IsEmpty() && !C.S.isBaby)    // :43 equippable asset present && !isBaby
		{
			const FString Asset = MCItemModels::NameOf(E.ItemId); // carpet asset = item name (EquipmentAssets.java:23)
			if (!Asset.IsEmpty())
			{
				mcm::Model* M = C.Model("LlamaModel", "llama#decor"); // :29 LLAMA_DECOR (ModelLayers.java:154)
				if (M)
				{
					M->setupAnim(S);
					MCGearLayers(C, *M, Asset, TEXT("llama_body"), MCDye(E), Out); // :63 LLAMA_BODY
				}
				return; // :44 item branch drawn, the trader decor below is the else-if
			}
		}
		if (C.Type == TEXT("trader_llama")) // :45 isTraderLlama (Llama.java:83-85 base false, TraderLlama override)
		{
			const bool bBaby = C.S.isBaby;
			mcm::Model* M = C.Model(bBaby ? "BabyLlamaModel" : "LlamaModel", bBaby ? "llama_baby#decor" : "llama#decor"); // :29-30, :60
			if (M)
			{
				M->setupAnim(S);
				MCGearLayers(C, *M, bBaby ? TEXT("trader_llama_baby") : TEXT("trader_llama"), TEXT("llama_body"), -1, Out); // :47 ItemStack.EMPTY -> no dye
			}
		}
	}

	// RopesLayer.java:34-36 (HappyGhastRenderer.java:32): a leashed happy ghast wearing a harness draws the ropes
	// model with the ropes texture (HappyGhastRenderer.java:18). The bare-Identifier submit uses model.renderType
	// (OrderedSubmitNodeCollector.java:84-93); HappyGhastModel -> EntityModel default entityCutout (EntityModel.java:13-15).
	void MCGear_Ropes(const FMCGearCtx& C, const FMCEntityRecord& R, FMCItemMeshes& Out)
	{
		const FMCEquipItem& E = R.Equip[6]; // HappyGhastRenderer.java:51 bodyItem = getItemBySlot(BODY)
		if (MCGInt(R, MCKey::HappyGhast::IS_LEASH_HOLDER, 0) == 0 || E.IsEmpty()) return; // :34 isLeashHolder (HappyGhast.java:74,467 default false); empty stack is not in HARNESSES
		if (!MCItemModels::NameOf(E.ItemId).EndsWith(TEXT("_harness"))) return; // :34 ItemTags.HARNESSES (ItemTags.java:107)
		mcm::Model* M = C.Model("HappyGhastModel", C.S.isBaby ? "happy_ghast_baby_ropes#main" : "happy_ghast_ropes#main"); // :22-23, :35 baby model (ModelLayers.java:133-134)
		if (!M) return;
		M->setupAnim(C.S); // :36 submitModel poses the model with the state
		MCVis_Part(*M->root, C.Pose, TEXT("mob/ghast/happy_ghast_ropes"), false, C.Light, Out, FColor::White, C.Overlay); // HappyGhastRenderer.java:18 GHAST_ROPES; cutout
	}

	// NautilusRenderer.java:20-29 body armour, :30-39 saddle; ZombieNautilusRenderer.java:28-47 identical.
	void MCGear_Nautilus(const FMCGearCtx& C, const FMCEntityRecord& R, FMCItemMeshes& Out)
	{
		MCGear_Equip(C, R, 6, TEXT("nautilus_body"), "NautilusArmorModel", "nautilus_armor#main", nullptr, nullptr, Out); // NAUTILUS_ARMOR ModelLayers.java:168
		MCGear_Equip(C, R, 7, TEXT("nautilus_saddle"), "NautilusSaddleModel", "nautilus#saddle", nullptr, nullptr, Out);  // NAUTILUS_SADDLE ModelLayers.java:167
	}
}

void MCGear_Animal(const FMCGearCtx& C, const FMCEntityRecord& R, FMCItemMeshes& Out)
{
	const FString& T = C.Type;
	if (T == TEXT("horse"))
	{
		MCGear_HorseMarkings(C, R, Out);                                                                        // HorseRenderer.java:55
		MCGear_Equip(C, R, 6, TEXT("horse_body"), "HorseModel", "horse_armor#main", nullptr, nullptr, Out);       // HorseRenderer.java:56-66 (HORSE_ARMOR ModelLayers.java:139)
		MCGear_Equip(C, R, 7, TEXT("horse_saddle"), "EquineSaddleModel", "horse#saddle", nullptr, nullptr, Out);  // HorseRenderer.java:67-77 (HORSE_SADDLE ModelLayers.java:140)
	}
	else if (T == TEXT("skeleton_horse") || T == TEXT("zombie_horse"))
	{
		const bool bSkel = T == TEXT("skeleton_horse"); // UndeadHorseRenderer.java:29-38 body armour, :39-43 saddle; EntityRenderers.java:184-190, :235-241
		MCGear_Equip(C, R, 6, TEXT("horse_body"), "HorseModel", "undead_horse_armor#main", nullptr, nullptr, Out); // UNDEAD_HORSE_ARMOR ModelLayers.java:262
		MCGear_Equip(C, R, 7, bSkel ? TEXT("skeleton_horse_saddle") : TEXT("zombie_horse_saddle"), "EquineSaddleModel", bSkel ? "skeleton_horse#saddle" : "zombie_horse#saddle", nullptr, nullptr, Out); // ModelLayers.java:227, :296
	}
	else if (T == TEXT("donkey") || T == TEXT("mule"))
	{
		const bool bDonkey = T == TEXT("donkey"); // DonkeyRenderer.java:28-32 saddle only (EntityRenderers.java:76-77 donkey, :142-143 mule)
		MCGear_Equip(C, R, 7, bDonkey ? TEXT("donkey_saddle") : TEXT("mule_saddle"), "EquineSaddleModel", bDonkey ? "donkey#saddle" : "mule#saddle", nullptr, nullptr, Out); // ModelLayers.java:93, :164
	}
	else if (T == TEXT("camel"))
		MCGear_Equip(C, R, 7, TEXT("camel_saddle"), "CamelSaddleModel", "camel#saddle", nullptr, nullptr, Out);          // CamelRenderer.java:25-34 (ModelLayers.java:48)
	else if (T == TEXT("camel_husk"))
		MCGear_Equip(C, R, 7, TEXT("camel_husk_saddle"), "CamelSaddleModel", "camel_husk#saddle", nullptr, nullptr, Out); // CamelHuskRenderer.java:16 (ModelLayers.java:49)
	else if (T == TEXT("pig"))
		MCGear_Equip(C, R, 7, TEXT("pig_saddle"), "PigModel", "pig#saddle", nullptr, nullptr, Out);                      // PigRenderer.java:29-38 (ModelLayers.java:191)
	else if (T == TEXT("strider"))
		MCGear_Equip(C, R, 7, TEXT("strider_saddle"), "AdultStriderModel", "strider#saddle", nullptr, nullptr, Out);     // StriderRenderer.java:23-32 (ModelLayers.java:245)
	else if (T == TEXT("llama") || T == TEXT("trader_llama"))
		MCGear_Llama(C, R, Out);                                                                                        // LlamaRenderer.java:42
	else if (T == TEXT("wolf"))
		MCGear_Wolf(C, R, Out);                                                                                         // WolfRenderer.java:17-18
	else if (T == TEXT("nautilus") || T == TEXT("zombie_nautilus"))
		MCGear_Nautilus(C, R, Out);                                                                                   // NautilusRenderer.java:20-39, ZombieNautilusRenderer.java:28-47
	else if (T == TEXT("happy_ghast"))
	{
		// HappyGhastRenderer.java:22-31 harness (a baby model is present, :29, so babies draw too), :32 ropes.
		MCGear_Equip(C, R, 6, TEXT("happy_ghast_body"), "HappyGhastHarnessModel", "happy_ghast_harness#main", "HappyGhastHarnessModel", "happy_ghast_baby_harness#main", Out); // ModelLayers.java:131-132
		MCGear_Ropes(C, R, Out);
	}
}