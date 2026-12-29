#include "Entity/MCMobStateA.h"
#include "Entity/MCBabyDims.h"
#include "Entity/MCEntityKeys.generated.h"
#include "Net/MCConnection.h"
#include "Sound/MCSoundLoops.h"
#include "World/MCClimate.h"
#include "World/MCEnvironment.h"

namespace
{
enum class EMob : uint8 { None, Chicken, Pig, Cow, Mooshroom, Sheep, Wolf, Cat, Ocelot, Fox, Rabbit };
EMob MobOf(const FString& Type) { static const TMap<FString, EMob> All = { { TEXT("chicken"), EMob::Chicken }, { TEXT("pig"), EMob::Pig }, { TEXT("cow"), EMob::Cow }, { TEXT("mooshroom"), EMob::Mooshroom }, { TEXT("sheep"), EMob::Sheep }, { TEXT("wolf"), EMob::Wolf }, { TEXT("cat"), EMob::Cat }, { TEXT("ocelot"), EMob::Ocelot }, { TEXT("fox"), EMob::Fox }, { TEXT("rabbit"), EMob::Rabbit } }; return All.FindRef(Type); }
enum { Sitting = 1, Tamed = 4, Sprinting = 8 }; enum { FoxSits = 1, FoxCrouches = 4, FoxListens = 8, FoxPounces = 16, FoxSleeps = 32, FoxStuck = 64 };

bool InRain(const FMCEntityRecord& R) // at its feet or its back
{
	const FVector P = R.GetRenderPos(); const int32 X = FMath::FloorToInt32(P.X), Z = FMath::FloorToInt32(P.Z); return MCClimate::RainsOn(X, FMath::FloorToInt32(P.Y), Z) || MCClimate::RainsOn(X, FMath::FloorToInt32(P.Y + MCEntity_Box(R).Y), Z);
}
bool SleeperNear(const FMCEntityRecord& R) // a player in bed within two blocks
{
	const UMCConnection* C = MCSound_Connection(); if (!C) return false; const FVector P = R.GetRenderPos(), Cell(FMath::FloorToDouble(P.X), FMath::FloorToDouble(P.Y), FMath::FloorToDouble(P.Z)); const FBox3d Near(Cell - 2, Cell + 3);
	auto Sleeps = [&Near](const FMCEntityRecord& O) { return MCMob_Int(O, MCKey::LivingEntity::SLEEPING_POS_ID) && Near.Intersect(FBox3d(O.Pos - FVector(0.3, 0, 0.3), O.Pos + FVector(0.3, 1.8, 0.3))); }; if (Sleeps(C->Self)) return true; for (const auto& E : C->EntityStore.Entities) if (E.Value.TypeName.EndsWith(TEXT("player")) && Sleeps(E.Value)) return true; return false;
}
}

bool FMCMobStateA::Handles(const FString& Type) { return MobOf(Type) != EMob::None; }

