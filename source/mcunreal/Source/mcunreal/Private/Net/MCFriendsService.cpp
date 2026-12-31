#include "Net/MCFriendsService.h"
#include "Containers/Ticker.h"
#include "Dom/JsonObject.h"
#include "Gui/MCChat.h"
#include "Gui/MCGameScreens.h"
#include "Gui/MCHud.h"
#include "Gui/MCMainMenu.h"
#include "Gui/MCTooltip.h"
#include "MCUnreal.h"
#include "Misc/CoreDelegates.h"
#include "Net/MCAccount.h"
#include "Net/MCAccountService.h"
#include "Net/MCLanShare.h"
#include "Net/MCServerPacks.h"
#include "Net/MCSignaling.h"
#include "Player/MCOptions.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

FMCSocialManager GMCSocial; using FAnswer = MCAccountService::FAnswer; using R = EMCFriendsResult; using FObject = TSharedPtr<FJsonObject>;
namespace
{
const TCHAR* const PresenceNames[] = { TEXT("PLAYING_HOSTED_SERVER"), TEXT("PLAYING_SERVER"), TEXT("PLAYING_REALMS"), TEXT("PLAYING_OFFLINE"), TEXT("ONLINE"), TEXT("OFFLINE") }; double Clock() { return FPlatformTime::Seconds(); }
R ResultOf(const FAnswer& A) { switch (A.Code) { case 400: return R::UnknownProfile; case 401: return R::Unauthorized; case 403: return R::Forbidden; case 429: return R::TooManyRequests; } return A.bNoAddress || !A.Code || A.Code >= 500 ? R::ServiceNotAvailable : A.Ok() ? R::Success : R::Error; }
template<typename F> void Each(const FJsonObject& J, const TCHAR* List, F Do) { const TArray<TSharedPtr<FJsonValue>>* L; if (J.TryGetArrayField(List, L)) for (const TSharedPtr<FJsonValue>& V : *L) if (V) Do(*V); }
bool Player(const FJsonObject& J, FGuid& Id) { FString S; return J.TryGetStringField(TEXT("profileId"), S) && FGuid::Parse(S, Id); }
FString Order(const TCHAR* Field, const FString& Whom, bool bAdd) { const TSharedRef<FJsonObject> J = MakeShared<FJsonObject>(); J->SetStringField(Field, Whom); J->SetStringField(TEXT("updateType"), bAdd ? TEXT("ADD") : TEXT("REMOVE")); FString S; FJsonSerializer::Serialize(J, TJsonWriterFactory<>::Create(&S)); return S; }
bool Without(TArray<FMCFriendDto>& L, const FGuid& Id) { return L.RemoveAll([&Id](const FMCFriendDto& F) { return F.Id == Id; }) > 0; } bool Has(const TArray<FMCFriendDto>& L, const FGuid& Id) { return L.ContainsByPredicate([&Id](const FMCFriendDto& F) { return F.Id == Id; }); }
}
const TCHAR* MCPresence_Name(EMCPresence P) { return PresenceNames[(int32)P]; }

// ---- what the account may do ----

