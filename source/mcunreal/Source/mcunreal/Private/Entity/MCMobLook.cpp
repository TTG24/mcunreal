// Which picture and which shape a creature has: by its variant, its age, its mood; and what lies over the body, like wool, eyes and the clothes of villagers.
#include "Entity/MCEntityKeys.generated.h"
#include "Entity/MCEntityRender.h"
#include "Entity/MCMobTraits.h"
#include "Entity/MCModelDraw.h"
#include "Gui/MCGuiOps.h"
#include "Net/MCMods.h"
#include "Net/MCRegistryData.h"
#include "World/MCEnvironment.h"

FString MCEntity_RegistryName(const TCHAR* Registry, int32 Id);
namespace
{
const TCHAR* Baby_(bool b) { return b ? TEXT("_baby") : TEXT(""); } void Take(FString& T, const FString& Name) { if (MCMob_TextureExists(Name)) T = Name; } FString Word(const TCHAR* Words, int32 I) { TArray<FString> A; FString(Words).ParseIntoArray(A, TEXT(" ")); return A.IsValidIndex(I) ? A[I] : FString(); }
FString IdOf(const TCHAR* Registry, const FMCMetaValue* V) { return V ? MCEntity_RegistryName(*(FString(TEXT("minecraft:")) + Registry), V->IntVal).Replace(TEXT("minecraft:"), TEXT("")) : FString(); }

struct FByName { const TCHAR *Type, *Registry; int32 Key; const TCHAR* Before; }; // the server sends a list of these variants: with their pictures, or by a name that ours has
const FByName Named[] = { { TEXT("pig"), TEXT("pig_variant"), MCKey::Pig::DATA_VARIANT_ID, TEXT("pig/pig_") }, { TEXT("cow"), TEXT("cow_variant"), MCKey::Cow::DATA_VARIANT_ID, TEXT("cow/cow_") }, { TEXT("chicken"), TEXT("chicken_variant"), MCKey::Chicken::DATA_VARIANT_ID, TEXT("chicken/chicken_") },
	{ TEXT("cat"), TEXT("cat_variant"), MCKey::Cat::DATA_VARIANT_ID, TEXT("cat/cat_") }, { TEXT("frog"), TEXT("frog_variant"), MCKey::Frog::DATA_VARIANT_ID, TEXT("frog/frog_") }, { TEXT("zombie_nautilus"), TEXT("zombie_nautilus_variant"), MCKey::ZombieNautilus::DATA_VARIANT_ID, nullptr } };
struct FByNumber { const TCHAR* Type; int32 Key, Mask; const TCHAR *Before, *Names; }; // "-": the plain picture of the kind
const FByNumber Numbered[] = {
	{ TEXT("axolotl"), MCKey::Axolotl::DATA_VARIANT, -1, TEXT("axolotl/axolotl"), TEXT("lucy wild gold cyan blue") }, { TEXT("horse"), MCKey::Horse::DATA_ID_TYPE_VARIANT, 255, TEXT("horse/horse"), TEXT("white creamy chestnut brown black gray darkbrown") }, { TEXT("llama"), MCKey::Llama::DATA_VARIANT_ID, -1, TEXT("llama/llama"), TEXT("creamy white brown gray") },
	{ TEXT("trader_llama"), MCKey::Llama::DATA_VARIANT_ID, -1, TEXT("llama/llama"), TEXT("creamy white brown gray") }, { TEXT("parrot"), MCKey::Parrot::DATA_VARIANT_ID, -1, TEXT("parrot/parrot"), TEXT("red_blue blue green yellow_blue grey") }, { TEXT("mooshroom"), MCKey::MushroomCow::DATA_TYPE, -1, TEXT("cow/mooshroom"), TEXT("red brown") },
	{ TEXT("copper_golem"), MCKey::CopperGolem::DATA_WEATHER_STATE, 3, TEXT("copper_golem/copper_golem"), TEXT("- exposed weathered oxidized") }, { TEXT("rabbit"), MCKey::Rabbit::DATA_TYPE_ID, -1, TEXT("rabbit/rabbit"), TEXT("brown white black white_splotched gold salt") } };
const TCHAR* const Colors = TEXT("white orange magenta light_blue yellow lime pink gray light_gray cyan purple blue brown green red black");
template <class T> const T* RowOf(TArrayView<const T> Rows, const FString& Type) { for (const T& R : Rows) if (Type == R.Type) return &R; return nullptr; }

FColor WoolOf(int32 Dye) { const FColor C = GMCDye[Dye & 15]; auto Dim = [](uint8 V) { return (uint8)(V * 0.75f); }; return Dye ? FColor(Dim(C.R), Dim(C.G), Dim(C.B)) : FColor(230, 230, 230); }
FColor Rainbow(float Age) { const int32 Ticks = FMath::FloorToInt32(Age), Step = Ticks / 25; const float Part = (Ticks % 25 + Age - Ticks) / 25; const FColor A = WoolOf(Step % 16), B = WoolOf((Step + 1) % 16); auto Mix = [Part](uint8 X, uint8 Y) { return (uint8)(X + FMath::FloorToInt32(Part * (Y - X))); }; return FColor(Mix(A.R, B.R), Mix(A.G, B.G), Mix(A.B, B.B)); } // through all colours, one in 25 ticks
void Hide(mcm::ModelPart& P) { P.visible = false; for (mcm::ModelPart& Q : P.Kids()) Hide(Q); }
}

