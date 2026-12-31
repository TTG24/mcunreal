#include "Net/MCPlay.h"
#include "Net/MCMods.h"
#include "Entity/MCBodyPose.h"
#include "Entity/MCEntityKeys.generated.h"
#include "Entity/MCEntityTypeIds.generated.h"
#include "Entity/MCEyeHeight.h"
#include "Gui/MCDeathScreen.h"
#include "Gui/MCHud.h"
#include "Gui/MCNarrator.h"
#include "MCUnreal.h"
#include "Net/MCStacks.h"
#include "Player/MCHand.h"
#include "Player/MCKeyNames.h"
#include "Player/MCOwnRide.h"
#include "Player/MCPhysics.h"
#include "Sound/MCSoundManager.h"
#include "World/MCItemModels.h"
#include "World/MCParticles.h"
#include "World/Motes/MCMote.h"

using C = UMCConnection;
using R = FMCReader;
using FStore = FMCEntityStore;

namespace
{
constexpr double TooFarToGlide = 64;                       // blocks; from there on it jumps
constexpr int32 HurtTicks = 10;
float ReadTurn(FMCReader& In) { return FStore::UnpackDegrees(In.ReadByte()); }
bool Logs(const UMCConnection& Conn) { return Conn.EntityStore.bDebugLog; }
void Glide(UMCConnection& Conn, FMCEntityRecord& E, const FVector& To, float Yaw, float Pitch, const TArray<FMCEntityStep>& Path = {}, bool bSteps = false, bool bAtOnce = false, bool bTurns = true) { Conn.EntityStore.StartInterpolating(E, Path, To, Yaw, Pitch, bTurns, bSteps, bAtOnce); }
}

void FMCPlacement::Settle(const FVector& NowPos, const FVector& NowSpeed, float NowTurn, float NowTilt)
{
	for (int32 A = 0; A < 3; ++A) if (From & X << A) Pos[A] += NowPos[A];
	if (From & Yaw) Turn += NowTurn; if (From & Pitch) Tilt += NowTilt; Tilt = FMath::Clamp(Tilt, -90.0f, 90.0f);
	FVector Was = NowSpeed;
	if (From & SpeedTurns) // what moves on through a portal keeps its way relative to where it looks: first up and down, then round
	{
		double S, K; FMath::SinCos(&S, &K, FMath::DegreesToRadians((double)NowTilt - Tilt)); Was = FVector(Was.X, Was.Y * K + Was.Z * S, Was.Z * K - Was.Y * S);
		FMath::SinCos(&S, &K, FMath::DegreesToRadians((double)NowTurn - Turn)); Was = FVector(Was.X * K + Was.Z * S, Was.Y, Was.Z * K - Was.X * S);
	}
	for (int32 A = 0; A < 3; ++A) if (From & SpeedX << A) Speed[A] += Was[A];
}

bool UMCConnection::RidesOn(int32 Eid) const
{
	const FMCEntityRecord* E = &Self; for (int32 Deep = 0; E && E->Vehicle && Deep < 64; ++Deep) { if (E->Vehicle == Eid) return true; E = EntityStore.Find(E->Vehicle); } return false;
}

