#pragma once

#include "CoreMinimal.h"
#include "Templates/Function.h"
#include <atomic>
#include "Gui/MCGuiOps.h" // FMCRichText

class FMCTransport;

// One ServerStatus.Players.sample entry: NameAndId (NameAndId.java:11-13, id UUID string + name).
struct FMCStatusSample
{
	FString Id;
	FString Name;
};

// The ServerStatus record of ClientboundStatusResponsePacket (ServerStatus.java:17-24).
struct FMCServerStatus
{
	bool bOk = false;
	FString ErrorTextKey;               // failure: "multiplayer.status.cannot_connect", drawn in red -65536 (ServerStatusPinger.java:46)
	bool bUnreachable = false;          // the connect itself failed: state UNREACHABLE (ServerSelectionList.pingIfNeeded catch); else Java leaves the state at PINGING
	FMCRichText Description;            // description Component, lenientOptional default CommonComponents.EMPTY (ServerStatus.java:27)
	bool bHasPlayers = false;           // players lenientOptionalFieldOf (ServerStatus.java:28)
	int32 MaxPlayers = 0;               // Players.CODEC INT fieldOf "max" (ServerStatus.java:57)
	int32 OnlinePlayers = 0;            // Players.CODEC INT fieldOf "online" (ServerStatus.java:58)
	TArray<FMCStatusSample> Sample;     // Players.CODEC lenientOptionalFieldOf "sample", default empty (ServerStatus.java:59)
	bool bHasVersion = false;           // version lenientOptionalFieldOf (ServerStatus.java:29); absent client-side means "multiplayer.status.old", protocol 0 (ServerStatusPinger.java:83-84)
	FString VersionName;                // Version.CODEC STRING fieldOf "name" (ServerStatus.java:67)
	int32 VersionProtocol = 0;          // Version.CODEC INT fieldOf "protocol" (ServerStatus.java:67)
	TArray<uint8> Favicon;              // favicon "data:image/png;base64," prefix stripped, base64-decoded to PNG bytes (ServerStatus.java:37-52)
	bool bEnforcesSecureChat = false;   // Codec.BOOL lenientOptionalFieldOf default false (ServerStatus.java:31)
	FString Contact;                    // Codec.STRING lenientOptionalFieldOf (ServerStatus.java:32)
	int64 PingMs = -1;                  // pong: data.ping = now - pingStart (ServerStatusPinger.java:134-136)
};

// Non-blocking server list ping, several at once with one FMCTransport each (ServerStatusPinger.java:52,63-64).
// Ping() resolves, connects, sends handshake + status request; Tick() drives the reads and pong; the game never waits.
class FMCServerPinger
{
public:
	~FMCServerPinger();

	void Ping(const FString& Address, TFunction<void(const FMCServerStatus&)> Done);
	void Tick();
	void Cancel(); // removeAll (ServerStatusPinger.java:212-224): disconnect and drop, no callback

private:
	struct FJob { std::atomic<bool> bReady{ false }; bool bResolved = false; TUniquePtr<FMCTransport> Transport; ~FJob(); }; // the background part
	struct FPing
	{
		TSharedPtr<FJob, ESPMode::ThreadSafe> Job; // look up and connect, never on the game thread
		TUniquePtr<FMCTransport> Transport;
		double LastData = 0;            // read timeout 30 s (Connection.java ReadTimeoutHandler)
		FString Host;
		uint16 Port = 25565;            // ServerAddress.parseString withDefaultPort(25565) (ServerAddress.java:72)
		TArray<uint8> Buf;              // received bytes not yet consumed as packets
		bool bReceivedPing = false;     // receivedPing (ServerStatusPinger.java:73,76)
		bool bSuccess = false;          // success (ServerStatusPinger.java:120)
		bool bDone = false;
		int64 PingStart = 0;            // pingStart (ServerStatusPinger.java:118)
		FMCServerStatus Status;
		TFunction<void(const FMCServerStatus&)> Done;
	};

	TArray<TUniquePtr<FPing>> Pings;
};

FMCRichText MCStatus_ComponentFromJson(const FString& Json); // a text component sent as JSON (login disconnect)
