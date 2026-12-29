// MCFriendsService.cpp, see MCFriendsService.h. PSM / RFL / PH / FLA are the client classes named there; MSF = MinecraftServicesFriendsService, MSU =
// MinecraftServicesUserApiService, MSD = MinecraftServicesDiscoveryService and MC = MinecraftClient of authlib 13.0.85.
#include "Net/MCFriendsService.h"
#include "Net/MCProtocol.h"
#include "Net/MCAccount.h"
#include "Net/MCLanShare.h"      // GMCLanShare: the own world is published (MultiplayerScope.LAN)
#include "Net/MCSignaling.h"
#include "Net/MCServerPacks.h"   // MCOwnWorldKey: the bundled server stands for the singleplayer server
#include "Gui/MCChat.h"          // GMCBootState
#include "Gui/MCHud.h"           // GMCHud.Toasts, bOnline
#include "Gui/MCTooltip.h"       // MCLang
#include "Gui/MCGameScreens.h"   // the social screen's hidden players
#include "Gui/MCMainMenu.h"      // GMCMenuFriends: the presence-aware screen
#include "Player/MCOptions.h"
#include "MCUnreal.h"
#include "Async/Async.h"
#include "Containers/Ticker.h"
#include "Dom/JsonObject.h"
#include "HttpModule.h"
#include "Interfaces/IHttpRequest.h"
#include "Interfaces/IHttpResponse.h"
#include "Misc/CommandLine.h"
#include "Misc/CoreDelegates.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

FMCSocialManager GMCSocial;

static const TCHAR* GMCFsPresenceNames[6] = { TEXT("PLAYING_HOSTED_SERVER"), TEXT("PLAYING_SERVER"), TEXT("PLAYING_REALMS"), TEXT("PLAYING_OFFLINE"), TEXT("ONLINE"), TEXT("OFFLINE") };
const TCHAR* MCPresence_Name(EMCPresence P) { return GMCFsPresenceNames[(int32)P]; }

// ---- the transport ----
struct FMCFsAnswer { int32 Code = 0; bool bNoService = false, bBadJson = false; TSharedPtr<FJsonObject> Json; FString Etag; double RetryAfter = 0; bool Ok() const { return Code >= 200 && Code < 400 && !bBadJson; } };
using FMCFsDone = TFunction<void(const FMCFsAnswer&)>;

static TMap<FString, FString> GMCFsUrls;            // "player/getFriends" -> address
static TArray<TFunction<void()>> GMCFsWaiting;      // requests that came before the first answer
static bool GMCFsHave = false, GMCFsBusy = false; static double GMCFsNext = 0; static int32 GMCFsFails = 0;

static FString MCFs_TestHost() // an automated run, or one whose other account services are replaced, never asks the real service unless told to
{
	FString H; if (FParse::Value(FCommandLine::Get(), TEXT("-mcdiscoveryhost="), H)) return H;
	return FParse::Param(FCommandLine::Get(), TEXT("mcnoinput")) || FParse::Value(FCommandLine::Get(), TEXT("-mcserviceshost="), H) || FParse::Value(FCommandLine::Get(), TEXT("-mcsessionhost="), H) ? FString(TEXT("off")) : FString();
}
static bool MCFs_Local(const FString& U) { return U.StartsWith(TEXT("http://127.0.0.1:")) && !U.Contains(TEXT("@")); }
// Where a request may go: https only; with a test host only this computer.
static bool MCFs_UrlOk(const FString& U) { return MCFs_TestHost().IsEmpty() ? U.StartsWith(TEXT("https://")) && !U.Contains(TEXT("@")) : MCFs_Local(U); }
bool MCFriends_SocketUrlOk(const FString& U) { return U.StartsWith(MCFs_TestHost().IsEmpty() ? TEXT("wss://") : TEXT("ws://127.0.0.1:")) && !U.Contains(TEXT("@")); }

