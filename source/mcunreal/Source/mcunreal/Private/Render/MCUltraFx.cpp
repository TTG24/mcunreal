// MCUltraFx.cpp: see MCUltraFx.h. A few hundred pieces at most, all moved here once a frame; nothing runs while ULTRA is off.
#include "Render/MCUltraFx.h"
#include "Entity/MCGpuModels.h"
#include "MCUnreal.h"
#include "MCLit.h"
#include "MCUltra.h"
#include "Engine/World.h"
#include "Entity/MCBabyDims.h"
#include "HAL/IConsoleManager.h"
#include "Net/MCConnection.h"
#include "Player/MCHand.h"
#include "Player/MCOptions.h"
#include "Player/MCPhysics.h"
#include "Sound/MCSoundLoops.h"
#include "Render/MCBiomeFx.h"
#include "World/MCClimate.h"
#include "Render/MCLookLamps.h"
#include "Gui/MCHud.h"
#include "MCTerrainGpu.h"
#include "World/MCBlockRegistry.h"
#include "World/MCEnvironment.h"
#include "World/MCItemModels.h"
#include "World/MCParticles.h"
#include "World/MCModels.h"
#include "World/MCWorldManager.h"

extern int32 GMCameraType; // Player/MCUnrealPlayerController.cpp: 0 first person
namespace
{
	struct FBit { FVector At, Vel; float Age = 0, Life = 1, Size0 = 0.1f, Size1 = 0.1f, Pull = 0, Drag = 0, Heat = 0, Turn = 0, Seed = 0; FLinearColor Color = FLinearColor::White; int32 Kind = 1; bool bStops = false; }; // Unreal's axes, blocks, seconds
	struct FBoom { FVector At; float Radius, Age; }; struct FScorch { FVector At; float Radius, Age; }; struct FStrike { FVector At; float Age; TArray<FMCUltraFx::FPuff> Lines; };
	struct FSeen { FVector At = FVector::ZeroVector; double When = 0; bool bWet = false; float Breath = 0; };
	TArray<FBit> Bits; TArray<FBoom> Booms; TArray<FScorch> Burns; TArray<FStrike> Strikes; TMap<int32, FSeen> Seen; float Frozen = 0.0f, Focus = 0.0f; constexpr int32 Most = 280; FVector EyeB = FVector::ZeroVector;
	FVector U(const FVector& M) { return FVector(M.X, M.Z, M.Y); }
	float R01() { return FMath::FRand(); } FVector Dir() { return FMath::VRand(); }
	bool Wants() { static const IConsoleVariable* V = IConsoleManager::Get().FindConsoleVariable(TEXT("mc.ultra.motes")); return MCUltra_On() && V && V->GetInt() != 0; }
	void Add(FBit&& B) { if (Bits.Num() < Most) { B.Seed = R01(); Bits.Add(MoveTemp(B)); } }
	void Smoke(const FVector& At, const FVector& Vel, float From, float To, float Life, float Cover, float Grey, float Heat = 0.0f) { FBit B; B.At = At; B.Vel = Vel; B.Size0 = From; B.Size1 = To; B.Life = Life; B.Drag = 1.6f; B.Pull = -0.35f; B.Heat = Heat; B.Turn = (R01() - 0.5f) * 0.8f; B.Color = FLinearColor(Grey, Grey, Grey * 1.03f, Cover); B.Kind = 2; Add(MoveTemp(B)); }
	void Spark(const FVector& At, const FVector& Vel, float Size, float Life, float Light, float Pull = 9.0f) { FBit B; B.At = At; B.Vel = Vel; B.Size0 = Size; B.Size1 = Size * 0.5f; B.Life = Life; B.Pull = Pull; B.Drag = 0.7f; B.Color = FLinearColor(1.0f, 0.42f, 0.10f, 0.0f) * Light; B.Kind = 3; B.bStops = Pull > 4.0f; Add(MoveTemp(B)); }
	bool Water(const UMCWorldManager& W, const FVector& P) { return FMCModelStore::Get().State(W.GetStateId(FMath::FloorToInt32(P.X), FMath::FloorToInt32(P.Z), FMath::FloorToInt32(P.Y))).Fluid == 1; }
	// Light of a thing in a hand: that of its block as it is placed, and some things that are no blocks
	/* camera: 0 first person */
	struct FShine { float Level = 0; FLinearColor Hue = FLinearColor::White; int32 Alive = 0; bool bFire = false; };
	const FShine& ShineOf(int32 ItemId)
	{
		static TMap<int32, FShine> Known; if (const FShine* K = Known.Find(ItemId)) return *K; static TMap<FString, uint32> Lit; if (!Lit.Num()) for (uint32 i = 0; i < 40000; ++i) if (const FMCBlockState* B = GMCBlockRegistry.GetState(i))
		{
			const int32 L = FMCModelStore::Get().State(i).LightEmission; if (L < 2 || B->Name == TEXT("respawn_anchor") || B->Name.Contains(TEXT("cave_vines"))) continue; const FString* On = B->Props.Find(TEXT("lit")); if (On && !B->Name.Contains(TEXT("campfire")) && !B->Name.Contains(TEXT("redstone_torch"))) continue; // a furnace or a lamp in the hand is off
			uint32& S = Lit.FindOrAdd(B->Name, i); if (FMCModelStore::Get().State(S).LightEmission < L) S = i;
		}
		FShine S; FString N = MCItemModels::NameOf(ItemId); N.RemoveFromStart(TEXT("minecraft:")); const auto Hue = [](uint32 State) { return MCTerrainGpu_LightHue(MCLook_HueOf(State)); };
		if (const uint32* B = Lit.Find(N)) { S.Level = FMCModelStore::Get().State(*B).LightEmission / 15.0f; S.Hue = Hue(*B); S.bFire = N.Contains(TEXT("torch")) || N.Contains(TEXT("campfire")); S.Alive = N.Contains(TEXT("redstone")) ? 6 : N.Contains(TEXT("campfire")) ? 2 : N.Contains(TEXT("torch")) ? 1 : N.Contains(TEXT("lantern")) && !N.Contains(TEXT("sea")) ? 5 : 0; }
		else if (N == TEXT("lava_bucket")) { S.Level = 1.0f; S.Hue = FLinearColor(1.0f, 0.42f, 0.10f); S.Alive = 3; } else if (N == TEXT("glow_berries")) { S.Level = 0.55f; S.Hue = FLinearColor(1.0f, 0.62f, 0.22f); } else if (N.StartsWith(TEXT("blaze_")) || N == TEXT("fire_charge")) { S.Level = 0.6f; S.Hue = FLinearColor(1.0f, 0.50f, 0.12f); S.Alive = 1; } else if (N == TEXT("nether_star")) { S.Level = 0.7f; S.Hue = FLinearColor(0.85f, 0.92f, 1.0f); } else if (N.StartsWith(TEXT("glow_ink")) || N == TEXT("glowstone_dust") || N == TEXT("echo_shard")) S.Level = 0.3f; else if (N == TEXT("end_crystal")) { S.Level = 0.7f; S.Hue = FLinearColor(1.0f, 0.6f, 1.0f); }
		return Known.Add(ItemId, S);
	}
	bool Falling(const UMCWorldManager& W, int32 X, int32 Y, int32 Z) // water that runs down
	{
		static TArray<uint8> Known; const uint32 S = W.GetStateId(X, Y, Z); if (Known.Num() < 40000) Known.SetNumZeroed(40000); if (S >= 40000) return false; if (!Known[S]) { const FMCBlockState* B = GMCBlockRegistry.GetState(S); const FString* L = B && B->Name == TEXT("water") ? B->Props.Find(TEXT("level")) : nullptr; Known[S] = L && FCString::Atoi(**L) >= 8 ? 2 : 1; } return Known[S] == 2;
	}
	struct FDevil { FVector At, Way; float Age = 0, Life = 9, Size = 1; FLinearColor Color; }; TArray<FDevil> Devils; // small whirls of dust
	bool Solid(const UMCWorldManager& W, const FVector& P) { return (FMCModelStore::Get().State(W.GetStateId(FMath::FloorToInt32(P.X), FMath::FloorToInt32(P.Z), FMath::FloorToInt32(P.Y))).Flags & FMCRenderState::SolidRender) != 0; }
}

