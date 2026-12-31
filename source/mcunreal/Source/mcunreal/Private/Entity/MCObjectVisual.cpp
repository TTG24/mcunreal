#include "Entity/MCObjectVisual.h"
#include "Entity/MCEntityGaps.h"
#include "Entity/MCEntityKeys.generated.h"
#include "Entity/MCEntityStore.h"
#include "Net/MCBuffer.h"
#include "World/MCItemModels.h"
#include "World/MCPackItems.h"

namespace
{
enum class ELook : uint8 { Item, Rocket, Arrow, Trident, Knot, Fangs, Crystal, Bullet, Skull, Spit, Wind, Orb, Dragonfire };
struct FLook { ELook Kind; const TCHAR* Shows; const char* Model = nullptr; const char* Layer = nullptr; float Size = 1; bool bBright = false; }; // Shows: an item, or the picture on its model
const FLook* LookOf(const FString& Type)
{
	using L = ELook; static const TMap<FString, FLook> All = { { TEXT("egg"), { L::Item, TEXT("egg") } }, { TEXT("snowball"), { L::Item, TEXT("snowball") } }, { TEXT("ice_ball"), { L::Item, TEXT("ice_ball") } }, { TEXT("ender_pearl"), { L::Item, TEXT("ender_pearl") } }, { TEXT("experience_bottle"), { L::Item, TEXT("experience_bottle") } }, { TEXT("splash_potion"), { L::Item, TEXT("splash_potion") } }, { TEXT("lingering_potion"), { L::Item, TEXT("lingering_potion") } },
		{ TEXT("eye_of_ender"), { L::Item, TEXT("ender_eye"), nullptr, nullptr, 1, true } }, { TEXT("fireball"), { L::Item, TEXT("fire_charge"), nullptr, nullptr, 3, true } }, { TEXT("small_fireball"), { L::Item, TEXT("fire_charge"), nullptr, nullptr, 0.75f, true } }, { TEXT("firework_rocket"), { L::Rocket, TEXT("firework_rocket") } },
		{ TEXT("arrow"), { L::Arrow, TEXT("projectiles/arrow"), "ArrowModel", "arrow#main" } }, { TEXT("spectral_arrow"), { L::Arrow, TEXT("projectiles/arrow_spectral"), "ArrowModel", "arrow#main" } }, { TEXT("trident"), { L::Trident, TEXT("trident/trident"), "TridentModel", "trident#main" } }, { TEXT("leash_knot"), { L::Knot, TEXT("lead_knot/lead_knot"), "LeashKnotModel", "leash_knot#main" } }, { TEXT("evoker_fangs"), { L::Fangs, TEXT("illager/evoker_fangs"), "EvokerFangsModel", "evoker_fangs#main" } },
		{ TEXT("end_crystal"), { L::Crystal, TEXT("end_crystal/end_crystal"), "EndCrystalModel", "end_crystal#main" } }, { TEXT("shulker_bullet"), { L::Bullet, TEXT("shulker/spark"), "ShulkerBulletModel", "shulker_bullet#main", 1, true } }, { TEXT("wither_skull"), { L::Skull, TEXT("wither/wither"), "SkullModel", "wither_skull#main", 1, true } }, { TEXT("llama_spit"), { L::Spit, TEXT("llama/llama_spit"), "LlamaSpitModel", "llama_spit#main" } },
		{ TEXT("wind_charge"), { L::Wind, TEXT(""), "WindChargeModel", "wind_charge#main" } }, { TEXT("breeze_wind_charge"), { L::Wind, TEXT(""), "WindChargeModel", "wind_charge#main" } }, { TEXT("experience_orb"), { L::Orb, TEXT("experience/experience_orb") } }, { TEXT("dragon_fireball"), { L::Dragonfire, TEXT("enderdragon/dragon_fireball"), nullptr, nullptr, 2, true } } };
	return All.Find(Type);
}
void Card(FMCModelMesh& Out, const FMCPose& P, double Low, const FBox2D& Uv, const FColor& Tint, const FVector2D& Light) // a square of one block, facing P's front; Low: its lower edge
{
	const FVector Q[4] = { P.Point(-0.5, Low, 0), P.Point(0.5, Low, 0), P.Point(0.5, Low + 1, 0), P.Point(-0.5, Low + 1, 0) }; const FVector2D T[4] = { { Uv.Min.X, Uv.Max.Y }, Uv.Max, { Uv.Max.X, Uv.Min.Y }, Uv.Min }; MCVis_Quad(Out, Q, T, P.Normal(0, 1, 0), Tint, Light, true);
}
void Orb(const FMCVisualCtx& Ctx, FMCItemMeshes& Out) // eleven sizes on one sheet, green with a slow wave of yellow and blue
{
	static const int32 Worth[] = { 3, 7, 17, 37, 73, 149, 307, 617, 1237, 2477 }; const int32 I = Algo::UpperBound(Worth, Ctx.Int(MCKey::ExperienceOrb::DATA_VALUE)); const FVector2D Lo(I % 4 / 4.0, I / 4 / 4.0); const float T = Ctx.Age / 2; auto Wave = [](float V, float High) { return (uint8)((FMath::Sin(V) + 1) * High * 255); };
	FMCPose P; P.Translate(0, 0.1, 0); P.Turn(Ctx.Camera); P.Scale(0.3, 0.3, 0.3); Card(Out.FindOrAdd(TEXT("mob/experience/experience_orb|a")), P, -0.25, FBox2D(Lo, Lo + FVector2D(0.25)), FColor(Wave(T, 0.5f), 255, Wave(T + UE_PI * 4 / 3, 0.1f), 128), FVector2D(FMath::Min(Ctx.Light.X + 7 * 16, 240.0), Ctx.Light.Y));
}
}

