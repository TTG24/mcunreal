// MCRealmsTasks.cpp: util/task/*.java, RealmsLongRunningMcoTaskScreen.java, RealmsLongRunningMcoConnectTaskScreen.java and net/minecraft/realms/RealmsConnect.java.
// A task's Run is on a worker thread; everything of the game it touches is posted to the game thread (MCRealms_Post), as Minecraft.execute does.
#include "Gui/MCRealmsScreens.h"
#include "Gui/MCChat.h"        // GMCBootState, GMCBootStatus
#include "Gui/MCGameScreens.h"
#include "Gui/MCMainMenu.h"
#include "Gui/MCNarrator.h"
#include "Gui/MCQuickPlay.h"
#include "Gui/MCRealms.h"
#include "MCUnreal.h"
#include "Misc/SecureHash.h"
#include "Net/MCConnection.h"
#include "Net/MCFriendsService.h"
#include "Net/MCReport.h"
#include "Net/MCServerAddress.h"
#include "Net/MCServerPacks.h"

// ---- LongRunningTask.java ----
void FRlmTask::Pause(int64 Seconds) { for (int64 i = 0; i < Seconds * 10 && !IsEngineExitRequested(); ++i) FPlatformProcess::Sleep(0.1f); }
void FRlmTask::SetScreen(TFunction<FRlmScreenPtr()> Make) { MCRealms_Post([Make = MoveTemp(Make)] { Rlm_SetScreen(Make()); }); }
void FRlmTask::Fail(const FMCRichText& Message) { Abort(); SetScreen([Message] { return RlmScr_Error(Message, RlmScr_Main()); }); } // :32-36
void FRlmTask::Fail(const FMCRealmsFail& F) { Fail(Rlm_Lit(F.Error.ErrorMessage())); }
static void RlmTask_Log(const TCHAR* What, const FMCRealmsFail& F) { UE_LOG(LogMCUnreal, Error, TEXT("REALMS: %s: %s"), What, *F.Error.LogMessage()); }

// ---- the task screens ----
struct FRlmLongTask : FRlmScreen // RealmsLongRunningMcoTaskScreen
{
	FRlmScreenPtr Last; TArray<FRlmTaskRef> Tasks; TSharedRef<FRlmLinear> Layout = Rlm_Column(); FMCRichText Now; TSharedPtr<FRlmDots> Dots;
	FRlmLongTask(FRlmScreenPtr InLast, const TArray<FRlmTaskRef>& InTasks) : FRlmScreen(FMCRichText()), Last(InLast), Tasks(InTasks) { Now = Tasks[0]->Title(); }
	void Start() // the thread of the constructor, :40-55
	{
		const FMCRealmsClientRef Client = FMCRealmsClient::Get(); Async(EAsyncExecution::Thread, [Me = TWeakPtr<FRlmNode>(AsShared()), List = Tasks, Client]() mutable
		{
			for (const FRlmTaskRef& T : List)
			{
				MCRealms_Post([Me, Text = T->Title()] { if (const TSharedPtr<FRlmNode> S = Me.Pin()) static_cast<FRlmLongTask*>(S.Get())->SetTitle(Text); }); if (T->Aborted()) break; T->Run(Client.Get()); if (T->Aborted()) break;
			}
			MCRealms_Post([Keep = MoveTemp(List)] {}); // the screens a task holds are given back on the game thread
		});
	}
	void SetTitle(const FMCRichText& T) { if (Dots) Dots->SetMsg(T); Now = T; }
	virtual void Tick() override // RepeatedNarrator.java: the same text at most every 5 seconds
	{
		static FString Said; static double NextMs = 0; if (!Dots) return; const FString S = MCTextString(Dots->Msg); const double Ms = MCRealms_NowMs(); if (S == Said && Ms < NextMs) return; Said = S; NextMs = Ms + 5000; GMCNarrator.SaySystemNow(S);
	}
	virtual bool KeyPressed(const FRlmKey& K) override { if (K.Escape()) { Cancel(); return true; } return FRlmScreen::KeyPressed(K); }
	virtual void Init() override
	{
		Layout->Default.Center(); Layout->Add(Rlm_Logo()); Dots = Layout->Add(MakeShared<FRlmDots>(Now), Layout->Cell().PadTop(10).PadBottom(30)); Layout->Add(Rlm_Button(Rlm_T(TEXT("gui.cancel")), [this] { Cancel(); })); AddAll(*Layout); Reposition();
	}
	virtual void Reposition() override { Layout->Arrange(); FRlmFrame::CenterIn(*Layout, { 0, 0, W, H }); }
	virtual void Cancel() { const FRlmPtr Me = AsShared(); for (const FRlmTaskRef& T : Tasks) T->Abort(); Rlm_SetScreen(Last); }
};
FRlmScreenPtr RlmScr_LongTask(FRlmScreenPtr Last, const TArray<FRlmTaskRef>& Tasks) { const TSharedRef<FRlmLongTask> S = MakeShared<FRlmLongTask>(Last, Tasks); S->Start(); return S; }

