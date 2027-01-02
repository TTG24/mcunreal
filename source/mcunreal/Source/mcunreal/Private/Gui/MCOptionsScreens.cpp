#include "Gui/MCOptionsScreens.h"
#include "Player/MCKeyNames.h"
#include "Algo/Reverse.h"
#include "DynamicRHI.h"
#include "Gui/MCGuiDraw.h"
#include "Gui/MCHud.h"
#include "Gui/MCNarrator.h"
#include "Gui/MCTooltipBox.h"
#include "HAL/PlatformProcess.h"
#include "InputCoreTypes.h"
#include "Misc/App.h"
#include "Misc/Paths.h"
#include "Net/MCConnection.h"
#include "Net/MCFriendsService.h"
#include "Net/MCServerPacks.h"
#include "Player/MCOptions.h"
#include "Player/MCUnrealPlayerController.h"
#include "Sound/MCSoundLoops.h"
#include "Sound/MCSoundManager.h"
#if PLATFORM_WINDOWS
#include "Windows/WindowsHWrapper.h"
#endif

using EPage = FMCOptionsScreens::EPage;
namespace
{
// Every page of settings: what it is called, where Done leads, and its rows. # begins a heading, = takes the whole width, two names share a row, - leaves a place empty, @ is no setting but something of ours.
struct FPage { EPage Page, Under; const TCHAR* Title; TArray<const TCHAR*> Rows; }; const TArray<FPage>& Pages()
{
	static const TArray<FPage> All = {
		{ EPage::Sound, EPage::Main, TEXT("options.sounds.title"), { TEXT("=soundCategory_master"), TEXT("soundCategory_music soundCategory_record"), TEXT("soundCategory_weather soundCategory_block"), TEXT("soundCategory_hostile soundCategory_neutral"), TEXT("soundCategory_player soundCategory_ambient"), TEXT("soundCategory_voice soundCategory_ui"), TEXT("=soundDevice"), TEXT("showSubtitles directionalAudio"), TEXT("musicFrequency musicToast") } },
		{ EPage::Skin, EPage::Main, TEXT("options.skinCustomisation.title"), { TEXT("modelPart_cape modelPart_jacket"), TEXT("modelPart_left_sleeve modelPart_right_sleeve"), TEXT("modelPart_left_pants_leg modelPart_right_pants_leg"), TEXT("modelPart_hat mainHand") } },
		{ EPage::Chat, EPage::Main, TEXT("options.chat.title"), { TEXT("chatVisibility chatColors"), TEXT("chatLinks chatLinksPrompt"), TEXT("chatOpacity textBackgroundOpacity"), TEXT("chatScale chatLineSpacing"), TEXT("chatDelay chatWidth"), TEXT("chatHeightFocused chatHeightUnfocused"), TEXT("narrator autoSuggestions"), TEXT("hideMatchedNames reducedDebugInfo"), TEXT("onlyShowSecureChat saveChatDrafts") } },
		{ EPage::Mouse, EPage::Controls, TEXT("options.mouse_settings.title"), { TEXT("mouseSensitivity mouseWheelSensitivity"), TEXT("discrete_mouse_scroll invertXMouse"), TEXT("invertYMouse allowCursorChanges") } },
		{ EPage::Controls, EPage::Main, TEXT("controls.title"), { TEXT("@mouse @keys"), TEXT("toggleCrouch toggleSprint"), TEXT("toggleAttack toggleUse"), TEXT("autoJump sprintWindow"), TEXT("quitShortcuts operatorItemsTab") } },
		{ EPage::KeyBinds, EPage::Controls, TEXT("controls.keybinds.title"), {} },
		{ EPage::Online, EPage::Main, TEXT("options.online.title"), { TEXT("#options.online.friends.header"), TEXT("@friends @requests"), TEXT("inGameNotification @account"), TEXT("#options.online.servers.header"), TEXT("=allowServerListing"), TEXT("#options.online.realms.header"), TEXT("=realmsNotifications") } },
		{ EPage::Accessibility, EPage::Main, TEXT("options.accessibility.title"), { TEXT("narrator @controls"), TEXT("=@zoom"), TEXT("zoomToggle zoomLevel"), TEXT("zoomRemember zoomSmooth"), TEXT("showSubtitles highContrast"), TEXT("menuBackgroundBlurriness textBackgroundOpacity"), TEXT("backgroundForChatOnly chatOpacity"), TEXT("chatLineSpacing chatDelay"), TEXT("notificationDisplayTime bobView"), TEXT("screenEffectScale fovEffectScale"), TEXT("darknessEffectScale damageTiltStrength"), TEXT("glintSpeed glintStrength"), TEXT("hideLightningFlashes darkMojangStudiosBackground"), TEXT("panoramaScrollSpeed hideSplashTexts"), TEXT("narratorHotkey rotateWithMinecart"), TEXT("highContrastBlockOutline perspectiveWhileTyping"), TEXT("=scrollSettings") } },
		{ EPage::Video, EPage::Main, TEXT("options.videoTitle"), { TEXT("#options.video.display.header"), TEXT("=@mode"), TEXT("maxFps enableVsync"), TEXT("inactivityFpsLimit guiScale"), TEXT("fullscreen exclusiveFullscreen"), TEXT("gamma preferredGraphicsBackend"), TEXT("preferDXGIPresent -"), TEXT("#options.video.quality.header"), TEXT("=graphicsPreset"), TEXT("=performanceMode"), TEXT("=@look"), TEXT("biomeBlendRadius renderDistance"), TEXT("prioritizeChunkUpdates simulationDistance"), TEXT("ao renderClouds"), TEXT("particles mipmapLevels"), TEXT("entityShadows entityDistanceScaling"), TEXT("menuBackgroundBlurriness cloudRange"), TEXT("cutoutLeaves weatherRadius"), TEXT("textureFiltering maxAnisotropyBit"), TEXT("improvedFog improvedTransparency"), TEXT("#options.video.preferences.header"), TEXT("showAutosaveIndicator vignette"), TEXT("attackIndicator chunkSectionFadeInTime") } },
		{ EPage::Look, EPage::Video, TEXT("Advanced Graphics"), { TEXT("#Lighting"), TEXT("fabulousLook ultraLook"), TEXT("ultraPath ultraBounces"), TEXT("ultraRays fabulousSoftShadows"), TEXT("ultraHeld ultraMoon"), TEXT("#World"), TEXT("fabulousClouds fabulousParallax"), TEXT("ultraFine ultraWind"), TEXT("ultraWet ultraFog"), TEXT("ultraWaves ultraAurora"), TEXT("ultraTracks ultraParticles"), TEXT("ultraSteps ultraOres"), TEXT("ultraBiome ultraSand"), TEXT("ultraPiles ultraRain"), TEXT("ultraSound ultraHang"), TEXT("#Players & Mobs"), TEXT("ultraFur skinLayers3d"), TEXT("=ultraSkins"), TEXT("=ultraWeather"), TEXT("#Camera"), TEXT("=ultraColor"), TEXT("ultraLens ultraGlare"), TEXT("ultraFocus ultraBlur"), TEXT("ultraEnter ultraHdr"), TEXT("#Performance"), TEXT("ultraPace -"), TEXT("fabulousScale upscaler"), TEXT("ultraReconstruct frameGeneration"), TEXT("vramLimit workerThreads"), TEXT("ultraRange extendedRenderDistance"), TEXT("simpleFarLand precompileShaders") } },
		{ EPage::FontOptions, EPage::Language, TEXT("options.font.title"), { TEXT("forceUnicodeFont japaneseGlyphVariants") } } }; return All;
}
const FPage* InfoOf(EPage P) { return Pages().FindByPredicate([P](const FPage& I) { return I.Page == P; }); }
struct FDoor { EPage To; const TCHAR* Key; }; const FDoor Doors[] = { { EPage::Skin, TEXT("options.skinCustomisation") }, { EPage::Sound, TEXT("options.sounds") }, { EPage::Video, TEXT("options.video") }, { EPage::Controls, TEXT("options.controls") }, { EPage::Language, TEXT("options.language") }, { EPage::Chat, TEXT("options.chat") }, { EPage::ResourcePacks, TEXT("options.resourcepack") }, { EPage::Accessibility, TEXT("options.accessibility") }, { EPage::Telemetry, TEXT("options.telemetry") }, { EPage::Credits, TEXT("options.credits_and_attribution") } };
enum { DoneId = 100, HelpId, OnlineId }; FString OnOff(const TCHAR* Name, bool bOn) { return MCGenericLabel(MCLang(Name), MCLang(bOn ? TEXT("options.on") : TEXT("options.off"))); } void Save() { GMCOptions.Save(FPaths::ProjectSavedDir() / TEXT("options.txt")); }
const TArray<FIntVector>& Modes() // the sizes this screen can show, the largest first; asked for again every few seconds, for a screen may be plugged in
{
	static TArray<FIntVector> All; static double Asked = -100; if (const double Now = FPlatformTime::Seconds(); Now - Asked > 5) { Asked = Now; All.Reset(); FScreenResolutionArray A; if (GDynamicRHI && RHIGetAvailableResolutions(A, false)) for (int32 I = A.Num() - 1; I >= 0; --I) All.AddUnique(FIntVector(A[I].Width, A[I].Height, A[I].RefreshRate)); } return All;
}
FString ModeText(int32 I) { if (!Modes().Num()) return MCLang(TEXT("options.fullscreen.unavailable")); const FIntVector M = Modes().IsValidIndex(I) ? Modes()[I] : FIntVector::ZeroValue; return MCGenericLabel(MCLang(TEXT("options.fullscreen.exclusive.mode")), M.X ? MCLang(TEXT("options.fullscreen.entry"), { LexToString(M.X), LexToString(M.Y), LexToString(M.Z), TEXT("24") }) : MCLang(TEXT("options.fullscreen.current"))); }
void Changed(const FString& Key) // what a setting needs besides being stored
{
	Save(); MCApplyMcOptions(); FString Sound = Key; if (Sound.RemoveFromStart(TEXT("soundCategory_"))) { if (!GMCHud.Chat.Conn || !GMCHud.Chat.Conn->IsInPlay()) MCSoundManager::PreviewVolume(Sound, GMCOptions.Get(*Key)); } else if (Key == TEXT("highContrast")) { MCPacks_Want(TEXT("high_contrast"), GMCOptions.Get(Key) > 0); GMCServerPacks.ApplyPackTextures(); } else if (Key == TEXT("narrator")) GMCNarrator.UpdateNarratorStatus((int32)GMCOptions.Get(Key)); else if (Key == TEXT("soundDevice") || Key == TEXT("directionalAudio")) MCSound_Reload(); else if (Key == TEXT("musicFrequency")) MCSoundLoops::SetMusicFrequency();
}
}
FMCOptionPage* FMCOptionsScreens::Special() { return Page == EPage::Language ? (FMCOptionPage*)&Language : Page == EPage::Telemetry ? (FMCOptionPage*)&Reports : Page == EPage::Credits ? (FMCOptionPage*)&Credits : nullptr; }
void FMCOptionsScreens::Go(EPage To) { Letgo(); Page = To; Nav.Focused = -1; List.bFocusArmed = false; List.SetScroll(0); Fill(); }
void FMCOptionsScreens::Open(EPage To)
{
	if (FirstBackend < 0) { FirstBackend = GMCOptions.Get(TEXT("preferredGraphicsBackend")); FirstPresent = GMCOptions.Get(TEXT("preferDXGIPresent")); } LeaveTo = nullptr; if (To == EPage::Controls) ControlsFrom = Page == EPage::Accessibility ? Page : EPage::Main; if (To == EPage::Video) FullMode = Modes().IndexOfByKey(MCOptions_FullscreenMode()); List.OnChanged = &Changed; List.OnPress = [this](const FString& What) { Do(What); }; List.OnSlide = [this](double At) { FullMode = (int32)(FMath::Min(At, 0.99999) * (Modes().Num() + 1)) - 1; }; Go(To);
	if (To == EPage::ResourcePacks) { Packs.Open(); Packs.Choose(MCPacks_Selected()); Packs.OnOpenFolder = [] { FPlatformProcess::ExploreFolder(*(FPaths::ProjectSavedDir() / TEXT("resourcepacks"))); }; Packs.OnDone = [this](const TArray<FString>&) { TakePacks(); }; } else if (FMCOptionPage* P = Special()) { P->Open(); bFilm = false; }
}
bool FMCOptionsScreens::Back()
{
	if (Asks()) { Key(MCMenuKey::Esc, false, false); return true; } if (LeaveTo && Page == EPage::Chat) { const TFunction<void()> To = MoveTemp(LeaveTo); LeaveTo = nullptr; To(); return true; } if (Page == EPage::Main) return false; if (Page == EPage::Credits && bFilm) { bFilm = false; return true; } if (Page == EPage::ResourcePacks) { if (Packs.Escape()) return true; TakePacks(); } if (Page == EPage::Video) TakeMode();
	const FPage* I = InfoOf(Page); const EPage To = Page == EPage::Controls ? ControlsFrom : I ? I->Under : EPage::Main; const bool bLook = Page == EPage::Look; Go(To); if (bLook) List.SetScroll(VideoScroll); return true;
}
void FMCOptionsScreens::TakeMode()
{
	const FIntVector M = Modes().IsValidIndex(FullMode) ? Modes()[FullMode] : FIntVector::ZeroValue; FString& Now = GMCOptions.Strings.FindOrAdd(TEXT("fullscreenResolution")); if (M.X ? MCOptions_FullscreenMode() == M : Now.IsEmpty()) return; Now = M.X ? FString::Printf(TEXT("{\"width\":%d,\"height\":%d,\"red_bits\":8,\"green_bits\":8,\"blue_bits\":8,\"refresh_rate\":%d.0}"), M.X, M.Y, M.Z) : FString(); Save(); MCApplyMcOptions();
}
void FMCOptionsScreens::TakePacks() { TArray<FString> Ids = Packs.Chosen(); Algo::Reverse(Ids); const FString Text = MCPacks_ListText(Ids); FString& Now = GMCOptions.Strings.FindOrAdd(TEXT("resourcePacks")); if (Now == Text) return; Now = Text; Save(); GMCServerPacks.ApplyPackTextures(); }