void MCUltraFx_Frozen(float Share) { Frozen = Share; }
float MCUltraFx_Focus() { return Focus; }

void MCUltraFx_Explosion(const FVector& M, float Radius)
{
	if (!Wants() || Radius <= 0.0f) return; const FVector At = U(M); if (FVector::DistSquared(At, EyeB) > 160.0 * 160.0) return; const float R = FMath::Clamp(Radius, 0.8f, 9.0f), Sq = FMath::Sqrt(R);
	if (Booms.Num() > 5) Booms.RemoveAt(0); Booms.Add({ At, R, 0.0f }); if (Burns.Num() >= 8) Burns.RemoveAt(0); Burns.Add({ At, R * 1.75f + 1.0f, 0.0f }); const bool bFar = FVector::DistSquared(At, EyeB) > 64.0 * 64.0;
	for (int32 i = 0, N = bFar ? 8 : 16; i < N; ++i) { FVector D = Dir(); D.Z = FMath::Abs(D.Z) * 0.8 + 0.1; Smoke(At + D * R * 0.25, D * Sq * (1.2f + 2.6f * R01()), R * 0.20f, R * (0.42f + 0.22f * R01()), 1.6f + 2.0f * R01(), 0.62f, 0.20f + 0.14f * R01(), 11.0f + 9.0f * R01()); }
	for (int32 i = 0, N = bFar ? 10 : 34; i < N; ++i) { FVector D = Dir(); D.Z = FMath::Abs(D.Z) + 0.15; Spark(At + D * 0.4, D * Sq * (4.0f + 6.0f * R01()), 0.030f + 0.03f * R01(), 0.5f + 0.9f * R01(), 9.0f + 8.0f * R01()); }
}

void MCUltraFx_Particle(const FString& Type, const FVector& M, const FVector& Vel)
{
	if (Type.Len() < 4 || !Wants()) return; const bool bBig = Type.EndsWith(TEXT("large_smoke")), bCamp = Type.Contains(TEXT("campfire_")), bLava = !bCamp && Type.EndsWith(TEXT("lava")); if (!bBig && !bCamp && !bLava) return;
	const FVector At = U(M); if (FVector::DistSquared(At, EyeB) > 24.0 * 24.0 || Bits.Num() > Most - 120) return; // room is kept for an explosion
	if (bLava) { for (int32 i = 0; i < 2; ++i) Spark(At, FVector(R01() - 0.5, R01() - 0.5, 1.2 + 1.4 * R01()) * 1.7, 0.022f, 0.7f, 8.0f); return; }
	if (R01() < 0.45f) Smoke(At, FVector(0.12, 0.05, 0.55 + 0.3 * R01()), 0.16f, 0.70f, 2.1f, 0.26f, 0.24f, 1.2f); for (int32 i = 0; i < (bBig ? 2 : 1); ++i) if (R01() < 0.7f) Spark(At + Dir() * 0.25, FVector((R01() - 0.5) * 0.9 + 0.2, (R01() - 0.5) * 0.9, 1.1 + 1.3 * R01()), 0.013f + 0.010f * R01(), 0.8f + 1.1f * R01(), 7.0f, -0.6f);
}

void MCUltraFx_Bolt(const FVector& M, int64 Seed)
{
	if (!Wants()) return; if (Strikes.Num() > 2) Strikes.RemoveAt(0); FStrike& S = Strikes.AddDefaulted_GetRef(); S.At = U(M); S.Age = 0; FRandomStream Rs((int32)(Seed ^ (Seed >> 32)));
	const auto Way = [&](FVector A, FVector B, int32 Depth, float Width, float Light, auto&& Self) -> void // halves the way and pushes the middle aside, over and over; at some corners a branch leaves
	{
		if (Depth == 0) { FMCUltraFx::FPuff P; P.At = (A + B) * 0.5; P.Size = Width; P.Axis = FVector3f((B - A) * 0.5); P.Color = FLinearColor(0.62f, 0.72f, 1.0f, 0.0f) * Light; P.Kind = 3; S.Lines.Add(P); return; }
		const double L = (B - A).Size(); const FVector Mid = (A + B) * 0.5 + FVector(Rs.FRandRange(-1, 1), Rs.FRandRange(-1, 1), Rs.FRandRange(-0.4f, 0.4f)) * L * 0.17; Self(A, Mid, Depth - 1, Width, Light, Self); Self(Mid, B, Depth - 1, Width, Light, Self);
		if (Width > 0.09f && Depth >= 2 && Rs.FRand() < 0.42f) { const FVector Out = (B - A).GetSafeNormal() * 0.7 + FVector(Rs.FRandRange(-1, 1), Rs.FRandRange(-1, 1), -0.25); Self(Mid, Mid + Out * L * Rs.FRandRange(0.45f, 0.9f), FMath::Max(1, Depth - 1), Width * 0.45f, Light * 0.4f, Self); }
	};
	Way(S.At + FVector(Rs.FRandRange(-22, 22), Rs.FRandRange(-22, 22), 130.0), S.At, 5, 0.16f, 95.0f, Way); if (S.Lines.Num() > 90) S.Lines.SetNum(90);
	for (int32 i = 0; i < 18; ++i) { FVector D = Dir(); D.Z = FMath::Abs(D.Z) + 0.3; Spark(S.At + FVector(0, 0, 0.2), D * (3.0f + 6.0f * R01()), 0.028f, 0.4f + 0.7f * R01(), 12.0f); } if (Burns.Num() >= 8) Burns.RemoveAt(0); Burns.Add({ S.At, 1.9f, 0.0f });
}

