// Items that turn in the air: piles on the ground, what a vault shows, what an ominous spawner is about to drop.
#pragma once
#include "CoreMinimal.h"
#include "World/MCItemModels.h"

struct FNbtTag;
struct FMCVisualCtx;

void MCItem_Pile(int32 ItemId, int32 Damage, int32 Count, const FBox& Box, FMCPose P, const FVector2D& Light, FMCItemMeshes& Out, const FMCItemTints* Tint = nullptr); // one to five of them, always lying the same way; Box: how large one is

struct FMCVaultClient { float Turn = 0, TurnWas = 0; };
void MCVault_Tick(FMCVaultClient& C);
void MCVault_Emit(const FMCVaultClient& C, const FNbtTag& Data, float Partial, const FVector2D& Light, FMCItemMeshes& Out);
void MCOminousSpawner_Emit(const FMCVisualCtx& Ctx, FMCItemMeshes& Out);
