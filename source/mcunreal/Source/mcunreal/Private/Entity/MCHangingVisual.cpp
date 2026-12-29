// Painting and item frames: c264 PaintingRenderer.java / ItemFrameRenderer.java on top of the finished parts
// MCFlatEntities (painting quads + centre) and MCItemFrames (frame wall pose, item and map pose).
#include "Entity/MCHangingVisual.h"
#include "World/MCPackItems.h"

#include "Entity/MCEntityKeys.generated.h"
#include "Entity/MCFlatEntities.h"
#include "Entity/MCItemFrames.h"
#include "Engine/Engine.h" // GWorld (MCMobStateF.cpp:73 precedent)
#include "Engine/World.h" // UWorld::GetSubsystem
#include "Player/MCHand.h" // MCMap_Content: map pixels, decorations and name text (MCHand.cpp, shared with the held map)
#include "World/MCEnvironment.h" // FMCEnvironment::Get().HasSkyLight
#include "World/MCItemModels.h"
#include "World/MCMapStore.h" // Q81: FMCMap, MCMap_Find, MCMap_Pixels (GMCMaps store, fed by the 0x35 packet)
#include "World/MCModels.h" // FMCModelStore, FMCRenderState (the LightCoordsUtil.getLightCoords port inputs, MCParticles.cpp:227-231)
#include "World/MCWorldManager.h" // UMCWorldManager::GetStateId/GetBlockLight/GetSkyLight

FString MCEntity_RegistryName(const TCHAR* Registry, int32 Id); // MCConnection.cpp:3469: names in the order the server synced them

namespace
{
	// 3D direction steps, m264 Direction.java:32-37: 0 DOWN, 1 UP, 2 NORTH, 3 SOUTH, 4 WEST, 5 EAST (same table as MCItemFrames.cpp:10).
	const FVector DirStep[6] = { { 0, -1, 0 }, { 0, 1, 0 }, { 0, 0, -1 }, { 0, 0, 1 }, { -1, 0, 0 }, { 1, 0, 0 } };
	// 2D data value per 3D direction, Direction.java:311-313 (toYRot = data2d * 90); 0 SOUTH, 1 WEST, 2 NORTH, 3 EAST (MCFlatEntities.h:32).
	const int32 Dir2DOf[6] = { -1, -1, 2, 0, 1, 3 };

	// Frame block-model elements from mc264-data/client-assets/models/block/template_item_frame.json (plain) and
	// template_item_frame_map.json (framed map). Coordinates in 1/16 block units; uv rectangles in 1/16 pixels of
	// the 16x16 block textures. Face: 0 down, 1 up, 2 north, 3 south, 4 west, 5 east. Tex: 0 wood = block/birch_planks,
	// 1 back = block/item_frame (normal) or block/glow_item_frame (glow), per item_frame*.json "textures" blocks.
	struct FMCFrameFace { uint8 Face, Tex; double U0, V0, U1, V1; };
	struct FMCFrameElem { double Mn[3], Mx[3]; FMCFrameFace Faces[6]; uint8 NFaces; };

	const FMCFrameElem GFrameElemPlain[5] = {
		// template_item_frame.json:3-9 inner plate, north and south faces #back.
		{ { 3, 3, 15.5 }, { 13, 13, 16 }, { { 2, 1, 3, 3, 13, 13 }, { 3, 1, 3, 3, 13, 13 } }, 2 },
		// :10-20 bottom bar.
		{ { 2, 2, 15 }, { 14, 3, 16 }, { { 0, 0, 2, 0, 14, 1 }, { 1, 0, 2, 15, 14, 16 }, { 2, 0, 2, 13, 14, 14 }, { 3, 0, 2, 13, 14, 14 }, { 4, 0, 15, 13, 16, 14 }, { 5, 0, 0, 13, 1, 14 } }, 6 },
		// :21-31 top bar.
		{ { 2, 13, 15 }, { 14, 14, 16 }, { { 0, 0, 2, 0, 14, 1 }, { 1, 0, 2, 15, 14, 16 }, { 2, 0, 2, 2, 14, 3 }, { 3, 0, 2, 2, 14, 3 }, { 4, 0, 15, 2, 16, 3 }, { 5, 0, 0, 2, 1, 3 } }, 6 },
		// :32-40 left bar.
		{ { 2, 3, 15 }, { 3, 13, 16 }, { { 2, 0, 13, 3, 14, 13 }, { 3, 0, 2, 3, 3, 13 }, { 4, 0, 15, 3, 16, 13 }, { 5, 0, 0, 3, 1, 13 } }, 4 },
		// :41-49 right bar.
		{ { 13, 3, 15 }, { 14, 13, 16 }, { { 2, 0, 2, 3, 3, 13 }, { 3, 0, 13, 3, 14, 13 }, { 4, 0, 15, 3, 16, 13 }, { 5, 0, 0, 3, 1, 13 } }, 4 },
	};

