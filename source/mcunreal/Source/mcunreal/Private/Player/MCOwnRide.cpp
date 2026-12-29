// Q69: the own player rides a vehicle — client-side driver for boats and mounts.
#include "Player/MCOwnRide.h"
#include "Player/MCBoatSim.h"
#include "Player/MCMountSim.h"
#include "Player/MCOptions.h" // GMCOptions.Get(TEXT("rotateWithMinecart"))
#include "Entity/MCRiders.h"
#include "Entity/MCModelRuntime.h" // mcm::Mth::wrapDegrees (used by MCRiders.cpp:314)
#include "Entity/MCEntityKeys.generated.h" // MCKey::AbstractBoat::DATA_ID_BUBBLE_TIME
#include "Net/MCConnection.h" // UMCConnection + FMCWriter (via MCBuffer.h) + MC264 packet ids
#include "Gui/MCHudState.h"
#include "World/MCEnvironment.h" // FMCEnvironment::Get().GetGameTime() (MCMountSim.h:31)

extern bool GMCMinecartImprovements; // Entity/MCEntityStore.cpp

namespace
{
	// Sim state persists across ticks: the vehicle sim keeps running while the player stays mounted.
	int32 g_LastSimEid = -1;      // eid simulated last tick; a change means a fresh mount
	FMCBoatSim g_Boat;
	bool g_bBoat = false; // the simulated vehicle is a boat
	FMCMountSim g_Mount;
	bool g_PrevLeft = false, g_PrevRight = false, g_PrevForward = false, g_PrevBack = false; // boat keys: rideTick N sets the keys boat tick N+1 reads (LocalPlayer.java:982-983)
	float g_PrevXxa = 0.0f, g_PrevZza = 0.0f; // controller.xxa/zza: the mount reads the previous tick's applyInput (the vehicle ticks before its passenger)
	FVector g_LastPlaced = FVector::ZeroVector; // last tick's placement -> GMCPlayer.PrevPos (camera)
	int32 g_CartEid = -1;            // minecart currently tracked; a change means a fresh mount
	float g_CartRotOffset = 0.0f;    // Minecart.rotationOffset (:17): accumulated cart yaw change (Minecart.tick :66-75)
	float g_CartPlayerOffset = 0.0f; // Minecart.playerRotationOffset (:18): taken at interact when boarding (:27)
	float g_CartLastYaw = 0.0f;      // tick()'s lastKnownYRot (:67)
	FVector g_CartLastPos = FVector::ZeroVector; // tick()'s lastKnownPos (:68)
}

FMCOwnRideHud GMCOwnRideHud;

void MCOwnRide_BoatEvent(int32 Eid, uint8 Event)
{
	if (g_bBoat && Eid == g_LastSimEid && (Event == 71 || Event == 72)) g_Boat.BubbleEvent(Event == 71);
}

void MCOwnRide_Snap(int32 Eid, const FVector& Pos, float YRot, float XRot)
{
	if (Eid != g_LastSimEid || Eid < 0) return; UE_LOG(LogMCUnreal, Log, TEXT("RIDE: the server moved the vehicle %d by %.3f blocks"), Eid, FVector::Dist(Pos, g_bBoat ? g_Boat.Pos : g_Mount.Pos));
	if (g_bBoat) { g_Boat.Pos = g_Boat.PrevPos = Pos; g_Boat.YRot = g_Boat.PrevYRot = YRot; } else { g_Mount.Pos = Pos; g_Mount.YRot = g_Mount.PrevYRot = YRot; g_Mount.XRot = XRot; }
}