struct FRlmLongConnect : FRlmLongTask // RealmsLongRunningMcoConnectTaskScreen
{
	FMCRealmsJoinInfo Address; TSharedRef<FRlmLinear> Footer = Rlm_Column(); FRlmLongConnect(FRlmScreenPtr InLast, const FMCRealmsJoinInfo& A, FRlmTaskRef Task) : FRlmLongTask(InLast, { Task }), Address(A) {}
	virtual void Init() override
	{
		FRlmLongTask::Init(); if (!Address.bRegionData || !Address.Region) return; const TSharedRef<FRlmLinear> Info = Rlm_Row(10); Info->Add(MakeShared<FRlmString>(Rlm_T(TEXT("mco.connect.region"), { MCRealms_Text(Address.Region->Key) })));
		Info->Add(MakeShared<FRlmImage>(10, 8, MCRealms_QualityIcon(Address.Quality), true), Info->Cell().AlignY(0)); Footer->Add(Info, Footer->Cell().PadTop(40)); AddAll(*Footer); Reposition();
	}
	virtual void Reposition() override { FRlmLongTask::Reposition(); const int32 Low = Layout->GetY() + Layout->GetH(); Footer->Arrange(); FRlmFrame::AlignIn(*Footer, { 0, Low, W, H - Low }, 0.5f, 0); }
};
FRlmScreenPtr RlmScr_LongConnect(FRlmScreenPtr Last, const FMCRealmsJoinInfo& Address, FRlmTaskRef Task) { const TSharedRef<FRlmLongConnect> S = MakeShared<FRlmLongConnect>(Last, Address, Task); S->Start(); return S; }

// ---- RealmsConnect.java: the connection itself is the one of the server list (MCMenu_RequestConnect) ----
struct FRlmJoinState { bool bActive = false, bPlayed = false, bKicked = false; FRlmScreenPtr Last; }; static FRlmJoinState GRlmJoin;
struct FRlmAfterPage { bool bActive = false, bSeen = false; double Since = 0; FString BackKey; FRlmScreenPtr Next; }; static FRlmAfterPage GRlmAfter; // the parent of the DisconnectedScreen
bool RlmJoin_InRealm() { return GRlmJoin.bActive; }