	const FMCFrameElem GFrameElemMap[5] = {
		// template_item_frame_map.json:3-9 inner plate (full block behind the map), north and south faces #back.
		{ { 1, 1, 15.001 }, { 15, 15, 16 }, { { 2, 1, 1, 1, 15, 15 }, { 3, 1, 1, 1, 15, 15 } }, 2 },
		// :10-20 bottom bar.
		{ { 0, 0, 15.001 }, { 16, 1, 16 }, { { 0, 0, 0, 0, 16, 1 }, { 1, 0, 0, 15, 16, 16 }, { 2, 0, 0, 15, 16, 16 }, { 3, 0, 0, 15, 16, 16 }, { 4, 0, 15, 15, 16, 16 }, { 5, 0, 0, 15, 1, 16 } }, 6 },
		// :21-31 top bar.
		{ { 0, 15, 15.001 }, { 16, 16, 16 }, { { 0, 0, 0, 0, 16, 1 }, { 1, 0, 0, 15, 16, 16 }, { 2, 0, 0, 0, 16, 1 }, { 3, 0, 0, 0, 16, 1 }, { 4, 0, 15, 0, 16, 1 }, { 5, 0, 0, 0, 1, 1 } }, 6 },
		// :32-40 left bar.
		{ { 0, 1, 15.001 }, { 1, 15, 16 }, { { 2, 0, 15, 1, 16, 15 }, { 3, 0, 0, 1, 1, 15 }, { 4, 0, 15, 1, 16, 15 }, { 5, 0, 0, 1, 1, 15 } }, 4 },
		// :41-49 right bar.
		{ { 15, 1, 15.001 }, { 16, 15, 16 }, { { 2, 0, 0, 1, 1, 15 }, { 3, 0, 15, 1, 16, 15 }, { 4, 0, 15, 1, 16, 15 }, { 5, 0, 0, 1, 1, 15 } }, 4 },
	};

