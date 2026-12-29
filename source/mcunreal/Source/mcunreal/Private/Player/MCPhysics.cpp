#include "Player/MCPhysics.h"
#include "World/MCBlockRegistry.h" // block names: MCPhys_VisualKind
#include "MCUnreal.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "World/MCBlockFx.h"
#include "Render/MCWeather.h"        // FMCWeaRandom
#include "Sound/MCSoundLoops.h"      // MCSound_Random
#include "Sound/MCSoundManager.h"
#include "World/MCItemModels.h" // MCItemModels::IdOf — the elytra registry id for CanGlideUsing
#include "Player/MCOptions.h"   // GMCOptions.Get("autoJump") — LocalPlayer.java:340 syncs autoJumpEnabled from the option
#include "Player/MCHand.h"      // GMCHand.bAutoSpin — isAutoSpinAttack mirror (MCConnection.cpp:4080 synced flag bit 4, MCActions.cpp:1535 prediction)

FMCPlayerPhysics GMCPlayer;

// ---------------------------------------------------------------- data

FMCVoxelShape FMCVoxelShape::Box(double X0, double Y0, double Z0, double X1, double Y1, double Z1)
{
	FMCVoxelShape S;
	S.C[0] = { X0, X1 }; S.C[1] = { Y0, Y1 }; S.C[2] = { Z0, Z1 };
	S.Bits = { 1 };
	return S;
}

const FMCPhysicsData& FMCPhysicsData::Get()
{
	static FMCPhysicsData D = [] { FMCPhysicsData N; N.Load(); return N; }();
	return D;
}

void FMCPhysicsData::Load()
{
	Air.Flags = MCPHYS_AIR;
	Cube = FMCVoxelShape::Box(0, 0, 0, 1, 1, 1);
	PowderSnowFalling = FMCVoxelShape::Box(0, 0, 0, 1, (double)0.9f, 1);      // PowderSnowBlock.FALLING_COLLISION_SHAPE
	ScaffoldUnstableBottom = FMCVoxelShape::Box(0, 0, 0, 1, 2.0 / 16.0, 1);   // ScaffoldingBlock.java:35

	const FString Path = FPaths::ProjectContentDir() / TEXT("MCUnreal/Data/mcphysics.bin");
	TArray<uint8> B;
	if (!FFileHelper::LoadFileToArray(B, *Path) || B.Num() < 12 || FMemory::Memcmp(B.GetData(), "MCP1", 4) != 0)
	{
		UE_LOG(LogMCUnreal, Error, TEXT("PHYS: cannot load %s (run Tools/java/run_dump_physics.sh)"), *Path);
		return;
	}
	int32 O = 4;
	auto Read = [&B, &O](auto& V) -> bool
	{
		if (O + (int32)sizeof(V) > B.Num()) return false;
		FMemory::Memcpy(&V, B.GetData() + O, sizeof(V)); O += sizeof(V); return true;
	};
	int32 NumShapes = 0; Read(NumShapes);
	Shapes.SetNum(NumShapes);
	for (FMCVoxelShape& S : Shapes)
	{
		uint8 N[3] = { 0, 0, 0 };
		for (uint8& V : N) Read(V);
		for (int32 A = 0; A < 3; ++A) { S.C[A].SetNum(N[A]); for (double& V : S.C[A]) Read(V); }
		const int32 Cells = N[0] ? (N[0] - 1) * (N[1] - 1) * (N[2] - 1) : 0;
		S.Bits.SetNumZeroed((Cells + 7) / 8);
		for (uint8& V : S.Bits) Read(V);
	}
	int32 NumStates = 0; Read(NumStates);
	TArray<FMCPhysState> In; In.SetNum(NumStates);
	bool bOk = true;
	for (FMCPhysState& S : In)
	{
		bOk = Read(S.Collision) && Read(S.Outline) && Read(S.Friction) && Read(S.SpeedFactor) && Read(S.JumpFactor) && Read(S.Bounce) && Read(S.Flags)
			&& Read(S.Fluid) && Read(S.Amount) && Read(S.Falling) && Read(S.Special) && Read(S.Facing) && Read(S.OffsetType) && Read(S.MaxOffset);
		if (!bOk) break;
	}
	if (!bOk) { UE_LOG(LogMCUnreal, Error, TEXT("PHYS: %s is truncated"), *Path); return; }
	// ScaffoldingBlock.SHAPE_STABLE is the outline of every state with bottom=false: the scaffolding outline that has no solid cell at floor level centre.
	for (const FMCPhysState& S : In)
	{
		if (S.Special != MCSP_SCAFFOLDING) continue;
		const FMCVoxelShape& Sh = Shapes[S.Outline];
		if (ScaffoldStable.IsEmpty() || Sh.Bits.Num() < ScaffoldStable.Bits.Num()) ScaffoldStable = Sh;
	}
	States = MoveTemp(In);
	UE_LOG(LogMCUnreal, Log, TEXT("PHYS: loaded %d states, %d shapes"), States.Num(), Shapes.Num());
}

static int64 MCSeed(int32 X, int32 Y, int32 Z) // Mth.getSeed
{
	int64 S = (int64)(int32)((uint32)X * 3129871u) ^ ((int64)Z * 116129781LL) ^ (int64)Y;
	S = (int64)((uint64)S * (uint64)S * 42317861ULL + (uint64)S * 11ULL);
	return S >> 16;
}

FVector FMCPhysicsData::ShapeOffset(const FMCPhysState& S, int32 X, int32 Z)
{
	if (S.OffsetType == 0) return FVector::ZeroVector;
	const int64 Seed = MCSeed(X, 0, Z);
	const double M = S.MaxOffset;
	const double OX = FMath::Clamp(((double)((float)(Seed & 15) / 15.0f) - 0.5) * 0.5, -M, M);
	const double OZ = FMath::Clamp(((double)((float)((Seed >> 8) & 15) / 15.0f) - 0.5) * 0.5, -M, M);
	const double OY = S.OffsetType == 2 ? ((double)((float)((Seed >> 4) & 15) / 15.0f) - 1.0) * (double)0.2f : 0.0;
	return FVector(OX, OY, OZ);
}

// ---------------------------------------------------------------- math

static const float* MCSinTable()
{
	static TArray<float> T = []
	{
		TArray<float> V; V.SetNumUninitialized(65536);
		for (int32 i = 0; i < 65536; ++i) V[i] = (float)FMath::Sin((double)i / 10430.378350470453);
		V[0] = 0.0f; V[16384] = 1.0f; V[32768] = 0.0f; V[49152] = -1.0f;
		return V;
	}();
	return T.GetData();
}
static float MSin(double I) { const float* T = MCSinTable(); return I >= 0.0 ? T[(int64)(I * 10430.378350470453 + 0.5) & 65535] : -T[(int64)(-I * 10430.378350470453 + 0.5) & 65535]; }
static float MCos(double I) { const float* T = MCSinTable(); return T[(int64)(FMath::Abs(I) * 10430.378350470453 + 16384.0 + 0.5) & 65535]; }
static constexpr float RAD = (float)(3.14159265358979323846 / 180.0);
static int32 IFloor(double V) { return (int32)FMath::FloorToDouble(V); }
static bool NearEq(double A, double B) { return FMath::Abs(B - A) < (double)1.0e-5f; }
static FVector Norm(const FVector& V) { const double L = V.Size(); return L < (double)1.0e-5f ? FVector::ZeroVector : V / L; }
static FBox3d Expand(const FBox3d& B, const FVector& D)
{
	FBox3d R = B;
	for (int32 A = 0; A < 3; ++A) { if (D[A] < 0.0) R.Min[A] += D[A]; else R.Max[A] += D[A]; }
	return R;
}
static FBox3d Deflate(const FBox3d& B, double M) { return FBox3d(B.Min + FVector(M), B.Max - FVector(M)); }
static float ModFriction(float F, float M) { return FMath::Clamp(1.0f - (1.0f - F) * M, 0.0f, 1.0f); }

// ---------------------------------------------------------------- shapes against boxes

// VoxelShape.findIndex: last grid line at or below Coord (-1 when below the first).
static int32 FindIndex(const TArray<double>& C, double Off, double Coord)
{
	int32 I = 0;
	while (I < C.Num() && !(Coord < C[I] + Off)) ++I;
	return I - 1;
}

// VoxelShape.collideX for any axis.
static double CollideShape(const FMCVoxelShape& S, const FVector& Off, int32 A, const FBox3d& M, double D)
{
	if (S.IsEmpty()) return D;
	if (FMath::Abs(D) < 1.0e-7) return 0.0;
	const int32 B = (A + 1) % 3, C = (A + 2) % 3;
	const double MaxA = M.Max[A], MinA = M.Min[A];
	const int32 AMin = FindIndex(S.C[A], Off[A], MinA + 1.0e-7), AMax = FindIndex(S.C[A], Off[A], MaxA - 1.0e-7);
	const int32 BMin = FMath::Max(0, FindIndex(S.C[B], Off[B], M.Min[B] + 1.0e-7));
	const int32 BMax = FMath::Min(S.C[B].Num() - 1, FindIndex(S.C[B], Off[B], M.Max[B] - 1.0e-7) + 1);
	const int32 CMin = FMath::Max(0, FindIndex(S.C[C], Off[C], M.Min[C] + 1.0e-7));
	const int32 CMax = FMath::Min(S.C[C].Num() - 1, FindIndex(S.C[C], Off[C], M.Max[C] - 1.0e-7) + 1);
	const int32 ASize = S.C[A].Num() - 1;
	auto AnyFull = [&](int32 a)
	{
		int32 I[3]; I[A] = a;
		for (I[B] = BMin; I[B] < BMax; ++I[B]) for (I[C] = CMin; I[C] < CMax; ++I[C]) if (S.IsFull(I[0], I[1], I[2])) return true;
		return false;
	};
	if (D > 0.0)
	{
		for (int32 a = AMax + 1; a < ASize; ++a) if (AnyFull(a))
		{
			const double N = S.C[A][a] + Off[A] - MaxA;
			return N >= -1.0e-7 ? FMath::Min(D, N) : D;
		}
	}
	else
	{
		for (int32 a = AMin - 1; a >= 0; --a) if (AnyFull(a))
		{
			const double N = S.C[A][a + 1] + Off[A] - MinA;
			return N <= 1.0e-7 ? FMath::Max(D, N) : D;
		}
	}
	return D;
}

// Shapes.joinIsNotEmpty(shape, box, AND): some full cell overlaps the box by more than 1e-7 on every axis.
static bool Overlaps(const FMCVoxelShape& S, const FVector& Off, const FBox3d& B)
{
	if (S.IsEmpty()) return false;
	for (int32 X = 0; X + 1 < S.C[0].Num(); ++X)
	{
		if (!(S.C[0][X + 1] + Off.X - B.Min.X > 1.0e-7 && B.Max.X - S.C[0][X] - Off.X > 1.0e-7)) continue;
		for (int32 Y = 0; Y + 1 < S.C[1].Num(); ++Y)
		{
			if (!(S.C[1][Y + 1] + Off.Y - B.Min.Y > 1.0e-7 && B.Max.Y - S.C[1][Y] - Off.Y > 1.0e-7)) continue;
			for (int32 Z = 0; Z + 1 < S.C[2].Num(); ++Z)
				if (S.C[2][Z + 1] + Off.Z - B.Min.Z > 1.0e-7 && B.Max.Z - S.C[2][Z] - Off.Z > 1.0e-7 && S.IsFull(X, Y, Z)) return true;
		}
	}
	return false;
}

