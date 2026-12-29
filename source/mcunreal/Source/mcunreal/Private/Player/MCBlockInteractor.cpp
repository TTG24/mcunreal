#include "MCBlockInteractor.h"
#include "Player/MCPhysics.h"
#include "Render/MCLook.h"
#include "World/MCModels.h"
#include "MCUltra.h"

#include "MCUnreal.h"
#include "Net/MCConnection.h"
#include "World/MCWorldManager.h"
#include "Render/MCChunkActor.h"
#include "HAL/ConsoleManager.h"

// MESHPOL MA2: the task server joins the client in CREATIVE (client log "Joined minecraft:overworld
// as Player (gamemode 1)") and its player entity is invisible to RCON ("No entity was found"), so
// IsInstabuild() is always true: bare-hand mining is an instant server-side destroy and vanilla's
// 10-stage crack progression (getDestroyStage c264 :560-562; DESTROY_STAGE_COUNT ModelBakery.java
// :50-66) never runs. mc.test.forcestages makes the instabuild branches run the vanilla survival
// FSM instead: progress accumulates DestroyRate/tick, stage = (int)(progress*10), and the local
// block mesh is re-pinned because the server's creative instant destroy broadcasts air one tick
// after START_DESTROY_BLOCK (run2 evidence: (-479,71,266) went air after 3 instabuild starts).
static TAutoConsoleVariable<int32> CVarMCForceStages(
	TEXT("mc.test.forcestages"), 0,
	TEXT("MESHPOL: run the progressive destroy FSM (10 crack stages) even under creative instabuild. 0=off."),
	ECVF_Default);

// Block ray against the exact outline shapes (Player/MCPhysics: BlockGetter.clip with ClipContext OUTLINE).
bool MCRaycastBlocks(const UMCConnection& Conn, const FVector& Eye, const FVector& DirIn, float Reach, FMCBlockHit& OutHit)
{
	const FVector Dir = DirIn.GetSafeNormal();
	if (Dir.IsNearlyZero()) return false;
	FMCPhysWorld W;
	W.GetState = [&Conn](int32 X, int32 Y, int32 Z) { return Conn.GetBlockStateAt(X, Y, Z); };
	W.IsChunkLoaded = [](int32, int32) { return true; };
	const FMCOutlineHit H = MCPhys_ClipOutline(W, Eye, Eye + Dir * (double)Reach);
	OutHit.bHit = H.bHit;
	if (!H.bHit) return false;
	OutHit.PosX = H.X; OutHit.PosY = H.Y; OutHit.PosZ = H.Z;
	OutHit.Face = (uint8)H.Face;
	OutHit.CursorX = (float)(H.Location.X - H.X); OutHit.CursorY = (float)(H.Location.Y - H.Y); OutHit.CursorZ = (float)(H.Location.Z - H.Z);
	OutHit.bInside = H.bInside;
	return true;
}

bool MCRaycastSeen(const UMCConnection& Conn, const FVector& Eye, const FVector& DirIn, float Reach, FMCBlockHit& OutHit)
{
	const FVector Dir = DirIn.GetSafeNormal(); if (Dir.Y > -0.02 || !MCUltra_On() || !MCLook_On()) return MCRaycastBlocks(Conn, Eye, DirIn, Reach, OutHit);
	const auto Wet = [&Conn](double X, int32 Y, double Z) { return FMCModelStore::Get().State(Conn.GetBlockStateAt(FMath::FloorToInt32(X), Y, FMath::FloorToInt32(Z))).Fluid == 1; };
	if (Wet(Eye.X, FMath::FloorToInt32(Eye.Y), Eye.Z)) return MCRaycastBlocks(Conn, Eye, DirIn, Reach, OutHit); // the eye is in the water: a rock over a cell of water is no surface
	double At = -1.0; for (int32 y = FMath::FloorToInt32(Eye.Y); y >= FMath::FloorToInt32(Eye.Y + Dir.Y * Reach) && At < 0.0; --y) // where does it go through the top of the water?
	{
		const double Top = y + 8.0 / 9.0, S = (Eye.Y - Top) / -Dir.Y; if (S <= 0.0 || S >= Reach) { if (S <= 0.0 && Wet(Eye.X, y, Eye.Z) ) break; continue; } const FVector P = Eye + Dir * S; if (Wet(P.X, y, P.Z) && !Wet(P.X, y + 1, P.Z)) At = S;
	}
	if (At < 0.0) return MCRaycastBlocks(Conn, Eye, DirIn, Reach, OutHit); if (MCRaycastBlocks(Conn, Eye, DirIn, (float)At, OutHit)) return true; // something stands in front of the water
	constexpr double Eta = 0.752; /* MCUltraRT.usf FinalCS */ const double Ci = -Dir.Y, K = 1.0 - Eta * Eta * (1.0 - Ci * Ci); const FVector Bent = (Dir * Eta + FVector(0, 1, 0) * (Eta * Ci - FMath::Sqrt(FMath::Max(K, 0.0)))).GetSafeNormal(); return MCRaycastBlocks(Conn, Eye + Dir * At, Bent, Reach - (float)At, OutHit);
}