static void RlmJoin_Start(const FMCRealmsServerRef& Server, const FString& Address, FRlmScreenPtr Last)
{
	FString Host; uint16 Port = 25565; MCServerAddress_Parse(Address, Host, Port); GMCNarrator.SaySystemNow(MCLang(TEXT("mco.connect.success")));
	GMCBootStatus = FString::Printf(TEXT("Connecting to %s:%d..."), *Host, (int32)Port); GMCBootOwnWorld = false; UE_LOG(LogMCUnreal, Log, TEXT("REALMS: joining the realm %lld"), Server->Id);
	const FString Key = FString::Printf(TEXT("%s:%d"), *Host, (int32)Port); GMCServerPacks.SetStatus(Key, (uint8)EMCServerPackStatus::Enabled); // configureForServerControl(connection, ALLOWED)
	TArray<FMCGMCServerPack> Keep = MoveTemp(GMCServerPacks.Packs); GMCServerPacks.Packs.Reset(); // a pack that was fetched before the join stays: a new connection drops only the packs it finds
	MCMenu_RequestConnect(Host, Port); GMCServerPacks.Packs.Insert(MoveTemp(Keep), 0);
	GRlmJoin = FRlmJoinState(); GRlmJoin.bActive = true; GRlmJoin.Last = Last; GMCSocial.bOnRealm = true; MCReport_Realm(Server->Id, Server->ActiveSlot);
	MCQuickPlayLog_SetWorldData(EMCQuickPlayType::Realms, LexToString(Server->Id), Server->bName ? Server->Name : FString(TEXT("unknown")));
}
static void RlmJoin_Abort() // RealmsConnect.abort, then DownloadedPackSource.cleanupAfterDisconnect
{
	if (GRlmJoin.bActive && !GRlmJoin.bPlayed)
	{
		GRlmJoin = FRlmJoinState(); if (GMCBootState == EMCBootState::Joining) { if (GMCMenuConnection) GMCMenuConnection->Disconnect(MCLang(TEXT("disconnect.genericReason"))); GMCBootState = EMCBootState::Menu; GMCGameScreens.bJoinFailed = false; GMCGameScreens.Kind = FMCGameScreens::EKind::None; GMCBootStatus.Empty(); }
	}
	if (GMCBootState == EMCBootState::Menu) GMCServerPacks.EndConnection();
}
void RlmJoin_Left() { GRlmJoin = FRlmJoinState(); GRlmAfter = FRlmAfterPage(); GMCMenuScreen = EMCMenuScreen::Title; Rlm_SetScreen(RlmScr_Main()); }
void RlmJoin_Failed(const TCHAR* TitleKey, const TCHAR* ReasonKey, const TCHAR* BackKey, FRlmScreenPtr Next)
{
	GMCMenuDisconnect.Title = Rlm_T(TitleKey); GMCMenuDisconnect.Reason = Rlm_T(ReasonKey); GMCMenuDisconnect.BackKey = BackKey; GMCMenuDisconnect.ReportDir.Empty(); GMCMenuDisconnect.BugReportLink.Empty(); GMCMenuDisconnectOpen = true;
	GRlmAfter = FRlmAfterPage(); GRlmAfter.bActive = true; GRlmAfter.Since = MCRealms_NowMs(); GRlmAfter.BackKey = BackKey; GRlmAfter.Next = Next;
}

// A pack that a realm's address names: DownloadedPackSource.waitForPackFeedback
struct FRlmPackWait { bool bActive = false; TArray<uint8> Id; TFunction<void(bool)> Done; }; static FRlmPackWait GRlmPack;
static void RlmPack_Tick()
{
	if (!GRlmPack.bActive) return; const FMCGMCServerPack* P = nullptr; for (const FMCGMCServerPack& K : GMCServerPacks.Packs) if (K.Id == GRlmPack.Id && K.Removal < 0) P = &K;
	if (P && P->Active != 2) return; const TFunction<void(bool)> Done = MoveTemp(GRlmPack.Done); GRlmPack = FRlmPackWait(); Done(P != nullptr);
}