const FMCPhysState& FMCPlayerPhysics::StateAt(int32 X, int32 Y, int32 Z) const { return FMCPhysicsData::Get().State(W->GetState(X, Y, Z)); }
FIntVector FMCPlayerPhysics::BlockPosition() const { return FIntVector(IFloor(Pos.X), IFloor(Pos.Y), IFloor(Pos.Z)); }

static void PoseSize(EMCPose P, float Scale, float& H, float& Eye) // Avatar.POSES (Avatar.java:21-37); LivingEntity.getDimensions (:3733-3735) skips the scale for SLEEPING
{
	switch (P)
	{
	case EMCPose::Sleeping: H = 0.2f; Eye = 0.2f; break;                                                          // SLEEPING_DIMENSIONS fixed(0.2F, 0.2F).withEyeHeight(0.2F) (LivingEntity.java:201)
	case EMCPose::Crouching: H = 1.5f * Scale; Eye = 1.27f * Scale; break;                                       // Avatar.java:30-35
	case EMCPose::Swimming: case EMCPose::FallFlying: case EMCPose::SpinAttack: H = 0.6f * Scale; Eye = 0.4f * Scale; break; // Avatar.java:27-29
	default: H = 1.8f * Scale; Eye = 1.62f * Scale; break;                                                        // Avatar.java:21-23,25
	}
}
// LivingEntity.getDimensions (:3733-3735): getDefaultDimensions(pose).scale(getScale()) — EntityDimensions.scale multiplies
// width, height and eyeHeight by the factor (EntityDimensions.java:29-39).
float FMCPlayerPhysics::EyeHeight() const { float H, E; PoseSize(Pose, (float)AttrScale, H, E); return E; }
float FMCPlayerPhysics::Height() const { float H, E; PoseSize(Pose, (float)AttrScale, H, E); return H; }

FBox3d FMCPlayerPhysics::BoxFor(EMCPose P, const FVector& At) const // EntityDimensions.makeBoundingBox
{
	float H, E; PoseSize(P, (float)AttrScale, H, E);
	const double R = P == EMCPose::Sleeping ? 0.1 : 0.3 * AttrScale; // width 0.6 * scale, half of it (EntityDimensions.scale :32); SLEEPING is fixed(0.2F, ...) so half = 0.1 unscaled (LivingEntity.java:201,3734)
	return FBox3d(FVector(At.X - R, At.Y, At.Z - R), FVector(At.X + R, At.Y + (double)H, At.Z + R));
}

// BlockState.getCollisionShape with an EntityCollisionContext.
const FMCVoxelShape* FMCPlayerPhysics::CollisionShape(uint32 Id, const FIntVector& P, FVector& OutOff) const
{
	const FMCPhysicsData& D = FMCPhysicsData::Get();
	const FMCPhysState& S = D.State(Id);
	OutOff = FVector(P.X, P.Y, P.Z);
	switch (S.Special)
	{
	case MCSP_SCAFFOLDING: case MCSP_SCAFFOLDING_BOTTOM: // ScaffoldingBlock.java:138-146
		if (Pos.Y > P.Y + 1.0 - (double)1.0e-5f && !K.bShift) return &D.ScaffoldStable;
		return S.Special == MCSP_SCAFFOLDING_BOTTOM && Pos.Y > P.Y - (double)1.0e-5f ? &D.ScaffoldUnstableBottom : &D.Empty;
	case MCSP_POWDER_SNOW: // PowderSnowBlock.java:116-132
		if (FallDistance > 2.5) return &D.PowderSnowFalling;
		return bLeatherBoots && Pos.Y > P.Y + 1.0 - (double)1.0e-5f && !K.bShift ? &D.Cube : &D.Empty;
	default: break;
	}
	if (S.Has(MCPHYS_COLLISION_OFFSET)) OutOff += FMCPhysicsData::ShapeOffset(S, P.X, P.Z);
	return &D.Shape(S.Collision);
}

// BlockCollisions.
void FMCPlayerPhysics::Collect(const FBox3d& B, bool bOnlySuffocating, TArray<FCollider>& Out, bool bBlocksOnly, bool bNoBorder) const
{
	if (!bOnlySuffocating && !bBlocksOnly) // Entity.collectAllColliders (:1232-1253): solid entities, the border, then the blocks
	{
		for (const FMCVoxelShape& S : W->Solids) if (Overlaps(S, FVector::ZeroVector, B)) Out.Add({ &S, FVector::ZeroVector, FIntVector(IFloor(S.C[0][0]), IFloor(S.C[1][0]), IFloor(S.C[2][0])) });
		if (const double Big = FMath::Max3(B.Max.X - B.Min.X, B.Max.Z - B.Min.Z, 1.0); !bNoBorder && W->BorderDistance < Big * 2.0 && W->BorderDistance > -Big) // WorldBorder.isInsideCloseToBorder (:118-121)
			for (const FMCVoxelShape& S : W->Border) if (Overlaps(S, FVector::ZeroVector, B)) Out.Add({ &S, FVector::ZeroVector, BlockPosition() });
	}
	const FMCPhysicsData& D = FMCPhysicsData::Get();
	const bool bPistons = MCBlockFx::AnyPistons();
	const FIntVector L(IFloor(B.Min.X - 1.0e-7) - 1, IFloor(B.Min.Y - 1.0e-7) - 1, IFloor(B.Min.Z - 1.0e-7) - 1);
	const FIntVector H(IFloor(B.Max.X + 1.0e-7) + 1, IFloor(B.Max.Y + 1.0e-7) + 1, IFloor(B.Max.Z + 1.0e-7) + 1);
	for (int32 Z = L.Z; Z <= H.Z; ++Z) for (int32 Y = L.Y; Y <= H.Y; ++Y) for (int32 X = L.X; X <= H.X; ++X)
	{
		const int32 Faces = (X == L.X || X == H.X) + (Y == L.Y || Y == H.Y) + (Z == L.Z || Z == H.Z);
		if (Faces >= 3 || (Faces == 2 && !bPistons)) continue; // type 2 accepts moving pistons only
		const uint32 Id = W->GetState(X, Y, Z);
		if (Id == 0) continue;
		const FMCPhysState& S = D.State(Id);
		if (S.Special == MCSP_MOVING_PISTON)
		{
			if (!bOnlySuffocating) MCBlockFx::PistonShapes(FIntVector(X, Y, Z), [&](const FMCVoxelShape& Sh, const FVector& Off) { if (Overlaps(Sh, Off, B)) { FCollider C; C.Block = FIntVector(X, Y, Z); C.S = &Sh; C.Off = Off; Out.Add(C); } });
			continue;
		}
		if (Faces == 2) continue;
		if (Faces == 1 && !S.Has(MCPHYS_LARGE_COLLISION)) continue;
		if (bOnlySuffocating && !S.Has(MCPHYS_SUFFOCATING)) continue;
		FCollider C; C.Block = FIntVector(X, Y, Z);
		C.S = CollisionShape(Id, C.Block, C.Off);
		if (Overlaps(*C.S, C.Off, B)) Out.Add(C);
	}
}

bool FMCPlayerPhysics::NoCollision(const FBox3d& B) const { TArray<FCollider> C; Collect(B, false, C); return C.Num() == 0; }
bool FMCPlayerPhysics::Fits(EMCPose P) const { return NoCollision(Deflate(BoxFor(P, Pos), 1.0e-7)); }

double FMCPlayerPhysics::ClipAxis(int32 Axis, const FBox3d& Moving, const TArray<FCollider>& C, double Dist) // Shapes.collide
{
	for (const FCollider& S : C)
	{
		if (FMath::Abs(Dist) < 1.0e-7) return 0.0;
		Dist = CollideShape(*S.S, S.Off, Axis, Moving, Dist);
	}
	return Dist;
}

FVector FMCPlayerPhysics::ClipShapes(const FVector& M, const FBox3d& B, const TArray<FCollider>& C) // Entity.collideWithShapes
{
	if (C.Num() == 0) return M;
	FVector R = FVector::ZeroVector;
	const bool bZFirst = FMath::Abs(M.X) < FMath::Abs(M.Z);
	const int32 Order[3] = { 1, bZFirst ? 2 : 0, bZFirst ? 0 : 2 };
	for (const int32 A : Order) if (M[A] != 0.0) R[A] = ClipAxis(A, B.ShiftBy(R), C, M[A]);
	return R;
}

FVector FMCPlayerPhysics::CollideBox(const FMCPhysWorld& World, const FBox3d& B, const FVector& M)
{
	static FMCPlayerPhysics Ctx; Ctx.W = &World; Ctx.Pos = FVector(0.0, B.Min.Y, 0.0); // CollisionContext.positionContext(y)
	TArray<FCollider> C; Ctx.Collect(Expand(B, M), false, C); return ClipShapes(M, B, C);
}

FVector FMCPlayerPhysics::Collide(const FVector& M) const // Entity.collide, with the step-up search
{
	const FBox3d B = Box();
	FVector R = M;
	if (M.SizeSquared() != 0.0) { TArray<FCollider> C; Collect(Expand(B, M), false, C); R = ClipShapes(M, B, C); }
	const bool bX = M.X != R.X, bY = M.Y != R.Y, bZ = M.Z != R.Z;
	const bool bGrounded = bY && M.Y < 0.0;
	const float Up = (float)AttrStepHeight;
	if (Up > 0.0f && (bGrounded || bOnGround) && (bX || bZ))
	{
		const FBox3d G = bGrounded ? B.ShiftBy(FVector(0, R.Y, 0)) : B;
		FBox3d Area = Expand(G, FVector(M.X, (double)Up, M.Z));
		if (!bGrounded) Area = Expand(Area, FVector(0, -(double)1.0e-5f, 0));
		TArray<FCollider> C; Collect(Area, false, C, false, true); // Entity.java:1179 collectCollidersIgnoringWorldBorder
		const float Skip = (float)R.Y;
		TArray<float> Heights;
		for (const FCollider& S : C) for (const double Y : S.S->C[1])
		{
			const float Rel = (float)(Y + S.Off.Y - G.Min.Y);
			if (!(Rel < 0.0f) && Rel != Skip) { if (Rel > Up) break; Heights.AddUnique(Rel); }
		}
		Heights.Sort();
		for (const float H : Heights)
		{
			const FVector S = ClipShapes(FVector(M.X, (double)H, M.Z), G, C);
			if (S.X * S.X + S.Z * S.Z > R.X * R.X + R.Z * R.Z) return FVector(S.X, S.Y - (B.Min.Y - G.Min.Y), S.Z);
		}
	}
	return R;
}

// ---------------------------------------------------------------- fluids (EntityFluidInteraction, FlowingFluid)

double FMCPlayerPhysics::FluidHeight(int32 X, int32 Y, int32 Z, const FMCPhysState& S) const
{
	return StateAt(X, Y + 1, Z).Fluid == S.Fluid ? 1.0 : (double)(S.Amount / 9.0f);
}

