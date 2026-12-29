#include "Entity/MCBabyDims.h"
#include "Entity/MCEntityStore.h"
#include "Entity/MCEntityKeys.generated.h"
#include "Entity/MCFlatEntities.h" // MCPainting_FindVariant: painting variant width/height (MCFlatEntities.h:14-30)
#include "Player/MCActions.h"
#include "Player/MCSolids.h" // MCSolids_ShulkerPeek

FString MCEntity_RegistryName(const TCHAR* Registry, int32 Id); // MCConnection.cpp:3469: names in the order the server synced them

// ---------------------------------------------------------------------------
// BABY_DIMENSIONS per class (m264 net/minecraft/world/entity). Values worked
// out from the Java: .scale(f) multiplies width, height, eye height and every
// attachment component by f (EntityDimensions.java:25-39); .withEyeHeight(f)
// replaces the eye height (EntityDimensions.java:49-51); .withAttachments(b)
// REPLACES the whole attachment map, kinds the builder does not set fall back
// to EntityAttachment.createFallbackPoints (EntityAttachment.java:18-26):
// PASSENGER/NAME_TAG (0, height, 0), VEHICLE (0, 0, 0), built with the
// dimensions' current width/height (EntityAttachments.java:96-102).
// Adult dimensions and their EntityTypes.java attachment calls are cited per
// row; subclass rows noted where they inherit.
// ---------------------------------------------------------------------------

namespace {

// One row: Pass = PASSENGER points, TagY = NAME_TAG y, VehY = VEHICLE y when
// bVeh is set. Every class defines a NAME_TAG point (builder or fallback), so
// bHasNameTag is always true here.
FMCBabyDims Row(float W, float H, float Eye, TArray<FVector> Pass, float TagY, bool bVeh = false, float VehY = 0.0f)
{
	FMCBabyDims D;
	D.Width = W;
	D.Height = H;
	D.EyeHeight = Eye;
	D.Passenger = MoveTemp(Pass);
	D.bHasNameTag = true;
	D.NameTagY = TagY;
	D.bHasVehicle = bVeh;
	D.Vehicle = FVector(0.0f, VehY, 0.0f);
	return D;
}

} // namespace