void RlmJoin_Tick()
{
	RlmPack_Tick(); FRlmJoinState& J = GRlmJoin;
	if (J.bActive && GMCBootState == EMCBootState::Playing)
	{
		if (!J.bPlayed) { J.bPlayed = true; Rlm_SetScreen(nullptr); }
		J.bKicked = GMCGameScreens.bDisconnected && !GMCGameScreens.Disconnect.bLeaving && GMCGameScreens.Disconnect.ReconfigSince < 0; if (J.bKicked) GMCGameScreens.Disconnect.BackKey = TEXT("gui.back"); // ClientCommonPacketListenerImpl.java:381
	}
	else if (J.bActive && GMCBootState == EMCBootState::Menu)
	{
		if (J.bPlayed && !J.bKicked) RlmJoin_Left(); // Minecraft.java:2228
		else if (J.bPlayed) { const FRlmScreenPtr Next = J.Last; J = FRlmJoinState(); GMCMenuScreen = EMCMenuScreen::Title; Rlm_SetScreen(Next); } // the button of the DisconnectedScreen: postDisconnectScreen
		else { GRlmAfter = FRlmAfterPage(); GRlmAfter.bActive = true; GRlmAfter.Since = MCRealms_NowMs(); GRlmAfter.BackKey = TEXT("gui.back"); GRlmAfter.Next = J.Last; J = FRlmJoinState(); GMCMenuScreen = EMCMenuScreen::Title; } // ClientHandshakePacketListenerImpl.java:223: the menu opens the page with the reason
	}
	FRlmAfterPage& A = GRlmAfter; if (!A.bActive) return;
	if (GMCMenuDisconnectOpen) { if (!A.bSeen) { A.bSeen = true; GMCMenuDisconnect.BackKey = A.BackKey; Rlm_SetScreen(nullptr); } }
	else if (A.bSeen || MCRealms_NowMs() - A.Since > 1000) { const FRlmScreenPtr Next = A.Next; A = FRlmAfterPage(); if (GMCBootState == EMCBootState::Menu) Rlm_SetScreen(Next); }
}

// ---- the tasks ----
struct FRlmTaskClose : FRlmTask // CloseServerTask
{
	FMCRealmsServerRef Server; FRlmScreenPtr Configure; virtual FMCRichText Title() const override { return Rlm_T(TEXT("mco.configure.world.closing")); }
	virtual void Run(FMCRealmsClient& C) override
	{
		for (int32 i = 0; i < Retries; ++i)
		{
			if (Aborted()) return; FMCRealmsFail F; const bool bDone = C.Close(Server->Id, F); if (F && Aborted()) return;
			if (F.bRetry) Pause(F.DelaySeconds); else if (F) { RlmTask_Log(TEXT("Failed to close server"), F); Fail(F); }
			else if (bDone) { MCRealms_Post([S = Server, K = Configure] { if (FRlmConfigure* R = RlmMain_AsConfigure(K)) R->StateChanged(); S->State = EMCRealmsState::Closed; Rlm_SetScreen(K); }); return; }
		}
	}
};
FRlmTaskRef RlmTask_Close(FMCRealmsServerRef Server, FRlmScreenPtr Configure) { const TSharedRef<FRlmTaskClose, ESPMode::ThreadSafe> T = MakeShared<FRlmTaskClose, ESPMode::ThreadSafe>(); T->Server = Server; T->Configure = Configure; return T; }

struct FRlmTaskOpen : FRlmTask // OpenServerTask
{
	FMCRealmsServerRef Server; FRlmScreenPtr Return; bool bJoin = false; virtual FMCRichText Title() const override { return Rlm_T(TEXT("mco.configure.world.opening")); }
	virtual void Run(FMCRealmsClient& C) override
	{
		for (int32 i = 0; i < Retries; ++i)
		{
			if (Aborted()) return; FMCRealmsFail F; const bool bDone = C.Open(Server->Id, F); if (F && Aborted()) return;
			if (F.bRetry) Pause(F.DelaySeconds); else if (F) { RlmTask_Log(TEXT("Failed to open server"), F); Fail(F); }
			else if (bDone) { MCRealms_Post([S = Server, K = Return, bGo = bJoin] { if (FRlmConfigure* R = RlmMain_AsConfigure(K)) R->StateChanged(); S->State = EMCRealmsState::Open; if (bGo) RlmMain_Play(S, K); else Rlm_SetScreen(K); }); return; }
		}
	}
};
FRlmTaskRef RlmTask_Open(FMCRealmsServerRef Server, FRlmScreenPtr Return, bool bJoin) { const TSharedRef<FRlmTaskOpen, ESPMode::ThreadSafe> T = MakeShared<FRlmTaskOpen, ESPMode::ThreadSafe>(); T->Server = Server; T->Return = Return; T->bJoin = bJoin; return T; }

