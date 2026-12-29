// FishingHookRenderer.java (:22-64 submit, :66-68 getHoldingArm, :70-94 getPlayerHandPos, :138-150 extractRenderState);
// see MCFishingLine.h for the line cites.
#include "Entity/MCFishingLine.h"

#include "Engine/Engine.h" // GEngine->GameViewport (MCEntityDecals.cpp:58 precedent)
#include "Engine/GameViewportClient.h" // UGameViewportClient/FViewport definitions for ->Viewport->GetSizeXY (MCEntityDecals.cpp:5 precedent; Engine.h only forward-declares it)
#include "GameFramework/PlayerController.h" // APlayerController::PlayerCameraManager (MCEntityActor.cpp:462 precedent)
#include "Camera/PlayerCameraManager.h" // GetFOVAngle, GetCameraRotation (MCEntityActor.cpp:77 precedent)
#include "Entity/MCLeashLines.h"         // MCFishing_Line, MCFishing_BobberPose, MCFishing_BobberQuad, the generic MCFishing_HandPos
#include "Entity/MCEntityDecals.h"       // MCDecal_FishingLine
#include "Entity/MCEyeHeight.h"         // Q485b: MCEntity_EyeHeight — Entity.getEyeHeight (Entity.java:3588)
#include "Entity/MCEntityKeys.generated.h" // MCKey::Entity::DATA_POSE, MCKey::Avatar::DATA_PLAYER_MAIN_HAND
#include "Player/MCActions.h"            // FMCGameplayData::EntitySize (MCEntityDecals.cpp:8 precedent)
#include "World/MCItemModels.h"          // MCItemModels::IdOf (MCObjectVisual.cpp:118 precedent)

void MCFishing_Emit(const FMCVisualCtx& Ctx, const FVector& HandPos, FMCItemMeshes& Out)
{
	// Bobber quad (:37-46): pushPose x2 (:37-38) is the caller's, scale(0.5F, 0.5F, 0.5F) (:39), rotate(camera.orientation) (:40).
	FMCPose P;
	MCFishing_BobberPose(P, Ctx.Camera);
	FVector Pos[4]; FVector2D UV[4];
	MCFishing_BobberQuad(P, Pos, UV); // vertex() (:42-45, :100-109): addVertex(x - 0.5F, y - 0.5F, 0.0F) with the uvs of :42-45
	// Color -1 (:104) opaque white, light state.lightCoords (:42-45, :107), normal (0, 1, 0) (:108), opaque entityCutoutCull (:23).
	MCVis_Quad(Out.FindOrAdd(TEXT("mob/fishing/fishing_hook")), Pos, UV, P.Normal(0.0, 1.0, 0.0), FColor::White, Ctx.Light, true);

	// Line (:48-61): width = windowRenderState.appropriateLineWidth px (:51, Window.java:761-762) through RenderTypes.lines (:52);
	// MCDecal_FishingLine folds in HookToHand = HandPos - (hook + (0, 0.25, 0)) (:146-148) and builds the 16 camera-facing
	// black quads (setColor(-16777216) :131) into the white-texture mesh like the leash ribbon (MCEntityActor.cpp:626-627).
	int32 ViewW = 1920, ViewH = 720; // fallback viewport: the card's 720 lines, width fallback like MCEntityDecals.cpp:58-59
	float FovYRad = 0.0f;
	const UGameViewportClient* Viewport = GEngine ? GEngine->GameViewport : nullptr;
	if (Viewport && Viewport->Viewport)
	{
		const FVector2D Size = Viewport->Viewport->GetSizeXY();
		ViewW = FMath::Max(1, (int32)Size.X); ViewH = FMath::Max(1, (int32)Size.Y);
	}
	// MC fov is vertical (Camera.java:438 tan(fov / 2)); UE's GetFOVAngle is horizontal (MCUnrealPlayerController.cpp:1396
	// converts MC vertical -> UE horizontal the other way), so rescale by the viewport aspect.
	if (const UWorld* World = Viewport ? Viewport->GetWorld() : nullptr)
		if (const APlayerController* PC = World->GetFirstPlayerController())
			if (PC->PlayerCameraManager)
				FovYRad = 2.0f * FMath::Atan(FMath::Tan(FMath::DegreesToRadians(PC->PlayerCameraManager->GetFOVAngle()) * 0.5f) * (float)ViewH / (float)ViewW);
	MCDecal_FishingLine(Ctx.At, HandPos, Ctx.CameraPos, (float)ViewH, FovYRad, Ctx.Light, Out.FindOrAdd(TEXT("misc/white")));
}

