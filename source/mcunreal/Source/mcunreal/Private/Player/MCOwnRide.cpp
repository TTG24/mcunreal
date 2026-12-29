#include "Player/MCOwnRide.h"
#include "Entity/MCModelRuntime.h"
#include "Entity/MCRiders.h"
#include "Gui/MCHudState.h"
#include "Net/MCConnection.h"
#include "Player/MCBoatSim.h"
#include "Player/MCMountSim.h"
#include "Player/MCOptions.h"
#include "World/MCEnvironment.h"

extern bool GMCMinecartImprovements; const FMCPhysWorld& MCEntity_World(); FMCOwnRideHud GMCOwnRideHud;
namespace
{
struct FRide { int32 Eid = -1; bool bBoat = false; FMCBoatSim Boat; FMCMountSim Mount; FMCKeys Keys; FVector2f Way = FVector2f::ZeroVector; FVector Seat = FVector::ZeroVector; } Ride; // Eid: only while the player steers it; Keys, Way: of the tick before, it follows one tick later
struct FCart { int32 Eid = -1; float Turned = 0, Given = 0, Yaw = 0; FVector Pos = FVector::ZeroVector; } Cart; // Turned: how far it has turned so far, Given: how much of that the player's view has followed

FMCEntityRecord* Under(UMCConnection& C, int32& Seat) { for (auto& E : C.EntityStore.Entities) if ((Seat = E.Value.Passengers.Find(C.JoinGamePlayerId)) >= 0) return &E.Value; return nullptr; }
void HoldInHand(UMCConnection& C) { if (!GMCHudState.bInventoryEverArrived) return; for (int32 I = 0; I < 2; ++I) { const auto& S = GMCHudState.Inventory[I ? 45 : 36 + FMath::Clamp(GMCHudState.SelectedSlot, 0, 8)]; C.Self.Equip[I].ItemId = S.Count > 0 ? S.ItemId : -1; C.Self.Equip[I].Count = S.Count; } } // pigs and striders look for a stick in it
void Place(FMCEntityRecord& V, const FVector& Pos, const FVector& Delta, float Yaw, float Pitch) { V.Pos = Pos; V.Delta = Delta; V.Yaw = Yaw; V.Pitch = Pitch; V.bInterpolating = false; V.RemainingTicks = 0; V.Steps.Empty(); }

void TurnView(const FMCEntityRecord& V, bool bBoat, bool bSteers)
{
	float& Yaw = GMCPlayer.YRot; if (bBoat) { if (bSteers) Yaw += Ride.Boat.DeltaRotation; const float Off = mcm::Mth::wrapDegrees(Yaw - V.Yaw); Yaw += FMath::Clamp(Off, -105.0f, 105.0f) - Off; return; } if (!V.TypeName.EndsWith(TEXT("minecart"))) return; // in a boat one can not look back
	if (Cart.Eid != V.Eid) { Cart = FCart(); Cart.Eid = V.Eid; Cart.Yaw = V.Yaw; Cart.Pos = V.Pos; } if (FVector::Dist(V.Pos, Cart.Pos) > 0.01) Cart.Turned = FMath::Fmod(Cart.Turned + FMath::Fmod(V.Yaw - Cart.Yaw, 360.0f), 360.0f); Cart.Yaw = V.Yaw; Cart.Pos = V.Pos;
	if (GMCMinecartImprovements && GMCOptions.Get(TEXT("rotateWithMinecart")) != 0) { const float Now = mcm::Mth::rotLerp(0.5f, Cart.Given, Cart.Turned); Yaw -= Now - Cart.Given; Cart.Given = Now; }
}
}

void MCOwnRide_BoatEvent(int32 Eid, uint8 Event) { constexpr uint8 Up = 72, Down = 71; if (Ride.bBoat && Eid == Ride.Eid && (Event == Up || Event == Down)) Ride.Boat.BubbleEvent(Event == Down); }
void MCOwnRide_Snap(int32 Eid, const FVector& Pos, float YRot, float XRot)
{
	if (Eid < 0 || Eid != Ride.Eid) return; FMCBoatSim& B = Ride.Boat; FMCMountSim& M = Ride.Mount; UE_LOG(LogMCUnreal, Log, TEXT("RIDE: the server moved the vehicle %d by %.3f blocks"), Eid, FVector::Dist(Pos, Ride.bBoat ? B.Pos : M.Pos)); if (Ride.bBoat) { B.Pos = B.PrevPos = Pos; B.YRot = B.PrevYRot = YRot; } else { M.Pos = Pos; M.YRot = M.PrevYRot = YRot; M.XRot = XRot; }
}

