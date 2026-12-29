#include "Player/MCSolids.h"
#include "Entity/MCBabyDims.h"
#include "Entity/MCEntityKeys.generated.h"
#include "Entity/MCEntityStore.h"
#include "Gui/MCHud.h"
#include "Net/MCConnection.h"
#include "Player/MCPhysics.h"

struct FMCShulkerPeekState { float PeekO = 0.0f, Peek = 0.0f; }; // Shulker.java:233-234 currentPeekAmountO / currentPeekAmount
static TMap<int32, FMCShulkerPeekState> GShulkerPeeks; // by entity id
float MCSolids_ShulkerPeek(int32 Eid) { const FMCShulkerPeekState* St = GShulkerPeeks.Find(Eid); return St ? St->Peek : 0.0f; }

void MCSolids_Fill(FMCPhysWorld& W, const UMCConnection& Conn)
{
	W.Solids.Reset(); W.Border.Reset();
	const FVector Pp = GMCPlayer.Pos;
	for (const auto& Pair : Conn.EntityStore.Entities) // EntityGetter.getEntityCollisions (:54-72)
	{
		const FMCEntityRecord& E = Pair.Value; const FString& T = E.TypeName;
		if (FVector::DistSquared(E.Pos, Pp) > 1024.0 || E.Eid == Conn.Self.Vehicle) continue; // !isPassengerOfSameVehicle
		const bool bBoat = T.EndsWith(TEXT("_boat")) || T.EndsWith(TEXT("_raft")), bShulker = !bBoat && T.EndsWith(TEXT("shulker")), bGhast = !bBoat && T.EndsWith(TEXT("happy_ghast"));
		if (!bBoat && !bShulker && !bGhast) continue;
		if (!bBoat && E.IsLiving() && E.Health() <= 0.0f) continue; // isAlive
		if (bShulker) // Shulker.makeBoundingBox (:210-214): one block that grows away from the wall it sits on
		{
			FVector Lo, Hi; if (MCEntity_WorldBox(E, Lo, Hi)) W.Solids.Add(FMCVoxelShape::Box(Lo.X, Lo.Y, Lo.Z, Hi.X, Hi.Y, Hi.Z));
			continue;
		}
		const FVector2f B = MCEntity_Box(E); const double R = B.X * 0.5f, Top = E.Pos.Y + (double)B.Y;
		if (bGhast) // HappyGhast.canBeCollidedWith (:570-580)
		{
			const FMCMetaValue* Still = E.Metadata.Find(MCKey::HappyGhast::STAYS_STILL);
			if (MCEntity_IsBaby(E, TEXT("happy_ghast")) || !(Pp.Y >= Top || (Still && Still->IntVal != 0))) continue;
		}
		W.Solids.Add(FMCVoxelShape::Box(E.Pos.X - R, E.Pos.Y, E.Pos.Z - R, E.Pos.X + R, Top, E.Pos.Z + R));
	}
	const FMCWorldBorder& Bd = GMCHud.Border; W.BorderDistance = Bd.DistanceTo(Pp.X, Pp.Z);
	if (W.BorderDistance < 64.0) // WorldBorder.getCollisionShape (:444-455): everything outside of the rounded border
	{
		const double X0 = FMath::FloorToDouble(Bd.MinX(0.0f)), Z0 = FMath::FloorToDouble(Bd.MinZ(0.0f)), X1 = FMath::CeilToDouble(Bd.MaxX(0.0f)), Z1 = FMath::CeilToDouble(Bd.MaxZ(0.0f)), Far = 1.0e8;
		W.Border = { FMCVoxelShape::Box(-Far, -Far, -Far, X0, Far, Far), FMCVoxelShape::Box(X1, -Far, -Far, Far, Far, Far), FMCVoxelShape::Box(X0, -Far, -Far, X1, Far, Z0), FMCVoxelShape::Box(X0, -Far, Z1, X1, Far, Far) };
	}
}

