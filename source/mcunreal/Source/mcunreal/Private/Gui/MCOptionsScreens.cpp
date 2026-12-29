// Q140: the options screens — OptionsScreen main grid + the OptionsSubScreen pages and their rows, ported from S/c264/net/minecraft/client/gui/screens/options/*.java.
#include "Gui/MCOptionsScreens.h"
#include "Net/MCServerPacks.h"
#include "Gui/MCOptionsList.h"
#include "Gui/MCTooltip.h"
#include "Gui/MCTooltipBox.h" // Q417: FMCWidgetRect, MCTooltip_PositionMenu / MCTooltip_PositionBelowOrAbove (MCTooltipBox.h:16,21,23)
#include "Gui/MCGuiDraw.h"    // Q417: MCGui_Split = Font.split (MCGuiDraw.h:16)
#include "Player/MCOptions.h"
#include "Sound/MCSoundManager.h"
#include "Net/MCConnection.h"
#include "Net/MCFriendsService.h" // GMCSocial: the friends list settings of the account
#include "Gui/MCHud.h"
#include "Sound/MCSoundLoops.h"  // Q420: MCSoundLoops::SetMusicFrequency — the musicFrequency callback (Options.java:995)
#include "Player/MCUnrealPlayerController.h" // Q377: MCApplyMcOptions — the live apply after an option changed (OptionInstance.java:220 onValueChanged.valueChanged)
#include "Gui/MCNarrator.h"      // Q364: GMCNarrator.UpdateNarratorStatus — the narrator option's onSet callback (Options.java:958)
#include "Misc/App.h"           // FApp::HasFocus
#if PLATFORM_WINDOWS
#include "Windows/WindowsHWrapper.h" // undefines CopyFile, DrawText and the like again: the files after this one share the unity file
#endif
#include "DynamicRHI.h"       // RHIGetAvailableResolutions
#include "Misc/Paths.h"          // Q196: FPaths::ProjectSavedDir / ProjectContentDir (the pack folder, the credits text files)
#include "HAL/PlatformApplicationMisc.h"
#include "HAL/PlatformProcess.h" // Q196: FPlatformProcess::ExploreFolder (Blaze3D.openPath, TelemetryInfoScreen.java:122-124)
#include "Engine/Engine.h"                    // Q418: GEngine->GameViewport (MCMainMenu.cpp:1084 pattern)
#include "Engine/GameViewportClient.h"        // Q418: UGameViewportClient::GetWorld (full type needed at MCOptionsScreens.cpp:1181)
#include "Engine/World.h"                     // Q418: UWorld::GetFirstPlayerController
#include "GameFramework/PlayerController.h"   // Q418: APlayerController::IsInputKeyDown (MCMainMenu.cpp:1085-1086 pattern)
#include "InputCoreTypes.h"                   // Q418: EKeys::LeftControl / RightControl

// Title key per page: OptionsScreen.java:23, SoundOptionsScreen.java:11, SkinCustomizationScreen.java:13, ChatOptionsScreen.java:9, MouseSettingsScreen.java:9, ControlsScreen.java:15, OnlineOptionsScreen.java:23, AccessibilityOptionsScreen.java:19, VideoSettingsScreen.java:31, KeyBindsScreen.java:18.
static FString MCPageTitle(FMCOptionsScreens::EPage Page)
{
	switch (Page)
	{
	case FMCOptionsScreens::EPage::Sound: return MCLang(TEXT("options.sounds.title"));
	case FMCOptionsScreens::EPage::Skin: return MCLang(TEXT("options.skinCustomisation.title"));
	case FMCOptionsScreens::EPage::Chat: return MCLang(TEXT("options.chat.title"));
	case FMCOptionsScreens::EPage::Mouse: return MCLang(TEXT("options.mouse_settings.title"));
	case FMCOptionsScreens::EPage::Controls: return MCLang(TEXT("controls.title"));
	case FMCOptionsScreens::EPage::Online: return MCLang(TEXT("options.online.title"));
	case FMCOptionsScreens::EPage::Accessibility: return MCLang(TEXT("options.accessibility.title"));
	case FMCOptionsScreens::EPage::Video: return MCLang(TEXT("options.videoTitle"));
	case FMCOptionsScreens::EPage::KeyBinds: return MCLang(TEXT("controls.keybinds.title"));
	case FMCOptionsScreens::EPage::Look: return TEXT("Advanced Graphics"); // our own
	default: return MCLang(TEXT("options.title"));
	}
}

// Monitor.videoModes, best first, X width, Y height, Z refresh rate; read once a page
static const TArray<FIntVector>& MCOpt_Modes()
{
	static TArray<FIntVector> Modes; static double Read = -1e9; if (const double Now = FPlatformTime::Seconds(); Now - Read > 5.0)
	{
		Read = Now; Modes.Reset(); FScreenResolutionArray A; if (GDynamicRHI && RHIGetAvailableResolutions(A, false)) for (int32 I = A.Num() - 1; I >= 0; --I) Modes.AddUnique(FIntVector(A[I].Width, A[I].Height, A[I].RefreshRate));
	}
	return Modes;
}
static double MCOpt_ModeSlider(int32 I) { const int32 N = MCOpt_Modes().Num(); return I <= -1 ? 0.0 : I >= N - 1 ? 1.0 : (I + 1.5) / (N + 1.0); } // IntRange(-1, N - 1)
static FString MCOpt_ModeLabel(int32 I)
{
	const TArray<FIntVector>& A = MCOpt_Modes(); if (!A.IsValidIndex(I)) return MCLang(TEXT("options.fullscreen.current")); FString S = MCLang(TEXT("options.fullscreen.entry"));
	for (const int32 V : { A[I].X, A[I].Y, A[I].Z, 24 }) if (const int32 At = S.Find(TEXT("%s"), ESearchCase::CaseSensitive); At != INDEX_NONE) S = S.Left(At) + LexToString(V) + S.Mid(At + 2); return S;
}
void FMCOptionsScreens::DragExcl(int32 Mx)
{
	const int32 N = MCOpt_Modes().Num(); const double V = FMath::Clamp((Mx - (MyGuiW / 2 - 155 + 4)) / 302.0, 0.0, 0.99999); ExclMode = FMath::FloorToInt32(V * (N + 1.0)) - 1; // fromSliderValue
}
void FMCOptionsScreens::ApplyExcl()
{
	const TArray<FIntVector>& A = MCOpt_Modes(); FString J; if (A.IsValidIndex(ExclMode)) J = FString::Printf(TEXT("{\"width\":%d,\"height\":%d,\"red_bits\":8,\"green_bits\":8,\"blue_bits\":8,\"refresh_rate\":%d.0}"), A[ExclMode].X, A[ExclMode].Y, A[ExclMode].Z); // VideoMode.write
	if (A.IsValidIndex(ExclMode) ? MCOptions_FullscreenMode() == A[ExclMode] : GMCOptions.Strings.FindRef(TEXT("fullscreenResolution")).IsEmpty()) return;
	GMCOptions.Strings.Add(TEXT("fullscreenResolution"), J); GMCOptions.Save(FPaths::ProjectSavedDir() / TEXT("options.txt")); MCApplyMcOptions();
}

// Open builds the row list of the new page in Java order; a new screen means a new OptionsList, so the scroll resets (OptionsSubScreen.java:41).
void FMCOptionsScreens::Open(EPage NewPage)
{
	Letgo();
	LeaveTo = nullptr;
	if (StartupBackend == TNumericLimits<double>::Max()) // Java captures the startup values at Options construction (Options.java:1059-1061); here at the first open
	{
		if (const FMCOption* Backend = GMCOptions.Find(TEXT("preferredGraphicsBackend"))) StartupBackend = Backend->Value;
		if (const FMCOption* DXGI = GMCOptions.Find(TEXT("preferDXGIPresent"))) StartupDXGI = DXGI->Value;
	}
	if (NewPage == EPage::Controls) LastControlsFrom = Page == EPage::Accessibility ? EPage::Accessibility : EPage::Main; // AccessibilityOptionsScreen.java:72, OptionsScreen.java:59
	Page = NewPage; bExclDrag = false; if (NewPage == EPage::Video) ExclMode = MCOpt_Modes().IndexOfByKey(MCOptions_FullscreenMode()); // -1 = the current mode
	MirrorScroll = 0.0; List.SetScrollAmount(0.0); // a new screen has a new list: the place in the last one stayed
	bMirrorScrolling = false;
	// Q385: a new screen starts with no focus (Screen.java:192-197 clearFocus; setInitialFocus :175-183 only with a keyboard last input)
	Nav.Focused = -1;
	FocusRow = INDEX_NONE;
	FocusChild = -1;
	bSliderArmed = false;
	// Q377: CycleButton onPress (OptionInstance.java:217-221): instance.set + options.save() + valueChanged — the list already ran
	// GMCOptions.Set (MCOptionsList.cpp:224,235,268,309); save right away and apply the new values live (MCApplyMcOptions), so the
	// graphics preset table (MCGraphicsPresetApply, MCOptions.cpp) takes effect without leaving the screen.
	List.OnChanged = [](const FString& Key) { GMCOptions.Save(FPaths::ProjectSavedDir() / TEXT("options.txt")); MCApplyMcOptions();
		if (Key.StartsWith(TEXT("soundCategory_")) && !(GMCHud.Chat.Conn && GMCHud.Chat.Conn->IsInPlay())) MCSoundManager::PreviewVolume(Key.RightChop(14), (float)GMCOptions.Get(*Key)); // Options.java:1363-1365: only without a world
		if (Key == TEXT("highContrast")) { MCPacks_Want(Key == TEXT("highContrast") ? TEXT("high_contrast") : TEXT(""), GMCOptions.Get(Key) > 0.0); GMCServerPacks.ApplyPackTextures(); } // Options.java:328-340
		if (Key == TEXT("narrator")) GMCNarrator.UpdateNarratorStatus((int32)GMCOptions.Get(Key)); // Options.java:958
		if (Key == TEXT("soundDevice") || Key == TEXT("directionalAudio")) MCSound_Reload(); // Options.java:580-586, :978-983
		if (Key == TEXT("musicFrequency")) MCSoundLoops::SetMusicFrequency(); }; // Options.java:995: the callback resets nextSongDelay at once
	switch (NewPage) // Q196: setScreen(new ...) constructs the screen, whose init() runs here (OptionsScreen.java:60-77)
	{
	case EPage::Language: LanguageScreen.Open(); break;                                                                                                        // new LanguageSelectScreen (OptionsScreen.java:60)
	case EPage::ResourcePacks: PackScreen.Open(); LoadSavedPacks(); PackScreen.OnOpenFolder = []() { FPlatformProcess::ExploreFolder(*(FPaths::ProjectSavedDir() / TEXT("resourcepacks"))); }; PackScreen.OnDone = [this](const TArray<FString>&) { CommitPacks(); }; break; // new PackSelectionScreen (OptionsScreen.java:62-69); openPackFolder Blaze3D.openPath (PackSelectionScreen.java:121), commit on Done (:92-96)
	case EPage::Telemetry: TelemetryScreen.Open(); break;                                                                                                    // new TelemetryInfoScreen (OptionsScreen.java:71-75)
	case EPage::Credits: CreditsScreen.Open(); bCreditsWinOpen = false; CreditsWinAccumMs = 0.0; LastCreditsWinMs = -1.0; break;                            // new CreditsAndAttributionScreen (OptionsScreen.java:77)
	case EPage::FontOptions: FontScreen.Open(); break;                                                                                                      // new FontOptionsScreen from the Language screen (LanguageSelectScreen.java:77-79)
	default: break;
	}
	BuildRows();
}

// onClose -> setScreen(lastScreen) (OptionsSubScreen.java:69-75; OptionsScreen.java:90-92). false = leave the options screen.
bool FMCOptionsScreens::Back()
{
	if (LayerOpen()) { Key(41, false, false); return true; } // Escape belongs to the link or the question screen
	if (LeaveTo && Page == EPage::Chat) { const TFunction<void()> F = LeaveTo; LeaveTo = nullptr; F(); return true; }
	switch (Page)
	{
	case EPage::Main: return false;
	case EPage::Mouse: case EPage::KeyBinds: Page = EPage::Controls; return true; // MouseSettingsScreen/KeyBindsScreen lastScreen = ControlsScreen (ControlsScreen.java:45-46)
	case EPage::Controls: Page = LastControlsFrom; return true;
	case EPage::Credits: if (bCreditsWinOpen) { bCreditsWinOpen = false; return true; } Page = EPage::Main; return true; // escape closes the Win screen back to the credits page (WinScreen.java:122-124), otherwise lastScreen = the main page (CreditsAndAttributionScreen.java:48-50)
	case EPage::FontOptions: Page = EPage::Language; return true;                // the Font page is opened from the Language screen: lastScreen = language (LanguageSelectScreen.java:77-79)
	case EPage::Look: { const double At = VideoScroll; Open(EPage::Video); List.Layout(MyGuiW, MyGuiH); List.SetScrollAmount(At); MirrorScroll = List.GetScroll(); return true; } // our own: back to where the button was
	case EPage::Video: ApplyExcl(); Page = EPage::Main; return true;             // onClose: changeFullscreenVideoMode (VideoSettingsScreen.java:201-205)
	case EPage::ResourcePacks: if (PackScreen.Escape()) return true; CommitPacks(); Page = EPage::Main; return true;   // escape -> onClose -> commit -> setScreen(lastScreen) (PackSelectionScreen.java:92-96; Screen.java:135-138)
	default: Page = EPage::Main; return true;                                    // Language/Telemetry/Credits lastScreen = the main options page (OptionsSubScreen.java:69-75)
	}
}

