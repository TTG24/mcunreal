#include "Entity/MCMobStateD.h"
#include "Entity/MCEntityKeys.generated.h"
#include "Entity/MCEntityStore.h"

namespace
{
enum class EMob : uint8 { None, Dolphin, Squid, Still, Salmon, Puffer, Tropical, Nautilus, Bat, Allay, Villager, IronGolem, CopperGolem };
EMob MobOf(const FString& Type)
{
	static const TMap<FString, EMob> All = { { TEXT("dolphin"), EMob::Dolphin }, { TEXT("squid"), EMob::Squid }, { TEXT("glow_squid"), EMob::Squid }, { TEXT("cod"), EMob::Still }, { TEXT("snow_golem"), EMob::Still }, { TEXT("salmon"), EMob::Salmon }, { TEXT("pufferfish"), EMob::Puffer }, { TEXT("tropical_fish"), EMob::Tropical }, { TEXT("nautilus"), EMob::Nautilus }, { TEXT("zombie_nautilus"), EMob::Nautilus }, { TEXT("bat"), EMob::Bat }, { TEXT("allay"), EMob::Allay },
		{ TEXT("villager"), EMob::Villager }, { TEXT("wandering_trader"), EMob::Villager }, { TEXT("iron_golem"), EMob::IronGolem }, { TEXT("copper_golem"), EMob::CopperGolem } }; return All.FindRef(Type);
}
bool Whirls(float Danced) { return FMath::Fmod(Danced, 55.0f) < 15; } // an allay turns on the spot for 15 of every 55 ticks
}