void FMCSocialManager::Start()
{
	if (bStarted) return; bStarted = true; FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([this](float) { Tick(); return true; })); FCoreDelegates::OnEnginePreExit.AddLambda([this] { if (bOn && All.Friends.Num()) MCAccountService::Ask(TEXT("POST"), TEXT("updatePresence"), TEXT("{\"status\":\"OFFLINE\"}"), FString(), [](const FAnswer&) {}); MCSignaling_Stop(); });
	if (!MCAccount().IsValid()) return; if (MCAccountService::IsOn()) MCSignaling_Start(); MCAccountService::Ask(TEXT("GET"), TEXT("getAttributes"), FString(), FString(), [this](const FAnswer& A)
	{
		if (!A.Ok() || !A.Json) { UE_LOG(LogMCUnreal, Warning, TEXT("FRIENDS: the account's properties cannot be read (%d)"), A.Code); return; }
		const auto Part = [&A](const TCHAR* Of) { const FObject* O; return A.Json->TryGetObjectField(Of, O) ? *O : MakeShared<FJsonObject>(); }; const auto Word = [](const FObject& O, const TCHAR* Key) { FString S; O->TryGetStringField(Key, S); return S; }; const FObject May = Part(TEXT("privileges")), Friends = Part(TEXT("friendsPreferences")), Filter = Part(TEXT("profanityFilterPreferences")); const FString Chat = Word(Part(TEXT("chatPreferences")), TEXT("textCommunication")), Yes = TEXT("ENABLED");
		const auto Allowed = [&May](const TCHAR* What) { const FObject* O; bool b = false; if (May->TryGetObjectField(What, O)) (*O)->TryGetBoolField(TEXT("enabled"), b); return b; }; FMCUserFlags F; F.bChatFriendsOnly = Chat == TEXT("FRIENDS_ONLY"); F.bChatAllowed = Allowed(TEXT("onlineChat")) || F.bChatFriendsOnly || Chat == Yes; F.bServersAllowed = Allowed(TEXT("multiplayerServer")); F.bRealmsAllowed = Allowed(TEXT("multiplayerRealms")); F.bTelemetry = Allowed(TEXT("telemetry")); F.bOptionalTelemetry = Allowed(TEXT("optionalTelemetry"));
		Filter->TryGetBoolField(TEXT("profanityFilterOn"), F.bProfanityFilter); F.bFriends = Word(Friends, TEXT("friends")) == Yes; F.bAcceptInvites = Word(Friends, TEXT("acceptInvites")) == Yes; Flags = F; bTakesRequests = F.bAcceptInvites; SetFriendListEnabled(F.bFriends);
	});
}
void FMCSocialManager::SetFriendListEnabled(bool b) { bOn = b; NextLook = 0; } // what is known stays

// ---- the list ----

void FMCSocialManager::Take(const FJsonObject& J)
{
	const auto Read = [&J](const TCHAR* Key, TArray<FMCFriendDto>& To) { To.Reset(); Each(J, Key, [&To](const FJsonValue& V) { const FObject* O; if (FMCFriendDto F; V.TryGetObject(O) && Player(**O, F.Id)) { (*O)->TryGetStringField(TEXT("name"), F.Name); To.Add(MoveTemp(F)); } }); }; Read(TEXT("friends"), All.Friends); Read(TEXT("incomingRequests"), All.Incoming); Read(TEXT("outgoingRequests"), All.Outgoing);
}
void FMCSocialManager::Fetch(TFunction<void()> Then) // Then: once there is a list that is newer than this call
{
	if (Then) Waiting.Add(MoveTemp(Then)); if (bFetching) return; bFetching = true; const int32 Served = Waiting.Num(); const auto End = [this, Served](R What) { Fetched(What); const TArray<TFunction<void()>> Now(Waiting.GetData(), Served); Waiting.RemoveAt(0, Served); for (const auto& F : Now) F(); if (Waiting.Num()) Fetch(); };
	if (Clock() < Fresh) { End(R::Success); return; } Fresh = Clock() + 10; MCAccountService::Ask(TEXT("GET"), TEXT("getFriends"), FString(), ListStamp, [this, End](const FAnswer& A) { const R What = !A.Code || A.bNoAddress ? R::Error : ResultOf(A); if (What == R::Success) { if (A.Again > 0) FetchEvery = A.Again; if (!A.Stamp.IsEmpty()) ListStamp = A.Stamp; if (A.Json) Take(*A.Json); } End(What); });
}
void FMCSocialManager::Fetched(R What)
{
	using S = EMCFriendListState; const S Was = Is; bFetching = false; FetchedAt = Clock(); Is = What == R::Success ? S::Success : What == R::UnknownProfile ? S::UserMayLackActiveProfile : What == R::Unauthorized ? S::Unauthorized : What == R::Error ? S::GenericError : S::TemporaryUnavailable; const bool bNews = Is == S::Success && Tell(Was == S::Success); if (bNews || Was != Is || Is != S::Success) ++ListVersion;
}
bool FMCSocialManager::Tell(bool bNotes) // compares how everybody stands to this player now with what was last told; true: something is new
{
	using S = EMCFriendState; FKnowns Now; for (const auto& P : { TPair<const TArray<FMCFriendDto>*, S>(&All.Incoming, S::RequestReceived), { &All.Outgoing, S::RequestSent }, { &All.Friends, S::Friends } }) for (const FMCFriendDto& F : *P.Key) Now.Add(F.Id, { F.Name, P.Value }); bool bNews = Now.Num() != Told.Num(); bNotes &= GMCBootState != EMCBootState::Playing || GMCOptions.Get(TEXT("inGameNotification")) > 0.5;
	for (const auto& P : Now)
	{
		const FKnown* Was = Told.Find(P.Key); if (Was && Was->How == P.Value.How && Was->Name == P.Value.Name) continue; bNews = true; if (!bNotes || (Was && Was->How == P.Value.How)) continue; const S How = P.Value.How; const TCHAR* Text = How == S::RequestReceived ? TEXT("gui.friends.toast.request_received.message") : How == S::RequestSent ? TEXT("gui.friends.toast.request_sent.message") : Was ? TEXT("gui.friends.toast.request_accepted.message") : TEXT("gui.friends.toast.friend_added.message");
		FMCToast T; T.Kind = FMCToast::EKind::Friend; T.Title = MCPlainText(MCLang(Text).Replace(TEXT("%s"), *P.Value.Name)); if (How != S::RequestSent) T.FaceId = P.Key; GMCHud.Toasts.Add(T);
	}
	Told = MoveTemp(Now); return bNews;
}
void FMCSocialManager::ApplyFriendUpdate(EMCFriendUpdate Type, const FMCFriendDto& F)
{
	if (!bOn || Is != EMCFriendListState::Success) return; if (Type == EMCFriendUpdate::Reject) Without(All.Outgoing, F.Id); else if (Type != EMCFriendUpdate::Add) { for (auto* L : { &All.Friends, &All.Incoming, &All.Outgoing }) Without(*L, F.Id); if (Type == EMCFriendUpdate::Accept) All.Friends.Add(F); } else if (!Has(All.Friends, F.Id)) { Without(All.Incoming, F.Id); All.Incoming.Add(F); } if (Tell(true)) ++ListVersion;
}
EMCFriendState FMCSocialManager::FriendState(const FGuid& Id) const { return Has(All.Friends, Id) ? EMCFriendState::Friends : Has(All.Outgoing, Id) ? EMCFriendState::RequestSent : Has(All.Incoming, Id) ? EMCFriendState::RequestReceived : EMCFriendState::NotFriends; }
bool FMCSocialManager::IsBlocked(const FGuid& Id) const { return (bWithOthers && Blocked.Contains(Id)) || GMCGameScreens.Social.Blocked.Contains(Id); }
EMCFriendVisibility FMCSocialManager::Visibility(const FGuid& Id) const { return IsBlocked(Id) ? EMCFriendVisibility::Blocked : GMCGameScreens.Social.IsHidden(Id) ? EMCFriendVisibility::Muted : EMCFriendVisibility::Normal; }

