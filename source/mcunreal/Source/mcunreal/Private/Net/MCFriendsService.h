// MCFriendsService.h: the friends list, the presence and the account's properties: PlayerSocialManager.java (PSM), RemoteFriendListUpdateHandler.java (RFL),
// PresenceHandler.java (PH), FriendsListActions.java (FLA) and the services behind them in authlib 13.0.85 (MinecraftServicesDiscoveryService,
// MinecraftServicesFriendsService, MinecraftServicesUserApiService). Everything runs on the game thread, only the web requests wait elsewhere.
//
// The addresses are not in the client: authlib asks https://discovery.minecraftservices.com/minecraft/client for them. Nothing is sent while nobody is signed
// in; every call then answers as the service does for a token it does not know (401). -mcdiscoveryhost=http://127.0.0.1:<port> replaces the discovery address
// and then only addresses on this computer are accepted, so a test can never send the token away; -mcdiscoveryhost=off turns the service off; that is
// also what a run with -mcnoinput, -mcserviceshost or -mcsessionhost gets when it does not name a discovery host.
// The live connection over which the service reports changes at once is Net/MCSignaling.cpp; the polling runs beside it, as in Java.
#pragma once

#include "CoreMinimal.h"

enum class EMCFriendsResult : uint8 { Success, TooManyRequests, UnknownProfile, Unauthorized, ServiceNotAvailable, Forbidden, Error }; // the FriendsService.ResultCode values the service gives
enum class EMCFriendListState : uint8 { Loading, UpgradeNeeded, ConnectionIssue, UserMayLackActiveProfile, Unauthorized, TemporaryUnavailable, GenericError, Success }; // RFL.State
enum class EMCPresence : uint8 { PlayingHostedServer, PlayingServer, PlayingRealms, PlayingOffline, Online, Offline }; // PresenceStatus, in FriendEntry.presenceStatusSortOrder
enum class EMCFriendState : uint8 { Friends, NotFriends, RequestSent, RequestReceived }; // PSM.FriendState
enum class EMCFriendVisibility : uint8 { Normal, Muted, Blocked };                       // PSM.Visibility
enum class EMCFriendAction : uint8 { None, AddFriend, RemoveFriend, AcceptIncoming, DeclineIncoming, RevokeOutgoing }; // FLA.Action
enum class EMCFriendUpdate : uint8 { Add, Remove, Accept, Reject };                      // FriendUpdateType

struct FMCFriendDto { FGuid Id; FString Name; bool operator==(const FMCFriendDto& O) const { return Id == O.Id && Name.Equals(O.Name, ESearchCase::CaseSensitive); } };
struct FMCFriendData { TArray<FMCFriendDto> Friends, Incoming, Outgoing; bool operator==(const FMCFriendData& O) const { return Friends == O.Friends && Incoming == O.Incoming && Outgoing == O.Outgoing; } };
struct FMCPresenceDto { FGuid Id; FString Pmid; EMCPresence Status = EMCPresence::Offline; FDateTime Updated; };

struct FMCUserFlags // UserApiService.UserProperties; the defaults are OFFLINE_PROPERTIES
{
	bool bChatAllowed = true, bRealmsAllowed = true, bServersAllowed = true;
	bool bTelemetry = false, bOptionalTelemetry = false, bProfanityFilter = false, bFriends = false, bAcceptInvites = false, bChatFriendsOnly = false;
};

struct FMCSocialManager
{
	void Start();                       // the Minecraft constructor (:433, :619-624): reads the account's properties and starts the list; runs once
	void Exit();                        // Minecraft.close (:1150): the last presence is OFFLINE

	FMCUserFlags Flags;                 // Minecraft.userProperties
	bool bFlagsKnown = false;           // the answer is here (Java waits for it, here the defaults hold until then)
	bool ExtraTelemetryAvailable() const { return Flags.bTelemetry && Flags.bOptionalTelemetry; } // Minecraft.extraTelemetryAvailable (:2400)

	bool IsFriendListEnabled() const { return bListEnabled; }
	void SetFriendListEnabled(bool b);  // PSM.setFriendListEnabled: also starts or stops the updates
	bool IsAllowFriendRequests() const { return bAllowRequests; }
	void SetAllowFriendRequests(bool b) { bAllowRequests = b; }

