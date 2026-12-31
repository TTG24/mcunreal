// Pistons. The server only says "this piston pushes" or "pulls": which blocks go along, and where they are at every moment, is worked out here.
#include "World/MCBlockFx.h"
#include "Camera/PlayerCameraManager.h"
#include "Engine/World.h"
#include "Entity/MCGpuModels.h"
#include "Entity/MCModelDraw.h"
#include "GameFramework/PlayerController.h"
#include "MCUnreal.h"
#include "Net/MCConnection.h"
#include "Player/MCPhysics.h"
#include "ProceduralMeshComponent.h"
#include "Render/MCChunkActor.h"
#include "Render/MCWorldMaterial.h"
#include "Render/MCLook.h"
#include "Sound/MCSoundLoops.h"
#include "Sound/MCSoundManager.h"
#include "World/MCBlockEmit.h"
#include "World/MCBlockRegistry.h"
#include "World/MCEnvironment.h"
#include "World/MCWorldManager.h"

static TAutoConsoleVariable<int32> CVarPistonHold(TEXT("mc.test.pistonhold"), 0, TEXT("1 = keep every moving block half way, for pictures."));
namespace
{
using MCBlockFx::Step; using MCBlockFx::AxisOf; using FMeshPtr = TSharedPtr<FMCChunkMeshData>;
// ---- the blocks pistons are made of
enum class EKind : uint8 { Other, Piston, Head, Moving, Slime, Honey };
struct FPiece { EKind Kind = EKind::Other; uint8 Side = 0; bool bSticky = false, bOut = false, bShort = false; };
struct FPieces
{
	TMap<uint32, FPiece> Of; uint32 Piston[2][6][2] = {}, Head[2][6][2] = {}, Moving[2][6] = {}; // [sticky][side][out or short]
	FPieces()
	{
		static const TCHAR* const Sides[] = { TEXT("down"), TEXT("up"), TEXT("north"), TEXT("south"), TEXT("west"), TEXT("east") }; for (uint32 Id = 0; Id < 40000; ++Id)
		{
			const FMCBlockState* S = GMCBlockRegistry.GetState(Id); if (!S) continue; FPiece P; const FString& N = S->Name; auto Has = [S](const TCHAR* K, const TCHAR* V) { const FString* F = S->Props.Find(K); return F && *F == V; };
			if (N.EndsWith(TEXT("piston"))) P.Kind = N == TEXT("moving_piston") ? EKind::Moving : EKind::Piston; else if (N == TEXT("piston_head")) P.Kind = EKind::Head; else if (N == TEXT("slime_block")) P.Kind = EKind::Slime; else if (N == TEXT("honey_block")) P.Kind = EKind::Honey; else continue;
			for (uint8 I = 0; I < 6; ++I) if (Has(TEXT("facing"), Sides[I])) P.Side = I; P.bSticky = N == TEXT("sticky_piston") || Has(TEXT("type"), TEXT("sticky")); P.bOut = Has(TEXT("extended"), TEXT("true")); P.bShort = Has(TEXT("short"), TEXT("true")); Of.Add(Id, P);
			if (P.Kind == EKind::Piston) Piston[P.bSticky][P.Side][P.bOut] = Id; else if (P.Kind == EKind::Head) Head[P.bSticky][P.Side][P.bShort] = Id; else if (P.Kind == EKind::Moving) Moving[P.bSticky][P.Side] = Id;
		}
	}
	FPiece operator()(uint32 Id) const { const FPiece* P = Of.Find(Id); return P ? *P : FPiece(); }
};
const FPieces& Pieces() { static const FPieces P; return P; }
bool Sticks(uint32 State) { const EKind K = Pieces()(State).Kind; return K == EKind::Slime || K == EKind::Honey; }
bool HoldTogether(uint32 A, uint32 B) { const EKind X = Pieces()(A).Kind, Y = Pieces()(B).Kind; return (Sticks(A) || Sticks(B)) && !(Sticks(A) && Sticks(B) && X != Y); } // slime does not hold honey

// ---- what is on its way
struct FMover // a block that moves into the place where it is kept
{
	uint32 Block = 0; int32 Side = 0; bool bOut = false, bPart = false; float Way = 0, WayWas = 0; int32 Rests = 0; TMap<uint32, FMeshPtr> Meshes; // Side: where the piston faces; Out: it pushes; Part: it is the arm of the piston itself; Way: 0 to 1
	int32 Heading() const { return bOut ? Side : Side ^ 1; } FVector Off(double At) const { return FVector(Step(Side)) * (bOut ? At - 1 : 1 - At); }
	bool Body() const { return bPart && !bOut; } // of a piston that pulls its arm in
};
struct FGhost { FMeshPtr Mesh; int32 Ticks = 0; uint32 State = 0; int32 Frames = -1, Shown = 0; double Until = 0; }; // a block that is drawn by itself until its chunk has it
TMap<FIntVector, FMover> Movers; TMap<FIntVector, FGhost> Ghosts; int32 Passing = -1; // Passing: while the player is pushed this way, blocks that go the same way are no obstacle
int64 KeyOf(const FIntVector& P) { return UMCWorldManager::ChunkKey(P.X >> 4, P.Z >> 4); }
bool Held() { return CVarPistonHold.GetValueOnGameThread() != 0; }
void Arrive(const FIntVector& P, uint32 Now) { FMover M; if (Held() || !Movers.RemoveAndCopyValue(P, M)) return; if (const FMeshPtr* D = Now && !MCBlockFx::IsMovingPiston(Now) ? M.Meshes.Find(Now) : nullptr) Ghosts.Add(P, { *D, 0, Now }); }

struct FWorld
{
	UMCConnection& C; uint32 At(const FIntVector& P) const { return C.GetBlockStateAt(P.X, P.Y, P.Z); }
	void Put(const FIntVector& P, uint32 State) { C.OnBlockUpdated.ExecuteIfBound(P.X, P.Y, P.Z, State); Ghosts.Remove(P); if (!MCBlockFx::IsMovingPiston(State)) Arrive(P, State); }
	void Send(const FIntVector& P, uint32 Marker, uint32 Block, int32 Side, bool bOut, bool bPart) { Put(P, Marker); FMover& M = Movers.Add(P); M.Block = Block; M.Side = Side; M.bOut = bOut; M.bPart = bPart; }
	void Hurry(const FIntVector& P) { const FMover* M = Movers.Find(P); if (!M) return; const uint32 Block = M->bPart ? 0 : M->Block; if (MCBlockFx::IsMovingPiston(At(P))) Put(P, Block); else Movers.Remove(P); } // it is there at once

