// The thin black lines around the block one looks at.
#include "Render/MCPiles.h"
#include "World/MCBlockFx.h"
#include "Engine/World.h"
#include "MCUltra.h"
#include "Player/MCOptions.h"
#include "Player/MCPhysics.h"
#include "Render/MCGizmo.h"
#include "Render/MCLook.h"
#include "World/MCBlockRegistry.h"
#include "World/MCModels.h"
#include "World/MCWorldManager.h"

namespace
{
FIntVector Block; uint32 State = 0; double When = -1; constexpr double Dry = -1e9;
double WaterOver(const UWorld* W, const FVector& Eye) // ULTRA bends the sight at the surface of water (MCUltraRT.usf), so the lines are bent the same way. The height of the surface over the block, Dry when the eye is not above it
{
	const UMCWorldManager* Map = MCUltra_On() && MCLook_On() && GMCOptions.Get(TEXT("highContrastBlockOutline")) <= 0 ? W->GetSubsystem<UMCWorldManager>() : nullptr; if (!Map) return Dry; auto Wet = [Map](int32 X, int32 Y, int32 Z) { return FMCModelStore::Get().State(Map->GetStateId(X, Y, Z)).Fluid == 1; }; int32 Y = Block.Y + 1; if (!Wet(Block.X, Y, Block.Z)) return Dry; while (Y < Block.Y + 40 && Wet(Block.X, Y + 1, Block.Z)) ++Y;
	const double Top = Y + 8 / 9.0; const FIntVector In(FMath::FloorToInt32(Eye.X), FMath::FloorToInt32(Eye.Y), FMath::FloorToInt32(Eye.Z)); return Eye.Y < Top + 0.04 || Wet(In.X, In.Y, In.Z) ? Dry : Top; // also when only the eye is in water, under a rock for example
}
FVector Bent(const FVector& P, double High) // P: from the eye, z up; High: of the eye over the water. Where the ray to P meets the water
{
	const double Deep = -High - P.Z, Far = P.Size2D(); if (Deep <= 0) return P; constexpr double Index = 1.33, Over = 0.96; if (Far < 1e-3) return P * (High * Over / FMath::Max(-P.Z, 1e-3)); double Lo = 0, Hi = Far; for (int32 I = 0; I < 24; ++I) { const double X = (Lo + Hi) / 2, In = X / FMath::Sqrt(X * X + High * High), Out = (Far - X) / FMath::Sqrt(FMath::Square(Far - X) + Deep * Deep); (In < Index * Out ? Lo : Hi) = X; } const double K = (Lo + Hi) / 2 / Far; return FVector(P.X * K, P.Y * K, -High) * Over;
}
}
namespace MCBlockFx
{
void SetOutline(const FIntVector& At, uint32 Id)
{
	if (GMCPlayer.bSpectator) // they only see it on blocks that open
	{
		static const TSet<FString> Opens = { TEXT("chest"), TEXT("barrel"), TEXT("box"), TEXT("furnace"), TEXT("smoker"), TEXT("hopper"), TEXT("dispenser"), TEXT("dropper"), TEXT("stand"), TEXT("table"), TEXT("crafter"), TEXT("lectern"), TEXT("beacon"), TEXT("anvil"), TEXT("grindstone"), TEXT("stonecutter"), TEXT("loom"), TEXT("portal"), TEXT("gateway") }; const FMCBlockState* S = GMCBlockRegistry.GetState(Id); if (!S) return; int32 I; const FString Last = S->Name.FindLastChar('_', I) ? S->Name.Mid(I + 1) : S->Name; if (!Opens.Contains(Last) || S->Name == TEXT("fletching_table")) return;
	}
	Block = At; State = Id; When = FPlatformTime::Seconds();
}
void DrawOutline(UWorld* W)
{
	constexpr double TwoTicks = 0.11; static bool bShown = false; const bool bOn = State && FPlatformTime::Seconds() - When < TwoTicks; if (!bOn) { if (bShown && W) FMCGizmoDraw::Hide(W, EMCGizmo::Outline); bShown = false; return; } FMCGizmoDraw G; if (!G.Begin(W)) return; bShown = true;
	const FMCPhysicsData& D = FMCPhysicsData::Get(); const FMCVoxelShape& S = D.Outline(State); const FMCPhysState& P = D.State(State); const FVector Off = FVector(Block) + (P.Has(MCPHYS_OUTLINE_OFFSET) ? FMCPhysicsData::ShapeOffset(P, Block.X, Block.Z) : FVector::ZeroVector); double Top = 0; for (int32 Y = S.IsEmpty() ? -1 : S.C[1].Num() - 2; Y >= 0 && Top == 0; --Y) for (int32 X = 0; X + 1 < S.C[0].Num(); ++X) for (int32 Z = 0; Z + 1 < S.C[2].Num(); ++Z) if (S.IsFull(X, Y, Z)) Top = S.C[1][Y + 1]; /* the list of heights may go on over the last full one */ const bool bSnow = Top > 0 && Top < 1; const double Lift = S.IsEmpty() ? 0 : MCPiles::Over(Block.X, bSnow ? Block.Y : Block.Y + 1, Block.Z); /* what lies on it would hide the upper edges */ auto Corner = [&](const FIntVector& I) { const double Y = S.C[1][I.Y]; return Off + FVector(S.C[0][I.X], Y + (Lift > 0 && Y >= Top ? Lift + 0.005 : 0), S.C[2][I.Z]); };
	const double Water = WaterOver(W, G.Eye); TFunction<bool(const FIntVector&, int32, int32)> Seen; if (Water != Dry)
	{
		G.Bend = [High = (G.Eye.Y - Water) * 100](const FVector& Q) { return Bent(Q, High); }; Seen = [&](const FIntVector& I, int32 Axis, int32 Around) { if (FMath::CountBits((uint64)Around) != 1) return true; const FVector To = G.Eye - Corner(I); return !(To[(Axis + 1) % 3] * (Around & 5 ? -1 : 1) <= 0 && To[(Axis + 2) % 3] * (Around & 3 ? -1 : 1) <= 0); }; // bent lines lie on the water, where nothing hides those behind the block
	}
	if (!S.IsEmpty()) MCGizmo_Edges(FIntVector(S.C[0].Num() - 1, S.C[1].Num() - 1, S.C[2].Num() - 1), [&S](const FIntVector& I) { return S.IsFull(I.X, I.Y, I.Z); }, [&](const FIntVector& A, const FIntVector& B) { G.Line(Corner(A), Corner(B), 0x66000000); }, Seen); G.End(W, EMCGizmo::Outline);
}
}