FVector FMCPlayerPhysics::FluidFlow(int32 X, int32 Y, int32 Z, const FMCPhysState& S) const
{
	static const int32 DX[4] = { 0, 1, 0, -1 }, DZ[4] = { -1, 0, 1, 0 }, Ord[4] = { 2, 5, 3, 4 }; // N E S W
	const float Own = S.Amount / 9.0f;
	double FX = 0.0, FZ = 0.0;
	for (int32 i = 0; i < 4; ++i)
	{
		const FMCPhysState& N = StateAt(X + DX[i], Y, Z + DZ[i]);
		if (N.Fluid != 0 && N.Fluid != S.Fluid) continue;
		float NH = N.Fluid ? N.Amount / 9.0f : 0.0f, Dist = 0.0f;
		if (NH == 0.0f)
		{
			if (!N.Has(MCPHYS_BLOCKS_FLUID_FLOW))
			{
				const FMCPhysState& Bl = StateAt(X + DX[i], Y - 1, Z + DZ[i]);
				if (Bl.Fluid == S.Fluid) { NH = Bl.Amount / 9.0f; if (NH > 0.0f) Dist = Own - (NH - 0.8888889f); }
			}
		}
		else Dist = Own - NH;
		FX += DX[i] * Dist; FZ += DZ[i] * Dist;
	}
	FVector F(FX, 0.0, FZ);
	if (S.Falling)
	{
		auto Solid = [&](int32 BX, int32 BY, int32 BZ, int32 Dir)
		{
			const FMCPhysState& B = StateAt(BX, BY, BZ);
			return B.Fluid != S.Fluid && !B.Has(MCPHYS_ICE_BLOCK) && B.Sturdy(Dir);
		};
		for (int32 i = 0; i < 4; ++i)
			if (Solid(X + DX[i], Y, Z + DZ[i], Ord[i]) || Solid(X + DX[i], Y + 1, Z + DZ[i], Ord[i])) { F = Norm(F) + FVector(0, -6.0, 0); break; }
	}
	return Norm(F);
}

void FMCPlayerPhysics::UpdateFluids()
{
	Water = FTracker(); Lava = FTracker();
	const FBox3d B = Deflate(Box(), 0.001);
	const int32 X0 = IFloor(B.Min.X), Y0 = IFloor(B.Min.Y), Z0 = IFloor(B.Min.Z);
	const int32 X1 = FMath::CeilToInt32(B.Max.X) - 1, Y1 = FMath::CeilToInt32(B.Max.Y) - 1, Z1 = FMath::CeilToInt32(B.Max.Z) - 1;
	for (int32 CZ = (Z0 - 1) >> 4; CZ <= (Z1 + 1) >> 4; ++CZ) for (int32 CX = (X0 - 1) >> 4; CX <= (X1 + 1) >> 4; ++CX) if (!W->IsChunkLoaded(CX, CZ)) { bEyeInWater = bEyeInLava = bInWater = false; return; }
	const FIntVector EyeB = BlockPosition();
	const double EyeY = Pos.Y + (double)EyeHeight();
	for (int32 X = X0; X <= X1; ++X) for (int32 Y = Y0; Y <= Y1; ++Y) for (int32 Z = Z0; Z <= Z1; ++Z)
	{
		const FMCPhysState& S = StateAt(X, Y, Z);
		if (!S.Fluid) continue;
		const double Top = Y + FluidHeight(X, Y, Z, S);
		if (Top < B.Min.Y) continue;
		FTracker& T = S.Fluid == 1 ? Water : Lava;
		T.bPresent = true;
		if (X == EyeB.X && Z == EyeB.Z && EyeY >= Y)
		{
			const bool bSourceUnderRoof = S.Amount == 8 && !S.Falling && StateAt(X, Y + 1, Z).Sturdy(0);
			if (EyeY <= (bSourceUnderRoof ? Y + 1.0 : Top)) T.bEyes = true;
		}
		T.Height = FMath::Max(Top - Pos.Y, T.Height);
		if (!bFlying)
		{
			FVector F = FluidFlow(X, Y, Z, S);
			T.CurHeight = FMath::Max(T.Height, T.CurHeight);
			if (T.CurHeight < 0.4) F *= T.CurHeight;
			T.Current += F; ++T.Count;
		}
	}
	if (!bFlying)
	{
		FVector I = FVector::ZeroVector;
		if (Water.Count && Water.Current.SizeSquared() >= (double)1.0e-5f) I += Water.Current * (1.0 / Water.Count) * 0.014;
		if (Lava.Count && Lava.Current.SizeSquared() >= (double)1.0e-5f) I += Lava.Current * (1.0 / Lava.Count) * (W->bFastLava ? 0.007 : 0.0023333333333333335);
		const double L = I.Size();
		if (FMath::Square(Delta.X + I.X) + FMath::Square(Delta.Z + I.Z) < 9.0e-6 && L > (double)1.0e-5f && L < 0.0045000000000000005) I = Norm(I) * 0.0045000000000000005;
		Delta += I;
	}
	bEyeInWater = Water.bEyes; bEyeInLava = Lava.bEyes; bInWater = Water.Height > 0.0;
}

void FMCPlayerPhysics::UpdateSwimming() // Entity.updateSwimming (:1692-1703); the SWIMMABLE fluid tag is water, ported via bInWater/bEyeInWater + Fluid == 1
{
	if (bFlying) { bSwimming = false; return; }
	if (bSwimming) bSwimming = bSprinting && bInWater && !bPassenger; // :1693-1694 isSwimming -> setSwimming(isSprinting && isInSwimmableLiquid && !isPassenger)
	else bSwimming = bSprinting && bEyeInWater && !bPassenger && StateAt(BlockPosition()).Fluid == 1; // :1696-1701 isEyeInFluid(SWIMMABLE) && !isPassenger && fluidState(blockPosition).is(SWIMMABLE)
}

// ---------------------------------------------------------------- tick

void FMCPlayerPhysics::Place(const FVector& NewPos, const FVector& NewDelta)
{
	Pos = PrevPos = NewPos; Delta = NewDelta; bValid = true;
	bHasSupport = false; FallDistance = 0.0; Steps.Reset(); StuckMul = FVector::ZeroVector;
}

void FMCPlayerPhysics::Tick(const FMCKeys& Keys, const FMCPhysWorld& World)
{
	if (!bValid || !FMCPhysicsData::Get().IsLoaded()) return;
	W = &World;
	PrevPos = Pos; PrevCamEye = CamEye; PrevWalkDist = WalkDist; PrevBob = Bob;
	bAbilitiesChanged = false; PistonDeltas = FVector::ZeroVector; StepSounds.Reset(); LandedFall = 0.0; SplashSpeed = -1.0f;
	// Vanilla does not tick the player before its chunk is there (hasClientLoaded).
	if (!W->IsChunkLoaded(IFloor(Pos.X) >> 4, IFloor(Pos.Z) >> 4)) { K = Keys; W = nullptr; return; }

	if (bSpectator) bOnGround = false;
	bWasUnderwater = bEyeInWater;
	bWasInPowderSnow = bInPowderSnow; bInPowderSnow = false;
	const bool bWasInWater = bInWater;
	UpdateFluids();
	if (!bWasInWater && bInWater && bTicked && !bSpectator) SplashSpeed = (float)FMath::Sqrt(Delta.X * Delta.X * (double)0.2f + Delta.Y * Delta.Y + Delta.Z * Delta.Z * (double)0.2f); // doWaterSplashEffect
	bTicked = true;
	UpdateSwimming();
	if (JumpTriggerTime > 0) --JumpTriggerTime; // Player.aiStep, reached after LocalPlayer.aiStep's own checks (see AiStepLocal)
	AiStepLocal(Keys);
	UpdatePose();

	// Camera.tick eye height; AbstractClientPlayer bob target min(0.1, horizontal speed), 0 in the air, dead or swimming.
	CamEye += (EyeHeight() - CamEye) * 0.5f;
	const float Target = bOnGround && !bDead && !bSwimming ? FMath::Min(0.1f, (float)FVector2D(Delta.X, Delta.Z).Size()) : 0.0f;
	Bob += (Target - Bob) * 0.4f;
	PrevFovMod = FovMod; // AbstractClientPlayer.getFieldOfViewModifier; walkingSpeed ability is 0.1
	const float FovTarget = (bFlying ? 1.1f : 1.0f) * ((float)MaxSpeedAttr() / 0.1f + 1.0f) / 2.0f;
	FovMod = FMath::Clamp(FovMod + (FovTarget - FovMod) * 0.5f, 0.1f, 1.5f);
	W = nullptr;
}

// The old values must follow in every tick: left as they were on boarding, the camera went the same small way again and again, 20 times a second (AbstractClientPlayer.rideTick :67-70 resetBob, ClientAvatarState.tick, Camera.tick :84-85).
void FMCPlayerPhysics::RideTick()
{
	PrevWalkDist = WalkDist; PrevBob = Bob; Bob = 0.0f; PrevCamEye = CamEye; CamEye += (EyeHeight() - CamEye) * 0.5f;
}

FVector FMCPlayerPhysics::CameraPos(float A) const
{
	FVector P = FMath::Lerp(PrevPos, Pos, (double)A);
	P.Y += FMath::Lerp(PrevCamEye, CamEye, A);
	return P;
}

void FMCPlayerPhysics::ViewBob(float A, float& OutRight, float& OutUp, float& OutRoll, float& OutPitch) const
{
	const float D = -(WalkDist + (WalkDist - PrevWalkDist) * A) * PI, B = FMath::Lerp(PrevBob, Bob, A);
	OutRight = MSin(D) * B * 0.5f; OutUp = -FMath::Abs(MCos(D) * B);
	OutRoll = MSin(D) * B * 3.0f; OutPitch = FMath::Abs(MCos(D - 0.2f) * B) * 5.0f;
}

void FMCPlayerPhysics::UpdatePose() // Player.updatePlayerPose (:355-369), getDesiredPose (:371-383)
{
	if (!Fits(EMCPose::Swimming)) return;
	const bool bSpin = GMCHand.bAutoSpin; // isAutoSpinAttack: synced flag bit 4 (MCConnection.cpp:4080), local prediction (MCActions.cpp:1535)
	const EMCPose Want = bSleeping ? EMCPose::Sleeping : bSwimming ? EMCPose::Swimming : bFallFlying ? EMCPose::FallFlying : bSpin ? EMCPose::SpinAttack : K.bShift && !bFlying ? EMCPose::Crouching : EMCPose::Standing; // getDesiredPose order (:372-381)
	const EMCPose Was = Pose;
	Pose = bSpectator || bPassenger || Fits(Want) ? Want : Fits(EMCPose::Crouching) ? EMCPose::Crouching : EMCPose::Swimming; // :359-365: spectator or passenger takes the desired pose whatever fits
	if (Pose != Was && Pose == EMCPose::Swimming && Want != Pose) // lying because nothing else fits: which block or entity is in the way of crouching? Rare, so it may stand in every log
	{
		TArray<FCollider> C; Collect(Deflate(BoxFor(EMCPose::Crouching, Pos), 1.0e-7), false, C); FString In; for (int32 i = 0; i < FMath::Min(3, C.Num()); ++i) In += FString::Printf(TEXT(" %d %d %d state %u top %.4f"), C[i].Block.X, C[i].Block.Y, C[i].Block.Z, W->GetState(C[i].Block.X, C[i].Block.Y, C[i].Block.Z), C[i].Off.Y + C[i].S->C[1][0]);
		UE_LOG(LogMCUnreal, Log, TEXT("POSE: only lying fits at %.6f %.6f %.6f, shift %d, scale %.3f, in the way:%s"), Pos.X, Pos.Y, Pos.Z, K.bShift ? 1 : 0, AttrScale, *In);
	}
	if (Pose != Was) UE_LOG(LogMCUnreal, Verbose, TEXT("POSE %d -> %d want %d shift %d at %.9f %.9f %.9f"), (int32)Was, (int32)Pose, (int32)Want, K.bShift ? 1 : 0, Pos.X, Pos.Y, Pos.Z);
}