static void NewEntity(C& Conn, R& In)
{
	const int32 Eid = In.ReadVarInt(); if (Eid == Conn.JoinGamePlayerId) { In.Skip(In.Remaining()); return; }
	FMCEntityRecord& E = *Conn.EntityStore.GetOrAdd(Eid); E.Uuid = In.ReadUUID(); E.TypeNetId = In.ReadVarInt(); const FVector At = In.ReadVec(); E.Delta = FStore::ReadLpVec3(In); const float Pitch = ReadTurn(In), Yaw = ReadTurn(In); E.HeadYaw = ReadTurn(In); E.ObjectData = In.ReadVarInt();
	E.TypeName = Conn.EntityStore.ResolveRegistryName(TEXT("minecraft:entity_type"), E.TypeNetId); if (E.TypeName.IsEmpty()) if (const char* Known = MCEntityTypes::ResolveEntityTypeName(E.TypeNetId)) E.TypeName = Known;
	if (E.TypeName.IsEmpty()) { E.Mod = MCMods_Creature(E.TypeNetId); if (E.Mod) E.TypeName = E.Mod->Like; }
	E.DeltaBase = At; E.HeadTicks = 0; Conn.EntityStore.SnapTo(E, At, Yaw, Pitch); ++GMCAddEntityCount;
	if (Logs(Conn)) UE_LOG(LogMCUnreal, Log, TEXT("ENT SPAWN eid=%d type=%s(net %d) pos=(%.2f, %.2f, %.2f) yaw=%.1f pitch=%.1f"), Eid, *E.TypeName, E.TypeNetId, At.X, At.Y, At.Z, Yaw, Pitch);
	Conn.OnEntitySpawn.Broadcast(E); MCSoundManager::OnEntityAdded(E); if (E.TypeName.EndsWith(TEXT("player"))) GMCHud.Tab.SeeEntity(E.Uuid);
}

static void Step(C& Conn, R& In, bool bTurns) // how many steps, with one bit for "on the ground"; the steps; which way
{
	const int32 Eid = In.ReadVarInt(), Says = In.ReadVarInt(), Steps = Says >> 1; FMCEntityRecord* E = Conn.EntityStore.Find(Eid); if (!E) { In.Skip(In.Remaining()); return; }
	bool bAtOnce = false; TArray<FMCEntityStep> Path; FVector To; FStore::ReadVecDelta(In, *E, Steps, bAtOnce, Path, To); E->bOnGround = Says & 1;
	float Yaw = E->GetRenderYaw(), Pitch = E->GetRenderPitch(); if (bTurns) { Yaw = ReadTurn(In); Pitch = ReadTurn(In); }
	Glide(Conn, *E, To, Yaw, Pitch, Path, Steps > 0, bAtOnce, bTurns); Conn.OnEntityPosition.ExecuteIfBound(Eid, To, E->HeadYaw);
	if (Logs(Conn)) UE_LOG(LogMCUnreal, Log, TEXT("ENT MOVE%s eid=%d -> (%.3f, %.3f, %.3f) steps=%d ground=%d"), bTurns ? TEXT("_POSROT") : TEXT("_POS"), Eid, To.X, To.Y, To.Z, Path.Num(), Says & 1);
}

static void Teleport(C& Conn, R& In)
{
	const int32 Eid = In.ReadVarInt(); FMCEntityRecord* E = Conn.EntityStore.Find(Eid); FMCPlacement P(In); const bool bGround = In.ReadBool(); if (!E) return;
	const FVector Was = E->GetRenderPos(); P.Settle(Was, E->Delta, E->GetRenderYaw(), E->GetRenderPitch()); E->bOnGround = bGround;
	const bool bGlides = FVector::DistSquared(Was, P.Pos) <= FMath::Square(TooFarToGlide); if (bGlides) Glide(Conn, *E, P.Pos, P.Turn, P.Tilt); else Conn.EntityStore.SnapTo(*E, P.Pos, P.Turn, P.Tilt);
	E->Delta = P.Speed; Conn.OnEntityTeleport.ExecuteIfBound(*E);
	if (Logs(Conn)) UE_LOG(LogMCUnreal, Log, TEXT("ENT TELEPORT eid=%d -> (%.3f, %.3f, %.3f) yaw=%.1f pitch=%.1f relatives=0x%X interpolated=%d"), Eid, P.Pos.X, P.Pos.Y, P.Pos.Z, P.Turn, P.Tilt, P.From, bGlides);
}

static const FMCMetaValue* BedOf(const FMCEntityRecord& E) { const FMCMetaValue* V = E.Metadata.Find(MCKey::LivingEntity::SLEEPING_POS_ID); return V && V->IntVal ? V : nullptr; }

