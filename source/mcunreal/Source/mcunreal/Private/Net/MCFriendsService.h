// Friends, requests and blocked people, as the service of the account keeps them.
#pragma once

#include "CoreMinimal.h"

enum class EMCFriendsResult : uint8 { Success, TooManyRequests, UnknownProfile, Unauthorized, ServiceNotAvailable, Forbidden, Error }; // the FriendsService.ResultCode values the service gives
enum class EMCFriendListState : uint8 { Loading, UpgradeNeeded, ConnectionIssue, UserMayLackActiveProfile, Unauthorized, TemporaryUnavailable, GenericError, Success }; // RFL.State
enum class EMCPresence : uint8 { PlayingHostedServer, PlayingServer, PlayingRealms, PlayingOffline, Online, Offline };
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
	void Start();
	void Exit();

	FMCUserFlags Flags;
	bool bFlagsKnown = false;           // the answer is here (Java waits for it, here the defaults hold until then)
	bool ExtraTelemetryAvailable() const { return Flags.bTelemetry && Flags.bOptionalTelemetry; }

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
	void ApplySettings(bool bFriendsList, bool bAllowInvites, TFunction<void(bool)> OnResult);

	// FriendsListActions: one action per player at a time
	EMCFriendAction Pending(const FGuid& Id) const { const EMCFriendAction* A = PendingActions.Find(Id); return A ? *A : EMCFriendAction::None; }
	void Perform(const FGuid& Id, EMCFriendAction Action);
	int32 ActionCount = 0;              // counts up when an action starts (startFriendAction: the open screen greys its buttons until the next refresh)

	// PresenceHandler
	const TArray<FMCPresenceDto>& Presence() const { return LatestPresence; }
	EMCPresence PublicPresence() const; // getPublicPresenceStatus: options.sharePresence
	bool bOnRealm = false;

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

void MCFriends_ServiceUrl(const FString& Key, TFunction<void(const FString&)> Done);
bool MCFriends_SocketUrlOk(const FString& Url); // wss only; with a test host only ws:// to this computer

const TCHAR* MCPresence_Name(EMCPresence P); // "PLAYING_SERVER" ...
