#include "MCUnrealPlayerController.h"
#include "MCMem.h"
#include "Render/MCEnter.h"
extern int32 GMCCameraFog;
#include "RHIGlobals.h"
#include "Net/MCProtocol.h"
#include "Render/MCLook.h"
#include "Render/MCPrepareShaders.h"
#include "Render/MCUpscale.h"
#include "Render/MCAtlasLayout.h"
#include "Components/InputComponent.h"
#include "Engine/Engine.h"
#include "Entity/MCGpuModels.h"
#include "GameFramework/GameUserSettings.h"
#include "Engine/GameViewportClient.h"
#include "Framework/Application/NavigationConfig.h"
#include "Net/MCAccount.h"
#include "Gui/MCOwnLogo.h"
#include "Render/MCHidden.h"
#include "Render/MCSectionGraph.h"
#include "Render/MCPlainView.h"
#include "Widgets/SWindow.h"
#include "Engine/PostProcessVolume.h"
#include "HAL/FileManager.h"
#include "DynamicRHI.h"
#include "Misc/FileHelper.h"
#include "Misc/ConfigCacheIni.h"
#include "Framework/Application/IInputProcessor.h"
#include "Framework/Application/SlateApplication.h"
#include "MCUnreal.h"
#include "Player/MCHand.h"
#include "Player/MCDebugKeys.h"
#include "Player/MCPhysics.h"
#include "Player/MCOwnRide.h"
#include "Player/MCOwnBody.h"
#include "Entity/MCEntityKeys.generated.h"
#include "Thread/MCCrashNotes.h"
#include "World/MCAmbientParticles.h"
#include "World/MCBlockRegistry.h"
#include "World/MCSpecialBlocks.h"
#include "Entity/MCEntityTrails.h"
#include "World/MCParticles.h"
#include "World/MCBlockFx.h"
#include "World/MCEnvironment.h"
#include "World/MCBorderWall.h"
#include "Render/MCChunkActor.h"
#include "Render/MCSkyRenderer.h"
#include "Render/MCOutline.h"
#include "Render/MCPostEffects.h"
#include "Render/MCTextureUtil.h"
#include "World/MCMapStore.h"
#include "Containers/Ticker.h"
#include "Gui/MCTooltip.h" // GMCLEffects: active potion effects
#include "GameFramework/PlayerInput.h"
#include "GameFramework/InputSettings.h"
#include "Engine/Console.h"
#include "Gui/MCHudWidget.h"
#include "Gui/MCEditBox.h"   // FMCBoxInput: the held left button
#include "Engine/LocalPlayer.h"
#include "Widgets/SViewport.h"
#include "Widgets/SWindow.h"
#include "Gui/MCGuiDraw.h"
#include "Gui/MCScreenWidget.h"
#include "Gui/MCWheel.h"
#include "Gui/MCOwnCrash.h"
#include "Gui/MCScreen.h"
#include "Gui/MCSpectatorGui.h"
#include "Gui/MCCreativeClicks.h"
#include "Thread/MeshJobPool.h"
#include "Player/MCKeyNames.h"
#include "Player/MCOptions.h"
#include "Gui/MCHud.h"
#include "Gui/MCNarrator.h"
#include "Gui/MCTutorial.h"
#include "HAL/PlatformApplicationMisc.h"
#include "Gui/MCIme.h" // MCIme_TypedChar
#include "UnrealEngine.h" // FSystemResolution
#include "Net/MCServerSleep.h"
#include "Net/MCOwnServer.h"
#include "Player/MCRegionalNotices.h"
#include "Net/MCLanShare.h"
#include "World/MCItemModels.h" // MCItemModels::TickSheet
#include "Net/MCServerPacks.h" // no join timeout while a pack downloads
#include "Gui/MCGameScreens.h"
#include "Gui/MCHudState.h"
#include "Gui/MCRealms.h" // MCRealms_InRealm
#include "UnrealEngine.h" // FSystemResolution
#include "Gui/MCMainMenu.h"
#include "Gui/MCErrorScreens.h"
#include "Gui/MCChat.h"
#include "Gui/MCDebugCharts.h"
#include "Gui/MCDebugOptionsScreen.h"
#include "Framework/Application/SlateApplication.h"
#include "Net/MCConnection.h"
#include "Net/MCDialog.h"
#include "Net/MCTagStore.h"
#include "Sound/MCSoundManager.h"
#include "Sound/MCSoundLoops.h"
#include "Entity/MCEntityActor.h"
#include "Entity/MCEntityHitboxes.h"
#include "Render/MCChunkBorders.h"
#include "Gui/MCProfiler.h"
#include "Render/MCDebugOverlays.h"
#include "Entity/MCEntityMotion.h"
#include "Entity/MCProjectileMotion.h"
#include "Entity/MCBabyDims.h"
#include "Entity/MCEyeHeight.h"
#include "Player/MCSolids.h"
#include "Entity/MCSpearAnim.h"
#include "Entity/MCBodyPose.h"
#include "Entity/MCRiders.h"
#include "Entity/MCEntityPush.h"
#include "World/MCWorldManager.h"
#include "Player/MCPlaceState.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Engine/World.h"
#include "TimerManager.h"
#include "UnrealClient.h"
#include "ProceduralMeshComponent.h"
#include "Materials/MaterialInterface.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Render/MCTargeting.h"
#include "Gui/MCDeathScreen.h"
#include "Gui/MCHudChat.h"
#include "Generated/MCItemIcons.generated.h"
#if PLATFORM_WINDOWS
#include <Windows.h>
#endif

int32 GMCameraType = 0;
static TAutoConsoleVariable<FString> CVarMCConnectHost(
	TEXT("mc.connect.host"), TEXT("127.0.0.1"),
	TEXT("Server to auto-connect to on BeginPlay. Empty = don't connect."));

static TAutoConsoleVariable<FString> CVarMCConnectPort(
	TEXT("mc.connect.port"), TEXT("25599"),
	TEXT("Server port."));

static TAutoConsoleVariable<FString> CVarMCUsername(
	TEXT("mc.username"), TEXT("Player"),
	TEXT("Offline-mode username."));

static TAutoConsoleVariable<int32> CVarMCNetAutoJoin(
	TEXT("mc.net.autojoin"), 0,
	TEXT("P6M: 1 = old behavior — auto-connect on BeginPlay (lands in PLAY). 0 = default boot flow: "
	     "launch lands in MENU; Singleplayer boots the bundled Paper server -> Joining -> PLAY, "
	     "Multiplayer opens the server list (TASK-P6M JOB 1)."));

static TAutoConsoleVariable<int32> CVarTestCmdFile(
	TEXT("mc.test.cmdfile"), MC_PUBLIC ? 0 : 1,
	TEXT("1 = poll Saved/mc_cmd.txt; each changed line runs as a console command (test orchestration)."));

static TAutoConsoleVariable<FString> CVarTestCmdFilePath(
	TEXT("mc.test.cmdfile.path"), TEXT("mc_cmd.txt"),
	TEXT("Saved/-relative filename that mc.test.cmdfile polls for console commands."));

static TAutoConsoleVariable<float> CVarInvCursorX(
	TEXT("mc.inv.cursorx"), -1.0f,
	TEXT("GUI-space cursor X override for the mc.inv.clickslot fire (>= 0 enables "
	     "GMCScr.bCursorGuiOverride so the simulated click lands where the gate wants it)."));

static TAutoConsoleVariable<float> CVarInvCursorY(
	TEXT("mc.inv.cursory"), -1.0f,
	TEXT("GUI-space cursor Y override (pair with mc.inv.cursorx)."));

static TAutoConsoleVariable<int32> CVarGuiScale(
	TEXT("mc.gui.scale"), 0,
	TEXT("Max GUI scale for the HudWidget scale loop. 0 = auto (vanilla "
	     "guiScale default); N>0 caps the loop at N."));

static void MCTryCreateHudWidget(TWeakObjectPtr<AMCUnrealPlayerController> WeakSelf, int32 RetryCount)
{
	AMCUnrealPlayerController* Self = WeakSelf.Get();
	if (!Self) return;
	if ((!Self->IsLocalPlayerController() || !Self->Player) && RetryCount < 600)
	{
		Self->GetWorldTimerManager().SetTimerForNextTick(TFunction<void()>(
			[WeakSelf, RetryCount]() { MCTryCreateHudWidget(WeakSelf, RetryCount + 1); }));
		return;
	}
	if (UMCHudWidget* HudWidget = CreateWidget<UMCHudWidget>(Self, UMCHudWidget::StaticClass()))
	{
		HudWidget->SetConnection(Self->Connection);
		HudWidget->AddToViewport(0);
		if (UMCHudTopWidget* Top = CreateWidget<UMCHudTopWidget>(Self, UMCHudTopWidget::StaticClass())) { Top->SetConnection(Self->Connection); Top->AddToViewport(5); }
		UE_LOG(LogMCUnreal, Log, TEXT("P5H HUD widget created (%s) after %d tick retries"), *HudWidget->GetName(), RetryCount);
	}
}

static void MCTryCreateScreenWidget(TWeakObjectPtr<AMCUnrealPlayerController> WeakSelf, int32 RetryCount)
{
	AMCUnrealPlayerController* Self = WeakSelf.Get();
	if (!Self) return;
	if (Self->ScreenWidget) return;
	if ((!Self->IsLocalPlayerController() || !Self->Player) && RetryCount < 600)
	{
		Self->GetWorldTimerManager().SetTimerForNextTick(TFunction<void()>(
			[WeakSelf, RetryCount]() { MCTryCreateScreenWidget(WeakSelf, RetryCount + 1); }));
		return;
	}
	if (UMCScreenWidget* Screen = CreateWidget<UMCScreenWidget>(Self, UMCScreenWidget::StaticClass()))
	{
		Screen->SetConnection(Self->Connection);
		Screen->AddToViewport(1);
		Self->ScreenWidget = Screen;
		UE_LOG(LogMCUnreal, Log, TEXT("P5INV screen widget created (%s) after %d tick retries"), *Screen->GetName(), RetryCount);
	}
}

static void MCTryCreateMenuWidget(TWeakObjectPtr<AMCUnrealPlayerController> WeakSelf, int32 RetryCount)
{
	AMCUnrealPlayerController* Self = WeakSelf.Get();
	if (!Self) return;
	if (Self->MenuWidget) return;
	if ((!Self->IsLocalPlayerController() || !Self->Player) && RetryCount < 600)
	{
		Self->GetWorldTimerManager().SetTimerForNextTick(TFunction<void()>(
			[WeakSelf, RetryCount]() { MCTryCreateMenuWidget(WeakSelf, RetryCount + 1); }));
		return;
	}
	if (UMCMainMenuWidget* Menu = CreateWidget<UMCMainMenuWidget>(Self, UMCMainMenuWidget::StaticClass()))
	{
		Menu->SetConnection(Self->Connection);
		Menu->AddToViewport(2);
		Self->MenuWidget = Menu;
		UE_LOG(LogMCUnreal, Log, TEXT("P6M menu widget created (%s) after %d tick retries"), *Menu->GetName(), RetryCount);
		IFileManager::Get().Delete(*(FPaths::ProjectSavedDir() / TEXT("vulkan_starting")), false, true, true); UE_LOG(LogMCUnreal, Log, TEXT("GRAPHICS: %s"), GDynamicRHI ? GDynamicRHI->GetName() : TEXT("none")); // play.bat: the chosen graphics API works
	}
}

static void MCWaitForOwner(TWeakObjectPtr<AMCUnrealPlayerController> WeakSelf)
{
	if (MCOwner_Ok()) { MCTryCreateMenuWidget(WeakSelf, 0); return; } AMCUnrealPlayerController* const Self = WeakSelf.Get(); if (!Self || !Self->GetWorld()) return;
	Self->GetWorldTimerManager().SetTimerForNextTick(TFunction<void()>([WeakSelf]() { MCWaitForOwner(WeakSelf); }));
}

static TWeakObjectPtr<AMCUnrealPlayerController> GMCConnectPC;

// The address of the last ConnectToMinecraftServer call, for the joinedFirstServer toast gate (TickMcGame):
// a world of the own bundled server (127.0.0.1:25600, MCMainMenu.cpp:1619) counts as single player.
static FString GMCConnectHost;
static int32 GMCConnectPort = 0;

void MCMenu_RequestConnect(const FString& Host, int32 Port)
{
	GMCBootState = EMCBootState::Joining;
	GMCMenuOptionsOpen = false;
	if (AMCUnrealPlayerController* PC = GMCConnectPC.Get())
	{
		PC->ConnectToMinecraftServer(Host, Port, CVarMCUsername.GetValueOnGameThread());
	}
	else
	{
		UE_LOG(LogMCUnreal, Error, TEXT("P6M: MCMenu_RequestConnect(%s:%d) — no connected PC"), *Host, Port);
	}
}

AMCUnrealPlayerController::AMCUnrealPlayerController()
{
	PrimaryActorTick.bCanEverTick = true;
}

static bool GMCTestMouseEvent = false; // an event of mc.test.mouse or mc.test.realkey is on its way
// -mcnoinput: automated tests ignore the real mouse and keyboard, so using the computer cannot disturb them.
class FMCNoInput : public IInputProcessor
{
public:
	virtual void Tick(const float, FSlateApplication&, TSharedRef<ICursor>) override {}
	virtual bool HandleKeyDownEvent(FSlateApplication&, const FKeyEvent&) override { return !GMCTestMouseEvent; }
	virtual bool HandleKeyUpEvent(FSlateApplication&, const FKeyEvent&) override { return !GMCTestMouseEvent; }
	virtual bool HandleAnalogInputEvent(FSlateApplication&, const FAnalogInputEvent&) override { return !GMCTestMouseEvent; }
	virtual bool HandleMouseMoveEvent(FSlateApplication&, const FPointerEvent&) override { return !GMCTestMouseEvent; }
	virtual bool HandleMouseButtonDownEvent(FSlateApplication&, const FPointerEvent&) override { return !GMCTestMouseEvent; }
	virtual bool HandleMouseButtonUpEvent(FSlateApplication&, const FPointerEvent&) override { return !GMCTestMouseEvent; }
	virtual bool HandleMouseButtonDoubleClickEvent(FSlateApplication&, const FPointerEvent&) override { return !GMCTestMouseEvent; }
	virtual bool HandleMouseWheelOrGestureEvent(FSlateApplication&, const FPointerEvent&, const FPointerEvent*) override { return !GMCTestMouseEvent; }
};

class FMCSecondPress : public IInputProcessor
{
public:
	virtual void Tick(const float, FSlateApplication&, TSharedRef<ICursor>) override {}
	virtual bool HandleMouseButtonDoubleClickEvent(FSlateApplication& App, const FPointerEvent& E) override { App.ProcessMouseButtonDownEvent(nullptr, E); return true; } // the buttons are already marked, the window already has the mouse
};

static void MCWindowMinimum()
{
#if PLATFORM_WINDOWS
	static float Last = 0.0f; const TSharedPtr<SWindow> Win = GEngine && GEngine->GameViewport ? GEngine->GameViewport->GetWindow() : nullptr; if (!Win || !Win->GetNativeWindow()) return;
	const float K = Win->GetDPIScaleFactor(); if (K <= 0.0f || K == Last) return; Last = K; // again on a monitor with another scale
	RECT Edge = { 0, 0, 0, 0 }; if (const HWND H = (HWND)Win->GetNativeWindow()->GetOSWindowHandle()) ::AdjustWindowRectEx(&Edge, ::GetWindowLong(H, GWL_STYLE), false, ::GetWindowLong(H, GWL_EXSTYLE));
	Win->SetSizeLimits(FWindowSizeLimits().SetMinWidth((320 + (Edge.right - Edge.left)) / K).SetMinHeight((240 + (Edge.bottom - Edge.top)) / K));
#endif
}

static double GMcSubsPending = -1.0;

static void MCApplyGraphicsApi()
{
	{
		static int32 Told = -1; const int32 V = FMath::Clamp((int32)GMCOptions.Get(TEXT("glDebugVerbosity")), 0, 3);
		if (V != Told) { const bool bFirst = Told < 0; Told = V; if (GEngine && (V != 1 || !bFirst)) for (const TCHAR* Cat : { TEXT("LogRHI"), TEXT("LogD3D12RHI"), TEXT("LogVulkanRHI") }) GEngine->Exec(nullptr, *FString::Printf(TEXT("Log %s %s"), Cat, V == 0 ? TEXT("Off") : V == 1 ? TEXT("Warning") : V == 2 ? TEXT("Log") : TEXT("Verbose"))); }
	}
	const FString Want = GMCOptions.Get(TEXT("preferredGraphicsBackend")) != 0.0 && GMCOptions.Get(TEXT("preferDXGIPresent")) == 0.0 ? TEXT("vulkan") : TEXT("dx12"); /* Prefer DXGI Present: DirectX shows the picture. Unreal cannot draw with Vulkan and show with DirectX, so then it draws with DirectX as well */ FString Now; if (!GConfig) return;
	GConfig->GetString(TEXT("D3DRHIPreference"), TEXT("PreferredRHI"), Now, GGameUserSettingsIni); if (Now == Want || (Now.IsEmpty() && Want == TEXT("dx12"))) return;
	GConfig->SetString(TEXT("D3DRHIPreference"), TEXT("PreferredRHI"), *Want, GGameUserSettingsIni); GConfig->Flush(false, GGameUserSettingsIni);
	UE_LOG(LogMCUnreal, Log, TEXT("GRAPHICS: %s from the next start on"), *Want);
}

// Everything Minecraft draws is unlit, so the engine's own light, shadows and lens effects cost time and show nothing. Measured on 2026-12-26 with dev/tests/perf1.py: render thread 2.3 -> 1.4 ms,
// graphics card 0.97 -> 0.55 ms, picture unchanged (0.04 of 255). A ray traced preset will have to turn them on again here.
static void MCApplyEngineFeatures()
{
	static bool bDone = false; if (bDone) return; bDone = true;
	if (IConsoleVariable* V = IConsoleManager::Get().FindConsoleVariable(TEXT("r.ScreenPercentage"))) V->Set(100.0f, ECVF_SetByCode); // 0 lets the engine draw fewer pixels in a large window and stretch them: the picture was blurry (seen by the user on 2026-12-26)
	for (const TCHAR* Name : { TEXT("r.DynamicGlobalIlluminationMethod"), TEXT("r.ReflectionMethod"), TEXT("r.Shadow.Virtual.Enable"), TEXT("r.ShadowQuality"), TEXT("r.AmbientOcclusionLevels"), TEXT("r.DistanceFieldAO"), TEXT("r.VolumetricFog"),
		TEXT("r.SkyAtmosphere"), TEXT("r.BloomQuality"), TEXT("r.LensFlareQuality"), TEXT("r.DepthOfFieldQuality"), TEXT("r.MotionBlurQuality"), TEXT("r.SSR.Quality"), TEXT("r.Nanite") })
		if (IConsoleVariable* V = IConsoleManager::Get().FindConsoleVariable(Name)) { if (V->GetInt() != 0) V->Set(0, ECVF_SetByCode); }
}

void MCApplyMcOptions()
{
	MCApplyEngineFeatures(); MCLook_Options(); MCUpscale_Options();
	{ // Potato: the world is drawn with three quarters of the pixels a side (the menus stay sharp), one worker, small stores of the engine. Everything goes back when another preset is chosen
		MCPlain_Hook(); static bool bWas = false; const bool bPotato = MCOptions_Potato() || MCPlain_On(); if (bPotato || bWas) { const auto Var = [](const TCHAR* N, float V) { if (IConsoleVariable* X = IConsoleManager::Get().FindConsoleVariable(N)) X->Set(V, ECVF_SetByCode); }; if (bPotato || !MCLook_On()) Var(TEXT("r.ScreenPercentage"), bPotato ? 75.0f : 100.0f); Var(TEXT("r.Streaming.PoolSize"), bPotato ? 128.0f : 1000.0f); Var(TEXT("r.RenderTargetPoolMin"), bPotato ? 64.0f : 400.0f); Var(TEXT("r.PSO.EvictionTime"), bPotato ? 30.0f : 60.0f); } bWas = bPotato;
	}
	{ // HDR: the engine's own output for such screens, only with the realistic look
		static int32 Now = 0; const FMCOption* Hd = GMCOptions.Find(TEXT("ultraHdr")); const int32 Want = Hd && Hd->Value > 0.0 && MCLook_On() && GRHISupportsHDROutput ? 1 : 0; if (Want != Now && GEngine && GEngine->GetGameUserSettings()) { Now = Want; GEngine->GetGameUserSettings()->EnableHDRDisplayOutput(Want != 0, 1000); UE_LOG(LogMCUnreal, Log, TEXT("HDR: %s"), Want ? TEXT("on") : TEXT("off")); }
	}
	MCApplyGraphicsApi(); GMCMeshJobPoolSetThreads(MCOptions_Potato() ? 1 : (int32)GMCOptions.Get(TEXT("workerThreads")));
	CVarGuiScale.AsVariable()->Set((int32)GMCOptions.Get(TEXT("guiScale")), ECVF_SetByCode);
	if (IConsoleVariable* RD = IConsoleManager::Get().FindConsoleVariable(TEXT("mc.renderdistance")))
		RD->Set((int32)GMCOptions.Get(TEXT("renderDistance")), ECVF_SetByCode);
	if (IConsoleVariable* Subs = IConsoleManager::Get().FindConsoleVariable(TEXT("mc.showSubtitles")))
		Subs->Set(GMCOptions.Get(TEXT("showSubtitles")) != 0.0 ? 1 : 0, ECVF_SetByCode);
	else GMcSubsPending = GMCOptions.Get(TEXT("showSubtitles")); // HUD not painted yet — Tick applies it once the cvar exists
	if (IConsoleVariable* Clouds = IConsoleManager::Get().FindConsoleVariable(TEXT("mc.env.clouds"))) Clouds->Set((int32)GMCOptions.Get(TEXT("renderClouds")), ECVF_SetByCode); // 0 off, 1 fast, 2 fancy
	if (IConsoleVariable* CloudRange = IConsoleManager::Get().FindConsoleVariable(TEXT("mc.env.cloudrange"))) CloudRange->Set((int32)GMCOptions.Get(TEXT("cloudRange")), ECVF_SetByCode);
	const double AoOpt = GMCOptions.Get(TEXT("ao"));
	const double CutoutOpt = GMCOptions.Get(TEXT("cutoutLeaves"));
	const double BlendOpt = GMCOptions.Get(TEXT("biomeBlendRadius"));
	if (IConsoleVariable* AoC = IConsoleManager::Get().FindConsoleVariable(TEXT("mc.render.ao"))) AoC->Set((int32)AoOpt, ECVF_SetByCode);
	if (IConsoleVariable* CutC = IConsoleManager::Get().FindConsoleVariable(TEXT("mc.render.cutoutleaves"))) CutC->Set((int32)CutoutOpt, ECVF_SetByCode);
	if (IConsoleVariable* BlendC = IConsoleManager::Get().FindConsoleVariable(TEXT("mc.render.biomeblendradius"))) BlendC->Set((int32)BlendOpt, ECVF_SetByCode);
	static double GMesherPrev[3] = { -1.0, -1.0, -1.0 }; // -1 = never applied; the BeginPlay call counts as changed but no chunks exist yet
	const bool bMeshOptsChanged = AoOpt != GMesherPrev[0] || CutoutOpt != GMesherPrev[1] || BlendOpt != GMesherPrev[2];
	GMesherPrev[0] = AoOpt; GMesherPrev[1] = CutoutOpt; GMesherPrev[2] = BlendOpt;
	if (bMeshOptsChanged)
	{
		const UMCConnection* OptConn = MCSound_Connection(); // GEngine->GetWorld() is null in the running game
		if (UWorld* OptW = OptConn ? OptConn->GetWorld() : nullptr)
		{
			if (UMCWorldManager* OptWM = OptW->GetSubsystem<UMCWorldManager>())
			{
				OptWM->RemeshAll(); // every chunk, also one that has no mesh at the moment, from the player outwards; far chunks are asked for again
			}
		}
	}
	if (IConsoleVariable* VSync = IConsoleManager::Get().FindConsoleVariable(TEXT("r.VSync")))
		VSync->Set(GMCOptions.Get(TEXT("enableVsync")) != 0.0 ? 1 : 0, ECVF_SetByCode);
	static const bool bMcWinMode = !FParse::Param(FCommandLine::Get(), TEXT("RenderOffscreen")) && !FParse::Param(FCommandLine::Get(), TEXT("mcnoinput"));
	if (bMcWinMode && GEngine && GEngine->GameViewport)
	{
		const bool bFull = GMCOptions.Get(TEXT("fullscreen")) != 0.0;
		const bool bExcl = GMCOptions.Get(TEXT("exclusiveFullscreen")) != 0.0;
		const int32 NewMode = bFull ? (bExcl ? (int32)EWindowMode::Fullscreen : (int32)EWindowMode::WindowedFullscreen) : (int32)EWindowMode::Windowed;
		static int32 GLastWinMode = -1; // -1 = remember the launch mode on the first call so the default option never overrides it
		if (GLastWinMode < 0 && GEngine->GameUserSettings)
		{
			const EWindowMode::Type Cur = GEngine->GameUserSettings->GetFullscreenMode(); // Fullscreen / WindowedFullscreen / Windowed (GameUserSettings.h:76 returns EWindowMode::Type)
			GLastWinMode = Cur == EWindowMode::Fullscreen ? (int32)EWindowMode::Fullscreen : Cur == EWindowMode::WindowedFullscreen ? (int32)EWindowMode::WindowedFullscreen : (int32)EWindowMode::Windowed;
		}
		// SWindow::SetWindowMode on the viewport's window is the live equivalent (same call the engine uses in SWindowTitleBar.cpp:475)
		static FIntVector GLastExclMode = FIntVector::ZeroValue; const FIntVector ExclMode = NewMode == (int32)EWindowMode::Fullscreen ? MCOptions_FullscreenMode() : FIntVector::ZeroValue;
		static FIntPoint GWindowed = FIntPoint::ZeroValue; const TSharedPtr<SWindow> ModeWin = GEngine->GameViewport->GetWindow();
		if (ModeWin && NewMode != GLastWinMode && GLastWinMode == (int32)EWindowMode::Windowed) GWindowed = FVector2D(ModeWin->GetClientSizeInScreen()).IntPoint();
		if (GLastExclMode.X > 0 && NewMode == (int32)EWindowMode::Windowed && GWindowed.X > 0) { GLastWinMode = NewMode; GLastExclMode = ExclMode; FSystemResolution::RequestResolutionChange(GWindowed.X, GWindowed.Y, EWindowMode::Windowed); } // back from a resolution of its own: the window has its old size again
		else if (ExclMode.X > 0 && (NewMode != GLastWinMode || ExclMode != GLastExclMode)) { GLastWinMode = NewMode; GLastExclMode = ExclMode; FSystemResolution::RequestResolutionChange(ExclMode.X, ExclMode.Y, EWindowMode::Fullscreen); }
		else if (NewMode != GLastWinMode || ExclMode != GLastExclMode) { GLastWinMode = NewMode; GLastExclMode = ExclMode; if (auto Win = GEngine->GameViewport->GetWindow()) Win->SetWindowMode((EWindowMode::Type)NewMode); }
	}
	FMCGuiList::MenuBlur = (int32)GMCOptions.Get(TEXT("menuBackgroundBlurriness"));
	MCApplyTextureFiltering();
	static const TCHAR* MCVolNames[] = { TEXT("master"), TEXT("music"), TEXT("record"), TEXT("weather"), TEXT("block"), TEXT("hostile"), TEXT("neutral"), TEXT("player"), TEXT("ambient"), TEXT("voice"), TEXT("ui") };
	for (int32 Vi = 0; Vi < 11; Vi++) FMCSoundEngine::Get().SetOption((EMCSoundSource)Vi, (float)GMCOptions.Get(*FString::Printf(TEXT("soundCategory_%s"), MCVolNames[Vi])));
	GMCHud.Toasts.SetMusicToastDisplayState((int32)GMCOptions.Get(TEXT("musicToast")));
	if (GMCOptions.Get(TEXT("soundCategory_master")) * GMCOptions.Get(TEXT("soundCategory_music")) > 0.0) MCSoundLoops::MusicToastIfNeeded();
}

