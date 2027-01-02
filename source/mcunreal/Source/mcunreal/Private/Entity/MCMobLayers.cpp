#include "Entity/MCMobLayers.h"
#include "Entity/MCArmorLooks.h"
#include "Entity/MCCape.h"
#include "Entity/MCEntityKeys.generated.h"
#include "Entity/MCObjectVisual.h"
#include "MCUltra.h"
#include "World/MCBlockRegistry.h"
#include "World/MCPackItems.h"

namespace
{
struct FWear // one creature while its extras are drawn
{
	const FMCGearCtx& C; const FMCEntityRecord& R; FMCItemMeshes& Out; const mcm::RenderState& S;

	FMCPose At(const char* Path) const // where a part of the body is: "body/head"; "" is the whole body
	{
		FMCPose P = C.Pose; P.Into(*C.Body, Path); return P;
	}
	void Item(FMCPose P, int32 Slot = 0) const { const FMCEquipItem& I = C.Equip[Slot]; const FMCItemTints Tint = MCPackItem_Tints(I); MCItemModels::Emit(I.ItemId, EMCItemContext::Ground, P, C.Light, Out, FVector::ZeroVector, 255, &Tint); }
	bool Holds(int32 Slot = 0) const { return !C.Equip[Slot].IsEmpty(); }
	void Block(FMCPose P, uint32 State, uint8 Overlay = 255) const { if (!State) return; P.Translate(-0.5, -0.5, -0.5); MCBlock_Emit(State, P, C.Light, Out, Overlay); } // P: its middle
	void Glow(const char* Kind, const char* Layer, const TCHAR* Skin, float Strength, bool bSoft, double Lift = 0.0015) const // shines by itself over the body
	{
		if (Strength <= 1e-5f) return; mcm::Model* M = C.Model(Kind, Layer); if (!M) return; M->Animate(S); const uint8 A = (uint8)FMath::Clamp((int32)(Strength * 255), 0, 255); const FVector2D Full(240, 240);
		if (A < 255) MCVis_Part(*M->root, C.Pose, FString(Skin) + TEXT("|a"), false, Full, Out, FColor::White, A, Lift); else MCVis_Part(*M->root, C.Pose, Skin, bSoft, Full, Out, FColor::White, C.Overlay, Lift);
	}
	void Over(mcm::Model* M, const FString& Skin, FColor Tint = FColor::White) const { if (M) MCVis_Part(*M->root, C.Pose, Skin, false, C.Light, Out, Tint, C.Overlay, 0.0015); } // another skin over the same body
};

uint32 Standing(const FString& Name) // the plain state of a block: upright, lower half, nothing connected or lit
{
	if (Name.IsEmpty()) return 0; static TMap<FString, uint32> Known; if (const uint32* K = Known.Find(Name)) return *K; uint32 Best = 0; int32 Most = -1; const TArray<FMCBlockState>& All = GMCBlockRegistry.States;
	for (int32 I = 0; I < All.Num(); ++I) if (All[I].Name == Name) { int32 Plain = 0; for (const auto& P : All[I].Props) Plain += P.Value == TEXT("false") || P.Value == TEXT("bottom") || P.Value == TEXT("lower") || (P.Key == TEXT("axis") && P.Value == TEXT("y")); if (Plain > Most) { Most = Plain; Best = I; } }
	return Known.Add(Name, Best);
}
FVector Around(double Angle, double Radius, double Along) { return FVector(FMath::Cos(Angle) * Radius, Along, FMath::Sin(Angle) * Radius); }
FVector On(const FMCPose& P, const FVector& V) { return P.Point(V.X, V.Y, V.Z); }

// ---- carried in arms, mouth and on the head ----
void Enderman(const FWear& W)
{
	const FMCMetaValue* B = W.R.Metadata.Find(MCKey::Enderman::DATA_CARRY_STATE); if (!B || !B->IntVal) return; FMCPose P = W.C.Pose; P.Translate(0, 0.6875, -0.75); P.Deg(XP, 20); P.Deg(YP, 45); P.Translate(0.25, 0.1875, 0.25); P.Scale(-0.5, -0.5, 0.5); P.Deg(YP, 90); MCBlock_Emit((uint32)B->IntVal, P, W.C.Light, W.Out, 255);
}
void InFoldedArms(const FWear& W) { if (!W.Holds()) return; FMCPose P = W.At("arms"); P.Rot(XP, 0.75); P.Scale(1.07, 1.07, 1.07); P.Translate(0, 0.13, -0.34); P.Deg(XP, 180); W.Item(P); }
void Witch(const FWear& W) { if (!W.S.isHoldingPotion) { InFoldedArms(W); return; } if (!W.Holds()) return; FMCPose P = W.At("head/nose"); P.Translate(0.0625, 0.25, 0); P.Deg(ZP, 180); P.Deg(XP, 140); P.Deg(ZP, 10); P.Deg(XP, 180); W.Item(P); } // the potion at her nose
void Fox(const FWear& W)
{
	if (!W.Holds()) return; const mcm::ModelPart* H = W.C.Body->root->Child("head"); const bool bCub = W.S.isBaby, bSleeps = W.S.isSleeping; FMCPose P = W.C.Pose; P.Translate(H->x / 16.0, H->y / 16.0, H->z / 16.0); if (bCub) P.Scale(0.75, 0.75, 0.75);
	P.Rot(ZP, W.S.headRollAngle); P.Deg(YP, W.S.yRot); P.Deg(XP, W.S.xRot); if (bSleeps) P.Translate(bCub ? 0.4 : 0.46, 0.26, bCub ? 0.15 : 0.22); else P.Translate(0.06, bCub ? 0.26 : 0.27, -0.5); P.Deg(XP, 90); if (bSleeps) P.Deg(ZP, 90); W.Item(P);
}
void Panda(const FWear& W) { if (!W.Holds() || !W.S.isSitting || W.S.isScared) return; const float Chew = W.S.isEating ? FMath::Sin(W.S.ageInTicks * 0.6f) : 0; FMCPose P = W.C.Pose; P.Translate(0.1, 1.4 - 0.09 * Chew, W.S.isEating ? -0.8 - 0.2 * Chew : -0.6); W.Item(P); }
void Dolphin(const FWear& W) { if (!W.Holds()) return; const float Steep = FMath::Abs(W.S.xRot) / 60; const bool bUp = W.S.xRot < 0; FMCPose P = W.C.Pose; P.Translate(0, 1 + Steep * (bUp ? -0.5 : 0.8), -1 + Steep * (bUp ? 0.5 : 0.2)); W.Item(P); }
void IronGolem(const FWear& W)
{
	static const TCHAR* Cracks[] = { TEXT("mob/iron_golem/iron_golem_crackiness_low"), TEXT("mob/iron_golem/iron_golem_crackiness_medium"), TEXT("mob/iron_golem/iron_golem_crackiness_high") }; if (W.S.crackiness && !W.S.isInvisible) W.Over(W.C.Body, Cracks[FMath::Clamp(W.S.crackiness, 1, 3) - 1]);
	if (W.S.offerFlowerTick <= 0) return; FMCPose P = W.At("right_arm"); P.Translate(-0.6875, 1.5625, -0.4375); P.Scale(0.5, 0.5, 0.5); P.Deg(XP, -90); W.Block(P, Standing(TEXT("poppy")));
}
void SnowGolem(const FWear& W)
{
	const FMCMetaValue* V = W.R.Metadata.Find(MCKey::SnowGolem::DATA_PUMPKIN_ID); if ((V && !(V->IntVal & 16)) || W.S.isInvisible) return; // it has the pumpkin until it is told otherwise
	FMCPose P = W.At("head"); P.Translate(0, -0.34375, 0); P.Deg(YP, 180); P.Scale(0.625, -0.625, -0.625); W.Block(P, Standing(TEXT("carved_pumpkin")), W.C.Overlay);
}
void Mooshroom(const FWear& W) // two on its back, one on its head
{
	struct FPatch { bool bHead; FVector At; float Turn; }; static const FPatch Patches[] = { { false, { 0.2, -0.35, 0.5 }, -48 }, { false, { -0.12716, -0.35, -0.01280 }, -6 }, { true, { 0, -0.7, -0.2 }, -78 } }; if (W.S.isBaby || W.S.isInvisible) return;
	const uint32 Kind = Standing(W.S.variant ? TEXT("brown_mushroom") : TEXT("red_mushroom")); for (const FPatch& M : Patches) { FMCPose P = M.bHead ? W.At("head") : W.C.Pose; P.Translate(M.At.X, M.At.Y, M.At.Z); P.Deg(YP, M.Turn); P.Scale(-1, -1, 1); W.Block(P, Kind, W.C.Overlay); }
}
void SulfurCube(const FWear& W) // shows what it has swallowed
{
	const FString In = W.Holds(6) ? MCItemModels::NameOf(W.C.Equip[6].ItemId) : FString(); if (W.Holds(6) && MCGear_IsSkull(W.C.Equip[6])) { MCGear_CustomHead(W.C, W.Out); return; }
	const uint8 Flash = W.S.fuseRemainingTicks > 0 && ((int32)(W.S.fuseRemainingTicks / 5) & 1) == 0 ? 15 : W.C.Overlay; if (const uint32 B = Standing(In)) { FMCPose P = W.C.Pose; P.Deg(XP, 180); if (W.S.isBaby) P.Scale(0.5, 0.5, 0.5); P.Translate(0, -0.018, 0); W.Block(P, B, Flash); return; }
	if (W.S.isInvisible) return; if (mcm::Model* M = W.C.Model("SulfurCubeModel", W.S.isBaby ? "sulfur_cube_small#inner" : "sulfur_cube#inner")) { M->Animate(W.S); MCVis_Part(*M->root, W.C.Pose, W.S.isBaby ? TEXT("mob/sulfur_cube/sulfur_cube_inner_small") : TEXT("mob/sulfur_cube/sulfur_cube_inner"), true, W.C.Light, W.Out, FColor::White, Flash, 0.0); }
}

// ---- what glows, second skins ----
void CopperGolem(const FWear& W)
{
	static const TCHAR* Eyes[] = { TEXT("mob/copper_golem/copper_golem_eyes"), TEXT("mob/copper_golem/copper_golem_eyes_exposed"), TEXT("mob/copper_golem/copper_golem_eyes_weathered"), TEXT("mob/copper_golem/copper_golem_eyes_oxidized") }; if (!W.S.isInvisible) W.Glow("CopperGolemModel", "copper_golem#main", Eyes[FMath::Clamp(W.S.weathering, 0, 3)], 1, false);
	if (W.Holds(7)) { FMCPose P = W.At("body/head"); P.Translate(0, -1.25, 0); P.Deg(ZP, 180); W.Block(P, Standing(MCItemModels::NameOf(W.C.Equip[7].ItemId))); } // a flower on the antenna
}
void Warden(const FWear& W)
{
	if (W.S.isInvisible) return; const float Beat = FMath::Cos(W.S.ageInTicks * 0.045f) * 0.25f; W.Glow("WardenModel", "warden#bioluminescent", TEXT("mob/warden/warden_bioluminescent_layer"), 1, true); // the two sets of spots take turns
	W.Glow("WardenModel", "warden#pulsating_spots", TEXT("mob/warden/warden_pulsating_spots_1"), Beat, true, 0.003); W.Glow("WardenModel", "warden#pulsating_spots", TEXT("mob/warden/warden_pulsating_spots_2"), -Beat, true, 0.0045);
	W.Glow("WardenModel", "warden#tendrils", TEXT("mob/warden/warden"), W.S.tendrilAnimation, true, 0.006); W.Glow("WardenModel", "warden#heart", TEXT("mob/warden/warden_heart"), W.S.heartAnimation, true, 0.0075);
}
void Creaking(const FWear& W) { if (W.S.eyesGlowing) W.Glow("CreakingModel", "creaking#eyes", TEXT("mob/creaking/creaking_eyes"), 1, false); }
void Breeze(const FWear& W) { if (mcm::Model* M = W.C.Model("BreezeModel", "breeze#eyes")) { M->Animate(W.S); MCVis_Part(*M->root, W.C.Pose, TEXT("mob/breeze/breeze_eyes"), true, FVector2D(240, 240), W.Out, FColor::White, 255, 0.0015); } }
void TropicalFish(const FWear& W) // low byte: small or large, next byte: which of six patterns
{
	const int32 Kind = W.S.pattern & 0xFFFF; const bool bLarge = (Kind & 255) == 1; const int32 N = (Kind & 255) > 1 || Kind >> 8 > 5 ? 0 : Kind >> 8; mcm::Model* M = W.C.Model(bLarge ? "TropicalFishLargeModel" : "TropicalFishSmallModel", bLarge ? "tropical_fish_large#pattern" : "tropical_fish_small#pattern"); if (!M || W.S.isInvisible) return;
	M->Animate(W.S); FColor Tint; Tint.DWColor() = (uint32)W.S.patternColor; W.Over(M, FString::Printf(TEXT("mob/fish/tropical_%s_pattern_%d"), bLarge ? TEXT("b") : TEXT("a"), N + 1), Tint);
}
void Player(const FWear& W)
{
	const FMCSkin* Skin = W.C.Skin; if (W.S.isInvisible) return; if (W.S.showExtraEars) if (mcm::Model* M = W.C.Model("PlayerEarsModel", "player#ears")) { M->Animate(W.S); MCVis_Part(*M->root, W.C.Pose, Skin ? Skin->Body : FString(TEXT("mob/player/wide/steve")), false, W.C.Light, W.Out, FColor::White, W.C.Overlay, 0.0); }
	if (!W.S.showCape || !Skin || Skin->Cape.IsEmpty()) return; const FString Worn = W.Holds(4) ? MCPackItem_EquipAsset(W.C.Equip[4]) : FString(); auto Shows = [&](const TCHAR* Layer) { TArray<FMCArmorLayer> L; if (!Worn.IsEmpty()) MCArmor_Layers(Worn, Layer, -1, L); return L.Num() > 0; };
	if (Shows(TEXT("wings"))) return; if (mcm::Model* M = W.C.Model("PlayerCapeModel", "player#cape")) { FMCPose P = W.C.Pose; if (Shows(TEXT("humanoid"))) P.Translate(0, -0.053125, 0.06875); if (MCCape_Draw(W.C, W.R.Eid, P, *M, Skin->Cape, W.Out)) return; M->Animate(W.S); MCVis_Part(*M->root, P, Skin->Cape, false, W.C.Light, W.Out, FColor::White, 255, 0.0); } // wings hide the cape, a chestplate pushes it back
}

// ---- beams and rays ----
void DyingRays(const FWear& W) // light breaks out of the dying dragon, more and longer rays all the time
{
	const float T = W.S.deathTime / 200, Late = FMath::Clamp((T - 0.8f) * 5, 0.0f, 1.0f); const float Strong = 255 * (1 - Late) * (MCUltra_On() ? 0.16f : 1.0f); FMCModelMesh& Out = W.Out.FindOrAdd(TEXT("misc/white|g")); FMCPose Heart = W.C.Pose; Heart.Translate(0, -1, -2); const FVector O = Heart.Point(0, 0, 0);
	FRandomStream Dice(432); static const float Steps[] = { 0, 0.2f, 0.45f, 0.72f, 1 };
	auto Corner = [&](const FVector& End, float Way) { const FVector V = FMath::Lerp(O, End, (double)Way); const float A = Strong * (1 - Way); Out.P.Add(FVector(V.X, V.Z, V.Y) * 100); Out.N.Add(FVector::UpVector); Out.UV.Add(FVector2D::ZeroVector); Out.L.Add(FVector2D(240, 240)); Out.C.Add(FColor((uint8)A, (uint8)(A * (1 - Way)), (uint8)A, 0)); }; // white at the heart, violet and gone at the end
	for (int32 N = (int32)(30 * (T + T * T)); N > 0; --N)
	{
		const FQuat Q = FQuat(Dice.GetUnitVector(), T * Dice.FRandRange(-6, 6)) * FQuat(Dice.GetUnitVector(), Dice.FRandRange(0, UE_TWO_PI)); const float Long = Dice.FRandRange(5, 25) + 10 * Late, Wide = Dice.FRandRange(1, 3) + 2 * Late; FVector Ends[3]; for (int32 I = 0; I < 3; ++I) Ends[I] = On(Heart, Q.RotateVector(Around(UE_DOUBLE_HALF_PI + I * UE_DOUBLE_TWO_PI / 3, Wide, Long)));
		for (int32 Side = 0; Side < 3; ++Side) for (int32 I = 0; I < 4; ++I) { const FVector &L = Ends[Side], &R = Ends[(Side + 1) % 3]; const int32 B = Out.P.Num(); Corner(L, Steps[I]); Corner(R, Steps[I]); Corner(R, Steps[I + 1]); Corner(L, Steps[I + 1]); Out.T.Append({ B, B + 3, B + 2, B, B + 2, B + 1 }); }
	}
}
void Dragon(const FWear& W)
{
	if (W.S.deathTime > 0) DyingRays(W); if (W.S.hasBeamOffset) MCCrystal_Beam(W.Out, FVector::ZeroVector, FVector(W.S.beamOffset.x, W.S.beamOffset.y, W.S.beamOffset.z), W.S.ageInTicks, W.C.Light); // healed by a crystal
}
void GuardianBeam(const FWear& W)
{
	if (!W.S.hasBeamOffset) return; const FVector To = FVector(W.S.beamOffset.x - W.S.eyePosition.x, W.S.beamOffset.y - W.S.eyePosition.y, W.S.beamOffset.z - W.S.eyePosition.z), Way = To.GetSafeNormal(); const double Long = To.Size() + 1; const float T = W.S.attackTime, Hot = W.S.attackScale * W.S.attackScale;
	FMCPose P; P.Translate(0, W.S.eyeHeight, 0); P.Rot(YP, UE_DOUBLE_HALF_PI - FMath::Atan2(Way.Z, Way.X)); P.Rot(XP, FMath::Acos(Way.Y)); const FColor Tint((uint8)(64 + 191 * Hot), (uint8)(32 + 191 * Hot), (uint8)(128 - 64 * Hot)); const FVector N = P.Normal(0, 1, 0); FMCModelMesh& Out = W.Out.FindOrAdd(TEXT("mob/guardian/guardian_beam")); const FVector2D Full(240, 240); // from violet to yellow as it charges
	const double Turn = -0.075 * T, V0 = FMath::Fmod(T * 0.5f, 1.0f) - 1, V1 = V0 + Long * 2.5; constexpr double Quarter = UE_DOUBLE_HALF_PI;
	for (const double A : { Turn + 2 * Quarter, Turn + Quarter }) { FVector Q[4] = { On(P, Around(A, 0.2, Long)), On(P, Around(A, 0.2, 0)), On(P, Around(A + 2 * Quarter, 0.2, 0)), On(P, Around(A + 2 * Quarter, 0.2, Long)) }; FVector2D Uv[4] = { { 0.4999, V1 }, { 0.4999, V0 }, { 0, V0 }, { 0, V1 } }; MCVis_Quad(Out, Q, Uv, N, Tint, Full, false); } // two crossed bands
	const double Blink = (int32)FMath::Floor(T) & 1 ? 0 : 0.5; FVector Q[4]; for (int32 I = 0; I < 4; ++I) Q[I] = On(P, Around(Turn + Quarter * (1.5 - I), 0.282, Long)); FVector2D Uv[4] = { { 0.5, Blink + 0.5 }, { 1, Blink + 0.5 }, { 1, Blink }, { 0.5, Blink } }; MCVis_Quad(Out, Q, Uv, N, Tint, Full, false); // and the glare at its end
}
}

