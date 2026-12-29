// MCGear_Humanoid: HumanoidArmorLayer, WingsLayer, CustomHeadLayer, ItemInHandLayer, PlayerItemInHandLayer and the
// translateToHand of every model class that overrides it, drawn in each renderer's addLayer order.
#include "Entity/MCHumanoidGear.h"
#include "World/MCPackItems.h"

#include "Entity/MCArmorLooks.h"
#include "Entity/MCSpearAnim.h"
#include "Entity/MCVisualCtx.h"
#include "Render/MCGlint.h" // Q316: MCGlintScale::Armor = ARMOR_ENTITY_GLINT_TEXTURING 0.16 (TextureTransform.java:15)

namespace
{
	// ModelPart.translateAndRotate: translate x/16, y/16, z/16, then Rot(ZP), Rot(YP), Rot(XP), then scale
	// (HumanoidModel.java:465-468; the order mirrors MCModelDraw.cpp:63-65).
	void Gear_Part(FMCPose& P, const mcm::ModelPart& Q)
	{
		P.Translate(Q.x / 16.0, Q.y / 16.0, Q.z / 16.0);
		if (Q.zRot != 0) P.Rot(ZP, Q.zRot);
		if (Q.yRot != 0) P.Rot(YP, Q.yRot);
		if (Q.xRot != 0) P.Rot(XP, Q.xRot);
		if (Q.xScale != 1 || Q.yScale != 1 || Q.zScale != 1) P.Scale(Q.xScale, Q.yScale, Q.zScale);
	}

	// HumanoidArmorLayer.submit only submits CHEST/LEGS/FEET/HEAD (:45-52); Equippable.slot(): helmet->head,
	// chestplate/elytra->chest, leggings->legs, boots->feet; body/saddle items never draw here. "" = not a piece.
	FString Gear_SlotOf(const FString& Name)
	{
		if (Name.EndsWith(TEXT("_helmet"))) return FString(TEXT("head"));
		if (Name.EndsWith(TEXT("_chestplate")) || Name == TEXT("elytra")) return FString(TEXT("chest"));
		if (Name.EndsWith(TEXT("_leggings"))) return FString(TEXT("legs"));
		if (Name.EndsWith(TEXT("_boots"))) return FString(TEXT("feet"));
		return FString();
	}

	// DyedItemColor as ARGB: dyed -> 0xFF000000|rgb, undyed (-1) -> -1 = MCArmor_Layers' "no dye"
	// (EquipmentLayerRenderer.java:73,106-114; same as MCAnimalGear.cpp:23; opaque ARGB is negative, never test >= 0).
	int32 Gear_DyeOf(const FMCEquipItem& Item) { return Item.Dye != -1 ? Item.Dye | (int32)0xFF000000 : -1; }

	// The armor model set + model class of HumanoidArmorLayer per type; false = the type adds no armor layer.
	// Set ids from ModelLayers.registerArmorSet ("<id>#helmet"/"#chestplate"/"#leggings"/"#boots"); classes from
	// each renderer's ArmorModelSet.bake(...) factory.
	bool Gear_ArmorSetOf(const FString& Type, bool bBaby, FString& OutSet, const char*& OutCls)
	{
		if (Type == TEXT("player") || Type == TEXT("mannequin"))
		{ OutSet = TEXT("player"); OutCls = "PlayerModel"; return true; } // AvatarRenderer.java:47-53 single set; project player is wide
		if (Type == TEXT("armor_stand"))
		{ OutSet = bBaby ? TEXT("armor_stand_small") : TEXT("armor_stand"); OutCls = "ArmorStandArmorModel"; return true; } // ArmorStandRenderer.java:30-37; isBaby is always false (LivingEntityRenderer.java:276)
		if (Type == TEXT("giant"))
		{ OutSet = TEXT("giant"); OutCls = "GiantZombieModel"; return true; } // GiantMobRenderer.java:18-20 single set
		if (Type == TEXT("zombie"))
		{ OutSet = bBaby ? TEXT("zombie_baby") : TEXT("zombie"); OutCls = bBaby ? "BabyZombieModel" : "ZombieModel"; return true; } // ZombieRenderer.java:12,30-31
		if (Type == TEXT("husk"))
		{ OutSet = bBaby ? TEXT("husk_baby") : TEXT("husk"); OutCls = bBaby ? "BabyZombieModel" : "ZombieModel"; return true; } // HuskRenderer.java:12 sets; ZombieRenderer.java:30-31 classes
		if (Type == TEXT("drowned"))
		{ OutSet = bBaby ? TEXT("drowned_baby") : TEXT("drowned"); OutCls = bBaby ? "BabyDrownedModel" : "DrownedModel"; return true; } // DrownedRenderer.java:23-28
		if (Type == TEXT("frostbite"))
		{ OutSet = bBaby ? TEXT("frostbite_baby") : TEXT("frostbite"); OutCls = bBaby ? "BabyFrostbiteModel" : "FrostbiteModel"; return true; } // FrostbiteRenderer.java:17-22
		if (Type == TEXT("zombie_villager"))
		{ OutSet = bBaby ? TEXT("zombie_villager_baby") : TEXT("zombie_villager"); OutCls = bBaby ? "BabyZombieVillagerModel" : "ZombieVillagerModel"; return true; } // ZombieVillagerRenderer.java:24-31
		if (Type == TEXT("piglin"))
		{ OutSet = bBaby ? TEXT("piglin_baby") : TEXT("piglin"); OutCls = bBaby ? "BabyPiglinModel" : "AdultPiglinModel"; return true; } // PiglinRenderer.java:29-36
		if (Type == TEXT("piglin_brute"))
		{ OutSet = TEXT("piglin_brute"); OutCls = bBaby ? "BabyPiglinModel" : "AdultPiglinModel"; return true; } // EntityRenderers.java:162-167 same set for both ages
		if (Type == TEXT("zombified_piglin"))
		{ OutSet = bBaby ? TEXT("zombified_piglin_baby") : TEXT("zombified_piglin"); OutCls = bBaby ? "BabyZombifiedPiglinModel" : "AdultZombifiedPiglinModel"; return true; } // ZombifiedPiglinRenderer.java:30-37
		if (Type == TEXT("skeleton") || Type == TEXT("stray") || Type == TEXT("wither_skeleton") || Type == TEXT("parched") || Type == TEXT("bogged"))
		{ OutSet = Type; OutCls = "SkeletonModel"; return true; } // AbstractSkeletonRenderer.java:13-22; the armor class is always SkeletonModel (:21)
		return false;
	}

