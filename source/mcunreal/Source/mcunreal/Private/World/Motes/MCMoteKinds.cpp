// What every kind of mote looks like and does. The numbers are how the effects look in Minecraft; how they are reached is ours.
#include "World/Motes/MCMote.h"
#include "MCUltra.h"
#include "Player/MCHand.h"
#include "Player/MCOptions.h"
#include "Player/MCPhysics.h"
#include "Player/MCUnrealPlayerController.h"
#include "World/MCParticles.h"
using namespace MCDice;

struct FMCDrip { enum EPhase : uint8 { Hanging, Falling, Lying }; EPhase Phase; int32 Fluid; FVector3f Tint; const TCHAR* Next; const TCHAR* Sound; bool bCools; }; // Next: what it becomes

namespace
{
using K = FMCMoteKind; using M = FMCMote; using Birth = FMCMoteBirth; using W = EMCMoteLook; using F = EMCFilm; using G = EMCGlow; using R = EMCGrow;
constexpr float Tau = UE_TWO_PI; constexpr float Pull = 0.04f; // Pull: speed a stone gains in a tick

int32 Ticks(float Shortest) { return (int32)(Shortest / Range(0.2f, 1.0f)); }   // a life: often short, sometimes five times as long
FVector3f Rgb(int32 C) { return FVector3f(C >> 16 & 255, C >> 8 & 255, C & 255) / 255.0f; }
void Grey(M& m, float A, float B) { m.Tint = FVector3f(Range(A, B)); }
FVector Puff(const FVector& Aim) { return (Aim + Swing3(0.4f)).GetSafeNormal() * (0.06f * (1 + Unit() + Unit())) + FVector(0, 0.1, 0); } // thrown about where it aims, a little upwards
void Power(M& m, float S) { m.V = (m.V - FVector(0, 0.1, 0)) * S + FVector(0, 0.1, 0); }
void Send(const TCHAR* Kind, const FVector& P, const FVector& V = FVector::ZeroVector, bool bAlways = false) { MCParticles::Add(FMCMoteSpec(Kind), P, V, false, bAlways); }
bool InWater(const M& m) { return MCMoteWorld::Fluid(m.P) == 1; }
FMCMoteMore& More(M& m) { if (!m.More) m.More = MakeShared<FMCMoteMore>(); return *m.More; }

// ---- pieces that many kinds share ----
void Rise(M& m, const Birth& b) { m.V = Puff(b.V) * 0.01 + b.V; m.P += FVector(Peak(0.05f), Peak(0.05f), Peak(0.05f)); m.Life = Ticks(8) + 4; }          // flames and souls
void Smoke(M& m, const FVector& V, const FVector& Spread, float Scale, float Dark, float Shortest) { m.V = Puff(FVector::ZeroVector) * Spread + V; Grey(m, 0, Dark); m.Size *= 0.75f * Scale; m.Life = FMath::Max((int32)(Shortest * Scale / Range(0.2f, 1.0f)), 1); }
void Still(M&) {}
void Drift(M& m) { m.P += m.V; m.V *= m.Keep; }
void FadeLate(M& m) { if (m.Age <= m.Life / 2) return; m.Alpha = 1.5f - m.T(); if (m.bMark) m.Tint += (FVector3f(m.A, m.B, m.C) - m.Tint) * 0.2f; }        // the second half: paler, and towards a second colour if it has one
void FadeTo(M& m, int32 Color) { const FVector3f C = Rgb(Color); m.A = C.X; m.B = C.Y; m.C = C.Z; m.bMark = true; }
void HomeIn(M& m, const FVector& Goal) { m.P += (Goal - m.P) / FMath::Max(m.Life - m.Age, 1); }                                                      // there exactly at the end

// ---- water ----
void BubbleStart(M& m, const Birth& b) { m.V = b.V * 0.2 + Swing3(0.02f); m.Size *= Range(0.2f, 0.8f); m.Life = Ticks(8); }
void ColumnStart(M& m, const Birth& b) { BubbleStart(m, b); m.Life = Ticks(40); m.A = b.Spec.PopChance; }
void ColumnStep(M& m) { if (InWater(m)) return; m.bDead = true; if (Unit() < m.A) { Send(TEXT("bubble_pop"), m.P, FVector::ZeroVector, true); MCMoteWorld::Sound(m.P, TEXT("block.bubble_column.bubble_pop"), EMCSoundSource::Blocks, 1); } }
void SulfurBubbleStart(M& m, const Birth& b) { m.V = FVector(b.V.X * 0.2 + Swing(0.02f), 0, b.V.Y * 0.2 + Swing(0.02f)); m.A = m.Size = Range(0.02f, 0.04f); m.Life = MAX_int32; }
void SulfurBubbleStep(M& m) // rises three blocks, wobbles and swells
{
	const double Up = (m.P.Y - m.Home.Y) / 3; if (!MCMoteWorld::FluidSource(m.P) || !InWater(m) || Up >= 1 || m.P.Y <= m.Was.Y) m.bDead = true;
	const FVector Wobble(Swing(0.0015f), 0, Swing(0.0015f)); m.V += Wobble; m.P += FVector(m.V.X, 0, m.V.Z); m.Size = FMath::Lerp(m.A, 0.15f, (float)Up);
}
void SinkFly(M& m) { const float A = m.Age * 0.08f; m.V = FVector((m.V.X + m.A * FMath::Cos(A)) * 0.07, -0.05, (m.V.Z + m.A * FMath::Sin(A)) * 0.07); m.P += m.V; if (!InWater(m)) m.bDead = true; }
void RainStart(M& m, const Birth&) { m.V = Puff(FVector::ZeroVector) * 0.3; m.V.Y = Range(0.1f, 0.3f); m.Life = Ticks(8); }
void SplashStart(M& m, const Birth& b) { RainStart(m, b); if (b.V.Y == 0 && !b.V.IsZero()) m.V = FVector(b.V.X, 0.1, b.V.Z); }
void RainStep(M& m) { if (m.bGrounded && Coin()) m.bDead = true; const double Top = FMath::Max(MCMoteWorld::SolidTop(m.P), (double)MCMoteWorld::FluidTop(m.P)); if (Top > 0 && m.P.Y < FMath::FloorToDouble(m.P.Y) + Top) m.bDead = true; }
void WakeStep(M& m) { static const int32 Order[] = { 0, 0, 1, 2 }; const int32 N = 60 - (m.Life - m.Age); m.Box = N * 0.001f; m.Picture = (*m.Film)[FMath::Min(Order[N & 3], m.Film->Num() - 1)]; }
void Afloat(M& m, float Small, float Large, const FVector3f& Tint) { m.P.Y -= 0.125; m.Size *= Range(Small, Large); m.Life = Ticks(16); m.Tint = Tint; }
void Spore(M& m, const FVector& Aim, const FVector3f& Tint) { m.V = Puff(Aim); Afloat(m, 0.6f, 1.2f, Tint); }
void InkStart(M& m, const Birth& b, int32 Color) { m.V = b.V; m.Size = 0.5f; m.Tint = Rgb(Color); m.Life = Ticks(6); }
void InkStep(M& m) { FadeLate(m); if (MCMoteWorld::IsAir(m.P)) m.V.Y -= 0.0074; }
void FrostStart(M& m, const Birth&) { m.V = FVector(Swing(0.01f), Swing(0.0025f), Swing(0.01f)); m.Size *= 0.81f; m.Life = FMath::Max((int32)(Ticks(32) * 0.9f), 10); m.A = Swing(0.05f); m.Turn = m.A * 5; }
void FrostStep(M& m) { m.Turn += Tau * m.A * FMath::Exp(m.Age / -8.0f); m.V.Y = FMath::Max(m.V.Y, -0.14); if (m.bGrounded && !m.bLanded) { m.bLanded = true; m.Life = m.Age + 20; } }
void CloudStart(M& m, const Birth& b) { m.V = Puff(FVector::ZeroVector) * 0.1 + b.V; Grey(m, 0.7f, 1); m.Size *= 1.875f; m.Life = FMath::Max((int32)((int32)(8 / Range(0.3f, 1.1f)) * 2.5f), 1); }
void CloudStep(M& m) { FVector At, Speed; if (MCMoteWorld::Player(m.P, 2, At, Speed) && m.P.Y > At.Y) { m.P.Y += (At.Y - m.P.Y) * 0.2; m.V.Y += (Speed.Y - m.V.Y) * 0.2; } } // sinks to the feet of whoever stands in it
void CritStep(M& m) { m.Tint.Y *= 0.96f; m.Tint.Z *= 0.9f; }
void CritStart(M& m, const Birth& b) { m.V = Puff(FVector::ZeroVector) * 0.1 + b.V * 0.4; Grey(m, 0.6f, 0.9f); m.Size *= 0.75f; m.Life = FMath::Max((int32)(6 / Range(0.6f, 1.4f)), 1); m.Age = 1; m.P += m.V; CritStep(m); }

// ---- magic ----
bool BeforeSpyglass(const FVector& P) { FVector At, Speed; return GMCameraType == 0 && GMCHand.bUsing && FMCItemUse::Of(GMCHand.UseItemId).Use == FMCItemUse::Spyglass && MCMoteWorld::Player(P, 3, At, Speed) && FVector::DistSquared(At + FVector(0, 1.62, 0), P) <= 9; }
void SwirlSpeed(M& m, const Birth& b) { m.V = Puff(FVector(Swing(0.5f), b.V.Y, Swing(0.5f))); m.V.Y *= 0.2; if (b.V.X == 0 && b.V.Z == 0) { m.V.X *= 0.1; m.V.Z *= 0.1; } }
void SwirlStart(M& m, const Birth& b) { SwirlSpeed(m, b); m.Size *= 0.75f; m.Life = Ticks(8); m.A = 1; if (BeforeSpyglass(m.P)) m.Alpha = 0; }
void SwirlStep(M& m) { m.Alpha = BeforeSpyglass(m.P) ? 0 : m.Alpha + (m.A - m.Alpha) * 0.05f; }
void SpeckStart(M& m, const Birth& b) { m.V = Puff(b.V) * 0.02; Grey(m, 0.2f, 0.3f); m.Size *= Range(0.5f, 1.1f); m.Life = Ticks(20); }
void HeartStart(M& m, const Birth&) { m.V = Puff(FVector::ZeroVector) * 0.01 + FVector(0, 0.1, 0); m.Size *= 1.5f; m.Life = 16; }
void NoteStart(M& m, const Birth& b) { m.V = Puff(FVector::ZeroVector) * 0.01 + FVector(0, 0.2, 0); m.Size *= 1.5f; m.Life = 6; for (int32 I = 0; I < 3; ++I) m.Tint[I] = FMath::Max(0.0f, FMath::Sin(((float)b.V.X + I / 3.0f) * Tau) * 0.65f + 0.35f); }
void SparkStart(M& m, const FVector& V, const FVector3f& Tint, int32 A, int32 B) { m.V = V; m.Tint = Tint; m.Size *= 0.75f; m.Life = Int(A, B); }
void PathStart(M& m, const Birth& b) { m.V = b.V; m.P += b.V; m.Size = Range(0.02f, 0.07f); }                       // born at the far end, flies back to where it was asked for
void RuneStart(M& m, const Birth& b) { PathStart(m, b); m.Tint = FVector3f(0.9f, 0.9f, 1) * Range(0.4f, 1); m.Life = Int(30, 39); }
void RuneFly(M& m) { const float T = m.T(); m.P = m.Home + m.V * (1 - T) - FVector(0, 1.2 * FMath::Pow(T, 4), 0); }
void StraightFly(M& m) { m.P = m.Home + m.V * (1 - m.T()); m.Tint = FMath::Lerp(Rgb(0x45AEFE), FVector3f::OneVector, m.T()); }
void PortalStart(M& m, const Birth& b) { m.V = b.V; m.Size = Range(0.05f, 0.07f); m.Tint = FVector3f(0.9f, 0.3f, 1) * Range(0.4f, 1); m.Life = Int(40, 49); }
void PortalFly(M& m) { const float T = m.T(); m.P = m.Home + m.V * (1 + T - 2 * T * T) + FVector(0, 1 - T, 0); }
void BreathFly(M& m) { m.P += m.V; const float S = m.V.Y == 0 ? 1.056f : 0.96f; m.V.X *= S; m.V.Z *= S; }

// ---- drops: one hangs, falls, lies ----
const FVector3f LavaTint(1, 0.2857f, 0.0833f), WaterTint(0.2f, 0.3f, 1), TearTint(0.5117f, 0.03125f, 0.8906f);
void DripStart(M& m, const Birth&) { m.Tint = m.Kind->Drip->Tint; m.Life = m.Kind->Drip->Phase == FMCDrip::Falling ? Ticks(64) : m.Kind->Drip->Phase == FMCDrip::Lying ? Ticks(16) : 40; }
void DripStep(M& m)
{
	const FMCDrip& D = *m.Kind->Drip; auto Become = [&](const FVector& V) { m.bDead = true; if (D.Next) Send(D.Next, m.P, V); };
	if (D.bCools) m.Tint = FVector3f(1, 16.0f / (m.Age + 16), 4.0f / (m.Age + 8));
	if (D.Phase == FMCDrip::Hanging) { m.V *= 0.02; if (m.Age >= m.Life) Become(m.V); }
	else if (D.Phase == FMCDrip::Falling && m.bGrounded) { Become(FVector::ZeroVector); if (D.Sound) MCMoteWorld::Sound(m.P, D.Sound, EMCSoundSource::Blocks, Range(0.3f, 1)); }
	else if (D.Fluid && MCMoteWorld::Fluid(m.P) == D.Fluid && m.P.Y < FMath::FloorToDouble(m.P.Y) + MCMoteWorld::FluidTop(m.P)) m.bDead = true;
}
K Drop(FMCDrip D, float Fall, bool bLit) { K k; k.Fall = Fall; k.Box = 0.01f; k.Glow = bLit ? G::Lit : G::World; k.Start = DripStart; k.Step = DripStep; k.Drip = new FMCDrip(D); return k; }
template <int32 Life> void DripLong(M& m, const Birth& b) { DripStart(m, b); m.Life = m.Kind->Drip->Phase == FMCDrip::Hanging ? Life : Ticks(Life); }

// ---- smoke, fire, steam ----
void SmallSmoke(M& m, const Birth& b, float Scale) { Smoke(m, b.V, FVector(0.1), Scale, 0.3f, 8); }
void WhiteAshStart(M& m, const Birth&) { Smoke(m, FVector(Swing(1) * Swing(1) * -0.19, Unit() * Unit() * -0.25, Swing(1) * Swing(1) * -0.19), FVector(0.1, -0.1, 0.1), 1, 0, 20); m.Tint = Rgb(0xBAB1C2); }
void PlumeStart(M& m, const Birth& b) { Smoke(m, b.V + FVector(0, 0.15, 0), FVector(0.7, 0.6, 0.7), 1, 0.5f, 7); m.Tint = Rgb(0xBAB1C2) - FVector3f(Range(0, 0.2f)); }
void GasStart(M& m, const Birth& b) { Smoke(m, b.V, FVector(0.1), 3, 0, 5); m.Tint = FVector3f::OneVector; m.Life = (int32)(18 / Range(0.5f, 1)); }
bool GasReaches(const FVector& Vent, const FVector& P) // open air above still water that the vent cannot see through the ground
{
	const uint32 S = MCMoteWorld::State(P); if (!MCMoteWorld::IsAir(S) && !MCMoteWorld::Is(S, TEXT("water")) && MCMoteWorld::SolidTop(P) >= 0) return false;
	const FVector Under = P - FVector(0, 1, 0), From = Vent - FVector(0, 1, 0); if (FVector::DistSquared(P, Vent) > 9 || MCMoteWorld::Fluid(Under) != 1 || !MCMoteWorld::FluidSource(Under)) return false;
	for (int32 I = 1; I < 16; ++I) { const FVector Q = FMath::Lerp(From, Under, I / 16.0); const double Top = MCMoteWorld::SolidTop(FVector(FMath::FloorToDouble(Q.X) + 0.5, Q.Y, FMath::FloorToDouble(Q.Z) + 0.5)); if (Top >= 0 && Q.Y <= Top) return false; }
	return true;
}
void GasCloudStep(M& m)
{
	if (m.Age & 1) return; const FVector Vent(FMath::FloorToDouble(m.P.X) + 0.5, FMath::FloorToDouble(m.P.Y) + 0.5, FMath::FloorToDouble(m.P.Z) + 0.5); const float A = Unit() * Tau, Far = Unit() * 3;
	const FVector P = Vent + FVector(FMath::Cos(A) * Far, -0.25, FMath::Sin(A) * Far); if (GasReaches(Vent, P)) Send(TEXT("noxious_gas"), P, FVector::ZeroVector, true);
}
void SteamStart(M& m, const Birth& b) // the foot of a geyser
{
	const int32 Deep = b.Spec.WaterBlocks; const float Push = b.Spec.BaseScale + 0.25f * Deep; m.P += Swing3(0.25f) + FVector(0, 0.2, 0); Smoke(m, b.V, FVector(Push), 3 + 0.125f * Deep, 0, 1);
	m.Tint = FVector3f::OneVector; m.V.Y = FMath::Abs(m.V.Y); m.Life = (int32)(25 * Range(0.8f, 1));
}
void JetStart(M& m, const Birth& b) // its water column: shoots up, spreads near the top and falls apart. A: height, B: push, C and D: drift; Alpha holds the smallest size
{
	const int32 Deep = b.Spec.WaterBlocks; m.P += FVector(Swing(0.1f), Unit(), Swing(0.1f)); m.Home = m.P; m.V = Puff(b.V); m.V.Y = 0; m.A = 5.0f * FMath::Max(1, Deep); m.B = (Deep == 1 ? 1.5f : 1.0f) * m.A * 1.45f; m.C = Swing(0.1f); m.D = Swing(0.1f);
	m.Life = (int32)m.A * 5; m.Fall = -m.B * Pull; m.Box = m.Size * 0.75f; m.Size = m.Box * (2 + m.A / 8);
}
void JetStep(M& m)
{
	if (!m.bMark && (m.V.Y < 0 || m.P.Y > m.Home.Y + m.A - 1 || m.P.Y == m.Was.Y)) { m.bMark = true; m.Keep = 0; m.Life = FMath::Min(m.Life, m.Age + 5); }
	const float Up = FMath::Clamp((float)(m.P.Y - m.Home.Y) / (m.A - 1), 0.0f, 1.0f); m.Fall = m.B * Up * Up * Up * 0.12f * Pull; m.V.X = Up * m.C; m.V.Z = Up * m.D; m.Size = m.Box * (2 + Up + m.A / 8);
}
void GeyserStep(M& m)
{
	const FMCMoteSpec& S = More(m).Spec; const FVector V(m.A, m.B, m.C); auto Give = [&](const TCHAR* Kind, float Base, int32 N) { FMCMoteSpec O(Kind); O.WaterBlocks = S.WaterBlocks; O.BaseScale = Base; while (N-- > 0) MCParticles::Add(O, m.P, V); };
	if (!(m.Age & 1)) Give(TEXT("geyser_base"), 1.5f, 2); Give(TEXT("geyser_plume"), 0, S.WaterBlocks + 2); if (m.Age % 10 == 0) Give(TEXT("geyser_poof"), 2, 20);
}
void CampfireStart(M& m, const Birth& b) { m.V = b.V + FVector(0, Unit() * 0.002, 0); m.Size *= 3; m.Life = Int(80, 129); m.Alpha = 0.9f; }
void CampfireStep(M& m) { m.V.X += Swing(0.0002f); m.V.Z += Swing(0.0002f); if (m.Age >= m.Life - 60) m.Alpha -= 0.015f; if (m.Alpha <= 0) m.bDead = true; }
void LavaStart(M& m, const Birth&) { m.V = Puff(FVector::ZeroVector) * 0.8; m.V.Y = Range(0.05f, 0.45f); m.Size *= Range(0.2f, 2.2f); m.Life = Ticks(16); }
void LavaStep(M& m) { if (Unit() > m.T()) Send(TEXT("smoke"), m.P, m.V); }
void PoofStart(M& m, const Birth& b, float Large) { m.V = b.V + Swing3(0.05f); Grey(m, 0.7f, 1); m.Size = 0.1f * (1 + Unit() * Unit() * Large); m.Life = Ticks(16) + 2; }

// ---- pieces of blocks and items ----
bool RealCubes() { return MCUltra_On() && GMCOptions.Get(TEXT("ultraParticles")) > 0.0; }
void CrumbStart(M& m) { m.Size /= 2; More(m).Uv = FVector2f(Unit(), Unit()) * 0.75f; m.A = Range(0, Tau); m.B = Range(0.35f, 0.9f) * (Coin() ? 1 : -1); m.C = Range(0, Tau); m.Turn = m.TurnWas = Range(0, 1.5f); }
void CrumbStep(M& m) { m.TurnWas = m.Turn; if (m.bGrounded) m.Turn *= 0.3f; else m.Turn += m.B; }
void CrumbDraw(const M& Was, FMCMoteDraw& Out, float Pt) // a quarter of the block's picture; on the Realistic looks a small turning cube
{
	const FVector At = FMath::Lerp(Was.Was, Was.P, (double)Pt) - Out.Eye; if (!RealCubes()) { Out.Quad(Was, Out.Face, At, Pt); return; }
	M m = Was; m.Size *= 0.72f * FMath::Clamp((m.Life - m.Age + 1.0f - Pt) / 4, 0.02f, 1.0f); // gets small in its last moments: a piece that just went away left a shade behind in DLSS
	const FQuat Q = FQuat(FVector::YAxisVector, m.A) * FQuat(FVector(FMath::Cos(m.C), 0, FMath::Sin(m.C)), FMath::Lerp(m.TurnWas, m.Turn, Pt)); constexpr double H = UE_DOUBLE_HALF_PI;
	static const FQuat Side[] = { FQuat::Identity, FQuat(FVector::YAxisVector, 2 * H), FQuat(FVector::YAxisVector, H), FQuat(FVector::YAxisVector, -H), FQuat(FVector::XAxisVector, H), FQuat(FVector::XAxisVector, -H) };
	for (const FQuat& S : Side) { const FQuat T = Q * S; Out.Quad(m, T, At + FVector(0, m.Size, 0) + T.RotateVector(FVector(0, 0, m.Size)), Pt); } // always all six: the smoothing finds a piece again by its number of corners
}
void BlockStart(M& m, const Birth& b)
{
	const uint32 S = b.Spec.State; if (MCMoteWorld::IsAir(S) || MCMoteWorld::Piston(S) || !MCMoteWorld::Crumbles(S)) { m.bDead = true; return; }
	m.V = Puff(b.V); m.Picture = MCMoteWorld::Picture(S); m.Tint = Rgb(MCMoteWorld::BlockTint(S, m.P)) * 0.6f; CrumbStart(m);
}
void ItemStart(M& m, const FMCMotePicture* Picture, const FVector& V) { m.V = V; if (Picture) m.Picture = Picture; CrumbStart(m); }
void DustStart(M& m, const Birth& b) { m.V = Puff(b.V) * 0.1; m.Size *= 0.75f * b.Spec.Scale; m.Life = FMath::Max((int32)(Ticks(8) * b.Spec.Scale), 1); }
FVector3f Mottled(int32 Color, float Shade) { return Rgb(Color) * Shade * FVector3f(Range(0.8f, 1), Range(0.8f, 1), Range(0.8f, 1)); }
void SandStart(M& m, const Birth& b)
{
	const uint32 S = b.Spec.State; if (!MCMoteWorld::IsAir(S) && MCMoteWorld::Unseen(S)) { m.bDead = true; return; }
	m.Tint = Rgb(MCMoteWorld::DustTint(S, m.P)); m.Size *= 0.675f; m.Life = FMath::Max((int32)(Ticks(32) * 0.9f), 1); m.A = Swing(0.05f) * Tau; m.Turn = Range(0, Tau);
}
void SandStep(M& m) { m.V.Y = FMath::Max(m.V.Y, -0.14); if (m.bGrounded) m.Turn = m.TurnWas = 0; else m.Turn += m.A; }
struct FLeaf { float Fall, Side; bool bSwirl; float Scale, Start; }; constexpr FLeaf Petal{ 0.25f, 2, false, 1, 0 }, Broad{ 0.07f, 10, true, 2, 0.021f };
void LeafStart(M& m, const FLeaf& L) { m.Life = 300; m.Fall = L.Fall * 0.003f; m.Size = m.Box = L.Scale * (Coin() ? 0.05f : 0.075f); m.V = FVector(0, -L.Start, 0); m.A = Unit(); m.B = FMath::DegreesToRadians(Coin() ? 30.0f : -30.0f); m.C = FMath::DegreesToRadians(Coin() ? 5.0f : -5.0f); }
template <bool bBroad> void LeafStep(M& m) // the wind takes a leaf more and more: petals drift away, broad leaves circle
{
	const FLeaf& L = bBroad ? Broad : Petal; const float T = m.T(), Turning = FMath::DegreesToRadians(L.bSwirl ? (1000 + 3000 * m.A) * T : 60 * m.A), Push = L.Side * 0.0025f * (L.bSwirl ? T : FMath::Pow(T, 1.25f));
	if (m.bGrounded || m.Age > 1 && (m.V.X == 0 || m.V.Z == 0)) m.bDead = true; m.V.X += Push * FMath::Cos(Turning); m.V.Z += Push * FMath::Sin(Turning); m.B += m.C / 20; m.Turn += m.B / 20;
}
float InAndOut(float T, float Out, float In) { return FMath::Clamp(FMath::Min(T / In, (1 - T) / Out), 0.0f, 1.0f); }
void FireflyStart(M& m, const Birth& b) { m.V = Puff(FVector(Swing(0.5f), Coin() ? b.V.Y : -b.V.Y, Swing(0.5f))) * 0.8; m.Size *= 1.125f; m.Life = Int(200, 300); m.Alpha = 0; }
void FireflyStep(M& m) { if (!MCMoteWorld::IsAir(m.P)) m.bDead = true; m.Alpha = InAndOut(m.T(), 0.3f, 0.5f); m.D = 255 * InAndOut(m.T(), 0.1f, 0.3f); if (m.Age == 1 || Unit() > 0.95f) m.V = Swing3(0.05f); }

// ---- blasts and signals ----
void BoomStart(M& m, const Birth& b) { Grey(m, 0.4f, 1); m.Size = 2 - (float)b.V.X; m.Life = Int(6, 9); }
void Scatter(const M& m, const TCHAR* Kind, int32 N, float Wide) { while (N-- > 0) Send(Kind, m.P + FVector(Peak(Wide), Peak(Wide), Peak(Wide)), FVector((m.Age - 1.0) / m.Life, 0, 0)); }
void GustStart(M& m, const Birth&) { m.Size = 1; m.Life = Int(12, 15); }
FQuat Yaw(double A) { return FQuat(FVector::YAxisVector, A); } FQuat Tilt(double A) { return FQuat(FVector::XAxisVector, A); }
void TwoFaced(const M& m, FMCMoteDraw& Out, float Pt, const FQuat& Front, const FQuat& Back) { const FVector At = FMath::Lerp(m.Was, m.P, (double)Pt) - Out.Eye; Out.Quad(m, Front, At, Pt); Out.Quad(m, Back, At, Pt); }
void ShriekFly(M& m) { if (m.A > 0) { m.A -= 1; m.Age = 0; return; } m.P.Y += m.V.Y; m.V.Y *= 0.98; }
void ShriekDraw(const M& m, FMCMoteDraw& Out, float Pt) { if (m.A > 0) return; M n = m; n.Alpha = 1 - FMath::Min(m.T(Pt), 1.0f); n.Size = m.Size * FMath::Min(m.T(Pt) * 0.75f, 1.0f); constexpr double S = UE_DOUBLE_PI / 3; TwoFaced(n, Out, Pt, Tilt(-S), Yaw(UE_DOUBLE_PI) * Tilt(S)); }
bool SignalGoal(const M& m, FVector& Goal) { const FMCMoteSpec& S = m.More->Spec; Goal = S.Target; if (!S.TargetEntity) return true; if (!MCMoteWorld::Entity(S.TargetEntity, Goal)) return false; Goal.Y += S.TargetYOffset; return true; }
void SignalAim(M& m) { FVector Goal; if (!SignalGoal(m, Goal)) { m.bDead = true; return; } const FVector D = m.P - Goal; m.A = m.C; m.B = m.D; m.C = FMath::Atan2(D.X, D.Z); m.D = FMath::Atan2(D.Y, FVector2D(D.X, D.Z).Size()); } // A and B: heading a tick ago
void SignalStart(M& m, const Birth& b) { More(m).Spec = b.Spec; m.Size = 0.3f; m.Life = b.Spec.Duration; SignalAim(m); m.A = m.C; m.B = m.D; }
void SignalFly(M& m) { FVector Goal; if (SignalGoal(m, Goal)) HomeIn(m, Goal); SignalAim(m); }
void SignalDraw(const M& m, FMCMoteDraw& Out, float Pt) { const float Sway = FMath::Sin((m.Age + Pt - Tau) * 0.05f) * 2, H = FMath::Lerp(m.A, m.C, Pt), U = FMath::Lerp(m.B, m.D, Pt) + UE_HALF_PI; TwoFaced(m, Out, Pt, Yaw(H) * Tilt(-U) * Yaw(Sway), Yaw(H - UE_PI) * Tilt(U) * Yaw(Sway)); }
void GrowthStart(M& m, const Birth& b, float Up) { m.V = b.V + FVector(0, Up, 0); m.Size *= Range(0.5f, 1.1f); m.Life = 8; }
void ChargeStart(M& m, const Birth& b, float Large, int32 A, int32 B) { m.V = b.V; m.Size *= Large; m.Life = Int(A, B); }

// ---- fireworks ----
void StarStart(M& m, const Birth& b) { m.V = b.V; m.Size *= 0.75f; m.Life = Int(48, 59); m.Alpha = 0.99f; }
void StarStep(M& m) // D: 1 leaves a trail, 2 twinkles, 3 both
{
	FadeLate(m); if (!((int32)m.D & 1) || m.Age >= m.Life / 2 || (m.Age + m.Life) & 1) return;
	FMCMote N = m; N.V = FVector::ZeroVector; N.Life = Int(48, 59); N.Age = N.Life / 2; N.D = (float)((int32)m.D & 2); N.Was = N.P; MCParticles::Put(MoveTemp(N));
}
void StarDraw(const M& m, FMCMoteDraw& Out, float Pt) { if (((int32)m.D & 2) && m.Age >= m.Life / 3 && ((m.Age + m.Life) / 3 & 1)) return; Out.Quad(m, Out.Face, FMath::Lerp(m.Was, m.P, (double)Pt) - Out.Eye, Pt); }
void FlashPaint(M& m, float Pt) { const float T = (m.Age + Pt - 1) / 4; m.Alpha = 0.6f - T * 0.5f; m.Size = 7.1f * FMath::Sin(T * UE_PI); }

void Star(const M& Rocket, const FMCFireworkExplosion& E, const FVector& V)
{
	static const FMCMoteSpec Kind(TEXT("firework")); FMCMote N; if (!MCParticles::Make(Kind, Rocket.P, V, N)) return; auto Pick = [](const TArray<int32>& C) { return C[Int(0, C.Num() - 1)]; };
	N.Tint = E.Colors.Num() ? Rgb(Pick(E.Colors)) : Rgb(0x1E1B1B); if (E.FadeColors.Num()) FadeTo(N, Pick(E.FadeColors)); N.D = (E.bTrail ? 1.0f : 0.0f) + (E.bTwinkle ? 2.0f : 0.0f); MCParticles::Put(MoveTemp(N));
}
void Ball(const M& m, const FMCFireworkExplosion& E, float Speed, int32 Count) // evenly over a sphere, then shaken a little
{
	for (int32 I = 0; I < Count; ++I) { const float Y = 1 - 2 * (I + 0.5f) / Count, Ring = FMath::Sqrt(1 - Y * Y), A = I * 2.3999632f; Star(m, E, (FVector(FMath::Cos(A) * Ring, Y, FMath::Sin(A) * Ring) + Swing3(0.12f)).GetSafeNormal() * Speed * (1 + Bell() * 0.02f)); }
}
void Figure(const M& m, const FMCFireworkExplosion& E, TConstArrayView<FVector2D> Half, float Fan) // half an outline, mirrored, three times as a fan
{
	constexpr float Speed = 0.5f; const float First = Range(0, UE_PI); Star(m, E, FVector(Half[0].X, Half[0].Y, 0) * Speed);
	for (int32 Leaf = 0; Leaf < 3; ++Leaf) { const FQuat Turned = Yaw(-(First + Leaf * UE_PI * Fan)); for (int32 I = 1; I < Half.Num(); ++I) for (int32 S = 1; S <= 4; ++S) { const FVector2D P = FMath::Lerp(Half[I - 1], Half[I], S / 4.0); for (const float Side : { -1.0f, 1.0f }) Star(m, E, Turned.RotateVector(FVector(P.X * Side, 0, 0)) * Speed + FVector(0, P.Y * Speed, 0)); } }
}
void RocketStep(M& m) // one burst every other tick; a twinkle at the end if any star twinkles
{
	const TArray<FMCFireworkExplosion>& All = m.More->Stars; const int32 Now = m.Age - 1; const TCHAR* Far = FVector::DistSquared(GMCPlayer.CameraPos(0), m.P) >= 256 ? TEXT("_far") : TEXT("");
	auto Say = [&](const TCHAR* Name, float Low) { MCMoteWorld::Sound(m.P, *(FString(TEXT("entity.firework_rocket.")) + Name + Far), EMCSoundSource::Ambient, 20, Low + Unit() * (Low > 0.92f ? 0.1f : 0.15f), true); };
	if (Now == 0) Say(All.Num() > 2 || All.ContainsByPredicate([](const FMCFireworkExplosion& E) { return E.Shape == 1; }) ? TEXT("large_blast") : TEXT("blast"), 0.95f);
	if (!(Now & 1) && Now / 2 < All.Num())
	{
		static const FVector2D StarHalf[] = { { 0, 1 }, { 0.3455, 0.309 }, { 0.9511, 0.309 }, { 0.3796, -0.1265 }, { 0.6122, -0.8041 }, { 0, -0.3592 } }, FaceHalf[] = { { 0, 0.2 }, { 0.2, 0.2 }, { 0.2, 0.6 }, { 0.6, 0.6 }, { 0.6, 0.2 }, { 0.2, 0.2 }, { 0.2, 0 }, { 0.4, 0 }, { 0.4, -0.6 }, { 0.2, -0.6 }, { 0.2, -0.4 }, { 0, -0.4 } };
		const FMCFireworkExplosion& E = All[Now / 2];
		switch (E.Shape)
		{
		case 0: Ball(m, E, 0.25f, 98); break;
		case 1: Ball(m, E, 0.5f, 386); break;
		case 2: Figure(m, E, StarHalf, 0.34f); break;
		case 3: Figure(m, E, FaceHalf, 0.034f); break;
		case 4: { const FVector Lean(Bell() * 0.05f, 0, Bell() * 0.05f); for (int32 I = 0; I < 70; ++I) Star(m, E, m.V * 0.5 + Lean + FVector(Bell() * 0.15f, Unit() * 0.5f, Bell() * 0.15f)); break; }
		}
		FMCMoteSpec Flash(TEXT("flash")); Flash.Color = E.Colors.Num() ? E.Colors[0] : 0x1E1B1B; MCParticles::Add(Flash, m.P, FVector::ZeroVector, true);
	}
	if (m.Age >= m.Life && m.bMark) Say(TEXT("twinkle"), 0.9f);
}

void GuardianDraw(const M& m, FMCMoteDraw& Out, float Pt) // the elder guardian that rushes past one's face
{
	if (!Out.Models || !m.More || !m.More->Model) return; const float T = m.T(Pt); FMCPose Pose; FVector Axis; float Angle; Out.Face.ToAxisAndAngle(Axis, Angle); if (Angle != 0) Pose.RotAxis(Axis, Angle);
	Pose.Deg(XP, 60 - 150 * T); const double S = 1 / 2.35; Pose.Scale(S, -S, -S); Pose.Translate(0, -0.56, 3.5); FMCModelMesh& Mesh = Out.Models->FindOrAdd(TEXT("mob/guardian/guardian_elder|t")); const int32 First = Mesh.P.Num();
	MCModel_Emit(*m.More->Model->root, Pose, FColor::White, 255, 0.0, Mesh); for (int32 I = First; I < Mesh.P.Num(); ++I) { Mesh.L.Add(FVector2D(240, 240)); Mesh.C[I].A = (uint8)((0.05f + 0.5f * FMath::Sin(T * UE_PI)) * 255); }
}

TMap<FString, K> Table()
{
	TMap<FString, K> T; auto A = [&](const TCHAR* Names, const K& k) { TArray<FString> N; FString(Names).ParseIntoArray(N, TEXT(" ")); for (const FString& X : N) T.Add(X, k); };
	#define START [](M& m, const Birth& b)
	// water and what floats in it
	A(TEXT("bubble"), { .Fall = -0.002f, .Keep = 0.85f, .Box = 0.02f, .Start = BubbleStart, .Step = [](M& m) { if (!InWater(m)) m.bDead = true; } });
	A(TEXT("bubble_column_up"), { .Fall = -0.005f, .Keep = 0.85f, .Rub = 0.7f, .Box = 0.02f, .Start = ColumnStart, .Step = ColumnStep });
	A(TEXT("bubble_pop"), { .Film = F::Play, .Fall = 0.008f, .Keep = 1, .Start = START { m.V = b.V; m.Life = 4; } });
	A(TEXT("sulfur_bubbles"), { .Fall = -0.0016f, .Keep = 0.85f, .Box = 0.02f, .Start = SulfurBubbleStart, .Step = SulfurBubbleStep });
	A(TEXT("current_down"), { .Box = 0.02f, .bGhost = true, .Start = START { m.A = b.Spec.Radius; m.Size *= Range(0.2f, 0.8f); m.Life = Int(30, 89); }, .Fly = SinkFly });
	A(TEXT("rain"), { .Fall = 0.06f, .Rub = 0.7f, .Box = 0.01f, .Start = RainStart, .Step = RainStep });
	A(TEXT("splash"), { .Fall = 0.04f, .Rub = 0.7f, .Box = 0.01f, .Start = SplashStart, .Step = RainStep });
	A(TEXT("fishing"), { .Film = F::First, .Box = 0.01f, .Start = START { m.V = b.V; m.Life = Ticks(8); }, .Step = WakeStep });
	A(TEXT("underwater"), { .Keep = 1, .Box = 0.01f, .bGhost = true, .Start = START { Afloat(m, 0.2f, 0.8f, FVector3f(0.4f, 0.4f, 0.7f)); } });
	A(TEXT("crimson_spore"), { .Keep = 1, .Box = 0.01f, .bGhost = true, .Start = START { Spore(m, FVector::ZeroVector, FVector3f(0.9f, 0.4f, 0.5f)); } });
	A(TEXT("warped_spore"), { .Keep = 1, .Box = 0.001f, .bGhost = true, .Start = START { Spore(m, FVector(0, -0.19 * Unit() * Unit(), 0), FVector3f(0.1f, 0.1f, 0.3f)); } });
	A(TEXT("spore_blossom_air"), { .Fall = 0.01f * Pull, .Keep = 1, .Box = 0.01f, .bGhost = true, .Start = START { Spore(m, FVector(0, -0.8, 0), FVector3f(0.32f, 0.5f, 0.22f)); m.Life = Int(500, 1000); }, .Most = 1000 });
	K Ink{ .Film = F::Play, .Look = W::Soft, .Glow = G::Bright, .Keep = 0.92f, .bGhost = true, .Start = START { InkStart(m, b, 0); }, .Step = InkStep }; A(TEXT("squid_ink"), Ink); Ink.Start = START { InkStart(m, b, 0x33CC99); }; A(TEXT("glow_squid_ink"), Ink);
	A(TEXT("freezing"), { .Fall = 0.003f, .Keep = 1, .Start = FrostStart, .Step = FrostStep });
	K Cloud{ .Film = F::Play, .Look = W::Soft, .Grow = R::Pop, .Keep = 0.96f, .bGhost = true, .Start = CloudStart, .Step = CloudStep }; A(TEXT("cloud"), Cloud); Cloud.Start = START { CloudStart(m, b); m.Tint = FVector3f(0.22f, 1, 0.53f); m.Alpha = 0.4f; }; A(TEXT("sneeze"), Cloud);
	K Crit{ .Grow = R::Pop, .Fall = 0.02f, .Keep = 0.7f, .bGhost = true, .Start = CritStart, .Step = CritStep }; A(TEXT("crit"), Crit); Crit.Start = START { CritStart(m, b); m.Tint *= FVector3f(0.3f, 0.8f, 1); }; A(TEXT("enchanted_hit"), Crit);
	Crit.Start = START { CritStart(m, { b.Spec, b.V + FVector(0, 1, 0) }); m.Life = 20; }; A(TEXT("damage_indicator"), Crit);

	// magic
	K Swirl{ .Film = F::Play, .Look = W::Soft, .Fall = -0.004f, .Keep = 0.96f, .bGhost = true, .bSpreads = true, .Start = SwirlStart, .Step = SwirlStep }; A(TEXT("infested raid_omen trial_omen"), Swirl);
	Swirl.Start = START { SwirlStart(m, b); m.Tint = Rgb(b.Spec.Color); Power(m, b.Spec.Power); }; A(TEXT("effect instant_effect"), Swirl);
	Swirl.Start = START { SwirlStart(m, b); m.Tint = Rgb(b.Spec.Color); m.Alpha = m.A = (b.Spec.Color >> 24 & 255) / 255.0f; }; A(TEXT("entity_effect"), Swirl);
	Swirl.Start = START { SwirlStart(m, b); m.Tint = FVector3f(1, 0, 1) * Range(0.35f, 0.85f); }; A(TEXT("witch"), Swirl);
	K Speck{ .Keep = 0.99f, .Box = 0.02f, .bGhost = true, .Start = SpeckStart }; A(TEXT("mycelium"), Speck);
	Speck.Start = START { SpeckStart(m, b); m.Tint = FVector3f::OneVector; }; A(TEXT("happy_villager egg_crack"), Speck);
	Speck.Start = START { SpeckStart(m, b); m.Tint = FVector3f::OneVector; m.Life = Int(3, 7); }; A(TEXT("composter"), Speck);
	Speck.Start = START { SpeckStart(m, b); m.Tint = FVector3f(0.3f, 0.5f, 1); m.Life /= 2; }; A(TEXT("dolphin"), Speck);
	K Heart{ .Grow = R::Pop, .Keep = 0.86f, .bGhost = true, .bSpreads = true, .Start = HeartStart }; A(TEXT("heart"), Heart); Heart.Start = START { HeartStart(m, b); m.P.Y += 0.5; }; A(TEXT("angry_villager"), Heart);
	A(TEXT("note"), { .Grow = R::Pop, .Keep = 0.66f, .Rub = 0.7f, .bSpreads = true, .Start = NoteStart });
	K Shine{ .Film = F::Play, .Glow = G::Brighter, .Keep = 0.96f, .bGhost = true, .bSpreads = true, .Start = START { SwirlSpeed(m, b); m.Size *= 0.75f; m.Life = Ticks(8); m.Tint = Coin() ? FVector3f(0.6f, 1, 0.8f) : FVector3f(0.08f, 0.4f, 0.4f); } }; A(TEXT("glow"), Shine);
	Shine.Start = START { SparkStart(m, b.V * 0.25, FVector3f(1, 0.9f, 1), 2, 3); }; A(TEXT("electric_spark"), Shine);
	Shine.Start = START { SparkStart(m, b.V * 0.01, Coin() ? FVector3f(0.29f, 0.58f, 0.51f) : FVector3f(0.43f, 0.77f, 0.62f), 10, 39); }; A(TEXT("scrape"), Shine);
	Shine.Start = START { SparkStart(m, b.V * FVector(0.005, 0.01, 0.005), FVector3f(1, 0.9f, 1), 10, 39); }; A(TEXT("wax_off"), Shine);
	Shine.Start = START { SparkStart(m, b.V * FVector(0.005, 0.01, 0.005), FVector3f(0.91f, 0.55f, 0.08f), 10, 39); }; A(TEXT("wax_on"), Shine);
	A(TEXT("enchant nautilus"), { .Glow = G::Late, .Start = RuneStart, .Fly = RuneFly });
	A(TEXT("vault_connection"), { .Look = W::Soft, .Glow = G::Lit, .Start = START { RuneStart(m, b); m.Size *= 1.5f; m.Alpha = 0; }, .Fly = RuneFly, .Paint = [](M& m, float Pt) { m.Alpha = 0.6f * FMath::Clamp((m.T(Pt) - 0.25f) / 0.75f, 0.0f, 1.0f); } });
	A(TEXT("ominous_spawning"), { .Glow = G::Lit, .Start = START { PathStart(m, b); m.Size *= Range(3, 5); m.Life = Int(25, 29); }, .Fly = StraightFly });
	A(TEXT("portal"), { .Glow = G::Late, .Grow = R::Swell, .Start = PortalStart, .Fly = PortalFly });
	A(TEXT("reverse_portal"), { .Glow = G::Late, .Grow = R::Fade, .Start = START { PortalStart(m, b); m.Size *= 1.5f; m.Life = Int(60, 61); }, .Fly = [](M& m) { m.P += m.V * m.T(); } });
	A(TEXT("end_rod"), { .Film = F::Play, .Look = W::Soft, .Glow = G::Bright, .Fall = 0.0125f * Pull, .Keep = 0.91f, .bGhost = true, .Start = START { m.V = b.V; m.Size *= 0.75f; m.Life = Int(60, 71); FadeTo(m, 0xF2DEC9); }, .Step = FadeLate });
	A(TEXT("totem_of_undying"), { .Film = F::Play, .Look = W::Soft, .Glow = G::Bright, .Fall = 0.05f, .Keep = 0.6f, .Rub = 0.7f, .Start = START { m.V = b.V; m.Size *= 0.75f; m.Life = Int(60, 71); m.Tint = Int(0, 3) ? FVector3f(Range(0.1f, 0.3f), Range(0.4f, 0.7f), Range(0, 0.2f)) : FVector3f(Range(0.6f, 0.8f), Range(0.6f, 0.9f), Range(0, 0.2f)); }, .Step = FadeLate });
	A(TEXT("dragon_breath"), { .Film = F::Play, .Grow = R::Pop, .Start = START { m.V = b.V; m.Tint = FVector3f(Range(0.72f, 0.87f), 0, Range(0.82f, 0.98f)); m.Size *= 0.75f; m.Life = Ticks(20); Power(m, b.Spec.Power); }, .Fly = BreathFly });

	// drops
	using D = FMCDrip; const FVector3f Honey(0.582f, 0.448f, 0.082f);
	A(TEXT("dripping_water"), Drop({ D::Hanging, 1, WaterTint, TEXT("falling_water") }, 0.0012f, false)); A(TEXT("falling_water"), Drop({ D::Falling, 1, WaterTint, TEXT("splash") }, 0.06f, false));
	A(TEXT("dripping_lava"), Drop({ D::Hanging, 2, LavaTint, TEXT("falling_lava"), nullptr, true }, 0.0012f, true)); A(TEXT("falling_lava"), Drop({ D::Falling, 2, LavaTint, TEXT("landing_lava") }, 0.06f, true)); A(TEXT("landing_lava"), Drop({ D::Lying, 2, LavaTint }, 0.06f, true));
	A(TEXT("dripping_dripstone_water"), Drop({ D::Hanging, 1, WaterTint, TEXT("falling_dripstone_water") }, 0.0012f, false)); A(TEXT("falling_dripstone_water"), Drop({ D::Falling, 1, WaterTint, TEXT("splash"), TEXT("block.pointed_dripstone.drip_water") }, 0.06f, false));
	A(TEXT("dripping_dripstone_lava"), Drop({ D::Hanging, 2, LavaTint, TEXT("falling_dripstone_lava"), nullptr, true }, 0.0012f, true)); A(TEXT("falling_dripstone_lava"), Drop({ D::Falling, 2, LavaTint, TEXT("landing_lava"), TEXT("block.pointed_dripstone.drip_lava") }, 0.06f, true));
	K Slow = Drop({ D::Hanging, 0, FVector3f(0.622f, 0.508f, 0.082f), TEXT("falling_honey") }, 0.0006f, false); Slow.Start = DripLong<100>; A(TEXT("dripping_honey"), Slow); A(TEXT("falling_honey"), Drop({ D::Falling, 0, Honey, TEXT("landing_honey"), TEXT("block.beehive.drip") }, 0.01f, false));
	Slow = Drop({ D::Lying, 0, FVector3f(0.522f, 0.408f, 0.082f) }, 0.06f, false); Slow.Start = DripLong<128>; A(TEXT("landing_honey"), Slow);
	Slow = Drop({ D::Hanging, 0, TearTint, TEXT("falling_obsidian_tear") }, 0.0006f, true); Slow.Start = DripLong<100>; A(TEXT("dripping_obsidian_tear"), Slow); A(TEXT("falling_obsidian_tear"), Drop({ D::Falling, 0, TearTint, TEXT("landing_obsidian_tear") }, 0.01f, true));
	Slow = Drop({ D::Lying, 0, TearTint }, 0.06f, true); Slow.Start = DripLong<28>; A(TEXT("landing_obsidian_tear"), Slow);
	Slow = Drop({ D::Falling, 0, FVector3f(0.92f, 0.782f, 0.72f) }, 0.007f, false); Slow.Start = DripLong<16>; A(TEXT("falling_nectar"), Slow); Slow = Drop({ D::Falling, 0, FVector3f(0.32f, 0.5f, 0.22f) }, 0.005f, false); Slow.Start = START { DripStart(m, b); m.Life = (int32)(64 / Range(0.1f, 0.9f)); }; A(TEXT("falling_spore_blossom"), Slow);

	// smoke, fire, steam
	K Wisp{ .Film = F::Play, .Grow = R::Pop, .Fall = -0.004f, .Keep = 0.96f, .Rub = 0.7f, .bSpreads = true, .Start = START { SmallSmoke(m, b, 1); } }; A(TEXT("smoke"), Wisp); Wisp.Start = START { SmallSmoke(m, b, 2.5f); }; A(TEXT("large_smoke"), Wisp);
	Wisp.Start = START { SmallSmoke(m, b, 1); m.Tint = FVector3f(0.7294f, 0.6941f, 0.7608f); }; A(TEXT("white_smoke"), Wisp);
	Wisp.Keep = 0.725f; Wisp.Fall = 0; Wisp.Start = SteamStart; A(TEXT("geyser_base geyser_poof"), Wisp); Wisp.Keep = 0.96f;
	Wisp.Look = W::Soft; Wisp.Fall = -0.0008f; Wisp.Start = GasStart; Wisp.Step = [](M& m) { m.Alpha = FMath::Min(1.0f, 1.5f - m.T()); }; A(TEXT("noxious_gas"), Wisp); Wisp.Step = nullptr;
	Wisp.Look = W::Solid; Wisp.bGhost = true; Wisp.Fall = 0.004f; Wisp.Start = START { Smoke(m, FVector::ZeroVector, FVector(0.1, -0.1, 0.1), 1, 0.5f, 20); }; A(TEXT("ash"), Wisp); Wisp.Fall = 0.0005f; Wisp.Start = WhiteAshStart; A(TEXT("white_ash"), Wisp);
	Wisp.Fall = 0.0176f; Wisp.Keep = 0.883f; Wisp.Start = PlumeStart; Wisp.Step = [](M& m) { m.Fall *= 0.88f; m.Keep *= 0.92f; }; A(TEXT("dust_plume"), Wisp);
	A(TEXT("noxious_gas_cloud"), { .Start = START { m.Life = 20; }, .Fly = Still, .Step = GasCloudStep, .Group = EMCMoteGroup::Hidden });
	A(TEXT("geyser"), { .Start = START { m.Life = 20; More(m).Spec = b.Spec; m.A = b.V.X; m.B = b.V.Y; m.C = b.V.Z; }, .Fly = Still, .Step = GeyserStep, .Group = EMCMoteGroup::Hidden });
	A(TEXT("geyser_plume"), { .Film = F::Play, .Keep = 1, .Rub = 0.7f, .bSpreads = true, .Start = JetStart, .Step = JetStep });
	K Camp{ .Look = W::Soft, .Fall = 3e-6f, .Keep = 1, .Box = 0.25f, .Start = CampfireStart, .Step = CampfireStep }; A(TEXT("campfire_cosy_smoke"), Camp); Camp.Start = START { CampfireStart(m, b); m.Life += 200; m.Alpha = 0.95f; }; A(TEXT("campfire_signal_smoke"), Camp);
	K Flame{ .Glow = G::Brighter, .Grow = R::Half, .Keep = 0.96f, .bGhost = true, .Start = Rise }; A(TEXT("flame copper_fire_flame soul_fire_flame"), Flame); Flame.Start = START { Rise(m, b); m.Size *= 0.5f; }; A(TEXT("small_flame"), Flame);
	K Soul{ .Film = F::Play, .Look = W::Soft, .Keep = 0.96f, .Rub = 0.7f, .Start = START { Rise(m, b); m.Size *= 1.5f; } }; A(TEXT("soul"), Soul); Soul.Glow = G::Lit; A(TEXT("sculk_soul"), Soul);
	A(TEXT("lava"), { .Glow = G::Lit, .Grow = R::Away, .Fall = 0.03f, .Keep = 0.999f, .Rub = 0.7f, .Start = LavaStart, .Step = LavaStep });
	K Poof{ .Film = F::Play, .Fall = -0.004f, .Keep = 0.9f, .Rub = 0.7f, .Start = START { PoofStart(m, b, 6); } }; A(TEXT("poof"), Poof); Poof.Fall = 0.02f; A(TEXT("spit"), Poof);
	A(TEXT("snowflake"), { .Film = F::Play, .Fall = 0.009f, .Keep = 0.95f, .Rub = 0.7f, .Start = START { PoofStart(m, b, 1); m.Tint = FVector3f(0.923f, 0.964f, 0.999f); }, .Step = [](M& m) { m.V.Y *= 0.947; } });

	// pieces of blocks and items
	K Crumb{ .Look = W::AsPicture, .Fall = Pull, .Rub = 0.7f, .Start = BlockStart, .Step = CrumbStep, .Draw = CrumbDraw }; A(TEXT("block"), Crumb);
	Crumb.Start = START { BlockStart(m, b); m.V = FVector(Bell() / 30, b.V.Y + Bell() / 2, Bell() / 30); m.Life = Int(20, 39); }; A(TEXT("dust_pillar"), Crumb); Crumb.Start = START { BlockStart(m, b); m.V = FVector::ZeroVector; m.Life = Int(1, 10); }; A(TEXT("block_crumble"), Crumb);
	Crumb.Start = START { ItemStart(m, MCMoteWorld::ItemPicture(b.Spec.ItemId), Puff(FVector::ZeroVector) * 0.1 + b.V); }; A(TEXT("item"), Crumb); Crumb.Start = START { ItemStart(m, MCMoteWorld::ItemPicture(MCItemModels::IdOf(TEXT("slime_ball"))), Puff(FVector::ZeroVector)); }; A(TEXT("item_slime"), Crumb);
	Crumb.Start = START { ItemStart(m, MCMoteWorld::ItemPicture(MCItemModels::IdOf(TEXT("cobweb"))), Puff(FVector::ZeroVector)); }; A(TEXT("item_cobweb"), Crumb); Crumb.Film = F::First; Crumb.Start = START { ItemStart(m, nullptr, Puff(FVector::ZeroVector)); }; A(TEXT("sulfur_cube_goo"), Crumb);
	A(TEXT("block_marker"), { .Look = W::AsPicture, .bGhost = true, .Start = START { m.Picture = MCMoteWorld::Picture(b.Spec.State); m.Size = 0.5f; m.Life = 80; }, .Fly = Still });
	A(TEXT("falling_dust"), { .Film = F::Play, .Grow = R::Pop, .Fall = 0.003f, .Keep = 1, .Start = SandStart, .Step = SandStep });
	K Dust{ .Film = F::Play, .Grow = R::Pop, .Keep = 0.96f, .Rub = 0.7f, .bSpreads = true, .Start = START { DustStart(m, b); m.Tint = Mottled(b.Spec.Color, Range(0.6f, 1)); } }; A(TEXT("dust"), Dust);
	Dust.Start = START { DustStart(m, b); const float S = Range(0.6f, 1); More(m).From = Mottled(b.Spec.Color, S); More(m).To = Mottled(b.Spec.ToColor, S); }; Dust.Paint = [](M& m, float Pt) { m.Tint = FMath::Lerp(m.More->From, m.More->To, (m.Age + Pt) / (m.Life + 1)); }; A(TEXT("dust_color_transition"), Dust);
	A(TEXT("cherry_leaves"), { .Keep = 1, .Start = START { LeafStart(m, Petal); }, .Step = LeafStep<false> }); K Leaf{ .Keep = 1, .Start = START { LeafStart(m, Broad); }, .Step = LeafStep<true> }; A(TEXT("pale_oak_leaves red_poplar_leaves orange_poplar_leaves yellow_poplar_leaves"), Leaf);
	Leaf.Start = START { LeafStart(m, Broad); m.Tint = Rgb(b.Spec.Color); }; A(TEXT("tinted_leaves"), Leaf);
	A(TEXT("firefly"), { .Look = W::Soft, .Glow = G::Own, .Keep = 0.96f, .Rub = 0.7f, .bSpreads = true, .Start = FireflyStart, .Step = FireflyStep });

	// blasts and signals
	A(TEXT("explosion"), { .Film = F::Play, .Glow = G::Bright, .Start = BoomStart, .Fly = Still }); A(TEXT("sonic_boom"), { .Film = F::Play, .Glow = G::Bright, .Start = START { BoomStart(m, b); m.Size = 1.5f; m.Life = 16; }, .Fly = Still });
	A(TEXT("sweep_attack"), { .Film = F::Play, .Glow = G::Bright, .Start = START { BoomStart(m, b); m.Size /= 2; m.Life = 4; }, .Fly = Still });
	A(TEXT("gust"), { .Film = F::Play, .Glow = G::Bright, .Start = GustStart, .Fly = Still }); A(TEXT("small_gust"), { .Film = F::Play, .Glow = G::Bright, .Start = START { GustStart(m, b); m.Size = 0.15f; }, .Fly = Still });
	A(TEXT("explosion_emitter"), { .Start = START { m.Life = 8; }, .Fly = Still, .Step = [](M& m) { Scatter(m, TEXT("explosion"), 6, 4); }, .Group = EMCMoteGroup::Hidden });
	A(TEXT("gust_emitter_large"), { .Start = START { m.Life = 8; }, .Fly = Still, .Step = [](M& m) { Scatter(m, TEXT("gust"), 3, 3); }, .Group = EMCMoteGroup::Hidden });
	A(TEXT("gust_emitter_small"), { .Start = START { m.Life = 4; }, .Fly = Still, .Step = [](M& m) { if (m.Age % 3 == 1) Scatter(m, TEXT("gust"), 3, 1); }, .Group = EMCMoteGroup::Hidden });
	A(TEXT("sculk_charge"), { .Film = F::Play, .Look = W::Soft, .Glow = G::Lit, .Keep = 0.96f, .bGhost = true, .Start = START { ChargeStart(m, b, 1.5f, 8, 19); m.Turn = m.TurnWas = b.Spec.Roll; } });
	A(TEXT("sculk_charge_pop"), { .Film = F::Play, .Look = W::Soft, .Glow = G::Lit, .Keep = 0.96f, .bGhost = true, .Start = START { ChargeStart(m, b, 1, 6, 9); } });
	A(TEXT("shriek"), { .Look = W::Soft, .Glow = G::Lit, .Start = START { m.A = b.Spec.Delay; m.V = FVector(0, 0.1, 0); m.Size = 0.85f; m.Life = 30; }, .Fly = ShriekFly, .Draw = ShriekDraw });
	A(TEXT("vibration"), { .Look = W::Soft, .Glow = G::Lit, .Start = SignalStart, .Fly = SignalFly, .Draw = SignalDraw });
	A(TEXT("trail"), { .Glow = G::Bright, .Start = START { More(m).Spec = b.Spec; m.Size = 0.26f; m.Life = b.Spec.Duration; m.Tint = (Rgb(b.Spec.Color) * FVector3f(Range(0.875f, 1.125f), Range(0.875f, 1.125f), Range(0.875f, 1.125f))).ComponentMin(FVector3f::OneVector); }, .Fly = [](M& m) { HomeIn(m, m.More->Spec.Target); } });
	A(TEXT("pause_mob_growth"), { .Rub = 0.7f, .Start = START { GrowthStart(m, b, -0.03f); } }); A(TEXT("reset_mob_growth"), { .Rub = 0.7f, .Start = START { GrowthStart(m, b, 0.03f); } });
	A(TEXT("trial_spawner_detection trial_spawner_detection_ominous"), { .Film = F::Play, .Glow = G::Lit, .Grow = R::Pop, .Fall = -0.004f, .Keep = 0.96f, .Rub = 0.7f, .bSpreads = true, .bUpright = true, .Start = START { m.V = FVector(0, Puff(FVector::ZeroVector).Y * 0.9, 0) + b.V; m.Size *= 1.125f; m.Life = (int32)(12 / Range(0.5f, 1)); } });

	// fireworks, and the guardian's face
	A(TEXT("firework"), { .Film = F::Play, .Look = W::Soft, .Glow = G::Bright, .Fall = 0.004f, .Keep = 0.91f, .Rub = 0.7f, .Start = StarStart, .Step = StarStep, .Draw = StarDraw });
	A(TEXT("flash"), { .Look = W::Soft, .Start = START { m.Tint = Rgb(b.Spec.Color); m.Life = 4; }, .Fly = Still, .Paint = FlashPaint }); A(TEXT("mc:rocket"), { .Fly = Still, .Step = RocketStep, .Group = EMCMoteGroup::Hidden });
	A(TEXT("elder_guardian"), { .Start = START { m.Life = 30; More(m).Model = mcm::MakeModel("GuardianParticleModel", "elder_guardian#main"); }, .Fly = Still, .Draw = GuardianDraw, .Group = EMCMoteGroup::Guardians });
	#undef START
	return T;
}
}
const FMCMoteKind* MCMote_Kind(const FString& Name) { static const TMap<FString, K> T = Table(); return T.Find(Name); }

void MCParticles::Firework(const FVector& P, const FVector& V, const TArray<FMCFireworkExplosion>& Stars)
{
	if (!Stars.Num()) { static const FMCMoteSpec Poof(TEXT("poof")); for (int32 N = Int(2, 4); N > 0; --N) Add(Poof, P, FVector(Bell() * 0.05f, 0.005, Bell() * 0.05f)); return; }
	FMCMote m; m.Kind = MCMote_Kind(TEXT("mc:rocket")); m.P = m.Was = m.Home = P; m.V = V; More(m).Stars = Stars; m.bMark = Stars.ContainsByPredicate([](const FMCFireworkExplosion& E) { return E.bTwinkle; }); m.Life = Stars.Num() * 2 + (m.bMark ? 15 : 0); Put(MoveTemp(m));
}
