// What a server tells for its developers: paths, goals, village sections. MCDebugRenderers draws it.
#pragma once

#include "CoreMinimal.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "HAL/PlatformTime.h"
#include "Net/MCBuffer.h"

inline bool MCDebug_Flag(const TCHAR* Name) { return FParse::Param(FCommandLine::Get(), TEXT("MC_DEBUG_ENABLED")) && FParse::Param(FCommandLine::Get(), *(FString(TEXT("MC_DEBUG_")) + Name)); }

enum class EMCDebugSub : uint8
{
	TickTime, Bees, Brains, Breezes, GoalSelectors, EntityPaths, EntityBlockIntersections, BeeHives, Pois, RedstoneWireOrientations,
	VillageSections, Raids, Structures, GameEventListeners, NeighborUpdates, GameEvents, Num
};
inline int32 MCDebug_ExpireAfterTicks(EMCDebugSub S)
{
	switch (S) { case EMCDebugSub::EntityBlockIntersections: return 100; case EMCDebugSub::RedstoneWireOrientations: case EMCDebugSub::NeighborUpdates: return 200; case EMCDebugSub::GameEvents: return 60; default: return 0; }
}

struct FMCDebugBox { FIntVector Min = FIntVector::ZeroValue, Max = FIntVector::ZeroValue; bool bStart = false; };
struct FMCDebugGoal { int32 Priority = 0; bool bRunning = false; FString Name; }; // DebugGoalInfo.DebugGoal
struct FMCDebugNode { FIntVector Pos = FIntVector::ZeroValue; float WalkedDistance = 0.f, CostMalus = 0.f, F = 0.f; bool bClosed = false; int32 PathType = 0; };
struct FMCDebugStructure { FMCDebugBox Box; TArray<FMCDebugBox> Pieces; }; // DebugStructureInfo

// One value of any subscription; which members are set depends on Sub. Positions are Minecraft block positions (x, y, z).
struct FMCDebugValue
{
	EMCDebugSub Sub = EMCDebugSub::Num;
	int64 ExpiresAt = 0;
	// Bees (DebugBeeInfo)
	bool bHive = false, bFlower = false; FIntVector Hive = FIntVector::ZeroValue, Flower = FIntVector::ZeroValue; int32 TravelTicks = 0; TArray<FIntVector> BlacklistedHives;
	// Brains (DebugBrainDump)
	FString Name, Profession, Inventory; int32 Xp = 0, AngerLevel = 0; float Health = 0.f, MaxHealth = 0.f; bool bWantsGolem = false;
	TArray<FString> Activities, Behaviors, Memories, Gossips; TArray<FIntVector> PoiList, PotentialPois;
	// Breezes (DebugBreezeInfo)
	bool bAttackTarget = false, bJumpTarget = false; int32 AttackTarget = 0; FIntVector JumpTarget = FIntVector::ZeroValue;
	// GoalSelectors (DebugGoalInfo)
	TArray<FMCDebugGoal> Goals;
	// EntityPaths (DebugPathInfo, Path.DEBUG_STREAM_CODEC)
	bool bReached = false; int32 NextNode = 0; FIntVector PathTarget = FIntVector::ZeroValue; TArray<FMCDebugNode> Nodes, OpenSet, ClosedSet, TargetNodes; float MaxNodeDistance = 0.f; int32 StuckCountdown = 0;
	// EntityBlockIntersections (DebugEntityBlockIntersection): the ARGB fill colour of IN_BLOCK / IN_FLUID / IN_AIR
	uint32 Color = 0;
	// BeeHives (DebugHiveInfo)
	int32 BlockId = 0, Occupants = 0, HoneyLevel = 0; bool bSedated = false; // BlockId: id in the block registry
	// Pois (DebugPoiInfo) / NeighborUpdates (BlockPos)
	FIntVector Pos = FIntVector::ZeroValue; int32 PoiType = 0, FreeTickets = 0; // PoiType: id in the point_of_interest_type registry
	// RedstoneWireOrientations (Orientation): Direction ordinals (0 down, 1 up, 2 north, 3 south, 4 west, 5 east)
	int32 Up = 1, Front = 2, Side = 4;
	// Raids (list of raid centres)
	TArray<FIntVector> Raids;
	// Structures
	TArray<FMCDebugStructure> Structures;
	// GameEventListeners / GameEvents (DebugGameEventInfo): EventType = id in the game_event registry
	int32 ListenerRadius = 0, EventType = 0; FVector EventPos = FVector::ZeroVector; // Minecraft x, y, z
};