const FMCBabyDims* MCBabyDims_Find(const FString& Type)
{
	static const TMap<FString, FMCBabyDims> Table = []
	{
		TMap<FString, FMCBabyDims> M;
		// armor_stand: ARMOR_STAND.getDimensions().scale(0.5F).withEyeHeight(0.9875F) (ArmorStand.java:65);
		// adult 0.5 x 1.975, no attachment calls (EntityTypes.java:182) -> fallbacks * 0.5.
		M.Add(TEXT("armor_stand"), Row(0.25f, 0.9875f, 0.9875f, { FVector(0.0f, 0.9875f, 0.0f) }, 0.9875f));
		// armadillo: ARMADILLO.getDimensions().scale(0.6F).withEyeHeight(0.21875F) (Armadillo.java:62);
		// adult 0.7 x 0.65, no attachment calls (EntityTypes.java:178) -> fallbacks * 0.6.
		M.Add(TEXT("armadillo"), Row(0.42f, 0.39f, 0.21875f, { FVector(0.0f, 0.39f, 0.0f) }, 0.39f));
		// axolotl: scalable(0.375, 0.21).eyeHeight(0.09375).passengerAttachment(0, 0.1875, 0) (Axolotl.java:110-112).
		M.Add(TEXT("axolotl"), Row(0.375f, 0.21f, 0.09375f, { FVector(0.0f, 0.1875f, 0.0f) }, 0.21f));
		// cat: scalable(0.3, 0.35).eyeHeight(0.34375).passengerAttachment(0, 0.3125, 0) (Cat.java:88-90).
		M.Add(TEXT("cat"), Row(0.3f, 0.35f, 0.34375f, { FVector(0.0f, 0.3125f, 0.0f) }, 0.35f));
		// chicken: scalable(0.3, 0.4).eyeHeight(0.28125).passengerAttachment(0, 0.375, 0) (Chicken.java:58-60).
		M.Add(TEXT("chicken"), Row(0.3f, 0.4f, 0.28125f, { FVector(0.0f, 0.375f, 0.0f) }, 0.4f));
		// cow: scalable(0.45, 0.7).eyeHeight(0.69).passengerAttachment(0, 0.75, 0) (Cow.java:37-39).
		M.Add(TEXT("cow"), Row(0.45f, 0.7f, 0.69f, { FVector(0.0f, 0.75f, 0.0f) }, 0.7f));
		// donkey: type dims .withAttachments(passengerAttachment(0, height + 0.03125, -0.3125)).scale(0.5F)
		// (AbstractChestedHorse.java:40-42, used :69-71); adult 1.3964844 x 1.5 eyeHeight 1.425 (EntityTypes.java:332).
		M.Add(TEXT("donkey"), Row(0.6982422f, 0.75f, 0.7125f, { FVector(0.0f, 0.765625f, -0.15625f) }, 0.75f));
		// dolphin: adult dims .scale(0.65F) (Dolphin.java:112-114), eyeHeight 0.09375 then PASSENGER replaced
		// with (0, 0.39 * 0.65, 0) (Dolphin.java:82-86); adult 0.9 x 0.6 (EntityTypes.java:328); NAME_TAG = fallback 0.6 * 0.65.
		M.Add(TEXT("dolphin"), Row(0.585f, 0.39f, 0.09375f, { FVector(0.0f, 0.3125f, 0.0f) }, 0.39f));
		// drowned: scalable(0.49, 0.98).withEyeHeight(0.775F).withAttachments(VEHICLE(0, 0.1875, 0)) (Drowned.java:72-74);
		// PA/NAME_TAG = fallbacks at (0, 0.98, 0).
		M.Add(TEXT("drowned"), Row(0.49f, 0.98f, 0.775f, { FVector(0.0f, 0.98f, 0.0f) }, 0.98f, true, 0.1875f));
		// fox: adult dims .scale(0.6F).withEyeHeight(0.34375F).withAttachments(passengerAttachment(0, 0.375, 0))
		// (Fox.java:131-135) - withAttachments AFTER scale so PA is raw; adult 0.6 x 0.7 eyeHeight 0.4 (EntityTypes.java:453-456);
		// NAME_TAG = fallback at scaled height 0.42.
		M.Add(TEXT("fox"), Row(0.36f, 0.42f, 0.34375f, { FVector(0.0f, 0.375f, 0.0f) }, 0.42f));
		// goat: scalable(0.45, 0.65).eyeHeight(0.59375).passengerAttachment(0, 0.53125, 0) (Goat.java:60-62).
		M.Add(TEXT("goat"), Row(0.45f, 0.65f, 0.59375f, { FVector(0.0f, 0.53125f, 0.0f) }, 0.65f));
		// happy_ghast: adult HAPPY_GHAST dims .scale(0.2375F) (HappyGhast.java:257-259); adult 4 x 4 eyeHeight 2.6,
		// PA4 (0,4,1.7)(-1.7,4,0)(0,4,-1.7)(1.7,4,0), ridingOffset(0.5) (EntityTypes.java:491-496); all * 0.2375.
		M.Add(TEXT("happy_ghast"), Row(0.95f, 0.95f, 0.46875f,
			{ FVector(0.0f, 0.95f, 0.40375f), FVector(-0.40375f, 0.95f, 0.0f), FVector(0.0f, 0.95f, -0.40375f), FVector(0.40375f, 0.95f, 0.0f) },
			0.95f, true, -0.11875f));
		// hoglin: scalable(0.75, 0.85).eyeHeight(0.625).passengerAttachment(0, 0.875, 0) (Hoglin.java:58-60).
		M.Add(TEXT("hoglin"), Row(0.75f, 0.85f, 0.625f, { FVector(0.0f, 0.875f, 0.0f) }, 0.85f));
		// horse: adult dims .withAttachments(passengerAttachment(0, 1.6 - 0.125, 0)).scale(0.7F) (Horse.java:42-45);
		// adult 1.3964844 x 1.6 eyeHeight 1.52 (EntityTypes.java:538).
		M.Add(TEXT("horse"), Row(0.9775391f, 1.12f, 1.064f, { FVector(0.0f, 1.0325f, 0.0f) }, 1.12f));
		// husk: scalable(0.49, 0.98).withEyeHeight(0.825F).withAttachments(VEHICLE(0, 0.1875, 0)) (Husk.java:33-35).
		M.Add(TEXT("husk"), Row(0.49f, 0.98f, 0.825f, { FVector(0.0f, 0.98f, 0.0f) }, 0.98f, true, 0.1875f));
		// llama: adult dims .withAttachments(passengerAttachment(0, 1.87 - 0.25, -0.3)).scale(0.5F) (Llama.java:70-73);
		// adult 0.9 x 1.87 eyeHeight 1.7765 (EntityTypes.java:621-624).
		M.Add(TEXT("llama"), Row(0.45f, 0.935f, 0.88825f, { FVector(0.0f, 0.81f, -0.15f) }, 0.935f));
		// mooshroom: same row as cow (MushroomCow.java:60-62).
		M.Add(TEXT("mooshroom"), Row(0.45f, 0.7f, 0.69f, { FVector(0.0f, 0.75f, 0.0f) }, 0.7f));
		// mule: same AbstractChestedHorse.java:40-42 as donkey; adult 1.3964844 x 1.6 eyeHeight 1.52 (EntityTypes.java:684).
		M.Add(TEXT("mule"), Row(0.6982422f, 0.8f, 0.76f, { FVector(0.0f, 0.815625f, -0.15625f) }, 0.8f));
		// nautilus: adult dims .scale(0.5F).withAttachments(passengerAttachment(0, 0.5, 0)) (Nautilus.java:26-29) -
		// withAttachments AFTER scale so PA is raw; adult 0.875 x 0.95 eyeHeight 0.2751 (EntityTypes.java:686-692).
		M.Add(TEXT("nautilus"), Row(0.4375f, 0.475f, 0.13755f, { FVector(0.0f, 0.5f, 0.0f) }, 0.475f));
		// ocelot: same row as cat (Ocelot.java:65-67).
		M.Add(TEXT("ocelot"), Row(0.3f, 0.35f, 0.34375f, { FVector(0.0f, 0.3125f, 0.0f) }, 0.35f));
		// panda: adult dims .scale(0.5F).withEyeHeight(0.28125F).withAttachments(passengerAttachment(0, 0.5625, 0))
		// (Panda.java:83-87) - PA raw; adult 1.3 x 1.25 (EntityTypes.java:733); NAME_TAG = fallback at 0.625.
		M.Add(TEXT("panda"), Row(0.65f, 0.625f, 0.28125f, { FVector(0.0f, 0.5625f, 0.0f) }, 0.625f));
		// pig: scalable(0.45, 0.45).eyeHeight(0.40625).passengerAttachment(0, 0.5, 0) (Pig.java:69-71).
		M.Add(TEXT("pig"), Row(0.45f, 0.45f, 0.40625f, { FVector(0.0f, 0.5f, 0.0f) }, 0.45f));
		// piglin: scalable(0.49, 0.98).withEyeHeight(0.78F).withAttachments(VEHICLE(0, 0.1875, 0)) (Piglin.java:78-80);
		// PA/NAME_TAG = fallbacks at (0, 0.98, 0).
		M.Add(TEXT("piglin"), Row(0.49f, 0.98f, 0.78f, { FVector(0.0f, 0.98f, 0.0f) }, 0.98f, true, 0.1875f));
		// polar_bear: scalable(0.7, 0.7).eyeHeight(0.34375).passengerAttachment(0, 0.625, 0) (PolarBear.java:67-69).
		M.Add(TEXT("polar_bear"), Row(0.7f, 0.7f, 0.34375f, { FVector(0.0f, 0.625f, 0.0f) }, 0.7f));
		// rabbit: scalable(0.24, 0.4).eyeHeight(0.39), no attachment calls (Rabbit.java:81) -> fallbacks.
		M.Add(TEXT("rabbit"), Row(0.24f, 0.4f, 0.39f, { FVector(0.0f, 0.4f, 0.0f) }, 0.4f));
		// sheep: scalable(0.45, 0.65).eyeHeight(0.65625).passengerAttachment(0, 0.5625, 0) (Sheep.java:61-63).
		M.Add(TEXT("sheep"), Row(0.45f, 0.65f, 0.65625f, { FVector(0.0f, 0.5625f, 0.0f) }, 0.65f));
		// skeleton_horse: adult dims .withAttachments(passengerAttachment(0, 1.6 - 0.25, 0)).scale(0.7F)
		// (SkeletonHorse.java:36-39); adult 1.3964844 x 1.6 eyeHeight 1.52 (EntityTypes.java:861-864).
		M.Add(TEXT("skeleton_horse"), Row(0.9775391f, 1.12f, 1.064f, { FVector(0.0f, 0.945f, 0.0f) }, 1.12f));
		// squid: scalable(0.5, 0.5).eyeHeight(0.37), no attachment calls (Squid.java:51) -> fallbacks.
		M.Add(TEXT("squid"), Row(0.5f, 0.5f, 0.37f, { FVector(0.0f, 0.5f, 0.0f) }, 0.5f));
		// strider: scalable(0.45, 0.85).eyeHeight(0.4375).passengerAttachment(0, 0.65625, 0) (Strider.java:88-90).
		M.Add(TEXT("strider"), Row(0.45f, 0.85f, 0.4375f, { FVector(0.0f, 0.65625f, 0.0f) }, 0.85f));
		// turtle: adult dims .withAttachments(passengerAttachment(0, 0.4, -0.25)).scale(0.3F) (Turtle.java:70-73);
		// adult 1.2 x 0.4, no eyeHeight -> default 0.85 * 0.4 = 0.34 (EntityDimensions.java:11-13); adult PA3 (EntityTypes.java:994).
		M.Add(TEXT("turtle"), Row(0.36f, 0.12f, 0.102f, { FVector(0.0f, 0.12f, -0.075f) }, 0.12f));
		// trader_llama: extends Llama with no override (TraderLlama.java:27) -> inherits the llama row.
		M.Add(TEXT("trader_llama"), Row(0.45f, 0.935f, 0.88825f, { FVector(0.0f, 0.81f, -0.15f) }, 0.935f));
		// villager: scalable(0.49, 0.98).withEyeHeight(0.63F), no attachment calls (Villager.java:116) -> fallbacks.
		M.Add(TEXT("villager"), Row(0.49f, 0.98f, 0.63f, { FVector(0.0f, 0.98f, 0.0f) }, 0.98f));
		// wolf: scalable(0.3, 0.425).eyeHeight(0.34375).passengerAttachment(0, 0.4375, 0) (Wolf.java:105-107).
		M.Add(TEXT("wolf"), Row(0.3f, 0.425f, 0.34375f, { FVector(0.0f, 0.4375f, 0.0f) }, 0.425f));
		// zoglin: same row as hoglin (Zoglin.java:63-65).
		M.Add(TEXT("zoglin"), Row(0.75f, 0.85f, 0.625f, { FVector(0.0f, 0.875f, 0.0f) }, 0.85f));
		// zombie: scalable(0.49, 0.98).withEyeHeight(0.775F).withAttachments(VEHICLE(0, 0.1875, 0)) (Zombie.java:95-97).
		M.Add(TEXT("zombie"), Row(0.49f, 0.98f, 0.775f, { FVector(0.0f, 0.98f, 0.0f) }, 0.98f, true, 0.1875f));
		// zombie_horse: same builder as skeleton_horse (ZombieHorse.java:44-47); adult 1.3964844 x 1.6 eyeHeight 1.52 (EntityTypes.java:1104).
		M.Add(TEXT("zombie_horse"), Row(0.9775391f, 1.12f, 1.064f, { FVector(0.0f, 0.945f, 0.0f) }, 1.12f));
		// zombie_villager: scalable(0.49, 0.98).withEyeHeight(0.67F).withAttachments(VEHICLE(0, 0.125, 0)) (ZombieVillager.java:78-80).
		M.Add(TEXT("zombie_villager"), Row(0.49f, 0.98f, 0.67f, { FVector(0.0f, 0.98f, 0.0f) }, 0.98f, true, 0.125f));
		// zombified_piglin: scalable(0.49, 0.98).withEyeHeight(0.78F).withAttachments(VEHICLE(0, 0.1875, 0)) (ZombifiedPiglin.java:49-51).
		M.Add(TEXT("zombified_piglin"), Row(0.49f, 0.98f, 0.78f, { FVector(0.0f, 0.98f, 0.0f) }, 0.98f, true, 0.1875f));
		M.Add(TEXT("glow_squid"), FMCBabyDims(M[TEXT("squid")])); // GlowSquid extends Squid (GlowSquid.java:26)
		M.Add(TEXT("frostbite"), FMCBabyDims(M[TEXT("zombie")])); // Frostbite extends RangedZombie extends Zombie
		return M;
	}();
	const FMCBabyDims* Found = Table.Find(Type);
	return Found;
}

