// How a creature as a whole stands in the world before its parts move: turned, fallen over, asleep, swimming, rolling, and how large it is.
#pragma once
#include "Entity/MCModelDraw.h"

struct FMCEntityRecord;

void MCBody_Pose(const FString& Type, const mcm::RenderState& S, const FMCEntityRecord& R, FMCPose& P);      // from its feet to the space its model is made in
FVector MCBody_Offset(const FString& Type, const mcm::RenderState& S, const FMCEntityRecord& R);              // drawn a little beside its place: crouching, trembling, a shulker on its way
bool MCBody_IsUpsideDown(const FString& Type, const FMCEntityRecord& R);                                       // named Dinnerbone or Grumm
bool MCBody_BedPosition(const FMCEntityRecord& R, FVector& Out);                                               // where a sleeper lies; false without a bed there
int32 MCBody_BedOrientation(const FMCEntityRecord& R);                                                         // side the bed faces (2 to 5), 0 without one
