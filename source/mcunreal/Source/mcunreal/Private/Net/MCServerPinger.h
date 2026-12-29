// Asks servers how they are: their words, how many play, how far away they are. Several at once.
#pragma once

#include "CoreMinimal.h"
#include "Templates/Function.h"
#include <atomic>
#include "Gui/MCGuiOps.h" // FMCRichText

class FMCTransport;

struct FMCStatusSample
{
	FString Id;
	FString Name;
};

struct FMCServerStatus
{
	bool bOk = false;
	FString ErrorTextKey;
	bool bUnreachable = false;
	FMCRichText Description;
	bool bHasPlayers = false;
	int32 MaxPlayers = 0;
	int32 OnlinePlayers = 0;
	TArray<FMCStatusSample> Sample;
	bool bHasVersion = false;
	FString VersionName;
	int32 VersionProtocol = 0;
	TArray<uint8> Favicon;
	bool bEnforcesSecureChat = false;
	FString Contact;
	int64 PingMs = -1;
};

class FMCServerPinger
{
public:
	~FMCServerPinger();

	void Ping(const FString& Address, TFunction<void(const FMCServerStatus&)> Done);
	void Tick();
	void Cancel();

private:
	struct FJob { std::atomic<bool> bReady{ false }; bool bResolved = false; TUniquePtr<FMCTransport> Transport; ~FJob(); }; // the background part
	struct FPing
	{
		TSharedPtr<FJob, ESPMode::ThreadSafe> Job; // look up and connect, never on the game thread
		TUniquePtr<FMCTransport> Transport;
		double LastData = 0;
		FString Host;
		uint16 Port = 25565;
		TArray<uint8> Buf;              // received bytes not yet consumed as packets
		bool bReceivedPing = false;
		bool bSuccess = false;
		bool bDone = false;
		int64 PingStart = 0;
		FMCServerStatus Status;
		TFunction<void(const FMCServerStatus&)> Done;
	};

	TArray<TUniquePtr<FPing>> Pings;
};

FMCRichText MCStatus_ComponentFromJson(const FString& Json); // a text component sent as JSON (login disconnect)
