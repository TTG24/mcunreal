// A line to a server: sends and receives bytes on a thread of its own.
#pragma once

#include "CoreMinimal.h"
#include "HAL/Runnable.h"
#include "HAL/RunnableThread.h"
#include "Windows/AllowWindowsPlatformTypes.h"
#include <Winsock2.h>
#include "Windows/HideWindowsPlatformTypes.h"

// Raw TCP transport for the Minecraft protocol (26.4 dropped RakNet — plain Netty TCP).
//
// Single IO thread owns the socket for BOTH recv and send (select-based, non-blocking socket).
// The game thread never touches the socket directly — it enqueues outbound frames into a
// lock-protected queue that the IO thread drains. This avoids the Windows synchronous-socket
// pathology where a pending blocking recv() on one thread stalls send() on another thread
// (observed: 17-byte send() blocked a full 30s until the server's FIN unblocked it).

class FMCTransport : public FRunnable
{
public:
	FMCTransport();
	~FMCTransport();

	bool Connect(const FString& Host, uint16 Port);
	// The two halves of Connect: Open blocks and may run on any thread; Adopt (game thread) takes the open socket over and starts the IO thread.
	static SOCKET Open(const FString& Host, uint16 Port, FString* Why = nullptr); // Why: the message of the exception that Java would have thrown
	static void Discard(SOCKET S);
	bool Adopt(SOCKET S, const FString& Host, uint16 Port);
	void Close();
	bool IsConnected() const { return bSocketOpen.load(); }

	// Game thread: drain received raw bytes
	void PollReceived(TArray<uint8>& OutBytes);
	// Game thread: enqueue raw bytes for the IO thread to send (never blocks on the socket)
	bool SendRaw(const uint8* Data, int32 Size);

	virtual uint32 Run() override;
	virtual void Stop() override { bStopThread = true; }

private:
	virtual bool Init() override { return true; }

	SOCKET Socket = INVALID_SOCKET;
	std::atomic<bool> bSocketOpen{ false };
	std::atomic<bool> bStopThread{ false };
	FRunnableThread* Thread = nullptr;

	FCriticalSection QueueLock;
	TArray<uint8> RecvQueue;

	FCriticalSection SendLock;
	TArray<uint8> SendQueue;      // pending outbound bytes (framed)
	int32 SendQueueOffset = 0;    // how much of SendQueue has been handed to the socket
};