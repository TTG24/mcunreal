// Client-side movement sim of the mount the own player drives. See MCMountSim.h.
// Sources: <java-source> (m264 = common/server, c264 = client).
#include "Player/MCMountSim.h"
#include "Entity/MCEntityKeys.generated.h"
#include "Player/MCActions.h"
#include "World/MCItemModels.h"

// --- math helpers duplicated from MCPhysics.cpp:97-121 (file-static there, redefined here) ---
static const float* MCSinTable()
{
	static TArray<float> T = []
	{
		TArray<float> V; V.SetNumUninitialized(65536);
		for (int32 i = 0; i < 65536; ++i) V[i] = (float)FMath::Sin((double)i / 10430.378350470453);
		V[0] = 0.0f; V[16384] = 1.0f; V[32768] = 0.0f; V[49152] = -1.0f;
		return V;
	}();
	return T.GetData();
}
static float MSin(double I) { const float* T = MCSinTable(); return I >= 0.0 ? T[(int64)(I * 10430.378350470453 + 0.5) & 65535] : -T[(int64)(-I * 10430.378350470453 + 0.5) & 65535]; }
static float MCos(double I) { const float* T = MCSinTable(); return T[(int64)(FMath::Abs(I) * 10430.378350470453 + 16384.0 + 0.5) & 65535]; }
static constexpr float RAD = (float)(3.14159265358979323846 / 180.0);
static int32 IFloor(double V) { return (int32)FMath::FloorToDouble(V); }
static FVector Norm(const FVector& V) { const double L = V.Size(); return L < (double)1.0e-5f ? FVector::ZeroVector : V / L; }
static float ModFriction(float F, float M) { return FMath::Clamp(1.0f - (1.0f - F) * M, 0.0f, 1.0f); }

EMCMountKind FMCMountSim::KindOf(const FString& Type)
{
	// Camel.java:59, Pig.java:63, Strider.java:79, HappyGhast.java:56. AbstractHorse subclasses
	// (AbstractHorse.java:83) share the horse machinery: horse/donkey/mule/skeleton_horse/zombie_horse.
	if (Type == TEXT("camel") || Type == TEXT("camel_husk")) return MCMount_Camel;
	if (Type == TEXT("pig")) return MCMount_Pig;
	if (Type == TEXT("strider")) return MCMount_Strider;
	if (Type == TEXT("happy_ghast")) return MCMount_HappyGhast;
	if (Type == TEXT("nautilus") || Type == TEXT("zombie_nautilus")) return MCMount_Nautilus; // Nautilus.java:24, ZombieNautilus.java:37 extend AbstractNautilus
	return MCMount_Horse;
}

bool FMCMountSim::IsSaddled(const FMCEntityRecord& R)
{
	// Mob.isSaddled (Mob.java:864-866) -> hasValidEquippableItemForSlot(SADDLE) (:872-874). The record
	// holds no EQUIPPABLE component; the server only puts valid items in the slot, so presence suffices.
	return !R.Equip[7].IsEmpty(); // Equip[7] = saddle slot (MCEntityStore.h:87)
}

bool FMCMountSim::IsWearingBodyArmor(const FMCEntityRecord& R)
{
	// Mob.isWearingBodyArmor (Mob.java:868-870): BODY slot, the happy ghast harness.
	return !R.Equip[6].IsEmpty(); // Equip[6] = body slot
}

bool FMCMountSim::IsHolding(const FMCEntityRecord& R, int32 ItemId)
{
	// LivingEntity.isHolding (:2254-2260): main hand OR off hand. ItemId > 0 guards the unknown-item -1.
	if (ItemId <= 0) return false;
	return (!R.Equip[0].IsEmpty() && R.Equip[0].ItemId == ItemId)
		|| (!R.Equip[1].IsEmpty() && R.Equip[1].ItemId == ItemId);
}

int32 FMCMountSim::MetaInt(const FMCEntityRecord& R, int32 Key)
{
	const FMCMetaValue* V = R.Metadata.Find(Key);
	return V ? V->IntVal : 0;
}

int64 FMCMountSim::MetaLong(const FMCEntityRecord& R, int32 Key)
{
	const FMCMetaValue* V = R.Metadata.Find(Key);
	return V ? V->LongVal : 0;
}

bool FMCMountSim::MetaBool(const FMCEntityRecord& R, int32 Key)
{
	const FMCMetaValue* V = R.Metadata.Find(Key);
	return V && V->IntVal != 0; // BOOLEAN serializer stores IntVal 0/1 (MCEntityStore.h:27)
}

bool FMCMountSim::Drives(const FString& Type, const FMCEntityRecord& R, const FMCEntityRecord& Rider)
{
	// getControllingPassenger(): the first passenger must be the player (the Mob fallback, Mob.java:236-239,
	// only returns Mob passengers and Player is not a Mob), plus the per-class gear check.
	if (R.Passengers.Num() == 0 || R.Passengers[0] != Rider.Eid) return false;
	switch (KindOf(Type))
	{
		case MCMount_Horse: return IsSaddled(R); // AbstractHorse: saddle only (Mob.java:864-866)
		case MCMount_Camel: return IsSaddled(R);
		case MCMount_Nautilus: return IsSaddled(R); // AbstractNautilus.getControllingPassenger (:170-172): isSaddled && first passenger is Player
		case MCMount_Pig: // Pig.java:95-100: saddle + carrot_on_a_stick in a hand
			return IsSaddled(R) && IsHolding(Rider, MCItemModels::IdOf(TEXT("carrot_on_a_stick")));
		case MCMount_Strider: // Strider.java:219-224: saddle + warped_fungus_on_a_stick in a hand
			return IsSaddled(R) && IsHolding(Rider, MCItemModels::IdOf(TEXT("warped_fungus_on_a_stick")));
		case MCMount_HappyGhast: // HappyGhast.java:338-341: harness + !isOnStillTimeout; on the client
			return IsWearingBodyArmor(R) && !MetaBool(R, 19); // isOnStillTimeout = staysStill() (:537-539), key 19
	}
	return false;
}