// MC.createUrlConnection / readInputStream: 5 s, X-Client-Version, the token, If-None-Match; 304 has no body
static void MCFs_Http(const FString& Url, const TCHAR* Verb, bool bToken, const FString& Body, const FString& Etag, FMCFsDone Done)
{
	const TSharedRef<IHttpRequest, ESPMode::ThreadSafe> Q = FHttpModule::Get().CreateRequest(); Q->SetURL(Url); Q->SetVerb(Verb); Q->SetTimeout(10.0f);
	Q->SetHeader(TEXT("X-Client-Version"), MC_VERSION_NAME); if (bToken) Q->SetHeader(TEXT("Authorization"), TEXT("Bearer ") + MCAccount().AccessToken);
	if (!Etag.IsEmpty()) Q->SetHeader(TEXT("If-None-Match"), Etag); if (!Body.IsEmpty()) { Q->SetHeader(TEXT("Content-Type"), TEXT("application/json; charset=utf-8")); Q->SetContentAsString(Body); }
	Q->OnProcessRequestComplete().BindLambda([Done](FHttpRequestPtr, FHttpResponsePtr R, bool bOk)
	{
		FMCFsAnswer A; A.Code = bOk && R ? R->GetResponseCode() : 0;
		if (A.Code)
		{
			A.Etag = R->GetHeader(TEXT("ETag")); const double Wait = FCString::Atod(*R->GetHeader(TEXT("Retry-After"))); if (Wait > 0) A.RetryAfter = Wait;
			const FString Text = A.Code >= 200 && A.Code < 300 ? R->GetContentAsString() : FString(); if (!Text.TrimStartAndEnd().IsEmpty()) A.bBadJson = !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), A.Json) || !A.Json;
		}
		if (IsInGameThread()) Done(A); else AsyncTask(ENamedThreads::GameThread, [Done, A] { Done(A); });
	});
	Q->ProcessRequest();
}

// MSD: asked once, again after 24 hours; a failure is tried again after 5 minutes, doubled up to six times
static void MCFs_Discover()
{
	if (GMCFsBusy) return; GMCFsBusy = true; const FString Test = MCFs_TestHost();
	MCFs_Http((Test.IsEmpty() ? FString(TEXT("https://discovery.minecraftservices.com")) : Test) + TEXT("/minecraft/client"), TEXT("GET"), false, FString(), FString(), [](const FMCFsAnswer& A)
	{
		GMCFsBusy = false; const TSharedPtr<FJsonObject>* D = nullptr; TMap<FString, FString> Urls;
		if (A.Ok() && A.Json && A.Json->TryGetObjectField(TEXT("discovery"), D)) for (const auto& Service : (*D)->Values)
		{
			const TSharedPtr<FJsonObject>* S = nullptr; const TSharedPtr<FJsonObject>* E = nullptr; if (!Service.Value || !Service.Value->TryGetObject(S) || !(*S)->TryGetObjectField(TEXT("endpoints"), E)) continue;
			for (const auto& Point : (*E)->Values) { const TSharedPtr<FJsonObject>* P = nullptr; FString U; if (Point.Value && Point.Value->TryGetObject(P) && (*P)->TryGetStringField(TEXT("uri"), U) && (MCFs_UrlOk(U) || MCFriends_SocketUrlOk(U) || U.StartsWith(TEXT("{signalingUri}")) || U.StartsWith(TEXT("ws://{signalingUri}")))) Urls.Add(FString(*Service.Key) + TEXT("/") + FString(*Point.Key), U); }
		}
		const double Now = FPlatformTime::Seconds();
		if (Urls.Num()) { GMCFsUrls = MoveTemp(Urls); GMCFsHave = true; GMCFsFails = 0; GMCFsNext = Now + 86400.0; }
		else { GMCFsNext = Now + 300.0 * (1 << FMath::Min(GMCFsFails, 6)); ++GMCFsFails; }
		UE_LOG(LogMCUnreal, Log, TEXT("FRIENDS: discovery answer %d, %d addresses"), A.Code, GMCFsUrls.Num());
		TArray<TFunction<void()>> W = MoveTemp(GMCFsWaiting); GMCFsWaiting.Reset(); for (const TFunction<void()>& F : W) F();
	});
}

