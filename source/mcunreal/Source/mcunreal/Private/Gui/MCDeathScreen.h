// MCDeathScreen.h — TASK-COMBAT JOB 4: death screen + respawn globals.
//
// Vanilla layout cites (c264/net/minecraft/client/gui/screens/DeathScreen.java, 26.4):
//   * Background: extractDeathBackground (:127-129) fillGradient(0,0,width,height,
//     0x60100000, 0xA0100030) — dark-red vertical gradient over the whole screen.
//   * Title: visitText (:111-124) — "You Died!" (deathScreen.title) scale 2.0, CENTER at
//     middleLine/2 (= width/4 — the 26.4 code passes middleLine/2, replicated verbatim), y=30.
//   * Cause of death: CENTER at width/2, y=85 (:117-119) — GMCDeathCause, filled by RXCB 0x46
//     ClientboundPlayerCombatKillPacket (own player only), cleared on respawn.
//   * Score line: deathScore = translatable("deathScreen.score.value", YELLOW score) CENTER
//     width/2, y=100 (:121; constructor :37-39 "Score: " white + value YELLOW).
//   * Respawn button: bounds(width/2-100, height/4+72, 200, 20) (:47-50), label
//     deathScreen.respawn = "Respawn"; click -> player.respawn() + button.active=false (:48-49).
//   * Title-screen button: DraftIconButton bounds(width/2-100, height/4+96, 200, 20) (:51-61),
//     label deathScreen.titleScreen = "Title Screen"; click -> handleExitToTitleScreen (:72-94):
//     hardcore leaves at once (:73-74), else TitleConfirmScreen (:172-201) — death gradient
//     background (:187-190), title deathScreen.quit.confirm, message EMPTY, yes = deathScreen.
//     titleScreen -> exitToTitleScreen (level.disconnect(DEFAULT_QUIT_MESSAGE) + TitleScreen,
//     :96-103), no = deathScreen.respawn -> player.respawn + setScreen(null) (:81-84), setDelay(20) (:92).
//   * Buttons inactive for the first 20 ticks: init setButtonsActive(false) (:64), tick()
//     delayTicker++ ... == 20 -> setButtonsActive(true) (:158-164).
//   * ESC does not close (shouldCloseOnEsc false, :68-70).
//
// Client-side respawn flow: button click -> ServerboundClientCommandPacket (SB 0x0C) action
// ordinal 0 = PERFORM_RESPAWN (m264 ServerboundClientCommandPacket.Action enum :39-40; first constant = ordinal 0). Server (ServerGamePacketListenerImpl handleClientCommand :1929)
// respawns the player and unfreezes waitingForRespawn; client closes the screen on RXCB 0x55 RESPAWN (GMCRespawnPackets increments — MCConnection dispatch) or health > 0 again.
#pragma once

#include "CoreMinimal.h"
#include "InputCoreTypes.h"      // FKey in HandleDeathKey (Q384)
#include "Blueprint/UserWidget.h"
#include "Gui/MCHudChat.h"       // FMCChatRunEv
#include "Gui/MCGuiOps.h"        // FMCRichText GMCDeathCause (MCGuiOps.h:8)
#include "Gui/MCConfirmScreens.h" // FMCConfirmScreen Confirm (MCConfirmScreens.h:13)
#include "Gui/MCFocusNav.h"       // FMCFocusNav Nav (Q384 keyboard focus nav)
#include "MCDeathScreen.generated.h"

class UMCConnection;
class UTexture2D;

// --- Combat/death globals (controller + MCConnection read/write) ---
extern bool GMCShowDeathScreen;    // LocalPlayer.shouldShowDeathScreen: login packet, game event 11 IMMEDIATE_RESPAWN (0 = show)
extern bool GMCDeathOpen;          // set by the controller on Health<=0; cleared on respawn
extern int32 GMCDeathDelayTicker;  // DeathScreen.java:158-164 — buttons inactive until 20
extern int32 GMCRespawnPackets;    // RXCB 0x55 RESPAWN count (closed on change)
extern int32 GMCAddEntityCount;    // RXCB 0x01 ADD_ENTITY count (GW6 starvation probe)
extern UMCConnection* GMCDeathConnection; // set when the widget is created (respawn sender)
extern bool GMCDeathHardcore;  // login packet bHardcore (MCConnection.cpp OnJoinGame); changes title + respawn label (DeathScreen.java:34,46)
extern int32 GMCDeathScore; // player.getScore() when the screen opened
extern TArray<FMCChatRunEv> GMCDeathCauseEvs; // click events of the cause, one per run
extern FMCRichText GMCDeathCause; // RXCB 0x46 message component, own player only (MCConnection.cpp); cleared on respawn
void MCDeath_Reset();
UCLASS()
class UMCDeathScreenWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	void SetConnection(UMCConnection* InConnection);
	// GUI-space click routing (called from MCInvRouteClick). Returns true if consumed.
	bool HandleDeathClick(int32 GuiX, int32 GuiY);
	// Q384: GUI-space keyboard routing (DeathScreen.java; Screen.keyPressed :135-165). Escape does nothing
	// (shouldCloseOnEsc false :68-70); Tab/arrows move the focus, Enter/Space/keypad Enter press the focused button.
	void HandleDeathKey(const FKey& Key, bool bShift);
	// Window px -> gui px (same cached S/DPF as the menu widget, MCMainMenu.cpp:642-649).
	void WinToGui(float WinX, float WinY, int32& GuiX, int32& GuiY) const;

protected:
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;
	virtual int32 NativePaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry,
		const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements,
		int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override;

private:
	void OpenTitleConfirm(); // TitleConfirmScreen ctor + setScreen + setDelay(20) (DeathScreen.java:76-93)

	// Q384: keyboard focus nav. Items = [Respawn, Title Screen], both inactive until GMCDeathDelayTicker >= 20
	// (DeathScreen.java:64,158-164); the inactive ones are skipped by FMCFocusNav (AbstractWidget.java:163-170).
	// bKeyboardNav = the last input was a key, so the focused button draws highlighted like mouse-over
	// (AbstractWidget.java:223-230); HandleDeathClick clears it.
	FMCFocusNav Nav;
	bool bKeyboardNav = false;

	bool bConfirmOpen = false;   // TitleConfirmScreen replaces DeathScreen (DeathScreen.java:91)
	FMCConfirmScreen Confirm;    // title deathScreen.quit.confirm, message EMPTY, yes/no titleScreen/respawn (DeathScreen.java:76-90)
	float MouseWinX = -1.0f, MouseWinY = -1.0f; // window px mouse, polled in NativeTick (MCMainMenu.cpp:1118-1124)

	TWeakObjectPtr<UMCConnection> Connection;

	mutable double TickAccumSeconds = 0.0;
	mutable float LastScale = 1.0f;
	mutable float LastDPF = 1.0f;
	mutable int32 LastGuiW = 0, LastGuiH = 0;
};