// Every option is applied when a world is entered, whatever was applied before, and every two seconds what is in use is compared with what the options say (asked for by the user on 2026-12-27).
// A value somebody has set in the console, as the tests do, is left alone.
static void MCOptions_Check(bool bInWorld)
{
	static bool bWas = false; static double Next = 0.0; const double Now = FPlatformTime::Seconds(); const bool bEnter = bInWorld && !bWas; bWas = bInWorld; if (!bInWorld) return;
	if (bEnter) { MCApplyMcOptions(); Next = Now + 2.0; UE_LOG(LogMCUnreal, Log, TEXT("OPTIONS: applied for this world, render distance %d, preset %d"), (int32)GMCOptions.Get(TEXT("renderDistance")), (int32)GMCOptions.Get(TEXT("graphicsPreset"))); return; }
	if (Now < Next) return; Next = Now + 2.0;
	{ static double Trim = 0.0; static bool bLow = false; const bool bPotato = MCOptions_Potato(); if (bPotato != bLow) { bLow = bPotato; Trim = Now + 15.0; } if (bPotato && Trim > 0.0 && Now >= Trim) { Trim = Now + 300.0; const uint64 T0 = FPlatformMemory::GetStats().UsedVirtual; FMemory::Trim(true); UE_LOG(LogMCUnreal, Log, TEXT("POTATO: %lld MB given back"), ((int64)T0 - (int64)FPlatformMemory::GetStats().UsedVirtual) / 1048576); } } // starting takes a lot of memory for a moment, and the engine keeps it
	struct FPair { const TCHAR* Var; const TCHAR* Key; double Mul, Add; IConsoleVariable* C; bool bGivenUp; };
	static FPair Pairs[] = { { TEXT("mc.renderdistance"), TEXT("renderDistance"), 1, 0 }, { TEXT("mc.showSubtitles"), TEXT("showSubtitles"), 1, 0 },
		{ TEXT("mc.env.clouds"), TEXT("renderClouds"), 1, 0 }, { TEXT("mc.env.cloudrange"), TEXT("cloudRange"), 1, 0 }, { TEXT("mc.render.ao"), TEXT("ao"), 1, 0 }, { TEXT("mc.render.cutoutleaves"), TEXT("cutoutLeaves"), 1, 0 }, { TEXT("mc.render.biomeblendradius"), TEXT("biomeBlendRadius"), 1, 0 } };
	FString Wrong;
	for (FPair& P : Pairs)
	{
		if (!P.C) P.C = IConsoleManager::Get().FindConsoleVariable(P.Var); if (!P.C || P.bGivenUp || (P.C->GetFlags() & ECVF_SetByMask) > ECVF_SetByCode) continue;
		const double Want = GMCOptions.Get(P.Key) * P.Mul + P.Add; if (FMath::Abs(P.C->GetFloat() - Want) < 0.01) continue;
		Wrong += FString::Printf(TEXT(" %s %g instead of %g"), P.Var, P.C->GetFloat(), Want); P.bGivenUp = true; // once: what cannot be put right must not be tried for ever
	}
	if (!Wrong.IsEmpty()) { UE_LOG(LogMCUnreal, Warning, TEXT("OPTIONS: in use was%s: applied again"), *Wrong); MCApplyMcOptions(); }
}

#if PLATFORM_WINDOWS
static bool MCWindowIconified()
{
	bool bIcon = false;
	EnumWindows([](HWND W, LPARAM Param) -> BOOL // captureless: the out-flag rides in Param
	{
		DWORD Pid = 0;
		GetWindowThreadProcessId(W, &Pid);
		if (Pid == GetCurrentProcessId() && IsWindowVisible(W) && IsIconic(W)) { *(bool*)Param = true; return 0; } // IsIconic = Win32 name (winuser.h); UE's HideWindowsPlatformTypes undefines TRUE/FALSE, so plain 0/1 for the BOOL returns
		return 1;
	}, (LPARAM)&bIcon);
	return bIcon;
}
static double MCAfkIdleMs()
{
	LASTINPUTINFO Lii = {};
	Lii.cbSize = sizeof(Lii);
	return GetLastInputInfo(&Lii) ? (double)(GetTickCount64() - Lii.dwTime) : 0.0;
}
#else
static bool MCWindowIconified() { return false; }
static double MCAfkIdleMs() { return 0.0; }
#endif
static void MCTickFramerateLimit(bool bInLevel) // t.MaxFPS from the option; less when nobody looks, and 60 in the menus
{
	enum { AfkToo = 1, Free = 260 }; static IConsoleVariable* const Var = IConsoleManager::Get().FindConsoleVariable(TEXT("t.MaxFPS")); static const bool bTest = FParse::Param(FCommandLine::Get(), TEXT("mcnoinput")); static int32 Cap = 0, Mine = -1; if (!Var) return; int32 Limit = (int32)GMCOptions.Get(TEXT("maxFps")); const double Idle = bTest || GMCOptions.Get(TEXT("inactivityFpsLimit")) != AfkToo ? 0 : MCAfkIdleMs() / 60000; bool bRests = true;
	if ((!bTest && MCWindowIconified()) || Idle > 10) Limit = 10; else if (Idle > 1) Limit = FMath::Min(Limit, 30); else { bRests = false; if (!bInLevel) Limit = 60; } const int32 Now = Var->GetInt(); // a test keeps the limit that it was started with
	if (bTest) { if (Now != Mine) Cap = Now; } else if (UGameUserSettings* U = GEngine ? GEngine->GameUserSettings.Get() : nullptr; U && U->GetFrameRateLimit() != 0) U->SetFrameRateLimit(0); const bool bFree = Limit >= Free; const int32 Shown = MCUpscale_FitTo(bFree || bRests ? 0 : Limit); // Shown: pictures for each one that is really drawn
	const int32 Want = bFree ? FMath::Max(Cap, 0) : Cap > 0 ? FMath::Min(Cap, Limit * Shown) : Limit * Shown; if (Want != Now) Var->SetWithCurrentPriority(Want); Mine = Var->GetInt();
}

static void MCUpdateWindowTitle(bool bConnected)
{
	if (!GEngine || !GEngine->GameViewport) return;
	TSharedPtr<SWindow> Win = GEngine->GameViewport->GetWindow(); // GameViewportClient.h:369
	if (!Win) return;
	FString Title = MCUNREAL_WINDOW_TITLE MC_VERSION_NAME;
	if (bConnected)
	{
		Title += TEXT(" - ");
		const bool bOwn = GMCConnectHost == TEXT("127.0.0.1") && GMCConnectPort == MCOwnWorldPort(); // singleplayerServer != null
		Title += MCLang(bOwn && !GMCLanShare.bIsOpen ? TEXT("title.singleplayer") : !bOwn && MCRealms_InRealm() ? TEXT("title.multiplayer.realms") : !bOwn && !GMCMenuJoinedLan ? TEXT("title.multiplayer.other") : TEXT("title.multiplayer.lan"));
	}
	static FString MCLastWindowTitle;
	if (Title != MCLastWindowTitle) { MCLastWindowTitle = Title; Win->SetTitle(FText::FromString(Title)); }
}

#if PLATFORM_WINDOWS
static bool GMCMouseAway = false;
static bool MCWindowFocused()
{
	if (!GEngine || !GEngine->GameViewport) return true;
	TSharedPtr<SWindow> Win = GEngine->GameViewport->GetWindow();
	if (!Win || !Win->GetNativeWindow()) return true; // no window (offscreen) — nothing to lose focus from
	const HWND HWnd = (HWND)Win->GetNativeWindow()->GetOSWindowHandle(); // SWindow.h:587, GenericWindow.h:188 (FWindowsWindow returns the HWnd, WindowsWindow.h:133)
	return !HWnd || GetForegroundWindow() == HWnd;
}
#else
static bool MCWindowFocused() { return true; }
#endif
static void MCPauseCancelUsingItem(UMCConnection* Conn)
{
	if (!Conn || !Conn->IsInPlay() || !GMCHand.bUsing) return;
	GMCHand.StopUse();
	Conn->SendPlayerAction(7, 0, 0, 0, MC264::DIR_DOWN, 0);
}
bool GMCPauseSilent = false; // FMCGameScreens::Draw shows its title
static void MCPauseIfInactive()
{
	static const bool bMcPauseGate = !FParse::Param(FCommandLine::Get(), TEXT("mcnoinput")) && !FParse::Param(FCommandLine::Get(), TEXT("RenderOffscreen"));
	if (!bMcPauseGate) return;
	static double MCLastActiveTime = 0.0;
	const double NowMs = FPlatformTime::Seconds() * 1000;
	if (!MCWindowFocused() && GMCOptions.Get(TEXT("pauseOnLostFocus")) != 0.0)
	{
		if (NowMs - MCLastActiveTime > 500.0)
		{
			if (GMCBootState == EMCBootState::Playing && GMCGameScreens.Kind == FMCGameScreens::EKind::None && !GMCPauseSilent && !GMCChatOpen && !GMCDeathOpen && GMCScr.Kind == MC_SCR_CLOSED && !GMCHud.Book.bOpen && !GMCHud.Sign.bOpen && !GMCHud.bAdvOpen) // any open screen stays the only one: the chat is one too. Together with the menu it took all its clicks (seen by the user on 2026-12-26)
				GMCGameScreens.Open(FMCGameScreens::EKind::Pause);
			if (const AMCUnrealPlayerController* PC = GMCConnectPC.Get()) MCPauseCancelUsingItem(PC->Connection);
		}
	}
	else MCLastActiveTime = NowMs;
}

bool GMCTgSneakDown = false, GMCTgSneakReleasedByScreen = false, GMCTgSprintDown = false, GMCTgSprintReleasedByScreen = false;
void MCMCReleaseAllToggleKeys();
void MCMCResetToggleKeys();

void AMCUnrealPlayerController::OnPossess(APawn* InPawn)
{
	Super::OnPossess(InPawn);
	if (ACharacter* Char = Cast<ACharacter>(InPawn)) if (UCharacterMovementComponent* MC = Char->GetCharacterMovement()) { MC->GravityScale = 0.0f; MC->DefaultLandMovementMode = MOVE_Flying; MC->SetMovementMode(MOVE_Flying); }
}

void AMCUnrealPlayerController::BeginPlay()
{ MC_MEM("Player");
	static const bool bNoInput = [] { const bool b = FParse::Param(FCommandLine::Get(), TEXT("mcnoinput")) && FSlateApplication::Get().RegisterInputPreProcessor(MakeShared<FMCNoInput>(), 0); return b; }();
	// No messages of the engine over the picture while somebody plays (asked for by the user on 2026-12-27). The tests show them: that is how they are found.
	static const bool bQuiet = [] { const bool b = !FParse::Param(FCommandLine::Get(), TEXT("mcnoinput")) && GEngine; if (b) GEngine->Exec(nullptr, TEXT("DisableAllScreenMessages")); return b; }(); (void)bQuiet;
#if MC_PUBLIC // nobody but the player gives orders here: no console, no debug keys, no messages of the engine
	static const bool bShut = [] { UInputSettings* S = GetMutableDefault<UInputSettings>(); S->ConsoleKeys.Empty(); S->bShowConsoleOnFourFingerTap = false; if (GEngine) { GEngine->bEnableOnScreenDebugMessages = GEngine->bEnableOnScreenDebugMessagesDisplay = false; if (GEngine->GameViewport) GEngine->GameViewport->ViewportConsole = nullptr; } GAreScreenMessagesEnabled = false; return true; }(); (void)bShut; if (PlayerInput) PlayerInput->DebugExecBindings.Empty();
#endif
	static const bool bSecondPress = FSlateApplication::IsInitialized() && FSlateApplication::Get().RegisterInputPreProcessor(MakeShared<FMCSecondPress>()); (void)bSecondPress;
	if (FSlateApplication::IsInitialized()) FSlateApplication::Get().SetNavigationConfig(MakeShared<FNullNavigationConfig>()); // Tab, arrows and Enter belong to the game: Unreal took Tab (the player list) to go to the next widget, the window lost the keys and the player stood still. Our screens move their focus themselves
	Super::BeginPlay();
	GMCOptions.Load(FPaths::ProjectSavedDir() / TEXT("options.txt"));
	if (IConsoleVariable* AA = IConsoleManager::Get().FindConsoleVariable(TEXT("r.AntiAliasingMethod"))) if (!MCLook_On()) AA->Set(0, ECVF_SetByCode); // the Java client draws without antialiasing. Not with the realistic look: started with it, the game had no smoothing, no upscaler and no DLSS until the preset was changed once (2026-12-27)
	MCApplyMcOptions();
	{ static bool bOnce = false; if (!bOnce) { bOnce = true; if (GMCOptions.Get(TEXT("highContrast")) > 0.0) MCPacks_Want(TEXT("high_contrast"), true); MCLang_Select(GMCOptions.Strings.FindRef(TEXT("lang"))); if (MCPacks_Selected().Num() || MCLang_Code() != TEXT("en_us")) MCPacks_LoadNow(); } } // LanguageManager + the first resource load

	// One MC connection per game — the engine may spawn extra controllers; only the first connects.
	static TWeakObjectPtr<AMCUnrealPlayerController> GConnectedPC;
	if (GConnectedPC.Get() != nullptr && GConnectedPC.Get() != this)
	{
		UE_LOG(LogMCUnreal, Verbose, TEXT("PC %s skipping connect — %s already owns the connection"), *GetName(), *GConnectedPC->GetName());
		return;
	}
	GConnectedPC = this;
	GMCConnectPC = this;

	Connection = NewObject<UMCConnection>(this);
	Connection->OnJoinedGame.AddDynamic(this, &AMCUnrealPlayerController::HandleJoinedGame);
	Connection->OnTeleport.AddDynamic(this, &AMCUnrealPlayerController::HandleTeleport);

	// Wire chunk events into the world manager subsystem.
	UMCWorldManager* WorldManager = GetWorld() ? GetWorld()->GetSubsystem<UMCWorldManager>() : nullptr;
	if (WorldManager)
	{
		TWeakObjectPtr<UMCWorldManager> WeakWM(WorldManager); WorldManager->ShareChunks();
		Connection->OnChunkReceived = FMCOnChunkReceived::CreateLambda([WeakWM](FMCChunk&& Chunk)
		{
			if (UMCWorldManager* WM = WeakWM.Get()) WM->AddChunk(MoveTemp(Chunk));
		});
		Connection->OnFarChunk = FMCOnFarChunk::CreateLambda([WeakWM](FMCChunk&& Chunk) { if (UMCWorldManager* WM = WeakWM.Get()) WM->AddFarChunk(MoveTemp(Chunk)); });
		Connection->OnLevelDropped = FMCOnLevelDropped::CreateLambda([WeakWM] { if (UMCWorldManager* WM = WeakWM.Get()) WM->FarReset(); });
		Connection->OnChunkForgotten = FMCOnChunkForgotten::CreateLambda([WeakWM](int32 CX, int32 CZ)
		{
			if (UMCWorldManager* WM = WeakWM.Get()) WM->ForgetChunk(CX, CZ);
		});
		Connection->OnBlockUpdated = FMCOnBlockUpdated::CreateLambda([WeakWM](int32 X, int32 Y, int32 Z, uint32 StateId)
		{
			if (UMCWorldManager* WM = WeakWM.Get()) WM->SetBlockState(X, Y, Z, StateId);
		});
		Connection->OnLightUpdated = FMCOnLightUpdated::CreateLambda([WeakWM](int32 CX, int32 CZ, const TArray<FMCSectionLight>& Sky, const TArray<FMCSectionLight>& Block)
		{
			if (UMCWorldManager* WM = WeakWM.Get()) WM->ApplyLightUpdate(CX, CZ, Sky, Block);
		});
	}
	else
	{
		UE_LOG(LogMCUnreal, Warning, TEXT("No MCWorldManager subsystem — chunks will not render"));
	}

	// P4: wire entity events into per-eid AMCEntityActors. Poses are driven from the store each
	// 20Hz tick (TickEntities); position/teleport/head-rot delegates only need the store update
	// (done in MCConnection dispatch), so they stay no-ops here.
	TWeakObjectPtr<AMCUnrealPlayerController> WeakSelfEnt(this);
	Connection->OnEntitySpawn.AddLambda([WeakSelfEnt](const FMCEntityRecord& E)
	{
		if (AMCUnrealPlayerController* Self = WeakSelfEnt.Get()) Self->SpawnEntityActor(E);
	});
	Connection->OnEntityPosition = FMCOnEntityPosition::CreateLambda([WeakSelfEnt](int32 Eid, const FVector& Pos, float HeadYaw)
	{
		// Store already updated in dispatch; TickEntities pushes the interpolated pose to the actor.
	});
	Connection->OnEntityTeleport = FMCOnEntityTeleport::CreateLambda([WeakSelfEnt](const FMCEntityRecord& E)
	{
		// Store already updated (snap or interpolation start); TickEntities covers it at 20Hz.
	});
	Connection->OnEntityRemove = FMCOnEntityRemove::CreateLambda([WeakSelfEnt](int32 Eid)
	{
		if (AMCUnrealPlayerController* Self = WeakSelfEnt.Get()) Self->RemoveEntityActor(Eid);
	});
	Connection->OnEntityData = FMCOnEntityData::CreateLambda([WeakSelfEnt](int32 Eid, const TMap<int32, FMCMetaValue>& Meta)
	{
		// E3 fallback for animated poses (zombie arms etc.): dump parsed metadata when debug is on.
		if (AMCUnrealPlayerController* Self = WeakSelfEnt.Get())
		{
			if (Self->Connection && Self->Connection->EntityStore.bDebugLog)
			{
				for (const TPair<int32, FMCMetaValue>& KV : Meta)
				{
					UE_LOG(LogMCUnreal, Log, TEXT("ENT META eid=%d key=%d ser=%d int=%d long=%lld str='%s'"),
						Eid, KV.Key, KV.Value.SerializerId, KV.Value.IntVal, KV.Value.LongVal, *KV.Value.Str);
				}
			}
		}
	});
	Connection->OnEntityHeadRot = FMCOnEntityHeadRot::CreateLambda([WeakSelfEnt](int32 Eid, float TargetHeadYaw)
	{
		// Store already lerping (LerpHeadTo, steps=3); TickEntities pushes HeadYaw to the actor.
	});

	TWeakObjectPtr<AMCUnrealPlayerController> WeakSelfHud(this);
	GetWorldTimerManager().SetTimerForNextTick(TFunction<void()>(
		[WeakSelfHud]() { MCTryCreateHudWidget(WeakSelfHud, 0); }));

	TWeakObjectPtr<AMCUnrealPlayerController> WeakSelfScr(this);
	GetWorldTimerManager().SetTimerForNextTick(TFunction<void()>(
		[WeakSelfScr]() { MCTryCreateScreenWidget(WeakSelfScr, 0); }));

	GMCMenuConnection = Connection;
	TWeakObjectPtr<AMCUnrealPlayerController> WeakSelfMenu(this);
	GetWorldTimerManager().SetTimerForNextTick(TFunction<void()>(
		[WeakSelfMenu]() { MCOwner_Ask(); MCWaitForOwner(WeakSelfMenu); }));

	const FString Host = CVarMCConnectHost.GetValueOnGameThread();
	// Module CVars miss command-line overrides (registered after CVar init) and miss [ConsoleVariables]
	// ini application for the same reason — parse both sources directly.
	FString HostOverride = Host, PortOverride = CVarMCConnectPort.GetValueOnGameThread();
	if (FParse::Value(FCommandLine::Get(), TEXT("mc.connect.host="), HostOverride)) { }
	if (FParse::Value(FCommandLine::Get(), TEXT("mc.connect.port="), PortOverride)) { }
	FString IniVal;
	bool bIniOverride = false;
	if (GConfig && GConfig->GetString(TEXT("ConsoleVariables"), TEXT("mc.connect.host"), IniVal, GEngineIni) && !IniVal.IsEmpty()) { HostOverride = IniVal; bIniOverride = true; }
	if (GConfig && GConfig->GetString(TEXT("ConsoleVariables"), TEXT("mc.connect.port"), IniVal, GEngineIni) && !IniVal.IsEmpty()) { PortOverride = IniVal; bIniOverride = true; }
	// GConfig [ConsoleVariables] lookup proved unreliable here — parse Saved/Config/Windows/Engine.ini raw.
	{
		FString EngineIni;
		FFileHelper::LoadFileToString(EngineIni, *(FString(FPaths::ProjectSavedDir()) / TEXT("Config/Windows/Engine.ini")));
		TArray<FString> Lines;
		EngineIni.ParseIntoArrayWS(Lines, TEXT("\n"));
		for (FString Line : Lines)
		{
			Line.TrimStartAndEndInline();
			if (Line.StartsWith(TEXT("mc.connect.host="))) { HostOverride = Line.RightChop(16).TrimStartAndEnd(); bIniOverride = true; }
			else if (Line.StartsWith(TEXT("mc.connect.port="))) { PortOverride = Line.RightChop(16).TrimStartAndEnd(); bIniOverride = true; }
		}
	}
	const bool bCmdlineOverride = FParse::Value(FCommandLine::Get(), TEXT("mc.connect.host="), HostOverride) ||
		FParse::Value(FCommandLine::Get(), TEXT("mc.connect.port="), PortOverride);
	FString UserOverride;
	if (FParse::Value(FCommandLine::Get(), TEXT("-mc.username="), UserOverride) && !UserOverride.IsEmpty())
	{
		if (MCOwner_NameIsFree()) CVarMCUsername.AsVariable()->Set(*UserOverride, ECVF_SetByConsole);
		UE_LOG(LogMCUnreal, Log, TEXT("mc.username cmdline override: '%s'"), *UserOverride);
	}
	const bool bAutoJoin = CVarMCNetAutoJoin.GetValueOnGameThread() != 0 || bCmdlineOverride || bIniOverride;
	UE_LOG(LogMCUnreal, Log, TEXT("connect params: cvar='%s' resolved='%s:%s' autojoin=%d"),
		*CVarMCConnectPort.GetValueOnGameThread(), *HostOverride, *PortOverride, bAutoJoin ? 1 : 0);
	if (!HostOverride.IsEmpty() && bAutoJoin)
	{
		UE_LOG(LogMCUnreal, Log, TEXT("PC %s connecting to %s:%s as %s"), *GetName(), *HostOverride, *PortOverride, *CVarMCUsername.GetValueOnGameThread());
		ConnectToMinecraftServer(HostOverride, FCString::Atoi(*PortOverride), CVarMCUsername.GetValueOnGameThread());
	}

}