struct FRlmTaskConnect : FRlmTask // ConnectTask
{
	FMCRealmsServerRef Server; FRlmScreenPtr Last; FMCRealmsJoinInfo Address; virtual FMCRichText Title() const override { return Rlm_T(TEXT("mco.connect.connecting")); }
	virtual void Run(FMCRealmsClient&) override
	{
		if (!Address.bAddress) { Abort(); return; } MCRealms_Post([Me = StaticCastSharedRef<FRlmTaskConnect>(AsShared())] { if (!Me->Aborted()) RlmJoin_Start(Me->Server, Me->Address.Address, Me->Last); });
	}
	virtual void Abort() override { FRlmTask::Abort(); if (IsInGameThread()) RlmJoin_Abort(); else MCRealms_Post([] { RlmJoin_Abort(); }); }
};
FRlmTaskRef RlmTask_Connect(FRlmScreenPtr Last, FMCRealmsServerRef Server, const FMCRealmsJoinInfo& Address) { const TSharedRef<FRlmTaskConnect, ESPMode::ThreadSafe> T = MakeShared<FRlmTaskConnect, ESPMode::ThreadSafe>(); T->Last = Last; T->Server = Server; T->Address = Address; return T; }

struct FRlmTaskDownload : FRlmTask // DownloadTask
{
	int64 Realm = 0; int32 Slot = 0; FString Name; FRlmScreenPtr Last; virtual FMCRichText Title() const override { return Rlm_T(TEXT("mco.download.preparing")); }
	virtual void Run(FMCRealmsClient& C) override
	{
		for (int32 i = 0; i < Retries;)
		{
			if (Aborted()) return; FMCRealmsFail F; const FMCRealmsDownloadInfo D = C.RequestDownloadInfo(Realm, Slot, F); if (!F) Pause(1); if (Aborted()) return;
			if (F.bRetry) { Pause(F.DelaySeconds); ++i; continue; }
			if (F) { RlmTask_Log(TEXT("Couldn't download world data"), F); SetScreen([F, L = Last] { return RlmScr_Error(F, L); }); return; }
			SetScreen([D, L = Last, N = Name] { return RlmScr_Download(L, D, N, [](bool) {}); }); return;
		}
	}
};
FRlmTaskRef RlmTask_Download(int64 Realm, int32 Slot, const FString& Name, FRlmScreenPtr Last) { const TSharedRef<FRlmTaskDownload, ESPMode::ThreadSafe> T = MakeShared<FRlmTaskDownload, ESPMode::ThreadSafe>(); T->Realm = Realm; T->Slot = Slot; T->Name = Name; T->Last = Last; return T; }

