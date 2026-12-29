// Client-side per-tick state and render-state extraction for the third batch of mobs (Q50c7): the counters and AnimationStates their
// entity classes advance at 20 Hz (Ravager roar/attack/stun ticks, Guardian tail/spikes/client-side attack time, Shulker peek +
// teleport interpolation, Warden tendril/heart + six AnimationStates, Breeze six AnimationStates, Creaking attack/invulnerability/
// death clocks + eye flicker, Phantom flap offset) and what each renderer's extractRenderState adds on top of FMCLivingVisual::
// Extract (MCEntityRender.cpp:132). One instance per entity.
#pragma once

#include "CoreMinimal.h"
#include "Entity/MCModelRuntime.h"

struct FMCEntityRecord;

struct FMCMobStateG
{
	static bool Handles(const FString& Type); // "ravager".."mannequin" without the "minecraft:" prefix, like MCEntityRender.cpp:109
	void Tick(const FMCEntityRecord& R, const FString& Type, bool bOnGround, const FVector& Moved, float WalkSpeed);
	void Extract(const FString& Type, float Partial, float AgeInTicks, mcm::RenderState& S) const;

	bool ShulkerRenderPosition(double Scale, FVector& Out) const { if (!bShHasOldAttach || ShTeleportInterp <= 0) return false; Out = -(ShCurBlk - ShOldAttach) * FMath::Square(ShTeleportInterp / 6.0) * Scale; return true; } // Shulker.getRenderPosition(0.0F) (:542-555), false = null

private:
	int32 TickCount = 0; // client Entity.tickCount, the time base of the AnimationStates (Warden.java:257 pattern)
	// ravager: Ravager.java:63-65 roarTick/attackTick/stunnedTick, decremented in aiStep (:165-183), set by events 4/39 (:256-260)
	int32 RavAttackTick = 0, RavStunnedTick = 0, RavRoarTick = 0;
	// vex: Vex.java:50-51 synced DATA_FLAGS_ID (key 16), the charging bit is read at Extract (:169-171)
	int32 VexFlags = 0;
	// guardian/elder_guardian: Guardian.java:51-58 client-side fields, :66-67 constructor random tail, :179-267 aiStep
	float GuiTail = 0, GuiTailO = 0, GuiTailSpeed = 2.0f, GuiSpikes = 0, GuiSpikesO = 0; // :51-55 tail/spikes animators
	int32 GuiAttackTime = 0, GuiTarget = 0; // :57 clientSideAttackTime (capped at getAttackDuration 80, :48/:109-111), key 17 stand-in (change -> :143-145 attackTime = 0)
	float GuiSyncYaw = 0, GuiYaw = 0, GuiPitch = 0; // yRotO/xRot/yRot at extract time: commonTick :525 copies the synced yaw, aiStep flop/attack change yRot (:258-267)
	FVector GuiEyeCur = FVector::ZeroVector, GuiEyePrev = FVector::ZeroVector; // getEyePosition lerps xo/yo/zo -> x/y/z (Entity.java:2038-2043); the eye height is added at Extract
	bool bGuiInit = false; // the constructor random tail ran once (:66-67)
	// shulker: Shulker.java:84-87 peek/teleport fields, :172-198 tick, :231-240 updatePeekAmount, :330-353 setPos, :542-555 getRenderPosition
	float ShPeek = 0, ShPeekO = 0; // currentPeekAmount/O (:84-85)
	FVector ShPrevBlk = FVector::ZeroVector, ShCurBlk = FVector::ZeroVector, ShOldAttach = FVector::ZeroVector; // previous/current blockPosition (:332), clientOldAttachPosition (:86)
	bool bShHasOldAttach = false, bShInit = false; // the clientOldAttachPosition null check (:543); init seeds the previous block like the tickCount != 0 guard (:339)
	int32 ShTeleportInterp = 0, ShColor = 16, ShAttachFace = 0; // clientSideTeleportInterpolation (:87), color/attachFace synced (:142-144, defaults 16/DOWN)
	float ShHead = 0; // yHeadRot, no lerp (ShulkerRenderer.java:65)
	// warden: Warden.java:107-110 tendril/heart counters, :111-116 six AnimationStates, :247-282 tick, :303-315 events, :346-364 pose sync
	int32 WarTendril = 0, WarTendrilO = 0, WarHeart = 0, WarHeartO = 0, WarPrevPose = -1; // :107-110; the pose cache stands in for onSyncedDataUpdated, which fires once per change
	mcm::AnimClock WarRoar, WarSniff, WarEmerge, WarDigging, WarAttack, WarSonic; // :111-116
	// breeze: Breeze.java:53-58 six AnimationStates, :94-112 pose sync, :114-119 resetAnimations, :121-150 tick
	int32 BrePrevPose = -1; // the pose cache stands in for onSyncedDataUpdated (:94-112)
	mcm::AnimClock BreIdle, BreShoot, BreInhale, BreLongJump, BreSlide, BreSlideBack; // :53-58
	// creaking: Creaking.java:77-83 counters/clocks, :214-241 aiStep, :281-285 setupAnimationStates, :328-339 events, :408-414 checkEyeBlink
	int32 CreAttackTicks = 0, CreInvulnTicks = 0, CreNextFlicker = 0; // :77/:81 remaining ticks, :83 nextFlickerTime
	bool bCreGlowing = false, bCreCanMove = true, bCreTearingDown = false, bCreActive = false; // :82 eyesGlowing, :122 CAN_MOVE defaults true, :400-402 isTearingDown / :508-510 isActive cached for Extract
	mcm::AnimClock CreAttackClock, CreInvulnClock, CreDeathClock; // :78-80
	// phantom: Phantom.java:105-107 getUniqueFlapTickOffset = getId() * 3, added to ageInTicks by PhantomRenderer.java:30
	int32 PhaFlapOffset = 0;
	// armor_stand: ArmorStand.java:75 MARKER flag 16, :526-528 isMarker; ArmorStandRenderer.java:55 state.isMarker
	bool bArmMarker = false;
	// player/mannequin: Avatar.java:38-39 synced keys 15/16, LivingEntity.java:268 fallFlyTicks, :2851-2855 tick, :3636-3647 flag 128
	int32 PlaId = 0, PlaCustomisation = 0, PlaFallFlyTicks = 0, PlaArrow = 0, PlaStinger = 0; // AvatarRenderer.java:175 id, :161-162 arrow/stinger (keys 12/13)
	FVector Cloak = FVector::ZeroVector, CloakO = FVector::ZeroVector, CloakPos = FVector::ZeroVector, CloakPosO = FVector::ZeroVector; float CloakBob = 0, CloakBobO = 0, CloakWalk = 0, CloakWalkO = 0; bool bOwnAvatar = false; // ClientAvatarState
	FVector PlaMv = FVector::ZeroVector, PlaMvO = FVector::ZeroVector; // deltaMovement this/previous tick for extractFlightData (AvatarRenderer.java:194)
	float PlaYaw = 0, PlaPitch = 0; // synced yRot/xRot at extract time; the player never changes them in aiStep, so yRotO == yRot
	FGuid PlaUuid; // the record Uuid, for the tab list isSpectator lookup (AvatarRenderer.java:163, Player.java:1652-1654)
	// elytra: ElytraAnimationState.java:9-14 rotX/Y/Z + old values, ticked every LivingEntity tick (LivingEntity.java:2862), read by HumanoidMobRenderer.java:81-83
	float ElyRotX = 0, ElyRotY = 0, ElyRotZ = 0, ElyRotXO = 0, ElyRotYO = 0, ElyRotZO = 0;
};