static bool GMCPaused = false;
bool MCGamePaused() { return GMCPaused; }

static void MCUPC_PortalClosesScreens(UMCConnection* C)
{
	if (GMCScr.Kind != MC_SCR_CLOSED) MCScreen_Close(true, C); // closeContainer
	GMCHud.Book.Close();

	if (GMCHud.Sign.bOpen) GMCHud.Sign.Close();
	GMCGameScreens.bAdvFromPause = false; GMCHud.CloseAdvancements();
	using EKind = FMCGameScreens::EKind; const EKind K = GMCGameScreens.Kind;
	if (K == EKind::None || K == EKind::Win || K == EKind::InBed) return;
	if (K == EKind::Options) { GMCOptions.Save(FPaths::ProjectSavedDir() / TEXT("options.txt")); MCApplyMcOptions(); }
	GMCGameScreens.Close();
}

static bool MCPausingScreen()
{
	if (GMCPauseSilent) return true;
	if (GMCHud.bAdvOpen || (GMCHud.Book.bOpen && !GMCHud.Book.OnLectern())) return true; // the sign screen does not pause
	switch (GMCGameScreens.Kind)
	{
	case FMCGameScreens::EKind::None: case FMCGameScreens::EKind::InBed: case FMCGameScreens::EKind::Waiting: case FMCGameScreens::EKind::LevelLoading: case FMCGameScreens::EKind::Connect: return false;
	case FMCGameScreens::EKind::Dialog: return GMCGameScreens.Dialog.Data.bPause;
	case FMCGameScreens::EKind::Win: return GMCGameScreens.Win.IsPauseScreen();
	default: return true;
	}
}

static bool MCUpdatePause(bool bInPlay)
{
	static bool bFrozeServer = false; static std::atomic<bool> bWanted{ false }, bBusy{ false }, bTick{ false };
	const bool bOwn = bInPlay && GMCServerPacks.ServerKey == MCOwnWorldKey(); // hasSingleplayerServer
	if (!MCOwnServer::IsPaper())
	{
		const bool bPause = bOwn && !GMCLanShare.bIsOpen && MCPausingScreen();
		{ // the way into an own world: nothing may hurt whoever is not there yet. While the land is still coming in the world only stands still (a paused server sends no chunks), during the fall it is paused
			static bool bStill = false; const bool bAlone = bOwn && !GMCLanShare.bIsOpen; if (!bOwn) bStill = false; const bool bWait = bAlone && MCEnter_Waits(); if (bWait && !bStill && GMC264TickRateManager.RunsNormally() && MCOwnServer::Say(TEXT("tick freeze"))) bStill = true; else if (!bWait && bStill && MCOwnServer::Say(TEXT("tick unfreeze"))) bStill = false;
			MCOwnServer::Frame(bOwn, bPause || (bAlone && MCEnter_Falls()));
		}
		 if (bPause == GMCPaused) return bPause;
		GMCPaused = bPause; FMCSoundEngine::Get().SetPaused(bPause); UE_LOG(LogMCUnreal, Log, TEXT("PAUSE %s"), bPause ? TEXT("on") : TEXT("off")); return bPause;
	}
	const FString Marker = FPaths::ProjectSavedDir() / TEXT("own_world_paused");
	auto Send = [Marker](bool bPause, bool bWithTick) // the console call waits for its answer: never on the game thread; the last wish wins
	{
		bWanted = bPause; bTick = bWithTick; if (!bPause) MCServerSleep::Want(false); if (bBusy.exchange(true)) return;
		Async(EAsyncExecution::Thread, [Port = MCOwnWorldPort() + 1, Marker]
		{
			for (;;)
			{
				const bool bNow = bWanted; FString Answer;
				if (bTick)
				{
					if (bNow) FFileHelper::SaveStringToFile(TEXT("1"), *Marker);
					Answer = MCLocalConsole(Port, "test", bNow ? "tick freeze" : "tick unfreeze");
					if (!bNow) IFileManager::Get().Delete(*Marker, false, true, true);
				}
				if (bNow) { Answer += MCLocalConsole(Port, "test", "save-all"); if (bWanted) MCServerSleep::Want(true); if (!bWanted) MCServerSleep::Want(false); } // "Saving and pausing game..."
				UE_LOG(LogMCUnreal, Log, TEXT("PAUSE %s: %s"), bNow ? TEXT("on") : TEXT("off"), *Answer);
				bBusy = false; if (bWanted == bNow || bBusy.exchange(true)) return;
			}
		});
	};
	static bool bWasOwn = false; // the program ended while paused last time: the server program may still stand still
	if (bOwn && !bWasOwn && IFileManager::Get().FileExists(*Marker)) Send(false, true);
	bWasOwn = bOwn;

	const bool bNow = bOwn && !GMCLanShare.bIsOpen && MCPausingScreen();
	if (bNow == GMCPaused) return bNow;
	GMCPaused = bNow; FMCSoundEngine::Get().SetPaused(bNow);
	if (bNow) { bFrozeServer = !GMC264TickRateManager.bFrozen; Send(true, bFrozeServer); }
	else { Send(false, bFrozeServer); bFrozeServer = false; }
	return bNow;
}

float GMCTickPartial = 0.0f;

void AMCUnrealPlayerController::Tick(float DeltaSeconds)
{ MC_MEM("Player");
	Super::Tick(DeltaSeconds);
	{
		const bool bPie = GMCF3Open && GMCChartProfilerOn; MCProfiler_Frame(bPie); static const FKey PieKeys[10] = { EKeys::Zero, EKeys::One, EKeys::Two, EKeys::Three, EKeys::Four, EKeys::Five, EKeys::Six, EKeys::Seven, EKeys::Eight, EKeys::Nine };
		if (bPie && !IsInputKeyDown(MCBoundKey(TEXT("key.debug.modifier")))) for (int32 i = 0; i < 10; ++i) if (WasInputKeyJustPressed(PieKeys[i])) MCProfiler_Key(i);
	}
	{ FMCZone Zs(TEXT("start"));
	MCTickFramerateLimit(Connection && Connection->IsInPlay());
	MCOptions_Check(Connection && Connection->IsInPlay());
	MCUpdateWindowTitle(Connection && Connection->IsInPlay());
	MCRegionalNotices_Tick(); MCPrepareShaders_Tick(this, Connection && Connection->IsInPlay());
	MCPauseIfInactive();
	MCRebuildKeyBindings();
	}
	if (Connection)
	{
		FMCZone Z(TEXT("scheduledPacketProcessing")); Connection->TickConnection();
	}
	// 20Hz MC game tick: movement sim + position packets + block interaction FSM.
	if (Connection && Connection->IsInPlay())
	{
		const bool bPaused = MCUpdatePause(true); MCServerSleep::Frame([this] { Connection->SendPausePing(); });
		if (bPaused)
		{
			MenuSoundAccum = FMath::Min(MenuSoundAccum + DeltaSeconds, 0.2);
			for (; MenuSoundAccum >= 0.05; MenuSoundAccum -= 0.05) { MCSoundLoops::TickMusic(true); FMCSoundEngine::Get().TickPaused(); if (GMCBootState == EMCBootState::Playing) { GMCHud.bPaused = true; GMCHud.Tick(*Connection, GetWorld()->GetSubsystem<UMCWorldManager>()); } }
		}
		else McTickAccum += DeltaSeconds;
		int32 Guard = 0;
		while (McTickAccum >= 0.05 && Guard++ < 10)
		{
			McTickAccum -= 0.05; FMCZone Zt(TEXT("tick"));
			{ FMCZone Z(TEXT("level")); TickMcGame(); }
			// With its own clock in the HUD widget hurtTime went down in the middle between two partial ticks: hurtTime - partialTicks jumped back and forth 20 times a second, and the picture shook instead of tilting.
			if (GMCBootState == EMCBootState::Playing) { FMCZone Z(TEXT("gui")); GMCHud.bPaused = false; GMCHud.Tick(*Connection, GetWorld()->GetSubsystem<UMCWorldManager>()); }
			{ FMCZone Z(TEXT("sound")); MCSoundManager::Tick(Connection, true); }
			MCEntityTrails::OwnTick(*Connection);
			if (GMC264TickRateManager.RunsNormally())
			{
				{ FMCZone Z(TEXT("animateTick")); MCAmbientParticles::Tick(*Connection, GetWorld()->GetSubsystem<UMCWorldManager>()); }
				{ FMCZone Z(TEXT("particles")); MCParticles::Tick(GetWorld(), Connection); }
			}
		}
		if (McTickAccum > 0.5) McTickAccum = 0.5;
		GMCTickPartial = (float)FMath::Clamp(McTickAccum / 0.05, 0.0, 1.0);
		FMCZone Zf(TEXT("frame"));
		{ FMCZone Z(TEXT("update")); UpdateMcView(); }
		const float PtLive = (float)FMath::Clamp(McTickAccum / 0.05, 0.0, 1.0);
		const float Pt = GMC264TickRateManager.RunsNormally() ? PtLive : 1.0f; FMCEnvironment::Get().PartialTick = Pt;
		if (const UMCWorldManager* Hw = GetWorld()->GetSubsystem<UMCWorldManager>()) { FMCZone Z(TEXT("hidden")); MCHidden::Frame(*Connection, *Hw, MCView_CullFrustum(this).Eye); }
		{ FMCZone Z(TEXT("entities")); for (auto& E : EntityActors) if (E.Value && !MCEnter_Empty()) { MCGpuModels::Who((uint64)(uint32)E.Key + 1); const FMCEntityRecord* Fz = Connection->EntityStore.Find(E.Key); E.Value->DrawFrame(Fz && Connection->EntityStore.IsEntityFrozen(*Fz) ? 1.0f : PtLive); }
		MCGpuModels::Who(0); MCOutline_Frame(this); }
		{ FMCZone Z(TEXT("blockEntities")); AMCChunkActor::DrawAllSpecials(GetWorld(), Pt); }
		FMCZone Zp(TEXT("extract"));
		{ FMCZone Z(TEXT("MCBlockFxDraw")); MCBlockFx::Draw(GetWorld(), Pt); } { FMCZone Z(TEXT("MCChunkBorders_Draw")); MCChunkBorders_Draw(GetWorld()); } { FMCZone Z(TEXT("MCDebugOverlays_Draw")); MCDebugOverlays_Draw(GetWorld()); } { FMCZone Z(TEXT("MCParticlesDraw")); MCParticles::Draw(GetWorld(), Pt); } { FMCZone Z(TEXT("MCBorderWall_Update")); MCBorderWall_Update(GetWorld(), Pt); }
		MCPlain_Tick(GetWorld()); { FMCZone Z(TEXT("glint")); MCItemModels::TickGlint(); } MCGpuModels::Submit(GetWorld()); // mobs, items, particles: all handed over
	}
	else // the menu has music too
	{
		MCUpdatePause(false); MCServerSleep::Frame([] {});
		MenuSoundAccum = FMath::Min(MenuSoundAccum + DeltaSeconds, 0.2);
		for (; MenuSoundAccum >= 0.05; MenuSoundAccum -= 0.05) MCSoundManager::Tick(Connection, false);
	}

	FMCZone Zrest(TEXT("rest"));
	const bool bScreenOpen = GMCScr.Kind != MC_SCR_CLOSED;
	{
		static int32 MCMousePrevKind = -1, MCMousePrevId = -1;
		if (GMCScr.Kind != MCMousePrevKind || GMCScr.ContainerId != MCMousePrevId)
		{
			GMCScr.bQuickCrafting = GMCScr.bDoubleClicked = false; GMCScr.QuickCraftSlots.Reset(); GMCScr.LastClickSlot = -1; GMCScr.bSkipNextRelease = true;
			GMCScr.Creative.bQuickCrafting = GMCScr.Creative.bScrolling = GMCScr.Creative.bDoubleClick = false; GMCScr.Creative.QuickCraftSlots.Reset(); GMCScr.Creative.LastClickSlot = -1; GMCScr.Creative.bSkipNextRelease = true;
		}
		MCMousePrevKind = GMCScr.Kind; MCMousePrevId = GMCScr.ContainerId;
	}
	{
		if (bScreenOpen)
		{
			// UGameViewportClient::GetMousePosition (GameViewportClient.cpp:1096-1104) reads
			// FViewport::GetMousePos — window-relative px, the space the widget's S/DPF math expects.
			FVector2D MousePos;
			if (MCGui_MousePx(MousePos))
			{
				GMCScr.MouseWinX = MousePos.X;
				GMCScr.MouseWinY = MousePos.Y;
				GMCScr.bMouseValid = true;
			}
		}

		// One-shot cvar harness (consume-on-change, same pattern as mc.test.tp).
		if (const float HX = CVarInvCursorX.GetValueOnGameThread(), HY = CVarInvCursorY.GetValueOnGameThread(); HX >= 0.f && HY >= 0.f) // hover without a click
		{
			GMCScr.bCursorGuiOverride = true; GMCScr.CursorGuiX = HX; GMCScr.CursorGuiY = HY;
		}
	}

	{
		const bool bMenuState = GMCBootState == EMCBootState::Menu || GMCBootState == EMCBootState::ServerStarting;
		const bool bEditing = GMCBootState == EMCBootState::Playing && MCChatTakesInput();
		const bool bDeath = GMCDeathOpen && GMCBootState == EMCBootState::Playing;
		if (GMCBootState != EMCBootState::Playing) GMCPauseSilent = false; // the world is gone, so is its pause
		const bool bUICapture = bMenuState || bEditing || bScreenOpen || bDeath || GMCHud.Book.bOpen || GMCHud.Sign.bOpen || GMCHud.bAdvOpen
			|| GMCGameScreens.Kind != FMCGameScreens::EKind::None || GMCGameScreens.bDisconnected || GMCPauseSilent;
		SetShowMouseCursor(bUICapture || GMCMouseAway);
		static bool bMcFreePrev = false; static const bool bMcGrab = !FParse::Param(FCommandLine::Get(), TEXT("mcnoinput")) && !FParse::Param(FCommandLine::Get(), TEXT("RenderOffscreen"));
		if (bUICapture != bMcFreePrev && (bUICapture || !GMCMouseAway) && FSlateApplication::IsInitialized() && (!bMcGrab || FSlateApplication::Get().IsActive()))
		{
			bMcFreePrev = bUICapture; ULocalPlayer* const LP = Cast<ULocalPlayer>(Player);
			if (!bMcGrab) { if (!bUICapture) FSlateApplication::Get().SetAllUserFocusToGameViewport(); }
			else if (!bUICapture) SetInputMode(FInputModeGameOnly().SetConsumeCaptureMouseDown(false));
			else if (int32 Vw = 0, Vh = 0; LP && GMCBootState == EMCBootState::Playing) { GetViewportSize(Vw, Vh); if (Vw > 0 && Vh > 0) SetMouseLocation(Vw / 2, Vh / 2); }
		}
		MCMouseWatch(bUICapture);
		// The viewport takes the mouse at the start and whenever the window becomes active, also over a screen. With a button down it lets go by itself when that comes up.
		if (const TSharedPtr<SViewport> View = bMcGrab && bUICapture && GEngine && GEngine->GameViewport ? GEngine->GameViewport->GetGameViewportWidget() : nullptr; View && View->HasMouseCapture() && FSlateApplication::Get().GetPressedMouseButtons().Num() == 0)
			if (ULocalPlayer* const LP = Cast<ULocalPlayer>(Player)) LP->GetSlateOperations().ReleaseMouseCapture().ReleaseMouseLock();
		MCWindowMinimum();
		// the engine COUNTS these calls: only call on a change, else the input stays dead after closing for as long as the screen was open
		const bool bHeld = bUICapture || MCEnter_Locks(); // on the way into a world and out of it one neither walks nor looks round
		if (IsMoveInputIgnored() != bHeld) SetIgnoreMoveInput(bHeld);
		if (IsLookInputIgnored() != bHeld) SetIgnoreLookInput(bHeld);

		static bool bMcScreenPrev = false;
		if (bUICapture && !bMcScreenPrev) MCMCReleaseAllToggleKeys();
		else if (!bUICapture && bMcScreenPrev && Connection && Connection->IsInPlay())
		{
			if (GMCTgSneakReleasedByScreen) { GMCTgSneakReleasedByScreen = false; if (GMCOptions.Get(TEXT("toggleCrouch")) != 0.0) GMCTgSneakDown = true; }
			if (GMCTgSprintReleasedByScreen) { GMCTgSprintReleasedByScreen = false; if (GMCOptions.Get(TEXT("toggleSprint")) != 0.0) GMCTgSprintDown = true; }
		}
		bMcScreenPrev = bUICapture;

		static bool bWasInPlay = false;
		const bool bNowInPlay = Connection && Connection->IsInPlay();
		if (bWasInPlay && !bNowInPlay && GMCBootState == EMCBootState::Playing && !GMCGameScreens.bDisconnected)
		{
			GMCGameScreens.bDisconnected = true;
			GMCGameScreens.Disconnect.Title = MCPlainText(MCLang(TEXT("disconnect.lost"))); // DS:23 title component
			GMCGameScreens.Disconnect.bBackToServerList = !(GMCServerPacks.ServerKey == MCOwnWorldKey());
			GMCGameScreens.Disconnect.BackKey = GMCGameScreens.Disconnect.bBackToServerList ? TEXT("gui.toMenu") : TEXT("gui.toTitle");
			if (!GMCGameScreens.Disconnect.bBackToServerList) MCOwnCrash_Watch(GMCGameScreens.Disconnect, true); // its server may have crashed
		}
		else if (GMCGameScreens.bDisconnected && !GMCGameScreens.Disconnect.bBackToServerList && !GMCGameScreens.Disconnect.bLeaving) MCOwnCrash_Watch(GMCGameScreens.Disconnect, false);
		if (bNowInPlay && !bWasInPlay) { GMCGameScreens.Disconnect.ReportDir.Empty(); GMCGameScreens.Disconnect.BugReportLink.Empty(); } // the buttons of an earlier page
		bWasInPlay = bNowInPlay;
		if (GMCGameScreens.bDisconnected && GMCGameScreens.Disconnect.ReconfigSince >= 0 && !(Connection && Connection->IsConnected()))
		{
			GMCGameScreens.Disconnect.ReconfigSince = -1; GMCGameScreens.Disconnect.Title = MCPlainText(MCLang(TEXT("disconnect.lost")));
		}

		static bool bAutoJoinLateFired = false;
		if (!bAutoJoinLateFired && CVarMCNetAutoJoin.GetValueOnGameThread() != 0 && bMenuState
			&& !(Connection && Connection->IsInPlay()))
		{
			bAutoJoinLateFired = true;
			FString H = CVarMCConnectHost.GetValueOnGameThread();
			if (H.IsEmpty()) H = TEXT("127.0.0.1");
			UE_LOG(LogMCUnreal, Log, TEXT("P6M autojoin (late cvar): connecting to %s:%s as %s"),
				*H, *CVarMCConnectPort.GetValueOnGameThread(), *CVarMCUsername.GetValueOnGameThread());
			ConnectToMinecraftServer(H, FCString::Atoi(*CVarMCConnectPort.GetValueOnGameThread()),
				CVarMCUsername.GetValueOnGameThread());
		}

		// Keyboard focus for the chat / direct-connect edit line: focus the menu leaf widget
		// when entering edit mode, clear on exit. FMCMenuLeaf consumes Enter/Esc/Backspace/chars;
		// unhandled keys (F3, E...) fall through to the BindKey handlers below.
		static bool bLastEditing = false;
		// The pages of the title take it as well: without it a real key never reached them, only the ones of the tests. Not while a button is down: every press gives the focus to the
		// viewport, and taking it away again lets the engine release the button in the middle of a drag (UGameViewportClient::LostFocus).
		const bool bLeafKeys = bEditing || MCMenu_WantsKeys();
		// In the chat only the left button drags anything. Whoever runs with a mouse button held (the user sprints with button 5) and opens the chat must be able to type at once.
		const bool bButtonDown = bEditing ? FSlateApplication::Get().GetPressedMouseButtons().Contains(EKeys::LeftMouseButton) : FSlateApplication::Get().GetPressedMouseButtons().Num() > 0;
		const TSharedPtr<SWidget> EditLeaf = bLeafKeys && MenuWidget ? MCMenu_KeyLeaf() : nullptr;
		if (!bButtonDown && (bLeafKeys != bLastEditing || (EditLeaf && !EditLeaf->HasKeyboardFocus()))) // a click into the world takes the focus away
		{
			bLastEditing = bLeafKeys;
			if (bLeafKeys && MenuWidget)
			{
				if (TSharedPtr<SWidget> Leaf = MCMenu_KeyLeaf())
					FSlateApplication::Get().SetKeyboardFocus(Leaf.ToSharedRef(), EFocusCause::SetDirectly);
			}
			else
			{
				FSlateApplication::Get().SetAllUserFocusToGameViewport(); // the keys belong to the game again
			}
		}

		// Joining timeout: no JoinGame within 20s -> back to the menu with a status line.
		static double JoiningSince = -1.0;
		if (GMCBootState == EMCBootState::Joining)
		{
			if (JoiningSince < 0.0 || GMCMenuCodeOfConductOpen || GMCServerPacks.Packs.ContainsByPredicate([](const FMCGMCServerPack& K) { return K.bDownloading; }) || (GMCGameScreens.Kind != FMCGameScreens::EKind::Connect && GMCGameScreens.Kind != FMCGameScreens::EKind::None)) JoiningSince = FPlatformTime::Seconds();
			else if (FPlatformTime::Seconds() - JoiningSince > 30.0 && !(Connection && Connection->IsInPlay()))
			{
				if (Connection) Connection->Disconnect(TEXT("join timed out"));
				GMCGameScreens.Disconnect.Reason = MCPlainText(MCLang(TEXT("disconnect.timeout"))); GMCGameScreens.bJoinFailed = true;
				GMCBootState = EMCBootState::Menu;
				JoiningSince = -1.0;
				UE_LOG(LogMCUnreal, Warning, TEXT("P6M: Joining timed out after 30s - back to menu"));
			}
		}
		else JoiningSince = -1.0;
	}

	{
		static bool bMcHeld = false; static uint32 McPress = 0; static double HeldX = 0, HeldY = 0; double MX = 0, MY = 0, PX = 0, PY = 0; int32 GW = 0, GH = 0;
		const bool bHeld = FMCBoxInput::Held(); if (const uint32 Press = FMCBoxInput::PressAt(PX, PY); Press != McPress) { McPress = Press; HeldX = PX; HeldY = PY; bMcHeld = true; } // also a click that began and ended in one frame is let go
		if (bHeld && MCMcGuiMouse(MX, MY, GW, GH) && (MX != HeldX || MY != HeldY))
		{
			const double DX = MX - HeldX, DY = MY - HeldY; HeldX = MX; HeldY = MY;
			if (GMCBootState != EMCBootState::Playing) MCMenu_Dragged(MX, MY, DX, DY);
			else if (GMCHud.bAdvOpen) GMCHud.AdvScreen.Drag(DX, DY);
			else GMCGameScreens.Drag(MX, MY, DY);
		}
		if (bMcHeld && !bHeld) { GMCHud.AdvScreen.bScrolling = false; GMCGameScreens.Release(); MCMenu_Released(HeldX, HeldY); }
		bMcHeld = bHeld;
	}
	// A button that came up where the viewport did not hear of it must not stay down here: the next screen, or the game itself (mining, using), would see it held.
	if (PlayerInput && FSlateApplication::IsInitialized())
	{
		static int32 Lost[3] = { -1, -1, -1 }; static const FKey Buttons[3] = { EKeys::LeftMouseButton, EKeys::RightMouseButton, EKeys::MiddleMouseButton }; // -1: Slate has not seen it down (a simulated key)
		for (int32 i = 0; i < 3; ++i)
		{
			if (!IsInputKeyDown(Buttons[i])) { Lost[i] = -1; continue; } if (FSlateApplication::Get().GetPressedMouseButtons().Contains(Buttons[i])) { Lost[i] = 0; continue; }
			if (Lost[i] >= 0 && ++Lost[i] > 2) { Lost[i] = -1; InputKey(FInputKeyEventArgs::CreateSimulated(Buttons[i], IE_Released, 0.0f)); }
		}
	}
	if (GMCGameScreens.Kind == FMCGameScreens::EKind::Win && GMCGameScreens.bWinOpen)
	{
		static bool WinDown[4] = {}; static const TPair<FKey, int32> WinKeys[4] = { { EKeys::Up, 82 }, { EKeys::SpaceBar, 32 }, { EKeys::LeftControl, 1073742048 }, { EKeys::RightControl, 1073742052 } };
		for (int32 i = 0; i < 4; ++i) { const bool b = IsInputKeyDown(WinKeys[i].Key); if (WinDown[i] != b) GMCGameScreens.Win.Key(WinKeys[i].Value, b); WinDown[i] = b; }
	}
	if (PlayerInput)
	{
		const auto Notches = [this](const FKey& K) { const FKeyState* S = PlayerInput->GetKeyState(K); return S ? S->EventCounts[IE_Pressed].Num() : 0; };
		const int32 Up = Notches(EKeys::MouseScrollUp), Down = Notches(EKeys::MouseScrollDown);
		if (GMCOptions.Get(TEXT("discrete_mouse_scroll")) != 0.0) { for (int32 i = 0; i < Up; ++i) MCWheelEvent(1.0); for (int32 i = 0; i < Down; ++i) MCWheelEvent(-1.0); }
		else if (Up + Down > 0) { const double Way = PlayerInput->GetRawKeyValue(EKeys::MouseWheelAxis); const int32 N = FMath::Min(Up + Down, 64); for (int32 i = 0; i < N; ++i) if (Way != 0.0) MCWheelEvent(Way / N); }
	}
	for (const double X : MCWheel_TakeX()) MCWheelEventX(X);
	TickMcScrQuickCraftDrag();

	if (GMcSubsPending >= 0.0)
	{
		if (IConsoleVariable* Subs = IConsoleManager::Get().FindConsoleVariable(TEXT("mc.showSubtitles")))
		{ Subs->Set(GMcSubsPending != 0.0 ? 1 : 0, ECVF_SetByCode); GMcSubsPending = -1.0; }
	}

	if (CVarTestCmdFile.GetValueOnGameThread() != 0)
	{
		PollCommandFile();
	}
	if (UMCWorldManager* WM = GetWorld() ? GetWorld()->GetSubsystem<UMCWorldManager>() : nullptr)
	{
		FMCZone Z(TEXT("compileSections"));
		// Every frame, not only after a teleport (as it was until 2026-12-26): what is drawn, made first, thrown away and healed all counts from this chunk. After walking away from it, a smaller distance threw away the chunks around the player.
		static bool bWarm = false; if (!bWarm && Connection && Connection->IsInPlay()) { bWarm = true; MCPlace_Warm(); } // once, while the world loads
		if (Connection && Connection->IsInPlay()) WM->SetPlayerChunk(FMath::FloorToInt32(GMCPlayer.Pos.X / 16.0), FMath::FloorToInt32(GMCPlayer.Pos.Z / 16.0));
		WM->TickWorld(DeltaSeconds);
		static double LastDump = 0.0;
		const double Now = FPlatformTime::Seconds();
		if (Now - LastDump > 5.0)
		{
			LastDump = Now;
			WM->DebugDump(); MCCrashNotes::Set(TEXT("place"), FString::Printf(TEXT("%.1f %.1f %.1f in %s"), McX, McY, McZ, *FMCEnvironment::Get().DimensionType())); MCCrashNotes::Set(TEXT("world"), FString::Printf(TEXT("%d chunk actors, %d entities, screen %d"), WM->GetChunkActors().Num(), EntityActors.Num(), (int32)GMCScr.Kind));
			if (const APawn* P = GetPawn())
				UE_LOG(LogMCUnreal, Log, TEXT("Pawn loc=%s rot=%s cam=%s"),
					*P->GetActorLocation().ToString(), *P->GetActorRotation().ToString(),
					*GetControlRotation().ToString());
		}
	}
}

