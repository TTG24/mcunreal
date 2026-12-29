// Client tick and render extraction of boats, rafts, chest boats, minecarts, primed TNT and falling blocks. Java: AbstractBoat, VehicleEntity,
// AbstractMinecart, MinecartTNT, PrimedTnt, OldMinecartBehavior (m264 common) and AbstractBoatRenderer, BoatRenderer, RaftRenderer,
// MinecartRenderer, AbstractMinecartRenderer, TntMinecartRenderer, TntRenderer, FallingBlockRenderer (c264 client).
#include "Entity/MCVehicleVisual.h"

#include "Entity/MCEntityKeys.generated.h"
#include "Entity/MCVehiclePose.h"
#include "Entity/MCVisualCtx.h"
#include "Player/MCPhysics.h"
#include "World/MCBlockEmit.h"
#include "World/MCBlockRegistry.h"

// MINECART_IMPROVEMENTS world flag; defined at file scope in Entity/MCEntityStore.cpp (AbstractMinecart.java:594-596).
extern bool GMCMinecartImprovements;

namespace
{
	struct FMCExits { int32 AX, AY, AZ, BX, BY, BZ; }; // AbstractMinecart.java:65-100: exits per RailShape are Pair<Vec3i, Vec3i>

	// BaseRailBlock.isRail :36-38: RAILS tag and BaseRailBlock; these four are the registered rail blocks (Blocks.java:2868).
	bool MCRail_IsRail(const FMCBlockState* S)
	{
		return S && (S->Name == TEXT("rail") || S->Name == TEXT("powered_rail") || S->Name == TEXT("detector_rail") || S->Name == TEXT("activator_rail"));
	}

	// The shape property key is "shape" (RailBlock.java:17), values the lowercase RailShape names (RailShape.java:6-15); isSlope = the four ASCENDING_* (:32-34).
	bool MCRail_Shape(const FMCBlockState& S, FMCExits& E, bool& bSlope)
	{
		const FString* P = S.Props.Find(TEXT("shape"));
		if (!P) return false;
		// Direction unit vectors: WEST (-1,0,0), EAST (1,0,0), NORTH (0,0,-1), SOUTH (0,0,1); below() is y-1 (AbstractMinecart.java:68-75).
		if (*P == TEXT("north_south")) { E = { 0, 0, -1, 0, 0, 1 }; bSlope = false; }         // (zNeg, zPos) :77-78
		else if (*P == TEXT("east_west")) { E = { -1, 0, 0, 1, 0, 0 }; bSlope = false; }       // (xNeg, xPos) :79-80
		else if (*P == TEXT("ascending_east")) { E = { -1, -1, 0, 1, 0, 0 }; bSlope = true; }  // (xNegBelow, xPos) :81-82
		else if (*P == TEXT("ascending_west")) { E = { -1, 0, 0, 1, -1, 0 }; bSlope = true; }  // (xNeg, xPosBelow) :83-84
		else if (*P == TEXT("ascending_north")) { E = { 0, 0, -1, 0, -1, 1 }; bSlope = true; } // (zNeg, zPosBelow) :85-86
		else if (*P == TEXT("ascending_south")) { E = { 0, -1, -1, 0, 0, 1 }; bSlope = true; } // (zNegBelow, zPos) :87-88
		else if (*P == TEXT("south_east")) { E = { 0, 0, 1, 1, 0, 0 }; bSlope = false; }       // (zPos, xPos) :89-90
		else if (*P == TEXT("south_west")) { E = { 0, 0, 1, -1, 0, 0 }; bSlope = false; }      // (zPos, xNeg) :91-92
		else if (*P == TEXT("north_west")) { E = { 0, 0, -1, -1, 0, 0 }; bSlope = false; }     // (zNeg, xNeg) :93-94
		else if (*P == TEXT("north_east")) { E = { 0, 0, -1, 1, 0, 0 }; bSlope = false; }     // (zNeg, xPos) :95-96
		else return false;
		return true;
	}