bool FMCPlayerPhysics::SprintPossible(bool bAllowShallow) const
{
	return Blindness < 0 && (FoodLevel > 6 || bMayFly) && (bAllowShallow || !(bInWater && !bWasUnderwater));
}

bool FMCPlayerPhysics::SuffocatesAt(int32 X, int32 Y, int32 Z) const
{
	const FBox3d B = Box();
	TArray<FCollider> C;
	Collect(Deflate(FBox3d(FVector(X, B.Min.Y, Z), FVector(X + 1.0, B.Max.Y, Z + 1.0)), 1.0e-7), true, C);
	return C.Num() > 0;
}

void FMCPlayerPhysics::PushOutOf(double X, double Z) // LocalPlayer.moveTowardsClosestSpace
{
	const int32 BX = IFloor(X), BY = IFloor(Pos.Y), BZ = IFloor(Z);
	if (!SuffocatesAt(BX, BY, BZ)) return;
	const double XD = X - BX, ZD = Z - BZ;
	const double Edge[4] = { XD, 1.0 - XD, ZD, 1.0 - ZD }; // W E N S
	static const int32 SX[4] = { -1, 1, 0, 0 }, SZ[4] = { 0, 0, -1, 1 };
	int32 Best = -1; double Closest = MAX_dbl;
	for (int32 i = 0; i < 4; ++i) if (Edge[i] < Closest && !SuffocatesAt(BX + SX[i], BY, BZ + SZ[i])) { Closest = Edge[i]; Best = i; }
	if (Best >= 0) { if (Best < 2) Delta.X = 0.1 * SX[Best]; else Delta.Z = 0.1 * SZ[Best]; }
}

void FMCPlayerPhysics::AiStepLocal(const FMCKeys& NewKeys) // LocalPlayer.aiStep
{
	if (SprintTriggerTime > 0) --SprintTriggerTime;
	const bool bWasJumping = K.bJump, bWasShift = K.bShift, bHadForward = MoveVec.Y > 1.0e-5f;
	bCrouching = !bFlying && !bSwimming && !bPassenger && Fits(EMCPose::Crouching) && (K.bShift || (!bSleeping && !Fits(EMCPose::Standing))); // LocalPlayer.java:778-782
	K = NewKeys;
	{ // KeyboardInput.tick
		const float F = K.bForward == K.bBack ? 0.0f : K.bForward ? 1.0f : -1.0f, L = K.bLeft == K.bRight ? 0.0f : K.bLeft ? 1.0f : -1.0f;
		const float D = FMath::Sqrt(L * L + F * F);
		MoveVec = D < 1.0e-4f ? FVector2f::ZeroVector : FVector2f(L / D, F / D);
	}
	bool bWasAutoJump = false; // LocalPlayer.java:785
	if (AutoJumpTime > 0) { --AutoJumpTime; bWasAutoJump = true; K.bJump = true; } // :786-790 input.makeJump sets jump for this tick (ClientInput.java:21-27)
	const bool bForward = MoveVec.Y > 1.0e-5f;
	if (!bSpectator && !bPassenger) // LocalPlayer.java:792: !noPhysics (Player.java:244 noPhysics = isSpectator) && !isPassenger gates moveTowardsClosestSpace
	{
		const double R = (double)0.6f * 0.35;
		PushOutOf(Pos.X - R, Pos.Z + R); PushOutOf(Pos.X - R, Pos.Z - R); PushOutOf(Pos.X + R, Pos.Z - R); PushOutOf(Pos.X + R, Pos.Z + R);
	}
	const bool bSlowUsing = bUsingItem && !bUseCanSprint; // LocalPlayer.java:571-573 isSlowDueToUsingItem = isUsingItem && !USE_EFFECTS.canSprint
	if (bWasShift || (bSlowUsing && !bPassenger) || K.bBack) SprintTriggerTime = 0; // LocalPlayer.java:799
	const bool bMovingSlowly = bCrouching || (Pose == EMCPose::Swimming && !bInWater);
	const bool bCanStart = !bSprinting && bForward && SprintPossible(bFlying) && !bSlowUsing && (!bFallFlying || bEyeInWater) && (!bMovingSlowly || bEyeInWater); // LocalPlayer.java:803-809, canStartSprinting :1146-1153 (!isSlowDueToUsingItem :1150)
	if (bCanStart)
	{
		if (!bHadForward) { if (SprintTriggerTime > 0) bSprinting = true; else SprintTriggerTime = (int32)GMCOptions.Get(TEXT("sprintWindow")); } // LocalPlayer.java:805-808 options.sprintWindow().get() (Options.java:632-641 default 7)
		if (K.bSprint) bSprinting = true;
	}
	if (bSprinting)
	{
		if (bSwimming) { if (!SprintPossible(true) || !bInWater || (!bForward && !bOnGround && !K.bShift)) bSprinting = false; }
		else if (!SprintPossible(bFlying) || !bForward || (bHorizontalCollision && !bMinorHorizontalCollision)) bSprinting = false;
	}
	bool bJustToggledCreativeFlight = false; // LocalPlayer.java:827
	if (bMayFly)
	{
		if (bSpectator) { if (!bFlying) { bFlying = true; bJustToggledCreativeFlight = true; bAbilitiesChanged = true; } } // :829-834
		else if (!bWasJumping && K.bJump && !bWasAutoJump) // :835 an auto-jump press never toggles creative flight
		{
			if (JumpTriggerTime == 0) JumpTriggerTime = 7;
			else if (!bSwimming)
			{
				bFlying = !bFlying;
				if (bFlying && bOnGround) JumpFromGround();
				bJustToggledCreativeFlight = true; // :844
				bAbilitiesChanged = true; JumpTriggerTime = 0;
			}
		}
	}
	// LocalPlayer.java:851-853: the jump key starts the glide; the server confirms via shared flag 7
	if (K.bJump && !bJustToggledCreativeFlight && !bWasJumping && !OnClimbable() && TryToStartFallFlying()) bSendStartFallFlying = true;
	bWasFallFlying = bFallFlying; // :855
	if (bInWater && K.bShift && !bFlying) Delta.Y += -(double)0.04f;
	if (bFlying)
	{
		const int32 V = (K.bJump ? 1 : 0) - (K.bShift ? 1 : 0);
		if (V != 0) Delta.Y += (double)(V * AbilityFlySpeed * 3.0f);
	}
	if (bFlying && !bPassenger) FallDistance = 0.0; // Player.java:461-463: flying && !isPassenger -> resetFallDistance
	AiStepLiving();
	Speed = (float)MaxSpeedAttr(); // Player.aiStep: setSpeed after travel, used by the next tick
	if (bOnGround && bFlying && !bSpectator) { bFlying = false; bAbilitiesChanged = true; }
}

bool FMCPlayerPhysics::TryToStartFallFlying() // Player.java:1448-1455
{
	if (!bFallFlying && CanGlide() && !InLiquid()) { bFallFlying = true; return true; } // startFallFlying = setSharedFlag(7, true) (:1457-1459)
	return false;
}

bool FMCPlayerPhysics::CanAutoJump() const // LocalPlayer.canAutoJump (:1126-1134)
{
	return GMCOptions.Get(TEXT("autoJump")) != 0.0             // autoJumpEnabled synced from the option (LocalPlayer.java:340); option default false (MCOptions.cpp:133)
		&& AutoJumpTime <= 0 && bOnGround && !K.bShift        // isStayingOnGroundSurface = isShiftKeyDown (Player.java:312-314)
		&& !bPassenger && MoveVec.SizeSquared() > 0.0f        // isMoving: input.getMoveVector().lengthSquared() > 0 (:1136-1138)
		&& BlockJumpFactor() >= 1.0f;                         // (:1133)
}

float FMCPlayerPhysics::BlockJumpFactor() const // Entity.getBlockJumpFactor (Entity.java:1104-1108)
{
	const float JumpHere = StateAt(BlockPosition()).JumpFactor; // (:1105)
	const FIntVector Below = OnPos(0.500001f); // getBlockPosBelowThatAffectsMyMovement = getOnPos(0.500001) (Entity.java:1077-1079, :1106)
	return JumpHere == 1.0f ? StateAt(Below).JumpFactor : JumpHere; // (:1107)
}

static bool MCBoxSegOverlap(const FBox3d& B, const FVector& P1, const FVector& P2) // AABB.intersects(Vec3 min, Vec3 max) (AABB.java:249-253): strict, per component
{
	return B.Min.X < FMath::Max(P1.X, P2.X) && B.Max.X > FMath::Min(P1.X, P2.X)
		&& B.Min.Y < FMath::Max(P1.Y, P2.Y) && B.Max.Y > FMath::Min(P1.Y, P2.Y)
		&& B.Min.Z < FMath::Max(P1.Z, P2.Z) && B.Max.Z > FMath::Min(P1.Z, P2.Z);
}

