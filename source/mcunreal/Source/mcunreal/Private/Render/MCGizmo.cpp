#include "Render/MCGizmo.h"
#include "Camera/PlayerCameraManager.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Generated/MCFont.generated.h"
#include "ProceduralMeshComponent.h"

namespace
{
FColor Rgba(uint32 C) { return FColor((uint8)(C >> 16), (uint8)(C >> 8), (uint8)C, (uint8)(C >> 24)); }
FVector Corner(const FVector& Lo, const FVector& Hi, int32 I) { return FVector(I & 1 ? Hi.X : Lo.X, I & 2 ? Hi.Y : Lo.Y, I & 4 ? Hi.Z : Lo.Z); }
struct FHome { TWeakObjectPtr<AActor> Actor; TWeakObjectPtr<UProceduralMeshComponent> Mesh; }; FHome Homes[(int32)EMCGizmo::Most];
UProceduralMeshComponent* MeshOf(UWorld* W, int32 I, bool bMake)
{
	FHome& H = Homes[I]; if (H.Actor.IsValid() && H.Actor->GetWorld() == W) return H.Mesh.Get(); if (!bMake) return nullptr; AActor* A = W->SpawnActor<AActor>(); if (!A) return nullptr; USceneComponent* Root = NewObject<USceneComponent>(A); A->SetRootComponent(Root); Root->RegisterComponent();
	UProceduralMeshComponent* M = NewObject<UProceduralMeshComponent>(A); M->SetupAttachment(Root); M->SetCollisionEnabled(ECollisionEnabled::NoCollision); M->SetCastShadow(false); M->SetTranslucentSortPriority(1); M->RegisterComponent(); H.Actor = A; H.Mesh = M; return M;
}
}

