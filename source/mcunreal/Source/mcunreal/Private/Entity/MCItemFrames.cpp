// Item frame entity render: port of c264 net/minecraft/client/renderer/entity/ItemFrameRenderer.java (submit, lines 44-95;
// extractRenderState, lines 117-141) with m264 ItemFrame.java / HangingEntity.java for direction and rotation data.
#include "Entity/MCItemFrames.h"
#include "Entity/MCModelDraw.h"
#include "World/MCMapStore.h" // MCMap_Find: the synced map data behind the framed stack's MAP_ID (ItemFrameRenderer.java:128)

namespace
{
	// Direction normal steps per 3D data value, m264 Direction.java:32-37:
	// 0 DOWN (0,-1,0), 1 UP (0,1,0), 2 NORTH (0,0,-1), 3 SOUTH (0,0,1), 4 WEST (-1,0,0), 5 EAST (1,0,0).
	const FVector DirStep[6] = { { 0, -1, 0 }, { 0, 1, 0 }, { 0, 0, -1 }, { 0, 0, 1 }, { -1, 0, 0 }, { 1, 0, 0 } };
	// 2D data value per direction, Direction.java:32-37 (toYRot = data2d * 90, Direction.java:311-313).
	const int32 Dir2D[6] = { -1, -1, 2, 0, 1, 3 };

	// The framed-map condition (ItemFrameRenderer.java:126-132): the stack carries MAP_ID (m264 ItemFrame.java:253-255
	// getFramedMapId) and level().getMapData(mapId) != null, i.e. the GMCMaps store has the synced data (MCMapStore.cpp).
	// An empty "map" item has no MAP_ID and falls to the item branch; so does a filled_map whose data is not synced yet.
	bool HasSyncedMap(int32 MapId)
	{
		return MapId >= 0 && MCMap_Find(MapId) != nullptr;
	}
}

// The wooden frame block model (ItemFrameRenderer.java:64-69): vanilla selects item_frame / item_frame_map /
// glow_item_frame / glow_item_frame_map by (isGlowFrame, mapId != null) (BlockModelResolver.updateForItemFrame,
// BlockModelResolver.java:24-27; BlockStateDefinitions.java:25-31 fake states with the MAP property).
// The quads themselves are emitted by FMCHangingVisual::Emit (MCHangingVisual.cpp:186-196) from the
// template_item_frame / template_item_frame_map jsons — wood = block/birch_planks, back = block/item_frame
// or block/glow_item_frame (item_frame*.json "textures") — so this hook stays empty to not draw the frame twice.
static void EmitFrameModel(const FMCPose& Pose, bool bGlow, bool bHasMap, FMCItemMeshes& Out)
{
	// No-op: the frame model is already in Out (MCHangingVisual.cpp:189-196); the frame is skipped entirely
	// when the entity is invisible (ItemFrameRenderer.java:136-140: frameModel.clear()), and the caller
	// only calls this when bInvisible is false.
}

void MCItemFrame_MapPose(FMCPose& Pose, int32 Rotation0to7)
{
	// ItemFrameRenderer.java:78-84
	const int32 Rotation = Rotation0to7 % 4 * 2;
	Pose.Deg(ZP, Rotation * 360.0 / 8.0);                              // rotateDegrees(Axis.ZP, rotation * 360.0F / 8.0F);
	Pose.Deg(ZP, 180.0);                                               // rotateDegrees(Axis.ZP, 180.0F);
	Pose.Scale(0.0078125, 0.0078125, 0.0078125);
	Pose.Translate(-64.0, -64.0, 0.0);                                 // translate(-64.0F, -64.0F, 0.0F);
	Pose.Translate(0.0, 0.0, -1.0);                                    // translate(0.0F, 0.0F, -1.0F);
	// Map light (ItemFrameRenderer.java:85, 97-99): glow -> 15728850 (block 13, sky 15), else the entity light
	// coords; packed by LightCoordsUtil.pack (block << 4 | sky << 20, LightCoordsUtil.java:13-15).
}