	// level.getBlockState; client state ids index GMCBlockRegistry.States directly (MCHud.cpp:243).
	const FMCBlockState* MCRail_Block(const FMCPhysWorld* W, int32 X, int32 Y, int32 Z)
	{
		return W && W->GetState ? GMCBlockRegistry.GetState(W->GetState(X, Y, Z)) : nullptr;
	}

	// OldMinecartBehavior.getPos :301-348. False when the block is not a rail (Java returns null, :346).
	bool MCRail_GetPos(const FMCPhysWorld* W, double X, double Y, double Z, mcm::Vec3& Out)
	{
		int32 XT = FMath::FloorToInt(X), YT = FMath::FloorToInt(Y), ZT = FMath::FloorToInt(Z); // Mth.floor :302-304
		if (MCRail_IsRail(MCRail_Block(W, XT, YT - 1, ZT))) --YT; // a rail below lifts the cart onto it :305-307
		const FMCBlockState* S = MCRail_Block(W, XT, YT, ZT); // :309
		if (!MCRail_IsRail(S)) return false; // :310
		FMCExits E; bool bSlope = false;
		if (!MCRail_Shape(*S, E, bSlope)) return false; // :311 shape, :312-314 exits
		const double X0 = XT + 0.5 + E.AX * 0.5, Y0 = YT + 0.0625 + E.AY * 0.5, Z0 = ZT + 0.5 + E.AZ * 0.5; // :315-317
		const double X1 = XT + 0.5 + E.BX * 0.5, Y1 = YT + 0.0625 + E.BY * 0.5, Z1 = ZT + 0.5 + E.BZ * 0.5; // :318-320
		const double XD = X1 - X0, YD = (Y1 - Y0) * 2.0, ZD = Z1 - Z0; // :321-323
		double Progress;
		if (XD == 0.0) Progress = Z - ZT;                                        // :325-326
		else if (ZD == 0.0) Progress = X - XT;                                   // :327-328
		else { const double XX = X - X0, ZZ = Z - Z0; Progress = (XX * XD + ZZ * ZD) * 2.0; } // :330-332
		X = X0 + XD * Progress; Y = Y0 + YD * Progress; Z = Z0 + ZD * Progress; // :335-337
		if (YD < 0.0) ++Y; else if (YD > 0.0) Y += 0.5; // :338-342
		Out = mcm::Vec3(X, Y, Z); // :344
		return true;
	}

	// OldMinecartBehavior.getPosOffs :263-299. False when the block is not a rail (Java returns null, :297).
	bool MCRail_GetPosOffs(const FMCPhysWorld* W, double X, double Y, double Z, double Offs, mcm::Vec3& Out)
	{
		int32 XT = FMath::FloorToInt(X), YT = FMath::FloorToInt(Y), ZT = FMath::FloorToInt(Z); // :264-266
		if (MCRail_IsRail(MCRail_Block(W, XT, YT - 1, ZT))) --YT; // :267-269
		const FMCBlockState* S = MCRail_Block(W, XT, YT, ZT); // :271
		if (!MCRail_IsRail(S)) return false; // :272
		FMCExits E; bool bSlope = false;
		if (!MCRail_Shape(*S, E, bSlope)) return false; // :273
		Y = YT; if (bSlope) Y = YT + 1; // :274-277 shape.isSlope()
		double XD = E.BX - E.AX, ZD = E.BZ - E.AZ; // :282-283
		const double DD = FMath::Sqrt(XD * XD + ZD * ZD); XD /= DD; ZD /= DD; // :284-286, unconditional
		X += XD * Offs; Z += ZD * Offs; // :287-288
		if (E.AY != 0 && FMath::FloorToInt(X) - XT == E.AX && FMath::FloorToInt(Z) - ZT == E.AZ) Y += E.AY;       // :289-290
		else if (E.BY != 0 && FMath::FloorToInt(X) - XT == E.BX && FMath::FloorToInt(Z) - ZT == E.BZ) Y += E.BY; // :291-293
		return MCRail_GetPos(W, X, Y, Z, Out); // :295
	}

