#pragma once

#include "CoreMinimal.h"
#include "Entity/MCEntityStore.h"
#include "Gui/MCScoreboard.h"
#include "Player/MCPhysics.h"

// ---------------------------------------------------------------------------
// Client-side push of the local player by mobs, remote players and boats (Q468).
//  - ClientLevel.getPushableEntities (c264 ClientLevel.java:552-557): the local player
//    is pushed when player != pusher, player.getBoundingBox().intersects(pusher box) and
//    EntitySelector.pushableBy(pusher) lets them through.
//  - EntitySelector.pushableBy (m264 EntitySelector.java:27-54): pusher team rule
//    (:28-31), NO_SPECTATORS (:15, :32), input.isPushable (:34-36), then the client
//    branch of the two-team rules (:38-48). Team.CollisionRule ordinals
//    (Team.java:37-41): ALWAYS=0, NEVER=1, PUSH_OTHER_TEAMS=2, PUSH_OWN_TEAM=3.
//  - Who pushes on the client: living mobs (LivingEntity.aiStep :3142 -> pushEntities
//    :3201-3224 -> doPush :3250-3252 = entity.push(this)), remote players
//    (c264 RemotePlayer.java:62 pushEntities) and boats (AbstractBoat.tick :271-289
//    pushes directly with the box inflated (0.2, -0.01, 0.2), :271; addNewPassengers is
//    server-only, :273). Minecarts do NOT push on the client: pushAndPickupEntities runs
//    only inside AbstractMinecart.move (:388) and client minecarts lerp instead
//    (NewMinecartBehavior.tick :58-62 lerpClientPositionAndRotation).
//  - Force: Entity.push(Entity) (:1918-1947); the player half lives in
//    FMCPlayerPhysics::PushedBy (MCPhysics.cpp), the pusher recoil is applied here.
// ---------------------------------------------------------------------------

// One client tick (called from the controller after the Q51a motion loop): every pusher
// record shoves Player per the rules above. World = the same FMCPhysWorld the player
// physics uses, for the pushers' onClimbable check.
void MCEntityPush_Tick(FMCEntityStore& Store, const FMCScoreboard& SB, const FMCPhysWorld& World,
	FMCPlayerPhysics& Player, const FString& MeName);