// Friends, requests, who is online and who is blocked, as the service of the account keeps them. Game thread only.
#pragma once
#include "CoreMinimal.h"

enum class EMCFriendsResult : uint8 { Success, TooManyRequests, UnknownProfile, Unauthorized, ServiceNotAvailable, Forbidden, Error }; enum class EMCFriendListState : uint8 { Loading, UpgradeNeeded, ConnectionIssue, UserMayLackActiveProfile, Unauthorized, TemporaryUnavailable, GenericError, Success };
enum class EMCPresence : uint8 { PlayingHostedServer, PlayingServer, PlayingRealms, PlayingOffline, Online, Offline }; const TCHAR* MCPresence_Name(EMCPresence P); // "PLAYING_SERVER" ...
enum class EMCFriendState : uint8 { Friends, NotFriends, RequestSent, RequestReceived }; enum class EMCFriendVisibility : uint8 { Normal, Muted, Blocked };
enum class EMCFriendAction : uint8 { None, AddFriend, RemoveFriend, AcceptIncoming, DeclineIncoming, RevokeOutgoing }; enum class EMCFriendUpdate : uint8 { Add, Remove, Accept, Reject }; // what this player does; what another one did

struct FMCFriendDto { FGuid Id; FString Name; }; struct FMCFriendData { TArray<FMCFriendDto> Friends, Incoming, Outgoing; }; struct FMCPresenceDto { FGuid Id; FString Pmid; EMCPresence Status = EMCPresence::Offline; FDateTime Updated; };
struct FMCUserFlags { bool bChatAllowed = true, bRealmsAllowed = true, bServersAllowed = true, bTelemetry = false, bOptionalTelemetry = false, bProfanityFilter = false, bFriends = false, bAcceptInvites = false, bChatFriendsOnly = false; }; // what the account may do; like this until the service has said it

struct FMCSocialManager
{
	using FDone = TFunction<void(EMCFriendsResult)>; FMCUserFlags Flags; int32 ListVersion = 0, ActionCount = 0; bool bOnRealm = false; // the first counts up when something about the friends changes, the second when an action begins
	void Start(); bool ExtraTelemetryAvailable() const { return Flags.bTelemetry && Flags.bOptionalTelemetry; } bool IsFriendListEnabled() const { return bOn; } void SetFriendListEnabled(bool b); bool IsAllowFriendRequests() const { return bTakesRequests; } void SetAllowFriendRequests(bool b) { bTakesRequests = b; }

	const FMCFriendData& Data() const { return All; } EMCFriendListState State() const { return Is; } EMCFriendState FriendState(const FGuid& Id) const; EMCFriendVisibility Visibility(const FGuid& Id) const; bool IsBlocked(const FGuid& Id) const;
	const TArray<FMCPresenceDto>& Presence() const { return Others; } EMCPresence PublicPresence() const;                                  // of the friends; what they are told of this player
	EMCFriendAction Pending(const FGuid& Id) const { return Running.FindRef(Id); } void Perform(const FGuid& Id, EMCFriendAction Action); // one at a time for each player
	void SendRequest(const FString& Name, FDone Done); void UpdateSettings(bool bFriendsList, bool bAllowInvites, FDone Done); void ApplySettings(bool bFriendsList, bool bAllowInvites, TFunction<void(bool)> OnResult); // a note on the screen tells of a failure
	void ApplyFriendUpdate(EMCFriendUpdate Type, const FMCFriendDto& Friend); void UpdatePresenceWith(const FMCPresenceDto& P);            // told by the service at once (MCSignaling.cpp)

private:
	struct FKnown { FString Name; EMCFriendState How; }; using FKnowns = TMap<FGuid, FKnown>;
	void Tick(); void Fetch(TFunction<void()> Then = nullptr); void Fetched(EMCFriendsResult R); bool Tell(bool bNotes); void Take(const class FJsonObject& J); void Change(const TCHAR* Verb, const TCHAR* What, const FString& Body, bool bGivesList, FDone Done); void PostPresence(EMCPresence P); void AskBlocked();
	bool bStarted = false, bOn = false, bTakesRequests = false, bFetching = false, bWithOthers = false, bPosted = false; EMCFriendListState Is = EMCFriendListState::Loading; FMCFriendData All; FKnowns Told; TArray<FMCPresenceDto> Others; TMap<FGuid, EMCFriendAction> Running; TSet<FGuid> Blocked; // Told: how things were when the player last heard of them; bWithOthers: on a server that knows accounts
	double Fresh = 0, FetchedAt = 0, FetchEvery = 60, PostedAt = -1e9, PostEvery = 300, NextLook = 0, NextBlocked = 0; EMCPresence Posted = EMCPresence::Offline; FString ListStamp, PresenceStamp; TArray<TFunction<void()>> Waiting; // Fresh: until then what is here is new enough
};
extern FMCSocialManager GMCSocial;
