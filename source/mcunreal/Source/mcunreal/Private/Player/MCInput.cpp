// What a key, a click and the wheel do. First of all: what lies in front? That alone gets them; only with nothing in front they reach the world.
#include "MCUnrealPlayerController.h"
#include "Player/MCZoom.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Gui/MCChat.h"
#include "Gui/MCCreativeClicks.h"
#include "Gui/MCDeathScreen.h"
#include "Gui/MCDebugOptionsScreen.h"
#include "Gui/MCEditBox.h"
#include "Gui/MCErrorScreens.h"
#include "Gui/MCGameScreens.h"
#include "Gui/MCGuiDraw.h"
#include "Gui/MCHud.h"
#include "Gui/MCHudChat.h"
#include "Gui/MCIme.h"
#include "Gui/MCMainMenu.h"
#include "Gui/MCNarrator.h"
#include "Gui/MCScreen.h"
#include "Gui/MCSpectatorGui.h"
#include "Gui/MCTooltip.h"
#include "Gui/MCWheel.h"
#include "HAL/PlatformApplicationMisc.h"
#include "MCUnreal.h"
#include "Net/MCConnection.h"
#include "Net/MCDialog.h"
#include "Net/MCLanShare.h"
#include "Net/MCServerPacks.h"
#include "Net/MCTagStore.h"
#include "Player/MCDebugKeys.h"
#include "Player/MCHand.h"
#include "Player/MCKeyNames.h"
#include "Player/MCOptions.h"
#include "Player/MCPhysics.h"
#include "Render/MCEnter.h"
#include "Render/MCPostEffects.h"
#include "Sound/MCSoundManager.h"

using C = AMCUnrealPlayerController;
using EPage = FMCGameScreens::EKind;
extern int32 GMCameraType; extern bool GMCPauseSilent;
bool MCKey_Is(const FKey& Key, const TCHAR* OptionName);
void MCInput_LetGo(UMCConnection* Conn); // the item in use, when a page opens
uint32 GMCClicksSeen = 0;                // left presses that came through the engine

namespace
{
enum class EFront : uint8 { Title, Chat, Book, Sign, Advancements, Page, Dead, Creative, Menu, World };

EFront Front()
{
	const EPage K = GMCGameScreens.Kind; const bool bAsks = GMCMenuCodeOfConductOpen || (K != EPage::None && K != EPage::Connect); // questions of a server while joining are drawn by the title's widget
	if (GMCBootState == EMCBootState::Menu || GMCBootState == EMCBootState::ServerStarting || (GMCBootState == EMCBootState::Joining && bAsks)) return EFront::Title; if (MCChatTakesInput()) return EFront::Chat;
	if (GMCHud.Book.bOpen) return EFront::Book; if (GMCHud.Sign.bOpen) return EFront::Sign; if (GMCHud.bAdvOpen) return EFront::Advancements; if (K != EPage::None || GMCGameScreens.bDisconnected) return EFront::Page; if (GMCDeathOpen) return EFront::Dead;
	return GMCScr.Kind == MC_SCR_CLOSED ? EFront::World : GMCScr.Kind == MC_SCR_INVENTORY && GMCScr.bCreative ? EFront::Creative : EFront::Menu;
}

struct FAt { double X = 0, Y = 0; int32 W = 0, H = 0; bool bIs = false; explicit FAt(const C& P) { bIs = P.MCMcGuiMouse(X, Y, W, H); } int32 Px() const { return (int32)X; } int32 Py() const { return (int32)Y; } }; // the mouse in GUI pixels, and how large the GUI is

struct FHeld { bool bShift, bCtrl; explicit FHeld(const C& P) { bShift = P.IsInputKeyDown(EKeys::LeftShift) || P.IsInputKeyDown(EKeys::RightShift); bCtrl = (P.IsInputKeyDown(EKeys::LeftControl) || P.IsInputKeyDown(EKeys::RightControl)) && !P.IsInputKeyDown(EKeys::LeftAlt) && !P.IsInputKeyDown(EKeys::RightAlt); } }; // Ctrl with Alt is AltGr: it types

int32 Digit(const FKey& Key) { static const FKey All[] = { EKeys::Zero, EKeys::One, EKeys::Two, EKeys::Three, EKeys::Four, EKeys::Five, EKeys::Six, EKeys::Seven, EKeys::Eight, EKeys::Nine }; for (int32 I = 0; I < 10; ++I) if (Key == All[I]) return I; return -1; }

TCHAR Typed(const FKey& Key, const FHeld& H) // the letter of a key, 0 for one that types nothing
{
	if (H.bCtrl) return 0; const FString Name = Key.ToString(); if (Name.Len() == 1 && FChar::IsAlpha(Name[0])) return MCIme_TypedChar(FChar::ToLower(Name[0]), FChar::ToUpper(Name[0]), H.bShift); if (const int32 D = Digit(Key); D >= 0) return MCIme_TypedChar('0' + D, TEXT(")!@#$%^&*(")[D], H.bShift);
	static const struct { FKey Key; TCHAR Plain, Shifted; } Rest[] = { { EKeys::SpaceBar, ' ', ' ' }, { EKeys::Comma, ',', '<' }, { EKeys::Period, '.', '>' }, { EKeys::Slash, '/', '?' }, { EKeys::Semicolon, ';', ':' }, { EKeys::Apostrophe, '\'', '"' }, { EKeys::LeftBracket, '[', '{' }, { EKeys::RightBracket, ']', '}' }, { EKeys::Backslash, '\\', '|' }, { EKeys::Hyphen, '-', '_' }, { EKeys::Equals, '=', '+' }, { EKeys::Tilde, '`', '~' } };
	for (const auto& R : Rest) if (Key == R.Key) return MCIme_TypedChar(R.Plain, R.Shifted, H.bShift); return 0;
}

// Keys that move and change text. The boxes want the numbers of one table, the sign those of Windows.
int32 EditCode(const FKey& Key, bool bCtrl, bool bSign = false)
{
	static const struct { FKey Key; int32 Box, Sign; } All[] = { { EKeys::BackSpace, 8, 8 }, { EKeys::Enter, 13, 13 }, { EKeys::Tab, -1, 9 }, { EKeys::Delete, 127, 46 }, { EKeys::Home, 1073741898, 33 }, { EKeys::End, 1073741901, 35 }, { EKeys::PageUp, 1073741899, 1073741899 }, { EKeys::PageDown, 1073741902, 1073741902 },
		{ EKeys::Right, 1073741903, 39 }, { EKeys::Left, 1073741904, 37 }, { EKeys::Down, 1073741905, 1073741905 }, { EKeys::Up, 1073741906, 1073741906 } };
	for (const auto& K : All) if (Key == K.Key) return bSign ? K.Sign : K.Box; if (!bCtrl || !(Key == EKeys::A || Key == EKeys::C || Key == EKeys::V || Key == EKeys::X)) return -1; return FChar::ToLower(Key.ToString()[0]) - (bSign ? 32 : 0);
}

void SaveOptions() { GMCOptions.Save(FPaths::ProjectSavedDir() / TEXT("options.txt")); }
FMCKeyBindsScreen* AskingForKey() { if (GMCMenuOptionsOpen) return GMCMenuOptions.Page == FMCOptionsScreens::EPage::KeyBinds && GMCMenuKeyBinds.SelectedKey >= 0 ? &GMCMenuKeyBinds : nullptr; return GMCGameScreens.Kind == EPage::Options && GMCGameScreens.Options.Page == FMCOptionsScreens::EPage::KeyBinds && GMCGameScreens.KeyBinds.SelectedKey >= 0 ? &GMCGameScreens.KeyBinds : nullptr; }
void SendCreative(C& P) // what the creative page has decided
{
	UMCConnection* Conn = P.Connection; if (!Conn) return; MCCreative_Run(GMCScr.Creative, [Conn](int32 Slot, const FMCHudState::FSlot& S) { Conn->SendSetCreativeModeSlot((int16)Slot, S); }, [&P, Conn](const FMCHudState::FSlot& S) { if (S.ItemId < 0 || S.Count <= 0 || !P.MCCanDropItems()) return; Conn->SendSetCreativeModeSlot(-1, S); P.MCIncrementDropSpam(); });
}
const FKey& ButtonKey(int32 Button) { static const FKey All[] = { EKeys::LeftMouseButton, EKeys::RightMouseButton, EKeys::MiddleMouseButton }; return All[FMath::Clamp(Button, 0, 2)]; }
bool Copies(int32 Button) { return MCBoundKey(TEXT("key.pickItem")) == ButtonKey(Button); } // the key that copies a stack in creative may lie on any button
FMCScrollWheel Wheel;
}