static void MCFs_Player(const FString& Endpoint, const TCHAR* Verb, const FString& Body, const FString& Etag, FMCFsDone Done)
{
	const FString Test = MCFs_TestHost();
	if (!MCAccount().IsValid()) { FMCFsAnswer A; A.Code = 401; Done(A); return; }                       // a token nobody knows
	if (!Test.IsEmpty() && !MCFs_Local(Test)) { FMCFsAnswer A; A.bNoService = true; Done(A); return; }  // switched off
	auto Go = [Endpoint, Verb = FString(Verb), Body, Etag, Done]
	{
		const FString* U = GMCFsUrls.Find(TEXT("player/") + Endpoint); if (!U) { FMCFsAnswer A; A.bNoService = true; Done(A); return; } // no address: SERVICE_UNAVAILABLE
		MCFs_Http(*U, *Verb, true, Body, Etag, Done);
	};
	if (FPlatformTime::Seconds() >= GMCFsNext) MCFs_Discover();
	if (!GMCFsHave && GMCFsBusy) GMCFsWaiting.Add(Go); else Go();
}

void MCFriends_ServiceUrl(const FString& Key, TFunction<void(const FString&)> Done) // MSD.getUrl
{
	const FString Test = MCFs_TestHost(); if (!MCAccount().IsValid() || (!Test.IsEmpty() && !MCFs_Local(Test))) { Done(FString()); return; }
	auto Go = [Key, Done] { const FString* U = GMCFsUrls.Find(Key); Done(U ? *U : FString()); };
	if (FPlatformTime::Seconds() >= GMCFsNext) MCFs_Discover(); if (!GMCFsHave && GMCFsBusy) GMCFsWaiting.Add(Go); else Go();
}

static FString MCFs_Id(const FGuid& G) { return G.ToString(EGuidFormats::Digits).ToLower(); } // UUIDTypeAdapter: without dashes

static EMCFriendsResult MCFs_HttpError(int32 Code) // MSF.handleHttpError
{
	return Code == 429 ? EMCFriendsResult::TooManyRequests : Code >= 500 ? EMCFriendsResult::ServiceNotAvailable : Code == 403 ? EMCFriendsResult::Forbidden
		: Code == 400 ? EMCFriendsResult::UnknownProfile : Code == 401 ? EMCFriendsResult::Unauthorized : EMCFriendsResult::Error;
}

static void MCFs_List(const FJsonObject& J, const TCHAR* Key, TArray<FMCFriendDto>& Out)
{
	Out.Reset(); const TArray<TSharedPtr<FJsonValue>>* A = nullptr; if (!J.TryGetArrayField(Key, A)) return; // null -> an empty list
	for (const TSharedPtr<FJsonValue>& V : *A) { const TSharedPtr<FJsonObject>* O = nullptr; FMCFriendDto F; FString Id; if (V && V->TryGetObject(O) && (*O)->TryGetStringField(TEXT("profileId"), Id) && FGuid::Parse(Id, F.Id)) { (*O)->TryGetStringField(TEXT("name"), F.Name); Out.Add(F); } }
}
static FMCFriendData MCFs_Data(const FJsonObject& J) { FMCFriendData D; MCFs_List(J, TEXT("friends"), D.Friends); MCFs_List(J, TEXT("incomingRequests"), D.Incoming); MCFs_List(J, TEXT("outgoingRequests"), D.Outgoing); return D; }