bool FMCLivingVisual::Angry(int32 Key) const { return MCMob_Long(Rec, Key) > FMath::Max<int64>(0, FMCEnvironment::Get().GetGameTime()); }

FString FMCLivingVisual::Skin(const mcm::RenderState& S) const { return Rec.Mod ? MCMods_Skin(*Rec.Mod, UsualSkin(S), S.isBaby) : UsualSkin(S); }
FString FMCLivingVisual::UsualSkin(const mcm::RenderState& S) const
{
	const bool b = S.isBaby; const FString& K = Type; FString T = b ? Look->BabyTexture : Look->Texture; auto Named_ = [&](const TCHAR* Name) { const FMCMetaValue* V = Rec.Metadata.Find(MCKey::Entity::DATA_CUSTOM_NAME); return V && V->Rich && MCTextString(*V->Rich) == Name; }; auto Young = [&](const FString& Name) { Take(T, Name + Baby_(b)); };
	if (Is(MCTrait::Person)) return PlayerSkin.Body.StartsWith(TEXT("mob/")) ? PlayerSkin.Body.Mid(4) : PlayerSkin.Body;
	if (const FByName* N = RowOf<FByName>(Named, K))
	{
		const FMCMetaValue* V = Rec.Metadata.Find(N->Key); const FNbtTag* Data = V ? MCReg_At(N->Registry, V->IntVal) : nullptr; if (FString File = MCReg_Str(Data, b ? TEXT("baby_asset_id") : TEXT("asset_id")); !File.IsEmpty() || !(File = MCReg_Str(Data, TEXT("asset_id"))).IsEmpty()) return MCReg_EntityTexture(File); // not every kind has young ones of its own
		const FString Id = IdOf(N->Registry, V); if (!N->Before) { if (Id == TEXT("warm")) Take(T, TEXT("nautilus/zombie_nautilus_coral")); } else if (!Id.IsEmpty()) Young(N->Before + Id); else if (!V && K == TEXT("cat")) Young(TEXT("cat/cat_black")); return T;
	}
	if (K == TEXT("rabbit") && (Named_(TEXT("Toast")) || Int(MCKey::Rabbit::DATA_TYPE_ID) == 99)) { Young(Named_(TEXT("Toast")) ? TEXT("rabbit/rabbit_toast") : TEXT("rabbit/rabbit_caerbannog")); return T; }
	if (const FByNumber* N = RowOf<FByNumber>(Numbered, K)) { if (const FString W = Word(N->Names, Int(N->Key) & N->Mask); !W.IsEmpty()) Young(W == TEXT("-") ? FString(N->Before) : FString(N->Before) + TEXT("_") + W); return T; }
	if (K == TEXT("wolf"))
	{
		const FMCMetaValue* V = Rec.Metadata.Find(MCKey::Wolf::DATA_VARIANT_ID); const TCHAR* Mood = Int(MCKey::TamableAnimal::DATA_FLAGS_ID) & 4 ? TEXT("tame") : Angry(MCKey::Wolf::DATA_ANGER_END_TIME) ? TEXT("angry") : TEXT("wild"); if (const FString File = MCReg_Str(MCReg_Get(V ? MCReg_At(TEXT("wolf_variant"), V->IntVal) : nullptr, b ? TEXT("baby_assets") : TEXT("assets")), Mood); !File.IsEmpty()) return MCReg_EntityTexture(File);
		FString Name = TEXT("wolf/wolf"); if (const FString Id = IdOf(TEXT("wolf_variant"), V); !Id.IsEmpty() && Id != TEXT("pale")) Name += TEXT("_") + Id; if (Mood[0] != 'w') Name += FString(TEXT("_")) + Mood; Young(Name);
	}
	else if (K == TEXT("fox")) Young(FString(TEXT("fox/fox")) + (Int(MCKey::Fox::DATA_TYPE_ID) > 0 ? TEXT("_snow") : TEXT("")) + (S.isSleeping ? TEXT("_sleep") : TEXT("")));
	else if (K == TEXT("bee")) Young(FString(TEXT("bee/bee")) + (S.isAngry ? TEXT("_angry") : TEXT("")) + (S.hasNectar ? TEXT("_nectar") : TEXT("")));
	else if (K == TEXT("panda")) { if (const FString W = Word(TEXT("- lazy worried playful brown weak aggressive"), FMath::Clamp(Int(MCKey::Panda::MAIN_GENE_ID), 0, 6)); W == TEXT("-")) Young(TEXT("panda/panda")); else Take(T, b ? TEXT("panda/") + W + TEXT("_panda_baby") : TEXT("panda/panda_") + W); }
	else if (K == TEXT("shulker")) { if (const FString W = Word(Colors, Int(MCKey::Shulker::DATA_COLOR_ID, 16)); !W.IsEmpty()) T = TEXT("shulker/shulker_") + W; }
	else if (K == TEXT("ghast") && S.isCharging) T = TEXT("ghast/ghast_shooting"); else if (K == TEXT("vex") && S.isCharging) Take(T, TEXT("illager/vex_charging")); else if (K == TEXT("strider") && S.isSuffocating) Young(TEXT("strider/strider_cold"));
	else if (K == TEXT("tropical_fish")) Take(T, Int(MCKey::TropicalFish::DATA_ID_TYPE_VARIANT) & 0xFF00 ? TEXT("fish/tropical_b") : TEXT("fish/tropical_a")); else if (K == TEXT("wither")) { if (const int32 Left = FMath::FloorToInt32(S.invulnerableTicks); Left > 80 || (Left > 0 && Left / 5 % 2 == 0)) Take(T, TEXT("wither/wither_invulnerable")); } // it blinks before it wakes
	return T;
}

