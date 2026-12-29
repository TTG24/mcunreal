// Boats, rafts and minecarts: AbstractBoatRenderer.submit, AbstractBoatModel.animatePaddle, AbstractMinecartRenderer.submit (new + old behaviour),
// TntMinecartRenderer.submitMinecartContents, TntRenderer.submit/getSwellAmount/isLit. FMCPose = PoseStack: every call multiplies on the right.
#include "Entity/MCVehiclePose.h"

void MCBoat_Pose(FMCPose& P, float YRot, float HurtTime, int32 HurtDir, float Damage, float BubbleAngle)
{
	P.Translate(0, 0.375, 0);                                  // AbstractBoatRenderer.java:26
	P.Deg(YP, 180.0 - YRot);                                   // :27 rotateDegrees(Axis.YP, 180 - yRot)
	if (HurtTime > 0.0f) P.Deg(XP, mcm::Mth::sin(HurtTime) * HurtTime * Damage / 10.0f * HurtDir); // :28-31 hurt > 0, all-float math
	if (BubbleAngle != 0.0f) P.RotAxis(FVector(1, 0, 1), BubbleAngle * (float)(UE_DOUBLE_PI / 180.0)); // :33-35 angle-axis (1,0,1); caller passes 0 when isUnderWater
	P.Scale(-1, -1, 1);                                        // :37
	P.Deg(YP, 90.0);                                           // :38
}

void MCBoat_Paddle(mcm::ModelPart& Paddle, int32 Side, float RowingTime)
{
	// AbstractBoatModel.animatePaddle AbstractBoatModel.java:24-30; RowingTime comes from AbstractBoat.getRowingTime (:364-366) / MCBoat_RowTime.
	Paddle.xRot = mcm::Mth::clampedLerp((mcm::Mth::sin(-RowingTime) + 1.0f) / 2.0f, (float)(-UE_DOUBLE_PI / 3), (float)(-UE_DOUBLE_PI / 12)); // :25
	Paddle.yRot = mcm::Mth::clampedLerp((mcm::Mth::sin(-RowingTime + 1.0f) + 1.0f) / 2.0f, (float)(-UE_DOUBLE_PI / 4), (float)(UE_DOUBLE_PI / 4)); // :26
	if (Side == 1) Paddle.yRot = (float)UE_DOUBLE_PI - Paddle.yRot; // :27-29 right paddle mirrors yRot
}

void MCMinecart_BlockPose(FMCPose& P, int32 DisplayOffset)
{
	P.Scale(0.75, 0.75, 0.75);                                  // AbstractMinecartRenderer.java:59, DISPLAY_BLOCK_SCALE = 0.75F :25
	P.Translate(-0.5, (float)(DisplayOffset - 8) / 16.0f, 0.5); // :60 (displayOffset - 8) / 16.0F, int numerator as in Java
	P.Deg(YP, 90.0);                                            // :61 rotateDegrees(Axis.YP, 90)
}

void MCMinecart_Pose(FMCPose& P, FMCMinecartState& S)
{
	// AbstractMinecartRenderer.submit :39-49: pushPose (caller) then the offsetSeed jitter.
	const float OX = (((float)(S.OffsetSeed >> 16 & 7) + 0.5f) / 8.0f - 0.5f) * 0.004f; // :41
	const float OY = (((float)(S.OffsetSeed >> 20 & 7) + 0.5f) / 8.0f - 0.5f) * 0.004f; // :42
	const float OZ = (((float)(S.OffsetSeed >> 24 & 7) + 0.5f) / 8.0f - 0.5f) * 0.004f; // :43
	P.Translate(OX, OY, OZ);                                    // :44
	if (S.bNewRender)                                           // :45-49, NewMinecartBehavior
	{
		P.Deg(YP, S.YRot);                                      // newRender :72
		P.Deg(ZP, -S.XRot);                                     // :73
		P.Translate(0, 0.375, 0);                               // :74
	}
	else                                                        // oldRender :77-98, OldMinecartBehavior
	{
		float XRot = S.XRot, Rotation = S.YRot;                 // :81-82
		if (S.bHasRail)                                         // :83 posOnRail/frontPos/backPos all non-null
		{
			P.Translate(S.PosOnRail.x - S.X, (S.FrontPos.y + S.BackPos.y) / 2.0 - S.Y, S.PosOnRail.z - S.Z); // :86
			const mcm::Vec3 Dir = mcm::Vec3(S.BackPos.x - S.FrontPos.x, S.BackPos.y - S.FrontPos.y, S.BackPos.z - S.FrontPos.z); // :87 backPos.add(-frontPos)
			if (Dir.x * Dir.x + Dir.y * Dir.y + Dir.z * Dir.z != 0.0) // :88 direction.length() != 0
			{
				const mcm::Vec3 N = Dir.normalize();            // :89
				Rotation = (float)(std::atan2(N.z, N.x) * 180.0 / UE_DOUBLE_PI); // :90
				XRot = (float)(std::atan(N.y) * 73.0);          // :91 atan (not atan2) times 73.0, as in Java
			}
		}
		P.Translate(0, 0.375, 0);                               // :95
		P.Deg(YP, 180.0 - Rotation);                            // :96
		P.Deg(ZP, -XRot);                                       // :97
	}
	if (S.HurtTime > 0.0f) P.Deg(XP, mcm::Mth::sin(S.HurtTime) * S.HurtTime * S.DamageTime / 10.0f * S.HurtDir); // :51-54 same hurt rotation as the boat
	if (S.bHasDisplayBlock)                                      // :56-64 displayBlockModel not empty
	{
		S.BlockPose = P;                                         // :58 pushPose; contents go out on BlockPose, then :63 popPose
		MCMinecart_BlockPose(S.BlockPose, S.DisplayOffset);      // :59-61
		if (S.Fuse > -1.0f && S.Fuse < 10.0f)                    // TntMinecartRenderer.java:23-29 swell of a primed TNT cart's block
		{
			const float Swell = MCTnt_Swell(S.Fuse);             // :25 getSwellAmount(fuse)
			S.BlockPose.Translate(-Swell * 0.5, 0.0, -Swell * 0.5); // :26
			const float Scale = 1.0f + Swell;                    // :27
			S.BlockPose.Scale(Scale, Scale, Scale);              // :28
		}
	}
	P.Scale(-1, -1, 1);                                          // :66 before submitting the minecart model itself
}

