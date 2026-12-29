// Listens for worlds that others in the same network have opened.
#pragma once
#include "CoreMinimal.h"
#include "HAL/CriticalSection.h"
#include "HAL/Runnable.h"
#include "HAL/RunnableThread.h"
#include "Sockets.h"
#include <atomic>

struct FMCLanWorld { FString Motd, Address; };
class FMCLanFinder : public FRunnable
{
public:
	virtual ~FMCLanFinder() override { End(); } void Begin(); void End(); TArray<FMCLanWorld> All() const { FScopeLock L(&Lock); return Found; } bool News() { return bNews.exchange(false); } // News: there are more than at the last time
private:
	virtual uint32 Run() override; virtual void Stop() override { bStop = true; } FSocket* Ear = nullptr; TUniquePtr<FRunnableThread> Thread; std::atomic<bool> bStop{ false }, bNews{ false }; mutable FCriticalSection Lock; TArray<FMCLanWorld> Found;
};
bool MCLan_IsLanServer(const FString& Host, int32 Port); // Host:Port is a LAN row of the multiplayer screen (not the game's own servers)
