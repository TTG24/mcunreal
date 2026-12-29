#include "Entity/MCAnimalGear.h"
#include "Entity/MCArmorLooks.h"
#include "Entity/MCEntityKeys.generated.h"
#include "Entity/MCVisualCtx.h"

namespace
{
constexpr int32 OnBody = 6, OnBack = 7; constexpr double Skin = 0.0015; // slots; how far one skin lies above the next
struct FAnimal { const FMCGearCtx& C; const FMCEntityRecord& R; FMCItemMeshes& Out; int32 Int(int32 Key, int32 Otherwise = 0) const { const FMCMetaValue* V = R.Metadata.Find(Key); return V ? V->IntVal : Otherwise; } };
FString AssetOf(const FMCEquipItem& E) { if (E.IsEmpty()) return FString(); const FString N = MCItemModels::NameOf(E.ItemId); return N.EndsWith(TEXT("_carpet")) || N.EndsWith(TEXT("_harness")) ? N : MCArmor_AssetOfItem(N); }
mcm::Model* Dress(const FAnimal& A, const FString& Asset, const TCHAR* Sort, const char* Kind, const char* Layer, const mcm::RenderState& S, int32 Dye = -1, double Lift = 0) // Lift: what lies below it already
{
	mcm::Model* M = Asset.IsEmpty() ? nullptr : A.C.Model(Kind, Layer); if (!M) return nullptr; M->Animate(S); TArray<FMCArmorLayer> Layers; MCArmor_Layers(Asset, Sort, Dye, Layers); for (const FMCArmorLayer& L : Layers) { Lift += Skin; if (L.Tint.A) MCVis_Part(*M->root, A.C.Pose, TEXT("mob/") + L.Texture, L.bTranslucent, A.C.Light, A.Out, L.Tint, A.C.Overlay, Lift); } return M;
}
int32 DyeOf(const FMCEquipItem& E) { return E.Dye == -1 ? -1 : (int32)(E.Dye | 0xFF000000); }
void Paint(const FAnimal& A, const FString& Picture, bool bSoft = false, FColor Tint = FColor::White) { if (A.C.Body && !A.C.S.isInvisible) MCVis_Part(*A.C.Body->root, A.C.Pose, Picture, bSoft, A.C.Light, A.Out, Tint, A.C.Overlay, Skin); } // straight on its fur

struct FPiece { int32 Slot; const TCHAR* Sort; const char *Kind, *Layer, *BabyLayer = nullptr; }; // BabyLayer: null: the young wear none
const TMap<FString, TArray<FPiece>>& Pieces()
{
	static const TMap<FString, TArray<FPiece>> All = { { TEXT("horse"), { { OnBody, TEXT("horse_body"), "HorseModel", "horse_armor#main" }, { OnBack, TEXT("horse_saddle"), "EquineSaddleModel", "horse#saddle" } } }, { TEXT("skeleton_horse"), { { OnBody, TEXT("horse_body"), "HorseModel", "undead_horse_armor#main" }, { OnBack, TEXT("skeleton_horse_saddle"), "EquineSaddleModel", "skeleton_horse#saddle" } } },
		{ TEXT("zombie_horse"), { { OnBody, TEXT("horse_body"), "HorseModel", "undead_horse_armor#main" }, { OnBack, TEXT("zombie_horse_saddle"), "EquineSaddleModel", "zombie_horse#saddle" } } }, { TEXT("donkey"), { { OnBack, TEXT("donkey_saddle"), "EquineSaddleModel", "donkey#saddle" } } }, { TEXT("mule"), { { OnBack, TEXT("mule_saddle"), "EquineSaddleModel", "mule#saddle" } } },
		{ TEXT("camel"), { { OnBack, TEXT("camel_saddle"), "CamelSaddleModel", "camel#saddle" } } }, { TEXT("camel_husk"), { { OnBack, TEXT("camel_husk_saddle"), "CamelSaddleModel", "camel_husk#saddle" } } }, { TEXT("pig"), { { OnBack, TEXT("pig_saddle"), "PigModel", "pig#saddle" } } }, { TEXT("strider"), { { OnBack, TEXT("strider_saddle"), "AdultStriderModel", "strider#saddle" } } },
		{ TEXT("nautilus"), { { OnBody, TEXT("nautilus_body"), "NautilusArmorModel", "nautilus_armor#main" }, { OnBack, TEXT("nautilus_saddle"), "NautilusSaddleModel", "nautilus#saddle" } } }, { TEXT("zombie_nautilus"), { { OnBody, TEXT("nautilus_body"), "NautilusArmorModel", "nautilus_armor#main" }, { OnBack, TEXT("nautilus_saddle"), "NautilusSaddleModel", "nautilus#saddle" } } },
		{ TEXT("happy_ghast"), { { OnBody, TEXT("happy_ghast_body"), "HappyGhastHarnessModel", "happy_ghast_harness#main", "happy_ghast_baby_harness#main" } } } };
	return All;
}
void Markings(const FAnimal& A) { static const TCHAR* Of[] = { nullptr, TEXT("white"), TEXT("whitefield"), TEXT("whitedots"), TEXT("blackdots") }; if (const TCHAR* M = Of[(A.Int(MCKey::Horse::DATA_ID_TYPE_VARIANT) >> 8 & 255) % 5]) Paint(A, FString::Printf(TEXT("mob/horse/horse_markings_%s%s"), M, A.C.S.isBaby ? TEXT("_baby") : TEXT("")), true); }
void Wolf(const FAnimal& A)
{
	const FMCEquipItem& E = A.R.Equip[OnBody]; static const TCHAR* Cracks[] = { TEXT("low"), TEXT("medium"), TEXT("high") }; const int32 Worn = A.C.S.crackiness; if (!A.C.S.isBaby) if (mcm::Model* M = Dress(A, AssetOf(E), TEXT("wolf_body"), "AdultWolfModel", "wolf_armor#main", A.C.S, DyeOf(E)); M && Worn >= 1 && Worn <= 3) MCVis_Part(*M->root, A.C.Pose, FString(TEXT("mob/wolf/wolf_armor_crackiness_")) + Cracks[Worn - 1], false, A.C.Light, A.Out, FColor::White, A.C.Overlay, 3 * Skin);
	constexpr int32 Red = 14; if (A.Int(MCKey::TamableAnimal::DATA_FLAGS_ID) & 4) { const int32 Dye = A.Int(MCKey::Wolf::DATA_COLLAR_COLOR, Red); Paint(A, A.C.S.isBaby ? TEXT("mob/wolf/wolf_collar_baby") : TEXT("mob/wolf/wolf_collar"), false, GMCDye[Dye >= 0 && Dye < 16 ? Dye : 0]); } // a tame one has a collar
}
void Llama(const FAnimal& A)
{
	const bool bBaby = A.C.S.isBaby; mcm::RenderState S = A.C.S; S.hasChest = !bBaby && A.Int(MCKey::AbstractChestedHorse::DATA_ID_CHEST); const FMCEquipItem& E = A.R.Equip[OnBody]; if (!E.IsEmpty() && !bBaby) { Dress(A, AssetOf(E), TEXT("llama_body"), "LlamaModel", "llama#decor", S, DyeOf(E)); return; }
	if (A.C.Type == TEXT("trader_llama")) Dress(A, bBaby ? TEXT("trader_llama_baby") : TEXT("trader_llama"), TEXT("llama_body"), bBaby ? "BabyLlamaModel" : "LlamaModel", bBaby ? "llama_baby#decor" : "llama#decor", S); // its own blanket under nothing else
}
}

