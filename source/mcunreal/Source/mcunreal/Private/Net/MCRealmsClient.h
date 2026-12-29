// MCRealmsClient.h: the Realms service (com/mojang/realmsclient/client/RealmsClient.java, RealmsError.java, dto/*, RealmsAvailability.java,
// gui/task/DataFetcher.java, gui/RealmsDataFetcher.java, gui/RealmsNewsManager.java, util/RealmsPersistence.java, client/Ping.java).
//
// Every request of FMCRealmsClient blocks and belongs on a worker thread: MCRealms_Async / MCRealms_Call run one there and give the answer back
// on the game thread, from MCRealms_Answers(). Nothing is ever asked while nobody is signed in: the answer is then the 401 Java gets.
// -mcrealmshost=http://127.0.0.1:<port> replaces all three addresses, as RealmsClient.Environment.LOCAL does.
#pragma once

#include "CoreMinimal.h"
#include "Async/Async.h"
#include "Net/MCRealmsHttp.h"

FString MCRealms_Args(const FString& Text, const TArray<FString>& Args);  // the %s, %1$s and %% of a translation (TranslatableContents)
FString MCRealms_Text(const TCHAR* Key, const TArray<FString>& Args = {}); // Component.translatable(key, args).getString()
bool MCRealms_HasKey(const FString& Key);                                  // Language.has

struct FMCRealmsError // RealmsError
{
	enum class EKind : uint8 { Authentication, Custom, Json, Raw }; EKind Kind = EKind::Custom;
	int32 HttpCode = 500, Code = -1; FString Key; TArray<FString> Args; // Custom: a language key, or Message as it is
	bool bMessage = false, bReason = false; FString Message, Reason;    // Java null = false
	int32 ErrorCode() const { return Kind == EKind::Authentication ? 401 : Kind == EKind::Json ? Code : HttpCode; }
	FString ErrorMessage() const; FString LogMessage() const;
	static FMCRealmsError Parse(int32 HttpCode, const FString& Payload);
	static FMCRealmsError Custom(int32 Code, const TCHAR* Key, const TArray<FString>& Args = {});
	static FMCRealmsError Html(int32 Code, const FString& Payload);
};
struct FMCRealmsFail // RealmsServiceException, RetryCallException
{
	bool bFail = false, bRetry = false; int32 DelaySeconds = 5; FMCRealmsError Error; FString RetryAfter;
	explicit operator bool() const { return bFail; }
	void Set(const FMCRealmsError& E, const FString& After = FString()) { bFail = true; Error = E; RetryAfter = After; }
};

// ---- dto ----
enum class EMCRealmsState : uint8 { Closed, Open, Uninitialized };
enum class EMCRealmsWorldType : uint8 { Normal, Minigame, AdventureMap, Experience, Inspiration, Unknown };
enum class EMCRealmsCompat : uint8 { Unverifiable, Incompatible, ReleaseTypeIncompatible, NeedsDowngrade, NeedsUpgrade, Compatible };
const TCHAR* MCRealms_Name(EMCRealmsWorldType T); // "ADVENTUREMAP"
const TCHAR* MCRealms_Name(EMCRealmsCompat C);
FString MCRealms_WorldTypeText(EMCRealmsWorldType T); // mco.backup.entry.worldType.*

struct FMCRealmsPlayer { FString Name; FGuid Id; bool bOperator = false, bAccepted = false, bOnline = false; };
struct FMCRealmsOptions // RealmsWorldOptions
{
	int32 SpawnProtection = 0, Difficulty = 2, GameMode = 0; bool bForceGameMode = false, bEmpty = false; FString SlotName, Version; EMCRealmsCompat Compatibility = EMCRealmsCompat::Unverifiable;
	int64 TemplateId = -1; FString TemplateImage; bool bTemplateImage = false;
	FString GetSlotName(int32 Slot) const; static FString DefaultSlotName(int32 Slot); FMCRealmsOptions Copy() const; // the copy forgets the template, as Java's
};
using FMCRealmsSettings = TArray<TPair<FString, FString>>; // List<RealmsSetting>
struct FMCRealmsSlot { int32 SlotId = 1; FMCRealmsOptions Options; FMCRealmsSettings Settings; bool IsHardcore() const; static FMCRealmsSlot Defaults(int32 Slot); static FMCRealmsSettings Hardcore(bool b); };
struct FMCRealmsRegion { const TCHAR* Name; const TCHAR* Id; const TCHAR* Key; };
TConstArrayView<FMCRealmsRegion> MCRealms_Regions(); // RealmsRegion.values()
const FMCRealmsRegion* MCRealms_FindRegion(const FString& Name); // by nameId or by the enum's name; "invalid" for others
struct FMCRealmsRegionPref { int32 Preference = 1; const FMCRealmsRegion* Region = nullptr; bool operator==(const FMCRealmsRegionPref& O) const { return Preference == O.Preference && Region == O.Region; } }; // 0 automatic player, 1 automatic owner, 2 manual
struct FMCRealmsRegionData { const FMCRealmsRegion* Region = nullptr; int32 Quality = 5; }; // ServiceQuality 1 great .. 5 unknown
FString MCRealms_QualityIcon(int32 Quality); // "icon/ping_5"

