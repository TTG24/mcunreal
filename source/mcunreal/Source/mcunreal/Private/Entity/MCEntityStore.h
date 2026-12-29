// MCEntityStore.h: all creatures and things that the server has told about: where they are, what they wear, what else is known, and how they glide from place to place.
#pragma once

#include "CoreMinimal.h"
#include "Math/RandomStream.h" // FRandomStream (per-entity RandStream)
#include "Net/MCBuffer.h"
#include "Net/MCProtocol.h" // FMCTickRateManager (freeze gate for tickEntities)
#include "Gui/MCGuiOps.h" // FMCRichText

struct FMCFireworkExplosion;
struct FMCMoteSpec;

struct FMCMetaValue
{
	int32 SerializerId = 0;
	FGuid UuidUnused;          // RESOLVABLE_PROFILE game-profile UUID (consumed, not stored)
	int32 IntVal = 0;          // BYTE/INT/DIRECTION/POSE/variant holder ids etc.
	int64 LongVal = 0;         // LONG / BLOCK_POS packed / OPTIONAL_GLOBAL_POS
	TArray<int32> IntArr;      // VILLAGER_DATA (3 varints) etc.
	TArray<float> Floats;      // FLOAT, ROTATIONS(3), VECTOR3(3), QUATERNION(4)
	FString Str;               // STRING / COMPONENT (tag consumed, text not extracted)
	int32 ItemId = 0;
	int32 ItemCount = 0; TSharedPtr<struct FMCPackComps> Pack; FString Trim; // World/MCPackItems.h; the TRIM material
	int32 Dye = -1; bool bFoil = false;                       // ITEM_STACK: DYED_COLOR, hasFoil()
	bool bHasPotion = false; int32 PotionColor = -1;
	TArray<int32> FireworkExplosion;
	TArray<TPair<FString, int32>> BannerPatterns; int32 BaseColor = -1;
	int32 MapId = -1;                                         // ITEM_STACK: MAP_ID component (map_id VARINT, MCConnection.cpp:1694), -1 = no map picture
	TSharedPtr<TArray<FMCFireworkExplosion>> Fireworks;       // ITEM_STACK: the FIREWORKS component
	TSharedPtr<struct FMCProfile> Profile;                    // RESOLVABLE_PROFILE (Entity/MCSkins.h)
	TSharedPtr<FMCRichText> Rich;                             // COMPONENT, present OPTIONAL_COMPONENT
	TSharedPtr<TArray<FMCMoteSpec>> Particles;       // PARTICLE, PARTICLES
};

struct FMCEntityStep
{
	FVector Pos = FVector::ZeroVector;
	float Yaw = 0.0f;
	float Pitch = 0.0f;
	float Weight = 0.0f; // SteppedInterpolationHandler.Step weight (ticks or updateInterval)
};

struct FMCMinecartStep
{
	FVector Pos = FVector::ZeroVector;
	FVector Movement = FVector::ZeroVector;
	float YRot = 0.0f, XRot = 0.0f, Weight = 0.0f;
};

struct FMCMinecartLerp
{
	int32 LerpDelay = 0;
	TArray<FMCMinecartStep> LerpSteps;
	TArray<FMCMinecartStep> CurrentSteps;
	double TotalWeight = 0.0;
	FMCMinecartStep OldLerp;
};

struct FMCEquipItem { int32 ItemId = -1, Count = 0, Dye = -1, MapId = -1, Damage = 0; TSharedPtr<struct FMCPackComps> Pack; bool bFoil = false; FString CustomName; FString TrimMaterial, TrimPattern;
 TArray<TPair<FString, int32>> BannerPatterns; int32 BaseColor = -1;
 TSharedPtr<TArray<FMCFireworkExplosion>> Fireworks; uint8 Charged = 0; bool bHasPotion = false; int32 PotionColor = -1; TArray<int32> FireworkExplosion; bool IsEmpty() const { return Count <= 0 || ItemId <= 0; } };
bool MC_ReadItemPatch(class FMCReader& R, const TMap<FString, TArray<TPair<FString, FNbtTag>>>* Regs, FMCEquipItem* Out); // DataComponentPatch, in Net/MCConnection.cpp

struct FMCIllusions
{
	int32 Ticks = 0; FVector Offsets[2][4] = { { FVector::ZeroVector, FVector::ZeroVector, FVector::ZeroVector, FVector::ZeroVector }, { FVector::ZeroVector, FVector::ZeroVector, FVector::ZeroVector, FVector::ZeroVector } };
	FVector At(int32 I, float Partial) const
	{
		if (Ticks <= 0) return Offsets[1][I];
		const double S = FMath::Pow((double)((Ticks - Partial) / 3.0f), 0.25); return Offsets[1][I] * (1.0 - S) + Offsets[0][I] * S;
	}
};