	enum class ECan : uint8 { Go, Break, Stay };
	ECan Can(const FIntVector& P, int32 Way, bool bPushed) const // Pushed: from behind, not pulled along
	{
		const FMCChunk* Chunk = C.Chunks.Find(KeyOf(P)); if (!Chunk) return ECan::Stay; const int32 Low = Chunk->MinSectionY * 16, High = Low + Chunk->Sections.Num() * 16 - 1; if (P.Y < Low || P.Y > High) return ECan::Stay; const uint32 State = At(P); if (!State) return ECan::Go; if (P.Y == (Way == 0 ? Low : Way == 1 ? High : MIN_int32)) return ECan::Stay;
		const uint8 F = MCBlockFx::Facts(State); const FPiece K = Pieces()(State); if (K.Kind == EKind::Piston) return K.bOut ? ECan::Stay : ECan::Go; if (F & (MCBlockFx::Unbreakable | MCBlockFx::HasBlockEntity)) { if (F & MCBlockFx::Unbreakable || (F & MCBlockFx::ReactionMask) != MCBlockFx::Breaks) return ECan::Stay; }
		switch (F & MCBlockFx::ReactionMask) { case MCBlockFx::Stays: return ECan::Stay; case MCBlockFx::Breaks: return ECan::Break; case MCBlockFx::OnlyPushed: return bPushed ? ECan::Go : ECan::Stay; default: return ECan::Go; }
	}
	bool Gather(const FIntVector& Piston, const FIntVector& First, int32 Way, bool bPush, TArray<FIntVector>& Go, TArray<FIntVector>& Break) const // everything that goes along: what lies in front, and what sticks to it. false: too much, or something stands in the way
	{
		constexpr int32 Most = 12; if (!At(First)) return true; if (const ECan Is = Can(First, Way, bPush); Is != ECan::Go) { if (Is == ECan::Break && bPush) Break.Add(First); return Is == ECan::Break && bPush; } Go.Add(First);
		for (int32 I = 0; I < Go.Num(); ++I)
		{
			const FIntVector P = Go[I]; const uint32 State = At(P); if (const FIntVector Next = P + Step(Way); At(Next) && !Go.Contains(Next)) { const ECan Is = Next == Piston ? ECan::Stay : Can(Next, Way, true); if (Is == ECan::Stay) return false; if (Is == ECan::Break) Break.AddUnique(Next); else Go.Add(Next); }
			if (Sticks(State)) for (int32 Side = 0; Side < 6; ++Side) if (const FIntVector N = P + Step(Side); Side != Way && N != Piston && At(N) && !Go.Contains(N) && HoldTogether(State, At(N)) && Can(N, Way, false) == ECan::Go) Go.Add(N); if (Go.Num() > Most) return false;
		}
		return true;
	}
	bool Shift(const FIntVector& Piston, int32 Side, bool bPush, bool bSticky)
	{
		const FPieces& K = Pieces(); const FIntVector Arm = Piston + Step(Side); const int32 Way = bPush ? Side : Side ^ 1; if (!bPush && K(At(Arm)).Kind == EKind::Head) Put(Arm, 0); TArray<FIntVector> Go, Break; if (!Gather(Piston, bPush ? Arm : Arm + Step(Side), Way, bPush, Go, Break)) return false;
		for (const FIntVector& P : Break) { const uint32 State = At(P); Put(P, 0); MCSoundManager::OnLevelEvent(2001, (int32)State, P.X, P.Y, P.Z, false, State); }
		TArray<uint32> Blocks; TSet<FIntVector> Empty(Go); for (const FIntVector& P : Go) Blocks.Add(At(P)); for (int32 I = 0; I < Go.Num(); ++I) { const FIntVector To = Go[I] + Step(Way); Empty.Remove(To); Send(To, K.Moving[0][Side], Blocks[I], Side, bPush, false); }
		if (bPush) { Empty.Remove(Arm); Send(Arm, K.Moving[bSticky][Side], K.Head[bSticky][Side][0], Side, true, true); } for (const FIntVector& P : Empty) Put(P, 0); return true;
	}
};

// ---- the player in the way
void EachCell(const FMCVoxelShape& S, const FVector& Off, TFunctionRef<void(const FBox3d&)> Do) { for (int32 X = 0; X + 1 < S.C[0].Num(); ++X) for (int32 Y = 0; Y + 1 < S.C[1].Num(); ++Y) for (int32 Z = 0; Z + 1 < S.C[2].Num(); ++Z) if (S.IsFull(X, Y, Z)) Do(FBox3d(FVector(S.C[0][X], S.C[1][Y], S.C[2][Z]) + Off, FVector(S.C[0][X + 1], S.C[1][Y + 1], S.C[2][Z + 1]) + Off)); }
bool Touch(const FBox3d& A, const FBox3d& B) { for (int32 I = 0; I < 3; ++I) if (A.Min[I] >= B.Max[I] || A.Max[I] <= B.Min[I]) return false; return true; }
double Into(const FBox3d& From, int32 Way, const FBox3d& Body) { const int32 X = AxisOf(Way); return Way & 1 ? From.Max[X] - Body.Min[X] : Body.Max[X] - From.Min[X]; } // how far a body has to go this way to be free
void Push(const FIntVector& At, const FMover& M, double By, FMCPlayerPhysics& P, const FMCPhysWorld& W)
{
	constexpr double Air = 0.01; const FMCPhysicsData& D = FMCPhysicsData::Get(); const FPiece Is = Pieces()(M.Block); const int32 Way = M.Heading(), Axis = AxisOf(Way); const FVector Off = FVector(At) + M.Off(M.Way); auto Shape = [&D](uint32 State) -> const FMCVoxelShape& { return D.Shape(D.State(State).Collision); };
	auto Shove = [&](int32 To, double Far) { TGuardValue<int32> Keep(Passing, Way); P.PistonMove(FVector(Step(To)) * Far, W); }; auto Swept = [&](FBox3d B) { (Way & 1 ? B.Max[Axis] : B.Min[Axis]) += Way & 1 ? By : -By; return B; }; // the room it goes through in this tick
	if (!P.bSpectator)
	{
		FBox3d All(ForceInit); double Far = 0; EachCell(Shape(M.Body() && Is.Kind == EKind::Piston ? Pieces().Head[Is.bSticky][Is.Side][M.Way > 0.25f] : M.Block), Off, [&](const FBox3d& B) { const FBox3d Room = Swept(B); All += Room; FBox3d Front = Room; (Way & 1 ? Front.Min[Axis] : Front.Max[Axis]) = Way & 1 ? B.Max[Axis] : B.Min[Axis]; if (Touch(Front, P.Bounds())) Far = FMath::Max(Far, Into(Front, Way, P.Bounds())); });
		if (All.IsValid && Touch(All, P.Bounds()) && Is.Kind == EKind::Slime) P.Delta[Axis] = Way & 1 ? 1 : -1; // slime throws
		if (Far > 0)
		{
			Shove(Way, FMath::Min(Far, By) + Air); const FBox3d Cell(FVector(At), FVector(At) + FVector::OneVector), Me = P.Bounds(); // and who then stands inside the piston itself is put before it again
			if (M.Body() && Touch(Me, Cell)) { const int32 Back = Way ^ 1; const double Whole = Into(Cell, Back, Me), Part = Into(Cell, Back, Me.Overlap(Cell)); if (FMath::Abs(Whole - Part) < Air) Shove(Back, FMath::Min(Whole + Air, By) + Air); }
		}
	}
	const FMCVoxelShape& S = Shape(M.Block); if (Is.Kind != EKind::Honey || Axis == 1 || !P.bOnGround || S.IsEmpty()) return; const FBox3d Over(Off + FVector(0, S.C[1].Last(), 0), Off + FVector(1, 1.500001, 1)); if (Touch(Over, P.Bounds()) && P.Pos.X >= Over.Min.X && P.Pos.X <= Over.Max.X && P.Pos.Z >= Over.Min.Z && P.Pos.Z <= Over.Max.Z) Shove(Way, By); // honey takes along who stands on it
}
struct FHome { TWeakObjectPtr<AActor> Actor; TWeakObjectPtr<UProceduralMeshComponent> Mesh; } Home;
UProceduralMeshComponent* MeshAt(UWorld* W, const FVector& At)
{
	if (!Home.Actor.IsValid() || Home.Actor->GetWorld() != W) { AActor* A = W->SpawnActor<AActor>(); if (!A) return nullptr; USceneComponent* Root = NewObject<USceneComponent>(A); A->SetRootComponent(Root); Root->RegisterComponent(); UProceduralMeshComponent* M = NewObject<UProceduralMeshComponent>(A); M->SetupAttachment(Root); M->SetCollisionEnabled(ECollisionEnabled::NoCollision); M->SetCastShadow(false); M->TranslucencySortPriority = -3; M->RegisterComponent(); Home.Actor = A; Home.Mesh = M; } Home.Actor->SetActorLocation(At); return Home.Mesh.Get();
}
}