// ---- changing something ----

void FMCSocialManager::Change(const TCHAR* Verb, const TCHAR* What, const FString& Body, bool bGivesList, FDone Done)
{
	MCAccountService::Ask(Verb, What, Body, FString(), [this, bGivesList, Done](const FAnswer& A)
	{
		const R Got = ResultOf(A); if (Got != R::Success) { const TCHAR* Why = Got == R::TooManyRequests ? TEXT("rateLimited.message") : Got == R::UnknownProfile ? TEXT("user_may_lack_active_profile") : Got == R::Unauthorized ? TEXT("unauthorized") : Got == R::ServiceNotAvailable ? TEXT("unavailable.message") : TEXT("failed.message"); GMCHud.Toasts.AddSystemToast(MCToastId::FriendSystemNotification, MCPlainText(MCLang(*(FString(TEXT("gui.friends.error.")) + Why))), FMCRichText(), -1.0); if (Done) Done(Got); return; }
		if (bGivesList && A.Json) { Fresh = Clock() + 10; ListStamp.Reset(); Take(*A.Json); } if (!bOn) { if (Done) Done(Got); } else Fetch([Done] { if (Done) Done(R::Success); });
	});
}
void FMCSocialManager::SendRequest(const FString& Name, FDone Done) { Change(TEXT("PUT"), TEXT("updateFriends"), Order(TEXT("name"), Name, true), true, Done); }
void FMCSocialManager::Perform(const FGuid& Id, EMCFriendAction Action)
{
	if (Action == EMCFriendAction::None) return; ++ActionCount; Running.Add(Id, Action); Change(TEXT("PUT"), TEXT("updateFriends"), Order(TEXT("profileId"), Id.ToString(EGuidFormats::Digits).ToLower(), Action == EMCFriendAction::AddFriend || Action == EMCFriendAction::AcceptIncoming), true, [this, Id](R) { Running.Remove(Id); ++ListVersion; });
}
void FMCSocialManager::UpdateSettings(bool bFriendsList, bool bAllowInvites, FDone Done) { const auto Word = [](bool b) { return b ? TEXT("ENABLED") : TEXT("DISABLED"); }; Change(TEXT("POST"), TEXT("updateAttributes"), FString::Printf(TEXT("{\"friendsPreferences\":{\"friends\":\"%s\",\"acceptInvites\":\"%s\"}}"), Word(bFriendsList), Word(bAllowInvites)), false, Done); }
void FMCSocialManager::ApplySettings(bool bFriendsList, bool bAllowInvites, TFunction<void(bool)> OnResult) { UpdateSettings(bFriendsList, bAllowInvites, [=, this](R Got) { if (Got == R::Success) { SetFriendListEnabled(bFriendsList); SetAllowFriendRequests(bAllowInvites); } if (OnResult) OnResult(Got == R::Success); }); }

