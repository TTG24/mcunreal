#pragma once

#include "CoreMinimal.h"

// ---------------------------------------------------------------------------
// Per-class BABY_DIMENSIONS (m264 net/minecraft/world/entity/*/...): the baby
// hitbox and attachment points an AgeableMob class defines for itself.
// ---------------------------------------------------------------------------

// One BABY_DIMENSIONS row. Passenger holds the PASSENGER attachment points,
// Vehicle the VEHICLE point (bHasVehicle false = AT_FEET fallback (0, 0, 0),
// EntityAttachment.java:24), NameTagY the NAME_TAG point y (bHasNameTag false
// = AT_HEIGHT fallback (0, height, 0), EntityAttachment.java:25).
struct FMCBabyDims
{
	float Width = 0.0f;
	float Height = 0.0f;
	float EyeHeight = 0.0f;
	TArray<FVector> Passenger;
	bool bHasVehicle = false;
	FVector Vehicle = FVector::ZeroVector;
	bool bHasNameTag = false;
	float NameTagY = 0.0f;
};

// Row for the short type name ("horse", "zombie_villager"); nullptr when the
// class has no BABY_DIMENSIONS of its own or inherited.
const FMCBabyDims* MCBabyDims_Find(const FString& Type);

struct FMCEntityRecord;
float MCBabyDims_AgeScale(const FString& Type); // getAgeScale() of a baby
bool MCEntity_IsBaby(const FMCEntityRecord& R, const FString& Type);
FVector2f MCEntity_Box(const FMCEntityRecord& R); // width, height as the entity is right now (pose, baby, size overrides)
FVector2f MCEntity_Box(const FMCEntityRecord& R, const FString& ShortType); // the same with the type name already without "minecraft:"
// Entity.isPickable per class (LivingEntity.java:3341-3343 true, Entity.java:2067-2069 false, overrides);
// LocalPlayer.pick filters candidates with it (LocalPlayer.java:1260-1279 CAN_BE_PICKED).
bool MCEntity_IsPickable(const FMCEntityRecord& R, const FString& Type);
// Projectile.getPickRadius (Projectile.java:460-462): pickable projectiles 1.0, base Entity.java:2655-2657 0.0.
float MCEntity_PickRadius(const FString& Type);
// World-space hit box: Shulker.makeBoundingBox with the open lid, HangingEntity calculateBoundingBox for item frames and paintings (wall shifted, facing
// axis sizes), false for everything else - the caller then centres MCEntity_Box on the render position.
bool MCEntity_WorldBox(const FMCEntityRecord& R, FVector& Lo, FVector& Hi);