// The rows of each page in Java order: addSmall pairs left to right, addBig one 310-wide option, addHeader a header row (OptionsList.java:119,155-164).
void FMCOptionsScreens::BuildRows()
{
	List.Rows.Reset();
	// Q418: the repository's available ids for high_contrast (ResourcePackRepository.getAvailableIds().contains, AccessibilityOptionsScreen.java:57-61): the pack screen holds the repository's lists when opened (MCPackScreen.cpp:301-312); the built-in high_contrast is always discovered (ClientPackSource.java:30-43), so it is false only when a repository list exists and lacks it.
	List.bHighContrastAvailable = true;
	if (PackScreen.Available.Num() > 0 || PackScreen.Selected.Num() > 0)
	{
		List.bHighContrastAvailable = false;
		for (const FMCPackScreen::FPack& P : PackScreen.Available) if (P.Id == TEXT("high_contrast")) { List.bHighContrastAvailable = true; break; }
		if (!List.bHighContrastAvailable) for (const FMCPackScreen::FPack& P : PackScreen.Selected) if (P.Id == TEXT("high_contrast")) { List.bHighContrastAvailable = true; break; }
	}
	FMCOptionsList::FRow R;
	auto AddSmall = [this, &R](const TCHAR* LeftKey, const TCHAR* RightKey) { R.Left = LeftKey ? FString(LeftKey) : FString(); R.Right = RightKey ? FString(RightKey) : FString(); R.Header.Empty(); R.bBig = false; List.Rows.Add(R); }; // nullptr key = empty slot
	auto AddBig = [this, &R](const TCHAR* Key) { R.Left = Key ? FString(Key) : FString(); R.Right.Empty(); R.Header.Empty(); R.bBig = true; List.Rows.Add(R); };
	auto AddHeader = [this, &R](const TCHAR* HeaderKey) { R.Left.Empty(); R.Right.Empty(); R.Header = HeaderKey ? FString(HeaderKey) : FString(); R.bBig = false; List.Rows.Add(R); };
	switch (Page)
	{
	case EPage::Sound: // SoundOptionsScreen.java:18-24: master big, the 10 other SoundSource values, device big, subtitles/directional, music frequency/toast
	{
		AddBig(TEXT("soundCategory_master"));
		AddSmall(TEXT("soundCategory_music"), TEXT("soundCategory_record"));
		AddSmall(TEXT("soundCategory_weather"), TEXT("soundCategory_block"));
		AddSmall(TEXT("soundCategory_hostile"), TEXT("soundCategory_neutral"));
		AddSmall(TEXT("soundCategory_player"), TEXT("soundCategory_ambient"));
		AddSmall(TEXT("soundCategory_voice"), TEXT("soundCategory_ui"));
		AddBig(TEXT("soundDevice"));
		AddSmall(TEXT("showSubtitles"), TEXT("directionalAudio"));
		AddSmall(TEXT("musicFrequency"), TEXT("musicToast"));
		break;
	}
	case EPage::Skin: // SkinCustomizationScreen.java:20-31: the 7 PlayerModelPart values then mainHand, all small
	{
		AddSmall(TEXT("modelPart_cape"), TEXT("modelPart_jacket"));
		AddSmall(TEXT("modelPart_left_sleeve"), TEXT("modelPart_right_sleeve"));
		AddSmall(TEXT("modelPart_left_pants_leg"), TEXT("modelPart_right_pants_leg"));
		AddSmall(TEXT("modelPart_hat"), TEXT("mainHand"));
		break;
	}
	case EPage::Chat: // ChatOptionsScreen.java:11-32, 18 options in order
	{
		AddSmall(TEXT("chatVisibility"), TEXT("chatColors"));
		AddSmall(TEXT("chatLinks"), TEXT("chatLinksPrompt"));
		AddSmall(TEXT("chatOpacity"), TEXT("textBackgroundOpacity"));
		AddSmall(TEXT("chatScale"), TEXT("chatLineSpacing"));
		AddSmall(TEXT("chatDelay"), TEXT("chatWidth"));
		AddSmall(TEXT("chatHeightFocused"), TEXT("chatHeightUnfocused"));
		AddSmall(TEXT("narrator"), TEXT("autoSuggestions"));
		AddSmall(TEXT("hideMatchedNames"), TEXT("reducedDebugInfo"));
		AddSmall(TEXT("onlyShowSecureChat"), TEXT("saveChatDrafts"));
		break;
	}
	case EPage::Mouse: // MouseSettingsScreen.java:11-20
	{
		AddSmall(TEXT("mouseSensitivity"), TEXT("mouseWheelSensitivity"));
		AddSmall(TEXT("discrete_mouse_scroll"), TEXT("invertXMouse"));
		AddSmall(TEXT("invertYMouse"), TEXT("allowCursorChanges"));
		break;
	}
	case EPage::Controls: // ControlsScreen.java:42-49: the two buttons row is an overlay (empty keys), then the options; ctrlClickEmulatesRightClick only with EMULATE_RIGHT_CLICK_WITH_CTRL_KEY = ON_OSX (InputQuirks.java), false on Windows
	{
		AddSmall(nullptr, nullptr);
		AddSmall(TEXT("toggleCrouch"), TEXT("toggleSprint"));
		AddSmall(TEXT("toggleAttack"), TEXT("toggleUse"));
		AddSmall(TEXT("autoJump"), TEXT("sprintWindow"));
		AddSmall(TEXT("quitShortcuts"), TEXT("operatorItemsTab"));
		break;
	}
	case EPage::Online: // OnlineOptionsScreen.java:84-117: the three cycle buttons and the xbox button are overlays (empty keys)
	{
		AddHeader(TEXT("options.online.friends.header"));
		AddSmall(nullptr, nullptr);
		AddSmall(nullptr, nullptr);
		AddHeader(TEXT("options.online.servers.header"));
		AddBig(TEXT("allowServerListing"));
		AddHeader(TEXT("options.online.realms.header"));
		AddBig(TEXT("realmsNotifications"));
		break;
	}
	case EPage::Accessibility: // AccessibilityOptionsScreen.java:70-76: narrator + controls link overlay row, then the remaining 23 options (:23-46 minus narrator)
	{
		AddSmall(TEXT("narrator"), nullptr); // the controls link lies over the second slot
		AddSmall(TEXT("showSubtitles"), TEXT("highContrast"));
		AddSmall(TEXT("menuBackgroundBlurriness"), TEXT("textBackgroundOpacity"));
		AddSmall(TEXT("backgroundForChatOnly"), TEXT("chatOpacity"));
		AddSmall(TEXT("chatLineSpacing"), TEXT("chatDelay"));
		AddSmall(TEXT("notificationDisplayTime"), TEXT("bobView"));
		AddSmall(TEXT("screenEffectScale"), TEXT("fovEffectScale"));
		AddSmall(TEXT("darknessEffectScale"), TEXT("damageTiltStrength"));
		AddSmall(TEXT("glintSpeed"), TEXT("glintStrength"));
		AddSmall(TEXT("hideLightningFlashes"), TEXT("darkMojangStudiosBackground"));
		AddSmall(TEXT("panoramaScrollSpeed"), TEXT("hideSplashTexts"));
		AddSmall(TEXT("narratorHotkey"), TEXT("rotateWithMinecart"));
		AddSmall(TEXT("highContrastBlockOutline"), TEXT("perspectiveWhileTyping")); // the second one and the row below are our own
		AddBig(TEXT("scrollSettings"));
		break;
	}
	case EPage::Video: // VideoSettingsScreen.java:116-163: DISPLAY header, exclusive mode slider overlay row, display options, QUALITY, preset, quality options, PREFERENCES
	{
		AddHeader(TEXT("options.video.display.header"));
		AddBig(nullptr);
		AddSmall(TEXT("maxFps"), TEXT("enableVsync"));
		AddSmall(TEXT("inactivityFpsLimit"), TEXT("guiScale"));
		AddSmall(TEXT("fullscreen"), TEXT("exclusiveFullscreen"));
		AddSmall(TEXT("gamma"), TEXT("preferredGraphicsBackend"));
		AddSmall(TEXT("preferDXGIPresent"), nullptr); // Windows only (:91-93)
		AddHeader(TEXT("options.video.quality.header"));
		AddBig(TEXT("graphicsPreset"));
		AddBig(TEXT("performanceMode")); // our own
		AddBig(nullptr); // our own: the button to the page below (LookRow)
		AddSmall(TEXT("biomeBlendRadius"), TEXT("renderDistance"));
		AddSmall(TEXT("prioritizeChunkUpdates"), TEXT("simulationDistance"));
		AddSmall(TEXT("ao"), TEXT("renderClouds"));
		AddSmall(TEXT("particles"), TEXT("mipmapLevels"));
		AddSmall(TEXT("entityShadows"), TEXT("entityDistanceScaling"));
		AddSmall(TEXT("menuBackgroundBlurriness"), TEXT("cloudRange"));
		AddSmall(TEXT("cutoutLeaves"), TEXT("weatherRadius"));
		AddSmall(TEXT("textureFiltering"), TEXT("maxAnisotropyBit"));
		AddSmall(TEXT("improvedFog"), TEXT("improvedTransparency"));
		AddHeader(TEXT("options.video.preferences.header"));
		AddSmall(TEXT("showAutosaveIndicator"), TEXT("vignette"));
		AddSmall(TEXT("attackIndicator"), TEXT("chunkSectionFadeInTime"));
		break;
	}
	case EPage::Look: // our own: everything that Java does not have, away from Java's page. The preset sets the first two
	{
		AddHeader(TEXT("Lighting"));
		AddSmall(TEXT("fabulousLook"), TEXT("ultraLook"));
		AddSmall(TEXT("ultraPath"), TEXT("ultraBounces"));
		AddSmall(TEXT("ultraRays"), TEXT("fabulousSoftShadows"));
		AddSmall(TEXT("ultraHeld"), TEXT("ultraMoon"));
		AddHeader(TEXT("World"));
		AddSmall(TEXT("fabulousClouds"), TEXT("fabulousParallax"));
		AddSmall(TEXT("ultraFine"), TEXT("ultraWind"));
		AddSmall(TEXT("ultraWet"), TEXT("ultraFog"));
		AddSmall(TEXT("ultraWaves"), TEXT("ultraAurora"));
		AddSmall(TEXT("ultraTracks"), TEXT("ultraParticles"));
		AddSmall(TEXT("ultraSteps"), TEXT("ultraOres"));
		AddSmall(TEXT("ultraBiome"), TEXT("ultraSand"));
		AddSmall(TEXT("ultraPiles"), TEXT("ultraSound"));
		AddBig(TEXT("ultraHang"));
		AddHeader(TEXT("Players & Mobs"));
		AddSmall(TEXT("ultraFur"), nullptr);
		AddBig(TEXT("ultraSkins"));
		AddBig(TEXT("ultraWeather"));
		AddHeader(TEXT("Camera"));
		AddBig(TEXT("ultraColor"));
		AddSmall(TEXT("ultraLens"), TEXT("ultraGlare"));
		AddSmall(TEXT("ultraFocus"), TEXT("ultraBlur"));
		AddSmall(TEXT("ultraEnter"), TEXT("ultraHdr"));
		AddHeader(TEXT("Performance"));
		AddSmall(TEXT("ultraPace"), nullptr);
		AddSmall(TEXT("fabulousScale"), TEXT("upscaler"));
		AddSmall(TEXT("ultraReconstruct"), TEXT("frameGeneration"));
		AddSmall(TEXT("vramLimit"), TEXT("workerThreads"));
		AddSmall(TEXT("ultraRange"), TEXT("extendedRenderDistance"));
		AddSmall(TEXT("precompileShaders"), nullptr);
		break;
	}
	case EPage::KeyBinds: break; // KeyBindsScreen itself is a later card; only this page's OptionsSubScreen shell (title, empty list, Done) is ported here
	}
}

int32 FMCOptionsScreens::LookRow() const { return List.Rows.IndexOfByPredicate([](const FMCOptionsList::FRow& R) { return R.Left == TEXT("performanceMode"); }) + 1; } // the row below the preset

// Row geometry mirroring FMCOptionsList (MCOptionsList.cpp:10-39) so the overlay widgets sit on the scrolled rows.
int32 FMCOptionsScreens::RowTop(int32 Index) const
{
	int32 Y = 35 - (int32)List.GetScroll(); // the list's own scroll: the copy of it ran away from it with the wheel, and the buttons drawn from here moved over other rows; ListY() 33 + 2 (MCOptionsList.cpp:17-22)
	for (int32 I = 0; I < Index && I < List.Rows.Num(); ++I) Y += List.Rows[I].Header.IsEmpty() ? 25 : (I == 0 ? 0 : 18) + 18;
	return Y;
}

int32 FMCOptionsScreens::ContentHeight() const
{
	int32 Total = 4; // AbstractSelectionList.java:194-202
	for (int32 I = 0; I < List.Rows.Num(); ++I) Total += List.Rows[I].Header.IsEmpty() ? 25 : (I == 0 ? 0 : 18) + 18;
	return Total;
}

int32 FMCOptionsScreens::MaxScroll() const { return FMath::Max(0, ContentHeight() - (MyGuiH - 66)); } // AbstractScrollArea.java:83-85

int32 FMCOptionsScreens::ScrollerHeight() const
{
	return FMath::Clamp((int32)((float)((MyGuiH - 66) * (MyGuiH - 66)) / (float)ContentHeight()), 32, FMath::Max(MyGuiH - 66 - 8, 32)); // AbstractScrollArea.java:99-103
}

// Options.isRestartRequiredToApplyVideoSettings (Options.java:1059-1061), compared against the values captured at Open.
bool FMCOptionsScreens::IsRestartRequired() const
{
	const FMCOption* Backend = GMCOptions.Find(TEXT("preferredGraphicsBackend"));
	const FMCOption* DXGI = GMCOptions.Find(TEXT("preferDXGIPresent"));
	return (Backend && Backend->Value != StartupBackend) || (DXGI && DXGI->Value != StartupDXGI);
}

