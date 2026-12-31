#include "Render/MCChunkActor.h"
#include "Camera/PlayerCameraManager.h"
#include "Engine/World.h"
#include "Entity/MCModelDraw.h"
#include "GameFramework/PlayerController.h"
#include "Player/MCOptions.h"
#include "ProceduralMeshComponent.h"
#include "Render/MCHidden.h"
#include "Render/MCLook.h"
#include "Render/MCSectionGraph.h"
#include "Render/MCWorldMaterial.h"
#include "World/MCBlockFx.h"
#include "World/MCModels.h"
#include "World/MCWorldManager.h"

static TSet<TWeakObjectPtr<AMCChunkActor>> WithSpecials; // the walk over all chunks took a part of every picture
static const UMCWorldManager* Land(const AActor* A) { const UWorld* W = A->GetWorld(); return W ? W->GetSubsystem<UMCWorldManager>() : nullptr; }

AMCChunkActor::AMCChunkActor() { PrimaryActorTick.bCanEverTick = false; SetActorEnableCollision(false); RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Corner")); }
FIntPoint AMCChunkActor::Chunk() const { const FVector P = GetActorLocation(); return FIntPoint(FMath::RoundToInt32(P.X / 1600), FMath::RoundToInt32(P.Y / 1600)); }
UProceduralMeshComponent* AMCChunkActor::Need(TObjectPtr<UProceduralMeshComponent>& Mesh) { if (!Mesh) { Mesh = NewObject<UProceduralMeshComponent>(this); Mesh->SetupAttachment(RootComponent); Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision); Mesh->TranslucencySortPriority = -3; Mesh->RegisterComponent(); } return Mesh; }

// ---- special blocks ----

void AMCChunkActor::Take(const TArray<FMCSpecialBlock>& Now)
{
	if (Now.Num() || Specials.Num()) WithSpecials.Add(this); Specials = Now; bAnew = true; bGlobal = bAlways = false; for (const FMCSpecialBlock& S : Now) { bAlways |= S.Kind == EMCSpecial::TestInstance; bGlobal |= bAlways || S.Kind == EMCSpecial::Structure; } const FIntPoint At = Chunk(); MCBlockFx::ChunkMeshed(At.X, At.Y, Specials);
}
bool AMCChunkActor::Hidden() // every one of them stands behind solid blocks
{
	if (bAnew) // new ones: a box for each group within four blocks. They are built in this picture and count as seen
	{
		Boxes.Reset(); bBoxes = true; TMap<FIntVector, FBox> Groups; for (const FMCSpecialBlock& S : Specials)
		{
			double Low = 0, High = 1; switch (S.Kind) { case EMCSpecial::Skull: case EMCSpecial::Pot: case EMCSpecial::Bell: break; case EMCSpecial::Chest: High = 1.6; break; /* its open lid */ case EMCSpecial::Banner: Low = -1; High = 2; break; case EMCSpecial::EnchantTable: High = 1.5; break; case EMCSpecial::Lectern: High = 1.4; break; case EMCSpecial::Sign: High = 1.1; break; default: bBoxes = false; } if (!bBoxes) break; // others have beams, flames, creatures in them or shapes of a pack
			Groups.FindOrAdd(FIntVector(S.X >> 2, S.Y >> 2, S.Z >> 2), FBox(ForceInit)) += FBox(FVector(S.X - 0.1, S.Y + Low, S.Z - 0.1), FVector(S.X + 1.1, S.Y + High, S.Z + 1.1));
		}
		if (bBoxes) Groups.GenerateValueArray(Boxes); return false;
	}
	if (!bBoxes || !Boxes.Num() || Own.Stage >= 0 || Others.Num()) return false; bool bAll = true; for (int32 I = 0; I < Boxes.Num(); ++I) bAll &= MCHidden::Is(1ull << 63 | (uint64)GetUniqueID() << 24 | (uint32)I, Boxes[I].Min, Boxes[I].Max); return bAll; // all are asked, so that the answer is there when the first comes into sight
}
void AMCChunkActor::Draw(float Partial, const FVector& Eye, const FVector& Ahead)
{
	if (!Specials.Num() && !Sections) return; const UMCWorldManager* World = Land(this); if (!World) return; const FVector To = GetActorLocation() + FVector(800, 800, Eye.Z) - Eye; const double Far = To.Size2D(), Fade = GMCOptions.Get(TEXT("chunkSectionFadeInTime")); const bool bBehind = Far > 2400 && (To | Ahead) < 0;
	bool bShow = bAlways || Far < (bGlobal ? 10800 : 7600); if (bShow && !bGlobal) bShow = (Since < 0 || FPlatformTime::Seconds() - Since >= Fade * 0.3) && (bBehind || !Hidden()); // not before their chunk is a third there
	Need(SpecialMesh); for (UProceduralMeshComponent* M : { SpecialMesh.Get(), SpecialMoving.Get() }) if (M && M->GetVisibleFlag() != bShow) M->SetVisibility(bShow); if (!bShow || (bBehind && !bGlobal && !bAnew)) return;
	const APlayerController* P = GetWorld()->GetFirstPlayerController(); const FIntPoint At = Chunk(); MCSpecial::Draw(SpecialMesh, [this] { return Need(SpecialMoving); }, Specials, At.X, At.Y, *World, Partial, bAnew, Sections, MovingSections, FVector(Eye.X, Eye.Z, Eye.Y) / 100, P && !MCLook_On() ? &MCView_CullFrustum(P) : nullptr);
}
void AMCChunkActor::DrawAllSpecials(UWorld* World, float Partial)
{
	const APlayerController* P = World ? World->GetFirstPlayerController() : nullptr; const APlayerCameraManager* View = P ? P->PlayerCameraManager.Get() : nullptr; if (!View) return; const FVector Eye = View->GetCameraLocation(), Ahead = View->GetCameraRotation().Vector();
	for (auto It = WithSpecials.CreateIterator(); It; ++It) if (AMCChunkActor* A = It->Get(); A && A->GetWorld() == World) A->Draw(Partial, Eye, Ahead); else It.RemoveCurrent();
}

