// Q239: F3 debug key combos — KeyboardHandler.java handleDebugKeys (:176-371), the F3+C debug crash
// countdown (:464-476, tick :654-687) and the F4 GameModeSwitcherScreen
// (c264 gui/screens/debug/GameModeSwitcherScreen.java). Controller-side state + the switcher widget.
#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "MCDebugKeys.generated.h"

class UMCConnection;
class AMCUnrealPlayerController;

// GameType ids (m264 world/level/GameType.java:18-25: SURVIVAL 0, CREATIVE 1, ADVENTURE 2, SPECTATOR 3).
// GameModeIcon order (GameModeSwitcherScreen.java:165-168): CREATIVE, SURVIVAL, ADVENTURE, SPECTATOR.
inline constexpr int32 MCDSwitcherIconModes[4] = { 1, 0, 2, 3 };

static inline int32 MCDSwitcherIconOfMode(int32 Mode) // getFromGameType :196-204
{
	for (int32 I = 0; I < 4; ++I) if (MCDSwitcherIconModes[I] == Mode) return I;
	return 0;
}

// F4 game mode switcher (GameModeSwitcherScreen.java). Hovered/PreviousHovered are GameModeIcon
// ordinals (:164-168: 0 CREATIVE, 1 SURVIVAL, 2 ADVENTURE, 3 SPECTATOR).
struct FMCMGameModeSwitcher
{
	bool bOpen = false;
	int32 Hovered = 0;                  // currentlyHovered (:39)
	int32 PreviousHovered = 0;          // previousHovered (:38, final, set in the ctor)
	bool bSetFirstMousePos = false;     // :42
	int32 FirstMouseX = 0, FirstMouseY = 0; // firstMouseX/Y (:40-41)

	// Ctor :45-49 + getDefaultSelected :51-59 + init :62-65. CurrentMode/PreviousMode are GameType
	// ids, PreviousMode -1 = getPreviousPlayerMode() null (MultiPlayerGameMode.java:97-108).
	void Open(int32 CurrentMode, int32 PreviousMode)
	{
		const int32 Sel = PreviousMode >= 0 ? PreviousMode : (CurrentMode == 1 ? 0 : 1); // :57 CREATIVE -> SURVIVAL, else -> CREATIVE
		PreviousHovered = Hovered = MCDSwitcherIconOfMode(Sel); // :47-48
		bSetFirstMousePos = false; // :65; the first mouse pos is captured on the first paint (:77-81)
		bOpen = true;
	}
	int32 Next() const { return (Hovered + 1) & 3; } // getNext :187-194 (keyPressed F4 :130)
	// keyReleased F3 :138-142 / mouseReleased with the modifier :149-153: switch, then setScreen(null).
	void CloseAndSwitch(UMCConnection* Conn, int32 CurrentMode) { Switch(Conn, CurrentMode); bOpen = false; } // :140-141
	// switchToHoveredGameMode :117-124: canSwitchGameMode (in play) + to != current + PERMISSION_CHECK
	// (GameModeCommand.java:19 -> PermLevel >= 2, MCConnection.h:201) -> ServerboundChangeGameModePacket
	// (id 0x05, GameProtocols.java:63-68; payload = VarInt GameType id, GameType.java:25 enum codec).
	void Switch(UMCConnection* Conn, int32 CurrentMode) const;
};
extern FMCMGameModeSwitcher GMCGameModeSwitcher;

// KeyboardHandler.java fields: debugCrashKeyTime (:473, -1 when idle), debugCrashKeyReportedTime/
// ReportedCount (:474-475, reset :683-684), usedDebugKeyAsModifier (:472, :515, :547-548, :573-575).
// Times are ms (Util.getMillis, :473).
extern double GMCDebugCrashKeyTime, GMCDebugCrashKeyReportedTime;
extern int32 GMCDebugCrashKeyReportedCount;
extern bool GMCDebugUsedAsModifier;
// F3+G chunk borders (:215-219 toggles DebugScreenEntries.CHUNK_BORDERS). The flag drives
// MCChunkBorders_Draw (Render/MCChunkBorders.cpp, port of ChunkBorderRenderer.java) beside the message.
extern bool GMCChunkBordersOn;

double MCDNowMs();                                  // Util.getMillis (:473)
void MCDDebugFeedback(const FString& Message);       // :164-166 decorateDebugComponent YELLOW (:153-158)
void MCDDebugFeedbackTranslated(const TCHAR* Key);   // :168-170 Component.translatable(pattern)
void MCDDebugWarning(const FString& Message);        // :160-162 decorateDebugComponent RED
void MCDTickDebugCrash();                            // KeyboardHandler.tick :654-687, once per 20Hz game tick
// F3+I (:228-234 -> copyRecreateCommand :373-433): copies the /setblock or /summon command of the
// crosshair target to the clipboard. bAddNbt = COMMANDS_GAMEMASTER permission, bPullFromServer =
// !event.hasShiftDown() (:230). bAddNbt && bPullFromServer queries the server (DebugQueryHandler);
// the clipboard is filled when the 0x7F answer arrives (KeyboardHandler.java:382-386, :402-406).
void MCCopyRecreateCommand(UMCConnection& Conn, bool bAddNbt, bool bPullFromServer, const AMCUnrealPlayerController* PC);

// F4 switcher screen widget (viewport ZOrder 4 — above the death screen 3). Paints only while
// GMCGameModeSwitcher.bOpen; state lives in GMCGameModeSwitcher so the controller keys can reach it.
UCLASS()
class UMCMGameModeSwitcherWidget : public UUserWidget
{
	GENERATED_BODY()
public:
	void SetConnection(UMCConnection* InConnection) { Connection = InConnection; }
protected:
	virtual int32 NativePaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry,
		const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements,
		int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override;
	TWeakObjectPtr<UMCConnection> Connection;
};