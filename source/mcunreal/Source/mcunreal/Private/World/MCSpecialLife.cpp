#include "World/MCSpecialLife.h"
#include "Entity/MCEntityStore.h"
#include "Net/MCConnection.h"
#include "Net/MCRegistryData.h"
#include "Net/MCTagStore.h"
#include "Sound/MCSoundLoops.h"
#include "World/MCBlockFx.h"
#include "World/MCBlockRegistry.h"
#include "World/MCEnvironment.h"
#include "World/MCModels.h"
#include "World/MCParticles.h"
#include "World/MCWorldManager.h"

namespace
{
FVector MidOf(const FIntVector& At) { return FVector(At) + FVector(0.5); }
bool Raids(const FMCEntityRecord& E, const FIntVector& Bell, double Range) { return E.Health() > 0 && FVector::DistSquared(E.Pos, MidOf(Bell)) < Range * Range && GMCTags.Has(TEXT("minecraft:entity_type"), TEXT("minecraft:raiders"), E.TypeNetId); }
template<typename F> void EachNear(const TArray<int32>& Ids, F Do) { if (const UMCConnection* C = MCSound_Connection()) for (const int32 Id : Ids) if (const FMCEntityRecord* E = C->EntityStore.Find(Id)) Do(*E); }
void PointAtRaiders(const FIntVector& Bell, const TArray<int32>& Near) // sparks on the side of the bell where they are; fewer for each when there are many
{
	int32 Close = 0; TArray<FVector> Raiders; EachNear(Near, [&](const FMCEntityRecord& E) { Close += FVector::DistSquared(E.Pos, MidOf(Bell)) < 48 * 48; if (Raids(E, Bell, 48)) Raiders.Add(E.Pos); });
	static FMCMoteSpec Spark(TEXT("entity_effect")); const int32 Each = FMath::Clamp((21 - Close) / 2, 3, 15); int32 Color = 0xFED639; for (const FVector& R : Raiders) { FVector Way = R - FVector(Bell); Way.Y = 0; Way /= FMath::Max(Way.Size(), 1e-9); for (int32 I = 0; I < Each; ++I) { Spark.Color = Color += 5; MCParticles::Add(Spark, MidOf(Bell) + Way, FVector::ZeroVector); } }
}
float Wrapped(float A) { return FMath::UnwindRadians(A); }
}