struct FMCRealmsServer
{
	int64 Id = -1; FString SubscriptionId, Name, Motd, Owner; bool bSubscriptionId = false, bName = false; EMCRealmsState State = EMCRealmsState::Closed; FGuid OwnerId;
	TArray<FMCRealmsPlayer> Players; TSortedMap<int32, FMCRealmsSlot> Slots; bool bExpired = false, bExpiredTrial = false, bHardcore = false; int32 DaysLeft = 0, GameMode = -1, ActiveSlot = -1, MinigameId = -1;
	EMCRealmsWorldType WorldType = EMCRealmsWorldType::Normal; FString MinigameName, MinigameImage, ParentWorldName, ActiveVersion; bool bMinigameImage = false; int64 ParentId = -1;
	EMCRealmsCompat Compatibility = EMCRealmsCompat::Unverifiable; FMCRealmsRegionPref RegionPref;
	bool IsCompatible() const { return Compatibility == EMCRealmsCompat::Compatible; } bool NeedsUpgrade() const { return Compatibility == EMCRealmsCompat::NeedsUpgrade; } bool NeedsDowngrade() const { return Compatibility == EMCRealmsCompat::NeedsDowngrade; }
	bool IsMinigame() const { return WorldType == EMCRealmsWorldType::Minigame; } bool IsOwn() const; bool PlayActive() const; bool IsSnapshot() const { return ParentId != -1; }
	const FMCRealmsSlot& Slot(int32 Index) const; FMCRealmsSlot& Slot(int32 Index); FString WorldName(int32 Index) const; TSharedRef<FMCRealmsServer> Copy() const; bool Same(const FMCRealmsServer& O) const; // equals
};
using FMCRealmsServerRef = TSharedPtr<FMCRealmsServer>;
void MCRealms_SortServers(TArray<FMCRealmsServerRef>& List); // RealmsServer.McoServerComparator

struct FMCRealmsBackup
{
	FString Id; int64 LastModifiedMs = 0, Size = 0; bool bUploaded = false; TArray<TPair<FString, FString>> Metadata, Changes; // in the order of Java's HashMap
	static void Put(TArray<TPair<FString, FString>>& Map, const FString& K, const FString& V); const FString* Meta(const FString& K) const;
};
struct FMCRealmsInviteCode { FString Code; int64 ExpirationMs = -1; bool bEnabled = false; }; // -1 = null
struct FMCRealmsPendingInvite { FString Id, RealmName, OwnerName; FGuid OwnerId; int64 DateMs = 0; };
struct FMCRealmsText { FString Key; TArray<FString> Args; bool Has() const { return MCRealms_HasKey(Key); } FString Text(const FString& Fallback) const { return Has() ? MCRealms_Args(MCRealms_Text(*Key), Args) : Fallback; } };
struct FMCRealmsNotification
{
	enum class EKind : uint8 { Other, VisitUrl, InfoPopup }; EKind Kind = EKind::Other; FGuid Id; bool bDismissable = true, bSeen = false;
	FString Url; FMCRealmsText ButtonText, Message, Title; FString Image; bool bUrlButton = false; // VisitUrl: Url, ButtonText, Message; InfoPopup: all
};
struct FMCRealmsRange { int32 Min = 0, Max = 0, Default = 0, Current = 0; bool bCurrent = false; };
struct FMCRealmsTier { FMCRealmsRange Render, Simulation; };
struct FMCRealmsJoinInfo { FString Address, PackUrl, PackHash; bool bAddress = false; const FMCRealmsRegion* Region = nullptr; int32 Quality = 0; bool bRegionData = false; };
struct FMCRealmsSubscription { int64 StartMs = 0; int32 DaysLeft = 0; bool bRecurring = false; };
struct FMCRealmsUploadInfo { bool bValid = false, bWorldClosed = false; FString Token, Endpoint; bool bToken = false; };
struct FMCRealmsDownloadInfo { FString Link, PackUrl, PackHash; };
struct FMCRealmsTemplate { FString Id, Name, Version, Author, Link, Image, Trailer, RecommendedPlayers; EMCRealmsWorldType Type = EMCRealmsWorldType::Normal; }; // Normal = WORLD_TEMPLATE
struct FMCRealmsTemplateList { TArray<FMCRealmsTemplate> Templates; int32 Page = 0, Size = 0, Total = -1; bool IsLastPage() const { return Page * Size >= Total && Page > 0 && Total > 0 && Size > 0; } };
using FMCRealmsOnline = TMap<int64, TArray<FGuid>>; // RealmsServerPlayerLists
struct FMCRealmsUploadSession // UploadSessionResponseDto.Result; the numbers are -1 when the answer has none
{
	bool bValid = false; FString Token, UploadUrl, StatusUrl, CompleteUrl, CancelUrl, RenewUrl, ExpiresAt; int32 BlockUpload = -1; double MaxSinglePut = -1, BlockSize = -1, MaxBlocks = -1, MaxSize = -1, MaxParallel = -1; bool bFormats = false; TArray<FString> Formats;
	static FMCRealmsUploadSession Parse(const FString& Json);
};