inline FIntVector MCDebug_Pos(FMCReader& R) { FIntVector P; FMCReader::UnpackBlockPos(R.ReadLong(), P.X, P.Y, P.Z); return P; }
inline int32 MCDebug_Count(FMCReader& R) { return FMath::Clamp(R.ReadVarInt(), 0, R.Remaining()); } // every element is at least one byte
inline void MCDebug_PosList(FMCReader& R, TArray<FIntVector>& Out) { const int32 N = MCDebug_Count(R); for (int32 I = 0; I < N; ++I) Out.Add(MCDebug_Pos(R)); }
inline void MCDebug_StrList(FMCReader& R, TArray<FString>& Out) { const int32 N = MCDebug_Count(R); for (int32 I = 0; I < N; ++I) Out.Add(R.ReadUtf()); }
inline FMCDebugBox MCDebug_Box(FMCReader& R) { FMCDebugBox B; B.Min = MCDebug_Pos(R); B.Max = MCDebug_Pos(R); return B; }
inline void MCDebug_Nodes(FMCReader& R, TArray<FMCDebugNode>& Out)
{
	const int32 N = MCDebug_Count(R);
	for (int32 I = 0; I < N; ++I) { FMCDebugNode D; D.Pos.X = R.ReadInt(); D.Pos.Y = R.ReadInt(); D.Pos.Z = R.ReadInt(); D.WalkedDistance = R.ReadFloat(); D.CostMalus = R.ReadFloat(); D.bClosed = R.ReadBool(); D.PathType = R.ReadVarInt(); D.F = R.ReadFloat(); Out.Add(D); }
}