	// HumanoidArmorLayer.renderArmorPiece (:54-81) for one piece: the model is posed with the state at submit time
	// (ModelFeatureRenderer.java:35), layer textures/dyes from MCArmor_Layers (EquipmentLayerRenderer.java:80-89).
	void Gear_ArmorPiece(const FMCGearCtx& C, const TCHAR* Slot, const TCHAR* Piece, int32 EquipIdx, FMCItemMeshes& Out)
	{
		const FMCEquipItem& Item = C.Equip[EquipIdx];
		if (Item.IsEmpty()) return; // :62 equippable == null / empty stack
		const FString Name = MCItemModels::NameOf(Item.ItemId);
		if (MCPackItem_EquipSlot(Item, Gear_SlotOf(Name)) != Slot) return; // state equipment is slot-filtered (HumanoidMobRenderer.java:84-87,90-93)
		const FString Asset = MCPackItem_EquipAsset(Item);
		if (Asset.IsEmpty()) return; // :63 assetId().isPresent()
		FString Set;
		const char* Cls = nullptr;
		if (!Gear_ArmorSetOf(C.Type, C.S.isBaby, Set, Cls)) return; // the type adds no HumanoidArmorLayer
		mcm::Model* M = C.Model(Cls, TCHAR_TO_UTF8(*(Set + TEXT("#") + Piece))); // exported layer "<set>#<piece>" (ModelLayers.registerArmorSet)
		if (!M) return;
		M->setupAnim(C.S); // ModelFeatureRenderer.java:35 prepareModel poses every submitted model
		// layerType (:65-67): baby unless the armor stand; leggings use the inner model (:87-89 usesInnerModel = slot == LEGS).
		const TCHAR* LayerType = (C.S.isBaby && C.Type != TEXT("armor_stand")) ? TEXT("humanoid_baby")
			: (MCArmor_UsesInnerModel(Slot) ? TEXT("humanoid_leggings") : TEXT("humanoid"));
		TArray<FMCArmorLayer> Layers;
		MCArmor_Layers(Asset, LayerType, Gear_DyeOf(Item), Layers);
		// EquipmentLayerRenderer.java:69-71 no layers -> nothing.
		// Q316 glint: :74 hasFoil = itemStack.hasFoil(), :76 hasTrim = trim != null && layerType != HUMANOID_BABY,
		// :77 renderShaderGlint = hasFoil && !hasTrim; :80-88 the FIRST drawn layer submits with the armor glint render type
		// (:86 armorCutoutNoCullGlint, RenderTypes.java:87-103: enchanted_glint_armor, scale 0.16 TextureTransform.java:15)
		// and then renderShaderGlint = false (:88).
		const bool bHasTrim = !Item.TrimMaterial.IsEmpty() && !Item.TrimPattern.IsEmpty() && FString(LayerType) != TEXT("humanoid_baby"); // :75-76 the TRIM component, never on the baby layer type
		bool bGlint = Item.bFoil && !bHasTrim; // :77
		double Lift = 0; // the layers share their faces: at equal depth one hides the other
		for (const FMCArmorLayer& L : Layers)
		{
			if (L.Tint.A == 0) continue; // :82 color == 0 -> skip the layer
			MCVis_Part(*M->root, C.Pose, TEXT("mob/") + L.Texture, L.bTranslucent, C.Light, Out, L.Tint, C.Overlay, Lift);
			if (bGlint) { bGlint = false; MCItemModels::GlintModel(*M->root, C.Pose, TEXT("mob/") + L.Texture, C.Overlay, Lift, Out, MCGlintScale::Armor, true); } // :86, :88
			Lift += 0.0015;
		}
		if (bHasTrim)
		{
			// :92-96 the trim layer after the normal ones: the paletted <pattern>_<palette> texture with colour -1 (opaque white).
			const FString TrimTex = MCArmor_TrimTexture(Asset, LayerType, Item.TrimMaterial, Item.TrimPattern, Layers);
			MCVis_Part(*M->root, C.Pose, TEXT("mob/") + TrimTex, false, C.Light, Out, FColor::White, C.Overlay, Lift);
			Lift += 0.0015;
			// :97-100 with a trim the glint is drawn after the trim (trimmedArmorGlint), not on the layers.
			if (Item.bFoil) MCItemModels::GlintModel(*M->root, C.Pose, TEXT("mob/") + TrimTex, C.Overlay, Lift, Out, MCGlintScale::Armor, true);
		}
	}