struct FMCEntityRecord
{
	int32 Eid = 0; mutable uint64 MetaNew = 0; uint32 MetaSerial = 0; // one more with every value the server sends into Metadata
	FString TypeName; // resolved from minecraft:entity_type registry wire order
	int32 TypeNetId = 0;
	int32 ObjectData = 0; // ADD_ENTITY data: owner id, block state or facing
	FGuid Uuid;

	FVector Pos = FVector::ZeroVector;   // authoritative MC position (entity.position())
	FVector Delta = FVector::ZeroVector; // deltaMovement (lerpMotion / SetEntityMotion)
	FVector DeltaBase = FVector::ZeroVector;
	double AccelerationPower = 0.1;
	float Yaw = 0.0f;
	float Pitch = 0.0f;
	float HeadYaw = 0.0f;
	bool bOnGround = false;
	FVector PosO = FVector::ZeroVector; float YawO = 0.0f, PitchO = 0.0f, HeadYawO = 0.0f; bool bHasOld = false;
	mutable float BodyYaw = 0.0f; mutable bool bBodyYaw = false; // yBodyRot of the visual, written every tick

	TMap<int32, FMCMetaValue> Metadata; // synched entity data key -> value

	// --- SteppedInterpolationHandler.InterpolationData replica ---
	bool bInterpolating = false;
	TArray<FMCEntityStep> Steps;               // remainingSteps deque (front = next)
	FVector CurStepPos = FVector::ZeroVector;  // currentStepPosRot.position()
	float CurStepYaw = 0.0f, CurStepPitch = 0.0f;
	float RemainingTicks = 0.0f;
	float TotalWeight = 0.0f;
	FVector TargetEnd = FVector::ZeroVector;
	float TargetYaw = 0.0f, TargetPitch = 0.0f;

	// --- Head yaw lerp (LivingEntity) ---
	int32 LerpHeadSteps = 0;
	double LerpYHeadRot = 0.0;

	// --- what packets other than the data packet say ---
	TMap<int32, double> Attr;
	double AttrOr(int32 Id, double Default) const { const double* V = Attr.Find(Id); return V ? *V : Default; }
	float Scale() const { return (float)FMath::Clamp(AttrOr(30, 1.0), 0.0625, 16.0); }
	FMCEquipItem Equip[8];                 // EquipmentSlot ordinal: 0 main hand, 1 off hand, 2 feet, 3 legs, 4 chest, 5 head, 6 body, 7 saddle
	int32 LeashHolder = 0, Vehicle = 0;    // entity ids, 0 none
	mutable float WalkPos = 0.0f, WalkSpeed = 0.0f; // walkAnimation of the visual, written every tick
	float VehicleWalkPos = -1.0f;          // walkAnimation.position of the living vehicle, below 0 when there is none
	TArray<int32> Passengers;
	int32 SwingSerial = 0, SwingHand = 0, SwingType = 1, SwingTicks = 6; // counts the swing packets; hand, SwingAnimationType and duration of the last one
	TArray<uint8> Events;                  // entity event bytes not yet handed to the visual

	struct { int32 AgeTicks = 0; float BobOffset = 0.0f; } Anim; // dropped items: how long it lies there and where its bobbing starts
	FVector LastAnimPos = FVector::ZeroVector; // pos at previous 20Hz anim step (walk distance)
	float AnimTickAccum = 0.0f;            // engine-dt accumulator; anim steps at fixed 20Hz
	int32 HurtTime = 0;
	int32 DeathTime = 0;
	int32 AmbientSoundTime = 0;
	mutable int64 ArmLastHit = 0;
	mutable TSharedPtr<struct FMCIllusions> Illusions;
	FRandomStream RandStream;              // per-entity MC-style RNG for ambient/hurt pitch

	bool IsInterpolating() const { return RemainingTicks > 0.0f; }
	void MoveOnPath(const FVector& D) { Pos += D; if (IsInterpolating()) { CurStepPos += D; TargetEnd += D; for (FMCEntityStep& S : Steps) S.Pos += D; } }

	// Rendered pose = interpolated currentStepPosRot while interpolating, else authoritative.
	FVector GetRenderPos() const { return IsInterpolating() ? CurStepPos : Pos; }
	float GetRenderYaw() const { return IsInterpolating() ? CurStepYaw : Yaw; }
	float GetRenderPitch() const { return IsInterpolating() ? CurStepPitch : Pitch; }
	float GetRenderHeadYaw() const { return HeadYaw; }