	// First state id with this name and these properties; the getDefaultDisplayBlockState ports and the primed TNT default block.
	uint32 MCVehicle_StateOf(const FString& Name, const TMap<FString, FString>& Props)
	{
		for (int32 Id = 0; Id < GMCBlockRegistry.States.Num(); ++Id)
		{
			const FMCBlockState& S = GMCBlockRegistry.States[Id];
			if (S.Name != Name) continue;
			bool bMatch = true;
			for (const TPair<FString, FString>& P : Props) { const FString* V = S.Props.Find(P.Key); if (!V || *V != P.Value) { bMatch = false; break; } }
			if (bMatch) return Id;
		}
		return 0; // air is state-family 0 anyway; callers treat void models as empty
	}
}

bool FMCVehicleVisual::Handles(const FString& Type)
{
	const FString T = Type.Replace(TEXT("minecraft:"), TEXT("")); // MCEntityRender.cpp:31
	FString Tex, Layer;
	return MCVehicle_Look(T, Tex, Layer) || T == TEXT("tnt") || T == TEXT("falling_block"); // MCVehiclePose.cpp:104-122; PrimedTnt, FallingBlockEntity
}

void FMCVehicleVisual::Tick(const FMCEntityRecord& R, const FMCPhysWorld* World)
{
	const FString T = R.TypeName.Replace(TEXT("minecraft:"), TEXT("")); // MCEntityRender.cpp:31
	auto Take = [](auto& Value, auto& Seen, auto New) { if (New != Seen) Value = Seen = New; };
	const FMCMetaValue* H = R.Metadata.Find(MCKey::VehicleEntity::DATA_ID_HURT); const FMCMetaValue* D = R.Metadata.Find(MCKey::VehicleEntity::DATA_ID_HURTDIR); const FMCMetaValue* G = R.Metadata.Find(MCKey::VehicleEntity::DATA_ID_DAMAGE);
	if (T != TEXT("tnt") && T != TEXT("falling_block")) { Take(Hurt, SeenHurt, H ? H->IntVal : 0); Take(HurtDir, SeenDir, D ? D->IntVal : 1); Take(Damage, SeenDamage, G && G->Floats.Num() ? G->Floats[0] : 0.0f); }
	if (Hurt > 0) --Hurt;              // setHurtTime(getHurtTime() - 1) (AbstractBoat.java:221-223, AbstractMinecart.java:271-273)
	if (Damage > 0.0f) Damage -= 1.0f; // setDamage(getDamage() - 1.0F) (AbstractBoat.java:225-227, AbstractMinecart.java:275-277)
	++TickCount; // super.tick() (AbstractBoat.java:229) bumps Entity.tickCount
	if (T.EndsWith(TEXT("boat")) || T.EndsWith(TEXT("raft")))
	{
		const bool bPlayer = R.Passengers.Num() > 0; // getControllingPassenger :774-777: the first passenger is a Player; the record does not carry passenger types
		const FMCMetaValue* PL = R.Metadata.Find(MCKey::AbstractBoat::DATA_ID_PADDLE_LEFT);  // synched BOOLEAN key 11 (AbstractBoat.java:55)
		const FMCMetaValue* PR = R.Metadata.Find(MCKey::AbstractBoat::DATA_ID_PADDLE_RIGHT); // key 12 (:56)
		bPaddleState[0] = PL && PL->IntVal != 0; // getPaddleState :749-751; the passenger check goes into the loop below
		bPaddleState[1] = PR && PR->IntVal != 0;
		for (int32 Side = 0; Side < 2; ++Side) // the tick loop :251-269 runs on both sides
			PaddlePositions[Side] = bPaddleState[Side] && bPlayer ? PaddlePositions[Side] + (float)(UE_DOUBLE_PI / 8.0) : 0.0f; // PADDLE_SPEED = PI/8 (:61), :265/:267
		const FMCMetaValue* B = R.Metadata.Find(MCKey::AbstractBoat::DATA_ID_BUBBLE_TIME); // tickBubbleColumn client branch :293-303, synched INT key 13 (:57)
		const int32 BubbleTime = B ? B->IntVal : 0; // getBubbleTime :757-759, default 0 (:102-108)
		BubbleMultiplier = BubbleTime > 0 ? BubbleMultiplier + 0.05f : BubbleMultiplier - 0.1f; // :295-299
		BubbleMultiplier = FMath::Clamp(BubbleMultiplier, 0.0f, 1.0f); // Math.clamp :301
		BubbleAngleO = BubbleAngle; // :302
		BubbleAngle = 10.0f * (float)mcm::Math::sin(0.5 * TickCount) * BubbleMultiplier; // :303 java.lang.Math.sin is double
	}
	else if (T.EndsWith(TEXT("minecart")))
	{
		if (T == TEXT("tnt_minecart"))
		{
			for (const uint8 E : R.Events) if (E == 70) CartFuse = 80; // handleEntityEvent :138-145 -> primeFuse sets fuse = 80 (:149)
			if (CartFuse > 0) --CartFuse; // tick :51-53; fuse == 0 explodes (:54-56) and the record goes away
		}
	}
	else if (T == TEXT("tnt"))
	{
		const FMCMetaValue* F = R.Metadata.Find(MCKey::PrimedTnt::DATA_FUSE_ID); Take(Fuse, SeenFuse, F ? F->IntVal : 80); // synched INT key 8, default 80 (PrimedTnt.java:79)
		--Fuse; // :111-112
	}
	// falling_block keeps nothing between ticks: FallingBlockRenderer reads the block state and start position straight off the entity.
}

