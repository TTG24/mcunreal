// Small helpers for what the client remembers about a creature from tick to tick.
#pragma once
#include "CoreMinimal.h"
#include "Entity/MCEntityStore.h"
#include "Entity/MCModelRuntime.h"

struct FMCSlide // a value and what it was a tick ago
{
	float Now = 0, Was = 0;
	void To(float V) { Was = Now; Now = V; }
	void By(float D, float Lo = 0, float Hi = 1) { To(FMath::Clamp(Now + D, Lo, Hi)); }
	void Toward(float Goal, float Share, float Push) { To(FMath::Clamp(FMath::Lerp(Now, Goal, Share) + Push, 0.0f, 1.0f)); } // quickly at first, and all the way
	float At(float T) const { return Was + (Now - Was) * T; }
};
template <int32 N> struct TMCMoves // movements of which only one plays at a time
{
	mcm::AnimClock Clock[N]; int32 On = -1;
	void Play(int32 I, int32 Tick) { if (I == On) return; if (On >= 0) Clock[On].bOn = false; On = I; if (I >= 0) Clock[I] = { Tick, true }; }
};
inline void MCMob_Run(mcm::AnimClock& C, bool bOn, int32 Tick) { if (bOn && !C.bOn) C = { Tick, true }; else if (!bOn) C.bOn = false; }
inline int32 MCMob_Int(const FMCEntityRecord& R, int32 Key, int32 Otherwise = 0) { const FMCMetaValue* V = R.Metadata.Find(Key); return V ? V->IntVal : Otherwise; }
inline int64 MCMob_Long(const FMCEntityRecord& R, int32 Key) { const FMCMetaValue* V = R.Metadata.Find(Key); return V ? V->LongVal : 0; }

// What a kind of creature remembers from tick to tick, and what of it shows when it is drawn. MCMobState_Make gives the one for a type, null when there is nothing to remember.
struct FMCMobState
{
	virtual ~FMCMobState() {}
	virtual void Tick(const FMCEntityRecord& R, const FString& Type, bool bOnGround, const FVector& Moved, float WalkSpeed) = 0;
	virtual void Extract(const FString& Type, float Partial, float Age, mcm::RenderState& S) const = 0;
	virtual bool Stands() const { return false; }                          // its legs do not walk now: a camel that dashes, a frog in its jump
	virtual bool Holds(const FMCEntityRecord&) const { return false; }     // it must not turn: a creaking that is looked at
	virtual bool Shift(double Scale, FVector& Out) const { return false; } // drawn away from where it is: a shulker right after it jumped
};
TUniquePtr<FMCMobState> MCMobState_Make(const FString& Type);
