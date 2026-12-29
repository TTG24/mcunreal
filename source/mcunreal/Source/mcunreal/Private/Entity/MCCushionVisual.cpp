#include "Entity/MCCushionVisual.h"

#include "Entity/MCEntityKeys.generated.h"

bool FMCCushionVisual::Handles(const FString& Type)
{
	return Type == TEXT("cushion"); // entity type id "cushion" (MCEntityTypeIds.generated.h:47)
}

void FMCCushionVisual::Emit(const FMCVisualCtx& Ctx, FMCItemMeshes& Out)
{
	// CushionRenderer.java:33 state.direction = Direction.fromYRot(cushion.getYRot()): the RAW yaw, not the interpolated Ctx.YRot.
	const float Yaw = Ctx.R ? (float)Ctx.R->Yaw : 0.0F; // same convention as MCObjectVisual.cpp:157 (EvokerFangs raw getYRot)
	// Direction.java:299-300 fromYRot: from2DDataValue(Mth.floor(yRot / 90.0 + 0.5) & 3); BY_2D_DATA (:61-64) is the horizontal
	// directions sorted by data2d (:34-37): SOUTH(0), WEST(1), NORTH(2), EAST(3); toYRot = (data2d & 3) * 90 (:311-313) = index * 90.
	const int32 DirIdx = (int32)FMath::FloorToDouble((double)Yaw / 90.0 + 0.5) & 3; // Direction.java:300 Mth.floor on the double
	const float ToYRot = (float)(DirIdx * 90); // Direction.java:311-313

	// CushionRenderer.java:34 state.texture = TEXTURES_BY_COLOR.get(cushion.getColor()): "textures/entity/cushion/<name>_cushion.png" (:19-23).
	const int32 Raw = Ctx.Int(MCKey::Cushion::DATA_COLOR, 0); // Cushion.java:43 DATA_COLOR (DYE_COLOR serializer), :222 default DEFAULT_COLOR = WHITE (:41)
	const int32 Dye = (Raw >= 0 && Raw < 16) ? Raw : 0;       // DyeColor.byId ZERO strategy (DyeColor.java:42, ByteBufCodecs.java:653-654): out of range -> WHITE
	static const TCHAR* ColorNames[] = { TEXT("white"), TEXT("orange"), TEXT("magenta"), TEXT("light_blue"), TEXT("yellow"), TEXT("lime"), TEXT("pink"), TEXT("gray"), TEXT("light_gray"), TEXT("cyan"), TEXT("purple"), TEXT("blue"), TEXT("brown"), TEXT("green"), TEXT("red"), TEXT("black") }; // DyeColor.java:23-38 getName order
	const FString Tex = FString(TEXT("mob/cushion/")) + ColorNames[Dye] + TEXT("_cushion"); // CushionRenderer.java:21 textures/entity/cushion/<name>_cushion.png; Textures mirror puts them at Textures/mob/cushion (key = png below Textures, MCItemModels.h:12)

	// CushionRenderer.java:38-41: rotateDegrees(Axis.YP, 180 - state.direction.toYRot()), rotateDegrees(Axis.XP, 180), translate(0, -0.25, 0).
	FMCPose P;
	P.Deg(YP, 180.0 - (double)ToYRot);
	P.Deg(XP, 180.0);
	P.Translate(0.0, -0.25, 0.0);
	if (!Model) Model = mcm::MakeModel("CushionModel", "cushion#main"); // CushionRenderer.java:28 ModelLayers.CUSHION = register("cushion") (ModelLayers.java:84)
	// CushionModel.java:13-28 has no setupAnim override (generated stub MCEntityPoses.generated.cpp:3367-3374); state.direction and
	// state.texture are read only by the renderer, so the default RenderState suffices.
	mcm::RenderState State;
	if (Model) { Model->setupAnim(State); MCVis_Part(*Model->root, P, Tex, false, Ctx.Light, Out); } // opaque entityCutout (EntityModel.java:13-15 default renderType); light is the entity's lightCoords, no override in CushionRenderer
}