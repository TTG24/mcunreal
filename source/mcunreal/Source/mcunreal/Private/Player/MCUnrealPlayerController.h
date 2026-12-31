// MCUnrealPlayerController.h: joins the player, their keys and mouse, the connection and the world. The parts of it stand in MCUnrealPlayerController.cpp (start, frame, windows, keys), MCPlayerTick.cpp (20 times a second), MCPlayerView.cpp (camera), MCDebugKeys.cpp (F3) and MCActions.cpp (hands).
#pragma once
#include "CoreMinimal.h"
#include "Entity/MCEntityMotion.h"
#include "Entity/MCEntityTrails.h"
#include "GameFramework/PlayerController.h"
#include "Player/MCActions.h"
#include "Player/MCBlockInteractor.h"
#include "Player/MCCameraFx.h"
#include "MCUnrealPlayerController.generated.h"

class AMCEntityActor; class UMCConnection; class UMCDeathScreenWidget; class UMCMainMenuWidget; class UMCMGameModeSwitcherWidget; class UMCScreenWidget; struct FMCEntityRecord;
extern int32 GMCameraType; // 0 from the eyes, 1 from behind, 2 from the front
void MCApplyMcOptions(); void MCToggleFullscreen(); void MCScreenshotGrab(bool);

struct FMCGlide { double Gap = 0, Last = 0; double Step(double By, double Time) { Gap += By; const double Soft = (Last + Gap) / 2, Go = (Gap > 0 ? Gap > Last : Gap < Last) ? Soft : Gap; Last = Soft; Gap -= Go * Time; return Go * Time; } }; // the smooth camera: what the mouse has moved is caught up with little by little
struct FMCEntityMemory { FMCEntityMotion Motion; FMCTrailMemory Trail; }; // how a creature or thing goes on between two words of the server, and what it leaves behind

UCLASS()
class AMCUnrealPlayerController : public APlayerController
{
	GENERATED_BODY()
public:
	AMCUnrealPlayerController(); virtual void BeginPlay() override; virtual void OnPossess(APawn* InPawn) override; virtual void Tick(float DeltaSeconds) override; virtual void SetupInputComponent() override; virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override; // the pawn only carries the camera
	void ConnectToMinecraftServer(const FString& Host, int32 Port, const FString& Username); void SetMcTransform(double X, double Y, double Z, float Yaw, float Pitch);
	UFUNCTION() void HandleJoinedGame(const FString& Info);
	UFUNCTION() void HandleTeleport(double X, double Y, double Z, float Yaw, float Pitch);

	UPROPERTY() UMCConnection* Connection = nullptr;
	UPROPERTY() TObjectPtr<UMCScreenWidget> ScreenWidget = nullptr;
	UPROPERTY() TObjectPtr<UMCMainMenuWidget> MenuWidget = nullptr;
	UPROPERTY() TObjectPtr<class UProceduralMeshComponent> HandMesh = nullptr;
	UPROPERTY() TObjectPtr<UMCDeathScreenWidget> DeathWidget = nullptr;
	UPROPERTY() TObjectPtr<UMCMGameModeSwitcherWidget> GameModeSwitcherWidget = nullptr;

	double McX = 0, McY = 0, McZ = 0; float McYaw = 0, McPitch = 0; int32 McCameraType = 0; FMCActionState Act; FMCCameraFx CamFx; // feet, in blocks; yaw 0 is south, pitch grows downwards
	bool McShowOwnBody() const { return McCameraType != 0; } AMCEntityActor* FindEntityActor(int32 Eid) const { AMCEntityActor* const* A = EntityActors.Find(Eid); return A ? *A : nullptr; } bool McKeyDown(const FKey& Key, const TCHAR* Name) const; bool McScreenAny() const; bool MCMcGuiMouse(double& X, double& Y, int32& GuiW, int32& GuiH) const;
	void McZoomKey(float Seconds); void MCIncrementDropSpam() { McDropSpamCount += 20; } bool MCCanDropItems() const { return McDropSpamCount < 1280; } // the server throws out who drops too much too fast

