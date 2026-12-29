// Humanoid gear layers (Q49): ports of c264 ER/layers/{HumanoidArmorLayer, WingsLayer, CustomHeadLayer,
// ItemInHandLayer, PlayerItemInHandLayer}.java, the translateToHand/translateToHead overrides of the CL/model
// classes, and the addLayer order of the humanoid renderers. ER = c264/net/minecraft/client.
#pragma once

#include "CoreMinimal.h"
#include "Entity/MCSkins.h"
#include "Templates/Function.h"     // TFunctionRef (there is no FunctionRef.h in UE 5.9)
#include "Entity/MCModelDraw.h"     // FMCPose
#include "Entity/MCModelRuntime.h"  // mcm::RenderState, mcm::Model, mcm::ModelPart
#include "Entity/MCEntityStore.h"   // FMCEquipItem (equip slots)
#include "World/MCItemModels.h"     // FMCItemMeshes

// Context for one entity's gear draw. Pose is the stack the renderer built after scale(-1,-1,1) and
// translate(0,-1.501,0); Body is already posed by setupAnim; Model returns a cached extra model (null when unknown).
struct FMCGearCtx
{
	const FString& Type;      // entity type id, e.g. TEXT("zombie"); decides which layers the renderers add
	const mcm::RenderState& S; // render state at layer time (wornHeadAnimationPos, arm poses, swing, baby flag, ...)
	mcm::Model* Body;          // the renderer's body model (HumanoidModel etc.), posed by setupAnim before the layers
	const FMCPose& Pose;       // pose stack the layers draw onto
	const FMCEquipItem* Equip; // 8 slots: 0 main hand, 1 off hand, 2 feet, 3 legs, 4 chest, 5 head, 6 body, 7 saddle
	FVector2D Light;           // light coords passed to every submit
	uint8 Overlay;             // overlay byte (the project folds the hurt flash in here; Java passes NO_OVERLAY + outlineColor)
	TFunctionRef<mcm::Model*(const char* Class, const char* Layer)> Model; // cached extra model, null when unknown
	const FMCSkin* Skin = nullptr; // state.skin of a player or mannequin
};

// Draw every gear layer the type's renderer adds, in addLayer order (a type that adds none draws none).
void MCGear_Humanoid(const FMCGearCtx& C, FMCItemMeshes& Out);
void MCGear_CustomHead(const FMCGearCtx& C, FMCItemMeshes& Out); // CustomHeadLayer alone: the sulfur cube
bool MCGear_IsSkull(const FMCEquipItem& Item);                   // a BlockItem of an AbstractSkullBlock