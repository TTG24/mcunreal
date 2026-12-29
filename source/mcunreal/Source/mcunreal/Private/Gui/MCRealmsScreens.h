// MCRealmsScreens.h: what the Realms screens know of each other. Every screen of com/mojang/realmsclient/gui/screens lives in its own MCRealmsScr*.cpp and is
// opened through one of the functions below, so that no screen needs another one's class. The base classes are in MCRealmsUi.h, the service in Net/MCRealmsClient.h.
#pragma once

#include "CoreMinimal.h"
#include "Gui/MCRealmsUi.h"
#include "Net/MCRealmsClient.h"

// ---- small shared things (MCRealmsShared.cpp) ----
FMCRichText Rlm_Age(int64 DiffMs);                 // RealmsUtil.convertToAgePresentation
FMCRichText Rlm_AgeFrom(int64 InstantMs);          // RealmsUtil.convertToAgePresentationFromInstant
int64 Rlm_UtcMs();                                 // System.currentTimeMillis
FString Rlm_LocalDate(int64 InstantMs, bool bWithTime); // DateFormat / DateTimeFormatter with FormatStyle.SHORT in the player's locale
void Rlm_PlayerFace(FRlmG& G, int32 X, int32 Y, int32 Size, const FGuid& Player); // RealmsUtil.extractPlayerFace
FString Rlm_TemplateTexture(const FString& Id, const FString& ImageBase64, bool bImage); // RealmsTextureManager.worldTemplate: an id that FRlmImage and FRlmG can draw
TSharedRef<FRlmImage> Rlm_Logo();                  // RealmsScreen.realmsLogo
FMCRichText Rlm_VersionText(const FString& Version, bool bCompatible); FMCRichText Rlm_VersionColor(const FString& Version, int32 Color); // RealmsMainScreen.getVersionComponent
FMCRichText Rlm_GameModeText(int32 GameMode, bool bHardcore); // RealmsMainScreen.getGameModeComponent
FString Rlm_ExtendUrl(const FString& SubscriptionId, const FGuid& Profile, bool bTrial); // CommonLinks.extendRealms, ExtensionReference.EXPIRED_TRIAL or NONE

// ---- TextRenderingUtils (MCRealmsShared.cpp) ----
struct FRlmSegment { FString Text; FString LinkUrl; bool IsLink() const { return !LinkUrl.IsEmpty(); } };
using FRlmTextLine = TArray<FRlmSegment>;
TArray<FRlmTextLine> Rlm_Decompose(const FString& Text, const TArray<FRlmSegment>& Links);

// ---- LongRunningTask: Run() is called on a worker thread, everything else on the game thread ----
struct FRlmTask : TSharedFromThis<FRlmTask, ESPMode::ThreadSafe>
{
	virtual ~FRlmTask() {} virtual FMCRichText Title() const = 0; virtual void Run(FMCRealmsClient& C) = 0; bool Aborted() const { return bAborted; } virtual void Abort() { bAborted = true; }
	static void Pause(int64 Seconds); static void SetScreen(TFunction<FRlmScreenPtr()> Make); // from Run(): the screen is made and shown on the game thread
	void Fail(const FMCRichText& Message); void Fail(const FMCRealmsFail& F); static constexpr int32 Retries = 25;
private:
	TAtomic<bool> bAborted { false };
};
using FRlmTaskRef = TSharedPtr<FRlmTask, ESPMode::ThreadSafe>;
FRlmTaskRef RlmTask_Close(FMCRealmsServerRef Server, FRlmScreenPtr Configure); // CloseServerTask
FRlmTaskRef RlmTask_Connect(FRlmScreenPtr Last, FMCRealmsServerRef Server, const FMCRealmsJoinInfo& Address);
FRlmTaskRef RlmTask_Download(int64 Realm, int32 Slot, const FString& Name, FRlmScreenPtr Last);
FRlmTaskRef RlmTask_ServerDetails(FRlmScreenPtr Last, FMCRealmsServerRef Server); // GetServerDetailsTask
FRlmTaskRef RlmTask_Open(FMCRealmsServerRef Server, FRlmScreenPtr Return, bool bJoin);
FRlmTaskRef RlmTask_Create(int64 Realm, const FString& Name, const FString& Motd); // RealmCreationTask
FRlmTaskRef RlmTask_ResetTemplate(const FMCRealmsTemplate& T, int64 Server, const FMCRichText& Title, TFunction<void()> Callback); // ResettingTemplateWorldTask; Callback runs on the game thread
FRlmTaskRef RlmTask_Restore(const FMCRealmsBackup& Backup, int64 Realm, FRlmScreenPtr Configure);
FRlmTaskRef RlmTask_SwitchMinigame(int64 Realm, const FMCRealmsTemplate& T, FRlmScreenPtr Configure);
FRlmTaskRef RlmTask_SwitchSlot(int64 Realm, int32 Slot, TFunction<void()> Callback); // Callback runs on the game thread

