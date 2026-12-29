#include "Entity/MCHumanoidGear.h"
#include "Entity/MCArmorLooks.h"
#include "Entity/MCSpearAnim.h"
#include "Entity/MCVisualCtx.h"
#include "Render/MCGlint.h"
#include "World/MCPackItems.h"

namespace
{
enum EWears : uint32 { Armour = 1, Hands = 2, Head = 4, Wings = 8, ThinArms = 16, OnlyAngry = 32, OnlyCasting = 64 }; // the last two: shows what it holds only then
struct FKind { uint32 Wears = 0; const char *Kind = nullptr, *BabyKind = nullptr, *Set = nullptr, *BabySet = nullptr; double Low = 0, SkullLow = 0, Wide = 1, BabyHead = 1; }; // the armour's models; how a thing sits on the head
const FKind& KindOf(const FString& Type)
{
	constexpr uint32 Full = Armour | Hands | Head | Wings; static const TMap<FString, FKind> All = []
	{
		TMap<FString, FKind> M; const FKind Player{ Full, "PlayerModel", "PlayerModel", "player", "player" }; M.Add(TEXT("player"), Player); M.Add(TEXT("mannequin"), Player); M.Add(TEXT("armor_stand"), { Full, "ArmorStandArmorModel", "ArmorStandArmorModel", "armor_stand", "armor_stand_small" }); M.Add(TEXT("giant"), { Armour | Hands, "GiantZombieModel", "GiantZombieModel", "giant", "giant" });
		M.Add(TEXT("zombie"), { Full, "ZombieModel", "BabyZombieModel", "zombie", "zombie_baby", 0, 0, 1, 0.75 }); M.Add(TEXT("husk"), { Full, "ZombieModel", "BabyZombieModel", "husk", "husk_baby", 0, 0, 1, 0.75 }); M.Add(TEXT("drowned"), { Full, "DrownedModel", "BabyDrownedModel", "drowned", "drowned_baby", 0, 0, 1, 0.75 }); M.Add(TEXT("frostbite"), { Full, "FrostbiteModel", "BabyFrostbiteModel", "frostbite", "frostbite_baby", 0, 0, 1, 0.75 });
		constexpr double Nose = -0.1171875, NoseSkull = -0.07421875, Ears = 1.0019531; M.Add(TEXT("zombie_villager"), { Full, "ZombieVillagerModel", "BabyZombieVillagerModel", "zombie_villager", "zombie_villager_baby", Nose, NoseSkull, 1, 0.85 }); M.Add(TEXT("villager"), { Head, nullptr, nullptr, nullptr, nullptr, Nose, NoseSkull, 1, 0.85 }); M.Add(TEXT("wandering_trader"), { Head });
		M.Add(TEXT("piglin"), { Full, "AdultPiglinModel", "BabyPiglinModel", "piglin", "piglin_baby", 0, 0, Ears, 0.9 }); M.Add(TEXT("piglin_brute"), { Full, "AdultPiglinModel", "BabyPiglinModel", "piglin_brute", "piglin_brute", 0, 0, Ears, 0.9 }); M.Add(TEXT("zombified_piglin"), { Full, "AdultZombifiedPiglinModel", "BabyZombifiedPiglinModel", "zombified_piglin", "zombified_piglin_baby", 0, 0, Ears, 0.9 });
		for (const char* S : { "skeleton", "stray", "wither_skeleton", "parched", "bogged" }) M.Add(ANSI_TO_TCHAR(S), { Full | ThinArms, "SkeletonModel", "SkeletonModel", S, S }); M.Add(TEXT("copper_golem"), { Hands | Head }); M.Add(TEXT("pillager"), { Hands | Head }); M.Add(TEXT("vindicator"), { Hands | Head | OnlyAngry }); M.Add(TEXT("evoker"), { Hands | Head | OnlyCasting }); M.Add(TEXT("illusioner"), { Hands | Head | OnlyAngry | OnlyCasting }); M.Add(TEXT("vex"), { Hands }); M.Add(TEXT("allay"), { Hands }); return M;
	}();
	static const FKind None; const FKind* K = All.Find(Type); return K ? *K : None;
}
FString SlotOf(const FMCEquipItem& I) // where it is worn: "head", "chest", "legs", "feet"
{
	const FString N = MCItemModels::NameOf(I.ItemId); return MCPackItem_EquipSlot(I, N.EndsWith(TEXT("_helmet")) ? TEXT("head") : N.EndsWith(TEXT("_chestplate")) || N == TEXT("elytra") ? TEXT("chest") : N.EndsWith(TEXT("_leggings")) ? TEXT("legs") : N.EndsWith(TEXT("_boots")) ? TEXT("feet") : TEXT(""));
}

void WearArmour(const FMCGearCtx& C, const FKind& K, const TCHAR* Slot, const char* Piece, const FMCEquipItem& Item, FMCItemMeshes& Out)
{
	if (Item.IsEmpty() || !K.Kind || SlotOf(Item) != Slot) return; const FString Asset = MCPackItem_EquipAsset(Item); mcm::Model* M = Asset.IsEmpty() ? nullptr : C.Model(C.S.isBaby ? K.BabyKind : K.Kind, (std::string(C.S.isBaby ? K.BabySet : K.Set) + "#" + Piece).c_str()); if (!M) return; M->Animate(C.S);
	const bool bSmall = C.S.isBaby && C.Type != TEXT("armor_stand"); const TCHAR* Sort = bSmall ? TEXT("humanoid_baby") : MCArmor_UsesInnerModel(Slot) ? TEXT("humanoid_leggings") : TEXT("humanoid"); TArray<FMCArmorLayer> Layers; MCArmor_Layers(Asset, Sort, Item.Dye == -1 ? -1 : (int32)(Item.Dye | 0xFF000000), Layers);
	double Lift = 0; bool bShines = Item.bFoil; const bool bTrim = !bSmall && !Item.TrimMaterial.IsEmpty() && !Item.TrimPattern.IsEmpty(); auto Shine = [&](const FString& Picture) { if (bShines) MCItemModels::GlintModel(*M->root, C.Pose, Picture, C.Overlay, Lift, Out, MCGlintScale::Armor, true); bShines = false; }; // once, on the outermost or, without a trim, the first skin
	for (const FMCArmorLayer& L : Layers) if (L.Tint.A) { const FString Picture = TEXT("mob/") + L.Texture; MCVis_Part(*M->root, C.Pose, Picture, L.bTranslucent, C.Light, Out, L.Tint, C.Overlay, Lift); if (!bTrim) Shine(Picture); Lift += 0.0015; }
	if (bTrim) { const FString Picture = TEXT("mob/") + MCArmor_TrimTexture(Asset, Sort, Item.TrimMaterial, Item.TrimPattern, Layers); MCVis_Part(*M->root, C.Pose, Picture, false, C.Light, Out, FColor::White, C.Overlay, Lift); Lift += 0.0015; Shine(Picture); }
}
void WearWings(const FMCGearCtx& C, FMCItemMeshes& Out)
{
	const FMCEquipItem& Item = C.Equip[4]; if (Item.IsEmpty() || SlotOf(Item) != TEXT("chest")) return; const FString Asset = MCPackItem_EquipAsset(Item); TArray<FMCArmorLayer> Layers; if (!Asset.IsEmpty()) MCArmor_Layers(Asset, TEXT("wings"), -1, Layers); if (!Layers.Num()) return;
	mcm::Model* M = C.Model("ElytraModel", C.S.isBaby ? "elytra_baby#main" : "elytra#main"); if (!M) return; M->Animate(C.S); FMCPose P = C.Pose; P.Translate(0, 0, 0.125); const FString Own = !C.Skin ? FString() : !C.Skin->Elytra.IsEmpty() ? C.Skin->Elytra : C.S.showCape ? C.Skin->Cape : FString(); bool bShines = Item.bFoil; // the player's own picture, or their cape's
	for (const FMCArmorLayer& L : Layers) if (L.Tint.A) { const FString Picture = L.bPlayerTexture && !Own.IsEmpty() ? Own : TEXT("mob/") + L.Texture; MCVis_Part(*M->root, P, Picture, L.bTranslucent, C.Light, Out, L.Tint, C.Overlay, 0.0); if (bShines) MCItemModels::GlintModel(*M->root, P, Picture, C.Overlay, 0.0, Out, MCGlintScale::Armor, true); bShines = false; }
}

struct FSkull { const char *Kind, *Layer; const TCHAR* Picture; };
const FSkull* SkullOf(const FMCEquipItem& I)
{
	static const TMap<FString, FSkull> All = { { TEXT("skeleton_skull"), { "SkullModel", "skeleton_skull#main", TEXT("mob/skeleton/skeleton") } }, { TEXT("wither_skeleton_skull"), { "SkullModel", "wither_skeleton_skull#main", TEXT("mob/skeleton/wither_skeleton") } }, { TEXT("zombie_head"), { "SkullModel", "zombie_head#main", TEXT("mob/zombie/zombie") } }, { TEXT("creeper_head"), { "SkullModel", "creeper_head#main", TEXT("mob/creeper/creeper") } },
		{ TEXT("dragon_head"), { "DragonHeadModel", "dragon_skull#main", TEXT("mob/enderdragon/dragon") } }, { TEXT("piglin_head"), { "PiglinHeadModel", "piglin_head#main", TEXT("mob/piglin/piglin") } }, { TEXT("player_head"), { "SkullModel", "player_head#main", TEXT("mob/player/wide/steve") } } };
	return I.IsEmpty() ? nullptr : All.Find(MCItemModels::NameOf(I.ItemId));
}
void OntoHead(FMCPose& P, double Low) { P.Translate(0, Low - 0.25, 0); P.Deg(YP, 180); P.Scale(0.625, -0.625, -0.625); }

const char* ArmPath(const FString& Type, bool bRight) // copper golems, vexes and allays have their arms on the body
{
	const bool bDeep = Type == TEXT("copper_golem") || Type == TEXT("vex") || Type == TEXT("allay"); return bDeep ? (bRight ? "body/right_arm" : "body/left_arm") : bRight ? "right_arm" : "left_arm";
}
void IntoHand(const FMCGearCtx& C, FMCPose& P, int32 Arm)
{
	const double Side = Arm ? 1 : -1; if (C.Type == TEXT("allay")) { P.Into(*C.Body, "body"); P.Translate(0, 0.0625, 0.1875); P.Rot(XP, C.Body->root->getChild("body")->getChild("right_arm")->xRot); P.Scale(0.7, 0.7, 0.7); P.Translate(0.0625, 0, 0); return; } // holds it with both
	if (KindOf(C.Type).Wears & ThinArms) { mcm::ModelPart* Bone = C.Body->root->getChild(ArmPath(C.Type, Arm != 0)); TGuardValue<float> Moved(Bone->x, Bone->x + (float)Side); P.Into(*C.Body, ArmPath(C.Type, Arm != 0)); return; } // thin arms: the hand is further out
	P.Into(*C.Body, ArmPath(C.Type, Arm != 0)); if (C.Type == TEXT("vex")) { P.Scale(0.55, 0.55, 0.55); P.Translate(0.046875 * Side, -0.15625, 0.078125); } else if (C.Type == TEXT("copper_golem")) { if (C.S.copperGolemState == 0) { P.Deg(YP, -90 * Side); P.Translate(0, 0, 0.125); } else { P.Scale(0.55, 0.55, 0.55); P.Translate(-0.125, 0.3125, -0.1875); } }
}
void Hold(const FMCGearCtx& C, int32 Arm, FMCItemMeshes& Out)
{
	const FMCEquipItem& Item = C.Equip[Arm == C.S.mainArm ? 0 : 1]; if (Item.IsEmpty()) return; const mcm::RenderState& S = C.S; const bool bUses = S.isUsingItem && mcm::asArm(S.useItemHand, S.mainArm) == Arm; const FString Name = MCItemModels::NameOf(Item.ItemId); FMCPose P = C.Pose;
	if (bUses && S.swingAnimation < 1e-5f && Name == TEXT("spyglass") && (C.Type == TEXT("player") || C.Type == TEXT("mannequin"))) // at the eye
	{
		mcm::ModelPart* H = C.Body->root->getChild("head"); TGuardValue<float> Level(H->xRot, FMath::Clamp(H->xRot, -UE_PI / 6, UE_HALF_PI)); P.Into(*C.Body, "head"); OntoHead(P, 0); P.Translate(Arm ? 0.15625 : -0.15625, -0.0625, 0); const FMCItemTints Tint = MCPackItem_Tints(Item); MCItemModels::Emit(Item.ItemId, EMCItemContext::Head, P, C.Light, Out, FVector::ZeroVector, C.Overlay, &Tint); return;
	}
	IntoHand(C, P, Arm); P.Deg(XP, -90); P.Deg(YP, 180); if (S.isBaby && C.Type != TEXT("armor_stand")) P.Translate(0, 0.0625, -0.28125); else P.Translate(Arm ? 0.0625 : -0.0625, 0.125, -0.625); // the end of the arm
	if (S.swingHand != -1 && mcm::asArm(S.swingHand, S.mainArm) == Arm && S.swingType == mcm::SwingAnimationType::STAB) MCSpearAnim::ThirdPersonAttackItem(S, P, MCSpear_Of(MCItemModels::NameOf(C.Equip[0].ItemId))); constexpr int32 HoldsSpear = 10; if (bUses && S.getArmPose(Arm) == HoldsSpear) MCSpearAnim::ThirdPersonUseItem(S, P, S.ticksUsingItem, Arm, MCSpear_Of(Name));
	const FMCItemTints Tint = MCPackItem_With(MCItemModels::TintsOf(Item.Dye, Item.bHasPotion, Item.PotionColor, Item.FireworkExplosion, Item.bFoil, Item.BannerPatterns, Item.BaseColor), Item, bUses ? (int32)S.ticksUsingItem : -1); MCItemModels::Emit(Item.ItemId, Arm ? EMCItemContext::ThirdPersonRight : EMCItemContext::ThirdPersonLeft, P, C.Light, Out, FVector::ZeroVector, C.Overlay, &Tint);
}
}