	// HumanoidArmorLayer.submit (:45-52): chest, legs, feet, head in that order.
	void Gear_Armor(const FMCGearCtx& C, FMCItemMeshes& Out)
	{
		Gear_ArmorPiece(C, TEXT("chest"), TEXT("chestplate"), 4, Out);
		Gear_ArmorPiece(C, TEXT("legs"), TEXT("leggings"), 3, Out);
		Gear_ArmorPiece(C, TEXT("feet"), TEXT("boots"), 2, Out);
		Gear_ArmorPiece(C, TEXT("head"), TEXT("helmet"), 5, Out);
	}

	// WingsLayer.java:34-60: chest-slot elytra; state.chestEquipment is already slot-filtered (:37,
	// HumanoidMobRenderer.java:84-87); playerElytraTexture is null (no skin data in the project, :62-75).
	void Gear_Wings(const FMCGearCtx& C, FMCItemMeshes& Out)
	{
		const FMCEquipItem& Item = C.Equip[4]; // :37 chestEquipment
		if (Item.IsEmpty()) return;
		const FString Name = MCItemModels::NameOf(Item.ItemId);
		const FString Asset = MCPackItem_EquipAsset(Item);
		if (Asset.IsEmpty()) return; // :38-39 assetId().isEmpty()
		if (MCPackItem_EquipSlot(Item, Gear_SlotOf(Name)) != TEXT("chest")) return; // the pre-filtered chest equipment (:37)
		FMCPose P = C.Pose;
		P.Translate(0, 0, 0.125); // :43
		mcm::Model* M = C.Model("ElytraModel", C.S.isBaby ? "elytra_baby#main" : "elytra#main"); // :29-30,41
		if (!M) return;
		M->setupAnim(C.S); // ModelFeatureRenderer.java:35
		const FString Own = !C.Skin || (C.Type != TEXT("player") && C.Type != TEXT("mannequin")) ? FString() : !C.Skin->Elytra.IsEmpty() ? C.Skin->Elytra : C.S.showCape ? C.Skin->Cape : FString(); // getPlayerElytraTexture (:62-75)
		TArray<FMCArmorLayer> Layers;
		// elytra is not dyeable -> color -1 (EquipmentLayerRenderer.java:112); the trailing 0 in WingsLayer.java:44-57 is order, not dye.
		MCArmor_Layers(Asset, TEXT("wings"), -1, Layers);
		bool bGlint = Item.bFoil; // Q316: WingsLayer.java:44-57 goes through EquipmentLayerRenderer.renderLayers, same first-layer glint (:77,86,88)
		for (const FMCArmorLayer& L : Layers)
		{
			if (L.Tint.A == 0) continue; // :82
			const FString Tex = !Own.IsEmpty() && L.bPlayerTexture ? Own : TEXT("mob/") + L.Texture; // use_player_texture (EquipmentLayerRenderer.java)
			MCVis_Part(*M->root, P, Tex, L.bTranslucent, C.Light, Out, L.Tint, C.Overlay, 0.0);
			if (bGlint) { bGlint = false; MCItemModels::GlintModel(*M->root, P, Tex, C.Overlay, 0.0, Out, MCGlintScale::Armor, true); }
		}
		// popPose :58 — P is a local copy.
	}

	// getCustomHeadLayerScale overrides (HeadedModel.java:9-11 default 1.0): babies shrink the head draw.
	float Gear_HeadScale(const FString& Type, bool bBaby)
	{
		if (!bBaby) return 1.0F;
		if (Type == TEXT("zombie") || Type == TEXT("husk") || Type == TEXT("drowned") || Type == TEXT("frostbite")) return 0.75F; // BabyZombieModel.java:49-51, BabyDrownedModel.java:19-21; BabyFrostbiteModel extends BabyZombieModel
		if (Type == TEXT("zombie_villager") || Type == TEXT("villager")) return 0.85F; // BabyZombieVillagerModel.java:64-66, BabyVillagerModel.java:63-65
		if (Type == TEXT("piglin") || Type == TEXT("piglin_brute") || Type == TEXT("zombified_piglin")) return 0.9F; // BabyPiglinModel.java:56-58, BabyZombifiedPiglinModel.java:23-25
		return 1.0F;
	}

