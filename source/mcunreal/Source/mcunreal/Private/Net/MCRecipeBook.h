// The recipes the player knows, as the server tells them.
#pragma once
#include "CoreMinimal.h"
#include "Gui/MCToasts.h"
#include "Net/MCBuffer.h"

using FMCStackPair = TPair<int32, int32>; // an item and how many
struct FMCChoice // what may lie in one place: some items, or all of a tag
{
	struct FPart { int32 Item = -1, Count = 1; FString Tag; }; TArray<FPart> Parts; TArray<FMCStackPair> Stacks() const; int32 First() const { const TArray<FMCStackPair> S = Stacks(); return S.Num() ? S[0].Key : -1; }
};
struct FMCRecipe
{
	enum EKind { Loose, Shaped, Oven, Cutter, Smithing }; int32 Id = -1, Kind = -1, Tab = -1, Group = -1, W = 0, H = 0; TArray<FMCChoice> Needs, Costs; FMCChoice Fuel, Result, Station; // Needs: as they lie in the grid; Costs: what it takes, none if the server did not say
	bool Fits(int32 GridW, int32 GridH) const { return !GridW ? Kind == Oven : Kind == Shaped ? W <= GridW && H <= GridH : Kind == Loose && Needs.Num() <= GridW * GridH; } // GridW 0: a furnace
	int32 Place(int32 I, int32 GridW, int32 GridH) const; // where the I-th of Needs lies in a grid
};
struct FMCRecipeBook
{
	using FRegistries = TMap<FString, TArray<TPair<FString, FNbtTag>>>; struct FGroup { int32 Tab; TArray<int32> Ids; }; struct FSetting { bool bOpen = false, bOnlyDoable = false; }; // a group: recipes behind one button; a setting for each of crafting table, furnace, blast furnace, smoker
	static void ReadAdd(FMCReader& R, const FRegistries* Regs); static void ReadRemove(FMCReader& R); static void ReadSettings(FMCReader& R); static void ReadGhost(FMCReader& R, const FRegistries* Regs);
	static const TArray<FMCRecipe>& All(); static const FMCRecipe* Find(int32 Id); static const FMCRecipe* Ghost(int32 ContainerId); static const TArray<FGroup>& Groups(); static int32 Version(); // Version: goes up with every change
	static FSetting Setting(int32 Book); static void Set(int32 Book, FSetting S); static bool IsNew(int32 Id); static void Seen(int32 Id); static void TakeToasts(TArray<FMCToast>& Out);
};