void AMCUnrealPlayerController::SetupInputComponent()
{
	Super::SetupInputComponent();
	if (!InputComponent) return;
	UE_LOG(LogMCUnreal, Log, TEXT("input setup: %s has %d key bindings, component %s"), *GetName(), InputComponent->KeyBindings.Num(), *InputComponent->GetName());
	if (InputComponent->KeyBindings.Num() > 0) return; // set up again on the same component: every key would count twice
	auto BindMcAction = [this](const TCHAR* OptionName, void (AMCUnrealPlayerController::*ActionFn)())
	{
		const FMCKeyMapping* Map = GMCOptions.FindKey(OptionName);
		McBoundBindings.Add(OptionName, Map ? Map->Key : FString(TEXT("key.keyboard.unknown")));
		const FKey BoundK = MCBoundKey(OptionName);
		if (BoundK == EKeys::Invalid) return;
		InputComponent->BindKey(BoundK, IE_Pressed, this, ActionFn); // a second action on the same key gets its own binding and both run
	};
	BindMcAction(TEXT("key.inventory"), &AMCUnrealPlayerController::MCInvToggleInventory);
	InputComponent->BindKey(EKeys::Escape, IE_Pressed, this, &AMCUnrealPlayerController::MCInvCloseKey);
	InputComponent->BindKey(EKeys::LeftMouseButton, IE_Pressed, this, &AMCUnrealPlayerController::MCInvClickPrimary);
	InputComponent->BindKey(EKeys::RightMouseButton, IE_Pressed, this, &AMCUnrealPlayerController::MCInvClickSecondary);
	InputComponent->BindKey(EKeys::MiddleMouseButton, IE_Pressed, this, &AMCUnrealPlayerController::MCInvClickSwap);
	InputComponent->BindKey(EKeys::LeftShift, IE_Pressed, this, &AMCUnrealPlayerController::MCInvShiftPressed);
	InputComponent->BindKey(EKeys::LeftShift, IE_Released, this, &AMCUnrealPlayerController::MCInvShiftReleased);
	InputComponent->BindKey(EKeys::RightShift, IE_Pressed, this, &AMCUnrealPlayerController::MCInvShiftPressed);
	InputComponent->BindKey(EKeys::RightShift, IE_Released, this, &AMCUnrealPlayerController::MCInvShiftReleased);
	BindMcAction(TEXT("key.chat"), &AMCUnrealPlayerController::MCChatToggleKey);
	BindMcAction(TEXT("key.command"), &AMCUnrealPlayerController::MCCommandKey);
	BindMcAction(TEXT("key.toggleGui"), &AMCUnrealPlayerController::MCHideHudKey);
	auto TrackMcDebugKey = [this](const TCHAR* OptionName) -> FKey
	{
		const FMCKeyMapping* Map = GMCOptions.FindKey(OptionName);
		McBoundBindings.Add(OptionName, Map ? Map->Key : FString(TEXT("key.keyboard.unknown")));
		return MCBoundKey(OptionName);
	};
	const FKey ModK = TrackMcDebugKey(TEXT("key.debug.modifier"));
	const FKey OvlK = TrackMcDebugKey(TEXT("key.debug.overlay"));
	if (ModK != EKeys::Invalid)
	{
		InputComponent->BindKey(ModK, IE_Pressed, this, &AMCUnrealPlayerController::MCF3PressKey);
		InputComponent->BindKey(ModK, IE_Released, this, &AMCUnrealPlayerController::MCF3ReleaseKey);
	}
	if (OvlK != EKeys::Invalid && OvlK != ModK)
	{
		FInputKeyBinding OvlB(FInputChord(OvlK), IE_Released); OvlB.bConsumeInput = false;
		OvlB.KeyDelegate.GetDelegateWithKeyForManualSet().BindLambda([this](FKey)
		{
			MCDebugCrashKeyEdge();
			const FMCKeyMapping* ModMap = GMCOptions.FindKey(TEXT("key.debug.modifier"));
			const FMCKeyMapping* OvlMap = GMCOptions.FindKey(TEXT("key.debug.overlay"));
			if (ModMap && OvlMap && ModMap->Key != OvlMap->Key) MCF3ToggleKey();
		});
		InputComponent->KeyBindings.Add(OvlB);
	}
	const FKey CrashK = TrackMcDebugKey(TEXT("key.debug.crash"));
	if (CrashK != EKeys::Invalid)
	{
		InputComponent->BindKey(CrashK, IE_Pressed, this, &AMCUnrealPlayerController::MCDebugCrashKeyEdge);
		InputComponent->BindKey(CrashK, IE_Released, this, &AMCUnrealPlayerController::MCDebugCrashKeyEdge);
	}
	{
		TArray<FKey> DebugComboKeys;
		for (const FMCKeyMapping& DMap : GMCOptions.Keys)
		{
			if (!DMap.Name.StartsWith(TEXT("key.debug."))) continue;
			McBoundBindings.Add(*DMap.Name, DMap.Key); // tracked like BindMcAction — a rebind rebuilds the list
			const FKey K = MCBoundKey(*DMap.Name);
			if (K != EKeys::Invalid && !DebugComboKeys.Contains(K)) DebugComboKeys.Add(K);
		}
		for (const FKey& K : DebugComboKeys)
		{
			FInputKeyBinding B(FInputChord(K), IE_Pressed); B.bConsumeInput = false;
			B.KeyDelegate.GetDelegateWithKeyForManualSet().BindUObject(this, &AMCUnrealPlayerController::MCDebugComboKey);
			InputComponent->KeyBindings.Add(B);
		}
	}
	const FKey HitK = TrackMcDebugKey(TEXT("key.debug.showHitboxes"));
	if (HitK != EKeys::Invalid) InputComponent->BindKey(HitK, IE_Pressed, this, &AMCUnrealPlayerController::MCHitboxesKey);
	BindMcAction(TEXT("key.togglePerspective"), &AMCUnrealPlayerController::MCTogglePerspective);
	BindMcAction(TEXT("key.attack"), &AMCUnrealPlayerController::MCCombatMouseLeft);
	BindMcAction(TEXT("key.use"), &AMCUnrealPlayerController::MCCombatMouseRightPressed);
	BindMcAction(TEXT("key.drop"), &AMCUnrealPlayerController::MCDropKey);
	BindMcAction(TEXT("key.swapOffhand"), &AMCUnrealPlayerController::MCSwapHandsKey);
	const FKey McDropRepK = MCBoundKey(TEXT("key.drop"));
	const FKey McSwapRepK = MCBoundKey(TEXT("key.swapOffhand"));
	if (McDropRepK != EKeys::Invalid) InputComponent->BindKey(McDropRepK, IE_Repeat, this, &AMCUnrealPlayerController::MCDropKey);
	if (McSwapRepK != EKeys::Invalid) InputComponent->BindKey(McSwapRepK, IE_Repeat, this, &AMCUnrealPlayerController::MCSwapHandsKey);
	BindMcAction(TEXT("key.pickItem"), &AMCUnrealPlayerController::MCPickItemKey);
	BindMcAction(TEXT("key.spectatorHotbar"), &AMCUnrealPlayerController::MCSpectatorHotbarKey);
	{
		for (int32 I = 0; I < 9; ++I)
		{
			const FString Name = FString::Printf(TEXT("key.hotbar.%d"), I + 1); const FMCKeyMapping* Map = GMCOptions.FindKey(*Name); McBoundBindings.Add(Name, Map ? Map->Key : FString(TEXT("key.keyboard.unknown"))); const FKey K = MCBoundKey(*Name); if (K == EKeys::Invalid) continue;
			FInputKeyBinding B(FInputChord(K), IE_Pressed); B.KeyDelegate.GetDelegateForManualSet().BindLambda([this, I] { if (!McScreenAny()) MCWorldSlotKey(I); }); InputComponent->KeyBindings.Add(B);
		}
	}
	BindMcAction(TEXT("key.advancements"), &AMCUnrealPlayerController::MCAdvToggleKey);
	// Typing keys -> the open book (GLFW Vk) or sign (Windows VK), same dispatch as MCHudChat.cpp:212-215.
	// T/E/Q/F/Slash/digits already bound above: the world handlers gate on McScreenAny / IsLookInputIgnored.
	{
		const FKey ScreenKeys[] = {
			EKeys::BackSpace, EKeys::Delete, EKeys::Home, EKeys::End, EKeys::Enter,
			EKeys::Tab,
			EKeys::PageUp, EKeys::PageDown, EKeys::Up, EKeys::Down, EKeys::Left, EKeys::Right,
			EKeys::A, EKeys::B, EKeys::C, EKeys::D, EKeys::E, EKeys::F, EKeys::G, EKeys::H, EKeys::I,
			EKeys::J, EKeys::K, EKeys::L, EKeys::M, EKeys::N, EKeys::O, EKeys::P, EKeys::Q, EKeys::R,
			EKeys::S, EKeys::T, EKeys::U, EKeys::V, EKeys::W, EKeys::X, EKeys::Y, EKeys::Z,
			EKeys::Zero, EKeys::One, EKeys::Two, EKeys::Three, EKeys::Four, EKeys::Five, EKeys::Six,
			EKeys::Seven, EKeys::Eight, EKeys::Nine,
			EKeys::SpaceBar, EKeys::Slash, EKeys::Period, EKeys::Comma, EKeys::Hyphen, EKeys::Equals,
			EKeys::Semicolon, EKeys::Apostrophe, EKeys::Backslash, EKeys::LeftBracket, EKeys::RightBracket
		};
		for (const FKey& K : ScreenKeys) for (const EInputEvent Ev : { IE_Pressed, IE_Repeat }) // a held key repeats
		{
			FInputKeyBinding B(FInputChord(K), Ev); B.bConsumeInput = false;
			B.KeyDelegate.GetDelegateWithKeyForManualSet().BindUObject(this, &AMCUnrealPlayerController::MCScreenKey);
			InputComponent->KeyBindings.Add(B);
		}
	}
	// Every other key and button of the keyboard and the mouse for the Key Binds page (F keys, number pad, Shift, Ctrl, Alt, Caps Lock, mouse 4 and 5): the list above holds only what types or moves in screens.
	{
		TArray<FKey> All; EKeys::GetAllKeys(All); const TSet<FKey> Have = { EKeys::LeftMouseButton, EKeys::RightMouseButton, EKeys::MiddleMouseButton, EKeys::Escape, EKeys::Enter, EKeys::SpaceBar }; // these also choose the row that waits: MCScreenKey and the clicks bind them
		for (const FKey& K : All)
		{
			if (K.IsGamepadKey() || K.IsTouch() || K.IsGesture() || K.IsAxis1D() || K.IsAxis2D() || K.IsAxis3D() || Have.Contains(K) || MCKey_Name(K).IsEmpty()) continue;
			FInputKeyBinding B(FInputChord(K), IE_Pressed); B.bConsumeInput = false; B.KeyDelegate.GetDelegateWithKeyForManualSet().BindUObject(this, &AMCUnrealPlayerController::MCBindAnyKey); InputComponent->KeyBindings.Add(B);
			WorldKeysMore.Add(K);
		}
	}
	{
		const FKey WorldKeys[] = {
			EKeys::Escape, EKeys::Tab, EKeys::SpaceBar, EKeys::Hyphen, EKeys::Equals,
			EKeys::A, EKeys::B, EKeys::C, EKeys::D, EKeys::E, EKeys::F, EKeys::G, EKeys::H, EKeys::I,
			EKeys::J, EKeys::K, EKeys::L, EKeys::M, EKeys::N, EKeys::O, EKeys::P, EKeys::Q, EKeys::R,
			EKeys::S, EKeys::T, EKeys::U, EKeys::V, EKeys::W, EKeys::X, EKeys::Y, EKeys::Z,
			EKeys::Zero, EKeys::One, EKeys::Two, EKeys::Three, EKeys::Four, EKeys::Five, EKeys::Six,
			EKeys::Seven, EKeys::Eight, EKeys::Nine,
			EKeys::Semicolon, EKeys::Apostrophe, EKeys::Comma, EKeys::Period, EKeys::Slash,
			EKeys::LeftBracket, EKeys::RightBracket, EKeys::Backslash,
			EKeys::F1, EKeys::F2, EKeys::F3, EKeys::F4, EKeys::F5, EKeys::F6, EKeys::F7, EKeys::F8,
			EKeys::F9, EKeys::F10, EKeys::F11, EKeys::F12
		};
		TArray<FKey> WorldAll(WorldKeys, UE_ARRAY_COUNT(WorldKeys)); for (const FKey& K : WorldKeysMore) WorldAll.AddUnique(K); WorldKeysMore.Reset(); // a binding may lie on any key
		for (const FKey& K : WorldAll)
		{
			FInputKeyBinding B(FInputChord(K), IE_Pressed); B.bConsumeInput = false;
			B.KeyDelegate.GetDelegateWithKeyForManualSet().BindUObject(this, &AMCUnrealPlayerController::MCWorldActivatorKey);
			InputComponent->KeyBindings.Add(B);
		}
	}
	for (const FKey& K : { EKeys::LeftMouseButton, EKeys::RightMouseButton, EKeys::MiddleMouseButton })
	{
		FInputKeyBinding B(FInputChord(K), IE_Released);
		B.KeyDelegate.GetDelegateWithKeyForManualSet().BindLambda([this](FKey Up) { McInvPressedButton = Up == EKeys::LeftMouseButton ? 0 : Up == EKeys::RightMouseButton ? 1 : 2; MCInvMouseReleased(); });
		InputComponent->KeyBindings.Add(B);
	}
}

void AMCUnrealPlayerController::MCRebuildKeyBindings()
{
	if (!InputComponent) return;
	for (const TPair<FString, FString>& KV : McBoundBindings)
	{
		const FMCKeyMapping* Map = GMCOptions.FindKey(*KV.Key);
		const FString NowKey = Map ? Map->Key : FString(TEXT("key.keyboard.unknown"));
		if (NowKey != KV.Value)
		{
			InputComponent->KeyBindings.Empty();
			McBoundBindings.Reset();             // SetupInputComponent fills it again through BindMcAction
			SetupInputComponent();
			return;
		}
	}
}

void AMCUnrealPlayerController::MCInvToggleInventory()
{
	if (!Connection || !Connection->IsInPlay()) return;
	if (McScreenAny()) return;
	if (GMCScr.Kind == MC_SCR_INVENTORY && GMCScr.bCreative ? GMCScr.Creative.CapturesInput() : GMCScr.Kind != MC_SCR_CLOSED && GMCScr.Book.bOpen && GMCScr.Book.SearchBox.bFocused) return;
	if (GMCScr.Kind == MC_SCR_ANVIL && GMCScr.AnvilBox.bFocused) return;
	if (GMCScr.Kind != MC_SCR_CLOSED) MCScreen_Close(true, Connection);
	else MCScreen_OpenInventory(); // riding a horse sends OPEN_INVENTORY there
}

void AMCUnrealPlayerController::MCInvCloseKey()
{
	if (MCChatTakesInput()) { MCMenu_CloseChat(); return; }
	if (MCMenu_WantsKeys()) { MCMenu_TestKey(EKeys::Escape); return; } // the menu has it, wherever the keyboard is
	if (GMCPauseSilent) { GMCPauseSilent = false; return; }
	if (GMCHud.Book.bOpen) { GMCHud.Book.Close(); return; } if (GMCHud.Sign.bOpen) { GMCHud.Sign.Close(); return; } if (GMCHud.bAdvOpen) { GMCHud.CloseAdvancements(); return; }
	if (GMCGameScreens.bDisconnected && GMCGameScreens.Disconnect.ReconfigSince >= 0) return;
	if (MCEnter_Leaving()) return; // the way out only gets quicker
	if (GMCGameScreens.bDisconnected && GMCGameScreens.Disconnect.bLeaving) return;
	if (GMCGameScreens.bDisconnected) { GMCGameScreens.bDisconnected = false; GMCBootState = EMCBootState::Menu; if (GMCGameScreens.Disconnect.bBackToServerList) GMCMenuScreen = EMCMenuScreen::ServerList; return; }
	if (GMCGameScreens.Kind == FMCGameScreens::EKind::Options)
	{
		if (GMCGameScreens.Options.Page == FMCOptionsScreens::EPage::KeyBinds && GMCGameScreens.KeyBinds.SelectedKey >= 0) GMCGameScreens.KeyBinds.KeyPressed(EKeys::Escape);
		else if (!GMCGameScreens.Options.Back())
		{
			GMCGameScreens.Open(FMCGameScreens::EKind::Pause);
			GMCOptions.Save(FPaths::ProjectSavedDir() / TEXT("options.txt"));
			MCApplyMcOptions();
		}
		return;
	}
	if (GMCGameScreens.Kind == FMCGameScreens::EKind::Pause) { GMCGameScreens.Close(); return; }
	if (GMCGameScreens.Kind == FMCGameScreens::EKind::InBed) { GMCGameScreens.InBed.KeyEscape(); return; }
	if (GMCGameScreens.Kind == FMCGameScreens::EKind::Stats) { GMCGameScreens.Close(); GMCGameScreens.Open(FMCGameScreens::EKind::Pause); return; }
	if (GMCGameScreens.Kind == FMCGameScreens::EKind::Social) { GMCGameScreens.Social.Escape(); return; } // SIS.onClose -> setScreen(backgroundScreen) (SIS:240-242)
	if (GMCGameScreens.Kind == FMCGameScreens::EKind::EnvAttributes) { GMCGameScreens.Key(EKeys::Escape, false, false); return; } // closes to the screen it was opened over (DEAOSS:59-61)
	if (GMCGameScreens.Kind == FMCGameScreens::EKind::DebugOptions) { GMCGameScreens.Close(); return; }
	if (GMCGameScreens.Kind == FMCGameScreens::EKind::WorldOptions) { GMCGameScreens.Key(EKeys::Escape, false, false); return; }
	if (GMCGameScreens.Kind == FMCGameScreens::EKind::BlockForm) { if (!GMCGameScreens.Form->Escape()) GMCGameScreens.Close(); return; }
	if (GMCGameScreens.Kind == FMCGameScreens::EKind::Dialog)
	{ GMCGameScreens.Dialog.Key(41, false, false); return; }
	if (GMCGameScreens.Kind == FMCGameScreens::EKind::Waiting) { GMCGameScreens.Waiting.Key(41); return; } // WFR escape only when active (WFR:66-74)
	if (GMCGameScreens.Kind == FMCGameScreens::EKind::Win) { GMCGameScreens.FinishWin(); return; } // no shouldCloseOnEsc override -> default true (WS:122-124 onClose -> respawn)
	if (GMCScr.Kind != MC_SCR_CLOSED && MCScreen_BookEscape()) return; // the recipe book takes this Escape
	if (Connection && GMCScr.Kind != MC_SCR_CLOSED) { MCScreen_Close(true, Connection); return; }
	if (GMCDeathOpen) return;
	const bool bMcCanPause = GMCServerPacks.ServerKey == MCOwnWorldKey() && !GMCLanShare.bIsOpen;
	if (GMCBootState == EMCBootState::Playing)
	{
		GMCPauseSilent = bMcCanPause && McKeyDown(MCDModifierKey(), TEXT("f3"));
		if (!GMCPauseSilent) GMCGameScreens.Open(FMCGameScreens::EKind::Pause);
	}
	MCPauseCancelUsingItem(Connection);
}

