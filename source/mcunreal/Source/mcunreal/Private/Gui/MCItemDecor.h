// What is drawn over an item in a slot: its number, the bar of wear, the shade while it rests.
#pragma once

#include "CoreMinimal.h"
#include "Gui/MCGuiOps.h"
#include "Gui/MCHudState.h"
#include "Net/MCBuffer.h"

int32 MCArgbColor(int32 A, int32 R, int32 G, int32 B);
int32 MCArgbColorFromFloat(float A, float R, float G, float B);
inline int32 MCArgbOpaque(int32 Color) { return Color | (int32)0xFF000000; }

int32 MCItemBarColor(int32 Damage, int32 MaxDamage);
int32 MCItemBarWidth(int32 Damage, int32 MaxDamage);
inline bool MCItemBarVisible(int32 Damage, int32 MaxDamage) { return MaxDamage > 0 && Damage > 0; }

int32 MCItemBundleBarWidth(int32 Num, int32 Den);
int32 MCItemBundleBarColor(int32 Num, int32 Den);

void MCItemBundleAddFraction(int64& AN, int64& AD, int64 BN, int64 BD);
void MCItemBundleEntryWeight(const FMCHudState::FMCBundleSlotEntry& E, int64& Num, int64& Den);

inline FString MCItemCooldownGroup(const FString& RegistryName, const FString& ComponentGroup) { return ComponentGroup.IsEmpty() ? RegistryName : ComponentGroup; }
FString MCItemCooldownPatchGroup(const TArray<uint8>& Patch);

struct FMCItemCooldowns
{
	struct FInstance { FString Group; int32 StartTime = 0; int32 EndTime = 0; };
	TArray<FInstance> Cooldowns;
	int32 TickCount = 0;

	void Read(FMCReader& R);
	void Tick();
	float Percent(const FString& Group, float Partial) const;
	void Reset() { Cooldowns.Empty(); TickCount = 0; }        // no vanilla equivalent; clears state
	void AddCooldown(const FString& Group, int32 Time);
	void RemoveCooldown(const FString& Group);
	FInstance* Find(const FString& Group) { for (FMCItemCooldowns::FInstance& I : Cooldowns) if (I.Group == Group) return &I; return nullptr; }
	const FInstance* Find(const FString& Group) const { return const_cast<FMCItemCooldowns*>(this)->Find(Group); }
};

struct FMCItemPop
{
	int32 PopTime = 0;
	bool bActive = false;
	float Squeeze = 1.0f;
	float ScaleX = 1.0f, ScaleY = 1.0f;
	double PivotX = 0, PivotY = 0;

	void Update(int32 X, int32 Y, float PartialTick)
	{
		const float Pop = (float)PopTime - PartialTick;
		bActive = Pop > 0.0f;
		if (bActive)
		{
			Squeeze = 1.0f + Pop / 5.0f;
			ScaleX = 1.0f / Squeeze;
			ScaleY = (Squeeze + 1.0f) / 2.0f;
			PivotX = X + 8;
			PivotY = Y + 12;
		}
		else { Squeeze = 1.0f; ScaleX = 1.0f; ScaleY = 1.0f; }
	}

	// Sets the list pose so final = (OX, OY) + Scale * (x, y) matches translate(P) scale(sx, sy) translate(-P): O = P - s * P.
	// FMCGuiList carries one Scale, so ScaleX is stored there; OY folds in ScaleY.
	void Apply(FMCGuiList& L) const
	{
		if (!bActive) return;
		L.Pivot(PivotX, PivotY, ScaleX, ScaleY);
	}
	void Restore(FMCGuiList& L) const { L.Restore(); }
};

extern float GScrTickAcc;
extern float GScrPartial;

void MCItemDecor_Draw(FMCGuiList& L, int32 X, int32 Y, int32 Count, int32 Damage, int32 MaxDamage, float CooldownPercent, const FString& CountText = FString(), int32 BundleNum = 0, int32 BundleDen = 0);