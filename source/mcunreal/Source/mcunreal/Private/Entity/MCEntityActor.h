// MCEntityActor.h — AMCEntityActor: renders a server entity as a vanilla-style PMC box model.
// Geometry/UV/pivots: Public/Generated/MCEntityModels.generated.h (Tools/build_entity_models.py,
// extracted from decompiled MC 26.4 client). Render chain: LivingEntityRenderer.java:74-110.
// P4F: walk/setupAnim rotations (MCEntityAnimator), hurt red tint (LivingEntity.hurtTime),
// item-entity spinning/bobbing billboard (ItemEntityRenderer.java:19,27,46-49).
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Entity/MCEntityAnimator.h"
#include "Entity/MCEntityRender.h"
#include "World/MCItemModels.h"
#include "MCEntityActor.generated.h"

class UProceduralMeshComponent;
namespace MCEntityModels { struct FMCEntityModel; }
void MCItemEntity_Emit(int32 ItemId, int32 Count, float Age, float Offs, const FVector2D& Light, FMCPose Pose, FMCItemMeshes& Out, const FMCItemTints* Tint = nullptr); // a dropped stack; Pose at its position; Tint = the stack's item tints

UCLASS()
class AMCEntityActor : public AActor
{
	GENERATED_BODY()

public:
	AMCEntityActor();

	// Resolves the model from the MC type name ("minecraft:pig" or "pig"), loads the entity
	// texture (player -> steve.png, else <model>.png from Content/MCUnreal/Textures/entity/),
	// builds the unlit-emissive cutout material, and resolves the part parent chain.
	// Returns false when the type has no extracted model (actor stays alive, meshless).
	bool InitEntity(int32 InEid, const FString& InTypeName);

	// Per-tick pose. MCPos in blocks (entity position), angles in degrees (MC convention:
	// yaw 0=south, pitch + = down). Sets actor location to (X, -Z, Y)*100 and rebuilds the
	// mesh with the full vanilla transform chain; yaw/pitch/head-yaw are baked into vertices
	// (the actor itself carries no rotation).
	// P4F: Anim (optional) drives setupAnim part rotations + item spin/bob age;
	// HurtTime > 0 blends the baked vertex colors 50% toward red while it counts down
	// (LivingEntity.hurtTime = 10 ticks = 0.5s, LivingEntity.java:2074-2075; red overlay
	// condition LivingEntityRenderer.java:280).
	void UpdatePose(const FVector& MCPos, float YawDeg, float PitchDeg, float HeadYawDeg,
		const FMCEntityAnimState* Anim = nullptr, int32 HurtTime = 0);

	// P4F item entity: item wire id (Items.java declaration order, e.g. diamond 1035) +
	// stack count. ItemId <= 0 -> box-model rendering. Rendered as a spinning/bobbing
	// 0.25-block sprite card from the mcitems atlas bake (Content/MCUnreal/Textures/entity/
	// items.raw), rects from Generated/MCItemIcons.generated.h GItemIcons[].
	void SetItemStack(int32 InItemId, int32 InCount);

	// Living entities with an exported model: 20 Hz state, then one mesh per frame. Others keep UpdatePose.
	void TickVisual(const FMCEntityRecord& R);
	void DrawFrame(float Partial);
	bool HasVisual() const { return Visual.IsValid() || Thing.IsValid(); }
	FMCLivingVisual* GetVisual() const { return Visual.Get(); } // Q185: the mount portrait emits through this (card Q185)
	TSharedPtr<struct FMCThingVisual> Thing; // boats, minecarts, TNT, falling blocks, projectiles, experience orbs
	TUniquePtr<FMCLivingVisual> Visual;
	FVector LastDrawn = FVector::ZeroVector;

	int32 Eid = INDEX_NONE;
	FString ShortType; // the type without "minecraft:", kept so that no frame has to work it out again
	bool bMeshLogDone = false;

private:
	bool ShouldRender(const FMCEntityRecord& R, float Partial, const struct FMCCullFrustum& Cull) const; // EntityRenderer.shouldRender with every override
public:
	FVector LerpAt(const FMCEntityRecord& R, float Partial) const; // the interpolated position the frame draws
private:
	void RebuildMesh(const FVector& MCPos, float YawDeg, float PitchDeg, float HeadYawDeg);
	void DrawThing(float Partial);
	bool HideBox(const FMCEntityRecord& R, float Partial, FVector& Lo, FVector& Hi) const; // for MCHidden
	void Shadow(const FVector& At, float Radius, float Strength, FMCItemMeshes& Out) const;
	UPROPERTY() TObjectPtr<UProceduralMeshComponent> MaskComp = nullptr; // a boat's water mask
	UPROPERTY() TObjectPtr<UProceduralMeshComponent> TagComp = nullptr; // name tag quads, created on first use like MaskComp
	UPROPERTY() TObjectPtr<UProceduralMeshComponent> LeashComp = nullptr; // leash ribbon, one section of MCWorldTextureMaterial("misc/white")
	int32 TagSections = 0;
	void DrawNameTag(const FMCEntityRecord& R, const FVector& At, float YRot); // EntityRenderer.shouldShowName gate + MCNameTag_Mesh
	void DrawLeash(const FMCEntityRecord& R, const FVector& At, float YRot, float Partial); // MCDecal_LeashStates + MCDecal_Leash ribbon
	void DrawItem(float Partial); // dropped item with its real model
	FVector ItemPos = FVector::ZeroVector, ItemPosO = FVector::ZeroVector; bool bItemPlaced = false; int32 ItemSections = 0;

	UPROPERTY()
	TObjectPtr<UProceduralMeshComponent> MeshComp = nullptr;

	const MCEntityModels::FMCEntityModel* Model = nullptr;
	FString ModelName;

	// Resolved once in InitEntity: parent row index (INDEX_NONE = root) and head-row flag.
	TArray<int32> ParentIndices;
	TArray<uint8> HeadFlags;

	// P4F animation / damage / item state (copied in UpdatePose; RebuildMesh reads).
	FMCEntityAnimState AnimState;
	bool bHasAnim = false;
	// P4 MOBS MB3: anim-log throttle state — one ENT ANIM epsilon line per 20Hz anim tick
	// while mc.ent.animlogmobs is set (UpdatePose runs per frame; AgeTicks steps at 20Hz).
	int32 LastAnimLogAge = -1;
	FVector LastAnimLogPos = FVector::ZeroVector;
	int32 HurtTime = 0;
	int32 ItemStackId = 0;
	int32 ItemStackCount = 0;
};

int32 MCEntity_ShownCount(); // LevelRenderState.lastEntityRenderStateCount: the entities drawn in the last whole frame, without the own body
