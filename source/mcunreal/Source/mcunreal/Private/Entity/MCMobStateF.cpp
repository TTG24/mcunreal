#include "Entity/MCMobStateF.h"
#include "Engine/World.h"
#include "Entity/MCBabyDims.h"
#include "Entity/MCEntityKeys.generated.h"
#include "Entity/MCEyeHeight.h"
#include "Entity/MCObjectVisual.h"
#include "Net/MCConnection.h"
#include "Sound/MCSoundLoops.h"
#include "World/MCItemModels.h"
#include "World/MCWorldManager.h"

namespace
{
enum class EMob : uint8 { None, Plain, Dragon, Wither, Cube, Witch, Raider, Ghast };
EMob MobOf(const FString& Type)
{
	static const TMap<FString, EMob> All = { { TEXT("blaze"), EMob::Plain }, { TEXT("ghast"), EMob::Ghast }, { TEXT("slime"), EMob::Cube }, { TEXT("magma_cube"), EMob::Cube }, { TEXT("ender_dragon"), EMob::Dragon }, { TEXT("wither"), EMob::Wither }, { TEXT("sulfur_cube"), EMob::Cube }, { TEXT("witch"), EMob::Witch }, { TEXT("evoker"), EMob::Raider }, { TEXT("illusioner"), EMob::Raider }, { TEXT("vindicator"), EMob::Raider }, { TEXT("pillager"), EMob::Raider } }; return All.FindRef(Type);
}
bool Sits(int32 Phase) { return (Phase >= 5 && Phase <= 7) || Phase == 10; } // breathes, looks around, roars, hovers
float Turn(float From, float To, float Most) { return From + FMath::Clamp(FMath::FindDeltaAngleDegrees(From, To), -Most, Most); }
float HealthOf(const FMCEntityRecord& R, float Otherwise) { const FMCMetaValue* V = R.Metadata.Find(MCKey::LivingEntity::DATA_HEALTH_ID); return V && V->Floats.Num() ? V->Floats[0] : Otherwise; }
}

