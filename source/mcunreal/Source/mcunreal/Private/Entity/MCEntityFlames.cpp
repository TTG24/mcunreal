// Entity flames on burning entities; every value cited to the 26.4 client (<java-source>).
#include "Entity/MCEntityFlames.h"

#include "Entity/MCEntityKeys.generated.h" // MCKey::Entity::DATA_SHARED_FLAGS_ID, MCKey::Creaking::HOME_POS
#include "Gui/MCHud.h"                     // GMCHud.Tab: the player's synched gameMode for the spectator check
#include "World/MCEnvironment.h"           // FMCEnvironment::Get().GetGameTime(): the fire frame clock

bool MCFlame_IsBurning(const FMCVisualCtx& Ctx)
{
	if ((Ctx.Int(MCKey::Entity::DATA_SHARED_FLAGS_ID) & 1) == 0) return false; // Entity.java:2754 client side: getSharedFlag(0) (remainingFireTicks is not synched)
	const FString& T = Ctx.Type; // the short type name without "minecraft:" (MCVisualCtx.h:15)
	static const TCHAR* Immune[] = { TEXT("area_effect_cloud"), TEXT("blaze"), TEXT("ender_dragon"), TEXT("end_crystal"), TEXT("ghast"), TEXT("magma_cube"), TEXT("shulker"), TEXT("strider"), TEXT("tnt"), TEXT("vex"), TEXT("warden"), TEXT("wither"), TEXT("wither_skeleton"), TEXT("zoglin"), TEXT("zombified_piglin") }; // the EntityType.Builder .fireImmune() registrations (EntityTypes.java:172,222,381,391,481,639,840,945,962,999,1029,1053,1063,1086,1123)
	for (const TCHAR* I : Immune) if (T == I) return false;
	if (T == TEXT("creaking")) { const FMCMetaValue* H = Ctx.R ? Ctx.R->Metadata.Find(MCKey::Creaking::HOME_POS) : nullptr; if (H && H->IntVal != 0) return false; } // Creaking.java:342-343 fireImmune = isHeartBound || super; isHeartBound = getHomePos() != null (:105-107); OPTIONAL_BLOCK_POS keeps the presence flag in IntVal (MCEntityStore.cpp:466)
	return true; // ItemEntity.java:263-264 fireImmune = !item.canBeHurtBy(inFire) || super: the DAMAGE_RESISTANT component (ItemStack.java:1132-1135) is not synched, so canBeHurtBy is always true
}

bool MCFlame_Display(const FMCVisualCtx& Ctx)
{
	if (!MCFlame_IsBurning(Ctx)) return false;
	if (Ctx.Type == TEXT("falling_block")) return false; // FallingBlockEntity.java:316-318 displayFireAnimation false
	if (Ctx.Type == TEXT("player") && Ctx.R) { const FMCTabList::FEntry* P = GMCHud.Tab.Known(Ctx.R->Uuid); if (P && P->GameMode == 3) return false; } // Player.java:1652-1654 isSpectator = gameMode == SPECTATOR (GameType.java:18-21, MCTabList.h:22); the base Entity.isSpectator is false (Entity.java:346-348)
	return true; // Entity.java:3366-3368 displayFireAnimation = isOnFire() && !isSpectator()
}

void MCFlame_Emit(const FMCVisualCtx& Ctx, float Width, float Height, float CameraYaw, FMCItemMeshes& Out)
{
	const float S = Width * 1.4f; // FlameFeatureRenderer.java:32-33: s = boundingBoxWidth * 1.4F, then pose.scale(s, s, s)
	if (S <= 0.0f) return; // no width: h would be infinite
	float H = Height / S;         // :36 h = boundingBoxHeight / s
	const float TZ = 0.3f - (float)(int32)H * 0.02f; // :39 pose.translate(0, 0, 0.3 - (int)h * 0.02); the Java (int) cast truncates toward zero
	const float PR = FMath::DegreesToRadians(CameraYaw);
	const float CA = -FMath::Cos(PR), SA = FMath::Sin(PR); // cos/sin of the Y rotation PI - CameraYaw: Mth.rotationAroundAxis (Mth.java:775-778) keeps only the yaw part of camera.orientation (Camera.java:350-353 rotationYXZ(PI - yRot, -xRot, 0))
	const int32 K = (int32)(FMCEnvironment::Get().GetGameTime() % 32); // frame time 1 tick, no interpolation: fire_0.png.mcmeta has an explicit frames list and no frametime -> the vanilla default 1 (MCChunkActor.cpp:59-60)
	float R = 0.5f, YO = 0.0f, ZO = 0.0f; int32 SS = 0; // :34-41 r = 0.5F, xo/yo/zo = 0, ss = 0
	while (H > 0.0f) // :44
	{
		const bool bF0 = SS % 2 == 0; // :45 tex = ss % 2 == 0 ? fire1 : fire2, fire1 = FIRE_0 and fire2 = FIRE_1 (:21-22)
		const int32 Frame = bF0 ? (K < 16 ? K + 16 : K - 16) : K; // fire_0 shows its frames 16..31 then 0..15 (fire_0.png.mcmeta); fire_1 the default order 0..31
		const float V0 = Frame / 32.0f, V1 = (Frame + 1) / 32.0f; // :46-49 v0/v1 of the tile with the frame offset added to v; the strips are 32 frames of 16x16 (MCAtlas.generated.h:359-360)
		float U0 = 0.0f, U1 = 1.0f; // :46-49 u0/u1: the fire pngs are standalone strips here, so the tile spans 0..1
		if (SS / 2 % 2 == 0) { const float Tmp = U1; U1 = U0; U0 = Tmp; } // :50-54 the uv swap every second layer (Java int division)
		const FVector L[4] = { FVector(-R - 0.0f, 0.0f - YO, ZO), FVector(R - 0.0f, 0.0f - YO, ZO), FVector(R - 0.0f, 1.4f - YO, ZO), FVector(-R - 0.0f, 1.4f - YO, ZO) }; // :56-59 the fireVertex corners in Java order
		const FVector2D UV[4] = { FVector2D(U1, V1), FVector2D(U0, V1), FVector2D(U0, V0), FVector2D(U1, V0) }; // :56-59 the uv of each corner
		FVector P[4];
		for (int32 i = 0; i < 4; ++i) // v_world = S * Ry(PI - CameraYaw) * (v + (0, 0, TZ)): the pose stack order scale (:33) -> rotate (:38) -> translate (:39)
		{
			const float WX = L[i].X, WY = L[i].Y, WZ = L[i].Z + TZ;
			P[i] = FVector(S * (WX * CA + WZ * SA), S * WY, S * (-WX * SA + WZ * CA)); // rotation around +Y by PI - CameraYaw, then the uniform scale
		}
		FMCModelMesh& M = Out.FindOrAdd(bF0 ? TEXT("block/fire_0") : TEXT("block/fire_1")); // :21-22, :45 the texture keys (pngs below Content/MCUnreal/Textures/block)
		MCVis_Quad(M, P, UV, FVector(0, 1, 0), FColor::White, FVector2D(240, 240), false); // :71 setColor(-1) white and setNormal(pose, 0, 1, 0); Light 240,240 (card; :42 LightCoordsUtil.withBlock(state.lightCoords, 15))
		H -= 0.45f; YO -= 0.45f; R *= 0.9f; ZO -= 0.03f; ++SS; // :60-64 the 0.45 step, the r shrink and the z step
	}
}