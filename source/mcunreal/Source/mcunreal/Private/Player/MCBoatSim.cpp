#include "Player/MCBoatSim.h"
#include "Sound/MCSoundManager.h"
#include "World/MCBlockRegistry.h"

namespace
{
constexpr float Wide = 1.375f, High = 0.5625f;
template <typename F> void Layer(const FBox3d& B, int32 Y, F&& Each) { for (int32 X = FMath::FloorToInt32(B.Min.X); X < B.Max.X; ++X) for (int32 Z = FMath::FloorToInt32(B.Min.Z); Z < B.Max.Z; ++Z) Each(FIntVector(X, Y, Z)); }
}

void FMCBoatSim::Start(const FVector& At, float Yaw) { *this = FMCBoatSim(); Pos = PrevPos = At; YRot = PrevYRot = Yaw; Body.Size = FVector2f(Wide, High); Body.Air = 1; Place = EPlace::Land; }
void FMCBoatSim::BubbleEvent(bool bDown) { Delta.Y = bDown ? Delta.Y - 0.7 : 0.6; }

FMCBoatSim::EPlace FMCBoatSim::Look(const FMCPhysWorld& W)
{
	const FBox3d B = Box(); constexpr double Skin = 0.001; const double Rim = B.Max.Y + Skin; bool bSunk = false, bRapids = false, bWet = false;
	Layer(B, FMath::FloorToInt32(Rim), [&](const FIntVector& C) { const FMCPhysState& S = MCBody::At(W, C); if (S.Fluid != 1 || Rim >= C.Y + MCBody::WaterTop(W, C, S)) return; bSunk = true; bRapids |= S.Amount != 8 || S.Falling; }); if (bSunk) { Level = B.Max.Y; return bRapids ? EPlace::Rapids : EPlace::Sunk; }
	Level = -MAX_dbl; for (int32 Y = FMath::FloorToInt32(B.Min.Y); Y < B.Min.Y + Skin; ++Y) Layer(B, Y, [&](const FIntVector& C) { const FMCPhysState& S = MCBody::At(W, C); if (S.Fluid != 1) return; const double Top = C.Y + MCBody::WaterTop(W, C, S); Level = FMath::Max(Level, Top); bWet |= B.Min.Y < Top; }); if (bWet) return EPlace::Afloat;
	FMCVisitor Who; Who.Feet = Pos.Y; Who.bThings = false; TArray<FMCObstacle> Under; MCBody::Obstacles(W, FBox3d(B.Min - FVector(0, Skin, 0), FVector(B.Max.X, B.Min.Y, B.Max.Z)), Who, Under); float Sum = 0; int32 N = 0;
	for (const FMCObstacle& O : Under) { const FMCBlockState* S = GMCBlockRegistry.GetState(W.GetState(O.Block.X, O.Block.Y, O.Block.Z)); if (S && S->Name == TEXT("lily_pad")) continue; Sum += MCBody::At(W, O.Block).Friction; ++N; } if (N) Slides = Sum / N; return N ? EPlace::Land : EPlace::Air;
}
double FMCBoatSim::WaterAbove(const FMCPhysWorld& W) const // the surface over a boat that has just dived in
{
	const FBox3d B = Box(); const int32 End = FMath::CeilToInt32(B.Max.Y - Fell); for (int32 Y = FMath::FloorToInt32(B.Max.Y); Y < End; ++Y) { double Top = 0; Layer(B, Y, [&](const FIntVector& C) { const FMCPhysState& S = MCBody::At(W, C); if (S.Fluid == 1) Top = FMath::Max(Top, MCBody::WaterTop(W, C, S)); }); if (Top < 1) return Y + Top; } return End + 1;
}
void FMCBoatSim::Float(const FMCPhysWorld& W, EPlace Was)
{
	if (Was == EPlace::Air && Place != EPlace::Air && Place != EPlace::Land) // falls into water: sits on it at once
	{
		const double To = WaterAbove(W) - High + 0.101; FMCVisitor Who; Who.Feet = To; if (MCBody::Free(W, Box().ShiftBy(FVector(0, To - Pos.Y, 0)), Who)) { Pos.Y = To; Delta.Y = 0; Fell = 0; } Level = Pos.Y + High; Place = EPlace::Afloat; return;
	}
	double Pull = -0.04, Lift = 0; float Keeps = 0.9f; switch (Place) { case EPlace::Afloat: Lift = (Level - Pos.Y) / High; break; case EPlace::Rapids: Pull = -0.0007; break; case EPlace::Sunk: Lift = 0.01; Keeps = 0.45f; break; case EPlace::Land: Keeps = Slides; break; default: break; }
	Delta = FVector(Delta.X * Keeps, Delta.Y + Pull, Delta.Z * Keeps); DeltaRotation *= Keeps; if (Lift > 0) Delta.Y = (Delta.Y + Lift * 0.04 / 0.65) * 0.75;
}
void FMCBoatSim::Row(int32 Side, bool bRows) // it splashes once in every round of the oar
{
	constexpr float Stroke = UE_PI / 8, Dips = UE_PI / 4; float& O = Oar[Side]; if (!bRows) { O = 0; return; } const float Now = FMath::Fmod(O, UE_TWO_PI); O += Stroke; if (Now > Dips || Now + Stroke < Dips || Place == EPlace::Air) return;
	MCSoundManager::Play(Place == EPlace::Land ? TEXT("boat.paddle.land") : TEXT("boat.paddle.water"), EMCSoundSource::Neutral, Pos + MCBody::Heading(FVector(Side ? -1 : 1, 0, 0), YRot), 1, 0.8f + 0.4f * MCSoundManager::Rand());
}
void FMCBoatSim::Tick(const FMCPhysWorld& W, bool bLeft, bool bRight, bool bForward, bool bBack)
{
	PrevPos = Pos; PrevYRot = YRot; const EPlace Was = Place; Place = Look(W); Float(W, Was); DeltaRotation += (bRight ? 1 : 0) - (bLeft ? 1 : 0); YRot += DeltaRotation; const float Push = (bForward ? 0.04f : 0) - (bBack ? 0.005f : 0) + (bLeft != bRight && !bForward && !bBack ? 0.005f : 0); Delta += MCBody::Heading(FVector(0, 0, Push), YRot);
	bPaddleLeft = bForward || (bRight && !bLeft); bPaddleRight = bForward || (bLeft && !bRight); Body.Go(W, Pos, Delta); Fell = Delta.Y; Row(0, bPaddleLeft); Row(1, bPaddleRight);
}
