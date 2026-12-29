// What every body in the world has in common: it stops at blocks, climbs small steps, knows what it stands on, floats and is carried by currents.
// The player, boats, animals that are ridden and loose things all move with it. Blocks and blocks a tick; game thread.
#pragma once
#include "CoreMinimal.h"
#include "Player/MCPhysics.h"

struct FMCObstacle { const FMCVoxelShape* Shape; FVector At; FIntVector Block; };

struct FMCMotionFluid // how a body stands in water or lava
{
	bool bPresent = false, bEyesInside = false; double Height = 0, SurfaceY = 0; // Height: above its feet
	FVector Pull = FVector::ZeroVector; int32 Pulls = 0;                             // of the current, summed over the blocks
};

namespace MCBody
{
	const FMCPhysState& At(const FMCPhysWorld& W, const FIntVector& B);
	FIntVector Cell(const FVector& P);
	FBox3d Stand(const FVector& Feet, const FVector2f& Size); // width, height
	FBox3d Sweep(const FBox3d& B, const FVector& Way);        // the box and all the room it moves through
	void Obstacles(const FMCPhysWorld& W, const FBox3d& Box, const FMCVisitor& Who, TArray<FMCObstacle>& Out);
	const FMCVoxelShape& ShapeAt(const FMCPhysWorld& W, const FIntVector& B, const FMCVisitor& Who, FVector& At);
	bool Free(const FMCPhysWorld& W, const FBox3d& Box, const FMCVisitor& Who);
	FVector Slide(const FVector& Way, const FBox3d& Box, const TArray<FMCObstacle>& All);                                               // as far as it gets along every axis
	FVector Walk(const FMCPhysWorld& W, const FVector& Way, const FBox3d& Box, const FMCVisitor& Who, float Step, bool bStands); // the same, and up steps of that height
	double WaterTop(const FMCPhysWorld& W, const FIntVector& B, const FMCPhysState& S);                                                 // 0 to 1: how full a block is
	void Soak(const FMCPhysWorld& W, const FBox3d& Box, const FVector& Feet, double EyeY, bool bCurrent, FMCMotionFluid& Water, FMCMotionFluid& Lava);
	bool Climbable(const FMCPhysWorld& W, const FVector& Feet);
	float SpeedFactor(const FMCPhysWorld& W, const FVector& Feet, const FMCFoothold& Foot, float Down); // soul sand, honey
	float JumpFactor(const FMCPhysWorld& W, const FVector& Feet, const FMCFoothold& Foot);

	double Rebound(double Fall, double Went, double Gravity, float Air, double Spring);  // speed upwards after a landing; Air: share of the speed that air leaves in a tick
	FVector Heading(const FVector& Want, float Yaw);                                         // Want: left, up, ahead
	FVector Shove(const FVector& Want, float Strength, float Yaw);                           // the same, at most that long
	float Grip(float Speed, float Friction);                                                 // how hard a step pushes on this ground
	double Sink(double Speed, double Gravity, bool bFalls);                                  // slowly in water and lava
	bool ClimbsOut(const FMCPhysWorld& W, const FBox3d& Box, const FVector& Speed, double Rose, const FMCVisitor& Who); // over the edge of a pool
}

struct FMCMover // a body that is not the player
{
	FVector2f Size = FVector2f::ZeroVector; float Step = 0, Air = 0.98f, Spring = 0.8f, Down = 0.500001f; double Gravity = 0.04; // Spring: share of what a slime block gives back; Down: how deep it looks for its ground
	FMCFoothold Foot; bool bStands = false, bSide = false, bUpDown = false, bLanded = false;
	FVector Try(const FMCPhysWorld& W, const FVector& Pos, const FVector& Way); // how far it gets
	void Settle(const FMCPhysWorld& W, const FVector& Pos, FVector& Speed, const FVector& Way, const FVector& Went); // Pos: where it is now
	void Go(const FMCPhysWorld& W, FVector& Pos, FVector& Speed) { const FVector Way = Speed, Went = Try(W, Pos, Way); Pos += Went; Settle(W, Pos, Speed, Way, Went); }
private:
	FVector Hit = FVector::ZeroVector;
};