void FMCPlayerPhysics::UpdateAutoJump(float XA, float ZA) // LocalPlayer.updateAutoJump (:1011-1107)
{
	if (!CanAutoJump()) return; // (:1012)
	const FVector MoveBegin = Pos; // position() after the move (:1013)
	const FVector MoveEnd = MoveBegin + FVector((double)XA, 0.0, (double)ZA); // (:1014)
	FVector MoveDiff = FVector((double)XA, 0.0, (double)ZA); // (:1015)
	const float CurrentSpeed = Speed; // getSpeed (:1016)
	float MoveDistSq = (float)(MoveDiff.X * MoveDiff.X + MoveDiff.Z * MoveDiff.Z); // lengthSqr, y stays 0 (:1017)
	if (MoveDistSq <= 0.001f)
	{
		const float InputXa = CurrentSpeed * MoveVec.X, InputZa = CurrentSpeed * MoveVec.Y; // input.getMoveVector (:1019-1021)
		const float Sn = MSin((double)YRot * RAD), Cs = MCos((double)YRot * RAD); // (:1022-1023)
		MoveDiff = FVector((double)(InputXa * Cs - InputZa * Sn), 0.0, (double)(InputZa * Cs + InputXa * Sn)); // (:1024)
		MoveDistSq = (float)(MoveDiff.X * MoveDiff.X + MoveDiff.Z * MoveDiff.Z); // (:1025)
		if (MoveDistSq <= 0.001f) return; // (:1026-1028)
	}
	const float MoveDistInverted = 1.0f / FMath::Sqrt((double)MoveDistSq); // Mth.invSqrt (:1031)
	const FVector MoveDir = MoveDiff * (double)MoveDistInverted; // moveDiff.scale (:1032)
	// Entity.getForward = Vec3.directionFromRotation (Entity.java:2685-2687, Vec3.java:271-277); only x/z reach the dot product (:1034)
	const float YSin = MSin(-(double)YRot * RAD - (double)PI), YCos = MCos(-(double)YRot * RAD - (double)PI);
	const float XCos = -MCos(-(double)XRot * RAD);
	const float FacingDot = (float)((double)(YSin * XCos) * MoveDir.X + (double)(YCos * XCos) * MoveDir.Z); // facingVsMovingDotProduct2 (:1034)
	if (FacingDot < -0.15f) return; // !(:1035)
	FIntVector Ceiling = FIntVector(IFloor(Pos.X), IFloor(Box().Max.Y), IFloor(Pos.Z)); // BlockPos.containing(x, boundingBox.maxY, z) (:1037)
	FVector Off = FVector::ZeroVector;
	if (!CollisionShape(W->GetState(Ceiling.X, Ceiling.Y, Ceiling.Z), Ceiling, Off)->IsEmpty()) return; // aboveBlock1 (:1038-1039)
	++Ceiling.Y; // ceilingPos.above() (:1040)
	if (!CollisionShape(W->GetState(Ceiling.X, Ceiling.Y, Ceiling.Z), Ceiling, Off)->IsEmpty()) return; // aboveBlock2 (:1041-1042)
	const float LookAheadSteps = 7.0f; // (:1043)
	float JumpHeight = 1.2f; // (:1044)
	if (JumpBoost >= 0) JumpHeight += (float)(JumpBoost + 1) * 0.75f; // JUMP_BOOST (amplifier + 1) * 0.75 (:1045-1047)
	const float LookAheadDist = FMath::Max(CurrentSpeed * LookAheadSteps, 1.0f / MoveDistInverted); // Math.max(currentSpeed * 7.0F, 1.0F / moveDistInverted) (:1049)
	FVector SegBegin = MoveBegin, SegEnd = MoveEnd + MoveDir * (double)LookAheadDist; // (:1050-1051)
	const float PlayerWidth = 0.6f * (float)AttrScale; // getBbWidth (:1052)
	const float PlayerHeight = Height(); // getBbHeight (:1053)
	// testBox = AABB(segBegin, segEnd + (0, height, 0)).inflate(width, 0, width); the AABB constructor swaps per component (AABB.java:22-29) (:1054)
	const FVector TB0 = SegBegin, TB1 = SegEnd + FVector(0.0, (double)PlayerHeight, 0.0);
	const FBox3d TestBox(
		FVector(FMath::Min(TB0.X, TB1.X) - (double)PlayerWidth, FMath::Min(TB0.Y, TB1.Y), FMath::Min(TB0.Z, TB1.Z) - (double)PlayerWidth),
		FVector(FMath::Max(TB0.X, TB1.X) + (double)PlayerWidth, FMath::Max(TB0.Y, TB1.Y), FMath::Max(TB0.Z, TB1.Z) + (double)PlayerWidth));
	SegBegin.Y += 0.51; SegEnd.Y += 0.51; // (:1055-1056)
	const FVector RightOffset = FVector(-MoveDir.Z, 0.0, MoveDir.X) * (double)(PlayerWidth * 0.5f); // moveDir.cross((0,1,0)).scale(width * 0.5) (:1057-1058)
	const FVector LeftSegBegin = SegBegin - RightOffset, LeftSegEnd = SegEnd - RightOffset; // (:1059-1060)
	const FVector RightSegBegin = SegBegin + RightOffset, RightSegEnd = SegEnd + RightOffset; // (:1061-1062)
	TArray<FCollider> Colliders; Collect(TestBox, false, Colliders); // level().getCollisions(this, testBox), blocks only like the rest of this port (:1063-1064)
	float ObstacleHeight = -MAX_flt; // Float.NEGATIVE_INFINITY (:1065)
	bool bFound = false;
	for (const FCollider& Col : Colliders) // the collision stream, one shape at a time (:1064)
	{
		for (int32 CX = 0; CX + 1 < Col.S->C[0].Num() && !bFound; ++CX)
			for (int32 CY = 0; CY + 1 < Col.S->C[1].Num() && !bFound; ++CY)
				for (int32 CZ = 0; CZ + 1 < Col.S->C[2].Num() && !bFound; ++CZ)
				{
					if (!Col.S->IsFull(CX, CY, CZ)) continue;
					const FBox3d Cell(FVector(Col.Off.X + Col.S->C[0][CX], Col.Off.Y + Col.S->C[1][CY], Col.Off.Z + Col.S->C[2][CZ]),
						FVector(Col.Off.X + Col.S->C[0][CX + 1], Col.Off.Y + Col.S->C[1][CY + 1], Col.Off.Z + Col.S->C[2][CZ + 1])); // one aabb of the shape (toAabbs, :1064)
					if (!MCBoxSegOverlap(Cell, LeftSegBegin, LeftSegEnd) && !MCBoxSegOverlap(Cell, RightSegBegin, RightSegEnd)) continue; // (:1069)
					ObstacleHeight = (float)Cell.Max.Y; // (:1070)
					const FIntVector ObstaclePos(IFloor((Cell.Min.X + Cell.Max.X) * 0.5), IFloor((Cell.Min.Y + Cell.Max.Y) * 0.5), IFloor((Cell.Min.Z + Cell.Max.Z) * 0.5)); // getCenter -> BlockPos.containing (:1071-1072)
					for (int32 StepI = 1; (float)StepI < JumpHeight; ++StepI) // (:1074)
					{
						const FIntVector Above(ObstaclePos.X, ObstaclePos.Y + StepI, ObstaclePos.Z); // obstacleBlockPos.above(steps) (:1075)
						FVector OffA = FVector::ZeroVector;
						const FMCVoxelShape* AboveShape = CollisionShape(W->GetState(Above.X, Above.Y, Above.Z), Above, OffA);
						if (!AboveShape->IsEmpty()) // (:1078)
						{
							ObstacleHeight = (float)(OffA.Y + AboveShape->C[1].Last()); // blockShape.max(Axis.Y) + abovePos1.getY() (:1079); OffA already includes Above.Y (MCPhysics.cpp:219)
							if (ObstacleHeight - (float)Pos.Y > JumpHeight) return; // (:1080-1082)
						}
						if (StepI > 1) // (:1085-1091)
						{
							++Ceiling.Y; // ceilingPos.above() (:1086)
							FVector OffC = FVector::ZeroVector;
							if (!CollisionShape(W->GetState(Ceiling.X, Ceiling.Y, Ceiling.Z), Ceiling, OffC)->IsEmpty()) return; // (:1087-1090)
						}
					}
					bFound = true; // the shape stream loop ends at the first hit (:1093)
				}
		if (bFound) break;
	}
	if (ObstacleHeight != -MAX_flt) // (:1097)
	{
		const float YDelta = ObstacleHeight - (float)Pos.Y; // ydelta (:1098)
		if (!(YDelta <= 0.5f) && !(YDelta > JumpHeight)) AutoJumpTime = 1; // (:1099-1101)
	}
}

bool FMCPlayerPhysics::CanGlide() const // Player.java:1413-1415 over LivingEntity.java:3184-3196
{
	if (bFlying || bOnGround || bPassenger || Levitation >= 0) return false; // !flying, !onGround, !isPassenger, no LEVITATION
	return CanGlideUsing(ChestItemId, ChestItemDamage, ChestItemMaxDamage); // the only GLIDER item is the elytra (Items.java:1501), equippable slot CHEST
}

bool FMCPlayerPhysics::CanGlideUsing(int32 ItemId, int32 Damage, int32 MaxDamage) // LivingEntity.java:4038-4045
{
	// has GLIDER (only elytra, Items.java:1501), equippable slot == CHEST (pushed as the chest stack), !nextDamageWillBreak (ItemStack.java:449-451)
	return ItemId == MCItemModels::IdOf(TEXT("elytra")) && !(MaxDamage > 0 && Damage >= MaxDamage - 1);
}

double FMCPlayerPhysics::MaxSpeedAttr() const { return AttrMovementSpeed * (bSprinting ? 1.0 + (double)0.3f : 1.0); }

void FMCPlayerPhysics::AiStepLiving() // LivingEntity.aiStep
{
	if (NoJumpDelay > 0) --NoJumpDelay;
	if (Delta.X * Delta.X + Delta.Z * Delta.Z < 9.0e-6) Delta.X = Delta.Z = 0.0;
	if (FMath::Abs(Delta.Y) < 0.003) Delta.Y = 0.0;

	{ // LocalPlayer.applyInput / modifyInput
		FVector2f V = MoveVec;
		if (V.SizeSquared() != 0.0f)
		{
			V *= 0.98f;
			if (bUsingItem && !bPassenger) V *= UseSpeedMultiplier; // LocalPlayer.java:709-711: isUsingItem && !isPassenger -> scale(itemUseSpeedMultiplier()); per-item USE_EFFECTS.speedMultiplier (UseEffects.java:10 default 0.2F)
			if (bCrouching || (Pose == EMCPose::Swimming && !bInWater)) V *= (float)AttrSneakingSpeed;
			const float L = V.Size();
			if (L > 0.0f)
			{
				const FVector2f D = V * (1.0f / L);
				const float AX = FMath::Abs(D.X), AY = FMath::Abs(D.Y), T = AY > AX ? AX / AY : AY / AX;
				V = D * FMath::Min(L * FMath::Sqrt(1.0f + T * T), 1.0f);
			}
		}
		Xxa = V.X; Zza = V.Y; bJumping = K.bJump;
	}
	if (bDead || bSleeping) { bJumping = false; Xxa = Zza = 0.0f; } // LivingEntity.aiStep :3070-3073 isImmobile; Player.java:873-875 isImmobile = isDeadOrDying || isSleeping

	if (bJumping && !bFlying)
	{
		const double Threshold = bOnGround ? ((double)EyeHeight() < 0.4 ? 0.0 : 0.4) : 0.0;
		if (Water.Height > Threshold || Lava.Height > Threshold) Delta.Y += (double)0.04f;
		else if (bOnGround && NoJumpDelay == 0) { JumpFromGround(); NoJumpDelay = 10; }
	}
	else NoJumpDelay = 0;

	if (bFallFlying && Delta.Y > -0.5 && FallDistance > 1.0) FallDistance = 1.0; // LivingEntity.java:3096-3098 updateFallFlying -> Entity.checkFallDistanceAccumulation (Entity.java:3002-3006); the rest of updateFallFlying is server-only (:3164)
	if (SlowFalling >= 0 || Levitation >= 0) FallDistance = 0.0;
	Steps.Reset();
	Travel(FVector((double)Xxa, 0.0, (double)Zza));
	EffectsFromBlocks();
}

void FMCPlayerPhysics::JumpFromGround()
{
	const float Here = StateAt(BlockPosition()).JumpFactor, Below = StateAt(OnPos(0.500001f)).JumpFactor;
	const float Power = (float)AttrJumpStrength * (Here == 1.0f ? Below : Here) + (JumpBoost >= 0 ? 0.1f * (JumpBoost + 1.0f) : 0.0f);
	if (Power <= 1.0e-5f) return;
	Delta.Y = FMath::Max((double)Power, Delta.Y);
	if (bSprinting) { const float A = YRot * RAD; Delta.X += -MSin(A) * 0.2; Delta.Z += MCos(A) * 0.2; }
}