static void MCCreativeSendRuns(AMCUnrealPlayerController* Self, UMCConnection* Conn)
{
	MCCreative_Run(GMCScr.Creative,
		[Conn](int32 Slot, const FMCHudState::FSlot& St) { Conn->SendSetCreativeModeSlot((int16)Slot, St); },
		[Self, Conn](const FMCHudState::FSlot& St) { if (St.ItemId >= 0 && St.Count > 0 && Self->MCCanDropItems()) { Conn->SendSetCreativeModeSlot(-1, St); Self->MCIncrementDropSpam(); } });
}

void AMCUnrealPlayerController::MCInvRouteClick(int32 ButtonNum, int32 Input)
{
	MCContainerMouse();
	const bool bJoinScreen = GMCBootState == EMCBootState::Joining && (GMCMenuCodeOfConductOpen || (GMCGameScreens.Kind != FMCGameScreens::EKind::None && GMCGameScreens.Kind != FMCGameScreens::EKind::Connect)); // drawn by the menu widget too
	if (GMCBootState == EMCBootState::Menu || GMCBootState == EMCBootState::ServerStarting || bJoinScreen)
	{
		if (MenuWidget)
		{
			FVector2D MousePos;
			if (TestMouse.X >= 0) MenuWidget->HandleMenuClick((int32)TestMouse.X, (int32)TestMouse.Y, ButtonNum); // mc.test.click
			else if (MCGui_MousePx(MousePos))
			{
				int32 GuiX = 0, GuiY = 0;
				MenuWidget->WinToGui(MousePos.X, MousePos.Y, GuiX, GuiY);
				MenuWidget->HandleMenuClick(GuiX, GuiY, ButtonNum);
			}
		}
		return;
	}
	if (MCChatTakesInput()) { if (ButtonNum == 0) GMCHud.Chat.Click(IsInputKeyDown(EKeys::LeftShift)); return; }
	if (GMCHud.Book.bOpen)
	{
		double MX = 0, MY = 0; int32 GW = 0, GH = 0;
		if (ButtonNum == 0 && MCMcGuiMouse(MX, MY, GW, GH))
		{
			GMCHud.Book.Click(GW, GH, MX, MY, GMCScr.bShift);
		}
		return;
	}
	if (GMCHud.Sign.bOpen)
	{
		double MX = 0, MY = 0; int32 GW = 0, GH = 0;
		if (ButtonNum == 0 && MCMcGuiMouse(MX, MY, GW, GH))
			GMCHud.Sign.Press(GW, GH, MX, MY);
		return;
	}
	if (GMCHud.bAdvOpen)
	{
		double MX = 0, MY = 0; int32 GW = 0, GH = 0;
		if (ButtonNum == 0 && MCMcGuiMouse(MX, MY, GW, GH))
		{
			const int32 Tab = GMCHud.AdvScreen.HitTab(GW, GH, (int32)MX, (int32)MY);
			if (Tab >= 0) GMCHud.SelectTab(Tab);
		}
		return;
	}
	if (GMCGameScreens.Kind != FMCGameScreens::EKind::None || GMCGameScreens.bDisconnected)
	{
		double MX = 0, MY = 0; int32 GW = 0, GH = 0;
		if (MCMcGuiMouse(MX, MY, GW, GH) && (GMCGameScreens.Kind == FMCGameScreens::EKind::Options || ButtonNum == 0))
			GMCGameScreens.Click(MX, MY, ButtonNum, GMCScr.bShift);
		return;
	}
	if (GMCDeathOpen)
	{
		if (DeathWidget)
		{
			double MX = 0, MY = 0; int32 GW = 0, GH = 0;
			if (ButtonNum == 0 && MCMcGuiMouse(MX, MY, GW, GH)) DeathWidget->HandleDeathClick(FMath::FloorToInt32(MX), FMath::FloorToInt32(MY)); // the same gui mouse as every other screen
		}
		return;
	}
	if (GMCScr.Kind == MC_SCR_INVENTORY && GMCScr.bCreative && Connection)
	{
		double MX = 0, MY = 0; int32 GW = 0, GH = 0;
		if (!MCMcGuiMouse(MX, MY, GW, GH)) return;
		const bool bMiddle = McInvPressedButton == 2;
		const int32 ClickBtn = bMiddle ? 0 : ButtonNum; // Click takes 0 left / 1 right; bCtrl carries the clone role (MCCreativeScreen.cpp:433)
		const double NowMs = FPlatformTime::Seconds() * 1000.0;
		const bool bDouble = McInvLastClickButton == McInvPressedButton && NowMs - McInvLastClickMs < 250.0;
		McInvLastClickMs = NowMs; McInvLastClickButton = McInvPressedButton;
		GMCScr.Creative.Click((int32)MX, (int32)MY, ClickBtn, GMCScr.bShift, bMiddle, bDouble, GW, GH);
		MCCreativeSendRuns(this, Connection);
		return;
	}
	if (!Connection || GMCScr.Kind == MC_SCR_CLOSED) return;
	int32 Slot = MCScreen_HitTestSlot();
	if (Slot <= -1100) { MCScreen_Click(Slot, McInvPressedButton == 2 ? 0 : ButtonNum, GMCScr.bShift ? 1 : 0, Connection); return; }
	(void)Input;
	const bool bOutside = (Slot == -1000);
	const int32 SlotId = bOutside ? -999 : Slot; // ACS:353-355 hasClickedOutside -> slotIndex -999
	const int32 ClickBtn = McInvPressedButton;
	const double NowMs = FPlatformTime::Seconds() * 1000.0;
	const bool bDouble = McInvLastClickButton == McInvPressedButton && NowMs - McInvLastClickMs < 250.0;
	McInvLastClickMs = NowMs; McInvLastClickButton = McInvPressedButton;
	const int32 HoverWidget = (Slot >= 0) ? Slot : -1; // lastClickSlotWidget: null for bg/outside
	GMCScr.bDoubleClicked = GMCScr.LastClickSlot == HoverWidget && bDouble; // ACS:342 doubleclick = lastClickSlotWidget == slotWidget
	GMCScr.LastClickSlot = HoverWidget;
	GMCScr.bSkipNextRelease = false; // ACS:344
	const bool bPickBtn = MCBoundKey(TEXT("key.pickItem")) == (ClickBtn == 0 ? EKeys::LeftMouseButton : ClickBtn == 1 ? EKeys::RightMouseButton : EKeys::MiddleMouseButton); // keyPickItem.matchesMouse, also when rebound
	if (ClickBtn == 2 && !(bPickBtn && Connection->IsInstabuild())) return; // survival middle click = no-op (ACS:345-346: checkHotbarSwap matches no key)
	if (!bOutside && Slot < 0) return;
	const bool bCloning = bPickBtn && Connection->IsInstabuild(); // ACS:340 keyPickItem.matchesMouse && hasInfiniteMaterials
	if (GMCScr.bQuickCrafting) return; // ACS:349-351: a spread drag is in progress, the press is ignored
	if (GMCScr.Carried.Count <= 0)
	{
		const int32 In = bCloning ? 3 : (bOutside ? 4 : (GMCScr.bShift ? 1 : 0));
		MCScreen_Click(SlotId, ClickBtn, In, Connection);
		GMCScr.bSkipNextRelease = true; // ACS:386: the release must not act on the picked-up stack
	}
	else
		MCScreen_QuickCraftSetup(ClickBtn == 0, ClickBtn == 1, bCloning, ClickBtn);
}

// The left button went down: where, for the drags and scroll bars that follow by themselves, and the container screens see the mouse where it is now, not where the last frame drew it.
void AMCUnrealPlayerController::MCPressed()
{
	double MX = 0, MY = 0; int32 GW = 0, GH = 0; if (MCMcGuiMouse(MX, MY, GW, GH)) FMCBoxInput::Pressed(MX, MY);
}

static uint32 GMCClicksSeen = 0; // left presses that came through the engine
void AMCUnrealPlayerController::MCInvClickPrimary()
{
	++GMCClicksSeen;
	McInvPressedButton = 0;
	MCPressed();
	MCInvRouteClick(0, GMCScr.bShift ? 1 : 0);
}

// The mouse over an open screen after the window was away: reported by the user on 2026-12-26, no button of the pause menu took a click any more. When the window comes back the viewport is put into the state it has after
// opening a screen. And a press that Windows saw inside the window but that never got here is carried out all the same, with a line in the log that says what the engine thought.
void AMCUnrealPlayerController::MCMouseWatch(bool bFree)
{
#if PLATFORM_WINDOWS
	static const bool bReal = !FParse::Param(FCommandLine::Get(), TEXT("mcnoinput")) && !FParse::Param(FCommandLine::Get(), TEXT("RenderOffscreen")); static bool bWasActive = true;
	UGameViewportClient* const G = GEngine ? GEngine->GameViewport : nullptr; if (!G || !FSlateApplication::IsInitialized()) return; const bool bActive = FSlateApplication::Get().IsActive() && MCWindowFocused();
	const auto Repair = [this, G]
	{
		G->SetIgnoreInput(false); G->SetMouseCaptureMode(EMouseCaptureMode::CapturePermanently_IncludingInitialMouseDown); if (PlayerInput) PlayerInput->FlushPressedKeys();
		if (ULocalPlayer* const LP = Cast<ULocalPlayer>(Player)) LP->GetSlateOperations().ReleaseMouseCapture().ReleaseMouseLock(); FSlateApplication::Get().SetAllUserFocusToGameViewport();
	};
	if (bActive && !bWasActive && bFree) Repair(); bWasActive = bActive; if (!bReal) return;
	static bool bClipped = false; const TSharedPtr<SViewport> Own = G->GetGameViewportWidget(); const HWND W0 = G->GetWindow() && G->GetWindow()->GetNativeWindow() ? (HWND)G->GetWindow()->GetNativeWindow()->GetOSWindowHandle() : nullptr;
	if (bFree) GMCMouseAway = false;
	else if (!bActive && !GMCMouseAway) { GMCMouseAway = true; G->SetMouseCaptureMode(EMouseCaptureMode::NoCapture); G->SetMouseLockMode(EMouseLockMode::DoNotLock); if (ULocalPlayer* const LP = Cast<ULocalPlayer>(Player)) LP->GetSlateOperations().ReleaseMouseCapture().ReleaseMouseLock(); if (PlayerInput) PlayerInput->FlushPressedKeys(); }
	else if (bActive && GMCMouseAway)
	{
		POINT At; const bool bPress = ((GetAsyncKeyState(VK_LBUTTON) | GetAsyncKeyState(VK_RBUTTON) | GetAsyncKeyState(VK_MBUTTON)) & 0x8000) != 0; RECT Rc;
		if (bPress && GetCursorPos(&At) && W0 && WindowFromPoint(At) == W0 && GetClientRect(W0, &Rc) && ScreenToClient(W0, &At) && PtInRect(&Rc, At)) { GMCMouseAway = false; UE_LOG(LogMCUnreal, Log, TEXT("MOUSE: a click into the game, taken again")); }
	}
	if (bActive && !bFree && !GMCMouseAway && Own)
	{
		static double Next = 0.0; if (const double T = FPlatformTime::Seconds(); !Own->HasMouseCapture() && T >= Next && FSlateApplication::Get().GetPressedMouseButtons().Num() == 0)
		{
			Next = T + 0.25; static int32 Lines = 0; if (Lines++ < 50) UE_LOG(LogMCUnreal, Log, TEXT("MOUSE: not held while playing, taken back"));
			G->SetIgnoreInput(false); G->SetMouseCaptureMode(EMouseCaptureMode::CapturePermanently_IncludingInitialMouseDown); G->SetMouseLockMode(EMouseLockMode::LockOnCapture); SetInputMode(FInputModeGameOnly().SetConsumeCaptureMouseDown(false)); FSlateApplication::Get().SetAllUserFocusToGameViewport();
		}
		const FSlateRect In = Own->GetTickSpaceGeometry().GetLayoutBoundingRect(); const RECT Want = { (LONG)In.Left + 8, (LONG)In.Top + 8, (LONG)In.Right - 8, (LONG)In.Bottom - 8 }; RECT Is;
		if (Want.right > Want.left && Want.bottom > Want.top && (!GetClipCursor(&Is) || Is.left < Want.left || Is.top < Want.top || Is.right > Want.right || Is.bottom > Want.bottom)) { ClipCursor(&Want); bClipped = true; }
	}
	else if (bActive && MCChatTakesInput() && Own && W0)
	{
		// The chat line lies at the very bottom, where a hidden taskbar comes up as soon as the pointer touches the last row: a click there goes to the taskbar and takes the keyboard along.
		// While the chat is open the pointer stays a little above that row. To the sides and upwards it is free.
		const FSlateRect In = Own->GetTickSpaceGeometry().GetLayoutBoundingRect(); const HMONITOR Mon = MonitorFromWindow(W0, MONITOR_DEFAULTTONEAREST); MONITORINFO Mi = { sizeof(Mi) };
		if (GetMonitorInfoW(Mon, &Mi) && (LONG)In.Bottom >= Mi.rcMonitor.bottom - 2)
		{
			const RECT Want = { GetSystemMetrics(SM_XVIRTUALSCREEN), GetSystemMetrics(SM_YVIRTUALSCREEN), GetSystemMetrics(SM_XVIRTUALSCREEN) + GetSystemMetrics(SM_CXVIRTUALSCREEN), Mi.rcMonitor.bottom - 4 }; RECT Is;
			if (!GetClipCursor(&Is) || Is.bottom != Want.bottom || Is.left != Want.left || Is.right != Want.right) { ClipCursor(&Want); bClipped = true; }
		}
	}
	else if (bClipped) { bClipped = false; ClipCursor(nullptr); }
	// A button whose release never arrived counts as held for Slate: the chat then gets no keyboard focus and the mouse is not taken back. Windows knows better, so the release is made up for.
	{
		const bool bSwap = GetSystemMetrics(SM_SWAPBUTTON) != 0; static int32 Up[5] = {}; const TPair<FKey, int32> All[5] = { { EKeys::LeftMouseButton, bSwap ? VK_RBUTTON : VK_LBUTTON }, { EKeys::RightMouseButton, bSwap ? VK_LBUTTON : VK_RBUTTON }, { EKeys::MiddleMouseButton, VK_MBUTTON }, { EKeys::ThumbMouseButton, VK_XBUTTON1 }, { EKeys::ThumbMouseButton2, VK_XBUTTON2 } };
		for (int32 i = 0; i < 5; ++i)
		{
			if (!FSlateApplication::Get().GetPressedMouseButtons().Contains(All[i].Key) || (GetAsyncKeyState(All[i].Value) & 0x8000)) { Up[i] = 0; continue; } if (++Up[i] < 10) continue; Up[i] = 0;
			UE_LOG(LogMCUnreal, Warning, TEXT("MOUSE: the release of %s never arrived, made up for"), *All[i].Key.ToString()); const FVector2D At = FSlateApplication::Get().GetCursorPos();
			FSlateApplication::Get().ProcessMouseButtonUpEvent(FPointerEvent(0, 0, At, At, FSlateApplication::Get().GetPressedMouseButtons(), All[i].Key, 0.0f, FModifierKeysState()));
		}
	}
	static bool bDown = false; static int32 Wait = -1; static uint32 Seen = 0, SeenBefore = 0; static FVector2D Px;
	const TSharedPtr<SWindow> W = G->GetWindow(); const TSharedPtr<SViewport> V = G->GetGameViewportWidget(); const bool bNow = (GetAsyncKeyState(GetSystemMetrics(SM_SWAPBUTTON) ? VK_RBUTTON : VK_LBUTTON) & 0x8000) != 0;
	if (bNow && !bDown && bFree && bActive && W && V)
	{
		POINT At; if (GetCursorPos(&At) && W0 && GetAncestor(WindowFromPoint(At), GA_ROOT) == W0) { /* a click on the taskbar or another window that lies over ours is not ours */ const FGeometry& Geo = V->GetTickSpaceGeometry(); const FVector2D In = Geo.AbsoluteToLocal(FVector2D(At.x, At.y)), Size = Geo.GetLocalSize(); FVector2D Win; G->GetViewportSize(Win); if (In.X >= 0 && In.Y >= 0 && In.X < Size.X && In.Y < Size.Y && Size.X > 0) { Wait = 4; Seen = SeenBefore; Px = In * (Win / Size); } }
	}
	bDown = bNow; SeenBefore = GMCClicksSeen;
	if (Wait > 0 && --Wait == 0)
	{
		Wait = -1; if (GMCClicksSeen != Seen || !bFree) return;
		UE_LOG(LogMCUnreal, Warning, TEXT("MOUSE: a click at %.0f,%.0f did not arrive: capture %d mode %d ignore %d attached %d held %d focus %s"), Px.X, Px.Y, V->HasMouseCapture() ? 1 : 0, (int32)G->GetMouseCaptureMode(), G->IgnoreInput() ? 1 : 0, FSlateApplication::Get().IsMouseAttached() ? 1 : 0, FSlateApplication::Get().GetPressedMouseButtons().Num(), FSlateApplication::Get().GetKeyboardFocusedWidget() ? *FSlateApplication::Get().GetKeyboardFocusedWidget()->GetTypeAsString() : TEXT("none"));
		Repair(); extern FVector2D GMCTestMousePx; const TGuardValue<FVector2D> There(GMCTestMousePx, Px); MCInvClickPrimary(); --GMCClicksSeen; MCInvMouseReleased();
	}
#endif
}

void AMCUnrealPlayerController::MCInvClickSecondary()
{
	McInvPressedButton = 1;
	MCInvRouteClick(1, GMCScr.bShift ? 1 : 0);
}

void AMCUnrealPlayerController::MCInvClickSwap()
{
	McInvPressedButton = 2;
	if (GMCGameScreens.Kind == FMCGameScreens::EKind::Options || GMCMenuOptionsOpen) { MCInvRouteClick(2, 0); return; }
	if (!Connection) return;
	if (GMCScr.Kind == MC_SCR_CLOSED) return; // gui == null branch handled by the two key bindings
	MCInvRouteClick(GMCHudState.SelectedSlot, 2); // changes places with the item in the hand
}

void AMCUnrealPlayerController::MCPickItemKey()
{
	if (!Connection) return;
	if (GMCChatOpen || McScreenAny()) return;
	if (GMCScr.Kind != MC_SCR_CLOSED) return;
	if (GMCHand.bUsing) return;
	MCPickBlockOrEntity(this);
}

void AMCUnrealPlayerController::MCSpectatorHotbarKey()
{
	if (!Connection || !Connection->IsInPlay()) return;
	if (!GMCPlayer.bSpectator || GMCScr.Kind != MC_SCR_CLOSED || GMCChatOpen || McScreenAny()) return;
	MCSpectatorGui_Action(*Connection);
}

void AMCUnrealPlayerController::MCInvShiftPressed() { GMCScr.bShift = true; }
void AMCUnrealPlayerController::MCInvShiftReleased() { GMCScr.bShift = false; }

bool AMCUnrealPlayerController::McScreenAny() const
{
	return GMCHud.Book.bOpen || GMCHud.Sign.bOpen || GMCHud.bAdvOpen || GMCGameScreens.Kind != FMCGameScreens::EKind::None || GMCGameScreens.bDisconnected || GMCPauseSilent;
}

void AMCUnrealPlayerController::MCAdvToggleKey()
{
	if (GMCBootState != EMCBootState::Playing || GMCScr.Kind != MC_SCR_CLOSED) return;
	if (GMCHud.bAdvOpen)
	{
		GMCHud.CloseAdvancements();
		return;
	}
	if (GMCHud.Book.bOpen || GMCHud.Sign.bOpen || GMCGameScreens.Kind != FMCGameScreens::EKind::None || GMCPauseSilent) return;
	GMCHud.OpenAdvancements();
}

void AMCUnrealPlayerController::MCContainerMouse()
{
	double MX = 0, MY = 0; int32 GW = 0, GH = 0; if (TestMouse.X >= 0 || !MCMcGuiMouse(MX, MY, GW, GH)) return;
	GMCHud.MouseX = MX; GMCHud.MouseY = MY; if (GMCScr.Kind == MC_SCR_CLOSED || GMCScr.bCursorGuiOverride) return; // the chat asks the HUD's mouse
	GMCScr.CursorGuiX = (float)MX; GMCScr.CursorGuiY = (float)MY;
}
void AMCUnrealPlayerController::MCInvMouseReleased()
{
	MCContainerMouse();
	if (GMCGameModeSwitcher.bOpen && Connection && McKeyDown(MCDModifierKey(), TEXT("f3")))
	{
		GMCGameModeSwitcher.Take(Connection, Connection->JoinGameGameType);
		return;
	}
	if (GMCScr.Kind == MC_SCR_INVENTORY && GMCScr.bCreative && Connection)
	{
		double MX = 0, MY = 0; int32 GW = 0, GH = 0;
		if (MCMcGuiMouse(MX, MY, GW, GH))
		{
			GMCScr.Creative.Release((int32)MX, (int32)MY, McInvPressedButton, GMCScr.bShift, McInvPressedButton == 2, GW, GH);
			MCCreativeSendRuns(this, Connection);
		}
		return;
	}
	if (GMCScr.Kind != MC_SCR_CLOSED && !(GMCScr.Kind == MC_SCR_INVENTORY && GMCScr.bCreative) && Connection)
	{
		const int32 Hit = MCScreen_HitTestSlot();
		const bool bOutside = (Hit == -1000);
		const int32 SlotId = bOutside ? -999 : (Hit >= 0 ? Hit : -1); // ACS:452-459: -999 outside / slot index / -1 no slot
		const int32 ClickBtn = McInvPressedButton; // getContainerClickButton (ACS:325-331)
		if (MCScreen_HandleDoublePress(Hit >= 0 ? Hit : -1, GMCScr.bDoubleClicked, GMCScr.bShift, ClickBtn, Connection))
		{
			GMCScr.bDoubleClicked = false; // ACS:462 doubleclick = false
			GMCScr.bQuickCrafting = false; // ACS:463 setQuickCrafting(false)
			return;
		}
		if (GMCScr.bQuickCrafting && GMCScr.QuickCraftingButton != ClickBtn)
		{
			// ACS:467-471: released a different button mid-drag -> cancel the spread, consume the release.
			GMCScr.bQuickCrafting = false;
			GMCScr.QuickCraftSlots.Reset();
			GMCScr.bSkipNextRelease = true;
			return;
		}
		if (GMCScr.bSkipNextRelease) { GMCScr.bSkipNextRelease = false; return; } // ACS:474-477: consumed
		if (GMCScr.bQuickCrafting && GMCScr.QuickCraftSlots.Num() > 0)
			MCScreen_QuickCraftToSlots(Connection); // ACS:479-480: QUICK_CRAFT header/add/end packets
		else if (GMCScr.Carried.Count > 0)
		{
			const bool bCloning = MCBoundKey(TEXT("key.pickItem")) == (ClickBtn == 0 ? EKeys::LeftMouseButton : ClickBtn == 1 ? EKeys::RightMouseButton : EKeys::MiddleMouseButton);
			const int32 In = bCloning ? 3 : ((!bOutside && GMCScr.bShift) ? 1 : 0);
			MCScreen_Click(SlotId, ClickBtn, In, Connection);
		}
		GMCScr.bQuickCrafting = false; // ACS:485 setQuickCrafting(false)
		return;
	}
	if (McInvPressedButton != 0) return;
	if (GMCHud.bAdvOpen) GMCHud.AdvScreen.bScrolling = false; // AS:182-183
	GMCGameScreens.Release();
}

void AMCUnrealPlayerController::TickMcScrQuickCraftDrag()
{
	if (GMCScr.Kind == MC_SCR_CLOSED || !Connection) return;
	if (GMCScr.Kind == MC_SCR_INVENTORY && GMCScr.bCreative) return; // creative screen has its own drag
	if (!GMCScr.bQuickCrafting) return;
	if (!IsInputKeyDown(EKeys::LeftMouseButton) && !IsInputKeyDown(EKeys::RightMouseButton) && !IsInputKeyDown(EKeys::MiddleMouseButton)) return;
	const int32 Hit = MCScreen_HitTestSlot();
	if (Hit >= 0) MCScreen_QuickCraftDragAdd(Hit);
}

