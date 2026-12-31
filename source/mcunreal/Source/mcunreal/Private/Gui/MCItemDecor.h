// What is drawn over an item in a slot: how many, how worn, how full, how long it must rest; and how it jumps when it arrives.
#pragma once
#include "CoreMinimal.h"
#include "Gui/MCGuiOps.h"
#include "Gui/MCHudState.h"
#include "Net/MCBuffer.h"

inline int32 MCArgbOpaque(int32 Color) { return Color | (int32)0xFF000000; } int32 MCArgbColor(int32 A, int32 R, int32 G, int32 B); int32 MCArgbColorFromFloat(float A, float R, float G, float B);
void MCItemDecor_Draw(FMCGuiList& L, int32 X, int32 Y, int32 Count, int32 Damage, int32 MaxDamage, float CooldownPercent, const FString& CountText = FString(), int32 BundleNum = 0, int32 BundleDen = 0); // Bundle: how full it is, as a fraction
inline bool MCItemBarVisible(int32 Damage, int32 Most) { return Damage > 0 && Most > 0; } int32 MCItemBarWidth(int32 Damage, int32 Most); int32 MCItemBarColor(int32 Damage, int32 Most); int32 MCItemBundleBarWidth(int32 Num, int32 Den); int32 MCItemBundleBarColor(int32 Num, int32 Den);
void MCItemBundleAddFraction(int64& Num, int64& Den, int64 AndNum, int64 AndDen); void MCItemBundleEntryWeight(const FMCHudState::FMCBundleSlotEntry& E, int64& Num, int64& Den);

inline FString MCItemCooldownGroup(const FString& Item, const FString& Group) { return Group.Len() ? Group : Item; } FString MCItemCooldownPatchGroup(const TArray<uint8>& Patch); // things that rest together
struct FMCItemCooldowns
{
	struct FInstance { FString Group; int32 StartTime = 0, EndTime = 0; }; TArray<FInstance> Cooldowns; int32 TickCount = 0; void Read(FMCReader& R); void Tick(); void Reset() { *this = {}; } float Percent(const FString& Group, float Partial) const; void AddCooldown(const FString& Group, int32 Time); void RemoveCooldown(const FString& Group);
	const FInstance* Find(const FString& Group) const { return Cooldowns.FindByPredicate([&Group](const FInstance& I) { return I.Group == Group; }); }
};
struct FMCItemPop // a new item is tall and thin for a moment
{
	int32 PopTime = 0; bool bActive = false; float ScaleX = 1, ScaleY = 1; double PivotX = 0, PivotY = 0;
	void Update(int32 X, int32 Y, float Partial) { const float Left = PopTime - Partial, By = Left > 0 ? Left / 5 : 0; bActive = Left > 0; ScaleX = 1 / (1 + By); ScaleY = 1 + By / 2; PivotX = X + 8; PivotY = Y + 12; } void Apply(FMCGuiList& L) const { if (bActive) L.Pivot(PivotX, PivotY, ScaleX, ScaleY); } void Restore(FMCGuiList& L) const { L.Restore(); }
};
extern float GScrTickAcc, GScrPartial;
