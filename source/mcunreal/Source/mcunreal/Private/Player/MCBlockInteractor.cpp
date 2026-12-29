#include "Player/MCBlockInteractor.h"
#include "MCUltra.h"
#include "Net/MCConnection.h"
#include "Player/MCPhysics.h"
#include "Render/MCLook.h"
#include "World/MCModels.h"

bool MCRaycastBlocks(const UMCConnection& C, const FVector& Eye, const FVector& Way, float Reach, FMCBlockHit& Hit)
{
	const FVector To = Way.GetSafeNormal(); if (To.IsNearlyZero()) return false; FMCPhysWorld W; W.GetState = [&C](int32 X, int32 Y, int32 Z) { return C.GetBlockStateAt(X, Y, Z); }; W.IsChunkLoaded = [](int32, int32) { return true; };
	const FMCOutlineHit H = MCPhys_ClipOutline(W, Eye, Eye + To * Reach); Hit.bHit = H.bHit; if (!H.bHit) return false; Hit.PosX = H.X; Hit.PosY = H.Y; Hit.PosZ = H.Z; Hit.Face = (uint8)H.Face; Hit.bInside = H.bInside; const FVector On = H.Location - FVector(H.X, H.Y, H.Z); Hit.CursorX = (float)On.X; Hit.CursorY = (float)On.Y; Hit.CursorZ = (float)On.Z; return true;
}

bool MCRaycastSeen(const UMCConnection& C, const FVector& Eye, const FVector& Way, float Reach, FMCBlockHit& Hit)
{
	const FVector To = Way.GetSafeNormal(); const double Down = -To.Y; auto Wet = [&C](double X, int32 Y, double Z) { return FMCModelStore::Get().State(C.GetBlockStateAt(FMath::FloorToInt32(X), Y, FMath::FloorToInt32(Z))).Fluid == 1; }; int32 Y = FMath::FloorToInt32(Eye.Y); if (Down < 0.02 || !MCUltra_On() || !MCLook_On() || Wet(Eye.X, Y, Eye.Z)) return MCRaycastBlocks(C, Eye, Way, Reach, Hit);
	double Surface = -1; for (const int32 Low = FMath::FloorToInt32(Eye.Y - Down * Reach); Y >= Low && Surface < 0; --Y) { const double Far = (Eye.Y - Y - 8.0 / 9) / Down; if (Far <= 0 && Wet(Eye.X, Y, Eye.Z)) break; const FVector P = Eye + To * Far; if (Far > 0 && Far < Reach && Wet(P.X, Y, P.Z) && !Wet(P.X, Y + 1, P.Z)) Surface = Far; }
	if (Surface < 0) return MCRaycastBlocks(C, Eye, Way, Reach, Hit); if (MCRaycastBlocks(C, Eye, Way, (float)Surface, Hit)) return true; constexpr double Eta = 0.752; const double K = 1 - Eta * Eta * (1 - Down * Down); // Eta: the same bend as in MCUltraRT.usf
	return MCRaycastBlocks(C, Eye + To * Surface, To * Eta + FVector(0, Eta * Down - FMath::Sqrt(FMath::Max(K, 0.0)), 0), (float)(Reach - Surface), Hit);
}
