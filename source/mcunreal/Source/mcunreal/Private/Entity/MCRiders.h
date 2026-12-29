#pragma once

#include "CoreMinimal.h"
#include "Entity/MCEntityStore.h"

// ---------------------------------------------------------------------------
// Passenger placement (Entity.rideTick replica). The server sends no movement
// for passengers; the client places them every tick.
//  - Entity.rideTick (m264 Entity.java:2443-2448): rider ticks, then the
//    vehicle's positionRider places it.
//  - Entity.positionRider (:2457-2461): rider pos = vehicle pos +
//    getPassengerAttachmentPoint - rider.getVehicleAttachmentPoint.
//  - Entity.getPassengerRidingPosition (:2470-2472) / LivingEntity override
//    (:4017-4019): attachment point from the vehicle type's attachment table,
//    scaled by the vehicle dimensions; scale = getScale()*getAgeScale().
//  - Attachment table: EntityTypes.java passengerAttachments / ridingOffset /
//    vehicleAttachment / nameTagOffset per type; defaults are the
//    EntityAttachment fallbacks (EntityAttachment.java:22-29): PASSENGER and
//    NAME_TAG (0, height, 0), VEHICLE (0, 0, 0).
// ---------------------------------------------------------------------------

// One row of the EntityTypes.java attachment table.
struct FMCRideTable
{
	bool bHasPassenger = false;
	TArray<FVector> Passenger;          // passengerAttachments(...) points, unscaled MC blocks
	bool bHasVehicle = false;
	FVector Vehicle = FVector::ZeroVector; // vehicleAttachment / ridingOffset -> VEHICLE point (0, -offset, 0) (EntityType.java:534-536)
	bool bHasNameTag = false;
	float NameTagY = 0.0f;              // nameTagOffset (EntityType.java:538-540)
};

// Row of the table for TypeName (empty defaults for types without attachment
// builder calls). TypeName is the short registry name ("oak_boat", "horse").
const FMCRideTable& MCRiders_Table(const FString& TypeName);

// Position of Rider (place Index in Vehicle.Passengers) after the vehicle moved.
// MC axes; returns the absolute position Entity.positionRider gives the rider.
FVector MCRiders_Position(const FMCEntityRecord& Vehicle, const FString& VehicleType,
	const FMCEntityRecord& Rider, const FString& RiderType, int32 Index);

// One client tick: for every record with passengers, position each rider on its
// vehicle (outermost vehicle chain first), cancel rider interpolation and apply
// the positionRider rotation rules (boats clampRotation, AbstractBoat.java:680-694).
void MCRiders_Tick(TMap<int32, FMCEntityRecord>& Entities);

// Name tag attachment point (EntityAttachment.NAME_TAG) transformed by R.Yaw
// (EntityAttachments.get/transformPoint :43-50, :77-79).
FVector MCRiders_NameTag(const FString& Type, const FMCEntityRecord& R);