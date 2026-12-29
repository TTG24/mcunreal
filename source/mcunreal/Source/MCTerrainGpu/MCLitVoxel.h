// MCLitVoxel.h: light by way of other blocks (coloured, also from what is not on the screen) from a box of voxels round the camera: solid, colour, light. An alternative to Lumen's diffuse light; mc.lit.voxels in MCLit.cpp switches it.
#pragma once
#include "CoreMinimal.h"

struct FMCLitVoxelFrame { bool bOn = false; FVector ToSun = FVector(0, 0, 1); FLinearColor SunColor = FLinearColor::Black, Zenith = FLinearColor::Black, Horizon = FLinearColor::Black; float BlockLight = 1.0f, Glow = 3.0f, SkyGate = 1.0f; };
void MCLitVoxel_Frame(const FMCLitVoxelFrame& F); // game thread, every frame (AMCLitLook::Frame)
// Game thread. The box moves: Corner in blocks; what lies in it at the same place of the world stays. Then its parts, 16 x 16 columns on the grid of 16; all in Unreal's axes (X = x, Y = Minecraft's z, Z = y), X runs fastest. Color: square root of the linear colour, A 255 solid, 128 leaves, 0 air. Light: square root of level curve x colour of the block light, A sky light x 17.
MCTERRAINGPU_API void MCLitVoxel_Box(FIntVector Corner, FIntVector Size);
MCTERRAINGPU_API void MCLitVoxel_Put(FIntVector At, FIntVector Size, TArray<FColor>&& Color, TArray<FColor>&& Light);
MCTERRAINGPU_API void MCLitVoxel_Clear(); // another world: nothing of it counts any more
bool MCLitVoxel_Has(); // game thread: has there been any data
void MCLitVoxel_Release(); // before the graphics system ends