	// CustomHeadLayer.translateToHead static (:83-87): translate(0, -0.25 + yOffset, 0), rotate YP 180, scale(0.625, -0.625, -0.625).
	void Gear_StaticTranslateToHead(FMCPose& P, double YOffset)
	{
		P.Translate(0, -0.25 + YOffset, 0); // :84
		P.Deg(YP, 180); // :85
		P.Scale(0.625, -0.625, -0.625); // :86 ITEM_SCALE (:23)
	}

	// Worn skull items: SkullBlockRenderer.createModel (:57-71) + SKIN_BY_TYPE (:46-54); textures under
	// Content/MCUnreal/Textures/mob (same table as MCSpecialBlocks.cpp:118-127). Null = not a skull (wornHeadType stays null).
	struct FGearSkull { const TCHAR* Item; const char* Cls; const char* Layer; const TCHAR* Tex; };
	const FGearSkull* Gear_SkullOf(const FString& Name)
	{
		static const FGearSkull Ks[] = {
			{ TEXT("skeleton_skull"), "SkullModel", "skeleton_skull#main", TEXT("skeleton/skeleton") },
			{ TEXT("wither_skeleton_skull"), "SkullModel", "wither_skeleton_skull#main", TEXT("skeleton/wither_skeleton") },
			{ TEXT("zombie_head"), "SkullModel", "zombie_head#main", TEXT("zombie/zombie") },
			{ TEXT("creeper_head"), "SkullModel", "creeper_head#main", TEXT("creeper/creeper") },
			{ TEXT("dragon_head"), "DragonHeadModel", "dragon_skull#main", TEXT("enderdragon/dragon") },
			{ TEXT("piglin_head"), "PiglinHeadModel", "piglin_head#main", TEXT("piglin/piglin") },
			{ TEXT("player_head"), "SkullModel", "player_head#main", TEXT("player/wide/steve") }, // project player is wide (AvatarRenderer slim=false)
		};
		for (const FGearSkull& K : Ks)
			if (Name == K.Item) return &K;
		return nullptr;
	}

