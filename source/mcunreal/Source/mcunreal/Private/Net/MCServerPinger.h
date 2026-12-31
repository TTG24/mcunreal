// Asks servers how they are: their words, their picture, how many play, how far away they are. Several at once, each on a thread of its own that ends with the answer.
#pragma once
#include "CoreMinimal.h"
#include "Gui/MCGuiOps.h"
#include "Templates/Function.h"
struct FNbtTag; FMCRichText MCStatus_ComponentFromJson(const FString& Json); // a text that comes as JSON

struct FMCStatusSample { FString Id, Name; };
struct FMCServerStatus
{
	bool bOk = false, bUnreachable = false; FMCRichText Description; TArray<uint8> Favicon; int64 PingMs = -1;    // bUnreachable: the name is known, but nobody answers there; Favicon: a png; PingMs: -1 if it never said
	bool bHasPlayers = false, bHasVersion = false; int32 MaxPlayers = 0, OnlinePlayers = 0, VersionProtocol = 0; FString VersionName; TArray<FMCStatusSample> Sample; // Sample: some of those who play
};

class FMCServerPinger
{
public:
	using FDone = TFunction<void(const FMCServerStatus&)>; ~FMCServerPinger() { Cancel(); }
	void Ping(const FString& Address, FDone Done); void Tick(); void Cancel(); // Tick tells of the answers that have come, on the game thread; after Cancel nobody is told
private:
	struct FAsk; TArray<TPair<TSharedPtr<FAsk>, FDone>> Asks;
};
