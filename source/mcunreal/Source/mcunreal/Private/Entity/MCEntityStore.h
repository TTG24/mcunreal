// All creatures and things the server has told about: where they are, what they wear, what else is known, and how they glide from place to place.
#pragma once
#include "CoreMinimal.h"
#include "Gui/MCGuiOps.h"
#include "Math/RandomStream.h"
#include "Net/MCBuffer.h"
#include "Net/MCProtocol.h"

struct FMCFireworkExplosion; struct FMCMoteSpec; struct FMCPackComps; using FMCRegistries = TMap<FString, TArray<TPair<FString, FNbtTag>>>; // the lists of the server, in the order of its numbers

struct FMCEquipItem // a stack that somebody wears, holds or shows
{
	int32 ItemId = -1, Count = 0, Damage = 0, MapId = -1, Dye = -1, PotionColor = -1, BaseColor = -1; uint8 Charged = 0; bool bFoil = false, bHasPotion = false; FString CustomName, TrimMaterial, TrimPattern; TArray<TPair<FString, int32>> BannerPatterns; TArray<int32> FireworkExplosion;
	TSharedPtr<TArray<FMCFireworkExplosion>> Fireworks; TSharedPtr<FMCPackComps> Pack; bool IsEmpty() const { return Count <= 0 || ItemId <= 0; } // World/MCPackItems.h
};
bool MC_ReadItemPatch(FMCReader& R, const FMCRegistries* Regs, FMCEquipItem* Out); // what makes a stack another one than usual; Out null: only goes past it

struct FMCMetaValue // one of the numbered values of a creature. Most are a number; what few have lies outside
{
	int32 SerializerId = 0, IntVal = 0; int64 LongVal = 0; TArray<float, TFixedAllocator<4>> Floats; TArray<int32, TFixedAllocator<3>> IntArr; FString Str; // SerializerId: the kind
	TSharedPtr<FMCEquipItem> Item; TSharedPtr<FMCRichText> Rich; TSharedPtr<struct FMCProfile> Profile; TSharedPtr<TArray<FMCMoteSpec>> Particles; const FMCEquipItem* Stack() const { return Item && Item->Count > 0 ? Item.Get() : nullptr; }
};

struct FMCEntityStep { FVector Pos = FVector::ZeroVector, Move = FVector::ZeroVector; float Yaw = 0, Pitch = 0, Weight = 0; }; // a piece of a way: where it ends, and how much of the time it takes. Move: how fast a cart is there
struct FMCWay // on the way from place to place
{
	TArray<FMCEntityStep> Way; FMCEntityStep At, Goal; float Ticks = 0, Weight = 0; bool Goes() const { return Ticks > 0; } void Stop() { Way.Reset(); Ticks = Weight = 0; } // At: where it is; Ticks, Weight: what is left of the way
	void Shift(const FVector& By) { At.Pos += By; Goal.Pos += By; for (FMCEntityStep& S : Way) S.Pos += By; }
};
struct FMCCartWay { TArray<FMCEntityStep> Now, Next; FMCEntityStep From; double Weight = 0; int32 Left = 0; }; // the exact way of a cart along the rails, some ticks of it at once
struct FMCIllusions // the four doubles of an illusioner: they rush to new places
{
	static constexpr float Long = 3; int32 Ticks = 0; FVector Offsets[2][4] = {}; FVector At(int32 I, float Partial) const { const FVector &Old = Offsets[0][I], &New = Offsets[1][I]; return Ticks > 0 ? FMath::Lerp(New, Old, FMath::Pow((Ticks - Partial) / Long, 0.25)) : New; }
};

struct FMCEntityRecord
{
	enum EIs : uint8 { Told = 1, Player = 2, Cart = 4, Boat = 8, Strider = 16, Touch = 32 }; // what its type says, asked many times in every tick. Touch: a thing without a body that only takes clicks
	bool Is(EIs What) const { if (!Kind) Kind = Sort(TypeName); return (Kind & What) != 0; } static uint8 Sort(const FString& Type);

	int32 Eid = 0, TypeNetId = 0, ObjectData = 0; FGuid Uuid; FString TypeName; const struct FMCModCreature* Mod = nullptr; // Mod: a creature of a mod, TypeName is its relative then; ObjectData: whose it is, which block, which side
	FVector Pos = FVector::ZeroVector, Delta = FVector::ZeroVector, DeltaBase = FVector::ZeroVector, PosO = FVector::ZeroVector; float Yaw = 0, Pitch = 0, HeadYaw = 0, YawO = 0, PitchO = 0, HeadYawO = 0; bool bOnGround = false, bHasOld = false; double AccelerationPower = 0.1; // Delta: its speed; DeltaBase: the place that the server counts the next steps from; the O ones: a tick ago
	FMCWay Glide; float HeadGoal = 0; int32 HeadTicks = 0;
	FVector GetRenderPos() const { return Glide.Goes() ? Glide.At.Pos : Pos; } float GetRenderYaw() const { return Glide.Goes() ? Glide.At.Yaw : Yaw; } float GetRenderPitch() const { return Glide.Goes() ? Glide.At.Pitch : Pitch; } void MoveOnPath(const FVector& By) { Pos += By; if (Glide.Goes()) Glide.Shift(By); }

