// MCSignaling.cpp, see MCSignaling.h.
#include "Net/MCSignaling.h"
#include "Net/MCAccount.h"
#include "Net/MCFriendsService.h"
#include "MCUnreal.h"
#include "Async/Async.h"
#include "Containers/Ticker.h"
#include "Dom/JsonObject.h"
#include "HttpModule.h"
#include "Interfaces/IHttpRequest.h"
#include "Interfaces/IHttpResponse.h"
#include "IWebSocket.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "WebSocketsModule.h"

static constexpr double GMCSigTimeout = 15.0; // SIG.TIMEOUT, RPC.TIMEOUT

struct FMCSigState
{
	bool bStarted = false, bClosed = false, bRejected = false;     // SIG.started, closed, authenticationRejected
	int32 Connection = 0; bool bOpen = false;                      // counts the connections: an answer for an older one is ignored (SIG "client != connection"); bOpen = !RPC.closed
	TSharedPtr<IWebSocket> Socket;
	double PingEvery = 0, ReconnectMs = 1000.0;                    // pingInterval, reconnectDelayMs
	double NextPing = 0, PongDue = 0, ReconnectAt = 0, ConnectDue = 0; // pingTask, pongTimeout, reconnectTask and the 15 seconds for connecting; FPlatformTime::Seconds, 0 = not set
	FString SessionId, RequestId;
};
static FMCSigState& GMCSig = *new FMCSigState; // never freed: the socket's code may be unloaded before the statics are

static void MCSig_Connect();

static void MCSig_Close() // RPC.close: aborts the socket, then SIG.onDisconnected
{
	FMCSigState& S = GMCSig; if (!S.bOpen) return; S.bOpen = false; S.NextPing = S.PongDue = S.ConnectDue = 0; // stopHeartbeat
	if (const TSharedPtr<IWebSocket> W = MoveTemp(S.Socket)) { S.Socket.Reset(); W->Close(); } // its later calls find bOpen false or a newer connection
	if (S.bClosed || S.bRejected || S.ReconnectAt > 0) return;
	const double Wait = S.ReconnectMs / 2 + FMath::FRand() * (S.ReconnectMs / 2); S.ReconnectMs = FMath::Min(S.ReconnectMs * 2, 30000.0);
	S.ReconnectAt = FPlatformTime::Seconds() + Wait / 1000.0; UE_LOG(LogMCUnreal, Log, TEXT("FRIENDS: signaling reconnecting in %d ms"), (int32)Wait);
}

static void MCSig_Failed(int32 Connection, const FString& Why, bool bUnauthorized) // SIG.connectionFailed
{
	if (Connection != GMCSig.Connection || !GMCSig.bOpen) return;
	if (bUnauthorized) { GMCSig.bRejected = true; GMCSig.ReconnectAt = 0; UE_LOG(LogMCUnreal, Warning, TEXT("FRIENDS: signaling authentication rejected; reconnect disabled")); }
	else UE_LOG(LogMCUnreal, Warning, TEXT("FRIENDS: signaling connection failed: %s"), *Why);
	MCSig_Close();
}
static void MCSig_Broken(const TCHAR* Why) { UE_LOG(LogMCUnreal, Warning, TEXT("FRIENDS: %s"), Why); MCSig_Close(); } // RPC.fail

