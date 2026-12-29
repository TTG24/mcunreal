// What the client itself changes when a block item is used: BlockItem.place with BlockPlaceContext, every block's getStateForPlacement, canBeReplaced and canSurvive, setPlacedBy, and the
// shape updates of the neighbours (Level.setBlock, updateShape), for all blocks of 26.4.1. Works on what it is given and changes nothing: the caller writes FMCPlaced::Blocks into the world.
#pragma once
#include "CoreMinimal.h"
#include "Player/MCBlockRules.h"

class UMCConnection;
class UMCWorldManager;
struct FMCBlockHit;

struct FMCPlaced
{
	struct FChange { FIntVector Pos; uint32 State = 0, Old = 0; };
	TArray<FChange> Blocks;                  // every block that ends up different, the placed one first
	FIntVector Pos = FIntVector::ZeroValue;  // where it was placed: the place sound (scaffolding may go up to 7 blocks away)
	uint32 State = 0;                        // the placed block at the end: its sounds
	bool bCertain = true;                    // false: Java's client does not know all of it either (rail corners, wire power, random ages, ...); the server's update corrects it
};

struct FMCPlaceTry // BlockPlaceContext and the parts of the level that placing asks
{
	FMCRuleWorld World;
	FIntVector Clicked = FIntVector::ZeroValue; int32 Face = 1; FVector At = FVector::ZeroVector; bool bInside = false; // BlockHitResult; At in the world
	FString Item;                                    // "oak_door"
	float Yaw = 0.0f, Pitch = 0.0f; bool bSneaking = false, bGameMaster = false, bCreakingActive = false;
	TMap<FString, FString> StateTag;                 // the item's component block_state (BlockItem.updateBlockStateFromTag)
	TFunction<bool(uint32, const FIntVector&)> Free; // Level.isUnobstructed for the shape of a state at a place; none = always
	TFunction<bool(const FIntVector&)> InBorder;     // WorldBorder.isWithinBounds; none = always
};

bool MCPlace_Compute(const FMCPlaceTry& Try, FMCPlaced& Out); // false = InteractionResult.FAIL
// BlockItem.useOn of the local player. false = FAIL: no swing and the other hand is not asked, but food (carrots, berries) is eaten instead (BlockItem.java:46-52).
// WM gives the light that crops need; null = bright enough. Not for items with MCPlace_OnFluid: their useOn is PASS.
bool MCPlace_Predict(const UMCConnection& C, const UMCWorldManager* WM, const FMCBlockHit& Hit, const FString& Item, int32 Hand, FMCPlaced& Out);
bool MCPlace_OnFluid(const FString& Item); // PlaceOnFluidBlockItem (lily pad, frogspawn): placed by use(), with the hit on a fluid source moved one block up
bool MCPlace_Survives(const FMCRuleWorld& W, uint32 State, const FIntVector& Pos); // BlockState.canSurvive of every block
uint32 MCPlace_StateOf(const FString& Name, const TMap<FString, FString>& Props); // BlockState.CODEC: the default state with these properties; MAX_uint32 = no such block
bool MCPlace_Clear(const UMCConnection& C, const FIntVector& Pos); // EntityGetter.isUnobstructed(null, Shapes.block().move(pos))
bool MCPlace_Replaces(uint32 State); // BlockState.canBeReplaced for an item that is not this block's own (BlockPlaceContext.getClickedPos)
void MCPlace_Warm();                       // builds the table of blocks (once, about 16 ms), called while a world loads; otherwise the first click does it
