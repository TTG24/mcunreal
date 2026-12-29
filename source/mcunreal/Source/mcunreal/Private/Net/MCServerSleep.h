// Only with -mcpaper; the own server (Net/MCOwnServer.h) pauses itself exactly as Java's does and never sleeps. Remove this file with Paper.
// The pause of the own world (IntegratedServer.tickServer, IntegratedServer.java:145-157, :209-213: while the client pauses, only the connection is
// ticked). Our own world runs in a server program that has no such switch, and /tick freeze leaves the player ticking (TickRateManager.java:63-65),
// so the whole program is put to sleep by the system while a pausing screen is open. Nothing is written into the world for it. It wakes for a moment
// when this client sends something (tickConnection: statistics, options), for console commands, and every 25 seconds, so that neither side takes
// the other for gone (ReadTimeoutHandler(30), keep-alive 30 s, watchdog 60 s); Paper makes up for at most 5 missed ticks then.
#pragma once

#include "CoreMinimal.h"

namespace MCServerSleep
{
	void Want(bool bSleep);                   // any thread; takes effect in the next Frame
	void Frame(TFunctionRef<void()> Ping);    // game thread, every frame; Ping sends a harmless packet, which has to be there before the program wakes
	void Pulse();                             // a packet for the server: let it answer
	struct FHold { FHold(); ~FHold(); };      // the program stays awake while one of these lives (a console command)
	extern bool bQuiet;                       // game thread: the packet sent now needs no answer
}