enum class EMCRealmsCompatible : uint8 { Compatible, Outdated, Other };

struct FMCRealmsClient
{
	static TSharedRef<FMCRealmsClient, ESPMode::ThreadSafe> Get(); // getOrCreate, game thread
	bool SignedIn() const { return bSignedIn; } bool IsLocal() const { return bLocal; } const FString& Session() const { return Sid; } const FString& User() const { return Name; } const FString& Token() const { return AccessToken; }
	bool HasFlag(const TCHAR* Flag); // getFeatureFlags().contains; "v2upload", "download_v2", "realms_in_aks". Waits for the first answer
	static void SetBlocked(const TSet<FGuid>& Ids); // PlayerSocialManager.isBlocked

	TArray<FMCRealmsServerRef> ListRealms(FMCRealmsFail& F);
	TArray<FMCRealmsServerRef> ListSnapshotEligibleRealms(FMCRealmsFail& F);
	FMCRealmsServerRef CreateSnapshotRealm(int64 Parent, FMCRealmsFail& F);
	TArray<FMCRealmsNotification> GetNotifications(FMCRealmsFail& F);
	void NotificationsSeen(const TArray<FGuid>& Ids, FMCRealmsFail& F);
	void NotificationsDismiss(const TArray<FGuid>& Ids, FMCRealmsFail& F);
	FMCRealmsServerRef GetOwnRealm(int64 Id, FMCRealmsFail& F);
	FMCRealmsTier GetTier(int64 Id, FMCRealmsFail& F);
	void UpdateRenderDistance(int64 Id, int32 V, FMCRealmsFail& F);
	void UpdateSimulationDistance(int64 Id, int32 V, FMCRealmsFail& F);
	TArray<FMCRealmsRegionData> GetPreferredRegions(FMCRealmsFail& F);
	FMCRealmsOnline GetLiveStats(FMCRealmsFail& F);
	FMCRealmsJoinInfo Join(int64 Id, FMCRealmsFail& F);
	void InitializeRealm(int64 Id, const FString& InName, const FString& Motd, FMCRealmsFail& F);
	bool HasParentalConsent(FMCRealmsFail& F);
	EMCRealmsCompatible ClientCompatible(FMCRealmsFail& F);
	void Uninvite(int64 Id, const FGuid& Profile, FMCRealmsFail& F);
	void UninviteMyself(int64 Id, FMCRealmsFail& F);
	TArray<FMCRealmsPlayer> Invite(int64 Id, const FString& Profile, FMCRealmsFail& F);
	TArray<FMCRealmsInviteCode> InviteCodes(int64 Id, FMCRealmsFail& F);
	void CreateInviteCode(int64 Id, bool bEnabled, int64 ExpirationMs, FMCRealmsFail& F);
	void UpdateInviteCode(int64 Id, const FString& Code, bool bEnabled, int64 ExpirationMs, FMCRealmsFail& F);
	void DeleteInviteCode(const FString& Code, FMCRealmsFail& F);
	void RedeemInviteCode(const FString& Code, FMCRealmsFail& F);
	TArray<FMCRealmsBackup> BackupsFor(int64 Id, FMCRealmsFail& F);
	void UpdateConfiguration(int64 Id, const FString& InName, const FString& Description, const FMCRealmsRegionPref& Pref, int32 SlotId, const FMCRealmsOptions& Options, const FMCRealmsSettings& Settings, FMCRealmsFail& F);
	void UpdateSlot(int64 Id, int32 SlotId, const FMCRealmsOptions& Options, const FMCRealmsSettings& Settings, FMCRealmsFail& F);
	bool SwitchSlot(int64 Id, int32 SlotId, FMCRealmsFail& F);
	void RestoreWorld(int64 Id, const FString& Backup, FMCRealmsFail& F);
	FMCRealmsTemplateList FetchTemplates(int32 Page, int32 PageSize, EMCRealmsWorldType Type, FMCRealmsFail& F);
	bool PutIntoMinigameMode(int64 Id, const FString& Minigame, FMCRealmsFail& F);
	TSet<FString> Op(int64 Id, const FGuid& Profile, bool bOp, FMCRealmsFail& F); // op, deop
	bool Open(int64 Id, FMCRealmsFail& F);
	bool Close(int64 Id, FMCRealmsFail& F);
	bool ResetWithTemplate(int64 Id, const FString& Template, FMCRealmsFail& F);
	FMCRealmsSubscription SubscriptionFor(int64 Id, FMCRealmsFail& F);
	TArray<FMCRealmsPendingInvite> PendingInvites(FMCRealmsFail& F);
	void AcceptInvitation(const FString& Id, FMCRealmsFail& F);
	void RejectInvitation(const FString& Id, FMCRealmsFail& F);
	FMCRealmsDownloadInfo RequestDownloadInfo(int64 Id, int32 SlotId, FMCRealmsFail& F);
	FMCRealmsUploadInfo RequestUploadInfo(int64 Id, FMCRealmsFail& F); static void ForgetUploadToken(int64 Id); // UploadTokenCache.invalidate
	FString CreateUploadSession(int64 Id, int32 SlotId, const FString& ArchiveFormat, TSharedPtr<FMCRealmsCancel, ESPMode::ThreadSafe> Cancel, FMCRealmsFail& F);
	void AgreeToTos(FMCRealmsFail& F);
	FString GetNews(FMCRealmsFail& F); // the news link, empty = none
	void SendPingResults(const TArray<TPair<FString, int32>>& Pings, const TArray<int64>& Realms, FMCRealmsFail& F);
	bool TrialAvailable(FMCRealmsFail& F);
	void DeleteRealm(int64 Id, FMCRealmsFail& F);

private:
	FString Name, Sid, AccessToken, LocalHost; bool bSignedIn = false, bLocal = false, bFlagsRead = false; TSet<FString> Flags; FCriticalSection FlagsLock;
	FString Url(const FString& Path, const FString& Query = FString()); FString UrlV2(const FString& Path, const FString& Query = FString()) const;
	FMCRealmsHttp Request(const TCHAR* Verb, const FString& Url, const FString* Body = nullptr, int32 ReadMs = 60000, int32 ConnectMs = 5000) const; FMCRealmsHttp RequestV2(FMCRealmsHttp Q) const; FMCRealmsHttp ContentV2(const FString& Path, const FString& Query, const FString& Body) const;
	FString Execute(FMCRealmsHttp Q, FMCRealmsFail& F, bool bRequireOk = false);
};
using FMCRealmsClientRef = TSharedRef<FMCRealmsClient, ESPMode::ThreadSafe>;

