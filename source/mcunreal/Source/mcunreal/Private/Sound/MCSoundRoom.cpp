// MCSoundRoom.cpp: ULTRA only, our own. Rays from the ear feel out the room: a closed cave of stone echoes long, a room of wool hardly, under the open sky nothing does. Blocks between a sound and the ear take its high tones, water does the same. OpenAL's own reverb and filters (EFX) do the rest.
// Only what one hears changes: which sounds play, and when, stays Java's. Music, the menu's sounds and voices are left alone.
#include "Sound/MCSoundEngine.h"
#include "Sound/MCSoundLoops.h"
#include "mcunreal.h"
#include "MCUltra.h"
#include "Net/MCConnection.h"
#include "Player/MCOptions.h"
#include "Player/MCPhysics.h"
#include "World/MCBlockRegistry.h"
#include "World/MCModels.h"

namespace
{
	enum class EStuff : uint8 { Air, Soft, Hard, Water, Thin }; // what a sound meets
	EStuff StuffOf(uint32 State)
	{
		if (!State) return EStuff::Air; static TMap<uint32, EStuff> Known; if (const EStuff* K = Known.Find(State)) return *K; const FMCRenderState& R = FMCModelStore::Get().State(State); EStuff O = R.Fluid == 1 ? EStuff::Water : (R.Flags & FMCRenderState::SolidRender) ? EStuff::Hard : EStuff::Air;
		if (const FMCBlockState* B = GMCBlockRegistry.GetState(State)) { const FString& N = B->Name; const auto Has = [&N](std::initializer_list<const TCHAR*> L) { for (const TCHAR* X : L) if (N.Contains(X)) return true; return false; }; if (Has({ TEXT("leaves"), TEXT("glass"), TEXT("door"), TEXT("ice") })) O = EStuff::Thin; if (Has({ TEXT("wool"), TEXT("moss"), TEXT("hay_block"), TEXT("snow"), TEXT("sponge"), TEXT("sculk"), TEXT("bed") }) && O == EStuff::Hard) O = EStuff::Soft; else if (O == EStuff::Hard && Has({ TEXT("dirt"), TEXT("grass_block"), TEXT("sand"), TEXT("gravel"), TEXT("mud"), TEXT("clay") }) && !Has({ TEXT("sandstone") })) O = EStuff::Soft; }
		return Known.Add(State, O);
	}
	struct FWalk { FIntVector At; FVector Next, Step; FIntVector Dir; double T = 0; }; // cell by cell along a line
	void Start(FWalk& W, const FVector& P, const FVector& D) { W.At = FIntVector(FMath::FloorToInt32(P.X), FMath::FloorToInt32(P.Y), FMath::FloorToInt32(P.Z)); for (int32 a = 0; a < 3; ++a) { const double d = D[a]; W.Dir[a] = d > 0 ? 1 : -1; W.Step[a] = FMath::Abs(d) < 1e-9 ? 1e30 : 1.0 / FMath::Abs(d); W.Next[a] = FMath::Abs(d) < 1e-9 ? 1e30 : (d > 0 ? W.At[a] + 1 - P[a] : P[a] - W.At[a]) * W.Step[a]; } W.T = 0; }
	void Go(FWalk& W) { const int32 a = W.Next.X < W.Next.Y ? (W.Next.X < W.Next.Z ? 0 : 2) : (W.Next.Y < W.Next.Z ? 1 : 2); W.T = W.Next[a]; W.At[a] += W.Dir[a]; W.Next[a] += W.Step[a]; }
	float Walls = 0, Far = 8, Hard = 0; int32 Turn = 0; double Again = 0; bool bWas = false; FString Said;
}

