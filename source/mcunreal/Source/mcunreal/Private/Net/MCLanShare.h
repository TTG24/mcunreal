// Opens the own world to others in the same network.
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

	bool Start(int32 PortIn, const FString& MotdIn);
	void Stop();

	bool bIsOpen = false;
	int32 Port = -1;

private:
	class FThread : public FRunnable
	{
	public:
		explicit FThread(FMCLanShare& InOwner) : Owner(InOwner) {}
		uint32 Run() override;
		void Stop() override { bStop = true; }
		bool Open(int32 PortIn);
		void CloseAll();

		std::atomic<bool> bStop{ false };
		FMCLanShare& Owner;
		uint64 ListenSock = 0;        // the TCP listener; 0 = none
		uint64 PingSock = 0;          // the unbound UDP socket of the pinger
		int64 LastPingMs = -1500;
		TArray<FMCRelayConn> Conns;
	};

	FString Motd;

	TUniquePtr<FThread> Thread;
	TUniquePtr<FRunnableThread> ThreadHandle; // Create returns a raw FRunnableThread* (MCLanFinder.cpp:57 pattern)
};

extern FMCLanShare GMCLanShare;
bool MCLocalPortFree(int32 Port);                                              // nothing listens on it
FString MCLocalConsole(int32 Port, const char* Password, const char* Command); // one remote console command on this computer; empty = no answer