float MCCrystal_Bob(float Age) { const float H = FMath::Sin(Age * 0.2f) / 2 + 0.5f; return (H * H + H) * 0.4f - 1.4f; }
void MCCrystal_Beam(FMCItemMeshes& Out, const FVector& From, const FVector& Way, float Age, const FVector2D& Light) // a pipe of eight sides, thin and dark where it begins, its picture runs along it
{
	const double Long = Way.Size(); const float Runs = Age * 0.01f; FMCPose P; P.Translate(From.X, From.Y + 2, From.Z); P.Rot(YP, -FMath::Atan2(Way.Z, Way.X) - UE_DOUBLE_HALF_PI); P.Rot(XP, -FMath::Atan2(FVector2D(Way.X, Way.Z).Size(), Way.Y) - UE_DOUBLE_HALF_PI);
	FMCModelMesh& M = Out.FindOrAdd(TEXT("mob/end_crystal/end_crystal_beam|t")); const FVector N = P.Normal(0, -1, 0); auto Rim = [&](int32 I, double R, double Z) { const double A = I * UE_DOUBLE_PI / 4; return P.Point(FMath::Sin(A) * R, FMath::Cos(A) * R, Z); };
	for (int32 I = 0; I < 8; ++I) { const FVector Q[4] = { Rim(I, 0.15, 0), Rim(I, 0.75, Long), Rim(I + 1, 0.75, Long), Rim(I + 1, 0.15, 0) }; const double U0 = I / 8.0, U1 = U0 + 0.125, V0 = -Runs, V1 = Long / 32 - Runs; const FVector2D Uv[4] = { { U0, V0 }, { U0, V1 }, { U1, V1 }, { U1, V0 } }; const int32 B = M.P.Num(); MCVis_Quad(M, Q, Uv, N, FColor::White, Light, true); M.C[B] = M.C[B + 3] = FColor(0, 0, 0, 255); }
}

