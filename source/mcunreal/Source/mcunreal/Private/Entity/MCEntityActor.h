// Draws one entity of the world: living creatures (MCEntityRender), things like boats and arrows (FMCThingVisual) and dropped items, with name tag, leash and shadow.
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Entity/MCEntityRender.h"
#include "World/MCItemModels.h"
#include "MCEntityActor.generated.h"

class UProceduralMeshComponent;
void MCItemEntity_Emit(int32 ItemId, int32 Count, float Age, float Offs, const FVector2D& Light, FMCPose Pose, FMCItemMeshes& Out, const FMCItemTints* Tint = nullptr); // a dropped stack; Pose at its position; Tint = the stack's item tints

UCLASS()
class AMCEntityActor : public AActor
{
	GENERATED_BODY()

public:
	AMCEntityActor();

	void InitEntity(int32 InEid, const FString& InTypeName); // picks what draws the type ("minecraft:pig" or "pig")
	void MoveItem(const FVector& MCPos);                     // once a tick, dropped items only: where it is now, in blocks

	// P4F item entity: item wire id (Items.java declaration order, e.g. diamond 1035) +
	// stack count. ItemId <= 0 -> box-model rendering. Rendered as a spinning/bobbing
	// 0.25-block sprite card from the mcitems atlas bake (Content/MCUnreal/Textures/entity/
	// items.raw), rects from Generated/MCItemIcons.generated.h GItemIcons[].
	void SetItemStack(int32 InItemId, int32 InCount);

	// Living entities with an exported model: 20 Hz state, then one mesh per frame. Dropped items: MoveItem and DrawItem.
	void TickVisual(const FMCEntityRecord& R);
	void DrawFrame(float Partial);
	bool HasVisual() const { return Visual.IsValid() || Thing.IsValid(); }
	FMCLivingVisual* GetVisual() const { return Visual.Get(); } // Q185: the mount portrait emits through this (card Q185)
	TSharedPtr<struct FMCThingVisual> Thing; // boats, minecarts, TNT, falling blocks, projectiles, experience orbs
	TUniquePtr<FMCLivingVisual> Visual;
	FVector LastDrawn = FVector::ZeroVector;

	int32 Eid = INDEX_NONE;
	FString ShortType; // the type without "minecraft:", kept so that no frame has to work it out again

private:
	bool ShouldRender(const FMCEntityRecord& R, float Partial, const struct FMCCullFrustum& Cull) const; // EntityRenderer.shouldRender with every override
public:
	FVector LerpAt(const FMCEntityRecord& R, float Partial) const; // the interpolated position the frame draws
private:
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

	int32 ItemStackId = 0;
	int32 ItemStackCount = 0;
};

int32 MCEntity_ShownCount(); // LevelRenderState.lastEntityRenderStateCount: the entities drawn in the last whole frame, without the own body