void FMCVehicleVisual::Emit(const FMCVisualCtx& Ctx, FMCItemMeshes& Out)
{
	const FString& T = Ctx.Type; // without "minecraft:" (MCVisualCtx.h:15)
	if (!bLookSet)
	{
		bLookSet = true;
		FString Layer;
		if (MCVehicle_Look(T, Texture, Layer)) // MCVehiclePose.cpp:104-122; false for tnt and falling_block, which need no texture
		{
			if (T.EndsWith(TEXT("minecart"))) Model = mcm::MakeModel("MinecartModel", TCHAR_TO_UTF8(*Layer)); // AbstractMinecartRenderer.java:67 submitModel(this.model, ...)
			else if (T.Contains(TEXT("raft"))) Model = mcm::MakeModel("RaftModel", TCHAR_TO_UTF8(*Layer));      // RaftRenderer.java:13
			else { Model = mcm::MakeModel("BoatModel", TCHAR_TO_UTF8(*Layer)); WaterPatch = mcm::MakeModel("BoatModel", "boat#water_patch"); } // BoatRenderer.java:21-22; chest boats use BoatRenderer too
		}
	}

	if (T == TEXT("tnt"))
	{
		// TntRenderer.extractRenderState :58-62 and submit :22-40; the pose stack is MCTnt_Pose (MCVehiclePose.cpp:90-102).
		const float FuseRemaining = (float)Fuse - Ctx.Partial + 1.0f; // :60 getFuse() - partialTicks + 1
		uint32 TntState = 0;
		if (const FMCMetaValue* B = Ctx.R->Metadata.Find(MCKey::PrimedTnt::DATA_BLOCK_STATE_ID)) TntState = B->IntVal; // synched BLOCK_STATE key 9 (PrimedTnt.java:35)
		else TntState = MCVehicle_StateOf(TEXT("tnt"), {}); // DEFAULT_BLOCK_STATE = Blocks.TNT.defaultBlockState() (:39, :80)
		bool bWhite = false;
		FMCPose Pose;
		MCTnt_Pose(Pose, FuseRemaining, bWhite); // :23-33 translate(0, 0.5, 0), swell while fuse < 10, rotate Y -90, translate(-0.5, -0.5, 0.5), rotate Y 90
		MCBlock_Emit(TntState, Pose, Ctx.Light, Out, bWhite ? 15 : 255); // submitWhiteSolidBlock (TntMinecartRenderer.java:42-49): 15 = the world shader's code for OverlayTexture u(1.0) on the white row (OverlayTexture.java:30,44,47-49), else none
		return;
	}

	if (T == TEXT("falling_block"))
	{
		// FallingBlockRenderer.submit :28-39; the card maps the falling block's block state to R.ObjectData.
		const uint32 FbState = Ctx.R->ObjectData;
		if (Ctx.World && Ctx.World->GetState(FMath::FloorToInt32(Ctx.R->Pos.X), FMath::FloorToInt32(Ctx.R->Pos.Y), FMath::FloorToInt32(Ctx.R->Pos.Z)) == FbState) return; // shouldRender: still the block itself, or landed already
		const FMCBlockState* FbInfo = GMCBlockRegistry.GetState(FbState); // a state without a block model (air) draws nothing
		if (FbInfo && !(FbInfo->Flags & GMCBlockModels::MCOF_INVISIBLE))
		{
			FMCPose Pose;
			Pose.Translate(-0.5, 0.0, -0.5); // :34
			MCBlock_Emit(FbState, Pose, Ctx.Light, Out, 255, true); // :35 submitMovingBlock, NO_OVERLAY
		}
		return;
	}

	if (T.EndsWith(TEXT("boat")) || T.EndsWith(TEXT("raft")))
	{
		if (!Model) return;
		mcm::RenderState S; // AbstractBoatRenderer.extractRenderState :56-66
		S.yRot = Ctx.YRot;                                     // :58 getYRot(partialTicks)
		S.hurtTime = (float)Hurt - Ctx.Partial;                // :59 getHurtTime() - partialTicks
		S.hurtDir = HurtDir;                                   // :60
		S.damageTime = FMath::Max(Damage - Ctx.Partial, 0.0f); // :61 Math.max(getDamage() - partialTicks, 0)
		S.bubbleAngle = mcm::Mth::lerp(Ctx.Partial, BubbleAngleO, BubbleAngle); // :62 getBubbleAngle :761-763
		S.isUnderWater = IsUnderWater(Ctx); // :63
		S.rowingTimeLeft = MCBoat_RowTime(bPaddleState[0], PaddlePositions[0], Ctx.Partial);  // :64 getRowingTime(0, partialTicks), AbstractBoat.java:364-366
		S.rowingTimeRight = MCBoat_RowTime(bPaddleState[1], PaddlePositions[1], Ctx.Partial); // :65
		Model->Animate(S); // ModelFeatureRenderer.java:35; the generated BoatModel animates the paddles from the rowing times
		const FMCPose Pose = BoatPose(Ctx, S.isUnderWater);
		const FString Tex = TEXT("mob/") + Texture; // "mob/boat/oak" = Textures/mob/boat/oak.png (MCVisualCtx.h:29)
		MCVis_Part(*Model->root, Pose, Tex, false, Ctx.Light, Out); // :39 submitModel with NO_OVERLAY and tint -1; the hurt feedback is the wobble rotation only
		// BoatRenderer.submitTypeAdditions, the water mask: EmitWaterMask
		return;
	}

	if (!Model) return;
	// AbstractMinecartRenderer.extractRenderState :100-117: isNewRender per behavior — NewMinecartBehavior -> true (:105), OldMinecartBehavior -> false (:107); the flag is GMCMinecartImprovements (AbstractMinecart.java:594-596).
	const FVector RP = Ctx.At; // :139-141 state.x/y/z, the position of this frame
	FMCMinecartState MS;
	MS.bNewRender = GMCMinecartImprovements;        // :104-107 state.isNewRender; Ctx.At and the rotations are already those along the track (MCEntityActor.cpp, DrawThing)
	MS.X = RP.X; MS.Y = RP.Y; MS.Z = RP.Z;          // :78-80 state.x/y/z read by oldRender
	MS.XRot = Ctx.XRot; MS.YRot = Ctx.YRot;         // :137-138 interpolated getXRot/getYRot
	const int64 Seed = (int64)Ctx.R->Eid * 493286711; // :110 seed = getId() * 493286711L
	MS.OffsetSeed = (mcm::int64)((uint64)Seed * (uint64)Seed * 4392167121u + (uint64)Seed * 98761u); // :111 seed * seed * 4392167121L + seed * 98761L, long wrap
	MS.HurtTime = (float)Hurt - Ctx.Partial;        // :112
	MS.HurtDir = HurtDir;                           // :113
	MS.DamageTime = FMath::Max(Damage - Ctx.Partial, 0.0f); // :114 Math.max(getDamage() - partialTicks, 0)
	const int32 DefOffset = T == TEXT("chest_minecart") ? 8 : T == TEXT("hopper_minecart") ? 1 : 6; // MinecartChest.java:50-52, MinecartHopper.java:38-40, AbstractMinecart.java:582-584
	MS.DisplayOffset = Ctx.Int(MCKey::AbstractMinecart::DATA_ID_DISPLAY_OFFSET, DefOffset); // :115 getDisplayOffset :578-580
	if (!MS.bNewRender && MCRail_GetPos(Ctx.World, RP.X, RP.Y, RP.Z, MS.PosOnRail)) // oldExtractState :132-153, every frame: with the place of the last tick the cart would jump 20 times a second
	{
		MS.bHasRail = true; mcm::Vec3 P0 = MS.PosOnRail, P1 = MS.PosOnRail; // requireNonNullElse(p0, pos) :147-148
		MCRail_GetPosOffs(Ctx.World, RP.X, RP.Y, RP.Z, 0.3f, P0); MCRail_GetPosOffs(Ctx.World, RP.X, RP.Y, RP.Z, -0.3f, P1); MS.FrontPos = P0; MS.BackPos = P1; // getPosOffs(..., HALF_LENGTH = 0.3F) :145-146
	}
	if (T == TEXT("tnt_minecart")) MS.Fuse = CartFuse > -1 ? (float)CartFuse - Ctx.Partial + 1.0f : -1.0f; // TntMinecartRenderer.java:56-59
	// getDisplayBlockState: the custom block (key 11, 0 = none) before the type's own
	const int32 Fuel = Ctx.Int(MCKey::MinecartFurnace::DATA_ID_FUEL, 0); // MinecartFurnace.java:26,46 default false
	if (!bDisplayResolved || (T == TEXT("furnace_minecart") && LastFuel != Fuel))
	{
		bDisplayResolved = true; LastFuel = Fuel;
		if (T == TEXT("chest_minecart")) DisplayBlock = MCVehicle_StateOf(TEXT("chest"), { { TEXT("facing"), TEXT("north") } }); // MinecartChest.java:45-47
		else if (T == TEXT("command_block_minecart")) DisplayBlock = MCVehicle_StateOf(TEXT("command_block"), { { TEXT("facing"), TEXT("north") }, { TEXT("conditional"), TEXT("false") } });               // MinecartCommandBlock.java:72-74
		else if (T == TEXT("furnace_minecart")) DisplayBlock = MCVehicle_StateOf(TEXT("furnace"), { { TEXT("facing"), TEXT("north") }, { TEXT("lit"), Fuel ? TEXT("true") : TEXT("false") } }); // MinecartFurnace.java:157-159
		else if (T == TEXT("hopper_minecart")) DisplayBlock = MCVehicle_StateOf(TEXT("hopper"), {});                             // MinecartHopper.java:33-35
		else if (T == TEXT("spawner_minecart")) DisplayBlock = MCVehicle_StateOf(TEXT("spawner"), {});                           // MinecartSpawner.java:48-50
		else if (T == TEXT("tnt_minecart")) DisplayBlock = MCVehicle_StateOf(TEXT("tnt"), {});                                   // MinecartTNT.java:43-46 Blocks.TNT.defaultBlockState()
		else DisplayBlock = MCVehicle_StateOf(TEXT("air"), {});                                                                  // AbstractMinecart.java:574-576 Blocks.AIR.defaultBlockState()
	}
	const int32 Custom = Ctx.Int(MCKey::AbstractMinecart::DATA_ID_CUSTOM_DISPLAY_BLOCK, 0); const uint32 Shown = Custom ? (uint32)Custom : DisplayBlock;
	const FMCBlockState* DM = GMCBlockRegistry.GetState(Shown);
	const bool bChest = !Custom && T == TEXT("chest_minecart"); // drawn by the chest model, not by a block model
	MS.bHasDisplayBlock = bChest || DM && !(DM->Flags & GMCBlockModels::MCOF_INVISIBLE); // :57 (&& binds first) !
	FMCPose Pose;
	MCMinecart_Pose(Pose, MS); // submit :39-68: seed jitter, oldRender, hurt rotation, display-block pose, scale(-1, -1, 1)
	MCVis_Part(*Model->root, Pose, TEXT("mob/minecart/minecart"), false, Ctx.Light, Out); // MINECART_LOCATION :24, submitModel :67 with NO_OVERLAY
	if (MS.bHasDisplayBlock)
	{
		uint8 Overlay = 255; // submitMinecartContents :156-160 submits with NO_OVERLAY
		if (T == TEXT("tnt_minecart") && MCTnt_IsLit(MS.Fuse)) Overlay = 15; // TntMinecartRenderer.java:31,43-47: white flash while lit
		if (bChest) { FMCPose B = MS.BlockPose; B.Translate(0.5, 0.5, 0.5); B.Deg(1, 180.0); MCItemModels::Emit(MCItemModels::IdOf(TEXT("chest")), EMCItemContext::None, B, Ctx.Light, Out); } // facing north; the item shows it facing south
		else MCBlock_Emit(Shown, MS.BlockPose, Ctx.Light, Out, Overlay); // :58-64 display-block transform, :62 submitMinecartContents
	}
}

