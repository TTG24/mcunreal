// The shapes of the blocks, and the first block on a line.
#include "MCUnreal.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Player/MCPhysics.h"
#include "World/MCBlockRegistry.h"

FMCVoxelShape FMCVoxelShape::Box(double X0, double Y0, double Z0, double X1, double Y1, double Z1) { FMCVoxelShape S; S.C[0] = { X0, X1 }; S.C[1] = { Y0, Y1 }; S.C[2] = { Z0, Z1 }; S.Bits = { 1 }; return S; }
const FMCPhysicsData& FMCPhysicsData::Get() { static const FMCPhysicsData D = [] { FMCPhysicsData N; N.Load(); return N; }(); return D; }
void FMCPhysicsData::Load()
{
	Air.Flags = MCPHYS_AIR; Cube = FMCVoxelShape::Box(0, 0, 0, 1, 1, 1); PowderSnowFalling = FMCVoxelShape::Box(0, 0, 0, 1, 0.9f, 1); ScaffoldUnstableBottom = FMCVoxelShape::Box(0, 0, 0, 1, 0.125, 1);
	const FString Path = FPaths::ProjectContentDir() / TEXT("MCUnreal/Data/mcphysics.bin"); TArray<uint8> B; if (!FFileHelper::LoadFileToArray(B, *Path) || B.Num() < 12 || FMemory::Memcmp(B.GetData(), "MCP1", 4) != 0) { UE_LOG(LogMCUnreal, Error, TEXT("PHYS: cannot load %s (run Tools/java/run_dump_physics.sh)"), *Path); return; }
	int32 At = 4; bool bOk = true; auto Read = [&](auto& V) { if (At + (int32)sizeof(V) > B.Num()) { bOk = false; return; } FMemory::Memcpy(&V, &B[At], sizeof(V)); At += sizeof(V); };
	int32 N = 0; Read(N); Shapes.SetNum(N); for (FMCVoxelShape& S : Shapes) { uint8 Cuts[3] = {}; for (uint8& V : Cuts) Read(V); int32 Cells = 1; for (int32 A = 0; A < 3; ++A) { S.C[A].SetNum(Cuts[A]); for (double& V : S.C[A]) Read(V); Cells *= FMath::Max(Cuts[A] - 1, 0); } S.Bits.SetNumZeroed((Cells + 7) / 8); for (uint8& V : S.Bits) Read(V); }
	N = 0; Read(N); TArray<FMCPhysState> All; All.SetNum(N); for (FMCPhysState& S : All) { Read(S.Collision); Read(S.Outline); Read(S.Friction); Read(S.SpeedFactor); Read(S.JumpFactor); Read(S.Bounce); Read(S.Flags); Read(S.Fluid); Read(S.Amount); Read(S.Falling); Read(S.Special); Read(S.Facing); Read(S.OffsetType); Read(S.MaxOffset); if (!bOk) break; }
	if (!bOk) { UE_LOG(LogMCUnreal, Error, TEXT("PHYS: %s is truncated"), *Path); return; } for (const FMCPhysState& S : All) if (S.Special == MCSP_SCAFFOLDING && (ScaffoldStable.IsEmpty() || Shapes[S.Outline].Bits.Num() < ScaffoldStable.Bits.Num())) ScaffoldStable = Shapes[S.Outline]; // the simplest one is the frame to stand on
	States = MoveTemp(All); UE_LOG(LogMCUnreal, Log, TEXT("PHYS: loaded %d states, %d shapes"), States.Num(), Shapes.Num());
}
FVector FMCPhysicsData::ShapeOffset(const FMCPhysState& S, int32 X, int32 Z) // every place has its own, the same one on every computer
{
	if (!S.OffsetType) return FVector::ZeroVector; uint64 H = (uint64)((int64)(int32)((uint32)X * 3129871u) ^ (int64)Z * 116129781); H = H * H * 42317861 + H * 11; const int64 Seed = (int64)H >> 16; auto Part = [Seed](int32 I) { return (Seed >> 4 * I & 15) / 15.0; }; const double M = S.MaxOffset;
	return FVector(FMath::Clamp((Part(0) - 0.5) / 2, -M, M), S.OffsetType == 2 ? (Part(1) - 1) * 0.2 : 0, FMath::Clamp((Part(2) - 0.5) / 2, -M, M));
}

