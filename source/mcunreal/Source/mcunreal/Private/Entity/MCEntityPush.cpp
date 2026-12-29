// MCEntityPush.cpp — client-side push of the local player by mobs, remote players and boats (Q468).
// Java refs: m264 = <java-source>/m264/net/minecraft,
// c264 = .../c264/net/minecraft/client.
#include "Entity/MCEntityPush.h"
#include "Entity/MCBabyDims.h"
#include "Gui/MCHud.h"

namespace
{
	// Scoreboard holder (Scoreboard.getScoreboardName): a Player is its name, anything else its
	// stringUUID (Entity.java:286 uuid.toString(), lowercase hyphens). MCEntityActor.cpp:704-705 precedent.
	FString MCPushHolder(const FMCEntityRecord& E)
	{
		if (E.TypeName.EndsWith(TEXT("player")))
		{
			const FMCTabList::FEntry* Prof = GMCHud.Tab.Known(E.Uuid); // the player list carries the profile names
			if (Prof) return Prof->Name;
		}
		return E.Uuid.ToString(EGuidFormats::DigitsWithHyphensLower);
	}

	// EntitySelector.pushableBy (EntitySelector.java:27-54), client side, local player as input.
	// OwnTeam/OwnRule = the pusher's team (Entity.getTeam, null -> ALWAYS rule :29).
	bool MCPushableBy(const FMCPlayerTeam* OwnTeam, int32 OwnRule, FMCPlayerPhysics& Player,
		const FMCScoreboard& SB, const FString& MeName, const FMCPhysWorld& World)
	{
		if (OwnRule == 1) return false;                       // :30-31 NEVER -> Predicates.alwaysFalse()
		if (Player.bSpectator) return false;                  // :32 NO_SPECTATORS (:15) !entity.isSpectator()
		if (!Player.IsPushable(World)) return false;               // :34-36 !input.isPushable()
		// :38 !level.isClientSide() || input instanceof Player && isLocalPlayer(): the input IS the local
		// player, so the client branch always runs here.
		const FMCPlayerTeam* TheirTeam = SB.TeamOf(MeName);   // :39 input.getTeam() (Scoreboard.getPlayersTeam :283-285)
		const int32 TheirRule = TheirTeam ? TheirTeam->CollisionRule : 0; // :40 null team -> ALWAYS
		if (TheirRule == 1) return false;                     // :41-43 theirCollisionRule == NEVER
		// Team.isAlliedTo (Team.java:15-17): other == null ? false : this == other — the same team.
		const bool bSameTeam = OwnTeam != nullptr && TheirTeam != nullptr && OwnTeam->Name == TheirTeam->Name;
		if ((OwnRule == 3 || TheirRule == 3) && bSameTeam) return false; // :46-47 PUSH_OWN_TEAM + same team -> false
		return (OwnRule != 2 && TheirRule != 2) || bSameTeam; // :48 neither PUSH_OTHER_TEAMS, or same team
	}

}

void MCEntityPush_Tick(FMCEntityStore& Store, const FMCScoreboard& SB, const FMCPhysWorld& World,
	FMCPlayerPhysics& Player, const FString& MeName)
{
	if (!Player.bValid) return;
	const FBox3d PBox = Player.Bounds(); // ClientLevel.java:554 player.getBoundingBox()
	for (auto& Pair : Store.Entities)
	{
		FMCEntityRecord& E = Pair.Value;
		if (E.Eid == Store.PlayerEid) continue;               // :554 player != pusher
		const FString& Type = E.TypeName;
		const bool bBoat = Type.EndsWith(TEXT("boat")) || Type.EndsWith(TEXT("raft")); // Raft extends AbstractBoat (boat package), inherits the tick push
		const bool bLiving = E.IsLiving();
		if (!Type.EndsWith(TEXT("player")) && !bBoat && !bLiving) continue; // the client pushers: RemotePlayer.java:62, AbstractBoat.tick :271, LivingEntity.aiStep :3142
		if (Store.IsEntityFrozen(E)) continue;                // ClientLevel.tickEntities :467-473: a frozen entity skips its whole tick, pushEntities included
		if (Type.EndsWith(TEXT("ender_dragon"))) continue;    // EnderDragon.java:103 noPhysics = true, gated at Entity.java:1920
		if (Type.EndsWith(TEXT("vex"))) continue;             // Vex.java:74-77 noPhysics = true around super.tick(), so aiStep -> pushEntities -> Entity.push runs with noPhysics and the :1920 gate kills the push
		// Pusher box: MCEntity_Box (width, height) stands on Pos, x/z centred (MCBabyDims.h:39-41).
		// Boats inflate (0.2, -0.01, 0.2) before the query (AbstractBoat.java:271).
		if (Type == TEXT("bat") || Type == TEXT("minecraft:bat") || Type.EndsWith(TEXT("armor_stand")) || Type.EndsWith(TEXT("parrot"))) continue; // Bat.java:91-96, ArmorStand.java:176-186, Parrot.java:381-385 push no player
		if (!bBoat && Player.bSleeping) continue;              // LivingEntity.push(Entity) :2341-2345
		if (bBoat && Player.Pos.Y > E.Pos.Y) continue;         // AbstractBoat.push :180-181: only one whose feet are not above the bottom of the boat
		FVector2f Size = MCEntity_Box(E);
		if (bBoat) { Size.X += 0.4f; Size.Y -= 0.02f; }
		const FBox3d EBox(FVector(E.Pos.X - Size.X * 0.5, E.Pos.Y, E.Pos.Z - Size.X * 0.5),
			FVector(E.Pos.X + Size.X * 0.5, E.Pos.Y + Size.Y, E.Pos.Z + Size.X * 0.5));
		// AABB.intersects (Box.java): strict overlap on every axis. Mobs query with their own box
		// (LivingEntity.pushEntities :3202); ClientLevel.getPushableEntities :554 tests the same intersects.
		if (!(EBox.Min.X < PBox.Max.X && EBox.Max.X > PBox.Min.X
			&& EBox.Min.Y < PBox.Max.Y && EBox.Max.Y > PBox.Min.Y
			&& EBox.Min.Z < PBox.Max.Z && EBox.Max.Z > PBox.Min.Z)) continue;
		// EntitySelector.pushableBy(pusher) gate, ClientLevel.java:554 / AbstractBoat.java:271.
		const FMCPlayerTeam* OwnTeam = SB.TeamOf(MCPushHolder(E)); // Entity.getTeam
		if (!MCPushableBy(OwnTeam, OwnTeam ? OwnTeam->CollisionRule : 0, Player, SB, MeName, World)) continue; // :28-31 null team -> ALWAYS
		// Entity.push(Entity) (:1918-1947): this = pusher, entity = the pushed player.
		if (Player.bPassenger && Store.PlayerRideChain.Contains(E.Eid)) continue; // :1919 isPassengerOfSameVehicle (:3709-3711 getRootVehicle == other.getRootVehicle): the player rides this pusher or a vehicle above it
		Player.PushedBy(E.Pos.X, E.Pos.Z, World);                                // :1941-1943 !entity.isVehicle() (the player carries no one client-side) && entity.isPushable()
		// The push back on the pusher (:1937-1939) shows nothing here: the server moves it, and AbstractBoat.tick clears its speed every tick.
	}
}