// ---- worker threads ----
void MCRealms_Post(TUniqueFunction<void()> Answer); // from any thread: run in the next MCRealms_Answers
void MCRealms_Answers();                            // game thread, once a frame
template <class FWork, class FDone> void MCRealms_Async(FWork Work, FDone Done)
{
	Async(EAsyncExecution::Thread, [Work = MoveTemp(Work), Done = MoveTemp(Done)]() mutable { auto R = Work(); MCRealms_Post([R = MoveTemp(R), Done = MoveTemp(Done)]() mutable { Done(R); }); });
}
template <class T> void MCRealms_Call(TFunction<T(FMCRealmsClient&, FMCRealmsFail&)> Work, TFunction<void(T&, FMCRealmsFail&)> Done)
{
	struct FR { T Value; FMCRealmsFail Fail; };
	MCRealms_Async([C = FMCRealmsClient::Get(), Work = MoveTemp(Work)]() { FR R; R.Value = Work(C.Get(), R.Fail); return R; }, [Done = MoveTemp(Done)](FR& R) { if (Done) Done(R.Value, R.Fail); });
}
inline void MCRealms_CallVoid(TFunction<void(FMCRealmsClient&, FMCRealmsFail&)> Work, TFunction<void(FMCRealmsFail&)> Done) { MCRealms_Call<bool>([Work = MoveTemp(Work)](FMCRealmsClient& C, FMCRealmsFail& F) { Work(C, F); return true; }, [Done = MoveTemp(Done)](bool&, FMCRealmsFail& F) { if (Done) Done(F); }); }

