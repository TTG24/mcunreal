#include "Entity/MCRiders.h"
#include "Entity/MCBabyDims.h"
#include "Entity/MCModelRuntime.h"
#include "Player/MCActions.h"

// ---------------------------------------------------------------------------
// Passenger placement, ported from m264 (<java-source>).
// Client flow: Entity.rideTick (Entity.java:2443-2448) -> vehicle.positionRider
// (:2451-2461): rider pos = vehicle pos + getPassengerAttachmentPoint(passenger,
// vehicleDims, scale) - rider.getVehicleAttachmentPoint(vehicle) (:2466-2468).
// ---------------------------------------------------------------------------

namespace {

// Vec3.yRot (Vec3.java:245-252) with the attachment transform angle
// -yaw * PI/180 (EntityAttachments.transformPoint :77-79); Mth table trig.
FVector RotY(const FVector& P, float YawDeg)
{
	float A = -YawDeg * (float)(UE_DOUBLE_PI / 180.0);
	float C = mcm::Mth::cos((double)A);
	float S = mcm::Mth::sin((double)A);
	return FVector((float)(P.X * C + P.Z * S), P.Y, (float)(P.Z * C - P.X * S));
}

// AbstractHorse standAnim per entity id. Not synced (client-only anim,
// AbstractHorse.java:119), simulated in MCRiders_Tick from FLAG_STANDING.
TMap<int32, float> g_StandAnim;

bool IsHorseFamily(const FString& T) // AbstractHorse subclasses using the standAnim add (AbstractHorse.java:1016-1018); llama overrides it (Llama.java:453-455)
{
	return T == TEXT("horse") || T == TEXT("donkey") || T == TEXT("mule") || T == TEXT("skeleton_horse") || T == TEXT("zombie_horse");
}

bool IsBoat(const FString& T) { return T.EndsWith(TEXT("_boat")); }
bool IsChestBoat(const FString& T) { return T.Contains(TEXT("chest")); } // AbstractChestBoat subclasses: ChestBoat.java:9 (oak_/..._chest_boat), ChestRaft.java:9 (bamboo_chest_raft :191)
bool IsRaft(const FString& T) { return T.EndsWith(TEXT("_raft")); } // Raft subclasses (bamboo_raft :199, bamboo_chest_raft :191)
bool IsMinecart(const FString& T) { return T == TEXT("minecart") || T.EndsWith(TEXT("_minecart")); }
bool IsCubeMob(const FString& T) { return T == TEXT("slime") || T == TEXT("magma_cube") || T == TEXT("sulfur_cube"); } // AbstractCubeMob subclasses

// Animal subclasses that matter for boats/camels (Animal instanceof tests at
// AbstractBoat.java:147, :697 and Camel.java:488). Approximation of the
// EntityTypeTags/Animal hierarchy for rideable types.
bool IsAnimalType(const FString& T)
{
	static const TSet<FString> Animals = {
		TEXT("armadillo"), TEXT("axolotl"), TEXT("bee"), TEXT("camel"), TEXT("camel_husk"), TEXT("cat"),
		TEXT("cheetah"), TEXT("chicken"), TEXT("cow"), TEXT("donkey"), TEXT("fox"), TEXT("frog"), TEXT("goat"),
		TEXT("happy_ghast"), TEXT("horse"), TEXT("llama"), TEXT("mooshroom"), TEXT("mule"), TEXT("nautilus"),
		TEXT("ocelot"), TEXT("parrot"), TEXT("pig"), TEXT("rabbit"), TEXT("sheep"), TEXT("skeleton_horse"),
		TEXT("sniffer"), TEXT("strider"), TEXT("trader_llama"), TEXT("turtle"), TEXT("wolf"),
		TEXT("zombie_horse"), TEXT("zombie_nautilus")
	};
	return Animals.Contains(T);
}

// EntityTypeTags.CAN_TURN_IN_BOATS tag membership (AbstractBoat.java:638; tag JSON
// read from the jar): these riders keep their own yaw in boats.
bool CanTurnInBoats(const FString& T) { return T == TEXT("breeze"); // data/minecraft/tags/entity_type/can_turn_in_boats.json of the client jar
}

bool IsBaby(const FMCEntityRecord& V, const FString& T) { return MCEntity_IsBaby(V, T);
}

// LivingEntity.getAgeScale (:542-544 baby 0.5) with the per-class overrides.
float BabyAgeScale(const FString& T) { return MCBabyDims_AgeScale(T); }

// Vehicle dimensions for the attachment math. Adult box from the gameplay table
// (FMCGameplayData::EntitySize, MCActions.h:25); living vehicles scale by
// getAgeScale (LivingEntity.java:542-544 baby 0.5, Camel.getAgeScale :497-499
// baby 0.6), with the per-class baby/pose dimension overrides.
struct FRideDims { float Height = 0.0f; float AgeScale = 1.0f; bool bBaby = false; };

FRideDims GetRideDims(const FMCEntityRecord& V, const FString& T)
{
	const FVector2f Box = FMCGameplayData::Get().EntitySize(T); // width, height
	FRideDims D;
	D.Height = Box.Y;
	if (!V.IsLiving())
	{
		return D;
	}
	D.bBaby = IsBaby(V, T);
	if (T == TEXT("camel") || T == TEXT("camel_husk"))
	{
		D.AgeScale = D.bBaby ? 0.6f : 1.0f;
		// Camel.getDefaultDimensions :160-164; pose in metadata Entity.DATA_POSE=6, SITTING=10 (Pose.java:20).
		const FMCMetaValue* Pose = V.Metadata.Find(6);
		bool bSitting = Pose && Pose->IntVal == 10;
		if (D.bBaby) D.Height = bSitting ? 0.425f : 1.4f; // BABY_SITTING :83 / BABY standing :82
		else if (bSitting) D.Height = 2.375f - 1.43f; // ADULT_SITTING_DIMENSIONS :84 (sized(1.7, 2.375) :248)
	}
	else
	{
		D.AgeScale = D.bBaby ? BabyAgeScale(T) : 1.0f; // LivingEntity.getAgeScale :542-544 + per-class overrides
		const FMCBabyDims* Baby = D.bBaby ? MCBabyDims_Find(T) : nullptr;
		if (Baby) D.Height = Baby->Height; // per-class BABY_DIMENSIONS height
		else if (D.bBaby) D.Height = Box.Y * D.AgeScale; // LivingEntity.getDefaultDimensions :3737-3739 scales the type dims
	}
	if (IsCubeMob(T))
	{
		// AbstractCubeMob.getDefaultDimensions :262-264: type dims .scale(getSize()), NO age scaling; size in metadata ID_SIZE=18 (:8).
		const FMCMetaValue* M = V.Metadata.Find(18);
		float Size = M ? (float)M->IntVal : 1.0f;
		D.Height = Box.Y * Size;
	}
	return D;
}

// Mob.getMaxHeadYRot overrides among potential boat riders (Mob.java:775-777
// default 75; used by clampHeadRotationToBody :779-786). Armadillo scared -> 0
// (Armadillo.java:371-373), the scared flag is not tracked here.
float MaxHeadYRot(const FString& T)
{
	if (T == TEXT("axolotl") || T == TEXT("dolphin")) return 1.0f; // Axolotl.java:421-423, Dolphin.java:211-213
	if (T == TEXT("frog")) return 5.0f; // Frog.java:131-133
	if (T == TEXT("goat")) return 15.0f; // Goat.java:187-189
	if (T == TEXT("shulker")) return 180.0f; // Shulker.java:534-536
	if (T == TEXT("camel") || T == TEXT("camel_husk") || T == TEXT("breeze")) return 30.0f; // Camel.java:545-547, Breeze.java:249-251
	if (T == TEXT("armadillo")) return 32.0f; // Armadillo.java:371-373
	if (T == TEXT("ravager")) return 45.0f; // Ravager.java:130-132
	if (T == TEXT("sniffer")) return 50.0f; // Sniffer.java:418-420
	return 75.0f;
}

// Camel.getBodyAnchorAnimationYOffset (Camel.java:501-535), transition branch
// skipped: poseTime is client anim state, not synced (only LAST_POSE_CHANGE_TICK
// is, Camel.java:554-556).
float CamelAnchorY(const FMCEntityRecord& V, const FRideDims& D)
{
	double AgeSitYOffset = D.bBaby ? 0.09375 : 0.375; // :502
	double BaseSitOffset = (double)D.Height - AgeSitYOffset; // :503
	float SittingHeightDifference = D.AgeScale * 1.43f; // :504
	float VerticalDrop = SittingHeightDifference - D.AgeScale * 0.2f; // :505
	float BottomPoint = SittingHeightDifference - VerticalDrop; // :506 = AgeScale*0.2
	const FMCMetaValue* LastChange = V.Metadata.Find(20); // Camel.LAST_POSE_CHANGE_TICK
	bool bSitting = LastChange && LastChange->LongVal < 0; // isCamelSitting :554-556
	if (bSitting) BaseSitOffset += BottomPoint; // :530-532
	return (float)BaseSitOffset;
}

// Horse standAnim simulation step (AbstractHorse.java:585-598); returns standAnimO
// (the value positionRider uses). Standing flag FLAG_STANDING=32 (:101) in
// metadata AbstractHorse.DATA_ID_FLAGS=18.
float AdvanceStandAnim(int32 Eid, bool bStanding)
{
	float SA = g_StandAnim.FindOrAdd(Eid);
	float SAO = SA; // standAnimO = standAnim (:585)
	if (bStanding)
	{
		SA += (1.0f - SA) * 0.4f + 0.05f; // :589
		if (SA > 1.0f) SA = 1.0f; // :590-592
	}
	else
	{
		SA += (0.8f * SA * SA * SA - SA) * 0.6f - 0.05f; // :595
		if (SA < 0.0f) SA = 0.0f; // :596-598
	}
	g_StandAnim.Add(Eid, SA);
	return SAO;
}

// Entity.getDefaultPassengerAttachmentPoint (Entity.java:2478-2481): passenger
// index clamped into the type's PASSENGER points, yRot by the vehicle yaw.
FVector PassengerPoint(const FMCEntityRecord& V, const FString& VT,
	const FString& RT, int32 Index, float StandAnimO)
{
	const FRideDims D = GetRideDims(V, VT);

	if (IsBoat(VT) || IsRaft(VT))
	{
		// AbstractBoat.getPassengerAttachmentPoint :137-152 (overrides the table).
		float RideH = IsRaft(VT) ? D.Height * 0.8888889f : D.Height / 3.0f; // Raft.java:15-17 / Boat.java:15-17, ChestBoat.java:15-17
		float Off = IsChestBoat(VT) ? 0.15f : 0.0f; // AbstractChestBoat.getSinglePassengerXOffset :42-44 / AbstractBoat:627-629
		if (V.Passengers.Num() > 1)
		{
			Off = Index == 0 ? 0.2f : -0.6f; // :140-145 (index = indexOf(passenger))
			if (IsAnimalType(RT)) Off += 0.2f; // :147-149
		}
		return RotY(FVector(0.0f, RideH, Off), V.Yaw); // :152 .yRot(-yaw)
	}

	if (IsCubeMob(VT) && V.IsLiving())
	{
		// AbstractCubeMob.getPassengerAttachmentPoint :249-251: no yRot transform.
		const FMCMetaValue* M = V.Metadata.Find(18); // AbstractCubeMob.ID_SIZE :8
		float Size = M ? (float)M->IntVal : 1.0f;
		return FVector(0.0f, D.Height - 0.015625f * Size * D.AgeScale, 0.0f);
	}

	if (VT == TEXT("camel") || VT == TEXT("camel_husk"))
	{
		// Camel.getPassengerAttachmentPoint :478-493 (overrides the table).
		int32 Idx = FMath::Max(Index, 0); // :479 Math.max(indexOf, 0)
		bool bDriver = Idx == 0; // :480
		float Off = 0.5f; // :481
		float Height = CamelAnchorY(V, D); // :482 getBodyAnchorAnimationYOffset
		if (V.Passengers.Num() > 1)
		{
			if (!bDriver) Off = -0.7f; // :484-486
			if (IsAnimalType(RT)) Off += 0.2f; // :488-490
		}
		return RotY(FVector(0.0f, Height, Off * D.AgeScale), V.Yaw); // :493
	}

	// Default table path: Entity.getDefaultPassengerAttachmentPoint :2478-2481 ->
	// dimensions.attachments().getClamped(PASSENGER, index, vehicle.yRot)
	// (EntityAttachments.java:67-79). The scale param is NOT applied here (Entity.java:2474-2476);
	// a baby uses its BABY_DIMENSIONS row; a baby without a row has the adult dims
	// scaled by getAgeScale (LivingEntity.getDefaultDimensions :3737-3739), which
	// scales the attachment points too.
	const FMCRideTable& T = MCRiders_Table(VT);
	const FMCBabyDims* Baby = D.bBaby ? MCBabyDims_Find(VT) : nullptr;
	FVector P = FVector(0.0f, D.Height, 0.0f); // fallback AT_HEIGHT (EntityAttachment.java:25), dims height already in D.Height
	if (Baby && Baby->Passenger.Num() > 0)
	{
		int32 Clamped = FMath::Clamp(Index, 0, Baby->Passenger.Num() - 1); // EntityAttachments.getClamped :73
		P = Baby->Passenger[Clamped];
	}
	else if (T.bHasPassenger && T.Passenger.Num() > 0)
	{
		int32 Clamped = FMath::Clamp(Index, 0, T.Passenger.Num() - 1); // EntityAttachments.getClamped :73
		P = T.Passenger[Clamped] * D.AgeScale; // baby without a row: adult attachments scaled (:3737-3739); adult AgeScale is 1
	}
	FVector Out = RotY(P, V.Yaw); // transformPoint :77-79

	if (IsHorseFamily(VT))
	{
		// AbstractHorse.getPassengerAttachmentPoint :1016-1018: super + standAnim add (rotated).
		Out += RotY(FVector(0.0f, 0.15f * StandAnimO * D.AgeScale, -0.7f * StandAnimO * D.AgeScale), V.Yaw);
	}

	if (VT == TEXT("strider"))
	{
		// Strider.getPassengerAttachmentPoint :203-211: walk-anim bob.
		float AnimSpeed = FMath::Min(0.25f, V.WalkSpeed); // :205 Math.min(0.25F, walkAnimation.speed())
		float Offset = 0.12f * mcm::Mth::cos((double)(V.WalkPos * 1.5f)) * 2.0f * AnimSpeed; // :206-207 Mth.cos(position*1.5)*2*animSpeed
		Out += FVector(0.0f, Offset * D.AgeScale, 0.0f); // :208 vec3.add(0, offset*scale, 0)
	}

	if (IsMinecart(VT) && (RT == TEXT("villager") || RT == TEXT("wandering_trader")))
	{
		// AbstractMinecart.getPassengerAttachmentPoint :179-182: villager/trader riders use
		// LOWERED_PASSENGER_ATTACHMENT (0,0,0) (:52) instead of the super/table point.
		Out = FVector::ZeroVector;
	}

	return Out;
}

// Rider's own VEHICLE attachment point subtracted from the vehicle pos
// (Entity.positionRider :2457-2461, getVehicleAttachmentPoint :2466-2468:
// rider attachments.get(VEHICLE, 0, rider.yRot)).
FVector RiderVehicleOffset(const FMCEntityRecord& R, const FString& RT, const FMCEntityRecord& V)
{
	// A baby rider's own dims: its BABY_DIMENSIONS row, else adult dims scaled by
	// getAgeScale (LivingEntity.getDefaultDimensions :3737-3739).
	bool bRiderBaby = R.IsLiving() && IsBaby(R, RT);
	const FMCBabyDims* Baby = bRiderBaby ? MCBabyDims_Find(RT) : nullptr;
	float RiderWidth = Baby ? Baby->Width
		: FMCGameplayData::Get().EntitySize(RT).X * (bRiderBaby ? BabyAgeScale(RT) : 1.0f); // getBbWidth in the spider test (:174)
	float VehWidth = FMCGameplayData::Get().EntitySize(V.TypeName).X;
	if (RT == TEXT("spider") || RT == TEXT("cave_spider"))
	{
		// Spider.getVehicleAttachmentPoint :173-175 / CaveSpider :59-61: when riding something
		// at least as wide, (0, 0.3125|0.21875 * scale, 0) raw (no yRot); else the default.
		if (VehWidth <= RiderWidth)
		{
			// getScale() is the SCALE attribute, default 1 (LivingEntity.java:546-548); no record field.
			float H = RT == TEXT("spider") ? 0.3125f : 0.21875f;
			return FVector(0.0f, H, 0.0f);
		}
	}
	FVector P;
	if (Baby) P = Baby->bHasVehicle ? Baby->Vehicle : FVector::ZeroVector; // row attachments replace the table; VEHICLE fallback AT_FEET (EntityAttachment.java:24)
	else
	{
		const FMCRideTable& T = MCRiders_Table(RT);
		P = T.bHasVehicle ? T.Vehicle : FVector::ZeroVector; // fallback AT_FEET (EntityAttachment.java:24)
		if (bRiderBaby) P *= BabyAgeScale(RT); // baby without a row: adult attachments scaled (LivingEntity.getDefaultDimensions :3737-3739)
	}
	return RotY(P, R.Yaw); // transformPoint :77-79
}

// Position of one rider on its vehicle (Entity.positionRider :2457-2461 combined
// with getPassengerRidingPosition :2470-2472 / LivingEntity :4017-4019).
FVector PositionRiderImpl(const FMCEntityRecord& V, const FString& VT, const FMCEntityRecord& R,
	const FString& RT, int32 Index, float StandAnimO)
{
	FVector Pt = PassengerPoint(V, VT, RT, Index, StandAnimO);
	return V.Pos + Pt - RiderVehicleOffset(R, RT, V);
}

// AbstractBoat.positionRider rotation rules (:636-646 + clampRotation :680-694).
// The deltaRotation block (:639-642) is local player boat physics
// (inputLeft/inputRight, :596-624), never synced to other clients -> skipped.
void ClampBoatRotation(const FMCEntityRecord& V, const FString& VT, FMCEntityRecord& R, const FString& RT)
{
	if (CanTurnInBoats(RT)) return; // :638 EntityTypeTags.CAN_TURN_IN_BOATS
	int32 MaxPassengers = IsChestBoat(VT) ? 1 : 2; // AbstractChestBoat.getMaxPassengers :47-49 / AbstractBoat.getMaxPassengers :770-772
	float BodyYRot = V.Yaw; // getYRot (:699)
	if (IsAnimalType(RT) && V.Passengers.Num() == MaxPassengers)
	{
		BodyYRot += (R.Eid % 2 == 0 ? 90.0f : 270.0f); // calculatePassengerBodyYRot :696-700 (passenger.getId() % 2)
	}
	// setYBodyRot(passengerBodyYRot) (:682): yBodyRot has no record field; the body yaw
	// is BodyYRot itself for every rule below.
	if (RT != TEXT("player") && RT != TEXT("mannequin"))
	{
		// instanceof Mob (:683-686): yRot = body yaw, head clamped to it.
		R.Yaw = BodyYRot; // :684 setYRot(passengerBodyYRot)
		// Mob.clampHeadRotationToBody (Mob.java:779-786): delta = wrap(yBodyRot - headYRot),
		// target = clamp(delta, -limit, limit) with limit = getMaxHeadYRot(), headY += delta - target.
		float Limit = MaxHeadYRot(RT);
		float Delta = mcm::Mth::wrapDegrees(BodyYRot - R.HeadYaw);
		float Target = FMath::Clamp(Delta, -Limit, Limit);
		R.HeadYaw += Delta - Target;
	}
	else
	{
		// :688-692: non-Mob rider yaw clamped to +-105 of the body yaw.
		float Delta = mcm::Mth::wrapDegrees(R.Yaw - BodyYRot);
		float Target = FMath::Clamp(Delta, -105.0f, 105.0f);
		R.Yaw += Target - Delta;
	}
}

// Place one vehicle's passengers after it moved; recursion places the vehicle it
// rides itself first (Entity.rideTick :2443-2448 order).
void PlaceVehicle(TMap<int32, FMCEntityRecord>& Entities, int32 Vid, TSet<int32>& Visited)
{
	FMCEntityRecord* V = Entities.Find(Vid);
	if (!V || Visited.Contains(Vid)) return;
	Visited.Add(Vid);
	if (V->Vehicle != 0) PlaceVehicle(Entities, V->Vehicle, Visited);

	float StandAnimO = 0.0f;
	if (IsHorseFamily(V->TypeName))
	{
		// standAnim steps every client tick (AbstractHorse.java:585-598); positionRider
		// uses standAnimO. FLAG_STANDING=32 in metadata DATA_ID_FLAGS=18.
		const FMCMetaValue* Flags = V->Metadata.Find(18);
		StandAnimO = AdvanceStandAnim(V->Eid, Flags && (Flags->IntVal & 32) != 0);
	}

	for (int32 Index = 0; Index < V->Passengers.Num(); ++Index)
	{
		FMCEntityRecord* R = Entities.Find(V->Passengers[Index]);
		if (!R) continue;
		R->VehicleWalkPos = V->IsLiving() ? V->WalkPos : -1.0f;
		R->Pos = PositionRiderImpl(*V, V->TypeName, *R, R->TypeName, Index, StandAnimO);
		// Riders are placed, not interpolated: cancel any interpolation state
		// (SteppedInterpolationHandler replica, MCEntityStore.h:69-74).
		R->bInterpolating = false;
		R->RemainingTicks = 0.0f;
		R->Steps.Empty();
		if (IsBoat(V->TypeName) || IsRaft(V->TypeName))
		{
			ClampBoatRotation(*V, V->TypeName, *R, R->TypeName);
		}
		// AbstractHorse/Chicken positionRider copy yBodyRot to the rider
		// (AbstractHorse.java:908-913, Chicken.java:277-282): the record has no
		// yBodyRot field; the yaw rules above cover the visible effect.
		// Minecart.positionRider (:78-85) rotation-offset block is dead: it needs
		// player.shouldRotateWithMinecart(), which is always false (Player.java:2005-2007,
		// no overrides in m264).
		// AbstractBoat.onPassengerTurned (:703-706) only fires from the server-side
		// Entity.turn (Entity.java:499-511) and needs yRotO, which the record lacks.
	}
}

} // namespace

