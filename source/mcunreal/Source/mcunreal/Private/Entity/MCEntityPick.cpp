#include "Entity/MCEntityPick.h"
#include "Entity/MCBabyDims.h"
#include "Entity/MCEntityKeys.generated.h"
#include "Entity/MCEntityStore.h"
#include "Player/MCPhysics.h"

namespace
{
	struct FDragonBody { FVector2D History[64]; int32 Head = -1; FVector Part[MCEntityPick::DragonParts]; bool bReady = false; FVector2D Get(int32 Delay) const { return History[(Head - Delay) & 63]; } }; // DragonFlightHistory: X = y, Y = yRot
	TMap<int32, FDragonBody> GDragonBodies;
	const FVector2f GDragonPartSize[MCEntityPick::DragonParts] = { { 1, 1 }, { 3, 3 }, { 5, 3 }, { 2, 2 }, { 2, 2 }, { 2, 2 }, { 4, 2 }, { 4, 2 } }; // EnderDragon.java:93-100

	bool PickClip(const FVector& Lo, const FVector& Hi, const FVector& From, const FVector& To, FVector& Out) // AABB.clip: the first face the segment enters; nothing when it starts inside
	{
		const FVector D = To - From; double Best = 1.0; bool bHit = false;
		for (int32 A = 0; A < 3; ++A)
		{
			if (FMath::Abs(D[A]) <= 1.0e-7) continue; const double T = ((D[A] > 0.0 ? Lo[A] : Hi[A]) - From[A]) / D[A]; if (T <= 0.0 || T >= Best) continue; // AABB.clipPoint (:417-436)
			const int32 B = (A + 1) % 3, C = (A + 2) % 3; const double PB = From[B] + T * D[B], PC = From[C] + T * D[C];
			if (Lo[B] - 1.0e-7 < PB && PB < Hi[B] + 1.0e-7 && Lo[C] - 1.0e-7 < PC && PC < Hi[C] + 1.0e-7) { Best = T; bHit = true; }
		}
		if (bHit) Out = From + D * Best; return bHit;
	}
	bool PickInside(const FVector& Lo, const FVector& Hi, const FVector& P) { return P.X >= Lo.X && P.X < Hi.X && P.Y >= Lo.Y && P.Y < Hi.Y && P.Z >= Lo.Z && P.Z < Hi.Z; } // AABB.contains
	int32 PickRoot(const FMCEntityStore& Store, const FMCEntityRecord& E) { const FMCEntityRecord* R = &E; for (int32 i = 0; i < 16 && R->Vehicle; ++i) { const FMCEntityRecord* N = Store.Find(R->Vehicle); if (!N) break; R = N; } return R->Eid; }
	void PickBox(const FMCEntityRecord& E, const FString& T, FVector& Lo, FVector& Hi)
	{
		if (MCEntity_WorldBox(E, Lo, Hi)) return; const FVector P = E.GetRenderPos(); const FVector2f S = MCEntity_Box(E, T); Lo = FVector(P.X - S.X * 0.5, P.Y, P.Z - S.X * 0.5); Hi = FVector(P.X + S.X * 0.5, P.Y + S.Y, P.Z + S.X * 0.5);
	}
	// Level.getEntities: every entity the test may meet, dragon parts included. Fn(record, short type, id, position, box)
	template<typename F> void PickEach(const FMCEntityStore& Store, const FVector& SearchLo, const FVector& SearchHi, F&& Fn)
	{
		const auto Near = [&](const FVector& Lo, const FVector& Hi) { return Lo.X < SearchHi.X && Hi.X > SearchLo.X && Lo.Y < SearchHi.Y && Hi.Y > SearchLo.Y && Lo.Z < SearchHi.Z && Hi.Z > SearchLo.Z; };
		for (const TPair<int32, FMCEntityRecord>& KV : Store.Entities)
		{
			const FMCEntityRecord& E = KV.Value; const FVector P = E.GetRenderPos(); if (P.X < SearchLo.X - 32.0 || P.X > SearchHi.X + 32.0 || P.Z < SearchLo.Z - 32.0 || P.Z > SearchHi.Z + 32.0) continue; // no box reaches further than that
			const FString T = E.TypeName.StartsWith(TEXT("minecraft:")) ? E.TypeName.RightChop(10) : E.TypeName; FVector Lo, Hi;
			if (T == TEXT("ender_dragon"))
			{
				if (const FVector* Part = MCEntityPick::DragonAt(E.Eid)) for (int32 i = 0; i < MCEntityPick::DragonParts; ++i) { MCEntityPick::PartBox(Part[i], GDragonPartSize[i], Lo, Hi); if (Near(Lo, Hi)) Fn(E, T, E.Eid + i + 1, Part[i], Lo, Hi); }
				continue; // EnderDragon.isPickable is false
			}
			if (!MCEntity_IsPickable(E, T)) continue; PickBox(E, T, Lo, Hi); if (Near(Lo, Hi)) Fn(E, T, E.Eid, P, Lo, Hi);
		}
	}
}

