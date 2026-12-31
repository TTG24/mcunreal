#include "Entity/MCBabyDims.h"
#include "Net/MCMods.h"
#include "Entity/MCEntityKeys.generated.h"
#include "Entity/MCHangingVisual.h"
#include "Entity/MCMobMemory.h"
#include "Player/MCActions.h"
#include "Player/MCSolids.h"

FString MCEntity_RegistryName(const TCHAR* Registry, int32 Id);
namespace
{
struct FYoung { const TCHAR* Names; float Wide, High, Eye, Seat, Back = 0, Held = 0; }; // Seat: how high a rider sits, Back: how far from the middle; Held: how far it is lifted when it rides
const FYoung Young[] = {
	{ TEXT("armor_stand"), 0.25f, 0.9875f, 0.9875f, 0.9875f }, { TEXT("armadillo"), 0.42f, 0.39f, 0.21875f, 0.39f }, { TEXT("axolotl"), 0.375f, 0.21f, 0.09375f, 0.1875f }, { TEXT("cat ocelot"), 0.3f, 0.35f, 0.34375f, 0.3125f }, { TEXT("chicken"), 0.3f, 0.4f, 0.28125f, 0.375f }, { TEXT("cow mooshroom"), 0.45f, 0.7f, 0.69f, 0.75f },
	{ TEXT("donkey"), 0.6982422f, 0.75f, 0.7125f, 0.765625f, -0.15625f }, { TEXT("mule"), 0.6982422f, 0.8f, 0.76f, 0.815625f, -0.15625f }, { TEXT("horse"), 0.9775391f, 1.12f, 1.064f, 1.0325f }, { TEXT("skeleton_horse zombie_horse"), 0.9775391f, 1.12f, 1.064f, 0.945f }, { TEXT("llama trader_llama"), 0.45f, 0.935f, 0.88825f, 0.81f, -0.15f },
	{ TEXT("dolphin"), 0.585f, 0.39f, 0.09375f, 0.3125f }, { TEXT("fox"), 0.36f, 0.42f, 0.34375f, 0.375f }, { TEXT("goat"), 0.45f, 0.65f, 0.59375f, 0.53125f }, { TEXT("happy_ghast"), 0.95f, 0.95f, 0.46875f, 0.95f, 0, -0.11875f }, { TEXT("hoglin zoglin"), 0.75f, 0.85f, 0.625f, 0.875f }, { TEXT("nautilus"), 0.4375f, 0.475f, 0.13755f, 0.5f },
	{ TEXT("panda"), 0.65f, 0.625f, 0.28125f, 0.5625f }, { TEXT("pig"), 0.45f, 0.45f, 0.40625f, 0.5f }, { TEXT("polar_bear"), 0.7f, 0.7f, 0.34375f, 0.625f }, { TEXT("rabbit"), 0.24f, 0.4f, 0.39f, 0.4f }, { TEXT("sheep"), 0.45f, 0.65f, 0.65625f, 0.5625f }, { TEXT("squid glow_squid"), 0.5f, 0.5f, 0.37f, 0.5f }, { TEXT("strider"), 0.45f, 0.85f, 0.4375f, 0.65625f },
	{ TEXT("turtle"), 0.36f, 0.12f, 0.102f, 0.12f, -0.075f }, { TEXT("wolf"), 0.3f, 0.425f, 0.34375f, 0.4375f }, { TEXT("villager"), 0.49f, 0.98f, 0.63f, 0.98f }, { TEXT("zombie drowned frostbite"), 0.49f, 0.98f, 0.775f, 0.98f, 0, 0.1875f }, { TEXT("husk"), 0.49f, 0.98f, 0.825f, 0.98f, 0, 0.1875f }, { TEXT("piglin zombified_piglin"), 0.49f, 0.98f, 0.78f, 0.98f, 0, 0.1875f }, { TEXT("zombie_villager"), 0.49f, 0.98f, 0.67f, 0.98f, 0, 0.125f } };
TArray<FString> Words(const TCHAR* L) { TArray<FString> A; FString(L).ParseIntoArray(A, TEXT(" ")); return A; } FString Plain(const FMCEntityRecord& R) { return R.TypeName.StartsWith(TEXT("minecraft:")) ? R.TypeName.Mid(10) : R.TypeName; } float Num(const FMCEntityRecord& R, int32 Key, float Otherwise) { const FMCMetaValue* V = R.Metadata.Find(Key); return V && V->Floats.Num() ? V->Floats[0] : Otherwise; }
constexpr int32 Marker = 16, Small = 1; bool IsMarker(const FMCEntityRecord& R) { return (MCMob_Int(R, MCKey::ArmorStand::DATA_CLIENT_FLAGS) & Marker) != 0; }
}