// ---- PlayerSocialManager ----
void FMCSocialManager::Start()
{
	if (bStarted) return; bStarted = true;
	FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([](float) { GMCSocial.Tick(); return true; }));
	FCoreDelegates::OnEnginePreExit.AddLambda([] { GMCSocial.Exit(); });
	if (!MCAccount().IsValid()) return; // OFFLINE_PROPERTIES: friends off, no requests
	const FString Test = MCFs_TestHost(); if (Test.IsEmpty() || MCFs_Local(Test)) MCSignaling_Start(); // Minecraft.java:760-766, whatever the friends list is set to
	MCFs_Player(TEXT("getAttributes"), TEXT("GET"), FString(), FString(), [this](const FMCFsAnswer& A) // MSU.fetchProperties
	{
		if (!A.Ok() || !A.Json) { UE_LOG(LogMCUnreal, Warning, TEXT("FRIENDS: the account's properties cannot be read (%d)"), A.Code); return; } // Minecraft.java:433-440 -> OFFLINE_PROPERTIES
		FMCUserFlags F; F.bChatAllowed = F.bServersAllowed = F.bRealmsAllowed = false; const TSharedPtr<FJsonObject>* O = nullptr;
		if (A.Json->TryGetObjectField(TEXT("privileges"), O))
		{
			const auto On = [&](const TCHAR* K) { const TSharedPtr<FJsonObject>* P = nullptr; bool b = false; if ((*O)->TryGetObjectField(K, P)) (*P)->TryGetBoolField(TEXT("enabled"), b); return b; };
			F.bChatAllowed = On(TEXT("onlineChat")); F.bServersAllowed = On(TEXT("multiplayerServer")); F.bRealmsAllowed = On(TEXT("multiplayerRealms")); F.bTelemetry = On(TEXT("telemetry")); F.bOptionalTelemetry = On(TEXT("optionalTelemetry"));
		}
		if (A.Json->TryGetObjectField(TEXT("profanityFilterPreferences"), O)) (*O)->TryGetBoolField(TEXT("profanityFilterOn"), F.bProfanityFilter);
		FString S; if (A.Json->TryGetObjectField(TEXT("friendsPreferences"), O)) { if ((*O)->TryGetStringField(TEXT("friends"), S)) F.bFriends = S == TEXT("ENABLED"); if ((*O)->TryGetStringField(TEXT("acceptInvites"), S)) F.bAcceptInvites = S == TEXT("ENABLED"); }
		if (A.Json->TryGetObjectField(TEXT("chatPreferences"), O) && (*O)->TryGetStringField(TEXT("textCommunication"), S)) { if (S == TEXT("ENABLED")) F.bChatAllowed = true; else if (S == TEXT("FRIENDS_ONLY")) F.bChatAllowed = F.bChatFriendsOnly = true; }
		Flags = F; bFlagsKnown = true; bAllowRequests = F.bAcceptInvites; SetFriendListEnabled(F.bFriends); // PSM constructor :56-57, Minecraft.java:622-624
	});
}

void FMCSocialManager::Exit() { if (bStarted && bListEnabled && Latest.Friends.Num()) PostPresence(EMCPresence::Offline, false); MCSignaling_Stop(); } // PH.sendOfflinePresence (:106-110)

void FMCSocialManager::SetFriendListEnabled(bool b) { bListEnabled = b; if (b) NextTick = 0; } // RFL.start: the first tick comes at once; stop keeps the state and the last data

EMCFriendState FMCSocialManager::FriendState(const FGuid& Id) const
{
	const auto Has = [&](const TArray<FMCFriendDto>& L) { return L.ContainsByPredicate([&](const FMCFriendDto& F) { return F.Id == Id; }); };
	return Has(Latest.Friends) ? EMCFriendState::Friends : Has(Latest.Outgoing) ? EMCFriendState::RequestSent : Has(Latest.Incoming) ? EMCFriendState::RequestReceived : EMCFriendState::NotFriends;
}
bool FMCSocialManager::IsBlocked(const FGuid& Id) const { return (bWasOnlineMode && BlockList.Contains(Id)) || GMCGameScreens.Social.Blocked.Contains(Id); }
EMCFriendVisibility FMCSocialManager::Visibility(const FGuid& Id) const { return IsBlocked(Id) ? EMCFriendVisibility::Blocked : GMCGameScreens.Social.IsHidden(Id) ? EMCFriendVisibility::Muted : EMCFriendVisibility::Normal; }

