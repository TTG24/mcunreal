#pragma once

#include "CoreMinimal.h"
#include "Math/RandomStream.h" // FRandomStream (per-entity RandStream)
#include "Net/MCBuffer.h"
#include "Net/MCProtocol.h" // FMCTickRateManager (freeze gate for tickEntities)
#include "Gui/MCGuiOps.h" // FMCRichText

// ---------------------------------------------------------------------------
// MC 26.4 entity net layer (TASK-P4). Positions in MC space (doubles), Yaw/Pitch
// degrees (MC convention: yaw 0 = +Z south, clockwise-positive). All wire formats
// cite m264/c264 sources under <java-source>.
//
// FMCEntityRecord replicates:
//  - Entity + SteppedInterpolationHandler client-side interpolation
//    (m264 SteppedInterpolationHandler.java:38-153, EntityType.java:473 updateInterval=3)
//  - LivingEntity head-yaw lerp (LivingEntity.java:3282-3284 lerpHeadTo, :3037-3039 tick,
//    :4021-4022 lerpHeadRotationStep)
// ---------------------------------------------------------------------------

struct FMCFireworkExplosion;
namespace mcp { struct ParticleOptions; }

struct FMCMetaValue
{
	int32 SerializerId = 0;    // EntityDataSerializers.java:164-206 registration order
	FGuid UuidUnused;          // RESOLVABLE_PROFILE game-profile UUID (consumed, not stored)
	int32 IntVal = 0;          // BYTE/INT/DIRECTION/POSE/variant holder ids etc.
	int64 LongVal = 0;         // LONG / BLOCK_POS packed / OPTIONAL_GLOBAL_POS
	TArray<int32> IntArr;      // VILLAGER_DATA (3 varints) etc.
	TArray<float> Floats;      // FLOAT, ROTATIONS(3), VECTOR3(3), QUATERNION(4)
	FString Str;               // STRING / COMPONENT (tag consumed, text not extracted)
	// P4F ITEM_STACK (serializer 7): count + item wire id captured by SkipItemStack.
	int32 ItemId = 0;          // Items.java declaration-order wire id (e.g. diamond 1035)
	int32 ItemCount = 0; TSharedPtr<struct FMCPackComps> Pack; FString Trim; // World/MCPackItems.h; the TRIM material
	int32 Dye = -1; bool bFoil = false;                       // ITEM_STACK: DYED_COLOR, hasFoil()
	bool bHasPotion = false; int32 PotionColor = -1;        // ITEM_STACK: POTION_CONTENTS (Potion.java:25-26), for the item tint
	TArray<int32> FireworkExplosion;                       // ITEM_STACK: FIREWORK_EXPLOSION colors (Firework.java:26-27), for the firework star tint
	TArray<TPair<FString, int32>> BannerPatterns; int32 BaseColor = -1; // ITEM_STACK: BANNER_PATTERNS layers (BannerPatternLayers.java:88-89) + BASE_COLOR DyeColor ordinal (DataComponents.java:326-328), Q337 per framed/dropped stack
	int32 MapId = -1;                                         // ITEM_STACK: MAP_ID component (map_id VARINT, MCConnection.cpp:1694), -1 = no map picture
	TSharedPtr<TArray<FMCFireworkExplosion>> Fireworks;       // ITEM_STACK: the FIREWORKS component
	TSharedPtr<struct FMCProfile> Profile;                    // RESOLVABLE_PROFILE (Entity/MCSkins.h)
	TSharedPtr<FMCRichText> Rich;                             // COMPONENT, present OPTIONAL_COMPONENT
	TSharedPtr<TArray<mcp::ParticleOptions>> Particles;       // PARTICLE, PARTICLES
};

struct FMCEntityStep
{
	FVector Pos = FVector::ZeroVector;
	float Yaw = 0.0f;
	float Pitch = 0.0f;
	float Weight = 0.0f; // SteppedInterpolationHandler.Step weight (ticks or updateInterval)
};

