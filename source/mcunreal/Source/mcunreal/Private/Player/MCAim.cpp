#include "Player/MCAim.h"
#include "Entity/MCEntityPick.h"
#include "Gui/MCHud.h"
#include "Net/MCConnection.h"
#include "Player/MCBody.h"
#include "Player/MCPhysics.h"

FVector MCAim_Way(float Yaw, float Pitch) { const double Y = FMath::DegreesToRadians((double)Yaw), P = FMath::DegreesToRadians((double)Pitch), Flat = FMath::Cos(P); return FVector(-FMath::Sin(Y) * Flat, -FMath::Sin(P), FMath::Cos(Y) * Flat); }
static FVector HitPoint(const FMCBlockHit& H) { return FVector((double)H.PosX + H.CursorX, (double)H.PosY + H.CursorY, (double)H.PosZ + H.CursorZ); }
FMCAim MCAim_From(const UMCConnection& C, const FVector& Eye, const FVector& Way) // blocks and entities have reaches of their own; what is nearer hides the rest
{
	FMCAim Out; const double ToBlock = GMCPlayer.AttrBlockRange, ToEntity = GMCPlayer.AttrEntityRange; double Far = FMath::Max(ToBlock, ToEntity); if (MCRaycastSeen(C, Eye, Way, (float)Far, Out.Block)) { Far = FVector::Dist(Eye, HitPoint(Out.Block)); if (Far >= ToBlock) Out.Block = FMCBlockHit(); }
	MCEntityPick::FHit Hit; if (!MCEntityPick::Look(C.EntityStore, Eye, Way, Far, Hit)) return Out; Out.Block = FMCBlockHit(); if (Hit.DistSqr >= ToEntity * ToEntity) return Out; const FMCEntityRecord* E = C.EntityStore.Find(Hit.Owner); Out.Eid = Hit.Eid; Out.Point = Hit.Loc; Out.Feet = Hit.Pos; if (E) Out.Type = E->TypeName; return Out;
}
int32 MCAim_Fluid(const UMCConnection& C, const FVector& Eye, const FVector& Way, double Range, FIntVector& Where)
{
	FMCBlockHit Wall; if (MCRaycastBlocks(C, Eye, Way, (float)Range, Wall)) Range = FVector::Dist(Eye, HitPoint(Wall)); const FMCPhysicsData& Data = FMCPhysicsData::Get(); auto Of = [&](const FIntVector& B) -> const FMCPhysState& { return Data.State(C.GetBlockStateAt(B.X, B.Y, B.Z)); };
	FIntVector Cell = MCBody::Cell(Eye); double In = 0;
	while (In < Range) // through every cell that the look crosses
	{
		int32 Axis = 0; double Out = MAX_dbl; for (int32 A = 0; A < 3; ++A) if (Way[A] != 0) if (const double T = (Cell[A] + (Way[A] > 0) - Eye[A]) / Way[A]; T < Out) { Out = T; Axis = A; }
		if (const FMCPhysState& S = Of(Cell); S.Fluid && S.Amount == 8 && !S.Falling) { const double Surface = Cell.Y + (Of(Cell + FIntVector(0, 1, 0)).Fluid == S.Fluid ? 1 : 8.0 / 9), Low = Eye.Y + Way.Y * FMath::Min(Way.Y > 0 ? In : Out, Range); if (Low < Surface) { Where = Cell; return S.Fluid; } }
		In = Out; Cell[Axis] += Way[Axis] > 0 ? 1 : -1;
	}
	return 0;
}
bool MCAct_WithinBorder(int32 X, int32, int32 Z) { const auto& B = GMCHud.Border; return X >= B.MinX(0) && X < B.MaxX(0) && Z >= B.MinZ(0) && Z < B.MaxZ(0); }
int32 MCAct_LookedAtEntity(const UMCConnection& C, const FVector& Eye, const FVector& Way) { return MCAim_From(C, Eye, Way).Eid; }
bool MCAct_CollidesWithState(uint32 State, const FIntVector& At, const FBox3d& Box)
{
	FMCPhysWorld Only; Only.GetState = [&](int32 X, int32 Y, int32 Z) { return FIntVector(X, Y, Z) == At ? State : 0u; }; FMCVisitor Me; Me.Feet = GMCPlayer.Pos.Y; Me.Fell = GMCPlayer.FallDistance; Me.bSneaks = GMCPlayer.bCrouching; Me.bSoftBoots = GMCPlayer.bLeatherBoots; Me.bThings = Me.bBorder = false; return !MCBody::Free(Only, Box, Me);
}
