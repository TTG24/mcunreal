#include "World/MCBlockFx.h"
#include "MCMat.h"
#include "MCUltra.h"
#include "World/MCModels.h"
#include "Player/MCOptions.h"
#include "World/MCAmbientParticles.h"
#include "MCUnreal.h"
#include "Camera/PlayerCameraManager.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "Render/MCDebugRenderers.h"
#include "Render/MCGameTestMarkers.h"
#include "Entity/MCEntityHitboxes.h" // Q209: F3+B entity hit boxes, drawn after the block outline
#include "Entity/MCModelDraw.h"
#include "GameFramework/PlayerController.h"
#include "Gui/MCGuiOps.h" // Q309: FMCGuiList for MCGui_EndPortal
#include "HAL/PlatformTime.h"
#include "MaterialDomain.h" // UE 5.9: EMaterialDomain (MD_Surface) moved here; Materials/Material.h only forward-declares it
#include "Materials/Material.h"
#include "Materials/MaterialExpressionScreenPosition.h"
#include "Materials/MaterialExpressionTextureCoordinate.h"
#include "Materials/MaterialExpressionCustom.h"
#include "Materials/MaterialExpressionScalarParameter.h"
#include "Materials/MaterialExpressionTextureObjectParameter.h"
#include "Materials/MaterialExpressionWorldPosition.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Net/MCConnection.h"
#include "Player/MCHand.h" // Q502: GMCHand.bUsing/UseItemId + FMCItemUse::Spyglass (isScoping, as MCStructureBoxes.cpp:232)
#include "Player/MCPhysics.h"
#include "Player/MCUnrealPlayerController.h" // GMCameraType (isScoping first-person check)
#include "ProceduralMeshComponent.h"
#include "Render/MCChunkActor.h"
#include "Render/MCEnvTexture.h"
#include "Render/MCLook.h"
#include "Entity/MCGpuModels.h"
#include "World/MCBlockEmit.h"
#include "Sound/MCSoundManager.h"
#include "Sound/MCSoundLoops.h" // MCSound_Connection
#include "World/MCBlockRegistry.h"
#include "World/MCEnvironment.h"
#include "World/MCWorldManager.h"

static TAutoConsoleVariable<int32> CVarPistonHold(TEXT("mc.test.pistonhold"), 0, TEXT("1 = keep every moving block half way, for pictures."));

namespace
{
	struct FFacts { TArray<uint8> Flags; TArray<uint32> Beam; TArray<FString> Sounds; };
	const FFacts& Data()
	{
		static const FFacts D = []
		{
			FFacts F; TArray<uint8> B; const FString Path = FPaths::ProjectContentDir() / TEXT("MCUnreal/Data/mcblockfacts.bin");
			if (!FFileHelper::LoadFileToArray(B, *Path) || B.Num() < 12 || FMemory::Memcmp(B.GetData(), "MCF1", 4) != 0) { UE_LOG(LogMCUnreal, Error, TEXT("BLOCKFX: cannot load %s (run Tools/java/run_dump_block_facts.sh)"), *Path); return F; }
			int32 O = 4, N = 0; auto Int = [&] { int32 V; FMemory::Memcpy(&V, &B[O], 4); O += 4; return V; };
			N = Int(); F.Flags.SetNum(N); F.Beam.SetNum(N); for (int32 i = 0; i < N; ++i) { F.Flags[i] = B[O++]; F.Beam[i] = (uint32)Int(); }
			N = Int(); for (int32 i = 0; i < N; ++i) { const int32 L = B[O] | B[O + 1] << 8; O += 2; F.Sounds.Add(FString(FUTF8ToTCHAR((const ANSICHAR*)&B[O], L))); O += L; }
			return F;
		}();
		return D;
	}

	// ---------------------------------------------------------------- states and directions
	FIntVector StepOf(int32 D) { static const FIntVector S[6] = { { 0, -1, 0 }, { 0, 1, 0 }, { 0, 0, -1 }, { 0, 0, 1 }, { -1, 0, 0 }, { 1, 0, 0 } }; return S[D]; }
	int32 AxisOf(int32 D) { return D < 2 ? 1 : D < 4 ? 2 : 0; }
	enum EPiece : uint8 { None, Piston, Sticky, Head, Moving, Slime, Honey };
	struct FPiece { EPiece Kind = None; uint8 Dir = 0; bool bExtended = false, bShort = false, bStickyHead = false; };
	struct FPieces
	{
		TMap<uint32, FPiece> Of; uint32 Base[2][6][2] = {}, HeadId[2][6][2] = {}, MovingId[2][6] = {}; // [sticky][direction][extended or short]
		FPieces()
		{
			static const TCHAR* Dirs[6] = { TEXT("down"), TEXT("up"), TEXT("north"), TEXT("south"), TEXT("west"), TEXT("east") };
			for (uint32 i = 0; i < 40000; ++i)
			{
				const FMCBlockState* S = GMCBlockRegistry.GetState(i); if (!S) continue; FPiece P;
				P.Kind = S->Name == TEXT("piston") ? Piston : S->Name == TEXT("sticky_piston") ? Sticky : S->Name == TEXT("piston_head") ? Head : S->Name == TEXT("moving_piston") ? Moving : S->Name == TEXT("slime_block") ? Slime : S->Name == TEXT("honey_block") ? Honey : None;
				if (P.Kind == None) continue; auto Is = [S](const TCHAR* K, const TCHAR* V) { const FString* F = S->Props.Find(K); return F && *F == V; };
				for (int32 d = 0; d < 6; ++d) if (Is(TEXT("facing"), Dirs[d])) P.Dir = (uint8)d;
				P.bExtended = Is(TEXT("extended"), TEXT("true")); P.bShort = Is(TEXT("short"), TEXT("true")); P.bStickyHead = Is(TEXT("type"), TEXT("sticky"));
				if (P.Kind == Piston || P.Kind == Sticky) Base[P.Kind == Sticky][P.Dir][P.bExtended] = i;
				if (P.Kind == Head) HeadId[P.bStickyHead][P.Dir][P.bShort] = i; if (P.Kind == Moving) MovingId[P.bStickyHead][P.Dir] = i;
				Of.Add(i, P);
			}
		}
		FPiece Get(uint32 Id) const { const FPiece* P = Of.Find(Id); return P ? *P : FPiece(); }
	};
	const FPieces& Pieces() { static const FPieces P; return P; }

	// ---------------------------------------------------------------- moving blocks
	struct FMover // PistonMovingBlockEntity
	{
		uint32 Moved = 0; int32 Dir = 0; bool bExtending = false, bSource = false; float Progress = 0, ProgressO = 0; int32 DeathTicks = 0;
		TMap<uint32, TSharedPtr<FMCChunkMeshData>> Meshes;
		int32 MoveDir() const { return bExtending ? Dir : Dir ^ 1; }
		double Extended(double P) const { return bExtending ? P - 1.0 : 1.0 - P; }
	};
	struct FGhost { TSharedPtr<FMCChunkMeshData> Mesh; int32 Ticks = 0; uint32 State = 0; int32 Frames = -1, Shown = 0; double Until = 0.0; }; // Frames: counts down once the chunk mesh with it is there, so that there is no picture without the block // the settled block, until its chunk is meshed again
	TMap<FIntVector, FMover> Movers; TMap<FIntVector, FGhost> Ghosts; int32 NoClip = -1;

	struct FGate { int64 Age = 0; int32 Cooldown = 0; bool bSeen = false; };
	struct FSection { uint32 Color; int32 Height; };
	struct FBeacon { TArray<FSection> Checking, Beam; int32 LastCheckY = MIN_int32, Levels = 0; };
	TMap<int64, TArray<FMCSpecialBlock>> Owners; TMap<FIntVector, FBeacon> Beacons; TMap<FIntVector, FGate> Gates;
	int64 KeyOf(int32 CX, int32 CZ) { return ((int64)CX << 32) | (uint32)CZ; }

	void Remove(const FIntVector& P, uint32 Now)
	{
		if (CVarPistonHold.GetValueOnGameThread()) return; FMover M; if (!Movers.RemoveAndCopyValue(P, M)) return;
		if (Now == 0 || MCBlockFx::IsMovingPiston(Now)) return;
		if (const TSharedPtr<FMCChunkMeshData>* D = M.Meshes.Find(Now)) Ghosts.Add(P, { *D, 0, Now });
	}