// NewMinecartBehavior.MinecartStep (NewMinecartBehavior.java:555-570): Vec3 position + Vec3 movement + yRot/xRot (ROTATION_BYTE) + weight.
struct FMCMinecartStep
{
	FVector Pos = FVector::ZeroVector;
	FVector Movement = FVector::ZeroVector;
	float YRot = 0.0f, XRot = 0.0f, Weight = 0.0f;
};

// NewMinecartBehavior lerp state replica (NewMinecartBehavior.java:36-40 field initializers).
// getCurrentLerpStep's memo cache (:33-35) omitted: it only shortcuts repeated identical computations.
struct FMCMinecartLerp
{
	int32 LerpDelay = 0;                          // :36 lerpDelay = 0
	TArray<FMCMinecartStep> LerpSteps;            // :37 incoming steps (CL.handleMinecartAlongTrack :705-712 addAll)
	TArray<FMCMinecartStep> CurrentSteps;         // :38 currentLerpSteps
	double TotalWeight = 0.0;                     // :39 currentLerpStepsTotalWeight
	FMCMinecartStep OldLerp;                      // :40 oldLerp = MinecartStep.ZERO (all-zero fields)
};

struct FMCEquipItem { int32 ItemId = -1, Count = 0, Dye = -1, MapId = -1, Damage = 0; TSharedPtr<struct FMCPackComps> Pack; bool bFoil = false; FString CustomName; FString TrimMaterial, TrimPattern; // TRIM component: minecraft:trim_material / trim_pattern registry names without "minecraft:" (MC_COMP_TRIM, MCConnection.cpp), empty = no trim; drawn by Gear_ArmorPiece (EquipmentLayerRenderer.java:92-101)
 TArray<TPair<FString, int32>> BannerPatterns; int32 BaseColor = -1; // BANNER_PATTERNS layers (pattern name without "minecraft:", DyeColor ordinal 0-15, BannerPatternLayers.java:88-89); BASE_COLOR DyeColor ordinal, -1 none (DataComponents.java:326-328, ShieldSpecialRenderer.java:52)
 TSharedPtr<TArray<FMCFireworkExplosion>> Fireworks; uint8 Charged = 0; bool bHasPotion = false; int32 PotionColor = -1; TArray<int32> FireworkExplosion; bool IsEmpty() const { return Count <= 0 || ItemId <= 0; } }; // Dye: DYED_COLOR 0xRRGGBB, -1 none; CustomName: Q156 custom_name component (frame name tag); Charged: charged_projectiles 0 none, 1 arrow, 2 firework (FMC_InvSkipCompPayload MCConnection.cpp:2354); FireworkExplosion: FIREWORK_EXPLOSION colors for the star tint
bool MC_ReadItemPatch(class FMCReader& R, const TMap<FString, TArray<TPair<FString, FNbtTag>>>* Regs, FMCEquipItem* Out); // DataComponentPatch, in Net/MCConnection.cpp

// Illusioner.java:48-49, :93-128: where the four mirror pictures are. Offsets [0] = the old, [1] = the new.
struct FMCIllusions
{
	int32 Ticks = 0; FVector Offsets[2][4] = { { FVector::ZeroVector, FVector::ZeroVector, FVector::ZeroVector, FVector::ZeroVector }, { FVector::ZeroVector, FVector::ZeroVector, FVector::ZeroVector, FVector::ZeroVector } };
	FVector At(int32 I, float Partial) const // getIllusionOffsets (:134-149)
	{
		if (Ticks <= 0) return Offsets[1][I];
		const double S = FMath::Pow((double)((Ticks - Partial) / 3.0f), 0.25); return Offsets[1][I] * (1.0 - S) + Offsets[0][I] * S;
	}
};

struct FMCEntityRecord
{
	int32 Eid = 0; uint32 MetaSerial = 0; // one more with every value the server sends into Metadata
	FString TypeName; // resolved from minecraft:entity_type registry wire order
	int32 TypeNetId = 0;
	int32 ObjectData = 0; // ADD_ENTITY data: owner id, block state or facing
	FGuid Uuid;

