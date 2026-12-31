#include "Net/MCAccountService.h"
#include "Async/Async.h"
#include "Dom/JsonObject.h"
#include "HttpModule.h"
#include "Interfaces/IHttpRequest.h"
#include "Interfaces/IHttpResponse.h"
#include "MCUnreal.h"
#include "Misc/CommandLine.h"
#include "Net/MCAccount.h"
#include "Net/MCProtocol.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

namespace
{
using MCAccountService::FAnswer; using MCAccountService::FThen; TMap<FString, FString> Known; TArray<TFunction<void()>> Waiting; bool bHave = false, bAsks = false; double AskAgain = 0; int32 Failed = 0; // the addresses; who waits for the first list
const FString& TestHost() // empty: this is no test. "off": it has no service of its own
{
	static const FString H = [] { FString S, Other; const TCHAR* L = FCommandLine::Get(); if (FParse::Value(L, TEXT("-mcdiscoveryhost="), S)) return S; return FString(FParse::Param(L, TEXT("mcnoinput")) || FParse::Value(L, TEXT("-mcserviceshost="), Other) || FParse::Value(L, TEXT("-mcsessionhost="), Other) ? TEXT("off") : TEXT("")); }(); return H;
}
bool Begins(const FString& Url, const TCHAR* Real, const TCHAR* Test) { return Url.StartsWith(TestHost().IsEmpty() ? Real : Test) && !Url.Contains(TEXT("@")); } bool IsSafe(const FString& Url) { return Begins(Url, TEXT("https://"), TEXT("http://127.0.0.1:")); }
void Send(const FString& Url, const FString& Verb, bool bWithToken, const FString& Body, const FString& Stamp, FThen Then)
{
	const TSharedRef<IHttpRequest, ESPMode::ThreadSafe> Q = FHttpModule::Get().CreateRequest(); Q->SetURL(Url); Q->SetVerb(Verb); Q->SetTimeout(10); Q->SetHeader(TEXT("X-Client-Version"), MC_VERSION_NAME); if (bWithToken) Q->SetHeader(TEXT("Authorization"), TEXT("Bearer ") + MCAccount().AccessToken); if (!Stamp.IsEmpty()) Q->SetHeader(TEXT("If-None-Match"), Stamp); if (!Body.IsEmpty()) { Q->SetHeader(TEXT("Content-Type"), TEXT("application/json; charset=utf-8")); Q->SetContentAsString(Body); }
	Q->OnProcessRequestComplete().BindLambda([Then](FHttpRequestPtr, FHttpResponsePtr R, bool bCame)
	{
		FAnswer A; if (bCame && R) { A.Code = R->GetResponseCode(); A.Stamp = R->GetHeader(TEXT("ETag")); A.Again = FMath::Max(0.0, FCString::Atod(*R->GetHeader(TEXT("Retry-After")))); const FString Text = A.Code / 100 == 2 ? R->GetContentAsString().TrimStartAndEnd() : FString(); if (!Text.IsEmpty()) A.bUnreadable = !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), A.Json) || !A.Json; }
		if (IsInGameThread()) Then(A); else AsyncTask(ENamedThreads::GameThread, [Then, A] { Then(A); });
	});
	Q->ProcessRequest();
}
void FetchAddresses() // again after a day; if it fails after five minutes, then ten, twenty ...
{
	if (bAsks) return; bAsks = true; Send((TestHost().IsEmpty() ? FString(TEXT("https://discovery.minecraftservices.com")) : TestHost()) + TEXT("/minecraft/client"), TEXT("GET"), false, FString(), FString(), [](const FAnswer& A)
	{
		TMap<FString, FString> New; const TSharedPtr<FJsonObject>* All; if (A.Ok() && A.Json && A.Json->TryGetObjectField(TEXT("discovery"), All)) for (const auto& Service : (*All)->Values)
		{
			const TSharedPtr<FJsonObject>*S, *Points, *P; if (Service.Value && Service.Value->TryGetObject(S) && (*S)->TryGetObjectField(TEXT("endpoints"), Points)) for (const auto& Point : (*Points)->Values) if (FString Url; Point.Value && Point.Value->TryGetObject(P) && (*P)->TryGetStringField(TEXT("uri"), Url)) if (IsSafe(Url) || MCAccountService::IsSafeSocket(Url) || Url.StartsWith(TEXT("{signalingUri}")) || Url.StartsWith(TEXT("ws://{signalingUri}"))) New.Add(FString(*Service.Key) / FString(*Point.Key), Url);
		}
		bAsks = false; AskAgain = FPlatformTime::Seconds(); if (New.Num()) { Known = MoveTemp(New); bHave = true; Failed = 0; AskAgain += 86400; } else AskAgain += 300 << FMath::Min(Failed++, 6); UE_LOG(LogMCUnreal, Log, TEXT("FRIENDS: discovery answer %d, %d addresses"), A.Code, Known.Num()); for (const auto& F : TArray<TFunction<void()>>(MoveTemp(Waiting))) F();
	});
}
void WithAddresses(TFunction<void()> Then) { if (FPlatformTime::Seconds() >= AskAgain) FetchAddresses(); if (!bHave && bAsks) Waiting.Add(MoveTemp(Then)); else Then(); }
}

bool MCAccountService::IsOn() { return TestHost().IsEmpty() || IsSafe(TestHost()); }
bool MCAccountService::IsSafeSocket(const FString& Url) { return Begins(Url, TEXT("wss://"), TEXT("ws://127.0.0.1:")); }
void MCAccountService::Address(const FString& Of, TFunction<void(const FString&)> Then) { if (!MCAccount().IsValid() || !IsOn()) Then(FString()); else WithAddresses([Of, Then] { Then(Known.FindRef(Of)); }); }
void MCAccountService::Ask(const TCHAR* Verb, const FString& What, const FString& Body, const FString& Stamp, FThen Then)
{
	FAnswer Not; if (!MCAccount().IsValid()) { Not.Code = 401; Then(Not); return; } Not.bNoAddress = true; if (!IsOn()) { Then(Not); return; } WithAddresses([=, Verb = FString(Verb)] { if (const FString* Url = Known.Find(TEXT("player/") + What)) Send(*Url, Verb, true, Body, Stamp, Then); else Then(Not); });
}