	struct FLevel // the client's view of the world, both copies kept in step
	{
		UMCConnection& C;
		uint32 Get(const FIntVector& P) const { return C.GetBlockStateAt(P.X, P.Y, P.Z); }
		void Set(const FIntVector& P, uint32 S)
		{
			C.OnBlockUpdated.ExecuteIfBound(P.X, P.Y, P.Z, S);
			Ghosts.Remove(P); if (!MCBlockFx::IsMovingPiston(S)) Remove(P, S);
		}
		bool InWorld(int32 Y, int32& Min, int32& Max, const FIntVector& P) const { const FMCChunk* Ch = C.Chunks.Find(KeyOf(P.X >> 4, P.Z >> 4)); if (!Ch) return false; Min = Ch->MinSectionY * 16; Max = Min + Ch->Sections.Num() * 16 - 1; return Y >= Min && Y <= Max; }

		bool Pushable(uint32 S, const FIntVector& P, int32 Dir, bool bAllowDestroy, int32 Connection) const // PistonBaseBlock.isPushable
		{
			int32 Min, Max; if (!InWorld(P.Y, Min, Max, P)) return false; if (S == 0) return true;
			if ((Dir == 0 && P.Y == Min) || (Dir == 1 && P.Y == Max)) return false;
			const FPiece K = Pieces().Get(S); const uint8 F = MCBlockFx::Facts(S);
			if (K.Kind != Piston && K.Kind != Sticky)
			{
				if (F & MCBlockFx::Unbreakable) return false;
				switch (F & MCBlockFx::ReactionMask) { case 3: return false; case 2: return bAllowDestroy; case 1: return Dir == Connection; default: break; }
			}
			else if (K.bExtended) return false;
			return !(F & MCBlockFx::HasBlockEntity);
		}

		void Finish(const FIntVector& P) // finalTick
		{
			const FMover* M = Movers.Find(P); if (!M) return; const uint32 To = M->bSource ? 0u : M->Moved; const bool bHere = MCBlockFx::IsMovingPiston(Get(P));
			if (bHere) Set(P, To); else Movers.Remove(P);
		}
		void Start(const FIntVector& P, uint32 MovingState, uint32 Moved, int32 Dir, bool bExtending, bool bSource)
		{
			Set(P, MovingState); FMover& M = Movers.Add(P); M.Moved = Moved; M.Dir = Dir; M.bExtending = bExtending; M.bSource = bSource;
		}
	};

	struct FResolver // PistonStructureResolver
	{
		const FLevel& L; FIntVector PistonPos, StartPos; int32 PistonDir, Push; bool bExtending; TArray<FIntVector> ToPush, ToDestroy;
		FResolver(const FLevel& InL, const FIntVector& P, int32 Dir, bool bExt) : L(InL), PistonPos(P), StartPos(P + StepOf(Dir) * (bExt ? 1 : 2)), PistonDir(Dir), Push(bExt ? Dir : Dir ^ 1), bExtending(bExt) {}
		static bool IsSticky(uint32 S) { const EPiece K = Pieces().Get(S).Kind; return K == Slime || K == Honey; }
		static bool Stick(uint32 A, uint32 B) { const EPiece X = Pieces().Get(A).Kind, Y = Pieces().Get(B).Kind; if ((X == Honey && Y == Slime) || (X == Slime && Y == Honey)) return false; return IsSticky(A) || IsSticky(B); }
		bool Resolve()
		{
			const uint32 Next = L.Get(StartPos);
			if (!L.Pushable(Next, StartPos, Push, false, PistonDir)) { if (bExtending && (MCBlockFx::Facts(Next) & MCBlockFx::ReactionMask) == 2) { ToDestroy.Add(StartPos); return true; } return false; }
			if (!Line(StartPos, Push)) return false;
			for (int32 i = 0; i < ToPush.Num(); ++i) { const FIntVector P = ToPush[i]; if (IsSticky(L.Get(P)) && !Branch(P)) return false; }
			return true;
		}
		bool Line(const FIntVector& Start, int32 Dir)
		{
			uint32 Next = L.Get(Start); if (Next == 0 || !L.Pushable(Next, Start, Push, false, Dir) || Start == PistonPos || ToPush.Contains(Start)) return true;
			int32 Count = 1; if (Count + ToPush.Num() > 12) return false;
			while (IsSticky(Next))
			{
				const FIntVector P = Start + StepOf(Push ^ 1) * Count; const uint32 Prev = Next; Next = L.Get(P);
				if (Next == 0 || !Stick(Prev, Next) || !L.Pushable(Next, P, Push, false, Push ^ 1) || P == PistonPos) break;
				if (++Count + ToPush.Num() > 12) return false;
			}
			int32 Added = 0; for (int32 i = Count - 1; i >= 0; --i) { ToPush.Add(Start + StepOf(Push ^ 1) * i); ++Added; }
			for (int32 i = 1;; ++i)
			{
				const FIntVector P = Start + StepOf(Push) * i; const int32 Hit = ToPush.IndexOfByKey(P);
				if (Hit >= 0)
				{
					TArray<FIntVector> R; const int32 Tail = ToPush.Num() - Added; for (int32 k = 0; k < Hit; ++k) R.Add(ToPush[k]); for (int32 k = Tail; k < ToPush.Num(); ++k) R.Add(ToPush[k]); for (int32 k = Hit; k < Tail; ++k) R.Add(ToPush[k]); ToPush = MoveTemp(R);
					for (int32 j = 0; j <= Hit + Added; ++j) { const FIntVector Q = ToPush[j]; if (IsSticky(L.Get(Q)) && !Branch(Q)) return false; }
					return true;
				}
				Next = L.Get(P); if (Next == 0) return true;
				if (!L.Pushable(Next, P, Push, true, Push) || P == PistonPos) return false;
				if ((MCBlockFx::Facts(Next) & MCBlockFx::ReactionMask) == 2) { ToDestroy.Add(P); return true; }
				if (ToPush.Num() >= 12) return false;
				ToPush.Add(P); ++Added;
			}
		}
		bool Branch(const FIntVector& From) { const uint32 S = L.Get(From); for (int32 d = 0; d < 6; ++d) if (AxisOf(d) != AxisOf(Push)) { const FIntVector N = From + StepOf(d); if (Stick(L.Get(N), S) && !Line(N, d)) return false; } return true; }
	};

	bool MoveBlocks(FLevel& L, const FIntVector& At, int32 Dir, bool bExtending, bool bSticky)
	{
		const FPieces& K = Pieces(); const FIntVector Arm = At + StepOf(Dir); if (!bExtending && K.Get(L.Get(Arm)).Kind == Head) L.Set(Arm, 0);
		FResolver R(L, At, Dir, bExtending); if (!R.Resolve()) return false;
		TArray<uint32> Shapes; TSet<FIntVector> Clear; for (const FIntVector& P : R.ToPush) { Shapes.Add(L.Get(P)); Clear.Add(P); }
		const int32 Push = bExtending ? Dir : Dir ^ 1;
		for (int32 i = R.ToDestroy.Num() - 1; i >= 0; --i) { const FIntVector P = R.ToDestroy[i]; const uint32 S = L.Get(P); L.Set(P, 0); MCSoundManager::OnLevelEvent(2001, (int32)S, P.X, P.Y, P.Z, false, S); }
		for (int32 i = R.ToPush.Num() - 1; i >= 0; --i) { const FIntVector P = R.ToPush[i] + StepOf(Push); Clear.Remove(P); L.Start(P, K.MovingId[0][Dir], Shapes[i], Dir, bExtending, false); }
		if (bExtending) { Clear.Remove(Arm); L.Start(Arm, K.MovingId[bSticky][Dir], K.HeadId[bSticky][Dir][0], Dir, true, true); }
		for (const FIntVector& P : Clear) L.Set(P, 0);
		return true;
	}