// ---- JSON-RPC ----
static TSharedRef<FJsonObject> MCSig_Envelope() { const TSharedRef<FJsonObject> O = MakeShared<FJsonObject>(); O->SetStringField(TEXT("jsonrpc"), TEXT("2.0")); return O; }
static void MCSig_Send(const TSharedRef<FJsonObject>& O)
{
	if (!GMCSig.Socket || !GMCSig.Socket->IsConnected()) { MCSig_Broken(TEXT("JSON-RPC send failed")); return; }
	FString T; FJsonSerializer::Serialize(O, TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&T)); GMCSig.Socket->Send(T);
}
static bool MCSig_NoId(const TSharedPtr<FJsonValue>& Id) { return !Id || Id->IsNull(); }
static void MCSig_SendError(const TSharedPtr<FJsonValue>& Id, int32 Code, const TCHAR* Message) // RPC.sendError
{
	const TSharedRef<FJsonObject> O = MCSig_Envelope(), E = MakeShared<FJsonObject>(); O->SetField(TEXT("id"), Id ? Id : TSharedPtr<FJsonValue>(MakeShared<FJsonValueNull>()));
	E->SetNumberField(TEXT("code"), Code); E->SetStringField(TEXT("message"), Message); O->SetObjectField(TEXT("error"), E); MCSig_Send(O);
}
static void MCSig_Reply(const TSharedPtr<FJsonValue>& Id) // SIG.reply with an empty object
{
	if (MCSig_NoId(Id)) return; const TSharedRef<FJsonObject> O = MCSig_Envelope(); O->SetField(TEXT("id"), Id); O->SetObjectField(TEXT("result"), MakeShared<FJsonObject>()); MCSig_Send(O);
}

static bool MCSig_Str(const FJsonObject& O, const TCHAR* Key, FString& Out) { const TSharedPtr<FJsonValue> V = O.TryGetField(Key); if (!V || V->Type != EJson::String) return false; Out = V->AsString(); return true; } // RPC.requiredString
static bool MCSig_Uuid(const FJsonObject& O, const TCHAR* Key, FGuid& Out) // SM.uuid: a string with or without dashes, or four 32 bit numbers
{
	const TSharedPtr<FJsonValue> V = O.TryGetField(Key); if (!V) return false;
	if (V->Type == EJson::String) { const FString T = V->AsString(); return (T.Len() == 32 || T.Len() == 36) && FGuid::Parse(T, Out); }
	const TArray<TSharedPtr<FJsonValue>>* A = nullptr; if (!V->TryGetArray(A) || A->Num() != 4) return false;
	for (int32 i = 0; i < 4; ++i) { double D = 0; if (!(*A)[i] || (*A)[i]->Type != EJson::Number || !(*A)[i]->TryGetNumber(D) || D != FMath::FloorToDouble(D) || D < -2147483648.0 || D > 2147483647.0) return false; Out[i] = (uint32)(int32)D; }
	return true;
}

// SM.parse of the two methods the service calls, and what Minecraft.java:764-765 does with them. False: the parameters are not understood.
static bool MCSig_Update(const TSharedPtr<FJsonValue>& Id, const TSharedPtr<FJsonValue>& Params, bool bPresence)
{
	const TArray<TSharedPtr<FJsonValue>>* A = nullptr; TSharedPtr<FJsonValue> V = Params; if (V && V->TryGetArray(A) && A->Num()) V = (*A)[0]; // the first of a list, or the object itself
	const TSharedPtr<FJsonObject>* O = nullptr; if (!V || V->Type != EJson::Object || !V->TryGetObject(O)) return false;
	if (bPresence)
	{
		FMCPresenceDto P; FGuid Pmid; FString Status, Updated; bool bKnown = false;
		if (!MCSig_Uuid(**O, TEXT("profileId"), P.Id) || !MCSig_Uuid(**O, TEXT("pmid"), Pmid) || !MCSig_Str(**O, TEXT("status"), Status) || !MCSig_Str(**O, TEXT("lastUpdated"), Updated) || !FDateTime::ParseIso8601(*Updated, P.Updated)) return false;
		for (int32 i = 0; i <= (int32)EMCPresence::Offline; ++i) if (Status.Equals(MCPresence_Name((EMCPresence)i), ESearchCase::CaseSensitive)) { P.Status = (EMCPresence)i; bKnown = true; }
		if (!bKnown) return false; P.Pmid = Pmid.ToString(EGuidFormats::Digits).ToLower(); MCSig_Reply(Id); GMCSocial.UpdatePresenceWith(P); return true;
	}
	static const TCHAR* const Kinds[4] = { TEXT("ADD"), TEXT("REMOVE"), TEXT("ACCEPT"), TEXT("REJECT") }; // EMCFriendUpdate
	FMCFriendDto F; FString Kind; if (!MCSig_Uuid(**O, TEXT("profileId"), F.Id) || !MCSig_Str(**O, TEXT("name"), F.Name) || !MCSig_Str(**O, TEXT("updateType"), Kind)) return false;
	for (int32 i = 0; i < 4; ++i) if (Kind.Equals(Kinds[i], ESearchCase::CaseSensitive)) { MCSig_Reply(Id); GMCSocial.ApplyFriendUpdate((EMCFriendUpdate)i, F); return true; }
	return false;
}