// The fov slider writes the option back: Float identity over the stored range (OptionInstance.java:619-621; MCOptionsList.cpp:81).
void FMCOptionsScreens::SyncFov()
{
	if (FMCOption* Fov = GMCOptions.Find(TEXT("fov"))) GMCOptions.Set(TEXT("fov"), MCOptionFromSlider(*Fov, FovSlider.Value)); // whole degrees (Options.java:818)
}

// The row widgets that are not GMCOptions rows, positioned on their rows: overlay buttons for Controls, Online, Accessibility and the Chat narrator.
void FMCOptionsScreens::OverlayButtons(TArray<FMCButton>& Out) const
{
	const int32 RowLeftX = MyGuiW / 2 - 155; // OptionsList.java:157
	if (Page == EPage::Controls)
	{
		const int32 Y = RowTop(0) + 2; // getContentY (AbstractSelectionList.java:474-476)
		FMCButton B; B.W = 150; B.H = 20; B.Y = Y; B.X = RowLeftX; B.Id = 5;
		B.Text = MCPlainText(MCLang(TEXT("options.mouse_settings")));
		Out.Add(B); // ControlsScreen.java:45
		B.Id = 6; B.X = RowLeftX + 160;
		B.Text = MCPlainText(MCLang(TEXT("controls.keybinds")));
		Out.Add(B); // ControlsScreen.java:46
	}
	else if (Page == EPage::Online)
	{
		const int32 Y1 = RowTop(1) + 2, Y2 = RowTop(2) + 2;
		FMCButton B; B.W = 150; B.H = 20; B.Y = Y1; B.X = RowLeftX; B.Id = 1;
		B.Text = MCPlainText(MCGenericLabel(MCLang(TEXT("options.friendsList")), MCLang(GMCSocial.IsFriendListEnabled() ? TEXT("options.on") : TEXT("options.off")))); // CycleButton.onOffBuilder (OnlineOptionsScreen.java:88-89)
		Out.Add(B);
		B.Id = 2; B.X = RowLeftX + 160; B.bActive = GMCSocial.IsFriendListEnabled(); // active = enabled (OnlineOptionsScreen.java:156-158)
		B.Text = MCPlainText(MCGenericLabel(MCLang(TEXT("options.allowFriendRequests")), MCLang(GMCSocial.IsAllowFriendRequests() ? TEXT("options.on") : TEXT("options.off")))); // :91-102
		Out.Add(B);
		const FMCOption* Ing = GMCOptions.Find(TEXT("inGameNotification"));
		B.Id = 3; B.Y = Y2; B.X = RowLeftX; B.bActive = GMCSocial.IsFriendListEnabled(); // :161-163
		B.Text = MCPlainText(MCGenericLabel(MCLang(TEXT("options.inGameNotification")), MCLang(Ing && Ing->Value != 0.0 ? TEXT("options.on") : TEXT("options.off")))); // :104-106
		Out.Add(B);
		B.Id = 4; B.X = RowLeftX + 160; B.bActive = true;
		B.Text = MCPlainText(MCLang(TEXT("options.online.xboxSettings")));
		Out.Add(B); // xboxSettingsButton :107-110
	}
	else if (Page == EPage::Accessibility)
	{
		const int32 Y = RowTop(0) + 2;
		FMCButton Link; Link.Id = 7; Link.W = 150; Link.H = 20; Link.Y = Y; Link.X = RowLeftX + 160;
		Link.Text = MCPlainText(MCLang(TEXT("options.controls")));
		Out.Add(Link); // controlsLink :72
	}
	else if (Page == EPage::Video) // our own
	{
		FMCButton B; B.Id = 8; B.W = 310; B.H = 20; B.X = RowLeftX; B.Y = RowTop(LookRow()) + 2; B.Text = MCPlainText(TEXT("Advanced Graphics...")); Out.Add(B);
	}

}

// Q385: the ten main-grid buttons' target pages in display order (OptionsScreen.java:56-77); the Click path carries the same table.
static int32 MCGMainGridTarget(int32 I)
{
	static const int32 Targets[10] = { (int32)FMCOptionsScreens::EPage::Skin, (int32)FMCOptionsScreens::EPage::Sound, (int32)FMCOptionsScreens::EPage::Video, (int32)FMCOptionsScreens::EPage::Controls, (int32)FMCOptionsScreens::EPage::Language, (int32)FMCOptionsScreens::EPage::Chat, (int32)FMCOptionsScreens::EPage::ResourcePacks, (int32)FMCOptionsScreens::EPage::Accessibility, (int32)FMCOptionsScreens::EPage::Telemetry, (int32)FMCOptionsScreens::EPage::Credits };
	return I >= 0 && I < 10 ? Targets[I] : -1;
}

// Q385: the row/child each overlay button occupies, for the keyboard focus highlight (ControlsScreen.java:45-46; OnlineOptionsScreen.java:88-110; AccessibilityOptionsScreen.java:72-74; ChatOptionsScreen.java:25)
static bool MCOptOverlaySlot(int32 Id, int32& Row, int32& Child)
{
	switch (Id)
	{
	case 5: Row = 0; Child = 0; return true; // mouse settings
	case 6: Row = 0; Child = 1; return true; // keybinds
	case 1: Row = 1; Child = 0; return true; // friendsList
	case 2: Row = 1; Child = 1; return true; // allowFriendRequests
	case 3: Row = 2; Child = 0; return true; // inGameNotification
	case 4: Row = 2; Child = 1; return true; // xboxSettingsButton
	case 7: Row = 0; Child = 1; return true; // controlsLink
	default: return false;
	}
}

// Q385: the overlay button action by Id, shared by the mouse click and the keyboard press (AbstractButton.keyPressed AB:61-71 -> onPress).
void FMCOptionsScreens::PressOverlay(int32 Id)
{
	switch (Id)
	{
	case 1: // onFriendsListToggled (OnlineOptionsScreen.java:118-147)
	{
		const bool bWasList = GMCSocial.IsFriendListEnabled(), bWasAllow = GMCSocial.IsAllowFriendRequests();
		if (!bWasList) FriendsAsk.Open([this](bool bAccepted) { FriendsAsk.bOpen = false; if (!bAccepted) return; GMCSocial.SetFriendListEnabled(true); GMCSocial.SetAllowFriendRequests(true); GMCSocial.ApplySettings(true, true, nullptr); });
		else
		{
			GMCSocial.SetFriendListEnabled(false); GMCSocial.SetAllowFriendRequests(false); GMCOptions.Set(TEXT("inGameNotification"), 0.0);
			GMCSocial.ApplySettings(false, false, [bWasList, bWasAllow](bool bDone) { if (!bDone) { GMCSocial.SetFriendListEnabled(bWasList); GMCSocial.SetAllowFriendRequests(bWasAllow); } });
		}
		break;
	}
	case 2: GMCSocial.ApplySettings(GMCSocial.IsFriendListEnabled(), !GMCSocial.IsAllowFriendRequests(), nullptr); break; // :91-102; the button shows the new value once the service has taken it, as updateFriendListDependentButtons sets it back until then
	case 3: // inGameNotification (OnlineOptionsScreen.java:104-106): inGameNotificationOpt.set(enabled)
	{
		const FMCOption* Ing = GMCOptions.Find(TEXT("inGameNotification"));
		if (Ing) GMCOptions.Set(TEXT("inGameNotification"), Ing->Value != 0.0 ? 0.0 : 1.0);
		break;
	}
	case 4: LinkPage.Open(MCLinks::PrivacySettings, true); break; // PrivacyConfirmLinkScreen.confirmLinkNow (:107-110)
	case 5: Open(EPage::Mouse); break;                          // ControlsScreen.java:45
	case 6: Open(EPage::KeyBinds); break;                       // ControlsScreen.java ControlsScreen.java:46
	case 7: Open(EPage::Controls); break;                       // AccessibilityOptionsScreen.java:72, lastScreen = Accessibility
	case 8: ApplyExcl(); VideoScroll = List.GetScroll(); Open(EPage::Look); break;              // our own
	default: break;
	}
}

// Q385: the screen-level focus items of the page, in child order: the sub screens are the list, Done and the Accessibility link
// (OptionsSubScreen.java:41,51-53,79-85), the main screen is the fov slider, the online button, the ten grid buttons and Done (OptionsScreen.java:51-55,79,103-107).
void FMCOptionsScreens::RebuildFocus()
{
	Nav.ScreenW = MyGuiW;
	Nav.ScreenH = MyGuiH;
	Nav.Items.Reset();
	FocusKinds.Reset();
	if (Page == EPage::Main)
	{
		Nav.Items.Add({ FovSlider.X, FovSlider.Y, FovSlider.W, FovSlider.H, true, 0 }); // the fov slider keeps the geometry DrawMain set
		FocusKinds.Add((uint8)EMCFocusKind::FovSlider);
		const int32 HeaderX = (int32)(0.5 * (double)(MyGuiW - FMath::Max(308, TitleWCache))); // OptionsScreen.java:103-107, as Click
		Nav.Items.Add({ HeaderX + 158, 29, 150, 20, true, 0 });
		FocusKinds.Add((uint8)EMCFocusKind::Online);
		const int32 GridX = (int32)(0.5 * (double)(MyGuiW - 316));                      // GridLayout (OptionsScreen.java:53-55)
		const int32 GridY = FMath::Min(91, MyGuiH - 153);
		for (int32 I = 0; I < 10; ++I)
		{
			Nav.Items.Add({ GridX + (I % 2) * 158 + 4, GridY + (I / 2) * 24, 150, 20, true, I });
			FocusKinds.Add((uint8)EMCFocusKind::Grid);
		}
		Nav.Items.Add({ (MyGuiW - 200) / 2, MyGuiH - 26, 200, 20, true, 0 });           // Done (OptionsScreen.java:79)
		FocusKinds.Add((uint8)EMCFocusKind::Done);
		return;
	}
	Nav.Items.Add({ 0, 33, MyGuiW, MyGuiH - 66, true, 0 });                             // the list spans the contents area (OptionsSubScreen.java:41; HeaderAndFooterLayout.java:117-119)
	FocusKinds.Add((uint8)EMCFocusKind::List);
	Nav.Items.Add({ Page == EPage::Accessibility ? (int32)(0.5 * (double)(MyGuiW - 358)) + 158 : (MyGuiW - 200) / 2, MyGuiH - 26, 200, 20, true, 0 }); // Done, as DrawSub
	FocusKinds.Add((uint8)EMCFocusKind::Done);
	if (Page == EPage::Accessibility)
	{
		Nav.Items.Add({ (int32)(0.5 * (double)(MyGuiW - 358)), MyGuiH - 26, 150, 20, true, 0 }); // the footer link (AccessibilityOptionsScreen.java:79-85)
		FocusKinds.Add((uint8)EMCFocusKind::Link);
	}
}

// Q385: the focusable children of a row: the header's FocusableTextWidget (OptionsList.java:195-198,212-215), the overlay buttons of the
// overlay rows, the Video exclusive slider, or the option widgets that exist (OptionsList.Entry children, OptionsList.java:155-169).
int32 FMCOptionsScreens::RowChildCount(int32 Row) const
{
	if (Row < 0 || Row >= List.Rows.Num()) return 0;
	const FMCOptionsList::FRow& R = List.Rows[Row];
	if (!R.Header.IsEmpty()) return 1;
	if (Page == EPage::Controls && Row == 0) return 2;                                  // mouse settings + keybinds (ControlsScreen.java:45-46)
	if (Page == EPage::Online && (Row == 1 || Row == 2)) return 2;                       // (OnlineOptionsScreen.java:88-110)
	if (Page == EPage::Accessibility && Row == 0) return 2;                              // narrator + controlsLink (AccessibilityOptionsScreen.java:72-74)
	if (Page == EPage::Video && (Row == 1 || Row == LookRow())) return 1;                                       // the exclusive fullscreen slider (VideoSettingsScreen.java:119-156)
	int32 N = 0;
	if (!R.Left.IsEmpty()) ++N;
	if (!R.Right.IsEmpty()) ++N;
	return N;
}

// Q385: the rectangle of a row child: Key = the option key or "" (header, overlay, exclusive slider), OverlayId = the overlay Id or -1.
bool FMCOptionsScreens::RowChildRect(int32 Row, int32 Child, int32& CX, int32& CY, int32& CW, int32& CH, FString& Key, int32& OverlayId) const
{
	Key.Empty();
	OverlayId = -1;
	if (Row < 0 || Row >= List.Rows.Num() || Child < 0 || Child >= RowChildCount(Row)) return false;
	const FMCOptionsList::FRow& R = List.Rows[Row];
	const int32 RowLeftX = MyGuiW / 2 - 155; // OptionsList.java:157
	if (!R.Header.IsEmpty())
	{
		// the HeaderEntry FocusableTextWidget centred at screen.width / 2, y = getContentY + paddingTop (OptionsList.java:207-210); width approximated 120 for the navigation geometry
		CX = MyGuiW / 2 - 60;
		CY = RowTop(Row) + 2 + (Row == 0 ? 0 : 18);
		CW = 120;
		CH = 9;
		return true;
	}
	const int32 ContentY = RowTop(Row) + 2; // getContentY (AbstractSelectionList.java:474-476)
	const bool bOverlayRow = (Page == EPage::Controls && Row == 0) || (Page == EPage::Online && (Row == 1 || Row == 2)) || (Page == EPage::Accessibility && Row == 0) || (Page == EPage::Video && Row == LookRow());
	if (bOverlayRow)
	{
		TArray<FMCButton> Ov;
		OverlayButtons(Ov);
		if (Page == EPage::Accessibility) { if (Child == 1 && Ov.Num()) { const FMCButton& B = Ov[0]; CX = B.X; CY = B.Y; CW = B.W; CH = B.H; OverlayId = B.Id; return true; } }
		else if (Child < Ov.Num()) { const FMCButton& B = Ov[Child]; CX = B.X; CY = B.Y; CW = B.W; CH = B.H; OverlayId = B.Id; return true; }
		if (Page != EPage::Accessibility) return false; // there the narrator option has the first slot
	}
	if (Page == EPage::Video && Row == 1) { CX = RowLeftX; CY = ContentY; CW = 310; CH = 20; return true; } // exclusive slider, big row (OptionsList.java:119)
	int32 Found = 0;
	for (int32 Slot = 0; Slot < (R.bBig ? 1 : 2); ++Slot)
	{
		const FString& K = Slot == 0 ? R.Left : R.Right;
		if (K.IsEmpty()) continue;
		if (Found == Child) { CX = RowLeftX + Slot * 160; CY = ContentY; CW = R.bBig ? 310 : 150; CH = 20; Key = K; return true; } // OptionsList.java:157,162
		++Found;
	}
	return false;
}