bool FMCMobStateF::Handles(const FString& Type) { return MobOf(Type) != EMob::None; }
void FMCMobStateF::Dragon(const FMCEntityRecord& R, const FVector& Moved)
{
	bA = HealthOf(R, 1) <= 0; bHurt = R.HurtTime > 0; Phase = MCMob_Int(R, MCKey::EnderDragon::DATA_PHASE, 10); Me.To(R.Pos, PathAt < 0 && !Dying); if (bA) ++Dying; const UMCConnection* C = MCSound_Connection();
	if (!bA && C && R.RandStream.RandRange(0, 9) == 0) // looks for the nearest crystal around its body
	{
		const FVector2f Box = MCEntity_Box(R); const FBox3d Near = FBox3d(R.Pos - FVector(Box.X / 2, 0, Box.X / 2), R.Pos + FVector(Box.X / 2, Box.Y, Box.X / 2)).ExpandBy(32); int32 Best = 0; double Least = MAX_dbl; for (const auto& E : C->EntityStore.Entities) if (E.Value.TypeName == TEXT("end_crystal") && Near.IsInsideOrOn(E.Value.Pos)) if (const double D = FVector::DistSquared(E.Value.Pos, R.Pos); D < Least) { Least = D; Best = E.Key; }
		if (Best != CrystalEid) { CrystalEid = Best; CrystalAge = -1; }
	}
	if (const FMCEntityRecord* E = CrystalEid && C ? C->EntityStore.Find(CrystalEid) : nullptr) { Crystal.To(E->Pos, CrystalAge < 0); ++CrystalAge; } else CrystalEid = bA ? CrystalEid : 0;
	if (bA) Flaps.To(Flaps.Now); else if (MCMob_Int(R, MCKey::Mob::DATA_MOB_FLAGS_ID) & 1) Flaps.To(0.5f); // without a will of its own it hangs still
	else { Flaps.To(Flaps.Now + (Sits(Phase) ? 0.1f : 0.2f * FMath::Pow(2.0f, (float)Moved.Y) / (1 + 10 * FMath::Sqrt((float)(Moved.X * Moved.X + Moved.Z * Moved.Z))))); if (PathAt < 0) for (auto& P : Path) P = { R.Pos.Y, R.Yaw }; PathAt = (PathAt + 1) & 63; Path[PathAt] = { R.Pos.Y, R.Yaw }; }
	const UWorld* W = GWorld.GetReference(); const UMCWorldManager* WM = W ? W->GetSubsystem<UMCWorldManager>() : nullptr; EggDistance = FVector::DistSquared(R.Pos, FVector(0.5, (WM ? WM->GetMotionHeight(0, 0) : -1) + 0.5, 0.5));
}
void FMCMobStateF::Wither(const FMCEntityRecord& R)
{
	bA = HealthOf(R, 300) <= 150; Value = MCMob_Int(R, MCKey::WitherBoss::DATA_ID_INV); const UMCConnection* C = MCSound_Connection(); for (int32 I = 0; I < 2; ++I) // the side heads look at whom they shoot at
	{
		const int32 Eye = MCMob_Int(R, MCKey::WitherBoss::DATA_TARGET_B + I); const FMCEntityRecord* At = Eye > 0 && C ? (Eye == C->JoinGamePlayerId ? &C->Self : C->EntityStore.Find(Eye)) : nullptr; if (!At) { HeadYaw[I] = Turn(HeadYaw[I], R.Yaw, 10); continue; }
		const double A = FMath::DegreesToRadians(R.Yaw + 180 * I); const FVector Way = At->Pos + FVector(0, MCEntity_EyeHeight(*At), 0) - R.Pos - FVector(1.3 * FMath::Cos(A), 2.2, 1.3 * FMath::Sin(A)) * R.Scale(); HeadPitch[I] = Turn(HeadPitch[I], -(float)FMath::RadiansToDegrees(FMath::Atan2(Way.Y, FVector2D(Way.X, Way.Z).Size())), 40); HeadYaw[I] = Turn(HeadYaw[I], (float)FMath::RadiansToDegrees(FMath::Atan2(Way.Z, Way.X)) - 90, 10);
	}
}
void FMCMobStateF::Tick(const FMCEntityRecord& R, const FString& Type, bool bOnGround, const FVector& Moved, float)
{
	Eid = R.Eid;
	switch (MobOf(Type))
	{
	case EMob::Dragon: Dragon(R, Moved); break;
	case EMob::Wither: Wither(R); break;
	case EMob::Cube: // flat when it lands, long when it jumps
	{
		const int32 Fuse = MCMob_Int(R, MCKey::SulfurCube::MAX_FUSE, -1); if (Fuse != Told) Value = Told = Fuse; if (Value > 0) --Value; Size = MCMob_Int(R, MCKey::AbstractCubeMob::ID_SIZE, 1); Squish.To((Squish.Now + Pull) / 2); if (bOnGround != bA) Pull = bOnGround ? -0.5f : 1; bA = bOnGround; Pull *= Type == TEXT("magma_cube") ? 0.9f : 0.6f; break;
	}
	case EMob::Witch: bA = !R.Equip[0].IsEmpty(); bB = bA && MCItemModels::NameOf(R.Equip[0].ItemId) == TEXT("potion"); break;
	case EMob::Raider: bA = R.Vehicle != 0; break;
	case EMob::Ghast: bA = MCMob_Int(R, MCKey::Ghast::DATA_IS_CHARGING) != 0; break;
	default: break;
	}
}
void FMCMobStateF::Extract(const FString& Type, float Partial, float, mcm::RenderState& S) const
{
	switch (MobOf(Type))
	{
	case EMob::Dragon:
		S.flapTime = Flaps.At(Partial); S.deathTime = Dying ? Dying + Partial : 0; S.hasRedOverlay = bHurt; S.isLandingOrTakingOff = Phase == 3 || Phase == 4; S.isSitting = Sits(Phase); S.distanceToEgg = EggDistance; S.partialTicks = bA ? 0 : Partial; for (int32 I = 0; I < 64; ++I) S.flightHistory[I] = Path[(PathAt - I) & 63];
		S.hasBeamOffset = CrystalEid != 0; if (S.hasBeamOffset) { const FVector To = Crystal.At(Partial) - Me.At(Partial); S.beamOffset = { To.X, To.Y + MCCrystal_Bob(CrystalAge + Partial), To.Z }; } break;
	case EMob::Wither: S.invulnerableTicks = Value > 0 ? Value - Partial : 0; S.isPowered = bA; for (int32 I = 0; I < 2; ++I) { S.xHeadRots[I] = HeadPitch[I]; S.yHeadRots[I] = HeadYaw[I]; } break;
	case EMob::Cube: S.squish = Squish.At(Partial); S.size = Size; S.fuseRemainingTicks = Value >= 0 ? Value - Partial + 1 : 0; break;
	case EMob::Witch: S.entityId = Eid; S.isHoldingItem = bA; S.isHoldingPotion = bB; break;
	case EMob::Raider: S.isRiding = bA; break;
	case EMob::Ghast: S.isCharging = bA; break;
	default: break;
	}
}