static void MCSig_Method(const TSharedPtr<FJsonValue>& Id, const FString& Method, const TSharedPtr<FJsonValue>& Params) // SIG.handleMethod
{
	const auto Refuse = [&](int32 Code, const TCHAR* Message) { UE_LOG(LogMCUnreal, Warning, TEXT("FRIENDS: signaling method %s failed: %s"), *Method.Left(80), Message); if (!MCSig_NoId(Id)) MCSig_SendError(Id, Code, Message); };
	const bool bPresence = Method.Equals(TEXT("Java_PresenceUpdated_v1_0"), ESearchCase::CaseSensitive);
	if (Method.Equals(TEXT("System_Pong_v1_0"), ESearchCase::CaseSensitive)) { GMCSig.PongDue = 0; MCSig_Reply(Id); }
	else if (bPresence || Method.Equals(TEXT("Java_FriendsUpdated_v1_0"), ESearchCase::CaseSensitive)) { if (!MCSig_Update(Id, Params, bPresence)) Refuse(-32602, bPresence ? TEXT("Invalid PresenceUpdated params") : TEXT("Invalid FriendsUpdated params")); }
	else Refuse(-32601, TEXT("Method not found"));
}

static void MCSig_Message(const FString& Text) // RPC.receiveText, handleMessage
{
	TSharedPtr<FJsonObject> O; FString Version, Method; if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), O) || !O || !MCSig_Str(*O, TEXT("jsonrpc"), Version) || Version != TEXT("2.0")) { MCSig_Broken(TEXT("Invalid JSON-RPC message")); return; }
	const TSharedPtr<FJsonValue> Id = O->TryGetField(TEXT("id")); if (!MCSig_NoId(Id) && Id->Type != EJson::String && Id->Type != EJson::Number) { UE_LOG(LogMCUnreal, Warning, TEXT("FRIENDS: invalid JSON-RPC request id")); MCSig_SendError(nullptr, -32600, TEXT("Invalid Request")); return; }
	const bool bMethod = O->HasField(TEXT("method")), bResult = O->HasField(TEXT("result")), bError = O->HasField(TEXT("error")); if (bMethod && !MCSig_Str(*O, TEXT("method"), Method)) { MCSig_Broken(TEXT("Invalid JSON-RPC message")); return; }
	if (bMethod && !bResult && !bError)
	{
		const TSharedPtr<FJsonValue> Params = O->TryGetField(TEXT("params")); if (!Params || Params->Type == EJson::Object || Params->Type == EJson::Array) { MCSig_Method(Id, Method, Params); return; }
		UE_LOG(LogMCUnreal, Warning, TEXT("FRIENDS: invalid JSON-RPC params for %s"), *Method.Left(80)); if (!MCSig_NoId(Id)) MCSig_SendError(Id, -32602, TEXT("Invalid params")); return;
	}
	if (!bMethod && bResult != bError) { UE_LOG(LogMCUnreal, Warning, TEXT("FRIENDS: ignoring an unsolicited JSON-RPC response")); return; }
	UE_LOG(LogMCUnreal, Warning, TEXT("FRIENDS: invalid JSON-RPC envelope")); if (Id && bMethod) MCSig_SendError(Id, -32600, TEXT("Invalid Request"));
}

