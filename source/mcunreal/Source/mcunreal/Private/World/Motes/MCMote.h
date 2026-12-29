// Particles ("motes"): small pictures that fly, glow and fade. One plain record per mote, side by side in memory; what a kind of mote does stands in one table entry
// (MCMoteKinds.cpp). Positions are blocks, one step is a game tick (20 a second). Game thread only.
#pragma once
#include "CoreMinimal.h"
#include "Entity/MCModelDraw.h"
#include "Math/RandomStream.h"
#include "Sound/MCSoundEngine.h"
#include "World/MCItemModels.h"
#include "World/Motes/MCFireworkExplosion.h"

struct FMCMoteSpec // which kind, and what the sender says about it
{
	int32 Type = -1;                          // place in the list of kinds, as the server counts them
	uint32 State = 0; int32 ItemId = 0;       // made of this block or item
	int32 Color = -1, ToColor = -1;           // alpha, red, green, blue
	float Scale = 1, Power = 1, Roll = 0, Radius = 0, PopChance = 0, BaseScale = 0; int32 Delay = 0, Duration = 0, WaterBlocks = 0;
	FVector Target = FVector::ZeroVector; int32 TargetEntity = 0; float TargetYOffset = 0;
	FMCMoteSpec() {}
	explicit FMCMoteSpec(const TCHAR* Name);
};

struct FMCMotePicture { enum ESheet : uint8 { Motes, Blocks, Items }; ESheet Sheet = Motes; bool bSoft = false; FVector2f Lo = FVector2f::ZeroVector, Hi = FVector2f::ZeroVector; int32 Frames = 1; float FrameStep = 0; };
using FMCMoteFilm = TArray<const FMCMotePicture*>;

struct FMCMote
{
	const struct FMCMoteKind* Kind = nullptr; const FMCMoteFilm* Film = nullptr; const FMCMotePicture* Picture = nullptr; TSharedPtr<struct FMCMoteMore> More;
	FVector P = FVector::ZeroVector, Was = FVector::ZeroVector, V = FVector::ZeroVector, Home = FVector::ZeroVector; // now, a tick ago, blocks a tick, where it was born
	FVector3f Tint = FVector3f::OneVector; float Alpha = 1, Size = 0.1f, Turn = 0, TurnWas = 0;                          // Size: half an edge
	float Fall = 0, Keep = 0.98f, Box = 0.2f;                                                                             // speed gained downwards a tick, share of the speed that stays, width of the body
	int32 Age = 0, Life = 1; uint32 Id = 0; float A = 0, B = 0, C = 0, D = 0;                                             // A to D: whatever the kind wants to remember
	bool bDead = false, bGrounded = false, bBlocked = false, bLanded = false, bMark = false;
	float T(float Partial = 0) const { return (Age + Partial) / FMath::Max(Life, 1); }                                    // how much of its life is over
};
struct FMCMoteMore { FMCMoteSpec Spec; TArray<FMCFireworkExplosion> Stars; std::unique_ptr<mcm::Model> Model; FVector3f From, To; FVector2f Uv = FVector2f::ZeroVector; int32 Item = 0, Count = 0, Taker = 0; float ItemAge = 0, ItemBob = 0; FVector2D Light; FVector Aim, AimWas; };

struct FMCMoteDraw { FMCModelMesh Mesh[6]; FVector Shift = FVector::ZeroVector, Eye = FVector::ZeroVector; FQuat Face = FQuat::Identity; int64 Time = 0; FMCItemMeshes* Models = nullptr;
	void Quad(const FMCMote& M, const FQuat& Turned, const FVector& At, float Partial); }; // At: relative to the eye

struct FMCMoteBirth { const FMCMoteSpec& Spec; FVector V; };
enum class EMCFilm : uint8 { One, Play, First };                 // one picture by chance, all of them over its life, the first
enum class EMCMoteLook : uint8 { Solid, Soft, AsPicture };       // cut out, see-through, or whatever its picture is
enum class EMCGlow : uint8 { World, Lit, Bright, Brighter, Late, Own }; // light of the place, lit by itself, always bright, brighter with age, only at the very end, FMCMote::D
enum class EMCGrow : uint8 { Steady, Pop, Half, Away, Swell, Fade }; // full size, there at once, down to half, down to nothing, up to full, slowly smaller
enum class EMCMoteGroup : uint8 { Quads, Items, Guardians, Hidden, Num };

struct FMCMoteKind
{
	EMCFilm Film = EMCFilm::One; EMCMoteLook Look = EMCMoteLook::Solid; EMCGlow Glow = EMCGlow::World; EMCGrow Grow = EMCGrow::Steady;
	float Fall = 0, Keep = 0.98f, Rub = 1, Box = 0.2f; // Rub: share of the sideways speed that stays on the ground
	bool bGhost = false, bSpreads = false, bUpright = false; // goes through blocks; runs out sideways where it cannot rise or fall; turns only around the vertical
	void (*Start)(FMCMote&, const FMCMoteBirth&) = nullptr;
	void (*Fly)(FMCMote&) = nullptr;                   // moves in its own way instead of falling and bumping
	void (*Step)(FMCMote&) = nullptr;                  // after every move
	void (*Paint)(FMCMote&, float Partial) = nullptr;  // before every picture
	void (*Draw)(const FMCMote&, FMCMoteDraw&, float Partial) = nullptr;
	EMCMoteGroup Group = EMCMoteGroup::Quads; int32 Most = 0; // Most: never more of them at once (0: no limit)
	const struct FMCDrip* Drip = nullptr;
};
const FMCMoteKind* MCMote_Kind(const FString& Name); // null: no such kind

namespace MCMoteWorld // what a mote can ask about the world
{
	uint32 State(const FVector& P); bool IsAir(uint32 State); bool IsAir(const FVector& P); bool Is(uint32 State, const TCHAR* Name);
	int32 Fluid(const FVector& P); bool FluidSource(const FVector& P); float FluidTop(const FVector& P); // 0 none, 1 water, 2 lava; its height in the block
	double SolidTop(const FVector& P);          // top of the solid part of the block in the column of P, -1 when there is none
	int32 Light(const FVector& P);              // block light in bits 0-7, sky light in bits 16-23, both times 16
	FVector Bump(const FVector& P, float Width, const FVector& Way); // how far a body gets
	bool Entity(int32 Id, FVector& P); bool Player(const FVector& P, double Within, FVector& At, FVector& Speed);
	bool Crumbles(uint32 State), Unseen(uint32 State), Piston(uint32 State); // gives crumbs; is not drawn; is a moving piston
	int32 BlockTint(uint32 State, const FVector& P); int32 DustTint(uint32 State, const FVector& P);
	const FMCMotePicture* Picture(uint32 State); const FMCMotePicture* ItemPicture(int32 ItemId);
	void Sound(const FVector& P, const TCHAR* Name, EMCSoundSource Source, float Volume, float Pitch = 1, bool bLate = false);
}

namespace MCDice // chance, for everything that only has to look alive
{
	FRandomStream& Stream(); inline float Unit() { return Stream().FRand(); } inline float Range(float A, float B) { return A + (B - A) * Unit(); } inline int32 Int(int32 A, int32 B) { return Stream().RandRange(A, B); } // both ends
	inline bool Coin() { return Unit() < 0.5f; } inline float Swing(float S) { return Range(-S, S); } inline float Peak(float S) { return (Unit() - Unit()) * S; } inline FVector Swing3(float S) { return FVector(Swing(S), Swing(S), Swing(S)); } // Peak: mostly near 0
	float Bell(); // mean 0, spread 1
}
