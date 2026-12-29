// MCGear_MobLayers: ports of the card-listed layers in c264/net/minecraft/client/renderer/entity/layers/,
// dispatched by entity type in each renderer's addLayer order. ER = c264/net/minecraft/client.
#include "Entity/MCMobLayers.h"
#include "MCUltra.h"
#include "World/MCPackItems.h"

#include "Render/MCWeather.h" // FMCWeaRandom: the exact LegacyRandomSource
#include "Entity/MCArmorLooks.h"
#include "Entity/MCEntityKeys.generated.h"
#include "World/MCBlockRegistry.h"

namespace
{
	// ModelPart.translateAndRotate, same as Gear_Part (MCHumanoidGear.cpp:13-20; HumanoidModel.java:465-468).
	void ML_Part(FMCPose& P, const mcm::ModelPart& Q)
	{
		P.Translate(Q.x / 16.0, Q.y / 16.0, Q.z / 16.0);
		if (Q.zRot != 0) P.Rot(ZP, Q.zRot);
		if (Q.yRot != 0) P.Rot(YP, Q.yRot);
		if (Q.xRot != 0) P.Rot(XP, Q.xRot);
		if (Q.xScale != 1 || Q.yScale != 1 || Q.zScale != 1) P.Scale(Q.xScale, Q.yScale, Q.zScale);
	}

	// Synced entity-data integer, same as MCGInt (MCAnimalGear.cpp:14-18).
	int32 ML_GInt(const FMCEntityRecord& R, int32 Key, int32 Def)
	{
		const FMCMetaValue* V = R.Metadata.Find(Key);
		return V ? V->IntVal : Def;
	}

	// defaultBlockState by name, cached. The dump lists states in registry order, where booleans start at true, axis at x and
	// half/type at top; the defaults (Block.registerDefaultState) are false, y and bottom. 0 = air / not a block item.
	uint32 ML_BlockOf(const FString& Name)
	{
		if (Name.IsEmpty() || !GMCBlockRegistry.States.Num()) return 0;
		static TMap<FString, uint32> Known; if (const uint32* K = Known.Find(Name)) return *K;
		uint32 Best = 0; int32 BestScore = -1;
		for (int32 Id = 0; Id < GMCBlockRegistry.States.Num(); ++Id)
		{
			const FMCBlockState& S = GMCBlockRegistry.States[Id]; if (S.Name != Name) continue;
			int32 Score = 0;
			for (const auto& Q : S.Props) if (Q.Value == TEXT("false") || (Q.Key == TEXT("axis") && Q.Value == TEXT("y")) || Q.Value == TEXT("bottom") || Q.Value == TEXT("lower")) ++Score;
			if (Score > BestScore) { BestScore = Score; Best = (uint32)Id; }
		}
		return Known.Add(Name, Best);
	}

	// LivingEntityEmissiveLayer.java:37-49: gate (!isInvisible || alwaysVisible) (:40), skip when !(alpha > 1e-5) (:42),
	// ARGB.white(alpha) tint (:43), submitModel with the baked layer texture. Card: emissive layers use light (240, 240).
	void ML_Emissive(const FMCGearCtx& C, mcm::Model* M, const FString& Tex, float Alpha, bool bAlwaysVisible, bool bTranslucent, FMCItemMeshes& Out, double Lift = 0.0015)
	{
		if (!M) return;
		if (C.S.isInvisible && !bAlwaysVisible) return; // :40
		if (!(Alpha > 1.0E-5f)) return; // :42 !(alpha <= 1.0E-5F)
		M->setupAnim(C.S); // a C.Model extra needs posing (precedent MCHumanoidGear.cpp:84)
		// ARGB.white(alpha): alpha byte = Mth.floor(alpha * 255.0F) (ARGB.java:292-294, 341-343), RGB white.
		const uint8 A = (uint8)FMath::Clamp(FMath::FloorToInt(Alpha * 255.0f), 0, 255);
		if (A < 255) { MCVis_Part(*M->root, C.Pose, Tex + TEXT("|a"), false, FVector2D(240, 240), Out, FColor::White, A, Lift); return; } // "|a": vertex alpha is opacity
		MCVis_Part(*M->root, C.Pose, Tex, bTranslucent, FVector2D(240, 240), Out, FColor::White, C.Overlay, Lift);
	}

	// RenderLayer.renderColoredCutoutModel (:36-58): entityCutout texture, overlayCoords, ARGB color int (-1 = white).
	// coloredCutoutModelCopyLayerRender gates on !isInvisible (:31); callers add their own gates.
	void ML_Cutout(const FMCGearCtx& C, mcm::Model* M, const FString& Tex, int32 Color, FMCItemMeshes& Out)
	{
		if (!M || C.S.isInvisible) return; // :31
		const FColor Tint((Color >> 16) & 0xFF, (Color >> 8) & 0xFF, Color & 0xFF, (Color >> 24) & 0xFF);
		MCVis_Part(*M->root, C.Pose, Tex, false, C.Light, Out, Tint, C.Overlay, 0.0015); // the layer shares the body's faces
	}

	// pose.rotate(Quaternionf) (EnderDragonRenderer.java:108): right-multiply the pose's rotation columns by the quaternion matrix.
	void ML_RotQuat(FMCPose& P, const mcm::Quat& Q)
	{
		const double W = Q.W, X = Q.X, Y = Q.Y, Z = Q.Z;
		const double R[3][3] = {
			{ 1 - 2 * (Y * Y + Z * Z), 2 * (X * Y - W * Z), 2 * (X * Z + W * Y) },
			{ 2 * (X * Y + W * Z), 1 - 2 * (X * X + Z * Z), 2 * (Y * Z - W * X) },
			{ 2 * (X * Z - W * Y), 2 * (Y * Z + W * X), 1 - 2 * (X * X + Y * Y) } };
		for (int32 I = 0; I < 3; ++I) // new column j = old basis * Q column j: M'[i][j] = sum_k M[i][k] * R[k][j]
		{
			const double M0 = P.M[I][0], M1 = P.M[I][1], M2 = P.M[I][2];
			P.M[I][0] = M0 * R[0][0] + M1 * R[1][0] + M2 * R[2][0];
			P.M[I][1] = M0 * R[0][1] + M1 * R[1][1] + M2 * R[2][1];
			P.M[I][2] = M0 * R[0][2] + M1 * R[1][2] + M2 * R[2][2];
		}
	}
}