inline bool MCDebug_ReadValue(FMCReader& R, FMCDebugValue& V)
{
	switch (V.Sub)
	{
	case EMCDebugSub::Bees:
		V.bHive = R.ReadBool(); if (V.bHive) V.Hive = MCDebug_Pos(R);
		V.bFlower = R.ReadBool(); if (V.bFlower) V.Flower = MCDebug_Pos(R);
		V.TravelTicks = R.ReadVarInt(); MCDebug_PosList(R, V.BlacklistedHives); return true;
	case EMCDebugSub::Brains:
		V.Name = R.ReadUtf(); V.Profession = R.ReadUtf(); V.Xp = R.ReadInt(); V.Health = R.ReadFloat(); V.MaxHealth = R.ReadFloat(); V.Inventory = R.ReadUtf(); V.bWantsGolem = R.ReadBool(); V.AngerLevel = R.ReadInt();
		MCDebug_StrList(R, V.Activities); MCDebug_StrList(R, V.Behaviors); MCDebug_StrList(R, V.Memories); MCDebug_StrList(R, V.Gossips); MCDebug_PosList(R, V.PoiList); MCDebug_PosList(R, V.PotentialPois); return true;
	case EMCDebugSub::Breezes:
		V.bAttackTarget = R.ReadBool(); if (V.bAttackTarget) V.AttackTarget = R.ReadVarInt();
		V.bJumpTarget = R.ReadBool(); if (V.bJumpTarget) V.JumpTarget = MCDebug_Pos(R); return true;
	case EMCDebugSub::GoalSelectors:
	{ const int32 N = MCDebug_Count(R); for (int32 I = 0; I < N; ++I) { FMCDebugGoal G; G.Priority = R.ReadVarInt(); G.bRunning = R.ReadBool(); G.Name = R.ReadUtf(); V.Goals.Add(G); } return true; }
	case EMCDebugSub::EntityPaths:
		V.bReached = R.ReadBool(); V.NextNode = R.ReadInt(); V.PathTarget = MCDebug_Pos(R); MCDebug_Nodes(R, V.Nodes); MCDebug_Nodes(R, V.OpenSet); MCDebug_Nodes(R, V.ClosedSet); MCDebug_Nodes(R, V.TargetNodes);
		V.MaxNodeDistance = R.ReadFloat(); V.StuckCountdown = R.ReadVarInt(); return true;
	case EMCDebugSub::EntityBlockIntersections:
	{ const int32 Id = R.ReadVarInt(); V.Color = Id == 1 ? 1610612991u : Id == 2 ? 1613968179u : 1610678016u; return true; }
	case EMCDebugSub::BeeHives: V.BlockId = R.ReadVarInt(); V.Occupants = R.ReadVarInt(); V.HoneyLevel = R.ReadVarInt(); V.bSedated = R.ReadBool(); return true;
	case EMCDebugSub::Pois: V.Pos = MCDebug_Pos(R); V.PoiType = R.ReadVarInt(); V.FreeTickets = R.ReadVarInt(); return true;
	case EMCDebugSub::RedstoneWireOrientations:
	{
		const int32 Id = FMath::Clamp(R.ReadVarInt(), 0, 47); const int32 AxisKey = (Id >> 2) & 1, Dir = (Id >> 1) & 1; const bool bRight = (Id & 1) != 0; V.Up = Id >> 3;
		const int32 Axis = V.Up < 2 ? (AxisKey ? 0 : 2) : (AxisKey ? 1 : V.Up < 4 ? 0 : 2); // 0 x, 1 y, 2 z: the front lies on the Y axis or on the axis that is neither Y nor the up axis; Direction.AxisDirection: 0 positive, 1 negative
		V.Front = Axis == 0 ? (Dir ? 4 : 5) : Axis == 1 ? (Dir ? 0 : 1) : (Dir ? 2 : 3);
		static const int32 DX[6] = { 0, 0, 0, 0, -1, 1 }, DY[6] = { -1, 1, 0, 0, 0, 0 }, DZ[6] = { 0, 0, -1, 1, 0, 0 };
		const int32 F = V.Front, U = V.Up; const int32 X = DY[F] * DZ[U] - DZ[F] * DY[U], Y = DZ[F] * DX[U] - DX[F] * DZ[U], Z = DX[F] * DY[U] - DY[F] * DX[U];
		const int32 S = Y ? (Y < 0 ? 0 : 1) : Z ? (Z < 0 ? 2 : 3) : (X < 0 ? 4 : 5); V.Side = bRight ? S : S ^ 1; return true;
	}
	case EMCDebugSub::VillageSections: return true; // Unit
	case EMCDebugSub::Raids: MCDebug_PosList(R, V.Raids); return true;
	case EMCDebugSub::Structures:
	{
		const int32 N = MCDebug_Count(R);
		for (int32 I = 0; I < N; ++I) { FMCDebugStructure S; S.Box = MCDebug_Box(R); const int32 M = MCDebug_Count(R); for (int32 J = 0; J < M; ++J) { FMCDebugBox B = MCDebug_Box(R); B.bStart = R.ReadBool(); S.Pieces.Add(B); } V.Structures.Add(MoveTemp(S)); }
		return true;
	}
	case EMCDebugSub::GameEventListeners: V.ListenerRadius = R.ReadVarInt(); return true;
	case EMCDebugSub::NeighborUpdates: V.Pos = MCDebug_Pos(R); return true;
	case EMCDebugSub::GameEvents: V.EventType = R.ReadVarInt(); V.EventPos.X = R.ReadDouble(); V.EventPos.Y = R.ReadDouble(); V.EventPos.Z = R.ReadDouble(); return true;
	default: return false;
	}
}

// ClientDebugSubscriber.ValueMaps, one per requested subscription. Entities are keyed by network id here (Java: UUID; both are dropped with the entity).
struct FMCDebugValueMaps { TMap<FIntPoint, FMCDebugValue> Chunks; TMap<FIntVector, FMCDebugValue> Blocks; TMap<int32, FMCDebugValue> Entities; TArray<FMCDebugValue> Events; };