static void MCFs_FailureToast(EMCFriendsResult R) // PSM.showFailureToast
{
	const TCHAR* Key = R == EMCFriendsResult::TooManyRequests ? TEXT("gui.friends.error.rateLimited.message") : R == EMCFriendsResult::UnknownProfile ? TEXT("gui.friends.error.user_may_lack_active_profile")
		: R == EMCFriendsResult::Unauthorized ? TEXT("gui.friends.error.unauthorized") : R == EMCFriendsResult::ServiceNotAvailable ? TEXT("gui.friends.error.unavailable.message") : TEXT("gui.friends.error.failed.message");
	GMCHud.Toasts.AddSystemToast(MCToastId::FriendSystemNotification, MCPlainText(MCLang(Key)), FMCRichText(), -1.0);
}

void FMCSocialManager::RunAction(const FString& Endpoint, const TCHAR* Verb, const FString& Body, bool bAnswerIsList, FDone Done)
{
	MCFs_Player(Endpoint, Verb, Body, FString(), [this, bAnswerIsList, Done](const FMCFsAnswer& A)
	{
		EMCFriendsResult R = EMCFriendsResult::Success;
		if (A.bNoService || A.Code == 0) R = EMCFriendsResult::ServiceNotAvailable; else if (A.Code >= 400) R = MCFs_HttpError(A.Code); else if (A.bBadJson) R = EMCFriendsResult::Error; // MSF.putFriendAction
		if (R != EMCFriendsResult::Success) { MCFs_FailureToast(R); if (Done) Done(R); return; }
		if (bAnswerIsList && A.Json) { RequestCooldown = FPlatformTime::Seconds() + 10.0; FriendsEtag.Reset(); Cache = MCFs_Data(*A.Json); }
		ForceUpdate([Done] { if (Done) Done(EMCFriendsResult::Success); });
	});
}

static FString MCFs_ActionBody(const TCHAR* Field, const FString& Value, const TCHAR* Type) // FriendActionRequest
{
	const TSharedRef<FJsonObject> B = MakeShared<FJsonObject>(); B->SetStringField(Field, Value); B->SetStringField(TEXT("updateType"), Type); FString S; FJsonSerializer::Serialize(B, TJsonWriterFactory<>::Create(&S)); return S;
}
void FMCSocialManager::SendRequest(const FString& Name, FDone Done) { RunAction(TEXT("updateFriends"), TEXT("PUT"), MCFs_ActionBody(TEXT("name"), Name, TEXT("ADD")), true, Done); }
void FMCSocialManager::Perform(const FGuid& Id, EMCFriendAction Action) // FLA.performFriendAction (:73-84)
{
	if (Action == EMCFriendAction::None) return; ++ActionCount; PendingActions.Add(Id, Action);
	const bool bAdd = Action == EMCFriendAction::AddFriend || Action == EMCFriendAction::AcceptIncoming;
	RunAction(TEXT("updateFriends"), TEXT("PUT"), MCFs_ActionBody(TEXT("profileId"), MCFs_Id(Id), bAdd ? TEXT("ADD") : TEXT("REMOVE")), true, [this, Id](EMCFriendsResult) { PendingActions.Remove(Id); ++ListVersion; });
}
void FMCSocialManager::UpdateSettings(bool bFriendsList, bool bAllowInvites, FDone Done) // UserAttributesRequest
{
	const FString Body = FString::Printf(TEXT("{\"friendsPreferences\":{\"friends\":\"%s\",\"acceptInvites\":\"%s\"}}"), bFriendsList ? TEXT("ENABLED") : TEXT("DISABLED"), bAllowInvites ? TEXT("ENABLED") : TEXT("DISABLED"));
	RunAction(TEXT("updateAttributes"), TEXT("POST"), Body, false, Done);
}
void FMCSocialManager::ApplySettings(bool bFriendsList, bool bAllowInvites, TFunction<void(bool)> OnResult)
{
	UpdateSettings(bFriendsList, bAllowInvites, [this, bFriendsList, bAllowInvites, OnResult](EMCFriendsResult R) { const bool bOk = R == EMCFriendsResult::Success; if (bOk) { SetFriendListEnabled(bFriendsList); SetAllowFriendRequests(bAllowInvites); } if (OnResult) OnResult(bOk); });
}