// ---- connecting ----
static TMap<FString, FString> MCSig_Headers() { return { { TEXT("x-mojangauth"), MCAccount().AccessToken }, { TEXT("Session-Id"), GMCSig.SessionId }, { TEXT("Request-Id"), GMCSig.RequestId } }; }

static void MCSig_Open(int32 C, const FString& Url) // SIG.connectSocket
{
	GMCSig.ConnectDue = FPlatformTime::Seconds() + GMCSigTimeout; const TSharedRef<IWebSocket> W = FWebSocketsModule::Get().CreateWebSocket(Url, FString(), MCSig_Headers()); GMCSig.Socket = W;
	W->OnConnected().AddLambda([C] { if (C != GMCSig.Connection || !GMCSig.bOpen) return; UE_LOG(LogMCUnreal, Log, TEXT("FRIENDS: signaling connected")); GMCSig.ConnectDue = 0; GMCSig.ReconnectMs = 1000.0; GMCSig.NextPing = FPlatformTime::Seconds(); }); // SIG.onConnected: the first ping at once
	W->OnConnectionError().AddLambda([C](const FString& Error) { MCSig_Failed(C, Error, Error.Contains(TEXT("unauthorized"))); }); // libwebsockets' text for a 401: "HS: ws upgrade unauthorized"
	W->OnClosed().AddLambda([C](int32 Code, const FString& Reason, bool) { if (C != GMCSig.Connection || !GMCSig.bOpen) return; UE_LOG(LogMCUnreal, Log, TEXT("FRIENDS: signaling disconnected (%d): %s"), Code, *Reason.Left(120)); MCSig_Close(); });
	W->OnMessage().AddLambda([C](const FString& Text) { if (C == GMCSig.Connection && GMCSig.bOpen) MCSig_Message(Text); });
	W->Connect();
}

static int32 MCSig_SecondOfDay(const FString& T) // LocalTime.parse(...).toSecondOfDay(): HH:mm[:ss[.fraction]], -1 = not a time
{
	TArray<FString> P; T.ParseIntoArray(P, TEXT(":"), false); if (P.Num() != 2 && P.Num() != 3) return -1; int32 V[3] = { 0, 0, 0 };
	for (int32 i = 0; i < P.Num(); ++i) { FString N = P[i], Rest; if (i == 2 && P[i].Split(TEXT("."), &N, &Rest) && !Rest.IsNumeric() && !Rest.IsEmpty()) return -1; if (N.Len() != 2 || !FChar::IsDigit(N[0]) || !FChar::IsDigit(N[1])) return -1; V[i] = FCString::Atoi(*N); }
	return V[0] < 24 && V[1] < 60 && V[2] < 60 ? V[0] * 3600 + V[1] * 60 + V[2] : -1;
}

