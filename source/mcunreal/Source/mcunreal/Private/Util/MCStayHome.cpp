// MCStayHome.cpp: no part of this program may listen to the network over TCP, only to this computer.
// The engine opens a port for its measuring tools (Control.cpp of TraceLog, 1985) in every program that is not "Shipping", on all addresses, and has no switch for it. Windows then asks every player whether MCUnreal may be reached from the network, which needs an administrator (found on 2026-12-30).
// The call that ties a socket to an address is taken over before main begins, in this program's own table of borrowed functions, and says 127.0.0.1 where somebody said "all". Worlds that are opened for the local network are not touched: Java does that. Neither are UDP sockets (the search for such worlds).
#include "CoreMinimal.h"

#if PLATFORM_WINDOWS && IS_MONOLITHIC
#include "Windows/AllowWindowsPlatformTypes.h"
#include <Winsock2.h>
#include "Windows/HideWindowsPlatformTypes.h"

namespace
{
using FBind = int(WSAAPI*)(SOCKET, const sockaddr*, int); FBind Real = nullptr;
int WSAAPI AtHome(SOCKET S, const sockaddr* A, int Size)
{
	int Kind = 0, Long = sizeof Kind; if (A && A->sa_family == AF_INET && Size >= (int)sizeof(sockaddr_in) && !((const sockaddr_in*)A)->sin_addr.s_addr && !getsockopt(S, SOL_SOCKET, SO_TYPE, (char*)&Kind, &Long) && Kind == SOCK_STREAM) { sockaddr_in Mine = *(const sockaddr_in*)A; Mine.sin_addr.s_addr = htonl(INADDR_LOOPBACK); return Real(S, (const sockaddr*)&Mine, sizeof Mine); } return Real(S, A, Size);
}
struct FTakeOver
{
	FTakeOver()
	{
		uint8* Base = (uint8*)GetModuleHandleW(nullptr); const HMODULE Lib = GetModuleHandleW(L"ws2_32.dll"); if (!Base || !Lib) return; Real = (FBind)(void*)GetProcAddress(Lib, "bind"); const auto* Nt = (const IMAGE_NT_HEADERS*)(Base + ((const IMAGE_DOS_HEADER*)Base)->e_lfanew); const IMAGE_DATA_DIRECTORY& D = Nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT]; if (!Real || !D.VirtualAddress) return;
		for (auto* I = (const IMAGE_IMPORT_DESCRIPTOR*)(Base + D.VirtualAddress); I->Name; ++I) if (!_stricmp((const char*)(Base + I->Name), "ws2_32.dll"))
			for (auto* T = (IMAGE_THUNK_DATA*)(Base + I->FirstThunk); T->u1.Function; ++T) if ((void*)T->u1.Function == (void*)Real) { DWORD Was = 0; if (VirtualProtect(&T->u1.Function, sizeof(void*), PAGE_READWRITE, &Was)) { T->u1.Function = (ULONGLONG)&AtHome; VirtualProtect(&T->u1.Function, sizeof(void*), Was, &Was); } }
	}
} TakeOver;
}
#endif
