#include "Entity/MCMobStateE.h"
#include "Entity/MCEntityKeys.generated.h"
#include "World/MCEnvironment.h"

namespace
{
enum class EMob : uint8 { None, Zombie, Villager, Piglin, Hoglin, Zoglin, Skeleton, Chilled, Bogged, Creeper, Enderman };
EMob MobOf(const FString& Type)
{
	static const TMap<FString, EMob> All = { { TEXT("zombie"), EMob::Zombie }, { TEXT("husk"), EMob::Zombie }, { TEXT("drowned"), EMob::Zombie }, { TEXT("zombie_villager"), EMob::Villager }, { TEXT("piglin"), EMob::Piglin }, { TEXT("piglin_brute"), EMob::Piglin }, { TEXT("hoglin"), EMob::Hoglin }, { TEXT("zoglin"), EMob::Zoglin }, { TEXT("skeleton"), EMob::Skeleton },
		{ TEXT("stray"), EMob::Chilled }, { TEXT("wither_skeleton"), EMob::Chilled }, { TEXT("parched"), EMob::Chilled }, { TEXT("bogged"), EMob::Bogged }, { TEXT("creeper"), EMob::Creeper }, { TEXT("enderman"), EMob::Enderman } }; return All.FindRef(Type);
}
bool Sickens(const FMCEntityRecord& R, int32 ImmuneKey) { constexpr int32 NoMind = 1; return !MCMob_Int(R, ImmuneKey) && !(MCMob_Int(R, MCKey::Mob::DATA_MOB_FLAGS_ID) & NoMind) && FMCEnvironment::Get().Float(TEXT("minecraft:gameplay/piglins_zombify")) != 0; } // out of the Nether
}

bool FMCMobStateE::Handles(const FString& Type) { return MobOf(Type) != EMob::None; }

void FMCMobStateE::Tick(const FMCEntityRecord& R, const FString& Type, bool, const FVector&, float)
{
	auto Has = [&R](int32 Key) { return MCMob_Int(R, Key) != 0; }; const EMob Mob = MobOf(Type); const bool bFrozen = MCMob_Int(R, MCKey::Entity::DATA_TICKS_FROZEN) >= 140;
	switch (Mob)
	{
	case EMob::Zombie: bTurns = Has(MCKey::Zombie::DATA_DROWNED_CONVERSION_ID) || Has(MCKey::Zombie::DATA_FROSTBITE_CONVERSION_ID); break;
	case EMob::Villager: bTurns = Has(MCKey::ZombieVillager::DATA_CONVERTING_ID); break;
	case EMob::Piglin: bTurns = Sickens(R, MCKey::AbstractPiglin::DATA_IMMUNE_TO_ZOMBIFICATION); break;
	case EMob::Hoglin: bTurns = Sickens(R, MCKey::Hoglin::DATA_IMMUNE_TO_ZOMBIFICATION); [[fallthrough]]; // and it strikes like a zoglin
	case EMob::Zoglin: Strike = FMath::Max((R.Events.Contains((uint8)4) ? 10 : Strike) - 1, 0); break;
	case EMob::Skeleton: bTurns = Has(MCKey::Skeleton::DATA_STRAY_CONVERSION_ID); break;
	case EMob::Bogged: bA = Has(MCKey::Bogged::DATA_SHEARED); [[fallthrough]]; // and it shivers
	case EMob::Chilled: bTurns = bFrozen; break;
	case EMob::Creeper: Swells.By((float)(Has(MCKey::Creeper::DATA_IS_IGNITED) ? 1 : MCMob_Int(R, MCKey::Creeper::DATA_SWELL_DIR, -1)), 0, 30); bA = Has(MCKey::Creeper::DATA_IS_POWERED); break;
	case EMob::Enderman: bA = Has(MCKey::Enderman::DATA_CREEPY); bB = Has(MCKey::Enderman::DATA_CARRY_STATE); break;
	default: break;
	}
}

void FMCMobStateE::Extract(const FString& Type, float Partial, float, mcm::RenderState& S) const
{
	switch (MobOf(Type))
	{
	case EMob::Hoglin: S.isConverting = bTurns; S.attackAnimationRemainingTicks = Strike; break;
	case EMob::Zoglin: S.attackAnimationRemainingTicks = Strike; break;
	case EMob::Bogged: S.isSheared = bA; S.isShaking = bTurns; break;
	case EMob::Skeleton: case EMob::Chilled: S.isShaking = bTurns; break;
	case EMob::Creeper: S.swelling = Swells.At(Partial) / 28; S.isPowered = bA; break;
	case EMob::Enderman: S.isCreepy = bA; S.carriedBlockEmpty = !bB; break;
	default: S.isConverting = bTurns; break;
	}
}