// ---- RemoteFriendListUpdateHandler ----
void FMCSocialManager::ForceUpdate(TFunction<void()> Done) // forceUpdate (:233-255)
{
	if (!bListEnabled) { Done(); return; } WaitingUpdates.Add(Done); if (!bUpdating) RunUpdate(); // the scheduler has one thread: a second update waits for the first
}

void FMCSocialManager::RunUpdate() // runUpdateFriendDataInternal over MSF.getFriendData
{
	bUpdating = true; const int32 Serving = WaitingUpdates.Num();
	auto Finish = [this, Serving](EMCFriendsResult R)
	{
		FinishUpdate(R); TArray<TFunction<void()>> Now(WaitingUpdates.GetData(), Serving); WaitingUpdates.RemoveAt(0, Serving); for (const TFunction<void()>& F : Now) F();
		if (WaitingUpdates.Num() && !bUpdating) RunUpdate();
	};
	if (FPlatformTime::Seconds() < RequestCooldown) { Finish(EMCFriendsResult::Success); return; } // MSF.canMakeRequest: the copy of the last ten seconds is fresh enough
	RequestCooldown = FPlatformTime::Seconds() + 10.0; // MSF.getFriendData
	MCFs_Player(TEXT("getFriends"), TEXT("GET"), FString(), FriendsEtag, [this, Finish](const FMCFsAnswer& A)
	{
		if (A.bNoService || A.Code == 0 || A.bBadJson) { Finish(EMCFriendsResult::Error); return; } if (A.Code >= 400) { Finish(MCFs_HttpError(A.Code)); return; }
		if (A.RetryAfter > 0) FriendsPoll = A.RetryAfter; if (!A.Etag.IsEmpty()) FriendsEtag = A.Etag; if (A.Json) Cache = MCFs_Data(*A.Json); // 304: the copy still holds
		Finish(EMCFriendsResult::Success);
	});
}

void FMCSocialManager::FinishUpdate(EMCFriendsResult R)
{
	const EMCFriendListState Previous = ListState; bUpdating = false; LastUpdate = FPlatformTime::Seconds();
	ListState = R == EMCFriendsResult::Success ? EMCFriendListState::Success : R == EMCFriendsResult::UnknownProfile ? EMCFriendListState::UserMayLackActiveProfile : R == EMCFriendsResult::Unauthorized ? EMCFriendListState::Unauthorized
		: R == EMCFriendsResult::Error ? EMCFriendListState::GenericError : EMCFriendListState::TemporaryUnavailable; // mapResultCodeToState (:125-135)
	if (R != EMCFriendsResult::Success) { ++ListVersion; return; }
	Latest = Cache; const bool bChanged = DetectChanges(Previous); if (bChanged || Previous != ListState) ++ListVersion;
}

static void MCFs_FriendToast(const TCHAR* Key, const FMCFriendDto& F, bool bFace) // FriendToast.showFriend... (:103-121)
{
	FMCToast T; T.Kind = FMCToast::EKind::Friend; T.Title = MCPlainText(MCLang(Key).Replace(TEXT("%s"), *F.Name, ESearchCase::CaseSensitive)); if (bFace) T.FaceId = F.Id; GMCHud.Toasts.Add(T);
}