// ---- cracks ----

int32 AMCChunkActor::CrackAt(int32 X, int32 Y, int32 Z) const { auto On = [=](const FMCRemoteCrack& C) { return C.X == X && C.Y == Y && C.Z == Z ? FMath::Min(C.Stage, 9) : -1; }; int32 Most = On(Own); if (Most < 0) for (const FMCRemoteCrack& C : Others) Most = FMath::Max(Most, On(C)); return Most; }
void AMCChunkActor::SetDestroyOverlay(bool bShow, int32 X, int32 Y, int32 Z, int32 Stage)
{
	const UMCWorldManager* World = Land(this); if (!World || (!bShow && Own.Stage < 0)) return; const FMCRemoteCrack New = bShow ? FMCRemoteCrack{ X, Y, Z, FMath::Clamp(Stage, 0, 9) } : FMCRemoteCrack{ 0, 0, 0, -1 }; const int32 State = bShow ? (int32)World->GetStateId(X, Y, Z) : -1; if (New == Own && State == OwnState) return; Own = New; OwnState = State; ShowCracks();
}
void AMCChunkActor::SetRemoteCracks(const TArray<FMCRemoteCrack>& Cracks) { if (Others != Cracks) { Others = Cracks; ShowCracks(); } }
void AMCChunkActor::ShowCracks()
{
	const UMCWorldManager* World = Land(this); if (!World) return; const FMCModelStore& Models = FMCModelStore::Get(); FMCModelMesh M; TArray<const FMCModelPart*, TInlineAllocator<8>> Parts; const auto Add = [&](const FMCRemoteCrack& C) // the shape of the block once more, half a centimetre in front of it
	{
		const uint32 Id = World->GetStateId(C.X, C.Y, C.Z); const FMCStateModel* Shape = Models.Model(Id); if (C.Stage < 0 || !Shape) return; const FMCRenderState S = Models.State(Id); Parts.Reset(); Models.Collect(*Shape, S, C.X, C.Y, C.Z, Parts); const FVector3f Moved = FMCModelStore::Offset(S, C.X, C.Z) + FVector3f(C.X & 15, C.Y, C.Z & 15); const int32 First = M.P.Num();
		for (const FMCModelPart* Part : Parts) for (const FMCBakedQuad& Q : Part->Quads)
		{
			const int32 V = M.P.Num(), D = FMath::Min<int32>(Q.Dir, 5); FVector Out(0); Out[D < 2 ? 2 : D < 4 ? 1 : 0] = D & 1 ? 1 : -1; for (int32 K = 0; K < 4; ++K) { const float* P = Q.Pos + K * 3; M.P.Add(FVector(P[0] + Moved.X, P[2] + Moved.Z, P[1] + Moved.Y) * 100 + Out * 0.5); M.N.Add(Out); M.C.Add(FColor::White); } M.UV.AddZeroed(4); M.T.Append({ V, V + 1, V + 2, V, V + 2, V + 3 });
		}
		MCModel_CrackUV(M, First, FMath::Min(C.Stage, 9));
	};
	Add(Own); for (const FMCRemoteCrack& C : Others) Add(C); if (!M.P.Num()) { if (CrackMesh) CrackMesh->ClearMeshSection(0); return; }
	Need(CrackMesh)->CreateMeshSection(0, M.P, M.T, M.N, M.UV, M.C, TArray<FProcMeshTangent>(), false); CrackMesh->SetMaterial(0, MCBlockCracks());
}
