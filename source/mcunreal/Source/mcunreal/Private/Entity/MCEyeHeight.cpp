#include "Entity/MCEyeHeight.h"
#include "Entity/MCBabyDims.h"
#include "Entity/MCEntityStore.h"
#include "Entity/MCEntityKeys.generated.h"
#include "Player/MCActions.h" // FMCGameplayData::Get().EntitySize

// ---------------------------------------------------------------------------
// .eyeHeight(...) of every EntityType in EntityTypes.java (m264 net/minecraft/world/entity).
// Height = the .sized(w, h) builder height, Eye < 0 = no .eyeHeight call, the EntityDimensions
// default height * 0.85 applies (EntityDimensions.java:11-13). Line cites per row.
// ---------------------------------------------------------------------------

namespace {

struct FMCEyeRow
{
	float Height;
	float Eye;
};

const TMap<FString, FMCEyeRow>& MCEye_Table()
{
	static const TMap<FString, FMCEyeRow> Table = []
	{
		TMap<FString, FMCEyeRow> M;
		M.Add(TEXT("acacia_boat"), FMCEyeRow{ 0.5625f, 0.5625f }); // EntityTypes.java:154 sized(1.375, 0.5625).eyeHeight(0.5625)
		M.Add(TEXT("acacia_chest_boat"), FMCEyeRow{ 0.5625f, 0.5625f }); // :160-161 sized(1.375, 0.5625).eyeHeight(0.5625)
		M.Add(TEXT("allay"), FMCEyeRow{ 0.6f, 0.36f }); // :166
		M.Add(TEXT("area_effect_cloud"), FMCEyeRow{ 0.5f, -1.0f }); // :173 sized(6.0, 0.5), no eyeHeight
		M.Add(TEXT("armadillo"), FMCEyeRow{ 0.65f, 0.26f }); // :178
		M.Add(TEXT("armor_stand"), FMCEyeRow{ 1.975f, 1.7775f }); // :182
		M.Add(TEXT("arrow"), FMCEyeRow{ 0.5f, 0.13f }); // :186
		M.Add(TEXT("axolotl"), FMCEyeRow{ 0.42f, 0.2751f }); // :189
		M.Add(TEXT("bamboo_chest_raft"), FMCEyeRow{ 0.5625f, 0.5625f }); // :196
		M.Add(TEXT("bamboo_raft"), FMCEyeRow{ 0.5625f, 0.5625f }); // :201
		M.Add(TEXT("bat"), FMCEyeRow{ 0.9f, 0.45f }); // :204
		M.Add(TEXT("bee"), FMCEyeRow{ 0.5f, 0.3f }); // :207
		M.Add(TEXT("birch_boat"), FMCEyeRow{ 0.5625f, 0.5625f }); // :211
		M.Add(TEXT("birch_chest_boat"), FMCEyeRow{ 0.5625f, 0.5625f }); // :218
		M.Add(TEXT("blaze"), FMCEyeRow{ 1.8f, -1.0f }); // :222 sized(0.6, 1.8), no eyeHeight
		M.Add(TEXT("block_display"), FMCEyeRow{ 0.0f, -1.0f }); // :226 sized(0, 0), no eyeHeight
		M.Add(TEXT("bogged"), FMCEyeRow{ 1.99f, 1.74f }); // :230
		M.Add(TEXT("breeze"), FMCEyeRow{ 1.77f, 1.3452f }); // :233
		M.Add(TEXT("breeze_wind_charge"), FMCEyeRow{ 0.3125f, 0.0f }); // :240
		M.Add(TEXT("camel"), FMCEyeRow{ 2.375f, 2.275f }); // :245
		M.Add(TEXT("camel_husk"), FMCEyeRow{ 2.375f, 2.275f }); // :248
		M.Add(TEXT("cat"), FMCEyeRow{ 0.7f, 0.35f }); // :252
		M.Add(TEXT("cave_spider"), FMCEyeRow{ 0.5f, 0.45f }); // :256
		M.Add(TEXT("cherry_boat"), FMCEyeRow{ 0.5625f, 0.5625f }); // :260
		M.Add(TEXT("cherry_chest_boat"), FMCEyeRow{ 0.5625f, 0.5625f }); // :267
		M.Add(TEXT("chest_minecart"), FMCEyeRow{ 0.7f, -1.0f }); // :272 sized(0.98, 0.7), no eyeHeight
		M.Add(TEXT("chicken"), FMCEyeRow{ 0.7f, 0.644f }); // :278
		M.Add(TEXT("cod"), FMCEyeRow{ 0.3f, 0.195f }); // :283
		M.Add(TEXT("command_block_minecart"), FMCEyeRow{ 0.7f, -1.0f }); // :290 sized(0.98, 0.7), no eyeHeight
		M.Add(TEXT("copper_golem"), FMCEyeRow{ 0.98f, 0.8125f }); // :286
		M.Add(TEXT("cow"), FMCEyeRow{ 1.4f, 1.3f }); // :294
		M.Add(TEXT("creaking"), FMCEyeRow{ 2.7f, 2.3f }); // :297
		M.Add(TEXT("creeper"), FMCEyeRow{ 1.7f, -1.0f }); // :300 sized(0.6, 1.7), no eyeHeight
		M.Add(TEXT("cushion"), FMCEyeRow{ 0.25f, -1.0f }); // :306 sized(1.0, 0.25), no eyeHeight
		M.Add(TEXT("dark_oak_boat"), FMCEyeRow{ 0.5625f, 0.5625f }); // :316
		M.Add(TEXT("dark_oak_chest_boat"), FMCEyeRow{ 0.5625f, 0.5625f }); // :324
		M.Add(TEXT("dolphin"), FMCEyeRow{ 0.6f, 0.3f }); // :328
		M.Add(TEXT("donkey"), FMCEyeRow{ 1.5f, 1.425f }); // :332
		M.Add(TEXT("dragon_fireball"), FMCEyeRow{ 1.0f, -1.0f }); // :336 sized(1, 1), no eyeHeight
		M.Add(TEXT("drowned"), FMCEyeRow{ 1.95f, 1.74f }); // :342
		M.Add(TEXT("egg"), FMCEyeRow{ 0.25f, -1.0f }); // :350 sized(0.25, 0.25), no eyeHeight
		M.Add(TEXT("elder_guardian"), FMCEyeRow{ 1.9975f, 0.99875f }); // :356
		M.Add(TEXT("ender_dragon"), FMCEyeRow{ 8.0f, -1.0f }); // :381 sized(16, 8), no eyeHeight
		M.Add(TEXT("enderman"), FMCEyeRow{ 2.9f, 2.55f }); // :365
		M.Add(TEXT("endermite"), FMCEyeRow{ 0.3f, 0.13f }); // :374
		M.Add(TEXT("ender_pearl"), FMCEyeRow{ 0.25f, -1.0f }); // :385 sized(0.25, 0.25), no eyeHeight
		M.Add(TEXT("end_crystal"), FMCEyeRow{ 2.0f, -1.0f }); // :392 sized(2, 2), no eyeHeight
		M.Add(TEXT("evoker"), FMCEyeRow{ 1.95f, -1.0f }); // :400 sized(0.6, 1.95), no eyeHeight
		M.Add(TEXT("evoker_fangs"), FMCEyeRow{ 0.8f, -1.0f }); // :410 sized(0.5, 0.8), no eyeHeight
		M.Add(TEXT("experience_bottle"), FMCEyeRow{ 0.25f, -1.0f }); // :418 sized(0.25, 0.25), no eyeHeight
		M.Add(TEXT("experience_orb"), FMCEyeRow{ 0.5f, -1.0f }); // :425 sized(0.5, 0.5), no eyeHeight
		M.Add(TEXT("eye_of_ender"), FMCEyeRow{ 0.25f, -1.0f }); // :429 sized(0.25, 0.25), no eyeHeight
		M.Add(TEXT("falling_block"), FMCEyeRow{ 0.98f, -1.0f }); // :435 sized(0.98, 0.98), no eyeHeight
		M.Add(TEXT("fireball"), FMCEyeRow{ 1.0f, -1.0f }); // :441 sized(1, 1), no eyeHeight
		M.Add(TEXT("firework_rocket"), FMCEyeRow{ 0.25f, -1.0f }); // :447 sized(0.25, 0.25), no eyeHeight
		M.Add(TEXT("fishing_bobber"), FMCEyeRow{ 0.25f, -1.0f }); // :1149 sized(0.25, 0.25), no eyeHeight
		M.Add(TEXT("fox"), FMCEyeRow{ 0.7f, 0.4f }); // :455
		M.Add(TEXT("frog"), FMCEyeRow{ 0.5f, -1.0f }); // :462 sized(0.5, 0.5), no eyeHeight
		M.Add(TEXT("frostbite"), FMCEyeRow{ 1.95f, 1.74f }); // :468
		M.Add(TEXT("furnace_minecart"), FMCEyeRow{ 0.7f, -1.0f }); // :476 sized(0.98, 0.7), no eyeHeight
		M.Add(TEXT("ghast"), FMCEyeRow{ 4.0f, 2.6f }); // :483
		M.Add(TEXT("giant"), FMCEyeRow{ 12.0f, 10.44f });
		M.Add(TEXT("glow_item_frame"), FMCEyeRow{ 0.5f, 0.0f }); // :507
		M.Add(TEXT("glow_squid"), FMCEyeRow{ 0.8f, 0.4f }); // :514
		M.Add(TEXT("goat"), FMCEyeRow{ 1.3f, -1.0f }); // :517 sized(0.9, 1.3), no eyeHeight
		M.Add(TEXT("guardian"), FMCEyeRow{ 0.85f, 0.425f }); // :523
		M.Add(TEXT("happy_ghast"), FMCEyeRow{ 4.0f, 2.6f }); // :493
		M.Add(TEXT("hoglin"), FMCEyeRow{ 1.4f, -1.0f }); // :530 sized(1.3964844, 1.4), no eyeHeight
		M.Add(TEXT("hopper_minecart"), FMCEyeRow{ 0.7f, -1.0f }); // :534 sized(0.98, 0.7), no eyeHeight
		M.Add(TEXT("horse"), FMCEyeRow{ 1.6f, 1.52f }); // :538
		M.Add(TEXT("husk"), FMCEyeRow{ 1.95f, 1.74f }); // :544
		M.Add(TEXT("ice_ball"), FMCEyeRow{ 0.25f, -1.0f }); // :552 sized(0.25, 0.25), no eyeHeight
		M.Add(TEXT("illusioner"), FMCEyeRow{ 1.95f, -1.0f }); // :557 sized(0.6, 1.95), no eyeHeight
		M.Add(TEXT("interaction"), FMCEyeRow{ 0.0f, -1.0f }); // :564 sized(0, 0), no eyeHeight; live height from the synced FLOATs
		M.Add(TEXT("iron_golem"), FMCEyeRow{ 2.7f, -1.0f }); // :567 sized(1.4, 2.7), no eyeHeight
		M.Add(TEXT("item"), FMCEyeRow{ 0.25f, 0.2125f }); // :574
		M.Add(TEXT("item_display"), FMCEyeRow{ 0.0f, -1.0f }); // :580 sized(0, 0), no eyeHeight
		M.Add(TEXT("item_frame"), FMCEyeRow{ 0.5f, 0.0f }); // :587
		M.Add(TEXT("jungle_boat"), FMCEyeRow{ 0.5625f, 0.5625f }); // :594
		M.Add(TEXT("jungle_chest_boat"), FMCEyeRow{ 0.5625f, 0.5625f }); // :601
		M.Add(TEXT("leash_knot"), FMCEyeRow{ 0.5f, 0.0625f }); // :610
		M.Add(TEXT("lightning_bolt"), FMCEyeRow{ 0.0f, -1.0f }); // :617 sized(0, 0), no eyeHeight
		M.Add(TEXT("llama"), FMCEyeRow{ 1.87f, 1.7765f }); // :623
		M.Add(TEXT("llama_spit"), FMCEyeRow{ 0.25f, -1.0f }); // :632 sized(0.25, 0.25), no eyeHeight
		M.Add(TEXT("magma_cube"), FMCEyeRow{ 0.52f, 0.325f }); // :641
		M.Add(TEXT("mangrove_boat"), FMCEyeRow{ 0.5625f, 0.5625f }); // :651
		M.Add(TEXT("mangrove_chest_boat"), FMCEyeRow{ 0.5625f, 0.5625f }); // :659
		M.Add(TEXT("mannequin"), FMCEyeRow{ 1.8f, 1.62f }); // :666
		M.Add(TEXT("marker"), FMCEyeRow{ 0.0f, -1.0f }); // :672 sized(0, 0), no eyeHeight
		M.Add(TEXT("minecart"), FMCEyeRow{ 0.7f, -1.0f }); // :676 sized(0.98, 0.7), no eyeHeight
		M.Add(TEXT("mooshroom"), FMCEyeRow{ 1.4f, 1.3f }); // :680
		M.Add(TEXT("mule"), FMCEyeRow{ 1.6f, 1.52f }); // :684
		M.Add(TEXT("nautilus"), FMCEyeRow{ 0.95f, 0.2751f }); // :691
		M.Add(TEXT("oak_boat"), FMCEyeRow{ 0.5625f, 0.5625f }); // :696
		M.Add(TEXT("oak_chest_boat"), FMCEyeRow{ 0.5625f, 0.5625f }); // :703
		M.Add(TEXT("ocelot"), FMCEyeRow{ 0.7f, -1.0f }); // :707 sized(0.6, 0.7), no eyeHeight
		M.Add(TEXT("ominous_item_spawner"), FMCEyeRow{ 0.25f, -1.0f }); // :710 sized(0.25, 0.25), no eyeHeight
		M.Add(TEXT("painting"), FMCEyeRow{ 0.5f, -1.0f }); // :714 sized(0.5, 0.5), no eyeHeight
		M.Add(TEXT("pale_oak_boat"), FMCEyeRow{ 0.5625f, 0.5625f }); // :721
		M.Add(TEXT("pale_oak_chest_boat"), FMCEyeRow{ 0.5625f, 0.5625f }); // :729
		M.Add(TEXT("panda"), FMCEyeRow{ 1.25f, -1.0f }); // :733 sized(1.3, 1.25), no eyeHeight
		M.Add(TEXT("parched"), FMCEyeRow{ 1.99f, 1.74f }); // :737
		M.Add(TEXT("parrot"), FMCEyeRow{ 0.9f, 0.54f }); // :741
		M.Add(TEXT("phantom"), FMCEyeRow{ 0.5f, 0.175f }); // :747
		M.Add(TEXT("pig"), FMCEyeRow{ 0.9f, -1.0f }); // :754 sized(0.9, 0.9), no eyeHeight
		M.Add(TEXT("piglin"), FMCEyeRow{ 1.95f, 1.79f }); // :760
		M.Add(TEXT("piglin_brute"), FMCEyeRow{ 1.95f, 1.79f }); // :769
		M.Add(TEXT("pillager"), FMCEyeRow{ 1.95f, -1.0f }); // :779 sized(0.6, 1.95), no eyeHeight
		M.Add(TEXT("player"), FMCEyeRow{ 1.8f, 1.62f }); // :1137
		M.Add(TEXT("polar_bear"), FMCEyeRow{ 1.4f, -1.0f }); // :787 sized(1.4, 1.4), no eyeHeight
		M.Add(TEXT("poplar_boat"), FMCEyeRow{ 0.5625f, 0.5625f }); // :791
		M.Add(TEXT("poplar_chest_boat"), FMCEyeRow{ 0.5625f, 0.5625f }); // :798
		M.Add(TEXT("splash_potion"), FMCEyeRow{ 0.25f, -1.0f }); // :806 sized(0.25, 0.25), no eyeHeight
		M.Add(TEXT("lingering_potion"), FMCEyeRow{ 0.25f, -1.0f }); // :814 sized(0.25, 0.25), no eyeHeight
		M.Add(TEXT("pufferfish"), FMCEyeRow{ 0.7f, 0.455f }); // :818
		M.Add(TEXT("rabbit"), FMCEyeRow{ 0.6f, 0.59f }); // :821
		M.Add(TEXT("ravager"), FMCEyeRow{ 2.2f, -1.0f }); // :826 sized(1.95, 2.2), no eyeHeight
		M.Add(TEXT("salmon"), FMCEyeRow{ 0.4f, 0.26f }); // :832
		M.Add(TEXT("sheep"), FMCEyeRow{ 1.3f, 1.235f }); // :836
		M.Add(TEXT("shulker"), FMCEyeRow{ 1.0f, 0.5f }); // :840
		M.Add(TEXT("shulker_bullet"), FMCEyeRow{ 0.3125f, -1.0f }); // :844 sized(0.3125, 0.3125), no eyeHeight
		M.Add(TEXT("silverfish"), FMCEyeRow{ 0.3f, 0.13f }); // :850
		M.Add(TEXT("skeleton"), FMCEyeRow{ 1.99f, 1.74f }); // :857
		M.Add(TEXT("skeleton_horse"), FMCEyeRow{ 1.6f, 1.52f }); // :863
		M.Add(TEXT("slime"), FMCEyeRow{ 0.52f, 0.325f }); // :871
		M.Add(TEXT("small_fireball"), FMCEyeRow{ 0.3125f, -1.0f }); // :878 sized(0.3125, 0.3125), no eyeHeight
		M.Add(TEXT("sniffer"), FMCEyeRow{ 1.75f, 1.05f }); // :884
		M.Add(TEXT("snow_golem"), FMCEyeRow{ 1.9f, 1.7f }); // :895
		M.Add(TEXT("snowball"), FMCEyeRow{ 0.25f, -1.0f }); // :891 sized(0.25, 0.25), no eyeHeight
		M.Add(TEXT("spawner_minecart"), FMCEyeRow{ 0.7f, -1.0f }); // :899 sized(0.98, 0.7), no eyeHeight
		M.Add(TEXT("spectral_arrow"), FMCEyeRow{ 0.5f, 0.13f }); // :906
		M.Add(TEXT("spider"), FMCEyeRow{ 0.9f, 0.65f }); // :914
		M.Add(TEXT("spruce_boat"), FMCEyeRow{ 0.5625f, 0.5625f }); // :921
		M.Add(TEXT("spruce_chest_boat"), FMCEyeRow{ 0.5625f, 0.5625f }); // :928
		M.Add(TEXT("squid"), FMCEyeRow{ 0.8f, 0.4f }); // :932
		M.Add(TEXT("stray"), FMCEyeRow{ 1.99f, 1.74f }); // :938
		M.Add(TEXT("strider"), FMCEyeRow{ 1.7f, -1.0f }); // :945 sized(0.9, 1.7), no eyeHeight
		M.Add(TEXT("sulfur_cube"), FMCEyeRow{ 0.49f, 0.175f }); // :949
		M.Add(TEXT("tadpole"), FMCEyeRow{ 0.3f, 0.19500001f }); // :952
		M.Add(TEXT("text_display"), FMCEyeRow{ 0.0f, -1.0f }); // :956 sized(0, 0), no eyeHeight
		M.Add(TEXT("tnt"), FMCEyeRow{ 0.98f, 0.15f }); // :964
		M.Add(TEXT("tnt_minecart"), FMCEyeRow{ 0.7f, -1.0f }); // :970 sized(0.98, 0.7), no eyeHeight
		M.Add(TEXT("trader_llama"), FMCEyeRow{ 1.87f, 1.7765f }); // :976
		M.Add(TEXT("trident"), FMCEyeRow{ 0.5f, 0.13f }); // :985
		M.Add(TEXT("tropical_fish"), FMCEyeRow{ 0.4f, 0.26f }); // :990
		M.Add(TEXT("turtle"), FMCEyeRow{ 0.4f, -1.0f }); // :994 sized(1.2, 0.4), no eyeHeight
		M.Add(TEXT("vex"), FMCEyeRow{ 0.8f, 0.51875f }); // :1001
		M.Add(TEXT("villager"), FMCEyeRow{ 1.95f, 1.62f }); // :1008
		M.Add(TEXT("vindicator"), FMCEyeRow{ 1.95f, -1.0f }); // :1013 sized(0.6, 1.95), no eyeHeight
		M.Add(TEXT("wandering_trader"), FMCEyeRow{ 1.95f, 1.62f }); // :1020
		M.Add(TEXT("warden"), FMCEyeRow{ 2.9f, -1.0f }); // :1025 sized(0.9, 2.9), no eyeHeight
		M.Add(TEXT("wind_charge"), FMCEyeRow{ 0.3125f, 0.0f }); // :1037
		M.Add(TEXT("witch"), FMCEyeRow{ 1.95f, 1.62f }); // :1045
		M.Add(TEXT("wither"), FMCEyeRow{ 3.5f, -1.0f }); // :1055 sized(0.9, 3.5), no eyeHeight
		M.Add(TEXT("wither_skeleton"), FMCEyeRow{ 2.4f, 2.1f }); // :1066
		M.Add(TEXT("wither_skull"), FMCEyeRow{ 0.3125f, -1.0f }); // :1073 sized(0.3125, 0.3125), no eyeHeight
		M.Add(TEXT("wolf"), FMCEyeRow{ 0.85f, 0.68f }); // :1079
		M.Add(TEXT("zoglin"), FMCEyeRow{ 1.4f, -1.0f }); // :1087 sized(1.3964844, 1.4), no eyeHeight
		M.Add(TEXT("zombie"), FMCEyeRow{ 1.95f, 1.74f }); // :1096
		M.Add(TEXT("zombie_horse"), FMCEyeRow{ 1.6f, 1.52f }); // :1104
		M.Add(TEXT("zombie_nautilus"), FMCEyeRow{ 0.95f, 0.2751f }); // :1108
		M.Add(TEXT("zombie_villager"), FMCEyeRow{ 1.95f, 1.74f }); // :1116
		M.Add(TEXT("zombified_piglin"), FMCEyeRow{ 1.95f, 1.79f }); // :1125
		return M;
	}();
	return Table;
}

} // namespace

