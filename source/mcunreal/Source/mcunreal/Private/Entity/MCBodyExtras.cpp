// MCGear_BodyExtras: ports of StuckInBodyLayer.java (with ArrowLayer.java, BeeStingerLayer.java),
// ParrotOnShoulderLayer.java and SpinAttackEffectLayer.java, dispatched for player/mannequin only.
// ER = c264/net/minecraft/client.
#include "Entity/MCBodyExtras.h"

#include "Entity/MCEntityKeys.generated.h"
#include "Render/MCWeather.h" // FMCWeaRandom = exact LegacyRandomSource LCG (MCWeather.h:45-95)

namespace
{
	// ModelPart.translateAndRotate, same as MCMobLayers.cpp:12-19 (HumanoidModel.java:465-468).
	void BE_Part(FMCPose& P, const mcm::ModelPart& Q)
	{
		P.Translate(Q.x / 16.0, Q.y / 16.0, Q.z / 16.0);
		if (Q.zRot != 0) P.Rot(ZP, Q.zRot);
		if (Q.yRot != 0) P.Rot(YP, Q.yRot);
		if (Q.xRot != 0) P.Rot(XP, Q.xRot);
		if (Q.xScale != 1 || Q.yScale != 1 || Q.zScale != 1) P.Scale(Q.xScale, Q.yScale, Q.zScale);
	}

	// Synced entity-data integer, same as ML_GInt (MCMobLayers.cpp:22-26).
	int32 BE_GInt(const FMCEntityRecord& R, int32 Key, int32 Def)
	{
		const FMCMetaValue* V = R.Metadata.Find(Key);
		return V ? V->IntVal : Def;
	}

	// snapToFace (StuckInBodyLayer.java:98-100): value > 0.5F ? 1.0F : 0.5F.
	float BE_Snap(float Value) { return Value > 0.5F ? 1.0F : 0.5F; }

	// Cube min/max in model units from the part's exported faces. Java's bodyParts each hold exactly one
	// cube (PlayerModel.java:40 List.of(head, body, leftArm, rightArm, leftLeg, rightLeg), one addBox each),
	// so getRandomCube (ModelPart.java:181-183) always returns it and the face bounds are cube.minX/maxX...
	void BE_CubeBounds(const mcm::ModelPart& Q, float& MinX, float& MaxX, float& MinY, float& MaxY, float& MinZ, float& MaxZ)
	{
		MinX = MinY = MinZ = 1e30f; MaxX = MaxY = MaxZ = -1e30f;
		if (!Q.Def) return;
		for (const auto& Face : Q.Def->Faces)
			for (const auto& V : Face.V)
			{
				MinX = FMath::Min(MinX, V.x); MaxX = FMath::Max(MaxX, V.x);
				MinY = FMath::Min(MinY, V.y); MaxY = FMath::Max(MaxY, V.y);
				MinZ = FMath::Min(MinZ, V.z); MaxZ = FMath::Max(MaxZ, V.z);
			}
	}

	// StuckInBodyLayer.submitStuckItem (:38-53): aim the item's -Z away from the entry point, then submit
	// the item model. entityCutoutCull render type (ArrowModel.java:20, BeeStingerModel.java:15) -> opaque.
	void BE_StuckItem(const FMCGearCtx& C, FMCPose& P, mcm::Model* M, const FString& Tex, float DX, float DY, float DZ, FMCItemMeshes& Out)
	{
		const float DIRXZ = FMath::Sqrt(DX * DX + DZ * DZ); // :47 Mth.sqrt(directionX^2 + directionZ^2)
		// :48-49 Math.atan2 returns double, * 180.0F / (float)Math.PI stays double, then casts to float.
		const float DIRYRot = (float)(FMath::Atan2(DX, DZ) * 180.0 / UE_DOUBLE_PI);
		const float DIRXRot = (float)(FMath::Atan2(DY, DIRXZ) * 180.0 / UE_DOUBLE_PI);
		P.Deg(YP, DIRYRot - 90.0); // :50 rotateDegrees(Axis.YP, yRot - 90.0F) on the stack built at :68-91
		P.Deg(ZP, DIRXRot); // :51 rotateDegrees(Axis.ZP, xRot)
		MCVis_Part(*M->root, P, Tex, false, C.Light, Out, FColor::White, 255, 0.0015); // :52 submitModel, NO_OVERLAY
	}