void FMCMobStateA::Tick(const FMCEntityRecord& R, const FString& Type, bool bOnGround, const FVector&, float)
{
	++Ticks; auto Int = [&R](int32 Key, int32 Otherwise = 0) { return MCMob_Int(R, Key, Otherwise); }; auto Tame = [&](int32 CollarKey) { Flags = Int(MCKey::TamableAnimal::DATA_FLAGS_ID); Collar = Flags & Tamed ? Int(CollarKey, 14) : -1; };
	switch (MobOf(Type))
	{
	case EMob::Chicken: T[1].By(bOnGround ? -0.3f : 1.2f); if (!bOnGround) Beat = FMath::Max(Beat, 1.0f); Beat *= 0.9f; T[0].To(T[0].Now + 2 * Beat); Variant = Int(MCKey::Chicken::DATA_VARIANT_ID); break; // 0: how far the wings beat, 1: how wide they are
	case EMob::Pig: Variant = Int(MCKey::Pig::DATA_VARIANT_ID); break;
	case EMob::Cow: Variant = Int(MCKey::Cow::DATA_VARIANT_ID); break;
	case EMob::Mooshroom: Variant = Int(MCKey::MushroomCow::DATA_TYPE); break;
	case EMob::Sheep: Count = FMath::Max((R.Events.Contains((uint8)10) ? 40 : Count) - 1, 0); Flags = Int(MCKey::Sheep::DATA_WOOL_ID); break; // Count: how much longer it eats grass
	case EMob::Wolf: // 0: begs, 1: shakes itself dry
	{
		T[0].Toward(Int(MCKey::Wolf::DATA_INTERESTED_ID) != 0, 0.4f, 0); for (const uint8 E : R.Events) if (E == 8 || E == 56) { bShakes = E == 8; T[1] = FMCSlide(); }
		if (MCEntity_Fluid(R).bInWater || InRain(R)) bA = true; else if (bShakes) { T[1].To(T[1].Now + 0.05f); if (T[1].Was >= 2) { bA = bShakes = false; T[1] = FMCSlide(); } } Tame(MCKey::Wolf::DATA_COLLAR_COLOR);
		bB = MCMob_Long(R, MCKey::Wolf::DATA_ANGER_END_TIME) > FMath::Max<int64>(0, FMCEnvironment::Get().GetGameTime()); const FMCMetaValue* H = R.Metadata.Find(MCKey::LivingEntity::DATA_HEALTH_ID); Health = H && H->Floats.Num() ? H->Floats[0] : 0; break;
	}
	case EMob::Cat: // 0: lies down, 1: its tail, 2: relaxes
	{
		const bool bLies = Int(MCKey::Cat::IS_LYING) != 0; T[0].By(bLies ? 0.15f : -0.22f); T[1].By(bLies ? 0.08f : -0.13f); T[2].By(Int(MCKey::Cat::RELAX_STATE_ONE) ? 0.1f : -0.13f); Tame(MCKey::Cat::DATA_COLLAR_COLOR); bA = Int(MCKey::Entity::DATA_SHARED_FLAGS_ID) & Sprinting; bB = bLies && SleeperNear(R); break;
	}
	case EMob::Ocelot: bA = Int(MCKey::Entity::DATA_SHARED_FLAGS_ID) & Sprinting; break;
	case EMob::Fox: Flags = Int(MCKey::Fox::DATA_FLAGS_ID); Variant = Int(MCKey::Fox::DATA_TYPE_ID); T[0].Toward((Flags & FoxListens) != 0, 0.4f, 0); T[1].To(Flags & FoxCrouches ? FMath::Min(T[1].Now + 0.2f, 5.0f) : 0); break;
	case EMob::Rabbit: // Count of Span: its jump; Beat: until it tilts its head again
	{
		auto Later = [&R] { return (float)R.RandStream.RandRange(180, 219); }; if (Ticks == 1) Beat = Later(); if (R.Events.Contains((uint8)1)) { Span = 15; Count = 0; } Variant = Int(MCKey::Rabbit::DATA_TYPE_ID);
		if (Beat <= 0 && !R.LeashHolder) { Beat = Later(); Tilts = { Ticks, true }; } else { const bool bHops = Count > 0; MCMob_Run(Hops, bHops, Ticks); if (bHops) Tilts.bOn = false; else --Beat; } if (Count != Span) ++Count; else Count = Span = 0; break;
	}
	default: break;
	}
}

void FMCMobStateA::Extract(const FString& Type, float Partial, float, mcm::RenderState& S) const
{
	auto At = [&](int32 I) { return T[I].At(Partial); }; const EMob Mob = MobOf(Type);
	switch (Mob)
	{
	case EMob::Chicken: S.flap = At(0); S.flapSpeed = At(1); S.variant = Variant; break;
	case EMob::Sheep: // its head goes down in 4 ticks, chews and comes up in 4
	{
		constexpr float Down = UE_PI / 5, Chews = 0.21991149f; const float Left = Count - Partial; S.headEatPositionScale = !Count ? 0 : Count < 4 ? Left / 4 : Count > 36 ? (40 - Left) / 4 : 1; S.headEatAngleScale = !Count ? FMath::DegreesToRadians(S.xRot) : Down + (Count > 4 && Count <= 36 ? Chews * FMath::Sin((Left - 4) / 32 * 28.7f) : 0);
		S.isSheared = (Flags & 16) != 0; S.woolColor = Flags & 15; break;
	}
	case EMob::Wolf: S.isAngry = bB; S.isSitting = Flags & Sitting; S.collarColor = Collar; S.tailAngle = bB ? 1.5393804f : UE_PI * (Flags & Tamed ? 0.15f + Health / 100 : 0.2f); S.headRollAngle = At(0) * 0.15f * UE_PI; S.shakeAnim = At(1); S.wetShade = bA ? FMath::Min(0.75f + At(1) / 8, 1.0f) : 1; break; // the tail shows how healthy it is
	case EMob::Cat: S.isSprinting = bA; S.isSitting = Flags & Sitting; S.collarColor = Collar; S.lieDownAmount = At(0); S.lieDownAmountTail = At(1); S.relaxStateOneAmount = At(2); S.isLyingOnTopOfSleepingPlayer = bB; break;
	case EMob::Ocelot: S.isSprinting = bA; break;
	case EMob::Fox: S.variant = Variant; S.headRollAngle = At(0) * 0.11f * UE_PI; S.crouchAmount = At(1); S.isCrouching = (Flags & FoxCrouches) != 0; S.isSleeping = (Flags & FoxSleeps) != 0; S.isSitting = (Flags & FoxSits) != 0; S.isFaceplanted = (Flags & FoxStuck) != 0; S.isPouncing = (Flags & FoxPounces) != 0; break;
	case EMob::Rabbit: S.variant = Variant; S.jumpCompletion = Span ? (Count + Partial) / Span : 0; S.hopAnimationState = Hops; S.idleHeadTiltAnimationState = Tilts; break;
	default: S.variant = Variant; break;
	}
}
