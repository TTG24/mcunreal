// Armour, heads, wings and what is in the hands of players and everybody who has hands.
#pragma once
#include "CoreMinimal.h"
#include "Entity/MCEntityStore.h"
#include "Entity/MCModelDraw.h"
#include "Entity/MCModelRuntime.h"
#include "Entity/MCSkins.h"
#include "Templates/Function.h"
#include "World/MCItemModels.h"

struct FMCGearCtx // one creature while the things it wears are drawn
{
	const FString& Type;       // without "minecraft:"
	const mcm::RenderState& S; // how it moves right now
	mcm::Model* Body;          // its body, posed
	const FMCPose& Pose;       // from the space of the model to the world
	const FMCEquipItem* Equip; // main hand, off hand, feet, legs, chest, head, body, saddle
	FVector2D Light; uint8 Overlay;                                         // Overlay: red from a blow, white from a fuse; 255: none
	TFunctionRef<mcm::Model*(const char* Class, const char* Layer)> Model;  // another model, kept for next time; null: there is none
	const FMCSkin* Skin = nullptr;                                          // of a player or mannequin
};
void MCGear_Humanoid(const FMCGearCtx& C, FMCItemMeshes& Out);
void MCGear_CustomHead(const FMCGearCtx& C, FMCItemMeshes& Out); // only the skull or block on the head
bool MCGear_IsSkull(const FMCEquipItem& Item);
