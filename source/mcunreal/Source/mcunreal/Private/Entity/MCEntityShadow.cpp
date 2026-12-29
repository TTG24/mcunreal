#include "Entity/MCEntityShadow.h"
#include "Engine/World.h"
#include "Entity/MCVisualCtx.h"
#include "Player/MCOptions.h"
#include "Player/MCPhysics.h"
#include "Render/MCLook.h"
#include "World/MCBlockRegistry.h"
#include "World/MCEnvironment.h"
#include "World/MCWorldManager.h"

float MCEntityShadow_Radius(const FString& TypeName, bool bBaby, float Scale)
{
	static const TMap<FString, float> Wide = []
	{
		TMap<FString, float> M; const TPair<float, const TCHAR*> Rows[] = { { 0.14f, TEXT("tadpole") }, { 0.15f, TEXT("tropical_fish experience_orb item") }, { 0.25f, TEXT("bat slime magma_cube sulfur_cube") }, { 0.3f, TEXT("chicken cod endermite frog parrot rabbit silverfish vex") }, { 0.4f, TEXT("allay armadillo bee cat fox ocelot salmon") },
			{ 0.5f, TEXT("axolotl blaze bogged breeze copper_golem creeper drowned enderman evoker frostbite guardian husk illusioner parched piglin piglin_brute pillager player mannequin skeleton snow_golem stray strider villager vindicator wandering_trader witch wither_skeleton wolf zombie zombie_villager zombified_piglin end_crystal ender_dragon falling_block tnt") }, { 0.56f, TEXT("cave_spider") }, { 0.6f, TEXT("creaking") },
			{ 0.7f, TEXT("camel camel_husk cow dolphin glow_squid goat hoglin iron_golem llama mooshroom nautilus pig sheep squid trader_llama turtle zoglin zombie_nautilus minecart") }, { 0.75f, TEXT("donkey horse mule phantom skeleton_horse zombie_horse") }, { 0.8f, TEXT("spider boat raft") }, { 0.9f, TEXT("panda polar_bear warden") }, { 1, TEXT("wither") }, { 1.1f, TEXT("ravager sniffer") }, { 1.2f, TEXT("elder_guardian") }, { 1.5f, TEXT("ghast") }, { 2, TEXT("happy_ghast") }, { 3, TEXT("giant") } };
		for (const auto& R : Rows) { TArray<FString> L; FString(R.Value).ParseIntoArray(L, TEXT(" ")); for (const FString& N : L) M.Add(N, R.Key); } return M;
	}();
	FString Type = TypeName; Type.RemoveFromStart(TEXT("minecraft:")); if (Type == TEXT("pufferfish")) return 0.1f + 0.1f * Scale; for (const TCHAR* Sort : { TEXT("boat"), TEXT("raft"), TEXT("minecart") }) if (Type.EndsWith(Sort)) Type = Sort;
	if (bBaby) Scale *= Type == TEXT("strider") || Type == TEXT("villager") ? 0.5f : Type == TEXT("turtle") ? 0.83f : 1; return Wide.FindRef(Type) * Scale;
}

void MCEntityShadow_Draw(const UWorld* World, const FVector& At, const FVector& Eye, float Radius, float Strength, FMCModelMesh& Out)
{
	const UMCWorldManager* WM = World ? World->GetSubsystem<UMCWorldManager>() : nullptr; const FMCPhysicsData& Data = FMCPhysicsData::Get(); const double R = FMath::Min(Radius, 32.0f), Strong = Strength * (1 - FVector::DistSquared(At, Eye) / 256); if (R <= 0 || Strong <= 0 || !WM || !Data.IsLoaded() || GMCOptions.Get(TEXT("entityShadows")) < 0.5 || MCLook_On()) return; // gone sixteen blocks away
	const FMCEnvironment& Env = FMCEnvironment::Get(); const bool bSky = Env.HasSkyLight(); auto Whole = [](const FMCVoxelShape& S) { if (S.IsEmpty()) return false; for (const TArray<double>& Axis : S.C) if (Axis[0] != 0 || Axis.Last() != 1) return false; for (int32 I = (S.C[0].Num() - 1) * (S.C[1].Num() - 1) * (S.C[2].Num() - 1); I-- > 0;) if (!(S.Bits[I >> 3] >> (I & 7) & 1)) return false; return true; };
	const int32 Low = FMath::FloorToInt32(At.Y - FMath::Min(2 * Strong - 1, R)), High = FMath::FloorToInt32(At.Y); for (int32 X = FMath::FloorToInt32(At.X - R); X <= FMath::FloorToInt32(At.X + R); ++X) for (int32 Z = FMath::FloorToInt32(At.Z - R); Z <= FMath::FloorToInt32(At.Z + R); ++Z) for (int32 Y = Low; Y <= High; ++Y)
	{
		const int32 Light = FMath::Max<int32>(WM->GetBlockLight(X, Y, Z), bSky ? WM->GetSkyLight(X, Y, Z) : 0); if (Light <= 3) continue; const uint32 Ground = WM->GetStateId(X, Y - 1, Z); constexpr uint32 Unseen = 32; if (const FMCBlockState* B = GMCBlockRegistry.GetState(Ground); (B && (B->Flags & Unseen)) || !Whole(Data.Shape(Data.State(Ground).Collision))) continue; // only on full blocks
		const double L = Light / 15.0, Bright = FMath::Lerp((double)Env.AmbientLight(), 1.0, L / (4 - 3 * L)), Dark = FMath::Clamp((Strong - (At.Y - Y) / 2) / 2 * Bright, 0.0, 1.0); const double X0 = FMath::Max(X - At.X, -R), X1 = FMath::Min(X + 1 - At.X, R), Z0 = FMath::Max(Z - At.Z, -R), Z1 = FMath::Min(Z + 1 - At.Z, R); if (X0 >= X1 || Z0 >= Z1) continue;
		const FVector2D On[4] = { { X0, Z0 }, { X0, Z1 }, { X1, Z1 }, { X1, Z0 } }; FVector P[4]; FVector2D Uv[4]; for (int32 I = 0; I < 4; ++I) { const FVector V(On[I].X, Y - At.Y, On[I].Y); P[I] = V + (Eye - At - V) / 2048 + FVector(0, 0.002, 0); Uv[I] = FVector2D(0.5) - On[I] / (2 * R); } MCVis_Quad(Out, P, Uv, FVector(0, 1, 0), FColor(255, 255, 255, (uint8)(Dark * 255)), FVector2D(240, 240), false); // a little closer to the eye than the block
	}
}