bool FMCGizmoDraw::Begin(UWorld* W, const FVector* Start)
{
	const APlayerController* PC = W ? W->GetFirstPlayerController() : nullptr; const APlayerCameraManager* C = PC ? PC->PlayerCameraManager.Get() : nullptr; if (!C) return false; Cam = C->GetCameraLocation(); Eye = FVector(Cam.X, Cam.Z, Cam.Y) / 100; Fwd = C->GetCameraRotation().Vector(); Right = (FVector::UpVector ^ Fwd).GetSafeNormal(); Up = Fwd ^ Right;
	auto Chunk = [](double V) { return FMath::FloorToDouble(V / 1600) * 1600; }; Base = Cam - (Start ? *Start : FVector(Chunk(Cam.X), Chunk(Cam.Y), 0)); int32 Wide = 1280, High = 720; PC->GetViewportSize(Wide, High); Wide = FMath::Max(Wide, 1); Thick = FMath::Max(2.5, Wide / 768.0) / Wide * FMath::Tan(FMath::DegreesToRadians(C->GetFOVAngle() / 2.0)); return true;
}
void FMCGizmoDraw::Quad(const FVector& A, const FVector& B, const FVector& C, const FVector& D, uint32 Argb)
{
	FMCModelMesh& M = Shapes; const int32 V = M.P.Num(); for (const FVector& P : { A, B, C, D }) { M.P.Add(P + Base); M.N.Add(FVector::UpVector); M.UV.Add(FVector2D(0.5, 0.5)); M.L.Add(FVector2D(1000, 1000)); M.C.Add(Rgba(Argb)); } for (const int32 I : { 0, 1, 2, 0, 2, 3, 0, 2, 1, 0, 3, 2 }) M.T.Add(V + I); // from both sides
}
void FMCGizmoDraw::Line(const FVector& From, const FVector& To, uint32 Argb)
{
	constexpr double Near = 5; FVector A = Ue(From), B = Ue(To); double Da = A | Fwd, Db = B | Fwd; if (FMath::Max(Da, Db) < Near) return; if (Da < Near) { A += (B - A) * ((Near - Da) / (Db - Da)); Da = Near; } if (Db < Near) { B += (A - B) * ((Near - Db) / (Da - Db)); Db = Near; } // what is behind the camera is cut off
	const FVector Side = ((B - A) ^ A).GetSafeNormal() * Thick; Quad(A + Side * Da, A - Side * Da, B - Side * Db, B + Side * Db, Argb);
}
void FMCGizmoDraw::Face(const FVector& A, const FVector& B, const FVector& C, const FVector& D, uint32 Argb) { Quad(Ue(A), Ue(B), Ue(C), Ue(D), Argb); }
void FMCGizmoDraw::Fill(const FVector& Lo, const FVector& Hi, uint32 Argb) { for (int32 Axis = 1; Axis < 8; Axis <<= 1) { const int32 U = Axis == 4 ? 1 : Axis << 1, V = 7 - Axis - U; for (const int32 S : { 0, Axis }) Face(Corner(Lo, Hi, S), Corner(Lo, Hi, S | U), Corner(Lo, Hi, S | U | V), Corner(Lo, Hi, S | V), Argb); } }
void FMCGizmoDraw::Stroke(const FVector& Lo, const FVector& Hi, uint32 Argb) { for (int32 I = 0; I < 8; ++I) for (int32 Axis = 1; Axis < 8; Axis <<= 1) if (!(I & Axis)) Line(Corner(Lo, Hi, I), Corner(Lo, Hi, I | Axis), Argb); }
void FMCGizmoDraw::Dot(const FVector& At, float Size, uint32 Argb) { const FVector P = Ue(At); const double Far = P | Fwd; if (Far < 5) return; const FVector R = Right * (Thick * Size * Far), U = Up * (Thick * Size * Far); Quad(P - R + U, P - R - U, P + R - U, P + R + U, Argb); }
void FMCGizmoDraw::Arrow(const FVector& From, const FVector& To, uint32 Argb)
{
	Line(From, To, Argb); const FVector Way = (To - From).GetSafeNormal(); if (Way.IsZero()) return; const FQuat Turn = FQuat::FindBetweenNormals(FVector(1, 0, 0), Way); const double L = FMath::Clamp(FVector::Dist(From, To) / 10, 0.1, 1.0); for (const FVector& Barb : { FVector(-1, 1, 0), FVector(-1, -1, 0), FVector(-1, 0, 1), FVector(-1, 0, -1) }) Line(To + Turn.RotateVector(Barb * L), To, Argb);
}
void FMCGizmoDraw::Circle(const FVector& Mid, double Radius, uint32 Argb) { constexpr int32 Steps = 20; auto P = [&](int32 I) { double S, C; FMath::SinCos(&S, &C, I * UE_DOUBLE_TWO_PI / Steps); return Mid + FVector(C, 0, S) * Radius; }; for (int32 I = 0; I < Steps; ++I) Line(P(I), P(I + 1), Argb); }
void FMCGizmoDraw::Text(const FString& S, const FVector& At, uint32 Argb, float Size, bool bOnTop, float Left)
{
	const FVector P = Ue(At); const double Far = P | Fwd; if (S.IsEmpty() || Far < 5) return; const double Shrink = bOnTop ? FMath::Min(1.0, 20 / Far) : 1, K = Size / 16 * 100 * Shrink; const FVector O = P * Shrink + Base; float X = Left < 0 ? (float)MCGFont::GFontWidth(*S) / -2.0f : -Left / Size; // on top: just before the camera, and smaller by as much
	for (const TCHAR C : S)
	{
		const MCGFont::FCGFontGlyph* G = MCGFont::GFontFindGlyph((uint16)C); if (!G) { X += 6; continue; } if (G->Kind == MCGFont::FONT_GLYPH_BITMAP) { FMCModelMesh& M = Words; const int32 V = M.P.Num(); for (int32 I = 0; I < 4; ++I) { const bool bRight = I > 1, bLow = I == 1 || I == 2; M.P.Add(O + Right * ((X + (bRight ? G->W : 0)) * K) - Up * ((G->Top + (bLow ? G->H : 0)) * K)); M.UV.Add(FVector2D(bRight ? G->U1 : G->U0, 1 - (bLow ? G->V1 : G->V0))); M.N.Add(FVector::UpVector); M.L.Add(FVector2D(240, 240)); M.C.Add(Rgba(Argb)); } for (const int32 I : { 0, 1, 2, 0, 2, 3 }) M.T.Add(V + I); } X += G->Advance;
	}
}
void FMCGizmoDraw::End(UWorld* W, EMCGizmo Slot, int32 Plus)
{
	UProceduralMeshComponent* Mesh = MeshOf(W, (int32)Slot + Plus, Shapes.P.Num() || Words.P.Num()); if (!Mesh) return; Mesh->GetOwner()->SetActorLocation(Cam - Base); int32 I = 0; for (const FMCModelMesh* M : { &Shapes, &Words }) { if (!M->P.Num()) Mesh->ClearMeshSection(I); else { Mesh->CreateMeshSection(I, M->P, M->T, M->N, M->UV, M->L, {}, {}, M->C, TArray<FProcMeshTangent>(), false); Mesh->SetMaterial(I, I ? MCWorldTextureMaterial(TEXT("mcfont"), false) : MCWorldTextureMaterial(TEXT("mob/beacon/beacon_beam"), true, true)); } ++I; }
}
void FMCGizmoDraw::Hide(UWorld* W, EMCGizmo Slot, int32 Plus) { if (UProceduralMeshComponent* Mesh = MeshOf(W, (int32)Slot + Plus, false)) Mesh->ClearAllMeshSections(); }
void MCGizmo_Edges(const FIntVector& N, TFunctionRef<bool(const FIntVector&)> Full, TFunctionRef<void(const FIntVector&, const FIntVector&)> Do, TFunction<bool(const FIntVector&, int32, int32)> Keep)
{
	auto In = [&](const FIntVector& P) { return P.GetMin() >= 0 && P.X < N.X && P.Y < N.Y && P.Z < N.Z && Full(P); }; for (int32 Axis = 0; Axis < 3; ++Axis)
	{
		const int32 U = (Axis + 1) % 3, V = (Axis + 2) % 3; for (int32 A = 0; A <= N[U]; ++A) for (int32 B = 0; B <= N[V]; ++B)
		{
			FIntVector P; P[U] = A; P[V] = B; int32 Began = -1; for (int32 I = 0; I <= N[Axis]; ++I)
			{
				P[Axis] = I; int32 Around = 0; for (int32 K = 0; K < 4; ++K) { FIntVector Q = P; Q[U] -= K & 1; Q[V] -= K >> 1; Around |= In(Q) << K; } const int32 Count = FMath::CountBits((uint64)Around); const bool bEdge = (Count == 1 || Count == 3 || Around == 6 || Around == 9) && (!Keep || Keep(P, Axis, Around)); // two side by side make a flat wall
				if (bEdge && Began < 0) Began = I; if (!bEdge && Began >= 0) { FIntVector From = P; From[Axis] = Began; Do(From, P); Began = -1; }
			}
		}
	}
}