// ---- RealmsAvailability ----
struct FMCRealmsAvailability { enum class EType : uint8 { Success, IncompatibleClient, NeedsParentalConsent, AuthenticationError, UnexpectedError }; EType Type = EType::Success; FMCRealmsFail Fail; bool bDone = false; };
TSharedRef<FMCRealmsAvailability> MCRealmsAvailability_Get(); // bDone is set later, on the game thread; asked again after an unexpected error

// ---- DataFetcher ----
double MCRealms_NowMs(); // Util.timeSource in milliseconds
template <class T> struct TMCRealmsTask // DataFetcher.Task
{
	TFunction<T(FMCRealmsClient&, FMCRealmsFail&)> Updater; double Period = 60000; int32 MaxBackoff = 0, Failures = 0; // 0 = RepeatedDelayStrategy.CONSTANT
	struct FPending { bool bDone = false; T Value; FMCRealmsFail Fail; double Time = 0; };
	TSharedPtr<FPending> Pending; bool bLast = false; T Last; double LastTime = 0, NextUpdate = -1;
	void UpdateIfNeeded(double Now)
	{
		if (Pending)
		{
			if (!Pending->bDone) return; const TSharedPtr<FPending> P = Pending; Pending = nullptr;
			if (!P->Fail) { Last = P->Value; bLast = true; LastTime = P->Time; Failures = 0; NextUpdate = P->Time + Period; }
			else { int64 Cycles = 1; if (MaxBackoff) { ++Failures; Cycles = FMath::Min<int64>(1LL << FMath::Min(Failures, 30), MaxBackoff); } NextUpdate = P->Time + Period * Cycles; }
		}
		if (NextUpdate <= Now) { const TSharedPtr<FPending> P = Pending = MakeShared<FPending>(); MCRealms_Call<T>(Updater, [P](T& V, FMCRealmsFail& F) { P->Value = V; P->Fail = F; P->Time = MCRealms_NowMs(); P->bDone = true; }); }
	}
	void Reset() { Pending = nullptr; bLast = false; NextUpdate = -1; }
};
struct FMCRealmsSubscriptionSet // DataFetcher.Subscription
{
	struct FItem { TFunction<void(double)> Update; TFunction<void()> Run, Reset; }; TArray<FItem> Items;
	template <class T> void Subscribe(TMCRealmsTask<T>& Task, TFunction<void(const T&)> Output)
	{
		const TSharedRef<double> Seen = MakeShared<double>(-1.0); TMCRealmsTask<T>* const K = &Task;
		const auto Needed = [K, Seen, Output] { if (K->bLast && *Seen < K->LastTime) { const T Value = K->Last; const double Time = K->LastTime; Output(Value); *Seen = Time; } };
		Items.Add({ [K, Needed](double Now) { K->UpdateIfNeeded(Now); Needed(); }, [K, Seen, Output] { if (K->bLast) { const T Value = K->Last; const double Time = K->LastTime; Output(Value); *Seen = Time; } }, [K, Seen] { K->Reset(); *Seen = -1.0; } }); Needed();
	}
	void ForceUpdate() { const TArray<FItem> A = Items; for (const FItem& I : A) I.Run(); }
	void Tick() { const TArray<FItem> A = Items; for (const FItem& I : A) I.Update(MCRealms_NowMs()); }
	void Reset() { for (const FItem& I : Items) I.Reset(); }
};
struct FMCRealmsData // RealmsDataFetcher + RealmsNewsManager
{
	TMCRealmsTask<TArray<FMCRealmsNotification>> Notifications; TMCRealmsTask<TArray<FMCRealmsServerRef>> ServerList; TMCRealmsTask<int32> PendingInvites; TMCRealmsTask<bool> Trial; TMCRealmsTask<FString> News; TMCRealmsTask<FMCRealmsOnline> OnlinePlayers;
	bool bUnreadNews = false; FString NewsLink; void UpdateUnreadNews(const FString& Link);
	static FMCRealmsData& Get(); // Minecraft.realmsDataFetcher
};
struct FMCRealmsStored { FString NewsLink; bool bUnreadNews = false; };
FMCRealmsStored MCRealmsStored_Read(); void MCRealmsStored_Write(const FMCRealmsStored& D); // Saved/realms_persistence.json

TArray<TPair<FString, int32>> MCRealms_PingAllRegions(bool bLocal); // Ping.pingAllRegions, worker thread