void FMCOptionsScreens::Fill()
{
	List.Rows.Reset(); if (const FPage* I = InfoOf(Page)) for (const TCHAR* Text : I->Rows) { FMCOptionsList::FRow R; FString T = Text; if (T.RemoveFromStart(TEXT("#"))) R.Header = T; else if (T.RemoveFromStart(TEXT("="))) { R.bBig = true; R.Left = T; } else T.Split(TEXT(" "), &R.Left, &R.Right); List.Rows.Add(MoveTemp(R)); }
	auto HasContrast = [](const TArray<FMCPackScreen::FPack>& In) { return In.ContainsByPredicate([](const FMCPackScreen::FPack& P) { return P.Id == TEXT("high_contrast"); }); }; List.bHighContrastAvailable = !(Packs.Available.Num() + Packs.Selected.Num()) || HasContrast(Packs.Available) || HasContrast(Packs.Selected); const bool bFriends = GMCSocial.IsFriendListEnabled(); const int32 N = Modes().Num();
	List.Others = { { TEXT("@mouse"), { MCLang(TEXT("options.mouse_settings")) } }, { TEXT("@keys"), { MCLang(TEXT("controls.keybinds")) } }, { TEXT("@zoom"), { TEXT("Zoom Key: ") + MCKey_Say(GMCOptions.FindKey(TEXT("key.zoom"))->Key), TEXT("This key looks closer, the mouse wheel goes nearer and farther. Click to choose another key.") } }, { TEXT("@controls"), { MCLang(TEXT("options.controls")) } }, { TEXT("@friends"), { OnOff(TEXT("options.friendsList"), bFriends) } }, { TEXT("@requests"), { OnOff(TEXT("options.allowFriendRequests"), GMCSocial.IsAllowFriendRequests()), TEXT("options.allowFriendRequests.tooltip"), bFriends } }, { TEXT("@account"), { MCLang(TEXT("options.online.xboxSettings")) } }, { TEXT("@look"), { TEXT("Advanced Graphics...") } },
		{ TEXT("@mode"), { ModeText(FullMode), TEXT("options.fullscreen.exclusive.mode.tooltip"), true, FullMode < 0 ? 0 : FullMode >= N - 1 ? 1 : (FullMode + 1.5) / (N + 1) } } };
}
void FMCOptionsScreens::Do(const FString& What)
{
	if (What == TEXT("@mouse")) Open(EPage::Mouse); else if (What == TEXT("@keys") || What == TEXT("@zoom")) Open(EPage::KeyBinds); else if (What == TEXT("@controls")) Open(EPage::Controls); else if (What == TEXT("@account")) Link.Open(MCLinks::PrivacySettings, true); else if (What == TEXT("@look")) { TakeMode(); VideoScroll = List.GetScroll(); Open(EPage::Look); } else if (What == TEXT("@requests")) GMCSocial.ApplySettings(GMCSocial.IsFriendListEnabled(), !GMCSocial.IsAllowFriendRequests(), nullptr); if (What != TEXT("@friends")) return;
	auto Set = [](bool bList, bool bAsk) { GMCSocial.SetFriendListEnabled(bList); GMCSocial.SetAllowFriendRequests(bAsk); }; if (!GMCSocial.IsFriendListEnabled()) { Friends.Open([this, Set](bool bYes) { Friends.bOpen = false; if (bYes) { Set(true, true); GMCSocial.ApplySettings(true, true, nullptr); } }); return; } const bool bAsked = GMCSocial.IsAllowFriendRequests(); Set(false, false); GMCOptions.Set(TEXT("inGameNotification"), 0); GMCSocial.ApplySettings(false, false, [Set, bAsked](bool bDone) { if (!bDone) Set(true, bAsked); }); // asked first when it is switched on; on again when switching it off failed
}
void FMCOptionsScreens::Follow(FMCOptionPage& P) // does what a button of the page asked for
{
	const FMCOptionPage::EDoes What = P.Does; P.Does = FMCOptionPage::Nothing; if (P.Link.Len()) { Link.Open(P.Link, false); P.Link.Empty(); } switch (What) { case FMCOptionPage::Leave: Back(); break; case FMCOptionPage::Fonts: Open(EPage::FontOptions); break; case FMCOptionPage::Folder: FPlatformProcess::ExploreFolder(*(FPaths::ProjectSavedDir() / TEXT("Logs"))); break; case FMCOptionPage::Film: { const FString Dir = FPaths::ProjectContentDir() / TEXT("MCUnreal/Data/texts/"); Film.Open(false, Dir + TEXT("end.txt"), Dir + TEXT("credits.json"), Dir + TEXT("postcredits.txt"), FString()); bFilm = true; FilmAt = -1; break; } default: break; }
}
TArray<FMCButton> FMCOptionsScreens::Buttons() const // those that do not scroll
{
	const int32 M = GuiW / 2, Y = GuiH - 26; TArray<FMCButton> R; auto Add = [&](int32 Id, const TCHAR* Key, int32 X, int32 Py, int32 W) { FMCButton B = MCMenu_Button(Id, Key, X, Py, W); B.bKeyboard = bKeys; B.bFocused = bKeys && Nav.Has() && Nav.Items[Nav.Focused].Payload == Id; R.Add(B); };
	if (Page == EPage::Main) { Add(OnlineId, TEXT("options.online"), M + 4, 29, 150); for (int32 I = 0; I < UE_ARRAY_COUNT(Doors); ++I) Add(I, Doors[I].Key, I & 1 ? M + 4 : M - 154, FMath::Min(91, GuiH - 153) + I / 2 * 24, 150); } const bool bHelp = Page == EPage::Accessibility; Add(DoneId, TEXT("gui.done"), bHelp ? M - 21 : M - 100, Y, 200); if (bHelp) Add(HelpId, TEXT("options.accessibility.link"), M - 179, Y, 150); return R;
}
void FMCOptionsScreens::Press(int32 Id) { if (Id == DoneId) bLeave = !Back(); else if (Id == HelpId) Link.Open(MCLinks::AccessibilityHelp, false); else Open(Id == OnlineId ? EPage::Online : Doors[Id].To); }
TArray<FMCOptionsList::FCell> FMCOptionsScreens::Cells() const { return Page == EPage::Main ? TArray<FMCOptionsList::FCell>{ List.Cell(TEXT("fov"), GuiW / 2 - 154, 29, 150) } : List.Cells(); }

