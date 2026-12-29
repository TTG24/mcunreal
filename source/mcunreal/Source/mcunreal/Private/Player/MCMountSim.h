// The animal the player rides and steers. Every kind goes its own way: horses rear and jump, camels dash and sit, pigs and striders follow a stick, happy ghasts fly, nautiluses dive.
#pragma once
#include "CoreMinimal.h"
#include "Entity/MCEntityStore.h"
#include "Player/MCBody.h"

struct FMCMountSim
{
	FVector Pos = FVector::ZeroVector, PrevPos = FVector::ZeroVector, Delta = FVector::ZeroVector; float YRot = 0, XRot = 0, PrevYRot = 0; bool bOnGround = false;
	int64 GameTime = 0; bool bRiderSprint = false; // set these before every Tick
	int32 FiredJump = -1;                              // 0 to 100 in the tick in which the rider let go of a loaded jump
	static bool Drives(const FString& Type, const FMCEntityRecord& R, const FMCEntityRecord& Rider); // whether this rider steers it
	void Start(const FString& Type, const FMCEntityRecord& R);
	void Tick(const FMCPhysWorld& W, const FMCEntityRecord& R, float Left, float Ahead, bool bJump, float RiderYaw, float RiderPitch);
	bool CanSprint() const { return Kind == EKind::Camel; }
	bool Jumpable() const;                                 // a jump can be loaded now
	int32 Cooldown() const { return Rests; }
	float RidingScale() const { return Loaded; }          // how far the jump is loaded, 0 to 1
private:
	enum class EKind : uint8 { Horse, Camel, Pig, Strider, Ghast, Nautilus }; static EKind KindOf(const FString& Type);
	template <typename V> struct TTold { V Is{}, Told{}; bool Hear(V New) { if (New == Told) return false; Is = Told = New; return true; } }; // the server's word counts only when it changes
	EKind Kind = EKind::Horse; FMCMover Body; FMCMotionFluid Water, Lava; float Walks = 0, Jumps = 0, Flies = 0, Speed = 0; bool bSaddled = false, bDead = false; // Walks, Jumps, Flies: as the server says it can
	TTold<int32> Flags, Boost; TTold<bool> Dash; TTold<int64> Posed; int32 Boosts = -1, Rests = 0, Rears = 0; bool bSlow = false, bHeardDash = false, bSlides = false; // Boosts: ticks since a pig or strider was urged on; Rests: until the next dash; Rears: ticks left on its hind legs; bSlides: may move meanwhile
	float Loaded = 0, Leap = 0; int32 Loads = 0; bool bHeld = false; // Leap: a jump to do as soon as it can, Loads: ticks the key has been held
	void Hear(const FMCEntityRecord& R); bool Rearing() const { return (Flags.Is & 32) != 0; } bool Unwilling() const; void Load(bool bJump); FVector Wish(float Left, float Ahead, bool bJump, float Pitch) const; float Pace() const; void Turn(float Ahead, float Yaw, float Pitch); void Jump(const FMCPhysWorld& W, const FVector& Want, float Yaw, float Pitch);
	void Travel(const FMCPhysWorld& W, FVector Want); void Swim(const FMCPhysWorld& W, const FVector& Want); void Go(const FMCPhysWorld& W) { Body.bStands = bOnGround; Body.Go(W, Pos, Delta); bOnGround = Body.bStands; } bool Climbs(const FMCPhysWorld& W) const { return (Kind == EKind::Pig || Kind == EKind::Strider || Kind == EKind::Nautilus) && MCBody::Climbable(W, Pos); }
};