mcm::Model* FMCLivingVisual::Shape(bool bBaby)
{
	mcm::Model* Own = bBaby ? Baby.get() : Adult.get(); auto Climate = [this](const FByName& N) { const FMCMetaValue* V = Rec.Metadata.Find(N.Key); const FNbtTag* Data = V ? MCReg_At(N.Registry, V->IntVal) : nullptr; return Data ? MCReg_Str(Data, TEXT("model")) : IdOf(N.Registry, V); };
	if (Type == TEXT("cow")) { const FString C = Climate(Named[1]); return C == TEXT("warm") || C == TEXT("cold") ? Extra("CowModel", C + TEXT("_cow") + Baby_(bBaby) + TEXT("#main")) : Own; }
	if (Type == TEXT("pig")) return !bBaby && Climate(Named[0]) == TEXT("cold") ? Extra("ColdPigModel", TEXT("cold_pig#main")) : Own; if (Type == TEXT("chicken")) return !bBaby && Climate(Named[2]) == TEXT("cold") ? Extra("ColdChickenModel", TEXT("cold_chicken#main")) : Own; if (Type == TEXT("zombie_nautilus")) return Climate(Named[5]) == TEXT("warm") ? Extra("ZombieNautilusCoralModel", TEXT("zombie_nautilus_coral#main")) : Own;
	if (Type == TEXT("salmon")) { const int32 Size = Int(MCKey::Salmon::DATA_TYPE, 1); return Size == 0 ? Extra("SalmonModel", TEXT("salmon_small#main")) : Size == 2 ? Extra("SalmonModel", TEXT("salmon_large#main")) : Own; }
	if (Type == TEXT("pufferfish")) { const int32 Size = Int(MCKey::Pufferfish::PUFF_STATE); return Size == 0 ? Extra("PufferfishSmallModel", TEXT("pufferfish_small#main")) : Size == 1 ? Extra("PufferfishMidModel", TEXT("pufferfish_medium#main")) : Own; }
	return Type == TEXT("tropical_fish") && Int(MCKey::TropicalFish::DATA_ID_TYPE_VARIANT) & 0xFF00 ? Extra("TropicalFishLargeModel", TEXT("tropical_fish_large#main")) : Own;
}