struct FMCDebugValues
{
	TMap<EMCDebugSub, FMCDebugValueMaps> Values; // valuesBySubscription; no entry = not requested, updates for it are ignored
	TSet<EMCDebugSub> Remote; // remoteSubscriptions
	const FMCDebugValueMaps* Get(EMCDebugSub S) const { return Values.Find(S); } // drawing: null or the maps of that subscription; an event's remaining ticks = ExpiresAt - game time, its lifetime = MCDebug_ExpireAfterTicks

	static TSet<EMCDebugSub> Requested(bool bShowFpsCharts)
	{
		TSet<EMCDebugSub> Out; auto Add = [&Out](EMCDebugSub S, bool b) { if (b) Out.Add(S); };
		Add(EMCDebugSub::TickTime, bShowFpsCharts);
		static const bool bDebug = FParse::Param(FCommandLine::Get(), TEXT("MC_DEBUG_ENABLED"));
		if (!bDebug) return Out;
		static const bool bBees = MCDebug_Flag(TEXT("BEES")), bBrain = MCDebug_Flag(TEXT("BRAIN")), bBreeze = MCDebug_Flag(TEXT("BREEZE_MOB")), bInter = MCDebug_Flag(TEXT("ENTITY_BLOCK_INTERSECTION")), bPath = MCDebug_Flag(TEXT("PATHFINDING")),
			bEvents = MCDebug_Flag(TEXT("GAME_EVENT_LISTENERS")), bGoal = MCDebug_Flag(TEXT("GOAL_SELECTOR")), bNeighbor = MCDebug_Flag(TEXT("NEIGHBORSUPDATE")), bPoi = MCDebug_Flag(TEXT("POI")), bRaids = MCDebug_Flag(TEXT("RAIDS")),
			bWire = MCDebug_Flag(TEXT("EXPERIMENTAL_REDSTONEWIRE_UPDATE_ORDER")), bStruct = MCDebug_Flag(TEXT("STRUCTURES")), bVillage = MCDebug_Flag(TEXT("VILLAGE_SECTIONS"));
		Add(EMCDebugSub::Bees, bBees); Add(EMCDebugSub::BeeHives, bBees); Add(EMCDebugSub::Brains, bBrain); Add(EMCDebugSub::Breezes, bBreeze); Add(EMCDebugSub::EntityBlockIntersections, bInter); Add(EMCDebugSub::EntityPaths, bPath);
		Add(EMCDebugSub::GameEvents, bEvents); Add(EMCDebugSub::GameEventListeners, bEvents); Add(EMCDebugSub::GoalSelectors, bGoal || bBees); Add(EMCDebugSub::NeighborUpdates, bNeighbor); Add(EMCDebugSub::Pois, bPoi); Add(EMCDebugSub::Raids, bRaids);
		Add(EMCDebugSub::RedstoneWireOrientations, bWire); Add(EMCDebugSub::Structures, bStruct); Add(EMCDebugSub::VillageSections, bVillage);
		return Out;
	}
	void DropLevel() { Values.Empty(); for (const EMCDebugSub S : Remote) Values.Add(S); }
	void Clear() { Remote.Empty(); DropLevel(); }
	void SetRemote(const TSet<EMCDebugSub>& New) { Remote = New; for (auto It = Values.CreateIterator(); It; ++It) if (!New.Contains(It->Key)) It.RemoveCurrent(); for (const EMCDebugSub S : New) Values.FindOrAdd(S); }
	void Tick(int64 GameTime)
	{
		for (TPair<EMCDebugSub, FMCDebugValueMaps>& P : Values)
		{
			if (!MCDebug_ExpireAfterTicks(P.Key)) continue;
			for (auto It = P.Value.Chunks.CreateIterator(); It; ++It) if (GameTime >= It->Value.ExpiresAt) It.RemoveCurrent();
			for (auto It = P.Value.Blocks.CreateIterator(); It; ++It) if (GameTime >= It->Value.ExpiresAt) It.RemoveCurrent();
			for (auto It = P.Value.Entities.CreateIterator(); It; ++It) if (GameTime >= It->Value.ExpiresAt) It.RemoveCurrent();
			P.Value.Events.RemoveAll([GameTime](const FMCDebugValue& V) { return GameTime >= V.ExpiresAt; });
		}
	}
	void DropChunk(int32 X, int32 Z) { for (TPair<EMCDebugSub, FMCDebugValueMaps>& P : Values) { P.Value.Chunks.Remove(FIntPoint(X, Z)); for (auto It = P.Value.Blocks.CreateIterator(); It; ++It) if ((It->Key.X >> 4) == X && (It->Key.Z >> 4) == Z) It.RemoveCurrent(); } }
	void DropEntity(int32 Eid) { for (TPair<EMCDebugSub, FMCDebugValueMaps>& P : Values) P.Value.Entities.Remove(Eid); }

