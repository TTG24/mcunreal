#include "Entity/MCEntityFlames.h"
#include "Entity/MCEntityKeys.generated.h"
#include "Gui/MCHud.h"
#include "World/MCEnvironment.h"

bool MCFlame_IsBurning(const FMCVisualCtx& Ctx)
{
	static const TSet<FString> Fireproof = { TEXT("area_effect_cloud"), TEXT("blaze"), TEXT("ender_dragon"), TEXT("end_crystal"), TEXT("ghast"), TEXT("magma_cube"), TEXT("shulker"), TEXT("strider"), TEXT("tnt"), TEXT("vex"), TEXT("warden"), TEXT("wither"), TEXT("wither_skeleton"), TEXT("zoglin"), TEXT("zombified_piglin") };
	return (Ctx.Int(MCKey::Entity::DATA_SHARED_FLAGS_ID) & 1) && !Fireproof.Contains(Ctx.Type) && !(Ctx.Type == TEXT("creaking") && Ctx.Int(MCKey::Creaking::HOME_POS)); // a creaking with a heart does not burn
}
bool MCFlame_Display(const FMCVisualCtx& Ctx)
{
	const FMCTabList::FEntry* E = Ctx.Type == TEXT("player") && Ctx.R ? GMCHud.Tab.Known(Ctx.R->Uuid) : nullptr; return MCFlame_IsBurning(Ctx) && Ctx.Type != TEXT("falling_block") && !(E && E->GameMode == 3); // not on spectators
}
void MCFlame_Emit(const FMCVisualCtx&, float Width, float Height, float CameraYaw, FMCItemMeshes& Out) // sheets of fire one above the other, each smaller and closer to the camera, turned towards it
{
	const double Size = Width * 1.4; if (Size <= 0) return; const double High = Height / Size, Yaw = FMath::DegreesToRadians(CameraYaw); const FVector Right(-FMath::Cos(Yaw), 0, -FMath::Sin(Yaw)), Near(FMath::Sin(Yaw), 0, -FMath::Cos(Yaw)); const int32 Now = (int32)(FMCEnvironment::Get().GetGameTime() % 32), N = FMath::CeilToInt32(High / 0.45 - 1e-6); double Half = 0.5;
	for (int32 I = 0; I < N; ++I, Half *= 0.9)
	{
		const bool bOther = I & 1, bMirror = !(I & 2); const float V = (bOther ? Now : (Now + 16) % 32) / 32.0f; const FVector Low = FVector(0, 0.45 * I, 0) + Near * (0.3 - 0.02 * (int32)High - 0.03 * I); // two fires half a round apart take turns
		auto At = [&](double Side, double Up) { return (Low + Right * Side * Half + FVector(0, Up, 0)) * Size; }; FVector P[4] = { At(-1, 0), At(1, 0), At(1, 1.4), At(-1, 1.4) }; const float L = bMirror ? 0 : 1, R = 1 - L; const FVector2D Uv[4] = { { L, V + 1 / 32.0f }, { R, V + 1 / 32.0f }, { R, V }, { L, V } };
		MCVis_Quad(Out.FindOrAdd(bOther ? TEXT("block/fire_1") : TEXT("block/fire_0")), P, Uv, FVector(0, 1, 0), FColor::White, FVector2D(240, 240), false);
	}
}
