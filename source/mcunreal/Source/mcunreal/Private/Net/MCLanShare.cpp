// Q389: LAN publish of the own world. The own server does it itself, as IntegratedServer.publishServer does (tools/ownserver); here is only the call. The relay below is for -mcpaper:
// IntegratedServer.publishServer/unpublishServer (c264 client/server/IntegratedServer.java:269-287, 377-410) and the LanServerPinger broadcast (client/server/LanServerPinger.java) in front of
// the Paper server, which keeps listening on 127.0.0.1 only.
#include "Net/MCLanShare.h"
#include "MCUnreal.h" // LogMCUnreal
#include "Net/MCServerPacks.h" // MCOwnWorldPort
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "HAL/PlatformProcess.h" // FPlatformProcess::Sleep
#include "HAL/PlatformTime.h"    // FPlatformTime::Seconds (MCLanFinder.cpp:7 include)
#include "Windows/AllowWindowsPlatformTypes.h"
#include <Winsock2.h>
#include "Windows/HideWindowsPlatformTypes.h"

#include "Net/MCServerSleep.h"
#include "Net/MCOwnServer.h"

FMCLanShare GMCLanShare;

int32 MCOwnWorldPort()
{
	static const int32 P = [] { int32 N = 25600; FParse::Value(FCommandLine::Get(), TEXT("-mc.worldport="), N); return N; }();
	return P;
}
FString MCOwnWorldKey() { return FString::Printf(TEXT("127.0.0.1:%d"), MCOwnWorldPort()); }

static sockaddr_in MCLocalAddr(int32 Port)
{
	sockaddr_in A = {}; A.sin_family = AF_INET; A.sin_addr.s_addr = inet_addr("127.0.0.1"); A.sin_port = htons((uint16)Port);
	return A;
}
bool MCLocalPortFree(int32 Port)
{
	WSADATA W; WSAStartup(MAKEWORD(2, 2), &W);
	const SOCKET S = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP); if (S == INVALID_SOCKET) return true;
	BOOL Ex = 1; setsockopt(S, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, (const char*)&Ex, sizeof(Ex));
	const sockaddr_in A = MCLocalAddr(Port); const bool bFree = bind(S, (const sockaddr*)&A, sizeof(A)) == 0;
	closesocket(S); return bFree;
}
FString MCLocalConsole(int32 Port, const char* Password, const char* Command)
{
	TOptional<MCServerSleep::FHold> Awake; if (Port == MCOwnWorldPort() + 1) Awake.Emplace(); // the own world may be paused
	WSADATA W; WSAStartup(MAKEWORD(2, 2), &W);
	const SOCKET S = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP); if (S == INVALID_SOCKET) return FString();
	const DWORD Ms = 2000; setsockopt(S, SOL_SOCKET, SO_RCVTIMEO, (const char*)&Ms, sizeof(Ms));
	const sockaddr_in A = MCLocalAddr(Port); FString Answer;
	auto Ask = [S](int32 Type, const char* Text, FString& Out) // RconClient.java: length, id, type, text, two zeros; an id of -1 = refused
	{
		const int32 N = FCStringAnsi::Strlen(Text), Head[3] = { N + 10, 7, Type };
		TArray<uint8> B; B.Append((const uint8*)Head, 12); B.Append((const uint8*)Text, N); B.AddZeroed(2);
		if (send(S, (const char*)B.GetData(), B.Num(), 0) != B.Num()) return false;
		uint8 In[4110]; int32 Have = 0, Need = 4;
		while (Have < Need)
		{
			const int32 R = recv(S, (char*)In + Have, Need - Have, 0); if (R <= 0) return false;
			Have += R;
			if (Have == 4) { int32 L; FMemory::Memcpy(&L, In, 4); if (L < 10 || L > 4106) return false; Need = 4 + L; }
		}
		int32 Id; FMemory::Memcpy(&Id, In + 4, 4); In[Need - 1] = 0; Out = UTF8_TO_TCHAR((const char*)In + 12);
		return Id == 7;
	};
	if (connect(S, (const sockaddr*)&A, sizeof(A)) == 0 && Ask(3, Password, Answer)) { if (!Ask(2, Command, Answer)) Answer.Empty(); }
	else Answer.Empty();
	closesocket(S); return Answer;
}

