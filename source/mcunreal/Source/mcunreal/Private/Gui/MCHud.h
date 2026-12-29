// MCHud.h: everything on the screen while playing: hearts, hotbar, crosshair, titles, chat, and the pages that lie over the game.
#pragma once
#include "CoreMinimal.h"
#include "InputCoreTypes.h"
#include "Gui/MCAdvancementScreen.h"
#include "Gui/MCAdvancements.h"
#include "Gui/MCBookScreen.h"
#include "Gui/MCBossBars.h"
#include "Gui/MCContextBar.h"
#include "Gui/MCEditBox.h"
#include "Gui/MCGameScreens.h"
#include "Gui/MCHudChat.h"
#include "Gui/MCItemDecor.h"
#include "Gui/MCMultiLineBox.h"
#include "Gui/MCScoreboard.h"
#include "Gui/MCSignScreen.h"
#include "Gui/MCSubtitles.h"
#include "Gui/MCTabList.h"
#include "Gui/MCTitles.h"
#include "Gui/MCToasts.h"
#include "World/MCWorldBorder.h"

class UMCConnection;
class UMCWorldManager;
struct FMCEntityRecord;
struct FMCOverlayInput;

struct FMCHud
{
	FMCBossBars Boss; FMCTitles Titles; FMCScoreboard Score; FMCTabList Tab; FMCWorldBorder Border; FMCWaypoints Ways; FMCItemCooldowns Cooldowns; FMCToasts Toasts; FMCChat Chat; FMCSubtitles Subs;
	FMCBookScreen Book; FMCSignScreen Sign; FMCAdvancements Advancements; FMCAdvancementScreen AdvScreen; bool bAdvOpen = false;

	bool bHidden = false, bTab = false, bHardcore = false, bOnline = false, bReducedDebug = false, bPaused = false, bKeepChat = false; // Tab: the player list is held; Online: heads and pings are known; KeepChat: over the next Reset
	double MouseX = -1, MouseY = -1; int32 TargetEid = -1; bool bLivingTarget = false;                                                   // the mouse in GUI pixels; what the crosshair is on

	// the player, as far as the screen shows them
	float MaxHealth = 20, Absorption = 0, MaxAbsorption = 0, HurtDir = 0; int32 Armor = 0, Air = 300, Frozen = 0, MainArm = 1, DamageCooldown = 0, HurtTime = 0, HurtDuration = 0, Pop[46] = {}; // MainArm: 0 left; Pop: an item that has just come jumps
	bool bHealthKnown = false, bSleeping = false, bBurning = false, bInPortal = false; int32 SleepTimer = 0, DeathTime = 0, XpStart = MIN_int32; float Portal = 0, PortalO = 0, Nausea = 0, NauseaO = 0, Vignette = 1;
	int32 Vehicle = -1; TMap<int32, TArray<int32>> Passengers; TMap<int32, float> MaxHealthOf; TMap<int32, int32> Leash;

	void Reset(bool bNewLevelOnly); void Tick(UMCConnection& C, UMCWorldManager* World); void Draw(FMCGuiList& L, int32 W, int32 H, UMCConnection& C, float Partial, float DeltaTicks);
	bool Packet(UMCConnection& C, uint8 Id, FMCReader& R); // false: not for the screen
	bool ScreenOpen() const; FMCRichText ItemName(int32 Slot) const;

	void SelfData(const FMCEntityRecord& E); void SetHealth(float New); void Hurt() { DamageCooldown = 20; if (HurtTime < 9) HurtTime = HurtDuration = 10; } void SetSlot(int32 Slot, int32 OldCount, int32 NewCount); void SetXp(float OldProgress, float NewProgress);
	void EntityRemoved(int32 Eid) { Passengers.Remove(Eid); MaxHealthOf.Remove(Eid); Leash.Remove(Eid); if (Vehicle == Eid) Vehicle = -1; }
	void OpenAdvancements(); void CloseAdvancements(); void SelectTab(int32 Id); // the server is told which one is read
private:
	void Crosshair(FMCGuiList& L, int32 W, int32 H) const; void Hotbar(FMCGuiList& L, int32 W, int32 H, float Partial) const; void Hearts(FMCGuiList& L, int32 W, int32 H) const; void Food(FMCGuiList& L, int32 W, int32 H) const; void Bubbles(FMCGuiList& L, int32 W, int32 H, int32 VehicleHearts) const; // Gui/MCHudBars.cpp
	void PortalTick(UMCConnection& C); void LightTick(const UMCWorldManager& World); void Around(FMCOverlayInput& In, const UMCConnection& C, const FMCEntityRecord* Rides, float Partial, float DeltaTicks) const; void OverGame(FMCGuiList& L, int32 W, int32 H, UMCConnection& C, const FMCOverlayInput& In, double HudFov, float Partial, bool bRides); void Notices(FMCGuiList& L, int32 W, int32 H, UMCConnection& C, float Partial); void Pages(FMCGuiList& L, int32 W, int32 H); void Tabs();
	mutable int32 LastBubble = 0; mutable float Scope = 0.5f; float Brightness = 1, Saving = 0, SavingO = 0; int32 LastItemId = -1; FString LastItemName;
};
extern FMCHud GMCHud;
extern float GMCTickPartial;                       // how far the frame is between two ticks
extern float GMCHudViewX, GMCHudViewY; extern bool GMCDebug3DCrosshair; // where the camera of this frame looks, pitch and yaw; F3 shows the axes instead of the crosshair
FMCRichText MCHud_Text(const FNbtTag& T);          // a text of the server in the player's language