	TMap<int32, FMCMetaValue> Metadata; uint32 MetaSerial = 0; mutable uint64 MetaNew = 0; // Serial: goes up with every value; New: which of them nobody has looked at yet
	const FMCMetaValue* Heart() const { const FMCMetaValue* V = Metadata.Find(9); return V && V->Floats.Num() == 1 && !Is(Touch) ? V : nullptr; } bool IsLiving() const { return Heart() != nullptr; } float Health() const { const FMCMetaValue* V = Heart(); return V ? V->Floats[0] : 0; } // the server always sends the health of what lives
	TMap<int32, double> Attr; double AttrOr(int32 Id, double Otherwise) const { const double* V = Attr.Find(Id); return V ? *V : Otherwise; } float Scale() const { return (float)FMath::Clamp(AttrOr(30, 1), 0.0625, 16.0) * (Mod ? ModSize() : 1); } float ModSize() const;
	FMCEquipItem Equip[8]; // main hand, other hand, feet, legs, chest, head, body, saddle
	int32 LeashHolder = 0, Vehicle = 0; TArray<int32> Passengers; float VehicleWalkPos = -1; // 0: nobody; below 0: what it rides does not walk
	int32 SwingSerial = 0, SwingHand = 0, SwingType = 1, SwingTicks = 6, HurtTime = 0, DeathTime = 0; TArray<uint8> Events; // Serial: how often it has swung its arm; Events: short signs of the server that its picture has not seen yet
	struct { int32 AgeTicks = 0; float BobOffset = 0; } Anim; FVector LastAnimPos = FVector::ZeroVector; FRandomStream RandStream; // Anim: how a dropped thing turns and bobs
	mutable float WalkPos = 0, WalkSpeed = 0, BodyYaw = 0; mutable bool bBodyYaw = false; mutable int64 ArmLastHit = 0; mutable TSharedPtr<FMCIllusions> Illusions; // its picture writes these in every tick

private:
	mutable uint8 Kind = 0;
};

class FMCEntityStore
{
public:
	TMap<int32, FMCEntityRecord> Entities; TMap<int32, FMCCartWay> Carts; const FMCRegistries* Registries = nullptr; const FMCWorldPace* TickManager = nullptr; int32 PlayerEid = 0; TArray<int32> PlayerRideChain; bool bDebugLog = false; // all that the player sits on
	FMCEntityRecord* Find(int32 Eid) { return Entities.Find(Eid); } const FMCEntityRecord* Find(int32 Eid) const { return Entities.Find(Eid); } FMCEntityRecord* GetOrAdd(int32 Eid); void Remove(int32 Eid); void Clear() { Entities.Reset(); Carts.Reset(); } bool IsEntityFrozen(const FMCEntityRecord& E) const; FString ResolveRegistryName(const FString& Registry, int32 Id) const; // empty: there is no such

	// ---- MCEntityGlide.cpp
	void SnapTo(FMCEntityRecord& E, const FVector& Pos, float Yaw, float Pitch); void TurnHead(FMCEntityRecord& E, float Yaw) { E.HeadGoal = Yaw; E.HeadTicks = 3; } void TickInterpolation(); // Snap: at once
	void StartInterpolating(FMCEntityRecord& E, const TArray<FMCEntityStep>& Path, const FVector& End, float Yaw, float Pitch, bool bTurns, bool bSteps, bool bAtOnce); // on the way to End. Turns: it turns as well; Steps: along Path; what was left of the way before does not count
	bool CartAt(const FMCEntityRecord& E, float Partial, FMCEntityStep& Out) const; FVector CartOffset(int32 Eid, float Partial) const; // false: this cart has no exact way

	// ---- out of packets
	static float UnpackDegrees(int8 Turn) { return Turn * 1.40625f; } static FVector ReadLpVec3(FMCReader& R); static void ReadVecDelta(FMCReader& R, FMCEntityRecord& E, int32 Count, bool& bAtOnce, TArray<FMCEntityStep>& Path, FVector& End); static void ReadPositionPath(FMCReader& R, TArray<FMCEntityStep>& Path, FVector& End, bool& bAtOnce, bool& bSteps);
	static bool ReadMetadataFrame(FMCReader& R, FMCEntityRecord& E, const FMCRegistries* Regs);
};

struct FMCEntityFluid { bool bInWater = false, bInLava = false, bUnderWater = false; float WaterHeight = 0; double SurfaceY = 0; }; FMCEntityFluid MCEntity_Fluid(const FMCEntityRecord& R); // what it stands in now (MCEntityActor.cpp)