// ---- clicks ----

static bool Twice(double& LastMs, int32& LastButton, int32 Button) { const double Now = FPlatformTime::Seconds() * 1000; const bool bTwice = LastButton == Button && Now - LastMs < 250; LastMs = Now; LastButton = Button; return bTwice; }

void C::MCInvRouteClick(int32 Button, int32)
{
	MCContainerMouse(); const EFront F = Front(); const FAt M(*this); const bool bLeft = Button == 0;
	switch (F)
	{
	case EFront::Title:
	{
		if (!MenuWidget) return; if (TestMouse.X >= 0) { MenuWidget->HandleMenuClick((int32)TestMouse.X, (int32)TestMouse.Y, Button); return; }
		FVector2D Px; int32 X = 0, Y = 0; if (MCGui_MousePx(Px)) { MenuWidget->WinToGui(Px.X, Px.Y, X, Y); MenuWidget->HandleMenuClick(X, Y, Button); } return;
	}
	case EFront::Chat: if (bLeft) GMCHud.Chat.Click(IsInputKeyDown(EKeys::LeftShift)); return;
	case EFront::Book: if (bLeft && M.bIs) GMCHud.Book.Click(M.W, M.H, M.X, M.Y, GMCScr.bShift); return;
	case EFront::Sign: if (bLeft && M.bIs) GMCHud.Sign.Press(M.W, M.H, M.X, M.Y); return;
	case EFront::Advancements: if (bLeft && M.bIs) if (const int32 Tab = GMCHud.AdvScreen.HitTab(M.W, M.H, M.Px(), M.Py()); Tab >= 0) GMCHud.SelectTab(Tab); return;
	case EFront::Page: if (M.bIs && (bLeft || GMCGameScreens.Kind == EPage::Options)) GMCGameScreens.Click(M.X, M.Y, Button, GMCScr.bShift); return; // the options go backwards with the right button
	case EFront::Dead: if (bLeft && M.bIs && DeathWidget) DeathWidget->HandleDeathClick(FMath::FloorToInt32(M.X), FMath::FloorToInt32(M.Y)); return;
	case EFront::Creative: { if (!M.bIs || !Connection) return; const bool bMiddle = McInvPressedButton == 2, bTwice = Twice(McInvLastClickMs, McInvLastClickButton, McInvPressedButton); GMCScr.Creative.Click(M.Px(), M.Py(), bMiddle ? 0 : Button, GMCScr.bShift, bMiddle, bTwice, M.W, M.H); SendCreative(*this); return; }
	case EFront::World: return; default: break;
	}
	// A menu with slots. An empty hand acts at once; with a stack in it the press begins a drag, and the release decides.
	if (!Connection) return; const int32 Hit = MCScreen_HitTestSlot(), Pressed = McInvPressedButton; if (Hit <= MCHitPart) { MCScreen_Click(Hit, Pressed == 2 ? 0 : Button, GMCScr.bShift ? 1 : 0, Connection); return; }
	const bool bOutside = Hit == MCHitOutside, bTwice = Twice(McInvLastClickMs, McInvLastClickButton, Pressed), bCopies = Copies(Pressed) && Connection->IsInstabuild(); const int32 Slot = FMath::Max(Hit, -1);
	GMCScr.bDoubleClicked = bTwice && GMCScr.LastClickSlot == Slot; GMCScr.LastClickSlot = Slot; GMCScr.bSkipNextRelease = false; if ((Pressed == 2 && !bCopies) || (Slot < 0 && !bOutside) || GMCScr.bQuickCrafting) return;
	if (GMCScr.Carried.Count > 0) { MCScreen_QuickCraftSetup(Pressed == 0, Pressed == 1, bCopies, Pressed); return; }
	MCScreen_Click(bOutside ? MCHitNothing : Slot, Pressed, bCopies ? 3 : bOutside ? 4 : GMCScr.bShift ? 1 : 0, Connection); GMCScr.bSkipNextRelease = true; // the release must not lay down again what was just picked up
}

