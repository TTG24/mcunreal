// Q349: LAN server detection, listen only — CL/server/LanServerDetection.java (LanServerPinger.java for the ping text).
#pragma once

#include "CoreMinimal.h"
#include "Sockets.h"
#include "HAL/CriticalSection.h"
#include "HAL/Runnable.h"
#include "HAL/RunnableThread.h"
#include <atomic>

// One row of the ping broadcast: motd + "host:port" address + last seen time (LanServer.java:5-14).
struct FMCLanServerEntry
{
	FString Motd;
	FString Address;              // socketAddress.getHostAddress() + ":" + parsed port (LanServerDetection.java:85)
	int64 PingTime = 0;           // Util.getMillis at the last ping (LanServer.java:13, :25)
};

// UDP multicast listener on group 224.0.2.60 port 4445 (LanServerDetection.java:26-64). Start() when
// the multiplayer screen opens, Stop() when it closes; the receive thread never outlives the screen.
class FCMLanFinder
{
public:
	~FCMLanFinder();

	void Start();                                 // JoinMultiplayerScreen.java:53-60
	void Stop();                                   // leaveGroup + close + join the thread (LanServerDetection.java:58-63)
	TArray<FMCLanServerEntry> TakeDirtyServers();  // LanServerList.takeDirtyServers (LanServerDetection.java:71-79)
	TArray<FMCLanServerEntry> GetAll() const;      // the full current list, for rebuilds (refreshEntries keeps networkServers, ServerSelectionList.java:87-89)

private:
	class FThread : public FRunnable              // LanServerDetector.run (LanServerDetection.java:38-56): receive until interrupted
	{
	public:
		explicit FThread(FCMLanFinder& InOwner) : Owner(InOwner) {}
		uint32 Run() override;
		void Stop() override { bStop = true; }
		std::atomic<bool> bStop{ false };
		FCMLanFinder& Owner;
	};

	void AddServer(const FString& PingData, const FString& HostAddress); // LanServerList.addServer (LanServerDetection.java:81-101)

	TUniquePtr<FThread> Thread;
	TUniquePtr<FRunnableThread> ThreadHandle;
	TUniquePtr<FSocket> Socket;
	mutable FCriticalSection Lock;                // addServer runs on the listen thread, take/get on the game thread
	TArray<FMCLanServerEntry> Servers;            // the servers list (LanServerDetection.java:68)
	bool bDirty = false;                          // isDirty (LanServerDetection.java:69)
};
bool MCLan_IsLanServer(const FString& Host, int32 Port); // ServerData.isLan: a row of the multiplayer screen that was found by its broadcast (Gui/MCMainMenu.cpp)
