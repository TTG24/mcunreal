// MCRealmsHttp.h: the blocking web requests of Realms, for worker threads only (java.net.HttpURLConnection as com/mojang/realmsclient/client/
// Request.java uses it: separate connect and read limits, no proxy, a request that can be cancelled). Redirects stay on the host that was asked,
// so that the session headers never reach another one.
#pragma once

#include "CoreMinimal.h"
#include <atomic>

// Closes the connection under a running request (Request.cancel, UploadCancellation).
struct FMCRealmsCancel
{
	std::atomic<bool> bCancelled{ false };
	void Cancel();
	bool Is() const { return bCancelled.load(); }
	void Attach(void* InHandle); void Detach();
	~FMCRealmsCancel() { Detach(); }
private:
	FCriticalSection Lock; void* Handle = nullptr;
};

struct FMCRealmsHttpAnswer
{
	int32 Code = 0;                     // 0 = no answer, Error says why
	FString Error;                      // the message of the IOException
	TArray<uint8> Body; TMap<FString, FString> Headers; // names in lower case
	FString Text() const;               // UTF-8
	FString Header(const TCHAR* Name) const { const FString* H = Headers.Find(FString(Name).ToLower()); return H ? *H : FString(); }
};

struct FMCRealmsHttp
{
	FString Verb = TEXT("GET"), Url; TArray<TPair<FString, FString>> Headers;
	TArray<uint8> Body; bool bBody = false;                                  // bBody: a body is sent, also an empty one
	TFunction<int32(uint8*, int32)> Source; int64 SourceLength = 0;          // a long body, read piece by piece; -1 = broken
	TFunction<bool(const uint8*, int32)> Sink; TFunction<void(int64)> OnLength; // a long answer (only of a 2xx), and its Content-Length
	TFunction<void(int64)> OnSent;                                           // bytes of the body given to the connection so far
	int32 ConnectMs = 5000, ReadMs = 60000; bool bFollow = true, bAnyHost = false; // bAnyHost: redirects may leave the host (no session headers in it)
	TSharedPtr<FMCRealmsCancel, ESPMode::ThreadSafe> Cancel;
	FMCRealmsHttpAnswer Send() const;
};
bool MCRealmsHttp_IsLocal(const FString& Url); // http://127.0.0.1:<port>/..., what the test switch may point at