void C::MCInvMouseReleased()
{
	MCContainerMouse(); if (GMCGameModeSwitcher.bOpen && Connection && McKeyDown(MCDModifierKey(), TEXT("f3"))) { GMCGameModeSwitcher.Take(Connection, Connection->JoinGameGameType); return; }
	const int32 Button = McInvPressedButton; const bool bMenu = GMCScr.Kind != MC_SCR_CLOSED && Connection, bCreative = GMCScr.Kind == MC_SCR_INVENTORY && GMCScr.bCreative;
	if (!bMenu) { if (Button == 0) { GMCHud.AdvScreen.bScrolling = false; GMCGameScreens.Release(); } return; } if (bCreative) { if (const FAt M(*this); M.bIs) { GMCScr.Creative.Release(M.Px(), M.Py(), Button, GMCScr.bShift, Button == 2, M.W, M.H); SendCreative(*this); } return; }

	const int32 Hit = MCScreen_HitTestSlot(), Slot = FMath::Max(Hit, -1); const auto EndDrag = [] { GMCScr.bQuickCrafting = false; };
	if (MCScreen_HandleDoublePress(Slot, GMCScr.bDoubleClicked, GMCScr.bShift, Button, Connection)) { GMCScr.bDoubleClicked = false; EndDrag(); return; }
	if (GMCScr.bQuickCrafting && GMCScr.QuickCraftingButton != Button) { EndDrag(); GMCScr.QuickCraftSlots.Reset(); GMCScr.bSkipNextRelease = true; return; } // another button in the middle of a drag calls it off
	if (GMCScr.bSkipNextRelease) { GMCScr.bSkipNextRelease = false; return; }
	if (GMCScr.bQuickCrafting && GMCScr.QuickCraftSlots.Num()) MCScreen_QuickCraftToSlots(Connection); else if (GMCScr.Carried.Count > 0) { const bool bOutside = Hit == MCHitOutside; MCScreen_Click(bOutside ? MCHitNothing : Slot, Button, Copies(Button) ? 3 : GMCScr.bShift && !bOutside ? 1 : 0, Connection); } EndDrag();
}

void C::TickMcScrQuickCraftDrag()
{
	if (!GMCScr.bQuickCrafting || GMCScr.Kind == MC_SCR_CLOSED || !Connection || (GMCScr.Kind == MC_SCR_INVENTORY && GMCScr.bCreative)) return; bool bHeld = false; for (int32 B = 0; B < 3; ++B) bHeld |= IsInputKeyDown(ButtonKey(B)); if (!bHeld) return;
	if (const int32 Hit = MCScreen_HitTestSlot(); Hit >= 0) MCScreen_QuickCraftDragAdd(Hit);
}

void C::MCContainerMouse() // where the mouse is now, not where the last frame saw it
{
	if (TestMouse.X >= 0) return; const FAt M(*this); if (!M.bIs) return; GMCHud.MouseX = M.X; GMCHud.MouseY = M.Y; if (GMCScr.Kind != MC_SCR_CLOSED && !GMCScr.bCursorGuiOverride) { GMCScr.CursorGuiX = (float)M.X; GMCScr.CursorGuiY = (float)M.Y; }
}
void C::MCPressed() { if (const FAt M(*this); M.bIs) FMCBoxInput::Pressed(M.X, M.Y); } // for bars and boxes that follow a drag by themselves
void C::MCInvClickPrimary() { ++GMCClicksSeen; McInvPressedButton = 0; MCPressed(); MCInvRouteClick(0, 0); }
void C::MCInvClickSecondary() { McInvPressedButton = 1; MCInvRouteClick(1, 0); }
void C::MCInvClickSwap() { McInvPressedButton = 2; if (GMCMenuOptionsOpen || GMCGameScreens.Kind == EPage::Options) MCInvRouteClick(2, 0); else if (Connection && GMCScr.Kind != MC_SCR_CLOSED) MCInvRouteClick(GMCHudState.SelectedSlot, 0); }
void C::MCInvShiftPressed() { GMCScr.bShift = true; }
void C::MCInvShiftReleased() { GMCScr.bShift = false; }

