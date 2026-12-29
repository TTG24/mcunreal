// The beams of beacons, coloured by the glass above them, and of gateways of the end.
#include "World/MCBlockFx.h"
#include "Camera/PlayerCameraManager.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Net/MCChunk.h"
#include "Net/MCConnection.h"
#include "ProceduralMeshComponent.h"
#include "Render/MCBeam.h"
#include "World/MCEnvironment.h"
#include "World/MCWorldManager.h"

namespace
{
struct FPart { uint32 Color; int32 High; };
struct FBeacon { TArray<FPart> Found, Shown; int32 Next = MAX_int32, Steps = 0; }; // Found: what has been seen so far on the way up, Next: the block to look at next; Steps: of the pyramid below
struct FGateway { int64 Age = -1; int32 Used = 0; }; // Used: ticks since something went through, counting down
TMap<FIntVector, FBeacon> Beacons; TMap<FIntVector, FGateway> Gateways;

uint32 Mixed(uint32 A, uint32 B) { uint32 Out = 0; for (int32 S = 0; S < 32; S += 8) Out |= ((A >> S & 255) + (B >> S & 255)) / 2 << S; return Out; }
void Climb(const FIntVector& At, FBeacon& B, const UMCConnection& C) // ten blocks a tick, until the sky
{
	const FMCChunk* Chunk = C.Chunks.Find(UMCWorldManager::ChunkKey(At.X >> 4, At.Z >> 4)); if (!Chunk) return; const int32 Low = Chunk->MinSectionY * 16; auto State = [&](int32 X, int32 Y, int32 Z) { return C.GetBlockStateAt(X, Y, Z); }; int32 Sky = Low + Chunk->Sections.Num() * 16; constexpr int32 WorldSurface = 1; if (Chunk->HasHeightmap(WorldSurface)) Sky = Chunk->GetHeightmap(WorldSurface, At.X & 15, At.Z & 15); else while (Sky > At.Y && !State(At.X, Sky - 1, At.Z)) --Sky;
	if (B.Next > Sky) { B.Found.Reset(); B.Next = At.Y; } for (int32 I = 0; I < 10 && B.Next <= Sky; ++I, ++B.Next)
	{
		const uint32 Id = State(At.X, B.Next, At.Z), Color = MCBlockFx::BeamColor(Id); FPart* Last = B.Found.Num() ? &B.Found.Last() : nullptr; if (Color && B.Found.Num() < 2) { B.Found.Add({ Color, 1 }); continue; } if (Color && Last->Color != Color) { B.Found.Add({ Mixed(Last->Color, Color), 1 }); continue; } // the glass colours what comes from below
		if (!Color && (!Last || MCBlockFx::Facts(Id) & MCBlockFx::StopsBeam)) { B.Found.Reset(); B.Next = Sky; } else ++Last->High;
	}
	if (FMCEnvironment::Get().GetGameTime() % 80 == 0 && B.Shown.Num()) for (B.Steps = 0; B.Steps < 4; ++B.Steps) { const int32 R = B.Steps + 1, Y = At.Y - R; bool bFull = Y >= Low; for (int32 X = -R; X <= R && bFull; ++X) for (int32 Z = -R; Z <= R && bFull; ++Z) bFull = (MCBlockFx::Facts(State(At.X + X, Y, At.Z + Z)) & MCBlockFx::BeaconBase) != 0; if (!bFull) break; }
	if (B.Next > Sky) B.Shown = B.Found;
}
struct FHome { TWeakObjectPtr<AActor> Actor; TWeakObjectPtr<UProceduralMeshComponent> Mesh[2]; } Home;
bool Ready(UWorld* W, const FVector& At)
{
	if (!Home.Actor.IsValid() || Home.Actor->GetWorld() != W) { AActor* A = W->SpawnActor<AActor>(); if (!A) return false; USceneComponent* Root = NewObject<USceneComponent>(A); A->SetRootComponent(Root); Root->RegisterComponent(); for (auto& Slot : Home.Mesh) { UProceduralMeshComponent* M = NewObject<UProceduralMeshComponent>(A); M->SetupAttachment(Root); M->SetCollisionEnabled(ECollisionEnabled::NoCollision); M->SetCastShadow(false); M->TranslucencySortPriority = -3; M->RegisterComponent(); Slot = M; } Home.Actor = A; } Home.Actor->SetActorLocation(At); return true;
}
}
namespace MCBlockFx
{
void BeamsMeshed(int32 CX, int32 CZ, const TArray<FMCSpecialBlock>& Blocks) // which of them the chunk has now
{
	TSet<FIntVector> Has[2]; for (const FMCSpecialBlock& B : Blocks) if (B.Kind == EMCSpecial::Beacon || B.Kind == EMCSpecial::Gateway) Has[B.Kind == EMCSpecial::Gateway].Add(FIntVector(B.X, B.Y, B.Z)); auto Take = [CX, CZ](auto& Map, const TSet<FIntVector>& Now) { for (auto It = Map.CreateIterator(); It; ++It) if (It.Key().X >> 4 == CX && It.Key().Z >> 4 == CZ && !Now.Contains(It.Key())) It.RemoveCurrent(); for (const FIntVector& P : Now) Map.FindOrAdd(P); }; Take(Beacons, Has[0]); Take(Gateways, Has[1]);
}
bool GatewayEvent(const FIntVector& At, int32 What) { FGateway* G = Gateways.Find(At); if (G && What == 1) G->Used = 40; return G != nullptr; }
void TickBeams(const UMCConnection& C)
{
	for (auto& B : Beacons) Climb(B.Key, B.Value, C); for (auto& G : Gateways) { if (G.Value.Age < 0) { const FNbtTag* Data = MCSpecial::Data(G.Key); const FNbtTag* Age = Data ? Data->Find(TEXT("Age")) : nullptr; G.Value.Age = Age ? Age->L : 0; } ++G.Value.Age; G.Value.Used = FMath::Max(G.Value.Used - 1, 0); }
}
void DrawBeams(UWorld* W, float Partial)
{
	static bool bShown = false; if (!Beacons.Num() && !Gateways.Num() && !bShown) return; const APlayerController* PC = W ? W->GetFirstPlayerController() : nullptr; if (!PC || !PC->PlayerCameraManager) return; const FVector Cam = PC->PlayerCameraManager->GetCameraLocation(), Org(FMath::FloorToDouble(Cam.X / 1600) * 1600, FMath::FloorToDouble(Cam.Y / 1600) * 1600, 0), From = FVector(Org.X, 0, Org.Y) / 100;
	struct FMesh { FMCModelMesh M; TArray<FVector2D> Far; } All[2][2]; auto Near = [&Cam](const FIntVector& P, double Far) { return FVector2D::Distance(FVector2D(P.X + 0.5, P.Z + 0.5), FVector2D(Cam.X, Cam.Y) / 100) < Far; }; const FMCEnvironment& Env = FMCEnvironment::Get(); // [beacon, gateway][core, glow]
	auto Give = [&](int32 Kind, const FIntVector& P, double Start, double High, uint32 Color, const FMCBeamLook& Look) { FMesh *A = &All[Kind][0], *B = &All[Kind][1]; MCBeam_Emit(A->M, B->M, FVector(P) - From, Start, High, Color, Look, Partial, &A->Far, &B->Far); };
	for (const auto& Pair : Beacons) { const FBeacon& B = Pair.Value; if (!B.Steps || !Near(Pair.Key, FMath::Max(2, Env.RenderDistance) * 16)) continue; const double Wide = MCBeam_Width(Pair.Key); FMCBeamLook Look; Look.Core *= Wide; Look.Glow *= Wide; int32 Y = 0; for (int32 I = 0; I < B.Shown.Num(); ++I) { Give(0, Pair.Key, Y, I + 1 == B.Shown.Num() ? MCBeam_Endless : B.Shown[I].High, B.Shown[I].Color, Look); Y += B.Shown[I].High; } }
	for (const auto& Pair : Gateways) // it grows and shrinks again: up to the sky when the gateway is new, 50 blocks when something goes through
	{
		const FGateway& G = Pair.Value; const bool bNew = G.Age < 200; if ((!bNew && !G.Used) || !Near(Pair.Key, 256)) continue; const double Part = bNew ? FMath::Min((G.Age + Partial) / 200.0, 1.0) : 1 - FMath::Max(G.Used - Partial, 0.0f) / 40.0, Size = FMath::Sin(Part * UE_DOUBLE_PI), High = FMath::FloorToDouble(Size * (bNew ? Env.MinY() + Env.Height() - 1 : 50)); if (High > 0) Give(1, Pair.Key, -High, High * 2, GMCDye[bNew ? 2 : 10].DWColor() | 0xFF000000, { 0.15, 0.175, Size });
	}
	bool bAny = false; for (const auto& Kind : All) bAny |= Kind[0].M.P.Num() > 0; if ((!bAny && !bShown) || !Ready(W, Org)) return; bShown = bAny;
	for (int32 Glow = 0; Glow < 2; ++Glow) if (UProceduralMeshComponent* Mesh = Home.Mesh[Glow].Get()) for (int32 Kind = 0; Kind < 2; ++Kind) { FMesh& B = All[Kind][Glow]; if (!B.M.P.Num()) { Mesh->ClearMeshSection(Kind); continue; } Mesh->CreateMeshSection(Kind, B.M.P, B.M.T, B.M.N, B.M.UV, B.M.L, B.Far, {}, B.M.C, TArray<FProcMeshTangent>(), false); Mesh->SetMaterial(Kind, MCWorldTextureMaterial(Kind ? TEXT("mob/end_portal/end_gateway_beam") : TEXT("mob/beacon/beacon_beam"), Glow != 0, true)); }
}
}
