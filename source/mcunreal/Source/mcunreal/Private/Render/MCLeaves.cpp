// MCLeaves.cpp: see MCLeaves.h. Every block within nine of the camera on which leaves lie has up to 32 of its own; the card puts each where the map of 128 x 288 texels says (MCUltraPile.ush MCLoosePlace). Here x and y lie flat and z is up, in blocks.
#include "Render/MCLeaves.h"
#include "MCLit.h"
#include "MCUltra.h"
#include "Entity/MCBabyDims.h"
#include "Entity/MCEntityStore.h"
#include "Net/MCConnection.h"
#include "Player/MCPhysics.h"
#include "ProceduralMeshComponent.h"
#include "Render/MCPiles.h"
#include "Sound/MCSoundLoops.h"
#include "World/MCEnvironment.h"

static TAutoConsoleVariable<int32> CVarLoose(TEXT("mc.ultra.leaves"), 1, TEXT("ULTRA: leaves lie loose on the ground and are kicked up; 0 = only the piles"));

namespace MCLeaves
{
namespace // inside the named one: the build puts many files together
{
constexpr int32 LvReach = 9, LvSide = LvReach * 2 + 1, LvPer = 32, LvAll = LvSide * LvSide * LvPer; enum ELive : uint8 { Lies, Settles, Flies };
struct FLeaf { FVector P = FVector::ZeroVector, Was = FVector::ZeroVector; FVector3f V = FVector3f::ZeroVector, Spin = FVector3f::ZeroVector; FQuat4f Q = FQuat4f::Identity, Rest = FQuat4f::Identity; float Look = 0, Size = 0, Seed = 0; ELive Live = Lies; };
struct FPlot { FIntPoint Of = FIntPoint(MAX_int32, 0); int32 What = 0; }; // the block its leaves belong to; What: height and kind they were laid for
TArray<FLeaf> LvLeaf; FPlot LvPlot[LvSide * LvSide]; TArray<FVector4f> LvMap; TBitArray<> LvNew; TWeakObjectPtr<UProceduralMeshComponent> LvMesh; TWeakObjectPtr<AMCLitLook> LvOf; int32 LvMoving = 0; FRandomStream LvDice(26411);

void Put(int32 I)
{
	const FLeaf& L = LvLeaf[I]; const auto Wrap = [](const FVector& P) { return FVector3f((float)FMath::Fmod(P.X, 4096.0), (float)FMath::Fmod(P.Y, 4096.0), (float)FMath::Fmod(P.Z, 4096.0)); }; LvMap[I] = FVector4f(Wrap(L.P), L.Look); LvMap[I + 96 * 128] = FVector4f(L.Q.X, L.Q.Y, L.Q.Z, L.Q.W); LvMap[I + 192 * 128] = FVector4f(Wrap(L.Was), L.Size); LvNew[I / 128] = true;
}
FQuat4f Flat(float Yaw, float Tilt, float Way) { return FQuat4f(FVector3f(FMath::Cos(Way), FMath::Sin(Way), 0), Tilt) * FQuat4f(FVector3f::UpVector, Yaw); }
void Lay(int32 Plot, const FIntPoint& Of, int32 Kind, float Much, double Near) // the leaves of a block, always the same ones
{
	FRandomStream R((int32)((uint32)Of.X * 73856093u ^ (uint32)Of.Y * 19349663u)); const int32 N = FMath::RoundToInt32(LvPer * FMath::Clamp(0.35f + 0.65f * Much, 0.0f, 1.0f)); for (int32 k = 0; k < LvPer; ++k)
	{
		FLeaf& L = LvLeaf[Plot * LvPer + k]; L = FLeaf(); const double X = Of.X + R.FRand(), Y = Of.Y + R.FRand(); const float Yaw = R.FRand() * 2 * PI, Tilt = R.FRand() < 0.25f ? 0.3f + 0.5f * R.FRand() : 0.28f * R.FRand(), Way = R.FRand() * 2 * PI, Tone = R.FRand(), Big = 0.070f + 0.040f * R.FRand(); MCPiles::FGround G; L.Seed = R.FRand() * 100;
		if (Kind && k < N && MCPiles::Ground(X, Y, Near, G)) { L.P = L.Was = FVector(X, Y, G.High + 0.012 + Big * FMath::Sin(Tilt) * 0.6); L.Q = L.Rest = Flat(Yaw, Tilt, Way); L.Look = Kind + Tone * 0.98f; L.Size = Big; } Put(Plot * LvPer + k);
	}
}
void Build(UProceduralMeshComponent* C) // a leaf is a net of three by three corners, so that it can be bent
{
	TArray<FVector> P, Nm; TArray<int32> T; TArray<FVector2D> Which, At, None; for (int32 I = 0; I < LvAll; ++I) { const int32 F = P.Num(); for (int32 b = 0; b < 3; ++b) for (int32 a = 0; a < 3; ++a) { P.Add(FVector((a - 1) * 10.0, (b - 1) * 10.0, 0)); Nm.Add(FVector::UpVector); Which.Add(FVector2D(I, 0)); At.Add(FVector2D(a - 1, b - 1)); } for (int32 b = 0; b < 2; ++b) for (int32 a = 0; a < 2; ++a) { const int32 K = F + b * 3 + a; T.Append({ K, K + 3, K + 1, K + 1, K + 3, K + 4 }); } }
	C->CreateMeshSection(0, P, T, Nm, Which, At, None, None, TArray<FColor>(), TArray<FProcMeshTangent>(), false);
}
struct FBody { FVector At, V; double Wide; };
void Kick(const FBody& B, float Dt) // who goes through them pushes them ahead, aside and up
{
	const double Speed = B.V.Size2D(), Drop = FMath::Max(0.0, -B.V.Z); if (Speed < 0.3 && Drop < 2.5) return; const double Reach = 0.24 + B.Wide * 0.34 + (Drop > 2.5 ? 0.35 : 0.0); const float Chance = 1.0f - FMath::Exp(-Dt * 13.0f);
	for (int32 I = 0; I < LvAll; ++I)
	{
		FLeaf& L = LvLeaf[I]; if (L.Size <= 0) continue; const FVector D = L.P - B.At; if (FMath::Abs(D.X) > Reach || FMath::Abs(D.Y) > Reach || D.Z < -0.35 || D.Z > 0.7) continue; const double R = D.Size2D(); if (R > Reach) continue; if (L.Live == Lies) { L.Live = Flies; ++LvMoving; } if (L.V.Size2D() > Speed * 0.45 + 0.4 || LvDice.FRand() > Chance) continue; // even those it does not hit come to lie anew: the ground below them gives way
		const FVector2D Out = R > 1e-3 ? FVector2D(D.X, D.Y) / R : FVector2D(1, 0); const double Push = LvDice.FRandRange(0.25f, 1.0f) * (0.5 + 0.26 * Speed + 0.3 * Drop), Along = LvDice.FRandRange(0.10f, 0.55f); L.V = FVector3f((float)(B.V.X * Along + Out.X * Push), (float)(B.V.Y * Along + Out.Y * Push), (float)(LvDice.FRandRange(0.5f, 1.7f) * (0.9 + 0.24 * Speed + 0.22 * Drop))); L.Spin = FVector3f(LvDice.FRandRange(-9, 9), LvDice.FRandRange(-9, 9), LvDice.FRandRange(-6, 6));
	}
}
void Fly(FLeaf& L, float Dt, double Now)
{
	L.Was = L.P; if (L.Live == Settles) { L.Live = Lies; --LvMoving; return; } const float T = (float)FMath::Fmod(Now, 1000.0); L.V.Z -= 6.5f * Dt; const float Slow = FMath::Exp(-Dt * 1.9f); L.V.X *= Slow; L.V.Y *= Slow; L.V.Z *= FMath::Exp(-Dt * 3.2f);
	const double Above = L.P.Z; if (L.V.Z < -0.2f) { L.V.X += FMath::Sin(T * 6.1f + L.Seed) * 2.4f * Dt; L.V.Y += FMath::Cos(T * 5.3f + L.Seed * 1.7f) * 2.4f * Dt; } // on its way down it rocks from side to side
	FVector To = L.P + FVector(L.V) * Dt; MCPiles::FGround G; if (!MCPiles::Ground(To.X, To.Y, Above, G) || G.High > Above + 0.45) { To.X = L.P.X; To.Y = L.P.Y; L.V.X *= -0.25f; L.V.Y *= -0.25f; if (!MCPiles::Ground(To.X, To.Y, Above, G)) { L.Live = Settles; return; } } // a wall
	L.P = To; const double Floor = G.High + 0.014 + L.Size * 0.18; if (L.P.Z > Floor + 0.02) { L.Q = FQuat4f(L.Spin.GetSafeNormal(), L.Spin.Size() * Dt) * L.Q; L.Q.Normalize(); return; }
	L.P.Z = Floor; L.V.Z = 0; const float Rub = FMath::Exp(-Dt * 8.0f); L.V.X *= Rub; L.V.Y *= Rub; if (!L.Spin.IsNearlyZero()) { L.Rest = Flat(LvDice.FRand() * 2 * PI, LvDice.FRand() * 0.45f, LvDice.FRand() * 2 * PI); L.Spin = FVector3f::ZeroVector; } L.Q = FQuat4f::Slerp(L.Q, L.Rest, 1.0f - FMath::Exp(-Dt * 11.0f)); L.Q.Normalize(); if (L.V.Size2D() < 0.04f && L.Q.AngularDistance(L.Rest) < 0.04f) L.Live = Settles;
}
}
}

