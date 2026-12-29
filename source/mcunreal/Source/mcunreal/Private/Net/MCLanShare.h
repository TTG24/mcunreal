// Q389: the own world open to LAN: bIsOpen and Port say what the server says (Net/MCOwnServer.cpp keeps them), Start asks it to open. The rest is for -mcpaper only,
// whose server cannot do it: LAN publish of the own world (Paper server on 127.0.0.1:25600) — IntegratedServer.publishServer/unpublishServer
// (c264 client/server/IntegratedServer.java:269-287,377-410) with the LanServerPinger broadcast (client/server/LanServerPinger.java).
// One TCP listener on all addresses at Port relays every connection to 127.0.0.1:25600 in both directions; the ping goes out by UDP
// multicast every 1.5 s. Started only from the WorldOptions LAN row apply, stopped when the player leaves the world and at program end.
#pragma once

#include "CoreMinimal.h"
#include "HAL/Runnable.h"
#include "HAL/RunnableThread.h"
#include <atomic>

// One relayed connection: the accepted LAN client and its upstream socket to 127.0.0.1:25600, plus the pending
// directions. The 64 KB buffers keep partial sends (SOCKET is UINT_PTR on MSVC, stored as uint64 so the header
// stays free of winsock types, MCTransport.cpp pattern).
struct FMCRelayConn
{
	uint64 Client = 0;
	uint64 Up = 0;
	TArray<uint8> ToServer; // client -> Paper, capped at 65536 bytes
	TArray<uint8> ToClient; // Paper -> client, capped at 65536 bytes
};

class FMCLanShare
{
public:
	~FMCLanShare();

	// publishServer(scope, port) (IntegratedServer.java:269-287): listener on all addresses at PortIn, LanServerPinger
	// started, scope LAN. Already published or a failure -> false (the WOS publish() chat message follows, WOS:579-588).
	bool Start(int32 PortIn, const FString& MotdIn);
	// unpublishServer + teardownPublishedState (IntegratedServer.java:377-381,390-410): end the thread, close everything. The own server closes with the world, or by "@unpublish".
	void Stop();

	bool bIsOpen = false; // isPublished (IntegratedServer.java:270,279): true between Start and Stop
	int32 Port = -1;      // publishedPort (IntegratedServer.java:276,379): the listen port, -1 when not published

private:
	class FThread : public FRunnable // the one thread for listener, relays and pinger (LanServerPinger.java:34-54 folded in)
	{
	public:
		explicit FThread(FMCLanShare& InOwner) : Owner(InOwner) {}
		uint32 Run() override;
		void Stop() override { bStop = true; }
		bool Open(int32 PortIn); // startTcpServerListener(null, port) (:274) + LanServerPinger.java:31
		void CloseAll();         // stopTcpServerListener (:399) + every relay pair closed (both sides when one closes)

		std::atomic<bool> bStop{ false };
		FMCLanShare& Owner;
		uint64 ListenSock = 0;        // the TCP listener; 0 = none
		uint64 PingSock = 0;          // the unbound UDP socket of the pinger
		int64 LastPingMs = -1500;     // first tick pings at once, then every PING_INTERVAL 1500 ms (LanServerPinger.java:19,39-53)
		TArray<FMCRelayConn> Conns;   // at most 8 (the card's cap; Java has none)
	};

	FString Motd; // the server motd of the ping text (IntegratedServer.java IntegratedServer.java:277

	TUniquePtr<FThread> Thread;
	TUniquePtr<FRunnableThread> ThreadHandle; // Create returns a raw FRunnableThread* (MCLanFinder.cpp:57 pattern)
};

extern FMCLanShare GMCLanShare;
bool MCLocalPortFree(int32 Port);                                              // nothing listens on it
FString MCLocalConsole(int32 Port, const char* Password, const char* Command); // one remote console command on this computer; empty = no answer