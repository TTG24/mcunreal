#include "Entity/MCRiders.h"
#include "Entity/MCBabyDims.h"
#include "Entity/MCEntityKeys.generated.h"
#include "Player/MCActions.h"

namespace
{
FString Short(const FString& Name) { FString S = Name; S.RemoveFromStart(TEXT("minecraft:")); return S; }
FVector Turned(const FVector& V, float Yaw) { const double A = FMath::DegreesToRadians(Yaw), C = FMath::Cos(A), S = FMath::Sin(A); return FVector(V.X * C - V.Z * S, V.Y, V.Z * C + V.X * S); }
FVector2f Grown(const FString& Type) { return FMCGameplayData::Get().EntitySize(TEXT("minecraft:") + Type); }
template <typename V> TMap<FString, V> Spread(std::initializer_list<TPair<V, const TCHAR*>> Rows) { TMap<FString, V> M; for (const auto& R : Rows) { TArray<FString> L; FString(R.Value).ParseIntoArray(L, TEXT(" ")); for (const FString& N : L) M.Add(N, R.Key); } return M; }

const FVector* SaddleOf(const FString& Type) // where the first one sits, if it is not simply on top
{
	auto Up = [](double Y, double Z = 0) { return FVector(0, Y, Z); }; using P = TPair<FVector, const TCHAR*>;
	static const TMap<FString, FVector> All = Spread<FVector>({ P(Up(0.1875), TEXT("minecart chest_minecart command_block_minecart furnace_minecart hopper_minecart spawner_minecart tnt_minecart")), P(Up(0.2375), TEXT("endermite silverfish")), P(Up(0.3375), TEXT("phantom")), P(Up(0.375, -0.25), TEXT("frog")), P(Up(0.4625), TEXT("parrot")), P(Up(0.5125), TEXT("cat")), P(Up(0.55625, -0.25), TEXT("turtle")), P(Up(0.6375), TEXT("ocelot")), P(Up(0.6375, -0.25), TEXT("fox")),
		P(Up(0.7, -0.1), TEXT("chicken")), P(Up(0.7375), TEXT("vex")), P(Up(0.765), TEXT("spider")), P(Up(0.81875, -0.0625), TEXT("wolf")), P(Up(0.86875), TEXT("pig")), P(Up(0.975), TEXT("guardian")), P(Up(1.1125), TEXT("donkey goat")), P(Up(1.1375), TEXT("nautilus zombie_nautilus")), P(Up(1.2125), TEXT("mule")), P(Up(1.31875), TEXT("skeleton_horse zombie_horse")), P(Up(1.36875), TEXT("cow mooshroom")), P(Up(1.37, -0.3), TEXT("llama trader_llama")),
		P(Up(1.44375), TEXT("horse")), P(Up(1.49375), TEXT("hoglin zoglin")), P(Up(2), TEXT("evoker illusioner pillager vindicator zombified_piglin")), P(Up(2.0125), TEXT("drowned frostbite piglin piglin_brute zombie")), P(Up(2.075), TEXT("husk")), P(Up(2.09375), TEXT("sniffer")), P(Up(2.125), TEXT("zombie_villager")), P(Up(2.2625), TEXT("witch")), P(Up(2.2625, -0.0625), TEXT("ravager")), P(Up(2.350625), TEXT("elder_guardian")), P(Up(2.80625), TEXT("enderman")), P(Up(3), TEXT("ender_dragon")), P(Up(3.15), TEXT("warden")), P(Up(4, 1.7), TEXT("happy_ghast")), P(Up(4.0625), TEXT("ghast")) });
	return All.Find(Type);
}
float HipOf(const FString& Type) // how high the part it sits on is above its feet
{
	using P = TPair<float, const TCHAR*>; static const TMap<FString, float> All = Spread<float>({ P(-0.5f, TEXT("ghast happy_ghast")), P(-0.04f, TEXT("allay vex")), P(0.125f, TEXT("phantom")), P(0.6f, TEXT("player mannequin evoker illusioner pillager vindicator")), P(0.7f, TEXT("zombie zombie_villager zombified_piglin husk drowned frostbite piglin piglin_brute skeleton stray bogged parched")), P(0.875f, TEXT("wither_skeleton")), P(3.75f, TEXT("giant")) }); return All.FindRef(Type);
}
bool IsAnimal(const FString& Type) // sits further to the front, and sideways where it is narrow
{
	static const TMap<FString, bool> All = Spread<bool>({ TPair<bool, const TCHAR*>(true, TEXT("armadillo axolotl bee camel camel_husk cat chicken cow donkey fox frog goat happy_ghast horse llama mooshroom mule nautilus ocelot parrot pig rabbit sheep skeleton_horse sniffer strider trader_llama turtle wolf zombie_horse zombie_nautilus")) }); return All.Contains(Type);
}
bool IsBoat(const FString& T) { return T.EndsWith(TEXT("boat")) || T.EndsWith(TEXT("raft")); }
bool IsHorse(const FString& T) { return T == TEXT("donkey") || T == TEXT("mule") || T.EndsWith(TEXT("horse")); }
bool IsPerson(const FString& T) { return T == TEXT("player") || T == TEXT("mannequin"); }
float NeckOf(const FString& Type) // how far a head turns away from its body
{
	using P = TPair<float, const TCHAR*>; static const TMap<FString, float> All = Spread<float>({ P(1, TEXT("axolotl dolphin")), P(5, TEXT("frog")), P(15, TEXT("goat")), P(30, TEXT("camel camel_husk breeze")), P(32, TEXT("armadillo")), P(45, TEXT("ravager")), P(50, TEXT("sniffer")), P(180, TEXT("shulker")) }); const float* N = All.Find(Type); return N ? *N : 75;
}

struct FRear { float Now = 0, Was = 0; }; TMap<int32, FRear> Rears; // horses that stand up on their hind legs

FVector SeatOn(const FMCEntityRecord& V, const FString& VT, const FString& RT, int32 Seat) // from the feet of what is ridden, in the world's directions
{
	const bool bAlive = V.IsLiving(), bBaby = bAlive && MCEntity_IsBaby(V, VT), bShared = V.Passengers.Num() > 1; const double Young = bBaby ? MCBabyDims_AgeScale(VT) : 1, Size = bAlive ? V.Scale() : 1, Front = bShared && IsAnimal(RT) ? 0.2 : 0; const FVector2f Box = Grown(VT); Seat = FMath::Max(Seat, 0);
	if (IsBoat(VT)) return Turned(FVector(0, VT.EndsWith(TEXT("raft")) ? Box.Y * 0.8888889 : Box.Y / 3, bShared ? (Seat ? -0.6 : 0.2) + Front : VT.Contains(TEXT("chest")) ? 0.15 : 0), V.Yaw); if (VT.EndsWith(TEXT("minecart")) && (RT == TEXT("villager") || RT == TEXT("wandering_trader"))) return FVector::ZeroVector;
	if (VT == TEXT("slime") || VT == TEXT("magma_cube") || VT == TEXT("sulfur_cube")) { const FMCMetaValue* S = V.Metadata.Find(MCKey::AbstractCubeMob::ID_SIZE); return FVector(0, (Box.Y - 0.015625) * (S ? S->IntVal : 1) * Size, 0); }
	if (VT.StartsWith(TEXT("camel")))
	{
		const double K = bBaby ? 0.6 : 1; const FMCMetaValue *Pose = V.Metadata.Find(MCKey::Entity::DATA_POSE), *Since = V.Metadata.Find(MCKey::Camel::LAST_POSE_CHANGE_TICK); const bool bDown = Pose && Pose->IntVal == 10; const double Back = bBaby ? (bDown ? 0.425 : 1.4) - 0.09375 : (bDown ? 0.945 : 2.375) - 0.375; return Turned(FVector(0, Back + (Since && Since->LongVal < 0 ? 0.2 * K : 0), ((Seat ? -0.7 : 0.5) + Front) * K) * Size, V.Yaw);
	}
	const FMCBabyDims* Own = bBaby ? MCBabyDims_Find(VT) : nullptr; const FVector* Saddle = SaddleOf(VT); FVector P(0, Own ? Own->Height : Box.Y * Young, 0); if (Own && Own->Passenger.Num()) P = Own->Passenger[FMath::Min(Seat, Own->Passenger.Num() - 1)]; else if (Saddle && VT == TEXT("happy_ghast")) { static const double Around[] = { 0, 90, 180, 270 }; P = Turned(*Saddle, Around[FMath::Min(Seat, 3)]) * Young; } else if (Saddle) P = *Saddle * Young; // four sit around a happy ghast
	if (IsHorse(VT)) P += FVector(0, 0.15, -0.7) * (Rears.FindRef(V.Eid).Was * Young); if (VT == TEXT("strider")) P.Y += 0.24 * FMath::Cos(V.WalkPos * 1.5f) * FMath::Min(0.25f, V.WalkSpeed) * Young; return Turned(P * Size, V.Yaw);
}
FVector HipAt(const FMCEntityRecord& R, const FString& RT, const FString& VT)
{
	const bool bBaby = R.IsLiving() && MCEntity_IsBaby(R, RT); const FMCBabyDims* Own = bBaby ? MCBabyDims_Find(RT) : nullptr; const float Young = bBaby ? MCBabyDims_AgeScale(RT) : 1; if (RT.EndsWith(TEXT("spider")) && Grown(VT).X <= (Own ? Own->Width : Grown(RT).X * Young)) return FVector(0, RT == TEXT("spider") ? 0.3125 : 0.21875, 0); // hangs over what is thinner than itself
	return Turned(Own ? (Own->bHasVehicle ? Own->Vehicle : FVector::ZeroVector) : FVector(0, HipOf(RT) * Young, 0), R.Yaw);
}
void FaceTheBoat(const FMCEntityRecord& V, const FString& VT, FMCEntityRecord& R, const FString& RT)
{
	if (RT == TEXT("breeze")) return; if (IsPerson(RT)) { const float Off = FMath::FindDeltaAngleDegrees(V.Yaw, R.Yaw); R.Yaw += FMath::Clamp(Off, -105.0f, 105.0f) - Off; return; } // looks around, not behind
	R.Yaw = V.Yaw + (IsAnimal(RT) && V.Passengers.Num() == (VT.Contains(TEXT("chest")) ? 1 : 2) ? (R.Eid & 1 ? 270 : 90) : 0); const float Off = FMath::FindDeltaAngleDegrees(R.HeadYaw, R.Yaw), Neck = NeckOf(RT); R.HeadYaw += Off - FMath::Clamp(Off, -Neck, Neck); // no room for two animals side by side
}
void Seat(TMap<int32, FMCEntityRecord>& All, int32 Eid, TSet<int32>& Done) // first what it rides itself, then who rides it
{
	FMCEntityRecord* V = All.Find(Eid); bool bBefore; if (!V || (Done.Add(Eid, &bBefore), bBefore)) return; if (V->Vehicle) Seat(All, V->Vehicle, Done); const FString VT = Short(V->TypeName);
	if (IsHorse(VT)) { const FMCMetaValue* F = V->Metadata.Find(MCKey::AbstractHorse::DATA_ID_FLAGS); FRear& T = Rears.FindOrAdd(Eid); T.Was = T.Now; T.Now = FMath::Clamp(F && (F->IntVal & 32) ? T.Now * 0.6f + 0.45f : T.Now * 0.4f + 0.48f * T.Now * T.Now * T.Now - 0.05f, 0.0f, 1.0f); }
	for (int32 I = 0; I < V->Passengers.Num(); ++I) if (FMCEntityRecord* R = All.Find(V->Passengers[I])) { const FString RT = Short(R->TypeName); R->VehicleWalkPos = V->IsLiving() ? V->WalkPos : -1; R->Pos = V->Pos + SeatOn(*V, VT, RT, I) - HipAt(*R, RT, VT); R->bInterpolating = false; R->RemainingTicks = 0; R->Steps.Empty(); if (IsBoat(VT)) FaceTheBoat(*V, VT, *R, RT); }
}
}