	FVector Pos = FVector::ZeroVector;   // authoritative MC position (entity.position())
	FVector Delta = FVector::ZeroVector; // deltaMovement (lerpMotion / SetEntityMotion)
	FVector DeltaBase = FVector::ZeroVector; // VecDeltaCodec base (Entity.syncPacketPositionCodec :364-366)
	double AccelerationPower = 0.1; // AbstractHurtingProjectile.accelerationPower (AbstractHurtingProjectile.java:24); ClientboundProjectilePowerPacket play 0x8B updates it (ClientPacketListener.java:2302-2307)
	float Yaw = 0.0f;
	float Pitch = 0.0f;
	float HeadYaw = 0.0f;
	bool bOnGround = false;
	FVector PosO = FVector::ZeroVector; float YawO = 0.0f, PitchO = 0.0f, HeadYawO = 0.0f; bool bHasOld = false; // xo, yRotO, xRotO, yHeadRotO: the rendered pose when this tick began (Entity.commonTick), set by TickInterpolation
	mutable float BodyYaw = 0.0f; mutable bool bBodyYaw = false; // yBodyRot of the visual, written every tick

	TMap<int32, FMCMetaValue> Metadata; // synched entity data key -> value

	// --- SteppedInterpolationHandler.InterpolationData replica ---
	bool bInterpolating = false;              // hasActiveInterpolation: remainingTicks > 0 (:80-82)
	TArray<FMCEntityStep> Steps;               // remainingSteps deque (front = next)
	FVector CurStepPos = FVector::ZeroVector;  // currentStepPosRot.position()
	float CurStepYaw = 0.0f, CurStepPitch = 0.0f;
	float RemainingTicks = 0.0f;              // reset to interpolationSteps(3) on start (:55)
	float TotalWeight = 0.0f;
	// Previous interpolation target (interpolationData.set(endPos,yRot,xRot) :53; compared in
	// startInterpolating :47-52 to decide single addStep vs addSteps)
	FVector TargetEnd = FVector::ZeroVector;
	float TargetYaw = 0.0f, TargetPitch = 0.0f;

	// --- Head yaw lerp (LivingEntity) ---
	int32 LerpHeadSteps = 0;
	double LerpYHeadRot = 0.0;

	// --- what packets other than the data packet say ---
	TMap<int32, double> Attr;              // synced attributes by registry id (Attributes.java order), value with modifiers
	double AttrOr(int32 Id, double Default) const { const double* V = Attr.Find(Id); return V ? *V : Default; }
	float Scale() const { return (float)FMath::Clamp(AttrOr(30, 1.0), 0.0625, 16.0); } // LivingEntity.getScale
	FMCEquipItem Equip[8];                 // EquipmentSlot ordinal: 0 main hand, 1 off hand, 2 feet, 3 legs, 4 chest, 5 head, 6 body, 7 saddle
	int32 LeashHolder = 0, Vehicle = 0;    // entity ids, 0 none
	mutable float WalkPos = 0.0f, WalkSpeed = 0.0f; // walkAnimation of the visual, written every tick
	float VehicleWalkPos = -1.0f;          // walkAnimation.position of the living vehicle, below 0 when there is none
	TArray<int32> Passengers;
	int32 SwingSerial = 0, SwingHand = 0, SwingType = 1, SwingTicks = 6; // counts the swing packets; hand, SwingAnimationType and duration of the last one
	TArray<uint8> Events;                  // entity event bytes not yet handed to the visual

