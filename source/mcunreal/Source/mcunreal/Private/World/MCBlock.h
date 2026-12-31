// MCBlock.h: a block by the number of its state: what it is called, which family it belongs to, what it is set to, and what one can do with its sides. Two bytes for each state hold what is asked all the time.
#pragma once

#include "CoreMinimal.h"
#include "Net/MCTagStore.h"
#include "Player/MCPhysics.h"

namespace MCBlk
{
// ---- ways ----

enum : int32 { Down, Up, North, South, West, East };
inline const FIntVector Step[6] = { { 0, -1, 0 }, { 0, 1, 0 }, { 0, 0, -1 }, { 0, 0, 1 }, { -1, 0, 0 }, { 1, 0, 0 } };
inline const TCHAR* const Named[6] = { TEXT("down"), TEXT("up"), TEXT("north"), TEXT("south"), TEXT("west"), TEXT("east") };
inline const int32 Round[4] = { North, East, South, West };
inline int32 Back(int32 D) { return D ^ 1; }
inline int32 Line(int32 D) { return D >> 1; } // 0 up and down, 1 north and south, 2 west and east
inline int32 Turn(int32 D, int32 Quarters) { static const int32 At[6] = { 0, 0, 0, 2, 3, 1 }; return Round[(At[D] + Quarters) & 3]; }
inline int32 RightOf(int32 D) { return Turn(D, 1); }
inline int32 LeftOf(int32 D) { return Turn(D, 3); }
inline int32 WayOf(float Yaw) { return Turn(South, FMath::FloorToInt32(Yaw / 90 + 0.5f)); }
inline int32 Sixteenth(float Yaw) { return FMath::FloorToInt32(Yaw / 22.5f + 0.5f) & 15; }

// ---- blocks ----

enum class EF : uint8 { None, Bed, Bamboo, BambooShoot, Banner, Bars, Bell, BigLeaf, Bud, Cactus, Cake, Campfire, Candle, Carpet, Chest, ChorusFlower, ChorusPlant, Cocoa, CopperChest, CoralFan, Crafter, Diode, Door, EndRod, Eggs, Fence, Fire, FruitStem, Fungus, Gate, Ground, Hanging, HangingWall,
	Head, HeadWall, Heart, Hook, Jigsaw, Jukebox, Ladder, Lantern, Leaves, LeafStem, Lever, Lichen, Moss, MossCarpet, Mushroom, Note, Petals, Pickle, Pitcher, Plant, PlantTall, Plate, Post, Powder, Powered, Propagule, Rail, Reed, Roots, Scaffold, SeaGrass, Shelf, Shoot, ShootBody, Sign, Slab, SmallLeaf, Snow, Snowy, Spike, Spore, Stairs, Sulfur, Thread, Torch, Trapdoor, Vine, Wall, WaterLeaf, Wire };
enum class ETurn : uint8 { None, Ahead, Back, Side, Look, LookBack, Face, FaceBack }; // what "facing" becomes: where the player goes or comes from, what they look at, which side was clicked
enum : uint8 { NeverCarries = 1, Carries = 2, GivesPower = 4, Loose = 8, Heavy = 16, Frail = 32 }; // Loose: fences do not join it; Heavy and Frail: signs hang on it or do not, whatever its shape

extern const TCHAR* const Sounds[]; // what a note block plays, by FKind::Sound
struct FSetting { FString Name; uint32 Stride = 1; TArray<FString> Values; };
struct FKind { FString Name, Ground; uint32 First = 0, Num = 0, Fresh = 0; EF Family = EF::None; ETurn Turns = ETurn::None; uint8 Flags = 0, Sound = 0; TArray<FSetting> Keys; }; // Ground: the tag of what it grows on; Fresh: its usual state

enum EFact : uint16 { FullDown = 1, MiddleOver = 64, MiddleUnder = 128, Rim = 256, Filled = 512, TopTouch = 1024, Massive = 2048, IsAir = 4096 }; // the lowest six bits: which sides are full; Middle: something thin holds on it or under it; Rim: rails lie on it; Massive: what signs and frames hang on

struct FKinds
{
	TArray<FKind> All; TArray<uint16> Of, Facts; TMap<FString, int32> ByName; // Of and Facts: by the number of the state
	FKinds(); static const FKinds& Get(); const FKind& At(int32 Nr) const { static const FKind None; return All.IsValidIndex(Nr) ? All[Nr] : None; }
	void Find(const TCHAR* Names, TFunctionRef<void(int32 Nr)> Do) const; // "stone *_slab dead_*"; an end does not count for flower pots
private:
	void Weigh();
};

// ---- shapes ----
using FBoxes = TArray<FBox3d, TInlineAllocator<16>>; void BoxesOf(const FMCVoxelShape& V, const FVector& At, FBoxes& Out); FBox3d BoundsOf(const FMCVoxelShape& V);
bool Covered(const FBox3d& Room, TConstArrayView<FBox3d> By); // nothing of the room is left free
bool Covers(const FMCVoxelShape& V, int32 Side, const FBox2d& R); // the shape has no gap within the rectangle on that side
bool Tagged(int32 Nr, const TCHAR* Tag); // the block belongs to the group

struct FB // a block as it stands
{
	uint32 Id = 0;
	bool operator==(FB O) const { return Id == O.Id; } bool operator!=(FB O) const { return Id != O.Id; }
	static FB None() { return { MAX_uint32 }; } explicit operator bool() const { return Id != MAX_uint32; }
	static FB New(const FString& Name) { const FKinds& K = FKinds::Get(); const int32* I = K.ByName.Find(Name); return I ? FB{ K.All[*I].Fresh } : FB(); }

