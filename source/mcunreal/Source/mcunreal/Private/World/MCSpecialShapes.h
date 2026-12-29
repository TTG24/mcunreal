// MCSpecialShapes.h: the look of special blocks: which model, which texture, turned and moved how.
#pragma once
#include "CoreMinimal.h"
#include "World/MCItemModels.h"
#include "World/MCSpecialBlocks.h"

struct FMCShapeSheet // what is drawn into; the texture's name is the key of a mesh
{
	FMCItemMeshes Meshes; FVector2D Light = FVector2D::ZeroVector; FVector Origin = FVector::ZeroVector; double Lift = 0; int32 Crack = -1; // Lift: layers lie over each other; Crack: 0 to 9 while it is mined
	void Add(const mcm::ModelPart* P, const FMCPose& Pose, const FString& Texture, const FColor& Tint = FColor::White);
};
void MCSpecialShape_Block(FMCShapeSheet& Out, const FMCSpecialBlock& B, const UMCWorldManager& World, float Partial); // the pose starts at the corner of the chunk
FString MCSpecialPotTexture(const FString& Sherd, const FString& Pattern);                                             // for a side of a decorated pot