// ---- the wheel ----

void C::MCWheelNotches(double Right, double Up) // through the hotbar; a spectator without an open menu changes how fast one flies
{
	const FIntPoint Whole = Wheel.Add(Right, Up); const int32 By = FMCScrollWheel::Turn(Whole); if (Whole == FIntPoint::ZeroValue) return; if (!GMCPlayer.bSpectator) { MCCombatSelectSlot((FMath::Max(McLastSlot, 0) + 9 - FMath::Sign(By)) % 9); return; }
	if (!MCSpectatorGui_Wheel(*Connection, By)) GMCPlayer.AbilityFlySpeed = FMath::Clamp(GMCPlayer.AbilityFlySpeed + Whole.Y * 0.005f, 0.0f, 0.2f);
}
static double Notch(double By) { return (GMCOptions.Get(TEXT("discrete_mouse_scroll")) != 0 ? FMath::Sign(By) : By) * GMCOptions.Get(TEXT("mouseWheelSensitivity")); }
void C::MCWheelTurned(double Up)
{
	if (GMCScr.Kind == MC_SCR_CLOSED) { if (!McScreenAny() && Connection && Connection->IsInPlay()) MCWheelNotches(0, Up); return; } static double Rest = 0; Rest += Up; if (const int32 Rows = (int32)Rest) { Rest -= Rows; MCScreen_Wheel(0, -Rows); } // lists go by whole rows
}
static bool Free(const C& P);
void C::MCWheelEvent(double By)
{
	const double Up = Notch(By); if (Free(*this) && MCZoom_Wheel(Up)) return; if (MCMenu_Wheel(Up) || GMCGameModeSwitcher.bOpen) return; const EFront F = Front(); if (F == EFront::Chat || GMCGameScreens.Kind == EPage::InBed) { GMCHud.Chat.Wheel(Up, FHeld(*this).bShift); return; }
	if (F == EFront::Advancements) { GMCHud.AdvScreen.Wheel(0, Up); return; } if (GMCGameScreens.Kind != EPage::None || F == EFront::Dead) { GMCGameScreens.Wheel(Up); return; }
	if (F == EFront::Creative) if (const FAt M(*this); M.bIs) { FMCCreativeScreen& S = GMCScr.Creative; if (S.WheelBundle(M.Px(), M.Py(), 0, Up, M.W, M.H)) return; if (S.Items && S.Tab != FMCCreativeScreen::INVENTORY_TAB && S.Items(S.Tab).Num() > 45) { S.Scroll(M.Px(), M.Py(), Up, M.W, M.H); return; } } // first a bundle under the mouse, then the list
	MCWheelTurned(Up);
}
void C::MCWheelEventX(double By) // sideways: the advancements and a bundle go along
{
	const double Right = Notch(By); if (Right == 0 || !Connection || !Connection->IsInPlay()) return; const EFront F = Front(); if (F == EFront::Advancements) GMCHud.AdvScreen.Wheel(Right, 0); else if (F == EFront::Creative) { if (const FAt M(*this); M.bIs) GMCScr.Creative.WheelBundle(M.Px(), M.Py(), Right, 0, M.W, M.H); } else if (F == EFront::Menu) MCScreen_Wheel(Right, 0); else if (F == EFront::World && !McScreenAny() && !GMCGameModeSwitcher.bOpen) MCWheelNotches(Right, 0);
}
void C::MCHotbarNext() { MCWheelEvent(-1); }
void C::MCHotbarPrev() { MCWheelEvent(1); }

// ---- the keyboard, for whatever lies in front ----

void C::MCBindAnyKey(FKey Key) { if (FMCKeyBindsScreen* K = AskingForKey()) K->KeyPressed(Key); }

