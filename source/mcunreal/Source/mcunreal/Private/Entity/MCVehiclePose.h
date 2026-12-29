// Pose stacks of boats, rafts and minecarts: AbstractBoatRenderer/BoatRenderer/RaftRenderer, AbstractMinecartRenderer (old and new behaviour),
// TntMinecartRenderer, TntRenderer, AbstractBoatModel.animatePaddle and AbstractBoat.getRowingTime. FMCPose = PoseStack (MCModelDraw.h:11).
#pragma once

#include "CoreMinimal.h"
#include "Entity/MCModelDraw.h"
#include "Entity/MCModelRuntime.h"

// AbstractBoatRenderer.submit :25-38. HurtTime = getHurtTime() - partialTicks (:59), Damage = damageTime = max(getDamage() - partialTicks, 0) (:61).
// BubbleAngle = getBubbleAngle(partialTicks) (:62); the caller must pass 0 when isUnderWater (:33), which has no parameter here.
void MCBoat_Pose(FMCPose& Pose, float YRot, float HurtTime, int32 HurtDir, float Damage, float BubbleAngle);
// AbstractBoatModel.animatePaddle AbstractBoatModel.java:24-30; RowingTime = AbstractBoat.getRowingTime (:364-366) via MCBoat_RowTime.
void MCBoat_Paddle(mcm::ModelPart& Paddle, int32 Side, float RowingTime);
// AbstractBoat.getRowingTime AbstractBoat.java:364-366: paddlePositions[side], PADDLE_SPEED = PI/8 (:61); A = partialTicks.
inline float MCBoat_RowTime(bool bPaddleState, float PaddlePosition, float A)
{
	return bPaddleState ? mcm::Mth::clampedLerp(A, PaddlePosition - (float)(UE_DOUBLE_PI / 8), PaddlePosition) : 0.0f; // AbstractBoat.java:365
}

// Fields of MinecartRenderState (MinecartRenderState.java:7-18) + MinecartTntRenderState.java:8 that AbstractMinecartRenderer.submit reads.
struct FMCMinecartState
{
	double X = 0, Y = 0, Z = 0;                    // EntityRenderState x/y/z, read by oldRender (AbstractMinecartRenderer.java:78-80)
	float XRot = 0, YRot = 0;                      // MinecartRenderState.java:8-9; new: getXRot/getYRot or cart lerp (:122-130), old: interpolated (:137-138)
	mcm::int64 OffsetSeed = 0;                     // :110-111 seed = getId() * 493286711L; state.offsetSeed = seed * seed * 4392167121L + seed * 98761L
	bool bNewRender = false;                       // :104/:107 isNewRender from the cart behaviour
	mcm::Vec3 PosOnRail, FrontPos, BackPos;        // :132-153 OldMinecartBehavior.getPos/getPosOffs(±0.3F, :136/:145-146); null in Java
	bool bHasRail = false;                         // :83 posOnRail != null && frontPos != null && backPos != null
	int32 HurtDir = 0; float HurtTime = 0, DamageTime = 0; // :112-114, same extraction as the boat
	int32 DisplayOffset = 0;                       // :115 getDisplayOffset()
	bool bHasDisplayBlock = false;                 // :56-57 !displayBlockModel.isEmpty()
	float Fuse = -1.0f;                            // MinecartTntRenderState.java:8 fuseRemainingInTicks; :58 getFuse() > -1 ? getFuse() - partialTicks + 1 : -1
	FMCPose BlockPose;                             // output: pose for the display-block contents (Java pushPose :58, popPose :63); valid when bHasDisplayBlock
};

// AbstractMinecartRenderer.submit :39-68: seed jitter, newRender (:71-75) or oldRender (:77-98), hurt rotation (:51-54), display block (:56-64,
// pose copied into State.BlockPose), then scale(-1,-1,1) (:66) for the minecart model itself.
void MCMinecart_Pose(FMCPose& Pose, FMCMinecartState& State);
// The display-block transform of submit :59-61: scale 0.75 (DISPLAY_BLOCK_SCALE :25), translate(-0.5, (displayOffset - 8) / 16, 0.5), rotate Y 90.
void MCMinecart_BlockPose(FMCPose& Pose, int32 DisplayOffset);

// TntRenderer.getSwellAmount TntRenderer.java:42-48 and isLit :50-52; isLit drives the white overlay flash (TntMinecartRenderer.java:43-47).
float MCTnt_Swell(float Fuse);
bool MCTnt_IsLit(float Fuse);
// TntRenderer.submit :23-36 (primed tnt entity): translate(0, 0.5, 0), swell scale while fuse < 10, rotate Y -90, translate(-0.5, -0.5, 0.5),
// rotate Y 90; bWhite = isLit(fuse) for submitWhiteSolidBlock (:35).
void MCTnt_Pose(FMCPose& Pose, float FuseRemaining, bool& bWhite);

// Texture (relative to Content/MCUnreal/Textures/mob, as MCMob_Material reads it; Java full path "textures/entity/<Texture>.png") and the
// exported model layer name "<ModelLayers path>#<layer>" (DumpEntities.java:45, default layer "main" ModelLayers.java:310-312). False for other types.
bool MCVehicle_Look(const FString& Type, FString& Texture, FString& ModelLayer);