	// ---------------------------------------------------------------- pushing the player
	FBox3d Slab(const FBox3d& A, int32 Dir, double Amount) // PistonMath.getMovementArea
	{
		const int32 X = AxisOf(Dir); const double D = Amount * (Dir & 1 ? 1 : -1); FBox3d R = A; const double Face = Dir & 1 ? A.Max[X] : A.Min[X]; R.Min[X] = Face + FMath::Min(D, 0.0); R.Max[X] = Face + FMath::Max(D, 0.0); return R;
	}
	double Depth(const FBox3d& Out, int32 Dir, const FBox3d& A) { const int32 X = AxisOf(Dir); return Dir & 1 ? Out.Max[X] - A.Min[X] : A.Max[X] - Out.Min[X]; } // getMovement
	bool Hits(const FBox3d& A, const FBox3d& B) { return A.Min.X < B.Max.X && A.Max.X > B.Min.X && A.Min.Y < B.Max.Y && A.Max.Y > B.Min.Y && A.Min.Z < B.Max.Z && A.Max.Z > B.Min.Z; }
	void Boxes(const FMCVoxelShape& S, const FVector& Off, TArray<FBox3d>& Out)
	{
		for (int32 x = 0; x + 1 < S.C[0].Num(); ++x) for (int32 y = 0; y + 1 < S.C[1].Num(); ++y) for (int32 z = 0; z + 1 < S.C[2].Num(); ++z)
			if (S.IsFull(x, y, z)) Out.Add(FBox3d(FVector(S.C[0][x], S.C[1][y], S.C[2][z]) + Off, FVector(S.C[0][x + 1], S.C[1][y + 1], S.C[2][z + 1]) + Off));
	}
	void PushPlayer(const FIntVector& At, const FMover& M, float New, FMCPlayerPhysics& P, const FMCPhysWorld& W) // moveCollidedEntities, moveStuckEntities
	{
		const FPieces& K = Pieces(); const FPiece Mv = K.Get(M.Moved); const FMCPhysicsData& D = FMCPhysicsData::Get(); const int32 Dir = M.MoveDir(); const double Dl = New - M.Progress;
		const bool bBase = !M.bExtending && M.bSource && (Mv.Kind == Piston || Mv.Kind == Sticky); const uint32 Shape = bBase ? K.HeadId[Mv.Kind == Sticky][Mv.Dir][M.Progress > 0.25f] : M.Moved;
		const FVector Off = FVector(At.X, At.Y, At.Z) + FVector(StepOf(M.Dir).X, StepOf(M.Dir).Y, StepOf(M.Dir).Z) * M.Extended(M.Progress);
		const FVector Go(StepOf(Dir).X, StepOf(Dir).Y, StepOf(Dir).Z); auto Shove = [&](int32 Clip, double Amount, int32 To) { const FIntVector T = StepOf(To); NoClip = Clip; P.PistonMove(FVector(T.X, T.Y, T.Z) * Amount, W); NoClip = -1; };
		TArray<FBox3d> Bs; Boxes(D.Shape(D.State(Shape).Collision), Off, Bs);
		if (Bs.Num() && !P.bSpectator)
		{
			FBox3d All = Bs[0]; for (const FBox3d& B : Bs) All += B; FBox3d Sweep = Slab(All, Dir, Dl); Sweep += All;
			if (Hits(Sweep, P.Bounds()))
			{
				if (Mv.Kind == Slime) P.Delta[AxisOf(Dir)] = Dir & 1 ? 1.0 : -1.0;
				double Dist = 0; for (const FBox3d& B : Bs) { const FBox3d A = Slab(B, Dir, Dl); if (Hits(A, P.Bounds())) { Dist = FMath::Max(Dist, Depth(A, Dir, P.Bounds())); if (Dist >= Dl) break; } }
				if (Dist > 0)
				{
					Shove(Dir, FMath::Min(Dist, Dl) + 0.01, Dir);
					const FBox3d Cell(FVector(At.X, At.Y, At.Z), FVector(At.X + 1, At.Y + 1, At.Z + 1)), Me = P.Bounds();
					if (!M.bExtending && M.bSource && Hits(Me, Cell)) // fixEntityWithinPistonBase
					{
						const int32 Op = Dir ^ 1; const double A = Depth(Cell, Op, Me) + 0.01, B = Depth(Cell, Op, Me.Overlap(Cell)) + 0.01; if (FMath::Abs(A - B) < 0.01) Shove(Dir, FMath::Min(A, Dl) + 0.01, Op);
					}
				}
			}
		}
		if (Mv.Kind == Honey && Dir >= 2 && P.bOnGround)
		{
			const FMCVoxelShape& S = D.Shape(D.State(M.Moved).Collision); if (S.IsEmpty()) return; const FBox3d Top(FVector(0, S.C[1].Last(), 0) + Off, FVector(1, 1.5000010000000001, 1) + Off);
			if (Hits(Top, P.Bounds()) && P.Pos.X >= Top.Min.X && P.Pos.X <= Top.Max.X && P.Pos.Z >= Top.Min.Z && P.Pos.Z <= Top.Max.Z) Shove(Dir, Dl, Dir);
		}
	}

	// ---------------------------------------------------------------- beacons
	void TickBeacon(const FIntVector& P, FBeacon& B, const FLevel& L, int64 Time) // BeaconBlockEntity.tick
	{
		const FMCChunk* Ch = L.C.Chunks.Find(KeyOf(P.X >> 4, P.Z >> 4)); if (!Ch) return; const FFacts& F = Data(); const int32 Min = Ch->MinSectionY * 16;
		int32 Surface = Min + Ch->Sections.Num() * 16; while (Surface > P.Y && L.Get({ P.X, Surface - 1, P.Z }) == 0) --Surface; // WORLD_SURFACE: first free block above
		if (B.LastCheckY < P.Y) { B.Checking.Reset(); B.LastCheckY = P.Y - 1; }
		for (int32 i = 0; i < 10 && B.LastCheckY + 1 <= Surface; ++i)
		{
			const uint32 S = L.Get({ P.X, B.LastCheckY + 1, P.Z }), Col = F.Beam.IsValidIndex((int32)S) ? F.Beam[(int32)S] : 0;
			if (Col)
			{
				if (B.Checking.Num() <= 1) B.Checking.Add({ Col, 1 });
				else if (FSection& T = B.Checking.Last(); T.Color == Col) ++T.Height;
				else { auto Av = [&](int32 Sh) { return (((T.Color >> Sh & 255) + (Col >> Sh & 255)) / 2) << Sh; }; const uint32 Mix = Av(24) | Av(16) | Av(8) | Av(0); B.Checking.Add({ Mix, 1 }); }
			}
			else
			{
				if (!B.Checking.Num() || (MCBlockFx::Facts(S) & MCBlockFx::StopsBeam)) { B.Checking.Reset(); B.LastCheckY = Surface; break; }
				++B.Checking.Last().Height;
			}
			++B.LastCheckY;
		}
		if (Time % 80 == 0 && B.Beam.Num())
		{
			B.Levels = 0;
			for (int32 St = 1; St <= 4 && P.Y - St >= Min; ++St)
			{
				bool bOk = true; for (int32 X = P.X - St; X <= P.X + St && bOk; ++X) for (int32 Z = P.Z - St; Z <= P.Z + St && bOk; ++Z) bOk = (MCBlockFx::Facts(L.Get({ X, P.Y - St, Z })) & MCBlockFx::BeaconBase) != 0;
				if (!bOk) break; B.Levels = St;
			}
		}
		if (B.LastCheckY >= Surface) { B.LastCheckY = Min - 1; B.Beam = B.Checking; }
	}

	// ---------------------------------------------------------------- drawing
	struct FBeamMesh { FMCModelMesh M; TArray<FVector2D> Far; }; // Far = the large part of v, kept apart because mesh coordinates are half floats
	void BeamPart(FBeamMesh& O, const FVector& Base, double Cs, double Sn, uint32 Argb, uint8 Alpha, double Y0, double Y1, const double (&C)[4][2], double V1, double V2)
	{
		static const int32 Side[4][2] = { { 0, 1 }, { 3, 2 }, { 1, 3 }, { 2, 0 } }; const FColor Col((uint8)(Argb >> 16), (uint8)(Argb >> 8), (uint8)Argb, Alpha);
		for (const auto& S : Side)
		{
			const int32 V = O.M.P.Num(); auto Pt = [&](int32 k, double Y) { const double X = C[k][0], Z = C[k][1]; return FVector(X * Cs + Z * Sn, Z * Cs - X * Sn, Y) * 100.0 + Base; };
			O.M.P.Append({ Pt(S[0], Y1), Pt(S[0], Y0), Pt(S[1], Y0), Pt(S[1], Y1) }); O.M.UV.Append({ { 1, 1 - V2 }, { 1, 1 - V2 }, { 0, 1 - V2 }, { 0, 1 - V2 } }); O.Far.Append({ { 0, V2 - V1 }, { 0, 0 }, { 0, 0 }, { 0, V2 - V1 } });
			for (int32 k = 0; k < 4; ++k) { O.M.N.Add(FVector::UpVector); O.M.C.Add(Col); O.M.L.Add(FVector2D(1000, 1000)); } O.M.T.Append({ V, V + 1, V + 2, V, V + 2, V + 3 });
		}
	}
	void Beam(FBeamMesh& Solid, FBeamMesh& Glow, const FVector& At, double Scale, double Time, int32 Start, int32 Height, uint32 Color, double R, double G) // BeaconRenderer.submitBeaconBeam
	{
		const double Scroll = Height < 0 ? Time : -Time, X = Scroll * 0.2 - FMath::FloorToDouble(Scroll * 0.1), Off = X - FMath::FloorToDouble(X), V2 = -1.0 + Off, A = FMath::DegreesToRadians(Time * 2.25 - 45.0); const FVector C = At + FVector(50, 50, 0);
		BeamPart(Solid, C, FMath::Cos(A), FMath::Sin(A), Color, 255, Start, Start + Height, { { 0, R }, { R, 0 }, { -R, 0 }, { 0, -R } }, Height * Scale * (0.5 / R) + V2, V2);
		BeamPart(Glow, C, 1, 0, Color, 32, Start, Start + Height, { { -G, -G }, { G, -G }, { -G, G }, { G, G } }, Height * Scale + V2, V2);
	}

