#include "Entity/MCBodyExtras.h"
#include "Entity/MCEntityKeys.generated.h"

namespace
{
void Stuck(const FMCGearCtx& C, int32 Count, bool bOnSkin, const char* Kind, const char* Layer, const TCHAR* Skin, FMCItemMeshes& Out) // spread over the body, always in the same places on the same player
{
	mcm::Model* M = Count > 0 ? C.Model(Kind, Layer) : nullptr; if (!M) return; mcm::RenderState Rest{}; M->Animate(Rest); static const char* Limbs[] = { "head", "body", "left_arm", "right_arm", "left_leg", "right_leg" }; FRandomStream Dice(C.S.id * 31 + (bOnSkin ? 7 : 0));
	while (Count-- > 0)
	{
		const mcm::ModelPart* Limb = C.Body->root->getChild(Limbs[Dice.RandHelper(6)]); if (!Limb->Def || Limb->Def->Faces.empty()) continue; FBox3d Box(ForceInit); for (const auto& Face : Limb->Def->Faces) for (const auto& V : Face.V) Box += FVector(V.x, V.y, V.z);
		FVector At(Dice.FRand(), Dice.FRand(), Dice.FRand()); if (bOnSkin) { double& Axis = At[Dice.RandHelper(3)]; Axis = Axis > 0.5 ? 1 : 0.5; } const FVector P = Box.Min + At * Box.GetSize(), In = FVector(1) - At * 2; // points to the middle
		FMCPose Pose = C.Pose; Pose.Into(*Limb); Pose.Translate(P.X / 16, P.Y / 16, P.Z / 16); Pose.Rot(YP, FMath::Atan2(In.X, In.Z) - UE_DOUBLE_HALF_PI); Pose.Rot(ZP, FMath::Atan2(In.Y, FVector2D(In.X, In.Z).Size())); MCVis_Part(*M->root, Pose, Skin, false, C.Light, Out, FColor::White, 255, 0.0015);
	}
}
}

void MCGear_BodyExtras(const FMCGearCtx& C, const FMCEntityRecord& R, FMCItemMeshes& Out)
{
	if (C.Type != TEXT("player") && C.Type != TEXT("mannequin")) return; auto Int = [&R](int32 Key) { const FMCMetaValue* V = R.Metadata.Find(Key); return V ? V->IntVal : 0; };
	Stuck(C, Int(MCKey::LivingEntity::DATA_ARROW_COUNT_ID), false, "ArrowModel", "arrow#main", TEXT("mob/projectiles/arrow"), Out); Stuck(C, Int(MCKey::LivingEntity::DATA_STINGER_COUNT_ID), true, "BeeStingerModel", "bee_stinger#main", TEXT("mob/bee/bee_stinger"), Out);
	for (const bool bLeft : { true, false }) if (const int32 Bird = Int(bLeft ? MCKey::Player::DATA_SHOULDER_PARROT_LEFT : MCKey::Player::DATA_SHOULDER_PARROT_RIGHT)) if (mcm::Model* M = C.Model("ParrotModel", "parrot#main"))
	{
		static const TCHAR* Colors[] = { TEXT("red_blue"), TEXT("blue"), TEXT("green"), TEXT("yellow_blue"), TEXT("grey") }; constexpr int32 OnShoulder = 4; mcm::RenderState S = C.S; S.pose = OnShoulder; S.flapAngle = 0; M->Animate(S); FMCPose P = C.Pose; P.Translate(bLeft ? 0.4 : -0.4, C.S.isCrouching ? -1.3 : -1.5, 0);
		MCVis_Part(*M->root, P, FString(TEXT("mob/parrot/parrot_")) + Colors[FMath::Clamp(Bird - 1, 0, 4)], false, C.Light, Out, FColor::White, 255, 0.0015);
	}
	if (C.S.isAutoSpinAttack) if (mcm::Model* M = C.Model("SpinAttackEffectModel", "spin_attack#main")) { M->Animate(C.S); MCVis_Part(*M->root, C.Pose, TEXT("mob/trident/trident_riptide"), false, C.Light, Out, FColor::White, 255, 0.0015); }
}