	// StuckInBodyLayer.submit (:55-96) for one subclass. Count = numStuck (ArrowLayer.java:24-25 arrowCount,
	// BeeStingerLayer.java:22-23 stingerCount). bOnSurface = PlacementStyle.ON_SURFACE (BeeStingerLayer.java:17);
	// arrows are IN_CUBE (ArrowLayer.java:19). The item model state is fresh per layer (ArrowLayer.java:17
	// BeeStingerLayer.java:17
	void BE_Stuck(const FMCGearCtx& C, int32 Count, bool bOnSurface, const char* ModelClass, const char* Layer, const FString& Tex, FMCItemMeshes& Out)
	{
		if (Count <= 0) return; // :64
		FMCWeaRandom BE_Random; BE_Random.SetSeed(C.S.id); // :65 RandomSource.create(state.id) per the card; LegacyRandomSource LCG (MCWeather.h:45-48)
		mcm::Model* BE_Model = C.Model(ModelClass, Layer); if (!BE_Model) return; // ArrowLayer.java:16 / BeeStingerLayer.java:17
		mcm::RenderState BE_ItemState{}; // :52 submitModel poses the item model with its fresh state; {} = Java's zeroed defaults (shake 0)
		BE_Model->setupAnim(BE_ItemState);
		static const char* BE_Parts[] = { "head", "body", "left_arm", "right_arm", "left_leg", "right_leg" }; // :69 PlayerModel.java:40 bodyParts order
		for (int32 BE_i = 0; BE_i < Count; ++BE_i)
		{
			FMCPose BE_P = C.Pose; // :68 pushPose
			mcm::ModelPart* BE_Limb = C.Body->root->getChild(BE_Parts[BE_Random.NextIntBound(6)]); // :69 getRandomBodyPart = Util.getRandom(bodyParts) = nextInt(6) (Util.java:741-743, PlayerModel.java:134-136)
			BE_Random.NextIntBound(1); // :70 getRandomCube = nextInt(cubes.size()); every body part holds exactly one cube (PlayerModel.java:40)
			BE_Part(BE_P, *BE_Limb); // :71 translateAndRotate
			float BE_MidX = BE_Random.NextFloat(), BE_MidY = BE_Random.NextFloat(), BE_MidZ = BE_Random.NextFloat(); // :72-74
			if (bOnSurface) // :75-87
			{
				switch (BE_Random.NextIntBound(3)) // :76 plane = random.nextInt(3)
				{
				case 0: BE_MidX = BE_Snap(BE_MidX); break; // :79
				case 1: BE_MidY = BE_Snap(BE_MidY); break; // :81
				default: BE_MidZ = BE_Snap(BE_MidZ); break; // :85
				}
			}
			float BE_MinX, BE_MaxX, BE_MinY, BE_MaxY, BE_MinZ, BE_MaxZ;
			BE_CubeBounds(*BE_Limb, BE_MinX, BE_MaxX, BE_MinY, BE_MaxY, BE_MinZ, BE_MaxZ);
			BE_P.Translate(mcm::Mth::lerp(BE_MidX, BE_MinX, BE_MaxX) / 16.0, mcm::Mth::lerp(BE_MidY, BE_MinY, BE_MaxY) / 16.0, mcm::Mth::lerp(BE_MidZ, BE_MinZ, BE_MaxZ) / 16.0); // :89-91 Mth.lerp(mid, cube.min, cube.max) / 16.0F
			BE_StuckItem(C, BE_P, BE_Model, Tex, -(BE_MidX * 2.0F - 1.0F), -(BE_MidY * 2.0F - 1.0F), -(BE_MidZ * 2.0F - 1.0F), Out); // :92 direction = -(mid * 2.0F - 1.0F)
		}
	}
}