// Shulker.java:179-180: updatePeekAmount -> onPeekAmountChange runs on the client too, so the push of an opening lid
// (entity.move(MoverType.SHULKER, ...) :257) is predicted here from the synced peek and attach face.
void MCSolids_TickShulkers(const FMCPhysWorld& W, UMCConnection& Conn)
{
	for (auto It = GShulkerPeeks.CreateIterator(); It; ++It) if (!Conn.EntityStore.Entities.Contains(It.Key())) It.RemoveCurrent();
	static const FVector MCDirSteps[6] = { FVector(0, -1, 0), FVector(0, 1, 0), FVector(0, 0, -1), FVector(0, 0, 1), FVector(-1, 0, 0), FVector(1, 0, 0) }; // Direction.java:32-37 normals: DOWN UP NORTH SOUTH WEST EAST; getStepX/Y/Z (:58-60)
	for (auto& Pair : Conn.EntityStore.Entities)
	{
		FMCEntityRecord& S = Pair.Value;
		FString ShType = S.TypeName; ShType.RemoveFromStart(TEXT("minecraft:")); // records may carry the prefixed name (firework loop below)
		if (ShType != TEXT("shulker")) continue;
		FMCShulkerPeekState& PS = GShulkerPeeks.FindOrAdd(S.Eid);
		PS.PeekO = PS.Peek; // Shulker.java:232 currentPeekAmountO = currentPeekAmount
		const FMCMetaValue* PeekMeta = S.Metadata.Find(MCKey::Shulker::DATA_PEEK_ID);
		const float TargetPeek = PeekMeta ? (float)PeekMeta->IntVal * 0.01f : 0.0f; // :233 getRawPeekAmount() * 0.01F (:497-499, default 0 :143)
		bool bPeekChanged = false;
		if (PS.Peek != TargetPeek) { PS.Peek = PS.Peek < TargetPeek ? FMath::Min(PS.Peek + 0.05f, TargetPeek) : FMath::Max(PS.Peek - 0.05f, TargetPeek); bPeekChanged = true; } // :238 Mth.approach(cur, target, 0.05F) in float (Mth.java), false when equal (:234-235)
		if (!bPeekChanged) continue; // :180 onPeekAmountChange only when the peek moved
		const float PhysPeek = 0.5f - FMath::Sin((0.5f + PS.Peek) * (float)UE_PI) * 0.5f; // :245 getPhysicalPeek(currentPeekAmount) (:216-218)
		const float PhysPeekOld = 0.5f - FMath::Sin((0.5f + PS.PeekO) * (float)UE_PI) * 0.5f; // :246 getPhysicalPeek(currentPeekAmountO)
		const FMCMetaValue* FaceMeta = S.Metadata.Find(MCKey::Shulker::DATA_ATTACH_FACE_ID);
		const int32 Dir = (FaceMeta ? FaceMeta->IntVal : 0) ^ 1; // :247 getAttachFace().getOpposite(); DEFAULT_ATTACH_FACE = DOWN (:81,:142), opposite = ordinal ^ 1 (Direction.java:32-37)
		const float Scale = S.Scale(); // :248 getScale()
		const float Push = (PhysPeek - PhysPeekOld) * Scale; // :248 (physicalPeek - physicalPeekOld) * getScale()
		if (Push <= 0.0f) continue; // :249 if (!(push <= 0.0F))
		const FVector D = MCDirSteps[FMath::Clamp(Dir, 0, 5)];
		const double Size = Scale; // :268 size parameter = getScale()
		FBox3d B(FVector(-0.5 * Size, 0.0, -0.5 * Size), FVector(0.5 * Size, Size, 0.5 * Size)); // :268
		const double MaxMov = FMath::Max((double)PhysPeekOld, (double)PhysPeek), MinMov = FMath::Min((double)PhysPeekOld, (double)PhysPeek); // :269-270 Math.max/min(progressFrom, progressTo)
		for (int32 A = 0; A < 3; ++A) { const double Dv = D[A] * MaxMov * Size; if (Dv < 0.0) B.Min[A] += Dv; else if (Dv > 0.0) B.Max[A] += Dv; } // :271-273 expandTowards(step * maxMovement * size) (AABB.java:161-187)
		for (int32 A = 0; A < 3; ++A) { const double Dv = -D[A] * (1.0 + MinMov) * Size; if (Dv < 0.0) B.Min[A] -= Dv; else if (Dv > 0.0) B.Max[A] -= Dv; } // :274-276 contract(-step * (1.0 + minMovement) * size) (AABB.java:129-155)
		B.Min += S.Pos; B.Max += S.Pos; // :277 aabb.move(position) (AABB.java:223-225 adds to both ends)
		if (GMCPlayer.bSpectator) continue; // EntitySelector.NO_SPECTATORS (:254); Player.noPhysics = isSpectator (Player.java:244)
		if (Conn.Self.Vehicle == S.Eid) continue; // :254 !e.isPassengerOfSameVehicle(this) (Entity.java:3709-3711 root vehicle compare)
		if (!B.Intersect(GMCPlayer.Bounds())) continue; // :250-253 level.getEntities overlap test (AABB.java:241-247 strict)
		GMCPlayer.ShulkerPush(FVector(Push * D.X, Push * D.Y, Push * D.Z), W); // :257 entity.move
	}
}