static void PauseKey(const FKey& Key, bool bShift)
{
	FMCPauseScreen& P = GMCGameScreens.Pause; P.bKeyboardNav = true; static const FKey Arrows[] = { EKeys::Up, EKeys::Down, EKeys::Left, EKeys::Right }; for (int32 I = 0; I < 4; ++I) if (Key == Arrows[I]) { P.Nav.Arrow(I); return; } if (Key == EKeys::Tab) { P.Nav.Tab(!bShift); return; }
	if (Key != EKeys::Enter && Key != EKeys::SpaceBar) return; const int32 On = P.Nav.PressSelection(); if (On < 0) return; const FMCFocusItem It = P.Nav.Items[On]; MCSoundManager::PlayUi(); GMCGameScreens.Click(It.X + It.W / 2.0, It.Y + It.H / 2.0, 0); P.bKeyboardNav = true; // the same as a click into its middle
}
static void StatsKey(const FKey& Key, const FHeld& H) // Ctrl with Tab or a number goes to another tab, if there is something in it
{
	if (!H.bCtrl) return; FMCStatsScreen& S = GMCGameScreens.Stats; const auto Full = [&S](int32 T) { return T == 0 || (!S.bLoading && (T == 1 ? S.ItemRows.Num() : S.MobRows.Num()) > 0); }; int32 To = -1;
	if (const int32 D = Digit(Key); D >= 0) To = D == 0 ? 2 : FMath::Min(D - 1, 2); else if (Key == EKeys::Tab) for (int32 I = 1; I < 3 && To < 0; ++I) if (const int32 T = (S.Tab + (H.bShift ? 3 - I : I)) % 3; Full(T)) To = T; if (To >= 0 && To != S.Tab) { S.Tab = To; MCSoundManager::PlayUi(); }
}
static void CreativeKey(C& P, const FKey& Key, const FHeld& H)
{
	const FAt M(P); if (!M.bIs) return; FMCCreativeScreen& S = GMCScr.Creative; using K = FMCCreativeScreen; int32 Does = Key == EKeys::Up ? K::EK_UP : Key == EKeys::Down ? K::EK_DOWN : -1; static const TPair<const TCHAR*, int32> Bound[] = { { TEXT("key.chat"), K::EK_CHAT }, { TEXT("key.swapOffhand"), K::EK_OFFHAND }, { TEXT("key.pickItem"), K::EK_PICK }, { TEXT("key.drop"), K::EK_DROP } };
	for (const auto& B : Bound) if (Does < 0 && Key == MCBoundKey(B.Key)) Does = B.Value; for (int32 I = 0; I < 9 && Does < 0; ++I) if (Key == MCBoundKey(*FString::Printf(TEXT("key.hotbar.%d"), I + 1))) Does = K::EK_DIGIT_1 + I; if (Does >= 0) S.Key(Does, H.bCtrl, M.Px(), M.Py(), M.W, M.H); SendCreative(P); if (!S.CapturesInput()) return;
	if (const int32 Edit = EditCode(Key, H.bCtrl); Edit >= 0 && Edit != 13)
	{
		FString Clip; const bool bPaste = Edit == 'v'; if (bPaste) FPlatformApplicationMisc::ClipboardPaste(Clip); const FString Had = S.Search.Value; S.Search.Key(Edit, H.bShift, H.bCtrl, Clip); if (!bPaste && !Clip.IsEmpty()) FPlatformApplicationMisc::ClipboardCopy(*Clip); if (S.Search.Value != Had) S.ScrollOffs = 0; return;
	}
	if (const TCHAR L = Typed(Key, H)) S.Char(L);
}
static void PageKey(C& P, const FKey& Key, const FHeld& H)
{
	FMCGameScreens& G = GMCGameScreens; const EPage K = G.Kind; const TCHAR L = Typed(Key, H); const int32 Edit = EditCode(Key, H.bCtrl);
	switch (K)
	{
	case EPage::None: case EPage::Connect: case EPage::LevelLoading: case EPage::Waiting: return; case EPage::Pause: PauseKey(Key, H.bShift); return; case EPage::Stats: StatsKey(Key, H); return;
	case EPage::InBed: if (Key == EKeys::Enter) G.Key(Key, H.bShift, H.bCtrl); else if (Edit >= 0 && !(H.bCtrl && Key.ToString().Len() == 1)) { FString Out; GMCHud.Chat.Key(Key, H.bShift, H.bCtrl, Out); } else if (L) GMCHud.Chat.Char(L); return;
	case EPage::Social: { const int32 D = Digit(Key), Code = Key == EKeys::Tab ? 9 : Key == EKeys::P ? 'P' : H.bCtrl ? D < 0 ? -1 : '0' + D : Edit; if (!(Code >= 0 && G.Social.Key(Code, H.bShift, H.bCtrl)) && L) G.Social.Char(L); return; }
	case EPage::Dialog: { const int32 Code = Key == EKeys::Tab ? 9 : Key == EKeys::Enter ? 40 : Key == EKeys::SpaceBar ? 44 : Edit; if (Code >= 0) G.Dialog.Key(Code, H.bShift, H.bCtrl); if (L) G.Dialog.Char(L); return; }
	case EPage::Win: { static const TPair<FKey, int32> Fast[] = { { EKeys::Up, 82 }, { EKeys::SpaceBar, 32 }, { EKeys::LeftControl, 1073742048 }, { EKeys::RightControl, 1073742052 } }; if (G.bWinOpen) for (const auto& F : Fast) if (Key == F.Key) G.Win.Key(F.Value, true); return; }
	default: // pages that know keys themselves; a space is a letter as well, unless it has pressed a button that went elsewhere
		if (Key == EKeys::Escape && K == EPage::BlockForm) return; if (G.Key(Key, H.bShift, H.bCtrl) && (Key != EKeys::SpaceBar || G.Kind != K)) return; if (G.Kind == K && L) G.Char(L); return;
	}
}