namespace
{
enum class EBlocks : uint8 { Nothing, Outline, Body }; // what of a block stops a line
EBlocks InTheView(uint32 Id) // for the camera behind the player
{
	const FMCBlockState* B = GMCBlockRegistry.GetState(Id); if (!B) return EBlocks::Body; const FString& N = B->Name; for (const TCHAR* E : { TEXT("glass"), TEXT("glass_pane"), TEXT("copper_grate"), TEXT("copper_bars"), TEXT("iron_bars"), TEXT("powder_snow") }) if (N.EndsWith(E)) return EBlocks::Nothing; // one sees through these
	return N.EndsWith(TEXT("_fence")) || N == TEXT("snow") || N == TEXT("mud") || N == TEXT("soul_sand") ? EBlocks::Outline : EBlocks::Body;
}
int32 FaceOf(int32 Axis, bool bHigh) { static const int32 Low[] = { 4, 0, 2 }; return Low[Axis] + bHigh; } // west 4, down 0, north 2
}

FMCOutlineHit MCPhys_ClipOutline(const FMCPhysWorld& W, const FVector& From, const FVector& To, int32 Mode)
{
	FMCOutlineHit H; const FMCPhysicsData& D = FMCPhysicsData::Get(); const FVector Way = To - From; if (Way.IsZero() || !D.IsLoaded()) return H; double Best = 1; bool bAny = false;
	auto Meet = [&](const FIntVector& C) // the box of this block that the line enters first
	{
		const uint32 Id = W.GetState(C.X, C.Y, C.Z); if (!Id) return false; const FMCPhysState& S = D.State(Id); const EBlocks By = Mode == 1 ? InTheView(Id) : Mode ? EBlocks::Body : EBlocks::Outline; if (By == EBlocks::Nothing) return false; const bool bLine = By == EBlocks::Outline; const FMCVoxelShape& V = bLine ? D.Outline(Id) : D.Shape(S.Collision); if (V.IsEmpty()) return false;
		FVector O(C); if (S.Has(bLine ? MCPHYS_OUTLINE_OFFSET : MCPHYS_COLLISION_OFFSET)) O += FMCPhysicsData::ShapeOffset(S, C.X, C.Z); const FVector Near = From + Way * 0.001 - O, Size = Way.GetAbs();
		for (int32 X = 0; X + 1 < V.C[0].Num(); ++X) for (int32 Y = 0; Y + 1 < V.C[1].Num(); ++Y) for (int32 Z = 0; Z + 1 < V.C[2].Num(); ++Z) if (V.IsFull(X, Y, Z))
		{
			const FVector Lo(V.C[0][X], V.C[1][Y], V.C[2][Z]), Hi(V.C[0][X + 1], V.C[1][Y + 1], V.C[2][Z + 1]); bool bIn = true; for (int32 A = 0; A < 3; ++A) bIn &= Near[A] >= Lo[A] && Near[A] < Hi[A];
			if (bIn) { const int32 A = Size.Y >= Size.X && Size.Y >= Size.Z ? 1 : Size.X > Size.Z ? 0 : 2; H = { true, true, C.X, C.Y, C.Z, FaceOf(A, Way[A] <= 0), Near + O }; return true; } // it starts inside
			double In = -MAX_dbl, Out = MAX_dbl; int32 Axis = 0; for (int32 A = 0; A < 3; ++A) { const double P = From[A] - O[A]; if (FMath::Abs(Way[A]) < 1e-7) { if (P < Lo[A] - 1e-7 || P > Hi[A] + 1e-7) Out = -MAX_dbl; continue; } const double T0 = ((Way[A] > 0 ? Lo[A] : Hi[A]) - P) / Way[A], T1 = ((Way[A] > 0 ? Hi[A] : Lo[A]) - P) / Way[A]; if (T0 > In) { In = T0; Axis = A; } Out = FMath::Min(Out, T1); }
			if (In > 0 && In < Best && In <= Out + 1e-7) { Best = In; bAny = true; H = { true, false, C.X, C.Y, C.Z, FaceOf(Axis, Way[Axis] < 0), From + Way * In }; }
		}
		return bAny;
	};
	FIntVector C(FMath::FloorToInt32(From.X), FMath::FloorToInt32(From.Y), FMath::FloorToInt32(From.Z)); FVector Next, Each; for (int32 A = 0; A < 3; ++A) { Each[A] = Way[A] == 0 ? MAX_dbl : 1 / FMath::Abs(Way[A]); Next[A] = Way[A] == 0 ? MAX_dbl : (Way[A] > 0 ? C[A] + 1 - From[A] : From[A] - C[A]) * Each[A]; } // from block to block along the line
	while (!Meet(C)) { const int32 A = Next.X < Next.Y ? (Next.X < Next.Z ? 0 : 2) : Next.Y < Next.Z ? 1 : 2; if (Next[A] > 1 + 1e-7) return FMCOutlineHit(); C[A] += Way[A] > 0 ? 1 : -1; Next[A] += Each[A]; } return H;
}