	// what a key or the wheel does; public for the tests as well
	void MCPressed(); void MCContainerMouse(); void MCWheelTurned(double ScaledY); void MCWheelNotches(double ScaledX, double ScaledY); void MCWheelEventX(double XOffset); void MCWheelEvent(double YOffset); void MCHotbarNext(); void MCHotbarPrev(); void MCMouseWatch(bool bFree);
	void MCCommandKey(); void MCHideHudKey(); void MCDropKey(); void MCSwapHandsKey(); void MCCombatMouseLeft(); void MCCombatMouseRightPressed(); void MCCombatSelectSlot(int32 Slot); void MCWorldSlotKey(int32 Slot); void MCWorldActivatorKey(FKey Key); void MCTogglePerspective(); void MCToggleSpectatorPostEffect();
	void MCInvToggleInventory(); void MCInvCloseKey(); void MCInvClickPrimary(); void MCInvClickSecondary(); void MCInvClickSwap(); void MCPickItemKey(); void MCSpectatorHotbarKey(); void MCInvShiftPressed(); void MCInvShiftReleased(); void MCInvRouteClick(int32 ButtonNum, int32 Input); void MCInvMouseReleased(); void MCAdvToggleKey(); void MCScreenKey(FKey Key); void MCBindAnyKey(FKey Key); void MCChatToggleKey();
	void MCF3ToggleKey(); void MCF3PressKey(); void MCF3ReleaseKey(); void MCDebugCrashKeyEdge(); void MCDebugComboKey(FKey Key); void MCHitboxesKey(); int32 McLastSeenGameMode = -1, McPrevGameMode = -1; uint64 McDebugKeyFrame = ~0ull; // F3 and another key: MCDebugKeys.cpp; the frame in which a key was used that way, it does nothing else then
	void McTestKey(const FKey& Key); void McTestSlotKey(int32 N); void McTestClick(double X, double Y, int32 Button) { TestMouse = FVector2D(X, Y); McInvPressedButton = Button; MCInvRouteClick(Button, 0); MCInvMouseReleased(); TestMouse = FVector2D(-1, -1); } FVector2D TestMouse = FVector2D(-1, -1); float TestSpin = 0;
	void MCTryCreateDeathWidget(TWeakObjectPtr<AMCUnrealPlayerController> WeakSelf, int32 RetryCount); void MCTryCreateGameModeSwitcherWidget(TWeakObjectPtr<AMCUnrealPlayerController> WeakSelf, int32 RetryCount);

private:
	void TickMcGame(); void TickMcPhysics(); void TickMcActions(); void McTickUse(); void MCTickCombat(); void TickEntities(); void TickMcScrQuickCraftDrag(); void PollCommandFile();
	void UpdateMcView(); void McMouseLook(); void McDrawHand(float Partial, const FVector& Cam, const FRotator& Rot, float Fov); void MCCheckEntityPostEffect(const TCHAR* CamTypeName); void MCUpdateSpectatorPostEffect(); void SpawnEntityActor(const FMCEntityRecord& E); void RemoveEntityActor(int32 Eid); void MCRebuildKeyBindings();

	UPROPERTY() TMap<int32, AMCEntityActor*> EntityActors;
	TMap<int32, FMCEntityMemory> EntTickStates; TMap<FString, FString> McBoundBindings; TArray<FKey> WorldKeysMore; FString CmdFilePath; double CmdFileLastWrite = -1, McTickAccum = 0, MenuSoundAccum = 0, McInvLastClickMs = 0; // Bindings: the keys as they were bound last
	bool bMcStateValid = false, bMcSentSprint = false, bMcSmoothCamera = false, bMcScoping = false, bMcSpectatedPostEffectActive = false; uint8 McSentInput = 0; FMCGlide McGlideX, McGlideY; FString McSpectatedPostEffect; // the server has said where the player is
	int32 McLastSlot = -1, McDropSpamCount = 0, McLastRespawnPackets = 0, McInvPressedButton = 0, McInvLastClickButton = -1, McLastCameraEntChecked = -1;
};