// ---------------------------------------------------------------- travel

double FMCPlayerPhysics::Gravity() const { return Delta.Y <= 0.0 && SlowFalling >= 0 ? FMath::Min(AttrGravity, 0.01) : AttrGravity; }

float FMCPlayerPhysics::FlyingSpeed() const
{
	if (bFlying) return bSprinting ? AbilityFlySpeed * 2.0f : AbilityFlySpeed;
	return bSprinting ? 0.025999999f : 0.02f;
}

void FMCPlayerPhysics::MoveRelative(float S, const FVector& In)
{
	const double L = In.SizeSquared();
	if (L < 1.0e-7) return;
	const FVector M = (L > 1.0 ? Norm(In) : In) * (double)S;
	const float Sn = MSin(YRot * RAD), Cs = MCos(YRot * RAD);
	Delta += FVector(M.X * Cs - M.Z * Sn, M.Y, M.Z * Cs + M.X * Sn);
}

void FMCPlayerPhysics::Travel(FVector In) // Player.travel
{
	if (bSwimming)
	{
		const double Look = -MSin(XRot * RAD);
		const double Mul = Look < -0.2 ? 0.085 : 0.06;
		if (Look <= 0.0 || bJumping || StateAt(IFloor(Pos.X), IFloor(Pos.Y + 1.0 - 0.1), IFloor(Pos.Z)).Fluid != 0) Delta.Y += (Look - Delta.Y) * Mul;
	}
	if (bFlying) { const double Y = Delta.Y; TravelLiving(In); Delta.Y = Y * 0.6; }
	else TravelLiving(In);
}

void FMCPlayerPhysics::TravelLiving(const FVector& In)
{
	if (InLiquid() && !bFlying)
	{
		const bool bFalling = Delta.Y <= 0.0; const double OldY = Pos.Y, G = Gravity();
		if (bInWater) TravelInWater(In, G, bFalling, OldY); else TravelInLava(In, G, bFalling, OldY);
	}
	else if (bFallFlying) TravelFallFlying(In);
	else TravelInAir(In);
}

bool FMCPlayerPhysics::OnClimbable() const
{
	if (bFlying || bSpectator) return false;
	const FIntVector P = BlockPosition();
	const FMCPhysState& S = StateAt(P);
	if (bFallFlying && S.Has(MCPHYS_GLIDE_THROUGH)) return false;
	if (S.Has(MCPHYS_CLIMBABLE)) return true;
	if (S.Special != MCSP_OPEN_TRAPDOOR) return false;
	const FMCPhysState& B = StateAt(P.X, P.Y - 1, P.Z);
	return B.Special == MCSP_LADDER && B.Facing == S.Facing;
}

void FMCPlayerPhysics::TravelInAir(const FVector& In)
{
	const FIntVector Below = OnPos(0.500001f);
	const float BF = bOnGround ? ModFriction(StateAt(Below).Friction, (float)AttrFrictionModifier) : 1.0f;
	MoveRelative(bOnGround ? (BF > 0.6 ? Speed * (0.21600002f / (BF * BF * BF)) : Speed) : FlyingSpeed(), In);
	if (OnClimbable())
	{
		FallDistance = 0.0;
		const double M = (double)0.15f;
		Delta.X = FMath::Clamp(Delta.X, -M, M); Delta.Z = FMath::Clamp(Delta.Z, -M, M); Delta.Y = FMath::Max(Delta.Y, -M);
		const uint8 Sp = StateAt(BlockPosition()).Special;
		if (Delta.Y < 0.0 && Sp != MCSP_SCAFFOLDING && Sp != MCSP_SCAFFOLDING_BOTTOM && K.bShift) Delta.Y = 0.0;
	}
	Move(Delta);
	if ((bHorizontalCollision || bJumping) && (OnClimbable() || (bWasInPowderSnow && bLeatherBoots))) Delta.Y = 0.2;

	double Y = Delta.Y;
	if (Levitation >= 0) Y += (0.05 * (Levitation + 1) - Y) * 0.2;
	else if (W->IsChunkLoaded(Below.X >> 4, Below.Z >> 4)) Y -= Gravity();
	else Y = Pos.Y > W->MinY ? -0.1 : 0.0;
	const float Drag = ModFriction(0.91f, (float)AttrAirDragModifier), F = BF * Drag;
	Delta = FVector(Delta.X * F, Y * ModFriction(0.98f, (float)AttrAirDragModifier), Delta.Z * F);
}

FVector FMCPlayerPhysics::FluidFallingAdjusted(double G, bool bFalling, const FVector& M) const
{
	if (G == 0.0 || bSprinting) return M;
	const double Y = bFalling && FMath::Abs(M.Y - 0.005) >= 0.003 && FMath::Abs(M.Y - G / 16.0) < 0.003 ? -0.003 : M.Y - G / 16.0;
	return FVector(M.X, Y, M.Z);
}

void FMCPlayerPhysics::TravelInWater(const FVector& In, double G, bool bFalling, double OldY)
{
	float Slow = bSprinting ? 0.9f : 0.8f, S = 0.02f, Walker = (float)AttrWaterEfficiency;
	if (!bOnGround) Walker *= 0.5f;
	if (Walker > 0.0f) { Slow += (0.54600006f - Slow) * Walker; S += (Speed - S) * Walker; }
	if (DolphinsGrace >= 0) Slow = 0.96f;
	MoveRelative(S, In);
	Move(Delta);
	if (bHorizontalCollision && OnClimbable()) Delta.Y = 0.2;
	Delta = FluidFallingAdjusted(G, bFalling, FVector(Delta.X * Slow, Delta.Y * (double)0.8f, Delta.Z * Slow));
	JumpOutOfFluid(OldY);
}

void FMCPlayerPhysics::TravelInLava(const FVector& In, double G, bool bFalling, double OldY)
{
	MoveRelative(0.02f, In);
	Move(Delta);
	if (Lava.Height > ((double)EyeHeight() < 0.4 ? 0.0 : 0.4)) Delta *= 0.5;
	else Delta = FluidFallingAdjusted(G, bFalling, FVector(Delta.X * 0.5, Delta.Y * (double)0.8f, Delta.Z * 0.5));
	if (G != 0.0) Delta.Y += -G / 4.0;
	JumpOutOfFluid(OldY);
}

void FMCPlayerPhysics::JumpOutOfFluid(double OldY)
{
	if (!(bJumping || bSwimming) || !bHorizontalCollision) return;
	// Entity.isFree: the moved box is free of blocks and fluids.
	const FBox3d B = Box().ShiftBy(FVector(Delta.X, Delta.Y + (double)0.6f - Pos.Y + OldY, Delta.Z));
	if (!NoCollision(B)) return;
	for (int32 X = IFloor(B.Min.X); X < FMath::CeilToInt32(B.Max.X); ++X) for (int32 Y = IFloor(B.Min.Y); Y < FMath::CeilToInt32(B.Max.Y); ++Y) for (int32 Z = IFloor(B.Min.Z); Z < FMath::CeilToInt32(B.Max.Z); ++Z)
		if (StateAt(X, Y, Z).Fluid) return;
	Delta.Y = (double)0.3f;
}

void FMCPlayerPhysics::TravelFallFlying(const FVector& In)
{
	if (OnClimbable()) { TravelInAir(In); bFallFlying = false; return; }
	const float Lean = XRot * RAD;
	const FVector Look(-MSin(YRot * RAD) * MCos(Lean), -MSin(Lean), MCos(YRot * RAD) * MCos(Lean));
	const double LH = FMath::Sqrt(Look.X * Look.X + Look.Z * Look.Z), MH = FMath::Sqrt(Delta.X * Delta.X + Delta.Z * Delta.Z);
	const double G = Gravity(), Lift = FMath::Square(FMath::Cos((double)Lean));
	Delta.Y += G * (-1.0 + Lift * 0.75);
	if (Delta.Y < 0.0 && LH > 0.0) { const double C = Delta.Y * -0.1 * Lift; Delta += FVector(Look.X * C / LH, C, Look.Z * C / LH); }
	if (Lean < 0.0f && LH > 0.0) { const double C = MH * -MSin(Lean) * 0.04; Delta += FVector(-Look.X * C / LH, C * 3.2, -Look.Z * C / LH); }
	if (LH > 0.0) Delta += FVector((Look.X / LH * MH - Delta.X) * 0.1, 0.0, (Look.Z / LH * MH - Delta.Z) * 0.1);
	Delta = FVector(Delta.X * (double)0.99f, Delta.Y * (double)0.98f, Delta.Z * (double)0.99f);
	Move(Delta);
}

// ---------------------------------------------------------------- move

bool FMCPlayerPhysics::CanFallAtLeast(double DX, double DZ, double MinHeight) const
{
	const FBox3d B = Box();
	return NoCollision(FBox3d(FVector(B.Min.X + 1.0e-7 + DX, B.Min.Y - MinHeight - 1.0e-7, B.Min.Z + 1.0e-7 + DZ), FVector(B.Max.X - 1.0e-7 + DX, B.Min.Y, B.Max.Z - 1.0e-7 + DZ)));
}

FVector FMCPlayerPhysics::BackOffFromEdge(const FVector& D) const // Player.maybeBackOffFromEdge
{
	const float Down = (float)AttrStepHeight;
	if (bFlying || D.Y > 0.0 || !K.bShift) return D;
	if (!(bOnGround || (FallDistance < Down && !CanFallAtLeast(0.0, 0.0, Down - FallDistance)))) return D;
	double X = D.X, Z = D.Z;
	const double SX = FMath::Sign(X) * 0.05, SZ = FMath::Sign(Z) * 0.05;
	while (X != 0.0 && CanFallAtLeast(X, 0.0, Down)) { if (FMath::Abs(X) <= 0.05) { X = 0.0; break; } X -= SX; }
	while (Z != 0.0 && CanFallAtLeast(0.0, Z, Down)) { if (FMath::Abs(Z) <= 0.05) { Z = 0.0; break; } Z -= SZ; }
	while (X != 0.0 && Z != 0.0 && CanFallAtLeast(X, Z, Down))
	{
		if (FMath::Abs(X) <= 0.05) X = 0.0; else X -= SX;
		if (FMath::Abs(Z) <= 0.05) Z = 0.0; else Z -= SZ;
	}
	return FVector(X, D.Y, Z);
}

void FMCPlayerPhysics::PistonMove(FVector D, const FMCPhysWorld& World)
{
	if (!bValid || D.SizeSquared() <= 1.0e-7) return;
	for (int32 a = 0; a < 3; ++a) if (D[a] != 0.0) { const double N = FMath::Clamp(D[a] + PistonDeltas[a], -0.51, 0.51); D[a] = N - PistonDeltas[a]; PistonDeltas[a] = N; if (FMath::Abs(D[a]) <= (double)1.0e-5f) return; break; } // limitPistonMovement
	const FMCPhysWorld* Old = W; W = &World; const int32 Was = Steps.Num(); Move(D, true); if (Steps.Num() > Was) Steps.SetNum(Was); W = Old;
}

