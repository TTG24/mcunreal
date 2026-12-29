#include "Render/MCChunkBorders.h"
#include "Player/MCDebugKeys.h"
#include "Player/MCPhysics.h"
#include "Render/MCGizmo.h"
#include "World/MCEnvironment.h"

void MCChunkBorders_Draw(UWorld* W)
{
	static bool bShown = false; if (!GMCChunkBordersOn && !bShown) return; FMCGizmoDraw G; if (!W || !G.Begin(W)) return; bShown = GMCChunkBordersOn; if (!bShown) { G.End(W, EMCGizmo::Borders); return; }
	constexpr uint32 Red = 0xFF7F0000, Blue = 0xFF3F3FFF, Teal = 0xFF009B9B, Yellow = 0xFFFFFF00; const FMCEnvironment& Env = FMCEnvironment::Get(); const int32 Bottom = Env.MinY(), Top = Bottom + Env.Height();
	auto Floor16 = [](double V) { return FMath::FloorToDouble(V / 16) * 16; }; const FVector O(Floor16(GMCPlayer.Pos.X), Floor16(GMCPlayer.Pos.Y), Floor16(GMCPlayer.Pos.Z)); // the section the player is in
	auto Post = [&](double X, double Z, uint32 C) { G.Line(FVector(O.X + X, Bottom, O.Z + Z), FVector(O.X + X, Top, O.Z + Z), C); }; auto Ring = [&](int32 Y, uint32 C) { static const FVector2D At[] = { { 0, 0 }, { 0, 16 }, { 16, 16 }, { 16, 0 } }; for (int32 I = 0; I < 4; ++I) { const FVector2D A = At[I], B = At[(I + 1) & 3]; G.Line(FVector(O.X + A.X, Y, O.Z + A.Y), FVector(O.X + B.X, Y, O.Z + B.Y), C); } };
	for (int32 I = 0; I < 16; ++I) Post((I % 4 - 1) * 16, (I / 4 - 1) * 16, Red); // corners around
	for (int32 I = 2; I < 16; I += 2) for (const int32 Wall : { 0, 16 }) { const uint32 C = I % 4 ? Yellow : Teal; Post(I, Wall, C); Post(Wall, I, C); } for (int32 Y = Bottom; Y <= Top; Y += 2) Ring(Y, Y % 8 ? Yellow : Teal); // the grid
	for (int32 I = 0; I < 4; ++I) Post((I & 1) * 16, (I >> 1) * 16, Blue); for (int32 Y = Bottom; Y <= Top; Y += 16) Ring(Y, Blue); G.Stroke(O, O + FVector(16), Blue); G.End(W, EMCGizmo::Borders); // the sections
}
