// Q349: LanServerDetection.java — listen to the LAN ping broadcast, send nothing.
#include "Net/MCLanFinder.h"
#include "SocketSubsystem.h"
#include "HAL/Runnable.h"
#include "HAL/RunnableThread.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformTime.h"
#include "Misc/CoreDelegates.h"
#include "MCUnreal.h"

// LanServerPinger.parseMotd (LanServerPinger.java:66-74); "[MOTD]".length() = 6, null address path handled by the caller.
static FString MCLanParseMotd(const FString& S)
{
	const int32 StartIndex = S.Find(TEXT("[MOTD]"), ESearchCase::CaseSensitive);            // indexOf("[MOTD]") (:67)
	if (StartIndex < 0) return FString(TEXT("missing no"));                                 // (:68-70)
	const int32 EndIndex = S.Find(TEXT("[/MOTD]"), ESearchCase::CaseSensitive, ESearchDir::FromStart, StartIndex + 6); // indexOf("[/MOTD]", startIndex + 6) (:72)
	return EndIndex < StartIndex ? FString(TEXT("missing no")) : S.Mid(StartIndex + 6, EndIndex - StartIndex - 6);     // (:73)
}

// LanServerPinger.parseAddress (LanServerPinger.java:76-94); Java null becomes an empty FString.
static FString MCLanParseAddress(const FString& S)
{
	const int32 EndMotdIndex = S.Find(TEXT("[/MOTD]"), ESearchCase::CaseSensitive);          // indexOf("[/MOTD]") (:77)
	if (EndMotdIndex < 0) return FString();                                                  // (:78-80) null
	const int32 SecondEndMotd = S.Find(TEXT("[/MOTD]"), ESearchCase::CaseSensitive, ESearchDir::FromStart, EndMotdIndex + 7); // (:82) "[/MOTD]".length() = 7
	if (SecondEndMotd >= 0) return FString();                                                // (:83-85) null
	const int32 StartIndex = S.Find(TEXT("[AD]"), ESearchCase::CaseSensitive, ESearchDir::FromStart, EndMotdIndex + 7);       // indexOf("[AD]", endMotd + 7) (:87)
	if (StartIndex < 0) return FString();                                                    // (:88-90) null
	const int32 EndIndex = S.Find(TEXT("[/AD]"), ESearchCase::CaseSensitive, ESearchDir::FromStart, StartIndex + 4);          // indexOf("[/AD]", startIndex + "[AD]".length()) (:92)
	return EndIndex < StartIndex ? FString() : S.Mid(StartIndex + 4, EndIndex - StartIndex - 4); // (:93)
}

FCMLanFinder::~FCMLanFinder() { Stop(); }

void FCMLanFinder::Start()
{
	if (ThreadHandle) return; // already listening
	{ FScopeLock Scope(&Lock); Servers.Reset(); bDirty = false; } // JoinMultiplayerScreen.init: a new LanServerList
	static bool bExitHook = false; if (!bExitHook) { bExitHook = true; FCoreDelegates::OnPreExit.AddRaw(this, &FCMLanFinder::Stop); } // never leave the thread to the static destructor
	ISocketSubsystem* SS = ISocketSubsystem::Get(PLATFORM_SOCKETSUBSYSTEM);
	Socket = TUniquePtr<FSocket>(SS->CreateSocket(NAME_DGram, TEXT("MCLanFinder"), false));
	Socket->SetReuseAddr(true);   // MulticastSocket allows rebinding (LanServerDetection.java:31)
	Socket->SetNonBlocking(true); // the Java socket blocks with a 5 s timeout (:33); polling keeps Stop responsive
	TSharedRef<FInternetAddr> Bind = SS->CreateInternetAddr();
	Bind->SetPort(4445);          // LanServerDetection.java:31, LanServerPinger.java:18
	Bind->SetIp(0);               // wildcard bind, like MulticastSocket before joinGroup (:34)
	if (!Socket->Bind(*Bind))
	{
		UE_LOG(LogMCUnreal, Warning, TEXT("Q349: LAN finder could not bind 4445"));
		Socket.Reset();
		return;
	}
	TSharedRef<FInternetAddr> Group = SS->CreateInternetAddr();
	Group->SetIp(0xE000023C);     // 224.0.2.60 (LanServerDetection.java:32; LanServerPinger.java:17 MULTICAST_GROUP)
	Socket->JoinMulticastGroup(*Group); // socket.joinGroup(pingGroup) (LanServerDetection.java:34)
	Thread = MakeUnique<FThread>(*this);
	ThreadHandle.Reset(FRunnableThread::Create(Thread.Get(), TEXT("MCLanFinder"), 0, TPri_Normal)); // Create returns a raw FRunnableThread*
	if (!ThreadHandle) // start failed: the Java catch leaves lanServerDetector unset (JoinMultiplayerScreen.java:58-60)
	{
		UE_LOG(LogMCUnreal, Warning, TEXT("Q349: LAN finder thread failed to start"));
		Thread.Reset();
		Socket->Close();
		Socket.Reset();
	}
}