	template<typename K, typename TPick> void Apply(FMCReader& R, const K& Key, int64 GameTime, TPick Pick)
	{
		FMCDebugValue V; V.Sub = (EMCDebugSub)FMath::Clamp(R.ReadVarInt(), 0, (int32)EMCDebugSub::Num); const bool bPresent = R.ReadBool();
		if (bPresent && !MCDebug_ReadValue(R, V)) return;
		FMCDebugValueMaps* M = Values.Find(V.Sub); if (!M) return;
		TMap<K, FMCDebugValue>& Map = Pick(*M);
		if (bPresent) { V.ExpiresAt = GameTime + MCDebug_ExpireAfterTicks(V.Sub); Map.Add(Key, MoveTemp(V)); } else Map.Remove(Key);
	}
	void ReadChunk(FMCReader& R, int64 GameTime) { const int64 P = R.ReadLong(); Apply(R, FIntPoint((int32)P, (int32)(P >> 32)), GameTime, [](FMCDebugValueMaps& M) -> TMap<FIntPoint, FMCDebugValue>& { return M.Chunks; }); }
	void ReadBlock(FMCReader& R, int64 GameTime) { const FIntVector P = MCDebug_Pos(R); Apply(R, P, GameTime, [](FMCDebugValueMaps& M) -> TMap<FIntVector, FMCDebugValue>& { return M.Blocks; }); }
	void ReadEntity(FMCReader& R, int32 Eid, int64 GameTime) { Apply(R, Eid, GameTime, [](FMCDebugValueMaps& M) -> TMap<int32, FMCDebugValue>& { return M.Entities; }); }
	void ReadEvent(FMCReader& R, int64 GameTime)
	{
		FMCDebugValue V; V.Sub = (EMCDebugSub)FMath::Clamp(R.ReadVarInt(), 0, (int32)EMCDebugSub::Num); if (!MCDebug_ReadValue(R, V)) return;
		if (FMCDebugValueMaps* M = Values.Find(V.Sub)) { V.ExpiresAt = GameTime + MCDebug_ExpireAfterTicks(V.Sub); M->Events.Add(MoveTemp(V)); }
	}
};
inline FMCDebugValues GMCDebugValues;

struct FMCGameTestMarker { uint32 Color = 1610678016u; FString Text; double RemoveAtMs = 0.0; }; // Color is ARGB
struct FMCGameTestHighlights
{
	TMap<FIntVector, FMCGameTestMarker> Markers;
	static double NowMs() { return FPlatformTime::Seconds() * 1000.0; }
	void Highlight(const FIntVector& Absolute, const FIntVector& Relative) { FMCGameTestMarker M; M.Text = FString::Printf(TEXT("%d, %d, %d"), Relative.X, Relative.Y, Relative.Z); M.RemoveAtMs = NowMs() + 10000.0; Markers.Add(Absolute, MoveTemp(M)); }
	void Purge() { const double T = NowMs(); for (auto It = Markers.CreateIterator(); It; ++It) if (T > It->Value.RemoveAtMs) It.RemoveCurrent(); }
	void Clear() { Markers.Empty(); }
};
inline FMCGameTestHighlights GMCGameTestHighlights;