// ---- who is online ----

EMCPresence FMCSocialManager::PublicPresence() const
{
	using P = EMCPresence; const int32 Share = (int32)GMCOptions.Get(TEXT("sharePresence")); if (!Share) return P::Offline; if (Share == 1 || GMCBootState != EMCBootState::Playing) return P::Online; const bool bOwnWorld = GMCServerPacks.ServerKey == MCOwnWorldKey(); return !bOwnWorld ? bOnRealm ? P::PlayingRealms : P::PlayingServer : GMCLanShare.bIsOpen ? P::PlayingHostedServer : P::PlayingOffline;
}
void FMCSocialManager::PostPresence(EMCPresence P) // the answer says how the friends are; if there is none, what is known stays
{
	PostedAt = Clock(); Posted = P; bPosted = true; MCAccountService::Ask(TEXT("POST"), TEXT("updatePresence"), FString::Printf(TEXT("{\"status\":\"%s\"}"), MCPresence_Name(P)), PresenceStamp, [this](const FAnswer& A)
	{
		if (!A.Ok()) return; if (A.Again > 0) PostEvery = A.Again; if (!A.Stamp.IsEmpty()) PresenceStamp = A.Stamp; if (!A.Json) return; Others.Reset(); Each(*A.Json, TEXT("presence"), [this](const FJsonValue& V)
		{
			const FObject* O; FMCPresenceDto One; FString S, T; if (!V.TryGetObject(O) || !Player(**O, One.Id) || !(*O)->TryGetStringField(TEXT("status"), S)) return; for (int32 I = 0; I < UE_ARRAY_COUNT(PresenceNames); ++I) if (S == PresenceNames[I]) One.Status = (EMCPresence)I; (*O)->TryGetStringField(TEXT("pmid"), One.Pmid); if ((*O)->TryGetStringField(TEXT("lastUpdated"), T)) FDateTime::ParseIso8601(*T, One.Updated); Others.Add(One);
		});
	});
}
void FMCSocialManager::UpdatePresenceWith(const FMCPresenceDto& P) { FMCPresenceDto* Had = Others.FindByPredicate([&P](const FMCPresenceDto& O) { return O.Id == P.Id; }); if (!Had) Others.Add(P); else if (P.Updated > Had->Updated) *Had = P; }
void FMCSocialManager::AskBlocked() { NextBlocked = Clock() + 120; MCAccountService::Ask(TEXT("GET"), TEXT("getBlocklist"), FString(), FString(), [this](const FAnswer& A) { if (!A.Ok()) return; Blocked.Reset(); if (A.Json) Each(*A.Json, TEXT("blockedProfiles"), [this](const FJsonValue& V) { FString S; if (FGuid Id; V.TryGetString(S) && FGuid::Parse(S, Id)) Blocked.Add(Id); }); }); }
void FMCSocialManager::Tick()
{
	const double Now = Clock(); if (GMCBootState == EMCBootState::Menu) bOnRealm = false; const bool bWith = GMCBootState == EMCBootState::Playing && GMCHud.bOnline && GMCServerPacks.ServerKey != MCOwnWorldKey() && MCAccount().IsValid(); if (bWith && !bWithOthers && Now >= NextBlocked) AskBlocked(); bWithOthers = bWith; if (!bOn) return;
	if (Now >= NextLook) { NextLook = Now + 1; if (!bFetching && (!FetchedAt || Now - FetchedAt >= FetchEvery * (GMCMenuFriends.bOpen ? 1 : 5))) Fetch(); } if (All.Friends.Num() && Now - PostedAt >= 5) if (const EMCPresence P = PublicPresence(); !bPosted || P != Posted || Now - PostedAt >= PostEvery) PostPresence(P);
}