	// CustomHeadLayer.java:45-70 with the head-slot extraction of LivingEntityRenderer.java:281-294: a skull draws
	// as wornHeadType (:283-285); a helmet-armor item clears headItem (:289-292, it draws via the armor layer);
	// any other head item draws through the item branch (:63-65).
	void Gear_CustomHead(const FMCGearCtx& C, FMCItemMeshes& Out)
	{
		const FMCEquipItem& HeadSlot = C.Equip[C.Type == TEXT("sulfur_cube") && MCGear_IsSkull(C.Equip[6]) ? 6 : 5]; // getItemBySlot(HEAD), LivingEntityRenderer.java:281; SulfurCubeRenderer.java:80-83 wears the skull it holds
		const FString Name = HeadSlot.IsEmpty() ? FString() : MCItemModels::NameOf(HeadSlot.ItemId);
		const FGearSkull* Worn = HeadSlot.IsEmpty() ? nullptr : Gear_SkullOf(Name); // :283-285 wornHeadType
		// :287-292: HumanoidArmorLayer.shouldRender(headItem, HEAD) (:36-43) -> helmet armor clears headItem.
		const bool bHelmetArmor = !HeadSlot.IsEmpty() && MCPackItem_EquipSlot(HeadSlot, Gear_SlotOf(Name)) == TEXT("head") && !MCPackItem_EquipAsset(HeadSlot).IsEmpty();
		const bool bHeadItem = !HeadSlot.IsEmpty() && Worn == nullptr && !bHelmetArmor;
		if (Worn == nullptr && !bHeadItem) return; // :48 gate (!headItem.isEmpty() || wornHeadType != null)
		// Transforms per renderer: piglin family (PiglinRenderer.java:19 Transforms(0, 0, 1.0019531), 3-arg ctor
		// -> verticalScale 1.0, CustomHeadLayer.java:106-108), villager family (VillagerRenderer.java:17,
		// ZombieVillagerRenderer.java:22), everyone else DEFAULT (0, 0, 1, 1) (CustomHeadLayer.java:100).
		double YOffset = 0, SkullYOffset = 0, HScale = 1, VScale = 1;
		if (C.Type == TEXT("piglin") || C.Type == TEXT("piglin_brute") || C.Type == TEXT("zombified_piglin"))
			HScale = 1.0019531;
		else if (C.Type == TEXT("villager") || C.Type == TEXT("zombie_villager"))
		{
			YOffset = -0.1171875;
			SkullYOffset = -0.07421875;
		}
		else if (C.Type == TEXT("sulfur_cube")) { SkullYOffset = 0.625; HScale = VScale = 0.84210527; } // SulfurCubeRenderer.java:29-32
		FMCPose P = C.Pose;
		P.Scale(HScale, VScale, HScale); // :50 scale(horizontalScale, verticalScale, horizontalScale)
		Gear_Part(P, *C.Body->root); // :52 parentModel.root().translateAndRotate
		if (C.Type == TEXT("copper_golem"))
		{
			// CopperGolemModel.translateToHead (:288-294): body, head, translate(0, 0.125, 0), scale(1.0625^3).
			const mcm::ModelPart* GolemBody = C.Body->root->getChild("body"); // CopperGolemModel.java:42-45
			Gear_Part(P, *GolemBody); // :290
			Gear_Part(P, *GolemBody->getChild("head")); // :291
			P.Translate(0, 0.125, 0); // :292
			P.Scale(1.0625, 1.0625, 1.0625); // :293
		}
		else Gear_Part(P, *C.Body->root->getChild(C.Type == TEXT("sulfur_cube") ? "cube" : "head")); // :53 translateToHead -> HeadedModel.java:13-15 getHead().translateAndRotate; SulfurCubeModel.java:34-36
		const float HeadScale = Gear_HeadScale(C.Type, C.S.isBaby); // :54 getCustomHeadLayerScale
		P.Scale(HeadScale, HeadScale, HeadScale); // :55
		if (Worn != nullptr)
		{
			// :56-62 worn skull: translate(0, skullYOffset, 0), scale SKULL_SCALE 1.1875 (:24), SkullBlockRenderer.submitSkull.
			P.Translate(0, SkullYOffset, 0); // :57
			P.Scale(1.1875, 1.1875, 1.1875); // :58
			mcm::Model* SkullModel = C.Model(Worn->Cls, Worn->Layer); // SkullBlockRenderer.createModel :57-71
			if (!SkullModel) return;
			mcm::RenderState SkullState;
			SkullState.animationPos = C.S.wornHeadAnimationPos; // SkullBlockRenderer.java:123-125; LivingEntityRenderer.java:261-265
			SkullModel->setupAnim(SkullState);
			// resolveSkullRenderType (:72-81) -> SKIN_BY_TYPE texture (SkullBlockRenderer.java:46-54,142-144); no profile data in the project.
			MCVis_Part(*SkullModel->root, P, FString(TEXT("mob/")) + Worn->Tex, false, C.Light, Out, FColor::White, C.Overlay, 0.0);
		}
		else
		{
			// :63-65 head item: static translateToHead with the layer's transforms, then the item in the Head context
			// (LivingEntityRenderer.java:290 updateForLiving(..., ItemDisplayContext.HEAD, ...)).
			Gear_StaticTranslateToHead(P, YOffset); // :64
			const FMCItemTints HT = MCPackItem_With(MCItemModels::TintsOf(HeadSlot.Dye, HeadSlot.bHasPotion, HeadSlot.PotionColor, HeadSlot.FireworkExplosion, HeadSlot.bFoil, HeadSlot.BannerPatterns, HeadSlot.BaseColor), HeadSlot); // stack-component tints (Dye.java:19, Potion.java:25-26, Firework.java:26-48); bFoil the enchantment glint (FMCEquipItem, MCEntityStore.h:73); Q337 banner layers + base colour from the worn stack
			MCItemModels::Emit(HeadSlot.ItemId, EMCItemContext::Head, P, C.Light, Out, FVector::ZeroVector, C.Overlay, &HT); // :65
		}
		// popPose :68 — P is a local copy.
	}