	int32 Nr() const { const auto& Of = FKinds::Get().Of; return Of.IsValidIndex((int32)Id) ? Of[Id] : 0; } const FKind& Kind() const { return FKinds::Get().At(Nr()); } const FString& Name() const { return Kind().Name; }
	bool Same(FB O) const { return Nr() == O.Nr(); } bool Is(const TCHAR* N) const { return Name() == N; } bool Is(EF F) const { return Kind().Family == F; } bool Tag(const TCHAR* T) const { return Tagged(Nr(), T); } bool Tag(const FString& T) const { return Tagged(Nr(), *T); }
	const FSetting* Key(const TCHAR* K) const { return Kind().Keys.FindByPredicate([K](const FSetting& Q) { return Q.Name == K; }); } int32 Index(const FSetting& K) const { return (int32)((Id - Kind().First) / K.Stride) % K.Values.Num(); }
	const FString& Get(const TCHAR* K) const { static const FString Nothing; const FSetting* Q = Key(K); return Q ? Q->Values[Index(*Q)] : Nothing; } bool On(const TCHAR* K) const { return Get(K) == TEXT("true"); } int32 Num(const TCHAR* K) const { return FCString::Atoi(*Get(K)); }
	bool Says(const TCHAR* K, const TCHAR* V) const { return Get(K) == V; }
	FB With(const TCHAR* K, const FString& V) const { const FSetting* Q = Key(K); const int32 I = Q ? Q->Values.Find(V) : INDEX_NONE; return I < 0 ? *this : FB{ Id + (I - Index(*Q)) * (int32)Q->Stride }; } // without the key or the value nothing changes
	FB With(const TCHAR* K, const TCHAR* V) const { return With(K, FString(V)); } FB With(const TCHAR* K, bool b) const { return With(K, b ? TEXT("true") : TEXT("false")); } FB With(const TCHAR* K, int32 N) const { return With(K, FString::FromInt(N)); }
	FB Like(FB O) const { FB R = *this; for (const FSetting& K : O.Kind().Keys) R = R.With(*K.Name, K.Values[O.Index(K)]); return R; }
	int32 Way() const { const FString& V = Get(TEXT("facing")); for (int32 D = 0; D < 6; ++D) if (V == Named[D]) return D; return -1; } FB Facing(int32 D) const { return With(TEXT("facing"), Named[D]); }

	const FMCPhysState& Body() const { return FMCPhysicsData::Get().State(Id); } const FMCVoxelShape& Shape() const { return FMCPhysicsData::Get().Shape(Body().Collision); }
	bool Has(uint16 Fact) const { const auto& F = FKinds::Get().Facts; return F.IsValidIndex((int32)Id) && (F[Id] & Fact); }
	bool Air() const { return Has(IsAir); } bool Solid() const { return Has(Massive); } bool Fills() const { return Has(Filled); } bool FullSide(int32 Side) const { return Has((uint16)(FullDown << Side)); } bool Firm(int32 Side) const { return Body().Sturdy(Side); }
	bool HoldsThin(int32 Side) const { return Has(Side ? MiddleOver : MiddleUnder); } bool HoldsRail() const { return Has(Rim); } bool TopTouched() const { return Has(TopTouch); } bool GivesWay() const; bool Burns() const;
	bool Water() const { return Body().Fluid == 1; } bool Fluid() const { return Body().Fluid != 0; } bool Source() const { return Fluid() && Body().Amount == 8 && !Body().Falling; } bool FullWater() const { return Water() && Body().Amount == 8; }
	bool FluidTag(const FString& T) const { return Fluid() && GMCTags.Has(TEXT("minecraft:fluid"), TEXT("minecraft:") + T, Body().Fluid); }
	bool CarriesPower() const { const uint8 F = Kind().Flags; return !(F & NeverCarries) && (F & Carries || Fills()); }

	bool TwoHigh() const { return Is(EF::Door) || Is(EF::SmallLeaf) || (Is(EF::PlantTall) && !Is(TEXT("pitcher_plant"))); }
};
}