const FMCRideTable& MCRiders_Table(const FString& TypeName)
{
	// Every passengerAttachments / vehicleAttachment / ridingOffset / nameTagOffset
	// call in EntityTypes.java (line numbers cited). ridingOffset(f) attaches
	// VEHICLE (0, -f, 0) (EntityType.java:534-536); nameTagOffset(f) NAME_TAG (0, f, 0)
	// (:538-540); passengerAttachments(float y) PASSENGER (0, y, 0) (:514-520).
	static const TMap<FString, FMCRideTable> Table = [] {
		TMap<FString, FMCRideTable> M;
		auto PA = [](float Y) { FMCRideTable T; T.bHasPassenger = true; T.Passenger = { FVector(0.0f, Y, 0.0f) }; return T; };
		auto PA3 = [](float X, float Y, float Z) { FMCRideTable T; T.bHasPassenger = true; T.Passenger = { FVector(X, Y, Z) }; return T; };
		auto RO = [](float F) { FMCRideTable T; T.bHasVehicle = true; T.Vehicle = FVector(0.0f, -F, 0.0f); return T; };
		auto VA = [](float Y) { FMCRideTable T; T.bHasVehicle = true; T.Vehicle = FVector(0.0f, Y, 0.0f); return T; };
		auto NT = [](FMCRideTable T, float Y) { T.bHasNameTag = true; T.NameTagY = Y; return T; };

		M.Add(TEXT("allay"), RO(0.04f)); // :166
		M.Add(TEXT("bogged"), RO(-0.7f)); // :230
		M.Add(TEXT("cat"), PA(0.5125f)); // :252
		M.Add(TEXT("chest_minecart"), PA(0.1875f)); // :272
		M.Add(TEXT("chicken"), PA3(0.0f, 0.7f, -0.1f)); // :279
		M.Add(TEXT("command_block_minecart"), PA(0.1875f)); // :290
		M.Add(TEXT("cow"), PA(1.36875f)); // :294
		M.Add(TEXT("donkey"), PA(1.1125f)); // :332
		FMCRideTable Drowned = PA(2.0125f); Drowned.Vehicle = FVector(0.0f, 0.7f, 0.0f); Drowned.bHasVehicle = true; M.Add(TEXT("drowned"), Drowned); // :343-344
		M.Add(TEXT("elder_guardian"), PA(2.350625f)); // :357
		M.Add(TEXT("enderman"), PA(2.80625f)); // :366
		M.Add(TEXT("endermite"), PA(0.2375f)); // :375
		M.Add(TEXT("ender_dragon"), PA(3.0f)); // :381
		FMCRideTable Evoker = PA(2.0f); Evoker.Vehicle = FVector(0.0f, 0.6f, 0.0f); Evoker.bHasVehicle = true; M.Add(TEXT("evoker"), Evoker); // :401-402
		M.Add(TEXT("fox"), PA3(0.0f, 0.6375f, -0.25f)); // :456
		M.Add(TEXT("frog"), PA3(0.0f, 0.375f, -0.25f)); // :462
		FMCRideTable Frostbite = PA(2.0125f); Frostbite.Vehicle = FVector(0.0f, 0.7f, 0.0f); Frostbite.bHasVehicle = true; M.Add(TEXT("frostbite"), Frostbite); // :469-470
		M.Add(TEXT("furnace_minecart"), PA(0.1875f)); // :476
		FMCRideTable Ghast = PA(4.0625f); Ghast.Vehicle = FVector(0.0f, -0.5f, 0.0f); Ghast.bHasVehicle = true; M.Add(TEXT("ghast"), Ghast); // :484-485
		FMCRideTable HappyGhast; // :494-495 passengerAttachments(Vec3...) four points
		HappyGhast.bHasPassenger = true;
		HappyGhast.Passenger = { FVector(0.0f, 4.0f, 1.7f), FVector(-1.7f, 4.0f, 0.0f), FVector(0.0f, 4.0f, -1.7f), FVector(1.7f, 4.0f, 0.0f) };
		HappyGhast.bHasVehicle = true; HappyGhast.Vehicle = FVector(0.0f, -0.5f, 0.0f); // ridingOffset(0.5) :495
		M.Add(TEXT("happy_ghast"), HappyGhast);
		M.Add(TEXT("giant"), RO(-3.75f)); // :500
		M.Add(TEXT("goat"), PA(1.1125f)); // :517
		M.Add(TEXT("guardian"), PA(0.975f)); // :524
		M.Add(TEXT("hoglin"), PA(1.49375f)); // :530
		M.Add(TEXT("hopper_minecart"), PA(0.1875f)); // :534
		M.Add(TEXT("horse"), PA(1.44375f)); // :538
		FMCRideTable Husk = PA(2.075f); Husk.Vehicle = FVector(0.0f, 0.7f, 0.0f); Husk.bHasVehicle = true; M.Add(TEXT("husk"), Husk); // :545-546
		FMCRideTable Illusioner = PA(2.0f); Illusioner.Vehicle = FVector(0.0f, 0.6f, 0.0f); Illusioner.bHasVehicle = true; M.Add(TEXT("illusioner"), Illusioner); // :558-559
		M.Add(TEXT("llama"), PA3(0.0f, 1.37f, -0.3f)); // :624
		M.Add(TEXT("mannequin"), VA(0.6f)); // :667 vehicleAttachment(Vec3(0, 0.6, 0)), Avatar.java:17
		M.Add(TEXT("minecart"), PA(0.1875f)); // :676
		M.Add(TEXT("mooshroom"), PA(1.36875f)); // :680
		M.Add(TEXT("mule"), PA(1.2125f)); // :684
		M.Add(TEXT("nautilus"), PA(1.1375f)); // :690
		M.Add(TEXT("ocelot"), PA(0.6375f)); // :707
		M.Add(TEXT("parched"), RO(-0.7f)); // :737
		M.Add(TEXT("parrot"), PA(0.4625f)); // :741
		FMCRideTable Phantom = PA(0.3375f); Phantom.Vehicle = FVector(0.0f, 0.125f, 0.0f); Phantom.bHasVehicle = true; M.Add(TEXT("phantom"), Phantom); // :748-749
		M.Add(TEXT("pig"), PA(0.86875f)); // :754
		FMCRideTable Piglin = PA(2.0125f); Piglin.Vehicle = FVector(0.0f, 0.7f, 0.0f); Piglin.bHasVehicle = true; M.Add(TEXT("piglin"), Piglin); // :761-762
		FMCRideTable PiglinBrute = PA(2.0125f); PiglinBrute.Vehicle = FVector(0.0f, 0.7f, 0.0f); PiglinBrute.bHasVehicle = true; M.Add(TEXT("piglin_brute"), PiglinBrute); // :770-771
		FMCRideTable Pillager = PA(2.0f); Pillager.Vehicle = FVector(0.0f, 0.6f, 0.0f); Pillager.bHasVehicle = true; M.Add(TEXT("pillager"), Pillager); // :780-781
		M.Add(TEXT("ravager"), PA3(0.0f, 2.2625f, -0.0625f)); // :827
		M.Add(TEXT("silverfish"), PA(0.2375f)); // :851
		M.Add(TEXT("skeleton"), RO(-0.7f)); // :857
		M.Add(TEXT("skeleton_horse"), PA(1.31875f)); // :864
		M.Add(TEXT("sniffer"), NT(PA(2.09375f), 2.05f)); // :885-886 + nameTagOffset(2.05) :886
		M.Add(TEXT("spawner_minecart"), PA(0.1875f)); // :897-899
		M.Add(TEXT("spider"), PA(0.765f)); // :915
		M.Add(TEXT("stray"), RO(-0.7f)); // :939
		M.Add(TEXT("tnt_minecart"), PA(0.1875f)); // :970
		M.Add(TEXT("trader_llama"), PA3(0.0f, 1.37f, -0.3f)); // :977
		M.Add(TEXT("turtle"), PA3(0.0f, 0.55625f, -0.25f)); // :994
		FMCRideTable Vex = PA(0.7375f); Vex.Vehicle = FVector(0.0f, -0.04f, 0.0f); Vex.bHasVehicle = true; M.Add(TEXT("vex"), Vex); // :1002-1003
		FMCRideTable Vindicator = PA(2.0f); Vindicator.Vehicle = FVector(0.0f, 0.6f, 0.0f); Vindicator.bHasVehicle = true; M.Add(TEXT("vindicator"), Vindicator); // :1014-1015
		M.Add(TEXT("warden"), PA(3.15f)); // :1026 (WARDEN_CHEST (0,1.6,0) :1027 is not a rider point)
		M.Add(TEXT("witch"), PA(2.2625f)); // :1046
		M.Add(TEXT("wither_skeleton"), RO(-0.875f)); // :1067
		M.Add(TEXT("wolf"), PA3(0.0f, 0.81875f, -0.0625f)); // :1080
		M.Add(TEXT("zoglin"), PA(1.49375f)); // :1088
		FMCRideTable Zombie = PA(2.0125f); Zombie.Vehicle = FVector(0.0f, 0.7f, 0.0f); Zombie.bHasVehicle = true; M.Add(TEXT("zombie"), Zombie); // :1097-1098
		M.Add(TEXT("zombie_horse"), PA(1.31875f)); // :1104
		M.Add(TEXT("zombie_nautilus"), PA(1.1375f)); // :1108
		FMCRideTable ZombieVillager = PA(2.125f); ZombieVillager.Vehicle = FVector(0.0f, 0.7f, 0.0f); ZombieVillager.bHasVehicle = true; M.Add(TEXT("zombie_villager"), ZombieVillager); // :1114-1115
		FMCRideTable ZombifiedPiglin = PA(2.0f); ZombifiedPiglin.Vehicle = FVector(0.0f, 0.7f, 0.0f); ZombifiedPiglin.bHasVehicle = true; M.Add(TEXT("zombified_piglin"), ZombifiedPiglin); // :1126-1127
		M.Add(TEXT("player"), VA(0.6f)); // :1138 vehicleAttachment(Vec3(0, 0.6, 0))
		// Boats/rafts and camel have no table entries (override-based placement).
		return M;
	}();
	const FMCRideTable* Found = Table.Find(TypeName);
	static const FMCRideTable Empty; // defaults: EntityAttachment fallbacks (EntityAttachment.java:22-29)
	return Found ? *Found : Empty;
}

