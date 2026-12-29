#pragma once

#include "CoreMinimal.h"
#include "Net/MCProtocol.h"

class UMCConnection;
class UMCWorldManager;

// Block hit result mirroring m264 BlockHitResult: BlockPos + Direction + cursor location
// (cursor = hit location - block pos, sent as floats in ServerboundUseItemOnPacket).
struct FMCBlockHit
{
	bool bHit = false;
	int32 PosX = 0, PosY = 0, PosZ = 0;
	uint8 Face = MC264::DIR_DOWN;
	float CursorX = 0.0f, CursorY = 0.0f, CursorZ = 0.0f;
	bool bInside = false;
};

// Vanilla-equivalent block raycast: eye -> eye + dir*Reach, Amanatides-Woo voxel traversal
// (m264 BlockGetter.traverseBlocks; the vanilla DDA itself is in Fabric's FabricBlockGetter and
// not present in local sources — re-implemented here from the standard algorithm).
// Per-block clip: ray/unit-cube slab test. APPROXIMATION (documented per TASK-B): every block is
// treated as a full unit cube [x,x+1]^3; real VoxelShape clipping (BlockStateBase.getShape via
// ClipContext.Block.OUTLINE, BlockGetter.java :83-98) is not implemented.
// Reach: m264 Player.DEFAULT_BLOCK_INTERACTION_RANGE = 4.5F (Player.java :138);
// Attributes.java BLOCK_INTERACTION_RANGE default 4.5 ("block_interaction_range", 0..64).
// Solid test: block state id != 0 (air = 0). Non-air shapes (e.g. fences) approximate as full cubes.
bool MCRaycastBlocks(const UMCConnection& Conn, const FVector& Eye, const FVector& Dir, float Reach, FMCBlockHit& OutHit);
bool MCRaycastSeen(const UMCConnection& Conn, const FVector& Eye, const FVector& Dir, float Reach, FMCBlockHit& OutHit); // the block one sees at the crosshair: with ULTRA the sight bends at the surface of water. For mining, placing on blocks and the outline; buckets and the like ask the straight ray, as the server does

// 20Hz block interaction FSM replicating c264 MultiPlayerGameMode:
//  - startDestroyBlock (:154-213): instabuild -> local destroy + START(seq); else START(pos,dir,seq),
//    isDestroying=true, progress=0.
//  - continueDestroyBlock (:231-283): destroyDelay countdown; same target -> progress += rate;
//    progress>=1 -> STOP_DESTROY_BLOCK(seq) + local destroy; direction changed -> CHANGE_DESTROY_DIRECTION seq 0.
//  - stopDestroyBlock (:215-229): ABORT_DESTROY_BLOCK(pos, Direction.DOWN) seq 0.
//  - useItemOn (:315-327): startPredicting + ServerboundUseItemOnPacket(hand, hit, seq).
// Server-side: ServerPlayerGameMode.handleBlockBreakAction (:165-265) — survival START progress check,
// STOP with progress>=0.7 destroys (:243-248), ABORT clears.
// Bare-hand stone destroy rate: BlockBehaviour.getDestroyProgress (:345-354)
//   player.getDestroySpeed / state.getDestroySpeed / modifier = 1.0 / 1.5 / 100 = 0.0066667 per tick (~150 ticks).
class FMCBlockInteractor
{
public:
	enum class EMode : uint8 { Off, Breaking, Placing };

	// Mode select from the controller (cvar mc.interact: 0=off, 1=break, 2=place).
	void SetMode(int32 M) { Mode = M == 2 ? EMode::Placing : (M == 1 ? EMode::Breaking : EMode::Off); }

	// Called once per 20Hz game tick.
	// Eye/Dir in MC space; DestroyRate = per-tick getDestroyProgress delta (cvar mc.test.destroyrate);
	// bHeld = primary button held; PlaceEvery = ticks between use-item-on packets (cvar mc.test.placeevery);
	// CarriedSlot = hotbar slot (cvar mc.test.slot, sent via SET_CARRIED_ITEM once — c264
	// MultiPlayerGameMode.ensureHasSentCarriedItem :307-313).
	void Tick(UMCConnection* Conn, UMCWorldManager* WorldManager,
		const FVector& Eye, const FVector& Dir, float Reach,
		bool bHeld, float DestroyRate, int32 PlaceEvery, int32 CarriedSlot);

	// MESHPOL Job 2 — the ONE getter added to the Player files per the task card: exposes the
	// destroy FSM state for the render-side crack overlay. Stage uses the vanilla mapping
	// MultiPlayerGameMode.getDestroyStage (:560-562) = progress>0 ? (int)(progress*10) : -1,
	// clamped to the 10 vanilla stages (ModelBakery.java:50-66 DESTROY_STAGE_COUNT=10,
	// textures block/destroy_stage_0..9.png). bActive = destroying with progress > 0.
	void GetDestroyOverlayState(bool& bActive, int32& BX, int32& BY, int32& BZ, int32& Stage) const
	{
		bActive = bIsDestroying && DestroyProgress > 0.0f && Mode == EMode::Breaking;
		BX = DestroyPosX; BY = DestroyPosY; BZ = DestroyPosZ;
		Stage = bActive ? FMath::Clamp((int32)(DestroyProgress * 10.0f), 0, 9) : -1;
	}

private:
	EMode Mode = EMode::Off;
	// Destroy state (c264 MultiPlayerGameMode fields)
	bool bIsDestroying = false;
	float DestroyProgress = 0.0f;
	int32 DestroyDelay = 0; // DEFAULT_DESTROY_COOLDOWN_TICKS=5 (:75)
	int32 DestroyPosX = 0, DestroyPosY = 0, DestroyPosZ = 0;
	uint8 DestroyDirection = MC264::DIR_DOWN;
	int32 LastLoggedStage = -1;
	bool bCarriedItemSent = false;
};