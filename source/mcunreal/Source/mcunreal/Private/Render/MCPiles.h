// MCPiles.h: what gathers on the ground round the camera in ULTRA: snow, sand, fallen leaves. Only to be seen; the surface itself is MCUltraPile.ush.
#pragma once
#include "CoreMinimal.h"
class UMCWorldManager; class AMCLitLook; class UProceduralMeshComponent; struct FMCLitState;
namespace MCPiles
{
	void Frame(const FVector& Eye, bool bAnew, const UMCWorldManager& World, AMCLitLook* Look, FMCLitState& State); // Eye in Unreal units
	void Hide(); // ULTRA is off
	float Cost(); // milliseconds a picture, for the log
	struct FGround { float Free = 0; double High = 0; int32 Sort = 0; }; // what lies there before somebody trod on it, in blocks; where its surface is now; 0 bare, 1 snow, 2 sand, 3 red sand, 4 leaves
	bool Ground(double X, double Z, double Near, FGround& Out); // Minecraft's axes, Near: a height close to the one meant. false: a wall, water or not known
	float Over(int32 X, int32 Top, int32 Z); // how high it lies over a block whose upper side is Top: the frame round the block that is aimed at is lifted by that
	int32 LeavesOn(int32 X, int32 Z, float& Much, int32& Level); // which tree's leaves lie there, 0 none
	void Plain(UProceduralMeshComponent* C); // a mesh whose corners the card moves, without shadows and collision
	void Prepare(); // makes the material: for the build that saves all materials
}