void FMCBellLife::Event(int32 Value)
{
	Swings = 0; Side = Value; Hum = 0; const int64 Time = FMCEnvironment::Get().GetGameTime(); const UMCConnection* C = MCSound_Connection(); if (!C || (Time <= Listened + 60 && Near.Num())) return;
	Listened = Time; Near.Reset(); const FBox Around = FBox(FVector(At), FVector(At) + FVector::OneVector).ExpandBy(48); for (const auto& E : C->EntityStore.Entities) if (E.Value.IsLiving() && Around.IsInsideOrOn(E.Value.Pos)) Near.Add(E.Value.Eid);
}
void FMCBellLife::Tick(const FNow&)
{
	if (Swings >= 0 && ++Swings >= 50) Swings = -1; if (Swings >= 5 && Hum == 0) EachNear(Near, [this](const FMCEntityRecord& E) { bHums |= Raids(E, At, 32); });
	if (bHums && ++Hum > 40) { PointAtRaiders(At, Near); bHums = false; }
}
void FMCPotLife::Event(int32 Value) { if (Value == 0 || Value == 1) { Way = Value; Since = FMCEnvironment::Get().GetGameTime(); } }
void FMCBookLife::Tick(const FNow& Now)
{
	const FVector To = Now.Player - MidOf(At); const bool bRead = To.SizeSquared() < 9; TurnWas = Turn; OpenWas = Open; PageWas = Page; ++Age; Open = FMath::Clamp(Open + (bRead ? 0.1f : -0.1f), 0.0f, 1.0f); Aim = bRead ? (float)FMath::Atan2(To.Z, To.X) : Wrapped(Aim + 0.02f); // it looks at whoever is near, else it turns slowly
	if (bRead && (Open < 0.5f || FMath::RandHelper(40) == 0)) { int32 By; do By = FMath::RandHelper(4) - FMath::RandHelper(4); while (!By); PageAim += By; } Turn = Wrapped(Turn + Wrapped(Aim - Turn) * 0.4f); PageSpeed += (FMath::Clamp((PageAim - Page) * 0.4f, -0.2f, 0.2f) - PageSpeed) * 0.9f; Page += PageSpeed;
}
void FMCConduitLife::Tick(const FNow& Now)
{
	++Age; if (Now.World && Now.Time % 40 == 0) // water around it, and at least 16 blocks of the three rings two blocks away
	{
		Frame = 0; bool bWet = true; const FMCModelStore& Models = FMCModelStore::Get(); for (int32 X = -2; X <= 2; ++X) for (int32 Y = -2; Y <= 2; ++Y) for (int32 Z = -2; Z <= 2; ++Z)
		{
			const int32 Far = FMath::Max3(FMath::Abs(X), FMath::Abs(Y), FMath::Abs(Z)); const uint32 Id = Now.World->GetStateId(At.X + X, At.Y + Y, At.Z + Z); if (Far < 2) bWet &= Models.State(Id).Fluid == 1; else if ((!X && (FMath::Abs(Y) == 2 || FMath::Abs(Z) == 2)) || (!Y && (FMath::Abs(X) == 2 || FMath::Abs(Z) == 2)) || (!Z && (FMath::Abs(X) == 2 || FMath::Abs(Y) == 2))) Frame += (MCBlockFx::Facts(Id) & MCBlockFx::ConduitFrame) != 0;
		}
		bActive = bWet && Frame >= 16;
	}
	if (bActive) ++Turn;
}
void FMCCageLife::Tick(const FNow& Now)
{
	const bool bTrial = Kind == EMCSpecial::TrialSpawner; double Speed = -1; if (const FMCBlockState* S = bTrial ? GMCBlockRegistry.GetState(State) : nullptr) if (const FString* Mood = S->Props.Find(TEXT("trial_spawner_state"))) Speed = *Mood == TEXT("active") ? 1000 : *Mood == TEXT("waiting_for_players") ? 200 : -1;
	const bool bMob = !MCReg_Str(Now.Data, bTrial ? TEXT("spawn_data.entity.id") : TEXT("SpawnData.entity.id")).IsEmpty(); const FNbtTag* Next = bTrial && Now.Data ? Now.Data->Find(TEXT("next_mob_spawns_at")) : nullptr; const double Range = MCReg_Num(Now.Data, TEXT("RequiredPlayerRange"), 16);
	MCSpinningMob_Tick(Spin, bTrial, FVector::DistSquared(Now.Player, MidOf(At)) < Range * Range, bMob, Now.Time, Next ? Next->L : 0, Speed);
}
TUniquePtr<FMCBlockLife> MCBlockLife_New(EMCSpecial Kind)
{
	switch (Kind) { case EMCSpecial::Chest: case EMCSpecial::Shulker: return MakeUnique<FMCLidLife>(); case EMCSpecial::Bell: return MakeUnique<FMCBellLife>(); case EMCSpecial::Pot: return MakeUnique<FMCPotLife>(); case EMCSpecial::EnchantTable: return MakeUnique<FMCBookLife>(); case EMCSpecial::Conduit: return MakeUnique<FMCConduitLife>(); case EMCSpecial::Spawner: case EMCSpecial::TrialSpawner: return MakeUnique<FMCCageLife>(); case EMCSpecial::Vault: return MakeUnique<FMCVaultLife>(); case EMCSpecial::Skull: return MakeUnique<FMCHeadLife>(); default: return nullptr; }
}