FVector MCRiders_Position(const FMCEntityRecord& Vehicle, const FString& VehicleType,
	const FMCEntityRecord& Rider, const FString& RiderType, int32 Index)
{
	// Outside MCRiders_Tick no standAnim step ran, so the current standAnim stands in
	// for standAnimO (the two differ by one tick's step, AbstractHorse.java:585).
	float StandAnimO = IsHorseFamily(VehicleType) ? g_StandAnim.FindRef(Vehicle.Eid) : 0.0f;
	return PositionRiderImpl(Vehicle, VehicleType, Rider, RiderType, Index, StandAnimO);
}

void MCRiders_Tick(TMap<int32, FMCEntityRecord>& Entities)
{
	// Entity.rideTick runs per ridden entity after it moved (Entity.java:2443-2448);
	// PlaceVehicle recurses so a vehicle that rides another vehicle is placed first.
	TSet<int32> Visited;
	for (const TPair<int32, FMCEntityRecord>& Pair : Entities)
	{
		if (Pair.Value.Passengers.Num() > 0)
		{
			PlaceVehicle(Entities, Pair.Key, Visited);
		}
	}
}

FVector MCRiders_NameTag(const FString& Type, const FMCEntityRecord& R)
{
	// EntityAttachment.NAME_TAG point, index 0, transformed by the entity yaw
	// (EntityAttachments.get :43-50, transformPoint :77-79). Fallback AT_HEIGHT
	// (0, height, 0) (EntityAttachment.java:25); only sniffer overrides it
	// (EntityTypes.java:886 nameTagOffset(2.05)).
	// A baby uses its BABY_DIMENSIONS row; without a row the adult values scale by
	// getAgeScale (LivingEntity.getDefaultDimensions :3737-3739 scales the attachments too).
	const FMCRideTable& T = MCRiders_Table(Type);
	float Height = FMCGameplayData::Get().EntitySize(Type).Y;
	bool bBaby = R.IsLiving() && IsBaby(R, Type);
	const FMCBabyDims* Baby = bBaby ? MCBabyDims_Find(Type) : nullptr;
	FVector P;
	if (Baby) P = FVector(0.0f, Baby->NameTagY, 0.0f);
	else
	{
		P = T.bHasNameTag ? FVector(0.0f, T.NameTagY, 0.0f) : FVector(0.0f, Height, 0.0f);
		if (bBaby) P *= BabyAgeScale(Type);
	}
	// Living entities scale their dimensions (and the attachments read from them via Entity.getAttachments,
	// Entity.java:3843-3845) by the Scale attribute: getDimensions(pose) = getDefaultDimensions(pose).scale(getScale())
	// (LivingEntity.java:3733-3734), same convention as MCEntity_Box (MCBabyDims.cpp:186). Non-living entities keep
	// the unscaled type dimensions (Entity.java:316).
	if (R.IsLiving()) P *= R.Scale();
	return RotY(P, R.Yaw);
}