#include "Player/MCSolids.h"
#include "Entity/MCBabyDims.h"
#include "Entity/MCEntityKeys.generated.h"
#include "Entity/MCEntityStore.h"
#include "Gui/MCHud.h"
#include "Net/MCConnection.h"
#include "Player/MCPhysics.h"

namespace
{
TMap<int32, float> Lids; // how far every shulker is open
float Rise(float Open) { return 0.5f * (1 - FMath::Cos(Open * UE_PI)); } // the lid starts and ends slowly
int32 Meta(const FMCEntityRecord& E, int32 Key) { const FMCMetaValue* V = E.Metadata.Find(Key); return V ? V->IntVal : 0; }
}
float MCSolids_ShulkerPeek(int32 Eid) { return Lids.FindRef(Eid); }
void MCSolids_Fill(FMCPhysWorld& W, const UMCConnection& Conn)
{
	const FVector Me = GMCPlayer.Pos; W.Solids.Reset(); W.Border.Reset(); for (const auto& Pair : Conn.EntityStore.Entities) // what one can stand on: boats, shulkers, and a happy ghast from above or when it keeps still
	{
		const FMCEntityRecord& E = Pair.Value; if (FVector::DistSquared(E.Pos, Me) > 32 * 32 || E.Eid == Conn.Self.Vehicle) continue; const FString& T = E.TypeName; const bool bBoat = T.EndsWith(TEXT("_boat")) || T.EndsWith(TEXT("_raft")), bGhast = T.EndsWith(TEXT("happy_ghast")); if (!bBoat && (!(bGhast || T.EndsWith(TEXT("shulker"))) || (E.IsLiving() && E.Health() <= 0))) continue;
		const FVector2f Size = MCEntity_Box(E); FVector Lo = E.Pos - FVector(Size.X / 2, 0, Size.X / 2), Hi = E.Pos + FVector(Size.X / 2, Size.Y, Size.X / 2); if (bGhast && (MCEntity_IsBaby(E, TEXT("happy_ghast")) || (Me.Y < Hi.Y && !Meta(E, MCKey::HappyGhast::STAYS_STILL)))) continue; if (!bBoat && !bGhast) MCEntity_WorldBox(E, Lo, Hi); W.Solids.Add(FMCVoxelShape::Box(Lo.X, Lo.Y, Lo.Z, Hi.X, Hi.Y, Hi.Z));
	}
	const FMCWorldBorder& B = GMCHud.Border; W.BorderDistance = B.DistanceTo(Me.X, Me.Z); if (W.BorderDistance >= 64) return; constexpr double Far = 1e8; const double West = FMath::FloorToDouble(B.MinX(0)), North = FMath::FloorToDouble(B.MinZ(0)), East = FMath::CeilToDouble(B.MaxX(0)), South = FMath::CeilToDouble(B.MaxZ(0));
	W.Border = { FMCVoxelShape::Box(-Far, -Far, -Far, West, Far, Far), FMCVoxelShape::Box(East, -Far, -Far, Far, Far, Far), FMCVoxelShape::Box(West, -Far, -Far, East, Far, North), FMCVoxelShape::Box(West, -Far, South, East, Far, Far) }; // four walls around the world
}
void MCSolids_TickShulkers(const FMCPhysWorld& W, UMCConnection& Conn) // a lid that opens pushes the player away
{
	TMap<int32, float> Next; for (const auto& Pair : Conn.EntityStore.Entities)
	{
		const FMCEntityRecord& S = Pair.Value; if (S.TypeName != TEXT("shulker") && S.TypeName != TEXT("minecraft:shulker")) continue; const float Was = Lids.FindRef(S.Eid), Open = FMath::FInterpConstantTo(Was, Meta(S, MCKey::Shulker::DATA_PEEK_ID) * 0.01f, 1.0f, 0.05f); Next.Add(S.Eid, Open); if (Open <= Was || GMCPlayer.bSpectator || Conn.Self.Vehicle == S.Eid) continue;
		const int32 Away = FMath::Clamp(Meta(S, MCKey::Shulker::DATA_ATTACH_FACE_ID), 0, 5) ^ 1, Axis = Away < 2 ? 1 : Away < 4 ? 2 : 0; const bool bUp = (Away & 1) != 0; const double Size = S.Scale(), From = Rise(Was) * Size, To = Rise(Open) * Size; FBox3d Swept(S.Pos - FVector(Size / 2, 0, Size / 2), S.Pos + FVector(Size / 2, Size, Size / 2)); // where the lid has just gone through
		if (bUp) { Swept.Min[Axis] = Swept.Max[Axis] + From; Swept.Max[Axis] += To; } else { Swept.Max[Axis] = Swept.Min[Axis] - From; Swept.Min[Axis] -= To; } if (!Swept.Intersect(GMCPlayer.Bounds())) continue; FVector Push(0); Push[Axis] = bUp ? To - From : From - To; GMCPlayer.ShulkerPush(Push, W);
	}
	Lids = MoveTemp(Next);
}
