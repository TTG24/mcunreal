#include "Net/MCServerAddress.h"
#include "Windows/AllowWindowsPlatformTypes.h"
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windns.h>
#include "Windows/HideWindowsPlatformTypes.h"
#pragma comment(lib, "dnsapi.lib")

// HostAndPort.fromString (Guava) without the default port; false = IllegalArgumentException or an empty host.
static bool ParseHostPort(const FString& S, FString& Host, int32& Port)
{
	Port = -1; FString PortStr; if (S.IsEmpty()) return false;
	if (S[0] == TEXT('['))
	{
		int32 Close = INDEX_NONE, In = INDEX_NONE; S.FindLastChar(TEXT(']'), Close); S.FindChar(TEXT(':'), In);
		if (In == INDEX_NONE || Close < In) return false; // a bracketed host must hold a colon
		Host = S.Mid(1, Close - 1); PortStr = S.Mid(Close + 1);
		if (!PortStr.IsEmpty()) { if (PortStr[0] != TEXT(':')) return false; PortStr.RightChopInline(1); }
	}
	else
	{
		int32 First = INDEX_NONE, Last = INDEX_NONE; S.FindChar(TEXT(':'), First); S.FindLastChar(TEXT(':'), Last);
		if (First == INDEX_NONE || First != Last) Host = S; // no port, or two and more colons: all of it is the host
		else { Host = S.Left(First); PortStr = S.Mid(First + 1); }
	}
	if (PortStr.Len() > 18) return false; // Integer.parseInt throws
	if (!PortStr.IsEmpty())
	{
		int64 P = 0; for (TCHAR C : PortStr) { if (C < TEXT('0') || C > TEXT('9')) return false; P = P * 10 + (C - TEXT('0')); }
		if (P > 65535) return false; Port = (int32)P;
	}
	if (Host != TEXT(".")) // IDN.toASCII (SA:29-35): an empty label (not the last) or one above 63 characters is no host
	{
		TArray<FString> L; Host.ParseIntoArray(L, TEXT("."), false);
		for (int32 i = 0; i < L.Num(); ++i) if (L[i].Len() > 63 || (L[i].IsEmpty() && i < L.Num() - 1)) return false;
	}
	return !Host.IsEmpty();
}

bool MCServerAddress_Parse(const FString& Input, FString& Host, uint16& Port)
{
	FString S = Input; int32 At = INDEX_NONE;
	if (S.FindLastChar(TEXT('?'), At)) S.LeftInline(At);      // the query (SA:60-64)
	if (S.FindChar(TEXT('@'), At)) S.RightChopInline(At + 1); // the user (SA:66-70)
	int32 P = -1; const bool bOk = ParseHostPort(S, Host, P);
	if (!bOk) Host = TEXT("server.invalid");
	Port = bOk && P >= 0 ? (uint16)P : 25565; return bOk;
}

static bool ResolveIPv4(const FString& Host, FString& OutIp)
{
	addrinfoW Hints = {}; Hints.ai_family = AF_INET; Hints.ai_socktype = SOCK_STREAM; addrinfoW* Res = nullptr;
	if (GetAddrInfoW(*Host, nullptr, &Hints, &Res) != 0 || !Res) return false;
	WCHAR Buf[64] = {}; InetNtopW(AF_INET, &((sockaddr_in*)Res->ai_addr)->sin_addr, Buf, 64); FreeAddrInfoW(Res); OutIp = Buf; return !OutIp.IsEmpty();
}

bool MCServerAddress_Resolve(const FString& Host, uint16 Port, FString& OutIp, uint16& OutPort)
{
	FString Target = Host; OutPort = Port; in_addr Literal;
	if (Port == 25565 && InetPtonW(AF_INET, *Host, &Literal) != 1) // ServerRedirectHandler.java: only for the default port
	{
		PDNS_RECORDW Rec = nullptr;
		if (DnsQuery_W(*(TEXT("_minecraft._tcp.") + Host), DNS_TYPE_SRV, DNS_QUERY_STANDARD, nullptr, &Rec, nullptr) == 0)
			for (PDNS_RECORDW R = Rec; R; R = R->pNext) if (R->wType == DNS_TYPE_SRV) { Target = R->Data.SRV.pNameTarget; OutPort = R->Data.SRV.wPort; break; }
		if (Rec) DnsRecordListFree(Rec, DnsFreeRecordList);
	}
	return ResolveIPv4(Target, OutIp);
}