bool FMCSocialManager::DetectChanges(EMCFriendListState Previous) // detectChangesAndShowToast (:154-196)
{
	const auto Same = [](const TArray<FMCFriendDto>& A, const TArray<FMCFriendDto>& B) { if (A.Num() != B.Num()) return false; for (const FMCFriendDto& F : A) if (!B.Contains(F)) return false; return true; }; // HashSet.equals
	bool bChanged = true;
	if (Previous == EMCFriendListState::Success)
	{
		if (GMCBootState != EMCBootState::Playing || GMCOptions.Get(TEXT("inGameNotification")) > 0.5) // isInGameAndToastsDisabled (:198-200)
		{
			for (const FMCFriendDto& F : Latest.Friends) if (!KnownFriends.Contains(F)) MCFs_FriendToast(!KnownOutgoing.Contains(F) && !KnownIncoming.Contains(F) ? TEXT("gui.friends.toast.friend_added.message") : TEXT("gui.friends.toast.request_accepted.message"), F, true);
			for (const FMCFriendDto& F : Latest.Incoming) if (!KnownIncoming.Contains(F) && !Latest.Friends.Contains(F)) MCFs_FriendToast(TEXT("gui.friends.toast.request_received.message"), F, true);
			for (const FMCFriendDto& F : Latest.Outgoing) if (!KnownOutgoing.Contains(F) && !Latest.Friends.Contains(F)) MCFs_FriendToast(TEXT("gui.friends.toast.request_sent.message"), F, false);
		}
		bChanged = !Same(KnownFriends, Latest.Friends) || !Same(KnownIncoming, Latest.Incoming) || !Same(KnownOutgoing, Latest.Outgoing);
	}
	KnownFriends = Latest.Friends; KnownIncoming = Latest.Incoming; KnownOutgoing = Latest.Outgoing; return bChanged;
}

void FMCSocialManager::ApplyFriendUpdate(EMCFriendUpdate Type, const FMCFriendDto& Friend) // applyFriendUpdateInternal (:208-231)
{
	if (!bListEnabled || ListState != EMCFriendListState::Success) return; const FMCFriendData Before = Latest;
	const auto Without = [&](TArray<FMCFriendDto>& L) { L.RemoveAll([&](const FMCFriendDto& F) { return F.Id == Friend.Id; }); };
	if (Type == EMCFriendUpdate::Add) { if (FriendState(Friend.Id) != EMCFriendState::Friends) { Without(Latest.Incoming); Latest.Incoming.Add(Friend); } }
	else if (Type == EMCFriendUpdate::Reject) Without(Latest.Outgoing);
	else { Without(Latest.Friends); Without(Latest.Incoming); Without(Latest.Outgoing); if (Type == EMCFriendUpdate::Accept) Latest.Friends.Add(Friend); }
	if (!(Before == Latest) && DetectChanges(EMCFriendListState::Success)) ++ListVersion;
}

// ---- PresenceHandler ----
EMCPresence FMCSocialManager::PublicPresence() const // getPublicPresenceStatus (:116-139)
{
	const int32 Share = (int32)GMCOptions.Get(TEXT("sharePresence")); if (Share == 0) return EMCPresence::Offline; if (Share == 1 || GMCBootState != EMCBootState::Playing) return EMCPresence::Online;
	if (GMCServerPacks.ServerKey == MCOwnWorldKey()) return GMCLanShare.bIsOpen ? EMCPresence::PlayingHostedServer : EMCPresence::PlayingOffline;
	return bOnRealm ? EMCPresence::PlayingRealms : EMCPresence::PlayingServer;
}

