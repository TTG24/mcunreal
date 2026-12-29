#include "MCTransport.h"
#include "MCUnreal.h"
#include "Windows/AllowWindowsPlatformTypes.h"
#include <Winsock2.h>
#include <ws2tcpip.h>
#include "Windows/HideWindowsPlatformTypes.h"

#pragma comment(lib, "ws2_32.lib")

FMCTransport::FMCTransport()
{
	WSADATA WsaData;
	WSAStartup(MAKEWORD(2, 2), &WsaData);
}

FMCTransport::~FMCTransport()
{
	Close();
}

bool FMCTransport::Connect(const FString& Host, uint16 Port)
{
	const SOCKET S = Open(Host, Port);
	return S != INVALID_SOCKET && Adopt(S, Host, Port);
}

SOCKET FMCTransport::Open(const FString& Host, uint16 Port, FString* Why)
{
	const SOCKET S = WSASocketW(AF_INET, SOCK_STREAM, IPPROTO_TCP, nullptr, 0, WSA_FLAG_NO_HANDLE_INHERIT);
	if (S == INVALID_SOCKET)
	{
		UE_LOG(LogMCUnreal, Error, TEXT("WSASocket failed: %d"), WSAGetLastError());
		return INVALID_SOCKET;
	}
	const int NoDelay = 1; setsockopt(S, IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<const char*>(&NoDelay), sizeof(NoDelay)); // Connection.java: ChannelOption.TCP_NODELAY. Without it Windows keeps a small packet back until the server has confirmed the one before: one more way there and back, in every answer to a keep alive (the ping) and every step

	sockaddr_in Addr{};
	Addr.sin_family = AF_INET;
	if (inet_pton(AF_INET, TCHAR_TO_ANSI(*Host), &Addr.sin_addr) != 1)
	{
		addrinfo Hints{}, *Res = nullptr;
		Hints.ai_family = AF_INET; // the socket is IPv4
		if (getaddrinfo(TCHAR_TO_ANSI(*Host), nullptr, &Hints, &Res) != 0 || !Res)
		{
			UE_LOG(LogMCUnreal, Error, TEXT("DNS resolve failed for %s"), *Host);
			closesocket(S);
			return INVALID_SOCKET;
		}
		Addr = *(sockaddr_in*)Res->ai_addr;
		freeaddrinfo(Res);
	}
	Addr.sin_port = htons(Port); // after the lookup, which fills in port 0

	if (connect(S, (sockaddr*)&Addr, sizeof(Addr)) == SOCKET_ERROR)
	{
		const int32 Code = WSAGetLastError(); UE_LOG(LogMCUnreal, Error, TEXT("connect to %s:%d failed: %d"), *Host, Port, Code);
		if (Why) *Why = FString(Code == WSAECONNREFUSED ? TEXT("Connection refused") : Code == WSAETIMEDOUT ? TEXT("Connection timed out") : Code == WSAEHOSTUNREACH ? TEXT("No route to host") : Code == WSAENETUNREACH ? TEXT("Network is unreachable") : Code == WSAEACCES ? TEXT("Permission denied") : TEXT("Unknown error")) + TEXT(": getsockopt");
		closesocket(S);
		return INVALID_SOCKET;
	}
	return S;
}

void FMCTransport::Discard(SOCKET S)
{
	if (S != INVALID_SOCKET) closesocket(S);
}

bool FMCTransport::Adopt(SOCKET S, const FString& Host, uint16 Port)
{
	// A second Connect() (autojoin and the late-cvar join both fire at boot) used to leave the first IO thread
	// running on the shared Socket member: two threads then recv() one stream and append out of order in bursts
	// (ZFAIL storms, "malformed frame length", the 2026-12-21 14:07:44 ProcessInBuf crash). Join it first.
	Close();
	{
		FScopeLock Lock(&QueueLock);
		RecvQueue.Empty();
	}
	Socket = S;

	// Non-blocking: the IO thread decides when to recv/send via select(); no call ever blocks.
	u_long NonBlocking = 1;
	ioctlsocket(Socket, FIONBIO, &NonBlocking);

	bSocketOpen = true;
	bStopThread = false;
	SendQueue.Empty();
	SendQueueOffset = 0;
	Thread = FRunnableThread::Create(this, TEXT("MCRecvThread"), 0, TPri_AboveNormal);
	UE_LOG(LogMCUnreal, Log, TEXT("TCP connected to %s:%d (IO thread %s)"), *Host, Port, Thread ? TEXT("created") : TEXT("FAILED"));
	return true;
}