	// One face of an element box through the pose; vertex order and uv corners as the vanilla block model faces.
	void MCHanging_FrameFace(FMCModelMesh& M, const FMCPose& P, const FMCFrameElem& E, const FMCFrameFace& F, const FVector2D& Light)
	{
		const double X0 = E.Mn[0] / 16.0, X1 = E.Mx[0] / 16.0, Y0 = E.Mn[1] / 16.0, Y1 = E.Mx[1] / 16.0, Z0 = E.Mn[2] / 16.0, Z1 = E.Mx[2] / 16.0;
		const double U0 = F.U0 / 16.0, V0 = F.V0 / 16.0, U1 = F.U1 / 16.0, V1 = F.V1 / 16.0; // 16x16 block texture
		FVector Pos[4]; FVector2D UV[4]; FVector N;
		switch (F.Face)
		{
		case 0: // down, y = min, normal (0,-1,0)
			N = FVector(0, -1, 0); Pos[0] = P.Point(X0, Y0, Z1); Pos[1] = P.Point(X1, Y0, Z1); Pos[2] = P.Point(X1, Y0, Z0); Pos[3] = P.Point(X0, Y0, Z0);
			UV[0] = FVector2D(U0, V0); UV[1] = FVector2D(U1, V0); UV[2] = FVector2D(U1, V1); UV[3] = FVector2D(U0, V1); break; // FaceInfo.java DOWN: max z is v0
		case 1: // up, y = max, normal (0,1,0)
			N = FVector(0, 1, 0); Pos[0] = P.Point(X0, Y1, Z0); Pos[1] = P.Point(X1, Y1, Z0); Pos[2] = P.Point(X1, Y1, Z1); Pos[3] = P.Point(X0, Y1, Z1);
			UV[0] = FVector2D(U0, V0); UV[1] = FVector2D(U1, V0); UV[2] = FVector2D(U1, V1); UV[3] = FVector2D(U0, V1); break;
		case 2: // north, z = min, normal (0,0,-1)
			N = FVector(0, 0, -1); Pos[0] = P.Point(X1, Y0, Z0); Pos[1] = P.Point(X0, Y0, Z0); Pos[2] = P.Point(X0, Y1, Z0); Pos[3] = P.Point(X1, Y1, Z0);
			UV[0] = FVector2D(U0, V1); UV[1] = FVector2D(U1, V1); UV[2] = FVector2D(U1, V0); UV[3] = FVector2D(U0, V0); break;
		case 3: // south, z = max, normal (0,0,1)
			N = FVector(0, 0, 1); Pos[0] = P.Point(X0, Y0, Z1); Pos[1] = P.Point(X1, Y0, Z1); Pos[2] = P.Point(X1, Y1, Z1); Pos[3] = P.Point(X0, Y1, Z1);
			UV[0] = FVector2D(U0, V1); UV[1] = FVector2D(U1, V1); UV[2] = FVector2D(U1, V0); UV[3] = FVector2D(U0, V0); break;
		case 4: // west, x = min, normal (-1,0,0)
			N = FVector(-1, 0, 0); Pos[0] = P.Point(X0, Y0, Z0); Pos[1] = P.Point(X0, Y0, Z1); Pos[2] = P.Point(X0, Y1, Z1); Pos[3] = P.Point(X0, Y1, Z0);
			UV[0] = FVector2D(U0, V1); UV[1] = FVector2D(U1, V1); UV[2] = FVector2D(U1, V0); UV[3] = FVector2D(U0, V0); break;
		default: // east, x = max, normal (1,0,0)
			N = FVector(1, 0, 0); Pos[0] = P.Point(X1, Y0, Z1); Pos[1] = P.Point(X1, Y0, Z0); Pos[2] = P.Point(X1, Y1, Z0); Pos[3] = P.Point(X1, Y1, Z1);
			UV[0] = FVector2D(U0, V1); UV[1] = FVector2D(U1, V1); UV[2] = FVector2D(U1, V0); UV[3] = FVector2D(U0, V0); break;
		}
		MCVis_Quad(M, Pos, UV, P.Normal(N.X, N.Y, N.Z), FColor::White, Light, true); // opaque block model, shaded
	}

	// Mesh key = the png path below Textures without extension (MCItemModels.h:12; MCModelDraw.cpp:37 appends ".png").
	FString MCHanging_QuadTextureKey(const FString& Tex)
	{
		FString Key = Tex;
		FString Ns; if (Key.Split(TEXT(":"), &Ns, &Key)) { Key.RemoveFromStart(TEXT("textures/")); Key = Ns + TEXT(":") + Key; } else Key.RemoveFromStart(TEXT("textures/")); // "ns:painting/x": MCPackWorldTexture
		Key.RemoveFromEnd(TEXT(".png"));
		return Key;
	}

