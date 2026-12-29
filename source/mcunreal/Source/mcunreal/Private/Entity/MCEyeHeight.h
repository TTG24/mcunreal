#pragma once

#include "CoreMinimal.h"

// ---------------------------------------------------------------------------
// Eye heights: every .eyeHeight(...) value of m264 net/minecraft/world/entity/EntityTypes.java,
// the EntityDimensions default of 0.85 * height for the types without one (EntityDimensions.java:11-13)
// and the per-class baby / pose dimensions (LivingEntity.java:3733-3739).
// ---------------------------------------------------------------------------

struct FMCEntityRecord;

// Entity.getEyeHeight base: the EntityType builder eyeHeight of the type, else 0.85 * the builder
// height (EntityDimensions.java:11-13). Pose, baby and size scaling are not applied; use
// MCEntity_EyeHeight for the current value of an entity. TypeName with or without the
// "minecraft:" prefix. Unknown types fall back to 0.85 * FMCGameplayData EntitySize height.
float MCEntity_TypeEyeHeight(const FString& TypeName);

// Entity.getEyeHeight (Entity.java:3588) = getDimensions(pose).eyeHeight (LivingEntity.java:3733-3739):
// Avatar poses for player/mannequin, SLEEPING 0.2 without the scale, camel sitting, warden digging,
// sniffer digging, baby rows (MCBabyDims) and every .scale() factor MCEntity_Box applies
// (EntityDimensions.java:29-39 scales the eye height with the height).
float MCEntity_EyeHeight(const FMCEntityRecord& E);