	// translateToHand per model class (Arm 0 = left, 1 = right; HumanoidArm). Every class that overrides it.
	void Gear_TranslateToHand(const FMCGearCtx& C, FMCPose& P, int32 Arm)
	{
		const mcm::ModelPart* Root = C.Body->root;
		mcm::ModelPart* ArmPart = Root->getChild(Arm == 1 ? "right_arm" : "left_arm"); // HumanoidModel.java:470-472 getArm; Java mutates part.x/visible the same way
		const FString& T = C.Type;
		if (T == TEXT("skeleton") || T == TEXT("stray") || T == TEXT("wither_skeleton") || T == TEXT("parched") || T == TEXT("bogged"))
		{
			// SkeletonModel.java:109-116: root, then the arm with a temporary x offset (+1 right, -1 left).
			Gear_Part(P, *Root); // :110
			const float Offset = Arm == 1 ? 1.0F : -1.0F; // :111
			ArmPart->x += Offset; // :113
			Gear_Part(P, *ArmPart); // :114
			ArmPart->x -= Offset; // :115
		}
		else if (T == TEXT("copper_golem"))
		{
			// CopperGolemModel.java:269-281: root, body, active arm; IDLE rotates the arm outward, else shrinks it.
			const mcm::ModelPart* GolemBody = Root->getChild("body"); // CopperGolemModel.java:42-45
			Gear_Part(P, *Root); // :270
			Gear_Part(P, *GolemBody); // :271
			const mcm::ModelPart* GolemArm = GolemBody->getChild(Arm == 1 ? "right_arm" : "left_arm"); // :272 activeArm
			Gear_Part(P, *GolemArm); // :273
			if (C.S.copperGolemState == 0) // IDLE (CopperGolemState, MCEntityPoses.generated.cpp:14)
			{
				P.Deg(YP, Arm == 1 ? -90 : 90); // :275
				P.Translate(0, 0, 0.125); // :276
			}
			else
			{
				P.Scale(0.55, 0.55, 0.55); // :278
				P.Translate(-0.125, 0.3125, -0.1875); // :279
			}
		}
		else if (T == TEXT("vex"))
		{
			// VexModel.java:114-130: root, body, active arm, scale 0.55, hand offset.
			const mcm::ModelPart* VexBody = Root->getChild("body"); // VexModel.java:19-24
			const mcm::ModelPart* VexArm = VexBody->getChild(Arm == 1 ? "right_arm" : "left_arm"); // :116 activeArm
			Gear_Part(P, *Root); // :117
			Gear_Part(P, *VexBody); // :118
			Gear_Part(P, *VexArm); // :119
			P.Scale(0.55, 0.55, 0.55); // :120
			P.Translate(Arm == 1 ? 0.046875 : -0.046875, -0.15625, 0.078125); // :121, :124-130 offsetStackPosition
		}
		else if (T == TEXT("allay"))
		{
			// AllayModel.java:115-124: root, body, translate, rotate by the right arm's xRot, scale 0.7, translate.
			// (The dead locals yOffset/zOffset at :116-117 are unused in Java and omitted.)
			const mcm::ModelPart* AllayBody = Root->getChild("body"); // AllayModel.java:20-23
			Gear_Part(P, *Root); // :118
			Gear_Part(P, *AllayBody); // :119
			P.Translate(0, 0.0625, 0.1875); // :120
			P.Rot(XP, AllayBody->getChild("right_arm")->xRot); // :121 rotate(Axis.XP, right_arm.xRot)
			P.Scale(0.7, 0.7, 0.7); // :122
			P.Translate(0.0625, 0, 0); // :123
		}
		else if (T == TEXT("player") || T == TEXT("mannequin"))
		{
			// PlayerModel.java:121-132: root, then the arm; the slim x-offset branch (:125-128) is dead —
			// the project player is built wide (explicit 1-arg ctor, MCEntityPoses.generated.cpp:4449).
			Gear_Part(P, *Root); // :122
			Gear_Part(P, *ArmPart); // :130
		}
		else if (T == TEXT("armor_stand"))
		{
			// ArmorStandModel.java:76-82: force the arm visible around the parent (HumanoidModel) translateToHand.
			const bool bWasVisible = ArmPart->visible; // :78
			ArmPart->visible = true; // :79
			Gear_Part(P, *Root); // :80 super.translateToHand -> HumanoidModel.java:465-468
			Gear_Part(P, *ArmPart);
			ArmPart->visible = bWasVisible; // :81
		}
		else if (T == TEXT("pillager") || T == TEXT("vindicator") || T == TEXT("evoker") || T == TEXT("illusioner"))
		{
			// IllagerModel.java:176-179: root, then the arm (same shape as HumanoidModel).
			Gear_Part(P, *Root); // :177
			Gear_Part(P, *ArmPart); // :178
		}
		else
		{
			// HumanoidModel.java:465-468 (giant, zombie, husk, drowned, frostbite, zombie_villager, piglin,
			// piglin_brute, zombified_piglin): root.translateAndRotate, then the arm.
			Gear_Part(P, *Root); // :466
			Gear_Part(P, *ArmPart); // :467 getArm(arm).translateAndRotate (:470-472)
		}
	}