	// The framed map picture: ItemFrameRenderer.java:77-86 map branch -> MapRenderer.submit (MapRenderer.java:39-82).
	// MapId is the framed stack's MAP_ID component (m264 ItemFrame.java:253-255 getFramedMapId, captured in
	// MCEntityStore.cpp case 7); the pixels come from the GMCMaps store fed by the 0x35 packet (MCMapStore.cpp).
	void EmitMap(int32 MapId, int32 Direction, int32 Rotation, bool bInvisible, bool bGlow, const FMCVisualCtx& Ctx, FMCItemMeshes& Out)
	{
		const FMCMap* Map = MapId >= 0 ? MCMap_Find(MapId) : nullptr;
		if (!Map) return; // ItemFrameRenderer.java:126-132: mapId is set only when level().getMapData(mapId) != null
		// Wall pose, same steps as MCItemFrame_Emit (MCItemFrames.cpp:53-86).
		const FVector Step = DirStep[Direction];
		FMCPose P;
		P.Translate(Step.X * 0.46875, Step.Y * 0.46875, Step.Z * 0.46875); // ItemFrameRenderer.java:50-51 offs = 0.46875 toward the wall
		const bool bHorizontal = Direction >= 2 && Direction <= 5;
		double XRot = 0.0, YRot = 0.0;
		if (bHorizontal) { XRot = 0.0; YRot = 180.0 - Dir2DOf[Direction] * 90.0; } // :54-56 horizontal: xRot 0, yRot 180 - toYRot
		else { XRot = Direction == 0 ? 90.0 : -90.0; YRot = 180.0; } // :57-60 vertical: xRot = -90 * axis step, yRot 180
		P.Deg(XP, XRot); // :62 rotateDegrees(Axis.XP, xRot)
		P.Deg(YP, YRot); // :63 rotateDegrees(Axis.YP, yRot)
		P.Translate(0.0, 0.0, bInvisible ? 0.5 : 0.4375); // :71-75 item depth off the frame
		MCItemFrame_MapPose(P, Rotation); // :78-84 rotation % 4 * 2 ZP turn, 1/128 scale, translate(-64, -64, 0), z -1
		// Map light (ItemFrameRenderer.java:85, 97-99): glow frame -> 15728850 = block 13, sky 15; else the entity light.
		const FVector2D Light = bGlow ? FVector2D(13.0 * 16.0, 15.0 * 16.0) : Ctx.Light;
		MCMap_Content(*Map, P, Light, true, Out); // MapRenderer.java:39-82; item frames pass showOnlyFrame = true (ItemFrameRenderer.java:86)
	}
}

bool FMCHangingVisual::Handles(const FString& Type)
{
	return Type == TEXT("painting") || Type == TEXT("item_frame") || Type == TEXT("glow_item_frame");
}

FVector FMCHangingVisual::Position(const FMCEntityRecord& R) const
{
	// The server sends the block the thing hangs in (HangingEntity.getAddEntityPacket :91-93: getPos()); the client works the place out (setDirection -> recalculateBoundingBox).
	const FMCMetaValue* D = R.Metadata.Find(MCKey::HangingEntity::DATA_DIRECTION); const int32 Dir = D ? D->IntVal : R.ObjectData; if (Dir < 0 || Dir > 5) return R.Pos;
	const FIntVector Block(FMath::FloorToInt(R.Pos.X), FMath::FloorToInt(R.Pos.Y), FMath::FloorToInt(R.Pos.Z)); const FVector Centre = FVector(Block) + 0.5;
	if (!R.TypeName.EndsWith(TEXT("painting"))) return Centre - DirStep[Dir] * 0.46875; // ItemFrame.createBoundingBox (ItemFrame.java:104-114)
	const FMCMetaValue* V = R.Metadata.Find(MCKey::Painting::DATA_PAINTING_VARIANT_ID); int32 W = 1, H = 1;
	if (const FMCFlatPaintingVariant* Row = MCPainting_FindVariant(MCEntity_RegistryName(TEXT("minecraft:painting_variant"), V ? V->IntVal : 0).Replace(TEXT("minecraft:"), TEXT("")))) { W = Row->Width; H = Row->Height; }
	const FVector S = DirStep[Dir], Left(S.Z, 0, -S.X); // getCounterClockWise: SOUTH -> EAST, WEST -> SOUTH
	return Centre - S * 0.46875 + Left * (W % 2 ? 0.0 : 0.5) + FVector(0, H % 2 ? 0.0 : 0.5, 0); // Painting.java:149-166
}