	UProceduralMeshComponent* Component(UWorld* W, int32 Which, const FVector& Origin)
	{
		static TWeakObjectPtr<AActor> Act; static TWeakObjectPtr<UProceduralMeshComponent> Cs[4];
		if (!Act.IsValid() || Act->GetWorld() != W)
		{
			AActor* A = W->SpawnActor<AActor>(); if (!A) return nullptr; Act = A; USceneComponent* Root = NewObject<USceneComponent>(A); A->SetRootComponent(Root); Root->RegisterComponent();
			for (auto& C : Cs) { UProceduralMeshComponent* M = NewObject<UProceduralMeshComponent>(A); M->SetupAttachment(Root); M->SetCollisionEnabled(ECollisionEnabled::NoCollision); M->SetCastShadow(false); M->TranslucencySortPriority = -3; M->RegisterComponent(); C = M; }
		}
		Act->SetActorLocation(Origin); return Cs[Which].Get();
	}
}

namespace
{
	FIntVector GTarget; uint32 GTargetState = 0; uint64 GTargetFrame = 0; double GTargetTime = 0.0;

	void DrawOutline(UWorld* W, const APlayerController* PC, const FVector& Org)
	{
		static bool bWas = false; const bool bOn = GTargetState != 0 && (GFrameCounter <= GTargetFrame + 1 || FPlatformTime::Seconds() - GTargetTime < 0.11); /* set once a tick, 20 times a second: with more pictures than that it was hardly ever seen */ if (!bOn && !bWas) return; UProceduralMeshComponent* Mesh = Component(W, 3, Org); if (!Mesh) return; bWas = bOn; if (!bOn) { Mesh->ClearMeshSection(0); return; }
		{ const FMCBlockState* Info = GMCBlockRegistry.GetState(GTargetState); const int32 Prio = Info && (Info->Flags & GMCBlockModels::MCOF_TRANSLUCENT) ? 0 : -3; if (Mesh->TranslucencySortPriority != Prio) Mesh->SetTranslucentSortPriority(Prio); } // submitHitOutline: before water and glass, but after them for a block one looks through
		const FMCPhysicsData& D = FMCPhysicsData::Get(); const FMCVoxelShape& S = D.Outline(GTargetState); const FMCPhysState& St = D.State(GTargetState); FVector Off(GTarget.X, GTarget.Y, GTarget.Z); if (St.Has(MCPHYS_OUTLINE_OFFSET)) Off += FMCPhysicsData::ShapeOffset(St, GTarget.X, GTarget.Z);
		int32 Vw = 1280, Vh = 720; PC->GetViewportSize(Vw, Vh); const FVector Cam = PC->PlayerCameraManager->GetCameraLocation(), Fwd = PC->PlayerCameraManager->GetCameraRotation().Vector();
		const double Half = FMath::Max(2.5, Vw / 1920.0 * 2.5) / Vw * FMath::Tan(FMath::DegreesToRadians(PC->PlayerCameraManager->GetFOVAngle() * 0.5)); FMCModelMesh M;
		// ULTRA bends the sight at the surface of the water (MCUltraRT.usf FinalCS): the lines are bent the same way. Sea: height of the surface over the block, in Unreal units; only seen from above
		double Sea = -1e9; if (MCUltra_On() && MCLook_On() && GMCOptions.Get(TEXT("highContrastBlockOutline")) <= 0.0) if (const UMCWorldManager* Wm = W->GetSubsystem<UMCWorldManager>()) { int32 y = GTarget.Y + 1; const auto Wet = [&](int32 h) { return FMCModelStore::Get().State(Wm->GetStateId(GTarget.X, h, GTarget.Z)).Fluid == 1; }; if (Wet(y)) { while (y < GTarget.Y + 40 && Wet(y + 1)) ++y; Sea = (y + 8.0 / 9.0) * 100.0; } const int32 Cy = FMath::FloorToInt32(Cam.Z / 100.0); if (Cam.Z < Sea + 4.0 || (FMCModelStore::Get().State(Wm->GetStateId(FMath::FloorToInt32(Cam.X / 100.0), Cy, FMath::FloorToInt32(Cam.Y / 100.0))).Fluid == 1 && Cam.Z < (Cy + 1.0) * 100.0)) Sea = -1e9; } /* the camera is in the water itself: nothing bends. Only the height was asked, and under a rock that hangs over the block the water "ended" below the eye: the lines stood beside the block and too big */
		const auto Bend = [&](const FVector& P) { const double H = Cam.Z - Sea, D = Sea - (P.Z + Cam.Z); if (Sea < -1e8 || D <= 0.0) return P; const double R = FMath::Sqrt(P.X * P.X + P.Y * P.Y); if (R < 1e-3) return P * ((H * 0.96) / FMath::Max(-P.Z, 1e-3)); double Lo = 0.0, Hi = R; for (int32 i = 0; i < 24; ++i) { const double X = (Lo + Hi) * 0.5, Sa = X / FMath::Sqrt(X * X + H * H), Sw = (R - X) / FMath::Sqrt((R - X) * (R - X) + D * D); if (Sa < 1.33 * Sw) Lo = X; else Hi = X; } const double K = (Lo + Hi) * 0.5 / R; return FVector(P.X * K, P.Y * K, -H) * 0.96; };
		auto Line = [&](FVector A, FVector B)
		{
			auto Ue = [&](const FVector& P) { const FVector Q = P + Off; return Bend((FVector(Q.X, Q.Z, Q.Y) * 100.0 - Cam) * (255.0 / 256.0)); }; A = Ue(A); B = Ue(B); double Da = A | Fwd, Db = B | Fwd; constexpr double Near = 5.0; if (Da < Near && Db < Near) return;
			if (Da < Near) { A = FMath::Lerp(A, B, (Near - Da) / (Db - Da)); Da = Near; } else if (Db < Near) { B = FMath::Lerp(B, A, (Near - Db) / (Da - Db)); Db = Near; }
			const FVector Sd = FVector::CrossProduct(B - A, A).GetSafeNormal(); const int32 V = M.P.Num(); const FVector Bs = Cam - Org;
			M.P.Append({ A + Sd * (Half * Da) + Bs, A - Sd * (Half * Da) + Bs, B - Sd * (Half * Db) + Bs, B + Sd * (Half * Db) + Bs }); M.T.Append({ V, V + 1, V + 2, V, V + 2, V + 3, V, V + 2, V + 1, V, V + 3, V + 2 });
			for (int32 k = 0; k < 4; ++k) { M.N.Add(FVector::UpVector); M.UV.Add(FVector2D(0.5, 0.5)); M.L.Add(FVector2D(1000, 1000)); M.C.Add(FColor(0, 0, 0, 102)); }
		};
		for (int32 Ax = 0; Ax < 3; ++Ax) // DiscreteVoxelShape.forAllAxisEdges, neighbours merged
		{
			const int32 U = (Ax + 1) % 3, V = (Ax + 2) % 3; auto Full = [&](int32 u, int32 v, int32 c) { int32 P[3]; P[U] = u; P[V] = v; P[Ax] = c; return S.IsFull(P[0], P[1], P[2]); };
			for (int32 u = 0; u < S.C[U].Num(); ++u) for (int32 v = 0; v < S.C[V].Num(); ++v)
			{
				int32 From = -1;
				for (int32 c = 0; c < S.C[Ax].Num(); ++c)
				{
					int32 N = 0, Odd = 0; for (int32 du = 0; du < 2; ++du) for (int32 dv = 0; dv < 2; ++dv) if (Full(u + du - 1, v + dv - 1, c)) { ++N; Odd ^= du ^ dv; }
					bool bBack = false; if (Sea > -1e8 && N == 1) for (int32 du = 0; du < 2; ++du) for (int32 dv = 0; dv < 2; ++dv) if (Full(u + du - 1, v + dv - 1, c)) { FVector Pe; Pe[U] = S.C[U][u]; Pe[V] = S.C[V][v]; Pe[Ax] = (S.C[Ax][c] + S.C[Ax][c + 1]) * 0.5; const FVector To = FVector(Cam.X, Cam.Z, Cam.Y) / 100.0 - (Pe + Off); bBack = To[U] * (du ? -1.0 : 1.0) <= 0.0 && To[V] * (dv ? -1.0 : 1.0) <= 0.0; } /* bent, the lines lie on the water: those on the far side of the block are left out, nothing hides them there */
					if (!bBack && (N == 1 || N == 3 || (N == 2 && !Odd))) { if (From < 0) From = c; }
					else if (From >= 0) { FVector A, B; A[U] = B[U] = S.C[U][u]; A[V] = B[V] = S.C[V][v]; A[Ax] = S.C[Ax][From]; B[Ax] = S.C[Ax][c]; Line(A, B); From = -1; }
				}
			}
		}
		if (!M.P.Num()) { Mesh->ClearMeshSection(0); return; }
		Mesh->SetTranslucentSortPriority(1); Mesh->CreateMeshSection(0, M.P, M.T, M.N, M.UV, M.L, {}, {}, M.C, TArray<FProcMeshTangent>(), false); Mesh->SetMaterial(0, MCWorldTextureMaterial(TEXT("mob/beacon/beacon_beam"), true, true)); // any opaque white texel; colour and opacity come from the vertices
	}
}