	// LivingEntity.DATA_HEALTH_ID is key 9 and always sent, because no living entity has the default of 1 (an interaction entity has its height there).
	bool IsLiving() const { const FMCMetaValue* V = Metadata.Find(9); return V && V->Floats.Num() == 1 && !TypeName.EndsWith(TEXT("interaction")); }
	float Health() const { return IsLiving() ? Metadata.Find(9)->Floats[0] : 0.0f; }
};

class FMCEntityStore
{
public:
	TMap<int32, FMCEntityRecord> Entities;
	TMap<int32, FMCMinecartLerp> MinecartLerps; // per-minecart NewMinecartBehavior lerp state, keyed by entity id

	// Registry sync data (wire order = network id order), owned by UMCConnection.
	// Used to resolve entity type names ("minecraft:entity_type") and data component
	// names for item-stack patches ("minecraft:data_component_type").
	const TMap<FString, TArray<TPair<FString, FNbtTag>>>* Registries = nullptr;

	bool bDebugLog = false;

	const FMCTickRateManager* TickManager = nullptr;
	int32 PlayerEid = 0;
	TArray<int32> PlayerRideChain;
	bool IsEntityFrozen(const FMCEntityRecord& E) const;

	FMCEntityRecord* Find(int32 Eid) { return Entities.Find(Eid); }
	const FMCEntityRecord* Find(int32 Eid) const { return Entities.Find(Eid); }
	FMCEntityRecord* GetOrAdd(int32 Eid);
	void Remove(int32 Eid);
	void Clear() { Entities.Reset(); MinecartLerps.Reset(); }

	// Registry lookup: network id (0-based wire order) -> entry name. Empty if unknown.
	FString ResolveRegistryName(const FString& RegistryId, int32 NetId) const;

	// --- Interpolation state machine (SteppedInterpolationHandler replica) ---

	void SnapTo(FMCEntityRecord& E, const FVector& Pos, float Yaw, float Pitch);

	void StartInterpolating(FMCEntityRecord& E, const TArray<FMCEntityStep>& PathSteps,
		const FVector& EndPos, float Yaw, float Pitch, bool bHasRotation,
		bool bStepped, bool bStartImmediately, int32 UpdateInterval = 0, int32 InterpolationSteps = -1); // defaults: what the entity type uses

	void TickInterpolation();

	void TickMinecartLerp(FMCEntityRecord& E, FMCMinecartLerp& L);
	static bool CartStepAt(const FMCMinecartLerp& L, float PartialTick, FMCMinecartStep& Out); // getCurrentLerpStep and the getCartLerp... on it; false: !cartHasPosRotLerp
	bool CartAt(const FMCEntityRecord& E, float Partial, FMCMinecartStep& Out) const;
	FVector CartOffset(int32 VehicleEid, float Partial) const;

	void LerpHeadTo(FMCEntityRecord& E, float YHeadRot);

	static float UnpackDegrees(int8 Rot) { return (float)Rot * 360.0f / 256.0f; }

	// --- Wire parsers (consume from FMCReader, exact 26.4 layouts) ---

	static FVector ReadLpVec3(FMCReader& R);

	static void ReadVecDelta(FMCReader& R, FMCEntityRecord& E, int32 StepCount,
		bool& bOutStartImmediately, TArray<FMCEntityStep>& OutSteps, FVector& OutEnd);

	static void ReadPositionPath(FMCReader& R, TArray<FMCEntityStep>& OutSteps,
		FVector& OutEnd, bool& bOutStartImmediately, bool& bOutStepped);

	static bool ReadMetadataFrame(FMCReader& R, FMCEntityRecord& E,
		const TMap<FString, TArray<TPair<FString, FNbtTag>>>* Regs);

	static bool SkipDataComponentPatch(FMCReader& R,
		const TMap<FString, TArray<TPair<FString, FNbtTag>>>* Regs);
	static bool SkipItemStack(FMCReader& R,
		const TMap<FString, TArray<TPair<FString, FNbtTag>>>* Regs,
		int32& OutCount, int32& OutItemId);
};

// What fluid the entity stands in right now, from the blocks at its position (defined in MCEntityActor.cpp).
struct FMCEntityFluid { bool bInWater = false, bInLava = false, bUnderWater = false; float WaterHeight = 0; double SurfaceY = 0; };
FMCEntityFluid MCEntity_Fluid(const FMCEntityRecord& R);