void C::MCScreenKey(FKey Key)
{
	if (McDebugKeyFrame == GFrameCounter) return; if (FMCKeyBindsScreen* K = AskingForKey()) { K->KeyPressed(Key); return; } if (GMCMenuOptionsOpen) return; const EPage Kind = GMCGameScreens.Kind;
	if (GMCBootState != EMCBootState::Playing && !(GMCBootState == EMCBootState::Joining && Kind != EPage::None && Kind != EPage::Connect && !MCMenu_WantsKeys())) return; const FHeld H(*this); if (GMCDeathOpen) { if (DeathWidget) DeathWidget->HandleDeathKey(Key, H.bShift); return; }
	const EFront F = Front(); if (Key == EKeys::P && F == EFront::World && !GMCPauseSilent && !GMCChatOpen) { if (McKeyDown(MCDModifierKey(), TEXT("f3")) && MCKey_Is(Key, TEXT("key.debug.focusPause"))) return; if (Connection) GMCGameScreens.OpenSocial(); else GMCHud.Chat.Add(MCPlainText(MCLang(TEXT("multiplayer.other_players.not_available"))), FMCChat::System); return; }
	if (Kind != EPage::None) { PageKey(*this, Key, H); if (Kind != EPage::Dialog && Kind != EPage::Win && Kind != EPage::Social) return; } if (GMCScr.Kind == MC_SCR_INVENTORY && GMCScr.bCreative) { CreativeKey(*this, Key, H); return; }
	const TCHAR L = Typed(Key, H); if (GMCScr.Kind != MC_SCR_CLOSED && Connection && MCScreen_Key(Key, EditCode(Key, H.bCtrl), Typed(Key, { H }), H.bShift, H.bCtrl, WasInputKeyJustPressed(Key))) return;
	if (GMCHud.Book.bOpen) { if (const int32 E = EditCode(Key, H.bCtrl); E >= 0) GMCHud.Book.Key(E, H.bShift, H.bCtrl); else if (L) GMCHud.Book.Char(L); } else if (GMCHud.Sign.bOpen) { if (const int32 E = EditCode(Key, H.bCtrl, true); E >= 0) GMCHud.Sign.Type(E, H.bShift, H.bCtrl); else if (L) GMCHud.Sign.Char(L); }
}

// ---- Escape: one step back ----

void C::MCInvCloseKey()
{
	if (MCChatTakesInput()) { MCMenu_CloseChat(); return; } if (MCMenu_WantsKeys()) { MCMenu_TestKey(EKeys::Escape); return; } if (GMCPauseSilent) { GMCPauseSilent = false; return; } if (GMCHud.Book.bOpen) { GMCHud.Book.Close(); return; } if (GMCHud.Sign.bOpen) { GMCHud.Sign.Close(); return; } if (GMCHud.bAdvOpen) { GMCHud.CloseAdvancements(); return; } if (MCEnter_Leaving()) return;
	FMCGameScreens& G = GMCGameScreens; if (G.bDisconnected) { if (G.Disconnect.ReconfigSince >= 0 || G.Disconnect.bLeaving) return; G.bDisconnected = false; GMCBootState = EMCBootState::Menu; if (G.Disconnect.bBackToServerList) GMCMenuScreen = EMCMenuScreen::ServerList; return; }
	switch (G.Kind)
	{
	case EPage::ModPage: return; // the mod hears the key and closes its page itself
	case EPage::Options: if (AskingForKey()) G.KeyBinds.KeyPressed(EKeys::Escape); else if (!G.Options.Back()) { G.Open(EPage::Pause); SaveOptions(); MCApplyMcOptions(); } return;
	case EPage::Pause: case EPage::DebugOptions: G.Close(); return; case EPage::Stats: G.Close(); G.Open(EPage::Pause); return; case EPage::InBed: G.InBed.KeyEscape(); return; case EPage::Social: G.Social.Escape(); return; case EPage::EnvAttributes: case EPage::WorldOptions: G.Key(EKeys::Escape, false, false); return;
	case EPage::BlockForm: if (!G.Form->Escape()) G.Close(); return; case EPage::Dialog: G.Dialog.Key(41, false, false); return; case EPage::Waiting: G.Waiting.Key(41); return; case EPage::Win: G.FinishWin(); return; default: break;
	}
	if (GMCScr.Kind != MC_SCR_CLOSED) { if (!MCScreen_BookEscape() && Connection) MCScreen_Close(true, Connection); return; } if (GMCDeathOpen) return;
	if (GMCBootState == EMCBootState::Playing) { GMCPauseSilent = GMCServerPacks.ServerKey == MCOwnWorldKey() && !GMCLanShare.bIsOpen && McKeyDown(MCDModifierKey(), TEXT("f3")); if (!GMCPauseSilent) G.Open(EPage::Pause); } MCInput_LetGo(Connection); // with F3 the own world stands still without a page
}

// ---- keys of the world ----

bool C::McScreenAny() const { return GMCHud.Book.bOpen || GMCHud.Sign.bOpen || GMCHud.bAdvOpen || GMCGameScreens.Kind != EPage::None || GMCGameScreens.bDisconnected || GMCPauseSilent; }
static bool Free(const C& P) { return P.Connection && P.Connection->IsInPlay() && GMCScr.Kind == MC_SCR_CLOSED && !GMCChatOpen && !P.McScreenAny(); }
static bool WithF3(const C& P) { return P.McKeyDown(MCDModifierKey(), TEXT("f3")); }
void C::McZoomKey(float Seconds) { MCZoom_Frame(McKeyDown(MCBoundKey(TEXT("key.zoom")), TEXT("zoom")), Free(*this) && !GMCDeathOpen && !WithF3(*this), Connection && Connection->IsInPlay() && !GMCDeathOpen, Seconds); }