int32 MCLeaves::Moving() { return LvMoving; }
void MCLeaves::Hide() { if (LvMesh.IsValid() && LvMesh->GetVisibleFlag()) LvMesh->SetVisibility(false); }

void MCLeaves::Frame(const FVector& Eye, bool bAnew, AMCLitLook* Look)
{
	if (!Look || !CVarLoose.GetValueOnGameThread()) { Hide(); return; } const double Now = FPlatformTime::Seconds(); static double Then = 0; const float Dt = (float)FMath::Clamp(Now - Then, 0.0, 0.05); Then = Now; if (LvLeaf.Num() != LvAll) { LvLeaf.SetNum(LvAll); LvMap.SetNumZeroed(128 * 288); LvNew.Init(true, 96); bAnew = true; } if (bAnew) for (FPlot& P : LvPlot) P = FPlot();
	const FVector Me = Eye / 100.0; const FIntPoint Mid(FMath::FloorToInt32(Me.X), FMath::FloorToInt32(Me.Y)); const auto Mod = [](int32 A) { const int32 R = A % LvSide; return R < 0 ? R + LvSide : R; }; int32 Anew = 0, Some = 0;
	for (int32 y = -LvReach; y <= LvReach; ++y) for (int32 x = -LvReach; x <= LvReach; ++x)
	{
		const FIntPoint Of(Mid.X + x, Mid.Y + y); const int32 I = Mod(Of.Y) * LvSide + Mod(Of.X); FPlot& P = LvPlot[I]; float Much = 0; int32 Level = 0; const int32 Kind = MCPiles::LeavesOn(Of.X, Of.Y, Much, Level), What = Kind | (Kind ? (Level & 0xffff) << 8 : 0); Some += Kind > 0; if (P.Of == Of && P.What == What) continue; if (++Anew > 40) continue;
		for (int32 k = 0; k < LvPer; ++k) LvMoving -= LvLeaf[I * LvPer + k].Live != Lies; P.Of = Of; P.What = What; Lay(I, Of, Kind, Much, Level);
	}
	if (Some)
	{
		static TMap<int32, FVector> Last; TArray<FBody, TInlineAllocator<16>> Bodies; const auto Add = [&](int32 Id, const FVector& At, double Wide) { FVector& L = Last.FindOrAdd(Id, At); if (Dt > 1e-4f) { const FVector V = (At - L) / Dt; if (V.SizeSquared() < 30 * 30) Bodies.Add({ At, V, Wide }); } L = At; }; if (Last.Num() > 64) Last.Reset();
		const float Pt = FMCEnvironment::Get().PartialTick; const FVector P = FMath::Lerp(GMCPlayer.PrevPos, GMCPlayer.Pos, (double)Pt); if (!GMCPlayer.bSpectator && !GMCPlayer.bFlying) Add(-1, FVector(P.X, P.Z, P.Y), 0.6); if (const UMCConnection* C = MCSound_Connection()) for (const auto& KV : C->EntityStore.Entities) { const FMCEntityRecord& E = KV.Value; const FVector At = E.GetRenderPos(); if (FMath::Abs(At.X - Me.X) < 11 && FMath::Abs(At.Z - Me.Y) < 11 && FMath::Abs(At.Y - Me.Z) < 12 && E.IsLiving()) Add(KV.Key, FVector(At.X, At.Z, At.Y), MCEntity_Box(E).X); }
		for (const FBody& B : Bodies) Kick(B, Dt);
	}
	if (LvMoving > 0) for (int32 I = 0; I < LvAll; ++I) if (LvLeaf[I].Live != Lies) { Fly(LvLeaf[I], Dt, Now); Put(I); }
	for (int32 r = 0; r * 128 < LvAll; ++r) if (LvNew[r]) { LvNew[r] = false; MCUltra_LooseRow(LvMap.GetData(), r); }
	if (!LvMesh.IsValid() || LvOf != Look) { LvOf = Look; UProceduralMeshComponent* C = NewObject<UProceduralMeshComponent>(Look, TEXT("LooseLeaves")); MCPiles::Plain(C); Build(C); LvMesh = C; } UMaterialInterface* M = Look->Leaves(); if (LvMesh->GetMaterial(0) != M) LvMesh->SetMaterial(0, M); const bool bShow = Some > 0 && M; if (LvMesh->GetVisibleFlag() != bShow) LvMesh->SetVisibility(bShow);
	const FVector At(FMath::GridSnap(Eye.X, 6400.0), FMath::GridSnap(Eye.Y, 6400.0), FMath::GridSnap(Eye.Z, 6400.0)); if (!LvMesh->GetComponentLocation().Equals(At, 1.0)) LvMesh->SetWorldLocation(At);
}