float MCTnt_Swell(float Fuse)
{
	float G = 1.0f - Fuse / 10.0f;                               // TntRenderer.getSwellAmount TntRenderer.java:43
	G = FMath::Clamp(G, 0.0f, 1.0f);                             // :44 Math.clamp(g, 0, 1)
	G *= G; G *= G;                                              // :45-46
	return G * 0.3f;                                             // :47
}

bool MCTnt_IsLit(float Fuse)
{
	return Fuse >= 0.0f && (int32)(Fuse / 5.0f) % 2 == 0;        // TntRenderer.isLit :50-52, fuse < 0 false, (int)(fuse / 5) % 2 == 0
}

void MCTnt_Pose(FMCPose& P, float FuseRemaining, bool& bWhite)
{
	P.Translate(0, 0.5, 0);                                      // TntRenderer.submit :24
	if (FuseRemaining < 10.0f)                                   // :26-29 swell while the fuse is short
	{
		const float Scale = 1.0f + MCTnt_Swell(FuseRemaining);   // :27
		P.Scale(Scale, Scale, Scale);                            // :28
	}
	P.Deg(YP, -90.0);                                            // :31
	P.Translate(-0.5, -0.5, 0.5);                                // :32
	P.Deg(YP, 90.0);                                             // :33
	bWhite = MCTnt_IsLit(FuseRemaining);                         // :35 isLit(fuse) picks the white overlay (TntMinecartRenderer.java:43-47)
}

bool MCVehicle_Look(const FString& Type, FString& Texture, FString& ModelLayer)
{
	// Boats/rafts: texture = "textures/entity/" + ModelLayers path + ".png" (BoatRenderer.java:20, RaftRenderer.java:12), stored under Textures/mob;
	// layer = "<path>#main" (ModelLayers.java:12-238 register(path), default layer "main" :310-312, key format DumpEntities.java:45).
	// BoatRenderer additionally submits the water patch layer "boat#water_patch" (ModelLayers.java:38, BoatRenderer.java:21) with the same boat
	// texture when !isUnderWater (BoatRenderer.java:34-36); rafts have no water patch.
	static const TArray<FString> Woods = { TEXT("acacia"), TEXT("birch"), TEXT("cherry"), TEXT("dark_oak"), TEXT("jungle"), TEXT("mangrove"), TEXT("oak"), TEXT("pale_oak"), TEXT("poplar"), TEXT("spruce") };
	for (const FString& W : Woods)
	{
		if (Type == W + TEXT("_boat")) { Texture = TEXT("boat/") + W; ModelLayer = Texture + TEXT("#main"); return true; }              // e.g. ModelLayers.java:169 OAK_BOAT
		if (Type == W + TEXT("_chest_boat")) { Texture = TEXT("chest_boat/") + W; ModelLayer = Texture + TEXT("#main"); return true; }    // e.g. ModelLayers.java:170 OAK_CHEST_BOAT
	}
	if (Type == TEXT("bamboo_raft")) { Texture = TEXT("boat/bamboo"); ModelLayer = Texture + TEXT("#main"); return true; }               // ModelLayers.java:25 BAMBOO_RAFT = register("boat/bamboo")
	if (Type == TEXT("bamboo_chest_raft")) { Texture = TEXT("chest_boat/bamboo"); ModelLayer = Texture + TEXT("#main"); return true; }    // ModelLayers.java:24 BAMBOO_CHEST_RAFT
	// Minecarts: every type submits the one minecart texture (AbstractMinecartRenderer.java:24) and its own layer (ModelLayers.java:58-252).
	static const TArray<FString> Carts = { TEXT("minecart"), TEXT("chest_minecart"), TEXT("command_block_minecart"), TEXT("furnace_minecart"), TEXT("hopper_minecart"), TEXT("spawner_minecart"), TEXT("tnt_minecart") };
	if (Carts.Contains(Type)) { Texture = TEXT("minecart/minecart"); ModelLayer = Type + TEXT("#main"); return true; }
	return false;
}