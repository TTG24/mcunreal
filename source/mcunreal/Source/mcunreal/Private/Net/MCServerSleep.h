// Lets the server of the own world sleep while the game is paused.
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