void FCMLanFinder::Stop()
{
	if (ThreadHandle) // the run loop ends on bStop, then leaveGroup + close like LanServerDetector.run (:58-63)
	{
		Thread->bStop = true;
		ThreadHandle->WaitForCompletion();
		ThreadHandle.Reset();
		Thread.Reset();
	}
	if (Socket.IsValid())
	{
		TUniquePtr<FSocket> S = MoveTemp(Socket);
		TSharedRef<FInternetAddr> Group = ISocketSubsystem::Get(PLATFORM_SOCKETSUBSYSTEM)->CreateInternetAddr();
		Group->SetIp(0xE000023C); // 224.0.2.60
		S->LeaveMulticastGroup(*Group); // socket.leaveGroup(pingGroup) (LanServerDetection.java:59)
		S->Close();                   // socket.close() (:63)
	}
}

TArray<FMCLanServerEntry> FCMLanFinder::TakeDirtyServers()
{
	FScopeLock Scope(&Lock);
	if (!bDirty) return TArray<FMCLanServerEntry>(); // null when clean (LanServerDetection.java:74-78)
	bDirty = false;                                  // isDirty = false (:75)
	return Servers;                                  // :73
}

TArray<FMCLanServerEntry> FCMLanFinder::GetAll() const
{
	FScopeLock Scope(&Lock);
	return Servers;
}

// LanServerList.addServer (LanServerDetection.java:81-101): parse, prefix the sender host, dedup by address.
void FCMLanFinder::AddServer(const FString& PingData, const FString& HostAddress)
{
	const FString Motd = MCLanParseMotd(PingData);   // LanServerPinger.parseMotd (:82)
	FString Address = MCLanParseAddress(PingData);   // LanServerPinger.parseAddress (:83)
	if (Address.IsEmpty()) return;                   // address != null (:84)
	Address = HostAddress + TEXT(":") + Address;     // socketAddress.getHostAddress() + ":" + address (:85)
	const int64 NowMs = (int64)(FPlatformTime::Seconds() * 1000.0); // Util.getMillis (LanServer.java:13)
	FScopeLock Scope(&Lock);
	for (FMCLanServerEntry& S : Servers)
		if (S.Address == Address) { S.PingTime = NowMs; return; } // server.updatePingTime(), found = true (:88-95)
	FMCLanServerEntry New;
	New.Motd = Motd;
	New.Address = Address;
	New.PingTime = NowMs;
	Servers.Add(MoveTemp(New)); // :97
	bDirty = true;              // isDirty = true (:98)
}

// LanServerDetector.run (LanServerDetection.java:38-56): a 1024-byte buffer, receive until interrupted.
uint32 FCMLanFinder::FThread::Run()
{
	TArray<uint8> Buf;
	Buf.SetNumZeroed(1024); // byte[] buf = new byte[1024] (:39)
	ISocketSubsystem* SS = ISocketSubsystem::Get(PLATFORM_SOCKETSUBSYSTEM);
	while (!bStop)
	{
		if (!Owner.Socket.IsValid()) break; // the socket failed to open
		uint32 Pending = 0;
		if (!Owner.Socket->HasPendingData(Pending) || Pending <= 0) { FPlatformProcess::Sleep(0.02f); continue; } // the Java receive with 5 s timeout (:33,44-47)
		TArray<uint8> Msg;
		Msg = Buf;                                            // :42
		TSharedRef<FInternetAddr> Sender = SS->CreateInternetAddr();
		int32 ReceivedBytes = 0;
		if (!Owner.Socket->RecvFrom(Msg.GetData(), Msg.Num(), ReceivedBytes, *Sender)) break; // IOException -> LOGGER.error + break (:48-51)
		Msg.SetNum(ReceivedBytes);                            // packet.getLength() (:53)
		const FString Received = FString(FUTF8ToTCHAR(reinterpret_cast<const ANSICHAR*>(Msg.GetData()), ReceivedBytes)); // :53
		FString SenderIp;
		FString SenderPort;
		Sender->ToString(true).Split(TEXT(":"), &SenderIp, &SenderPort); // packet.getAddress() host (:54-55), IPv4 multicast only
		Owner.AddServer(Received, SenderIp); // serverList.addServer(received, packet.getAddress()) (:55)
	}
	return 0;
}