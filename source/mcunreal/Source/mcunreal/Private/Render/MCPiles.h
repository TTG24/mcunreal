// MCPiles.h: what gathers on the ground round the camera in ULTRA: snow, sand, fallen leaves. Only to be seen; the surface itself is MCUltraPile.ush.
#pragma once
#include "CoreMinimal.h"
class UMCWorldManager; class AMCLitLook; struct FMCLitState;
namespace MCPiles
{
	void Frame(const FVector& Eye, bool bAnew, const UMCWorldManager& World, AMCLitLook* Look, FMCLitState& State); // Eye in Unreal units
	void Hide(); // ULTRA is off
	float Cost(); // milliseconds a picture, for the log
	float Lies(const FVector& At); // how much lies where somebody stands (Minecraft's axes), 0..1
	void Prepare(); // makes the material: for the build that saves all materials
}
