// Leash ribbon, leash state extraction and fishing line: ports of c264 client/renderer/feature/LeashFeatureRenderer.java,
// client/renderer/entity/EntityRenderer.java (leash block of extractRenderState) and client/renderer/entity/FishingHookRenderer.java.
#pragma once

#include "CoreMinimal.h"
#include "Entity/MCModelDraw.h"

// One leash ribbon vertex; BlockLight/SkyLight hold the (int)Mth.lerp values LeashFeatureRenderer.java:60-61 packs via LightCoordsUtil.pack (:62).
struct FMCLineVert
{
	FVector P;
	FColor C;
	float BlockLight, SkyLight;
};

// Mirrors EntityRenderState.LeashState (EntityRenderState.java:47-56), defaults per :48-55.
struct FMCLeashState
{
	FVector Offset = FVector::ZeroVector, Start = FVector::ZeroVector, End = FVector::ZeroVector; // :48-50 Vec3.ZERO
	int32 StartBlockLight = 0, EndBlockLight = 0;                                                 // :51-52
	int32 StartSkyLight = 15, EndSkyLight = 15;                                                  // :53-54
	bool bSlack = true;                                                                          // :55
};

// Leashable.createQuadLeashOffsets (Leashable.java:279-289). Callers: default leashee (0, 0.5, 0.5, 0.5) Leashable.java:275-277;
// boat (0, 0.64, 0.382, 0.88) AbstractBoat.java:389-390; default holder (0, 0.5, 0.5, 0) Entity.java:3983-3984;
// happy ghast holder (-0.03125, 0.4375, 0.46875, 0.03125) HappyGhast.java:493-494.
void MCLeash_QuadOffsets(double FrontOffset, double FrontBack, double LeftRight, double Height, float BbWidth, float BbHeight, FVector Out[4]);

// EntityRenderer.java:187-235 leash block of extractRenderState. YawOld/Yaw are yRotO/yRot degrees lerped by PartialTicks
// (getPreciseBodyRotation, Entity.java:3806-3808); AttachOffset is getLeashOffset (:190, default (0, eyeHeight, bbWidth*0.4) Leashable.java:297-300,
// boat (0, 0.88*bbHeight, 0.64*bbWidth) AbstractBoat.java:379-381, happy ghast ZERO HappyGhast.java:498-500); RopeHoldPos is
// getRopeHoldPosition (:229, default pos + (0, eyeHeight*0.7, 0) Entity.java:3997-3999); lights sampled at both eye positions (:191-196).
// Fills Out[0..count-1], returns count (4 quad, 1 single, :197-198).
int32 MCLeash_Extract(FMCLeashState Out[4], const FVector& EntityPos, float EntityYawOld, float EntityYaw, float PartialTicks, const FVector& AttachOffset,
	bool bLeasheeQuad, const FVector EntityQuad[4], const FVector& HolderPos, float HolderYawOld, float HolderYaw, bool bHolderQuad, const FVector HolderQuad[4],
	const FVector& RopeHoldPos, int32 StartBlockLight, int32 EndBlockLight, int32 StartSkyLight, int32 EndSkyLight);

// LeashFeatureRenderer.prepare (:25-44): 25 vertex pairs forward (fudge 0.05) + 25 backward (fudge 0) = 100 verts, triangle strip order.
// Start/End already include the state offset (EntityRenderer.java:216,228 vs pose.translate :35). Lights are the LeashState int fields cast to float.
void MCLeash_Build(const FVector& Start, const FVector& End, bool bSlack, float StartBlock, float EndBlock, float StartSky, float EndSky, TArray<FMCLineVert>& TriangleStrip);

// FishingHookRenderer.java:52-61: 16 segments, two stringVertex calls each (:58-59), 32 points. HookToHand = state.lineOriginOffset
// = playerHandPos - (hookPos + (0, 0.25, 0)) (:146-148). Point formula from stringVertex position (:121-123); segment normals (:124-130)
// only feed setNormal (:131) so they are not part of the point list.
void MCFishing_Line(const FVector& HookToHand, TArray<FVector>& Points);

// FishingHookRenderer.java:37-40: bobber quad pose, scale(0.5F) then rotate(camera.orientation); pushPose x2 (:37-38) is the caller's.
void MCFishing_BobberPose(FMCPose& P, const FQuat& CameraQuatMC);
// vertex() (:100-109) with (x, y) = (0,0), (1,0), (1,1), (0,1) (:42-45): addVertex(x - 0.5F, y - 0.5F, 0.0F) into the posed frame.
// Caller sets color -1 opaque white (:104), light state.lightCoords packed LightCoordsUtil.pack(block, sky) = block << 4 | sky << 20
// (LightCoordsUtil.java:13-15, FishingHookRenderer.java:42-45,107), uv from OutUV (:105) and normal (0, 1, 0) (:108).
void MCFishing_BobberQuad(const FMCPose& P, FVector OutPos[4], FVector2D OutUV[4]);

// FishingHookRenderer.getPlayerHandPos (:70-94). Yaw = owner.yBodyRotO, BodyYaw = owner.yBodyRot degrees, lerped by PartialTicks (:84);
// Swing = swing2 = Mth.sin(Mth.sqrt(swingTime) * PI) from extractRenderState (:144-145); Fov = options.fov().intValue() (:73);
// bFirstPerson = cameraType.isFirstPerson() && owner == local player (:72); bRightArm = getHoldingArm == RIGHT (:71, getHoldingArm :66-68);
// PlayerScale = owner.getScale() (:87, LivingEntity.java:546-549); CamFwd/CamLeft/CamUp = camera basis vectors, ZNear/AspectRatio size the
// near plane (Camera.java:436-444, PROJECTION_Z_NEAR default 0.05 Camera.java:43). Returns world-space hand position.
FVector MCFishing_HandPos(const FVector& EyePos, float Yaw, float BodyYaw, float PartialTicks, bool bCrouching, bool bRightArm, bool bFirstPerson,
	float Fov, float Swing, float PlayerScale, const FVector& CamFwd, const FVector& CamLeft, const FVector& CamUp, float ZNear, double AspectRatio);