// The weather of the biome one stands in. Every one goes over into the next in some seconds, and a gust comes and goes by itself
static void Weather(FMCUltraFx& F, const FMCLitState& S, float Dt)
{
	struct FKind { const TCHAR* Name; float Rain, Snow, Dust; FLinearColor Mist; float Thick; FLinearColor Torn; float Much, Wind, Drop; }; // what its name contains, the first that fits; how much falls, the veil in the air, what the wind tears away, how windy, how large the drops are
	static const FKind Kinds[] = {
		{ TEXT("badlands"), 1, 1, 1.0f, { 0.84f, 0.42f, 0.22f }, 1.0f, { 0.45f, 0.20f, 0.09f }, 0.35f, 1.3f, 1 }, { TEXT("desert"), 1, 1, 1.0f, { 0.92f, 0.66f, 0.38f }, 1.0f, { 0.42f, 0.30f, 0.12f }, 0.25f, 1.3f, 1 }, { TEXT("savanna"), 0.9f, 1, 0.55f, { 0.84f, 0.68f, 0.42f }, 0.8f, { 0.50f, 0.40f, 0.12f }, 0.9f, 1.2f, 1.1f },
		{ TEXT("jungle"), 1.55f, 1, 0, { 0.68f, 0.82f, 0.74f }, 1.35f, { 0.14f, 0.36f, 0.05f }, 1.1f, 0.8f, 1.5f }, { TEXT("mangrove"), 1.35f, 1, 0, { 0.62f, 0.74f, 0.58f }, 1.5f, { 0.20f, 0.33f, 0.08f }, 0.8f, 0.8f, 1.35f }, { TEXT("swamp"), 0.85f, 1, 0, { 0.56f, 0.64f, 0.46f }, 1.9f, { 0.24f, 0.28f, 0.09f }, 0.6f, 0.6f, 1 },
		{ TEXT("cherry"), 1, 1, 0, { 0.86f, 0.78f, 0.84f }, 0.9f, { 0.90f, 0.42f, 0.58f }, 1.6f, 1, 0.9f }, { TEXT("flower_forest"), 1, 1, 0, { 0.78f, 0.82f, 0.84f }, 0.8f, { 0.85f, 0.40f, 0.45f }, 1.2f, 1, 1 }, { TEXT("dappled_forest"), 1, 1, 0, { 0.80f, 0.76f, 0.70f }, 1.0f, { 0.75f, 0.28f, 0.05f }, 1.5f, 1, 1 }, { TEXT("pale_garden"), 0.75f, 1, 0, { 0.74f, 0.75f, 0.74f }, 2.1f, { 0.42f, 0.42f, 0.40f }, 0.9f, 0.6f, 0.9f }, { TEXT("dark_forest"), 1.1f, 1, 0, { 0.60f, 0.66f, 0.64f }, 1.3f, { 0.12f, 0.22f, 0.05f }, 1.0f, 0.9f, 1.1f },
		{ TEXT("ice_spikes"), 1, 1.3f, 0, { 0.86f, 0.93f, 1.0f }, 1.4f, { 0.8f, 0.9f, 1.0f }, 0, 1.5f, 1 }, { TEXT("peaks"), 1, 1.35f, 0, { 0.88f, 0.94f, 1.0f }, 1.5f, { 0.8f, 0.9f, 1.0f }, 0, 1.7f, 1 }, { TEXT("slopes"), 1, 1.3f, 0, { 0.88f, 0.94f, 1.0f }, 1.4f, { 0.8f, 0.9f, 1.0f }, 0, 1.6f, 1 }, { TEXT("frozen"), 1, 1.2f, 0, { 0.84f, 0.92f, 1.0f }, 1.3f, { 0.8f, 0.9f, 1.0f }, 0, 1.4f, 1 }, { TEXT("grove"), 1, 1.1f, 0, { 0.86f, 0.92f, 0.98f }, 1.1f, { 0.10f, 0.17f, 0.08f }, 0.4f, 1.3f, 1 }, { TEXT("snowy"), 1, 1.1f, 0, { 0.86f, 0.92f, 0.98f }, 1.2f, { 0.12f, 0.18f, 0.09f }, 0.25f, 1.3f, 1 },
		{ TEXT("taiga"), 1, 1, 0, { 0.66f, 0.74f, 0.80f }, 1.3f, { 0.13f, 0.19f, 0.08f }, 0.7f, 1, 0.9f }, { TEXT("windswept"), 1, 1.2f, 0, { 0.72f, 0.78f, 0.84f }, 1.2f, { 0.26f, 0.34f, 0.12f }, 0.6f, 1.7f, 0.9f }, { TEXT("meadow"), 1, 1, 0, { 0.76f, 0.82f, 0.86f }, 1, { 0.34f, 0.44f, 0.14f }, 0.7f, 1.3f, 1 }, { TEXT("ocean"), 1.25f, 1, 0, { 0.70f, 0.78f, 0.84f }, 1.3f, { 0.7f, 0.8f, 0.85f }, 0, 1.5f, 1.15f }, { TEXT("beach"), 1.15f, 1, 0, { 0.74f, 0.80f, 0.84f }, 1.1f, { 0.5f, 0.45f, 0.3f }, 0, 1.4f, 1.1f }, { TEXT("shore"), 1.15f, 1, 0, { 0.72f, 0.78f, 0.84f }, 1.2f, { 0.5f, 0.5f, 0.5f }, 0, 1.5f, 1.1f }, { TEXT("mushroom"), 1, 1, 0, { 0.72f, 0.66f, 0.76f }, 1.4f, { 0.45f, 0.28f, 0.42f }, 0.5f, 0.9f, 1 },
		{ TEXT(""), 1, 1, 0, { 0.72f, 0.78f, 0.84f }, 1, { 0.24f, 0.36f, 0.09f }, 0.9f, 1, 1 } };
	static FVector4f Is[6] = { FVector4f(0, 0, 0, 0), FVector4f(0, 0, 0, 0), FVector4f(0, 0, 0, 0), FVector4f(0, 0, 0, 0), FVector4f(0, 0, 0, 0), FVector4f(0, 0, 0, 0) }; static FVector3d Far(0, 0, 0); static double SnowFar = 0; static float Clock = 0; if (S.Dimension != 0) { for (FVector4f& A : Is) A = FVector4f(0, 0, 0, 0); return; }
	FMCEnvironment::FBiomeMix Mix; FMCEnvironment::Get().ViewMix(Mix); FVector4f To[6] = { FVector4f(0, 0, 0, 0), FVector4f(0, 0, 0, 0), FVector4f(0, 0, 0, 0), FVector4f(0, 0, 0, 0), FVector4f(0, 0, 0, 0), FVector4f(0, 0, 0, 0) }; float All = 0; for (const auto& B : Mix) // the mix of the biomes around, so that nothing jumps at a border
	{
		const FKind* K = Kinds; while (*K->Name && !B.Key.Contains(K->Name)) ++K; const float W = B.Value; All += W; To[0] += FVector4f(K->Rain, K->Snow, K->Dust, 0) * W; To[1] += FVector4f(K->Mist.R, K->Mist.G, K->Mist.B, K->Thick) * W; To[2] += FVector4f(K->Torn.R, K->Torn.G, K->Torn.B, K->Much) * W; To[3] += FVector4f(K->Wind, 0, 0, K->Drop) * W; if (K->Dust > 0) To[5] += FVector4f(K->Mist.R, K->Mist.G, K->Mist.B, 1) * (W * K->Dust);
	}
	if (All <= 0) return; for (int32 I = 0; I < 4; ++I) To[I] *= 1 / All; if (To[5].W > 0) { const float D = 1 / To[5].W; To[5] = FVector4f(To[5].X * D, To[5].Y * D, To[5].Z * D, 1); } else To[5] = FVector4f(Is[5].X, Is[5].Y, Is[5].Z, 1);
	bool bRain = false, bSnow = false; for (int32 X = -1; X <= 1; ++X) for (int32 Z = -1; Z <= 1; ++Z) { const FColor L = MCClimate::Land(FMath::FloorToInt32(EyeB.X) + X * 24, FMath::FloorToInt32(EyeB.Y) + Z * 24); bRain |= L.R > 0; bSnow |= L.G > 0; } // nothing is reckoned for what falls nowhere near
	const float Rain = S.Rain, Wild = FMath::Clamp(S.Thunder * S.Rain, 0.0f, 1.0f), Ease = 1 - FMath::Exp(-Dt / 3.0f); To[0] = FVector4f(bRain ? To[0].X * Rain * (1 + 0.35f * Wild) : 0, bSnow ? To[0].Y * Rain * (1 + 0.45f * Wild) : 0, S.bSand ? To[0].Z * Rain * (1 + 0.6f * Wild) : 0, Wild); To[2].W *= Rain * (0.06f + 0.94f * Wild); const float Windy = To[3].X;
	for (int32 I : { 0, 1, 2, 5 }) Is[I] += (To[I] - Is[I]) * Ease; Is[3].W += (To[3].W - Is[3].W) * Ease; static float Force = 1; Force += (Windy - Force) * Ease; for (int32 C = 0; C < 3; ++C) if (To[0][C] <= 0 && Is[0][C] < 0.01f) Is[0][C] = 0;
	Clock += Dt; const float Gust = 0.75f + 0.25f * FMath::Sin(Clock * 0.53f) + Is[0].W * (0.35f * FMath::Sin(Clock * 1.31f + 1) + 0.25f * FMath::Sin(Clock * 2.9f)), Speed = Force * (1.6f + 9.5f * Is[0].W + 8.0f * FMath::Min(Is[0].Z, 1.2f)) * FMath::Max(Gust, 0.25f), Fall = 11.5f + 2.0f * Is[0].W, Sink = 1.9f + 1.3f * Is[0].W;
	Is[3].X = Speed * 0.917f; Is[3].Y = Speed * 0.398f; Is[3].Z = Fall; Far.X = FMath::Fmod(Far.X + Is[3].X * (double)Dt, 4096.0); Far.Y = FMath::Fmod(Far.Y + Is[3].Y * (double)Dt, 4096.0); Far.Z = FMath::Fmod(Far.Z + Fall * (double)Dt, 4096.0); SnowFar = FMath::Fmod(SnowFar + Sink * (double)Dt, 4096.0); Is[4] = FVector4f((float)Far.X, (float)Far.Y, (float)Far.Z, (float)SnowFar);
	const int32 Less = (int32)GMCOptions.Get(TEXT("particles")); Is[5].W = Less == 0 ? 1.0f : Less == 1 ? 0.7f : 0.45f; for (int32 I = 0; I < 6; ++I) F.Air[I] = Is[I];
}

