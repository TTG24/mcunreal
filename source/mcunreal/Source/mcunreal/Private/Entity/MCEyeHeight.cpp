#include "Entity/MCEyeHeight.h"
#include "Entity/MCBabyDims.h"
#include "Entity/MCEntityKeys.generated.h"
#include "Entity/MCEntityStore.h"
#include "Player/MCActions.h"

namespace
{
constexpr float Usual = 0.85f; // eyes sit at this share of the height, except for the ones listed here
const TMap<FString, float>& Eyes()
{
	static const TMap<FString, float> All = []
	{
		const TPair<float, const TCHAR*> Rows[] = {
			{ 0, TEXT("wind_charge breeze_wind_charge item_frame glow_item_frame") }, { 0.0625f, TEXT("leash_knot") }, { 0.13f, TEXT("arrow spectral_arrow trident silverfish endermite") }, { 0.15f, TEXT("tnt") }, { 0.175f, TEXT("phantom sulfur_cube") }, { 0.195f, TEXT("cod tadpole") }, { 0.26f, TEXT("armadillo salmon tropical_fish") }, { 0.2751f, TEXT("axolotl nautilus zombie_nautilus") },
			{ 0.3f, TEXT("bee dolphin") }, { 0.325f, TEXT("slime magma_cube") }, { 0.35f, TEXT("cat") }, { 0.36f, TEXT("allay") }, { 0.4f, TEXT("fox squid glow_squid") }, { 0.425f, TEXT("guardian") }, { 0.45f, TEXT("bat cave_spider") }, { 0.455f, TEXT("pufferfish") }, { 0.5f, TEXT("shulker") }, { 0.51875f, TEXT("vex") }, { 0.54f, TEXT("parrot") }, { 0.59f, TEXT("rabbit") }, { 0.644f, TEXT("chicken") }, { 0.65f, TEXT("spider") }, { 0.68f, TEXT("wolf") },
			{ 0.8125f, TEXT("copper_golem") }, { 0.99875f, TEXT("elder_guardian") }, { 1.05f, TEXT("sniffer") }, { 1.235f, TEXT("sheep") }, { 1.3f, TEXT("cow mooshroom") }, { 1.3452f, TEXT("breeze") }, { 1.425f, TEXT("donkey") }, { 1.52f, TEXT("horse mule skeleton_horse zombie_horse") }, { 1.62f, TEXT("player mannequin villager wandering_trader witch") }, { 1.7f, TEXT("snow_golem") },
			{ 1.74f, TEXT("zombie zombie_villager husk drowned frostbite skeleton stray bogged parched") }, { 1.7765f, TEXT("llama trader_llama") }, { 1.7775f, TEXT("armor_stand") }, { 1.79f, TEXT("piglin piglin_brute zombified_piglin") }, { 2.1f, TEXT("wither_skeleton") }, { 2.275f, TEXT("camel camel_husk") }, { 2.3f, TEXT("creaking") }, { 2.55f, TEXT("enderman") }, { 2.6f, TEXT("ghast happy_ghast") }, { 10.44f, TEXT("giant") } };
		TMap<FString, float> M; for (const auto& R : Rows) { TArray<FString> Names; FString(R.Value).ParseIntoArray(Names, TEXT(" ")); for (const FString& N : Names) M.Add(N, R.Key); } return M;
	}();
	return All;
}
FString Short(const FString& Name) { FString S = Name; S.RemoveFromStart(TEXT("minecraft:")); return S; }
float Grown(const FString& Type) { return FMCGameplayData::Get().EntitySize(TEXT("minecraft:") + Type).Y; }
float EyeOf(const FString& Type) { if (const float* E = Eyes().Find(Type)) return *E; return Grown(Type) * (Type.EndsWith(TEXT("boat")) || Type.EndsWith(TEXT("raft")) ? 1.0f : Usual); }
}

float MCEntity_TypeEyeHeight(const FString& TypeName) { return EyeOf(Short(TypeName)); }
float MCEntity_EyeHeight(const FMCEntityRecord& E)
{
	const FString Type = Short(E.TypeName); const FMCMetaValue* V = E.Metadata.Find(MCKey::Entity::DATA_POSE); const int32 Pose = V ? V->IntVal : 0; const float Size = E.Scale(); constexpr int32 Asleep = 2, Crouching = 5, Dying = 7, Sitting = 10, Emerging = 13, Digging = 14;
	if (Pose == Asleep) return 0.2f;
	if (Type == TEXT("player") || Type == TEXT("mannequin")) return Pose == Dying ? 1.62f : Size * (Pose == Crouching ? 1.27f : Pose == 1 || Pose == 3 || Pose == 4 ? 0.4f : 1.62f); // lying flat: gliding, swimming, spinning
	const bool bBaby = MCEntity_IsBaby(E, Type); if (Pose == Sitting && Type.StartsWith(TEXT("camel"))) return Size * (bBaby ? 0.41f : 0.845f); if ((Pose == Emerging || Pose == Digging) && Type == TEXT("warden")) return 0.85f;
	if (Type == TEXT("sniffer")) if (const FMCMetaValue* S = E.Metadata.Find(MCKey::Sniffer::DATA_STATE); S && S->IntVal == 5) return 0.81f * Size * (bBaby ? MCBabyDims_AgeScale(Type) : 1);
	const FMCBabyDims* Own = bBaby ? MCBabyDims_Find(Type) : nullptr; const bool bOwn = Own && Own->Height > 0; const float High = bOwn ? Own->Height : Grown(Type), Now = MCEntity_Box(E).Y; return High > 0 ? Now * (bOwn ? Own->EyeHeight : EyeOf(Type)) / High : Now * Usual; // the eyes move with the height
}