// ---- RealmsMainScreen (MCRealmsMain.cpp) ----
FRlmScreenPtr RlmScr_Main();
void RlmMain_ResetScreen(const FRlmScreenPtr& Main);           // resetScreen
void RlmMain_RefreshPendingInvites(); void RlmMain_RefreshServerList();
void RlmMain_Play(FMCRealmsServerRef Server, FRlmScreenPtr Cancel, bool bSkipCompatibility = false);

// ---- RealmsConfigureWorldScreen (MCRealmsMain.cpp): the four tabs and the screens behind them get it through this class ----
struct FRlmConfigure : FRlmScreen
{
	FMCRealmsServerRef Server; int64 ServerId = -1; FRlmScreenPtr LastScreen; using FRlmScreen::FRlmScreen;
	virtual int32 ContentHeight() const = 0; virtual int32 HeaderHeight() const = 0; virtual void StateChanged() = 0; virtual void FetchServerData(int64 Realm) = 0;
	virtual void SaveSlotSettings(const FMCRealmsSlot& Slot) = 0;
	virtual bool SaveSettings(const FString& Name, const FString& Desc, const FMCRealmsRegionPref& Pref, const int32* RenderDistance, const int32* SimulationDistance) = 0;
	virtual void OpenTheWorld(bool bJoin) = 0; virtual void CloseTheWorld() = 0; virtual bool InvitePlayer(int64 Realm, const FString& Name) = 0;
	virtual TSharedRef<FRlmConfigure> NewScreen() = 0; virtual TSharedRef<FRlmConfigure> NewScreenWithKnownData(FMCRealmsServerRef S) = 0;
};
using FRlmConfigureRef = TSharedRef<FRlmConfigure>;
FRlmConfigureRef RlmScr_Configure(FRlmScreenPtr Main, int64 ServerId);
struct FRlmConfigTab : FRlmGridTab { virtual void UpdateData(FMCRealmsServerRef S) = 0; virtual void OnSelected(FMCRealmsServerRef S) {} virtual void OnDeselected(FMCRealmsServerRef S) {} }; // RealmsConfigurationTab
using FRlmConfigTabRef = TSharedRef<FRlmConfigTab>;
FRlmConfigTabRef RlmTab_Worlds(FRlmConfigureRef Configure, FMCRealmsServerRef S);                                     // MCRealmsScrWorldsTab.cpp, with RealmsWorldSlotButton
FRlmConfigTabRef RlmTab_Players(FRlmConfigureRef Configure, FMCRealmsServerRef S);                                    // MCRealmsScrPlayersTab.cpp
FRlmConfigTabRef RlmTab_Subscription(FRlmConfigureRef Configure, FMCRealmsServerRef S, const FMCRealmsSubscription& Sub); // MCRealmsScrSubscriptionTab.cpp
FRlmConfigTabRef RlmTab_Settings(FRlmConfigureRef Configure, FMCRealmsServerRef S, const FMCRealmsTier* Tier, const TArray<FMCRealmsRegionData>& Quality); // MCRealmsScrSettingsTab.cpp; Tier null = none