FMCLanShare::~FMCLanShare() { Stop(); }

// startTcpServerListener(null, port) (IntegratedServer.java:274) + the pinger' LanServerPinger.java:31
// Both non blocking (FIONBIO, the MCTransport.cpp:79-81 pattern); the Run loop decides when to accept/recv/send via select.
bool FMCLanShare::FThread::Open(const int32 PortIn)
{
	WSADATA WsaData;
	WSAStartup(MAKEWORD(2, 2), &WsaData); // FMCTransport.cpp:12-13 pattern; harmless when already up
	ListenSock = (uint64)socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
	if (ListenSock == (uint64)INVALID_SOCKET) return false; // IOException -> publishServer false (IntegratedServer.java:281-283)
	sockaddr_in ListenAddr = {};
	ListenAddr.sin_family = AF_INET;
	ListenAddr.sin_addr.s_addr = INADDR_ANY; // startTcpServerListener(null, ...): all addresses
	ListenAddr.sin_port = htons((uint16)PortIn);
	if (bind((SOCKET)ListenSock, (const sockaddr*)&ListenAddr, sizeof(ListenAddr)) != 0 || listen((SOCKET)ListenSock, 4) != 0)
	{
		closesocket((SOCKET)ListenSock);
		ListenSock = 0;
		return false;
	}
	u_long NonBlocking = 1;
	ioctlsocket((SOCKET)ListenSock, FIONBIO, &NonBlocking);
	PingSock = (uint64)socket(AF_INET, SOCK_DGRAM, 0); // LanServerPinger.java:31
	if (PingSock == (uint64)INVALID_SOCKET)
	{
		closesocket((SOCKET)ListenSock);
		ListenSock = 0;
		return false;
	}
	ioctlsocket((SOCKET)PingSock, FIONBIO, &NonBlocking);
	return true;
}

// stopTcpServerListener (IntegratedServer.java:399) + every relay pair: both sides closed (the card). Runs on the thread's exit.
void FMCLanShare::FThread::CloseAll()
{
	for (FMCRelayConn& C : Conns)
	{
		if (C.Client) closesocket((SOCKET)C.Client);
		if (C.Up) closesocket((SOCKET)C.Up);
		C.Client = 0;
		C.Up = 0;
	}
	Conns.Reset();
	if (PingSock) { closesocket((SOCKET)PingSock); PingSock = 0; }
	if (ListenSock) { closesocket((SOCKET)ListenSock); ListenSock = 0; }
}