// LivingEntity.getAgeScale (:542-544 baby 0.5) with the per-class overrides.
float MCBabyDims_AgeScale(const FString& T)
{
	if (T == TEXT("armadillo")) return 0.6f; // Armadillo.java:177-179
	if (T == TEXT("camel") || T == TEXT("camel_husk")) return 0.6f; // Camel.java:497-499
	if (T == TEXT("dolphin")) return 0.65f; // Dolphin.java:112-114
	if (T == TEXT("goat")) return 0.55f; // Goat.java:165-167
	if (T == TEXT("happy_ghast")) return 0.2375f; // HappyGhast.java:257-259
	if (T == TEXT("turtle")) return 0.3f; // Turtle.java:219-221
	return 0.5f;
}

bool MCEntity_IsBaby(const FMCEntityRecord& R, const FString& T)
{
	// Key 16 is the baby flag only for ageable mobs and zombies; on others it is something else (creeper swell, armor stand pose).
	static const TSet<FString> NoRow = { TEXT("bee"), TEXT("camel"), TEXT("camel_husk"), TEXT("sniffer"), TEXT("zombie_nautilus") };
	if (T == TEXT("armor_stand")) { const FMCMetaValue* F = R.Metadata.Find(MCKey::ArmorStand::DATA_CLIENT_FLAGS); return F && (F->IntVal & 1) != 0; }
	if (!MCBabyDims_Find(T) && !NoRow.Contains(T)) return false;
	const FMCMetaValue* M = R.Metadata.Find(T == TEXT("piglin") ? MCKey::Piglin::DATA_BABY_ID : MCKey::AgeableMob::DATA_BABY_ID);
	return M && M->IntVal != 0;
}

