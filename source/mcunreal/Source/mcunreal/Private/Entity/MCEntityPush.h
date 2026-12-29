// Creatures, boats and other players push the own player aside when they stand in each other.
#pragma once
#include "CoreMinimal.h"
#include "Entity/MCEntityStore.h"
#include "Gui/MCScoreboard.h"
#include "Player/MCPhysics.h"

void MCEntityPush_Tick(FMCEntityStore& Store, const FMCScoreboard& SB, const FMCPhysWorld& World, FMCPlayerPhysics& Player, const FString& MeName);