struct FRlmTaskDetails : FRlmTask // GetServerDetailsTask
{
	FMCRealmsServerRef Server; FRlmScreenPtr Last; virtual FMCRichText Title() const override { return Rlm_T(TEXT("mco.connect.connecting")); }
	virtual void Run(FMCRealmsClient& C) override
	{
		FMCRealmsJoinInfo A; FMCRealmsFail F; bool bGot = false; for (int32 i = 0; i < 40 && !bGot; ++i) // fetchServerAddress :102-118
		{
			if (Aborted()) { UE_LOG(LogMCUnreal, Log, TEXT("REALMS: User aborted connecting to realms")); return; } F = FMCRealmsFail(); A = C.Join(Server->Id, F); if (F.bRetry) { Pause(F.DelaySeconds); continue; } if (F) break; bGot = true;
		}
		if (!bGot && F.bRetry) { Fail(Rlm_T(TEXT("mco.errorMessage.connectionFailure"))); return; } // TimeoutException
		if (!bGot) switch (F.Error.ErrorCode())
		{
		case 6002: SetScreen([L = Last, S = Server] { return RlmScr_Terms(L, S); }); return;
		case 6006: SetScreen([L = Last, S = Server] { return S->IsOwn() ? RlmScr_BrokenWorld(L, S->Id, S->IsMinigame()) : RlmScr_Error(Rlm_T(TEXT("mco.brokenworld.nonowner.title")), Rlm_T(TEXT("mco.brokenworld.nonowner.error")), L); }); return;
		default: Fail(F); RlmTask_Log(TEXT("Couldn't connect to world"), F); return;
		}
		if (!A.bAddress) { Fail(Rlm_T(TEXT("mco.errorMessage.connectionFailure"))); return; }
		SetScreen([A, L = Last, S = Server]() -> FRlmScreenPtr
		{
			const TFunction<FRlmScreenPtr()> Go = [A, L, S] { return RlmScr_LongConnect(L, A, RlmTask_Connect(L, S, A)); }; if (A.PackUrl.IsEmpty() || A.PackHash.IsEmpty()) return Go(); // connectScreen :120
			return RlmPopup_Info(L, Rlm_T(TEXT("mco.configure.world.resourcepack.question")), [A, L, S, Go](FRlmPopup&) { Pack(A, *S, L, Go); }); // resourcePackDownloadConfirmationScreen :124-137
		});
	}
	static void Pack(const FMCRealmsJoinInfo& A, const FMCRealmsServer& S, FRlmScreenPtr L, TFunction<FRlmScreenPtr()> Go) // scheduleResourcePackDownload :139-157
	{
		Rlm_SetScreen(MakeShared<FRlmMessage>(Rlm_T(TEXT("multiplayer.applyingPack")))); const FString Of = !S.MinigameName.IsEmpty() ? TEXT("minigame:") + S.MinigameName : FString::Printf(TEXT("realms:%s:%d"), *S.Name, S.ActiveSlot); // generatePackId :91-95
		TArray<uint8> Id; Id.SetNumUninitialized(16); { FMD5 M; const FTCHARToUTF8 U(*Of); M.Update((const uint8*)U.Get(), U.Length()); M.Final(Id.GetData()); } Id[6] = (Id[6] & 0x0F) | 0x30; Id[8] = (Id[8] & 0x3F) | 0x80; // UUID.nameUUIDFromBytes
		const auto Done = [A, L, Go](bool bOk) { if (bOk) { Rlm_SetScreen(Go()); return; } GMCServerPacks.EndConnection(); UE_LOG(LogMCUnreal, Error, TEXT("REALMS: Failed to download the resource pack of a realm")); Rlm_SetScreen(RlmScr_Error(Rlm_T(TEXT("mco.download.resourcePack.fail")), L)); };
		if (!A.PackUrl.StartsWith(TEXT("https://"), ESearchCase::IgnoreCase) && !MCRealmsHttp_IsLocal(A.PackUrl)) { Done(false); return; }
		GMCServerPacks.EndConnection(); GMCServerPacks.Allow(nullptr); GMCServerPacks.Push(nullptr, Id, A.PackUrl, A.PackHash); GRlmPack.bActive = true; GRlmPack.Id = Id; GRlmPack.Done = Done;
	}
};
FRlmTaskRef RlmTask_ServerDetails(FRlmScreenPtr Last, FMCRealmsServerRef Server) { const TSharedRef<FRlmTaskDetails, ESPMode::ThreadSafe> T = MakeShared<FRlmTaskDetails, ESPMode::ThreadSafe>(); T->Last = Last; T->Server = Server; return T; }

struct FRlmTaskCreate : FRlmTask // RealmCreationTask
{
	int64 Realm = 0; FString Name, Motd; virtual FMCRichText Title() const override { return Rlm_T(TEXT("mco.create.world.wait")); }
	virtual void Run(FMCRealmsClient& C) override { FMCRealmsFail F; C.InitializeRealm(Realm, Name, Motd, F); if (F) { RlmTask_Log(TEXT("Couldn't create world"), F); Fail(F); } }
};
FRlmTaskRef RlmTask_Create(int64 Realm, const FString& Name, const FString& Motd) { const TSharedRef<FRlmTaskCreate, ESPMode::ThreadSafe> T = MakeShared<FRlmTaskCreate, ESPMode::ThreadSafe>(); T->Realm = Realm; T->Name = Name; T->Motd = Motd; return T; }

