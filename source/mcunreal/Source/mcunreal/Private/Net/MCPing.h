// Asks very old servers (before 1.7) who they are.
#pragma once
#include "CoreMinimal.h"
#include "Templates/Function.h"
#include <atomic>

struct FMCOldServer { bool bOk = false; int32 Protocol = 0, Players = -1, MaxPlayers = -1; FString Version, Motd; };
class FMCOldPinger
{
public:
	using FDone = TFunction<void(const FMCOldServer&)>; ~FMCOldPinger() { Cancel(); } void Ping(const FString& Address, FDone Done); void Tick(); void Cancel(); // Done is called from Tick
private:
	struct FJob { std::atomic<bool> bReady{ false }, bStop{ false }; FMCOldServer Found; }; TArray<TPair<TSharedRef<FJob, ESPMode::ThreadSafe>, FDone>> Jobs;
};