void FMCMountSim::Start(const FString& Type, const FMCEntityRecord& R)
{
	Kind = KindOf(Type);
	TypeName = Type;
	Size = FMCGameplayData::Get().EntitySize(TEXT("minecraft:") + Type); // MCEntityMotion_Tick pattern
	Motion = FMCEntityMotion();
	Pos = R.Pos; PrevPos = Pos; Delta = R.Delta; YRot = R.Yaw; XRot = R.Pitch; PrevYRot = YRot; bOnGround = R.bOnGround;
	JumpScale = 0.0f; // AbstractHorse.playerJumpPendingScale default (:115)
	Speed = 0.0f; // LivingEntity.speed field default (:263)
	InputXxa = InputYya = InputZza = 0.0f;
	bJumping = false; // LivingEntity.jumping (:252)
	bEating = false; bStanding = false; bAllowStandSliding = false; StandCounter = 0;
	if (Kind == MCMount_Horse || Kind == MCMount_Camel)
	{
		const int32 Flags = MetaInt(R, 18); // AbstractHorse DATA_ID_FLAGS is a BYTE (:97, key 18)
		bEating = (Flags & 0x10) != 0;      // bit 16: setEating (:650-652), isEating (:207-209)
		bStanding = (Flags & 0x20) != 0;    // bit 32: setStanding (:654-658), isStanding (:211-213)
	}
	// createAttributes defaults, replaced below by what the server synced
	MoveSpeed = 0.225f; JumpStrength = 0.7f; FlyingSpeedAttr = 0.05f;
	switch (Kind)
	{
		case MCMount_Horse: MoveSpeed = 0.225f; JumpStrength = 0.7f; break; // AbstractHorse.createBaseHorseAttributes :360-368
		case MCMount_Camel: MoveSpeed = 0.09f; JumpStrength = 0.42f; break; // Camel.createAttributes :115-121
		case MCMount_Pig: MoveSpeed = 0.25f; break; // Pig.createAttributes :91-93
		case MCMount_Strider: MoveSpeed = 0.175f; break; // Strider.createAttributes :359-361
		case MCMount_HappyGhast: MoveSpeed = 0.05f; FlyingSpeedAttr = 0.05f; break; // HappyGhast.createAttributes :147-155
		case MCMount_Nautilus: MoveSpeed = TypeName == TEXT("zombie_nautilus") ? 1.1f : 1.0f; break; // AbstractNautilus.createAttributes :114 MOVEMENT_SPEED 1.0; ZombieNautilus.java:51-52 adds 1.1
	}
	MoveSpeed = (float)R.AttrOr(26, MoveSpeed); JumpStrength = (float)R.AttrOr(19, JumpStrength); FlyingSpeedAttr = (float)R.AttrOr(15, FlyingSpeedAttr); // Attributes.java order: 26 movement_speed, 19 jump_strength, 15 flying_speed
	DashCooldown = 0; // Camel.dashCooldown (:86) / AbstractNautilus.dashCooldown (:79)
	bDashing = MetaBool(R, Kind == MCMount_Nautilus ? 20 : 19); // DASH entity data: AbstractNautilus key 20 (MCEntityKeys.generated.h:12), Camel key 19 (:27)
	bCamelDashSynced = false; bNautilusDashSynced = false; // onSyncedDataUpdated skips the first DASH packet (Camel :621-628, AbstractNautilus :365-371)
	LastPoseChangeTick = MetaLong(R, 20); // Camel LAST_POSE_CHANGE_TICK key, default 0L (:127)
	LastFlags = MetaInt(R, 18); bLastDash = bDashing; LastSyncedPose = LastPoseChangeTick;
	bBoosting = false; BoostTime = 0; // ItemBasedSteering defaults (:19-20)
	BoostTimeTotal = MetaInt(R, 18); // pig/strider DATA_BOOST_TIME key 18 (Pig.java:115, Strider.java:131)
	LastBoostTotal = BoostTimeTotal; // seed: no spurious onSynced on the first tick
	bBoosting = BoostTimeTotal > 0; // onSynced semantics at spawn (ItemBasedSteering.java:27-34)
	bSuffocating = MetaBool(R, 19); // Strider DATA_SUFFOCATING key 19 (Strider.java:132)
	bStaysStill = MetaBool(R, 19); // HappyGhast STAYS_STILL key 19 (MCEntityKeys.generated.h:57)
	bWasJumping = false; JumpRidingTicks = 0; JumpRidingScale = 0.0f; // LocalPlayer.java:158-159
	Water = FMCMotionFluid(); Lava = FMCMotionFluid();
}