// MCPlay.h: the table of packets that come in while playing. Each file adds the readers of its part; a number without one is left out.
#pragma once

#include "Net/MCConnection.h"

using FMCRead = void (*)(UMCConnection& C, FMCReader& R);

struct FMCPlay
{
	static void World(FMCRead* On);     // MCPlayWorld.cpp: chunks, blocks, light, time, weather, sounds, particles
	static void Creatures(FMCRead* On); // MCPlayCreatures.cpp: everything that moves
	static void Player(FMCRead* On);    // MCPlayPlayer.cpp: joining, the own player and what they are shown
	static void Menus(FMCRead* On);     // MCPlayMenus.cpp: containers and stacks
	static bool IsOwn(const UMCConnection& C, int32 Eid) { return Eid == C.JoinGamePlayerId; }
	static FMCEntityRecord* Who(UMCConnection& C, int32 Eid) { return IsOwn(C, Eid) ? &C.Self : C.EntityStore.Find(Eid); } // the own player too
};