void MCItemFrame_Emit(bool bGlow, int32 Direction, int32 ItemId, int32 MapId, int32 Rotation0to7, bool bInvisible, const FVector2D& Light, FMCItemMeshes& Out, const FMCItemTints* Tint)
{
	if (Direction < 0 || Direction > 5) return;
	const FVector Step = DirStep[Direction];
	FMCPose P;
	// getRenderOffset (ItemFrameRenderer.java:101-103): (stepX * 0.3, -0.25, stepZ * 0.3), then
	// translate(-renderOffset) (ItemFrameRenderer.java:48-49).
	// no-op here: EntityRenderDispatcher.submit adds getRenderOffset first and this renderer takes it off again; our mesh sits at the entity itself.
	// ItemFrameRenderer.java:50-51: offs = 0.46875 toward the supporting wall.
	P.Translate(Step.X * 0.46875, Step.Y * 0.46875, Step.Z * 0.46875);
	// ItemFrameRenderer.java:52-63: orientation. Horizontal (N/S/E/W): xRot 0, yRot 180 - toYRot;
	// vertical: xRot = -90 * axisDirection.getStep() (DOWN NEGATIVE -> 90, UP POSITIVE -> -90), yRot 180.
	const bool bHorizontal = Direction >= 2 && Direction <= 5;
	double XRot = 0.0, YRot = 0.0;
	if (bHorizontal)
	{
		XRot = 0.0;                                        // xRot = 0.0F;
		YRot = 180.0 - Dir2D[Direction] * 90.0;
	}
	else
	{
		XRot = Direction == 0 ? 90.0 : -90.0;              // xRot = -90 * direction.getAxisDirection().getStep();
		YRot = 180.0;                                      // yRot = 180.0F;
	}
	P.Deg(XP, XRot);                                       // rotateDegrees(Axis.XP, xRot);
	P.Deg(YP, YRot);                                       // rotateDegrees(Axis.YP, yRot);
	// Frame block model (ItemFrameRenderer.java:64-69), hidden while the entity is invisible
	// (ItemFrameRenderer.java:136-140: frameModel.clear() when isInvisible); the map variant is selected by
	// state.mapId != null (:137), i.e. MAP_ID on the stack with synced map data (ItemFrameRenderer.java:126-132).
	const bool bHasMap = HasSyncedMap(MapId);
	if (!bInvisible)
	{
		FMCPose FP = P;
		FP.Translate(-0.5, -0.5, -0.5);                    // translate(-0.5F, -0.5F, -0.5F);
		EmitFrameModel(FP, bGlow, bHasMap, Out);
	}
	// Item depth off the frame (ItemFrameRenderer.java:71-75).
	P.Translate(0.0, 0.0, bInvisible ? 0.5 : 0.4375);      // translate(0, 0, isInvisible ? 0.5F : 0.4375F);
	if (bHasMap && ItemId >= 0)
	{
		// Map branch (ItemFrameRenderer.java:77-86): pose only here; the picture itself is submitted by
		// FMCHangingVisual's EmitMap (MCHangingVisual.cpp:96-115) through MCMap_Content with showOnlyFrame = true.
		MCItemFrame_MapPose(P, Rotation0to7);
	}
	else if (ItemId >= 0)
	{
		// Item branch (ItemFrameRenderer.java:87-91).
		P.Deg(ZP, Rotation0to7 * 360.0 / 8.0);             // rotateDegrees(Axis.ZP, state.rotation * 360.0F / 8.0F);
		// Light (ItemFrameRenderer.java:89, 97-99): glow -> 15728880 = FULL_BRIGHT (block 15, sky 15,
		// LightCoordsUtil.java:9), else the entity light coords. FVector2D = (block * 16, sky * 16).
		const FVector2D ItemLight = bGlow ? FVector2D(15.0 * 16.0, 15.0 * 16.0) : Light;
		P.Scale(0.5, 0.5, 0.5);                            // scale(0.5F, 0.5F, 0.5F);
		MCItemModels::Emit(ItemId, EMCItemContext::Fixed, P, ItemLight, Out, FVector::ZeroVector, 255, Tint); // itemModelResolver ... ItemDisplayContext.FIXED (ItemFrameRenderer.java:121); Tint = the framed stack's dye/potion/firework colors
	}
}