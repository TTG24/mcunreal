#include "Player/MCBody.h"
#include "World/MCBlockFx.h"

namespace
{
constexpr double Hair = 1e-7; // closer than that counts as touching
bool Before(const FIntVector& A, const FIntVector& B) { return A.Y != B.Y ? A.Y < B.Y : A.Z != B.Z ? A.Z < B.Z : A.X < B.X; }
template <typename F> bool Boxes(const FMCVoxelShape& S, const FVector& At, F&& Each) // the full boxes of a shape, until Each says true
{
	for (int32 X = 0; X + 1 < S.C[0].Num(); ++X) for (int32 Y = 0; Y + 1 < S.C[1].Num(); ++Y) for (int32 Z = 0; Z + 1 < S.C[2].Num(); ++Z) if (S.IsFull(X, Y, Z) && Each(FVector(S.C[0][X], S.C[1][Y], S.C[2][Z]) + At, FVector(S.C[0][X + 1], S.C[1][Y + 1], S.C[2][Z + 1]) + At)) return true; return false;
}
bool Meets(const FMCVoxelShape& S, const FVector& At, const FBox3d& B)
{
	if (S.IsEmpty()) return false; for (int32 A = 0; A < 3; ++A) if (S.C[A][0] + At[A] >= B.Max[A] - Hair || S.C[A].Last() + At[A] <= B.Min[A] + Hair) return false;
	return Boxes(S, At, [&](const FVector& Lo, const FVector& Hi) { return Hi.X > B.Min.X + Hair && Lo.X < B.Max.X - Hair && Hi.Y > B.Min.Y + Hair && Lo.Y < B.Max.Y - Hair && Hi.Z > B.Min.Z + Hair && Lo.Z < B.Max.Z - Hair; });
}
double Reach(const FMCObstacle& O, int32 A, const FBox3d& B, double Way) // how far along one axis until it stands in the way
{
	const int32 P = (A + 1) % 3, Q = (A + 2) % 3; Boxes(*O.Shape, O.At, [&](const FVector& Lo, const FVector& Hi)
	{
		if (Hi[P] <= B.Min[P] + Hair || Lo[P] >= B.Max[P] - Hair || Hi[Q] <= B.Min[Q] + Hair || Lo[Q] >= B.Max[Q] - Hair) return false;
		if (Way > 0) { if (const double Gap = Lo[A] - B.Max[A]; Gap >= -Hair) Way = FMath::Min(Way, Gap); } else if (const double Gap = Hi[A] - B.Min[A]; Gap <= Hair) Way = FMath::Max(Way, Gap); return false;
	});
	return Way;
}
FVector Current(const FMCPhysWorld& W, const FIntVector& B, const FMCPhysState& S) // which way a fluid runs: to where it stands lower, and down along walls
{
	static const FIntVector Sides[] = { { 0, 0, -1 }, { 0, 0, 1 }, { -1, 0, 0 }, { 1, 0, 0 } }; constexpr int32 FirstSide = 2; constexpr float Full = 8 / 9.0f; const float Own = S.Amount / 9.0f; FVector F = FVector::ZeroVector; bool bWall = false;
	for (int32 I = 0; I < 4; ++I)
	{
		const FMCPhysState& N = MCBody::At(W, B + Sides[I]); if (!N.Fluid || N.Fluid == S.Fluid) { float Lower = 0; if (N.Fluid) Lower = Own - N.Amount / 9.0f; else if (!N.Has(MCPHYS_BLOCKS_FLUID_FLOW)) if (const FMCPhysState& U = MCBody::At(W, B + Sides[I] - FIntVector(0, 1, 0)); U.Fluid == S.Fluid) Lower = Own - U.Amount / 9.0f + Full; F += FVector(Sides[I]) * Lower; }
		if (S.Falling) for (int32 Up = 0; Up < 2; ++Up) { const FMCPhysState& K = MCBody::At(W, B + Sides[I] + FIntVector(0, Up, 0)); bWall |= K.Fluid != S.Fluid && !K.Has(MCPHYS_ICE_BLOCK) && K.Sturdy(FirstSide + I); }
	}
	F = F.GetSafeNormal(1e-10); return bWall ? (F - FVector(0, 6, 0)).GetSafeNormal() : F;
}
}