static void MCSig_Connect() // SIG.connect, fetchConfiguration
{
	FMCSigState& S = GMCSig; if (S.bClosed || S.bRejected) return; const int32 C = ++S.Connection; S.bOpen = true;
	MCFriends_ServiceUrl(TEXT("signaling/getConfiguration"), [C](const FString& Url)
	{
		if (C != GMCSig.Connection || !GMCSig.bOpen) return; if (!Url.StartsWith(TEXT("http"))) { MCSig_Failed(C, TEXT("the discovery names no address for it"), false); return; }
		const TSharedRef<IHttpRequest, ESPMode::ThreadSafe> Q = FHttpModule::Get().CreateRequest(); Q->SetURL(Url); Q->SetVerb(TEXT("GET")); Q->SetTimeout((float)GMCSigTimeout); for (const auto& H : MCSig_Headers()) Q->SetHeader(H.Key, H.Value);
		Q->OnProcessRequestComplete().BindLambda([C](FHttpRequestPtr, FHttpResponsePtr R, bool bOk)
		{
			const int32 Code = bOk && R ? R->GetResponseCode() : 0; const FString Body = Code == 200 ? R->GetContentAsString() : FString();
			const auto Go = [C, Code, Body]
			{
				if (C != GMCSig.Connection || !GMCSig.bOpen) return; if (Code != 200) { MCSig_Failed(C, FString::Printf(TEXT("Signaling configuration returned HTTP %d"), Code), Code == 401); return; }
				TSharedPtr<FJsonObject> J; const TSharedPtr<FJsonObject>* Result = nullptr; FString Uri, Every; if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Body), J) || !J || !J->TryGetObjectField(TEXT("result"), Result)) { MCSig_Failed(C, TEXT("Signaling configuration is missing result"), false); return; }
				if (!(*Result)->TryGetStringField(TEXT("signalingUri"), Uri) || !(*Result)->TryGetStringField(TEXT("pingFrequency"), Every)) { MCSig_Failed(C, TEXT("Signaling configuration is missing signalingUri or pingFrequency"), false); return; }
				const int32 Seconds = MCSig_SecondOfDay(Every); if (Seconds <= 0) { MCSig_Failed(C, TEXT("Signaling pingFrequency must be at least one second"), false); return; } GMCSig.PingEvery = Seconds;
				MCFriends_ServiceUrl(TEXT("signaling/connect"), [C, Uri](const FString& Pattern)
				{
					if (C != GMCSig.Connection || !GMCSig.bOpen) return; const FString Address = Pattern.Replace(TEXT("{signalingUri}"), *Uri, ESearchCase::CaseSensitive);
					if (!MCFriends_SocketUrlOk(Address)) { MCSig_Failed(C, TEXT("Signaling configuration must provide a secure WebSocket URI"), false); return; } MCSig_Open(C, Address);
				});
			};
			if (IsInGameThread()) Go(); else AsyncTask(ENamedThreads::GameThread, Go);
		});
		Q->ProcessRequest();
	});
}

static bool MCSig_Tick(float) // the scheduled tasks of SIG
{
	FMCSigState& S = GMCSig; if (S.bClosed) return false; const double Now = FPlatformTime::Seconds();
	if (S.ReconnectAt > 0 && Now >= S.ReconnectAt) { S.ReconnectAt = 0; MCSig_Connect(); }
	if (S.ConnectDue > 0 && Now >= S.ConnectDue) MCSig_Failed(S.Connection, TEXT("timed out"), false);
	if (S.PongDue > 0 && Now >= S.PongDue) { S.NextPing = S.PongDue = 0; UE_LOG(LogMCUnreal, Warning, TEXT("FRIENDS: signaling pong timed out after 15 seconds")); MCSig_Close(); } // onPongTimeout
	if (S.NextPing > 0 && Now >= S.NextPing) // ping: not while one is unanswered
	{
		S.NextPing = Now + S.PingEvery; if (S.PongDue > 0) return true; S.PongDue = Now + GMCSigTimeout;
		const TSharedRef<FJsonObject> O = MCSig_Envelope(); O->SetStringField(TEXT("method"), TEXT("System_Ping_v1_0")); MCSig_Send(O); // sendNotification: neither an id nor params
	}
	return true;
}

void MCSignaling_Start()
{
	FMCSigState& S = GMCSig; if (S.bStarted || S.bClosed) return; S.bStarted = true; S.SessionId = FGuid::NewGuid().ToString(EGuidFormats::DigitsWithHyphensLower); S.RequestId = FGuid::NewGuid().ToString(EGuidFormats::DigitsWithHyphensLower);
	FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateStatic(&MCSig_Tick)); MCSig_Connect();
}
void MCSignaling_Stop() { GMCSig.bClosed = true; GMCSig.ReconnectAt = 0; MCSig_Close(); }