FVector MCRiders_Position(const FMCEntityRecord& Vehicle, const FString& VehicleType, const FMCEntityRecord& Rider, const FString& RiderType, int32 At) { const FString VT = Short(VehicleType), RT = Short(RiderType); return Vehicle.Pos + SeatOn(Vehicle, VT, RT, At) - HipAt(Rider, RT, VT); }
void MCRiders_Tick(TMap<int32, FMCEntityRecord>& Entities) { TArray<int32> Ridden; for (const auto& E : Entities) if (E.Value.Passengers.Num()) Ridden.Add(E.Key); TSet<int32> Done; for (const int32 Eid : Ridden) Seat(Entities, Eid, Done); for (auto It = Rears.CreateIterator(); It; ++It) if (!Entities.Contains(It.Key())) It.RemoveCurrent(); }
FVector MCRiders_NameTag(const FString& Type, const FMCEntityRecord& R)
{
	const FString T = Short(Type); const bool bAlive = R.IsLiving(), bBaby = bAlive && MCEntity_IsBaby(R, T); const FMCBabyDims* Own = bBaby ? MCBabyDims_Find(T) : nullptr; const double High = Own ? Own->NameTagY : (T == TEXT("sniffer") ? 2.05 : Grown(T).Y) * (bBaby ? MCBabyDims_AgeScale(T) : 1); return FVector(0, High * (bAlive ? R.Scale() : 1), 0);
}