const FMCPhysState& MCBody::At(const FMCPhysWorld& W, const FIntVector& B) { return FMCPhysicsData::Get().State(W.GetState(B.X, B.Y, B.Z)); }
FIntVector MCBody::Cell(const FVector& P) { return FIntVector(FMath::FloorToInt32(P.X), FMath::FloorToInt32(P.Y), FMath::FloorToInt32(P.Z)); }
FBox3d MCBody::Stand(const FVector& Feet, const FVector2f& Size) { const FVector Half(Size.X * 0.5, 0, Size.X * 0.5); return FBox3d(Feet - Half, Feet + FVector(Half.X, Size.Y, Half.Z)); }
FBox3d MCBody::Sweep(const FBox3d& B, const FVector& Way) { return FBox3d(B.Min + Way.ComponentMin(FVector::ZeroVector), B.Max + Way.ComponentMax(FVector::ZeroVector)); }

const FMCVoxelShape& MCBody::ShapeAt(const FMCPhysWorld& W, const FIntVector& B, const FMCVisitor& Who, FVector& Where)
{
	const FMCPhysicsData& D = FMCPhysicsData::Get(); const FMCPhysState& S = At(W, B); Where = FVector(B); const bool bAbove = Who.Feet > B.Y + 1 - 1e-5; switch (S.Special)
	{
	case MCSP_SCAFFOLDING: case MCSP_SCAFFOLDING_BOTTOM: return bAbove && !Who.bSneaks ? D.ScaffoldStable : S.Special == MCSP_SCAFFOLDING_BOTTOM && Who.Feet > B.Y - 1e-5 ? D.ScaffoldUnstableBottom : D.Empty; // carries whoever comes from above and does not sneak
	case MCSP_POWDER_SNOW: return Who.Fell > 2.5 ? D.PowderSnowFalling : Who.bSoftBoots && bAbove && !Who.bSneaks ? D.Cube : D.Empty;
	default: if (S.Has(MCPHYS_COLLISION_OFFSET)) Where += FMCPhysicsData::ShapeOffset(S, B.X, B.Z); return D.Shape(S.Collision);
	}
}
void MCBody::Obstacles(const FMCPhysWorld& W, const FBox3d& Box, const FMCVisitor& Who, TArray<FMCObstacle>& Out)
{
	auto Add = [&](const FMCVoxelShape& S, const FVector& Where, const FIntVector& Of) { if (Meets(S, Where, Box)) Out.Add({ &S, Where, Of }); };
	if (Who.bThings && !Who.bOnlySolid) { for (const FMCVoxelShape& S : W.Solids) Add(S, FVector::ZeroVector, Cell(FVector(S.C[0][0], S.C[1][0], S.C[2][0]))); const double Wide = FMath::Max3(Box.Max.X - Box.Min.X, Box.Max.Z - Box.Min.Z, 1.0); if (Who.bBorder && W.BorderDistance < 2 * Wide && W.BorderDistance > -Wide) for (const FMCVoxelShape& S : W.Border) Add(S, FVector::ZeroVector, Cell(Box.Min)); } // whoever is outside the border can come back in
	const bool bPistons = !Who.bOnlySolid && MCBlockFx::AnyPistons(); const FIntVector Lo = Cell(Box.Min - FVector(Hair)) - FIntVector(1), Hi = Cell(Box.Max + FVector(Hair)) + FIntVector(1); // one block further: some are larger than their place, and pistons carry blocks around
	for (int32 Z = Lo.Z; Z <= Hi.Z; ++Z) for (int32 Y = Lo.Y; Y <= Hi.Y; ++Y) for (int32 X = Lo.X; X <= Hi.X; ++X)
	{
		const int32 Rim = (X == Lo.X || X == Hi.X) + (Y == Lo.Y || Y == Hi.Y) + (Z == Lo.Z || Z == Hi.Z); if (Rim > (bPistons ? 2 : 1)) continue; const uint32 Id = W.GetState(X, Y, Z); if (!Id) continue; const FMCPhysState& S = FMCPhysicsData::Get().State(Id); const FIntVector B(X, Y, Z);
		if (S.Special == MCSP_MOVING_PISTON) { if (!Who.bOnlySolid) MCBlockFx::PistonShapes(B, [&](const FMCVoxelShape& Moving, const FVector& Where) { Add(Moving, Where, B); }); continue; } if (Rim == 2 || (Rim == 1 && !S.Has(MCPHYS_LARGE_COLLISION)) || (Who.bOnlySolid && !S.Has(MCPHYS_SUFFOCATING))) continue;
		FVector Where; const FMCVoxelShape& Shape = ShapeAt(W, B, Who, Where); Add(Shape, Where, B);
	}
}
bool MCBody::Free(const FMCPhysWorld& W, const FBox3d& Box, const FMCVisitor& Who) { TArray<FMCObstacle> All; Obstacles(W, Box, Who, All); return !All.Num(); }