bool MCOwnRide_Tick(UMCConnection& C, const FMCKeys& In)
{
	GMCOwnRideHud = FMCOwnRideHud(); FMCPlayerPhysics& P = GMCPlayer; int32 Seat = -1; FMCEntityRecord* V = Under(C, Seat); const bool bSlow = !V && (P.bCrouching || (P.Pose == EMCPose::Swimming && !P.bInWater)); const FVector2f Way = P.bDead ? FVector2f::ZeroVector : FMCPlayerPhysics::Square(In.Way() * (0.98f * (!V && P.bUsingItem ? 0.2f : 1) * (bSlow ? (float)P.AttrSneakingSpeed : 1)));
	if (!V) { Ride.Way = Way; Ride.Eid = Cart.Eid = -1; return false; } HoldInHand(C); C.Self.Eid = C.JoinGamePlayerId; FMCBoatSim& B = Ride.Boat; FMCMountSim& M = Ride.Mount;
	const bool bBoat = V->TypeName.EndsWith(TEXT("_boat")) || V->TypeName.EndsWith(TEXT("_raft")), bRows = bBoat && Seat == 0, bRides = !bBoat && FMCMountSim::Drives(V->TypeName, *V, C.Self), bSteers = bRows || bRides; const int32 Eid = bSteers ? V->Eid : -1; if (Eid != Ride.Eid) { Ride.Seat = P.Pos; Ride.Keys = FMCKeys(); if (bRows) B.Start(V->Pos, V->Yaw); else if (bRides) M.Start(V->TypeName, *V); } Ride.Eid = Eid; Ride.bBoat = bRows;
	P.bCrouching = P.bSwimming = P.bFallFlying = false; P.Pose = EMCPose::Standing; if (!bRides || !M.CanSprint() || !In.bForward || In.bBack) P.bSprinting = false; else if (In.bSprint && !P.bUsingItem) P.bSprinting = true; bool bGround = V->bOnGround; GMCOwnRideHud.bRiding = true;
	if (bRows) { const FMCKeys& K = Ride.Keys; B.Tick(MCEntity_World(), K.bLeft, K.bRight, K.bForward, K.bBack); Place(*V, B.Pos, B.Delta, B.YRot, V->Pitch); bGround = B.OnGround(); GMCOwnRideHud.bHandsBusy = In.bLeft || In.bRight || In.bForward || In.bBack; }
	else if (bRides) { M.GameTime = FMCEnvironment::Get().GetGameTime(); M.bRiderSprint = P.bSprinting; M.Tick(MCEntity_World(), *V, Ride.Way.X, Ride.Way.Y, In.bJump, P.YRot, P.XRot); if (M.FiredJump >= 0) C.SendPlayerCommand(UMCConnection::CMD_START_RIDING_JUMP, M.FiredJump); GMCOwnRideHud.bJumpable = M.Jumpable(); GMCOwnRideHud.JumpScale = M.RidingScale(); GMCOwnRideHud.Cooldown = M.Cooldown(); Place(*V, M.Pos, M.Delta, M.YRot, M.XRot); bGround = M.bOnGround; }
	Ride.Keys = In; Ride.Way = Way; const FVector Now = MCRiders_Position(*V, V->TypeName, C.Self, TEXT("player"), Seat); TurnView(*V, bBoat, bRows); P.Delta = FVector::ZeroVector; P.PrevPos = Ride.Seat; P.Pos = Ride.Seat = Now;

	enum { MoveVehicle = 0x22, Paddles = 0x23 }; C.SendMovePlayerRot(P.YRot, P.XRot, P.bOnGround); if (bSteers) { FMCWriter W; for (int32 I = 0; I < 3; ++I) W.WriteDouble(V->Pos[I]); W.WriteFloat(V->Yaw); W.WriteFloat(V->Pitch); W.WriteBool(bGround); C.SendPlayPacket(MoveVehicle, W.Data); } if (bRows) { FMCWriter W; W.WriteBool(B.bPaddleLeft); W.WriteBool(B.bPaddleRight); C.SendPlayPacket(Paddles, W.Data); } C.SendPlayPacket(MC264::PLAY_SB_CLIENT_TICK_END, TArray<uint8>()); return true;
}