FVector2f MCEntity_Box(const FMCEntityRecord& R) { return MCEntity_Box(R, R.TypeName.StartsWith(TEXT("minecraft:")) ? R.TypeName.Mid(10) : R.TypeName); }

FVector2f MCEntity_Box(const FMCEntityRecord& R, const FString& T)
{
	// Interaction: Entity-level, getDimensions = scalable(synced FLOAT width, height, both default 1.0) (Interaction.java:29-30,50-51,187-194), no scale.
	if (T == TEXT("interaction"))
	{
		const FMCMetaValue* W = R.Metadata.Find(MCKey::Interaction::DATA_WIDTH_ID); const FMCMetaValue* H = R.Metadata.Find(MCKey::Interaction::DATA_HEIGHT_ID);
		return FVector2f(W && W->Floats.Num() > 0 ? W->Floats[0] : 1.0f, H && H->Floats.Num() > 0 ? H->Floats[0] : 1.0f);
	}
	// AreaEffectCloud: Entity-level getDimensions = scalable(radius * 2.0F, 0.5F), radius FLOAT key 8 default 3.0 (AreaEffectCloud.java:72,359-361).
	if (T == TEXT("area_effect_cloud"))
	{
		const FMCMetaValue* Rad = R.Metadata.Find(MCKey::AreaEffectCloud::DATA_RADIUS);
		return FVector2f((Rad && Rad->Floats.Num() > 0 ? Rad->Floats[0] : 3.0f) * 2.0f, 0.5f);
	}
	FVector2f Box = FMCGameplayData::Get().EntitySize(T) * R.Scale(); // LivingEntity.getDimensions(pose) = getDefaultDimensions(pose).scale(getScale()) (LivingEntity.java:3733-3739)
	int32 Pose = 0; if (const FMCMetaValue* P = R.Metadata.Find(MCKey::Entity::DATA_POSE)) Pose = P->IntVal; // Pose ordinals: STANDING 0, SLEEPING 2, LONG_JUMPING 6, SITTING 10, EMERGING 13, DIGGING 14 (Pose.java:10-27)
	if (Pose == 2) return FVector2f(0.2f, 0.2f); // SLEEPING -> SLEEPING_DIMENSIONS fixed(0.2, 0.2), no scale (LivingEntity.java:201,3734)
	const bool bBaby = MCEntity_IsBaby(R, T);
	if (bBaby) { if (const FMCBabyDims* D = MCBabyDims_Find(T)) Box = FVector2f(D->Width, D->Height) * R.Scale(); else Box *= MCBabyDims_AgeScale(T); } // getDefaultDimensions baby rows / getAgeScale
	// Camel: SITTING -> BABY_SITTING (0.95, 0.425) or ADULT_SITTING (1.7, 2.375 - 1.43 = 0.945) (Camel.java:82-85,160-164).
	if ((T == TEXT("camel") || T == TEXT("camel_husk")) && Pose == 10) Box = FVector2f(bBaby ? 0.95f : 1.7f, bBaby ? 0.425f : 0.945f) * R.Scale();
	// Goat: LONG_JUMPING -> dimensions.scale(0.7F) (Goat.java:59,252-255).
	if (T == TEXT("goat") && Pose == 6) Box *= 0.7f;
	// Warden: DIGGING or EMERGING -> fixed(width, 1.0) (Warden.java:165-167,517-520).
	if (T == TEXT("warden") && (Pose == 13 || Pose == 14)) Box.Y = 1.0f * R.Scale();
	// Sniffer: DIGGING state (5) -> DIGGING_DIMENSIONS (1.9, 1.75 - 0.4).scale(ageScale) (Sniffer.java:75-76,123-125,469).
	if (T == TEXT("sniffer")) { const FMCMetaValue* S = R.Metadata.Find(MCKey::Sniffer::DATA_STATE); if (S && S->IntVal == 5) return FVector2f(1.9f, 1.35f) * R.Scale() * (bBaby ? MCBabyDims_AgeScale(T) : 1.0f); }
	// Phantom: getDefaultDimensions.scale(1.0F + 0.15F * size), size INT key 16 default 0 (Phantom.java:47,80,192-196).
	if (T == TEXT("phantom")) { const FMCMetaValue* S = R.Metadata.Find(MCKey::Phantom::ID_SIZE); Box *= 1.0f + 0.15f * (S ? (float)S->IntVal : 0.0f); }
	// Pufferfish: .scale(puff state 0 -> 0.5F, 1 -> 0.7F, else 1.0F), state INT key 17 (Pufferfish.java:180-190).
	if (T == TEXT("pufferfish")) { const FMCMetaValue* S = R.Metadata.Find(MCKey::Pufferfish::PUFF_STATE); const int32 St = S ? S->IntVal : 0; Box *= St == 0 ? 0.5f : (St == 1 ? 0.7f : 1.0f); }
	// Salmon: .scale(variant boundingBoxScale SMALL 0 -> 0.5F, MEDIUM 1 -> 1.0F, LARGE 2 -> 1.5F), variant INT key 17 (Salmon.java:145-157).
	if (T == TEXT("salmon")) { const FMCMetaValue* S = R.Metadata.Find(MCKey::Salmon::DATA_TYPE); const int32 V = S ? S->IntVal : 1; Box *= V == 0 ? 0.5f : (V == 2 ? 1.5f : 1.0f); }
	// Shulker: attach face DOWN (0) and peeking -> scale(1.0F, 1.0F + currentPeekAmount), peek = raw BYTE key 17 * 0.01F (Shulker.java:221-234).
	if (T == TEXT("shulker")) { const FMCMetaValue* F = R.Metadata.Find(MCKey::Shulker::DATA_ATTACH_FACE_ID); const FMCMetaValue* Pk = R.Metadata.Find(MCKey::Shulker::DATA_PEEK_ID); const int32 Peek = Pk ? Pk->IntVal : 0; if ((!F || F->IntVal == 0) && Peek > 0) Box.Y *= 1.0f + (float)Peek * 0.01f; }
	// Slime, magma cube, sulfur cube: size INT key 18 multiplies the dimensions (AbstractCubeMob.java:262-264).
	if (T == TEXT("slime") || T == TEXT("magma_cube") || T == TEXT("sulfur_cube")) if (const FMCMetaValue* S = R.Metadata.Find(MCKey::AbstractCubeMob::ID_SIZE)) Box *= (float)S->IntVal;
	// Armor stand: marker (client flags bit 16) -> MARKER_DIMENSIONS fixed(0.0F, 0.0F) (ArmorStand.java:64,75,643-653).
	if (T == TEXT("armor_stand")) { const FMCMetaValue* F = R.Metadata.Find(MCKey::ArmorStand::DATA_CLIENT_FLAGS); if (F && (F->IntVal & 16) != 0) return FVector2f(0.0f, 0.0f); }
	return Box;
}

