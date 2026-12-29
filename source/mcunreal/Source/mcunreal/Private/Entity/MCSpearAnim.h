// How a spear is thrust, and how it is held out while charging at somebody. Arms: 0 left, 1 right.
#pragma once
#include "CoreMinimal.h"
#include "Entity/MCModelDraw.h"
#include "Entity/MCModelRuntime.h"

struct FMCSpear { int32 Raise = 0, Throws = 0, Pushes = 0, Hurts = 0; float Reach = 0.38f; }; // ticks until it is up, and from then on for how long it unseats, pushes back and hurts
const FMCSpear* MCSpear_Of(const FString& ItemName); // null: not a spear

namespace MCSpearAnim
{
	void FirstPersonUse(float SinceHit, FMCPose& Pose, float Held, int32 Arm, const FMCSpear* Spear);
	void FirstPersonAttack(float Swing, FMCPose& Pose, int32 Side, double Lower = 0, bool bTurns = true);    // Side: 1 or -1
	void ThirdPersonHandSway(int32 Arm, const FMCSpear* Spear, const mcm::RenderState& S, float Out[3]);      // turn of the arm: y, z, x
	void ThirdPersonUseItem(const mcm::RenderState& S, FMCPose& Pose, float Held, int32 Arm, const FMCSpear* Spear);
	void ThirdPersonAttackItem(const mcm::RenderState& S, FMCPose& Pose, const FMCSpear* Spear);
}
