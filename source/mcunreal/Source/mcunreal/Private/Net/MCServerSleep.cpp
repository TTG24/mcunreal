#include "Net/MCServerSleep.h"
#include "MCUnreal.h"
#include "Net/MCLanShare.h"
#include "Net/MCServerPacks.h"   // MCOwnWorldPort
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformTime.h"
#include "Misc/CoreDelegates.h"
#include "Misc/DelayedAutoRegister.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/ScopeLock.h"
#include <atomic>
#include "Windows/AllowWindowsPlatformTypes.h"
#include <Winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#include "Windows/HideWindowsPlatformTypes.h"
#pragma comment(lib, "iphlpapi.lib")

bool MCMenu_OwnServerRunning(); // Gui/MCMainMenu.h

bool MCServerSleep::bQuiet = false;

namespace
{
	TAutoConsoleVariable<int32> CVarServerSleep(TEXT("mc.pause.sleep"), 1, TEXT("1 = the server program of the own world sleeps while the game is paused, 0 = only /tick freeze"));
	constexpr double SrvSleepLongest = 25.0, SrvSleepAwake = 0.15; // seconds
	FCriticalSection GSrvSleepLock; std::atomic<int32> GSrvSleepHolds{ 0 }; std::atomic<bool> GSrvSleepWant{ false }, GSrvSleepAsleep{ false }, GSrvSleepExit{ false };
	double GSrvSleepUntil = 0.0, GSrvSleepSince = 0.0; HANDLE GSrvSleepProc = nullptr; DWORD GSrvSleepPid = 0; // all under the lock

	FString SrvSleepMarker() { return FPaths::ProjectSavedDir() / TEXT("own_world_sleeping"); }
	bool SrvSleepCall(HANDLE P, bool bSleep) // the whole program at once; there is no documented call for that
	{
		using FCall = LONG(NTAPI*)(HANDLE); static const HMODULE Nt = ::GetModuleHandleW(L"ntdll.dll");
		static const FCall Down = Nt ? (FCall)(void*)::GetProcAddress(Nt, "NtSuspendProcess") : nullptr, Up = Nt ? (FCall)(void*)::GetProcAddress(Nt, "NtResumeProcess") : nullptr;
		const FCall C = bSleep ? Down : Up; return Down && Up && C(P) >= 0;
	}
	uint64 SrvSleepBorn(HANDLE P) { FILETIME C, E, K, U; return P && ::GetProcessTimes(P, &C, &E, &K, &U) ? (uint64)C.dwHighDateTime << 32 | C.dwLowDateTime : 0; }
	bool SrvSleepIsJava(HANDLE P) { WCHAR N[1024]; DWORD L = 1024; return P && ::QueryFullProcessImageNameW(P, 0, N, &L) && FPaths::GetCleanFilename(FString(N)).StartsWith(TEXT("java")); }
	DWORD SrvSleepOwner(int32 Port) // the program that listens on the port of the own world: java itself, not the cmd.exe that started it
	{
		TArray<uint8> B; DWORD Size = 0; ::GetExtendedTcpTable(nullptr, &Size, 0, AF_INET, TCP_TABLE_OWNER_PID_LISTENER, 0);
		const auto Look = [&](ULONG Family) -> DWORD
		{
			Size = 0; ::GetExtendedTcpTable(nullptr, &Size, 0, Family, TCP_TABLE_OWNER_PID_LISTENER, 0); B.SetNumZeroed(Size + 1024); Size = B.Num();
			if (::GetExtendedTcpTable(B.GetData(), &Size, 0, Family, TCP_TABLE_OWNER_PID_LISTENER, 0) != NO_ERROR) return 0;
			if (Family == AF_INET) { const auto* T = (const MIB_TCPTABLE_OWNER_PID*)B.GetData(); for (DWORD i = 0; i < T->dwNumEntries; ++i) if (ntohs((u_short)T->table[i].dwLocalPort) == Port) return T->table[i].dwOwningPid; }
			else { const auto* T = (const MIB_TCP6TABLE_OWNER_PID*)B.GetData(); for (DWORD i = 0; i < T->dwNumEntries; ++i) if (ntohs((u_short)T->table[i].dwLocalPort) == Port) return T->table[i].dwOwningPid; }
			return 0;
		};
		const DWORD V4 = Look(AF_INET); return V4 ? V4 : Look(AF_INET6);
	}
	void SrvSleepWake() // under the lock
	{
		if (!GSrvSleepAsleep) return;
		SrvSleepCall(GSrvSleepProc, false); GSrvSleepAsleep = false;
	}
	void SrvSleepClose() // under the lock, awake
	{
		if (GSrvSleepProc) { ::CloseHandle(GSrvSleepProc); GSrvSleepProc = nullptr; IFileManager::Get().Delete(*SrvSleepMarker(), false, true, true); }
		GSrvSleepPid = 0;
	}
	bool SrvSleepFall() // under the lock
	{
		if (!GSrvSleepProc)
		{
			if (!CVarServerSleep.GetValueOnAnyThread() || !MCMenu_OwnServerRunning()) return false; // only the program this game started
			GSrvSleepPid = SrvSleepOwner(MCOwnWorldPort()); if (!GSrvSleepPid) return false;
			GSrvSleepProc = ::OpenProcess(PROCESS_SUSPEND_RESUME | PROCESS_QUERY_LIMITED_INFORMATION, 0, GSrvSleepPid);
			if (!GSrvSleepProc || !SrvSleepIsJava(GSrvSleepProc)) { SrvSleepClose(); return false; }
			// If the game is cut off now, the next start wakes the program: it then saves and stops as after every lost connection.
			if (!FFileHelper::SaveStringToFile(FString::Printf(TEXT("%u %llu %u %llu"), GSrvSleepPid, SrvSleepBorn(GSrvSleepProc), ::GetCurrentProcessId(), SrvSleepBorn(::GetCurrentProcess())), *SrvSleepMarker())) { SrvSleepClose(); return false; }
			UE_LOG(LogMCUnreal, Log, TEXT("PAUSE: the server program %u sleeps"), GSrvSleepPid);
		}
		if (!SrvSleepCall(GSrvSleepProc, true)) return false;
		GSrvSleepAsleep = true; return true;
	}
	void SrvSleepEnd() { GSrvSleepExit = true; FScopeLock L(&GSrvSleepLock); SrvSleepWake(); SrvSleepClose(); }