bool FMCVehicleVisual::IsUnderWater(const FMCVisualCtx& Ctx) const
{
	if (!Ctx.World) return false; const FVector& P = Ctx.R->Pos; const double Top = P.Y + 0.5625, MaxY = Top + 0.001, Half = 1.375 / 2; // every boat is 1.375 x 0.5625
	for (int32 X = FMath::FloorToInt32(P.X - Half); X < FMath::CeilToInt32(P.X + Half); ++X) for (int32 Y = FMath::FloorToInt32(Top); Y < FMath::CeilToInt32(MaxY); ++Y) for (int32 Z = FMath::FloorToInt32(P.Z - Half); Z < FMath::CeilToInt32(P.Z + Half); ++Z)
	{
		const FMCPhysState& S = FMCPhysicsData::Get().State(Ctx.World->GetState(X, Y, Z)); if (S.Fluid != 1) continue;
		if (MaxY < Y + (FMCPhysicsData::Get().State(Ctx.World->GetState(X, Y + 1, Z)).Fluid == 1 ? 1.0f : S.Amount / 9.0f)) return true;
	}
	return false;
}

FMCPose FMCVehicleVisual::BoatPose(const FMCVisualCtx& Ctx, bool bUnderWater) const
{
	FMCPose P; MCBoat_Pose(P, Ctx.YRot, (float)Hurt - Ctx.Partial, HurtDir, FMath::Max(Damage - Ctx.Partial, 0.0f), bUnderWater ? 0.0f : mcm::Mth::lerp(Ctx.Partial, BubbleAngleO, BubbleAngle)); return P;
}

void FMCVehicleVisual::EmitWaterMask(const FMCVisualCtx& Ctx, FMCModelMesh& Out)
{
	if (WaterPatch && !IsUnderWater(Ctx)) MCModel_Emit(*WaterPatch->root, BoatPose(Ctx, false), FColor::White, 255, 0, Out);
	for (FVector2D& U : Out.UV) U = FVector2D(10.5 / 128.0, 1.0 - 10.5 / 64.0); // the layer has a 0 x 0 texture (no valid uv): any solid texel of the boat
}