bool MCEntity_IsPickable(const FMCEntityRecord& R, const FString& T)
{
	// Armor stand: super.isPickable() && !isMarker(), marker = client flags bit 16 (ArmorStand.java:589-590,75).
	if (T == TEXT("armor_stand")) { const FMCMetaValue* F = R.Metadata.Find(MCKey::ArmorStand::DATA_CLIENT_FLAGS); return !F || (F->IntVal & 16) == 0; }
	// Not pickable: EnderDragon.java:745-747 false; every non-Living entity without an override (Entity.java:2067-2069 false),
	// including arrows and projectiles outside the REDIRECTABLE_PROJECTILE tag (Projectile.java:455-457, tag = fireball,
	// wind_charge, breeze_wind_charge only, EntityTypeTagsProvider.java:189).
	static const TSet<FString> NotPickable = {
		TEXT("ender_dragon"), TEXT("item"), TEXT("experience_orb"), TEXT("experience_bottle"), TEXT("arrow"), TEXT("spectral_arrow"),
		TEXT("trident"), TEXT("snowball"), TEXT("egg"), TEXT("ender_pearl"), TEXT("splash_potion"), TEXT("lingering_potion"),
		TEXT("fishing_bobber"), TEXT("firework_rocket"), TEXT("ice_ball"), TEXT("llama_spit"), TEXT("lightning_bolt"),
		TEXT("dragon_fireball"), TEXT("small_fireball"), TEXT("eye_of_ender"), TEXT("area_effect_cloud"), TEXT("evoker_fangs"),
		TEXT("marker"), TEXT("block_display"), TEXT("item_display"), TEXT("text_display"),
		TEXT("ominous_item_spawner")
	};
	if (NotPickable.Contains(T)) return false;
	// True: LivingEntity.isPickable (LivingEntity.java:3341-3343) covers the mobs and player (Player.java:1657-1658);
	// interaction (Interaction.java:88-90), end_crystal (EndCrystal.java:79-81), item frames and paintings (BlockAttachedEntity.java:62-64),
	// falling_block (FallingBlockEntity.java:136-138), tnt (PrimedTnt.java:89-91), boats and rafts (AbstractBoat.java:193-195),
	// minecarts (AbstractMinecart.java:251-253), shulker_bullet (ShulkerBullet.java:318-320) and the tagged projectiles.
	return true;
}

