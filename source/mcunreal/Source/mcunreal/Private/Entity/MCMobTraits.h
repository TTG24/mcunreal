// MCMobTraits.h: which creature belongs to which group, for the places that treat a whole group alike.
#pragma once
#include "CoreMinimal.h"

namespace MCTrait
{
enum : uint32
{
	Person = 1, Stand = 2, Flies = 4, Dressed = 8, Harnessed = 16, Armed = 32, OneWeapon = 64, Archer = 128, Raider = 256, Trader = 512, Glows = 1024, Cube = 2048, // Dressed: wears armour or holds things; Armed: moves its arms by what it holds; OneWeapon: both arms swing with the main hand's
	Mob = 4096
};
uint32 Of(const FString& Type);
}
struct FMCEntityLook { const char *Type, *Model, *Layer, *Texture, *BabyModel, *BabyLayer, *BabyTexture; float Shadow; };