bool MCGear_IsSkull(const FMCEquipItem& Item) { return SkullOf(Item) != nullptr; }
void MCGear_CustomHead(const FMCGearCtx& C, FMCItemMeshes& Out)
{
	const bool bCube = C.Type == TEXT("sulfur_cube"); const FMCEquipItem& Item = C.Equip[bCube && MCGear_IsSkull(C.Equip[6]) ? 6 : 5]; const FSkull* Bone = SkullOf(Item); if (Item.IsEmpty() || (!Bone && SlotOf(Item) == TEXT("head") && !MCPackItem_EquipAsset(Item).IsEmpty())) return; // a helmet is armour
	const FKind& K = KindOf(C.Type); FMCPose P = C.Pose; const double Wide = bCube ? 0.84210527 : K.Wide; P.Scale(Wide, bCube ? Wide : 1, Wide); P.Into(*C.Body, bCube ? "cube" : C.Type == TEXT("copper_golem") ? "body/head" : "head"); if (C.Type == TEXT("copper_golem")) { P.Translate(0, 0.125, 0); P.Scale(1.0625, 1.0625, 1.0625); } if (C.S.isBaby) P.Scale(K.BabyHead, K.BabyHead, K.BabyHead);
	if (!Bone) { OntoHead(P, K.Low); const FMCItemTints Tint = MCPackItem_Tints(Item); MCItemModels::Emit(Item.ItemId, EMCItemContext::Head, P, C.Light, Out, FVector::ZeroVector, C.Overlay, &Tint); return; }
	mcm::Model* M = C.Model(Bone->Kind, Bone->Layer); if (!M) return; mcm::RenderState S; S.animationPos = C.S.wornHeadAnimationPos; M->Animate(S); P.Translate(0, bCube ? 0.625 : K.SkullLow, 0); P.Scale(1.1875, 1.1875, 1.1875); MCVis_Part(*M->root, P, Bone->Picture, false, C.Light, Out, FColor::White, C.Overlay, 0.0);
}
void MCGear_Humanoid(const FMCGearCtx& C, FMCItemMeshes& Out)
{
	const FKind& K = KindOf(C.Type); if (K.Wears & Head) MCGear_CustomHead(C, Out); if (K.Wears & Wings) WearWings(C, Out); const bool bShows = !(K.Wears & (OnlyAngry | OnlyCasting)) || ((K.Wears & OnlyAngry) && C.S.isAggressive) || ((K.Wears & OnlyCasting) && C.S.isCastingSpell); if ((K.Wears & Hands) && bShows) { Hold(C, 1, Out); Hold(C, 0, Out); }
	if (K.Wears & Armour) { WearArmour(C, K, TEXT("chest"), "chestplate", C.Equip[4], Out); WearArmour(C, K, TEXT("legs"), "leggings", C.Equip[3], Out); WearArmour(C, K, TEXT("feet"), "boots", C.Equip[2], Out); WearArmour(C, K, TEXT("head"), "helmet", C.Equip[5], Out); }
}