void FMCOptionsScreens::Focus() { Nav.ScreenW = GuiW; Nav.ScreenH = GuiH; Nav.Items.Reset(); int32 I = 1000; for (const auto& C : Cells()) Nav.Items.Add({ C.X, C.Y, C.W, 20, C.bActive, I++ }); for (const FMCButton& B : Buttons()) Nav.Items.Add({ B.X, B.Y, B.W, B.H, B.bActive, B.Id }); if (!Nav.Has()) Nav.Focused = -1; }
void FMCOptionsScreens::MoveFocus(int32 Vk, bool bShift)
{
	using namespace MCMenuKey; Focus(); bKeys = true; const auto All = Cells(); const FMCOptionsList::FCell* On = All.IsValidIndex(Nav.Focused) ? &All[Nav.Focused] : nullptr; const int32 Side = Vk == Left ? -1 : Vk == Right ? 1 : 0;
	if (Presses(Vk)) { if (!On) { if (Nav.PressSelection() >= 0) { MCUi_Click(); Press(Nav.Items[Nav.Focused].Payload); } } else if (!On->bActive) return; else if (!On->bCycle) List.bFocusArmed = !List.bFocusArmed; else { MCUi_Click(); List.Press(*On, 0, bShift ? -1 : 1); } return; } if (On && !On->bCycle && Side && List.bFocusArmed) { List.Step(*On, Side); return; }
	if (Tabs(Vk)) Nav.Tab(!bShift); else Nav.Arrow(Side ? (Side > 0 ? 3 : 2) : Way(Vk) > 0 ? 1 : 0); On = All.IsValidIndex(Nav.Focused) ? &All[Nav.Focused] : nullptr; List.bFocusArmed = On && !On->bCycle && Tabs(Vk); if (On && Page != EPage::Main) List.Show(*On); // a slider that was reached with Tab can be moved at once
}
void FMCOptionsScreens::PlayFilm(FMCGuiList& L, double NowMs)
{
	if (FilmAt < 0) FilmAt = NowMs;
#if PLATFORM_WINDOWS
	static const TPair<int32, int32> Faster[] = { { VK_UP, 82 }, { VK_SPACE, 32 }, { VK_LCONTROL, 1073742048 }, { VK_RCONTROL, 1073742052 } }; for (const auto& K : Faster) Film.Key(K.Value, FApp::HasFocus() && (::GetAsyncKeyState(K.Key) & 0x8000));
#endif
	for (; NowMs - FilmAt >= 50; FilmAt += 50) Film.Tick(1, GuiH); if (Film.bFinished) bFilm = false; else Film.Draw(GuiW, GuiH, L);
}
void FMCOptionsScreens::Tip(FMCGuiList& L, const FMCOptionsList::FCell& C, const FIntPoint* Mouse) const
{
	FString Key = C.Own ? C.Own->Tip : MCOptionTooltipKey(C.Key, *C.Option); if (C.Key == TEXT("highContrast") && !List.bHighContrastAvailable) Key = TEXT("options.accessibility.high_contrast.error.tooltip"); if (Key.IsEmpty()) return; TArray<FMCRichText> Lines; if ((C.Key == TEXT("preferredGraphicsBackend") && C.Option->Value != FirstBackend) || (C.Key == TEXT("preferDXGIPresent") && C.Option->Value != FirstPresent)) Lines = { MCPlainText(MCLang(TEXT("options.needsRestart"))), FMCRichText() }; TArray<FMCRichText> Text; MCGui_SplitLine(MCPlainText(MCLang(*Key)), 170, Text); Lines.Append(Text); MCTooltip_For(L, GuiW, GuiH, FMCWidgetRect{ C.X, C.Y, C.W, 20 }, Mouse, Lines);
}
void FMCOptionsScreens::Draw(FMCGuiList& L, int32 W, int32 H, int32 Mx, int32 My, double NowMs)
{
	GuiW = W; GuiH = H; LastMx = Mx; LastMy = My; if (Link.bOpen) { Link.Draw(L, W, H, Mx, My, NowMs); return; } if (Friends.bOpen) { Friends.Draw(L, W, H, Mx, My, NowMs); return; } if (Page == EPage::ResourcePacks) { Packs.Layout(W, H); Packs.Draw(L, Mx, My, NowMs); return; } if (Page == EPage::Credits && bFilm) { PlayFilm(L, NowMs); if (bFilm) return; } if (FMCOptionPage* P = Special()) { P->Draw(L, W, H, Mx, My, NowMs); return; }
	Fill(); List.Layout(W, H); Focus(); const auto All = Cells(); const FMCOptionsList::FCell* On = bKeys && All.IsValidIndex(Nav.Focused) ? &All[Nav.Focused] : nullptr; List.FocusKey = On ? On->Key : bKeys ? FString(TEXT("-")) : FString(); const FPage* I = InfoOf(Page); const FMCRichText Title = MCPlainText(MCLang(I ? I->Title : TEXT("options.title"))); const bool bRestart = Page == EPage::Video && (GMCOptions.Get(TEXT("preferredGraphicsBackend")) != FirstBackend || GMCOptions.Get(TEXT("preferDXGIPresent")) != FirstPresent); L.Centered(Title, W / 2, bRestart ? 7 : 12, -1); if (bRestart) L.Centered(MCPlainText(MCLang(TEXT("options.restartRequired"))), W / 2, 18, 0xFFDF5050);
	if (Page == EPage::Main) { for (const auto& C : All) List.DrawCell(L, C, Mx, My, NowMs); } else List.Draw(L, Mx, My, NowMs); for (const FMCButton& B : Buttons()) B.Draw(L, Mx, My, NowMs); if (Page == EPage::Main) return; const FIntPoint Mouse(Mx, My); const FMCOptionsList::FCell* Hot = List.Over(My) ? All.FindByPredicate([&](const auto& C) { return C.Has(Mx, My); }) : nullptr; if (Hot) Tip(L, *Hot, &Mouse); if (On && On != Hot) Tip(L, *On, nullptr);
}
bool FMCOptionsScreens::Click(int32 Mx, int32 My)
{
	LastMx = Mx; LastMy = My; bKeys = false; if (Link.bOpen) { Link.Click(Mx, My); return true; } if (Friends.bOpen) { Friends.Click(Mx, My); return true; } if (Page == EPage::ResourcePacks) { const FMCPackScreen::EAction A = Packs.Click(Mx, My); if (A == FMCPackScreen::EAction::Done) Go(EPage::Main); return A != FMCPackScreen::EAction::None; } if (FMCOptionPage* P = Special()) { if (bFilm) return true; const bool bHit = P->Click(Mx, My); Follow(*P); return bHit; }
	if (Page != EPage::Main) { if (List.Click(Mx, My, FMCBoxInput::Shift())) return true; } else if (const auto C = Cells()[0]; C.Has(Mx, My)) { List.Press(C, Mx, 1); return true; } for (const FMCButton& B : Buttons()) if (B.Hit(Mx, My)) { Press(B.Id); return true; } return false;
}
void FMCOptionsScreens::Drag(int32 Mx, int32 My, double By) { LastMx = Mx; LastMy = My; bKeys = false; if (Asks()) return; if (Page == EPage::ResourcePacks) Packs.Drag(Mx, My, By); else if (FMCOptionPage* P = Special()) P->Drag(My, By); else List.Drag(Mx, My, By); }
void FMCOptionsScreens::Letgo() { List.Letgo(); Packs.Release(); Language.Release(); Reports.Release(); }
void FMCOptionsScreens::Release() { List.Release(); Letgo(); }
void FMCOptionsScreens::Wheel(double By)
{
	bKeys = false; if (Asks() || Page == EPage::Main) return; if (Page == EPage::ResourcePacks) { Packs.Wheel(By); return; } if (FMCOptionPage* P = Special()) { P->Wheel(By); return; } bool bCtrl = false;
#if PLATFORM_WINDOWS
	bCtrl = FApp::HasFocus() && (::GetAsyncKeyState(VK_CONTROL) & 0x8000);
#endif
	if (Page != EPage::Video || !bCtrl) { List.Wheel(By, LastMx, LastMy); return; } const int32 Most = MCGui_MaxScale(), Was = (int32)GMCOptions.Get(TEXT("guiScale")), To = (Was ? Was : Most + 1) + FMath::Sign(By); if (To > 0 && To <= Most) { GMCOptions.Set(TEXT("guiScale"), To); Changed(TEXT("guiScale")); List.SetScroll(0); } // Ctrl and the wheel make everything larger or smaller
}
bool FMCOptionsScreens::KeyPress(const FKey& InKey, bool bShift, bool bCtrl)
{
	static const TPair<FKey, int32> Codes[] = { { EKeys::Escape, MCMenuKey::Esc }, { EKeys::Tab, MCMenuKey::Tab }, { EKeys::Enter, MCMenuKey::Enter }, { EKeys::SpaceBar, MCMenuKey::Space }, { EKeys::BackSpace, MCMenuKey::Back }, { EKeys::Right, MCMenuKey::Right }, { EKeys::Left, MCMenuKey::Left }, { EKeys::Down, MCMenuKey::Down }, { EKeys::Up, MCMenuKey::Up }, { EKeys::Delete, 127 }, { EKeys::Home, 1073741898 }, { EKeys::End, 1073741901 }, { EKeys::PageUp, 1073741899 }, { EKeys::PageDown, 1073741902 } }, Edit[] = { { EKeys::A, 97 }, { EKeys::C, 99 }, { EKeys::V, 118 }, { EKeys::X, 120 } };
	int32 Vk = -1; for (const auto& C : Codes) if (InKey == C.Key) Vk = C.Value; if (bCtrl && !FMCBoxInput::Alt()) for (const auto& C : Edit) if (InKey == C.Key) Vk = C.Value; if (Vk < 0) return false; Key(Vk, bShift, bCtrl); return Vk != MCMenuKey::Space; // the space bar may also be typed
}
void FMCOptionsScreens::Key(int32 Vk, bool bShift, bool bCtrl)
{
	if (Link.bOpen) { Link.Key(Vk, bShift); return; } if (Friends.bOpen) { Friends.Key(Vk, bShift); return; } if (Page == EPage::ResourcePacks) { if (Vk == MCMenuKey::Esc) Back(); else Packs.Key(Vk, bShift, bCtrl); return; } if (FMCOptionPage* P = Special()) { if (!bFilm) { P->Key(Vk, bShift, bCtrl); Follow(*P); } return; } if (MCMenuKey::Presses(Vk) || MCMenuKey::Tabs(Vk) || (Vk >= MCMenuKey::Right && Vk <= MCMenuKey::Up)) MoveFocus(Vk, bShift);
}
void FMCOptionsScreens::Char(TCHAR C) { if (Asks()) return; if (Page == EPage::ResourcePacks) Packs.Char(C); else if (FMCOptionPage* P = Special()) P->Char(C); }
