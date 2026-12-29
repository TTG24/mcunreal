// Boats, rafts, chest boats, all minecarts, primed TNT and falling blocks: the state the Java entity keeps between ticks
// (VehicleEntity hurt countdown, AbstractBoat paddles and bubble column, minecart rail positions, TNT fuses) plus the render models.
// Tick runs at 20 Hz; Emit is extractRenderState + submit of the type's renderer.
#pragma once

#include "CoreMinimal.h"
#include "Entity/MCEntityStore.h"
#include "Entity/MCModelRuntime.h"
#include "World/MCItemModels.h"

struct FMCPhysWorld;
struct FMCVisualCtx;
struct FMCModelMesh;
struct FMCPose;

struct FMCVehicleVisual
{
	static bool Handles(const FString& Type); // Type without "minecraft:"; boats, rafts, chest boats, minecarts, tnt, falling_block

	void Tick(const FMCEntityRecord& R, const FMCPhysWorld* World);
	void Emit(const FMCVisualCtx& Ctx, FMCItemMeshes& Out);

	int32 Hurt = 0, HurtDir = 1; // VehicleEntity synched keys 8/9, defaults 0/1 (VehicleEntity.java:80-84); adopted from sync each tick, then counted down
	float Damage = 0.0f;         // VehicleEntity key 10 FLOAT, default 0.0F (VehicleEntity.java:80-84)

	float PaddlePositions[2] = { 0.0f, 0.0f }; // AbstractBoat.java:64; +PI/8 per tick while paddling (:265), reset to 0 (:267)
	bool bPaddleState[2] = { false, false };   // synched BOOLEAN keys 11/12 (AbstractBoat.java:55-56), getPaddleState :749-751
	float BubbleMultiplier = 0.0f, BubbleAngle = 0.0f, BubbleAngleO = 0.0f; // AbstractBoat.java:78-80
	int32 TickCount = 0;           // this.tickCount, drives the bubble sine (AbstractBoat.java:303)


	int32 CartFuse = -1;      // MinecartTNT.java:35 unsynched fuse; entity event 70 primes it to 80 (:138-149), counted down (:51-53)
	int32 Fuse = 80;          // PrimedTnt synched fuse key 8, default 80 (PrimedTnt.java:79), counted down unconditionally (:109-110)
	int32 LastFuel = -1;      // furnace cart display block re-resolves when the synched fuel bit changes (MinecartFurnace.java:157-159)

	FString Texture;                        // MCVehicle_Look texture under Textures/mob ("boat/oak", "minecart/minecart", ...)
	std::unique_ptr<mcm::Model> Model;      // BoatModel / RaftModel / MinecartModel on the type's layer (BoatRenderer.java:22, RaftRenderer.java:13)
	std::unique_ptr<mcm::Model> WaterPatch; // boats and chest boats only (BoatRenderer.java:21); Model.Simple never animates (Model.java:59-60)
	bool bLookSet = false;

	uint32 DisplayBlock = 0;   // default display block state id per cart type (AbstractMinecart.java:566-584 and the subclasses)
	bool bDisplayResolved = false;

	// Synched values are taken over only when a packet changed them; between packets the client counts them down itself.
	int32 SeenHurt = 0, SeenDir = 1, SeenFuse = 80; float SeenDamage = 0.0f;
	void EmitWaterMask(const FMCVisualCtx& Ctx, FMCModelMesh& Out); // RenderTypes.waterMask: writes depth only, so that no water shows inside the hull
	bool IsUnderWater(const FMCVisualCtx& Ctx) const;               // AbstractBoat.isUnderwater
	FMCPose BoatPose(const FMCVisualCtx& Ctx, bool bUnderWater) const;
};