static void Values(C& Conn, R& In)
{
	const int32 Eid = In.ReadVarInt(); FMCEntityRecord* E = Conn.EntityStore.Find(Eid); if (!E) return;
	const FMCMetaValue* Bed = BedOf(*E); const int64 Slept = Bed ? Bed->LongVal : 0; const bool bSlept = Bed != nullptr, bAll = FStore::ReadMetadataFrame(In, *E, &Conn.Registries);
	if (E->IsLiving()) if (Bed = BedOf(*E); Bed && (!bSlept || Bed->LongVal != Slept)) if (FVector At; MCBody_BedPosition(*E, At)) Conn.EntityStore.SnapTo(*E, At, E->Yaw, E->Pitch); // it has just lain down
	Conn.OnEntityData.ExecuteIfBound(Eid, E->Metadata); if (Logs(Conn)) UE_LOG(LogMCUnreal, Log, TEXT("ENT DATA eid=%d keys=%d ok=%d"), Eid, E->Metadata.Num(), bAll);
}

void FMCPlay::Creatures(FMCRead* On)
{
	using namespace MCWire;
	On[In::EntityNew] = [](C& Conn, R& In) { R Look = In; if (Look.ReadVarInt() == Conn.LostVehicle) Conn.LostVehicle = -1; NewEntity(Conn, In); };
	On[In::EntityGone] = [](C& Conn, R& In)
	{
		for (int32 N = In.ReadCount(); N > 0; --N)
		{
			const int32 Eid = In.ReadVarInt(); if (Conn.RidesOn(Eid)) Conn.LostVehicle = Eid; if (Conn.Self.Vehicle == Eid) { Conn.Self.Vehicle = 0; GMCPlayer.bPassenger = false; }
			Conn.EntityStore.Remove(Eid); GMCHud.EntityRemoved(Eid); Conn.OnEntityRemove.ExecuteIfBound(Eid); if (Logs(Conn)) UE_LOG(LogMCUnreal, Log, TEXT("ENT REMOVE eid=%d"), Eid);
		}
	};

	// ---- where to ----
	On[In::EntityStep] = [](C& Conn, R& In) { Step(Conn, In, false); };
	On[In::EntityStepTurn] = [](C& Conn, R& In) { Step(Conn, In, true); };
	On[In::EntityTurn] = [](C& Conn, R& In)
	{
		FMCEntityRecord* E = Conn.EntityStore.Find(In.ReadVarInt()); const bool bGround = In.ReadBool(); const float Yaw = ReadTurn(In), Pitch = ReadTurn(In); if (!E) return;
		E->bOnGround = bGround; Glide(Conn, *E, E->Glide.Goes() ? E->Glide.Goal.Pos : E->Pos, Yaw, Pitch); // on to where it was going
	};
	On[In::EntityHead] = [](C& Conn, R& In) { const int32 Eid = In.ReadVarInt(); const float Yaw = ReadTurn(In); if (FMCEntityRecord* E = Conn.EntityStore.Find(Eid)) { Conn.EntityStore.TurnHead(*E, Yaw); Conn.OnEntityHeadRot.ExecuteIfBound(Eid, Yaw); } };
	On[In::EntityPlace] = [](C& Conn, R& In)
	{
		const int32 Eid = In.ReadVarInt(); FMCEntityRecord* E = Conn.EntityStore.Find(Eid); TArray<FMCEntityStep> Path; FVector To; bool bAtOnce, bSteps; FStore::ReadPositionPath(In, Path, To, bAtOnce, bSteps);
		const float Yaw = In.ReadFloat(), Pitch = In.ReadFloat(), Head = In.ReadFloat(); const bool bGround = In.ReadBool(); if (!E) return;
		E->bOnGround = bGround; E->DeltaBase = To; Conn.EntityStore.TurnHead(*E, Head); const bool bGlides = FVector::DistSquared(E->GetRenderPos(), To) <= FMath::Square(TooFarToGlide);
		if (bGlides) Glide(Conn, *E, To, Yaw, Pitch, Path, bSteps, bAtOnce); else Conn.EntityStore.SnapTo(*E, To, Yaw, Pitch); Conn.OnEntityPosition.ExecuteIfBound(Eid, To, E->HeadYaw);
		if (Logs(Conn)) UE_LOG(LogMCUnreal, Log, TEXT("ENT POS_SYNC eid=%d -> (%.3f, %.3f, %.3f) stepped=%d tooBig=%d headYaw=%.1f"), Eid, To.X, To.Y, To.Z, bSteps, !bGlides, Head);
	};
	On[In::EntityTeleport] = [](C& Conn, R& In)
	{
		R Look = In; if (const int32 Eid = Look.ReadVarInt(); Eid != Conn.LostVehicle || Conn.EntityStore.Find(Eid)) { Teleport(Conn, In); return; }
		In.ReadVarInt(); FMCPlacement P(In); In.ReadBool(); Conn.Place(P); Conn.MoveOwnPlayer(GMCPlayer.Pos); // the vehicle is gone here already, the player goes where it went
	};
	On[In::EntityMotion] = [](C& Conn, R& In) { const int32 Eid = In.ReadVarInt(); const FVector V = FStore::ReadLpVec3(In); if (IsOwn(Conn, Eid)) GMCPlayer.Delta = V; else if (FMCEntityRecord* E = Conn.EntityStore.Find(Eid)) E->Delta = V; };
	On[In::EntityPush] = [](C& Conn, R& In) { const int32 Eid = In.ReadVarInt(); const FVector V = FStore::ReadLpVec3(In); if (IsOwn(Conn, Eid)) GMCPlayer.Delta += V; else if (FMCEntityRecord* E = Conn.EntityStore.Find(Eid)) E->Delta += V; };
	On[In::Thrust] = [](C& Conn, R& In) { FMCEntityRecord* E = Conn.EntityStore.Find(In.ReadVarInt()); const double Power = In.ReadDouble(); if (E) E->AccelerationPower = Power; };
	On[In::CartPath] = [](C& Conn, R& In)
	{
		const int32 Eid = In.ReadVarInt(); if (!Conn.EntityStore.Find(Eid)) { In.Skip(In.Remaining()); return; } FMCCartWay& Way = Conn.EntityStore.Carts.FindOrAdd(Eid);
		for (int32 N = In.ReadCount(54); N > 0; --N) { FMCEntityStep& S = Way.Next.AddDefaulted_GetRef(); S.Pos = In.ReadVec(); S.Move = In.ReadVec(); S.Yaw = ReadTurn(In); S.Pitch = ReadTurn(In); S.Weight = In.ReadFloat(); }
	};
	On[In::VehicleMove] = [](C& Conn, R& In) // the server puts right what the player steers; it wants to hear where that is now
	{
		const FVector To = In.ReadVec(); const float Yaw = In.ReadFloat(), Pitch = In.ReadFloat(); FMCEntityRecord* V = nullptr; for (int32 Up = Conn.Self.Vehicle, Deep = 0; Up && Deep < 16; ++Deep) { FMCEntityRecord* E = Conn.EntityStore.Find(Up); if (!E) break; V = E; Up = E->Vehicle; } if (!V) return;
		if (!To.Equals(V->GetRenderPos(), 1e-5)) { Conn.EntityStore.SnapTo(*V, To, Yaw, Pitch); MCOwnRide_Snap(V->Eid, To, Yaw, Pitch); }
		Conn.Send(FMCPacket(Out::MoveVehicle).Place(V->GetRenderPos()).Real(V->GetRenderYaw(), V->GetRenderPitch()).Yes(V->bOnGround));
	};
	On[In::Camera] = [](C& Conn, R& In) { const int32 Eid = In.ReadVarInt(); GMCPlayer.CameraEntityId = Who(Conn, Eid) ? Eid : 0; };

	// ---- how they are ----
	On[In::EntityValues] = [](C& Conn, R& In)
	{
		R Look = In; if (!IsOwn(Conn, Look.ReadVarInt())) { Values(Conn, In); return; } In = Look;
		FMCEntityRecord& Me = Conn.Self; FMCEntityMetaMap Before = MoveTemp(Me.Metadata); Me.Metadata.Reset(); FStore::ReadMetadataFrame(In, Me, &Conn.Registries); // first only what is new
		if (const FMCMetaValue* V = Me.Metadata.Find(8)) // 1: uses an item, 2: with the other hand, 4: whirls with a trident
		{
			if (const bool bUses = V->IntVal & 1; bUses != GMCHand.bUsing) { if (bUses) GMCHand.StartUse(V->IntVal >> 1 & 1); else GMCHand.StopUse(); } GMCHand.bAutoSpin = V->IntVal & 4;
		}
		if (const FMCMetaValue* V = Me.Metadata.Find(0)) GMCHand.bInvisible = V->IntVal & 32;
		if (FVector Bed; BedOf(Me) && MCBody_BedPosition(Me, Bed)) Conn.MoveOwnPlayer(Bed);
		GMCHud.SelfData(Me); for (auto& Old : Before) if (!Me.Metadata.Contains(Old.Key)) Me.Metadata.Add(Old.Key, MoveTemp(Old.Value));
	};
	On[In::EntityWears] = [](C& Conn, R& In)
	{
		const int32 Eid = In.ReadVarInt(); FMCEntityRecord* E = Who(Conn, Eid); uint8 Slot;
		do // the top bit of a slot says that another one follows
		{
			Slot = In.ReadUByte(); FMCEquipItem It; It.Count = In.ReadVarInt(); if (It.Count > 0) { It.ItemId = In.ReadVarInt(); if (!MC_ReadItemPatch(In, &Conn.Registries, &It)) return; It.bFoil |= MCItemModels::HasFoil(It.ItemId); }
			if (E && (Slot & 127) < UE_ARRAY_COUNT(E->Equip)) E->Equip[Slot & 127] = MoveTemp(It);
		} while (Slot & 128 && !In.Eof());
	};
	On[In::EntityAct] = [](C& Conn, R& In) // 0: wakes up; 1 and 2: was hit hard, with an enchanted weapon
	{
		static const FMCMoteSpec Stars[2] = { FMCMoteSpec(TEXT("crit")), FMCMoteSpec(TEXT("enchanted_hit")) }; const int32 Eid = In.ReadVarInt(), What = In.ReadUByte();
		if (What == 0 && IsOwn(Conn, Eid)) GMCHud.bSleeping = false; else if (What == 1 || What == 2) MCParticles::Emitter(Eid, Stars[What - 1]);
	};
	On[In::EntitySwing] = [](C& Conn, R& In)
	{
		const int32 Eid = In.ReadVarInt(), Hand = In.ReadVarInt(), How = In.ReadVarInt(), Ticks = In.ReadVarInt(); if (IsOwn(Conn, Eid)) GMCHand.Swing(Hand, How, Ticks);
		if (FMCEntityRecord* E = Who(Conn, Eid)) { ++E->SwingSerial; E->SwingHand = Hand; E->SwingType = How; E->SwingTicks = Ticks; }
	};
	On[In::EntityEvent] = [](C& Conn, R& In)
	{
		enum { Dies = 3, UsedUp = 9, Rank0 = 24, Rank4 = 28, Totem = 35 }; const int32 Eid = In.ReadInt(); const uint8 What = In.ReadUByte(); FMCEntityRecord* E = Who(Conn, Eid);
		if (IsOwn(Conn, Eid)) { if (What == UsedUp) GMCHand.CompleteUse(); else if (What == Totem) GMCHand.ActivateTotem(); else if (What >= Rank0 && What <= Rank4) Conn.PermLevel = What - Rank0; } else if (E && What == Dies) E->DeathTime = 10;
		if (E) E->Events.Add(What); MCOwnRide_BoatEvent(Eid, What); MCSoundManager::OnEntityEvent(Conn, Eid, What);
		UE_LOG(LogMCNoise, Log, TEXT("ENT EVENT eid=%d eventId=%d"), Eid, What);
	};
	On[In::EntityDamage] = [](C& Conn, R& In)
	{
		const int32 Eid = In.ReadVarInt(), Kind = In.ReadVarInt(), By = In.ReadVarInt() - 1, With = In.ReadVarInt() - 1; if (In.ReadBool()) In.ReadVec(); // where from; the sound comes in a packet of its own
		if (IsOwn(Conn, Eid)) { const auto* Kinds = Conn.Registries.Find(TEXT("minecraft:damage_type")); GMCHud.Hurt(); MCSoundManager::OnOwnHurt(Kinds && Kinds->IsValidIndex(Kind) ? (*Kinds)[Kind].Key : FString()); } else if (FMCEntityRecord* E = Conn.EntityStore.Find(Eid)) E->HurtTime = HurtTicks;
		UE_LOG(LogMCNoise, Log, TEXT("ENT DAMAGE eid=%d by %d with %d"), Eid, By, With);
	};
	On[In::EntityHurt] = [](C& Conn, R& In)
	{
		const int32 Eid = In.ReadVarInt(); const float From = In.ReadFloat(); if (!IsOwn(Conn, Eid)) { if (FMCEntityRecord* E = Conn.EntityStore.Find(Eid)) E->HurtTime = HurtTicks; return; }
		const TGuardValue<int32> Keep(GMCHud.DamageCooldown, GMCHud.DamageCooldown); GMCHud.HurtDir = From; GMCHud.Hurt(); // the view tilts, the hearts do not blink
	};
	On[In::ItemTaken] = [](C& Conn, R& In)
	{
		const int32 Eid = In.ReadVarInt(), By = In.ReadVarInt(), Count = In.ReadVarInt(); const FMCEntityRecord* Taker = Conn.EntityStore.Find(By); const FMCMetaValue* Quiet = Taker ? Taker->Metadata.Find(4) : nullptr;
		FMCEntityRecord* E = Conn.EntityStore.Find(Eid); MCSoundManager::OnTakeItem(E, Quiet && Quiet->IntVal); MCParticles::PickupItem(Eid, By); if (!E || E->TypeName.EndsWith(TEXT("experience_orb"))) return; // orbs go when the server says so
		if (FMCMetaValue* Stack = E->TypeName == TEXT("item") || E->TypeName == TEXT("minecraft:item") ? E->Metadata.Find(8) : nullptr) if (const FMCEquipItem* Had = Stack->Stack(); Had && Had->Count > Count) { Stack->Item = MakeShared<FMCEquipItem>(*Had); Stack->Item->Count -= Count; return; }
		Conn.EntityStore.Remove(Eid); Conn.OnEntityRemove.ExecuteIfBound(Eid);
	};

	On[In::Riders] = [](C& Conn, R& In) // the display keeps the list; here: the player has just got on
	{
		R Look = In; const int32 Eid = Look.ReadVarInt(); bool bMe = false; for (int32 N = Look.ReadCount(); N > 0; --N) bMe |= IsOwn(Conn, Look.ReadVarInt());
		const bool bBefore = Conn.RidesOn(Eid); GMCHud.Packet(Conn, In::Riders, In); const FMCEntityRecord* V = Conn.EntityStore.Find(Eid); if (!V || !bMe) return; Conn.LostVehicle = -1; if (bBefore) return;
		if (V->TypeName.EndsWith(TEXT("boat")) || V->TypeName.EndsWith(TEXT("raft"))) { GMCPlayer.YRot = V->Yaw; GMCPlayer.bLookFromServer = true; }
		const FString Hint = MCLang(V->TypeName.EndsWith(TEXT("cushion")) ? TEXT("mount.sit") : TEXT("mount.onboard")).Replace(TEXT("%1$s"), *MCKey_Say(TEXT("key.sneak"))); GMCHud.Titles.SetActionBar(MCPlainText(Hint), false); GMCNarrator.SaySystemNow(Hint);
	};
}
