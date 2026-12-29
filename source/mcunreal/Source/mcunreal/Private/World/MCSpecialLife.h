// MCSpecialLife.h: how special blocks move by themselves, tick by tick.
#pragma once
#include "CoreMinimal.h"
#include "World/MCSpecialBlocks.h"
#include "World/MCSpinningMob.h"
#include "World/MCVaultItem.h"

struct FMCBlockLife
{
	struct FNow { FVector Player; const UMCWorldManager* World; const FNbtTag* Data; int64 Time; };
	FIntVector At = FIntVector::ZeroValue; EMCSpecial Kind = EMCSpecial::None; uint32 State = 0; virtual ~FMCBlockLife() = default;
	virtual void Event(int32 Value) {} virtual void Tick(const FNow& Now) {} virtual bool Moves() const { return true; }
};
struct FMCLidLife final : FMCBlockLife // chests and shulker boxes
{
	bool bOpen = false; float Is = 0, Was = 0; virtual void Event(int32 Value) override { bOpen = Value > 0; } virtual void Tick(const FNow&) override { Was = Is; Is = FMath::Clamp(Is + (bOpen ? 0.1f : -0.1f), 0.0f, 1.0f); }
	virtual bool Moves() const override { return Is != Was || bOpen != (Is > 0); } float Open(float Partial) const { return FMath::Lerp(Was, Is, Partial); }
};
struct FMCBellLife final : FMCBlockLife
{
	int32 Swings = -1, Side = 0, Hum = 0; bool bHums = false; int64 Listened = 0; TArray<int32> Near; // Near: who was close when it was rung; it hums when raiders are among them
	virtual void Event(int32 Value) override; virtual void Tick(const FNow& Now) override; virtual bool Moves() const override { return Swings >= 0; }
};
struct FMCPotLife final : FMCBlockLife // it rocks when something is put in, and shakes when that fails
{
	int32 Way = -1; int64 Since = 0; virtual void Event(int32 Value) override; virtual void Tick(const FNow& Now) override { if (Way >= 0 && Now.Time - Since > Lasts()) Way = -1; } virtual bool Moves() const override { return Way >= 0; } int32 Lasts() const { return Way == 0 ? 7 : 10; }
};
struct FMCBookLife final : FMCBlockLife // the book over an enchanting table
{
	float Turn = 0, TurnWas = 0, Aim = 0, Open = 0, OpenWas = 0, Page = 0, PageWas = 0, PageAim = 0, PageSpeed = 0; int32 Age = 0; virtual void Tick(const FNow& Now) override;
};
struct FMCConduitLife final : FMCBlockLife { int32 Age = 0, Frame = 0; float Turn = 0; bool bActive = false; virtual void Tick(const FNow& Now) override; virtual bool Moves() const override { return bActive; } }; // Frame: how many blocks its frame has
struct FMCCageLife final : FMCBlockLife { FMCSpinningMobSpin Spin; virtual void Tick(const FNow& Now) override; };
struct FMCVaultLife final : FMCBlockLife { FMCVaultClient Item; virtual void Tick(const FNow&) override { MCVault_Tick(Item); } };
struct FMCHeadLife final : FMCBlockLife { int32 Age = 0; virtual void Tick(const FNow&) override { ++Age; } }; // of dragons and piglins, while it has power

TUniquePtr<FMCBlockLife> MCBlockLife_New(EMCSpecial Kind); // null: this kind never moves