	// --- P4F animation / damage / ambient state ---
	struct { int32 AgeTicks = 0; float BobOffset = 0.0f; } Anim; // dropped items: how long it lies there and where its bobbing starts
	FVector LastAnimPos = FVector::ZeroVector; // pos at previous 20Hz anim step (walk distance)
	float AnimTickAccum = 0.0f;            // engine-dt accumulator; anim steps at fixed 20Hz
	int32 HurtTime = 0;                    // LivingEntity.hurtTime (ticks; :2075, :1894-1898)
	int32 DeathTime = 0;                   // LivingEntity.deathTime (red overlay keeps flashing)
	int32 AmbientSoundTime = 0;            // Mob.ambientSoundTime (Mob.java:127)
	mutable int64 ArmLastHit = 0;          // ArmorStand.lastHit (ArmorStand.java:91): the game time of the client-side event 32 (:348-356), written by the state Tick (const R&, the WalkPos :120 mutable precedent); 0 = never hit, the Java field default
	mutable TSharedPtr<struct FMCIllusions> Illusions; // Illusioner.clientSideIllusionOffsets, made by the tick of MCEntityParticlesB.cpp
	FRandomStream RandStream;              // per-entity MC-style RNG for ambient/hurt pitch

	bool IsInterpolating() const { return RemainingTicks > 0.0f; }
	// The entity's own movement on top of a running interpolation shifts the whole path (AbstractInterpolationHandler.adjustInterpolationTargetFromDeltas).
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

	// --- TickRateManager freeze gate (ClientLevel.tickEntities :467-473) ---
	// Set every client tick by the controller (TickEntities); null TickManager = no gate.
	const FMCTickRateManager* TickManager = nullptr;
	int32 PlayerEid = 0;               // JoinGamePlayerId: never frozen (entity instanceof Player, TickRateManager.java:64)
	TArray<int32> PlayerRideChain;     // vehicle ids up the local player's ride chain (countPlayerPassengers, Entity.java:3683-3685)
	bool IsEntityFrozen(const FMCEntityRecord& E) const;

	FMCEntityRecord* Find(int32 Eid) { return Entities.Find(Eid); }
	const FMCEntityRecord* Find(int32 Eid) const { return Entities.Find(Eid); }
	FMCEntityRecord* GetOrAdd(int32 Eid);
	void Remove(int32 Eid); // Entity.setRemoved: leaves its vehicle, its passengers stop riding
	void Clear() { Entities.Reset(); MinecartLerps.Reset(); }

	// Registry lookup: network id (0-based wire order) -> entry name. Empty if unknown.
	FString ResolveRegistryName(const FString& RegistryId, int32 NetId) const;

	// --- Interpolation state machine (SteppedInterpolationHandler replica) ---

	// Entity.snapTo (Entity.java:1849-1855): set pos/rot, cancel interpolation.
	void SnapTo(FMCEntityRecord& E, const FVector& Pos, float Yaw, float Pitch);

	// Entity.moveOrInterpolateTo -> AbstractInterpolationHandler.interpolateTo (:35-46)
	// -> SteppedInterpolationHandler.startInterpolating (:38-56).
	// PathSteps: empty = PositionPath.of(current render pos) (rotation-only moves);
	// otherwise the decoded path steps (Linear = single step, weight filled below).
	// bLinearPath: single-step linear path (weight = updateInterval).
	// bStepped: multi-step path with per-step weights = tickOffset.
	void StartInterpolating(FMCEntityRecord& E, const TArray<FMCEntityStep>& PathSteps,
		const FVector& EndPos, float Yaw, float Pitch, bool bHasRotation,
		bool bStepped, bool bStartImmediately, int32 UpdateInterval = 0, int32 InterpolationSteps = -1); // defaults: what the entity type uses

	// One client tick (20Hz). advance(1) per record (SteppedInterpolationHandler :82-89)
	// + head yaw lerp step (LivingEntity :3037-3039).
	void TickInterpolation();