void FMCBlockInteractor::Tick(UMCConnection* Conn, UMCWorldManager* WorldManager,
	const FVector& Eye, const FVector& Dir, float Reach,
	bool bHeld, float DestroyRate, int32 PlaceEvery, int32 CarriedSlot)
{
	// MESHPOL Job 2 — destroy-stage crack overlay drive (render side lives in
	// AMCChunkActor::SetDestroyOverlay; the Player files get only the ONE getter). Runs at the
	// TOP of Tick off last tick's FSM state (20 Hz -> <=50 ms lag, imperceptible) so every
	// exit path below — disconnect, release/abort, break complete, target switch — clears or
	// moves the overlay on the next tick. Chunk lookup matches UMCWorldManager's own convention
	// (MCWorldManager.cpp :103-105/:247-249: CX = X>>4, CZ = Z>>4, ChunkKey(CX,CZ)).
	auto DriveDestroyOverlay = [&](UMCWorldManager* WM)
	{
		static TWeakObjectPtr<AMCChunkActor> GPrevOverlayActor; // function-local: keeps the .h getter-only
		bool bActive = false;
		int32 BX = 0, BY = 0, BZ = 0, Stage = -1;
		GetDestroyOverlayState(bActive, BX, BY, BZ, Stage);
		AMCChunkActor* Target = nullptr;
		if (bActive && WM)
		{
			const int32 CX = BX >> 4, CZ = BZ >> 4;
			Target = WM->NeedChunkActor(UMCWorldManager::ChunkKey(CX, CZ));
		}
		if (Target != GPrevOverlayActor.Get())
		{
			// Overlay moved (or ended): clear the previous chunk's section first.
			if (AMCChunkActor* Prev = GPrevOverlayActor.Get()) Prev->SetDestroyOverlay(false, 0, 0, 0, -1);
			GPrevOverlayActor = Target;
		}
		if (Target) Target->SetDestroyOverlay(true, BX, BY, BZ, Stage);
	};
	DriveDestroyOverlay(WorldManager);

	if (!Conn || !Conn->IsInPlay()) { Mode = EMode::Off; bIsDestroying = false; return; }

	FMCBlockHit Hit;
	const bool bRayHit = MCRaycastSeen(*Conn, Eye, Dir, Reach, Hit);

	// MESHPOL forcestages: local state id captured at forced-start, re-pinned against the server's
	// creative air broadcast (function-local static: keeps the .h getter-only).
	static uint32 GForcedPinState = 0;

	switch (Mode)
	{
	case EMode::Off:
		return;

	case EMode::Breaking:
	{
		if (!bHeld)
		{
			// stopDestroyBlock (c264 :215-229): if destroying, ABORT_DESTROY_BLOCK(pos, Direction.DOWN) seq 0.
			if (bIsDestroying)
			{
				Conn->SendPlayerAction(MC264::PA_ABORT_DESTROY_BLOCK, DestroyPosX, DestroyPosY, DestroyPosZ, MC264::DIR_DOWN, 0);
				UE_LOG(LogMCUnreal, Log, TEXT("BREAK abort pos=(%d,%d,%d) progress=%.3f"), DestroyPosX, DestroyPosY, DestroyPosZ, DestroyProgress);
			}
			bIsDestroying = false;
			DestroyProgress = 0.0f;
			DestroyDelay = 0;
			LastLoggedStage = -1;
			Mode = EMode::Off;
			return;
		}

		// continueDestroyBlock target selection (c264 :231-283): new target under cursor starts a new
		// destroy; same target accumulates progress.
		// MESHPOL forcestages (cvar at top of file): freeze the target for the whole forced hold —
		// the server's creative instant destroy turns the target to air a tick after START, and the
		// ray would otherwise march to the block behind and reset progress every tick.
		const bool bForceStages = CVarMCForceStages.GetValueOnGameThread() != 0;
		const bool bNewTarget = (bForceStages && bIsDestroying)
			? false
			: (!bIsDestroying || Hit.PosX != DestroyPosX || Hit.PosY != DestroyPosY || Hit.PosZ != DestroyPosZ);

		if (bNewTarget)
		{
			if (!bRayHit) return; // cursor off any block while held: vanilla keeps isDestroying until release/valid target
			if (bIsDestroying)
			{
				// switched target mid-hold: ABORT old (seq 0, c264 :181), then start new
				Conn->SendPlayerAction(MC264::PA_ABORT_DESTROY_BLOCK, DestroyPosX, DestroyPosY, DestroyPosZ, MC264::DIR_DOWN, 0);
			}
			// startDestroyBlock (c264 :154-213)
			DestroyPosX = Hit.PosX; DestroyPosY = Hit.PosY; DestroyPosZ = Hit.PosZ;
			DestroyDirection = Hit.Face;
			const int32 Seq = Conn->BeginPredictedAction();
			if (Conn->IsInstabuild() && !bForceStages)
			{
				// instabuild (creative): local destroy immediately + START with sequence (:163-174)
				if (WorldManager) WorldManager->SetBlockState(DestroyPosX, DestroyPosY, DestroyPosZ, 0, true);
				Conn->SendPlayerAction(MC264::PA_START_DESTROY_BLOCK, DestroyPosX, DestroyPosY, DestroyPosZ, DestroyDirection, Seq);
				Conn->SendPunch();
				DestroyDelay = 5; // :173
				UE_LOG(LogMCUnreal, Log, TEXT("BREAK start(instabuild) pos=(%d,%d,%d) face=%d seq=%d"), DestroyPosX, DestroyPosY, DestroyPosZ, DestroyDirection, Seq);
			}
			else
			{
				// survival FSM (c264 :176-180) — or MESHPOL forcestages under creative.
				if (bForceStages && WorldManager)
				{
					// Capture the local state id BEFORE the server's air broadcast lands, so the
					// per-tick pin below can restore the mesh the instant destroy removed.
					GForcedPinState = Conn->GetBlockStateAt(DestroyPosX, DestroyPosY, DestroyPosZ);
				}
				Conn->SendPlayerAction(MC264::PA_START_DESTROY_BLOCK, DestroyPosX, DestroyPosY, DestroyPosZ, DestroyDirection, Seq);
				bIsDestroying = true;
				DestroyProgress = 0.0f;
				LastLoggedStage = -1;
				UE_LOG(LogMCUnreal, Log, TEXT("BREAK start%s pos=(%d,%d,%d) face=%d seq=%d"),
					bForceStages ? TEXT("(forcestages)") : TEXT(""), DestroyPosX, DestroyPosY, DestroyPosZ, DestroyDirection, Seq);
			}
			return;
		}

		// Same target held: destroyDelay countdown (c264 :233-236)
		if (DestroyDelay > 0) { --DestroyDelay; return; }

		if (Conn->IsInstabuild() && !bForceStages)
		{
			DestroyDelay = 5;
			if (WorldManager) WorldManager->SetBlockState(DestroyPosX, DestroyPosY, DestroyPosZ, 0, true);
			const int32 Seq = Conn->BeginPredictedAction();
			Conn->SendPlayerAction(MC264::PA_START_DESTROY_BLOCK, DestroyPosX, DestroyPosY, DestroyPosZ, DestroyDirection, Seq);
			Conn->SendPunch();
			UE_LOG(LogMCUnreal, Log, TEXT("BREAK instabuild repeat pos=(%d,%d,%d) seq=%d"), DestroyPosX, DestroyPosY, DestroyPosZ, Seq);
			return;
		}

		// MESHPOL forcestages: re-pin the local mesh against the server's creative air broadcast —
		// only on the ticks where the local predicted state actually diverges, so the chunk
		// re-meshes once or twice, not every tick of the hold.
		if (bForceStages && bIsDestroying && WorldManager &&
			Conn->GetBlockStateAt(DestroyPosX, DestroyPosY, DestroyPosZ) != GForcedPinState)
		{
			WorldManager->SetBlockState(DestroyPosX, DestroyPosY, DestroyPosZ, GForcedPinState);
		}

		// progress += state.getDestroyProgress (:258)
		DestroyProgress += DestroyRate;
		// Crack stage log (getDestroyStage :560-562: progress>0 ? (int)(progress*10) : -1)
		const int32 Stage = DestroyProgress > 0.0f ? (int)(DestroyProgress * 10.0f) : -1;
		if (Stage != LastLoggedStage)
		{
			LastLoggedStage = Stage;
			UE_LOG(LogMCUnreal, Log, TEXT("BREAK progress pos=(%d,%d,%d) progress=%.3f stage=%d"), DestroyPosX, DestroyPosY, DestroyPosZ, DestroyProgress, Stage);
		}

		if (DestroyProgress >= 1.0f)
		{
			// complete (c264 :266-269): local destroy + STOP_DESTROY_BLOCK with sequence
			if (WorldManager) WorldManager->SetBlockState(DestroyPosX, DestroyPosY, DestroyPosZ, 0, true);
			const int32 Seq = Conn->BeginPredictedAction();
			Conn->SendPlayerAction(MC264::PA_STOP_DESTROY_BLOCK, DestroyPosX, DestroyPosY, DestroyPosZ, DestroyDirection, Seq);
			Conn->SendPunch(); // Minecraft.java:1747 punch on destroy completion
			UE_LOG(LogMCUnreal, Log, TEXT("BREAK complete pos=(%d,%d,%d) seq=%d progress=%.3f"), DestroyPosX, DestroyPosY, DestroyPosZ, Seq, DestroyProgress);
			bIsDestroying = false;
			DestroyProgress = 0.0f;
			DestroyDelay = 5;
			LastLoggedStage = -1;
			return;
		}

		// Direction changed under held cursor -> CHANGE_DESTROY_DIRECTION seq 0 (:273-276)
		if (Hit.Face != DestroyDirection)
		{
			Conn->SendPlayerAction(MC264::PA_CHANGE_DESTROY_DIRECTION, DestroyPosX, DestroyPosY, DestroyPosZ, Hit.Face, 0);
			DestroyDirection = Hit.Face;
			UE_LOG(LogMCUnreal, Log, TEXT("BREAK direction change pos=(%d,%d,%d) face=%d"), DestroyPosX, DestroyPosY, DestroyPosZ, Hit.Face);
		}
		return;
	}

	case EMode::Placing:
	{
		// ensureHasSentCarriedItem (c264 :307-313): SET_CARRIED_ITEM(selectedSlot) once on change.
		if (!bCarriedItemSent)
		{
			Conn->SendSetCarriedItem((int16)CarriedSlot);
			bCarriedItemSent = true;
			UE_LOG(LogMCUnreal, Log, TEXT("PLACE set carried item slot=%d"), CarriedSlot);
		}
		if (!bHeld || !bRayHit) return;
		// useItemOn (c264 :315-327): startPredicting + ServerboundUseItemOnPacket(hand, blockHit, sequence).
		// PlaceEvery throttles to a sane click rate for the synthetic test harness.
		static int32 PlaceTickCounter = 0;
		if (++PlaceTickCounter % FMath::Max(1, PlaceEvery) != 0) return;
		const int32 Seq = Conn->BeginPredictedAction();
		Conn->SendUseItemsOn(Hit.PosX, Hit.PosY, Hit.PosZ, Hit.Face, MC264::HAND_MAIN,
			Hit.CursorX, Hit.CursorY, Hit.CursorZ, Hit.bInside, false, Seq);
		Conn->SendPunch(); // Minecraft.java:1826 startAttack-side punch on use
		UE_LOG(LogMCUnreal, Log, TEXT("PLACE useItemOn pos=(%d,%d,%d) face=%d cursor=(%.2f,%.2f,%.2f) seq=%d"),
			Hit.PosX, Hit.PosY, Hit.PosZ, Hit.Face, Hit.CursorX, Hit.CursorY, Hit.CursorZ, Seq);
		return;
	}
	}
}