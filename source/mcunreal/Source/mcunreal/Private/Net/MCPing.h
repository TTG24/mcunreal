// MCPing.h — Q204: the legacy server ping (c264 net/minecraft/client/multiplayer/LegacyServerPinger.java),
// the fallback ServerStatusPinger.java:144 starts when the 26.4 status ping fails. The old blocking
// MCPingServer is gone: the list uses FMCServerPinger (Net/MCServerPinger.h), the non-blocking port of
// ServerStatusPinger.java, which is the better of the two (never blocks the game thread, like Java).
//
// Wire (LegacyServerPinger.java:24-46 channelActive; LegacyProtocolUtils.java):
//   TCP connect (resolved address)
//   send: 0xFE GET_INFO_PACKET_ID, 0x01 version, 0xFA CUSTOM_PAYLOAD_PACKET_ID,
//         legacy string "MC|PingHost" (short BE char count + UTF-16BE), short BE payload size
//         (patched after), 0x7F FAKE_PROTOCOL_VERSION, legacy string host (as typed), int BE port
//   recv: first byte; when 255 (DISCONNECT_PACKET_ID) a legacy string follows (readLegacyString:
//         short BE char count + UTF-16BE bytes); split on '\0' limit 6 (LegacyServerPinger.java:14,52);
//         split[0] must equal "§1" (:53), then protocol Mth.getInt(split[1],0) (:54), version (:55),
//         motd (:56), players Mth.getInt(split[4],-1) (:57), max Mth.getInt(split[5],-1) (:58);
//         the channel closes after the first message either way (:63); failures just close (:67-69).
#pragma once

#include "CoreMinimal.h"
#include "Templates/Function.h"
#include <atomic>

class FMCTransport;

// One legacy ServerListPing answer (LegacyServerPinger.java:53-59).
struct FMCLegacyPingResult
{
	bool bOk = false;            // false = connect failed or the answer was not a "§1" ping reply
	int32 Protocol = 0;          // Mth.getInt(split[1], 0) (:54)
	FString Version;             // split[2] game version (:55)
	FString Motd;                // split[3] (§-coded) (:56)
	int32 Players = -1;          // Mth.getInt(split[4], -1) (:57)
	int32 MaxPlayers = -1;       // Mth.getInt(split[5], -1) (:58)
};

// Non-blocking, one FMCTransport per ping with the resolve+connect on a background thread
// (the FMCServerPinger pattern); Tick() drives the read, the game thread never waits.
class FMCLegacyPinger
{
public:
	~FMCLegacyPinger();

	void Ping(const FString& Address, TFunction<void(const FMCLegacyPingResult&)> Done); // Address = "host" or "host:port"
	void Tick();
	void Cancel(); // drop every ping, no callback (the menu rebuilds and repings)

private:
	struct FJob { std::atomic<bool> bReady{ false }; bool bResolved = false; TUniquePtr<FMCTransport> Transport; ~FJob(); };
	struct FPing
	{
		TSharedPtr<FJob, ESPMode::ThreadSafe> Job; // resolve + connect + send the ping payload, off the game thread
		TUniquePtr<FMCTransport> Transport;
		TArray<uint8> Buf;              // received bytes not yet consumed
		FMCLegacyPingResult Result;
		TFunction<void(const FMCLegacyPingResult&)> Done;
	};

	TArray<TUniquePtr<FPing>> Pings;
};