void FMCPlayerPhysics::RiptideLaunch(float XD, float YD, float ZD, const FMCPhysWorld& World) // TridentItem.java:91-106 riptide launch on release
{
	if (!bValid) return;
	Delta.X += XD; Delta.Y += YD; Delta.Z += ZD; // :101 player.push(xd, yd, zd) -> Entity.push addDeltaMovement (Entity.java:1959-1963)
	if (bOnGround) { const FMCPhysWorld* Old = W; W = &World; Move(FVector(0.0, 1.1999999, 0.0)); W = Old; } // :103-106 if (player.onGround()) player.move(MoverType.SELF, 0.0F, 1.1999999F, 0.0F)
}

void FMCPlayerPhysics::ShulkerPush(FVector D, const FMCPhysWorld& World) // Shulker.java:256-257: entity.move(MoverType.SHULKER, push * direction step)
{
	if (!bValid || D.SizeSquared() <= 1.0e-7) return;
	const FMCPhysWorld* Old = W; W = &World; Move(D); W = Old; // MoverType.SHULKER takes the plain non-PISTON path (Entity.java:743-761)
}

bool FMCPlayerPhysics::IsPushable(const FMCPhysWorld& World) // LivingEntity.java:3346-3350; client: the ServerLevel ternary is false, so isAlive && !isSpectator && !onClimbable
{
	const FMCPhysWorld* Old = W; W = &World; const bool bClimb = !bFlying && OnClimbable(); W = Old; // W is only set inside Tick; // Player.java:2010-2012 onClimbable override: flying -> false
	return !bDead && !bSpectator && !bClimb;
}

void FMCPlayerPhysics::PushedBy(double PX, double PZ, const FMCPhysWorld& World) // Entity.push(Entity) :1918-1947, this = the pushed player, entity = the pusher; the :1919 isPassengerOfSameVehicle and :1920 noPhysics gates are checked by the caller
{
	double XA = PX - Pos.X, ZA = PZ - Pos.Z; // :1921-1922 xa = entity.getX()
	double DD = FMath::Max(FMath::Abs(XA), FMath::Abs(ZA)); // :1923 Mth.absMax(xa, za)
	if (DD < (double)0.01f) return; // :1924 if (dd >= 0.01F): the float literal promotes to double
	DD = FMath::Sqrt(DD); // :1925 dd = Math.sqrt(dd)
	XA /= DD; ZA /= DD; // :1926-1927 xa /= dd; za /= dd
	double Pow = 1.0 / DD; if (Pow > 1.0) Pow = 1.0; // :1928-1931 pow = 1.0 / dd capped at 1.0
	XA *= Pow; ZA *= Pow; // :1933-1934 xa *= pow; za *= pow
	XA *= (double)0.05f; ZA *= (double)0.05f; // :1935-1936 xa *= 0.05F; za *= 0.05F, float literal promotes to double
	if (IsPushable(World)) { Delta.X += -XA; Delta.Z += -ZA; } // :1941-1943 !entity.isVehicle() (the player carries no one, not tracked client-side) && entity.isPushable() -> entity.push(xa, 0, za) = -XA/-ZA here; :1959-1963 addDeltaMovement
}

void FMCPlayerPhysics::Move(FVector D, bool bPiston) // Entity.move(SELF or PISTON)
{
	if (bSpectator) { Pos += D; bHorizontalCollision = bVerticalCollision = bVerticalCollisionBelow = bMinorHorizontalCollision = false; return; }
	if (StuckMul.SizeSquared() > 1.0e-7) { if (!bPiston) D *= StuckMul; StuckMul = FVector::ZeroVector; Delta = FVector::ZeroVector; }
	if (!bPiston) D = BackOffFromEdge(D);
	const FVector M = Collide(D);
	const double L = M.SizeSquared();
	const FVector Before = Pos;
	if (L > 1.0e-7 || D.SizeSquared() - L < 1.0e-7) { Steps.Add({ Pos, Pos + M, D }); Pos += M; }
	const bool bX = !NearEq(D.X, M.X), bZ = !NearEq(D.Z, M.Z);
	bHorizontalCollision = bX || bZ;
	bVerticalCollision = D.Y != M.Y;
	bVerticalCollisionBelow = bVerticalCollision && D.Y < 0.0;
	bOnGround = bVerticalCollisionBelow;
	CheckSupport(&M);

	bMinorHorizontalCollision = false;
	if (bHorizontalCollision) // LocalPlayer.isHorizontalCollisionMinor
	{
		const double Sn = MSin(YRot * RAD), Cs = MCos(YRot * RAD);
		const double GX = Xxa * Cs - Zza * Sn, GZ = Zza * Cs + Xxa * Sn, AL = GX * GX + GZ * GZ, ML = M.X * M.X + M.Z * M.Z;
		if (AL >= (double)1.0e-5f && ML >= (double)1.0e-5f) bMinorHorizontalCollision = FMath::Acos((GX * M.X + GZ * M.Z) / FMath::Sqrt(AL * ML)) < (double)0.13962634f;
	}
	if ((FMath::Abs(D.Y) > 0.0 && bVerticalCollision) || bHorizontalCollision) Bounce(StateAt(OnPos(0.2f)), bX, bZ, M);
	EmitSteps(M);

	if (!bFlying && !bFallFlying) // LivingEntity.getBlockSpeedFactor
	{
		const FMCPhysState& Here = StateAt(BlockPosition());
		const bool bWaterBlock = Here.Special == MCSP_WATER_BLOCK || Here.Special == MCSP_BUBBLE_UP || Here.Special == MCSP_BUBBLE_DOWN;
		float F = !bWaterBlock && Here.SpeedFactor == 1.0f ? StateAt(OnPos(0.500001f)).SpeedFactor : Here.SpeedFactor;
		F = FMath::Lerp(F, 1.0f, (float)AttrMovementEfficiency);
		Delta.X *= F; Delta.Z *= F;
	}
	UpdateAutoJump((float)(Pos.X - Before.X), (float)(Pos.Z - Before.Z)); // LocalPlayer.move (:997-999): delta of the actual move, then updateAutoJump
	WalkDist += FMath::Sqrt((float)FMath::Square(Pos.X - Before.X) + (float)FMath::Square(Pos.Z - Before.Z)) * 0.6f; // addWalkedDistance(length * 0.6) (:1000)
}

void FMCPlayerPhysics::EmitSteps(const FVector& M) // Entity.applyMovementEmissionAndPlaySound
{
	if (bFlying || (bOnGround && K.bShift)) return; // Player.java:1619-1621: isDiscrete = isShiftKeyDown (Entity.java:2789), for the own player the key (LocalPlayer.java:676)
	auto Climbable = [](const FMCPhysState& S) { return S.Has(MCPHYS_CLIMBABLE) || S.Special == MCSP_POWDER_SNOW; };
	const FIntVector On = OnPos(1.0e-5f), Effect = OnPos(0.2f); const FMCPhysState& OnState = StateAt(On);
	MoveDist += (float)((Climbable(OnState) ? M.Size() : FMath::Sqrt(M.X * M.X + M.Z * M.Z)) * (double)0.6f);
	if (MoveDist <= NextStep || OnState.Has(MCPHYS_AIR)) return;
	auto Walks = [&](const FMCPhysState& S) { return !S.Has(MCPHYS_AIR) && (bOnGround || Climbable(S) || (bCrouching && M.Y == 0.0)) && !bSwimming; };
	const bool bEffect = Walks(StateAt(Effect));
	const float Swim = (float)FMath::Sqrt(Delta.X * Delta.X * (double)0.2f + Delta.Y * Delta.Y + Delta.Z * Delta.Z * (double)0.2f);
	if (bEffect) StepSounds.Add({ Effect, false, Swim });
	if (bEffect || (On != Effect && Walks(OnState))) NextStep = (float)((int32)MoveDist + 1);
	else if (bInWater) { NextStep = (float)((int32)MoveDist + 1); StepSounds.Add({ Effect, true, Swim }); }
}

void FMCPlayerPhysics::Bounce(const FMCPhysState& E, bool bX, bool bZ, const FVector& M) // Entity.restituteMovementAfterCollisions
{
	if (bX) Delta.X = 0.0;
	if (bZ) Delta.Z = 0.0;
	if (!bVerticalCollision) return;
	const double Y = Delta.Y;
	double Rest = 0.0;
	if (bVerticalCollisionBelow && !(-Y <= Gravity()) && !K.bShift && !E.Has(MCPHYS_SUPPRESS_BOUNCE)) Rest = E.Bounce;
	if (Rest > 0.0)
	{
		const double Part = M.Y / Y;
		Delta.Y = (Part * Gravity() - Y) * FMath::Lerp(1.0, (double)ModFriction(0.98f, (float)AttrAirDragModifier), Part) * Rest;
	}
	else Delta.Y = 0.0;
}

void FMCPlayerPhysics::CheckSupport(const FVector* M) // Entity.checkSupportingBlock, CollisionGetter.findSupportingBlock
{
	if (!bOnGround) { bOnGroundNoBlocks = false; bHasSupport = false; return; }
	auto Find = [this](const FBox3d& Area, FIntVector& Out)
	{
		TArray<FCollider> C; Collect(Area, false, C, true);
		bool bFound = false; double Best = MAX_dbl;
		for (const FCollider& S : C)
		{
			const FIntVector& P = S.Block;
			const double Dist = FMath::Square(P.X + 0.5 - Pos.X) + FMath::Square(P.Y + 0.5 - Pos.Y) + FMath::Square(P.Z + 0.5 - Pos.Z);
			const bool bAfter = P.Y != Out.Y ? Out.Y < P.Y : P.Z != Out.Z ? Out.Z < P.Z : Out.X < P.X; // Vec3i.compareTo
			if (Dist < Best || (Dist == Best && (!bFound || bAfter))) { Out = P; Best = Dist; bFound = true; }
		}
		return bFound;
	};
	const FBox3d B = Box();
	const FBox3d Area(FVector(B.Min.X, B.Min.Y - 1.0e-6, B.Min.Z), FVector(B.Max.X, B.Min.Y, B.Max.Z));
	FIntVector P = FIntVector::ZeroValue;
	bool bFound = Find(Area, P);
	if (bFound || bOnGroundNoBlocks) { bHasSupport = bFound; Support = P; }
	else if (M) { bFound = Find(Area.ShiftBy(FVector(-M->X, 0.0, -M->Z)), P); bHasSupport = bFound; Support = P; }
	bOnGroundNoBlocks = !bFound;
}

FIntVector FMCPlayerPhysics::OnPos(float Offset) const // Entity.getOnPos
{
	if (bHasSupport)
	{
		if (!(Offset > 1.0e-5f)) return Support;
		const FMCPhysState& S = StateAt(Support);
		const bool bTall = (Offset <= 0.5f && S.Has(MCPHYS_FENCE)) || S.Has(MCPHYS_WALL) || S.Has(MCPHYS_FENCE_GATE);
		return bTall ? Support : FIntVector(Support.X, IFloor(Pos.Y - Offset), Support.Z);
	}
	return FIntVector(IFloor(Pos.X), IFloor(Pos.Y - Offset), IFloor(Pos.Z));
}

