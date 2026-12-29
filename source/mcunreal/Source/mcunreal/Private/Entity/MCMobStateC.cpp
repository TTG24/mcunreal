#include "Entity/MCMobStateC.h"
#include "Entity/MCEntityKeys.generated.h"
#include "World/MCEnvironment.h"

namespace
{
enum class EMob : uint8 { None, Horse, Llama, Camel, Sniffer, Strider, Ghast };
EMob MobOf(const FString& Type)
{
	static const TMap<FString, EMob> All = { { TEXT("horse"), EMob::Horse }, { TEXT("donkey"), EMob::Horse }, { TEXT("mule"), EMob::Horse }, { TEXT("skeleton_horse"), EMob::Horse }, { TEXT("zombie_horse"), EMob::Horse }, { TEXT("llama"), EMob::Llama }, { TEXT("trader_llama"), EMob::Llama }, { TEXT("camel"), EMob::Camel }, { TEXT("camel_husk"), EMob::Camel }, { TEXT("sniffer"), EMob::Sniffer }, { TEXT("strider"), EMob::Strider }, { TEXT("happy_ghast"), EMob::Ghast } }; return All.FindRef(Type);
}
enum ECamel { SitsDown, Sits, StandsUp, Dashes };
}

bool FMCMobStateC::Handles(const FString& Type) { return MobOf(Type) != EMob::None; }
void FMCMobStateC::Tick(const FMCEntityRecord& R, const FString& Type, bool bOnGround, const FVector&, float)
{
	++Ticks; bRidden = R.Passengers.Num() > 0; auto Int = [&R](int32 Key, int32 Otherwise = 0) { return MCMob_Int(R, Key, Otherwise); }; const EMob Mob = MobOf(Type);
	switch (Mob)
	{
	case EMob::Horse: case EMob::Llama:
	{
		const int32 Flags = Int(MCKey::AbstractHorse::DATA_ID_FLAGS); if (Tail > 0) Tail = (Tail + 1) % 9; if (R.RandStream.RandRange(0, 199) == 0) Tail = 2; // whisks its tail now and then
		const float Up = Rears.Now; if (Flags & 32) { Rears.Toward(1, 0.4f, 0.05f); Eats = FMCSlide(); } else { Rears.To(FMath::Clamp(0.4f * Up + 0.48f * Up * Up * Up - 0.05f, 0.0f, 1.0f)); const bool bEats = (Flags & 16) != 0; Eats.Toward(bEats, 0.4f, bEats ? 0.05f : -0.05f); } const bool bOpen = (Flags & 64) != 0; Chews.Toward(bOpen, 0.7f, bOpen ? 0.05f : -0.05f);
		Variant = Type == TEXT("horse") ? Int(MCKey::Horse::DATA_ID_TYPE_VARIANT) : Mob == EMob::Llama ? Int(MCKey::Llama::DATA_VARIANT_ID) : 0; bFlag = !Type.EndsWith(TEXT("horse")) && Int(MCKey::AbstractChestedHorse::DATA_ID_CHEST) && !(Mob == EMob::Llama && Int(MCKey::AgeableMob::DATA_BABY_ID)); break;
	}
	case EMob::Camel:
	{
		const bool bNow = Int(MCKey::Camel::DASH) != 0; if (bSeen && bNow != bDashed && !Rests) Rests = 55; bSeen = true; bDashed = bNow; const bool bDashes = bNow && !(Rests < 50 && (bOnGround || bRidden)); if (Rests > 0) --Rests; if (Waits-- <= 0) { Waits = R.RandStream.RandRange(80, 119); Fidgets = { Ticks, true }; }
		const int64 Since = MCMob_Long(R, MCKey::Camel::LAST_POSE_CHANGE_TICK), For = FMCEnvironment::Get().GetGameTime() - FMath::Abs(Since); const bool bDown = Since < 0; // below zero: it has sat down at that time, else stood up
		if (bDown != (For < 0)) Moves.Play(bDown && For < 40 ? SitsDown : Sits, Ticks); else if (For >= 0 && For < 52) Moves.Play(StandsUp, Ticks); else Moves.Play(bDashes ? Dashes : -1, Ticks); break;
	}
	case EMob::Sniffer: Variant = Int(MCKey::Sniffer::DATA_STATE); Moves.Play(Variant == 0 || Variant == 4 ? -1 : FMath::Clamp(Variant, 0, 6), Ticks); break; // 1 happy, 2 picks up a scent, 3 sniffs, 4 searches, 5 digs, 6 gets up
	case EMob::Strider: bFlag = Int(MCKey::Strider::DATA_SUFFOCATING) != 0; break;
	case EMob::Ghast: bFlag = Int(MCKey::HappyGhast::IS_LEASH_HOLDER) != 0; break;
	default: break;
	}
}
void FMCMobStateC::Extract(const FString& Type, float Partial, float, mcm::RenderState& S) const
{
	const EMob Mob = MobOf(Type); if (Mob != EMob::Llama && Mob != EMob::Sniffer) S.isRidden = bRidden;
	switch (Mob)
	{
	case EMob::Horse: S.eatAnimation = Eats.At(Partial); S.standAnimation = Rears.At(Partial); S.feedingAnimation = Chews.At(Partial); S.animateTail = Tail > 0; S.hasChest = bFlag; if (Type == TEXT("horse")) { S.variant = Variant & 255; S.markings = Variant >> 8 & 255; } break;
	case EMob::Llama: S.variant = Variant; S.hasChest = bFlag; S.isTraderLlama = Type == TEXT("trader_llama"); break;
	case EMob::Camel: S.jumpCooldown = FMath::Max(Rests - Partial, 0.0f); S.sitAnimationState = Moves.Clock[SitsDown]; S.sitPoseAnimationState = Moves.Clock[Sits]; S.sitUpAnimationState = Moves.Clock[StandsUp]; S.dashAnimationState = Moves.Clock[Dashes]; S.idleAnimationState = Fidgets; break;
	case EMob::Sniffer: S.isSearching = Variant == 4; S.feelingHappyAnimationState = Moves.Clock[1]; S.scentingAnimationState = Moves.Clock[2]; S.sniffingAnimationState = Moves.Clock[3]; S.diggingAnimationState = Moves.Clock[5]; S.risingAnimationState = Moves.Clock[6]; break;
	case EMob::Strider: S.isSuffocating = bFlag; break;
	case EMob::Ghast: S.isLeashHolder = bFlag; break;
	default: break;
	}
}