void MCEntityPick::PartBox(const FVector& At, const FVector2f& S, FVector& Lo, FVector& Hi) { Lo = FVector(At.X - S.X * 0.5, At.Y, At.Z - S.X * 0.5); Hi = FVector(At.X + S.X * 0.5, At.Y + S.Y, At.Z + S.X * 0.5); }

bool MCEntityPick::Look(const FMCEntityStore& Store, const FVector& From, const FVector& Dir, double MaxDist, FHit& Out)
{
	const FVector To = From + Dir * MaxDist; double Nearest = MaxDist * MaxDist; bool bHit = false; const FVector Edge(2.0, 3.0, 2.0); // the camera entity's box, stretched and grown by one
	PickEach(Store, From.ComponentMin(To) - Edge, From.ComponentMax(To) + Edge, [&](const FMCEntityRecord& E, const FString& T, int32 Id, const FVector& P, FVector Lo, FVector Hi)
	{
		const double R = MCEntity_PickRadius(T); Lo -= FVector(R); Hi += FVector(R); FVector At; const bool bClip = PickClip(Lo, Hi, From, To, At);
		const auto Take = [&](const FVector& L) { Out.Eid = Id; Out.Owner = E.Eid; Out.Loc = L; Out.Pos = P; bHit = true; };
		if (PickInside(Lo, Hi, From))
		{
			if (T == TEXT("sulfur_cube") && !E.Equip[6].IsEmpty()) return; // SulfurCube.canBePickedFromInside (:1001-1003): not with a body item
			Take(bClip ? At : From); Nearest = 0.0;
		}
		else if (bClip)
		{
			const double D = FVector::DistSquared(From, At); if (D >= Nearest && Nearest != 0.0) return;
			if (Store.PlayerRideChain.Num() && Store.PlayerRideChain.Contains(PickRoot(Store, E))) { if (Nearest == 0.0) Take(At); } // the own vehicle and who rides it
			else { Take(At); Nearest = D; }
		}
	});
	Out.DistSqr = FVector::DistSquared(From, Out.Loc); return bHit;
}

bool MCEntityPick::Projectile(const FMCEntityStore& Store, const FMCEntityRecord& Source, int32 TickCount, const FVector& From, const FVector& To, bool& bLeftOwner, FHit& Out)
{
	const FString Src = Source.TypeName.StartsWith(TEXT("minecraft:")) ? Source.TypeName.RightChop(10) : Source.TypeName; FVector SLo, SHi; PickBox(Source, Src, SLo, SHi); const FVector D = To - From; // ADD_ENTITY data: the owner's id (Projectile.getAddEntityPacket)
	const FMCEntityRecord* Owner = Source.ObjectData > 0 ? Store.Find(Source.ObjectData) : nullptr; const bool bOwn = Source.ObjectData > 0 && Source.ObjectData == Store.PlayerEid; const int32 OwnerRoot = Owner ? PickRoot(Store, *Owner) : -1;
	const FVector Lo1 = SLo.ComponentMin(SLo + D) - FVector(1.0), Hi1 = SHi.ComponentMax(SHi + D) + FVector(1.0);
	const auto Touches = [&](const FVector& Lo, const FVector& Hi) { return Lo.X < Hi1.X && Hi.X > Lo1.X && Lo.Y < Hi1.Y && Hi.Y > Lo1.Y && Lo.Z < Hi1.Z && Hi.Z > Lo1.Z; };
	const FBox3d Me = GMCPlayer.Bounds();
	if (!bLeftOwner) // checkLeftOwner (:148-163): nobody on the owner's vehicle is near any more
	{
		bLeftOwner = true; if (bOwn && Touches(Me.Min, Me.Max)) bLeftOwner = false;
		if (Owner || bOwn) for (const TPair<int32, FMCEntityRecord>& KV : Store.Entities)
		{
			if (!(Owner ? PickRoot(Store, KV.Value) == OwnerRoot : Store.PlayerRideChain.Num() && Store.PlayerRideChain.Contains(PickRoot(Store, KV.Value)))) continue;
			FVector Lo, Hi; PickBox(KV.Value, KV.Value.TypeName.StartsWith(TEXT("minecraft:")) ? KV.Value.TypeName.RightChop(10) : KV.Value.TypeName, Lo, Hi); if (Touches(Lo, Hi)) { bLeftOwner = false; break; }
		}
	}
	const float Margin = FMath::Max(0.0f, FMath::Min(0.3f, (TickCount - 2) / 20.0f)); double Nearest = MAX_dbl; bool bHit = false; const bool bWind = Src.EndsWith(TEXT("wind_charge"));
	const auto Try = [&](int32 Id, int32 Rec, const FVector& P, const FVector& Lo, const FVector& Hi)
	{
		FVector At; if (!PickClip(Lo - FVector(Margin), Hi + FVector(Margin), From, To, At)) return; const double S = FVector::DistSquared(From, At); if (S < Nearest) { Nearest = S; Out.Eid = Id; Out.Owner = Rec; Out.Loc = At; Out.Pos = P; bHit = true; }
	};
	PickEach(Store, Lo1, Hi1, [&](const FMCEntityRecord& E, const FString& T, int32 Id, const FVector& P, const FVector& Lo, const FVector& Hi)
	{
		if (E.Eid == Source.Eid || T == TEXT("interaction") || (E.IsLiving() && E.Health() <= 0.0f)) return; // canBeHitByProjectile (Entity.java:2063-2065, Interaction.java:83-85)
		if (bWind && (T == TEXT("end_crystal") || T.EndsWith(TEXT("wind_charge")))) return; // AbstractWindCharge.canHitEntity (:69-75)
		if (!bLeftOwner && (Owner ? PickRoot(Store, E) == OwnerRoot : bOwn && Store.PlayerRideChain.Num() && Store.PlayerRideChain.Contains(PickRoot(Store, E)))) return;
		Try(Id, E.Eid, P, Lo, Hi);
	});
	if (!GMCPlayer.bDead && !GMCPlayer.bSpectator && Touches(Me.Min, Me.Max) && (bLeftOwner || !(bOwn || (Owner && Store.PlayerRideChain.Num() && Store.PlayerRideChain.Contains(OwnerRoot))))) Try(Store.PlayerEid, Store.PlayerEid, GMCPlayer.Pos, Me.Min, Me.Max);
	Out.DistSqr = Nearest; return bHit;
}