// Entity.applyEffectsFromBlocks: stepOn, then every block and fluid the box swept through this tick (each once).
void FMCPlayerPhysics::EffectsFromBlocks()
{
	if (bSpectator) return;
	if (bOnGround && StateAt(OnPos(0.2f)).Special == MCSP_SLIME) // SlimeBlock.stepOn
	{
		const double AY = FMath::Abs(Delta.Y);
		if (AY < 0.1 && !K.bShift) { const double S = 0.4 + AY * 0.2; Delta.X *= S; Delta.Z *= S; }
	}
	bool bTouchedWater = false, bTouchedLava = false;
	TSet<FIntVector> Seen;
	double FallenY = 0.0;
	for (const FStep& St : Steps)
	{
		FallenY += St.To.Y - St.From.Y;
		const bool bZFirst = FMath::Abs(St.Orig.X) < FMath::Abs(St.Orig.Z);
		const int32 Order[3] = { 1, bZFirst ? 2 : 0, bZFirst ? 0 : 2 };
		FVector P = St.From;
		for (int32 i = 0; i < 3; ++i)
		{
			FVector N = P; N[Order[i]] = St.To[Order[i]];
			if (N == P && !(i == 2 && St.From == St.To)) continue;
			const FBox3d Target = Deflate(BoxFor(Pose, N), (double)1.0e-5f);
			const FBox3d Sweep = Expand(Deflate(BoxFor(Pose, P), (double)1.0e-5f), N - P);
			const bool bFar = FVector::DistSquared(P, N) > FMath::Square(0.9999900000002526);
			for (int32 X = IFloor(Sweep.Min.X); X <= IFloor(Sweep.Max.X); ++X) for (int32 Y = IFloor(Sweep.Min.Y); Y <= IFloor(Sweep.Max.Y); ++Y) for (int32 Z = IFloor(Sweep.Min.Z); Z <= IFloor(Sweep.Max.Z); ++Z)
			{
				const FMCPhysState& S = StateAt(X, Y, Z);
				if (S.Fluid == 0 && S.Special == MCSP_NONE) continue;
				if (S.Special == MCSP_POWDER_SNOW && FallDistance > 2.5 && Sweep.Min.Y >= Y + (double)0.9f) continue; // PowderSnowBlock.java:110-121 getEntityInsideCollisionShape: FALLING_COLLISION_SHAPE, else the full block
				bool bSeen = false; Seen.FindOrAdd(FIntVector(X, Y, Z), &bSeen);
				if (bSeen) continue;
				if (S.Fluid && Sweep.Min.Y < Y + FluidHeight(X, Y, Z, S)) (S.Fluid == 1 ? bTouchedWater : bTouchedLava) = true;
				switch (S.Special)
				{
				case MCSP_COBWEB: FallDistance = 0.0; StuckMul = Weaving >= 0 ? FVector(0.5, 0.25, 0.5) : FVector(0.25, (double)0.05f, 0.25); break;
				case MCSP_BERRY_BUSH: FallDistance = 0.0; StuckMul = FVector((double)0.8f, 0.75, (double)0.8f); break;
				case MCSP_POWDER_SNOW:
					bInPowderSnow = true;
					if (StateAt(BlockPosition()).Special == MCSP_POWDER_SNOW) { FallDistance = 0.0; StuckMul = FVector((double)0.9f, 1.5, (double)0.9f); }
					break;
				case MCSP_HONEY: // HoneyBlock.isSlidingDown / doSlideMovement
				{
					const double Old = Delta.Y / (double)0.98f + 0.08;
					const double Reach = 0.4375 + (double)(0.6f / 2.0f);
					if (!bOnGround && Pos.Y <= Y + 0.9375 - 1.0e-7 && Old < -0.08 && (FMath::Abs(X + 0.5 - Pos.X) + 1.0e-7 > Reach || FMath::Abs(Z + 0.5 - Pos.Z) + 1.0e-7 > Reach))
					{
						if (Old < -0.13) { const double R = -0.05 / Old; Delta.X *= R; Delta.Z *= R; }
						Delta.Y = (-0.05 - 0.08) * (double)0.98f; FallDistance = 0.0;
						if (MCSound_Random().NextIntBound(5) == 0) MCSoundManager::PlayPlayer(TEXT("block.honey_block.slide")); // maybeDoSlideEffects (:125-131)
					}
					break;
				}
				case MCSP_BUBBLE_UP: case MCSP_BUBBLE_DOWN:
				{
					if (bFlying || !(bFar || Target.Intersect(FBox3d(FVector(X, Y, Z), FVector(X + 1.0, Y + 1.0, Z + 1.0))))) break;
					const FMCPhysState& Up = StateAt(X, Y + 1, Z);
					const bool bOpen = FMCPhysicsData::Get().Shape(Up.Collision).IsEmpty() && Up.Fluid == 0, bDown = S.Special == MCSP_BUBBLE_DOWN;
					Delta.Y = bOpen ? (bDown ? FMath::Max(-0.9, Delta.Y - 0.03) : FMath::Min(1.8, Delta.Y + 0.1)) : (bDown ? FMath::Max(-0.3, Delta.Y - 0.03) : FMath::Min(0.7, Delta.Y + 0.06));
					if (!bOpen) FallDistance = 0.0;
					break;
				}
				default: break;
				}
			}
			P = N;
		}
	}
	// Entity.updateFallDistanceAndCheckFallDamage (the damage itself is the server's).
	if (FallenY < 0.0) FallDistance -= FallenY;
	if (bInWater || bTouchedWater) FallDistance = 0.0; else if (Lava.Height > 0.0) FallDistance *= 0.5;
	if (bOnGround) { if (FallDistance > 0.0) { LandedFall = FallDistance; LandedOn = OnPos(0.2f); } FallDistance = 0.0; }
}

// ---------------------------------------------------------------- block ray

// getVisualShape: 0 empty (TransparentBlock: glass and copper grates, IronBarsBlock: panes and bars, PowderSnowBlock), 1 the outline
// (FenceBlock, SnowLayerBlock; MudBlock and SoulSandBlock a full block, which their outline is), 2 the collision shape (BlockBehaviour)
static int32 MCPhys_VisualKind(uint32 Id)
{
	const FMCBlockState* B = GMCBlockRegistry.GetState(Id);
	if (!B) return 2;
	FString N = B->Name; N.RemoveFromStart(TEXT("minecraft:"));
	if (N.EndsWith(TEXT("glass")) || N.EndsWith(TEXT("glass_pane")) || N.EndsWith(TEXT("copper_grate")) || N.EndsWith(TEXT("copper_bars")) || N == TEXT("iron_bars") || N == TEXT("powder_snow")) return 0;
	return N.EndsWith(TEXT("_fence")) || N == TEXT("snow") || N == TEXT("mud") || N == TEXT("soul_sand") ? 1 : 2;
}

FMCOutlineHit MCPhys_ClipOutline(const FMCPhysWorld& W, const FVector& From, const FVector& To, int32 Mode) // BlockGetter.clip / traverseBlocks
{
	FMCOutlineHit H;
	const FMCPhysicsData& D = FMCPhysicsData::Get();
	if (From == To || !D.IsLoaded()) return H;
	const FVector Diff = To - From;
	auto Test = [&](int32 X, int32 Y, int32 Z) -> bool
	{
		const uint32 Id = W.GetState(X, Y, Z);
		if (Id == 0) return false;
		const FMCPhysState& St = D.State(Id);
		const int32 Kind = Mode == 1 ? MCPhys_VisualKind(Id) : Mode ? 2 : 1;
		if (Kind == 0) return false;
		const FMCVoxelShape& S = Kind == 1 ? D.Outline(Id) : D.Shape(St.Collision);
		if (S.IsEmpty()) return false;
		FVector Off(X, Y, Z);
		if (St.Has(Kind == 1 ? MCPHYS_OUTLINE_OFFSET : MCPHYS_COLLISION_OFFSET)) Off += FMCPhysicsData::ShapeOffset(St, X, Z);
		const FVector T = From + Diff * 0.001;
		H.X = X; H.Y = Y; H.Z = Z;
		if (S.IsFull(FindIndex(S.C[0], Off.X, T.X), FindIndex(S.C[1], Off.Y, T.Y), FindIndex(S.C[2], Off.Z, T.Z)))
		{
			const FVector A = Diff.GetAbs();
			H.Face = A.Y >= A.X && A.Y >= A.Z ? (Diff.Y > 0 ? 0 : 1) : A.X > A.Z ? (Diff.X > 0 ? 4 : 5) : (Diff.Z > 0 ? 2 : 3);
			H.Location = T; H.bInside = true; H.bHit = true; return true;
		}
		double Best = 1.0; int32 Face = -1;
		auto Plane = [&](int32 A, double Point, const FVector& Lo, const FVector& Hi, int32 F)
		{
			const int32 B = (A + 1) % 3, C = (A + 2) % 3;
			const double s = (Point - From[A]) / Diff[A], pb = From[B] + s * Diff[B], pc = From[C] + s * Diff[C];
			if (0.0 < s && s < Best && Lo[B] - 1.0e-7 < pb && pb < Hi[B] + 1.0e-7 && Lo[C] - 1.0e-7 < pc && pc < Hi[C] + 1.0e-7) { Best = s; Face = F; }
		};
		static const int32 LowFace[3] = { 4, 0, 2 }, HighFace[3] = { 5, 1, 3 };
		for (int32 x = 0; x + 1 < S.C[0].Num(); ++x) for (int32 y = 0; y + 1 < S.C[1].Num(); ++y) for (int32 z = 0; z + 1 < S.C[2].Num(); ++z)
		{
			if (!S.IsFull(x, y, z)) continue;
			const FVector Lo(S.C[0][x] + Off.X, S.C[1][y] + Off.Y, S.C[2][z] + Off.Z), Hi(S.C[0][x + 1] + Off.X, S.C[1][y + 1] + Off.Y, S.C[2][z + 1] + Off.Z);
			for (int32 A = 0; A < 3; ++A) { if (Diff[A] > 1.0e-7) Plane(A, Lo[A], Lo, Hi, LowFace[A]); else if (Diff[A] < -1.0e-7) Plane(A, Hi[A], Lo, Hi, HighFace[A]); }
		}
		if (Face < 0) return false;
		H.Face = Face; H.Location = From + Diff * Best; H.bHit = true;
		return true;
	};
	const FVector T1 = To + (From - To) * -1.0e-7, F1 = From + (To - From) * -1.0e-7, Dl = T1 - F1;
	int32 B[3] = { IFloor(F1.X), IFloor(F1.Y), IFloor(F1.Z) };
	if (Test(B[0], B[1], B[2])) return H;
	int32 Sg[3]; double TD[3], T[3];
	for (int32 A = 0; A < 3; ++A)
	{
		Sg[A] = Dl[A] > 0 ? 1 : Dl[A] < 0 ? -1 : 0;
		TD[A] = Sg[A] == 0 ? MAX_dbl : Sg[A] / Dl[A];
		const double Fr = F1[A] - FMath::FloorToDouble(F1[A]);
		T[A] = Sg[A] == 0 ? MAX_dbl : TD[A] * (Sg[A] > 0 ? 1.0 - Fr : Fr);
	}
	while (T[0] <= 1.0 || T[1] <= 1.0 || T[2] <= 1.0)
	{
		const int32 A = T[0] < T[1] ? (T[0] < T[2] ? 0 : 2) : (T[1] < T[2] ? 1 : 2);
		B[A] += Sg[A]; T[A] += TD[A];
		if (Test(B[0], B[1], B[2])) return H;
	}
	H.bHit = false;
	return H;
}
