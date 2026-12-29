// MCOwnServer.h - the client's side of the own worlds' server: Minecraft's own server code run as Java's IntegratedServer (tools/ownserver, Content/MCUnreal/Data/mcownserver.jar), in a program of its own.
// What Java's client reads from and calls on Minecraft.getSingleplayerServer() goes over one connection to the server's console port on 127.0.0.1: "@pause", "@options", ... there, "@state ..." back whenever
// something changes (OwnServer.command and OwnServer.state). With -mcpaper the own worlds run on the old Paper server instead, and none of this is used.
#pragma once

#include "CoreMinimal.h"

namespace MCOwnServer
{
	struct FState
	{
		bool bPaused = false, bSaving = false; // isPaused, isCurrentlySaving
		bool bLan = false; int32 Port = -1;    // getMultiplayerScope, getPort
		bool bCommands = false, bGuests = false, bForce = true; // worldData.isAllowCommands, getGuestCommandAccess, forceGameMode
		int32 Mode = 0, Difficulty = 2; bool bLocked = false; FString Motd;
		int32 View = -1, Sim = -1, Far = -1;   // the distances the server works with; -1 = not said
	};
	bool IsPaper();                          // -mcpaper
	void Frame(bool bInOwnWorld, bool bPause); // game thread, every frame: keeps the connection, sends the pause and the options, brings the LAN state to GMCLanShare
	void Far(int32 Radius);                  // the distance beyond Java's 32 chunks, 0 = none; said to every new server again
	bool Linked();                           // the state is known
	FState State();
	bool Say(const FString& Command);        // without waiting; false = there is no connection now
	FString Call(const FString& Command);    // waits for the answer (Java calls the server's methods on its own thread as well); empty = no answer
	bool Saving();                           // server != null && server.isCurrentlySaving() (Hud.java:1174-1175)
}