struct FRlmTaskReset : FRlmTask // ResettingTemplateWorldTask, ResettingWorldTask
{
	FMCRealmsTemplate Template; int64 Server = 0; FMCRichText Text; TFunction<void()> Callback; virtual FMCRichText Title() const override { return Text; }
	virtual void Run(FMCRealmsClient& C) override
	{
		for (int32 i = 0; i < Retries;)
		{
			if (Aborted()) return; FMCRealmsFail F; C.ResetWithTemplate(Server, Template.Id, F); if (Aborted()) return; if (F.bRetry) { Pause(F.DelaySeconds); ++i; continue; }
			if (F) { RlmTask_Log(TEXT("Couldn't reset world"), F); Fail(F); } else MCRealms_Post([K = Callback] { K(); }); return;
		}
	}
};
FRlmTaskRef RlmTask_ResetTemplate(const FMCRealmsTemplate& Template, int64 Server, const FMCRichText& Title, TFunction<void()> Callback) { const TSharedRef<FRlmTaskReset, ESPMode::ThreadSafe> T = MakeShared<FRlmTaskReset, ESPMode::ThreadSafe>(); T->Template = Template; T->Server = Server; T->Text = Title; T->Callback = MoveTemp(Callback); return T; }

struct FRlmTaskRestore : FRlmTask // RestoreTask
{
	FString Backup; int64 Realm = 0; FRlmScreenPtr Configure; virtual FMCRichText Title() const override { return Rlm_T(TEXT("mco.backup.restoring")); }
	virtual void Run(FMCRealmsClient& C) override
	{
		for (int32 i = 0; i < Retries;)
		{
			if (Aborted()) return; FMCRealmsFail F; C.RestoreWorld(Realm, Backup, F); if (!F) Pause(1); if (Aborted()) return; if (F.bRetry) { Pause(F.DelaySeconds); ++i; continue; }
			if (F) RlmTask_Log(TEXT("Couldn't restore backup"), F); SetScreen([F, K = Configure]() -> FRlmScreenPtr { return F ? RlmScr_Error(F, K) : K; }); return;
		}
	}
};
FRlmTaskRef RlmTask_Restore(const FMCRealmsBackup& Backup, int64 Realm, FRlmScreenPtr Configure) { const TSharedRef<FRlmTaskRestore, ESPMode::ThreadSafe> T = MakeShared<FRlmTaskRestore, ESPMode::ThreadSafe>(); T->Backup = Backup.Id; T->Realm = Realm; T->Configure = Configure; return T; }

struct FRlmTaskSwitch : FRlmTask // SwitchMinigameTask, SwitchSlotTask
{
	int64 Realm = 0; int32 Slot = -1; FString Minigame; FRlmScreenPtr Configure; TFunction<void()> Callback; virtual FMCRichText Title() const override { return Rlm_T(Slot < 0 ? TEXT("mco.minigame.world.starting.screen.title") : TEXT("mco.minigame.world.slot.screen.title")); }
	virtual void Run(FMCRealmsClient& C) override
	{
		for (int32 i = 0; i < Retries; ++i)
		{
			if (Aborted()) return; FMCRealmsFail F; const bool bDone = Slot < 0 ? C.PutIntoMinigameMode(Realm, Minigame, F) : C.SwitchSlot(Realm, Slot, F); if (F && Aborted()) return;
			if (F.bRetry) Pause(F.DelaySeconds); else if (F) { RlmTask_Log(Slot < 0 ? TEXT("Couldn't start mini game!") : TEXT("Couldn't switch world!"), F); Fail(F); }
			else if (bDone) { if (Slot < 0) SetScreen([K = Configure] { return K; }); else MCRealms_Post([K = Callback] { K(); }); return; }
		}
	}
};
FRlmTaskRef RlmTask_SwitchMinigame(int64 Realm, const FMCRealmsTemplate& Template, FRlmScreenPtr Configure) { const TSharedRef<FRlmTaskSwitch, ESPMode::ThreadSafe> T = MakeShared<FRlmTaskSwitch, ESPMode::ThreadSafe>(); T->Realm = Realm; T->Minigame = Template.Id; T->Configure = Configure; return T; }
FRlmTaskRef RlmTask_SwitchSlot(int64 Realm, int32 Slot, TFunction<void()> Callback) { const TSharedRef<FRlmTaskSwitch, ESPMode::ThreadSafe> T = MakeShared<FRlmTaskSwitch, ESPMode::ThreadSafe>(); T->Realm = Realm; T->Slot = Slot; T->Callback = MoveTemp(Callback); return T; }