FRlmConfigure* RlmMain_AsConfigure(const FRlmScreenPtr& S); // instanceof RealmsConfigureWorldScreen, null = another screen

// ---- RealmsHeader (MCRealmsMain.cpp) ----
struct FRlmHeader { virtual ~FRlmHeader() {} virtual TSharedRef<FRlmNode> CreateLayout(TSharedRef<FRlmImage> Logo, int32 HeaderHeight, int32 ButtonSpacing) = 0; virtual void SetPendingInvites(int32 N) = 0; virtual void SetNews(const FString& Link, bool bUnread) = 0; virtual void SetJoinActive(bool b) = 0; };
TSharedRef<FRlmHeader> Rlm_MakeHeader(TWeakPtr<FRlmNode> Screen, TFunction<void()> OpenJoinRealm);

// ---- the screens, one function each ----
FRlmScreenPtr RlmScr_BrokenWorld(FRlmScreenPtr Last, int64 ServerId, bool bMinigame);             // MCRealmsScrBrokenWorld.cpp
FRlmScreenPtr RlmScr_ClientOutdated(FRlmScreenPtr Last);                                           // MCRealmsScrNotices.cpp
FRlmScreenPtr RlmScr_ParentalConsent(FRlmScreenPtr Last);                                          // MCRealmsScrNotices.cpp
FRlmScreenPtr RlmScr_Error(const FMCRealmsFail& F, FRlmScreenPtr Next);                            // RealmsGenericErrorScreen, MCRealmsScrNotices.cpp
FRlmScreenPtr RlmScr_Error(const FMCRichText& Message, FRlmScreenPtr Next);
FRlmScreenPtr RlmScr_Error(const FMCRichText& Title, const FMCRichText& Message, FRlmScreenPtr Next);
FRlmScreenPtr RlmScr_Confirm(TFunction<void(bool)> Callback, const FMCRichText& Title1, const FMCRichText& Title2); // MCRealmsScrNotices.cpp
FRlmScreenPtr RlmScr_Terms(FRlmScreenPtr Last, FMCRealmsServerRef Server);                         // MCRealmsScrNotices.cpp
FRlmScreenPtr RlmPopup_Custom(FRlmScreenPtr Behind, const FMCRichText& Title, const FMCRichText& Message, TFunction<void(FRlmPopup&)> OnContinue); // RealmsPopups, MCRealmsScrNotices.cpp
FRlmScreenPtr RlmPopup_Info(FRlmScreenPtr Behind, const FMCRichText& Message, TFunction<void(FRlmPopup&)> OnContinue);
FRlmScreenPtr RlmPopup_Warning(FRlmScreenPtr Behind, const FMCRichText& Message, TFunction<void(FRlmPopup&)> OnContinue);
FRlmScreenPtr RlmPopup_WarningOk(FRlmScreenPtr Behind, const FMCRichText& Message, TFunction<void(FRlmPopup&)> OnContinue); // warningAcknowledgePopupScreen
FRlmScreenPtr RlmScr_CreateRealm(FRlmScreenPtr Main, FMCRealmsServerRef Server, bool bSnapshot);   // MCRealmsScrCreate.cpp
FRlmScreenPtr RlmScr_JoinWithCode(FRlmScreenPtr Last, TFunction<void()> OnJoin);                   // MCRealmsScrCreate.cpp, with AbstractRealmsCodeScreen
FRlmScreenPtr RlmScr_LongTask(FRlmScreenPtr Last, const TArray<FRlmTaskRef>& Tasks);               // RealmsLongRunningMcoTaskScreen, MCRealmsTasks.cpp
// RealmsConnect.java and what follows it (MCRealmsTasks.cpp): the connection of a realm, from the join to the way back
bool RlmJoin_InRealm(); void RlmJoin_Tick(); void RlmJoin_Left(); // Left = Minecraft.disconnectFromWorld: the page of the realms is next
void RlmJoin_Failed(const TCHAR* TitleKey, const TCHAR* ReasonKey, const TCHAR* BackKey, FRlmScreenPtr Next);
FRlmScreenPtr RlmScr_LongConnect(FRlmScreenPtr Last, const FMCRealmsJoinInfo& Address, FRlmTaskRef Task); // RealmsLongRunningMcoConnectTaskScreen, MCRealmsTasks.cpp
FRlmScreenPtr RlmScr_Pdp(FRlmScreenPtr Last, bool bTrial, TFunction<void()> OpenJoin, TFunction<void()> OpenWhenAvailable = nullptr); // MCRealmsScrPdp.cpp
FRlmScreenPtr RlmScr_PendingInvites(FRlmScreenPtr Last, const FMCRichText& Title);                 // MCRealmsScrInvites.cpp
FRlmScreenPtr RlmScr_ResetForNewRealm(FRlmScreenPtr Last, FMCRealmsServerRef S, FRlmTaskRef Creation, TFunction<void()> Reset); // MCRealmsScrReset.cpp
FRlmScreenPtr RlmScr_ResetForEmptySlot(FRlmScreenPtr Last, int32 Slot, FMCRealmsServerRef S, TFunction<void()> Reset);
FRlmScreenPtr RlmScr_ResetForSlot(FRlmScreenPtr Last, FMCRealmsServerRef S, TFunction<void()> Reset);
FRlmScreenPtr RlmScr_SelectUpload(FRlmTaskRef Creation, int64 Realm, int32 Slot, FRlmScreenPtr ResetScreen, int32 ResetSlot);   // RealmsSelectFileToUploadScreen, MCRealmsUpload.cpp
void Rlm_CreateWorld(FRlmScreenPtr Return, FRlmScreenPtr Last, int32 Slot, FMCRealmsServerRef Server, FRlmTaskRef Creation); // RealmsCreateWorldFlow.createWorld, MCRealmsUpload.cpp; Return = the reset screen's lastScreen, Last = the reset screen
bool Rlm_CreatingWorld();                                                                           // the create world page is the open screen now
FRlmScreenPtr RlmScr_Download(FRlmScreenPtr Last, const FMCRealmsDownloadInfo& Info, const FString& WorldName, TFunction<void(bool)> Callback); // MCRealmsUpload.cpp
FRlmScreenPtr RlmScr_SelectTemplate(const FMCRichText& Title, TFunction<void(const FMCRealmsTemplate*)> Callback, EMCRealmsWorldType Type, const FMCRealmsTemplateList* Fetched = nullptr, const TArray<FMCRichText>& Subtitle = {}); // MCRealmsScrTemplates.cpp; Callback null = none chosen
FRlmScreenPtr RlmScr_BackupInfo(FRlmScreenPtr Last, const FMCRealmsBackup& Backup);                // MCRealmsScrBackup.cpp
FRlmScreenPtr RlmScr_Backups(FRlmConfigureRef Last, FMCRealmsServerRef Server, int32 Slot);        // MCRealmsScrBackup.cpp
FRlmScreenPtr RlmScr_InviteCodes(FRlmConfigureRef Configure, FMCRealmsServerRef Server);           // MCRealmsScrCodes.cpp
FRlmScreenPtr RlmScr_EditInviteCode(FRlmScreenPtr Codes, int64 Realm, const FMCRealmsInviteCode& Code); // MCRealmsScrCodes.cpp, with InviteCodeExpiration
FRlmScreenPtr RlmScr_Invite(FRlmConfigureRef Configure, FMCRealmsServerRef Server);                // MCRealmsScrInvites.cpp
FRlmScreenPtr RlmScr_Region(FRlmScreenPtr Parent, TFunction<void(const FMCRealmsRegionPref&)> Apply, const TArray<FMCRealmsRegionData>& Quality, const FMCRealmsRegionPref& Current); // MCRealmsScrRegion.cpp
FRlmScreenPtr RlmScr_SlotOptions(FRlmConfigureRef Parent, const FMCRealmsSlot& Slot, EMCRealmsWorldType Type, int32 ActiveSlot); // MCRealmsScrSlotOptions.cpp
