// The boat the player steers.
#pragma once
#include "CoreMinimal.h"
#include "Player/MCBody.h"

struct FMCBoatSim
{
	FVector Pos = FVector::ZeroVector, PrevPos = FVector::ZeroVector, Delta = FVector::ZeroVector; float YRot = 0, PrevYRot = 0, DeltaRotation = 0; bool bPaddleLeft = false, bPaddleRight = false;
	void Start(const FVector& At, float Yaw);
	void Tick(const FMCPhysWorld& W, bool bLeft, bool bRight, bool bForward, bool bBack); // 20 times a second
	void BubbleEvent(bool bDown); // a column of bubbles pulls it down or throws it up
	bool OnGround() const { return Body.bStands; }
private:
	enum class EPlace : uint8 { Air, Afloat, Sunk, Rapids, Land }; EPlace Place = EPlace::Air; FMCMover Body; double Level = 0, Fell = 0; float Slides = 0, Oar[2] = {}; // Level: of the water around it; Fell: its speed downwards in the last tick; Slides: share of the speed that the ground leaves
	FBox3d Box() const { return MCBody::Stand(Pos, Body.Size); }
	EPlace Look(const FMCPhysWorld& W); double WaterAbove(const FMCPhysWorld& W) const; void Float(const FMCPhysWorld& W, EPlace Was); void Row(int32 Side, bool bRows);
};