// Window px -> gui px, same math as the HUD paint (MCHudWidget.cpp:67-69).
bool AMCUnrealPlayerController::MCMcGuiMouse(double& X, double& Y, int32& GuiW, int32& GuiH) const
{
	FVector2D MousePos(0, 0); const bool bCVar = TestMouse.X < 0 && CVarInvCursorX.GetValueOnGameThread() >= 0.f && CVarInvCursorY.GetValueOnGameThread() >= 0.f, bTest = bCVar || TestMouse.X >= 0;
	if (!GEngine || !GEngine->GameViewport || (!bTest && !MCGui_MousePx(MousePos))) return false;
	FVector2D WinSize; GEngine->GameViewport->GetViewportSize(WinSize);
	const FMCGuiScale S = MCGui_Scale(WinSize, WinSize);
	X = MousePos.X / S.PerPx; Y = MousePos.Y / S.PerPx;
	if (bTest) { X = bCVar ? CVarInvCursorX.GetValueOnGameThread() : TestMouse.X; Y = bCVar ? CVarInvCursorY.GetValueOnGameThread() : TestMouse.Y; }
	GuiW = S.GuiW; GuiH = S.GuiH;
	return true;
}

namespace
{
	struct FMCScrKeyEntry { FKey Key; TCHAR Base; TCHAR Shifted; };
	const FMCScrKeyEntry GMCScrKeyTable[] = {
		{ EKeys::A, TEXT('a'), TEXT('A') }, { EKeys::B, TEXT('b'), TEXT('B') }, { EKeys::C, TEXT('c'), TEXT('C') },
		{ EKeys::D, TEXT('d'), TEXT('D') }, { EKeys::E, TEXT('e'), TEXT('E') }, { EKeys::F, TEXT('f'), TEXT('F') },
		{ EKeys::G, TEXT('g'), TEXT('G') }, { EKeys::H, TEXT('h'), TEXT('H') }, { EKeys::I, TEXT('i'), TEXT('I') },
		{ EKeys::J, TEXT('j'), TEXT('J') }, { EKeys::K, TEXT('k'), TEXT('K') }, { EKeys::L, TEXT('l'), TEXT('L') },
		{ EKeys::M, TEXT('m'), TEXT('M') }, { EKeys::N, TEXT('n'), TEXT('N') }, { EKeys::O, TEXT('o'), TEXT('O') },
		{ EKeys::P, TEXT('p'), TEXT('P') }, { EKeys::Q, TEXT('q'), TEXT('Q') }, { EKeys::R, TEXT('r'), TEXT('R') },
		{ EKeys::S, TEXT('s'), TEXT('S') }, { EKeys::T, TEXT('t'), TEXT('T') }, { EKeys::U, TEXT('u'), TEXT('U') },
		{ EKeys::V, TEXT('v'), TEXT('V') }, { EKeys::W, TEXT('w'), TEXT('W') }, { EKeys::X, TEXT('x'), TEXT('X') },
		{ EKeys::Y, TEXT('y'), TEXT('Y') }, { EKeys::Z, TEXT('z'), TEXT('Z') },
		{ EKeys::Zero, TEXT('0'), TEXT(')') }, { EKeys::One, TEXT('1'), TEXT('!') }, { EKeys::Two, TEXT('2'), TEXT('@') },
		{ EKeys::Three, TEXT('3'), TEXT('#') }, { EKeys::Four, TEXT('4'), TEXT('$') }, { EKeys::Five, TEXT('5'), TEXT('%') },
		{ EKeys::Six, TEXT('6'), TEXT('^') }, { EKeys::Seven, TEXT('7'), TEXT('&') }, { EKeys::Eight, TEXT('8'), TEXT('*') },
		{ EKeys::Nine, TEXT('9'), TEXT('(') },
		{ EKeys::SpaceBar, TEXT(' '), TEXT(' ') },
		{ EKeys::Slash, TEXT('/'), TEXT('?') }, { EKeys::Period, TEXT('.'), TEXT('>') }, { EKeys::Comma, TEXT(','), TEXT('<') },
		{ EKeys::Hyphen, TEXT('-'), TEXT('_') }, { EKeys::Equals, TEXT('='), TEXT('+') }, { EKeys::Semicolon, TEXT(';'), TEXT(':') },
		{ EKeys::Apostrophe, TEXT('\''), TEXT('"') }, { EKeys::Backslash, TEXT('\\'), TEXT('|') },
		{ EKeys::LeftBracket, TEXT('['), TEXT('{') }, { EKeys::RightBracket, TEXT(']'), TEXT('}') },
	};
}

// The FMCEditBox key code of an editing key, -1 for any other key.
static int32 MCBoxVk(const FKey& Key, bool bCtrl)
{
	int32 Vk = -1;
	if (Key == EKeys::BackSpace) Vk = 8;
	else if (Key == EKeys::Delete) Vk = 127;
	else if (Key == EKeys::Home) Vk = 1073741898;
	else if (Key == EKeys::End) Vk = 1073741901;
	else if (Key == EKeys::Right) Vk = 1073741903;
	else if (Key == EKeys::Left) Vk = 1073741904;
	else if (Key == EKeys::Down) Vk = 1073741905;
	else if (Key == EKeys::Up) Vk = 1073741906;
	else if (Key == EKeys::PageUp) Vk = 1073741899;
	else if (Key == EKeys::PageDown) Vk = 1073741902;
	else if (Key == EKeys::Enter) Vk = 13;
	else if (bCtrl && (Key == EKeys::A || Key == EKeys::C || Key == EKeys::V || Key == EKeys::X))
		Vk = Key == EKeys::A ? 97 : Key == EKeys::C ? 99 : Key == EKeys::V ? 118 : 120; // IWM:66-79 shortcutKeys 'a','c','v','x'
	return Vk;
}

bool MCKey_Is(const FKey& Key, const TCHAR* OptionName);

// Key routing to the open book / sign. Book takes GLFW Vk codes (the FMCChat::Key mapping,
// MCHudChat.cpp:212-215, which FMCEditBox/BookKey speak); sign takes Windows VKs (FMCSignScreen::Key,
// MCSignScreen.cpp:236-264). Characters follow the chat leaf gate (MCMainMenu.cpp:256-260):
// Ctrl+key is a shortcut (handled above), Ctrl alone suppresses charTyped.
void AMCUnrealPlayerController::MCBindAnyKey(FKey Key)
{
	if (GMCMenuOptionsOpen) { if (GMCMenuOptions.Page == FMCOptionsScreens::EPage::KeyBinds && GMCMenuKeyBinds.SelectedKey >= 0) GMCMenuKeyBinds.KeyPressed(Key); return; }
	if (GMCGameScreens.Kind == FMCGameScreens::EKind::Options && GMCGameScreens.Options.Page == FMCOptionsScreens::EPage::KeyBinds && GMCGameScreens.KeyBinds.SelectedKey >= 0) GMCGameScreens.KeyBinds.KeyPressed(Key);
}

void AMCUnrealPlayerController::MCScreenKey(FKey Key)
{
	if (McDebugKeyFrame == GFrameCounter) return;
	if (GMCMenuOptionsOpen)
	{
		if (GMCMenuOptions.Page == FMCOptionsScreens::EPage::KeyBinds && GMCMenuKeyBinds.SelectedKey >= 0) GMCMenuKeyBinds.KeyPressed(Key);
		return;
	}
	if (GMCBootState != EMCBootState::Playing && !(GMCBootState == EMCBootState::Joining && GMCGameScreens.Kind != FMCGameScreens::EKind::None && GMCGameScreens.Kind != FMCGameScreens::EKind::Connect && !MCMenu_WantsKeys())) return; // the configuration phase has dialogs and the resource pack question
	const bool bShift = IsInputKeyDown(EKeys::LeftShift) || IsInputKeyDown(EKeys::RightShift);
	const bool bCtrl = (IsInputKeyDown(EKeys::LeftControl) || IsInputKeyDown(EKeys::RightControl)) && !(IsInputKeyDown(EKeys::LeftAlt) || IsInputKeyDown(EKeys::RightAlt));
	if (GMCGameScreens.Kind == FMCGameScreens::EKind::Options && GMCGameScreens.Options.Page == FMCOptionsScreens::EPage::KeyBinds
		&& GMCGameScreens.KeyBinds.SelectedKey >= 0) { GMCGameScreens.KeyBinds.KeyPressed(Key); return; }
	if (GMCDeathOpen)
	{
		if (DeathWidget) DeathWidget->HandleDeathKey(Key, bShift);
		return;
	}
	if (GMCGameScreens.Kind == FMCGameScreens::EKind::Pause)
	{
		FMCPauseScreen& PauseScr = GMCGameScreens.Pause;
		PauseScr.bKeyboardNav = true; // the last input type becomes keyboard (AW:223-230 isHighlighted)
		if (Key == EKeys::Tab) PauseScr.Nav.Tab(!bShift);
		else if (Key == EKeys::Right) PauseScr.Nav.Arrow(3);
		else if (Key == EKeys::Left) PauseScr.Nav.Arrow(2);
		else if (Key == EKeys::Down) PauseScr.Nav.Arrow(1);
		else if (Key == EKeys::Up) PauseScr.Nav.Arrow(0);
		else if (Key == EKeys::Enter || Key == EKeys::SpaceBar)
		{
			const int32 PIdx = PauseScr.Nav.PressSelection();
			if (PIdx >= 0)
			{
				MCSoundManager::PlayUi(); // playDownSound(UI_BUTTON_CLICK) + onPress (AB:64-67)
				const FMCFocusItem PItem = PauseScr.Nav.Items[PIdx];
				// Routed through the very click dispatch the mouse uses (FMCGameScreens::Click, MCGameScreens.cpp:496-514):
				// the focused button's centre lies inside its own rectangle and outside every other (the grid columns do not
				// overlap), so the same onPress runs — including the custom-options button's showDialog (PS:197).
				GMCGameScreens.Click((double)PItem.X + PItem.W / 2.0, (double)PItem.Y + PItem.H / 2.0, 0);
				PauseScr.bKeyboardNav = true; // the input was the keyboard, not a mouse click (AW:223-230); Click cleared it
			}
		}
		return;
	}
	if (GMCGameScreens.Kind == FMCGameScreens::EKind::InBed)
	{
		if (Key == EKeys::Enter) { GMCGameScreens.Key(Key, bShift, bCtrl); return; }
		if (Key == EKeys::BackSpace || Key == EKeys::Delete || Key == EKeys::Home || Key == EKeys::End
			|| Key == EKeys::Left || Key == EKeys::Right || Key == EKeys::Up || Key == EKeys::Down
			|| Key == EKeys::PageUp || Key == EKeys::PageDown)
		{ FString Out; GMCHud.Chat.Key(Key, bShift, bCtrl, Out); return; } // EditBox keys via FMCChat::Key (MCHudChat.cpp)
		if (bCtrl) return; // Ctrl+char is a shortcut, not text (IWM:66-79)
		for (const FMCScrKeyEntry& E : GMCScrKeyTable)
			if (Key == E.Key) { GMCHud.Chat.Char(MCIme_TypedChar(E.Base, E.Shifted, bShift)); return; }
		return;
	}
	if (Key == EKeys::P && GMCGameScreens.Kind == FMCGameScreens::EKind::None && !GMCChatOpen && GMCScr.Kind == MC_SCR_CLOSED
		&& !GMCHud.Book.bOpen && !GMCHud.Sign.bOpen && !GMCHud.bAdvOpen && !GMCPauseSilent)
	{
		if (McKeyDown(MCDModifierKey(), TEXT("f3")) && MCKey_Is(EKeys::P, TEXT("key.debug.focusPause"))) return;
		if (!Connection) GMCHud.Chat.Add(MCPlainText(MCLang(TEXT("multiplayer.other_players.not_available"))), FMCChat::System);
		else GMCGameScreens.OpenSocial();
		return;
	}
	if (GMCGameScreens.Kind == FMCGameScreens::EKind::Social)
	{
		int32 Svk = -1;
		if (Key == EKeys::Tab) Svk = 9;
		else if (Key == EKeys::P) Svk = 80;                                       // GLFW KEY_P = 80 (InputConstants)
		else if (bCtrl)
		{
			static const FKey MCMCSocialDigits[] = { EKeys::Zero, EKeys::One, EKeys::Two, EKeys::Three, EKeys::Four, EKeys::Five, EKeys::Six, EKeys::Seven, EKeys::Eight, EKeys::Nine };
			for (int32 d = 0; d < 10; ++d) if (Key == MCMCSocialDigits[d]) { Svk = 48 + d; break; } // Ctrl+0..9 (GLFW '0'..'9' = 48..57)
		}
		else Svk = MCBoxVk(Key, bCtrl);                                           // the search box edit keys
		if (Svk >= 0 && GMCGameScreens.Social.Key(Svk, bShift, bCtrl)) return;
		if (bCtrl) return;
		for (const FMCScrKeyEntry& E : GMCScrKeyTable)
			if (Key == E.Key) { GMCGameScreens.Social.Char(MCIme_TypedChar(E.Base, E.Shifted, bShift)); return; }
	}
	if (GMCGameScreens.Kind == FMCGameScreens::EKind::WorldOptions || GMCGameScreens.Kind == FMCGameScreens::EKind::DebugOptions || GMCGameScreens.Kind == FMCGameScreens::EKind::EnvAttributes || GMCGameScreens.Kind == FMCGameScreens::EKind::Friends
		|| GMCGameScreens.Kind == FMCGameScreens::EKind::Restrictions || GMCGameScreens.Kind == FMCGameScreens::EKind::ConfirmLink || GMCGameScreens.Kind == FMCGameScreens::EKind::ConfirmCommand
		|| GMCGameScreens.Kind == FMCGameScreens::EKind::GameRules || GMCGameScreens.Kind == FMCGameScreens::EKind::GameRulesDiscard)
	{
		const FMCGameScreens::EKind Was = GMCGameScreens.Kind;
		if (GMCGameScreens.Key(Key, bShift, bCtrl) && (Key != EKeys::SpaceBar || GMCGameScreens.Kind != Was)) return;
		if (bCtrl) return;
		for (const FMCScrKeyEntry& E : GMCScrKeyTable)
			if (Key == E.Key) { GMCGameScreens.Char(MCIme_TypedChar(E.Base, E.Shifted, bShift)); return; }
	}
	// The options pages (focus with Tab and the arrows, the search boxes of the language and pack pages) and the test block screens.
	if ((GMCGameScreens.Kind == FMCGameScreens::EKind::Options && GMCGameScreens.Options.Page != FMCOptionsScreens::EPage::KeyBinds) || GMCGameScreens.Kind == FMCGameScreens::EKind::BlockForm)
	{
		if (Key == EKeys::Escape && GMCGameScreens.Kind != FMCGameScreens::EKind::Options) return; // the Escape action closes it; closed here, that action opened the pause menu as well
		const FMCGameScreens::EKind Was = GMCGameScreens.Kind; const bool bUsed = GMCGameScreens.Key(Key, bShift, bCtrl); if ((bUsed && Key != EKeys::SpaceBar) || bCtrl || GMCGameScreens.Kind != Was) return;
		for (const FMCScrKeyEntry& E : GMCScrKeyTable) if (Key == E.Key) { GMCGameScreens.Char(MCIme_TypedChar(E.Base, E.Shifted, bShift)); return; } // only a focused box takes it
		return;
	}

	if (GMCGameScreens.Kind == FMCGameScreens::EKind::Dialog)
	{
		int32 Dvk = -1;
		if (Key == EKeys::Tab) Dvk = 9;
		else if (Key == EKeys::Enter) Dvk = 40;                                   // RETURN is a selection key in the dialog (MCDialogInput.cpp:208), not the edit box 13
		else if (Key == EKeys::SpaceBar) Dvk = 44;
		else Dvk = MCBoxVk(Key, bCtrl);
		if (Dvk >= 0) GMCGameScreens.Dialog.Key(Dvk, bShift, bCtrl);
		if (bCtrl) return;
		for (const FMCScrKeyEntry& E : GMCScrKeyTable)
			if (Key == E.Key) { GMCGameScreens.Dialog.Char(MCIme_TypedChar(E.Base, E.Shifted, bShift)); return; }
	}
	if (GMCGameScreens.Kind == FMCGameScreens::EKind::Win && GMCGameScreens.bWinOpen)
	{
		int32 Wk = -1;
		if (Key == EKeys::Up) Wk = 82;
		else if (Key == EKeys::SpaceBar) Wk = 32;                                 // space -> speedupActive (WS:97-98)
		else if (Key == EKeys::LeftControl) Wk = 1073742048;                      // LCONTROL (WS:95-96)
		else if (Key == EKeys::RightControl) Wk = 1073742052;                     // RCONTROL
		if (Wk >= 0) { GMCGameScreens.Win.Key(Wk, true); return; }
	}
	if (GMCGameScreens.Kind == FMCGameScreens::EKind::Stats)
	{
		FMCStatsScreen& St = GMCGameScreens.Stats;
		auto MCStatsTabActive = [&St](int32 StI) { return StI == 0 || (!St.bLoading && (StI == 1 ? St.ItemRows.Num() : St.MobRows.Num()) > 0); };
		static const FKey MCStatsDigits[] = { EKeys::Zero, EKeys::One, EKeys::Two, EKeys::Three, EKeys::Four, EKeys::Five, EKeys::Six, EKeys::Seven, EKeys::Eight, EKeys::Nine };
		int32 StTarget = -1;
		if (bCtrl)
		{
			for (int32 StD = 0; StD < 10; ++StD) if (Key == MCStatsDigits[StD]) { StTarget = ((StD - 1) % 10 + 10) % 10; break; }
			if (StTarget >= 0) StTarget = FMath::Clamp(StTarget, 0, 2);
		}
		if (bCtrl && Key == EKeys::Tab)
		{
			const int32 StStep = bShift ? -1 : 1;
			int32 StIdx = ((St.Tab + StStep + 3) % 3 + 3) % 3;
			while (StIdx != St.Tab && !MCStatsTabActive(StIdx)) StIdx = ((StIdx + StStep + 3) % 3 + 3) % 3;
			if (MCStatsTabActive(StIdx)) StTarget = StIdx;
		}
		if (StTarget >= 0 && StTarget != St.Tab) { St.Tab = StTarget; MCSoundManager::PlayUi(); }
		return;
	}
	if (GMCScr.Kind == MC_SCR_INVENTORY && GMCScr.bCreative)
	{
		double MX = 0, MY = 0; int32 GW = 0, GH = 0;
		if (!MCMcGuiMouse(MX, MY, GW, GH)) return;
		const int32 GX = (int32)MX, GY = (int32)MY;
		using FCr = FMCCreativeScreen; int32 EK = Key == EKeys::Up ? FCr::EK_UP : Key == EKeys::Down ? FCr::EK_DOWN : -1; static const TPair<const TCHAR*, int32> CrKeys[] = { { TEXT("key.chat"), FCr::EK_CHAT }, { TEXT("key.swapOffhand"), FCr::EK_OFFHAND }, { TEXT("key.pickItem"), FCr::EK_PICK }, { TEXT("key.drop"), FCr::EK_DROP } };
		for (const auto& K : CrKeys) if (EK < 0 && Key == MCBoundKey(K.Key)) EK = K.Value; for (int32 I = 0; I < 9 && EK < 0; ++I) if (Key == MCBoundKey(*FString::Printf(TEXT("key.hotbar.%d"), I + 1))) EK = FCr::EK_DIGIT_1 + I;
		if (EK >= 0) GMCScr.Creative.Key(EK, bCtrl, GX, GY, GW, GH);
		if (Connection) MCCreativeSendRuns(this, Connection); // runs queued THROW / hotbar-swap calls; empty otherwise
		FMCCreativeScreen& Cr = GMCScr.Creative;
		if (!Cr.CapturesInput()) return;
		if (const int32 BoxVk = MCBoxVk(Key, bCtrl); BoxVk >= 0 && BoxVk != 13)
		{
			FString Clip; if (BoxVk == 118) FPlatformApplicationMisc::ClipboardPaste(Clip);
			const FString Had = Cr.Search.Value, HadClip = Clip;
			Cr.Search.Key(BoxVk, bShift, bCtrl, Clip);
			if (BoxVk != 118 && Clip != HadClip) FPlatformApplicationMisc::ClipboardCopy(*Clip);
			if (Cr.Search.Value != Had) Cr.ScrollOffs = 0.0f;
			return;
		}
		if (bCtrl) return; // Ctrl+char is a shortcut, not text (IWM:66-79)
		for (const FMCScrKeyEntry& E : GMCScrKeyTable)
			if (Key == E.Key) { GMCScr.Creative.Char(MCIme_TypedChar(E.Base, E.Shifted, bShift)); return; }
		return;
	}
	if (GMCScr.Kind != MC_SCR_CLOSED && Connection) // a container page
	{
		const FMCScrKeyEntry* Typed = nullptr; for (const FMCScrKeyEntry& E : GMCScrKeyTable) if (Key == E.Key) { Typed = &E; break; }
		if (MCScreen_Key(Key, MCBoxVk(Key, bCtrl), Typed ? MCIme_TypedChar(Typed->Base, Typed->Shifted, bShift) : 0, bShift, bCtrl, WasInputKeyJustPressed(Key))) return;
	}
	int32 Vk = -1;
	if (GMCHud.Book.bOpen)
	{
		Vk = MCBoxVk(Key, bCtrl);
		if (Vk >= 0) { GMCHud.Book.Key(Vk, bShift, bCtrl); return; }
		if (bCtrl) return; // Ctrl+char is a shortcut, not text (IWM:66-79)
		for (const FMCScrKeyEntry& E : GMCScrKeyTable)
			if (Key == E.Key) { GMCHud.Book.Char(MCIme_TypedChar(E.Base, E.Shifted, bShift)); return; }
		return;
	}
	if (GMCHud.Sign.bOpen)
	{
		if (Key == EKeys::BackSpace) Vk = 8;
		else if (Key == EKeys::Delete) Vk = 46;
		else if (Key == EKeys::Home) Vk = 33;
		else if (Key == EKeys::End) Vk = 35;
		else if (Key == EKeys::Right) Vk = 39;
		else if (Key == EKeys::Left) Vk = 37;
		else if (Key == EKeys::Enter) Vk = 13;
		else if (Key == EKeys::Tab) Vk = 9;
		else if (Key == EKeys::Up) Vk = 1073741906;      // to the line above
		else if (Key == EKeys::Down) Vk = 1073741905;
		else if (Key == EKeys::PageUp) Vk = 1073741899;
		else if (Key == EKeys::PageDown) Vk = 1073741902;
		else if (bCtrl && (Key == EKeys::A || Key == EKeys::C || Key == EKeys::V || Key == EKeys::X))
			Vk = Key == EKeys::A ? 65 : Key == EKeys::C ? 67 : Key == EKeys::V ? 86 : 88; // VK_A/C/V/X (MCSignScreen.cpp:253-264)
		if (Vk >= 0) { GMCHud.Sign.Type(Vk, bShift, bCtrl); return; }
		if (bCtrl) return;
		for (const FMCScrKeyEntry& E : GMCScrKeyTable)
			if (Key == E.Key) { GMCHud.Sign.Char(MCIme_TypedChar(E.Base, E.Shifted, bShift)); return; }
	}
}

void AMCUnrealPlayerController::McTestSlotKey(int32 N)
{
	if (N == 9) MCHotbarNext(); else if (N == 10) MCHotbarPrev(); else if (N == 11) { MCInvClickSwap(); MCPickItemKey(); MCSpectatorHotbarKey(); } else MCCombatSelectSlot(N);
}

void AMCUnrealPlayerController::McTestKey(const FKey& Key)
{
	if (Key == EKeys::L) MCAdvToggleKey();
	else if (Key == EKeys::Escape) MCInvCloseKey();
	else if (Key == EKeys::E && !McScreenAny()) MCInvToggleInventory();
	else MCScreenKey(Key);
}