	// NewMinecartBehavior.tick client branch (:58-62) -> lerpClientPositionAndRotation (:65-88):
	// advance lerpDelay, swap in queued steps, write the lerped pose into E.Pos/Delta/Yaw/Pitch.
	void TickMinecartLerp(FMCEntityRecord& E, FMCMinecartLerp& L);
	static bool CartStepAt(const FMCMinecartLerp& L, float PartialTick, FMCMinecartStep& Out); // getCurrentLerpStep and the getCartLerp... on it; false: !cartHasPosRotLerp
	bool CartAt(const FMCEntityRecord& E, float Partial, FMCMinecartStep& Out) const;          // where a cart of the improved kind is drawn in this frame: along its track, not on the straight line between two ticks (AbstractMinecartRenderer.java:119-130)
	FVector CartOffset(int32 VehicleEid, float Partial) const;                                 // EntityRenderState.passengerOffset (EntityRenderer.java:172-180, Camera.java:255-265): what its riders and the camera add

	// LivingEntity.lerpHeadTo (:3282-3284)
	void LerpHeadTo(FMCEntityRecord& E, float YHeadRot);

	// Mth.packDegrees/unpackDegrees (Mth.java:172-178): byte -> degrees.
	static float UnpackDegrees(int8 Rot) { return (float)Rot * 360.0f / 256.0f; }

	// --- Wire parsers (consume from FMCReader, exact 26.4 layouts) ---

	// LpVec3.read (LpVec3.java:24-39)
	static FVector ReadLpVec3(FMCReader& R);

	// ClientboundMoveEntityPacket pos delta: VecDelta.read(stepCount) (VecDelta.java:22-49)
	// then decode against E.DeltaBase (VecDeltaCodec.java:31-40), updating base per step
	// (VecDelta.Stepped.decode :100-115). Outputs PositionPath steps + end pos.
	// Linear: OutSteps empty, OutEnd = decoded pos. Stepped: OutSteps per-step decoded.
	static void ReadVecDelta(FMCReader& R, FMCEntityRecord& E, int32 StepCount,
		bool& bOutStartImmediately, TArray<FMCEntityStep>& OutSteps, FVector& OutEnd);

	// PositionPath (PositionPath.java): VarInt type (0=LINEAR: 3 doubles; 1=STEPPED:
	// VarInt count + steps(3 doubles + VarInt tickOffset) + bool startImmediately).
	static void ReadPositionPath(FMCReader& R, TArray<FMCEntityStep>& OutSteps,
		FVector& OutEnd, bool& bOutStartImmediately, bool& bOutStepped);

	// ClientboundSetEntityDataPacket frame (ClientboundSetEntityDataPacket.java:17-43):
	// loop UByte key (255 = end) -> DataValue.read (SynchedEntityData.java:222-244):
	// VarInt serializerId + payload per EntityDataSerializers.java:164-206 order.
	// Returns false on unknown serializer / desync (frame abandoned, logged loudly).
	static bool ReadMetadataFrame(FMCReader& R, FMCEntityRecord& E,
		const TMap<FString, TArray<TPair<FString, FNbtTag>>>* Regs);

	// DataComponentPatch (DataComponentPatch.java:64-90): VarInt posCount + VarInt negCount;
	// positives = type VarInt + per-type payload. Payload table best-effort by component
	// name from the synced data_component_type registry; unknown -> false (frame truncated).
	static bool SkipDataComponentPatch(FMCReader& R,
		const TMap<FString, TArray<TPair<FString, FNbtTag>>>* Regs);
	// P4F: captures count + item wire id instead of discarding (ItemEntity DATA_ITEM,
	// serializer 7 ITEM_STACK; SkipItemStack payload = VarInt count (<=0 empty) +
	// VarInt item id + DataComponentPatch).
	static bool SkipItemStack(FMCReader& R,
		const TMap<FString, TArray<TPair<FString, FNbtTag>>>* Regs,
		int32& OutCount, int32& OutItemId);
};

// What fluid the entity stands in right now, from the blocks at its position (defined in MCEntityActor.cpp).
struct FMCEntityFluid { bool bInWater = false, bInLava = false, bUnderWater = false; float WaterHeight = 0; double SurfaceY = 0; }; // SurfaceY: top of the water block doWaterSplashEffect asks (Entity.java:1736-1738)
FMCEntityFluid MCEntity_Fluid(const FMCEntityRecord& R);