void MCGear_Animal(const FMCGearCtx& C, const FMCEntityRecord& R, FMCItemMeshes& Out)
{
	const FAnimal A{ C, R, Out }; if (C.Type == TEXT("wolf")) { Wolf(A); return; } if (C.Type.EndsWith(TEXT("llama"))) { Llama(A); return; } if (C.Type == TEXT("horse")) Markings(A);
	if (const TArray<FPiece>* All = Pieces().Find(C.Type)) for (const FPiece& P : *All) if (const char* Layer = C.S.isBaby ? P.BabyLayer : P.Layer) Dress(A, AssetOf(R.Equip[P.Slot]), P.Sort, P.Kind, Layer, C.S, DyeOf(R.Equip[P.Slot]), P.Slot == OnBack ? 3 * Skin : 0); // a saddle has faces where the armour has them: at one height its holes would show black
	if (C.Type == TEXT("happy_ghast") && A.Int(MCKey::HappyGhast::IS_LEASH_HOLDER) && !R.Equip[OnBody].IsEmpty() && MCItemModels::NameOf(R.Equip[OnBody].ItemId).EndsWith(TEXT("_harness"))) if (mcm::Model* M = C.Model("HappyGhastModel", C.S.isBaby ? "happy_ghast_baby_ropes#main" : "happy_ghast_ropes#main")) { M->Animate(C.S); MCVis_Part(*M->root, C.Pose, TEXT("mob/ghast/happy_ghast_ropes"), false, C.Light, Out, FColor::White, C.Overlay); }
}