FVector MCBody::Slide(const FVector& Way, const FBox3d& Box, const TArray<FMCObstacle>& All) // first up or down, then along the longer way
{
	if (!All.Num()) return Way; FVector Went = FVector::ZeroVector; const int32 Long = FMath::Abs(Way.X) < FMath::Abs(Way.Z) ? 2 : 0;
	for (const int32 A : { 1, Long, 2 - Long }) { double D = Way[A]; const FBox3d Now = Box.ShiftBy(Went); for (const FMCObstacle& O : All) { if (FMath::Abs(D) < Hair) { D = 0; break; } D = Reach(O, A, Now, D); } Went[A] = D; } return Went;
}
FVector MCBody::Walk(const FMCPhysWorld& W, const FVector& Way, const FBox3d& Box, const FMCVisitor& Who, float Step, bool bStands)
{
	if (Way.IsZero()) return Way; TArray<FMCObstacle> All; Obstacles(W, Sweep(Box, Way), Who, All); const FVector Flat = Slide(Way, Box, All); const bool bLands = Way.Y < 0 && Flat.Y != Way.Y; if (Step <= 0 || !(bLands || bStands) || (Flat.X == Way.X && Flat.Z == Way.Z)) return Flat;
	const FBox3d From = bLands ? Box.ShiftBy(FVector(0, Flat.Y, 0)) : Box; FBox3d Room = Sweep(From, FVector(Way.X, Step, Way.Z)); if (!bLands) Room.Min.Y -= 1e-5; FMCVisitor Steps = Who; Steps.bBorder = false; All.Reset(); Obstacles(W, Room, Steps, All); // stopped: tries every height that something in the way ends at, the lowest first
	TArray<float> Heights; for (const FMCObstacle& O : All) for (const double Y : O.Shape->C[1]) if (const float H = (float)(Y + O.At.Y - From.Min.Y); H >= 0 && H <= Step && H != (float)Flat.Y) Heights.AddUnique(H); Heights.Sort();
	for (const float H : Heights) if (const FVector Up = Slide(FVector(Way.X, H, Way.Z), From, All); Up.X * Up.X + Up.Z * Up.Z > Flat.X * Flat.X + Flat.Z * Flat.Z) return Up + FVector(0, From.Min.Y - Box.Min.Y, 0); return Flat;
}