void MCGear_MobLayers(const FMCGearCtx& C, const FMCEntityRecord& R, FMCItemMeshes& Out)
{
	const FString& T = C.Type;
	if (T == TEXT("enderman"))
	{
		// CarriedBlockLayer.java:25-37 (added by EndermanRenderer.java:26).
		if (ML_GInt(R, MCKey::Enderman::DATA_CARRY_STATE, 0) != 0) // :25 !carriedBlock.isEmpty()
		{
			FMCPose PE = C.Pose; // :27 pushPose
			const uint32 CarryState = ML_GInt(R, MCKey::Enderman::DATA_CARRY_STATE, 0); // carried block state (EndermanRenderer.java:51-56)
			PE.Translate(0, 0.6875, -0.75); // :28
			PE.Deg(XP, 20); // :29
			PE.Deg(YP, 45); // :30
			PE.Translate(0.25, 0.1875, 0.25); // :31
			PE.Scale(-0.5, -0.5, 0.5); // :32-33
			PE.Deg(YP, 90); // :34
			MCBlock_Emit(CarryState, PE, C.Light, Out, 255); // :35 NO_OVERLAY -> the project's folded overlay byte
		}
	}
	else if (T == TEXT("iron_golem"))
	{
		// IronGolemRenderer.java:24-25: crackiness layer, then flower layer.
		if (!C.S.isInvisible && C.S.crackiness != 0) // IronGolemCrackinessLayer.java:35-37; Crackiness.Level.NONE = 0
		{
			// Textures :14-21: LOW/MEDIUM/HIGH = crackiness ordinal 1/2/3.
			static const TCHAR* GolemCrackTex[] = { TEXT("mob/iron_golem/iron_golem_crackiness_low"), TEXT("mob/iron_golem/iron_golem_crackiness_medium"), TEXT("mob/iron_golem/iron_golem_crackiness_high") };
			const int32 GolemLevel = FMath::Clamp(C.S.crackiness, 1, 3);
			ML_Cutout(C, C.Body, GolemCrackTex[GolemLevel - 1], -1, Out); // :39 parentModel, color -1 = white
		}
		if (C.S.offerFlowerTick > 0) // IronGolemFlowerLayer.java:25; flowerBlock = POPPY.defaultBlockState when offerFlowerTick > 0 (IronGolemRenderer.java:40-44)
		{
			FMCPose PG = C.Pose; // :26 pushPose
			mcm::ModelPart* GolemArm = C.Body->root->getChild("right_arm"); // :27 getFlowerHoldingArm = rightArm (IronGolemModel.java:87-89)
			ML_Part(PG, *GolemArm); // :28
			PG.Translate(-1.1875, 1.0625, -0.9375); // :29
			PG.Translate(0.5, 0.5, 0.5); // :30
			PG.Scale(0.5, 0.5, 0.5); // :31-32
			PG.Deg(XP, -90); // :33
			PG.Translate(-0.5, -0.5, -0.5); // :34
			MCBlock_Emit(ML_BlockOf(TEXT("poppy")), PG, C.Light, Out, 255); // :35 flowerBlock.submit
		}
	}
	else if (T == TEXT("snow_golem"))
	{
		// SnowGolemHeadLayer.java:24-38 (SnowGolemRenderer.java:21). headBlock empty = no pumpkin; wire key 16 is only the
		// gate (SnowGolemRenderer.java:32-39: CARVED_PUMPKIN.defaultBlockState when hasPumpkin). Java's second gate
		// (!isInvisible || appearsGlowing()) (:25): appearsGlowing is false in the project, and the submitOnlyOutline
		// branch (:34-35) has no project counterpart.
		if ((ML_GInt(R, MCKey::SnowGolem::DATA_PUMPKIN_ID, 16) & 16) != 0 && /* SnowGolem.java:70 default 16, not sent while unchanged */ !C.S.isInvisible)
		{
			FMCPose PS = C.Pose; // :26 pushPose
			mcm::ModelPart* SnowHead = C.Body->root->getChild("head"); // :27 getHead().translateAndRotate (SnowGolemModel.java:23)
			ML_Part(PS, *SnowHead);
			PS.Translate(0, -0.34375, 0); // :29
			PS.Deg(YP, 180); // :30
			PS.Scale(0.625, -0.625, -0.625); // :31
			PS.Translate(-0.5, -0.5, -0.5); // :33 (overlayCoords :32 -> the project's C.Overlay)
			MCBlock_Emit(ML_BlockOf(TEXT("carved_pumpkin")), PS, C.Light, Out, C.Overlay); // :37 headBlock.submit
		}
	}
	else if (T == TEXT("mooshroom"))
	{
		// MushroomCowMushroomLayer.java:25-58 (MushroomCowRenderer.java:42). mushroomModel is never empty
		// (MushroomCowRenderer.java:55-56: the variant's block state), and appearsGlowingWithInvisibility (:26-27) is
		// false in the project, so the gates reduce to !isBaby && !isInvisible. Wire variant 0 = red, 1 = brown
		// (MushroomCow.java:278-282; MCMobStateA.cpp:106).
		if (!C.S.isBaby && !C.S.isInvisible)
		{
			const uint32 MushroomState = ML_BlockOf(C.S.variant == 0 ? TEXT("red_mushroom") : TEXT("brown_mushroom"));
			FMCPose PM1 = C.Pose; // :29 pushPose, draw 1 (:30-37)
			PM1.Translate(0.2, -0.35, 0.5); // :30
			PM1.Deg(YP, -48); // :31
			PM1.Scale(-1, -1, 1); // :32
			PM1.Translate(-0.5, -0.5, -0.5); // :33
			MCBlock_Emit(MushroomState, PM1, C.Light, Out, C.Overlay); // :34-36 -> :75 mushroomModel.submit
			FMCPose PM2 = C.Pose; // :38 pushPose, draw 2 (:39-48)
			PM2.Translate(0.2, -0.35, 0.5); // :39
			PM2.Deg(YP, 42); // :40
			PM2.Translate(0.1, 0, -0.6); // :41
			PM2.Deg(YP, -48); // :42
			PM2.Scale(-1, -1, 1); // :43
			PM2.Translate(-0.5, -0.5, -0.5); // :44
			MCBlock_Emit(MushroomState, PM2, C.Light, Out, C.Overlay); // :45-47
			FMCPose PM3 = C.Pose; // :49 pushPose, draw 3 (:50-58)
			mcm::ModelPart* MushHead = C.Body->root->getChild("head"); // :50 getHead().translateAndRotate (CowModel.java:28, 55)
			ML_Part(PM3, *MushHead);
			PM3.Translate(0, -0.7, -0.2); // :51
			PM3.Deg(YP, -78); // :52
			PM3.Scale(-1, -1, 1); // :53
			PM3.Translate(-0.5, -0.5, -0.5); // :54
			MCBlock_Emit(MushroomState, PM3, C.Light, Out, C.Overlay); // :55-57
		}
	}
	else if (T == TEXT("copper_golem"))
	{
		// CopperGolemRenderer.java:31-43: eyes emissive layer (:31-40), then BlockDecorationLayer antenna (:42);
		// ItemInHandLayer (:41) and CustomHeadLayer (:43) are not part of this card.
		static const TCHAR* CGEyeTex[] = { TEXT("mob/copper_golem/copper_golem_eyes"), TEXT("mob/copper_golem/copper_golem_eyes_exposed"), TEXT("mob/copper_golem/copper_golem_eyes_weathered"), TEXT("mob/copper_golem/copper_golem_eyes_oxidized") };
		ML_Emissive(C, C.Model("CopperGolemModel", "copper_golem#main"), CGEyeTex[FMath::Clamp(C.S.weathering, 0, 3)], 1.0f, false, false, Out); // :32-39 alpha 1.0F, RenderTypes::eyes opaque; CopperGolemOxidationLevels.java:9-40
		// Antenna: Equip[7] (CopperGolemRenderer.java:68-75; MCMobStateD.cpp:175-185). A BlockItem resolves to a block
		// state; the project has no BLOCK_STATE component data, so the state is the block's default (ML_BlockOf).
		const FMCEquipItem& CGAntennaItem = C.Equip[7];
		if (!CGAntennaItem.IsEmpty()) // :69 instanceof BlockItem -> the item name resolves in the block registry
		{
			const uint32 CGAntennaState = ML_BlockOf(MCItemModels::NameOf(CGAntennaItem.ItemId));
			if (CGAntennaState != 0) // BlockDecorationLayer.java:34 !blockModel.isEmpty()
			{
				FMCPose CGAntennaPose = C.Pose; // :35 pushPose
				// :36 transform = applyBlockOnAntennaTransform (CopperGolemModel.java:296-301).
				ML_Part(CGAntennaPose, *C.Body->root); // :297
				ML_Part(CGAntennaPose, *C.Body->root->getChild("body")); // :298 (CopperGolemModel.java:42)
				ML_Part(CGAntennaPose, *C.Body->root->getChild("body")->getChild("head")); // :299 (CopperGolemModel.java:43)
				CGAntennaPose.Translate(0, -1.75, 0); // :300
				// :37 mulPose(UNIT_CUBE_BOTTOM_CENTER_TO_ANTENNA_CENTER :17-19) = T(0, 0.5, 0) * Rz180 * T(-0.5, -0.5, -0.5).
				CGAntennaPose.Translate(0, 0.5, 0);
				CGAntennaPose.Deg(ZP, 180);
				CGAntennaPose.Translate(-0.5, -0.5, -0.5);
				MCBlock_Emit(CGAntennaState, CGAntennaPose, C.Light, Out, 255); // :38 NO_OVERLAY -> the project's C.Overlay
			}
		}
	}
	else if (T == TEXT("warden"))
	{
		// WardenRenderer.java:25-59: five LivingEntityEmissiveLayers, all entityTranslucentEmissive, alwaysVisible false.
		const float WSpots1Alpha = mcm::Math::max(0.0f, mcm::Mth::cos(C.S.ageInTicks * 0.045f) * 0.25f); // :34
		const float WSpots2Alpha = mcm::Math::max(0.0f, mcm::Mth::cos(C.S.ageInTicks * 0.045f + (float)UE_DOUBLE_PI) * 0.25f); // :44
		ML_Emissive(C, C.Model("WardenModel", "warden#bioluminescent"), TEXT("mob/warden/warden_bioluminescent_layer"), 1.0f, false, true, Out); // :25-29, texture :14
		ML_Emissive(C, C.Model("WardenModel", "warden#pulsating_spots"), TEXT("mob/warden/warden_pulsating_spots_1"), WSpots1Alpha, false, true, Out, 0.003); // :30-39, texture :16
		ML_Emissive(C, C.Model("WardenModel", "warden#pulsating_spots"), TEXT("mob/warden/warden_pulsating_spots_2"), WSpots2Alpha, false, true, Out, 0.0045); // :40-49, texture :17
		ML_Emissive(C, C.Model("WardenModel", "warden#tendrils"), TEXT("mob/warden/warden"), C.S.tendrilAnimation, false, true, Out, 0.006); // :50-54, texture :13
		ML_Emissive(C, C.Model("WardenModel", "warden#heart"), TEXT("mob/warden/warden_heart"), C.S.heartAnimation, false, true, Out, 0.0075); // :55-59, texture :15
	}
	else if (T == TEXT("creaking"))
	{
		// CreakingRenderer.java:17-26: eyes LivingEntityEmissiveLayer, alpha = eyesGlowing ? 1 : 0 (:21, MCMobStateG.cpp:177-178),
		// RenderTypes::eyes opaque (:23), alwaysVisible true (:24).
		ML_Emissive(C, C.Model("CreakingModel", "creaking#eyes"), TEXT("mob/creaking/creaking_eyes"), C.S.eyesGlowing ? 1.0f : 0.0f, true, false, Out);
	}
	else if (T == TEXT("player") || T == TEXT("mannequin"))
	{
		// AvatarRenderer.java:56-57: Deadmau5EarsLayer, then CapeLayer. There is no MannequinRenderer; the project
		// treats player/mannequin identically (MCHumanoidGear.cpp:386).
		// Deadmau5EarsLayer.java:31-35: gate showExtraEars && !isInvisible; showExtraEars is not derivable in the project
		// (MCMobStateG.cpp:209-211, deadmau5 only) so it stays false. Texture = skin.body().texturePath() (:34) -> the
		// project's wide player texture (MCHumanoidGear.cpp:165).
		if (C.S.showExtraEars && !C.S.isInvisible)
		{
			mcm::Model* EarsModel = C.Model("PlayerEarsModel", "player#ears"); // :20, ModelLayers.PLAYER_EARS
			if (EarsModel)
			{
				EarsModel->setupAnim(C.S); // ModelFeatureRenderer.java:35
				MCVis_Part(*EarsModel->root, C.Pose, C.Skin ? C.Skin->Body : FString(TEXT("mob/player/wide/steve")), false, C.Light, Out, FColor::White, C.Overlay, 0.0); // :33-35 entitySolid, overlayCoords :32
			}
		}
		if (!C.S.isInvisible && C.S.showCape && C.Skin && !C.Skin->Cape.IsEmpty()) // CapeLayer.java:43-66: not over wings, moved back a little over armor
		{
			const FMCEquipItem& Chest = C.Equip[4]; const FString Asset = Chest.IsEmpty() ? FString() : MCPackItem_EquipAsset(Chest); const auto Has = [&Asset](const TCHAR* Layer) { if (Asset.IsEmpty()) return false; TArray<FMCArmorLayer> L; MCArmor_Layers(Asset, Layer, -1, L); return L.Num() > 0; };
			if (!Has(TEXT("wings"))) if (mcm::Model* Cape = C.Model("PlayerCapeModel", "player#cape")) { FMCPose P = C.Pose; if (Has(TEXT("humanoid"))) P.Translate(0.0, -0.053125, 0.06875); Cape->setupAnim(C.S); MCVis_Part(*Cape->root, P, C.Skin->Cape, false, C.Light, Out, FColor::White, 255 /* CapeLayer.java:61 NO_OVERLAY */, 0.0); }
		}
	}
	else if (T == TEXT("fox"))
	{
		// FoxHeldItemLayer.java:25-57 (FoxRenderer.java:44 adds it unconditionally; heldItem = main hand in GROUND
		// context, HoldingEntityRenderState.java:12; FoxRenderer.java:68-79).
		const FMCEquipItem& FoxItem = C.Equip[0];
		if (!FoxItem.IsEmpty()) // :26
		{
			const bool FoxSleeping = C.S.isSleeping; // :27
			const bool FoxBaby = C.S.isBaby; // :28
			FMCPose FoxPose = C.Pose; // :29 pushPose
			mcm::ModelPart* FoxHeadPart = C.Body->root->getChild("head"); // :30 getParentModel().head (FoxModel.java:20)
			FoxPose.Translate(FoxHeadPart->x / 16.0, FoxHeadPart->y / 16.0, FoxHeadPart->z / 16.0); // :30 position only, no rotation
			if (FoxBaby) FoxPose.Scale(0.75, 0.75, 0.75); // :31-34
			FoxPose.Rot(ZP, C.S.headRollAngle); // :36 rotate(Axis.ZP, headRollAngle), radians
			FoxPose.Deg(YP, C.S.yRot); // :37 body rotation degrees
			FoxPose.Deg(XP, C.S.xRot); // :38
			if (FoxBaby)
			{
				if (FoxSleeping) FoxPose.Translate(0.4, 0.26, 0.15); // :41
				else FoxPose.Translate(0.06, 0.26, -0.5); // :43
			}
			else if (FoxSleeping) FoxPose.Translate(0.46, 0.26, 0.22); // :46
			else FoxPose.Translate(0.06, 0.27, -0.5); // :48
			FoxPose.Deg(XP, 90); // :51
			if (FoxSleeping) FoxPose.Deg(ZP, 90); // :52-54
			const FMCItemTints FoxTint = MCPackItem_Tints(FoxItem); MCItemModels::Emit(FoxItem.ItemId, EMCItemContext::Ground, FoxPose, C.Light, Out, FVector::ZeroVector, 255, &FoxTint); // :56 item.submit NO_OVERLAY
		}
	}
	else if (T == TEXT("panda"))
	{
		// PandaHoldsItemLayer.java:25-37 (PandaRenderer.java:58; isScared is always false in the project, MCMobStateB.cpp:176).
		const FMCEquipItem& PandaItem = C.Equip[0]; // :25 heldItem = main hand (HoldingEntityRenderState.java:12)
		if (!PandaItem.IsEmpty() && C.S.isSitting && !C.S.isScared) // :26
		{
			float PandaZ = -0.6f; // :27
			float PandaY = 1.4f; // :28
			if (C.S.isEating) // :29
			{
				PandaZ -= 0.2f * mcm::Mth::sin(C.S.ageInTicks * 0.6f) + 0.2f; // :30
				PandaY -= 0.09f * mcm::Mth::sin(C.S.ageInTicks * 0.6f); // :31
			}
			FMCPose PandaPose = C.Pose; // :34 pushPose
			PandaPose.Translate(0.1, PandaY, PandaZ); // :35
			const FMCItemTints PandaTint = MCPackItem_Tints(PandaItem); MCItemModels::Emit(PandaItem.ItemId, EMCItemContext::Ground, PandaPose, C.Light, Out, FVector::ZeroVector, 255, &PandaTint); // :36 item.submit NO_OVERLAY
		}
	}
	else if (T == TEXT("dolphin"))
	{
		// DolphinCarryingItemLayer.java:25-38 (DolphinRenderer.java:17).
		const FMCEquipItem& DolphinItem = C.Equip[0]; // :25 heldItem = main hand (HoldingEntityRenderState.java:12)
		if (!DolphinItem.IsEmpty()) // :26
		{
			FMCPose DolphinPose = C.Pose; // :27 pushPose
			const float DolphinAngle = mcm::Mth::abs(C.S.xRot) / 60.0f; // :30 Mth.abs(state.xRot) / 60.0F
			if (C.S.xRot < 0.0f) DolphinPose.Translate(0, 1.0 - DolphinAngle * 0.5, -1.0 + DolphinAngle * 0.5); // :31-32
			else DolphinPose.Translate(0, 1.0 + DolphinAngle * 0.8, -1.0 + DolphinAngle * 0.2); // :33-34
			const FMCItemTints DolphinTint = MCPackItem_Tints(DolphinItem); MCItemModels::Emit(DolphinItem.ItemId, EMCItemContext::Ground, DolphinPose, C.Light, Out, FVector::ZeroVector, 255, &DolphinTint); // :37 item.submit NO_OVERLAY
		}
	}
	else if (T == TEXT("villager") || T == TEXT("wandering_trader"))
	{
		// CrossedArmsItemLayer.java:21-26 (VillagerRenderer.java:31, WanderingTraderRenderer.java:18); translateToArms =
		// root + arms (VillagerModel.java:94-97, arms part :27).
		const FMCEquipItem& VillagerItem = C.Equip[0]; // :21 heldItem = main hand (HoldingEntityRenderState.java:12)
		if (!VillagerItem.IsEmpty())
		{
			FMCPose VillagerPose = C.Pose; // :23 pushPose
			ML_Part(VillagerPose, *C.Body->root); // :31 -> VillagerModel.java:95
			ML_Part(VillagerPose, *C.Body->root->getChild("arms")); // :31 -> VillagerModel.java:96
			VillagerPose.Rot(XP, 0.75); // :32 rotate(Axis.XP, 0.75F), radians
			VillagerPose.Scale(1.07, 1.07, 1.07); // :33
			VillagerPose.Translate(0, 0.13, -0.34); // :34
			VillagerPose.Rot(XP, UE_DOUBLE_PI); // :35 rotate(Axis.XP, (float)Math.PI)
			const FMCItemTints VillagerTint = MCPackItem_Tints(VillagerItem); MCItemModels::Emit(VillagerItem.ItemId, EMCItemContext::Ground, VillagerPose, C.Light, Out, FVector::ZeroVector, 255, &VillagerTint); // :25 item.submit NO_OVERLAY
		}
	}
	else if (T == TEXT("witch"))
	{
		// WitchItemLayer.java:14-27 (WitchRenderer.java:18) overriding CrossedArmsItemLayer.java:21-26.
		const FMCEquipItem& WitchItem = C.Equip[0]; // heldItem = main hand (HoldingEntityRenderState.java:12)
		if (!WitchItem.IsEmpty()) // CrossedArmsItemLayer.java:22
		{
			FMCPose WitchPose = C.Pose; // CrossedArmsItemLayer.java:23 pushPose
			if (C.S.isHoldingPotion) // WitchItemLayer.java:15 (MCMobStateF.cpp:113)
			{
				ML_Part(WitchPose, *C.Body->root); // :16 root().translateAndRotate
				mcm::ModelPart* WitchHeadPart = C.Body->root->getChild("head"); // :17 translateToHead = getHead() (HeadedModel.java:13-15; WitchModel.java:27)
				ML_Part(WitchPose, *WitchHeadPart);
				mcm::ModelPart* WitchNosePart = WitchHeadPart->getChild("nose"); // :18 getNose() (WitchModel.java:28)
				ML_Part(WitchPose, *WitchNosePart);
				WitchPose.Translate(0.0625, 0.25, 0); // :19
				WitchPose.Deg(ZP, 180); // :20
				WitchPose.Deg(XP, 140); // :21
				WitchPose.Deg(ZP, 10); // :22
				WitchPose.Deg(XP, 180); // :23
			}
			else
			{
				ML_Part(WitchPose, *C.Body->root); // :25 super.applyTranslation -> WitchModel.java:87-90 translateToArms
				ML_Part(WitchPose, *C.Body->root->getChild("arms")); // WitchModel.java:31
				WitchPose.Rot(XP, 0.75); // CrossedArmsItemLayer.java:32
				WitchPose.Scale(1.07, 1.07, 1.07); // :33
				WitchPose.Translate(0, 0.13, -0.34); // :34
				WitchPose.Rot(XP, UE_DOUBLE_PI); // :35
			}
			const FMCItemTints WitchTint = MCPackItem_Tints(WitchItem); MCItemModels::Emit(WitchItem.ItemId, EMCItemContext::Ground, WitchPose, C.Light, Out, FVector::ZeroVector, 255, &WitchTint); // CrossedArmsItemLayer.java:25 item.submit NO_OVERLAY
		}
	}
	else if (T == TEXT("breeze"))
	{
		// BreezeEyesLayer.java:16-33 (BreezeRenderer.java:17): no gate, order(1), NO_OVERLAY -> C.Overlay. The breezeEyes
		// render type is entityTranslucentEmissive (RenderTypes.java:716): full light.
		mcm::Model* BreezeEyeModel = C.Model("BreezeModel", "breeze#eyes"); // :21 BREEZE_EYES layer
		if (BreezeEyeModel)
		{
			BreezeEyeModel->setupAnim(C.S); // ModelFeatureRenderer.java:35
			MCVis_Part(*BreezeEyeModel->root, C.Pose, TEXT("mob/breeze/breeze_eyes"), true, FVector2D(240, 240), Out, FColor::White, 255, 0.0015); // :16, :32
		}
	}
	else if (T == TEXT("tropical_fish"))
	{
		// TropicalFishPatternLayer.java:45-68 (TropicalFishRenderer.java:30). S.pattern = the raw packedId
		// (MCMobStateD.cpp:144-150); packedId = base.id | patternIndex << 8 (TropicalFish.java:304); an unknown id
		// resolves to KOB (:293-295). Base SMALL(0)/LARGE(1) (:267-269) picks the model (:47-51).
		const int32 FishPattern = C.S.pattern & 0xFFFF;
		bool FishLarge = false;
		const TCHAR* FishTexture = TEXT("mob/fish/tropical_a_pattern_1"); // :16, :54 KOB (small) default
		switch (FishPattern)
		{
		case 0: break; // KOB small a_1 (:54)
		case 1: FishLarge = true; FishTexture = TEXT("mob/fish/tropical_b_pattern_1"); break; // FLOPPER large (:22, :60)
		case 256: FishTexture = TEXT("mob/fish/tropical_a_pattern_2"); break; // SUNSTREAK small (:17, :55)
		case 257: FishLarge = true; FishTexture = TEXT("mob/fish/tropical_b_pattern_2"); break; // STRIPEY large (:23, :61)
		case 512: FishTexture = TEXT("mob/fish/tropical_a_pattern_3"); break; // SNOOPER small (:18, :56)
		case 513: FishLarge = true; FishTexture = TEXT("mob/fish/tropical_b_pattern_3"); break; // GLITTER large (:24, :62)
		case 768: FishTexture = TEXT("mob/fish/tropical_a_pattern_4"); break; // DASHER small (:19, :57)
		case 769: FishLarge = true; FishTexture = TEXT("mob/fish/tropical_b_pattern_4"); break; // BLOCKFISH large (:25, :63)
		case 1024: FishTexture = TEXT("mob/fish/tropical_a_pattern_5"); break; // BRINELY small (:20, :58)
		case 1025: FishLarge = true; FishTexture = TEXT("mob/fish/tropical_b_pattern_5"); break; // BETTY large (:26, :64)
		case 1280: FishTexture = TEXT("mob/fish/tropical_a_pattern_6"); break; // SPOTTY small (:21, :59)
		case 1281: FishLarge = true; FishTexture = TEXT("mob/fish/tropical_b_pattern_6"); break; // CLAYFISH large (:27, :65)
		default: break; // :66 unreachable: byId falls back to KOB (TropicalFish.java:293-295, :308-310)
		}
		mcm::Model* FishModel = C.Model(FishLarge ? "TropicalFishLargeModel" : "TropicalFishSmallModel", FishLarge ? "tropical_fish_large#pattern" : "tropical_fish_small#pattern"); // :33-34, :47-51
		if (FishModel)
		{
			FishModel->setupAnim(C.S); // ModelFeatureRenderer.java:35
			ML_Cutout(C, FishModel, FishTexture, C.S.patternColor, Out); // :68 coloredCutoutModelCopyLayerRender(model, texture, ..., state.patternColor, 1)
		}
	}
	else if (T == TEXT("sulfur_cube"))
	{
		// SulfurCubeInnerLayer.java:38-57 (SulfurCubeRenderer.java:43). wornHeadType != null when the body armor item
		// is a skull block (SulfurCubeRenderer.java:80-83) -> the whole layer is skipped; the seven skull items are the
		// FGearSkull table (MCHumanoidGear.cpp:158-166). containedBlock = the body armor item (Equip[6], :79) resolved
		// to its defaultBlockState (:85-87; the project has no BLOCK_STATE component data).
		const FString SulfurContainedName = C.Equip[6].IsEmpty() ? FString() : MCItemModels::NameOf(C.Equip[6].ItemId);
		static const TCHAR* SulfurSkulls[] = { TEXT("skeleton_skull"), TEXT("wither_skeleton_skull"), TEXT("zombie_head"), TEXT("creeper_head"), TEXT("dragon_head"), TEXT("piglin_head"), TEXT("player_head") };
		bool SulfurSkull = false;
		for (const TCHAR* SulfurSkullName : SulfurSkulls)
			if (SulfurContainedName == SulfurSkullName) SulfurSkull = true;
		if (SulfurSkull) MCGear_CustomHead(C, Out); // SulfurCubeRenderer.java:44, the second layer
		if (!SulfurSkull) // :38 wornHeadType == null
		{
			// :39-41 overlayCoords: a lit fuse flashes with OverlayTexture.pack(u(1.0F), 10) = 15 (same as
			// MCVehicleVisual.cpp:186); TntRenderer.isLit (TntRenderer.java:50-52): fuse < 0 ? false : (int)(fuse / 5.0F) % 2 == 0,
			// float divide + int truncation.
			const uint8 SulfurOverlay = (C.S.fuseRemainingTicks > 0.0f && (int32)(C.S.fuseRemainingTicks / 5.0f) % 2 == 0) ? 15 : C.Overlay;
			const uint32 SulfurBlockState = ML_BlockOf(SulfurContainedName); // :42 containedBlock non-empty = a real block state
			if (SulfurBlockState != 0)
			{
				FMCPose SulfurPose = C.Pose; // :43 pushPose
				SulfurPose.Deg(XP, 180); // :44
				if (C.S.isBaby) SulfurPose.Scale(0.5, 0.5, 0.5); // :45-47
				SulfurPose.Translate(-0.5, -0.518, -0.5); // :49
				MCBlock_Emit(SulfurBlockState, SulfurPose, C.Light, Out, SulfurOverlay); // :50 (state.lightCoords == C.Light)
			}
			else if (!C.S.isInvisible) // :52
			{
				const TCHAR* SulfurTexture = C.S.isBaby ? TEXT("mob/sulfur_cube/sulfur_cube_inner_small") : TEXT("mob/sulfur_cube/sulfur_cube_inner"); // :19-20, :53
				mcm::Model* SulfurInnerModel = C.Model("SulfurCubeModel", C.S.isBaby ? "sulfur_cube_small#inner" : "sulfur_cube#inner"); // :21-27, :54 both are SulfurCubeModel
				if (SulfurInnerModel)
				{
					SulfurInnerModel->setupAnim(C.S); // ModelFeatureRenderer.java:35
					MCVis_Part(*SulfurInnerModel->root, C.Pose, SulfurTexture, true, C.Light, Out, FColor::White, SulfurOverlay, 0.0); // :55-56 entityTranslucent, order(-1), color -1 white
				}
			}
		}
	}
	else if (T == TEXT("ender_dragon"))
	{
		// EnderDragonRenderer.java:67-80: while dying, the death rays (submitRays :85-126) on a pose pushed and translated
		// (:69-70), then the healing beams to the nearest end crystal (:76-80, submitCrystalBeams :128-189) on the popped
		// dispatcher pose. C.Pose already carries the :51-55 body transforms (MCBody_Pose.cpp).
		if (C.S.deathTime > 0.0f)
		{
			const float DragonDT = C.S.deathTime / 200.0F; // :68 state.deathTime / 200.0F
			const float DragonOver = mcm::Math::min(DragonDT > 0.8F ? (DragonDT - 0.8F) / 0.2F : 0.0F, 1.0F); // :90
			const int32 DragonInnerJ = FMath::Clamp((int32)((1.0F - DragonOver) * 255.0F), 0, 255); // :91 ARGB.colorFromFloat(1 - overDrive, 1, 1, 1), ARGB.java:44-46
			const FColor DragonInner(255, 255, 255, (uint8)(DragonInnerJ * (MCUltra_On() ? 0.16f : 1.0f))); // outerColor 16711935 = 0x00FF00FF: magenta with alpha 0, the rays fade out (:92, :115-122); the FColor constructor takes (R,G,B,A)
			FMCModelMesh& DragonM = Out.FindOrAdd(TEXT("misc/white|g")); // additive (RenderTypes.java:511-515 additiveVisualEffect); RenderTypes.dragonRays() (:71): untextured vertex colours, vertex alpha = opacity (MCItemModels.h:12)
			FMCPose DragonPR = C.Pose; // :69 pushPose on the body stack
			DragonPR.Translate(0, -1, -2); // :70
			FMCWeaRandom DragonRand; DragonRand.SetSeed(432); // :93 RandomSource.createThreadLocalInstance(432L), re-seeded 432 on every submit
			const int32 DragonRays = mcm::Mth::floor((DragonDT + DragonDT * DragonDT) / 2.0F * 60.0F); // :99
			const float DragonHalf = (float)(FMath::Sqrt(3.0) / 2.0); // :36 HALF_SQRT_3
			const float DragonTurn = (float)(UE_DOUBLE_PI * 2.0); // :102 nextFloat() * (float)(Math.PI * 2)
			for (int32 DragonI = 0; DragonI < DragonRays; ++DragonI)
			{
				const float DragonA1 = DragonRand.NextFloat() * DragonTurn, DragonA2 = DragonRand.NextFloat() * DragonTurn, DragonA3 = DragonRand.NextFloat() * DragonTurn; // :102 rotationXYZ(x, y, z)
				const float DragonB1 = DragonRand.NextFloat() * DragonTurn, DragonB2 = DragonRand.NextFloat() * DragonTurn; // :104-105 rotateXYZ(x, y)
				const float DragonB3 = DragonRand.NextFloat() * DragonTurn + DragonDT * (float)(UE_DOUBLE_PI / 2.0); // :106 nextFloat() * 2PI + deathTime * (Math.PI / 2); 7 draws per ray in this order
				mcm::Quat DragonQ = mcm::Quat::Axis(DragonA1, 1, 0, 0) * mcm::Quat::Axis(DragonA2, 0, 1, 0) * mcm::Quat::Axis(DragonA3, 0, 0, 1); // :102 joml rotationXYZ(a,b,c) = Rx(a) * Ry(b) * Rz(c)
				DragonQ = DragonQ * (mcm::Quat::Axis(DragonB1, 1, 0, 0) * mcm::Quat::Axis(DragonB2, 0, 1, 0) * mcm::Quat::Axis(DragonB3, 0, 0, 1)); // :103-107 rotateXYZ right-multiplies
				ML_RotQuat(DragonPR, DragonQ); // :108
				const float DragonLen = DragonRand.NextFloat() * 20.0F + 5.0F + DragonOver * 10.0F; // :109
				const float DragonWid = DragonRand.NextFloat() * 2.0F + 1.0F + DragonOver * 2.0F; // :110
				const FVector DragonO = DragonPR.Point(0, 0, 0); // :94 origin
				const FVector DragonL = DragonPR.Point(-DragonHalf * DragonWid, DragonLen, -0.5F * DragonWid); // :111 outerLeft
				const FVector DragonR = DragonPR.Point(DragonHalf * DragonWid, DragonLen, -0.5F * DragonWid); // :112 outerRight
				const FVector DragonB = DragonPR.Point(0, DragonLen, DragonWid); // :113 outerBottom
				const FVector DragonTri[3][3] = { { DragonO, DragonL, DragonR }, { DragonO, DragonR, DragonB }, { DragonO, DragonB, DragonL } }; // :114-122 the three triangles
				// The material adds colours and does not know their alpha: Java's (alpha from the inner one to 0, colour from white to magenta) is worked into the colour, in four steps along the ray. Vertex alpha 0 here: the colour as it is
				static const float DragonStep[5] = { 0.0f, 0.2f, 0.45f, 0.72f, 1.0f }; const auto DragonAt = [&](const FVector& Edge, float Way) { const FVector V = FMath::Lerp(DragonO, Edge, (double)Way); DragonM.P.Add(FVector(V.X, V.Z, V.Y) * 100.0); DragonM.N.Add(FVector(0, 0, 1)); DragonM.UV.Add(FVector2D::ZeroVector); DragonM.L.Add(FVector2D(240, 240)); const float A = DragonInner.A * (1.0f - Way); DragonM.C.Add(FColor((uint8)A, (uint8)(A * (1.0f - Way)), (uint8)A, 0)); };
				for (const auto& DragonT : DragonTri) for (int32 DragonJ = 0; DragonJ < 4; ++DragonJ)
				{
					const int32 DragonV = DragonM.P.Num(); DragonAt(DragonT[1], DragonStep[DragonJ]); DragonAt(DragonT[2], DragonStep[DragonJ]); DragonAt(DragonT[2], DragonStep[DragonJ + 1]); DragonAt(DragonT[1], DragonStep[DragonJ + 1]);
					DragonM.T.Append({ DragonV, DragonV + 3, DragonV + 2, DragonV, DragonV + 2, DragonV + 1 });
				}
			}
		}
		if (C.S.hasBeamOffset) // :76 beamOffset != null (set in extractRenderState :200-206)
		{
			const float DragonDX = (float)C.S.beamOffset.x, DragonDY = (float)C.S.beamOffset.y, DragonDZ = (float)C.S.beamOffset.z; // :78 the deltas are NOT negated, unlike the crystal-side beam (MCObjectVisual.cpp:178)
			const float DragonHLen = mcm::Mth::sqrt(DragonDX * DragonDX + DragonDZ * DragonDZ); // :137 horizontalLength
			const float DragonBLen = mcm::Mth::sqrt(DragonDX * DragonDX + DragonDY * DragonDY + DragonDZ * DragonDZ); // :138 length
			FMCPose DragonBP; // :139 pushPose on the POPPED dispatcher stack (:75 popPose before :76): identity base, precedent MCObjectVisual.cpp:176
			DragonBP.Translate(0.0, 2.0, 0.0); // :140
			DragonBP.Rot(1, (float)(-FMath::Atan2((double)DragonDZ, (double)DragonDX)) - (float)(UE_DOUBLE_PI / 2.0)); // :141 rotate(Axis.YP, -atan2(dZ, dX) - PI/2)
			DragonBP.Rot(0, (float)(-FMath::Atan2((double)DragonHLen, (double)DragonDY)) - (float)(UE_DOUBLE_PI / 2.0)); // :142 rotate(Axis.XP, -atan2(hLen, dY) - PI/2)
			const float DragonV0 = 0.0F - C.S.ageInTicks * 0.01F; // :143 v0; timeInTicks = state.ageInTicks (:78)
			const float DragonV1 = DragonBLen / 32.0F - C.S.ageInTicks * 0.01F; // :144 v1
			const FVector DragonBN = DragonBP.Normal(0.0, -1.0, 0.0); // :163,169,175,181 setNormal(pose, 0,-1,0)
			FMCModelMesh& DragonBeamM = Out.FindOrAdd(TEXT("mob/end_crystal/end_crystal_beam|t")); // BEAM = RenderTypes.endCrystalBeam (:35, :147); same texture key as the crystal side (MCObjectVisual.cpp:187)
			float DragonLastSin = 0.0F, DragonLastCos = 0.75F, DragonLastU = 0.0F; // :150-152
			for (int32 DragonI = 1; DragonI <= 8; ++DragonI) // :149,154 steps = 8, one quad per segment
			{
				const float DragonSg = mcm::Mth::sin(DragonI * (float)(UE_DOUBLE_PI * 2.0) / 8.0F) * 0.75F; // :155
				const float DragonCs = mcm::Mth::cos(DragonI * (float)(UE_DOUBLE_PI * 2.0) / 8.0F) * 0.75F; // :156
				const float DragonU = (float)DragonI / 8.0F; // :157
				FVector DragonPos[4] = { DragonBP.Point(DragonLastSin * 0.2F, DragonLastCos * 0.2F, 0.0F), DragonBP.Point(DragonLastSin, DragonLastCos, DragonBLen), DragonBP.Point(DragonSg, DragonCs, DragonBLen), DragonBP.Point(DragonSg * 0.2F, DragonCs * 0.2F, 0.0F) }; // :158,164,170,176
				FVector2D DragonUV[4] = { FVector2D(DragonLastU, DragonV0), FVector2D(DragonLastU, DragonV1), FVector2D(DragonU, DragonV1), FVector2D(DragonU, DragonV0) }; // :160,166,172,178
				const int32 DragonBV = DragonBeamM.P.Num();
				MCVis_Quad(DragonBeamM, DragonPos, DragonUV, DragonBN, FColor::White, C.Light, true); // outer verts color -1 (:165,171); light = state.lightCoords (:78, :162)
				DragonBeamM.C[DragonBV] = FColor(0, 0, 0, 255); DragonBeamM.C[DragonBV + 3] = FColor(0, 0, 0, 255); // inner verts color -16777216 (:159,177)
				DragonLastSin = DragonSg; DragonLastCos = DragonCs; DragonLastU = DragonU; // :182-184
			}
		}
	}
	else if (T == TEXT("guardian") || T == TEXT("elder_guardian"))
	{
		// GuardianRenderer.java:63-73 submit: the beam when attackTargetPosition != null; ElderGuardianRenderer inherits submit/renderBeam
		// (ElderGuardianRenderer.java:14-25 only swaps the body texture and the shadow size), so both types draw the same beam.
		if (C.S.hasBeamOffset) // :66 attackTargetPosition != null; the guardian Extract stores it in beamOffset (MCMobStateG.cpp)
		{
			const float GuaTexVOff = FMath::Fmod(C.S.attackTime * 0.5F, 1.0F); // :67 attackTime * 0.5F % 1.0F; attackTime >= 0 so Fmod matches Java %
			FMCPose GuaBP; // :68 pushPose after super.submit popped the body stack: the mob's plain position, like the dragon beams above
			GuaBP.Translate(0.0, C.S.eyeHeight, 0.0); // :69 translate(0.0F, state.eyeHeight, 0.0F)
			mcm::Vec3 GuaBV = { C.S.beamOffset.x - C.S.eyePosition.x, C.S.beamOffset.y - C.S.eyePosition.y, C.S.beamOffset.z - C.S.eyePosition.z }; // :70 targetPosition.subtract(state.eyePosition)
			const float GuaLen = (float)(mcm::Mth::sqrt(GuaBV.x * GuaBV.x + GuaBV.y * GuaBV.y + GuaBV.z * GuaBV.z) + 1.0); // :78 beamVector.length() + 1.0 (mcm::Vec3 has no length())
			GuaBV = GuaBV.normalize(); // :79 (MCModelRuntime.h:75 matches Vec3.normalize: zero when L < 1e-5)
			const float GuaXRot = (float)FMath::Acos((float)GuaBV.y); // :80 (float)Math.acos(beamVector.y); the float cast follows the MCEntityActor.cpp:880 precedent
			const float GuaYRot = (float)(UE_PI / 2.0) - (float)FMath::Atan2(GuaBV.z, GuaBV.x); // :81 (float)(Math.PI / 2) - (float)Math.atan2(beamVector.z, beamVector.x)
			GuaBP.Deg(YP, GuaYRot * (180.0F / (float)UE_PI)); // :82 rotateDegrees(Axis.YP, yRot * (180.0F / (float)Math.PI))
			GuaBP.Deg(XP, GuaXRot * (180.0F / (float)UE_PI)); // :83 rotateDegrees(Axis.XP, xRot * (180.0F / (float)Math.PI))
			const float GuaRot = C.S.attackTime * 0.05F * -1.5F; // :84 rot = timeInTicks * 0.05F * -1.5F; timeInTicks = state.attackTime (:70)
			const float GuaCS = C.S.attackScale * C.S.attackScale; // :85 colorScale = scale * scale; scale = state.attackScale (:70)
			const int32 GuaR = 64 + (int)(GuaCS * 191.0F), GuaG = 32 + (int)(GuaCS * 191.0F), GuaB = 128 - (int)(GuaCS * 64.0F); // :86-88; (int) truncates, all three stay in 0..255
			const float GuaWnx = (float)mcm::Mth::cos(GuaRot + (float)(UE_PI * 3.0 / 4.0)) * 0.282F, GuaWnz = (float)mcm::Mth::sin(GuaRot + (float)(UE_PI * 3.0 / 4.0)) * 0.282F; // :91-92
			const float GuaEnx = (float)mcm::Mth::cos(GuaRot + (float)(UE_PI / 4.0)) * 0.282F, GuaEnz = (float)mcm::Mth::sin(GuaRot + (float)(UE_PI / 4.0)) * 0.282F; // :93-94
			const float GuaWsx = (float)mcm::Mth::cos(GuaRot + ((float)UE_PI * 5.0F / 4.0F)) * 0.282F, GuaWsz = (float)mcm::Mth::sin(GuaRot + ((float)UE_PI * 5.0F / 4.0F)) * 0.282F; // :95-96
			const float GuaEsx = (float)mcm::Mth::cos(GuaRot + ((float)UE_PI * 7.0F / 4.0F)) * 0.282F, GuaEsz = (float)mcm::Mth::sin(GuaRot + ((float)UE_PI * 7.0F / 4.0F)) * 0.282F; // :97-98
			const float GuaWx = (float)mcm::Mth::cos(GuaRot + (float)UE_PI) * 0.2F, GuaWz = (float)mcm::Mth::sin(GuaRot + (float)UE_PI) * 0.2F; // :99-100
			const float GuaEx = (float)mcm::Mth::cos(GuaRot + 0.0F) * 0.2F, GuaEz = (float)mcm::Mth::sin(GuaRot + 0.0F) * 0.2F; // :101-102
			const float GuaNx = (float)mcm::Mth::cos(GuaRot + (float)(UE_PI / 2.0)) * 0.2F, GuaNz = (float)mcm::Mth::sin(GuaRot + (float)(UE_PI / 2.0)) * 0.2F; // :103-104
			const float GuaSx = (float)mcm::Mth::cos(GuaRot + (float)(UE_PI * 3.0 / 2.0)) * 0.2F, GuaSz = (float)mcm::Mth::sin(GuaRot + (float)(UE_PI * 3.0 / 2.0)) * 0.2F; // :105-106; rr1 0.2 / rr2 0.282 (:89-90) are the literals used here
			const float GuaTop = GuaLen; // :107 top = length; minU/maxU (:108-109) are declared but unused, the vertex calls use the literals
			const float GuaMinV = -1.0F + GuaTexVOff, GuaMaxV = GuaMinV + GuaLen * 2.5F; // :110-111 the texture repeats along the beam
			const FColor GuaCol((uint8)GuaR, (uint8)GuaG, (uint8)GuaB, 255); // :142 setColor(red, green, blue, 255); NO_OVERLAY (:144) is the project default
			const FVector GuaN = GuaBP.Normal(0.0, 1.0, 0.0); // :146 setNormal(pose, 0.0F, 1.0F, 0.0F)
			FMCModelMesh& GuaM = Out.FindOrAdd(TEXT("mob/guardian/guardian_beam")); // :28-29 guardian_beam.png on RenderTypes.entityCutout -> the plain (cutout) key, MCVisualCtx.h:29 convention
			// :145 setLight(15728880) = block 15 sky 15 full bright -> unshaded quad (Li = 1.0, MCVisualCtx.h:38) with light (240, 240) (MCEntityDecals.cpp:30 precedent)
			FVector GuaP1[4] = { GuaBP.Point(GuaWx, GuaTop, GuaWz), GuaBP.Point(GuaWx, 0.0F, GuaWz), GuaBP.Point(GuaEx, 0.0F, GuaEz), GuaBP.Point(GuaEx, GuaTop, GuaEz) }; // :113-116 first side quad, Java vertex order
			FVector2D GuaU1[4] = { FVector2D(0.4999F, GuaMaxV), FVector2D(0.4999F, GuaMinV), FVector2D(0.0F, GuaMinV), FVector2D(0.0F, GuaMaxV) }; // :113-116 setUv(u, v)
			MCVis_Quad(GuaM, GuaP1, GuaU1, GuaN, GuaCol, FVector2D(240, 240), false);
			FVector GuaP2[4] = { GuaBP.Point(GuaNx, GuaTop, GuaNz), GuaBP.Point(GuaNx, 0.0F, GuaNz), GuaBP.Point(GuaSx, 0.0F, GuaSz), GuaBP.Point(GuaSx, GuaTop, GuaSz) }; // :117-120 second side quad
			FVector2D GuaU2[4] = { FVector2D(0.4999F, GuaMaxV), FVector2D(0.4999F, GuaMinV), FVector2D(0.0F, GuaMinV), FVector2D(0.0F, GuaMaxV) }; // :117-120
			MCVis_Quad(GuaM, GuaP2, GuaU2, GuaN, GuaCol, FVector2D(240, 240), false);
			const float GuaVBase = mcm::Mth::floor(C.S.attackTime) % 2 == 0 ? 0.5F : 0.0F; // :121 Mth.floor(timeInTicks) % 2 == 0 ? 0.5F : 0.0F; attackTime >= 0 so the int % is non-negative
			FVector GuaP3[4] = { GuaBP.Point(GuaWnx, GuaTop, GuaWnz), GuaBP.Point(GuaEnx, GuaTop, GuaEnz), GuaBP.Point(GuaEsx, GuaTop, GuaEsz), GuaBP.Point(GuaWsx, GuaTop, GuaWsz) }; // :122-125 the rotating cap
			FVector2D GuaU3[4] = { FVector2D(0.5F, GuaVBase + 0.5F), FVector2D(1.0F, GuaVBase + 0.5F), FVector2D(1.0F, GuaVBase), FVector2D(0.5F, GuaVBase) }; // :122-125
			MCVis_Quad(GuaM, GuaP3, GuaU3, GuaN, GuaCol, FVector2D(240, 240), false);
		}
	}
}