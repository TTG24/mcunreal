// MCRealmsHttp.cpp, see MCRealmsHttp.h.
#include "Net/MCRealmsHttp.h"
#include "Misc/CoreDelegates.h"
#include "Misc/ScopeLock.h"
#include <string>
#include "Windows/AllowWindowsPlatformTypes.h"
#include <windows.h>
#include <winhttp.h>
#include "Windows/HideWindowsPlatformTypes.h"
#pragma comment(lib, "winhttp.lib")

// Every running request, so that leaving the game does not wait for one.
static FCriticalSection GMCRealmsHttpLock; static TSet<FMCRealmsCancel*> GMCRealmsHttpRunning; static bool GMCRealmsHttpExit = false;
static void MCRealmsHttp_Exit() { TArray<FMCRealmsCancel*> All; FScopeLock S(&GMCRealmsHttpLock); GMCRealmsHttpExit = true; All = GMCRealmsHttpRunning.Array(); for (FMCRealmsCancel* C : All) C->Cancel(); }

void FMCRealmsCancel::Cancel() { bCancelled = true; FScopeLock S(&Lock); if (Handle) { WinHttpCloseHandle(Handle); Handle = nullptr; } }
void FMCRealmsCancel::Attach(void* InHandle) { FScopeLock S(&Lock); Handle = InHandle; if (bCancelled && Handle) { WinHttpCloseHandle(Handle); Handle = nullptr; } }
void FMCRealmsCancel::Detach() { FScopeLock S(&Lock); if (Handle) { WinHttpCloseHandle(Handle); Handle = nullptr; } }

FString FMCRealmsHttpAnswer::Text() const { return Body.Num() ? FString::ConstructFromPtrSize((const UTF8CHAR*)Body.GetData(), Body.Num()) : FString(); }
bool MCRealmsHttp_IsLocal(const FString& Url) { return Url.StartsWith(TEXT("http://127.0.0.1:")) && !Url.Contains(TEXT("@")); }

static FString MCRealmsHttp_Error(DWORD E)
{
	switch (E) // the messages of the Java exceptions behind these
	{
	case ERROR_WINHTTP_TIMEOUT: return TEXT("Read timed out");
	case ERROR_WINHTTP_CANNOT_CONNECT: return TEXT("Connection refused");
	case ERROR_WINHTTP_NAME_NOT_RESOLVED: return TEXT("Unknown host");
	case ERROR_WINHTTP_CONNECTION_ERROR: return TEXT("Connection reset");
	case ERROR_WINHTTP_SECURE_FAILURE: return TEXT("PKIX path building failed");
	case ERROR_WINHTTP_OPERATION_CANCELLED: case ERROR_INVALID_HANDLE: return TEXT("Request canceled");
	default: return FString::Printf(TEXT("Connection error %u"), (uint32)E);
	}
}

