// MCEntityActor.h: a creature, a thing or a dropped item in the world. It holds the meshes; what is in them comes from FMCLivingVisual, FMCThingVisual or the item models.
#pragma once
#include "CoreMinimal.h"
#include "Entity/MCEntityRender.h"
#include "GameFramework/Actor.h"
#include "World/MCItemModels.h"
#include "MCEntityActor.generated.h"

class UProceduralMeshComponent;

void MCItemEntity_Emit(int32 ItemId, int32 Count, float Age, float Offs, const FVector2D& Light, FMCPose Pose, FMCItemMeshes& Out, const FMCItemTints* Tint = nullptr, int32 Damage = 0); // a dropped item that turns and bobs; several of them lie in a pile
const struct FMCPhysWorld& MCEntity_World(); // the blocks that the server sent
int32 MCEntity_ShownCount();                 // how many were drawn in the last frame

UCLASS()
class AMCEntityActor : public AActor
{
	GENERATED_BODY()
public:
	AMCEntityActor();
	void InitEntity(int32 InEid, const FString& InTypeName);
	void MoveItem(const FVector& At); void SetItemStack(int32 Id, int32 Count) { ItemId = Id; ItemCount = Count; } // for dropped items
	void TickVisual(const FMCEntityRecord& R); void DrawFrame(float Partial);
	FVector Place(const FMCEntityRecord& R, float Pt) const; bool HasVisual() const { return Visual.IsValid() || Thing.IsValid(); } FMCLivingVisual* GetVisual() const { return Visual.Get(); }

	TSharedPtr<struct FMCThingVisual> Thing; TUniquePtr<FMCLivingVisual> Visual; // one of them, or none for an item
	FVector LastDrawn = FVector::ZeroVector; int32 Eid = INDEX_NONE; FString ShortType;

private:
	bool Shows(const FMCEntityRecord& R, float Pt) const; bool Covered(const FMCEntityRecord& R, float Pt) const; void SetShown(bool bShow); // Covered: it stands behind something solid
	void DrawThing(const FMCEntityRecord& R, float Pt); void DrawItem(const FMCEntityRecord* R, float Pt); void DrawModShape(const FMCEntityRecord& R, float Pt); void DrawFlames(const FMCItemMeshes& M); void DrawOutline(const FMCEntityRecord& R); void DrawNameTag(const FMCEntityRecord& R, const FVector& At, float YRot); void DrawLeash(const FMCEntityRecord& R, const FVector& At, float YRot, float Pt); // DrawNameTag: MCEntityTag.cpp
	void Shadow(const FVector& At, float Radius, float Strength, FMCItemMeshes& Out) const; UProceduralMeshComponent* MakePart(int32 Order = 0);

	UPROPERTY() TObjectPtr<UProceduralMeshComponent> MeshComp = nullptr;
	UPROPERTY() TObjectPtr<UProceduralMeshComponent> FlameComp = nullptr;
	UPROPERTY() TObjectPtr<UProceduralMeshComponent> MaskComp = nullptr; // keeps the water out of boats
	UPROPERTY() TObjectPtr<UProceduralMeshComponent> MoreComp = nullptr; // what a mod adds to it
	UPROPERTY() TObjectPtr<UProceduralMeshComponent> TagComp = nullptr;
	UPROPERTY() TObjectPtr<UProceduralMeshComponent> LeashComp = nullptr;
	int32 MoreSections = 0; bool bModShape = false; int32 TagSections = 0, ItemSections = 0, ItemId = 0, ItemCount = 0; FVector ItemPos = FVector::ZeroVector, ItemPosO = FVector::ZeroVector; bool bItemPlaced = false;
};
