// MCLeaves.h: leaves that lie loose on the ground under the trees in ULTRA. Whoever walks through them kicks them up; they fly, turn, come down and stay where they land.
#pragma once
#include "CoreMinimal.h"
class AMCLitLook;
namespace MCLeaves { void Frame(const FVector& Eye, bool bAnew, AMCLitLook* Look); void Hide(); int32 Moving(); } // Eye in Unreal units; Moving: how many are in the air, for the log