void MCBlockFx::SetOutline(const FIntVector& At, uint32 State)
{
	if (GMCPlayer.bSpectator) // GameRenderer.shouldRenderBlockOutline: spectators only see it on blocks that open a menu
	{
		static const TCHAR* Menus[] = { TEXT("chest"), TEXT("barrel"), TEXT("shulker_box"), TEXT("furnace"), TEXT("smoker"), TEXT("hopper"), TEXT("dispenser"), TEXT("dropper"), TEXT("brewing_stand"), TEXT("crafting_table"), TEXT("crafter"), TEXT("lectern"), TEXT("beacon"), TEXT("enchanting_table"), TEXT("anvil"), TEXT("grindstone"), TEXT("stonecutter"), TEXT("loom"), TEXT("cartography_table"), TEXT("smithing_table"), TEXT("end_portal"), TEXT("end_gateway"), TEXT("nether_portal") };
		const FMCBlockState* S = GMCBlockRegistry.GetState(State); bool bMenu = false; for (const TCHAR* M : Menus) bMenu |= S && (S->Name == M || S->Name.EndsWith(FString(TEXT("_")) + M)); if (!bMenu) return;
	}
	GTarget = At; GTargetState = State; GTargetFrame = GFrameCounter; GTargetTime = FPlatformTime::Seconds();
}

uint8 MCBlockFx::Facts(uint32 S) { const FFacts& F = Data(); return F.Flags.IsValidIndex((int32)S) ? F.Flags[(int32)S] : 0; }
const FString& MCBlockFx::SoundName(int32 Id) { static const FString E; const FFacts& F = Data(); return F.Sounds.IsValidIndex(Id) ? F.Sounds[Id] : E; }
bool MCBlockFx::IsMovingPiston(uint32 S) { return S != 0 && Pieces().Get(S).Kind == Moving; }
bool MCBlockFx::AnyPistons() { return Movers.Num() > 0; }

bool MCBlockFx::BlockEvent(UMCConnection& C, int32 X, int32 Y, int32 Z, int32 B0, int32 B1) // PistonBaseBlock.triggerEvent on the client
{
	const FIntVector At(X, Y, Z); FLevel L{ C }; const FPieces& K = Pieces(); const uint32 S = L.Get(At); const FPiece P = K.Get(S);
	if (Gates.Contains(At)) { if (B0 == 1) Gates[At].Cooldown = 40; return true; }
	if (P.Kind != Piston && P.Kind != Sticky) return false;
	const bool bSticky = P.Kind == Sticky; const int32 Dir = P.Dir;
	if (B0 == 0) { if (MoveBlocks(L, At, Dir, true, bSticky)) L.Set(At, K.Base[bSticky][Dir][1]); }
	else if (B0 == 1 || B0 == 2)
	{
		const FIntVector Arm = At + StepOf(Dir); L.Finish(Arm);
		L.Start(At, K.MovingId[bSticky][Dir], K.Base[bSticky][FMath::Min(B1 & 7, 5)][0], Dir, false, true);
		if (bSticky)
		{
			const FIntVector Two = At + StepOf(Dir) * 2; const uint32 T = L.Get(Two); bool bPiece = false;
			if (const FMover* M = Movers.Find(Two); M && IsMovingPiston(T) && M->Dir == Dir && M->bExtending) { L.Finish(Two); bPiece = true; }
			if (!bPiece)
			{
				const EPiece Tk = K.Get(T).Kind;
				if (B0 != 1 || T == 0 || !L.Pushable(T, Two, Dir ^ 1, false, Dir) || ((Facts(T) & ReactionMask) != 0 && Tk != Piston && Tk != Sticky)) L.Set(Arm, 0);
				else MoveBlocks(L, At, Dir, false, true);
			}
		}
		else L.Set(Arm, 0);
	}
	return true;
}

void MCBlockFx::StateChanged(int32 X, int32 Y, int32 Z, uint32 S) { const FIntVector P(X, Y, Z); if (!IsMovingPiston(S)) { if (const FGhost* G = Ghosts.Find(P); !G || !S || G->State != S) Ghosts.Remove(P); Remove(P, S); } } // the server says the same block again a tick after it was set down

void MCBlockFx::AddTransient(int32 X, int32 Y, int32 Z, uint32 State) // ClientPacketListener.java:1105-1110
{
	// A falling block was set down: drawn by itself until the chunk mesh has it (LevelRenderer.removeTransientBlocksInSection), at most as long as such a mesh may take. For a whole second, as it was here,
	// it lay over the finished chunk without its shading and without a place among the rays: the flicker after every landing.
	const UMCConnection* C = MCSound_Connection(); UMCWorldManager* WM = C && C->GetWorld() ? C->GetWorld()->GetSubsystem<UMCWorldManager>() : nullptr; if (!WM || !State) return;
	Ghosts.Add({ X, Y, Z }, { MakeShared<FMCChunkMeshData>(FMC_BuildSingleBlock(State, X, Y, Z, *WM)), WM->IsDirty(KeyOf(X >> 4, Z >> 4)) ? 0 : 40, State });
}

void MCBlockFx::ChunkMeshed(int32 CX, int32 CZ, const TArray<FMCSpecialBlock>& Blocks)
{
	MCAmbientParticles::ChunkMeshed(CX, CZ, Blocks);
	const UMCConnection* GhostC = Ghosts.Num() ? MCSound_Connection() : nullptr; const UMCWorldManager* GhostW = GhostC && GhostC->GetWorld() ? GhostC->GetWorld()->GetSubsystem<UMCWorldManager>() : nullptr;
	if (!GhostW || !GhostW->IsDirty(KeyOf(CX, CZ))) for (auto& G : Ghosts) if ((G.Key.X >> 4) == CX && (G.Key.Z >> 4) == CZ && G.Value.Frames < 0) { G.Value.Frames = 2; G.Value.Until = FPlatformTime::Seconds() + 1.0; } // still dirty: this mesh is from before the block came
	TArray<FMCSpecialBlock> Mine; TSet<FIntVector> Now; for (const FMCSpecialBlock& B : Blocks) if (B.Kind == EMCSpecial::Beacon || B.Kind == EMCSpecial::Gateway) { Mine.Add(B); Now.Add({ B.X, B.Y, B.Z }); }
	if (const TArray<FMCSpecialBlock>* Old = Owners.Find(KeyOf(CX, CZ))) for (const FMCSpecialBlock& B : *Old) if (const FIntVector P(B.X, B.Y, B.Z); !Now.Contains(P)) { Beacons.Remove(P); Gates.Remove(P); }
	for (const FMCSpecialBlock& B : Mine) { if (B.Kind == EMCSpecial::Beacon) Beacons.FindOrAdd({ B.X, B.Y, B.Z }); else Gates.FindOrAdd({ B.X, B.Y, B.Z }); }
	if (Mine.Num()) Owners.Add(KeyOf(CX, CZ), MoveTemp(Mine)); else Owners.Remove(KeyOf(CX, CZ));
}