// Q385: focus a row child and scroll it into view: setSelected (AbstractSelectionList.java:49-58) calls scrollToEntry (:254-264) when the
// last input was the keyboard; MirrorScroll follows the list's clamped scroll.
void FMCOptionsScreens::FocusRowChild(int32 Row, int32 Child)
{
	FocusRow = Row;
	FocusChild = Child;
	const int32 H = List.Rows[Row].Header.IsEmpty() ? 25 : (Row == 0 ? 0 : 18) + 18;
	List.ScrollToEntry(RowTop(Row), H);
	MirrorScroll = List.GetScroll();
}

// Q385: ContainerObjectSelectionList.nextFocusPath's arrow branch (COSL.java:37-70): nextEntry (AbstractSelectionList.java:324-343)
// scans rows from StartDir (UP -1 from the last row, DOWN +1 from the first), skipping childless rows, then focusPathAtIndex
// (COSL.java:136-143): min(Index, size - 1), Index MAX meaning the last child.
void FMCOptionsScreens::DescendIntoList(int32 StartDir, int32 Index)
{
	const int32 Count = List.Rows.Num();
	if (Count == 0) return;
	const int32 Step = StartDir == 1 ? 1 : -1;
	int32 R2 = StartDir == 1 ? 0 : Count - 1;
	while (R2 >= 0 && R2 < Count && RowChildCount(R2) == 0) R2 += Step;
	if (R2 < 0 || R2 >= Count) return;
	const int32 N = RowChildCount(R2);
	int32 Pick = Index == TNumericLimits<int32>::Max() ? N - 1 : FMath::Min(Index, N - 1);
	if (!RowChildActive(R2, Pick)) // Q418: an inactive widget takes no focus (AbstractWidget.java:164-170): the row's first active child
	{
		Pick = INDEX_NONE;
		for (int32 C = 0; C < N; ++C) if (RowChildActive(R2, C)) { Pick = C; break; }
	}
	if (Pick >= 0) FocusRowChild(R2, Pick);
}

// Q385: is the focused row child a slider (option Float/Int or the Video exclusive slider)?
bool FMCOptionsScreens::RowChildIsSlider(int32 Row, int32 Child) const
{
	FString Key;
	int32 OverlayId = -1, X = 0, Y = 0, W = 0, H = 0;
	if (!RowChildRect(Row, Child, X, Y, W, H, Key, OverlayId)) return false;
	(void)X; (void)Y; (void)W; (void)H; // only the Key/OverlayId decide the widget kind
	if (OverlayId >= 0) return false;
	if (Key.IsEmpty()) return Page == EPage::Video && Row == 1; // the exclusive slider has no option (VideoSettingsScreen.java:119-156)
	const FMCOption* Opt = GMCOptions.Find(Key);
	return Opt && !MCOptionIsCycle(*Opt); // OptionInstanceSliderButton (OptionInstance.java:207-211)
}

// Q418: whether the row child's widget is active — an inactive widget takes no keyboard focus (AbstractWidget.java:164-170 nextFocusPath null when !active) and no key (ASB:106-123). Header text, overlay buttons (their own bActive) and the Video exclusive slider are active; option children defer to MCOptionRowActive.
bool FMCOptionsScreens::RowChildActive(int32 Row, int32 Child) const
{
	FString Key;
	int32 OverlayId = -1, CX = 0, CY = 0, CW = 0, CH = 0;
	if (!RowChildRect(Row, Child, CX, CY, CW, CH, Key, OverlayId)) return false;
	if (Key.IsEmpty()) return true;
	return MCOptionRowActive(List, Key);
}

// Screen.keyPressed for the main and sub pages (Screen.java:134-165): the focused widget takes Enter/Space/left/right first
// (:140-142 super.keyPressed), Tab navigates (:144-146), the GLFW arrows navigate (:147-162).
void FMCOptionsScreens::FocusKey(int32 Vk, bool bShift)
{
	RebuildFocus();
	bKbFocus = true; // the last input type is now the keyboard (AW:226; ASB:37)
	const int32 Count = Nav.Items.Num();
	const bool bSel = Vk == 40 || Vk == 44 || Vk == 88; // isSelection: RETURN / SPACE / KP_ENTER (InputWithModifiers.java:18-20)
	const int32 Dir = Vk == 1073741906 ? 0 : Vk == 1073741905 ? 1 : Vk == 1073741904 ? 2 : Vk == 1073741903 ? 3 : -1; // GLFW arrow codes (Screen.java:147-162)
	if (Page == EPage::Main)
	{
		if (Nav.Focused < 0 || Nav.Focused >= Count)
		{
			if (Vk == 9) Nav.Tab(!bShift);          // handleTabNavigation from no focus (CEH:148-176)
			else if (Dir >= 0) Nav.Arrow(Dir);      // handleArrowNavigation (CEH:178-192)
			return;
		}
		const uint8 Kind = FocusKinds[Nav.Focused];
		if (Kind == (uint8)EMCFocusKind::FovSlider)
		{
			if (bSel) { FovSlider.KeyPress(true, false, false); return; } // ASB:107-110: Enter/Space toggles canChangeValue
			if (Dir >= 0 && FovSlider.KeyPress(false, Dir == 2, Dir == 3)) { SyncFov(); return; } // ASB:112-119: the armed slider takes the arrows, applyValue -> the fov option
		}
		else if (bSel)
		{
			// AbstractButton.keyPressed (AB:61-71): isSelection presses the active button
			if (Kind == (uint8)EMCFocusKind::Online) Open(EPage::Online);                                             // OptionsScreen.java:104
			else if (Kind == (uint8)EMCFocusKind::Grid) { const int32 T = MCGMainGridTarget(Nav.Items[Nav.Focused].Payload); if (T >= 0) Open((EPage)T); } // OptionsScreen.java:56-77
			else if (Kind == (uint8)EMCFocusKind::Done) { MCSoundManager::PlayUi(); bLeave = true; }                     // Done -> onClose
			return;
		}
		if (Vk == 9) Nav.Tab(!bShift);          // Screen.java:144-146
		else if (Dir >= 0) Nav.Arrow(Dir);      // Screen.java:147-162
		// setFocused (ASB:93-103): the fov slider arms only when Tab lands on it
		FovSlider.SetFocused(Nav.Focused >= 0 && Nav.Focused < Count && FocusKinds[Nav.Focused] == (uint8)EMCFocusKind::FovSlider, Vk == 9);
		return;
	}
	// Sub screens. Focus inside the list: Nav.Focused == 0 (the list is the first screen child) and a row child is focused.
	const bool bInList = Nav.Focused == 0 && FocusRow >= 0;
	if (bSel)
	{
		if (bInList)
		{
			FString Key;
			int32 OverlayId = -1, X = 0, Y = 0, W = 0, H = 0;
			RowChildRect(FocusRow, FocusChild, X, Y, W, H, Key, OverlayId);
			(void)X; (void)Y; (void)W; (void)H; // only the Key/OverlayId matter for the press
			if (OverlayId >= 0) { PressOverlay(OverlayId); return; } // the overlay button press (AB:61-71); the disabled narrator overlays take no action (AW:122-125)
			if (!RowChildActive(FocusRow, FocusChild)) return; // Q418: an inactive widget takes no key (AbstractWidget.java:164-170; ASB:106-123)
			if (RowChildIsSlider(FocusRow, FocusChild)) { bSliderArmed = !bSliderArmed; return; } // ASB:107-110: toggle canChangeValue
			if (!Key.IsEmpty())
			{
				// CycleButton onPress (AB:61-71; AbstractCycleButton.java:60-66): the selection presses forward (+1), cycleValue positiveModulo (:68-74)
				MCSoundManager::PlayUi(); if (MCOptionCycle(Key, bShift ? -1 : 1) && List.OnChanged) List.OnChanged(Key);
				return;
			}
			return; // the header's FocusableTextWidget: no action, the key is consumed (OptionsList.java:187-216)
		}
		if (Nav.Focused >= 0 && Nav.Focused < Count && FocusKinds[Nav.Focused] == (uint8)EMCFocusKind::Done) Back(); // Done -> onClose (OptionsSubScreen.java:51-53)
		if (Page == EPage::Accessibility && Nav.Focused == 2) { MCSoundManager::PlayUi(); LinkPage.Open(MCLinks::AccessibilityHelp, false); } // AccessibilityOptionsScreen.java:82
		return;
	}
	if (Vk == 9)
	{
		bSliderArmed = false; // setFocused (ASB:93-103): only MOUSE/KEYBOARD_TAB arm a slider, re-armed below when Tab lands on one
		if (bInList)
		{
			// handleTabNavigation over the entries (CEH:148-176): walk the rows from the focused one, and within a row the widgets
			// (Entry.nextFocusPath COSL.java:146-169 -> ContainerEventHandler.super over the row's children)
			const int32 Rows = List.Rows.Num();
			for (int32 Off = 0; Off < Rows; ++Off)
			{
				const int32 R2 = bShift ? FMath::Max(0, FocusRow - Off) : FMath::Min(Rows - 1, FocusRow + Off);
				if (Off > 0 && R2 == FocusRow) continue; // the clamp must not revisit the focused row
				const int32 N = RowChildCount(R2);
				if (N == 0) continue;
				const int32 Start = Off == 0 ? (bShift ? FocusChild - 1 : FocusChild + 1) : (bShift ? N - 1 : 0);
				for (int32 C = Start; bShift ? C >= 0 : C < N; bShift ? --C : ++C) { if (!RowChildActive(R2, C)) continue; FocusRowChild(R2, C); break; } // Q418: an inactive widget takes no focus (AbstractWidget.java:164-170)
			}
			if (RowChildIsSlider(FocusRow, FocusChild)) bSliderArmed = true; // ASB:97-101: KEYBOARD_TAB focuses a slider with canChangeValue = true
			return;
		}
		Nav.Tab(!bShift); // Screen.java:144-146: the list itself is a screen child; landing on it descends into its rows
		FocusRow = INDEX_NONE;
		if (Nav.Focused == 0)
		{
			// the list's nextFocusPath with Tab (COSL.java:26-42 -> Entry.nextFocusPath :146-169): forward takes the first row's first child,
			// backward the last row's last child (handleTabNavigation walks the entries from the end, CEH:160-165)
			if (!bShift) DescendIntoList(1, 0);
			else
			{
				int32 R2 = List.Rows.Num() - 1;
				while (R2 >= 0 && RowChildCount(R2) == 0) --R2;
				if (R2 >= 0)
				{
					int32 Child = RowChildCount(R2) - 1;
					if (!RowChildActive(R2, Child)) // Q418: an inactive widget takes no focus (AbstractWidget.java:164-170): the row's first active child
					{
						Child = INDEX_NONE;
						for (int32 C = 0; C < RowChildCount(R2); ++C) if (RowChildActive(R2, C)) { Child = C; break; }
					}
					if (Child >= 0) FocusRowChild(R2, Child);
				}
			}
			if (RowChildIsSlider(FocusRow, FocusChild)) bSliderArmed = true; // ASB:97-101
		}
		return;
	}
	if (Dir < 0) return;
	if (bInList)
	{
		if (Dir == 2 || Dir == 3)
		{
			// an armed slider takes left/right first (ASB:112-119): value +- 1.0F / (width - 8), clamped 0..1 (ASB:129-137)
			FString Key;
			int32 OverlayId = -1, X = 0, Y = 0, W = 0, H = 0;
			RowChildRect(FocusRow, FocusChild, X, Y, W, H, Key, OverlayId);
			(void)X; (void)Y; (void)H; // only W (the slider width) and Key matter for the arrow step
			if (bSliderArmed && RowChildIsSlider(FocusRow, FocusChild))
			{
				FMCOption* Opt = !Key.IsEmpty() ? GMCOptions.Find(Key) : nullptr;
				const double Current = Opt ? MCOptionToSlider(*Opt) : 0.0;
				const double NewVal = FMath::Clamp(Current + (Dir == 2 ? -1.0 : 1.0) / (double)(W - 8), 0.0, 1.0); // ASB:114,117 + setValue clamp (:131)
				if (double Step = 0; Opt && MCOptionStep(*Opt, Dir == 2 ? -1 : 1, Step)) { GMCOptions.Set(Key, Step); if (List.OnChanged) List.OnChanged(Key); }
				else if (Opt) { GMCOptions.Set(Key, MCOptionFromSlider(*Opt, NewVal)); if (List.OnChanged) List.OnChanged(Key); }
				else ExclMode = FMath::Clamp(ExclMode + (Dir == 2 ? -1 : 1), -1, MCOpt_Modes().Num() - 1); // the exclusive fullscreen mode (VideoSettingsScreen.java:119-156)
				return; // consumed (ASB:118)
			}
			// Entry.nextFocusPath (COSL.java:146-165): LEFT delta -1, RIGHT delta +1 within the row, clamped to the row's children
			const int32 N = RowChildCount(FocusRow);
			const int32 Delta = Dir == 2 ? -1 : 1;
			FocusRowChild(FocusRow, FMath::Clamp(FocusChild + Delta, 0, N - 1));
			bSliderArmed = false; // setFocused (ASB:93-103): arrow focus disarms
			return;
		}
		// UP/DOWN: nextEntry (AbstractSelectionList.java:324-343) scans rows from the focused one, the child index follows
		// focusPathAtIndex (COSL.java:136-143): min(index, size - 1)
		const int32 Step = Dir == 0 ? -1 : 1;
		int32 R2 = FocusRow + Step;
		while (R2 >= 0 && R2 < List.Rows.Num() && RowChildCount(R2) == 0) R2 += Step;
		if (R2 >= 0 && R2 < List.Rows.Num())
		{
			int32 Child = FMath::Min(FocusChild, RowChildCount(R2) - 1);
			if (!RowChildActive(R2, Child)) // Q418: an inactive widget takes no focus (AbstractWidget.java:164-170): the row's first active child
			{
				Child = INDEX_NONE;
				for (int32 C = 0; C < RowChildCount(R2); ++C) if (RowChildActive(R2, C)) { Child = C; break; }
			}
			if (Child >= 0) FocusRowChild(R2, Child);
			bSliderArmed = false; // setFocused (ASB:93-103)
		}
		return;
	}
	// Focus outside the list (or none): the screen-level geometric navigation (CEH:178-237) over [list, Done, link] / the main widgets.
	Nav.Arrow(Dir);
	FocusRow = INDEX_NONE;
	bSliderArmed = false;
	if (Nav.Focused == 0 && Page != EPage::Main)
	{
		// landing on the list: its nextFocusPath arrow branch (COSL.java:37-70). UP scans up from the last row with index 0,
		// DOWN down from the first with index 0; LEFT enters with direction DOWN at index MAX (last child), RIGHT at index 0.
		if (Dir == 0) DescendIntoList(0, 0);
		else if (Dir == 1) DescendIntoList(1, 0);
		else if (Dir == 2) DescendIntoList(1, TNumericLimits<int32>::Max());
		else DescendIntoList(1, 0);
		if (RowChildIsSlider(FocusRow, FocusChild)) bSliderArmed = false; // arrow focus never arms (ASB:99-101)
	}
}