void FMCHangingVisual::Emit(const FMCVisualCtx& Ctx, FMCItemMeshes& Out)
{
	if (Ctx.Type == TEXT("painting"))
	{
		// Variant holder id -> registry name (Painting.java:37-39, DATA_PAINTING_VARIANT_ID key 9, PAINTING_VARIANT serializer).
		const FString Variant = MCEntity_RegistryName(TEXT("minecraft:painting_variant"), Ctx.Int(MCKey::Painting::DATA_PAINTING_VARIANT_ID)).Replace(TEXT("minecraft:"), TEXT(""));
		const int32 Dir3D = Ctx.Int(MCKey::HangingEntity::DATA_DIRECTION, 3); // HangingEntity.java:30-31 default SOUTH, DIRECTION serializer = 3D data value
		if (Dir3D < 2 || Dir3D > 5) return; // paintings hang on walls only (HangingEntity.setDirection validates the axis, :64-66)
		const int32 Data2D = Dir2DOf[Dir3D]; // PaintingRenderer.java:37,61 uses get2DDataValue
		if (!Ctx.R) return; const FIntVector Attached(FMath::FloorToInt(Ctx.R->Pos.X), FMath::FloorToInt(Ctx.R->Pos.Y), FMath::FloorToInt(Ctx.R->Pos.Z)); // the server sends the block itself
		TArray<FMCFlatQuad> Quads;
		MCPainting_Build(Variant, Data2D, Attached, Quads); // PaintingRenderer.java:59-179; absolute MC coordinates, guarded on the variant
		for (const FMCFlatQuad& Q : Quads)
		{
			// Vertices relative to the entity position (MCVisualCtx.h:2-3); color -1 = opaque white (PaintingRenderer.java:194).
			FVector Pos[4];
			for (int32 I = 0; I < 4; ++I) Pos[I] = Q.P[I] - Ctx.At;
			// Per-segment light from the segment's own sample block (PaintingRenderer.java:96 getLightCoords(level, pos),
			// kept in Q.LightX/Y/Z); the pack/lightEmission rules as ported at MCParticles.cpp:227-231 (LightCoordsUtil.java:105-120).
			FVector2D QuadLight = Ctx.Light;
			if (const UWorld* W = GWorld.GetReference()) if (const UMCWorldManager* WM = W->GetSubsystem<UMCWorldManager>())
			{
				const int32 IX = Q.LightX, IY = Q.LightY, IZ = Q.LightZ;
				const FMCRenderState& RS = FMCModelStore::Get().State(WM->GetStateId(IX, IY, IZ));
				if (RS.Flags & FMCRenderState::Emissive) QuadLight = FVector2D(240, 240); // FULL_BRIGHT = pack(15,15) (LightCoordsUtil.java:112-113)
				else QuadLight = FVector2D(FMath::Max<int32>((int32)WM->GetBlockLight(IX, IY, IZ), RS.LightEmission) * 16, (FMCEnvironment::Get().HasSkyLight() ? (int32)WM->GetSkyLight(IX, IY, IZ) : 0) * 16);
			}
			MCVis_Quad(Out.FindOrAdd(MCHanging_QuadTextureKey(Q.Texture)), Pos, Q.UV, Q.N, FColor::White, QuadLight, true); // entitySolidZOffsetForward (:43), opaque
		}
		return;
	}
	// item_frame / glow_item_frame (ItemFrameRenderer.java).
	const bool bGlow = Ctx.Type == TEXT("glow_item_frame"); // state.isGlowFrame (:123)
	const int32 Direction = Ctx.Int(MCKey::HangingEntity::DATA_DIRECTION, 3); // HangingEntity.java:30-31; frames may face up/down too (ItemFrame.java:78-92)
	if (Direction < 0 || Direction > 5) return;
	// Item stack (ItemFrame.java:42 DATA_ITEM key 9, default EMPTY :73); an empty stack submits no item (:87,125).
	int32 ItemId = -1, MapId = -1; // MapId = the stack's MAP_ID component (m264 ItemFrame.java:253-255 getFramedMapId), captured at MCEntityStore.cpp case 7
	FMCItemTints Tint; bool bHaveTint = false; // the framed stack's tint inputs (Dye.java:19, Potion.java:25-26, Firework.java:26-48)
	if (const FMCMetaValue* ItemV = Ctx.R ? Ctx.R->Metadata.Find(MCKey::ItemFrame::DATA_ITEM) : nullptr)
	{
		if (ItemV->ItemCount > 0) { ItemId = ItemV->ItemId; MapId = ItemV->MapId; Tint = MCPackItem_With(MCItemModels::TintsOf(ItemV->Dye, ItemV->bHasPotion, ItemV->PotionColor, ItemV->FireworkExplosion, ItemV->bFoil, ItemV->BannerPatterns, ItemV->BaseColor), *ItemV); bHaveTint = true; } // bFoil the enchantment glint (FMCMetaValue, MCEntityStore.h:37, captured MCEntityStore.cpp:560); Q337 the framed stack's own banner layers + base colour
	}
	const int32 Rotation = Ctx.Int(MCKey::ItemFrame::DATA_ROTATION); // INT key 10, default 0 (ItemFrame.java:43,74); state.rotation = getRotation() (:122)
	const bool bInvisible = (Ctx.Int(MCKey::Entity::DATA_SHARED_FLAGS_ID) & 32) != 0; // Entity INVISIBLE 0x20 (MCEntityRender.cpp:168); state.isInvisible (:136)
	// A framed map switches the frame model to the *_map templates (BlockModelResolver.updateForItemFrame,
	// BlockModelResolver.java:24-27) and the submit to the map branch; the condition is state.mapId != null
	// (ItemFrameRenderer.java:126-137): the stack carries MAP_ID (m264 ItemFrame.java:253-255) AND the map
	// data is synced (level().getMapData, MCMapStore.cpp). An empty "map" item has no MAP_ID and renders as
	// the plain frame + the map item model (:87-91), like a filled_map whose data has not arrived yet.
	const bool bHasMap = MapId >= 0 && MCMap_Find(MapId) != nullptr;
	if (!bInvisible)
	{
		// Wall pose, ItemFrameRenderer.java:46-63 (same steps as MCItemFrame_Emit, MCItemFrames.cpp:53-75).
		const FVector Step = DirStep[Direction];
		FMCPose P;
		P.Translate(Step.X * 0.46875, Step.Y * 0.46875, Step.Z * 0.46875); // offs = 0.46875 toward the wall (:50-51)
		const bool bHorizontal = Direction >= 2 && Direction <= 5;
		double XRot = 0.0, YRot = 0.0;
		if (bHorizontal) { XRot = 0.0; YRot = 180.0 - Dir2DOf[Direction] * 90.0; } // :54-56 xRot 0, yRot 180 - toYRot
		else { XRot = Direction == 0 ? 90.0 : -90.0; YRot = 180.0; }  // :57-60 xRot = -90 * axisDirection.getStep(), yRot 180
		P.Deg(XP, XRot);                                              // :62 rotateDegrees(Axis.XP, xRot)
		P.Deg(YP, YRot);                                              // :63 rotateDegrees(Axis.YP, yRot)
		P.Translate(-0.5, -0.5, -0.5);                                // :65-66 pushPose + translate(-0.5F, -0.5F, -0.5F) before the model
		// The frame block model (:64-69, state.frameModel): item_frame / item_frame_map / glow_item_frame /
		// glow_item_frame_map, wood = block/birch_planks and back = block/item_frame or block/glow_item_frame
		// (mc264-data/client-assets/models/block/item_frame*.json).
		FMCModelMesh& Wood = Out.FindOrAdd(TEXT("block/birch_planks"));
		FMCModelMesh& Back = Out.FindOrAdd(bGlow ? TEXT("block/glow_item_frame") : TEXT("block/item_frame"));
		// Frame light = state.lightCoords (:67); glow frames raise the block light to at least 5 (:40-42); levels x16.
		const FVector2D FrameLight = bGlow ? FVector2D(FMath::Max(80.0, Ctx.Light.X), Ctx.Light.Y) : Ctx.Light;
		const FMCFrameElem* Elements = bHasMap ? GFrameElemMap : GFrameElemPlain;
		for (int32 E = 0; E < 5; ++E)
			for (int32 F = 0; F < Elements[E].NFaces; ++F)
				MCHanging_FrameFace(Elements[E].Faces[F].Tex ? Back : Wood, P, Elements[E], Elements[E].Faces[F], FrameLight);
	}
	if (bHasMap) EmitMap(MapId, Direction, Rotation, bInvisible, bGlow, Ctx, Out); // the map picture (ItemFrameRenderer.java:77-86); EmitMap bails when the map id has no synced data
	// Item depth offset (:71-75), map rotation pose (:77-86) or the rotated FIXED item (:87-91) with the glow light
	// (:89,97-99): all inside MCItemFrame_Emit, which applies the same wall pose from the identity.
	MCItemFrame_Emit(bGlow, Direction, ItemId, MapId, Rotation, bInvisible, Ctx.Light, Out, bHaveTint ? &Tint : nullptr);
}