void FMCLivingVisual::Layers(const mcm::RenderState& S, TArray<FLayer>& Out)
{
	const bool b = S.isBaby; mcm::Model* Own = Shape(b); struct FOver { const TCHAR* Type; const char *Kind, *Layer; const TCHAR* Texture; const char *BabyKind, *BabyLayer; const TCHAR* BabyTexture; bool bClear; }; // no model: eyes that glow, on the body itself
	static const FOver Over[] = {
		{ TEXT("spider"), nullptr, nullptr, TEXT("spider/spider_eyes") }, { TEXT("cave_spider"), nullptr, nullptr, TEXT("spider/spider_eyes") }, { TEXT("enderman"), nullptr, nullptr, TEXT("enderman/enderman_eyes") }, { TEXT("phantom"), nullptr, nullptr, TEXT("phantom/phantom_eyes") }, { TEXT("slime"), "SlimeModel", "slime#outer", TEXT("slime/slime"), nullptr, nullptr, nullptr, true },
		{ TEXT("drowned"), "DrownedModel", "drowned#outer", TEXT("zombie/drowned_outer_layer"), "BabyDrownedModel", "drowned_baby#outer", TEXT("zombie/drowned_outer_layer_baby") }, { TEXT("stray"), "SkeletonModel", "stray#outer", TEXT("skeleton/stray_overlay") }, { TEXT("bogged"), "SkeletonModel", "bogged#outer", TEXT("skeleton/bogged_overlay") }, { TEXT("frostbite"), "FrostbiteModel", "frostbite#outer", TEXT("zombie/frostbite_outer_layer") } };
	if (const FOver* O = RowOf<FOver>(Over, Type)) { if (!O->Kind) Out.Add({ Own, O->Texture, FColor::White, false, true }); else if (!b) Out.Add({ Extra(O->Kind, FString(O->Layer)), O->Texture, FColor::White, O->bClear }); else if (O->BabyKind) Out.Add({ Extra(O->BabyKind, FString(O->BabyLayer)), O->BabyTexture }); return; }
	if (Type == TEXT("cat") && S.collarColor >= 0) { Out.Add({ b ? Extra("BabyCatModel", TEXT("cat_baby#collar")) : Extra("AdultCatModel", TEXT("cat#collar")), FString(TEXT("cat/cat_collar")) + Baby_(b), GMCDye[S.collarColor & 15] }); return; }
	if (Type == TEXT("sheep"))
	{
		const FMCMetaValue* Name = Rec.Metadata.Find(MCKey::Entity::DATA_CUSTOM_NAME); const bool bAll = Name && Name->Rich && MCTextString(*Name->Rich) == TEXT("jeb_"); const FColor Wool = bAll ? Rainbow(S.ageInTicks) : WoolOf(S.woolColor); if (!b && !S.isInvisible && (bAll || S.woolColor)) Out.Add({ Extra("SheepFurModel", TEXT("sheep#wool_undercoat")), TEXT("sheep/sheep_wool_undercoat"), Wool });
		if (!S.isSheared) Out.Add({ b ? Extra("BabySheepModel", TEXT("sheep_baby#wool")) : Extra("SheepFurModel", TEXT("sheep#wool")), FString(TEXT("sheep/sheep_wool")) + Baby_(b), Wool }); return;
	}
	const bool bVillager = Type == TEXT("villager"); if (!bVillager && Type != TEXT("zombie_villager")) return; // clothes of the land, then of the job, then a badge for its level
	struct FJob { const TCHAR* Name; uint8 Hat; }; static const FJob Jobs[] = { { TEXT("none"), 0 }, { TEXT("armorer"), 0 }, { TEXT("butcher"), 1 }, { TEXT("cartographer"), 0 }, { TEXT("cleric"), 0 }, { TEXT("farmer"), 2 }, { TEXT("fisherman"), 2 }, { TEXT("fletcher"), 2 }, { TEXT("leatherworker"), 0 }, { TEXT("librarian"), 2 }, { TEXT("mason"), 0 }, { TEXT("nitwit"), 0 }, { TEXT("shepherd"), 2 }, { TEXT("toolsmith"), 0 }, { TEXT("weaponsmith"), 0 } }; // Hat: 2 covers the head, 1 only its rim
	const FMCMetaValue* V = Rec.Metadata.Find(bVillager ? MCKey::Villager::DATA_VILLAGER_DATA : MCKey::ZombieVillager::DATA_VILLAGER_DATA); const bool bTold = V && V->IntArr.Num() == 3; const int32 Land = bTold ? FMath::Clamp(V->IntArr[0], 0, 6) : 2, Job = bTold ? V->IntArr[1] : 0, Level = bTold ? FMath::Clamp(V->IntArr[2], 1, 5) : 1; const bool bJob = Job > 0 && Job < UE_ARRAY_COUNT(Jobs);
	const uint8 Hat = bJob ? Jobs[Job].Hat : 0; const bool bLandHat = bVillager && (Land == 0 || Land == 4), bBare = Hat == 2 || (Hat == 1 && bLandHat); mcm::Model* Clothes = Own; if (bBare) { Clothes = Extra(b ? Look->BabyModel : Look->Model, FString(b ? Look->BabyLayer : Look->Layer)); if (mcm::ModelPart* H = Clothes && Clothes->root ? Clothes->root->Below("head") : nullptr) Hide(*H); }
	auto Wear = [&](mcm::Model* M, const FString& File) { if (const FString T = Type + TEXT("/") + File; MCMob_TextureExists(T)) Out.Add({ M, T }); }; Wear(Clothes, (b ? TEXT("baby/") : TEXT("type/")) + Word(TEXT("desert jungle plains savanna snow swamp taiga"), Land)); if (b || !bJob) return; constexpr int32 Nitwit = 11; Wear(Own, FString(TEXT("profession/")) + Jobs[Job].Name); if (Job != Nitwit) Wear(Own, TEXT("profession_level/") + Word(TEXT("stone iron gold emerald diamond"), Level - 1));
}
