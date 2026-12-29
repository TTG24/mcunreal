// How far away things can still be seen: big ones farther than small ones.
#include "Entity/MCBabyDims.h"
#include "Entity/MCEntityKeys.generated.h"
#include "Entity/MCEntityStore.h"
#include "Player/MCOptions.h"
#include "World/MCEnvironment.h"

namespace
{
constexpr double Reach = 64, Everywhere = 0; double ByOption = 1; // Reach: blocks for something with the size of one block
struct FFar { double Grow = 1, Fixed = -1; bool bOption = true, bHidesNew = false; }; // Grow: counts as so many times its size; Fixed: this far, whatever its size; bHidesNew: not at once, or it would fill the view of who threw it
const FFar* FarOf(const FString& T)
{
	static const TMap<FString, FFar> All = [] { TMap<FString, FFar> M; auto Put = [&M](const TCHAR* Names, const FFar& F) { TArray<FString> N; FString(Names).ParseIntoArray(N, TEXT(" ")); for (const FString& S : N) M.Add(S, F); }; Put(TEXT("trident phantom"), { 1, Everywhere }); Put(TEXT("player arrow spectral_arrow"), { 10 }); Put(TEXT("item_frame glow_item_frame"), { 1, 1024 }); Put(TEXT("lightning_bolt"), { 1, 64 }); Put(TEXT("leash_knot"), { 1, 32, false }); Put(TEXT("firework_rocket fishing_bobber"), { 1, 64, false }); Put(TEXT("shulker_bullet"), { 1, 128, false }); Put(TEXT("armor_stand wither_skull dragon_fireball breeze_wind_charge"), { 4, -1, false }); Put(TEXT("eye_of_ender snowball egg ender_pearl ice_ball experience_bottle splash_potion lingering_potion wind_charge fireball small_fireball"), { 4, -1, false, true }); return M; }(); return All.Find(T);
}
double SizeOf(const FMCEntityRecord& R, const FString& T) { if (T == TEXT("painting") || T == TEXT("shulker")) if (FVector Lo, Hi; MCEntity_WorldBox(R, Lo, Hi)) return (Hi - Lo).Dot(FVector::OneVector) / 3; const FVector2f B = MCEntity_Box(R, T); return (B.X * 2.0 + B.Y) / 3; }
int32 Says(const FMCEntityRecord& R, int32 Key) { const FMCMetaValue* V = R.Metadata.Find(Key); return V ? V->IntVal : 0; }
}
double MCEntity_GetViewScale() { return ByOption; }
void MCEntity_UpdateViewScale() { ByOption = FMath::Clamp(FMCEnvironment::Get().RenderDistance / 8.0, 1.0, 2.5) * GMCOptions.Get(TEXT("entityDistanceScaling")); }
bool MCEntity_ShouldRenderAtSqrDistance(const FMCEntityRecord& R, const FString& T, double DistanceSqr, int32 TickCount)
{
	static const FFar Usual; const FFar* F = FarOf(T); if (!F) F = &Usual; if (F->Fixed == Everywhere || (T == TEXT("end_crystal") && Says(R, MCKey::EndCrystal::DATA_BEAM_TARGET))) return true; if (F->bHidesNew && TickCount < 2 && DistanceSqr < 3.5 * 3.5) return false; if (T == TEXT("firework_rocket") && Says(R, MCKey::FireworkRocketEntity::DATA_ATTACHED_TO_TARGET)) return false;
	double Far = F->Fixed; if (T.EndsWith(TEXT("_display"))) { const FMCMetaValue* V = R.Metadata.Find(MCKey::Display::DATA_VIEW_RANGE_ID); Far = Reach * (V && V->Floats.Num() ? V->Floats[0] : 1); } else if (Far < 0) { const double Size = SizeOf(R, T); Far = Reach * F->Grow * (FMath::IsNaN(Size) || (Size == 0 && T == TEXT("armor_stand")) ? 1 : Size); } if (F->bOption) Far *= ByOption; return DistanceSqr < Far * Far;
}