void C::MCInvToggleInventory()
{
	if (!Connection || !Connection->IsInPlay() || McScreenAny()) return; const FMCScreenState& S = GMCScr; const bool bOpen = S.Kind != MC_SCR_CLOSED, bTypes = S.Kind == MC_SCR_INVENTORY && S.bCreative ? S.Creative.CapturesInput() : bOpen && S.Book.bOpen && S.Book.SearchBox.bFocused; if (bTypes || (S.Kind == MC_SCR_ANVIL && S.AnvilBox.bFocused)) return; if (bOpen) MCScreen_Close(true, Connection); else MCScreen_OpenInventory();
}
void C::MCPickItemKey() { if (Connection && GMCScr.Kind == MC_SCR_CLOSED && !GMCChatOpen && !McScreenAny() && !GMCHand.bUsing) MCPickBlockOrEntity(this); }
void C::MCSpectatorHotbarKey() { if (GMCPlayer.bSpectator && Free(*this)) MCSpectatorGui_Action(*Connection); }
void C::MCAdvToggleKey() { if (GMCBootState != EMCBootState::Playing || GMCScr.Kind != MC_SCR_CLOSED) return; if (GMCHud.bAdvOpen) GMCHud.CloseAdvancements(); else if (!GMCHud.Book.bOpen && !GMCHud.Sign.bOpen && GMCGameScreens.Kind == EPage::None && !GMCPauseSilent) GMCHud.OpenAdvancements(); }
void C::MCChatToggleKey() { if (GMCBootState == EMCBootState::Playing && GMCScr.Kind == MC_SCR_CLOSED && !McScreenAny() && !(WithF3(*this) && MCKey_Is(EKeys::T, TEXT("key.debug.reloadResourcePacks")))) MCMenu_OpenChat(FString()); }
void C::MCCommandKey() { if (GMCBootState == EMCBootState::Playing && GMCScr.Kind == MC_SCR_CLOSED && !McScreenAny()) MCMenu_OpenChat(TEXT("/")); }
void C::MCHideHudKey() { if (GMCBootState == EMCBootState::Playing && !GMCChatOpen && !McScreenAny()) GMCHud.bHidden = !GMCHud.bHidden; }

void C::MCCombatSelectSlot(int32 Slot)
{
	if (GMCDeathOpen || !Free(*this)) return; Slot = FMath::Clamp(Slot, 0, 8); if (GMCPlayer.bSpectator) { MCSpectatorGui_Slot(*Connection, Slot); return; } if (Slot == McLastSlot) return;
	McLastSlot = GMCHudState.SelectedSlot = Slot; GMCHudState.bSlotEverArrived = true; Connection->SendSetCarriedItem((int16)Slot);
}
void C::MCWorldSlotKey(int32 Slot) // in creative with a second key it saves or loads a whole hotbar
{
	if (!Connection || !Connection->IsInPlay() || GMCDeathOpen || McDebugKeyFrame == GFrameCounter) return; const bool bSave = IsInputKeyDown(MCBoundKey(TEXT("key.saveToolbarActivator"))), bLoad = IsInputKeyDown(MCBoundKey(TEXT("key.loadToolbarActivator")));
	if ((bSave || bLoad) && !GMCPlayer.bSpectator && Connection->JoinGameGameType == MCWire::Creative && GMCScr.Kind == MC_SCR_CLOSED && GMCGameScreens.Kind == EPage::None) GMCScr.Creative.HotbarLoadOrSave(Slot, bLoad, bSave); else MCCombatSelectSlot(Slot);
}
void C::MCDropKey()
{
	enum { All = 4, One = 5 }; if (!Connection || !Connection->IsInPlay() || GMCDeathOpen || IsLookInputIgnored() || GMCPlayer.bSpectator) return; const bool bAll = IsInputKeyDown(EKeys::LeftControl) || IsInputKeyDown(EKeys::RightControl); FMCHudState::FSlot& S = GMCHudState.Inventory[36 + GMCHudState.SelectedSlot];
	Connection->SendPlayerAction(bAll ? All : One, 0, 0, 0, MCWire::Down, 0); if (S.ItemId >= 0 && S.Count > 0) { S.Count = bAll ? 0 : S.Count - 1; GMCHand.Swing(0, 1, 6); } // it leaves the hotbar at once
}
void C::MCSwapHandsKey() { enum { Swap = 8 }; if (Connection && Connection->IsInPlay() && !GMCDeathOpen && !IsLookInputIgnored() && !GMCPlayer.bSpectator) Connection->SendPlayerAction(Swap, 0, 0, 0, MCWire::Down, 0); }

static void QuickActions(UMCConnection* Conn) // the server's page for this key, or the list of them if there are several
{
	const TArray<int32>* Ids = GMCTags.Find(TEXT("minecraft:dialog"), TEXT("minecraft:quick_actions")); const auto* All = Conn->Registries.Find(TEXT("minecraft:dialog")); if (!Ids || !All || !Ids->Num()) return;
	FNbtTag Name; Name.Type = ENbtType::String; if (Ids->Num() > 1) Name.Str = TEXT("minecraft:quick_actions"); else if (All->IsValidIndex((*Ids)[0])) Name.Str = (*All)[(*Ids)[0]].Key; if (FMCDialogData D; FMCDialogData::Read(Name, &Conn->Registries, D)) GMCGameScreens.ShowDialog(MoveTemp(D));
}
void MCToggleFriendsKey()
{
	auto& F = GMCMenuFriends; if (F.bOpen) { if (F.TypingNow() || F.CoversBackground()) return; if (F.OnClose) F.OnClose(); else F.bOpen = false; return; } if (GMCChatOpen || GMCHud.Book.bOpen || GMCHud.Sign.bOpen || GMCScr.Kind != MC_SCR_CLOSED) return; // it lies over the title and the pause menu
	if (GMCBootState == EMCBootState::Playing ? GMCGameScreens.Kind != EPage::None && GMCGameScreens.Kind != EPage::Pause : GMCMenuScreen != EMCMenuScreen::Title) return;
	for (const bool bOther : { GMCMenuOptionsOpen, GMCMenuWarningOpen, GMCMenuCodeOfConductOpen, GMCMenuDisconnectOpen, GMCMenuOnboardingOpen, GMCMenuSafeModeFailedOpen, GMCMenuErrorOpen, GMCMenuDatapackFailureOpen, GMCMenuOutOfMemoryOpen }) if (bOther) return; F.OnClose = [] { GMCMenuFriends.bOpen = false; }; F.Open();
}

