#include "Entity/MCModShapes.h"
#include "Entity/MCGpuModels.h"
#include "Entity/MCModelDraw.h"
#include "GameFramework/Actor.h"
#include "MCUnreal.h"
#include "ProceduralMeshComponent.h"

namespace
{
enum EKind : uint8 { WholeCreature, Block, Added, Free }; enum EFlag { Clear = 1, Glows = 2, Plain = 4, BothSides = 8 }; constexpr int32 CornerBytes = 32; constexpr int64 FreeMark = 1ll << 11; // no block lies that high: the bit tells the free one apart
struct FCorner { FVector3f P, N; FVector2f Uv; FColor C; uint8 Hurt, Lamp, Sky; };
struct FGroup { int32 Pic, Flags; TArray<FCorner> V; };
struct FShape { TArray<FGroup> Now, Was; double Came = 0, Took = 0; float Shadow = 0; bool bSame = false; TWeakObjectPtr<UProceduralMeshComponent> Comp; int32 Sections = 0; };
TMap<int32, FShape> Creatures, Extras; TMap<int64, FShape> Blocks; int64 FreeAt = 0; // among the blocks lies at most one that belongs to no block: what mods draw freely, around the block of the eye
 struct FPicture { int32 W = 0, H = 0, Turn = 0; }; TMap<int32, FPicture> Pictures; int32 Turns = 0; TWeakObjectPtr<AActor> Home;

struct FBytes // numbers with the large end first
{
	const uint8* P; const uint8* End; bool Has(int64 N) const { return End - P >= N; }
	uint32 I() { const uint32 V = (uint32)P[0] << 24 | (uint32)P[1] << 16 | (uint32)P[2] << 8 | P[3]; P += 4; return V; } int64 L() { const uint64 H = I(); return (int64)(H << 32 | I()); } float F() { const uint32 V = I(); float R; FMemory::Memcpy(&R, &V, 4); return FMath::IsFinite(R) ? R : 0; }
};
struct FMote { int32 Pic; bool bClear; FVector3f P[4]; FVector2f Uv[4]; FColor C; uint8 Lamp, Sky; FVector Mid; }; TMap<int32, FMote> Motes; TMap<int32, FVector> MotesWere; FVector MotesAt = FVector::ZeroVector; double MotesCame = 0, MotesTook = 0; TWeakObjectPtr<UProceduralMeshComponent> MotesComp; int32 MotesSections = 0; // P: around MotesAt; Mid: in the world
FString PictureName(int32 N, int32 Turn) { return FString::Printf(TEXT("mods/%d_%d"), N, Turn); }

void Emit(const FShape& S, FMCItemMeshes& Out)
{
	const double T = S.bSame && S.Took > 0 ? FMath::Clamp((FPlatformTime::Seconds() - S.Came) / S.Took, 0.0, 1.0) : 1; const float A = (float)T;
	for (int32 G = 0; G < S.Now.Num(); ++G)
	{
		const FGroup& Of = S.Now[G]; const FPicture* Pic = Pictures.Find(Of.Pic); if (!Pic || !Of.V.Num()) continue; const bool bGlow = (Of.Flags & Glows) != 0, bClear = (Of.Flags & Clear) != 0, bMoves = A < 1; FMCModelMesh& M = Out.FindOrAdd(PictureName(Of.Pic, Pic->Turn) + (bGlow ? TEXT("|g") : bClear ? TEXT("|a") : TEXT(""))); const int32 First = M.P.Num(), N = Of.V.Num();
		M.P.Reserve(First + N); M.N.Reserve(First + N); M.UV.Reserve(First + N); M.C.Reserve(First + N); M.L.Reserve(First + N); M.T.Reserve(M.T.Num() + N / 4 * 6);
		for (int32 I = 0; I < N; ++I)
		{
			const FCorner& C = Of.V[I]; FVector3f P = C.P, Nn = C.N; if (bMoves) { const FCorner& W = S.Was[G].V[I]; P = FMath::Lerp(W.P, C.P, A); Nn = FMath::Lerp(W.N, C.N, A).GetSafeNormal(); }
			constexpr float Lift = 0.003f; if (bClear) P += Nn * Lift; // eyes and the like lie exactly on the skin below them
			const FVector Up(Nn.X, Nn.Y, Nn.Z); const double Li = bGlow || Of.Flags & Plain ? 1.0 : FMath::Min(1.0, (FMath::Max(0.0, GMCModelLight[0] | Up) + FMath::Max(0.0, GMCModelLight[1] | Up)) * 0.6 + 0.4); constexpr uint8 Red = 179; // what a hurt creature wears
			M.P.Add(FVector(P.X, P.Z, P.Y) * 100.0); M.N.Add(FVector(Nn.X, Nn.Z, Nn.Y)); M.UV.Add(FVector2D(C.Uv.X, 1.0 - C.Uv.Y)); M.L.Add(FVector2D(C.Lamp, C.Sky)); M.C.Add(FColor((uint8)(C.C.R * Li + 0.5), (uint8)(C.C.G * Li + 0.5), (uint8)(C.C.B * Li + 0.5), bClear || bGlow ? C.C.A : C.Hurt ? Red : 255));
		}
		const bool bBoth = bClear && !bGlow && Of.Flags & BothSides; for (int32 B = First; B + 3 < First + N; B += 4) { M.T.Append({ B, B + 1, B + 2, B, B + 2, B + 3 }); if (bBoth) M.T.Append({ B, B + 2, B + 1, B, B + 3, B + 2 }); } // clear things have one side with us, solid ones two
	}
}
void Read(FShape& S, FBytes& B)
{
	S.Shadow = B.F(); const int32 Many = (int32)B.I(); TArray<FGroup> New; for (int32 G = 0; G < Many && B.Has(12); ++G)
	{
		FGroup Of; Of.Pic = (int32)B.I(); Of.Flags = (int32)B.I(); const int32 N = (int32)B.I(); if (N < 0 || !B.Has((int64)N * CornerBytes)) return; Of.V.SetNumUninitialized(N);
		for (FCorner& C : Of.V) { C.P.X = B.F(); C.P.Y = B.F(); C.P.Z = B.F(); C.Uv.X = B.F(); C.Uv.Y = B.F(); C.C = FColor(B.I()); const uint8* Q = B.P; C.N = FVector3f((int8)Q[0], (int8)Q[1], (int8)Q[2]) / 127.f; C.Hurt = Q[3]; C.Lamp = Q[4]; C.Sky = Q[5]; B.P += 8; } New.Add(MoveTemp(Of));
	}
	const double T = FPlatformTime::Seconds(); constexpr double Longest = 0.2; S.Took = T - S.Came; S.Came = T; S.bSame = S.Took < Longest && New.Num() == S.Now.Num(); for (int32 G = 0; S.bSame && G < New.Num(); ++G) S.bSame = New[G].Pic == S.Now[G].Pic && New[G].Flags == S.Now[G].Flags && New[G].V.Num() == S.Now[G].V.Num(); S.Was = MoveTemp(S.Now); S.Now = MoveTemp(New);
}
void Drop(FShape& S) { if (UProceduralMeshComponent* C = S.Comp.Get()) C->DestroyComponent(); }
FVector PlaceOf(int64 Key) { const int32 X = (int32)(Key >> 38), Y = (int32)(Key << 52 >> 52), Z = (int32)(Key << 26 >> 38); return FVector(X, Z, Y) * 100; }
}