void FMCOptionsScreens::Draw(FMCGuiList& L, int32 GuiW, int32 GuiH, int32 Mx, int32 My, double NowMs)
{
	MyGuiW = GuiW;
	MyGuiH = GuiH;
	LastMx = Mx;
	LastMy = My;
	if (LinkPage.bOpen) { LinkPage.Draw(L, GuiW, GuiH, Mx, My, NowMs); return; } if (FriendsAsk.bOpen) { FriendsAsk.Draw(L, GuiW, GuiH, Mx, My, NowMs); return; }
	switch (Page) // Q196: the Q194 pages and the pack screen are screens of their own, drawn by their structs (the caller skips its MenuBackground for DrawsOwnBackground pages)
	{
	case EPage::Language: LanguageScreen.Draw(L, GuiW, GuiH, Mx, My, NowMs); return;                       // LanguageSelectScreen.renderWithTooltip (:104-118)
	case EPage::ResourcePacks: PackScreen.Layout(GuiW, GuiH); PackScreen.Draw(L, Mx, My, NowMs); return;   // PackSelectionScreen (:110-144); Draw re-Lays out every frame, the first call positions the Search box before any Click
	case EPage::Telemetry: TelemetryScreen.Draw(L, GuiW, GuiH, Mx, My, NowMs); return;                     // TelemetryInfoScreen.renderWithTooltip (:75-88)
	case EPage::Credits:
		if (bCreditsWinOpen)
		{
			if (LastCreditsWinMs < 0.0) LastCreditsWinMs = NowMs;
			CreditsWinAccumMs += NowMs - LastCreditsWinMs; // the Win screen ticks at 20 Hz with partialTicks 1.0 like MCTickCombat (MCUnrealPlayerController.cpp:3290-3298)
			LastCreditsWinMs = NowMs;
			// keyReleased (WinScreen.java:106-119): no key-up event reaches the options pages, so the held keys are looked at here
#if PLATFORM_WINDOWS
			static const TPair<int32, int32> CreditsHeld[4] = { { 0x26, 82 }, { 0x20, 32 }, { 0xA2, 1073742048 }, { 0xA3, 1073742052 } }; // VK_UP, VK_SPACE, VK_LCONTROL, VK_RCONTROL
			for (const TPair<int32, int32>& H : CreditsHeld) CreditsWin.Key(H.Value, FApp::HasFocus() && (::GetAsyncKeyState(H.Key) & 0x8000) != 0); // the same state again changes nothing
#endif
			while (CreditsWinAccumMs >= 50.0) { CreditsWin.Tick(1.0, (double)GuiH); CreditsWinAccumMs -= 50.0; }
			if (CreditsWin.bFinished) { bCreditsWinOpen = false; CreditsScreen.Draw(L, GuiW, GuiH, Mx, My, NowMs); return; } // the scroll passed the end -> the screen closes back to the credits page (WinScreen.java:82-89,122-128)
			CreditsWin.Draw((double)GuiW, (double)GuiH, L); // extractBackground (:287-297) + extractRenderState (:246-280)
			return;
		}
		CreditsScreen.Draw(L, GuiW, GuiH, Mx, My, NowMs); return;                                            // CreditsAndAttributionScreen (:35-50)
	case EPage::FontOptions: FontScreen.Draw(L, GuiW, GuiH, Mx, My, NowMs); return;                          // FontOptionsScreen is a plain OptionsSubScreen (FontOptionsScreen.java:9-20)
	default: break;
	}
	if (Page == EPage::Main) DrawMain(L, Mx, My, NowMs);
	else DrawSub(L, Mx, My, NowMs);
}

// The main options screen: header 61 / footer 33 (OptionsScreen.java:36), title + fov/online sub-header, the 2-column button grid, Done.
void FMCOptionsScreens::DrawMain(FMCGuiList& L, int32 Mx, int32 My, double NowMs)
{
	// Header: vertical LinearLayout spacing 8 (OptionsScreen.java:48-52), width = max(title, subHeader 150 + 8 + 150 = 308), height 9 + 8 + 20 = 37.
	const FMCRichText TitleText = MCPlainText(MCLang(TEXT("options.title"))); // OptionsScreen.java:23
	const int32 TitleW = L.WidthOf(TitleText);
	TitleWCache = TitleW;
	const int32 HeaderW = FMath::Max(308, TitleW);
	const int32 HeaderX = (int32)(0.5 * (double)(MyGuiW - HeaderW)); // FrameLayout child setX, align 0.5 (HeaderAndFooterLayout.java:33; AbstractLayout.java:73-78)
	const int32 HeaderY = 12;                                       // setY: Math.round(0.5 * (61 - 37)) (AbstractLayout.java:80-85)
	FMCTextLine Title;                                              // title StringWidget, centred in the header (OptionsScreen.java:49)
	Title.Text = TitleText;
	Title.W = TitleW;
	Title.H = 9;
	Title.X = HeaderX + (int32)(0.5 * (double)(HeaderW - TitleW));  // alignHorizontallyCenter
	Title.Y = HeaderY;
	Title.Draw(L, NowMs);
	// fov slider button, 150x20 (OptionsScreen.java:51; OptionInstance.java:122-124), label = the value label only (OptionInstance.java:453-456, as MCOptionsList.cpp:145)
	if (const FMCOption* Fov = GMCOptions.Find(TEXT("fov")))
	{
		FovSlider.X = HeaderX;
		FovSlider.Y = HeaderY + 17;                                 // 9 + spacing 8
		FovSlider.W = 150;
		FovSlider.H = 20;
		FovSlider.Text = MCPlainText(MCGenericLabel(MCLang(*Fov->Caption), MCOptionValueText(*Fov))); // Options.java:811-816 genericValueLabel(caption, ...)
		FovSlider.Value = (Fov->Max - Fov->Min) != 0.0 ? (Fov->Value - Fov->Min) / (Fov->Max - Fov->Min) : 0.0; // Float slider value (MCOptionsList.cpp:68-70)
	}
	FovSlider.bKeyboard = bKbFocus;                                 // Q385: keyboard focus highlight (AW:223-230; ASB:36-40); the items are in RebuildFocus order
	FovSlider.bFocused = bKbFocus && Nav.Focused == 0;
	FovSlider.Draw(L, Mx, My, NowMs);
	FMCButton OnlineBtn;                                            // online button, bounds overridden by the layout (OptionsScreen.java:103-107)
	OnlineBtn.X = HeaderX + 158;                                    // 150 + spacing 8
	OnlineBtn.Y = HeaderY + 17;
	OnlineBtn.W = 150;
	OnlineBtn.H = 20;
	OnlineBtn.Text = MCPlainText(MCLang(TEXT("options.online")));
	OnlineBtn.bKeyboard = bKbFocus;                                 // Q385
	OnlineBtn.bFocused = bKbFocus && Nav.Focused == 1;
	OnlineBtn.Draw(L, Mx, My, NowMs);
	// Grid: 2 columns, cell paddingHorizontal(4) paddingBottom(4) (OptionsScreen.java:53-55); column width 150 + 8 = 158, row height 20 + 4 = 24 (GridLayout.java:38-66).
	static const TCHAR* const GridLabels[10] = { TEXT("options.skinCustomisation"), TEXT("options.sounds"), TEXT("options.video"), TEXT("options.controls"), TEXT("options.language"), TEXT("options.chat"), TEXT("options.resourcepack"), TEXT("options.accessibility"), TEXT("options.telemetry"), TEXT("options.credits_and_attribution") }; // OptionsScreen.java:56-77
	const int32 GridX = (int32)(0.5 * (double)(MyGuiW - 316));      // contents FrameLayout: grid width 2 * 158 (GridLayout.java:87; FrameLayout.java:52-68)
	const int32 GridY = FMath::Min(91, MyGuiH - 153);               // min(headerHeight 61 + contentMarginTop 30, height - footer 33 - grid height 120) (HeaderAndFooterLayout.java:117-119)
	for (int32 I = 0; I < 10; ++I)
	{
		FMCButton B;
		B.X = GridX + (I % 2) * 158 + 4;                            // cell x + paddingLeft, alignHorizontallyCenter adds 0 (AbstractLayout.java:73-78)
		B.Y = GridY + (I / 2) * 24;                                 // rowYOffsets + paddingTop 0
		B.W = 150;
		B.H = 20;
		B.Text = MCPlainText(MCLang(GridLabels[I]));
		B.bKeyboard = bKbFocus;                                     // Q385: grid items are focus indices 2..11 (RebuildFocus order)
		B.bFocused = bKbFocus && Nav.Focused == 2 + I;
		B.Draw(L, Mx, My, NowMs);                                   // telemetry stays active: allowsTelemetry has no state here (OptionsScreen.java:72-75)
	}
	// Done, width 200 (OptionsScreen.java:79), centred in the 33-high footer: x = (int)(0.5 * (GuiW - 200)), y = GuiH - 33 + Math.round(0.5 * (33 - 20)) = GuiH - 26.
	FMCButton Done;
	Done.X = (MyGuiW - 200) / 2;
	Done.Y = MyGuiH - 26;
	Done.W = 200;
	Done.H = 20;
	Done.Text = MCPlainText(MCLang(TEXT("gui.done")));
	Done.bKeyboard = bKbFocus;                                      // Q385: Done is the last main-screen focus item
	Done.bFocused = bKbFocus && Nav.Focused == Nav.Items.Num() - 1;
	Done.Draw(L, Mx, My, NowMs);
}

// Q417: the option row tooltip, drawn last in DrawSub like WidgetTooltipHolder.refreshTooltipForNextRenderPass (holder.java:33-68) via GuiGraphicsExtractor.tooltip (:1234-1281), same hand-draw as MCWidgetTooltip (MCWidgets.cpp:100-124).
// shouldDisplay = isHovered || (isFocused && lastInputType.isKeyboard()) (holder:45); bFocused is passed already keyboard-gated. Positioner (holder:70-78): keyboard focus without hover -> BelowOrAbove (:73-74), else MenuTooltipPositioner (:76; besideCursor false from Tooltip.create, Tooltip.java:36,59-61).
static void MCOptionsRowTooltip(FMCGuiList& L, const FMCWidgetRect& Rect, bool bHovered, bool bFocused, int32 Mx, int32 My, const TArray<FMCRichText>& Message, int32 GuiW, int32 GuiH)
{
	if (!(bHovered || bFocused)) return; // holder:45 shouldDisplay
	// splitTooltip = font.split(message, 170) (Tooltip.java:118,142-144, MAX_WIDTH 170 :22) via MCGui_Split; per message line so the EMPTY line of the restart prefix keeps its empty line (MCGui_Split adds one for an empty text, MCGuiDraw.cpp:877).
	TArray<FMCRichText> Lines;
	for (const FMCRichText& M : Message) { TArray<FMCRichText> One; MCGui_SplitLine(M, 170, One); Lines.Append(One); }
	if (!Lines.Num()) return; // GGE:1227 !lines.isEmpty() gate
	int32 TextWidth = 0; // GGE:1245,1248-1252 max line width, font.width per line
	for (const FMCRichText& Ln : Lines) TextWidth = FMath::Max(TextWidth, L.WidthOf(Ln));
	const int32 TooltipW = TextWidth;             // GGE:1257
	const int32 TooltipH = -2 + Lines.Num() * 10; // GGE:1246,1253-1255 tempHeight, +10 per line (ClientTextTooltip.java:20-22)
	int32 PosX = 0, PosY = 0;
	if (!bHovered) MCTooltip_PositionBelowOrAbove(Rect, GuiW, GuiH, TooltipW, TooltipH, PosX, PosY); // holder:73-74
	else MCTooltip_PositionMenu(Rect, GuiW, GuiH, Mx, My, TooltipW, TooltipH, PosX, PosY);           // holder:76 MenuTooltipPositioner
	const int32 BoxX = PosX - 3 - 9, BoxY = PosY - 3 - 9; // TooltipRenderUtil.java:14,18,22-23 PADDING 3 MARGIN 9
	L.Sprite(TEXT("tooltip/background"), BoxX, BoxY, TooltipW + 24, TooltipH + 24); // TooltipRenderUtil.java:24-26 background blit, padded 3+3+18
	L.Sprite(TEXT("tooltip/frame"), BoxX, BoxY, TooltipW + 24, TooltipH + 24);      // TooltipRenderUtil.java:27 frame blit
	int32 LocalY = PosY; // GGE:1264
	for (const FMCRichText& Ln : Lines) { L.String(Ln, PosX, LocalY, -1, true); LocalY += 10; } // GGE:1266-1270 text pass, hasExtraSpace false
}