	// ItemInHandLayer.java:23-61 with the PlayerItemInHandLayer.java:24-56 override for player/mannequin.
	// Arm 0 = left, 1 = right.
	void Gear_ItemInHand(const FMCGearCtx& C, int32 Arm, FMCItemMeshes& Out)
	{
		// getItemHeldByArm: the main-hand slot follows the entity's main arm (ArmedEntityRenderState).
		const FMCEquipItem& Item = C.Equip[Arm == C.S.mainArm ? 0 : 1]; // 0 main hand, 1 off hand (MCEntityStore.h:85)
		if (Item.IsEmpty()) return; // :39 !item.isEmpty()
		FMCPose P = C.Pose; // :40 pushPose
		if (C.Type == TEXT("player") || C.Type == TEXT("mannequin"))
		{
			// PlayerItemInHandLayer.java:33-37: a spyglass raised to the eye draws at the head instead of the hand.
			// heldOnHead is the using-hand item when it is a spyglass (AvatarRenderer.java:177-183).
			const FMCEquipItem& Using = C.Equip[C.S.useItemHand == 0 ? 0 : 1]; // getItemInHand(state.useItemHand), AvatarRenderer.java:179
			const bool bHeldOnHead = !Using.IsEmpty() && MCItemModels::NameOf(Using.ItemId) == TEXT("spyglass"); // :180-181
			const bool bEye = C.S.isUsingItem && mcm::asArm(C.S.useItemHand, C.S.mainArm) == Arm
				&& C.S.swingAnimation < 1.0E-5f && bHeldOnHead; // :34
			if (bEye)
			{
				// renderItemHeldToEye (:42-56).
				Gear_Part(P, *C.Body->root); // :46 root().translateAndRotate
				mcm::ModelPart* Head = C.Body->root->getChild("head"); // :47 getParentModel().getHead()
				const float PrevXRot = Head->xRot; // :48
				// :49 clamp(head.xRot, X_ROT_MIN, X_ROT_MAX) with X_ROT_MIN/MAX = -pi/6, pi/2 (:17-18); Java clamps floats.
				const float XRotMin = (float)(-UE_DOUBLE_PI / 6.0);
				const float XRotMax = (float)(UE_DOUBLE_PI / 2.0);
				Head->xRot = FMath::Clamp(Head->xRot, XRotMin, XRotMax);
				Gear_Part(P, *Head); // :50 head.translateAndRotate
				Head->xRot = PrevXRot; // :51
				Gear_StaticTranslateToHead(P, 0.0); // :52 CustomHeadLayer.translateToHead(poseStack, Transforms.DEFAULT)
				P.Translate(Arm == 0 ? -2.5 / 16.0 : 2.5 / 16.0, -0.0625, 0); // :53-54 (isLeftHand ? -2.5 : 2.5) / 16
				const FMCItemTints ET = MCPackItem_With(MCItemModels::TintsOf(Item.Dye, Item.bHasPotion, Item.PotionColor, Item.FireworkExplosion, Item.bFoil, Item.BannerPatterns, Item.BaseColor), Item); // stack-component tints (Dye.java:19, Potion.java:25-26, Firework.java:26-48); bFoil the enchantment glint (FMCEquipItem, MCEntityStore.h:73); Q337 banner layers + base colour from the held-on-head stack
				MCItemModels::Emit(Item.ItemId, EMCItemContext::Head, P, C.Light, Out, FVector::ZeroVector, C.Overlay, &ET); // :55 heldOnHead.submit
				return; // :56 popPose
			}
		}
		// super.submitArmWithItem (:39-59).
		Gear_TranslateToHand(C, P, Arm); // :41
		P.Deg(XP, -90); // :42
		P.Deg(YP, 180); // :43
		const bool bBabyOffset = C.S.isBaby && C.Type != TEXT("armor_stand"); // :63-65 useBabyOffset
		const double OX = bBabyOffset ? 0.0 : 1.0; // :45
		const double OY = bBabyOffset ? 1.0 : 2.0; // :46
		const double OZ = bBabyOffset ? -4.5 : -10.0; // :47
		P.Translate((Arm == 0 ? -1 : 1) * OX / 16.0, OY / 16.0, OZ / 16.0); // :48
		// :49-50 STAB swing: SpearAnimations.thirdPersonAttackItem with the main-hand item (SpearAnimations.java:84-95).
		if (C.S.swingHand != -1 && mcm::asArm(C.S.swingHand, C.S.mainArm) == Arm && C.S.swingType == mcm::SwingAnimationType::STAB)
			MCSpearAnim::ThirdPersonAttackItem(C.S, P, MCSpear_Of(MCItemModels::NameOf(C.Equip[0].ItemId)));
		// :53-55 ticksUsingItem(arm) = isUsingItem && useItemHand maps to this arm ? ticksUsingItem : 0
		// (HumanoidRenderState override); only ArmPose.SPEAR overrides animateUseItem (HumanoidModel.java:479-519).
		const float Ticks = (C.S.isUsingItem && mcm::asArm(C.S.useItemHand, C.S.mainArm) == Arm) ? C.S.ticksUsingItem : 0.0f;
		if (Ticks != 0.0f && C.S.getArmPose(Arm) == 10) // 10 = HumanoidModel.ArmPose.SPEAR ordinal (HumanoidModel.java:479-519)
			MCSpearAnim::ThirdPersonUseItem(C.S, P, Ticks, Arm, MCSpear_Of(MCItemModels::NameOf(Item.ItemId)));
		const FMCItemTints IT = MCPackItem_With(MCItemModels::TintsOf(Item.Dye, Item.bHasPotion, Item.PotionColor, Item.FireworkExplosion, Item.bFoil, Item.BannerPatterns, Item.BaseColor), Item, C.S.isUsingItem && mcm::asArm(C.S.useItemHand, C.S.mainArm) == Arm ? (int32)C.S.ticksUsingItem : -1); // stack-component tints (Dye.java:19, Potion.java:25-26, Firework.java:26-48); bFoil the enchantment glint (FMCEquipItem, MCEntityStore.h:73); Q337 banner layers + base colour from the hand stack
		MCItemModels::Emit(Item.ItemId, Arm == 1 ? EMCItemContext::ThirdPersonRight : EMCItemContext::ThirdPersonLeft, P, C.Light, Out, FVector::ZeroVector, C.Overlay, &IT); // :58
		// :59 popPose — P is a local copy.
	}
}