	FDelayedAutoRegisterHelper GSrvSleepStart(EDelayedRegisterRunPhase::EndOfEngineInit, []
	{
		FCoreDelegates::OnPreExit.AddStatic(&SrvSleepEnd);
		FCoreDelegates::OnHandleSystemError.AddLambda([] { if (GSrvSleepAsleep && GSrvSleepProc) SrvSleepCall(GSrvSleepProc, false); });
		FString T; if (!FFileHelper::LoadFileToString(T, *SrvSleepMarker(), FFileHelper::EHashOptions::None, FILEREAD_Silent)) return;
		TArray<FString> W; T.ParseIntoArrayWS(W); if (W.Num() < 4) { IFileManager::Get().Delete(*SrvSleepMarker(), false, true, true); return; }
		const HANDLE Game = ::OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, 0, (DWORD)FCString::Atoi64(*W[2])); DWORD Code = 0;
		const bool bGameLives = Game && SrvSleepBorn(Game) == FCString::Strtoui64(*W[3], nullptr, 10) && ::GetExitCodeProcess(Game, &Code) && Code == STILL_ACTIVE; if (Game) ::CloseHandle(Game);
		if (bGameLives) return; // another window of the game has paused its world
		const HANDLE P = ::OpenProcess(PROCESS_SUSPEND_RESUME | PROCESS_QUERY_LIMITED_INFORMATION, 0, (DWORD)FCString::Atoi64(*W[0]));
		if (P && SrvSleepBorn(P) == FCString::Strtoui64(*W[1], nullptr, 10) && SrvSleepIsJava(P)) UE_LOG(LogMCUnreal, Log, TEXT("PAUSE: woke the server program %s left asleep by a game that was cut off: %d"), *W[0], SrvSleepCall(P, false) ? 1 : 0);
		if (P) ::CloseHandle(P); IFileManager::Get().Delete(*SrvSleepMarker(), false, true, true);
	});
}

void MCServerSleep::Want(bool bSleep) { GSrvSleepWant = bSleep; }

void MCServerSleep::Frame(TFunctionRef<void()> Ping)
{
	if (!GSrvSleepWant && !GSrvSleepProc) return;
	const double Now = FPlatformTime::Seconds(); bool bWake = false;
	{
		FScopeLock L(&GSrvSleepLock); const bool bSleep = GSrvSleepWant && !GSrvSleepExit && GSrvSleepHolds == 0 && Now >= GSrvSleepUntil;
		bWake = GSrvSleepAsleep && (!bSleep || Now - GSrvSleepSince > SrvSleepLongest);
		if (!bWake && !GSrvSleepAsleep) { if (bSleep) { if (SrvSleepFall()) GSrvSleepSince = Now; else GSrvSleepWant = false; } else if (!GSrvSleepWant) SrvSleepClose(); }
	}
	if (!bWake) return;
	Ping(); // outside the lock, it sends
	FScopeLock L(&GSrvSleepLock); SrvSleepWake(); GSrvSleepUntil = FMath::Max(GSrvSleepUntil, Now + SrvSleepAwake); if (!GSrvSleepWant) SrvSleepClose();
}

void MCServerSleep::Pulse()
{
	if (!GSrvSleepWant || bQuiet) return;
	FScopeLock L(&GSrvSleepLock); GSrvSleepUntil = FPlatformTime::Seconds() + SrvSleepAwake;
}

MCServerSleep::FHold::FHold()
{
	++GSrvSleepHolds; if (!GSrvSleepAsleep) return;
	if (IsInGameThread()) { FScopeLock L(&GSrvSleepLock); SrvSleepWake(); return; }
	for (const double End = FPlatformTime::Seconds() + 1.0; GSrvSleepAsleep && FPlatformTime::Seconds() < End;) FPlatformProcess::Sleep(0.005f); // the next Frame wakes it, with a packet first
}
MCServerSleep::FHold::~FHold() { --GSrvSleepHolds; }