const FMCBabyDims* MCBabyDims_Find(const FString& Type)
{
	static const TMap<FString, FMCBabyDims> All = []
	{
		TMap<FString, FMCBabyDims> M; for (const FYoung& Y : Young) for (const FString& Name : Words(Y.Names)) { FMCBabyDims& D = M.Add(Name); D.Width = Y.Wide; D.Height = D.NameTagY = Y.High; D.EyeHeight = Y.Eye; D.bHasNameTag = true; D.bHasVehicle = Y.Held != 0; D.Vehicle.Y = Y.Held; D.Passenger = { FVector(0, Y.Seat, Y.Back) }; }
		constexpr double Edge = 0.40375; FMCBabyDims& Ghast = M[TEXT("happy_ghast")]; const double Top = Ghast.Height; Ghast.Passenger = { FVector(0, Top, Edge), FVector(-Edge, Top, 0), FVector(0, Top, -Edge), FVector(Edge, Top, 0) }; return M; // one on each side
	}();
	return All.Find(Type);
}
float MCBabyDims_AgeScale(const FString& Type) { static const TMap<FString, float> All = { { TEXT("armadillo"), 0.6f }, { TEXT("camel"), 0.6f }, { TEXT("camel_husk"), 0.6f }, { TEXT("dolphin"), 0.65f }, { TEXT("goat"), 0.55f }, { TEXT("happy_ghast"), 0.2375f }, { TEXT("turtle"), 0.3f } }; const float* S = All.Find(Type); return S ? *S : 0.5f; }
bool MCEntity_IsBaby(const FMCEntityRecord& R, const FString& T)
{
	if (T == TEXT("armor_stand")) return MCMob_Int(R, MCKey::ArmorStand::DATA_CLIENT_FLAGS) & Small; static const TSet<FString> Scaled = { TEXT("bee"), TEXT("camel"), TEXT("camel_husk"), TEXT("sniffer"), TEXT("zombie_nautilus") }; return (Scaled.Contains(T) || MCBabyDims_Find(T)) && MCMob_Int(R, T == TEXT("piglin") ? MCKey::Piglin::DATA_BABY_ID : MCKey::AgeableMob::DATA_BABY_ID) != 0;
}

FVector2f MCEntity_Box(const FMCEntityRecord& R) { return MCEntity_Box(R, Plain(R)); }
FVector2f MCEntity_Box(const FMCEntityRecord& R, const FString& T)
{
	enum EPose { Sleeps = 2, Leaps = 6, Sits = 10, Emerges = 13, Digs = 14 }; enum class ERule : uint8 { None, Asked, Cloud, Stand, Camel, Goat, Warden, Sniffer, Phantom, Puffer, Salmon, Shulker, Cube };
	static const TMap<FString, ERule> Rules = { { TEXT("interaction"), ERule::Asked }, { TEXT("area_effect_cloud"), ERule::Cloud }, { TEXT("armor_stand"), ERule::Stand }, { TEXT("camel"), ERule::Camel }, { TEXT("camel_husk"), ERule::Camel }, { TEXT("goat"), ERule::Goat }, { TEXT("warden"), ERule::Warden }, { TEXT("sniffer"), ERule::Sniffer }, { TEXT("phantom"), ERule::Phantom }, { TEXT("pufferfish"), ERule::Puffer }, { TEXT("salmon"), ERule::Salmon }, { TEXT("shulker"), ERule::Shulker }, { TEXT("slime"), ERule::Cube }, { TEXT("magma_cube"), ERule::Cube }, { TEXT("sulfur_cube"), ERule::Cube } };
	if (R.Mod) return FVector2f(R.Mod->Wide, R.Mod->High) * (float)FMath::Clamp(R.AttrOr(30, 1), 0.0625, 16.0) * (R.IsLiving() && MCEntity_IsBaby(R, T) ? 0.5f : 1.0f); const ERule Rule = Rules.FindRef(T); if (Rule == ERule::Asked) return FVector2f(Num(R, MCKey::Interaction::DATA_WIDTH_ID, 1), Num(R, MCKey::Interaction::DATA_HEIGHT_ID, 1)); if (Rule == ERule::Cloud) return FVector2f(Num(R, MCKey::AreaEffectCloud::DATA_RADIUS, 3) * 2, 0.5f); if (Rule == ERule::Stand && IsMarker(R)) return FVector2f::ZeroVector;
	const int32 Pose = MCMob_Int(R, MCKey::Entity::DATA_POSE); if (Pose == Sleeps) return FVector2f(0.2f, 0.2f); const bool bBaby = MCEntity_IsBaby(R, T); const FMCBabyDims* Own = bBaby ? MCBabyDims_Find(T) : nullptr; const float Size = R.Scale(), Age = bBaby ? MCBabyDims_AgeScale(T) : 1; const FVector2f Box = (Own ? FVector2f(Own->Width, Own->Height) : FMCGameplayData::Get().EntitySize(T) * Age) * Size; auto Int = [&R](int32 Key, int32 Otherwise = 0) { return MCMob_Int(R, Key, Otherwise); };
	switch (Rule)
	{
	case ERule::Camel: return Pose != Sits ? Box : FVector2f(bBaby ? 0.95f : 1.7f, bBaby ? 0.425f : 0.945f) * Size;
	case ERule::Goat: return Pose == Leaps ? Box * 0.7f : Box;
	case ERule::Warden: return Pose == Emerges || Pose == Digs ? FVector2f(Box.X, Size) : Box;
	case ERule::Sniffer: return Int(MCKey::Sniffer::DATA_STATE) == 5 ? FVector2f(1.9f, 1.35f) * Size * Age : Box; // it digs
	case ERule::Phantom: return Box * (1 + 0.15f * Int(MCKey::Phantom::ID_SIZE));
	case ERule::Puffer: { static const float Puffed[] = { 0.5f, 0.7f, 1 }; return Box * Puffed[FMath::Clamp(Int(MCKey::Pufferfish::PUFF_STATE), 0, 2)]; }
	case ERule::Salmon: { static const float Sizes[] = { 0.5f, 1, 1.5f }; return Box * Sizes[FMath::Clamp(Int(MCKey::Salmon::DATA_TYPE, 1), 0, 2)]; }
	case ERule::Shulker: return Int(MCKey::Shulker::DATA_ATTACH_FACE_ID) ? Box : Box * FVector2f(1, 1 + Int(MCKey::Shulker::DATA_PEEK_ID) * 0.01f);
	case ERule::Cube: return Box * (float)Int(MCKey::AbstractCubeMob::ID_SIZE, 1);
	default: return Box;
	}
}

