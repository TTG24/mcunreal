#include "Sound/MCSoundLoops.h"
#include "Entity/MCEntityStore.h"
#include "Gui/MCHud.h"
#include "Net/MCConnection.h"
#include "Player/MCPhysics.h"
#include "Util/MCDice.h"
#include "Sound/MCPlaceSounds.h"
#include "Sound/MCSoundManager.h"
#include "Util/MCDice.h"
#include "World/MCBlockRegistry.h"
#include "World/MCEnvironment.h"
#include "World/MCWorldManager.h"

extern bool GMCMinecartImprovements;
namespace
{
using ESrc = EMCSoundSource; int64 AnySeed() { return MCSound_Random().Long(); }
const FMCMetaValue* Meta(int32 Eid, int32 Key) { const UMCConnection* C = MCSound_Connection(); const FMCEntityRecord* E = C ? C->EntityStore.Find(Eid) : nullptr; return E ? E->Metadata.Find(Key) : nullptr; } int32 Says(int32 Eid, int32 Key) { const FMCMetaValue* V = Meta(Eid, Key); return V ? V->IntVal : 0; }
class FLoop : public FMCSoundInstance // goes on until Each says no, or the creature it belongs to is gone
{
public:
	using FEach = TFunction<bool(FLoop&)>; int32 Eid, Age = 0; FVector Way = FVector::ZeroVector; FEach Each; // Way: how the creature moves in a tick
	FLoop(const FString& Sound, ESrc From, float V, int32 InEid, FEach InEach) : FMCSoundInstance(Sound, From, V, 1.0f, AnySeed()), Eid(InEid), Each(MoveTemp(InEach)) { bTicking = bLooping = true; bCanStartSilent = V == 0; bRelative = Eid < 0; Go(); }
	bool Go() { bool bSilent; return Eid < 0 || MCSound_Entity(Eid, Pos, Way, bSilent); } virtual bool CanPlay() const override { FVector P, D; bool bSilent = false; return Eid < 0 || !MCSound_Entity(Eid, P, D, bSilent) || !bSilent; } virtual void Tick() override { if (!bStopped) bStopped = !MCSound_Connection() || !Go() || !Each(*this); ++Age; }
	float Speed() const { return (float)FMath::Sqrt(Way.X * Way.X + Way.Z * Way.Z); }
};
enum EHow { Usual, Once = 1, Even = 2, There = 4 }; // Even: as loud everywhere near it; There: not in the head but where Pos says
TSharedRef<FLoop> Start(const FString& Sound, ESrc From, float V, int32 Eid, FLoop::FEach Each, int32 How = Usual) { const TSharedRef<FLoop> L = MakeShared<FLoop>(Sound, From, V, Eid, MoveTemp(Each)); L->bLooping = !(How & Once); L->bLinear = !(How & Even); if (How & There) { L->bRelative = false; L->Pos = GMCPlayer.Pos; } FMCSoundEngine::Get().Play(L); return L; }

bool Angry(int32 Bee) { const FMCMetaValue* V = Meta(Bee, 19); return V && V->LongVal > FMath::Max<int64>(0, FMCEnvironment::Get().GetGameTime()); }
void Buzz(int32 Bee, bool bAngry) // faster is higher and louder; when its mood changes, the other sound takes over
{
	FMCSoundEngine::Get().QueueTicking(MakeShared<FLoop>(bAngry ? TEXT("entity.bee.loop_aggressive") : TEXT("entity.bee.loop"), ESrc::Neutral, 0.0f, Bee, [bAngry](FLoop& L) { if (Angry(L.Eid) != bAngry) { Buzz(L.Eid, !bAngry); return false; } const float V = L.Speed(), Small = Says(L.Eid, 16) ? 0.4f : 0; if (V < 0.01f) { L.Pitch = L.Volume = 0; return true; } L.Pitch = FMath::Lerp(0.7f + Small, 1.1f + Small, FMath::Clamp(V, 0.7f + Small, 1.1f + Small)); L.Volume = 1.2f * FMath::Min(V, 0.5f); return true; }));
}
bool OffRails(const FVector& P) { if (!GMCMinecartImprovements) return false; const UMCConnection* C = MCSound_Connection(); for (const double Y : { P.Y, P.Y - 0.10001 }) if (const FMCBlockState* S = C ? GMCBlockRegistry.GetState(C->GetBlockStateAt(FMath::FloorToInt32(P.X), FMath::FloorToInt32(Y), FMath::FloorToInt32(P.Z))) : nullptr; S && (S->Name == TEXT("rail") || S->Name.EndsWith(TEXT("_rail")))) return false; return true; }
void Roll(int32 Cart) { Start(TEXT("entity.minecart.riding"), ESrc::Neutral, 0, Cart, [Run = 0.0f](FLoop& L) mutable { const float V = L.Speed(); const bool bRolls = V >= 0.01f && GMC264TickRateManager.RunsNormally() && !OffRails(L.Pos); Run = bRolls ? FMath::Min(1.0f, Run + 0.0025f) : 0; L.Pitch = Run; L.Volume = bRolls ? 0.7f * FMath::Min(V, 0.5f) : 0; return true; }); }

int32 Ride = 0; // goes up with every new thing one sits in
void RideSound(const TCHAR* Sound, int32 Eid, bool bUnder, bool bCart) // one for the air and one for under water, only one of them is loud
{
	Start(Sound, ESrc::Neutral, 0, Eid, [Mine = Ride, bUnder, bCart](FLoop& L)
	{
		if (Mine != Ride || GMCHud.Vehicle != L.Eid) return false; bool bWet = GMCPlayer.bEyeInWater; if (const UMCConnection* C = MCSound_Connection(); !bCart && C) bWet = FMCPhysicsData::Get().State(C->GetBlockStateAt(FMath::FloorToInt32(L.Pos.X), FMath::FloorToInt32(L.Pos.Y + 0.6), FMath::FloorToInt32(L.Pos.Z))).Fluid == 1; const float V = bCart ? L.Speed() : (float)L.Way.Size(); L.Volume = bWet != bUnder || V < 0.01f || (bCart && OffRails(L.Pos)) ? 0 : FMath::Min(V, 1.0f) * (bCart ? 0.75f : 5.0f); return true;
	}, Even);
}
struct FAround { FString Of; TSharedRef<FLoop> Loop; TSharedRef<FIntPoint> Fade; }; TArray<FAround> Around; FString Place; // the loops of the places one was in lately; Fade: how far it is in, 40 at most, and which way it goes
float Gloom = 0; bool bWasWet = false, bWasBubbles = false, bWasFlying = false, bNew = true; int32 LastVehicle = -1; struct FMob { int32 Age = 0, Growl = 100, Stared = -400; bool bScreams = false, bSeen = false; }; TMap<int32, FMob> Mobs;

void TickPlace(UMCWorldManager* WM)
{
	const FMCAir& Air = MCPlaceSounds::Air(); FMCDice& Dice = MCSound_Random(); Around.RemoveAll([](const FAround& A) { return A.Loop->bStopped; }); if (Air.Loop != Place)
	{
		Place = Air.Loop; for (const FAround& A : Around) *A.Fade = FIntPoint(FMath::Min(A.Fade->X, 40), -1); FAround* A = Around.FindByPredicate([](const FAround& Q) { return Q.Of == Place; }); if (Place.Len() && !A) { const TSharedRef<FIntPoint> Fade = MakeShared<FIntPoint>(0, 1); A = &Around.Add_GetRef({ Place, Start(Place, ESrc::Ambient, 1, -1, [Fade](FLoop& L) { if (Fade->X < 0) return false; Fade->X += Fade->Y; L.Volume = FMath::Clamp(Fade->X / 40.0f, 0.0f, 1.0f); return true; }), Fade }); } if (A) *A->Fade = FIntPoint(FMath::Max(0, A->Fade->X), 1);
	}
	for (const FMCAir::FNow& N : Air.Now) if (Dice.Fine() < N.Chance) { const FMCSoundRef S = MakeShared<FMCSoundInstance>(N.Sound, ESrc::Ambient, 1.0f, 1.0f, AnySeed()); S->bRelative = true; S->bLinear = false; FMCSoundEngine::Get().Play(S); } if (Air.Mood.IsEmpty() || !WM) return;
	const FVector Eye(GMCPlayer.Pos.X, GMCPlayer.Pos.Y + GMCPlayer.CamEye, GMCPlayer.Pos.Z); FIntVector At; for (int32 A = 0; A < 3; ++A) At[A] = FMath::FloorToInt32(Eye[A] + Dice.Below(2 * Air.MoodReach + 1) - Air.MoodReach); const int32 Sky = WM->GetSkyLight(At.X, At.Y, At.Z), Lamp = WM->GetBlockLight(At.X, At.Y, At.Z); Gloom += Sky ? -Sky / 15000.0f : (1 - Lamp) / (float)Air.MoodTicks; // a block nearby: dark ones add up, light takes away
	if (Gloom < 1) { Gloom = FMath::Max(Gloom, 0.0f); return; } Gloom = 0; const FVector To = FVector(At) + FVector(0.5) - Eye; MCSoundManager::Play(Air.Mood, ESrc::Ambient, Eye + To + To.GetSafeNormal() * Air.MoodAway);
}
uint8 BubblesAround(const UMCConnection& C) // a column of them, and which way it pulls
{
	const FMCPlayerPhysics& P = GMCPlayer; const double Tall = P.Pose == EMCPose::Standing ? 1.8 : P.Pose == EMCPose::Crouching ? 1.5 : 0.6; if (Tall < 0.8) return MCSP_NONE; auto Cell = [](double V) { return FMath::FloorToInt32(V); }; for (int32 X = Cell(P.Pos.X - 0.3); X <= Cell(P.Pos.X + 0.3); ++X) for (int32 Y = Cell(P.Pos.Y + 0.4); Y <= Cell(P.Pos.Y + Tall - 0.4); ++Y) for (int32 Z = Cell(P.Pos.Z - 0.3); Z <= Cell(P.Pos.Z + 0.3); ++Z) if (const uint8 S = FMCPhysicsData::Get().State(C.GetBlockStateAt(X, Y, Z)).Special; S == MCSP_BUBBLE_UP || S == MCSP_BUBBLE_DOWN) return S; return MCSP_NONE;
}
void TickWater(UMCConnection& C)
{
	const FMCPlayerPhysics& P = GMCPlayer; const bool bWet = P.bEyeInWater; if (bWet != bWasWet && !P.bSpectator)
	{
		MCSoundManager::Play(bWet ? TEXT("ambient.underwater.enter") : TEXT("ambient.underwater.exit"), ESrc::Ambient, P.Pos); if (bWet) Start(TEXT("ambient.underwater.loop"), ESrc::Ambient, 1, -1, [Fade = 0](FLoop& L) mutable { if (Fade < 0) return false; Fade = GMCPlayer.bEyeInWater ? FMath::Min(Fade + 1, 40) : Fade - 2; L.Volume = FMath::Max(Fade, 0) / 40.0f; return true; });
	}
	bWasWet = bWet; if (bWet) if (const float Luck = MCSound_Random().Unit(); Luck < 0.01f) Start(FString(TEXT("ambient.underwater.loop.additions")) + (Luck < 1e-4f ? TEXT(".ultra_rare") : Luck < 1e-3f ? TEXT(".rare") : TEXT("")), ESrc::Ambient, 1, -1, [](FLoop&) { return GMCPlayer.bEyeInWater; }, Once);
	const uint8 Bubbles = BubblesAround(C); if (Bubbles && !bWasBubbles && !bNew && !P.bSpectator) MCSoundManager::PlayPlayer(Bubbles == MCSP_BUBBLE_DOWN ? TEXT("block.bubble_column.whirlpool_inside") : TEXT("block.bubble_column.upwards_inside")); bWasBubbles = Bubbles != MCSP_NONE; bNew = false;
}
void TickRiding(UMCConnection& C)
{
	if (GMCPlayer.bFallFlying && !bWasFlying) Start(TEXT("item.elytra.flying"), ESrc::Players, 0.1f, -1, [](FLoop& L) { if (L.Age >= 20 && !GMCPlayer.bFallFlying) return false; L.Pos = GMCPlayer.Pos; L.Volume = FMath::Min((float)GMCPlayer.Delta.SizeSquared() / 4, 1.0f) * FMath::Clamp((L.Age - 19) / 20.0f, 0.0f, 1.0f); L.Pitch = 1 + FMath::Max(0.0f, L.Volume - 0.8f); return true; }, There); bWasFlying = GMCPlayer.bFallFlying; if (GMCHud.Vehicle == LastVehicle) return; // the wind in the wings, after a second
	const FMCEntityRecord* E = GMCHud.Vehicle >= 0 ? C.EntityStore.Find(GMCHud.Vehicle) : nullptr; if (GMCHud.Vehicle >= 0 && !E) return; LastVehicle = GMCHud.Vehicle; if (!E) return; ++Ride; const FString T = MCSound_Type(E->TypeName); if (T.EndsWith(TEXT("minecart"))) { RideSound(TEXT("entity.minecart.inside.underwater"), E->Eid, true, true); RideSound(TEXT("entity.minecart.inside"), E->Eid, false, true); } else if (T == TEXT("happy_ghast")) RideSound(TEXT("entity.happy_ghast.riding"), E->Eid, false, false); else if (T.EndsWith(TEXT("nautilus"))) RideSound(T == TEXT("nautilus") ? TEXT("entity.nautilus.riding") : TEXT("entity.zombie_nautilus.riding"), E->Eid, true, false);
}
void TickMobs(UMCConnection& C) // what creatures do again and again without being told
{
	enum { Blaze, Warden, Phantom, Dragon, Enderman }; static const TMap<FString, int32> Loud = { { TEXT("blaze"), Blaze }, { TEXT("warden"), Warden }, { TEXT("phantom"), Phantom }, { TEXT("ender_dragon"), Dragon }, { TEXT("enderman"), Enderman } }; FMCDice& Dice = MCSound_Random(); for (auto It = Mobs.CreateIterator(); It; ++It) if (!C.EntityStore.Find(It.Key())) It.RemoveCurrent();
	for (const auto& Pair : C.EntityStore.Entities)
	{
		const FMCEntityRecord& E = Pair.Value; const int32* Kind = Loud.Find(MCSound_Type(E.TypeName)); if (!Kind) continue; const int32 Id = Pair.Key; FMob& M = Mobs.FindOrAdd(Id); ++M.Age; const bool bHush = Says(Id, 4) != 0; const FVector P = E.GetRenderPos(); auto Play = [&](const TCHAR* Sound, const FVector& At, float V, float Pitch) { if (!bHush) MCSoundManager::Play(Sound, ESrc::Hostile, At, V, Pitch); }; switch (*Kind)
		{
		case Blaze: if (!Dice.Below(24)) { const float V = 1 + Dice.Unit(); Play(TEXT("entity.blaze.burn"), P + FVector(0.5), V, 0.3f + 0.7f * Dice.Unit()); } break; case Warden: if (M.Age % (40 - FMath::FloorToInt32(30 * FMath::Clamp(Says(Id, 16) / 80.0f, 0.0f, 1.0f))) == 0) Play(TEXT("entity.warden.heartbeat"), P, 5, MCSoundManager::RandPitch()); break; // the angrier, the faster
		case Phantom: { auto Wing = [&](int32 T) { return -FMath::Cos(FMath::DegreesToRadians((Id * 3 + T) * 7.448451f)); }; if (Wing(M.Age) > 0 && Wing(M.Age + 1) <= 0 && !bHush) { const float V = 0.95f + 0.05f * Dice.Unit(); MCSoundManager::PlayOnEntity(Id, TEXT("entity.phantom.flap"), ESrc::Hostile, V, 0.95f + 0.05f * Dice.Unit(), AnySeed()); } break; } // with every beat of the wings
		case Dragon: { const int32 Does = Says(Id, 16); if (!bHush && (Does < 5 || Does > 7) && E.Health() > 0 && --M.Growl < 0) { Play(TEXT("entity.ender_dragon.growl"), P, 2.5f, 0.8f + 0.3f * Dice.Unit()); M.Growl = 200 + Dice.Below(200); } break; }
		default: { const bool bScreams = Says(Id, 17) != 0; if (bScreams != M.bScreams && M.bSeen && M.Age - M.Stared >= 400) { M.Stared = M.Age; Play(TEXT("entity.enderman.stare"), P + FVector(0, 2.55, 0), 2.5f, 1); } M.bScreams = bScreams; M.bSeen = Says(Id, 18) != 0; break; }
		}
	}
}
}
void MCSoundLoops::SyncEnvironment(const TSharedPtr<FJsonObject>& Raw) { if (Raw) MCPlaceSounds::FromServer(*Raw); }
void MCSoundLoops::EntityAdded(const FMCEntityRecord& E) { const FString T = MCSound_Type(E.TypeName); if (T.EndsWith(TEXT("minecart"))) Roll(E.Eid); else if (T == TEXT("bee")) Buzz(E.Eid, Angry(E.Eid)); }
void MCSoundLoops::GuardianAttack(int32 Eid) // swells until the beam strikes; begins anew with another victim
{
	const UMCConnection* C = MCSound_Connection(); const FMCEntityRecord* E = C ? C->EntityStore.Find(Eid) : nullptr; if (!E) return; const int32 Long = E->TypeName.EndsWith(TEXT("elder_guardian")) ? 60 : 80; Start(TEXT("entity.guardian.attack"), ESrc::Hostile, 1, Eid, [Long, Time = 0, Victim = Says(Eid, 17)](FLoop& L) mutable { const int32 Now = Says(L.Eid, 17); if (Now != Victim) { Victim = Now; Time = 0; } else if (Now) Time = FMath::Min(Time + 1, Long); const float S = Time / (float)Long; L.Volume = S * S; L.Pitch = 0.7f + 0.5f * S; return true; }, Even);
}
void MCSoundLoops::SnifferDig(int32 Eid) { Start(TEXT("entity.sniffer.digging"), ESrc::Neutral, 1, Eid, [](FLoop& L) { const int32 Does = Says(L.Eid, 18); return Does == 4 || Does == 5; }, Once); }
float MCSoundLoops::Mood() { return Gloom; }
void MCSoundLoops::Tick(UMCConnection* C, UMCWorldManager* WM, bool bInPlay) { if (bInPlay && C && GMCPlayer.bValid) { TickWater(*C); TickPlace(WM); TickRiding(*C); TickMobs(*C); } TickMusic(bInPlay); }
void MCSoundLoops::Reset() { Around.Reset(); Place.Reset(); Mobs.Reset(); Gloom = 0; bWasWet = bWasBubbles = bWasFlying = false; bNew = true; LastVehicle = -1; ++Ride; }