void MCModShapes::Hear(uint8 What, const TArray<uint8>& Word)
{
	FBytes B{ Word.GetData(), Word.GetData() + Word.Num() };
	if (What == 'X')
	{
		if (!B.Has(12)) return; const int32 Id = (int32)B.I(), W = (int32)B.I(), H = (int32)B.I(); if (W <= 0 || H <= 0 || W > 8192 || H > 8192 || !B.Has((int64)W * H * 4)) return; TArray<FColor> Px; Px.SetNumUninitialized(W * H); for (FColor& C : Px) { C = FColor(B.P[0], B.P[1], B.P[2], B.P[3]); B.P += 4; } FPicture& Pic = Pictures.FindOrAdd(Id); if (Pic.W != W || Pic.H != H) Pic = { W, H, ++Turns }; MCWorldTexture_Set(PictureName(Id, Pic.Turn), W, H, Px); return;
	}
	if (What == 'p')
	{
		if (!B.Has(28)) return; const auto D = [&B] { const int64 V = B.L(); double R; FMemory::Memcpy(&R, &V, 8); return R; }; FVector At; At.X = D(); At.Y = D(); At.Z = D(); if (At.ContainsNaN()) return; MotesWere.Reset(); for (const auto& M : Motes) MotesWere.Add(M.Key, M.Value.Mid); Motes.Reset(); MotesAt = At; const int32 N = (int32)B.I(); constexpr int32 Bytes = 95;
		for (int32 I = 0; I < N && B.Has(Bytes); ++I) { const int32 Id = (int32)B.I(); FMote M; M.Pic = (int32)B.I(); M.bClear = *B.P++ != 0; FVector3f Sum(0); for (int32 K = 0; K < 4; ++K) { M.P[K].X = B.F(); M.P[K].Y = B.F(); M.P[K].Z = B.F(); M.Uv[K].X = B.F(); M.Uv[K].Y = B.F(); Sum += M.P[K]; } M.C = FColor(B.I()); M.Lamp = *B.P++; M.Sky = *B.P++; M.Mid = At + FVector(Sum / 4); Motes.Add(Id, M); }
		const double T = FPlatformTime::Seconds(); MotesTook = FMath::Clamp(T - MotesCame, 0.0, 0.1); MotesCame = T; return;
	}
	if (!B.Has(9)) return; const uint8 Kind = *B.P++; const int64 Who = B.L();
	if (What == 'v') { if (Kind == Block) { if (FShape* S = Blocks.Find(Who)) Drop(*S); Blocks.Remove(Who); } else { Creatures.Remove((int32)Who); Extras.Remove((int32)Who); } return; }
	if (!B.Has(8)) return; if (Kind == Free) { const int64 Key = Who ^ FreeMark; if (Key != FreeAt) { FShape Old; if (Blocks.RemoveAndCopyValue(FreeAt, Old)) { Old.Now.Reset(); Old.Was.Reset(); Blocks.Add(Key, MoveTemp(Old)); } FreeAt = Key; } }
	Read(Kind == Free ? Blocks.FindOrAdd(Who ^ FreeMark) : Kind == Block ? Blocks.FindOrAdd(Who) : Kind == Added ? Extras.FindOrAdd((int32)Who) : Creatures.FindOrAdd((int32)Who), B); static bool bTold = false; if (!bTold) { bTold = true; UE_LOG(LogMCUnreal, Log, TEXT("SHAPES: the first thing that a mod draws by itself")); }
}
void MCModShapes::Forget(bool bPictures) { if (bPictures) Pictures.Reset(); for (auto& S : Blocks) Drop(S.Value); Creatures.Reset(); Extras.Reset(); Blocks.Reset(); Motes.Reset(); MotesWere.Reset(); FreeAt = 0; }
bool MCModShapes::Whole(int32 Eid) { return Creatures.Num() && Creatures.Contains(Eid); }
bool MCModShapes::More(int32 Eid) { return Extras.Num() && Extras.Contains(Eid); }
float MCModShapes::Emit(int32 Eid, bool bWhole, FMCItemMeshes& Out) { const FShape* S = (bWhole ? Creatures : Extras).Find(Eid); if (!S) return 0; ::Emit(*S, Out); return S->Shadow; }
void MCModShapes::DrawBlocks(UWorld* World)
{
	if ((!Blocks.Num() && !Motes.Num() && !MotesSections) || !World) return; if (!Home.IsValid()) { AActor* A = World->SpawnActor<AActor>(); if (!A) return; USceneComponent* Root = NewObject<USceneComponent>(A); A->SetRootComponent(Root); Root->RegisterComponent(); Home = A; }
	for (auto& S : Blocks)
	{
		FMCItemMeshes M; ::Emit(S.Value, M); UProceduralMeshComponent* C = S.Value.Comp.Get(); const FVector At = PlaceOf(S.Key == FreeAt && FreeAt ? S.Key ^ FreeMark : S.Key); if (!C) { C = NewObject<UProceduralMeshComponent>(Home.Get()); C->SetupAttachment(Home->GetRootComponent()); C->SetCastShadow(false); C->SetCollisionEnabled(ECollisionEnabled::NoCollision); C->RegisterComponent(); S.Value.Comp = C; } if (C->GetComponentLocation() != At) C->SetWorldLocation(At);
		constexpr uint64 BlockKeys = 1ull << 62; MCGpuModels::Who(BlockKeys | ((uint64)S.Key * 0x9E3779B97F4A7C15ull >> 3)); S.Value.Sections = MCItemModels::Upload(C, M, S.Value.Sections, 0, MCGpuModels::On() ? &At : nullptr);
	}
	MCGpuModels::Who(0); if (!Motes.Num() && !MotesSections) return; UProceduralMeshComponent* C = MotesComp.Get(); if (!C) { C = NewObject<UProceduralMeshComponent>(Home.Get()); C->SetupAttachment(Home->GetRootComponent()); C->SetCastShadow(false); C->SetCollisionEnabled(ECollisionEnabled::NoCollision); C->RegisterComponent(); MotesComp = C; MotesSections = 0; }
	const FVector At = FVector(MotesAt.X, MotesAt.Z, MotesAt.Y) * 100; C->SetWorldLocation(At); FMCItemMeshes All; const double T = MotesTook > 0 ? FMath::Clamp((FPlatformTime::Seconds() - MotesCame) / MotesTook, 0.0, 1.0) : 1; for (const auto& Of : Motes)
	{
		const FMote& Q = Of.Value; const FPicture* Pic = Pictures.Find(Q.Pic); if (!Pic) continue; const FVector* Was = MotesWere.Find(Of.Key); constexpr double Jump = 4; const FVector Back = Was && FVector::DistSquared(*Was, Q.Mid) < Jump ? (*Was - Q.Mid) * (1 - T) : FVector::ZeroVector; FMCModelMesh& M = All.FindOrAdd(PictureName(Q.Pic, Pic->Turn) + (Q.bClear ? TEXT("|a") : TEXT(""))); const int32 B = M.P.Num(); const FVector3f N = ((Q.P[1] - Q.P[0]) ^ (Q.P[2] - Q.P[0])).GetSafeNormal();
		for (int32 K = 0; K < 4; ++K) { const FVector P = FVector(Q.P[K]) + Back; M.P.Add(FVector(P.X, P.Z, P.Y) * 100); M.N.Add(FVector(N.X, N.Z, N.Y)); M.UV.Add(FVector2D(Q.Uv[K].X, 1.0 - Q.Uv[K].Y)); M.L.Add(FVector2D(Q.Lamp, Q.Sky)); M.C.Add(FColor(Q.C.R, Q.C.G, Q.C.B, Q.bClear ? Q.C.A : 255)); } M.T.Append({ B, B + 1, B + 2, B, B + 2, B + 3 }); if (Q.bClear) M.T.Append({ B, B + 2, B + 1, B, B + 3, B + 2 });
	}
	MotesSections = MCItemModels::Upload(C, All, MotesSections, 0, MCGpuModels::On() ? &At : nullptr);
}