void MCBlockFx::ForgetChunk(int32 CX, int32 CZ)
{
	auto In = [&](const FIntVector& P) { return (P.X >> 4) == CX && (P.Z >> 4) == CZ; }; ChunkMeshed(CX, CZ, {});
	for (auto It = Movers.CreateIterator(); It; ++It) if (In(It.Key())) It.RemoveCurrent();
}

void MCBlockFx::Tick(UMCConnection& C, FMCPlayerPhysics& P, const FMCPhysWorld& W)
{
	FLevel L{ C }; TArray<FIntVector> Keys; Movers.GetKeys(Keys);
	for (const FIntVector& At : Keys)
	{
		FMover* M = Movers.Find(At); if (!M) continue; M->ProgressO = M->Progress; if (CVarPistonHold.GetValueOnGameThread() && M->Progress >= 0.5f) continue;
		if (M->ProgressO >= 1.0f)
		{
			if (M->DeathTicks < 5) { ++M->DeathTicks; continue; }
			const uint32 To = M->Moved; if (IsMovingPiston(L.Get(At))) L.Set(At, To); else Movers.Remove(At);
			continue;
		}
		const float New = M->Progress + 0.5f; PushPlayer(At, *M, New, P, W); M->Progress = FMath::Min(New, 1.0f);
	}
	for (auto It = Ghosts.CreateIterator(); It; ++It) if (++It.Value().Ticks > 60) It.RemoveCurrent();
	const int64 Time = FMCEnvironment::Get().GetGameTime(); for (auto& B : Beacons) TickBeacon(B.Key, B.Value, L, Time);
	for (auto& G : Gates) { if (!G.Value.bSeen) { G.Value.bSeen = true; const FNbtTag* N = MCSpecial::Data(G.Key); const FNbtTag* A = N ? N->Find(TEXT("Age")) : nullptr; if (A) G.Value.Age = A->L; } ++G.Value.Age; if (G.Value.Cooldown > 0) --G.Value.Cooldown; }
}

void MCBlockFx::PistonShapes(const FIntVector& At, TFunctionRef<void(const FMCVoxelShape&, const FVector&)> Out)
{
	const FMover* M = Movers.Find(At); if (!M) return; const FPieces& K = Pieces(); const FMCPhysicsData& D = FMCPhysicsData::Get(); const FPiece Mv = K.Get(M->Moved); const FVector O(At.X, At.Y, At.Z);
	if (!M->bExtending && M->bSource && (Mv.Kind == Piston || Mv.Kind == Sticky)) Out(D.Shape(D.State(K.Base[Mv.Kind == Sticky][Mv.Dir][1]).Collision), O);
	if (M->Progress < 1.0f && NoClip == M->MoveDir()) return;
	const uint32 S = M->bSource ? K.HeadId[0][M->Dir][(float)M->bExtending != (1.0f - M->Progress < 0.25f ? 1.0f : 0.0f)] : M->Moved; const FIntVector St = StepOf(M->Dir);
	Out(D.Shape(D.State(S).Collision), O + FVector(St.X, St.Y, St.Z) * M->Extended(M->Progress));
}