void FMCTransport::Close()
{
	bStopThread = true;
	if (Thread)
	{
		Thread->WaitForCompletion();
		delete Thread;
		Thread = nullptr;
	}
	if (Socket != INVALID_SOCKET)
	{
		closesocket(Socket);
		Socket = INVALID_SOCKET;
	}
	bSocketOpen = false;
}

uint32 FMCTransport::Run()
{
	UE_LOG(LogMCUnreal, Log, TEXT("MCTransport IO thread started"));
	uint8 Buf[65536];
	int32 RecvCount = 0;

	while (!bStopThread && bSocketOpen)
	{
		// Determine what we're waiting for
		const bool bHaveSendData = [this]()
		{
			FScopeLock Lock(&SendLock);
			return SendQueueOffset < SendQueue.Num();
		}();

		fd_set ReadSet, WriteSet;
		FD_ZERO(&ReadSet);
		FD_ZERO(&WriteSet);
		FD_SET(Socket, &ReadSet);
		if (bHaveSendData) FD_SET(Socket, &WriteSet);

		timeval Timeout{};
		Timeout.tv_sec = 0;
		Timeout.tv_usec = 50000; // 50ms — responsive without busy-spinning

		const int SelRet = select(0, &ReadSet, bHaveSendData ? &WriteSet : nullptr, nullptr, &Timeout);
		if (SelRet == SOCKET_ERROR)
		{
			const int Err = WSAGetLastError();
			if (Err != WSAEINTR && !bStopThread)
			{
				UE_LOG(LogMCUnreal, Warning, TEXT("select error %d"), Err);
				bSocketOpen = false;
			}
			break;
		}

		// --- Receive ---
		if (SelRet > 0 && FD_ISSET(Socket, &ReadSet))
		{
			while (true)
			{
				const int Received = recv(Socket, reinterpret_cast<char*>(Buf), sizeof(Buf), 0);
				if (Received > 0)
				{
					++RecvCount;
					if (RecvCount <= 3)
					{
						UE_LOG(LogMCUnreal, Log, TEXT("IO thread got %d bytes (recv #%d)"), Received, RecvCount);
					}
					FScopeLock Lock(&QueueLock);
					RecvQueue.Append(Buf, Received);
				}
				else if (Received == 0)
				{
					UE_LOG(LogMCUnreal, Log, TEXT("Server closed connection"));
					bSocketOpen = false;
					break;
				}
				else
				{
					const int Err = WSAGetLastError();
					if (Err != WSAEWOULDBLOCK)
					{
						if (!bStopThread) UE_LOG(LogMCUnreal, Warning, TEXT("recv error %d"), Err);
						bSocketOpen = false;
					}
					break; // EWOULDBLOCK: drained, or error: dead
				}
			}
			if (!bSocketOpen) break;
		}

		// --- Send ---
		if (bSocketOpen && SelRet > 0 && FD_ISSET(Socket, &WriteSet))
		{
			FScopeLock Lock(&SendLock);
			while (SendQueueOffset < SendQueue.Num())
			{
				const int Result = send(Socket, reinterpret_cast<const char*>(SendQueue.GetData()) + SendQueueOffset,
					SendQueue.Num() - SendQueueOffset, 0);
				if (Result == SOCKET_ERROR)
				{
					const int Err = WSAGetLastError();
					if (Err == WSAEWOULDBLOCK) break; // buffer full; retry next writable
					UE_LOG(LogMCUnreal, Error, TEXT("send failed: %d"), Err);
					bSocketOpen = false;
					break;
				}
				SendQueueOffset += Result;
			}
			if (SendQueueOffset >= SendQueue.Num())
			{
				SendQueue.Empty();
				SendQueueOffset = 0;
			}
		}
	}

	bSocketOpen = false;
	return 0;
}

void FMCTransport::PollReceived(TArray<uint8>& OutBytes)
{
	FScopeLock Lock(&QueueLock);
	if (RecvQueue.Num() > 0)
	{
		OutBytes.Append(RecvQueue);
		RecvQueue.Empty();
	}
}

bool FMCTransport::SendRaw(const uint8* Data, int32 Size)
{
	if (Socket == INVALID_SOCKET) return false;
	FScopeLock Lock(&SendLock);
	SendQueue.Append(Data, Size);
	return true;
}