bool FMCMobStateD::Handles(const FString& Type) { return MobOf(Type) != EMob::None; }
void FMCMobStateD::Tick(const FMCEntityRecord& R, const FString& Type, bool, const FVector&, float)
{
	++Ticks; auto Int = [&R](int32 Key, int32 Otherwise = 0) { return MCMob_Int(R, Key, Otherwise); }; const FVector& V = R.Delta; const double Flat = FMath::Sqrt(V.X * V.X + V.Z * V.Z);
	switch (MobOf(Type))
	{
	case EMob::Dolphin: bFlag = Flat * Flat > 1e-7; break;
	case EMob::Squid: // one stroke is a round: in the first half the arms open and close and push it on, in the second it glides
	{
		if (!bSeen) BeatSpeed = 0.2f / (1 + R.RandStream.GetFraction()); if (R.Events.Contains((uint8)19)) Beat = 0; Beat = FMath::Min(Beat + BeatSpeed, UE_TWO_PI); const bool bWet = MCEntity_Fluid(R).bInWater, bPushes = Beat < UE_PI; const float T = Beat / UE_PI, Open = !bWet ? FMath::Abs(FMath::Sin(Beat)) : bPushes ? FMath::Sin(T * T * UE_PI) : 0;
		if (bWet) Spin = !bPushes ? Spin * 0.99f : T > 0.75f ? 1 : Spin * 0.8f; const float Tilt = bWet ? -(float)FMath::RadiansToDegrees(FMath::Atan2(Flat, V.Y)) : -90; Turns[0].To(Open * UE_PI / 4); Turns[1].To(FMath::Lerp(Turns[1].Now, Tilt, bWet ? 0.1f : 0.02f)); Turns[2].To(Turns[2].Now + (bWet ? Spin * 1.5f * UE_PI : 0)); break;
	}
	case EMob::Salmon: Value = Int(MCKey::Salmon::DATA_TYPE, 1); break; // middle size unless the server says otherwise
	case EMob::Puffer: Value = Int(MCKey::Pufferfish::PUFF_STATE); break;
	case EMob::Tropical: Value = Int(MCKey::TropicalFish::DATA_ID_TYPE_VARIANT); break;
	case EMob::Nautilus: { const int32 Dash = Int(MCKey::AbstractNautilus::DASH); if (bSeen && Dash != Value && Countdown == 0) Countdown = 40; Value = Dash; if (Countdown > 0) --Countdown; if (Type == TEXT("zombie_nautilus")) Extra = Int(MCKey::ZombieNautilus::DATA_VARIANT_ID); break; }
	case EMob::Bat: Moves.Play(Int(MCKey::Bat::DATA_ID_FLAGS) & 1, Ticks); break;
	case EMob::Allay:
		Turns[0].To(FMath::Clamp(Turns[0].Now + (R.Equip[0].IsEmpty() ? -1 : 1), 0.0f, 5.0f)); if (Int(MCKey::Allay::DATA_DANCING)) { ++Beat; Turns[1].To(FMath::Clamp(Turns[1].Now + (Whirls(Beat) ? 1 : -1), 0.0f, 15.0f)); } else { Beat = 0; Turns[1] = FMCSlide(); } break;
	case EMob::Villager: { const int32 Told = Int(MCKey::AbstractVillager::DATA_UNHAPPY_COUNTER); if (Told != Value) Countdown = Value = Told; else if (Countdown > 0 && Type == TEXT("villager")) --Countdown; break; } // shakes its head for so long
	case EMob::IronGolem:
	{
		for (const uint8 E : R.Events) if (E == 4) Countdown = 10; else if (E == 11) Value = 400; else if (E == 34) Value = 0; Countdown = FMath::Max(Countdown - 1, 0); Value = FMath::Max(Value - 1, 0); Extra = 3 - FMath::Clamp((int32)(R.Health() / 25), 0, 3); break; // a strike, a flower held out or put away; one more crack for every quarter lost
	}
	case EMob::CopperGolem: // standing it plays now and then, otherwise it handles what it carries
		Value = Int(MCKey::CopperGolem::COPPER_GOLEM_STATE); Extra = Int(MCKey::CopperGolem::DATA_WEATHER_STATE); if (Value > 0) { Countdown = 0; Moves.Play(Value < 5 ? Value : -1, Ticks); break; } if (Moves.On > 0) Moves.Play(-1, Ticks);
		if (Countdown == 0) Countdown = R.RandStream.RandRange(200, 239); else if (--Countdown == 0) { Moves.Play(-1, Ticks); Moves.Play(0, Ticks); Countdown = R.RandStream.RandRange(210, 249); } break;
	default: break;
	}
	bSeen = true;
}
void FMCMobStateD::Extract(const FString& Type, float Partial, float, mcm::RenderState& S) const
{
	switch (MobOf(Type))
	{
	case EMob::Dolphin: S.isMoving = bFlag; break;
	case EMob::Squid: S.tentacleAngle = Turns[0].At(Partial); S.xBodyRot = Turns[1].At(Partial); S.zBodyRot = Turns[2].At(Partial); break;
	case EMob::Salmon: S.variant = Value; break;
	case EMob::Puffer: S.puffState = Value; break;
	case EMob::Tropical: // pattern, colour of the body, colour of the pattern
	{
		static const uint32 Dyes[16] = { 0xFFF9FFFE, 0xFFF9801D, 0xFFC74EBD, 0xFF3AB3DA, 0xFFFED83D, 0xFF80C71F, 0xFFF38BAA, 0xFF474F52, 0xFF9D9D97, 0xFF169C9C, 0xFF8932B8, 0xFF3C44AA, 0xFF835432, 0xFF5E7C16, 0xFFB02E26, 0xFF1D1D21 }; auto Dye = [this](int32 Shift) { return (int32)Dyes[FMath::Min(Value >> Shift & 255, 15)]; };
		S.pattern = Value & 0xFFFF; S.baseColor = Dye(16); S.patternColor = Dye(24); break;
	}
	case EMob::Nautilus: S.jumpCooldown = FMath::Max(Countdown - Partial, 0.0f); if (Type == TEXT("zombie_nautilus")) S.variant = Extra; break;
	case EMob::Bat: S.isResting = Moves.On == 1; S.flyAnimationState = Moves.Clock[0]; S.restAnimationState = Moves.Clock[1]; break;
	case EMob::Allay: S.isDancing = Beat > 0; S.isSpinning = Whirls(Beat); S.spinningProgress = Turns[1].At(Partial) / 15; S.holdingAnimationProgress = Turns[0].At(Partial) / 5; break;
	case EMob::Villager: S.isUnhappy = Countdown > 0; break;
	case EMob::IronGolem: S.attackTicksRemaining = Countdown > 0 ? Countdown - Partial : 0; S.offerFlowerTick = Value; S.crackiness = Extra; break;
	case EMob::CopperGolem: S.copperGolemState = Value; S.weathering = Extra; S.idleAnimationState = Moves.Clock[0]; S.interactionGetItem = Moves.Clock[1]; S.interactionGetNoItem = Moves.Clock[2]; S.interactionDropItem = Moves.Clock[3]; S.interactionDropNoItem = Moves.Clock[4]; break;
	default: break;
	}
}