void FMCFoothold::Find(const FMCPhysWorld& W, const FBox3d& Box, const FVector& Pos, bool bStands, const FVector& Moved, const FMCVisitor& Who)
{
	if (!bStands) { bHas = bFloats = false; return; } FMCVisitor Blocks = Who; Blocks.bThings = false; const FBox3d Under(Box.Min - FVector(0, 1e-6, 0), FVector(Box.Max.X, Box.Min.Y, Box.Max.Z));
	auto Look = [&](const FBox3d& Area) { TArray<FMCObstacle> All; MCBody::Obstacles(W, Area, Blocks, All); bHas = false; double Best = MAX_dbl; for (const FMCObstacle& O : All) if (const double D = FVector::DistSquared(FVector(O.Block) + 0.5, Pos); D < Best || (D == Best && Before(Block, O.Block))) { Best = D; Block = O.Block; bHas = true; } }; // the nearest one
	Look(Under); if (!bHas && !bFloats) Look(Under.ShiftBy(FVector(-Moved.X, 0, -Moved.Z))); bFloats = !bHas; // it may have just stepped off
}
FIntVector FMCFoothold::Below(const FMCPhysWorld& W, const FVector& Pos, float Down) const
{
	const int32 Y = FMath::FloorToInt32(Pos.Y - Down); if (!bHas) return FIntVector(FMath::FloorToInt32(Pos.X), Y, FMath::FloorToInt32(Pos.Z)); if (Down <= 1e-5f) return Block; const FMCPhysState& S = MCBody::At(W, Block); return S.Has(MCPHYS_WALL) || S.Has(MCPHYS_FENCE_GATE) || (Down <= 0.5f && S.Has(MCPHYS_FENCE)) ? Block : FIntVector(Block.X, Y, Block.Z); // these are higher than a block
}

double MCBody::WaterTop(const FMCPhysWorld& W, const FIntVector& B, const FMCPhysState& S) { return At(W, B + FIntVector(0, 1, 0)).Fluid == S.Fluid ? 1.0 : S.Amount / 9.0f; }
void MCBody::Soak(const FMCPhysWorld& W, const FBox3d& Box, const FVector& Feet, double EyeY, bool bCurrent, FMCMotionFluid& Water, FMCMotionFluid& Lava)
{
	Water = Lava = FMCMotionFluid(); const FIntVector Lo = Cell(Box.Min), Mid = Cell(Feet); for (int32 X = Lo.X; X < Box.Max.X; ++X) for (int32 Y = Lo.Y; Y < Box.Max.Y; ++Y) for (int32 Z = Lo.Z; Z < Box.Max.Z; ++Z)
	{
		const FIntVector B(X, Y, Z); const FMCPhysState& S = At(W, B); if (!S.Fluid) continue; const double Top = Y + WaterTop(W, B, S); if (Top < Box.Min.Y) continue; FMCMotionFluid& F = S.Fluid == 1 ? Water : Lava; F.SurfaceY = Top; F.Height = FMath::Max(F.Height, Top - Feet.Y);
		if (X == Mid.X && Z == Mid.Z && EyeY >= Y && EyeY <= (S.Amount == 8 && !S.Falling && At(W, B + FIntVector(0, 1, 0)).Sturdy(0) ? Y + 1 : Top)) F.bEyesInside = true; // under a ceiling it reaches right up to it
		if (bCurrent) { F.Pull += Current(W, B, S) * (F.Height < 0.4 ? F.Height : 1); ++F.Pulls; }
	}
	Water.bPresent = Water.Height > 0; Lava.bPresent = Lava.Height > 0;
}
bool MCBody::Climbable(const FMCPhysWorld& W, const FVector& Feet)
{
	const FIntVector B = Cell(Feet); const FMCPhysState& S = At(W, B); if (S.Has(MCPHYS_CLIMBABLE)) return true; if (S.Special != MCSP_OPEN_TRAPDOOR) return false; const FMCPhysState& U = At(W, B - FIntVector(0, 1, 0)); return U.Special == MCSP_LADDER && U.Facing == S.Facing; // an open trapdoor continues the ladder below it
}
float MCBody::SpeedFactor(const FMCPhysWorld& W, const FVector& Feet, const FMCFoothold& Foot, float Down) { const FMCPhysState& S = At(W, Cell(Feet)); const bool bWater = S.Special == MCSP_WATER_BLOCK || S.Special == MCSP_BUBBLE_UP || S.Special == MCSP_BUBBLE_DOWN; return bWater || S.SpeedFactor != 1 ? S.SpeedFactor : At(W, Foot.Below(W, Feet, Down)).SpeedFactor; }
float MCBody::JumpFactor(const FMCPhysWorld& W, const FVector& Feet, const FMCFoothold& Foot) { const float Here = At(W, Cell(Feet)).JumpFactor; return Here != 1 ? Here : At(W, Foot.Below(W, Feet, 0.500001f)).JumpFactor; }

