#include "Net/MCServerAddress.h"
#include "Windows/AllowWindowsPlatformTypes.h"
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windns.h>
#include "Windows/HideWindowsPlatformTypes.h"
#pragma comment(lib, "dnsapi.lib")

static constexpr uint16 Usual = 25565;
static bool Split(const FString& S, FString& Host, FString& Port) // [1:2::3]:4, name:4, name; one with several colons is a whole number address
{
	if (S.StartsWith(TEXT("["))) { FString In; if (!S.Mid(1).Split(TEXT("]"), &Host, &In, ESearchCase::CaseSensitive, ESearchDir::FromEnd) || !Host.Contains(TEXT(":"))) return false; Port = In; return In.IsEmpty() || Port.RemoveFromStart(TEXT(":")); } int32 A, B; if (S.FindChar(':', A) && S.FindLastChar(':', B) && A == B) { Host = S.Left(A); Port = S.Mid(A + 1); } else Host = S; return true;
}
static bool CanBe(const FString& Host) { TArray<FString> Parts; Host.ParseIntoArray(Parts, TEXT("."), false); for (int32 I = 0; I < Parts.Num(); ++I) if (Parts[I].Len() > 63 || (Parts[I].IsEmpty() && I < Parts.Num() - 1)) return Host == TEXT("."); return !Host.IsEmpty(); }
bool MCServerAddress_Parse(const FString& Input, FString& Host, uint16& Port)
{
	FString S = Input, Number; int32 At; if (S.FindLastChar('?', At)) S.LeftInline(At); if (S.FindChar('@', At)) S.RightChopInline(At + 1); Host.Reset(); Port = Usual; bool bGood = Split(S, Host, Number) && CanBe(Host) && Number.Len() <= 18; for (const TCHAR C : Number) bGood &= C >= '0' && C <= '9'; const int64 N = bGood ? FCString::Atoi64(*Number) : 0; bGood &= N <= MAX_uint16; if (!bGood) Host = TEXT("server.invalid"); else if (!Number.IsEmpty()) Port = (uint16)N; return bGood;
}
bool MCServerAddress_Resolve(const FString& Host, uint16 Port, FString& Ip, uint16& OutPort)
{
	FString Name = Host; OutPort = Port; in_addr Number; if (Port == Usual && InetPtonW(AF_INET, *Host, &Number) != 1) { DNS_RECORDW* All = nullptr; if (!DnsQuery_W(*(TEXT("_minecraft._tcp.") + Host), DNS_TYPE_SRV, DNS_QUERY_STANDARD, nullptr, &All, nullptr)) for (const DNS_RECORDW* R = All; R; R = R->pNext) if (R->wType == DNS_TYPE_SRV) { Name = R->Data.SRV.pNameTarget; OutPort = R->Data.SRV.wPort; break; } if (All) DnsRecordListFree(All, DnsFreeRecordList); }
	addrinfoW Want{}, *Found = nullptr; Want.ai_family = AF_INET; Want.ai_socktype = SOCK_STREAM; if (GetAddrInfoW(*Name, nullptr, &Want, &Found) || !Found) return false; WCHAR Text[INET_ADDRSTRLEN] = {}; InetNtopW(AF_INET, &((const sockaddr_in*)Found->ai_addr)->sin_addr, Text, INET_ADDRSTRLEN); FreeAddrInfoW(Found); Ip = Text; return !Ip.IsEmpty();
}
