// Client-side physics of the boat the own player drives: 1:1 port of AbstractBoat.tick
// (m264/net/minecraft/world/entity/vehicle/boat/AbstractBoat.java:208-290) — getStatus, floatBoat,
// controlBoat, Entity.move and tickBubbleColumn. AbstractChestBoat.java / Raft.java override no physics,
// so Type only picks the model. Runs once per 20 Hz client tick for the locally authoritative boat
// (AbstractBoat.java:230). No UE world access: blocks come through FMCPhysWorld.
#pragma once

#include "CoreMinimal.h"
#include "Player/MCPhysics.h"

// AbstractBoat.Status (:816-822); None stands for the Java null status before the first getStatus (:73, :210).
enum class EMCBoatStatus : uint8
{
	None,
	InWater,            // :817
	UnderWater,         // :818
	UnderFlowingWater,  // :819
	OnLand,             // :820
	InAir                // :821
};

struct FMCBoatSim
{
	FVector Pos, PrevPos, Delta;               // position, oldPosition, deltaMovement (AbstractBoat.java:64-81, Entity.commonTick :520-531)
	float YRot, PrevYRot, DeltaRotation;       // yRot, yRotO, deltaRotation (:66)
	bool bPaddleLeft, bPaddleRight;            // DATA_ID_PADDLE_LEFT/RIGHT (:55-56), set by setPaddleState (:359-362)
	void Start(const FString& Type, const FVector& Pos, float YRot); // setInitialPos (:90-95) + a fresh state
	void Tick(const FMCPhysWorld& W, bool bLeft, bool bRight, bool bForward, bool bBack); // tick (:208-290); inputs via setInput (:779-784)
	void BubbleEvent(bool bDragDown);          // handleEntityEvent 71 down, 72 up -> handleBubbleColumnEffect (:330-349)
	bool OnGround() const { return bOnGround; }
	int32 BubbleTime = 0;                      // DATA_ID_BUBBLE_TIME (:57), synced by the server: the caller copies it before Tick

private:
	EMCBoatStatus Status = EMCBoatStatus::None, OldStatus = EMCBoatStatus::None; // :73-74
	double WaterLevel = 0.0;                   // :71, set by getStatus (:396) / checkInWater (:492)
	float LandFriction = 0.0F;                 // :72, set by getStatus (:403)
	float OutOfControlTicks = 0.0F;            // :65, a float in Java (:211-215)
	double LastYd = 0.0;                       // :75, set by checkFallDamage (:741)
	int32 TickCount = 0;                       // Entity.tickCount (commonTick, Entity.java:530)
	float PaddlePositions[2] = { 0.0F, 0.0F }; // :64 paddlePositions, advanced at :265-267
	float BubbleMultiplier = 0.0F, BubbleAngle = 0.0F, BubbleAngleO = 0.0F;  // :78-80, client visual (:293-303)
	int32 HurtTime = 0;                        // tick decay :221-223
	float Damage = 0.0F;                       // tick decay :225-227
	bool bOnGround = false, bHorizontalCollision = false, bVerticalCollision = false, bVerticalCollisionBelow = false; // Entity.move :774-781
	bool bHasSupport = false, bOnGroundNoBlocks = false; // checkSupportingBlock (Entity.java:704-724)
	FIntVector Support = FIntVector::ZeroValue; // mainSupportingBlockPos

	FBox3d Box() const;                        // getBoundingBox: stands on Pos, 1.375 x 0.5625 (EntityTypes.java:152-154, :199-211)
	double GetY(float Progress) const;         // Entity.getY(progress) (Entity.java:3921-3923) = position.y + bbHeight * progress
	EMCBoatStatus GetStatus(const FMCPhysWorld& W);           // getStatus (:393-409); mutates WaterLevel/LandFriction
	int8 IsUnderwater(const FMCPhysWorld& W) const;           // isUnderwater (:512-541); -1 = the Java null
	bool CheckInWater(const FMCPhysWorld& W);                 // checkInWater (:483-510); mutates WaterLevel
	float GetWaterLevelAbove(const FMCPhysWorld& W) const;    // getWaterLevelAbove (:411-445)
	float GetGroundFriction(const FMCPhysWorld& W) const;     // getGroundFriction (:447-481)
	void FloatBoat(const FMCPhysWorld& W);                    // floatBoat (:548-589)
	void ControlBoat(bool bLeft, bool bRight, bool bUp, bool bDown); // controlBoat (:596-625)
	void Move(const FMCPhysWorld& W);                         // Entity.move (Entity.java:730-807), MoverType.SELF
	void ApplyEffectsFromBlocks(const FMCPhysWorld& W);       // tick :247-248 -> Entity.java:917-928, :963-999
	void TickBubbleColumn(const FMCPhysWorld& W);             // tickBubbleColumn (:292-328) + the entityInside trigger (:156-163)
};