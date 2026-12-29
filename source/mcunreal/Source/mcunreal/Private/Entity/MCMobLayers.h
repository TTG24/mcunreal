// MCGear_MobLayers: per-mob entity render layers ported from the MC 26.4 client
// (c264\net\minecraft\client\renderer\entity\layers\*.java), dispatched by entity type:
//   enderman      CarriedBlockLayer
//   iron_golem    IronGolemCrackinessLayer + IronGolemFlowerLayer
//   copper_golem  eyes (LivingEntityEmissiveLayer) + BlockDecorationLayer (antenna block)
//   warden        5x LivingEntityEmissiveLayer (bioluminescent, pulsating spots x2, tendrils, heart)
//   creaking      eyes (LivingEntityEmissiveLayer, alwaysVisible)
//   snow_golem    SnowGolemHeadLayer (carved pumpkin)
//   mooshroom     MushroomCowMushroomLayer (red/brown mushroom, 3 draws)
//   fox           FoxHeldItemLayer
//   panda         PandaHoldsItemLayer
//   dolphin       DolphinCarryingItemLayer
//   villager / wandering_trader  CrossedArmsItemLayer
//   witch         WitchItemLayer
//   breeze        BreezeEyesLayer
//   tropical_fish TropicalFishPatternLayer
//   sulfur_cube   SulfurCubeInnerLayer
//   ender_dragon  EnderDragonRenderer.java:67-80 death rays (submitRays :85-126) + crystal beams (submitCrystalBeams :128-189)
//   guardian / elder_guardian  GuardianRenderer.java:63-127 the attack beam (submit :63-73 + renderBeam :75-127, guardian_beam.png; ElderGuardianRenderer inherits it)
//   player / mannequin  Deadmau5EarsLayer + CapeLayer (renderer\entity\player\AvatarRenderer.java:56-57)
// Not here (already drawn elsewhere): sheep wool, slime outer, spider/enderman/phantom eyes,
// drowned/stray/bogged clothing, collars, villager professions, ItemInHand layers.
#pragma once

#include "CoreMinimal.h"
#include "Entity/MCHumanoidGear.h"
#include "Entity/MCVisualCtx.h"
#include "Entity/MCEntityStore.h"
#include "World/MCBlockEmit.h"
#include "World/MCItemModels.h"

// Emits every card-listed layer that applies to C.Type / C.S into Out.
// C.Body is already posed (setupAnim done by the caller); extra C.Model layers are posed here.
void MCGear_MobLayers(const FMCGearCtx& C, const FMCEntityRecord& R, FMCItemMeshes& Out);