	const FMCFriendData& Data() const { return Latest; }
	EMCFriendListState State() const { return ListState; }
	int32 ListVersion = 0;              // counts up whenever Java runs the update listeners: an open screen refreshes itself then
	EMCFriendState FriendState(const FGuid& Id) const;
	EMCFriendVisibility Visibility(const FGuid& Id) const;
	bool IsBlocked(const FGuid& Id) const; // the account's block list, only on a server in online mode

	// PSM.runAction: the request, a toast when it fails, then a forced update of the list. Done runs on the game thread.
	using FDone = TFunction<void(EMCFriendsResult)>;
	void SendRequest(const FString& Name, FDone Done);                 // sendFriendRequest(String)
	void UpdateSettings(bool bFriendsList, bool bAllowInvites, FDone Done); // updateFriendSettings
	void ApplySettings(bool bFriendsList, bool bAllowInvites, TFunction<void(bool)> OnResult); // OnlineOptionsScreen.applyFriendSettings (:68-81)

	// FriendsListActions: one action per player at a time
	EMCFriendAction Pending(const FGuid& Id) const { const EMCFriendAction* A = PendingActions.Find(Id); return A ? *A : EMCFriendAction::None; }
	void Perform(const FGuid& Id, EMCFriendAction Action);
	int32 ActionCount = 0;              // counts up when an action starts (startFriendAction: the open screen greys its buttons until the next refresh)

	// PresenceHandler
	const TArray<FMCPresenceDto>& Presence() const { return LatestPresence; }
	EMCPresence PublicPresence() const; // getPublicPresenceStatus: options.sharePresence
	bool bOnRealm = false;              // ServerData.isRealm of the current server: the Realms code sets it before it joins; cleared when the game is left

	// what the signalling service would call
	void ApplyFriendUpdate(EMCFriendUpdate Type, const FMCFriendDto& Friend);
	void UpdatePresenceWith(const FMCPresenceDto& P);

	void Tick();                        // called by the ticker of Start

private:
	bool bStarted = false, bListEnabled = false, bAllowRequests = false;
	FMCFriendData Latest, Cache;        // RFL.latestFriendData; the service's own copy
	EMCFriendListState ListState = EMCFriendListState::Loading;
	TArray<FMCFriendDto> KnownFriends, KnownIncoming, KnownOutgoing;
	double LastUpdate = 0, NextTick = 0, RequestCooldown = 0, LastPresencePost = -1.0e9, NextBlockRequest = 0; // FPlatformTime::Seconds
	double FriendsPoll = 0, PresencePoll = 0; // Retry-After, 0 = none
	bool bUpdating = false, bWasOnlineMode = false, bPosted = false;
	EMCPresence LastPosted = EMCPresence::Offline;
	TArray<TFunction<void()>> WaitingUpdates;
	FString FriendsEtag, PresenceEtag;
	TArray<FMCPresenceDto> LatestPresence, PresenceCache;
	TMap<FGuid, EMCFriendAction> PendingActions;
	TSet<FGuid> BlockList;

	void ForceUpdate(TFunction<void()> Done);
	void RunUpdate();
	void FinishUpdate(EMCFriendsResult Result);
	bool DetectChanges(EMCFriendListState Previous);
	void RunAction(const FString& Endpoint, const TCHAR* Verb, const FString& Body, bool bAnswerIsList, FDone Done);
	void PostPresence(EMCPresence Status, bool bKeep);
};
extern FMCSocialManager GMCSocial;

// For Net/MCSignaling.cpp: an address of the discovery answer (MinecraftServicesDiscoveryService.getUrl, "service/endpoint"); empty when nobody is signed in, the service is switched off or does not name it
void MCFriends_ServiceUrl(const FString& Key, TFunction<void(const FString&)> Done);
bool MCFriends_SocketUrlOk(const FString& Url); // wss only; with a test host only ws:// to this computer

const TCHAR* MCPresence_Name(EMCPresence P); // "PLAYING_SERVER" ...