bool MCOwnRide_Tick(UMCConnection& Conn, const FMCKeys& In)
{
	GMCOwnRideHud = FMCOwnRideHud();
	// The vehicle whose Passengers contain the own player (the server sends SET_PASSENGERS; the record is the vehicle).
	FMCEntityRecord* V = nullptr;
	int32 RideIndex = INDEX_NONE;
	for (TPair<int32, FMCEntityRecord>& Pair : Conn.EntityStore.Entities)
	{
		const int32 Idx = Pair.Value.Passengers.IndexOfByPredicate([&Conn](const int32& E) { return E == Conn.JoinGamePlayerId; });
		if (Idx != INDEX_NONE) { V = &Pair.Value; RideIndex = Idx; break; }
	}

	// LocalPlayer.applyInput (LocalPlayer.java:688-701) runs in the player aiStep every tick, also while riding;
	// the vehicle ticks before its passenger, so the mount reads the previous tick's xxa/zza. modifyInput (:703-718):
	// no item mult while passenger (:709), crouching forced false while passenger (:778-782) -> no sneak mult.
	const float F = In.bForward == In.bBack ? 0.0f : (In.bForward ? 1.0f : -1.0f); // KeyboardInput.tick (MCPhysics.cpp:502)
	const float L = In.bLeft == In.bRight ? 0.0f : (In.bLeft ? 1.0f : -1.0f);
	const float D = FMath::Sqrt(L * L + F * F);
	FVector2f Raw = D < 1.0e-4f ? FVector2f::ZeroVector : FVector2f(L / D, F / D); // :504
	if (Raw.SizeSquared() != 0.0f) // modifyInput :705-718
	{
		Raw *= 0.98f; // :708
		if (!V && GMCPlayer.bUsingItem) Raw *= 0.2f; // :709-710 isUsingItem && !isPassenger, UseEffects.DEFAULT
		const bool bSlow = !V && (GMCPlayer.bCrouching || (GMCPlayer.Pose == EMCPose::Swimming && !GMCPlayer.bInWater)); // :713-715 isMovingSlowly (:684-686)
		if (bSlow) Raw *= (float)GMCPlayer.AttrSneakingSpeed;
		const float Len = Raw.Size();
		if (Len > 0.0f) // modifyInputSpeedForSquareMovement :727-737
		{
			const FVector2f Dir = Raw * (1.0f / Len);
			const float AX = FMath::Abs(Dir.X), AY = FMath::Abs(Dir.Y), T = AY > AX ? AX / AY : AY / AX;
			Raw = Dir * FMath::Min(Len * FMath::Sqrt(1.0f + T * T), 1.0f);
		}
	}
	if (GMCPlayer.bDead) Raw = FVector2f::ZeroVector; // MCPhysics.cpp:576

	if (!V) // No vehicle: normal player physics (the controller runs GMCPlayer.Tick)
	{
		g_PrevXxa = Raw.X; g_PrevZza = Raw.Y; // the mount reads these on the first riding tick
		g_LastSimEid = -1; g_CartEid = -1; // reboarding the same cart re-seeds the offsets (Minecart.java:27)
		return false;
	}

	if (GMCHudState.bInventoryEverArrived) // the server does not send the own player's equipment: the hands come from the inventory
	{
		const auto& Main = GMCHudState.Inventory[36 + FMath::Clamp(GMCHudState.SelectedSlot, 0, 8)]; const auto& Off = GMCHudState.Inventory[45];
		Conn.Self.Equip[0].ItemId = Main.Count > 0 ? Main.ItemId : -1; Conn.Self.Equip[0].Count = Main.Count; Conn.Self.Equip[1].ItemId = Off.Count > 0 ? Off.ItemId : -1; Conn.Self.Equip[1].Count = Off.Count;
	}
	Conn.Self.Eid = Conn.JoinGamePlayerId; // FMCMountSim::Drives compares Rider.Eid (MCMountSim.cpp:81); nothing else sets Self.Eid
	const bool bBoat = V->TypeName.EndsWith(TEXT("_boat")) || V->TypeName.EndsWith(TEXT("_raft")); // IsBoat/IsRaft (MCRiders.cpp:34-36); TypeName is the short name
	const bool bCart = V->TypeName.EndsWith(TEXT("minecart")); // Minecart and its chest/furnace/tnt/spawner variants (short names all end in "minecart")
	const bool bSimBoat = bBoat && RideIndex == 0; // getControllingPassenger = first passenger (AbstractBoat.java:776-778) -> isLocalInstanceAuthoritative (:230)
	const bool bSimMount = !bBoat && FMCMountSim::Drives(V->TypeName, *V, Conn.Self);
	// Minecarts are deliberately NOT simulated/sent here: AbstractMinecart, Minecart and VehicleEntity never
	// override getControllingPassenger (default null, Entity.java:3635-3637), so isLocalInstanceAuthoritative
	// (:3722-3728) is false for a ridden cart and LocalPlayer.sendChanges (:285-286) sends no
	// ServerboundMoveVehiclePacket for it — the server stays the cart authority (gaps_vehicles.txt gap 3 was wrong).
	const bool bSimmed = bSimBoat || bSimMount;
	const int32 SimEid = bSimmed ? V->Eid : -1;

	FMCPhysWorld W; // mirrors TickMcPhysics (MCUnrealPlayerController.cpp:1302-1304)
	W.GetState = [&Conn](int32 X, int32 Y, int32 Z) { return Conn.GetBlockStateAt(X, Y, Z); };
	W.IsChunkLoaded = [&Conn](int32 CX, int32 CZ) { return Conn.Chunks.Contains(((int64)CX << 32) | (uint32)CZ); };

	if (SimEid != g_LastSimEid) // fresh mount: seed the sim from the server-synced record
	{
		g_LastPlaced = GMCPlayer.Pos; // GMCPlayer.PrevPos for the first placed tick -> no camera jump
		if (bSimBoat) { g_Boat.Start(V->TypeName, V->Pos, V->Yaw); g_PrevLeft = g_PrevRight = g_PrevForward = g_PrevBack = false; } // setInput never ran before mounting (LocalPlayer.java:982-983)
		else if (bSimMount) g_Mount.Start(V->TypeName, *V);
	}
	g_LastSimEid = SimEid; g_bBoat = bSimBoat;

	// LocalPlayer.aiStep: a passenger never crouches or swims, and sprints only on a vehicle that can (:1140-1157).
	GMCPlayer.bCrouching = GMCPlayer.bSwimming = GMCPlayer.bFallFlying = false; GMCPlayer.Pose = EMCPose::Standing;
	if (!bSimMount || !g_Mount.CanSprint() || F <= 0.0f) GMCPlayer.bSprinting = false;
	else if (In.bSprint && !GMCPlayer.bUsingItem) GMCPlayer.bSprinting = true;

	FVector SimPos = V->Pos;
	float SimYaw = V->Yaw, SimXRot = V->Pitch; // server-synced values; the boat sim does not change xRot
	bool bSimOnGround = V->bOnGround;

	if (bSimBoat)
	{
		const FMCMetaValue* Bubble = V->Metadata.Find(MCKey::AbstractBoat::DATA_ID_BUBBLE_TIME); // synced by the server (MCBoatSim.h:30)
		g_Boat.BubbleTime = Bubble ? Bubble->IntVal : 0;
		g_Boat.Tick(W, g_PrevLeft, g_PrevRight, g_PrevForward, g_PrevBack); // setInput keys of the previous tick (LocalPlayer.java:983)
		g_PrevLeft = In.bLeft; g_PrevRight = In.bRight; g_PrevForward = In.bForward; g_PrevBack = In.bBack;
		V->Pos = g_Boat.Pos; V->Yaw = g_Boat.YRot; V->Delta = g_Boat.Delta;
		V->bInterpolating = false; V->RemainingTicks = 0.0f; V->Steps.Empty(); // simulated locally, not interpolated (MCRiders.cpp:353-355)
		SimPos = g_Boat.Pos; SimYaw = g_Boat.YRot; bSimOnGround = g_Boat.OnGround();
	}
	else if (bSimMount)
	{
		g_Mount.GameTime = FMCEnvironment::Get().GetGameTime(); // MCMountSim.h:31: the caller sets it before every Tick
		g_Mount.bRiderSprint = GMCPlayer.bSprinting; // Camel.getRiddenSpeed reads controller.isSprinting; set above
		g_Mount.Tick(W, *V, g_PrevXxa, g_PrevZza, In.bJump, GMCPlayer.YRot, GMCPlayer.XRot); // xxa/zza = previous tick's applyInput; jump = current keys (LocalPlayer.java:693)
		if (g_Mount.FiredJump >= 0) Conn.SendPlayerCommand(UMCConnection::CMD_START_RIDING_JUMP, g_Mount.FiredJump); // sendRidingJump
		GMCOwnRideHud.bJumpable = g_Mount.Jumpable(); GMCOwnRideHud.JumpScale = g_Mount.RidingScale(); GMCOwnRideHud.Cooldown = g_Mount.Cooldown();
		V->Pos = g_Mount.Pos; V->Yaw = g_Mount.YRot; V->Pitch = g_Mount.XRot; V->Delta = g_Mount.Delta;
		V->bInterpolating = false; V->RemainingTicks = 0.0f; V->Steps.Empty();
		SimPos = g_Mount.Pos; SimYaw = g_Mount.YRot; SimXRot = g_Mount.XRot; bSimOnGround = g_Mount.bOnGround;
	}
	GMCOwnRideHud.bRiding = true; GMCOwnRideHud.bHandsBusy = bSimBoat && (In.bLeft || In.bRight || In.bForward || In.bBack);
	g_PrevXxa = Raw.X; g_PrevZza = Raw.Y; // the mount on the next tick reads these

	// Entity.rideTick (:2443-2448) + positionRider (:2457-2461): the player is placed on the vehicle every tick.
	GMCPlayer.Delta = FVector::ZeroVector; // rideTick zeroes deltaMovement (Entity.java:2444)
	const FVector Placed = MCRiders_Position(*V, V->TypeName, Conn.Self, TEXT("player"), RideIndex);
	if (bBoat)
	{
		if (bSimBoat) GMCPlayer.YRot += g_Boat.DeltaRotation; // AbstractBoat.java:639-640 local authoritative; yHeadRot :641 has no GMCPlayer field
		const float Delta = mcm::Mth::wrapDegrees(GMCPlayer.YRot - V->Yaw); // clampRotation :688-691; body yaw = boat yRot (:696-700, players are not Animals)
		const float Target = FMath::Clamp(Delta, -105.0f, 105.0f); // :689-690
		GMCPlayer.YRot += Target - Delta; // :691
	}
	else if (bCart)
	{
		// Minecart.tick (:66-75): rotationOffset accumulates the cart's yaw change while it moved (> 0.01 blocks), client-side only.
		if (g_CartEid != V->Eid) { g_CartEid = V->Eid; g_CartRotOffset = g_CartPlayerOffset = 0.0f; g_CartLastYaw = V->Yaw; g_CartLastPos = V->Pos; } // fresh mount seeds playerRotationOffset = rotationOffset (interact :27)
		const float CartDiff = FMath::Fmod(V->Yaw - g_CartLastYaw, 360.0f); // :70 (getYRot() - lastKnownYRot) % 360.0
		if ((V->Pos - g_CartLastPos).Size() > 0.01) { g_CartRotOffset += CartDiff; g_CartRotOffset = FMath::Fmod(g_CartRotOffset, 360.0f); } // :71-73
		g_CartLastYaw = V->Yaw; g_CartLastPos = V->Pos;
		// Minecart.positionRider (:78-85, client-side): the rider yaw chases half of the lerp from playerRotationOffset toward
		// rotationOffset. useExperimentalMovement (AbstractMinecart.java:594-596) is the vanilla MINECART_IMPROVEMENTS
		// flag, on = GMCMinecartImprovements (Entity/MCEntityStore.cpp).
		if (GMCMinecartImprovements && GMCOptions.Get(TEXT("rotateWithMinecart")) != 0.0) // LocalPlayer.shouldRotateWithMinecart (:1007-1009); Options.java:519-521 default false
		{
			const float CartYRot = mcm::Mth::rotLerp(0.5f, g_CartPlayerOffset, g_CartRotOffset); // :81 Mth.rotLerp(0.5, ...) (Mth.java:613-615)
			GMCPlayer.YRot -= CartYRot - g_CartPlayerOffset; // :82 setYRot(getYRot() - (yRot - playerRotationOffset))
			g_CartPlayerOffset = CartYRot; // :83
		}
	}
	GMCPlayer.PrevPos = g_LastPlaced;
	GMCPlayer.Pos = Placed;
	g_LastPlaced = Placed;

	// LocalPlayer.sendChanges :282-288 (isPassenger branch): Rot every tick unconditionally (:283).
	// onGround is the player's own and stale while riding (GMCPlayer.Tick is skipped); horizontalCollision goes via the connection member.
	Conn.SendMovePlayerRot(GMCPlayer.YRot, GMCPlayer.XRot, GMCPlayer.bOnGround);
	if (bSimmed)
	{
		// ServerboundMoveVehiclePacket.fromEntity (LocalPlayer.java:285-286, vehicle locally authoritative):
		// PositionAndRotation = Vec3 + float yRot + float xRot (PositionAndRotation.java:10-18), then onGround
		// (ServerboundMoveVehiclePacket.java:11-22). Raw id 0x22 = GameProtocols.java:103, adjacent after STATUS_ONLY 0x21 (MCProtocol.h:128).
		FMCWriter Body;
		Body.WriteDouble(SimPos.X); Body.WriteDouble(SimPos.Y); Body.WriteDouble(SimPos.Z);
		Body.WriteFloat(SimYaw); Body.WriteFloat(SimXRot);
		Body.WriteBool(bSimOnGround);
		Conn.SendPlayPacket(0x22, Body.Data);
	}
	if (bSimBoat)
	{
		// ServerboundPaddleBoatPacket every boat tick (AbstractBoat.java:236-238): left + right paddle bools.
		// Raw id 0x23 = GameProtocols.java:104.
		FMCWriter Pad;
		Pad.WriteBool(g_Boat.bPaddleLeft);
		Pad.WriteBool(g_Boat.bPaddleRight);
		Conn.SendPlayPacket(0x23, Pad.Data);
	}
	// Minecraft.tick :1992 sends CLIENT_TICK_END every tick; the riding branch skips sendPosition, so the
	// controller does not call TickSendPosition (which would send it, MCConnection.cpp:3917). ServerboundPlayerInput
	// is already sent by the controller (MCUnrealPlayerController.cpp:1311-1312) — not sent twice here.
	Conn.SendPlayPacket(MC264::PLAY_SB_CLIENT_TICK_END, TArray<uint8>());
	return true;
}