void MCEntityPick::DragonTick(const FMCEntityRecord& E, bool bSitting)
{
	FDragonBody& B = GDragonBodies.FindOrAdd(E.Eid); const FVector P = E.GetRenderPos(); const float Yaw = FRotator3f::NormalizeAxis(E.GetRenderYaw());
	if (E.IsLiving() && E.Health() <= 0.0f) return; // :168-172
	const FMCMetaValue* F = E.Metadata.Find(MCKey::Mob::DATA_MOB_FLAGS_ID); if (F && (F->IntVal & 1)) { if (!B.bReady) for (FVector& Q : B.Part) Q = P; return; } // isNoAi :187-188
	if (B.Head < 0) for (FVector2D& H : B.History) H = FVector2D(P.Y, Yaw); // DragonFlightHistory.record (:22-31)
	B.Head = (B.Head + 1) & 63; B.History[B.Head] = FVector2D(P.Y, Yaw);
	const float Rad = (float)UE_PI / 180.0f, Tilt = (float)(B.Get(5).X - B.Get(10).X) * 10.0f * Rad, CT = FMath::Cos(Tilt), ST = FMath::Sin(Tilt), R1 = Yaw * Rad, S1 = FMath::Sin(R1), C1 = FMath::Cos(R1);
	const float Off = bSitting ? -1.0f : (float)(B.Get(5).X - B.Get(0).X); // getHeadYOffset (:329-337); yRotA turns only on the server, so ss2 = ss1
	B.Part[0] = P + FVector(S1 * 6.5f * CT, Off + ST * 6.5f, -C1 * 6.5f * CT); B.Part[1] = P + FVector(S1 * 5.5f * CT, Off + ST * 5.5f, -C1 * 5.5f * CT); B.Part[2] = P + FVector(S1 * 0.5f, 0.0, -C1 * 0.5f);
	B.Part[6] = P + FVector(C1 * 4.5f, 2.0, S1 * 4.5f); B.Part[7] = P + FVector(C1 * -4.5f, 2.0, S1 * -4.5f);
	for (int32 i = 0; i < 3; ++i)
	{
		const FVector2D P1 = B.Get(5), P0 = B.Get(12 + i * 2); const float Rot = R1 + FRotator3f::NormalizeAxis((float)(P0.Y - P1.Y)) * Rad, S = FMath::Sin(Rot), C = FMath::Cos(Rot), DD = (i + 1) * 2.0f;
		B.Part[3 + i] = P + FVector(-(S1 * 1.5f + S * DD) * CT, P0.X - P1.X - (DD + 1.5f) * ST + 1.5, (C1 * 1.5f + C * DD) * CT);
	}
	B.bReady = true;
}

const FVector* MCEntityPick::DragonAt(int32 Eid, FVector2f* OutSizes)
{
	if (OutSizes) for (int32 i = 0; i < DragonParts; ++i) OutSizes[i] = GDragonPartSize[i]; const FDragonBody* B = GDragonBodies.Find(Eid); return B && B->bReady ? B->Part : nullptr;
}

void MCEntityPick::DragonForget(int32 Eid) { GDragonBodies.Remove(Eid); }