bool MCEntity_WorldBox(const FMCEntityRecord& R, FVector& Lo, FVector& Hi)
{
	const FString T = Plain(R); auto Axis = [](int32 Side) { return Side < 2 ? 1 : Side < 4 ? 2 : 0; }; const bool bPainting = T == TEXT("painting"); if (T == TEXT("shulker")) // the lid opens away from the block on which it sits
	{
		const int32 Side = FMath::Clamp(MCMob_Int(R, MCKey::Shulker::DATA_ATTACH_FACE_ID), 0, 5) ^ 1; const double Size = R.Scale(), Open = (0.5 - FMath::Sin((0.5 + MCSolids_ShulkerPeek(R.Eid)) * UE_PI) / 2) * Size; const FVector P = R.GetRenderPos(), Half(Size / 2, 0, Size / 2); Lo = P - Half; Hi = P + Half + FVector(0, Size, 0); if (Side & 1) Hi[Axis(Side)] += Open; else Lo[Axis(Side)] -= Open; return true;
	}
	if (!bPainting && !T.EndsWith(TEXT("item_frame"))) return false; const int32 Side = MCMob_Int(R, MCKey::HangingEntity::DATA_DIRECTION, R.ObjectData), A = Axis(Side); if (Side < 0 || Side > 5) return false; FVector Out = FVector::ZeroVector; Out[A] = Side & 1 ? 1 : -1;
	FVector Size, Mid = FVector(FMath::FloorToDouble(R.Pos.X), FMath::FloorToDouble(R.Pos.Y), FMath::FloorToDouble(R.Pos.Z)) + 0.5 - Out * 0.46875; if (!bPainting) { const FMCMetaValue* I = R.Metadata.Find(MCKey::ItemFrame::DATA_ITEM); Size = FVector(I && I->Stack() && I->Item->MapId >= 0 ? 1 : 0.75); } // a map fills the whole block
	else { FIntPoint Blocks = MCPainting_Size(MCEntity_RegistryName(TEXT("minecraft:painting_variant"), MCMob_Int(R, MCKey::Painting::DATA_PAINTING_VARIANT_ID)).Replace(TEXT("minecraft:"), TEXT(""))); if (Blocks.X <= 0) Blocks = FIntPoint(1, 1); Size = FVector(Blocks.X, Blocks.Y, Blocks.X); Mid += FVector(Out.Z, 0, -Out.X) * (Blocks.X & 1 ? 0 : 0.5) + FVector(0, Blocks.Y & 1 ? 0 : 0.5, 0); } // an even size does not hang in the middle of a block
	Size[A] = 0.0625; Lo = Mid - Size / 2; Hi = Mid + Size / 2; return true;
}

bool MCEntity_IsPickable(const FMCEntityRecord& R, const FString& T)
{
	static const TSet<FString> Never(Words(TEXT("ender_dragon item experience_orb experience_bottle arrow spectral_arrow trident snowball egg ender_pearl splash_potion lingering_potion fishing_bobber firework_rocket ice_ball llama_spit lightning_bolt dragon_fireball small_fireball eye_of_ender area_effect_cloud evoker_fangs marker block_display item_display text_display ominous_item_spawner"))); return !Never.Contains(T) && !(T == TEXT("armor_stand") && IsMarker(R));
}
float MCEntity_PickRadius(const FString& T) { return T == TEXT("fireball") || T.EndsWith(TEXT("wind_charge")) ? 1 : 0; }