// A sub screen: title in the 33-high header, the options list, the row overlays, Done (OptionsSubScreen.java:27-53).
void FMCOptionsScreens::DrawSub(FMCGuiList& L, int32 Mx, int32 My, double NowMs)
{
	BuildRows();
	List.Layout(MyGuiW, MyGuiH);                                    // contents at y 33, height GuiH - 66 (OptionsSubScreen.java:41; HeaderAndFooterLayout.java:117-119 -> min(63, 33))
	FMCRichText TitleText = MCPlainText(MCPageTitle(Page));
	const int32 TitleW = L.WidthOf(TitleText);
	FMCTextLine Title;
	Title.Text = TitleText;
	Title.W = TitleW;
	Title.H = 9;
	Title.Y = 12;                                                   // Math.round(0.5 * (33 - 9)) (AbstractLayout.java:80-85)
	Title.X = (int32)(0.5 * (double)(MyGuiW - TitleW));             // FrameLayout align 0.5 (HeaderAndFooterLayout.java:33)
	if (Page == EPage::Video && IsRestartRequired())
	{
		// VideoSettingsScreen.java:166-175: vertical LinearLayout spacing 2 with title + restart warning; header height 20, offsetY = Math.round(0.5 * (33 - 20)) = 7.
		FMCRichText WarnText;
		FMCTextRun WarnRun;
		WarnRun.Text = MCLang(TEXT("options.restartRequired"));     // RESTART_REQUIRED withColor(-2142128) (VideoSettingsScreen.java:45)
		WarnRun.bHasColor = true;
		WarnRun.Color = (-2142128) & 0xFFFFFF;
		WarnText.Add(WarnRun);
		const int32 WarnW = L.WidthOf(WarnText);
		const int32 HeaderW = FMath::Max(TitleW, WarnW);
		const int32 HeaderX = (int32)(0.5 * (double)(MyGuiW - HeaderW));
		Title.Y = 7;
		Title.X = HeaderX + (int32)(0.5 * (double)(HeaderW - TitleW));
		Title.Draw(L, NowMs);
		FMCTextLine Warn;
		Warn.Text = WarnText;
		Warn.W = WarnW;
		Warn.X = HeaderX + (int32)(0.5 * (double)(HeaderW - WarnW));
		Warn.Y = 7 + 11;                                            // row 1: title height 9 + spacing 2 (LinearLayout vertical)
		Warn.Draw(L, NowMs);
	}
	else
	{
		Title.Draw(L, NowMs);
	}
	List.bKeyboardFocus = bKbFocus;                                 // Q385: the focused row widget is highlighted by the list (AW:223-230; ASB:36-40)
	List.FocusRow = bKbFocus && Nav.Focused == 0 ? FocusRow : INDEX_NONE;
	List.FocusChild = List.FocusRow >= 0 ? FocusChild : -1;
	List.bFocusArmed = bSliderArmed;                                // the focused slider's canChangeValue (ASB:28)
	List.Draw(L, Mx, My, NowMs);
	// The row overlay buttons are list children in Java (drawn inside the item pass); the fixed list API draws them after.
	// Cut off at the edges of the list like its other rows: they slid over the title and the Done button when the list was scrolled. The mouse counts inside the list only.
	TArray<FMCButton> Overlays;
	OverlayButtons(Overlays);
	const bool bInList = My >= 33 && My < MyGuiH - 33; const int32 ListMx = bInList ? Mx : -1000, ListMy = bInList ? My : -1000;
	L.Clip(0.0, 33.0, (double)MyGuiW, (double)FMath::Max(33, MyGuiH - 33));
	for (FMCButton& B : Overlays)
	{
		B.bKeyboard = bKbFocus;                                     // Q385: keyboard focus highlight (AW:223-230)
		if (bKbFocus && Nav.Focused == 0 && FocusRow >= 0)
		{
			int32 ORow = -1, OChild = -1;
			if (B.Id == 8 ? (ORow = LookRow(), OChild = 0, true) : MCOptOverlaySlot(B.Id, ORow, OChild)) if (ORow == FocusRow && OChild == FocusChild) B.bFocused = true;
		}
		B.Draw(L, ListMx, ListMy, NowMs);
	}
	if (Page == EPage::Video)
	{
		// Exclusive fullscreen mode slider, big row (VideoSettingsScreen.java:119-156). Value -1 -> caption + "options.fullscreen.current" (:135-137).
		FMCSlider Excl;
		Excl.X = MyGuiW / 2 - 155;                                  // OptionsList.java:157
		Excl.Y = RowTop(1) + 2;
		Excl.W = 310;                                               // big width (OptionsList.java:119)
		Excl.H = 20;
		Excl.Value = MCOpt_ModeSlider(ExclMode);
		Excl.bKeyboard = bKbFocus && Nav.Focused == 0 && FocusRow == 1 && FocusChild == 0; // row 1 child 0 is the exclusive slider
		Excl.bFocused = Excl.bKeyboard;
		Excl.bCanChangeValue = Excl.bKeyboard && bSliderArmed;      // ASB:28,37-39: highlighted track only while the value can change
		Excl.Text = MCPlainText(!MCOpt_Modes().Num() ? MCLang(TEXT("options.fullscreen.unavailable")) : MCGenericLabel(MCLang(TEXT("options.fullscreen.exclusive.mode")), MCOpt_ModeLabel(ExclMode)));
		Excl.Draw(L, ListMx, ListMy, NowMs);
	}
	L.Unclip();
	// Done, width 200 (OptionsSubScreen.java:51-53); the Accessibility footer is a LinearLayout with the link button instead (AccessibilityOptionsScreen.java:79-85).
	FMCButton Done;
	Done.W = 200;
	Done.H = 20;
	Done.Y = MyGuiH - 26;
	Done.X = Page == EPage::Accessibility ? (int32)(0.5 * (double)(MyGuiW - 358)) + 158 : (MyGuiW - 200) / 2; // 150 + spacing 8
	Done.Text = MCPlainText(MCLang(TEXT("gui.done")));
	Done.bKeyboard = bKbFocus;                                      // Q385: Done is focus item 1 on the sub pages (RebuildFocus order)
	Done.bFocused = bKbFocus && Nav.Focused == 1;
	Done.Draw(L, Mx, My, NowMs);
	if (Page == EPage::Accessibility)
	{
		FMCButton Link;
		Link.X = (int32)(0.5 * (double)(MyGuiW - 358));             // LinearLayout.horizontal().spacing(8): width 150 + 8 + 200 = 358
		Link.Y = MyGuiH - 26;
		Link.W = 150;
		Link.H = 20;
		Link.Text = MCPlainText(MCLang(TEXT("options.accessibility.link")));
		Link.bKeyboard = bKbFocus;                                  // Q385: the Accessibility link is focus item 2
		Link.bFocused = bKbFocus && Nav.Focused == 2;
		Link.Draw(L, Mx, My, NowMs);
	}
	// Q417: the option tooltips, LAST after everything else and outside every clip (the tooltip stratum renders over everything, MCWidgets.cpp:86). Hover only while the mouse is inside the list area (content y 33 .. GuiH - 33, HeaderAndFooterLayout.java:117-119; x implied by the widget rects).
	{
		const int32 RowLeftX = MyGuiW / 2 - 155; // OptionsList.java:157
		FMCWidgetRect HoverRect, FocusRect;
		TArray<FMCRichText> HoverMessage, FocusMessage;
		bool bHovered = false, bFocused = false;
		// The tooltip message of an option: MCOptionTooltipKey's key, prefixed with options.needsRestart + an empty line when the value differs from startup (Options.java:138-141,156-159; TOOLTIP_NEEDS_RESTART :89; startup captured in Open, MCOptionsScreens.cpp:34-38).
		auto AddOptionTip = [&](const FString& OptKey, const FMCOption& Opt, TArray<FMCRichText>& Out)
		{
			FString TipKey = MCOptionTooltipKey(OptKey, Opt);
			// Q418: with the high_contrast pack unavailable the row's tooltip is replaced (AccessibilityOptionsScreen.java:58-61 setTooltip(Tooltip.create(error key)))
			if (OptKey == TEXT("highContrast") && !List.bHighContrastAvailable) TipKey = TEXT("options.accessibility.high_contrast.error.tooltip");
			if (TipKey.IsEmpty()) return; // noTooltip(): nothing is shown (holder:41-43 tooltip == null)
			if ((OptKey == TEXT("preferredGraphicsBackend") && Opt.Value != StartupBackend) || (OptKey == TEXT("preferDXGIPresent") && Opt.Value != StartupDXGI))
			{
				Out.Add(MCPlainText(MCLang(TEXT("options.needsRestart")))); // :140,158 value != ...FromStartup
				Out.Add(MCPlainText(FString()));                            // :141,159 CommonComponents.EMPTY
			}
			Out.Add(MCPlainText(MCLang(*TipKey)));                          // GRAPHICS_API_TOOLTIP (:134,144) / PREFER_DXGI_TOOLTIP (:154,162) / the cachedConstantTooltip key
		};
		if (My >= 33 && My < MyGuiH - 33) // the mouse is inside the list area
		{
			// The overlay buttons first (list children over the row widgets, drawn after them at DrawSub above): Online Id 2 allowFriendRequests (OnlineOptionsScreen.java:38,92), Id 3 inGameNotification (:40,105); friendsList / xbox have no tooltip (:88-90,107-110).
			for (const FMCButton& B : Overlays)
			{
				if (Mx < B.X || My < B.Y || Mx >= B.X + B.W || My >= B.Y + B.H) continue; // AbstractWidget.isHovered rectangle (AW:60-63,321-323)
				bHovered = true; // shouldDisplay (holder:45); an overlay without a tooltip shows nothing
				HoverRect = FMCWidgetRect{ B.X, B.Y, B.W, B.H };
				if (B.Id == 2) HoverMessage.Add(MCPlainText(MCLang(TEXT("options.allowFriendRequests.tooltip"))));
				else if (B.Id == 3) HoverMessage.Add(MCPlainText(MCLang(TEXT("options.inGameNotification.tooltip"))));
				break;
			}
			// Then the row widgets: OptionsList.Entry geometry, widget x = GuiW/2 - 155 + slot * 160, y = getContentY = RowTop + 2, width 310 big else 150, height 20 (OptionsList.java:119,155-164; AbstractSelectionList.java:474-476; OptionInstance.java:122-124,209,217).
			if (!bHovered)
			{
				for (int32 I = 0; I < List.Rows.Num() && !bHovered; ++I)
				{
					const FMCOptionsList::FRow& R = List.Rows[I];
					if (!R.Header.IsEmpty()) continue; // the HeaderEntry FocusableTextWidget has no tooltip (OptionsList.java:187-216)
					for (int32 Slot = 0; Slot < (R.bBig ? 1 : 2) && !bHovered; ++Slot)
					{
						const FString& Key = Slot == 0 ? R.Left : R.Right;
						const int32 WX = RowLeftX + Slot * 160, WY = RowTop(I) + 2;
						const int32 WW = R.bBig ? 310 : 150;
						if (Mx < WX || My < WY || Mx >= WX + WW || My >= WY + 20) continue;
						bHovered = true;
						HoverRect = FMCWidgetRect{ WX, WY, WW, 20 };
						if (Key.IsEmpty())
						{
							// The Video exclusive mode slider: options.fullscreen.exclusive.mode.tooltip (VideoSettingsScreen.java:46,127-129)
							if (Page == EPage::Video && I == 1) HoverMessage.Add(MCPlainText(MCLang(TEXT("options.fullscreen.exclusive.mode.tooltip"))));
						}
						else if (const FMCOption* Opt = GMCOptions.Find(*Key)) AddOptionTip(*Key, *Opt, HoverMessage);
						break;
					}
				}
			}
		}
		// Keyboard focus: the focused row child (holder:45,73-74); bKbFocus gates it like lastInputType.isKeyboard(). Each widget has its own holder (holder.java:33-68 per widget), so the focused widget's tooltip shows even while another widget is hovered; the hovered holder itself uses Menu (isHovered true, holder:76).
		if (bKbFocus && Nav.Focused == 0 && FocusRow >= 0)
		{
			int32 CX = 0, CY = 0, CW = 0, CH = 0, OId = -1;
			FString Key;
			if (RowChildRect(FocusRow, FocusChild, CX, CY, CW, CH, Key, OId))
			{
				bFocused = true;
				FocusRect = FMCWidgetRect{ CX, CY, CW, CH };
				if (OId >= 0)
				{
					if (OId == 2) FocusMessage.Add(MCPlainText(MCLang(TEXT("options.allowFriendRequests.tooltip"))));     // OnlineOptionsScreen.java:38,92
					else if (OId == 3) FocusMessage.Add(MCPlainText(MCLang(TEXT("options.inGameNotification.tooltip")))); // OnlineOptionsScreen.java:40,105
				}
				else if (Key.IsEmpty())
				{
					if (Page == EPage::Video && FocusRow == 1) FocusMessage.Add(MCPlainText(MCLang(TEXT("options.fullscreen.exclusive.mode.tooltip")))); // VideoSettingsScreen.java:46,127-129
				}
				else if (const FMCOption* Opt = GMCOptions.Find(*Key)) AddOptionTip(*Key, *Opt, FocusMessage);
			}
		}
		if (bHovered) MCOptionsRowTooltip(L, HoverRect, true, false, Mx, My, HoverMessage, MyGuiW, MyGuiH); // MenuTooltipPositioner (holder:76)
		if (bFocused && !(bHovered && FocusRect.X == HoverRect.X && FocusRect.Y == HoverRect.Y && FocusRect.W == HoverRect.W && FocusRect.H == HoverRect.H))
			MCOptionsRowTooltip(L, FocusRect, false, true, Mx, My, FocusMessage, MyGuiW, MyGuiH); // BelowOrAbove (holder:73-74); skipped when the hovered widget is the focused one (already drawn with Menu)
	}
}