float MCEntity_TypeEyeHeight(const FString& TypeName)
{
	const FString T = TypeName.StartsWith(TEXT("minecraft:")) ? TypeName.RightChop(10) : TypeName;
	const FMCEyeRow* Row = MCEye_Table().Find(T);
	if (Row) return Row->Eye >= 0.0f ? Row->Eye : Row->Height * 0.85f; // EntityDimensions.java:11-13 default
	return FMCGameplayData::Get().EntitySize(TEXT("minecraft:") + T).Y * 0.85f; // unknown type: the same default on the synced size
}

float MCEntity_EyeHeight(const FMCEntityRecord& E)
{
	const FString T = E.TypeName.Replace(TEXT("minecraft:"), TEXT(""));
	const float S = E.Scale(); // LivingEntity.getDimensions = getDefaultDimensions(pose).scale(getScale()) (LivingEntity.java:3733-3739)
	int32 Pose = 0; if (const FMCMetaValue* P = E.Metadata.Find(MCKey::Entity::DATA_POSE)) Pose = P->IntVal; // Pose ordinals (Pose.java:10-27)
	// Avatar types (player, mannequin): the POSES map, STANDING scalable(0.6, 1.8).withEyeHeight(1.62) (Avatar.java:21-37).
	if (T == TEXT("player") || T == TEXT("mannequin"))
	{
		if (Pose == 2) return 0.2f;                          // SLEEPING skips the scale (LivingEntity.java:201,3734)
		if (Pose == 7) return 1.62f;                         // DYING fixed(0.2, 0.2).withEyeHeight(1.62) (Avatar.java:36), fixed skips the scale
		if (Pose == 5) return 1.27f * S;                     // CROUCHING withEyeHeight(1.27) (Avatar.java:30-35)
		if (Pose == 1 || Pose == 3 || Pose == 4) return 0.4f * S; // FALL_FLYING / SWIMMING / SPIN_ATTACK withEyeHeight(0.4) (Avatar.java:27-29)
		return 1.62f * S;                                    // STANDING and the getOrDefault fallback (Avatar.java:25,67)
	}
	if (Pose == 2) return 0.2f; // SLEEPING_DIMENSIONS fixed(0.2, 0.2).withEyeHeight(0.2) (LivingEntity.java:201,3734)
	const bool bBaby = MCEntity_IsBaby(E, T);
	// Camel sitting: BABY_SITTING scalable(0.95, 0.425).withEyeHeight(0.41), ADULT_SITTING eye 0.845 (Camel.java:82-85,160-164).
	if ((T == TEXT("camel") || T == TEXT("camel_husk")) && Pose == 10) return (bBaby ? 0.41f : 0.845f) * S;
	// Warden digging/emerging: fixed(getWidth(), 1.0), default eye = 1.0 * 0.85 (Warden.java:517-520, EntityDimensions.java:11-13).
	if (T == TEXT("warden") && (Pose == 13 || Pose == 14)) return 0.85f;
	// Sniffer digging: DIGGING_DIMENSIONS scalable(1.9, 1.35).withEyeHeight(0.81).scale(ageScale) (Sniffer.java:75-76,123-125).
	if (T == TEXT("sniffer"))
	{
		const FMCMetaValue* St = E.Metadata.Find(MCKey::Sniffer::DATA_STATE);
		if (St && St->IntVal == 5) return 0.81f * (bBaby ? MCBabyDims_AgeScale(T) : 1.0f) * S;
	}
	const FVector2f Box = MCEntity_Box(E); // the same pose/baby/size box the renderers use (MCBabyDims.cpp:171-212)
	// Baby rows: BABY_DIMENSIONS eye height, MCEntity_Box already applied R.Scale and the pose factors (MCBabyDims.cpp:190-198).
	const FMCBabyDims* BabyRow = MCBabyDims_Find(T);
	if (bBaby && BabyRow && BabyRow->Height > 0.0f) return BabyRow->EyeHeight * (Box.Y / (BabyRow->Height * S)) * S;
	// Otherwise the type dimensions, scaled: .scale multiplies the eye height by the height factor (EntityDimensions.java:29-39).
	const FMCEyeRow* Row = MCEye_Table().Find(T);
	const float BaseH = Row ? Row->Height : FMCGameplayData::Get().EntitySize(TEXT("minecraft:") + T).Y;
	const float BaseEye = Row ? (Row->Eye >= 0.0f ? Row->Eye : Row->Height * 0.85f) : BaseH * 0.85f;
	if (BaseH <= 0.0f) return 0.85f * Box.Y; // interaction / area_effect_cloud: dynamic height, EntityDimensions default eye
	return BaseEye * (Box.Y / BaseH);
}