void MCBlockFx::Draw(UWorld* W, float Pt)
{
	static bool bDrawn[2] = { false, false }; const APlayerController* PC = W ? W->GetFirstPlayerController() : nullptr; if (!PC || !PC->PlayerCameraManager) return;
	const FVector Cam = PC->PlayerCameraManager->GetCameraLocation(); const FVector Org(FMath::FloorToDouble(Cam.X / 1600.0) * 1600.0, FMath::FloorToDouble(Cam.Y / 1600.0) * 1600.0, 0);
	{
		const bool bAny = Movers.Num() || Ghosts.Num(); if (bAny || bDrawn[0]) if (UProceduralMeshComponent* Mesh = Component(W, 0, Org))
		{
			FMCModelMesh Out[2]; UMCWorldManager* WM = W->GetSubsystem<UMCWorldManager>();
			auto Put = [&](const FMCChunkMeshData& D, const FVector& At)
			{
				const FVector B = FVector(At.X, At.Z, At.Y) * 100.0 - Org; auto Add = [&](FMCModelMesh& M, const TArray<FMCVertex>& Vs, const TArray<int32>& Ts) { const int32 V0 = M.P.Num(); for (const FMCVertex& V : Vs) { M.P.Add(FVector(V.Pos.X, V.Pos.Z, V.Pos.Y) * 6.25 + B); M.N.Add(FVector::UpVector); M.UV.Add(FVector2D(V.UV.X, 1.0 - V.UV.Y)); M.L.Add(FVector2D(V.BlockLight, V.SkyLight)); M.C.Add(V.Color); } for (int32 T : Ts) M.T.Add(T + V0); };
				Add(Out[0], D.SolidVerts, D.SolidTris); Add(Out[1], D.SemiVerts, D.SemiTris);
			};
			if (WM) for (auto& KV : Movers) // PistonHeadRenderer
			{
				FMover& M = KV.Value; const FIntVector At = KV.Key, From = At + StepOf(M.MoveDir() ^ 1), St = StepOf(M.Dir); const float Pr = FMath::Lerp(M.ProgressO, M.Progress, FMath::Min(Pt, 1.0f)); const FVector O(At.X, At.Y, At.Z), Mv = O + FVector(St.X, St.Y, St.Z) * M.Extended(Pr);
				auto Get = [&](uint32 S, const FIntVector& Lit) -> const FMCChunkMeshData& { TSharedPtr<FMCChunkMeshData>& D = M.Meshes.FindOrAdd(S); if (!D) D = MakeShared<FMCChunkMeshData>(FMC_BuildSingleBlock(S, Lit.X, Lit.Y, Lit.Z, *WM)); return *D; };
				const FPieces& K = Pieces(); const FPiece P = K.Get(M.Moved);
				if (P.Kind == Head) Put(Get(K.HeadId[P.bStickyHead][P.Dir][Pr <= 0.5f], From), Mv);
				else if (M.bSource && !M.bExtending) { Put(Get(K.HeadId[P.Kind == Sticky][P.Dir][Pr >= 0.5f], From), Mv); Put(Get(K.Base[P.Kind == Sticky][P.Dir][1], At), O); }
				else Put(Get(M.Moved, From), Mv);
			}
			// With ray tracing the block also has to be there for the rays, which get the new chunk some pictures later than the eye: without it the light fell through the block that had just landed, and it lay in the sun until they had it.
			// So there it stays among the moving things for a second more, a little smaller than the block of the chunk around it.
			const bool bGhostRays = MCLook_On() && MCGpuModels::On(); const double GhostNow = FPlatformTime::Seconds();
			if (bGhostRays && WM) for (auto& G : Ghosts) if (G.Value.State)
			{
				const FIntVector P = G.Key; FMCPose Ps; if (G.Value.Frames >= 0) { Ps.Translate(0.5, 0.5, 0.5); Ps.Scale(0.996, 0.996, 0.996); Ps.Translate(-0.5, -0.5, -0.5); }
				const FVector2D Lit(WM->GetBlockLight(P.X, P.Y + 1, P.Z) * 16, FMCEnvironment::Get().HasSkyLight() ? WM->GetSkyLight(P.X, P.Y + 1, P.Z) * 16 : 0);
				FMCItemMeshes GhostMesh; MCBlock_Emit(G.Value.State, Ps, Lit, GhostMesh, 255, true); const FVector GhostAt(P.X * 100.0, P.Z * 100.0, P.Y * 100.0); for (const auto& Gm : GhostMesh) if (Gm.Key == TEXT("mcblocks")) MCGpuModels::Mesh(Gm.Value, MCWorldTextureMaterial(TEXT("mcblocks"), false), GhostAt);
			}
			for (auto It = Ghosts.CreateIterator(); It; ++It) if (bGhostRays && It.Value().Frames >= 0 && It.Value().State && GhostNow < It.Value().Until) continue; else if (++It.Value().Shown, It.Value().Frames >= 0 && --It.Value().Frames < 0) { UE_LOG(LogMCNoise, Log, TEXT("LANDED (%d,%d,%d): drawn by itself for %d pictures"), It.Key().X, It.Key().Y, It.Key().Z, It.Value().Shown); It.RemoveCurrent(); }
			for (auto& G : Ghosts) if (G.Value.Mesh && !(bGhostRays && G.Value.State)) Put(*G.Value.Mesh, FVector(G.Key.X, G.Key.Y, G.Key.Z));
			for (int32 i = 0; i < 2; ++i) if (Out[i].P.Num()) { Mesh->CreateMeshSection(i, Out[i].P, Out[i].T, Out[i].N, Out[i].UV, Out[i].L, {}, {}, Out[i].C, TArray<FProcMeshTangent>(), false); Mesh->SetMaterial(i, MCTerrainMaterial(i ? 2 : 0)); } else Mesh->ClearMeshSection(i);
			bDrawn[0] = bAny;
		}
	}
	FBeamMesh Bm[4]; const FMCEnvironment& Env = FMCEnvironment::Get(); const double Time = (double)(((Env.GetGameTime() % 40) + 40) % 40) + Pt, Far = FMath::Max(2, Env.RenderDistance) * 1600.0;
	auto Near = [&](const FIntVector& P, double Dist) { return FVector::DistSquaredXY(FVector(P.X * 100.0 + 50, P.Z * 100.0 + 50, 0), Cam) < Dist * Dist; };
	for (const auto& KV : Beacons)
	{
		const FBeacon& B = KV.Value; const FIntVector P = KV.Key; if (!B.Levels || !B.Beam.Num() || !Near(P, Far)) continue; int32 Y = 0; const bool bScoping = GMCameraType == 0 && GMCHand.bUsing && FMCItemUse::Of(GMCHand.UseItemId).Use == FMCItemUse::Spyglass; // player.isScoping (Player.java:1922-1924), check as MCStructureBoxes.cpp:232
		const double Rs = bScoping ? 1.0 : FMath::Max(1.0, FVector::DistXY(FVector(P.X * 100.0 + 50, P.Z * 100.0 + 50, 0), Cam) / 9600.0); // beamRadiusScale (BeaconRenderer.java:49-51), threshold 96 blocks (:51)
		for (int32 i = 0; i < B.Beam.Num(); ++i) { Beam(Bm[0], Bm[1], FVector(P.X, P.Z, P.Y) * 100.0 - Org, 1.0, Time, Y, i == B.Beam.Num() - 1 ? 2048 : B.Beam[i].Height, B.Beam[i].Color, 0.2 * Rs, 0.25 * Rs); Y += B.Beam[i].Height; }
	}
	for (const auto& KV : Gates)
	{
		const FGate& G = KV.Value; const bool bSpawn = G.Age < 200; if ((!bSpawn && G.Cooldown <= 0) || !Near(KV.Key, 25600.0)) continue;
		// height = Mth.floor(scale * beamDistance); beamDistance = isSpawning ? level.getMaxY() = minY + height - 1, 255 in the End (TheEndGatewayRenderer.java:37, LevelHeightAccessor.java:11-13) : 50.0
		const double S = FMath::Sin((bSpawn ? FMath::Clamp((G.Age + Pt) / 200.0, 0.0, 1.0) : 1.0 - FMath::Clamp((G.Cooldown - Pt) / 40.0, 0.0, 1.0)) * UE_DOUBLE_PI); const int32 H = FMath::FloorToInt32(S * (bSpawn ? FMCEnvironment::Get().MinY() + FMCEnvironment::Get().Height() - 1.0 : 50.0)); const FColor C = GMCDye[bSpawn ? 2 : 10]; // tints: TEXTURE_TINT_COLORS[2] magenta, [10] purple (TheEndGatewayRenderer.java:20, CommonColors.java:22-39)
		if (H > 0) Beam(Bm[2], Bm[3], FVector(KV.Key.X, KV.Key.Z, KV.Key.Y) * 100.0 - Org, S, Time, -H, H * 2, 0xFF000000u | C.R << 16 | C.G << 8 | C.B, 0.15, 0.175);
	}
	bool bAny = false; for (const FBeamMesh& B : Bm) bAny |= B.M.P.Num() > 0;
	if (bAny || bDrawn[1]) for (int32 g = 0; g < 2; ++g) if (UProceduralMeshComponent* Mesh = Component(W, 1 + g, Org)) for (int32 i = 0; i < 2; ++i) // solid core, then the glow around it
	{
		FBeamMesh& B = Bm[i * 2 + g]; if (!B.M.P.Num()) { Mesh->ClearMeshSection(i); continue; }
		Mesh->CreateMeshSection(i, B.M.P, B.M.T, B.M.N, B.M.UV, B.M.L, B.Far, {}, B.M.C, TArray<FProcMeshTangent>(), false); Mesh->SetMaterial(i, MCWorldTextureMaterial(i ? TEXT("mob/end_portal/end_gateway_beam") : TEXT("mob/beacon/beacon_beam"), g == 1, true));
	}
	bDrawn[1] = bAny; DrawOutline(W, PC, Org); MCEntityHitboxes_Draw(W, Pt); MCDebugRenderers_Draw(W, Pt); MCGameTestMarkers_Draw(W); // Q209: entity hit boxes last
	if (Pieces().Of.Num()) for (int32 g = 0; g < 2; ++g) if (UMaterialInstanceDynamic* M = Cast<UMaterialInstanceDynamic>(PortalMaterial(g == 1))) M->SetScalarParameterValue(TEXT("GameTime"), (float)(((Env.GetGameTime() % 24000) + Pt) / 24000.0)); // GameTime uniform = ((gameTime % 24000) + partial) / 24000 (GlobalSettingsUniform.java:34)
}

static const float MCEndPortalMatrix[16][3] = { // COLOR_MATRIX of rendertype_end_portal;
	{ 0.022087f, 0.098399f, 0.110818f }, { 0.011892f, 0.095924f, 0.089485f }, { 0.027636f, 0.101689f, 0.100326f }, { 0.046564f, 0.109883f, 0.114838f },
	{ 0.064901f, 0.117696f, 0.097189f }, { 0.063761f, 0.086895f, 0.123646f }, { 0.084817f, 0.111994f, 0.166380f }, { 0.097489f, 0.154120f, 0.091064f },
	{ 0.106152f, 0.131144f, 0.195191f }, { 0.097721f, 0.110188f, 0.187229f }, { 0.133516f, 0.138278f, 0.148582f }, { 0.070006f, 0.243332f, 0.235792f },
	{ 0.196766f, 0.142899f, 0.214696f }, { 0.047281f, 0.315338f, 0.321970f }, { 0.204675f, 0.390010f, 0.302066f }, { 0.080955f, 0.314821f, 0.661491f } };

// rendertype_end_portal.vsh/.fsh. Uv = place on the screen, 0..1 from the bottom left (projection_from_position), so the picture lies behind the block like behind a window. Leaves the colour as in the picture file in C.
// Row vectors: uv * mat2(scale) * mat2_rotate_z(a) = scale * (x cos a - y sin a, x sin a + y cos a); then the scroll; then * 0.5 + 0.25. Layer i + 1 has COLORS[i], and the sky has COLORS[0] as well.
static FString MCPortalHlsl(int32 Layers)
{
	FString K = TEXT("const float3 K[16] = {"); for (int32 i = 0; i < 16; ++i) K += FString::Printf(TEXT("%s float3(%.6ff, %.6ff, %.6ff)"), i ? TEXT(",") : TEXT(""), MCEndPortalMatrix[i][0], MCEndPortalMatrix[i][1], MCEndPortalMatrix[i][2]);
	return K + FString::Printf(TEXT(" };\n"
		"uint W, H; SkyTex.GetDimensions(W, H); float2 V = Uv, T = frac(V); T.y = 1.0 - T.y;\n" // our pictures have the bottom row first
		"float4 C = float4(SkyTex.Load(int3(min(int2(T * float2(W, H)), int2(W, H) - 1), 0)).rgb * K[0], 1.0); PortalTex.GetDimensions(W, H);\n"
		"[loop] for (int i = 0; i < %d; i++) { float L = float(i + 1), Sc = (4.5 - L / 4.0) * 2.0, S, Co; sincos(radians((L * L * 4321.0 + L * 9.0) * 2.0), S, Co);\n"
		" T = Sc * float2(V.x * Co - V.y * S, V.x * S + V.y * Co) + float2(17.0 / L, (2.0 + L / 1.5) * (GameTime * 1.5)); T = frac(T * 0.5 + 0.25); T.y = 1.0 - T.y;\n"
		" C.rgb += PortalTex.Load(int3(min(int2(T * float2(W, H)), int2(W, H) - 1), 0)).rgb * K[i]; }\n"), Layers);
}