void MCUltraFx_Tick(UWorld* World, const FVector& Eye, const FMCLitState& S, bool bAnew)
{
	FMCUltraFx& F = MCUltra_Fx(); F.Push.Reset(); F.Calm.Reset(); F.Stir.Reset(); F.Puffs.Reset(); F.Burns.Reset(); F.Flash[0] = F.Flash[1] = FMCUltraFx::FFlash(); F.Bolt = 0.0f; F.Frozen = 0.0f; Focus = 0.0f; if (!MCUltra_On() || bAnew) { Bits.Reset(); Booms.Reset(); Burns.Reset(); Strikes.Reset(); Seen.Reset(); if (!MCUltra_On()) return; }
	static double Last = 0.0; const double Now = FPlatformTime::Seconds(); const float Dt = (float)FMath::Clamp(Now - Last, 0.0, 0.1); Last = Now; EyeB = Eye / 100.0; const UMCWorldManager* W = World->GetSubsystem<UMCWorldManager>(); if (!W) return; Weather(F, S, Dt); F.Frozen = FMath::Clamp((Frozen - 0.05f) / 0.95f, 0.0f, 1.0f);
	const bool bReact = GMCOptions.Get(TEXT("ultraTracks")) > 0.0, bBits = Wants(), bCold = S.Dimension == 0 && S.Cold > 0.45f;

	// who is near: bends plants, stirs water, breathes
	const auto Puff = [&](const FVector& Mouth, const FVector& Way) { for (int32 i = 0; i < 4; ++i) Smoke(Mouth + Way * 0.05 * i, Way * (0.55f - 0.09f * i) + Dir() * 0.05 + FVector(0, 0, 0.06), 0.035f, 0.17f + 0.05f * R01(), 1.0f + 0.5f * R01(), 0.13f, 0.95f); };
	const auto One = [&](int32 Id, const FVector& M, double Width, double High, bool bAlive, bool bBoat, const FVector& Look)
	{
		const FVector P = U(M); const double D2 = FVector::DistSquared(P, EyeB); FSeen& K = Seen.FindOrAdd(Id); const bool bFirst = K.When == 0.0; const FVector Move = P - K.At; const float Speed = bFirst || Now - K.When > 0.5 ? 0.0f : (float)(FMath::Min(Move.Size() / FMath::Max(Now - K.When, 1e-3), 12.0)); K.At = P; K.When = Now;
		if (bReact && (bAlive || bBoat) && D2 < 26.0 * 26.0) F.Push.Add(FVector4(P.X, P.Y, P.Z, Width * 0.5));
		if (bReact && D2 < 28.0 * 28.0) { const bool bWet = Water(*W, P + FVector(0, 0, bBoat ? -0.15 : 0.1)) && !Water(*W, P + FVector(0, 0, FMath::Max(High, 0.6))); if (bWet) { const float St = (!bFirst && !K.bWet ? 0.30f : 0.0f) + FMath::Min(0.075f, Speed * 0.018f) + 0.0012f; const FVector Fwd = Speed > 0.3f ? Move.GetSafeNormal() * Width * 0.4 : FVector::ZeroVector; F.Stir.Add(FVector4(P.X + Fwd.X, P.Y + Fwd.Y, FMath::Clamp(Width * 0.45, 0.16, 0.9), St)); if (bBoat || Id < 0) F.Calm.Add(FVector4(P.X, P.Y, P.Z, Width)); } K.bWet = bWet; }
		if (bBits && bCold && bAlive && D2 < 14.0 * 14.0 && (K.Breath -= Dt) <= 0.0f) { if (K.Breath < -1.0f) K.Breath = R01() * 3.0f; else { K.Breath = 2.6f + 1.6f * R01(); if (S.Medium == 0) Puff(P + FVector(0, 0, High * 0.86) + Look * (Id < 0 ? 0.42 : Width * 0.6), Look); } }
	};
	const auto Ahead = [](float Yaw, float Pitch) { const float Y = FMath::DegreesToRadians(Yaw), X = FMath::DegreesToRadians(Pitch); return FVector(-FMath::Sin(Y) * FMath::Cos(X), FMath::Cos(Y) * FMath::Cos(X), -FMath::Sin(X)); };
	if (!GMCPlayer.bSpectator) One(-1, GMCPlayer.Pos, 0.6, 1.72, !GMCPlayer.bFlying || GMCPlayer.bOnGround, false, Ahead(GMCPlayer.YRot, GMCPlayer.XRot));
	if (const UMCConnection* C = MCSound_Connection()) for (const auto& KV : C->EntityStore.Entities)
	{
		const FMCEntityRecord& E = KV.Value; const FVector At = E.GetRenderPos(); if (FVector::DistSquared(U(At), EyeB) > 40.0 * 40.0) continue; const bool bBoat = E.TypeName.EndsWith(TEXT("boat")) || E.TypeName.EndsWith(TEXT("raft")), bLiving = E.IsLiving(), bItem = E.TypeName.EndsWith(TEXT(":item")) || E.TypeName.EndsWith(TEXT("fishing_bobber")); if (!bBoat && !bLiving && !bItem) continue;
		const FVector2f B = bItem ? FVector2f(0.25f, 0.25f) : MCEntity_Box(E); One(KV.Key, At, B.X, B.Y, bLiving, bBoat, Ahead(E.HeadYaw, 0));
	}
	TArray<FMCUltraFx::FPuff, TInlineAllocator<24>> Halos; F.Hands.Reset(); F.Birds = F.Butterflies = 0.0f; const auto On = [](const TCHAR* N) { const FMCOption* O = GMCOptions.Find(N); return !O || O->Value > 0.0; };
	const bool bHeld = On(TEXT("ultraHeld")); // what shines in a hand, lies on the ground or burns
	{
		TArray<TPair<double, FMCUltraFx::FHand>> All; const auto Put = [&](const FVector& At, const FShine& L) { if (!bHeld || L.Level <= 0.05f || (L.bFire && Water(*W, At))) return; FMCUltraFx::FHand Hd; Hd.At = At; Hd.Level = L.Level; Hd.Color = L.Hue; Hd.Alive = L.Alive; All.Emplace(FVector::DistSquared(At, EyeB), Hd); };
		if (!GMCPlayer.bSpectator) for (int32 h = 0; h < 2; ++h)
		{
			const FMCHudState::FSlot& Sl = GMCHudState.Inventory[h ? 45 : 36 + FMath::Clamp(GMCHudState.SelectedSlot, 0, 8)]; if (Sl.Count <= 0) continue; const FShine& L = ShineOf(Sl.ItemId); if (L.Level <= 0.05f) continue; const bool bRight = (h == 0) == (GMCOptions.Get(TEXT("mainHand")) > 0.5);
			const FVector Side = Ahead(GMCPlayer.YRot + 90.0f, 0) * (bRight ? 1.0 : -1.0); if (GMCameraType == 0) { const FVector Fw = Ahead(GMCPlayer.YRot, GMCPlayer.XRot); Put(EyeB + Fw * 0.50 + Side * 0.36 - FVector(0, 0, 0.20), L); } else Put(U(GMCPlayer.Pos) + Ahead(GMCPlayer.YRot, 0) * 0.35 + Side * 0.42 + FVector(0, 0, 1.05), L);
		}
		const FShine Burning{ 0.67f, FLinearColor(1.0f, 0.48f, 0.12f), 2, true };
		if (const UMCConnection* C = MCSound_Connection()) for (const auto& KV : C->EntityStore.Entities)
		{
			const FMCEntityRecord& E = KV.Value; const FVector At = U(E.GetRenderPos()); if (FVector::DistSquared(At, EyeB) > 40.0 * 40.0) continue; if (E.TypeName.EndsWith(TEXT(":item"))) { if (const FMCMetaValue* V = E.Metadata.Find(8)) if (V->Stack()) Put(At + FVector(0, 0, 0.3), ShineOf(V->Item->ItemId)); continue; }
			if (bBits && FVector::DistSquared(At, EyeB) < 32.0 * 32.0) // a little glow round eyes that shine in the dark: height, way to the front, half the way between them, size, colour
			{
				struct FEyes { const TCHAR* Name; float Up, Fwd, Side, Size; FLinearColor C; }; static const FEyes Eyes[] = { { TEXT("enderman"), 2.52f, 0.30f, 0.13f, 0.17f, { 0.62f, 0.16f, 0.95f } }, { TEXT("cave_spider"), 0.40f, 0.58f, 0.08f, 0.11f, { 0.95f, 0.06f, 0.04f } }, { TEXT("spider"), 0.58f, 0.82f, 0.12f, 0.16f, { 0.95f, 0.06f, 0.04f } }, { TEXT("phantom"), 0.28f, 0.45f, 0.12f, 0.15f, { 0.35f, 0.95f, 0.35f } }, { TEXT("creaking"), 2.05f, 0.33f, 0.10f, 0.13f, { 1.0f, 0.45f, 0.08f } }, { TEXT("bogged"), 1.62f, 0.27f, 0.08f, 0.0f, { 0, 0, 0 } } };
				FString N = E.TypeName; N.RemoveFromStart(TEXT("minecraft:")); if (N == TEXT("ender_dragon")) for (int32 k = -1; k <= 1; k += 2) { FVector Ey, Mid; const uint64 Who = (uint64)(uint32)KV.Key + 1; if (!MCGpuModels::OnHead(Who, FVector(4.5 * k, -3.0, -10.5), Ey) || !MCGpuModels::OnHead(Who, FVector(4.5 * k, -3.0, 0.0), Mid)) continue; FMCUltraFx::FPuff Pf; Pf.At = Ey / 100.0; const FVector To = (EyeB - Pf.At).GetSafeNormal(); if ((To | (Ey - Mid).GetSafeNormal()) < 0.05) continue; Pf.At += To * 0.08; Pf.Size = 0.42f; Pf.Kind = 1; Pf.Color = FLinearColor(0.80f, 0.25f, 1.0f) * 0.8f; Pf.Color.A = 0; Halos.Add(Pf); } /* its neck moves: the glow asks where the head was drawn */ for (const FEyes& Y : Eyes) if (N == Y.Name) { if (Y.Size <= 0) break; if (N == TEXT("creaking")) { const FMCMetaValue* Ac = E.Metadata.Find(17); if (!Ac || !Ac->IntVal) break; } const float Dark = 1.0f - 0.75f * FMath::Clamp(W->GetSkyLight(FMath::FloorToInt32(At.X), FMath::FloorToInt32(At.Z + 0.5), FMath::FloorToInt32(At.Y)) / 15.0f * (S.SunAngle < 0.5f ? 1.0f : 0.1f), 0.0f, 1.0f); for (int32 k = -1; k <= 1; k += 2) { FMCUltraFx::FPuff Pf; Pf.At = At + FVector(0, 0, Y.Up) + Ahead(E.HeadYaw, 0) * Y.Fwd + Ahead(E.HeadYaw + 90.0f, 0) * (Y.Side * k); const FVector To = (EyeB - Pf.At).GetSafeNormal(); if ((To | Ahead(E.HeadYaw, 0)) < 0.05) continue; Pf.At += To * 0.05; Pf.Size = Y.Size; Pf.Kind = 1; Pf.Color = Y.C * (0.85f * Dark); Pf.Color.A = 0; Halos.Add(Pf); } break; }
			}
			const FMCMetaValue* Fl = E.Metadata.Find(0); if ((Fl && (Fl->IntVal & 1)) || E.TypeName.EndsWith(TEXT(":blaze"))) Put(At + FVector(0, 0, 1.0), Burning); if (!E.IsLiving()) continue; for (int32 h = 0; h < 2; ++h) if (E.Equip[h].Count > 0) { const FShine& L = ShineOf(E.Equip[h].ItemId); if (L.Level > 0.05f) Put(At + Ahead(E.HeadYaw, 0) * 0.35 + Ahead(E.HeadYaw + 90.0f, 0) * (h ? -0.42 : 0.42) + FVector(0, 0, FMath::Max(0.4, MCEntity_Box(E).Y * 0.6)), L); }
		}
		All.Sort([](const auto& A, const auto& B) { return A.Key < B.Key; }); for (int32 i = 0; i < FMath::Min(4, All.Num()); ++i) F.Hands.Add(All[i].Value);
	}

	// the little things of the biome one stands in. When it changes, the old ones thin out first
	{
		static int32 Line = -1; static float Much = 0.0f; int32 Want = -1; FMCEnvironment::FBiomeMix Mix; FMCEnvironment::Get().ViewMix(Mix); float Best = 0; FString Name; for (const auto& K : Mix) if (K.Value > Best) { Best = K.Value; Name = K.Key; } Name.RemoveFromStart(TEXT("minecraft:")); static TMap<FString, int32> Lines; if (!Lines.Num()) for (int32 i = 0; i < UE_ARRAY_COUNT(GMCBiomeFx); ++i) Lines.Add(GMCBiomeFx[i].Name, i);
		if (const int32* L = Lines.Find(Name)) Want = *L; else if (Name.Len()) Want = Lines[S.Dimension == 1 ? TEXT("nether_wastes") : S.Dimension == 2 ? TEXT("the_end") : S.Cold > 0.5f ? TEXT("snowy_plains") : TEXT("plains")]; /* a biome of a data pack */ if (!bBits || !On(TEXT("ultraBiome"))) Want = -1;
		Much = FMath::Clamp(Much + (Line == Want && Line >= 0 ? Dt / 4.0f : -Dt / 2.0f), 0.0f, 1.0f); if (Much <= 0.0f) Line = Want; F.Bio[0] = F.Bio[1] = FLinearColor(0, 0, 0, 0); F.Style[0] = F.Style[1] = 0.0f;
		{ static int32 Told = -2; if (Told != Want) { Told = Want; UE_LOG(LogTemp, Log, TEXT("BIOMEFX: '%s' line %d, of %d biomes near"), *Name, Want, Mix.Num()); } }
		if (Line >= 0) { const FMCBiomeFx& L = GMCBiomeFx[Line]; const bool bDay = S.SunAngle < 0.5f; for (int32 i = 0; i < 2; ++i) { F.Bio[i] = L.Thing[i].Color; F.Bio[i].A = L.Thing[i].Much * Much; F.Style[i] = (float)L.Thing[i].Style; } if (S.Dimension == 0) { F.Birds = L.Birds * Much * (bDay ? 1.0f - S.Rain : 0.0f); F.Butterflies = L.Butterflies * Much * (bDay ? 1.0f - S.Rain : 0.0f); } }

		// whirls of dust over dry ground, spray where the sea meets a coast, mist under waterfalls, drops from wet leaves and roofs
		if (Line >= 0 && S.Medium == 0 && S.Dimension == 0)
		{
			const FMCBiomeFx& L = GMCBiomeFx[Line]; const FLinearColor Dust = L.Thing[0].Style == 3 && (Name.Contains(TEXT("desert")) || Name.Contains(TEXT("badlands")) || Name.Contains(TEXT("savanna")) || Name.Contains(TEXT("gravelly"))) ? L.Thing[0].Color : FLinearColor(0, 0, 0, 0);
			if (Dust.R > 0 && Devils.Num() < 2 && R01() < Dt / 14.0f) { const float An = R01() * UE_TWO_PI, Rd = 12.0f + 20.0f * R01(); const int32 X = FMath::FloorToInt32(EyeB.X + FMath::Cos(An) * Rd), Z = FMath::FloorToInt32(EyeB.Y + FMath::Sin(An) * Rd), Y = W->GetMotionHeight(X, Z); if (FMath::Abs(Y - EyeB.Z) < 12) { FDevil& D = Devils.AddDefaulted_GetRef(); D.At = FVector(X + 0.5, Z + 0.5, Y); D.Way = FVector(1.1 + 0.8 * R01(), 0.4 * R01(), 0); D.Life = 7.0f + 5.0f * R01(); D.Size = 0.6f + 0.7f * R01(); D.Color = Dust; } }
		}
	}
	for (int32 i = Devils.Num() - 1; i >= 0; --i)
	{
		FDevil& D = Devils[i]; D.Age += Dt; if (D.Age > D.Life || !bBits) { Devils.RemoveAt(i); continue; } D.At += D.Way * Dt; const int32 Gy = W->GetMotionHeight(FMath::FloorToInt32(D.At.X), FMath::FloorToInt32(D.At.Y)); if (FMath::Abs(Gy - D.At.Z) > 1.6) { Devils.RemoveAt(i); continue; } D.At.Z = FMath::Lerp((double)Gy, D.At.Z, FMath::Exp(-Dt * 4.0));
		if (Bits.Num() < Most - 120 && R01() < Dt * 26.0f) { const float A = R01() * UE_TWO_PI, H = R01(), Rd = D.Size * (0.25f + 0.75f * H), Str = FMath::Min(1.0f, FMath::Min(D.Age, D.Life - D.Age) * 0.7f); const FVector Out(FMath::Cos(A), FMath::Sin(A), 0); FBit B; B.At = D.At + Out * Rd + FVector(0, 0, H * 2.6 * D.Size); B.Vel = FVector(-Out.Y, Out.X, 0) * 3.4 + D.Way - Out * 1.2 + FVector(0, 0, 1.1); B.Size0 = 0.12f; B.Size1 = 0.55f * D.Size; B.Life = 0.9f + 0.6f * R01(); B.Drag = 1.1f; B.Turn = 1.6f; B.Color = FLinearColor(D.Color.R, D.Color.G, D.Color.B, 0.30f * Str); B.Kind = 2; Add(MoveTemp(B)); }
	}
	if (bBits && S.Medium == 0) // blocks looked at by chance, as Java does it for its own particles
	{
		static float Rest = 0; Rest = FMath::Min(Rest + Dt * 13000.0f, 420.0f); const bool bDrips = S.Dimension == 0 && MCUltra_Lying() > 0.25f && S.bRainHere, bSea = Falling(*W, 0, -999, 0) || S.Dimension == 0; const FIntVector C(FMath::FloorToInt32(EyeB.X), FMath::FloorToInt32(EyeB.Z), FMath::FloorToInt32(EyeB.Y));
		for (; Rest >= 1.0f; Rest -= 1.0f)
		{
			const int32 X = C.X + FMath::RandRange(-19, 19), Y = C.Y + FMath::RandRange(-14, 14), Z = C.Z + FMath::RandRange(-19, 19); const FMCRenderState& St = FMCModelStore::Get().State(W->GetStateId(X, Y, Z));
			if (St.Fluid == 1)
			{
				if (Falling(*W, X, Y, Z)) { if (!Falling(*W, X, Y - 1, Z) && !Falling(*W, X, Y - 2, Z) && Bits.Num() < Most - 110) for (int32 i = 0; i < 2; ++i) { const float G = 0.80f + 0.1f * R01(); FBit B; B.At = FVector(X + R01(), Z + R01(), Y + 0.1 + 0.4 * R01()); B.Vel = FVector((R01() - 0.5) * 1.5, (R01() - 0.5) * 1.5, 0.35 + 0.5 * R01()); B.Size0 = 0.18f; B.Size1 = 0.75f + 0.5f * R01(); B.Life = 1.8f + 1.4f * R01(); B.Drag = 1.3f; B.Pull = 0.12f; B.Turn = 0.5f; B.Color = FLinearColor(G, G * 1.03f, G * 1.06f, 0.17f); B.Kind = 2; Add(MoveTemp(B)); } }
				else if (bSea && Y == 62 && FMCModelStore::Get().State(W->GetStateId(X, 63, Z)).Fluid != 1 && MCClimate::Land(X, Z).B > 120 && Bits.Num() < Most - 130 && R01() < 0.35f + S.Rain) // the sea against rock and sand
				{
					for (const FIntPoint D : { FIntPoint(1, 0), FIntPoint(-1, 0), FIntPoint(0, 1), FIntPoint(0, -1) }) if ((FMCModelStore::Get().State(W->GetStateId(X + D.X, 62, Z + D.Y)).Flags & FMCRenderState::SolidRender) != 0) { const FVector At(X + 0.5 + D.X * 0.45, Z + 0.5 + D.Y * 0.45, 62.95); for (int32 i = 0; i < 3; ++i) { FBit B; B.At = At + FVector((R01() - 0.5) * 0.8 * FMath::Abs(D.Y), (R01() - 0.5) * 0.8 * FMath::Abs(D.X), 0); B.Vel = FVector(-D.X * R01() * 0.7, -D.Y * R01() * 0.7, 1.3 + 1.6 * R01() * (1.0 + S.Rain)); B.Size0 = 0.08f; B.Size1 = 0.34f; B.Life = 0.6f + 0.4f * R01(); B.Drag = 0.6f; B.Pull = 5.0f; B.Color = FLinearColor(0.9f, 0.95f, 1.0f, 0.24f); B.Kind = 2; Add(MoveTemp(B)); } break; }
				}
				continue;
			}
			if (bDrips && (St.Flags & FMCRenderState::SolidRender || ([&] { const FMCBlockState* Bl = GMCBlockRegistry.GetState(W->GetStateId(X, Y, Z)); return Bl && (Bl->Skip & 64); }())) && W->GetMotionHeight(X, Z) == Y + 1 && W->GetStateId(X, Y - 1, Z) == 0 && R01() < 0.5f * MCUltra_Lying()) MCParticles::Add(TEXT("dripping_water"), FVector(X + R01(), Y - 0.05, Z + R01())); // wet from the rain: drops fall from below
		}
	}
	const FVector Me = EyeB; const auto Near = [&Me](const FVector4& A, const FVector4& B) { return FMath::Square(A.X - Me.X) + FMath::Square(A.Y - Me.Y) < FMath::Square(B.X - Me.X) + FMath::Square(B.Y - Me.Y); }; F.Push.Sort(Near); F.Stir.Sort(Near); F.Calm.Sort(Near); if (F.Push.Num() > 16) F.Push.SetNum(16); if (F.Stir.Num() > 16) F.Stir.SetNum(16); if (F.Calm.Num() > 4) F.Calm.SetNum(4);
	if (Seen.Num() > 96) for (auto It = Seen.CreateIterator(); It; ++It) if (Now - It->Value.When > 4.0) It.RemoveCurrent();

	// what flies about
	for (int32 i = Bits.Num() - 1; i >= 0; --i)
	{
		FBit& B = Bits[i]; B.Age += Dt; if (B.Age >= B.Life) { Bits.RemoveAtSwap(i); continue; } B.Vel *= FMath::Exp(-B.Drag * Dt); B.Vel.Z -= B.Pull * Dt; const FVector To = B.At + B.Vel * Dt; if (B.bStops && Solid(*W, To)) { if (Solid(*W, B.At + FVector(B.Vel.X, B.Vel.Y, 0) * Dt)) B.Vel.X = B.Vel.Y = 0; B.Vel.Z = FMath::Abs(B.Vel.Z) * 0.3; B.Vel *= 0.55; } else B.At = To;
		const float T = B.Age / B.Life; FMCUltraFx::FPuff P; P.At = B.At; P.Seed = B.Seed; P.Kind = B.Kind; P.Size = FMath::Lerp(B.Size0, B.Size1, FMath::Sqrt(T)); P.Color = B.Color;
		if (B.Kind == 2) { P.Color.A *= FMath::Min(1.0f, T * 12.0f) * FMath::Pow(1.0f - T, 1.3f); P.Axis = FVector3f(B.Turn * B.Age, B.Heat * FMath::Exp(-B.Age * 7.5f), 0); } else { P.Color *= FMath::Square(1.0f - T); P.Axis = FVector3f(B.Vel * 0.022); } F.Puffs.Add(P);
	}
	F.Puffs.Sort([](const FMCUltraFx::FPuff& A, const FMCUltraFx::FPuff& B) { return FVector::DistSquared(A.At, EyeB) > FVector::DistSquared(B.At, EyeB); }); // the farthest first

	for (const FMCUltraFx::FPuff& H : Halos) if (F.Puffs.Num() < 380) F.Puffs.Add(H);
	// explosions: a flash that lights the place, a ring of pressed air
	for (int32 i = Booms.Num() - 1; i >= 0; --i)
	{
		FBoom& B = Booms[i]; B.Age += Dt; if (B.Age > 0.7f) { Booms.RemoveAt(i); continue; } const float K = FMath::Exp(-B.Age * 8.0f) * FMath::Min(1.0f, B.Age * 60.0f + 0.4f); const FLinearColor C = FLinearColor(1.0f, 0.56f, 0.25f) * (K * (14.0f + 11.0f * B.Radius)); if (C.R > F.Flash[0].Color.R) { F.Flash[0].At = B.At + FVector(0, 0, 0.6); F.Flash[0].Size = 0.6f; F.Flash[0].Reach = 8.0f + B.Radius * 6.0f; F.Flash[0].Color = C; }
		if (B.Age < 0.32f && F.Puffs.Num() < 380) { const float T = B.Age / 0.32f; FMCUltraFx::FPuff P; P.At = B.At; P.Kind = 5; P.Size = 0.4f + B.Radius * 2.6f * FMath::Sqrt(T); P.Color = FLinearColor(1.0f, 0.85f, 0.7f, 0.0f) * (0.55f * FMath::Square(1.0f - T)); F.Puffs.Add(P); }
	}
	for (int32 i = Burns.Num() - 1; i >= 0; --i) { FScorch& B = Burns[i]; B.Age += Dt; if (B.Age > 120.0f) { Burns.RemoveAt(i); continue; } if (bReact) F.Burns.Add({ B.At, B.Radius, FMath::Min(1.0f, B.Age * 8.0f) * (1.0f - FMath::SmoothStep(60.0f, 120.0f, B.Age)) }); }

	// bolts: they flicker two or three times, light the land with shadows and the clouds round them
	const bool bFlash = GMCOptions.Get(TEXT("hideLightningFlashes")) == 0.0;
	for (int32 i = Strikes.Num() - 1; i >= 0; --i)
	{
		FStrike& K = Strikes[i]; K.Age += Dt; if (K.Age > 0.62f) { Strikes.RemoveAt(i); continue; } const float A = K.Age, V = bFlash ? FMath::Max3(FMath::Exp(-A * 16.0f), A > 0.13f ? 0.75f * FMath::Exp(-(A - 0.13f) * 14.0f) : 0.0f, A > 0.31f ? 0.45f * FMath::Exp(-(A - 0.31f) * 11.0f) : 0.0f) : 0.35f * (1.0f - A / 0.62f); if (V < 0.01f) continue;
		for (const FMCUltraFx::FPuff& P : K.Lines) if (F.Puffs.Num() < 384) { F.Puffs.Add(P); F.Puffs.Last().Color *= V; } if (bFlash && V > F.Bolt) { F.Bolt = V; F.ToBolt = (K.At + FVector(0, 0, 110) - EyeB).GetSafeNormal(); const float Far = (float)FVector::Dist2D(K.At, EyeB); F.Flash[1].At = K.At + FVector(0, 0, 45); F.Flash[1].Size = 1.5f; F.Flash[1].Reach = 0.0f; F.Flash[1].Color = FLinearColor(0.62f, 0.72f, 1.0f) * (V * 18.0f / (1.0f + Far * Far * 0.0003f)); }
	}

	// The death of the ender dragon. Way, time and experience are Java's; this is what one sees: light breaks out of the body and falls over the island with shadows, more and more of it, shards fly off, all is drawn in for a moment, then it bursts
	if (const UMCConnection* C = bBits ? MCSound_Connection() : nullptr)
	{
		struct FEnd { float T = -1.0f, Gone = -1.0f, Owe = 0.0f; FVector At = FVector::ZeroVector; int32 Eid = 0; }; static FEnd K; bool bThere = false;
		for (const auto& KV : C->EntityStore.Entities) if (KV.Value.TypeName.EndsWith(TEXT("ender_dragon"))) { if (KV.Value.Health() > 0.0f) { if (K.Eid == KV.Key) K = FEnd(); continue; } if (K.Eid != KV.Key || K.T < 0.0f) { K = FEnd(); K.Eid = KV.Key; K.T = 0.0f; } bThere = true; K.At = U(KV.Value.GetRenderPos()) + FVector(0, 0, 3.0); break; }
		if (K.T >= 0.0f && (bThere || K.T > 7.0f))
		{
			K.T += Dt; const float Lv = FMath::Clamp(K.T / 9.6f, 0.0f, 1.0f), In = FMath::SmoothStep(7.8f, 9.5f, K.T); const bool bFlash2 = GMCOptions.Get(TEXT("hideLightningFlashes")) == 0.0; const auto Ball = []() { FVector D; do D = FVector(R01() * 2 - 1, R01() * 2 - 1, R01() * 2 - 1); while (D.SizeSquared() > 1.0 || D.SizeSquared() < 0.01); return D.GetSafeNormal(); };
			const FLinearColor Violet(0.62f, 0.20f, 1.0f, 0.0f), White(1.0f, 0.86f, 1.0f, 0.0f), Teal(0.18f, 0.85f, 0.75f, 0.0f);
			if (K.Gone < 0.0f && (!bThere || K.T > 9.95f)) // it bursts: two rings over the island, a shell of shards, columns of light
			{
				K.Gone = 0.0f; for (int32 i = 0; i < 90; ++i) { const float A = i / 90.0f * UE_TWO_PI; FBit B; B.At = K.At; B.Vel = FVector(FMath::Cos(A), FMath::Sin(A), 0.02) * (i & 1 ? 34.0 : 24.0); B.Size0 = 0.16f; B.Size1 = 0.02f; B.Life = 1.7f; B.Drag = 0.55f; B.Kind = 3; B.Color = (i & 1 ? White : Violet) * 5.0f; Add(MoveTemp(B)); }
				for (int32 i = 0; i < 110; ++i) { FBit B; B.At = K.At; B.Vel = Ball() * (8.0 + 20.0 * R01()); B.Size0 = 0.07f + 0.12f * R01(); B.Size1 = 0.01f; B.Life = 1.8f + 2.6f * R01(); B.Pull = 3.5f; B.Drag = 0.5f; B.Kind = i % 3 ? 3 : 1; B.Color = (i % 5 == 0 ? Teal : i % 2 ? Violet : White) * 4.0f; Add(MoveTemp(B)); }
				for (int32 i = 0; i < 14; ++i) Smoke(K.At + Ball() * 1.5, Ball() * 5.0, 1.5f, 6.0f, 2.6f + R01(), 0.35f, 0.16f);
			}
			if (K.Gone >= 0.0f) // the wave, the column of light over the island, the light that dies away
			{
				K.Gone += Dt; const float Go = K.Gone; const auto Put = [&](float Kind, float Size, FVector Axis, FLinearColor C2) { FMCUltraFx::FPuff Pf; Pf.At = K.At; Pf.Axis = FVector3f(Axis); Pf.Size = Size; Pf.Kind = Kind; Pf.Color = C2; Pf.Color.A = 0; F.Puffs.Add(Pf); };
				if (Go < 1.5f) { const float W1 = Go / 1.5f; Put(5, 4.0f + 74.0f * FMath::Sqrt(W1), FVector::ZeroVector, White * (2.2f * FMath::Square(1.0f - W1))); Put(5, 2.0f + 46.0f * FMath::Sqrt(W1), FVector::ZeroVector, Violet * (3.0f * FMath::Square(1.0f - W1))); }
				if (Go < 2.6f) { const float W2 = 1.0f - Go / 2.6f; Put(3, 0.6f + 2.4f * W2, FVector(0, 0, 70), Violet * (2.2f * W2 * W2)); Put(3, 0.25f + 0.6f * W2, FVector(0, 0, 70), White * (4.0f * W2 * W2)); Put(1, 26.0f - 10.0f * W2, FVector::ZeroVector, FMath::Lerp(Violet, White, W2) * (4.5f * W2 * W2 * W2)); }
				if (Go > 3.4f) K = FEnd();
			}
			else
			{
				// beams out of the body: each with its own way and moment, slowly turning
				const int32 Num = 3 + (int32)(Lv * 19.0f); for (int32 i = 0; i < Num && F.Puffs.Num() < 372; ++i) { FRandomStream Rs(K.Eid * 31 + i * 977); const double Turn = K.T * (0.25 + 0.35 * Rs.FRand()) * (i & 1 ? 1 : -1); FVector D = Rs.VRand(); D = FVector(D.X * FMath::Cos(Turn) - D.Y * FMath::Sin(Turn), D.X * FMath::Sin(Turn) + D.Y * FMath::Cos(Turn), D.Z); const float Beat = 0.55f + 0.45f * FMath::Sin(K.T * (3.0f + 4.0f * Rs.FRand()) + i), Long = (9.0f + 44.0f * Lv * (0.4f + 0.6f * Rs.FRand())) * (1.0f - 0.80f * In), Lt = Beat * (0.35f + 1.1f * Lv);
					for (int32 k = 0; k < 2; ++k) { FMCUltraFx::FPuff Pf; Pf.At = K.At + D * (Long * 0.5); Pf.Axis = FVector3f(D * (Long * 0.5)); Pf.Size = k ? 0.16f : Long * (0.075f + 0.05f * Rs.FRand()); Pf.Kind = 10; Pf.Color = (k ? White * 2.4f : (i % 4 == 0 ? Teal : Violet) * 1.5f) * Lt; Pf.Color.A = 0; F.Puffs.Add(Pf); } }
				{ FMCUltraFx::FPuff Pf; Pf.At = K.At; Pf.Kind = 1; Pf.Size = 5.0f + 9.0f * Lv + 6.0f * In; Pf.Color = FMath::Lerp(Violet, White, Lv * 0.6f) * ((0.25f + 0.9f * Lv) * (0.85f + 0.15f * FMath::Sin(K.T * 9.0f)) + 2.5f * In); Pf.Color.A = 0; F.Puffs.Add(Pf); }
				// shards that break off; at the end the air streams inward
				K.Owe += Dt * (10.0f + 70.0f * Lv); while (K.Owe >= 1.0f) { K.Owe -= 1.0f; const FVector D = Ball(); FBit B; const bool bIn = R01() < In; B.At = K.At + D * (bIn ? 11.0 + 6.0 * R01() : 1.5 + 1.5 * R01()); B.Vel = bIn ? D * -(15.0 + 8.0 * R01()) : D * (3.0 + 8.0 * R01() * (0.4 + Lv)); B.Life = bIn ? 0.75f : 1.2f + 1.6f * R01(); B.Size0 = 0.05f + 0.09f * R01(); B.Size1 = bIn ? 0.12f : 0.01f; B.Pull = bIn ? 0.0f : 2.5f; B.Drag = bIn ? 0.0f : 0.5f; B.Kind = bIn || R01() < 0.5f ? 3 : 1; B.Color = (R01() < 0.2f ? Teal : R01() < 0.5f ? White : Violet) * (1.6f + 2.0f * Lv); Add(MoveTemp(B)); }
			}
			const float Glow = K.Gone >= 0.0f ? (bFlash2 ? 130.0f : 30.0f) * FMath::Exp(-K.Gone * 2.6f) : (6.0f + 38.0f * Lv * Lv) * (0.8f + 0.2f * FMath::Sin(K.T * 11.0f)) * (1.0f - 0.75f * In); if (K.T >= 0.0f) { F.Flash[0].At = K.At; F.Flash[0].Size = 1.6f; F.Flash[0].Reach = K.Gone >= 0.0f ? 110.0f : 34.0f + 40.0f * Lv; F.Flash[0].Color = FMath::Lerp(Violet, White, K.Gone >= 0.0f ? FMath::Exp(-K.Gone * 3.0f) : 0.35f) * Glow; }
		}
		else if (!bThere) K = FEnd();
	}

	// the spyglass: how far away is what stands in the middle of the picture
	if (GMCHand.bUsing && GMCPlayer.bValid) { const FVector L = Ahead(GMCPlayer.YRot, GMCPlayer.XRot); if (FMCItemUse::Of(GMCHand.UseItemId).Use == FMCItemUse::Spyglass) { Focus = 160.0f; for (float T = 1.0f; T < 160.0f; T += T < 32.0f ? 0.4f : 0.9f) if (Solid(*W, EyeB + L * T)) { Focus = T; break; } if (const UMCConnection* C = MCSound_Connection()) for (const auto& KV : C->EntityStore.Entities) { const FVector To = U(KV.Value.GetRenderPos()) + FVector(0, 0, 0.8) - EyeB; const double T = To | L; if (T > 1.0 && T < Focus && (To - L * T).SizeSquared() < 1.0) Focus = (float)T; } } }
}