bool FMCOptionsScreens::Click(int32 Mx, int32 My)
{
	LastMx = Mx;
	LastMy = My;
	bKbFocus = false; // the last input is now the mouse (AW:226; ASB:37,93-103)
	if (LinkPage.bOpen) { LinkPage.Click(Mx, My); return true; } if (FriendsAsk.bOpen) { FriendsAsk.Click(Mx, My); return true; }
	switch (Page) // Q196: mouseClicked (Screen.java:127-131) goes to the open page's struct; its pending flags are consumed here
	{
	case EPage::Language:
	{
		const bool bHit = LanguageScreen.Click(Mx, My, FMCBoxInput::Twice() && LanguageScreen.bListFocused); // the first click was on the list too
		if (LanguageScreen.bPendingFontScreen) { LanguageScreen.bPendingFontScreen = false; Open(EPage::FontOptions); } // the options.font button opens FontOptionsScreen (LanguageSelectScreen.java:77-79)
		else if (LanguageScreen.bPendingClose) { LanguageScreen.bPendingClose = false; Page = EPage::Main; }            // onDone -> setScreen(lastScreen) = the main page (:91-102)
		return bHit;
	}
	case EPage::ResourcePacks:
	{
		const FMCPackScreen::EAction Act = PackScreen.Click(Mx, My);
		if (Act == FMCPackScreen::EAction::Done) { Page = EPage::Main; } // Done -> onClose -> commit (already run through OnDone) -> setScreen(lastScreen) (PackSelectionScreen.java:92-96,121-122)
		return Act != FMCPackScreen::EAction::None;
	}
	case EPage::Telemetry:
	{
		const bool bHit = TelemetryScreen.Click(Mx, My);
		if (TelemetryScreen.bPendingOpenDataFolder) { TelemetryScreen.bPendingOpenDataFolder = false; FPlatformProcess::ExploreFolder(*(FPaths::ProjectSavedDir() / TEXT("Logs"))); } // openDataFolder -> Blaze3D.openPath(getLogDirectory()) (:122-124); the UE logs live under the saved dir
		else if (TelemetryScreen.bPendingClose) { TelemetryScreen.bPendingClose = false; Page = EPage::Main; }          // Done -> onClose -> setScreen(lastScreen) (:73,126-129)
		TakeLinks(); return bHit; // confirmLink(this, PRIVACY_STATEMENT / RELEASE_FEEDBACK) (TelemetryInfoScreen.java:114-120)
	}
	case EPage::Credits:
	{
		if (bCreditsWinOpen) { if (CreditsWin.bFinished) bCreditsWinOpen = false; return true; } // the Win screen takes the click; the scroll end closes it back here (WinScreen.java:122-128)
		const bool bHit = CreditsScreen.Click(Mx, My);
		if (CreditsScreen.bPendingCredits) { CreditsScreen.bPendingCredits = false; OpenCreditsWin(); } // the credits button opens WinScreen(false, back here) (CreditsAndAttributionScreen.java:30,43-45)
		else if (CreditsScreen.bPendingClose) { CreditsScreen.bPendingClose = false; Page = EPage::Main; }                  // Done -> onClose -> setScreen(lastScreen) (:33,48-50)
		TakeLinks(); return bHit; // confirmLink(this, ATTRIBUTION / LICENSES) (:31-32)
	}
	case EPage::FontOptions:
	{
		const bool bHit = FontScreen.Click(Mx, My);
		if (FontScreen.bPendingClose) { FontScreen.bPendingClose = false; Page = EPage::Language; } // Done -> onClose -> setScreen(lastScreen) = the language screen (OptionsSubScreen.java:69-75)
		return bHit;
	}
	default: break;
	}
	if (Page == EPage::Main)
	{
		// Header widgets first (added first, OptionsScreen.java:51-52), then the grid, then Done (:79).
		if (FovSlider.Hit(Mx, My))
		{
			FovSlider.Click(Mx);                                    // setValueFromMouse (AbstractSliderButton.java:87-90,125-127)
			SyncFov();
			return true;
		}
		const int32 HeaderX = (int32)(0.5 * (double)(MyGuiW - FMath::Max(308, TitleWCache)));
		FMCButton OnlineBtn;
		OnlineBtn.X = HeaderX + 158;
		OnlineBtn.Y = 29;
		OnlineBtn.W = 150;
		OnlineBtn.H = 20;
		if (OnlineBtn.Hit(Mx, My))
		{
			Open(EPage::Online);                                    // OptionsScreen.java:104
			return true;
		}
		static const int32 GridTargets[10] = { (int32)EPage::Skin, (int32)EPage::Sound, (int32)EPage::Video, (int32)EPage::Controls, (int32)EPage::Language, (int32)EPage::Chat, (int32)EPage::ResourcePacks, (int32)EPage::Accessibility, (int32)EPage::Telemetry, (int32)EPage::Credits }; // the ten option buttons in display order (OptionsScreen.java:56-77)
		const int32 GridX = (int32)(0.5 * (double)(MyGuiW - 316));
		const int32 GridY = FMath::Min(91, MyGuiH - 153);
		for (int32 I = 0; I < 10; ++I)
		{
			FMCButton B;
			B.X = GridX + (I % 2) * 158 + 4;
			B.Y = GridY + (I / 2) * 24;
			B.W = 150;
			B.H = 20;
			if (!B.Hit(Mx, My)) continue;
			if (GridTargets[I] >= 0) Open((EPage)GridTargets[I]);
			return true;
		}
		FMCButton Done;
		Done.X = (MyGuiW - 200) / 2;
		Done.Y = MyGuiH - 26;
		Done.W = 200;
		Done.H = 20;
		if (Done.Hit(Mx, My))
		{
			Back();
			return true;
		}
		return false;
	}
	// Sub screens: the row overlays first (list children), then the list's own widgets, then the footer.
	bMirrorScrolling = MaxScroll() > 0 && Mx >= MyGuiW / 2 + 163 && Mx <= MyGuiW / 2 + 169 && My >= 33 && My < 33 + (MyGuiH - 66); // isOverScrollbar: x in [scrollBarX, scrollBarX + 6], y in [getY, getBottom) (AbstractScrollArea.java:70-77,149)
	TArray<FMCButton> Overlays;
	OverlayButtons(Overlays);
	for (const FMCButton& B : Overlays)
	{
		if (My < 33 || My >= MyGuiH - 33 || Mx < B.X || My < B.Y || Mx >= B.X + B.W || My >= B.Y + B.H) continue; // a row scrolled out of the list takes no clicks; widget mouseClicked rectangle (AbstractWidget.java:127-132,321-323)
		if (!B.bActive) return true;                                // the disabled narrator overlay: Java's inactive list widget takes no action (AbstractWidget.java:122-125)
		MCUi_Mark(); PressOverlay(B.Id);
		return true;
	}
	if (Page == EPage::Video)
	{
		FMCSlider Excl;
		Excl.X = MyGuiW / 2 - 155;
		Excl.Y = RowTop(1) + 2;
		Excl.W = 310;
		Excl.H = 20;
		if (My >= 33 && My < MyGuiH - 33 && Mx >= Excl.X && Mx < Excl.X + Excl.W && My >= Excl.Y && My < Excl.Y + Excl.H) { bExclDrag = true; DragExcl(Mx); return true; }
	}
	if (List.Click(Mx, My, FMCBoxInput::Shift())) return true;                     // AbstractContainerWidget.mouseClicked (AbstractContainerWidget.java:73-76)
	FMCButton Done;
	Done.W = 200;
	Done.H = 20;
	Done.Y = MyGuiH - 26;
	Done.X = Page == EPage::Accessibility ? (int32)(0.5 * (double)(MyGuiW - 358)) + 158 : (MyGuiW - 200) / 2;
	if (Done.Hit(Mx, My))
	{
		Back();
		return true;
	}
	if (Page == EPage::Accessibility)
	{
		FMCButton Link;
		Link.X = (int32)(0.5 * (double)(MyGuiW - 358));
		Link.Y = MyGuiH - 26;
		Link.W = 150;
		Link.H = 20;
		if (Link.Hit(Mx, My)) { MCUi_Click(); LinkPage.Open(MCLinks::AccessibilityHelp, false); return true; } // ConfirmLinkScreen.confirmLink(this, ACCESSIBILITY_HELP) (AccessibilityOptionsScreen.java:82)
	}
	return false;
}

void FMCOptionsScreens::Drag(int32 Mx, int32 My, double dY)
{
	LastMx = Mx;
	LastMy = My;
	bKbFocus = false; // the last input is now the mouse (AW:226; ASB:37)
	if (LayerOpen()) return;
	switch (Page) // Q196: mouseDragged (Screen.java:133-136) goes to the open page's struct; Credits has no drag (no scrollable widget)
	{
	case EPage::Language: LanguageScreen.Drag(Mx, My, dY); return;   // LanguageSelectScreen.java:85-88
	case EPage::ResourcePacks: PackScreen.Drag(Mx, My, dY); return;  // PackSelectionScreen.java:66-69
	case EPage::Telemetry: TelemetryScreen.Drag(Mx, My, dY); return; // TelemetryInfoScreen.java:83-86
	case EPage::FontOptions: FontScreen.Drag(Mx, My, dY); return;    // OptionsSubScreen.java:50-53
	case EPage::Credits: return;                                     // the credits screen has no draggable widget (CreditsAndAttributionScreen.java:36-41)
	default: break;
	}
	if (Page == EPage::Video && bExclDrag) { DragExcl(Mx); return; }
	if (Page == EPage::Main)
	{
		if (FovSlider.bDragging)
		{
			FovSlider.Drag(Mx);                                     // AbstractSliderButton.onDrag (ASB:139-143,154-161)
			SyncFov();
		}
		return;
	}
	List.Drag(Mx, My, dY);
	if (bMirrorScrolling) // keep MirrorScroll in step with the list's scroll bar drag (AbstractScrollArea.java:38-55)
	{
		const int32 ListBottom = 33 + (MyGuiH - 66);
		if (My < 33) MirrorScroll = 0.0;
		else if (My > ListBottom) MirrorScroll = (double)MaxScroll();
		else
		{
			const double Max = (double)FMath::Max(1, MaxScroll());  // Math.max(1, maxScrollAmount) (:45)
			MirrorScroll = FMath::Clamp(MirrorScroll + dY * (Max / (double)FMath::Max(1, (MyGuiH - 66) - ScrollerHeight())), 0.0, (double)MaxScroll()); // (:46-48)
		}
	}
}

void FMCOptionsScreens::Letgo() { bExclDrag = false; FovSlider.Release(); List.Letgo(); LanguageScreen.Release(); PackScreen.Release(); TelemetryScreen.Release(); FontScreen.List.Letgo(); }
void FMCOptionsScreens::Release()
{
	if (bExclDrag) { bExclDrag = false; MCUi_Click(); }
	MCUi_SliderRelease(FovSlider);                                            // AbstractSliderButton.onRelease (ASB:149-153)
	switch (Page) // Q196: mouseReleased (Screen.java:138-141)
	{
	case EPage::Language: LanguageScreen.Release(); return;         // LanguageSelectScreen.java:90-93
	case EPage::ResourcePacks: PackScreen.Release(); return;        // PackSelectionScreen.java:71-74
	case EPage::Telemetry: TelemetryScreen.Release(); return;       // TelemetryInfoScreen.java:88-91
	case EPage::FontOptions: FontScreen.Release(); return;          // OptionsSubScreen.java:55-58
	case EPage::Credits: return;                                     // nothing was grabbed there (CreditsAndAttributionScreen.java:36-41)
	default: break;
	}
	if (Page != EPage::Main) List.Release();
	bMirrorScrolling = false;
}

// Q418: Minecraft.hasControlDown (Minecraft.java:2421 reads the GLFW key state; MCMainMenu.cpp:1084-1086 pattern: the held-key state comes from the player controller).
static bool MCHasControlDown()
{
	UWorld* W = (GEngine && GEngine->GameViewport) ? GEngine->GameViewport->GetWorld() : nullptr;
	const APlayerController* PC = W ? W->GetFirstPlayerController() : nullptr;
	return PC != nullptr && (PC->IsInputKeyDown(EKeys::LeftControl) || PC->IsInputKeyDown(EKeys::RightControl));
}

