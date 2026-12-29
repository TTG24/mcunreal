// MCActions.h: what the player does with the two mouse buttons, once a tick. How it is done stands in MCDoer.h.
#pragma once
#include "CoreMinimal.h"
#include "Gui/MCHudState.h"
#include "Player/MCAim.h"
#include "Player/MCItemData.h"

struct FMCActionState
{
	int32 AttackClicks = 0, UseClicks = 0; bool bAttackHeld = false, bUseHeld = false;        // presses since the last tick
	int32 MissTime = 0, RightClickDelay = 0, CarriedIndex = -1;                               // ticks until the next hit or use; the hotbar slot that the server knows, -1 none
	bool bDestroying = false; int32 X = 0, Y = 0, Z = 0, Direction = 0, DestroyDelay = 0, DestroyItem = -1; float Progress = 0; // the block that is being broken
};
void MCPickBlockOrEntity(class AMCUnrealPlayerController* Player);  // asks the server for what the crosshair is on
void MCAct_StopDigging(class AMCUnrealPlayerController& Player);
void MCAct_AfterUse(const FMCHudState::FSlot& Before);              // the cooldown that follows; Before: the stack as it was
float MCAct_SpinStrength(const FMCHudState::FSlot& S); bool MCAct_Soaked(); bool MCAct_NearlyBroken(const FMCHudState::FSlot& S);