bool MCGear_IsSkull(const FMCEquipItem& Item) { return !Item.IsEmpty() && Gear_SkullOf(MCItemModels::NameOf(Item.ItemId)) != nullptr; }
void MCGear_CustomHead(const FMCGearCtx& C, FMCItemMeshes& Out) { Gear_CustomHead(C, Out); }

void MCGear_Humanoid(const FMCGearCtx& C, FMCItemMeshes& Out)
{
	const FString& T = C.Type;
	// ItemInHandLayer.submit always does the right arm first, then the left (ItemInHandLayer.java:26-27).
	auto DrawHands = [&C, &Out]()
	{
		Gear_ItemInHand(C, 1, Out);
		Gear_ItemInHand(C, 0, Out);
	};
	if (T == TEXT("player") || T == TEXT("mannequin"))
	{
		// AvatarRenderer.java:47-59: armor, player item in hand, custom head (DEFAULT), wings.
		Gear_Armor(C, Out);
		DrawHands();
		Gear_CustomHead(C, Out);
		Gear_Wings(C, Out);
	}
	else if (T == TEXT("armor_stand"))
	{
		// ArmorStandRenderer.java:30-40: armor, item in hand, wings, custom head (DEFAULT).
		Gear_Armor(C, Out);
		DrawHands();
		Gear_Wings(C, Out);
		Gear_CustomHead(C, Out);
	}
	else if (T == TEXT("giant"))
	{
		// GiantMobRenderer.java:17-20: item in hand, armor ("giant" set, GiantZombieModel).
		DrawHands();
		Gear_Armor(C, Out);
	}
	else if (T == TEXT("zombie") || T == TEXT("husk") || T == TEXT("drowned") || T == TEXT("frostbite"))
	{
		// HumanoidMobRenderer.java:34-36 custom head, wings, item in hand; AbstractZombieRenderer.java:17 adds the
		// armor layer last.
		Gear_CustomHead(C, Out);
		Gear_Wings(C, Out);
		DrawHands();
		Gear_Armor(C, Out);
	}
	else if (T == TEXT("zombie_villager"))
	{
		// ZombieVillagerRenderer.java:16-41: custom head (villager transforms :22), wings, item in hand, armor :24-31.
		Gear_CustomHead(C, Out);
		Gear_Wings(C, Out);
		DrawHands();
		Gear_Armor(C, Out);
	}
	else if (T == TEXT("piglin") || T == TEXT("piglin_brute") || T == TEXT("zombified_piglin"))
	{
		// PiglinRenderer.java:28-36 / EntityRenderers.java:162-167 / ZombifiedPiglinRenderer.java:23-37: custom head
		// (piglin transforms), wings, item in hand (HumanoidMobRenderer.java:34-36), armor.
		Gear_CustomHead(C, Out);
		Gear_Wings(C, Out);
		DrawHands();
		Gear_Armor(C, Out);
	}
	else if (T == TEXT("skeleton") || T == TEXT("stray") || T == TEXT("wither_skeleton") || T == TEXT("parched") || T == TEXT("bogged"))
	{
		// AbstractSkeletonRenderer.java:13-22: custom head (DEFAULT), wings, item in hand, armor (:21, SkeletonModel).
		Gear_CustomHead(C, Out);
		Gear_Wings(C, Out);
		DrawHands();
		Gear_Armor(C, Out);
	}
	else if (T == TEXT("copper_golem"))
	{
		// CopperGolemRenderer.java:41-43: item in hand, custom head (DEFAULT).
		DrawHands();
		Gear_CustomHead(C, Out);
	}
	else if (T == TEXT("villager") || T == TEXT("wandering_trader"))
	{
		// VillagerRenderer.java:21 / WanderingTraderRenderer.java:17: custom head only.
		Gear_CustomHead(C, Out);
	}
	else if (T == TEXT("pillager"))
	{
		// IllagerRenderer.java:14 custom head (DEFAULT), PillagerRenderer.java:15 item in hand.
		Gear_CustomHead(C, Out);
		DrawHands();
	}
	else if (T == TEXT("vindicator"))
	{
		// VindicatorRenderer.java:17-32: custom head; the item-in-hand layer submits only when aggressive (:27).
		Gear_CustomHead(C, Out);
		if (C.S.isAggressive) DrawHands();
	}
	else if (T == TEXT("evoker"))
	{
		// EvokerRenderer.java:15-33: custom head; the item-in-hand layer submits only while casting (:27).
		Gear_CustomHead(C, Out);
		if (C.S.isCastingSpell) DrawHands();
	}
	else if (T == TEXT("illusioner"))
	{
		// IllusionerRenderer.java:22-37: custom head; the item-in-hand layer submits when casting or aggressive (:32).
		Gear_CustomHead(C, Out);
		if (C.S.isCastingSpell || C.S.isAggressive) DrawHands();
	}
	else if (T == TEXT("vex") || T == TEXT("allay"))
	{
		// VexRenderer.java:18 / AllayRenderer.java:17: item in hand only.
		DrawHands();
	}
	// every other type adds none of these layers.
}