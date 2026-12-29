// Q93: vault display item and ominous item spawner. VaultRenderer.java (c264/net/minecraft/client/renderer/blockentity),
// VaultClientData / VaultSharedData (m264/net/minecraft/world/level/block/entity/vault), ItemClusterRenderState.java,
// ItemEntityRenderer.submitMultipleFromCount (:56-108) / renderMultipleFromCount (:110-152) and OminousItemSpawnerRenderer.java.
// The vault's Client.tick particle and idle-sound halves already run in MCAmbientParticles.cpp:419-434.
#pragma once

#include "CoreMinimal.h"
#include "World/MCItemModels.h"

struct FNbtTag;
struct FMCVisualCtx;

// VaultClientData.java:7-8: currentSpin and previousSpin start at 0.
struct FMCVaultClient
{
	float CurrentSpin = 0.0f, PreviousSpin = 0.0f;
};

// One client tick of the spin state: VaultBlockEntity.Client.tick (:109-119) calls clientData.updateDisplayItemSpin()
// (:112) unconditionally. Data (the block entity NBT) is only read by the particle/sound halves, which are emitted
// in MCAmbientParticles.cpp:419-434 and not repeated here.
void MCVault_Tick(FMCVaultClient& C, const FNbtTag& Data);

// VaultRenderer.extractRenderState (:42-50) + submit (:53-60): shared_data.display_item drawn at translate(0.5, 0.4, 0.5),
// rotateDegrees(Axis.YP, lerped spin), then ItemEntityRenderer.renderMultipleFromCount. Vertices are Unreal units
// relative to the block corner.
void MCVault_Emit(const FMCVaultClient& C, const FNbtTag& Data, float Partial, const FVector2D& Light, FMCItemMeshes& Out);

// OminousItemSpawnerRenderer.submit (:35-50) for the ominous_item_spawner entity (item synched at key 8,
// MCEntityKeys.generated.h:72). Ctx.Age is ageInTicks (tickCount + partialTicks); light 15728880 = (15<<20)|(15<<4),
// full bright (:47). Vertices are Unreal units relative to the entity position (Ctx.At).
void MCOminousSpawner_Emit(const FMCVisualCtx& Ctx, FMCItemMeshes& Out);