uint32 FMCLanShare::FThread::Run()
{
	// createPingString (LanServerPinger.java:62-64): "[MOTD]" + motd + "[/MOTD][AD]" + address + "[/AD]"; the address is
	// Integer.toString(port) (IntegratedServer.java:277), the motd the server's (server.properties has no motd key,
	// MCMainMenu.cpp:1788-1789, so Paper's default "A Minecraft Server", DedicatedServerProperties.java:61).
	const FString PingText = FString::Printf(TEXT("[MOTD]%s[/MOTD][AD]%d[/AD]"), *Owner.Motd, Owner.Port);
	FTCHARToUTF8 PingConv(*PingText); // pingString.getBytes(StandardCharsets.UTF_8) (LanServerPinger.java:37)
	TArray<uint8> PingBytes;
	PingBytes.Append((const uint8*)PingConv.Get(), PingConv.Length());
	while (!bStop)
	{
		const int64 NowMs = (int64)(FPlatformTime::Seconds() * 1000.0); // Util.getMillis equivalent (MCLanFinder.cpp:107 pattern)
		if (PingSock && NowMs - LastPingMs >= 1500) // send, then sleep 1500 (LanServerPinger.java:39-53, PING_INTERVAL :19)
		{
			sockaddr_in Group = {};
			Group.sin_family = AF_INET;
			Group.sin_addr.s_addr = inet_addr("224.0.2.60"); // MULTICAST_GROUP (LanServerPinger.java:17,41-42)
			Group.sin_port = htons(4445);                    // PING_PORT (LanServerPinger.java:18,42)
			sendto((SOCKET)PingSock, (const char*)PingBytes.GetData(), PingBytes.Num(), 0, (const sockaddr*)&Group, sizeof(Group));
			LastPingMs = NowMs;
		}
		fd_set ReadSet, WriteSet;
		FD_ZERO(&ReadSet);
		FD_ZERO(&WriteSet);
		bool bAnyWrite = false;
		if (ListenSock) FD_SET((SOCKET)ListenSock, &ReadSet);
		for (FMCRelayConn& C : Conns)
		{
			if (C.Client && C.ToServer.Num() < 65536) FD_SET((SOCKET)C.Client, &ReadSet); // a full buffer waits for the other side to drain
			if (C.Up && C.ToClient.Num() < 65536) FD_SET((SOCKET)C.Up, &ReadSet);
			if (C.Up && C.ToServer.Num() > 0) { FD_SET((SOCKET)C.Up, &WriteSet); bAnyWrite = true; }
			if (C.Client && C.ToClient.Num() > 0) { FD_SET((SOCKET)C.Client, &WriteSet); bAnyWrite = true; }
		}
		timeval PollTimeout = {};
		PollTimeout.tv_usec = 25000; // 25 ms poll: responsive Stop and relay without busy-spinning (MCTransport.cpp:130-134 pattern)
		select(0, &ReadSet, bAnyWrite ? &WriteSet : nullptr, nullptr, &PollTimeout);
		if (ListenSock && FD_ISSET((SOCKET)ListenSock, &ReadSet))
		{
			for (;;)
			{
				sockaddr_in FromAddr = {};
				int FromLen = sizeof(FromAddr);
				const SOCKET ClientSock = accept((SOCKET)ListenSock, (sockaddr*)&FromAddr, &FromLen);
				if (ClientSock == INVALID_SOCKET) break; // non blocking: no more pending connections
				if (Conns.Num() >= 8) { closesocket(ClientSock); continue; } // at most 8 connections (the card)
				SOCKET UpSock = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
				if (UpSock == INVALID_SOCKET) { closesocket(ClientSock); continue; }
				sockaddr_in Target = {}; // every connection passes on to the bundled Paper server
				Target.sin_family = AF_INET;
				Target.sin_addr.s_addr = inet_addr("127.0.0.1");
				Target.sin_port = htons((uint16)MCOwnWorldPort()); // the own world; the server and its settings stay untouched
				if (connect(UpSock, (const sockaddr*)&Target, sizeof(Target)) != 0) { closesocket(UpSock); closesocket(ClientSock); continue; }
				u_long ConnNonBlocking = 1; // both sides non blocking from here on
				ioctlsocket(ClientSock, FIONBIO, &ConnNonBlocking);
				ioctlsocket(UpSock, FIONBIO, &ConnNonBlocking);
				FMCRelayConn NewConn;
				NewConn.Client = (uint64)ClientSock;
				NewConn.Up = (uint64)UpSock;
				Conns.Add(MoveTemp(NewConn));
			}
		}
		for (int32 I = Conns.Num() - 1; I >= 0; --I)
		{
			FMCRelayConn& C = Conns[I];
			bool bDead = false;
			// client -> Paper: read while the 64 KB buffer has room (a full buffer is backpressure, not a close)
			if (C.Client && FD_ISSET((SOCKET)C.Client, &ReadSet))
			{
				if (C.ToServer.Num() >= 65536) { /* full: read again next tick */ }
				else
				{
					uint8 RecvBuf[65536];
					const int32 Room = 65536 - C.ToServer.Num();
					const int N = recv((SOCKET)C.Client, (char*)RecvBuf, Room, 0);
					if (N > 0) C.ToServer.Append(RecvBuf, N);
					else if (N == 0) bDead = true; // the client closed
					else
					{
						const int Err = WSAGetLastError();
						if (Err != WSAEWOULDBLOCK && Err != WSAEINTR) bDead = true;
					}
				}
			}
			// Paper -> client
			if (C.Up && FD_ISSET((SOCKET)C.Up, &ReadSet))
			{
				if (C.ToClient.Num() >= 65536) { /* full: read again next tick */ }
				else
				{
					uint8 RecvBuf[65536];
					const int32 Room = 65536 - C.ToClient.Num();
					const int N = recv((SOCKET)C.Up, (char*)RecvBuf, Room, 0);
					if (N > 0) C.ToClient.Append(RecvBuf, N);
					else if (N == 0) bDead = true; // the server closed
					else
					{
						const int Err = WSAGetLastError();
						if (Err != WSAEWOULDBLOCK && Err != WSAEINTR) bDead = true;
					}
				}
			}
			// pending sends, partial sends kept in the buffer (the card)
			if (C.Up && C.ToServer.Num() > 0 && FD_ISSET((SOCKET)C.Up, &WriteSet))
			{
				const int32 Chunk = FMath::Min(C.ToServer.Num(), 65536);
				const int Sent = send((SOCKET)C.Up, (const char*)C.ToServer.GetData(), Chunk, 0);
				if (Sent > 0) C.ToServer.RemoveAt(0, Sent);
				else if (Sent == SOCKET_ERROR)
				{
					const int Err = WSAGetLastError();
					if (Err != WSAEWOULDBLOCK && Err != WSAEINTR) bDead = true;
				}
			}
			if (C.Client && C.ToClient.Num() > 0 && FD_ISSET((SOCKET)C.Client, &WriteSet))
			{
				const int32 Chunk = FMath::Min(C.ToClient.Num(), 65536);
				const int Sent = send((SOCKET)C.Client, (const char*)C.ToClient.GetData(), Chunk, 0);
				if (Sent > 0) C.ToClient.RemoveAt(0, Sent);
				else if (Sent == SOCKET_ERROR)
				{
					const int Err = WSAGetLastError();
					if (Err != WSAEWOULDBLOCK && Err != WSAEINTR) bDead = true;
				}
			}
			if (bDead) // both sides closed when one closes (the card)
			{
				closesocket((SOCKET)C.Client);
				closesocket((SOCKET)C.Up);
				Conns.RemoveAt(I);
			}
		}
	}
	CloseAll();
	return 0;
}