void MCSoundRoom_Tick(const FVector& Ear) // Minecraft's axes; every frame
{
	FMCSoundEngine& E = FMCSoundEngine::Get(); const UMCConnection* C = MCSound_Connection(); const FMCOption* O = GMCOptions.Find(TEXT("ultraSound")); const bool bOn = MCUltra_On() && C && E.HasRoom() && (!O || O->Value > 0.0); const double Now = FPlatformTime::Seconds(); if (bOn && Now < Again) return; Again = Now + 0.05;
	if (!bOn) { if (bWas) { bWas = false; E.SetRoom(0, 1, 1, 8); E.EachSound([](const FMCSoundInstance&, FMCMuffle&) { return true; }); } return; } bWas = true;
	float Hits = 0, Way = 0, Stone = 0; constexpr int32 Rays = 14; // a few in all directions each time, others the next time
	for (int32 i = 0; i < Rays; ++i)
	{
		const double k = (i + FMath::Frac(Turn * 0.6180339887)) / Rays, Y = 1.0 - 2.0 * k, R = FMath::Sqrt(FMath::Max(0.0, 1.0 - Y * Y)), A = (Turn * 7 + i) * 2.399963; FWalk W; Start(W, Ear, FVector(FMath::Cos(A) * R, Y, FMath::Sin(A) * R)); bool bHit = false;
		for (int32 n = 0; n < 110 && W.T < 48.0; ++n) { const EStuff S = StuffOf(C->GetBlockStateAt(W.At.X, W.At.Y, W.At.Z)); if (n && (S == EStuff::Hard || S == EStuff::Soft)) { bHit = true; Hits += 1; Way += (float)W.T; Stone += S == EStuff::Hard ? 1.0f : 0.12f; break; } Go(W); } (void)bHit;
	}
	++Turn; const float Kb = 0.12f; Walls = FMath::Lerp(Walls, Hits / Rays, Kb); if (Hits > 0) { Far = FMath::Lerp(Far, Way / Hits, Kb); Hard = FMath::Lerp(Hard, Stone / Hits, Kb); }
	const bool bWet = GMCPlayer.bEyeInWater; const float Closed = FMath::SmoothStep(0.62f, 0.97f, Walls), Seconds = FMath::Clamp(0.25f + Far * 0.24f * (0.35f + 0.65f * Hard) + (bWet ? 0.8f : 0.0f), 0.2f, 5.5f), Wet = Closed * (0.08f + 0.92f * Hard) * FMath::Clamp(Far / 9.0f, 0.18f, 1.0f) * 0.62f; E.SetRoom(Wet, Seconds, bWet ? 0.12f : 0.25f + 0.65f * Hard, Far);
	E.EachSound([&](const FMCSoundInstance& S, FMCMuffle& M)
	{
		if (S.Source == EMCSoundSource::Music || S.Source == EMCSoundSource::Ui || S.Source == EMCSoundSource::Voice || S.Source == EMCSoundSource::Master) return true; if (S.bRelative || !S.bLinear) { M.High = bWet ? 0.25f : 1.0f; M.Send = 0.0f; return true; }
		const FVector D = S.Pos - Ear; const double L = D.Size(); float Block = 0, Water = 0; if (L > 0.8 && L < 80.0) { FWalk W; Start(W, Ear, D / L); for (int32 n = 0; n < 200 && W.T < L - 0.7; ++n) { const EStuff St = StuffOf(C->GetBlockStateAt(W.At.X, W.At.Y, W.At.Z)); if (n) { Block += St == EStuff::Hard ? 1.0f : St == EStuff::Soft ? 1.5f : St == EStuff::Thin ? 0.25f : 0.0f; Water += St == EStuff::Water ? 1.0f : 0.0f; } Go(W); if (Block > 6) break; } }
		const bool bThere = StuffOf(C->GetBlockStateAt(FMath::FloorToInt32(S.Pos.X), FMath::FloorToInt32(S.Pos.Y), FMath::FloorToInt32(S.Pos.Z))) == EStuff::Water; const float Between = bThere != bWet ? 0.35f : 1.0f;
		M.High = FMath::Exp(-Block * 0.75f) * (bWet ? 0.22f : 1.0f) * Between; M.Gain = FMath::Max(0.30f, FMath::Exp(-Block * 0.20f)) * (bThere != bWet ? 0.7f : 1.0f); M.Send = 0.35f + 0.65f * (float)FMath::Clamp(L / 12.0, 0.0, 1.0); return true;
	});
	if (Turn % 100 == 0) { const FString Say = FString::Printf(TEXT("SOUNDROOM: walls %.2f, %.1f blocks away, hard %.2f -> echo %.2f for %.1f s"), Walls, Far, Hard, Wet, Seconds); if (Say != Said) { Said = Say; UE_LOG(LogMCUnreal, Log, TEXT("%s"), *Say); } }
}