bool FMCObjectVisual::Handles(const FString& Type) { return LookOf(Type) != nullptr; }
void FMCObjectVisual::Event(uint8 Id) { if (Id == 4 && !Bites) Bites = 1; }
void FMCObjectVisual::Tick(const FMCEntityRecord& R)
{
	if (Shakes > 0) --Shakes; if (R.TypeName.EndsWith(TEXT("arrow"))) { const FMCMetaValue* V = R.Metadata.Find(MCKey::AbstractArrow::IN_GROUND); const bool bNow = V && V->IntVal; if (bNow && !bStuck && Ticks > 0) Shakes = 6; bStuck = bNow; } if (Bites) ++Bites; ++Ticks;
}
void FMCObjectVisual::Emit(const FMCVisualCtx& Ctx, FMCItemMeshes& Out)
{
	const FLook* Look = LookOf(Ctx.Type); if (!Look) return; const FVector2D Light = MCVis_Light(Ctx.Light, Look->bBright); if (Look->Model && !Model) Model = mcm::MakeModel(Look->Model, Look->Layer); if (Look->Model && !Model) return;
	FMCPose P; mcm::RenderState S; S.partialTicks = Ctx.Partial; S.ageInTicks = Ctx.Age; S.yRot = Ctx.YRot; S.xRot = Ctx.XRot; auto Show = [&](const TCHAR* Skin, bool bSoft = false) { Model->Animate(S); MCVis_Part(*Model->root, P, FString(TEXT("mob/")) + Skin, bSoft, Light, Out); }; auto Along = [&](float Tilt) { P.Deg(YP, Ctx.YRot - 90); P.Deg(ZP, Ctx.XRot + Tilt); }; // points where it flies
	switch (Look->Kind)
	{
	case ELook::Item: case ELook::Rocket:
	{
		const bool bRocket = Look->Kind == ELook::Rocket; const FMCMetaValue* V = Ctx.R ? Ctx.R->Metadata.Find(bRocket ? MCKey::FireworkRocketEntity::DATA_ID_FIREWORKS_ITEM : MCKey::ThrowableItemProjectile::DATA_ITEM_STACK) : nullptr; const FMCItemTints Tint = V && V->Item ? MCPackItem_Tints(*V->Item) : FMCItemTints(); const int32 Id = V && V->Stack() ? V->Item->ItemId : MCItemModels::IdOf(Look->Shows);
		P.Scale(Look->Size, Look->Size, Look->Size); P.Turn(Ctx.Camera); if (bRocket && Ctx.Int(MCKey::FireworkRocketEntity::DATA_SHOT_AT_ANGLE)) { P.Deg(ZP, 180); P.Deg(YP, 180); P.Deg(XP, 90); } if (Id > 0) MCItemModels::Emit(Id, EMCItemContext::Ground, P, Light, Out, FVector::ZeroVector, 255, &Tint); break;
	}
	case ELook::Arrow: { Along(0); if (const float Left = Shakes - Ctx.Partial; Left > 0) P.Deg(ZP, -FMath::Sin(Left * 3) * Left); Show(Ctx.Type == TEXT("arrow") && Ctx.Int(MCKey::Arrow::ID_EFFECT_COLOR, -1) > 0 ? TEXT("projectiles/arrow_tipped") : Look->Shows); break; }
	case ELook::Trident: Along(90); Show(Look->Shows); if (Ctx.Int(MCKey::ThrownTrident::ID_FOIL)) MCGaps_TridentGlint(*Model->root, P, Light, Out); break;
	case ELook::Knot: P.Scale(-1, -1, 1); Show(Look->Shows); break;
	case ELook::Fangs: if (!Bites) break; S.biteProgress = FMath::Clamp((Bites - 1 + Ctx.Partial) / 20, 0.0f, 1.0f); if (S.biteProgress <= 0) break; P.Deg(YP, 90 - (Ctx.R ? Ctx.R->Yaw : 0)); P.Scale(-1, -1, 1); P.Translate(0, -1.501, 0); Show(Look->Shows); break;
	case ELook::Crystal:
		S.ageInTicks = Ticks + Ctx.Partial; S.showsBottom = Ctx.Int(MCKey::EndCrystal::DATA_SHOW_BOTTOM, 1) != 0; P.Scale(2, 2, 2); P.Translate(0, -0.5, 0); Show(Look->Shows);
		if (const FMCMetaValue* V = Ctx.R ? Ctx.R->Metadata.Find(MCKey::EndCrystal::DATA_BEAM_TARGET) : nullptr; V && V->IntVal) { int32 X, Y, Z; FMCReader::UnpackBlockPos(V->LongVal, X, Y, Z); const FVector To = FVector(X + 0.5, Y + 0.5, Z + 0.5) - Ctx.At; MCCrystal_Beam(Out, To, FVector(0, MCCrystal_Bob(S.ageInTicks), 0) - To, S.ageInTicks, Light); } break;
	case ELook::Bullet:
	{
		const float T = Ctx.Age * 0.1f; P.Translate(0, 0.15, 0); P.Deg(YP, FMath::Sin(T) * 180); P.Deg(XP, FMath::Cos(T) * 180); P.Deg(ZP, FMath::Sin(T * 1.5f) * 360); P.Scale(-0.5, -0.5, 0.5); Show(Look->Shows); P.Scale(1.5, 1.5, 1.5); // and a faint shell around it
		FMCModelMesh& Shell = Out.FindOrAdd(TEXT("mob/shulker/spark|a")); MCModel_Emit(*Model->root, P, FColor::White, 38, 0, Shell); while (Shell.L.Num() < Shell.P.Num()) Shell.L.Add(Light); break;
	}
	case ELook::Skull: S.isDangerous = Ctx.Int(MCKey::WitherSkull::DATA_DANGEROUS) != 0; P.Scale(-1, -1, 1); Show(S.isDangerous ? TEXT("wither/wither_invulnerable") : Look->Shows, true); break;
	case ELook::Spit: P.Translate(0, 0.15, 0); Along(0); Show(Look->Shows); break;
	case ELook::Wind: Model->Animate(S); MCGaps_WindCharge(*Model->root, P, Ctx.Age, Light, Out); break;
	case ELook::Orb: Orb(Ctx, Out); break;
	case ELook::Dragonfire: P.Scale(2, 2, 2); P.Turn(Ctx.Camera); Card(Out.FindOrAdd(TEXT("mob/enderdragon/dragon_fireball")), P, -0.25, FBox2D(FVector2D(0), FVector2D(1)), FColor::White, Light); break;
	}
}