void MCGear_MobLayers(const FMCGearCtx& C, const FMCEntityRecord& R, FMCItemMeshes& Out)
{
	static const TMap<FString, void (*)(const FWear&)> Of = { { TEXT("enderman"), Enderman }, { TEXT("villager"), InFoldedArms }, { TEXT("wandering_trader"), InFoldedArms }, { TEXT("witch"), Witch }, { TEXT("fox"), Fox }, { TEXT("panda"), Panda }, { TEXT("dolphin"), Dolphin }, { TEXT("iron_golem"), IronGolem }, { TEXT("snow_golem"), SnowGolem }, { TEXT("mooshroom"), Mooshroom },
		{ TEXT("sulfur_cube"), SulfurCube }, { TEXT("copper_golem"), CopperGolem }, { TEXT("warden"), Warden }, { TEXT("creaking"), Creaking }, { TEXT("breeze"), Breeze }, { TEXT("tropical_fish"), TropicalFish }, { TEXT("player"), Player }, { TEXT("mannequin"), Player }, { TEXT("ender_dragon"), Dragon }, { TEXT("guardian"), GuardianBeam }, { TEXT("elder_guardian"), GuardianBeam } };
	if (const auto* Draw = Of.Find(C.Type)) (*Draw)({ C, R, Out, C.S });
}