static UMaterialInterface* MCPortalMake(int32 Kind) // 0 portal, 1 gateway, 2 on the screen
{
	static UMaterialInterface* Mats[3] = {}; UMaterialInterface*& R = Mats[Kind]; if (R) return R;
	UTexture2D* Sky = MCWorldTexture(TEXT("mob/environment/end_sky")); UTexture2D* Portal = MCWorldTexture(TEXT("mob/end_portal/end_portal")); if (!Sky || !Portal) return nullptr;
	const TCHAR* Names[3] = { TEXT("MC_EndPortal"), TEXT("MC_EndGateway"), TEXT("MC_EndPortalGui") }; const bool bGui = Kind == 2;
#if WITH_EDITOR
	UMaterial* M = NewObject<UMaterial>(GetTransientPackage(), FName(Names[Kind])); M->MaterialDomain = bGui ? MD_UI : MD_Surface; M->SetShadingModel(MSM_Unlit); M->BlendMode = BLEND_Opaque; M->TwoSided = false;
	auto Reg = [M](UMaterialExpression* E) { M->GetEditorOnlyData()->ExpressionCollection.AddExpression(E); };
	auto* C = NewObject<UMaterialExpressionCustom>(M); Reg(C); C->OutputType = CMOT_Float3; C->Inputs.Reset(); auto In = [C](const TCHAR* N, UMaterialExpression* E, int32 O = 0) { FCustomInput I; I.InputName = N; I.Input.Expression = E; I.Input.OutputIndex = O; C->Inputs.Add(I); };
	auto Tex = [&](UTexture2D* T, const TCHAR* Slot) { auto* E = NewObject<UMaterialExpressionTextureObjectParameter>(M); E->ParameterName = Slot; E->Texture = T; E->SamplerType = SAMPLERTYPE_LinearColor; Reg(E); return E; };
	const FString Body = MCPortalHlsl(Kind == 1 ? 16 : 15); // PORTAL_LAYERS (RenderPipelines.java:972)
	if (bGui) C->Code = TEXT("float2 Uv = float2(Scr.x, 1.0 - Scr.y);\n") + Body + TEXT("float3 G = saturate(C.rgb); return lerp(G / 12.92, pow((G + 0.055) / 1.055, 2.4), step(0.04045, G));"); // Slate turns linear colours into the screen's
	else C->Code = TEXT("float2 Uv = float2(Scr.x, 1.0 - Scr.y);\n") + Body + TEXT("#if PIXELSHADER\n[branch] if (Deep > 0.5) { /* ULTRA: a sky with depth under the frame, seen as through a window: stars of whole pixels in six sheets, the farther the slower, and a slow green and blue haze */\n const float3 Wb = DFFmodDemote(ResolvedView.WorldCameraOrigin, 409600.0) * 0.01 + Rel * 0.01, Dn = normalize(Rel); const float2 Vd = Dn.xy / max(abs(Dn.z), 0.12); const float Tm = GameTime * 1200.0; float3 Ad = 0; float Fd = 1.0;\n [loop] for (int k = 0; k < 6; ++k) { const float Dp = 0.35 * pow(1.75, k), Px = 16.0 / (1.0 + 0.55 * k); const float2 X = Wb.xy + Vd * Dp + float2(0.012, 0.007) * Tm * (k + 1) * 0.35, Cl = floor(X * Px); const float Hh = frac(sin(dot(Cl + k * 17.0, float2(12.9898, 78.233))) * 43758.5453); if (Hh > 0.965) { const float Tw = 0.55 + 0.45 * sin(Tm * (0.6 + 2.0 * frac(Hh * 91.7)) + Hh * 700.0); Ad += lerp(float3(0.30, 0.95, 0.78), float3(0.62, 0.55, 1.0), frac(Hh * 313.0)) * (Hh - 0.955) * 26.0 * Tw * Fd; } Fd *= 0.80; }\n const float2 Nb = Wb.xy * 0.55 + Vd * 1.6; const float Hz = 0.5 + 0.25 * sin(Nb.x * 1.3 + Tm * 0.11 + sin(Nb.y * 1.7 - Tm * 0.07) * 1.4) + 0.25 * sin(Nb.y * 1.9 - Tm * 0.09 + sin(Nb.x * 1.1) * 1.8); C.rgb = C.rgb * 0.60 + Ad + lerp(float3(0.004, 0.035, 0.050), float3(0.030, 0.150, 0.125), Hz * Hz) * 1.3; }\n#endif\n") + TEXT("float3 D = float3(Rel.x, Rel.z, Rel.y) * 0.01;\n") + MCENV_HLSL_FOG + TEXT("return pow(max(C.rgb, 0.0), 2.2);");
	UMaterialExpression* Sc = nullptr; if (bGui) Sc = NewObject<UMaterialExpressionTextureCoordinate>(M); else Sc = NewObject<UMaterialExpressionScreenPosition>(M); Reg(Sc); In(TEXT("Scr"), Sc); // ViewportUV
	In(TEXT("SkyTex"), Tex(Sky, TEXT("EndSky"))); In(TEXT("PortalTex"), Tex(Portal, TEXT("EndStars")));
	auto* Tm = NewObject<UMaterialExpressionScalarParameter>(M); Tm->ParameterName = TEXT("GameTime"); Reg(Tm); In(TEXT("GameTime"), Tm); auto* Dq = NewObject<UMaterialExpressionScalarParameter>(M); Dq->ParameterName = TEXT("Deep"); Reg(Dq); In(TEXT("Deep"), Dq);
	if (!bGui) { In(TEXT("EnvTex"), Tex(MCEnvTexture(), TEXT("EnvTex"))); auto* WP = NewObject<UMaterialExpressionWorldPosition>(M); WP->WorldPositionShaderOffset = WPT_CameraRelative; Reg(WP); In(TEXT("Rel"), WP); }
	if (FExpressionInput* I = M->GetExpressionInputForProperty(MP_EmissiveColor)) { I->Expression = C; I->OutputIndex = 0; }
	M->PreEditChange(nullptr); FPropertyChangedEvent Ev(nullptr); M->PostEditChangeProperty(Ev); M->AddToRoot(); MCMat::Keep(M, Names[Kind]);
#else
	UMaterial* M = MCMat::Baked(Names[Kind]);
#endif
	if (UMaterialInstanceDynamic* I = MCMat::Use(M)) { I->SetTextureParameterValue(TEXT("EndSky"), Sky); I->SetTextureParameterValue(TEXT("EndStars"), Portal); I->AddToRoot(); R = I; } return R;
}

UMaterialInterface* MCBlockFx::PortalMaterial(bool bGateway) { UMaterialInterface* M = MCPortalMake(bGateway ? 1 : 0); if (auto* D = Cast<UMaterialInstanceDynamic>(M)) { static float Was[2] = { -1.0f, -1.0f }; const float Is = MCUltra_On() && MCLook_On() ? 1.0f : 0.0f; if (Was[bGateway] != Is) { Was[bGateway] = Is; D->SetScalarParameterValue(TEXT("Deep"), Is); } } return M; }
UMaterialInterface* MCBlockFx::GuiPortalMaterial() { return MCPortalMake(2); }

void MCBlockFx::MCGui_EndPortal(FMCGuiList& L, double W, double H) // fill(END_PORTAL, end sky + end portal, 0, 0, width, height) (WinScreen.java:288-293, LevelLoadingScreen.java:155-160)
{
	const FMCEnvironment& Env = FMCEnvironment::Get(); const int64 GT = Env.GetGameTime();
	const double Time = GT > 0 ? ((double)(GT % 24000) + (double)Env.PartialTick) / 24000.0 : FMath::Fmod(FPlatformTime::Seconds(), 1200.0) / 1200.0;
	if (UMaterialInstanceDynamic* M = Cast<UMaterialInstanceDynamic>(GuiPortalMaterial())) M->SetScalarParameterValue(TEXT("GameTime"), (float)Time); else L.Fill(0, 0, W, H, -16777216);
	L.Texture(TEXT("#end_portal"), 0, 0, 0, 0, W, H, W, H);
}