void AMCUnrealPlayerController::MCChatToggleKey()
{
	if (GMCBootState != EMCBootState::Playing) return;
	if (GMCScr.Kind != MC_SCR_CLOSED) return; // inventory screen owns the keyboard
	if (McScreenAny()) return;
	if (McKeyDown(MCDModifierKey(), TEXT("f3")) && MCKey_Is(EKeys::T, TEXT("key.debug.reloadResourcePacks"))) return;
	MCMenu_OpenChat(FString());
}
void AMCUnrealPlayerController::MCCommandKey()
{
	if (McScreenAny()) return;
	if (GMCBootState == EMCBootState::Playing && GMCScr.Kind == MC_SCR_CLOSED) MCMenu_OpenChat(TEXT("/"));
}
void AMCUnrealPlayerController::MCHideHudKey() { if (GMCBootState == EMCBootState::Playing && !GMCChatOpen && !McScreenAny()) GMCHud.bHidden = !GMCHud.bHidden; }
static FMCScrollWheel GMcWheel;
void AMCUnrealPlayerController::MCWheelTurned(double ScaledY)
{
	if (GMCScr.Kind != MC_SCR_CLOSED)
	{
		static double Rows = 0.0; Rows += ScaledY; const int32 Whole = (int32)Rows; Rows -= Whole; // the container lists scroll by whole rows of mc.gui.scroll, +1 = down (MCScreenWidget NativeTick)
		if (Whole) MCScreen_Wheel(0.0, -Whole);
		return;
	}
	if (McScreenAny() || !Connection || !Connection->IsInPlay()) return;
	MCWheelNotches(0.0, ScaledY);
}
void AMCUnrealPlayerController::MCWheelNotches(double ScaledX, double ScaledY) // through the hotbar; a spectator without an open menu changes how fast one flies
{
	const FIntPoint Whole = GMcWheel.Add(ScaledX, ScaledY); if (Whole.X == 0 && Whole.Y == 0) return; const int32 By = FMCScrollWheel::Turn(Whole); if (!GMCPlayer.bSpectator) MCCombatSelectSlot((FMath::Max(0, McLastSlot) + (By > 0 ? 8 : By < 0 ? 1 : 0)) % 9); else if (!MCSpectatorGui_Wheel(*Connection, By)) { float& Speed = GMCPlayer.AbilityFlySpeed; Speed = FMath::Clamp(Speed + Whole.Y / 200.0f, 0.0f, 0.2f); }
}

void AMCUnrealPlayerController::MCHotbarNext() { MCWheelEvent(-1.0); }
void AMCUnrealPlayerController::MCHotbarPrev() { MCWheelEvent(1.0); }
void AMCUnrealPlayerController::MCWheelEventX(double XOffset) // onScroll(x, 0): of all screens only the advancements and a bundle under the mouse look at x
{
	const double ScaledX = (GMCOptions.Get(TEXT("discrete_mouse_scroll")) != 0.0 ? FMath::Sign(XOffset) : XOffset) * GMCOptions.Get(TEXT("mouseWheelSensitivity")); if (ScaledX == 0.0 || !Connection || !Connection->IsInPlay()) return;
	if (GMCHud.bAdvOpen) { GMCHud.AdvScreen.Wheel(ScaledX, 0.0); return; }
	if (GMCScr.Kind == MC_SCR_INVENTORY && GMCScr.bCreative) { double MX = 0, MY = 0; int32 GW = 0, GH = 0; if (MCMcGuiMouse(MX, MY, GW, GH)) GMCScr.Creative.WheelBundle((int32)MX, (int32)MY, ScaledX, 0.0, GW, GH); return; }
	if (GMCScr.Kind != MC_SCR_CLOSED) { MCScreen_Wheel(ScaledX, 0); return; }
	if (!McScreenAny() && !GMCGameModeSwitcher.bOpen && !MCChatTakesInput()) MCWheelNotches(ScaledX, 0.0);
}
void AMCUnrealPlayerController::MCWheelEvent(double YOffset)
{
	const double ScaledY = (GMCOptions.Get(TEXT("discrete_mouse_scroll")) != 0.0 ? FMath::Sign(YOffset) : YOffset) * GMCOptions.Get(TEXT("mouseWheelSensitivity"));
	if (MCMenu_Wheel(ScaledY)) return; // not in a world
	if (GMCGameModeSwitcher.bOpen) return;
	if (MCChatTakesInput() || GMCGameScreens.Kind == FMCGameScreens::EKind::InBed) { GMCHud.Chat.Wheel(ScaledY, IsInputKeyDown(EKeys::LeftShift) || IsInputKeyDown(EKeys::RightShift)); return; }
	if (GMCHud.bAdvOpen) { GMCHud.AdvScreen.Wheel(0.0, ScaledY); return; }
	if (GMCGameScreens.Kind != FMCGameScreens::EKind::None || GMCDeathOpen) { GMCGameScreens.Wheel(ScaledY); return; } // routes by Kind
	if (GMCScr.Kind == MC_SCR_INVENTORY && GMCScr.bCreative) { double MX = 0, MY = 0; int32 GW = 0, GH = 0; if (MCMcGuiMouse(MX, MY, GW, GH) && GMCScr.Creative.WheelBundle((int32)MX, (int32)MY, 0.0, ScaledY, GW, GH)) return; } // super.mouseScrolled (CMIS:725): the bundle under the mouse comes first
	if (GMCScr.Kind == MC_SCR_INVENTORY && GMCScr.bCreative && GMCScr.Creative.Items
		&& GMCScr.Creative.Tab != FMCCreativeScreen::INVENTORY_TAB && GMCScr.Creative.Items(GMCScr.Creative.Tab).Num() > 45)
	{
		double MX = 0, MY = 0; int32 GW = 0, GH = 0;
		if (MCMcGuiMouse(MX, MY, GW, GH)) { GMCScr.Creative.Scroll((int32)MX, (int32)MY, ScaledY, GW, GH); return; }
	}
	MCWheelTurned(ScaledY);
}

static void MCQuickActionsShowDialog(UMCConnection* Conn) // the server's dialog for the quick action key, or the list of them if there are several
{
	const TArray<int32>* Ids = GMCTags.Find(TEXT("minecraft:dialog"), TEXT("minecraft:quick_actions")); const auto* All = Conn->Registries.Find(TEXT("minecraft:dialog")); if (!Ids || !All || !Ids->Num()) return; FNbtTag Name; Name.Type = ENbtType::String; Name.Str = Ids->Num() > 1 ? FString(TEXT("minecraft:quick_actions")) : All->IsValidIndex((*Ids)[0]) ? (*All)[(*Ids)[0]].Key : FString(); if (FMCDialogData D; FMCDialogData::Read(Name, &Conn->Registries, D)) GMCGameScreens.ShowDialog(MoveTemp(D));
}

void MCToggleFriendsKey()
{
	if (GMCMenuFriends.bOpen) { if (GMCMenuFriends.TypingNow() || GMCMenuFriends.CoversBackground()) return; if (GMCMenuFriends.OnClose) GMCMenuFriends.OnClose(); else GMCMenuFriends.bOpen = false; return; }
	if (GMCChatOpen || GMCHud.Book.bOpen || GMCHud.Sign.bOpen || GMCScr.Kind != MC_SCR_CLOSED) return;
	if (GMCBootState == EMCBootState::Playing)
	{
		if (GMCGameScreens.Kind != FMCGameScreens::EKind::None && GMCGameScreens.Kind != FMCGameScreens::EKind::Pause) return;
	}
	else if (GMCMenuScreen != EMCMenuScreen::Title) return;
	if (GMCMenuOptionsOpen || GMCMenuWarningOpen || GMCMenuCodeOfConductOpen || GMCMenuDisconnectOpen || GMCMenuOnboardingOpen
		|| GMCMenuSafeModeFailedOpen || GMCMenuErrorOpen || GMCMenuDatapackFailureOpen || GMCMenuOutOfMemoryOpen) return;
	GMCMenuFriends.OnClose = []() { GMCMenuFriends.bOpen = false; }; // FOS:212-214 onClose (as MCMainMenu.cpp:2375)
	GMCMenuFriends.Open();
}

void AMCUnrealPlayerController::MCWorldActivatorKey(FKey Key)
{
	if (GMCBootState != EMCBootState::Playing) return;
	if (MCKey_Is(Key, TEXT("key.fullscreen")))
	{
		if (!McKeyDown(MCDModifierKey(), TEXT("f3"))) MCToggleFullscreen();
		return;
	}
	if (MCKey_Is(Key, TEXT("key.screenshot")))
	{
		if (!McKeyDown(MCDModifierKey(), TEXT("f3"))) MCScreenshotGrab(IsInputKeyDown(EKeys::LeftShift) || IsInputKeyDown(EKeys::RightShift));
		return;
	}
	if (MCKey_Is(Key, TEXT("key.friends")))
	{
		if (!McKeyDown(MCDModifierKey(), TEXT("f3"))) MCToggleFriendsKey();
		return;
	}
	if (Key == EKeys::B && (IsInputKeyDown(EKeys::LeftControl) || IsInputKeyDown(EKeys::RightControl))
		&& GMCNarrator.IsActive() && GMCOptions.Get(TEXT("narratorHotkey")) != 0.0
		&& !GMCChatOpen && !(GMCScr.Kind != MC_SCR_CLOSED && (GMCScr.AnvilBox.bFocused || GMCScr.Book.SearchBox.bFocused)))
	{
		FMCOption* Narr = GMCOptions.Find(TEXT("narrator"));
		if (Narr)
		{
			Narr->Value = FMath::Fmod(Narr->Value + 1.0, 4.0);
			GMCOptions.Save(FPaths::ProjectSavedDir() / TEXT("options.txt"));
			GMCNarrator.UpdateNarratorStatus((int32)Narr->Value);
		}
	}
	if (GMCDeathOpen) return;
	if (GMCGameScreens.Kind != FMCGameScreens::EKind::None || GMCChatOpen || GMCScr.Kind != MC_SCR_CLOSED
		|| GMCHud.Book.bOpen || GMCHud.Sign.bOpen || GMCHud.bAdvOpen || GMCPauseSilent || MCPacks_OverlayUp()) return;
	if (McKeyDown(MCDModifierKey(), TEXT("f3")))
	{
		for (const FMCKeyMapping& DMap : GMCOptions.Keys)
		{
			if (!DMap.Name.StartsWith(TEXT("key.debug."))) continue;
			if (DMap.Name == TEXT("key.debug.modifier") || DMap.Name == TEXT("key.debug.overlay") || DMap.Name == TEXT("key.debug.crash")) continue;
			if (MCKey_Is(Key, *DMap.Name)) return;
		}
	}
	if (MCKey_Is(Key, TEXT("key.smoothCamera"))) bMcSmoothCamera = !bMcSmoothCamera;
	if (MCKey_Is(Key, TEXT("key.toggleSpectatorShaderEffects"))) MCToggleSpectatorPostEffect();
	if (MCKey_Is(Key, TEXT("key.quickActions")) && Connection && Connection->IsInPlay()) MCQuickActionsShowDialog(Connection);
}

void AMCUnrealPlayerController::MCTogglePerspective()
{
	if (GMCBootState == EMCBootState::Playing && (GMCChatOpen || McScreenAny() || GMCScr.Kind != MC_SCR_CLOSED || GMCDeathOpen || MCPacks_OverlayUp()))
	{
		if (GMCOptions.Get(TEXT("perspectiveWhileTyping")) == 0.0 || GMCGameScreens.Kind != FMCGameScreens::EKind::None || GMCGameScreens.bDisconnected || GMCDeathOpen || MCPacks_OverlayUp()) return; const FMCKeyMapping* K = GMCOptions.FindKey(TEXT("key.togglePerspective")); // our own option: also in the chat, but never with a key that types something
		if (!K || !K->Key.StartsWith(TEXT("key.keyboard.f")) || !FChar::IsDigit(K->Key.Len() > 14 ? K->Key[14] : TEXT('x'))) return;
	}
	const bool PrevFirst = (McCameraType == 0);
	McCameraType = (McCameraType + 1) % 3;
	GMCameraType = McCameraType;
	if (PrevFirst != (McCameraType == 0))
	{
		const TCHAR* F5CamType = nullptr;
		if (McCameraType == 0 && Connection && GMCPlayer.CameraEntityId != 0)
		{
			const FMCEntityRecord* F5Ent = GMCPlayer.CameraEntityId == Connection->JoinGamePlayerId
				? &Connection->Self : Connection->EntityStore.Find(GMCPlayer.CameraEntityId);
			if (F5Ent) F5CamType = *F5Ent->TypeName;
		}
		MCCheckEntityPostEffect(F5CamType);
	}
	UE_LOG(LogMCUnreal, Log, TEXT("CAMERA type %d"), McCameraType);
}

void AMCUnrealPlayerController::MCToggleSpectatorPostEffect()
{
	bMcSpectatedPostEffectActive = !bMcSpectatedPostEffectActive;
}

void AMCUnrealPlayerController::MCCheckEntityPostEffect(const TCHAR* CamTypeName)
{
	if (!CamTypeName) { McSpectatedPostEffect.Empty(); bMcSpectatedPostEffectActive = false; return; }
	if (FString(CamTypeName).EndsWith(TEXT("creeper"))) { McSpectatedPostEffect = TEXT("creeper"); bMcSpectatedPostEffectActive = true; }
	else if (FString(CamTypeName).EndsWith(TEXT("spider"))) { McSpectatedPostEffect = TEXT("spider"); bMcSpectatedPostEffectActive = true; }
	else if (FString(CamTypeName).EndsWith(TEXT("enderman"))) { McSpectatedPostEffect = TEXT("invert"); bMcSpectatedPostEffectActive = true; }
	else { McSpectatedPostEffect.Empty(); bMcSpectatedPostEffectActive = false; }
}

static TWeakObjectPtr<APostProcessVolume> GSMCSpectatorPostVolume;
static TWeakObjectPtr<UMaterialInstanceDynamic> GMCSPeBlendable; // the rooted instance carrying the Effect scalar

void AMCUnrealPlayerController::MCUpdateSpectatorPostEffect()
{
	static TSet<FString> McLoggedUnknownPostEffects;
	// Identifier path of a wire id ("namespace:path"); "" when this project has no shader for it.
	auto McMapPostEffectId = [](const FString& FullId) -> FString // static set: no simple capture allowed (C3495), reachable directly
	{
		const int32 PeColon = FullId.Find(TEXT(":"));
		const FString PePath = PeColon != INDEX_NONE ? FullId.RightChop(PeColon + 1) : FullId;
		if (PePath == TEXT("creeper") || PePath == TEXT("spider") || PePath == TEXT("invert")) return PePath; // the effects below
		if (!McLoggedUnknownPostEffects.Contains(PePath))
		{
			McLoggedUnknownPostEffects.Add(PePath);
			UE_LOG(LogMCUnreal, Log, TEXT("POST_EFFECTS: no shader for '%s', ignored"), *PePath);
		}
		return FString();
	};
	FString McEffectId = McMapPostEffectId(TEXT("minecraft:end_of_frame"));
	for (const FString& McServerId : MCPostEffects::GetActive())
	{
		const FString McMapped = McMapPostEffectId(McServerId);
		if (!McMapped.IsEmpty()) McEffectId = McMapped;
	}
	if (!McSpectatedPostEffect.IsEmpty() && bMcSpectatedPostEffectActive) McEffectId = McSpectatedPostEffect;
	const bool bWant = !McEffectId.IsEmpty();
	UWorld* W = GetWorld();
	if (!bWant) { if (GSMCSpectatorPostVolume.IsValid()) GSMCSpectatorPostVolume->Destroy(); return; }
	if (!GSMCSpectatorPostVolume.IsValid() && W)
	{
		FActorSpawnParameters SP; SP.ObjectFlags = RF_Transient;
		GSMCSpectatorPostVolume = W->SpawnActor<APostProcessVolume>(APostProcessVolume::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, SP);
		if (!GSMCSpectatorPostVolume.IsValid()) return;
		GSMCSpectatorPostVolume->bUnbound = true;   // applies everywhere like the vanilla post chain
		GSMCSpectatorPostVolume->bEnabled = true;   // PostProcessVolume.h:48
		GSMCSpectatorPostVolume->BlendWeight = 1.0f; // PostProcessVolume.h:44 full effect while the F4 flag is on
		if (!GMCSPeBlendable.IsValid())
		{
			if (UMaterialInterface* McPeMat = MCPostEffects::GetSpectatorMaterial())
			{
				GMCSPeBlendable = UMaterialInstanceDynamic::Create(McPeMat, GetTransientPackage());
				GMCSPeBlendable->AddToRoot();
			}
		}
		if (GMCSPeBlendable.IsValid()) GSMCSpectatorPostVolume->Settings.AddBlendable(GMCSPeBlendable.Get(), 1.0f); // the one blendable of the volume, MCOutline.cpp:82 precedent
	}
	if (!GSMCSpectatorPostVolume.IsValid() || !GMCSPeBlendable.IsValid()) return;
	const float McPeEffect = McEffectId == TEXT("creeper") ? 0.0f : McEffectId == TEXT("spider") ? 1.0f : 2.0f; // 0 creeper, 1 spider, 2 invert (MCPostEffects.h)
	static float McPeApplied = -1.0f; // the last Effect pushed into the instance; the blendable pointer itself never changes
	if (McPeApplied != McPeEffect) { GMCSPeBlendable->SetScalarParameterValue(TEXT("Effect"), McPeEffect); McPeApplied = McPeEffect; }
}

// Hidden test runs have no F5 key press.
static FAutoConsoleCommand MCTestHitboxCmd(TEXT("mc.test.hitboxes"), TEXT("Toggles the entity hit boxes like F3+B."), FConsoleCommandDelegate::CreateStatic([]() { GMCRenderHitboxes = !GMCRenderHitboxes; }));
static FAutoConsoleCommandWithWorld MCTestF5Cmd(TEXT("mc.test.f5"), TEXT("Cycles the camera type like the F5 key."),
	FConsoleCommandWithWorldDelegate::CreateStatic([](UWorld* W) { if (AMCUnrealPlayerController* PC = W ? Cast<AMCUnrealPlayerController>(W->GetFirstPlayerController()) : nullptr) PC->MCTogglePerspective(); }));