bool FMCLanShare::Start(const int32 PortIn, const FString& MotdIn)
{
	if (bIsOpen) return false; // publishServer: scope != OFF && !isPublished (IntegratedServer.java:270,284-286)
	if (!MCOwnServer::IsPaper()) // the server listens and calls for itself; it knows its own motd
	{
		if (!MCOwnServer::Call(FString::Printf(TEXT("@publish %d"), PortIn)).StartsWith(TEXT("published "))) return false;
		bIsOpen = true; Port = PortIn; return true;
	}
	Port = PortIn;             // publishedPort = port (:276)
	Motd = MotdIn;
	Thread = MakeUnique<FThread>(*this);
	if (!Thread->Open(PortIn)) // IOException -> false (:281-283)
	{
		Thread.Reset();
		Port = -1;
		return false;
	}
	ThreadHandle.Reset(FRunnableThread::Create(Thread.Get(), TEXT("MCLanShare"), 0, TPri_Normal)); // Create returns a raw pointer (MCLanFinder.cpp:57)
	if (!ThreadHandle)
	{
		Thread->CloseAll();
		Thread.Reset();
		Port = -1;
		return false;
	}
	bIsOpen = true; // isPublished (the scope goes LAN in the caller's chat message path, WOS:579-588)
	return true;
}

void FMCLanShare::Stop()
{
	if (ThreadHandle) // end the thread, then everything it holds is closed by Run's CloseAll on exit
	{
		Thread->bStop = true;
		ThreadHandle->WaitForCompletion();
		ThreadHandle.Reset();
		Thread.Reset();
	}
	bIsOpen = false; // teardownPublishedState (IntegratedServer.java:377-381)
	Port = -1;       // publishedPort = -1 (:379)
}