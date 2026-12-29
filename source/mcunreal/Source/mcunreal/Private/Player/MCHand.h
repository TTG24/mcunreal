// First-person hands and items: net.minecraft.client.player.FirstPersonHandsAndItems (heights, swaps), LivingEntity.SwingState, item use state of the local player and
// FirstPersonHandsAndItemsRenderer. Item values from Data/mcitemuse.bin (Tools/java/DumpItemUse.java).
#pragma once

#include "CoreMinimal.h"
#include "Gui/MCHudState.h"
#include "World/MCItemModels.h" // FMCItemMeshes / FMCPose in the MCMap_Content declaration

class UProceduralMeshComponent;

struct FMCItemUse
{
	enum : uint8 { SwapAnimation = 1, Piercing = 2, Shield = 4, AttackRange = 8, Kinetic = 16 };
	enum : uint8 { None, Eat, Drink, Block, Bow, Trident, Crossbow, Spyglass, TootHorn, Brush, Bundle, Spear }; // ItemUseAnimation
	uint8 Use = 0, AttackSwing = 1, InteractSwing = 1, Flags = 1; // swing type: 0 none, 1 whack, 2 stab
	int32 UseTicks = 0, AttackTicks = 6, InteractTicks = 6;
	float SwapScale = 1.0f, AttackSpeed = 4.0f, MinCharge = 0.0f;
	int32 ContactCooldown = 0, Delay = 0, MaxTicks[3] = { -1, -1, -1 }; float ForwardMovement = 0.0f;
	int32 Rarity() const { return Flags >> 6; } // 0 common, 1 uncommon, 2 rare, 3 epic
	static const FMCItemUse& Of(int32 ItemId);
	static FMCItemUse OfSlot(const FMCHudState::FSlot& Stack); // with the components of the stack itself (World/MCPackItems.cpp)
};

// Entry of the item model table for an item in use ("bow" pulled half way -> "bow@0"); ItemId itself when the model does not depend on its use.
// Hand: 0 main, 1 off, -1 unknown (FishingRodCast.java:20-22 picks the arm the cast picture goes on; unknown compares the stack against the holding hand).
int32 MCItemViewId(const FMCHudState::FSlot& Item, bool bUsing, int32 UsedTicks, int32 Hand = -1);
// items/bundle.json: in the gui a bundle with a selected item is the open back, that item, the open front. False: draw the item as usual.
bool MCItemBundle_Draw(struct FMCGuiList& L, const FMCHudState::FSlot& S, double X, double Y);

struct FMCHand
{
	// Item in use: LivingEntity.useItem / useItemRemaining.
	FMCPose HurtPose; // GameRenderer.bobHurt of this frame, set by the camera
	bool bUsing = false; int32 UseHand = 0, UseRemaining = 0, UseTotal = 0, UseItemId = -1;
	int32 UsedTicks() const { return UseTotal - UseRemaining; }
	void StartUse(int32 Hand);
	void StopUse() { bUsing = false; UseRemaining = 0; UseItemId = -1; }
	void CompleteUse();                               // the server says the use is over (entity event 9)
	void ConsumeSound() const;                        // Consumable.emitParticlesAndSounds

	// ItemActivation (client/player/ItemActivation.java): the 40-tick totem fly started by entity event 35 for the own player.
	struct FTotemAct { FMCHudState::FSlot Item; int32 Ticks = 0; float OffX = 0, OffY = 0; }; // :9-12 item, ticks, offX, offY
	FTotemAct Totem;
	void ActivateTotem(); // ClientPacketListener.java:1145-1146 displayItemActivation(findTotem(player)) -> ItemActivation.activate :28-33
	void TickTotem();     // ItemActivation.tick :14-21, once per client tick (GameRenderer.java:308 player.itemActivation().tick())

	int32 SwingSerial = 0, SwingHandLast = 0;         // counts the own swings, for the body in third person
	int32 LastSwingType() const { return SwingType; } int32 LastSwingTicks() const { return SwingDuration; }
	bool Swing(int32 Hand, int32 Type, int32 Ticks);  // LivingEntity.swing: false while a swing is in its first half
	void ItemUsed(int32 Hand) { (Hand ? OffHeight : MainHeight) = 0.0f; }
	int32 AttackTicker = 0; // attackStrengthTicker
	void ResetAttackStrength() { AttackTicker = SwapTicker = 0; }
	float AttackStrength(float A) const;              // getAttackStrengthScale
	float SwingAmount(float Partial) const { return Anim >= AnimO ? FMath::Lerp(AnimO, Anim, Partial) : FMath::Lerp(AnimO, Anim + 1.0f, Partial); }
	bool IsSwinging() const { return SwingHand >= 0; }

	void Tick(float XRot, float YRot, bool bHandsBusy); // once per client tick, after input
	// Cam / Rot: where the frame's camera really is (with view bobbing); Fov: its vertical field of view in degrees.
	void Draw(UProceduralMeshComponent* Mesh, float Partial, float XRot, float YRot, const FVector& Cam, const FRotator& Rot, float Fov, float HudFov, const FVector2D& Light, bool bBob);

	FString Skin = TEXT("mob/player/slim/steve"); bool bSlim = true, bInvisible = false, bAutoSpin = false, bFishing = false;

	// Compass and clock needles (NeedleDirectionHelper), one step per game tick.
	struct FTarget { bool bSet = false; FString Dim; FIntVector Pos = FIntVector::ZeroValue; };
	FTarget Spawn, Recovery; FString Dim;
	float CompassTo(const FTarget& T) const; float Clock() const { return bDaytime ? Wob[2].Rot : Wob[3].Rot; } bool bDaytime = true;

private:
	struct FWobble { float Rot = 0, Delta = 0; void Step(float Target, float Factor); } Wob[4]; // compass, compass without target, clock, clock without sun
	FMCHudState::FSlot Main, Off; int32 LastMainId = -2;
	float MainHeight = 0, MainHeightO = 0, OffHeight = 0, OffHeightO = 0;
	int32 SwingHand = -1, SwingType = 1, SwingDuration = 6, SwingTicks = 0; float Anim = 0, AnimO = 0;
	int32 SwapTicker = 0; float XBob = 0, YBob = 0, XBobO = 0, YBobO = 0; bool bBobSet = false;
	int32 Sections = 0;
};
extern FMCHand GMCHand;
const FMCHudState::FSlot& MCHandItem(int32 Hand); // 0 main, 1 off hand
extern int32 MCHud_DeathTime; // LivingEntity.deathTime (LivingEntity.java:237), counted per tick by FMCHud::Tick (MCHud.cpp:632,1231)
// Camera.modifyFovBasedOnDeathOrFluid (Camera.java:239-253), shared by the HUD fov (MCHud.cpp MCHud_ModifyFov at :1419-1420)
// and the 3D hand: GameRenderer.java:670-672 projects the hand with cameraState.hudFov = calculateHudFov = modifyFov(partial, 70.0F).
double MCFov_ModifyDeathOrFluid(double Fov, bool bDead, bool bInFluid, float Partial, double EffectScale);

struct FMCMap;
// One map picture's content at pose P (MapRenderer.java:39-82 MapRenderer.submit): the 128x128 pixel quads, decorations and name text.
// bShowOnlyFrame gates the decoration list like the Java showOnlyFrame flag: item frames true (ItemFrameRenderer.java:86), held maps false (FirstPersonHandsAndItemsRenderer.java:273).
void MCMap_Content(const FMCMap& Map, const FMCPose& P, const FVector2D& Light, bool bShowOnlyFrame, FMCItemMeshes& Out);