void FMCSocialManager::PostPresence(EMCPresence Status, bool bKeep) // updatePresence (:46-55) over MSF.presence
{
	MCFs_Player(TEXT("updatePresence"), TEXT("POST"), FString::Printf(TEXT("{\"status\":\"%s\"}"), MCPresence_Name(Status)), PresenceEtag, [this, bKeep](const FMCFsAnswer& A)
	{
		if (!bKeep) return;
		if (A.Ok())
		{
			if (A.RetryAfter > 0) PresencePoll = A.RetryAfter; if (!A.Etag.IsEmpty()) PresenceEtag = A.Etag; const TArray<TSharedPtr<FJsonValue>>* L = nullptr;
			if (A.Json) { PresenceCache.Reset(); if (A.Json->TryGetArrayField(TEXT("presence"), L)) for (const TSharedPtr<FJsonValue>& V : *L)
			{
				const TSharedPtr<FJsonObject>* O = nullptr; FMCPresenceDto P; FString Id, S, T; if (!V || !V->TryGetObject(O) || !(*O)->TryGetStringField(TEXT("profileId"), Id) || !FGuid::Parse(Id, P.Id) || !(*O)->TryGetStringField(TEXT("status"), S)) continue;
				for (int32 i = 0; i < 6; ++i) if (S == GMCFsPresenceNames[i]) P.Status = (EMCPresence)i; (*O)->TryGetStringField(TEXT("pmid"), P.Pmid); if ((*O)->TryGetStringField(TEXT("lastUpdated"), T)) FDateTime::ParseIso8601(*T, P.Updated); PresenceCache.Add(P);
			} }
		}
		LatestPresence = PresenceCache; // an error gives the last answer again
	});
}

void FMCSocialManager::UpdatePresenceWith(const FMCPresenceDto& P) // (:57-76)
{
	for (FMCPresenceDto& O : LatestPresence) if (O.Id == P.Id) { if (P.Updated > O.Updated) O = P; return; } LatestPresence.Add(P);
}

void FMCSocialManager::Tick()
{
	const double Now = FPlatformTime::Seconds(); if (GMCBootState == EMCBootState::Menu) bOnRealm = false;
	// startOnlineMode / stopOnlineMode (Minecraft.java:3053, :2261): the block list is read on joining a server in online mode, at most every 120 s (MSU.refreshBlockList)
	const bool bOnlineMode = GMCBootState == EMCBootState::Playing && GMCHud.bOnline && GMCServerPacks.ServerKey != MCOwnWorldKey() && MCAccount().IsValid();
	if (bOnlineMode && !bWasOnlineMode && Now >= NextBlockRequest)
	{
		NextBlockRequest = Now + 120.0;
		MCFs_Player(TEXT("getBlocklist"), TEXT("GET"), FString(), FString(), [this](const FMCFsAnswer& A)
		{
			const TArray<TSharedPtr<FJsonValue>>* L = nullptr; if (!A.Ok()) return; BlockList.Reset(); // an error leaves nobody new blocked
			if (A.Json && A.Json->TryGetArrayField(TEXT("blockedProfiles"), L)) for (const TSharedPtr<FJsonValue>& V : *L) { FString S; FGuid G; if (V && V->TryGetString(S) && FGuid::Parse(S, G)) BlockList.Add(G); }
		});
	}
	bWasOnlineMode = bOnlineMode;
	if (!bListEnabled) return;
	if (Now >= NextTick) // runBackgroundTick, once a second
	{
		NextTick = Now + 1.0; const double Foreground = FriendsPoll > 0 ? FriendsPoll : 60.0, Every = GMCMenuFriends.bOpen ? Foreground : Foreground * 5.0; // getUpdateIntervalNanos (:71-75)
		if (!bUpdating && (LastUpdate == 0 || Now - LastUpdate >= Every)) RunUpdate();
	}
	if (Latest.Friends.Num() && Now - LastPresencePost >= 5.0) // PH.tick (:90-104)
	{
		const EMCPresence P = PublicPresence(); if (!bPosted || P != LastPosted || Now - LastPresencePost >= (PresencePoll > 0 ? PresencePoll : 300.0)) { LastPresencePost = Now; LastPosted = P; bPosted = true; PostPresence(P, true); }
	}
}