double MCBody::Rebound(double Fall, double Went, double Gravity, float Air, double Spring) { if (Spring <= 0 || -Fall <= Gravity) return 0; const double Part = Went / Fall; return (Part * Gravity - Fall) * FMath::Lerp(1.0, (double)Air, Part) * Spring; } // Part: how much of the tick was over when it landed
FVector MCBody::Heading(const FVector& Want, float Yaw) { const double A = FMath::DegreesToRadians((double)Yaw), S = FMath::Sin(A), C = FMath::Cos(A); return FVector(Want.X * C - Want.Z * S, Want.Y, Want.Z * C + Want.X * S); }
FVector MCBody::Shove(const FVector& Want, float Strength, float Yaw) { const double L = Want.SizeSquared(); return L < Hair ? FVector::ZeroVector : Heading((L > 1 ? Want / FMath::Sqrt(L) : Want) * Strength, Yaw); }
float MCBody::Grip(float Speed, float Friction) { constexpr float Usual = 0.6f; return Friction > Usual ? Speed * FMath::Pow(Usual / Friction, 3) : Speed; } // ice gives less hold
double MCBody::Sink(double Speed, double Gravity, bool bFalls) { if (Gravity == 0) return Speed; constexpr double Least = 0.003; const double Now = Speed - Gravity / 16; return bFalls && FMath::Abs(Speed - 0.005) >= Least && FMath::Abs(Now) < Least ? -Least : Now; }
bool MCBody::ClimbsOut(const FMCPhysWorld& W, const FBox3d& Box, const FVector& Speed, double Rose, const FMCVisitor& Who)
{
	const FBox3d There = Box.ShiftBy(Speed + FVector(0, 0.6f - Rose, 0)); if (!Free(W, There, Who)) return false; const FIntVector Lo = Cell(There.Min); for (int32 X = Lo.X; X < There.Max.X; ++X) for (int32 Y = Lo.Y; Y < There.Max.Y; ++Y) for (int32 Z = Lo.Z; Z < There.Max.Z; ++Z) if (At(W, FIntVector(X, Y, Z)).Fluid) return false; return true;
}

FVector FMCMover::Try(const FMCPhysWorld& W, const FVector& Pos, const FVector& Way) { FMCVisitor Who; Who.Feet = Pos.Y; Hit = MCBody::Walk(W, Way, MCBody::Stand(Pos, Size), Who, Step, bStands); const double L = Hit.SizeSquared(); return L > Hair || Way.SizeSquared() - L < Hair ? Hit : FVector::ZeroVector; }
void FMCMover::Settle(const FMCPhysWorld& W, const FVector& Pos, FVector& Speed, const FVector& Way, const FVector&)
{
	constexpr double Same = 1e-5; const bool bX = FMath::Abs(Way.X - Hit.X) >= Same, bZ = FMath::Abs(Way.Z - Hit.Z) >= Same; bSide = bX || bZ; bUpDown = Way.Y != Hit.Y; bLanded = bUpDown && Way.Y < 0; bStands = bLanded; FMCVisitor Who; Who.Feet = Pos.Y; Foot.Find(W, MCBody::Stand(Pos, Size), Pos, bStands, Hit, Who);
	if (bUpDown) { const FMCPhysState& On = MCBody::At(W, Foot.Below(W, Pos, 0.2f)); Speed.Y = bLanded && !On.Has(MCPHYS_SUPPRESS_BOUNCE) ? MCBody::Rebound(Speed.Y, Hit.Y, Gravity, Air, On.Bounce * Spring) : 0; } if (bX) Speed.X = 0; if (bZ) Speed.Z = 0; const float F = MCBody::SpeedFactor(W, Pos, Foot, Down); Speed.X *= F; Speed.Z *= F;
}