namespace MCBlockFx
{
bool IsMovingPiston(uint32 State) { return State && Pieces()(State).Kind == EKind::Moving; }
bool AnyPistons() { return Movers.Num() > 0; }
bool PistonEvent(UMCConnection& C, const FIntVector& At, int32 What, int32 Value)
{
	enum { Out, Pull, Drop }; FWorld W{ C }; const FPieces& K = Pieces(); const FPiece Me = K(W.At(At)); if (Me.Kind != EKind::Piston) return false; const int32 Side = Me.Side; const FIntVector Arm = At + Step(Side), Two = Arm + Step(Side);
	if (What == Out) { if (W.Shift(At, Side, true, Me.bSticky)) W.Put(At, K.Piston[Me.bSticky][Side][1]); return true; } if (What != Pull && What != Drop) return true;
	W.Hurry(Arm); W.Send(At, K.Moving[Me.bSticky][Side], K.Piston[Me.bSticky][FMath::Min(Value & 7, 5)][0], Side, false, true); if (!Me.bSticky) { W.Put(Arm, 0); return true; }
	const uint32 Far = W.At(Two); if (const FMover* M = Movers.Find(Two); M && IsMovingPiston(Far) && M->Side == Side && M->bOut) { W.Hurry(Two); return true; } // it has only just been pushed: it stays there
	const bool bMay = What == Pull && Far && W.Can(Two, Side ^ 1, false) == FWorld::ECan::Go; if (bMay) W.Shift(At, Side, false, true); else W.Put(Arm, 0); return true;
}
void StateChanged(int32 X, int32 Y, int32 Z, uint32 State) { const FIntVector P(X, Y, Z); if (IsMovingPiston(State)) return; const FGhost* G = Ghosts.Find(P); if (!G || !State || G->State != State) Ghosts.Remove(P); Arrive(P, State); }
void AddTransient(int32 X, int32 Y, int32 Z, uint32 State)
{
	const UMCConnection* C = MCSound_Connection(); UMCWorldManager* Map = C && C->GetWorld() ? C->GetWorld()->GetSubsystem<UMCWorldManager>() : nullptr; if (Map && State) Ghosts.Add(FIntVector(X, Y, Z), { MakeShared<FMCChunkMeshData>(FMC_BuildSingleBlock(State, X, Y, Z, *Map)), Map->IsDirty(UMCWorldManager::ChunkKey(X >> 4, Z >> 4)) ? 0 : 40, State });
}
void PistonsMeshed(int32 CX, int32 CZ) // the chunk has the blocks now: the ghosts stay for two more pictures, longer while light has to find them
{
	if (!Ghosts.Num()) return; const int64 Key = UMCWorldManager::ChunkKey(CX, CZ); const UMCConnection* C = MCSound_Connection(); const UMCWorldManager* Map = C && C->GetWorld() ? C->GetWorld()->GetSubsystem<UMCWorldManager>() : nullptr; if (Map && Map->IsDirty(Key)) return; for (auto& G : Ghosts) if (KeyOf(G.Key) == Key && G.Value.Frames < 0) { G.Value.Frames = 2; G.Value.Until = FPlatformTime::Seconds() + 1; }
}
void ForgetPistons(int32 CX, int32 CZ) { const int64 Key = UMCWorldManager::ChunkKey(CX, CZ); for (auto It = Movers.CreateIterator(); It; ++It) if (KeyOf(It.Key()) == Key) It.RemoveCurrent(); }
void TickPistons(UMCConnection& C, FMCPlayerPhysics& P, const FMCPhysWorld& World)
{
	FWorld W{ C }; TArray<FIntVector> All; Movers.GetKeys(All); for (const FIntVector& At : All)
	{
		FMover* M = Movers.Find(At); if (!M) continue; M->WayWas = M->Way; if (Held() && M->Way >= 0.5f) continue;
		if (M->Way < 1) { Push(At, *M, 0.5, P, World); if ((M = Movers.Find(At))) M->Way += 0.5f; } else if (M->Rests < 5) ++M->Rests; else if (const uint32 Block = M->Block; IsMovingPiston(W.At(At))) W.Put(At, Block); else Movers.Remove(At); // usually the server says before that it has arrived
	}
	for (auto It = Ghosts.CreateIterator(); It; ++It) if (++It.Value().Ticks > 60) It.RemoveCurrent();
}
void PistonShapes(const FIntVector& At, TFunctionRef<void(const FMCVoxelShape&, const FVector&)> Out)
{
	const FMover* M = Movers.Find(At); if (!M) return; const FPieces& K = Pieces(); const FMCPhysicsData& D = FMCPhysicsData::Get(); auto Give = [&](uint32 State, const FVector& Off) { Out(D.Shape(D.State(State).Collision), FVector(At) + Off); };
	if (const FPiece Is = K(M->Block); M->Body() && Is.Kind == EKind::Piston) Give(K.Piston[Is.bSticky][Is.Side][1], FVector::ZeroVector); if (M->Way < 1 && Passing == M->Heading()) return; Give(M->bPart ? K.Head[0][M->Side][M->bOut != (M->Way > 0.75f)] : M->Block, M->Off(M->Way));
}
void DrawPistons(UWorld* W, float Partial)
{
	static bool bShown = false; const bool bAny = Movers.Num() || Ghosts.Num(); const APlayerController* PC = W ? W->GetFirstPlayerController() : nullptr; UMCWorldManager* Map = W ? W->GetSubsystem<UMCWorldManager>() : nullptr; if ((!bAny && !bShown) || !PC || !PC->PlayerCameraManager || !Map) return; bShown = bAny; const FVector Cam = PC->PlayerCameraManager->GetCameraLocation(), Org(FMath::FloorToDouble(Cam.X / 1600) * 1600, FMath::FloorToDouble(Cam.Y / 1600) * 1600, 0); UProceduralMeshComponent* Mesh = MeshAt(W, Org); if (!Mesh) return;
	FMCModelMesh Out[2]; auto Put = [&](const FMCChunkMeshData& D, const FVector& At) { const FVector O = FVector(At.X, At.Z, At.Y) * 100 - Org; auto Add = [&O](FMCModelMesh& M, const TArray<FMCVertex>& Vs, const TArray<int32>& Ts) { const int32 First = M.P.Num(); for (const FMCVertex& V : Vs) { M.P.Add(FVector(V.Pos.X, V.Pos.Z, V.Pos.Y) * 6.25 + O); M.N.Add(FVector::UpVector); M.UV.Add(FVector2D(V.UV.X, 1 - V.UV.Y)); M.L.Add(FVector2D(V.BlockLight, V.SkyLight)); M.C.Add(V.Color); } for (const int32 T : Ts) M.T.Add(First + T); }; Add(Out[0], D.SolidVerts, D.SolidTris); Add(Out[1], D.SemiVerts, D.SemiTris); }; // solid, see-through
	for (auto& Pair : Movers)
	{
		FMover& M = Pair.Value; const FIntVector At = Pair.Key, From = At + Step(M.Heading() ^ 1); const FPieces& K = Pieces(); const FPiece Is = K(M.Block); const float Way = FMath::Lerp(M.WayWas, M.Way, FMath::Min(Partial, 1.0f)); const FVector Now = FVector(At) + M.Off(Way);
		auto Show = [&](uint32 State, const FIntVector& Lit, const FVector& Where) { FMeshPtr& D = M.Meshes.FindOrAdd(State); if (!D) D = MakeShared<FMCChunkMeshData>(FMC_BuildSingleBlock(State, Lit.X, Lit.Y, Lit.Z, *Map)); Put(*D, Where); }; // it keeps the light of where it came from
		if (Is.Kind == EKind::Head) Show(K.Head[Is.bSticky][Is.Side][Way <= 0.5f], From, Now); else if (M.Body()) { Show(K.Head[Is.bSticky][Is.Side][Way >= 0.5f], From, Now); Show(K.Piston[Is.bSticky][Is.Side][1], At, FVector(At)); } else Show(M.Block, From, Now); // the arm is short while it is half inside
	}
	const bool bRays = MCLook_On() && MCGpuModels::On(); const double Time = FPlatformTime::Seconds(); for (auto It = Ghosts.CreateIterator(); It; ++It)
	{
		FGhost& G = It.Value(); const FIntVector P = It.Key(); if (bRays && G.State) // where light is traced they are drawn like creatures, a hair smaller once the chunk has them too
		{
			FMCPose Pose; if (G.Frames >= 0) { Pose.Translate(0.002, 0.002, 0.002); Pose.Scale(0.996, 0.996, 0.996); } const FVector2D Light(Map->GetBlockLight(P.X, P.Y + 1, P.Z) * 16, FMCEnvironment::Get().HasSkyLight() ? Map->GetSkyLight(P.X, P.Y + 1, P.Z) * 16 : 0); FMCItemMeshes Parts; MCBlock_Emit(G.State, Pose, Light, Parts, 255, true); if (const FMCModelMesh* M = Parts.Find(TEXT("mcblocks"))) MCGpuModels::Mesh(*M, MCWorldTextureMaterial(TEXT("mcblocks"), false), FVector(P.X, P.Z, P.Y) * 100);
		}
		else if (G.Mesh) Put(*G.Mesh, FVector(P)); ++G.Shown; if (G.Frames >= 0 && !(bRays && G.State && Time < G.Until) && --G.Frames < 0) { UE_LOG(LogMCNoise, Log, TEXT("LANDED (%d,%d,%d): drawn by itself for %d pictures"), P.X, P.Y, P.Z, G.Shown); It.RemoveCurrent(); }
	}
	for (int32 I = 0; I < 2; ++I) if (!Out[I].P.Num()) Mesh->ClearMeshSection(I); else { Mesh->CreateMeshSection(I, Out[I].P, Out[I].T, Out[I].N, Out[I].UV, Out[I].L, {}, {}, Out[I].C, TArray<FProcMeshTangent>(), false); Mesh->SetMaterial(I, MCTerrainMaterial(I ? 2 : 0)); }
}
}
