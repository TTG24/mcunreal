#include "Net/MCLanShare.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/ScopeExit.h"
#include "Net/MCOwnServer.h"
#include "Net/MCServerPacks.h"
#include "Windows/AllowWindowsPlatformTypes.h"
#include <winsock2.h>
#include "Windows/HideWindowsPlatformTypes.h"

FMCLanShare GMCLanShare; bool FMCLanShare::Start(int32 At) { if (bIsOpen || !MCOwnServer::Call(FString::Printf(TEXT("@publish %d"), At)).StartsWith(TEXT("published "))) return false; Port = At; return bIsOpen = true; }
FString MCOwnWorldKey() { return FString::Printf(TEXT("127.0.0.1:%d"), MCOwnWorldPort()); }
int32 MCOwnWorldPort() { static const int32 P = [] { int32 N = 25600; FParse::Value(FCommandLine::Get(), TEXT("-mc.worldport="), N); return N; }(); return P; }

static sockaddr_in Here(int32 Port) { sockaddr_in A{}; A.sin_family = AF_INET; A.sin_port = htons((uint16)Port); A.sin_addr.s_addr = htonl(INADDR_LOOPBACK); return A; }
static SOCKET Wire() { static const bool bOnce = [] { WSADATA W; return !WSAStartup(MAKEWORD(2, 2), &W); }(); return bOnce ? socket(AF_INET, SOCK_STREAM, IPPROTO_TCP) : INVALID_SOCKET; }
bool MCLocalPortFree(int32 Port) { const SOCKET S = Wire(); if (S == INVALID_SOCKET) return true; ON_SCOPE_EXIT { closesocket(S); }; const sockaddr_in A = Here(Port); const BOOL bAlone = 1; setsockopt(S, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, (const char*)&bAlone, sizeof(bAlone)); return !bind(S, (const sockaddr*)&A, sizeof(A)); }
FString MCLocalConsole(int32 Port, const char* Password, const char* Command) // each message: its length, a number that comes back, its kind (3 the password, 2 a command), the text, two zeros
{
	const SOCKET S = Wire(); if (S == INVALID_SOCKET) return FString(); ON_SCOPE_EXIT { closesocket(S); }; const DWORD Patience = 2000; setsockopt(S, SOL_SOCKET, SO_RCVTIMEO, (const char*)&Patience, sizeof(Patience)); const sockaddr_in A = Here(Port); if (connect(S, (const sockaddr*)&A, sizeof(A))) return FString(); constexpr int32 Mine = 7, Around = 10, Most = 4106;
	const auto Take = [S](void* To, int32 N) { for (int32 Have = 0, R; Have < N; Have += R) if ((R = recv(S, (char*)To + Have, N - Have, 0)) <= 0) return false; return true; };
	const auto Ask = [&](int32 Kind, const char* Text, FString& Answer) { const int32 Long = FCStringAnsi::Strlen(Text), Head[] = { Long + Around, Mine, Kind }; TArray<uint8> Out((const uint8*)Head, sizeof(Head)), In; Out.Append((const uint8*)Text, Long); Out.AddZeroed(2); int32 Size = 0, Whose; if (send(S, (const char*)Out.GetData(), Out.Num(), 0) != Out.Num() || !Take(&Size, 4) || Size < Around || Size > Most) return false; In.SetNumUninitialized(Size); if (!Take(In.GetData(), Size)) return false; FMemory::Memcpy(&Whose, In.GetData(), 4); Answer = FString::ConstructFromPtrSize((const UTF8CHAR*)&In[8], Size - Around); return Whose == Mine; };
	FString Answer; return Ask(3, Password, Answer) && Ask(2, Command, Answer) ? Answer : FString();
}