static FMCRealmsHttpAnswer MCRealmsHttp_Once(const FMCRealmsHttp& Q, const FString& Url)
{
	FMCRealmsHttpAnswer A; const auto Fail = [&A](DWORD E) { A.Code = 0; A.Error = MCRealmsHttp_Error(E); };
	const bool bTls = Url.StartsWith(TEXT("https://"), ESearchCase::IgnoreCase); if (!bTls && !MCRealmsHttp_IsLocal(Url)) { A.Error = TEXT("Insecure address"); return A; }
	URL_COMPONENTS U{}; U.dwStructSize = sizeof(U); U.dwHostNameLength = U.dwUrlPathLength = U.dwExtraInfoLength = U.dwUserNameLength = (DWORD)-1;
	const FTCHARToWChar WUrl(*Url); if (!WinHttpCrackUrl(WUrl.Get(), 0, 0, &U) || !U.dwHostNameLength || U.dwUserNameLength) { A.Error = TEXT("Malformed URL"); return A; }
	const std::wstring Host(U.lpszHostName, U.dwHostNameLength); std::wstring Path(U.lpszUrlPath, U.dwUrlPathLength + U.dwExtraInfoLength); if (Path.empty()) Path = L"/";
	const HINTERNET Session = WinHttpOpen(nullptr, WINHTTP_ACCESS_TYPE_NO_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0); if (!Session) { Fail(GetLastError()); return A; }
	WinHttpSetTimeouts(Session, Q.ConnectMs, Q.ConnectMs, FMath::Max(Q.ReadMs, 60000), Q.ReadMs);
	const HINTERNET Connect = WinHttpConnect(Session, Host.c_str(), U.nPort, 0); const FTCHARToWChar WVerb(*Q.Verb);
	const HINTERNET R = Connect ? WinHttpOpenRequest(Connect, WVerb.Get(), Path.c_str(), nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_ESCAPE_DISABLE | WINHTTP_FLAG_ESCAPE_DISABLE_QUERY | (bTls ? WINHTTP_FLAG_SECURE : 0)) : nullptr;
	if (!R) { Fail(GetLastError()); if (Connect) WinHttpCloseHandle(Connect); WinHttpCloseHandle(Session); return A; }
	DWORD Off = WINHTTP_DISABLE_REDIRECTS | WINHTTP_DISABLE_COOKIES | WINHTTP_DISABLE_AUTHENTICATION; WinHttpSetOption(R, WINHTTP_OPTION_DISABLE_FEATURE, &Off, sizeof(Off));
	const TSharedRef<FMCRealmsCancel, ESPMode::ThreadSafe> C = Q.Cancel ? Q.Cancel.ToSharedRef() : MakeShared<FMCRealmsCancel, ESPMode::ThreadSafe>();
	C->Attach(R); { FScopeLock S(&GMCRealmsHttpLock); static bool bHook = false; if (!bHook) { bHook = true; FCoreDelegates::OnEnginePreExit.AddStatic(&MCRealmsHttp_Exit); } GMCRealmsHttpRunning.Add(&C.Get()); if (GMCRealmsHttpExit) C->bCancelled = true; }
	const auto Run = [&]() -> bool
	{
		if (C->Is()) { SetLastError(ERROR_WINHTTP_OPERATION_CANCELLED); return false; }
		bool bAccept = false; for (const TPair<FString, FString>& H : Q.Headers) { bAccept |= H.Key == TEXT("Accept"); const FString Line = H.Key + TEXT(": ") + H.Value.Replace(TEXT("\r"), TEXT("")).Replace(TEXT("\n"), TEXT("")); if (!WinHttpAddRequestHeaders(R, FTCHARToWChar(*Line).Get(), (DWORD)-1, WINHTTP_ADDREQ_FLAG_ADD | WINHTTP_ADDREQ_FLAG_REPLACE)) return false; }
		if (!bAccept) WinHttpAddRequestHeaders(R, L"Accept: */*", (DWORD)-1, WINHTTP_ADDREQ_FLAG_ADD | WINHTTP_ADDREQ_FLAG_REPLACE);
		const int64 Length = Q.Source ? Q.SourceLength : Q.Body.Num();
		if (Q.Source || Q.bBody) { const FString Line = FString::Printf(TEXT("Content-Length: %lld"), Length); WinHttpAddRequestHeaders(R, FTCHARToWChar(*Line).Get(), (DWORD)-1, WINHTTP_ADDREQ_FLAG_ADD | WINHTTP_ADDREQ_FLAG_REPLACE); }
		if (!WinHttpSendRequest(R, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, Length > MAX_int32 ? WINHTTP_IGNORE_REQUEST_TOTAL_LENGTH : (DWORD)Length, 0)) return false;
		int64 Sent = 0; const auto Write = [&](const uint8* D, int32 N) { while (N > 0) { DWORD W = 0; if (C->Is()) { SetLastError(ERROR_WINHTTP_OPERATION_CANCELLED); return false; } if (!WinHttpWriteData(R, D, (DWORD)FMath::Min(N, 65536), &W) || !W) return false; D += W; N -= (int32)W; Sent += W; if (Q.OnSent) Q.OnSent(Sent); } return true; };
		if (Q.Source) { TArray<uint8> Piece; Piece.SetNumUninitialized(65536); while (Sent < Length) { const int32 N = Q.Source(Piece.GetData(), (int32)FMath::Min<int64>(Piece.Num(), Length - Sent)); if (N <= 0) { SetLastError(ERROR_WINHTTP_CONNECTION_ERROR); return false; } if (!Write(Piece.GetData(), N)) return false; } }
		else if (Q.Body.Num() && !Write(Q.Body.GetData(), Q.Body.Num())) return false;
		if (!WinHttpReceiveResponse(R, nullptr)) return false;
		DWORD Code = 0, Size = sizeof(Code); if (!WinHttpQueryHeaders(R, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &Code, &Size, WINHTTP_NO_HEADER_INDEX)) return false;
		DWORD HSize = 0; WinHttpQueryHeaders(R, WINHTTP_QUERY_RAW_HEADERS_CRLF, WINHTTP_HEADER_NAME_BY_INDEX, nullptr, &HSize, WINHTTP_NO_HEADER_INDEX); std::wstring Raw(HSize / sizeof(wchar_t) + 1, L'\0');
		if (HSize && WinHttpQueryHeaders(R, WINHTTP_QUERY_RAW_HEADERS_CRLF, WINHTTP_HEADER_NAME_BY_INDEX, Raw.data(), &HSize, WINHTTP_NO_HEADER_INDEX)) { TArray<FString> Lines; FString(Raw.c_str()).ParseIntoArrayLines(Lines); for (const FString& L : Lines) { FString K, V; if (L.Split(TEXT(":"), &K, &V)) A.Headers.Add(K.TrimStartAndEnd().ToLower(), V.TrimStartAndEnd()); } }
		const bool bSink = Q.Sink && Code >= 200 && Code < 300; if (bSink && Q.OnLength) { const FString L = A.Header(TEXT("Content-Length")); Q.OnLength(L.IsEmpty() ? -1 : FCString::Atoi64(*L)); }
		TArray<uint8> Piece; Piece.SetNumUninitialized(65536);
		for (;;) { DWORD N = 0; if (C->Is()) { SetLastError(ERROR_WINHTTP_OPERATION_CANCELLED); return false; } if (!WinHttpReadData(R, Piece.GetData(), (DWORD)Piece.Num(), &N)) return false; if (!N) break; if (bSink) { if (!Q.Sink(Piece.GetData(), (int32)N)) { SetLastError(ERROR_WINHTTP_OPERATION_CANCELLED); return false; } } else { if (A.Body.Num() > 64 * 1024 * 1024) { SetLastError(ERROR_WINHTTP_CONNECTION_ERROR); return false; } A.Body.Append(Piece.GetData(), (int32)N); } }
		A.Code = (int32)Code; return true;
	};
	const bool bOk = Run(); const DWORD E = bOk ? 0 : GetLastError();
	{ FScopeLock S(&GMCRealmsHttpLock); GMCRealmsHttpRunning.Remove(&C.Get()); } C->Detach();
	WinHttpCloseHandle(Connect); WinHttpCloseHandle(Session); if (!bOk) { Fail(C->Is() ? ERROR_WINHTTP_OPERATION_CANCELLED : E); A.Body.Reset(); } return A;
}

FMCRealmsHttpAnswer FMCRealmsHttp::Send() const
{
	FString At = Url; const auto Host = [](const FString& U) { const int32 S = U.Find(TEXT("://")); const int32 E = S < 0 ? INDEX_NONE : U.Find(TEXT("/"), ESearchCase::CaseSensitive, ESearchDir::FromStart, S + 3); return (E == INDEX_NONE ? U : U.Left(E)).ToLower(); };
	for (int32 i = 0;; ++i)
	{
		FMCRealmsHttpAnswer A = MCRealmsHttp_Once(*this, At); if (!bFollow || i >= 5 || Source || !(A.Code == 301 || A.Code == 302 || A.Code == 303 || A.Code == 307 || A.Code == 308)) return A;
		FString To = A.Header(TEXT("Location")); if (To.StartsWith(TEXT("/"))) To = Host(At) + To; if (To.IsEmpty() || (!bAnyHost && Host(To) != Host(At)) || (Verb != TEXT("GET"))) return A; At = To;
	}
}