void MCGear_BodyExtras(const FMCGearCtx& C, const FMCEntityRecord& R, FMCItemMeshes& Out)
{
	const FString& T = C.Type;
	if (T != TEXT("player") && T != TEXT("mannequin")) return; // the card: only these two types; AvatarRenderer.java:55,60-62 add the layers
	// AvatarRenderer.java addLayer order: HumanoidArmor :47, ItemInHand :54, ArrowLayer :55, Deadmau5 :56, Cape :57,
	// CustomHead :58, Wings :59, ParrotOnShoulder :60, SpinAttackEffect :61, BeeStinger :62. Deadmau5/Cape already
	// draw in MCGear_MobLayers; the rest follows here in renderer order.
	// ArrowLayer.java:16-19 (ArrowModel, arrow#main = ModelLayers.ARROW ModelLayers.java:21, texture
	// TippableArrowRenderer.java:8 NORMAL_ARROW_LOCATION); numStuck = state.arrowCount (:24-25,
	// AvatarRenderer.java:161; synced key 12 = MCKey::LivingEntity::DATA_ARROW_COUNT_ID). IN_CUBE placement.
	BE_Stuck(C, BE_GInt(R, MCKey::LivingEntity::DATA_ARROW_COUNT_ID, 0), false, "ArrowModel", "arrow#main", TEXT("mob/projectiles/arrow"), Out);
	// ParrotOnShoulderLayer.java:32-40: left shoulder first (isLeft true), then right. The variant is synced as
	// OPTIONAL_UNSIGNED_INT (Player.java:142-147, keys 19/20): wire varint 0 = empty, else variant = value - 1
	// (EntityDataSerializers.java:107-116); MCEntityStore.cpp:478 stores the raw varint. Variant ids 0-4
	// (Parrot.java:508-513) pick the texture (ParrotRenderer.java:39-48, textures :12-16).
	static const TCHAR* BE_ParrotTex[] = { TEXT("mob/parrot/parrot_red_blue"), TEXT("mob/parrot/parrot_blue"), TEXT("mob/parrot/parrot_green"), TEXT("mob/parrot/parrot_yellow_blue"), TEXT("mob/parrot/parrot_grey") };
	mcm::Model* BE_Parrot = C.Model("ParrotModel", "parrot#main"); // :21 ModelLayers.PARROT (ModelLayers.java:180)
	for (int32 BE_Side = 0; BE_Side < 2; ++BE_Side)
	{
		const int32 BE_Raw = BE_GInt(R, BE_Side == 0 ? MCKey::Player::DATA_SHOULDER_PARROT_LEFT : MCKey::Player::DATA_SHOULDER_PARROT_RIGHT, 0);
		if (BE_Raw == 0 || !BE_Parrot) continue; // :33/:38 variant null (the wire default 0 = OptionalInt.empty, Player.java:233-234)
		FMCPose BE_PP = C.Pose; // :53 pushPose
		BE_PP.Translate(BE_Side == 0 ? 0.4 : -0.4, C.S.isCrouching ? -1.3 : -1.5, 0.0); // :54 isLeft ? 0.4F : -0.4F, isCrouching ? -1.3F : -1.5F
		mcm::RenderState BE_PS = C.S; // :55-61 a fresh ParrotRenderState fed from the player state
		BE_PS.pose = 4; // :56 ParrotModel.Pose.ON_SHOULDER; ordinals FLYING 0, STANDING 1, SITTING 2, PARTY 3, ON_SHOULDER 4 (MCEntityPoses.generated.cpp:27)
		BE_PS.flapAngle = 0.0f; // :55 the fresh state keeps the default; the ON_SHOULDER bobbing uses it (MCEntityPoses.generated.cpp:4283-4293)
		// :57-59 ageInTicks / walkAnimationPos / walkAnimationSpeed and :60-61 yRot / xRot (= the layer's
		// entity rotation, C.S.yRot / C.S.xRot) all carry over through the copy.
		BE_Parrot->setupAnim(BE_PS); // :62 submitModel poses the parrot model
		MCVis_Part(*BE_Parrot->root, BE_PP, BE_ParrotTex[FMath::Clamp(BE_Raw - 1, 0, 4)], false, C.Light, Out, FColor::White, 255, 0.0015); // :62-64 getVariantTexture, NO_OVERLAY
	}
	// SpinAttackEffectLayer.java:31-33: gate state.isAutoSpinAttack, texture :15 trident_riptide, NO_OVERLAY.
	if (C.S.isAutoSpinAttack)
	{
		mcm::Model* BE_Spin = C.Model("SpinAttackEffectModel", "spin_attack#main"); // :20 ModelLayers.PLAYER_SPIN_ATTACK (ModelLayers.java:200)
		if (BE_Spin)
		{
			BE_Spin->setupAnim(C.S); // :32 submitModel; setupAnim rotates box0/box1 by state.ageInTicks (SpinAttackEffectModel.java:44-51)
			MCVis_Part(*BE_Spin->root, C.Pose, TEXT("mob/trident/trident_riptide"), false, C.Light, Out, FColor::White, 255, 0.0015); // :15, :32
		}
	}
	// BeeStingerLayer.java:13,17 (BeeStingerModel, bee_stinger#main = ModelLayers.BEE_STINGER ModelLayers.java:33,
	// texture textures/entity/bee/bee_stinger.png); numStuck = state.stingerCount (:22-23, AvatarRenderer.java:162;
	// synced key 13 = MCKey::LivingEntity::DATA_STINGER_COUNT_ID). ON_SURFACE placement.
	BE_Stuck(C, BE_GInt(R, MCKey::LivingEntity::DATA_STINGER_COUNT_ID, 0), true, "BeeStingerModel", "bee_stinger#main", TEXT("mob/bee/bee_stinger"), Out);
}