float MCEntity_PickRadius(const FString& T)
{
	// Projectile.getPickRadius: pickable projectiles 1.0F, otherwise the Entity base 0.0F (Projectile.java:460-462, Entity.java:2655-2657).
	return (T == TEXT("fireball") || T == TEXT("wind_charge") || T == TEXT("breeze_wind_charge")) ? 1.0f : 0.0f;
}

bool MCEntity_WorldBox(const FMCEntityRecord& R, FVector& Lo, FVector& Hi)
{
	const FString T = R.TypeName.Replace(TEXT("minecraft:"), TEXT(""));
	if (T == TEXT("shulker")) // Shulker.makeBoundingBox (:210-214), getProgressAabb (:263-278): one block that grows away from the wall it sits on
	{
		const FMCMetaValue* F = R.Metadata.Find(MCKey::Shulker::DATA_ATTACH_FACE_ID); const int32 Dir = FMath::Clamp(F ? F->IntVal : 0, 0, 5) ^ 1; const float Size = R.Scale();
		const double Grow = (0.5f - FMath::Sin((0.5f + MCSolids_ShulkerPeek(R.Eid)) * (float)UE_PI) * 0.5f) * Size; const FVector P = R.GetRenderPos();
		Lo = FVector(P.X - Size * 0.5, P.Y, P.Z - Size * 0.5); Hi = FVector(P.X + Size * 0.5, P.Y + Size, P.Z + Size * 0.5);
		const int32 Axis = Dir < 2 ? 1 : Dir < 4 ? 2 : 0; if (Dir & 1) Hi[Axis] += Grow; else Lo[Axis] -= Grow; return true;
	}
	if (T != TEXT("item_frame") && T != TEXT("glow_item_frame") && T != TEXT("painting")) return false;
	// Direction: metadata key 8 (DIRECTION serializer), ADD_ENTITY data fallback, 0 DOWN..5 EAST (MCHangingVisual.cpp:126, Direction.java:32-37).
	const FMCMetaValue* D = R.Metadata.Find(MCKey::HangingEntity::DATA_DIRECTION); const int32 Dir = D ? D->IntVal : R.ObjectData;
	if (Dir < 0 || Dir > 5) return false;
	static const FVector DirStep[6] = { { 0, -1, 0 }, { 0, 1, 0 }, { 0, 0, -1 }, { 0, 0, 1 }, { -1, 0, 0 }, { 1, 0, 0 } }; // Direction.java:32-37
	const FVector C = FVector(FMath::FloorToInt(R.Pos.X), FMath::FloorToInt(R.Pos.Y), FMath::FloorToInt(R.Pos.Z)) + 0.5 - DirStep[Dir] * 0.46875; // Vec3.atCenterOf(blockPos).relative(direction, -0.46875) (ItemFrame.java:106, Painting.java:151)
	const int32 Axis = Dir <= 1 ? 1 : (Dir <= 3 ? 2 : 0); // Direction.getAxis: DOWN/UP -> Y (1), NORTH/SOUTH -> Z (2), WEST/EAST -> X (0)
	if (T != TEXT("painting"))
	{
		// ItemFrame.createBoundingBox: width = height = framed map ? 1.0F : 0.75F, axis size 0.0625F, AABB.ofSize centred (ItemFrame.java:104-114).
		const FMCMetaValue* Item = R.Metadata.Find(MCKey::ItemFrame::DATA_ITEM);
		const float W = Item && Item->ItemCount > 0 && Item->MapId >= 0 ? 1.0f : 0.75f; // hasFramedMap: MAP_ID component (ItemFrame.java:257-259, MapId captured at MCEntityStore.cpp case 7)
		const FVector Sz(Axis == 0 ? 0.0625 : W, Axis == 1 ? 0.0625 : W, Axis == 2 ? 0.0625 : W);
		Lo = C - Sz * 0.5; Hi = C + Sz * 0.5; return true;
	}
	// Painting.calculateBoundingBox: variant size in blocks, even sizes shift 0.5 towards getCounterClockWise and up (Painting.java:149-166).
	const FMCMetaValue* V = R.Metadata.Find(MCKey::Painting::DATA_PAINTING_VARIANT_ID); int32 W = 1, H = 1; // default variant 1 x 1 (MCHangingVisual.cpp:129-130)
	if (const FMCFlatPaintingVariant* Row = MCPainting_FindVariant(MCEntity_RegistryName(TEXT("minecraft:painting_variant"), V ? V->IntVal : 0).Replace(TEXT("minecraft:"), TEXT("")))) { W = Row->Width; H = Row->Height; }
	const FVector S = DirStep[Dir], Left(S.Z, 0, -S.X); // getCounterClockWise: SOUTH -> EAST, WEST -> SOUTH (Painting.java:155, MCHangingVisual.cpp:131)
	const FVector P = C + Left * (W % 2 ? 0.0 : 0.5) + FVector(0, H % 2 ? 0.0 : 0.5, 0); // horizontalOffset/verticalOffset :153-156,164-166
	const FVector Sz(Axis == 0 ? 0.0625 : (float)W, (float)H, Axis == 2 ? 0.0625 : (float)W); // xSize/ySize/zSize :157-160
	Lo = P - Sz * 0.5; Hi = P + Sz * 0.5; return true;
}