void C::MCWorldActivatorKey(FKey Key) // the keys that the player can lay elsewhere
{
	if (GMCBootState != EMCBootState::Playing) return; const auto Is = [&Key](const TCHAR* Name) { return MCKey_Is(Key, Name); }; const bool bF3 = WithF3(*this); if (Is(TEXT("key.fullscreen"))) { if (!bF3) MCToggleFullscreen(); return; } if (Is(TEXT("key.screenshot"))) { if (!bF3) MCScreenshotGrab(FHeld(*this).bShift); return; } if (Is(TEXT("key.friends"))) { if (!bF3) MCToggleFriendsKey(); return; }
	const bool bTypes = GMCChatOpen || (GMCScr.Kind != MC_SCR_CLOSED && (GMCScr.AnvilBox.bFocused || GMCScr.Book.SearchBox.bFocused)); if (Key == EKeys::B && (IsInputKeyDown(EKeys::LeftControl) || IsInputKeyDown(EKeys::RightControl)) && !bTypes && GMCNarrator.IsActive() && GMCOptions.Get(TEXT("narratorHotkey")) != 0) if (FMCOption* N = GMCOptions.Find(TEXT("narrator"))) { N->Value = ((int32)N->Value + 1) % 4; SaveOptions(); GMCNarrator.UpdateNarratorStatus((int32)N->Value); }
	if (GMCDeathOpen || GMCScr.Kind != MC_SCR_CLOSED || GMCChatOpen || McScreenAny() || MCPacks_OverlayUp()) return; if (bF3) for (const FMCKeyMapping& M : GMCOptions.Keys) if (M.Name.StartsWith(TEXT("key.debug.")) && M.Name != TEXT("key.debug.modifier") && M.Name != TEXT("key.debug.overlay") && M.Name != TEXT("key.debug.crash") && Is(*M.Name)) return; // held with F3 the key belongs to that
	if (Is(TEXT("key.smoothCamera"))) bMcSmoothCamera = !bMcSmoothCamera; if (Is(TEXT("key.toggleSpectatorShaderEffects"))) MCToggleSpectatorPostEffect(); if (Is(TEXT("key.quickActions")) && Connection && Connection->IsInPlay()) QuickActions(Connection);
}

// ---- the view ----

void C::MCTogglePerspective() // from the eyes, from behind, from the front. Also while typing when the player wants that, but then only with an F key, which types nothing
{
	if (GMCBootState == EMCBootState::Playing && (GMCChatOpen || McScreenAny() || GMCScr.Kind != MC_SCR_CLOSED || GMCDeathOpen || MCPacks_OverlayUp()))
	{
		const FMCKeyMapping* K = GMCOptions.FindKey(TEXT("key.togglePerspective")); FString Name = K ? K->Key : FString(); if (GMCOptions.Get(TEXT("perspectiveWhileTyping")) == 0 || GMCGameScreens.Kind != EPage::None || GMCGameScreens.bDisconnected || GMCDeathOpen || MCPacks_OverlayUp() || !Name.RemoveFromStart(TEXT("key.keyboard.f")) || !Name.IsNumeric()) return;
	}
	const int32 Was = McCameraType; GMCameraType = McCameraType = (Was + 1) % 3; UE_LOG(LogMCUnreal, Log, TEXT("CAMERA type %d"), McCameraType); if ((Was == 0) == (McCameraType == 0)) return; const int32 Eid = GMCPlayer.CameraEntityId; const FMCEntityRecord* Who = McCameraType || !Connection || !Eid ? nullptr : Eid == Connection->JoinGamePlayerId ? &Connection->Self : Connection->EntityStore.Find(Eid); MCCheckEntityPostEffect(Who ? *Who->TypeName : nullptr);
}
void C::MCCheckEntityPostEffect(const TCHAR* Who) // through the eyes of these creatures the world looks different
{
	static const TPair<const TCHAR*, const TCHAR*> Eyes[] = { { TEXT("creeper"), TEXT("creeper") }, { TEXT("spider"), TEXT("spider") }, { TEXT("enderman"), TEXT("invert") } }; McSpectatedPostEffect.Reset(); if (Who) for (const auto& E : Eyes) if (FString(Who).EndsWith(E.Key)) McSpectatedPostEffect = E.Value; bMcSpectatedPostEffectActive = !McSpectatedPostEffect.IsEmpty();
}
void C::MCToggleSpectatorPostEffect() { bMcSpectatedPostEffectActive = !bMcSpectatedPostEffectActive; }

// ---- for the tests ----

void C::McTestSlotKey(int32 N) { if (N == 9) MCHotbarNext(); else if (N == 10) MCHotbarPrev(); else if (N == 11) { MCInvClickSwap(); MCPickItemKey(); MCSpectatorHotbarKey(); } else MCCombatSelectSlot(N); }
void C::McTestKey(const FKey& Key) { if (Key == EKeys::L) MCAdvToggleKey(); else if (Key == EKeys::Escape) MCInvCloseKey(); else if (Key == EKeys::E && !McScreenAny()) MCInvToggleInventory(); else MCScreenKey(Key); }