FVector MCFishing_HandPos(const FMCEntityRecord& Owner, bool bOwnFirstPerson, float Partial, float Fov)
{
	// getEyePosition(partialTicks) (Entity.java:2038-2043): lerped position + getEyeHeight; the record interpolates the
	// position itself (GetRenderPos, MCEntityStore.h:112). Eye height: getDimensions(pose).eyeHeight (Entity.java:3588).
	const float EyeHeight = MCEntity_EyeHeight(Owner); // Q485b MCEyeHeight.cpp: EntityTypes table + baby/pose dimensions
	const FVector EyePos = Owner.GetRenderPos() + FVector(0, EyeHeight, 0);
	// :84 Mth.lerp(partialTicks, yBodyRotO, yBodyRot): both are client-side and not synched, so old = new = the render yaw.
	const float BodyYaw = Owner.GetRenderYaw();
	// :90 owner.isCrouching(): pose ordinal 5 = PoseCrouching (MCEntityRender.cpp:192, MCNameTagMesh.cpp:119).
	const FMCMetaValue* PoseValue = Owner.Metadata.Find(MCKey::Entity::DATA_POSE);
	const bool bCrouching = PoseValue && PoseValue->IntVal == 5;
	// getHoldingArm (:66-68): main hand item a FishingRodItem -> mainArm
	// mainArm is synched as Avatar DATA_PLAYER_MAIN_HAND (0 LEFT, 1 RIGHT, MCEntityRender.cpp:235), default RIGHT
	// (Avatar.java:14 DEFAULT_MAIN_HAND, :48) when the record has no such key.
	int32 MainArm = 1;
	if (const FMCMetaValue* HandValue = Owner.Metadata.Find(MCKey::Avatar::DATA_PLAYER_MAIN_HAND)) MainArm = HandValue->IntVal;
	const bool bFishingRod = !Owner.Equip[0].IsEmpty() && Owner.Equip[0].ItemId == MCItemModels::IdOf(TEXT("fishing_rod"));
	const bool bRightArm = bFishingRod ? MainArm == 1 : MainArm != 1;
	// :144-145 swing = owner.getSwingAnimation(partialTicks), swing2 = Mth.sin(Mth.sqrt(swing) * PI): the swing time is
	// client-side (LivingEntity.SwingState :4090-4130), not synched and not kept on the record, so swing2 = sin(0) = 0.
	const float Swing = 0.0F;
	// First-person branch (:75-81) needs the camera basis of Camera.getNearPlane (Camera.java:436-444): the UE camera
	// rotation mapped to MC axes like MCEntityActor.cpp:482-483, ZNear 0.05 (Camera.java:43 PROJECTION_Z_NEAR default,
	// MCLeashLines.h:58-59) and the viewport aspect (Camera.java:437). Fallback basis faces MC +Z when no camera exists.
	FVector CamFwd(0, 0, 1), CamLeft(-1, 0, 0), CamUp(0, 1, 0);
	double AspectRatio = 16.0 / 9.0;
	const UGameViewportClient* HandViewport = GEngine ? GEngine->GameViewport : nullptr;
	if (const UWorld* HandWorld = HandViewport ? HandViewport->GetWorld() : nullptr)
		if (const APlayerController* HandPC = HandWorld->GetFirstPlayerController())
			if (HandPC->PlayerCameraManager)
			{
				const FRotator Rot = HandPC->PlayerCameraManager->GetCameraRotation();
				const FVector F = Rot.Vector(), R = Rot.RotateVector(FVector(0, 1, 0)), U = Rot.RotateVector(FVector(0, 0, 1));
				CamFwd = FVector(F.X, F.Z, F.Y); CamLeft = FVector(-R.X, -R.Z, -R.Y); CamUp = FVector(U.X, U.Z, U.Y);
			}
	if (HandViewport && HandViewport->Viewport)
	{
		const FVector2D VSize = HandViewport->Viewport->GetSizeXY();
		if (VSize.Y > 0.0) AspectRatio = VSize.X / VSize.Y;
	}
	// The generic port (:70-94 maths): :82 eyePosition.add(viewVec) first person, :91-92 the third-person offset.
	return MCFishing_HandPos(EyePos, BodyYaw, BodyYaw, Partial, bCrouching, bRightArm, bOwnFirstPerson, Fov, Swing, Owner.Scale(),
		CamFwd, CamLeft, CamUp, 0.05f, AspectRatio);
}