void FMCOptionsScreens::Wheel(double ScrollY)
{
	bKbFocus = false; // the last input is now the mouse (AW:226; ASB:37)
	if (LayerOpen()) return;
	switch (Page) // Q196: mouseScrolled (Screen.java:143-146) goes to the open page's struct; Credits and the main screen have none
	{
	case EPage::Language: LanguageScreen.Wheel(ScrollY); return;    // LanguageSelectScreen.java:105-108
	case EPage::ResourcePacks: PackScreen.Wheel(ScrollY); return;   // PackSelectionScreen.java:76-79
	case EPage::Telemetry: TelemetryScreen.Wheel(ScrollY); return;  // TelemetryInfoScreen.java:93-96
	case EPage::FontOptions: FontScreen.Wheel(ScrollY); return;     // OptionsSubScreen.java:60-63
	case EPage::Credits: return;                                     // no scrollable widget (CreditsAndAttributionScreen.java:36-41)
	default: break;
	}
	if (Page == EPage::Main) return;                                // the main screen has no list (OptionsScreen.java:46-82)
	// Q418: ctrl + wheel on the Video page changes guiScale (VideoSettingsScreen.java:270-292 mouseScrolled).
	if (Page == EPage::Video && MCHasControlDown())
	{
		const FMCOption* GuiScale = GMCOptions.Find(TEXT("guiScale"));
		if (GuiScale && GuiScale->Type == FMCOption::Int) // :272 options.guiScale().values() instanceof ClampingLazyMaxIntRange
		{
			const int64 Old = (int64)GuiScale->Value;
			const int64 MaxInclusive = MCGui_MaxScale(); // ClampingLazyMaxIntRange.maxInclusive: what fits the window (Options.java:923-926)
			const int64 MinInclusive = (int64)GuiScale->Min; // minInclusive 0 (:78)
			const int64 AdjustedOld = Old == 0 ? MaxInclusive + 1 : Old; // :274-275 oldValue == 0 (AUTO) -> maxInclusive + 1; int64 so :276's +1 overflow matches Java's int wrap
			const int64 NewValue = AdjustedOld + (ScrollY > 0.0 ? 1 : ScrollY < 0.0 ? -1 : 0); // :276 adjustedOldValue + (int)Math.signum(scrollY)
			bool bInList = false;
			for (const FMCOptionsList::FRow& Row : List.Rows) if (Row.Header.IsEmpty() && (Row.Left == TEXT("guiScale") || Row.Right == TEXT("guiScale"))) { bInList = true; break; } // :278 list.findOption(guiScale) != null
			if (bInList && NewValue != 0 && NewValue <= MaxInclusive && NewValue >= MinInclusive) // :277 newValue != 0 && newValue <= maxInclusive && >= minInclusive
			{
				GMCOptions.Set(TEXT("guiScale"), (double)NewValue);   // :280 guiScale.set(newValue)
				if (List.OnChanged) List.OnChanged(TEXT("guiScale")); // instance.set -> options.save + apply (OptionInstance.java:217-221), as the list's own writes
				List.SetScrollAmount(0.0);                            // :282 list.setScrollAmount(0.0)
				MirrorScroll = 0.0;                                   // the screen's mirror of the list scroll
				return;                                               // :283 return true
			}
			return; // :288 return false: ctrl consumed the event, super.mouseScrolled (the list scroll) is not called
		}
	}
	if (LastMy < 33 || LastMy >= MyGuiH - 33) return; // not over the list (FMCOptionsList::Wheel)
	// A cycle button under the mouse consumes the wheel first (AbstractCycleButton.java:82-90); mirror the list's check so MirrorScroll stays in step.
	bool bConsumedByCycle = false;
	const int32 RowLeftX = MyGuiW / 2 - 155;
	int32 HitRow = INDEX_NONE;
	for (int32 I = 0; I < List.Rows.Num(); ++I)
	{
		const int32 Top = RowTop(I);
		const int32 H = List.Rows[I].Header.IsEmpty() ? 25 : (I == 0 ? 0 : 18) + 18;
		if (LastMx >= RowLeftX && LastMy >= Top && LastMx < RowLeftX + 310 && LastMy < Top + H) { HitRow = I; break; }
	}
	if (MCOptions_WheelCycles() && HitRow != INDEX_NONE && List.Rows[HitRow].Header.IsEmpty())
	{
		const FMCOptionsList::FRow& R = List.Rows[HitRow];
		const int32 ContentY = RowTop(HitRow) + 2;
		for (int32 Slot = 0; Slot < (R.bBig ? 1 : 2); ++Slot)
		{
			const FString& Key = Slot == 0 ? R.Left : R.Right;
			if (Key.IsEmpty()) continue;
			const FMCOption* Opt = GMCOptions.Find(Key);
			if (!Opt || !MCOptionIsCycle(*Opt)) continue; // only cycle buttons override mouseScrolled (AbstractCycleButton.java:82-90)
			if (!MCOptionRowActive(List, Key)) continue; // Q418: isMouseOver requires the widget active (AbstractWidget.java:173-175): an inactive widget does not consume the wheel
			const int32 WX = RowLeftX + Slot * 160;                 // OptionsList.java:157,162
			if (LastMx >= WX && LastMy >= ContentY && LastMx < WX + (R.bBig ? 310 : 150) && LastMy < ContentY + 20) { bConsumedByCycle = true; break; }
		}
	}
	List.Wheel(ScrollY);
	if (!bConsumedByCycle && MaxScroll() > 0) MirrorScroll = FMath::Clamp(MirrorScroll - ScrollY * 12.0, 0.0, (double)MaxScroll()); // scrollRate 12 (AbstractSelectionList.java:40; AbstractScrollArea.java:28-35)
}

bool FMCOptionsScreens::KeyPress(const FKey& Key, bool bShift, bool bCtrl)
{
	static const TPair<FKey, int32> Codes[] = { { EKeys::Escape, 41 }, { EKeys::Tab, 9 }, { EKeys::Enter, 40 }, { EKeys::SpaceBar, 44 }, { EKeys::BackSpace, 8 }, { EKeys::Delete, 127 }, { EKeys::Home, 1073741898 }, { EKeys::End, 1073741901 }, { EKeys::Right, 1073741903 },
		{ EKeys::Left, 1073741904 }, { EKeys::Down, 1073741905 }, { EKeys::Up, 1073741906 }, { EKeys::PageUp, 1073741899 }, { EKeys::PageDown, 1073741902 }, { EKeys::LeftControl, 1073742048 }, { EKeys::RightControl, 1073742052 } };
	int32 Vk = bCtrl && !FMCBoxInput::Alt() ? (Key == EKeys::A ? 97 : Key == EKeys::C ? 99 : Key == EKeys::V ? 118 : Key == EKeys::X ? 120 : -1) : -1; for (const TPair<FKey, int32>& C : Codes) if (Key == C.Key) Vk = C.Value;
	if (Vk < 0) return false; const bool bPacks = Page == EPage::ResourcePacks;
	if (bPacks && Vk == 118) FPlatformApplicationMisc::ClipboardPaste(PackScreen.Clipboard); // EditBox.java:334-339 isPaste reads the system clipboard
	this->Key(Vk, bShift, bCtrl);
	if (bPacks && (Vk == 99 || Vk == 120)) FPlatformApplicationMisc::ClipboardCopy(*PackScreen.Clipboard); // isCopy/isCut write the selection
	return Vk != 44; // EditBox.keyPressed knows no space (:347-348): it is typed when a box has the focus
}

void FMCOptionsScreens::Key(int32 Vk, bool bShift, bool bCtrl)
{
	// Q196: keyReleased (Screen.java:152-155) goes to the open page's struct. Vk uses the FMCGameScreens convention (MCGameScreens.cpp:461-477);
	// KeyPress above makes them from the keys, for the title page and in a world.
	if (LinkPage.bOpen) { LinkPage.Key(Vk, bShift); return; } if (FriendsAsk.bOpen) { FriendsAsk.Key(Vk, bShift); return; }
	switch (Page)
	{
	case EPage::Language:
	{
		int32 Code = Vk;
		if (Vk == 41) Code = 27;              // escape (LanguageSelectScreen.java:53-58 wants GLFW codes)
		else if (Vk == 40) Code = 13;         // enter applies + closes (:71-75)
		else if (Vk == 44) Code = 32;         // space also applies + closes when the list is focused (:66-70)
		else if (Vk == 1073741906) Code = 38; // up
		else if (Vk == 1073741905) Code = 40; // down (:80-84)
		LanguageScreen.Key(Code, bShift, bCtrl);
		if (LanguageScreen.bPendingClose) { LanguageScreen.bPendingClose = false; Page = EPage::Main; } // setScreen(lastScreen) (:91-102)
		return;
	}
	case EPage::ResourcePacks:
	{
		if (Vk == 41 && PackScreen.Escape()) return; // the question or notice over it
		if (Vk == 41) { CommitPacks(); Page = EPage::Main; return; } // escape -> onClose -> commit + setScreen(lastScreen) (PackSelectionScreen.java:92-96)
		int32 Code = Vk;
		if (Vk == 1073741906) Code = 82;      // up (GLFW, MCPackScreen.cpp:295-322)
		else if (Vk == 1073741905) Code = 81; // down; shift+arrow moves the entry (:305-315)
		PackScreen.Key(Code, bShift, bCtrl);
		return;
	}
	case EPage::Telemetry:
	{
		int32 Code = Vk;
		if (Vk == 41) Code = 27;              // escape closes (MCOptionsExtra.cpp:858-862)
		else if (Vk == 1073741906) Code = 38; // up scrolls the event widget
		else if (Vk == 1073741905) Code = 40; // down
		TelemetryScreen.Key(Code, bShift, bCtrl); TakeLinks();
		if (TelemetryScreen.bPendingClose) { TelemetryScreen.bPendingClose = false; Page = EPage::Main; }
		return;
	}
	case EPage::Credits:
	{
		if (bCreditsWinOpen) { CreditsWin.Key(Vk == 1073741906 ? 82 : (Vk == 44 ? 32 : Vk), true); return; } // WinScreen.Key: up 82, space 32, ctrl 1073742048/52 (MCWinScreen.h)
		CreditsScreen.Key(Vk == 41 ? 27 : Vk, bShift, bCtrl); TakeLinks();  // escape closes (MCOptionsExtra.cpp:391-394)
		if (CreditsScreen.bPendingClose) { CreditsScreen.bPendingClose = false; Page = EPage::Main; }
		return;
	}
	case EPage::FontOptions:
	{
		FontScreen.Key(Vk == 41 ? 27 : Vk, bShift, bCtrl);     // escape (MCOptionsExtra.cpp:450-453)
		if (FontScreen.bPendingClose) { FontScreen.bPendingClose = false; Page = EPage::Language; } // back to the language screen (OptionsSubScreen.java:69-75)
		return;
	}
	default: break;
	}
	// Q385: the main and sub pages keep the vanilla focus navigation (Screen.java:134-162): Tab 9, Enter 40, Space 44, keypad Enter 88,
	// GLFW RIGHT 1073741903 / LEFT 1073741904 / DOWN 1073741905 / UP 1073741906.
	if (Vk == 9 || Vk == 40 || Vk == 44 || Vk == 88 || (Vk >= 1073741903 && Vk <= 1073741906)) FocusKey(Vk, bShift);
}

// ConfirmLinkScreen.confirmLinkNow(this, uri) with trusted true
void FMCOptionsScreens::TakeLinks() { for (FString* P : { &CreditsScreen.PendingLink, &TelemetryScreen.PendingLink }) if (!P->IsEmpty()) { LinkPage.Open(*P, false); P->Empty(); } }

void FMCOptionsScreens::Char(TCHAR C)
{
	if (LayerOpen()) return;
	switch (Page) // Q196: charTyped (Screen.java:148-150); only the search boxes take text
	{
	case EPage::Language: LanguageScreen.Char(C); return;  // typed into the search box (LanguageSelectScreen.java:60-63)
	case EPage::ResourcePacks: PackScreen.Char(C); return; // PackSelectionScreen.java:49-54
	default: break;
	}
}

void FMCOptionsScreens::CommitPacks()
{
	// options.resourcePacks = the repository's selected list serialized = the display list reversed (PackSelectionModel.java:52-59; PackSelectionScreen.java:92-96; the key lives in GMCOptions.Strings, MCOptions.cpp:174,343)
	FString Json = TEXT("[");
	for (int32 I = PackScreen.Selected.Num() - 1; I >= 0; --I)
	{
		if (Json.Len() > 1) Json += TEXT(",");
		Json += FString::Printf(TEXT("\"%s\""), *PackScreen.Selected[I].Id);
	}
	Json += TEXT("]");
	if (GMCOptions.Strings.FindRef(TEXT("resourcePacks")) == Json) return; // Options.updateResourcePacks: nothing to reload
	GMCOptions.Strings.Add(TEXT("resourcePacks"), Json); GMCOptions.Save(FPaths::ProjectSavedDir() / TEXT("options.txt")); GMCServerPacks.ApplyPackTextures();
}

void FMCOptionsScreens::LoadSavedPacks()
{
	// the display list = repository.getSelectedPacks() reversed (PackSelectionModel.java:37-40); vanilla is already selected by Open() (ClientPackSource.java:39-42)
	const FString Raw = GMCOptions.Strings.FindRef(TEXT("resourcePacks"));
	TArray<FString> Saved;
	int32 Pos = 0;
	while (true)
	{
		const int32 Open = Raw.Find(TEXT("\""), ESearchCase::IgnoreCase, ESearchDir::FromStart, Pos);
		if (Open == INDEX_NONE) break;
		const int32 End = Raw.Find(TEXT("\""), ESearchCase::IgnoreCase, ESearchDir::FromStart, Open + 1);
		if (End == INDEX_NONE) break;
		Saved.Add(Raw.Mid(Open + 1, End - Open - 1));
		Pos = End + 1;
	}
	for (int32 I = 0; I < Saved.Num(); ++I) // each one inserted at the front: the display order ends up reversed(saved), as CommitPacks writes it
	{
		for (int32 A = 0; A < PackScreen.Available.Num(); ++A)
		{
			if (PackScreen.Available[A].Id != Saved[I]) continue;
			PackScreen.Selected.Insert(PackScreen.Available[A], 0);
			PackScreen.Available.RemoveAt(A);
			break;
		}
	}
}

void FMCOptionsScreens::OpenCreditsWin()
{
	// the credits button opens WinScreen(false, back to this screen) (CreditsAndAttributionScreen.java:30,43-45); data paths as the game's post-credits win (MCGameScreens.cpp:598-600)
	const FString DataDir = FPaths::ProjectContentDir() / TEXT("MCUnreal/Data");
	CreditsWin.Open(false, DataDir / TEXT("texts/end.txt"), DataDir / TEXT("texts/credits.json"), DataDir / TEXT("texts/postcredits.txt"), FString());
	bCreditsWinOpen = true;
	CreditsWinAccumMs = 0.0;
	LastCreditsWinMs = -1.0;
}