static FAutoConsoleCommandWithWorldAndArgs MCTestComboCmd(TEXT("mc.test.combo"), TEXT("mc.test.combo F3 C - real key events: all go down in order, then up in reverse."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateStatic([](const TArray<FString>& Args, UWorld* W)
	{
		APlayerController* PC = W ? W->GetFirstPlayerController() : nullptr; if (!PC) return;
		for (int32 i = 0; i < Args.Num(); ++i) PC->InputKey(FInputKeyEventArgs::CreateSimulated(FKey(*Args[i]), IE_Pressed, 1.0f));
		TArray<FString> Keys = Args; FTimerHandle H; // up a moment later, so that at least one input tick sees them down
		W->GetTimerManager().SetTimer(H, FTimerDelegate::CreateWeakLambda(PC, [PC, Keys]() { for (int32 i = Keys.Num() - 1; i >= 0; --i) PC->InputKey(FInputKeyEventArgs::CreateSimulated(FKey(*Keys[i]), IE_Released, 0.0f)); }), 0.15f, false);
	}));
static FAutoConsoleCommandWithWorldAndArgs MCTestSeqCmd(TEXT("mc.test.seq"), TEXT("mc.test.seq @120,80 +LeftMouseButton @140,80 -LeftMouseButton - GUI cursor, key down, key up; one step every 70 ms."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateStatic([](const TArray<FString>& Args, UWorld* W)
	{
		APlayerController* PC = W ? W->GetFirstPlayerController() : nullptr; if (!PC) return;
		for (int32 i = 0; i < Args.Num(); ++i)
		{
			const FString S = Args[i]; FTimerHandle H;
			W->GetTimerManager().SetTimer(H, FTimerDelegate::CreateWeakLambda(PC, [PC, S]()
			{
				FString X, Y;
				if (S.StartsWith(TEXT("@")) && S.Mid(1).Split(TEXT(","), &X, &Y)) { CVarInvCursorX->Set(*X, ECVF_SetByConsole); CVarInvCursorY->Set(*Y, ECVF_SetByConsole); }
				else PC->InputKey(FInputKeyEventArgs::CreateSimulated(FKey(*S.Mid(1)), S[0] == TEXT('+') ? IE_Pressed : IE_Released, S[0] == TEXT('+') ? 1.0f : 0.0f));
			}), 0.07f * (i + 1), false);
		}
	}));
static FAutoConsoleCommandWithWorldAndArgs MCTestOptionCmd(TEXT("mc.test.option"), TEXT("mc.test.option NAME VALUE - sets one option for this run, without saving."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateStatic([](const TArray<FString>& Args, UWorld*) { if (Args.Num() == 2) { GMCOptions.Set(*Args[0], FCString::Atod(*Args[1])); UE_LOG(LogMCUnreal, Log, TEXT("OPTION %s=%g preset=%g ao=%g view=%g leaves=%g"), *Args[0], GMCOptions.Get(*Args[0]), GMCOptions.Get(TEXT("graphicsPreset")), GMCOptions.Get(TEXT("ao")), GMCOptions.Get(TEXT("renderDistance")), GMCOptions.Get(TEXT("cutoutLeaves"))); MCApplyMcOptions(); } }));
static FAutoConsoleCommandWithWorldAndArgs MCTestJoinCmd(TEXT("mc.test.join"), TEXT("mc.test.join HOST PORT - joins as the menu does, with the connect screen."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateStatic([](const TArray<FString>& Args, UWorld*) { if (Args.Num() == 2) MCMenu_RequestConnect(Args[0], FCString::Atoi(*Args[1])); }));
static FAutoConsoleCommandWithWorldAndArgs MCTestWheelCmd(TEXT("mc.test.wheel"), TEXT("mc.test.wheel N: N notches of the mouse wheel, down is positive"), FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& A, UWorld* W)
{
	AMCUnrealPlayerController* PC = W ? Cast<AMCUnrealPlayerController>(W->GetFirstPlayerController()) : nullptr; const int32 N = A.Num() ? FCString::Atoi(*A[0]) : 1;
	for (int32 i = 0; PC && i < FMath::Abs(N); ++i) { if (N > 0) PC->MCHotbarNext(); else PC->MCHotbarPrev(); }
	UE_LOG(LogMCUnreal, Log, TEXT("WHEEL slot %d"), GMCHudState.SelectedSlot);
}));
static FAutoConsoleCommandWithWorldAndArgs MCTestKeyCmd(TEXT("mc.test.key"),
	TEXT("mc.test.key NAME — one key press (L, Escape, or any MCScreenKey key) into the Q77 screen path."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateStatic([](const TArray<FString>& Args, UWorld* W)
	{
		if (Args.Num() < 1 || !W) return;
		AMCUnrealPlayerController* PC = Cast<AMCUnrealPlayerController>(W->GetFirstPlayerController());
		if (!PC) return;
		const FKey Key(*Args[0]);
		if (!Key.IsValid()) { UE_LOG(LogMCUnreal, Warning, TEXT("mc.test.key: unknown key '%s'"), *Args[0]); return; }
		if (MCMenu_TestKey(Key)) return; // a menu is open: its keyboard leaf takes the key
		PC->McTestKey(Key);
	}));
static FAutoConsoleCommandWithWorldAndArgs MCTestSlotKeyCmd(TEXT("mc.test.slotkey"), TEXT("mc.test.slotkey 0-8 - the hotbar key of that slot; 9 wheel down, 10 wheel up, 11 middle mouse"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateStatic([](const TArray<FString>& Args, UWorld* W)
	{
		if (AMCUnrealPlayerController* PC = W && Args.Num() > 0 ? Cast<AMCUnrealPlayerController>(W->GetFirstPlayerController()) : nullptr) PC->McTestSlotKey(FCString::Atoi(*Args[0]));
	}));
// Mouse events of the window system at GUI pixels, through Slate like the ones of a real mouse; the user's own mouse is not touched.
static FAutoConsoleCommandWithWorldAndArgs MCTestMouseCmd(TEXT("mc.test.mouse"), TEXT("mc.test.mouse down|up|rdown|rup|xdown|xup|twice|move|wheel X Y [NOTCHES] - one mouse event at GUI pixels, on the way a real mouse takes. twice = the second press of a double click, as Windows sends it; wheel: up is positive. double X Y = both clicks, 100 ms apart."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& A, UWorld* World)
	{
		if (A.Num() == 3 && A[0] == TEXT("double") && World)
		{
			const TCHAR* const Steps[4] = { TEXT("down"), TEXT("up"), TEXT("twice"), TEXT("up") }; for (int32 i = 0; i < 4; ++i) { const FString Line = FString::Printf(TEXT("mc.test.mouse %s %s %s"), Steps[i], *A[1], *A[2]); FTimerHandle H; World->GetTimerManager().SetTimer(H, FTimerDelegate::CreateWeakLambda(World, [World, Line] { GEngine->Exec(World, *Line); }), 0.05f * (i + 1), false); }
			return;
		}
		const TSharedPtr<SWindow> W = GEngine && GEngine->GameViewport ? GEngine->GameViewport->GetWindow() : nullptr; if (A.Num() < 3 || !W || !FSlateApplication::IsInitialized()) return;
		FVector2D Win; GEngine->GameViewport->GetViewportSize(Win); const double K = MCGui_Scale(Win, Win).PerPx; static FVector2D Last(0, 0); static TSet<FKey> Held; const FString& Do = A[0];
		const FVector2D At = FVector2D(W->GetPositionInScreen()) + FVector2D(FCString::Atod(*A[1]), FCString::Atod(*A[2])) * K; const FKey B = Do.StartsWith(TEXT("r")) ? EKeys::RightMouseButton : Do.StartsWith(TEXT("x")) ? EKeys::ThumbMouseButton2 : EKeys::LeftMouseButton;
		const bool bPress = Do == TEXT("down") || Do == TEXT("rdown") || Do == TEXT("xdown") || Do == TEXT("twice"), bUp = Do == TEXT("up") || Do == TEXT("rup") || Do == TEXT("xup"), bWheel = Do == TEXT("wheel"); if (bPress) Held.Add(B); if (bUp) Held.Remove(B); FSlateApplication& S = FSlateApplication::Get();
		static const bool bHiddenTest = FParse::Param(FCommandLine::Get(), TEXT("mcnoinput")); if (bHiddenTest) GMCTestMousePx = FVector2D(FCString::Atod(*A[1]), FCString::Atod(*A[2])) * K;
		const FPointerEvent E(0, 0, At, Last, Held, bPress || bUp ? B : bWheel ? EKeys::MouseWheelAxis : EKeys::Invalid, bWheel ? (A.Num() > 3 ? FCString::Atof(*A[3]) : 1.0f) : 0.0f, FModifierKeysState()); Last = At;
		TGuardValue<bool> Mine(GMCTestMouseEvent, true);
		const bool bUsed = Do == TEXT("twice") ? S.ProcessMouseButtonDoubleClickEvent(W->GetNativeWindow(), E) : bPress ? S.ProcessMouseButtonDownEvent(W->GetNativeWindow(), E) : bUp ? S.ProcessMouseButtonUpEvent(E) : bWheel ? S.ProcessMouseWheelOrGestureEvent(E, nullptr) : S.ProcessMouseMoveEvent(E);
		UE_LOG(LogMCUnreal, Log, TEXT("TESTMOUSE %s %s,%s used=%d attached=%d"), *A[0], *A[1], *A[2], bUsed ? 1 : 0, S.IsMouseAttached() ? 1 : 0);
	}));
// Key events of the window system, through Slate to the widget that has the keyboard focus; mc.test.key calls our own functions and proves nothing about the way there.
static FAutoConsoleCommandWithWorldAndArgs MCTestRealKeyCmd(TEXT("mc.test.realkey"), TEXT("mc.test.realkey tap|down|repeat|up KEY [shift] [ctrl], or mc.test.realkey type TEXT (\\s = a space; one letter every 50 ms, each with its key and its character) - on the way a real keyboard takes."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& A, UWorld* World)
	{
		if (A.Num() < 2 || !FSlateApplication::IsInitialized()) return; FSlateApplication& S = FSlateApplication::Get(); TGuardValue<bool> Mine(GMCTestMouseEvent, true); bool bUsed = false;
		if (A[0] == TEXT("type"))
		{
			int32 i = 0; for (const TCHAR C : A[1].Replace(TEXT("\\s"), TEXT(" ")))
			{
				FTimerHandle H; if (World) World->GetTimerManager().SetTimer(H, FTimerDelegate::CreateLambda([C]
				{
					static const TCHAR* const Digits[10] = { TEXT("Zero"), TEXT("One"), TEXT("Two"), TEXT("Three"), TEXT("Four"), TEXT("Five"), TEXT("Six"), TEXT("Seven"), TEXT("Eight"), TEXT("Nine") };
					const FKey K = C == ' ' ? EKeys::SpaceBar : C == '.' ? EKeys::Period : C == '/' ? EKeys::Slash : C == ':' ? EKeys::Semicolon : FChar::IsDigit(C) ? FKey(Digits[C - '0']) : FKey(*FString::Chr(FChar::ToUpper(C))); TGuardValue<bool> Now(GMCTestMouseEvent, true); FSlateApplication& T = FSlateApplication::Get();
					T.ProcessKeyDownEvent(FKeyEvent(K, FModifierKeysState(), 0, false, 0, 0)); T.ProcessKeyCharEvent(FCharacterEvent(C, FModifierKeysState(), 0, false)); T.ProcessKeyUpEvent(FKeyEvent(K, FModifierKeysState(), 0, false, 0, 0));
				}), 0.05f * ++i, false);
			}
		}
		else
		{
			const FKey K(*A[1]); const FModifierKeysState M(A.Contains(TEXT("shift")), false, A.Contains(TEXT("ctrl")), false, false, false, false, false, false);
			if (A[0] != TEXT("up")) bUsed = S.ProcessKeyDownEvent(FKeyEvent(K, M, 0, A[0] == TEXT("repeat"), 0, 0)); if (A[0] == TEXT("up") || A[0] == TEXT("tap")) S.ProcessKeyUpEvent(FKeyEvent(K, M, 0, false, 0, 0));
		}
		const TSharedPtr<SWidget> F = S.GetKeyboardFocusedWidget(); UE_LOG(LogMCUnreal, Log, TEXT("TESTREALKEY %s %s used=%d focus=%s"), *A[0], *A[1], bUsed ? 1 : 0, F ? *F->GetTypeAsString() : TEXT("none"));
	}));
static FAutoConsoleCommandWithWorldAndArgs MCTestAwayCmd(TEXT("mc.test.away"), TEXT("mc.test.away 1|0 - the window loses (1) or gets back (0) its place in front, as Slate hears it"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& A, UWorld*)
	{
		const TSharedPtr<SWindow> W = GEngine && GEngine->GameViewport ? GEngine->GameViewport->GetWindow() : nullptr; if (!A.Num() || !W || !FSlateApplication::IsInitialized()) return; const bool bAway = A[0] == TEXT("1"); FSlateApplication& S = FSlateApplication::Get();
		if (bAway) { S.ProcessWindowActivatedEvent(FWindowActivateEvent(FWindowActivateEvent::EA_Deactivate, W.ToSharedRef())); S.ProcessApplicationActivationEvent(false); }
		else { S.ProcessApplicationActivationEvent(true); S.ProcessWindowActivatedEvent(FWindowActivateEvent(A.Num() > 1 ? FWindowActivateEvent::EA_ActivateByMouse : FWindowActivateEvent::EA_Activate, W.ToSharedRef())); }
	}));
static FAutoConsoleCommandWithWorldAndArgs MCTestClickCmd(TEXT("mc.test.click"), TEXT("mc.test.click X Y [BUTTON] - one click at GUI pixels into the open book, sign or advancements screen."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateStatic([](const TArray<FString>& Args, UWorld* W)
	{
		if (AMCUnrealPlayerController* PC = W && Args.Num() > 1 ? Cast<AMCUnrealPlayerController>(W->GetFirstPlayerController()) : nullptr) PC->McTestClick(FCString::Atod(*Args[0]), FCString::Atod(*Args[1]), Args.Num() > 2 ? FCString::Atoi(*Args[2]) : 0);
	}));
static FAutoConsoleCommandWithWorldAndArgs MCTestTypeCmd(TEXT("mc.test.type"),
	TEXT("mc.test.type TEXT — types text char by char into the open book, sign or chat."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateStatic([](const TArray<FString>& Args, UWorld* W)
	{
		if (Args.Num() < 1 || !W) return;
		AMCUnrealPlayerController* PC = Cast<AMCUnrealPlayerController>(W->GetFirstPlayerController());
		if (!PC) return;
		const FString Text = FString::Join(Args, TEXT(" ")); // same as the MCMainMenu.cpp:1255 char loop
		if (MCMenu_TestChars(Text)) return;
		if (GMCHud.Book.bOpen) { for (int32 I = 0; I < Text.Len(); ++I) GMCHud.Book.Char(Text[I]); }
		else if (GMCHud.Sign.bOpen) { for (int32 I = 0; I < Text.Len(); ++I) GMCHud.Sign.Char(Text[I]); }
		else if (GMCChatOpen) { for (int32 I = 0; I < Text.Len(); ++I) GMCHud.Chat.Char(Text[I]); }
		else if (GMCGameScreens.Kind != FMCGameScreens::EKind::None) { for (int32 I = 0; I < Text.Len(); ++I) GMCGameScreens.Char(Text[I]); }
		else if (GMCScr.Kind == MC_SCR_INVENTORY && GMCScr.bCreative) { for (int32 I = 0; I < Text.Len(); ++I) GMCScr.Creative.Char(Text[I]); }
		else if (GMCScr.Kind != MC_SCR_CLOSED) { for (int32 I = 0; I < Text.Len(); ++I) GMCScr.Book.Char(Text[I]); }
	}));

static FAutoConsoleCommand MCF3ToggleCmd(
	TEXT("MCF3Toggle"),
	TEXT("MCF3Toggle — toggle the F3 debug overlay (same action path as the F3 key)."),
	FConsoleCommandDelegate::CreateStatic([]()
	{
		GMCF3Open = !GMCF3Open;
		UE_LOG(LogMCUnreal, Log, TEXT("P6M: F3 debug overlay %s"), GMCF3Open ? TEXT("ON") : TEXT("OFF"));
	}));

void AMCUnrealPlayerController::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	MCSoundManager::StopAll();
	MCWorldServer_Kill();
	Super::EndPlay(EndPlayReason);
}

void AMCUnrealPlayerController::ConnectToMinecraftServer(const FString& Host, int32 Port, const FString& AskedName)
{
	if (!MCOwner_Ok()) { UE_LOG(LogMCUnreal, Warning, TEXT("OWNER: no connection without an account that owns the game")); return; } const FString Username = MCOwner_NameIsFree() ? AskedName : MCAccount().Name;
	UE_LOG(LogMCUnreal, Log, TEXT("Connecting to %s:%d as %s..."), *Host, Port, *Username);
	GMCConnectHost = Host; GMCConnectPort = Port; // the social toast tick gate (TickMcGame) needs the address; UMCConnection::ServerHost/ServerPort are private (MCConnection.h:300-301)
	if (Connection->ConnectToServer(Host, (uint16)Port, Username))
	{
		// Pawn placement handled by the MC pawn once JoinGame arrives
	}
}

void AMCUnrealPlayerController::HandleJoinedGame(const FString& Info)
{
	UE_LOG(LogMCUnreal, Log, TEXT("%s"), *Info);
	GMCBootState = EMCBootState::Playing;
	GMCBootStatus.Empty();
}

// mc.view.log N: the next N frames, what the camera and the own vehicle do in each of them (time, partial tick, camera, rotation, hurt tilt, vehicle), in one piece at the end. For judging whether something moves evenly.

// Test orchestration harness: watch Saved/mc_cmd.txt; when its write timestamp changes,
// run every non-empty line as a console command (cvar flips, tp, give, etc.).
void AMCUnrealPlayerController::PollCommandFile()
{
	if (CmdFilePath.IsEmpty())
		CmdFilePath = FPaths::ProjectSavedDir() / CVarTestCmdFilePath.GetValueOnGameThread();
	const FDateTime Stamp = IFileManager::Get().GetTimeStamp(*CmdFilePath);
	// Millisecond resolution: ToUnixTimestamp() is integer seconds, so two cmdfile writes in
	// the same second made the second write look unchanged and it was never executed (e.g.
	// mc.combat.swing issued right after mc.test.tp in the gate script).
	const double Time = (double)Stamp.GetTicks() / 10000.0;
	if (Time == 0.0 || Time == CmdFileLastWrite)
		return;
	CmdFileLastWrite = Time;
	FString Content;
	if (!FFileHelper::LoadFileToString(Content, *CmdFilePath)) return;
	TArray<FString> Lines;
	Content.ParseIntoArrayLines(Lines);
	for (FString& Line : Lines)
	{
		Line.TrimStartAndEndInline();
		if (Line.IsEmpty() || Line.StartsWith(TEXT("#"))) continue;
		UE_LOG(LogMCUnreal, Log, TEXT("CMDFILE exec: %s"), *Line); MCCrashNotes::Doing(*(TEXT("console ") + Line.Left(60)));
		if (Line == TEXT("Quit"))
		{
			MCWorldServer_Kill();
			ConsoleCommand(Line);
			static FTimerHandle QuitRetryHandle;
			TWeakObjectPtr<AMCUnrealPlayerController> WeakSelfQ(this);
			GetWorldTimerManager().SetTimer(QuitRetryHandle, TFunction<void()>([WeakSelfQ]()
			{
				if (AMCUnrealPlayerController* PC = WeakSelfQ.Get())
				{
					UE_LOG(LogMCUnreal, Log, TEXT("CMDFILE: Quit retry (engine still up)"));
					PC->ConsoleCommand(TEXT("Quit"));
				}
			}), 5.0f, false);
			continue;
		}
		ConsoleCommand(Line);
	}
}

void AMCUnrealPlayerController::MCCombatSelectSlot(int32 Slot)
{
	if (!Connection || !Connection->IsInPlay() || GMCDeathOpen) return;
	if (GMCScr.Kind != MC_SCR_CLOSED || GMCChatOpen || McScreenAny()) return;
	Slot = FMath::Clamp(Slot, 0, 8);
	if (GMCPlayer.bSpectator)
	{
		if (!GMCChatOpen && GMCScr.Kind == MC_SCR_CLOSED && !McScreenAny()) MCSpectatorGui_Slot(*Connection, Slot);
		return;
	}
	if (Slot == McLastSlot) return;
	McLastSlot = Slot;
	GMCHudState.SelectedSlot = Slot;
	GMCHudState.bSlotEverArrived = true;
	Connection->SendSetCarriedItem((int16)Slot); // PLAY_SB_SET_CARRIED_ITEM 0x36 (MCProtocol.h:127)
	UE_LOG(LogMCUnreal, Log, TEXT("COMBAT SLOT: selected=%d -> SB 0x36 SET_CARRIED_ITEM; equip anim + ticker reset"), Slot);
}

void AMCUnrealPlayerController::MCWorldSlotKey(int32 Slot)
{
	if (!Connection || !Connection->IsInPlay() || GMCDeathOpen || McDebugKeyFrame == GFrameCounter) return;
	const bool bSavePressed = IsInputKeyDown(MCBoundKey(TEXT("key.saveToolbarActivator")));
	const bool bLoadPressed = IsInputKeyDown(MCBoundKey(TEXT("key.loadToolbarActivator")));
	if (GMCPlayer.bSpectator || Connection->JoinGameGameType != MC264::GT_CREATIVE || GMCScr.Kind != MC_SCR_CLOSED
		|| GMCGameScreens.Kind != FMCGameScreens::EKind::None || (!bLoadPressed && !bSavePressed))
	{ MCCombatSelectSlot(Slot); return; }
	GMCScr.Creative.HotbarLoadOrSave(Slot, bLoadPressed, bSavePressed);
}

void AMCUnrealPlayerController::MCDropKey()
{
	if (!Connection || !Connection->IsInPlay() || GMCDeathOpen || IsLookInputIgnored()) return;
	if (GMCPlayer.bSpectator) return;
	const bool bAll = IsInputKeyDown(EKeys::LeftControl) || IsInputKeyDown(EKeys::RightControl);
	FMCHudState::FSlot& Slot = GMCHudState.Inventory[36 + GMCHudState.SelectedSlot]; // hotbar starts at 36 (MCHudState.h:96)
	bool bPrediction = false;
	if (Slot.ItemId >= 0 && Slot.Count > 0)
	{
		bPrediction = true;
		Slot.Count = (bAll || Slot.Count == 1) ? 0 : Slot.Count - 1;
	}
	Connection->SendPlayerAction(bAll ? 4 /* DROP_ALL_ITEMS */ : 5 /* DROP_ITEM */, 0, 0, 0, MC264::DIR_DOWN, 0);
	if (bPrediction) GMCHand.Swing(0, 1 /* whack */, 6);
}

void AMCUnrealPlayerController::MCSwapHandsKey()
{
	if (!Connection || !Connection->IsInPlay() || GMCDeathOpen || IsLookInputIgnored()) return;
	if (GMCPlayer.bSpectator) return;
	Connection->SendPlayerAction(8 /* SWAP_ITEM_WITH_OFFHAND */, 0, 0, 0, MC264::DIR_DOWN, 0);
}

void AMCUnrealPlayerController::MCCombatMouseLeft()
{
	if (GMCBootState != EMCBootState::Playing || GMCDeathOpen || IsLookInputIgnored()) return;
	++Act.AttackClicks; // consumed by TickMcActions
}

void AMCUnrealPlayerController::MCCombatMouseRightPressed()
{
	if (GMCBootState != EMCBootState::Playing || GMCDeathOpen) return;
	if (!IsLookInputIgnored())
	{
		++Act.UseClicks; // consumed by TickMcActions, which also opens the pages of command, structure and jigsaw blocks (MCUseWithoutItemScreen)
	}
}

// One 20Hz combat step, called from TickMcGame.
int32 GMCCameraFog = -1; // third person: what the camera itself is in (EMCFogType), -1: the eye decides
namespace
{
void Rolling(AMCUnrealPlayerController& P) // the poem and the names after the End: with their own song, faster while keys are held
{
	static FMCSoundPtr Song; static bool bWas = false, bHeld[4] = {}; static const TPair<FKey, int32> Keys[] = { { EKeys::Up, 82 }, { EKeys::SpaceBar, 32 }, { EKeys::LeftControl, 1073742048 }, { EKeys::RightControl, 1073742052 } }; FMCSoundEngine& Sound = FMCSoundEngine::Get(); const bool bNow = GMCGameScreens.Kind == FMCGameScreens::EKind::Win && GMCGameScreens.bWinOpen;
	for (int32 I = 0; I < 4; ++I) { const bool bDown = bNow && P.IsInputKeyDown(Keys[I].Key); if (bNow && bHeld[I] && !bDown) GMCGameScreens.Win.Key(Keys[I].Value, false); bHeld[I] = bDown; }
	if (bNow != bWas) { bWas = bNow; if (bNow) { Sound.StopBy(FString(), (int32)EMCSoundSource::Music); Song = MakeShared<FMCSoundInstance>(TEXT("music.credits"), EMCSoundSource::Music, 1.0f, 1.0f, FMath::Rand()); Song->bRelative = true; Song->bLinear = false; if (Sound.Play(Song.ToSharedRef()) == EMCPlayResult::Started) GMCHud.Toasts.ShowNowPlayingToast(); } else { if (Song && Sound.IsActive(Song)) Sound.Stop(Song); Song.Reset(); GMCHud.Toasts.HideNowPlayingToast(); } }
	if (!bNow) return; FVector2D Window(0, 0); if (GEngine && GEngine->GameViewport) GEngine->GameViewport->GetViewportSize(Window); GMCGameScreens.Win.Tick(1.0, Window.Y > 0 ? MCGui_Scale(Window, Window).GuiH : 240); if (GMCGameScreens.Win.bFinished) GMCGameScreens.FinishWin();
}
}
void AMCUnrealPlayerController::MCTickCombat()
{
	if (GMCBootState != EMCBootState::Playing || !Connection->IsInPlay()) return; UMCConnection& C = *Connection; using EKind = FMCGameScreens::EKind; FMCGameScreens& G = GMCGameScreens;
	if (!GMCDeathOpen && GMCHudState.bHealthEverArrived && GMCHudState.Health <= 0) // dead: the page, or at once back when the rules of the world say so
	{
		const FMCMetaValue* Score = C.Self.Metadata.Find(MCKey::Player::DATA_SCORE_ID); GMCDeathOpen = true; GMCDeathDelayTicker = 0; GMCDeathScore = Score ? Score->IntVal : 0; McLastRespawnPackets = GMCRespawnPackets; UE_LOG(LogMCUnreal, Log, TEXT("DEATH")); if (GMCShowDeathScreen) MCTryCreateDeathWidget(this, 0); else { C.SendClientCommand(0); MCMCResetToggleKeys(); }
	}
	if (GMCHud.bInPortal && !GMCPaused && !GMCDeathOpen) MCUPC_PortalClosesScreens(Connection); if (GMCDeathOpen)
	{
		if (GMCScr.Kind != MC_SCR_CLOSED) MCScreen_Close(true, Connection); if (G.Kind != EKind::None && G.Kind != EKind::Win) G.Close(); if (GMCHud.Book.bOpen) GMCHud.Book.Close(); if (GMCHud.Sign.bOpen) GMCHud.Sign.Close(); GMCHud.bAdvOpen = false;
		if (GMCRespawnPackets != McLastRespawnPackets || GMCHudState.Health > 0) { GMCDeathOpen = false; McLastRespawnPackets = GMCRespawnPackets; GMCDeathCause.Reset(); MCHudResetState(); UE_LOG(LogMCUnreal, Log, TEXT("RESPAWN at %.1f %.1f %.1f"), McX, McY, McZ); }
	}

	McTickUse(); GMCHand.Tick(McPitch, McYaw, GMCOwnRideHud.bHandsBusy); const FVector Eye(McX, McY + GMCPlayer.EyeHeight(), McZ), Way = MCView_Way(McYaw, McPitch); FMCBlockHit H; if (MCRaycastSeen(C, Eye, Way, (float)GMCPlayer.AttrBlockRange, H) && MCAct_WithinBorder(H.PosX, H.PosY, H.PosZ) && MCAct_LookedAtEntity(C, Eye, Way) < 0) MCDrawBlockOutline(GetWorld(), H.PosX, H.PosY, H.PosZ, C.GetBlockStateAt(H.PosX, H.PosY, H.PosZ)); else MCClearBlockOutline(GetWorld());
	Rolling(*this); if (double X = 0, Y = 0; GMCHud.bAdvOpen) { int32 W = 0, H_ = 0; if (MCMcGuiMouse(X, Y, W, H_)) GMCHud.AdvScreen.Tick(W, H_, (int32)X, (int32)Y); } if (GMCHud.Sign.bOpen && GMCHud.Sign.OutOfReach(C, Eye)) GMCHud.Sign.Close(); if (G.Kind == EKind::BlockForm) { G.Form->Tick(); if (G.Form->bDone) G.Close(); } if (G.Kind == EKind::Waiting) G.Waiting.Tick();
}

void AMCUnrealPlayerController::MCTryCreateDeathWidget(TWeakObjectPtr<AMCUnrealPlayerController> WeakSelf, int32 RetryCount)
{
	AMCUnrealPlayerController* Self = WeakSelf.Get();
	if (!Self) return;
	if (Self->DeathWidget) return;
	if ((!Self->IsLocalPlayerController() || !Self->Player) && RetryCount < 600)
	{
		Self->GetWorldTimerManager().SetTimerForNextTick(TFunction<void()>(
			[WeakSelf, RetryCount]() { WeakSelf.Get()->MCTryCreateDeathWidget(WeakSelf, RetryCount + 1); }));
		return;
	}
	if (UMCDeathScreenWidget* Death = CreateWidget<UMCDeathScreenWidget>(Self, UMCDeathScreenWidget::StaticClass()))
	{
		Death->SetConnection(Self->Connection);
		Death->AddToViewport(3);
		Self->DeathWidget = Death;
		UE_LOG(LogMCUnreal, Log, TEXT("COMBAT death screen widget created (%s) after %d tick retries"), *Death->GetName(), RetryCount);
	}
}

void AMCUnrealPlayerController::MCTryCreateGameModeSwitcherWidget(TWeakObjectPtr<AMCUnrealPlayerController> WeakSelf, int32 RetryCount)
{
	AMCUnrealPlayerController* Self = WeakSelf.Get();
	if (!Self) return;
	if (Self->GameModeSwitcherWidget) return;
	if ((!Self->IsLocalPlayerController() || !Self->Player) && RetryCount < 600)
	{
		Self->GetWorldTimerManager().SetTimerForNextTick(TFunction<void()>(
			[WeakSelf, RetryCount]() { WeakSelf.Get()->MCTryCreateGameModeSwitcherWidget(WeakSelf, RetryCount + 1); }));
		return;
	}
	if (UMCMGameModeSwitcherWidget* Switcher = CreateWidget<UMCMGameModeSwitcherWidget>(Self, UMCMGameModeSwitcherWidget::StaticClass()))
	{
		Switcher->SetConnection(Self->Connection);
		Switcher->AddToViewport(4); // above the death screen (3); the widget paints only while GMCGameModeSwitcher.bOpen
		Self->GameModeSwitcherWidget = Switcher;
		UE_LOG(LogMCUnreal, Log, TEXT("Q239 game mode switcher widget created (%s) after %d tick retries"), *Switcher->GetName(), RetryCount);
	}
}