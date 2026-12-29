#include "World/MCStructureBoxes.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Gui/MCRichText.h"
#include "Net/MCConnection.h"
#include "Net/MCRegistryData.h"
#include "Player/MCPhysics.h"
#include "Render/MCBeam.h"
#include "Render/MCGizmo.h"
#include "Sound/MCSoundLoops.h"
#include "World/MCBlockRegistry.h"
#include "World/MCSpecialBlocks.h"

namespace
{
constexpr uint32 Pale = 0xFFE5E5E5; bool SeesBoxes() { const UMCConnection* C = MCSound_Connection(); return GMCPlayer.bSpectator || (C && C->IsInstabuild() && C->IsGameMaster()); }
struct FBoxes : FMCGizmoDraw // draws, and gives it to the mesh of the chunk
{
	TMap<FString, FMCModelMesh>& Meshes; bool bOn; FBoxes(TMap<FString, FMCModelMesh>& M, const FMCSpecialBlock& B) : Meshes(M) { const FVector Chunk((B.X >> 4) * 1600, (B.Z >> 4) * 1600, 0); UWorld* W = GEngine && GEngine->GameViewport ? GEngine->GameViewport->GetWorld() : nullptr; bOn = W && Begin(W, &Chunk); }
	~FBoxes() { auto Give = [this](const TCHAR* Key, const FMCModelMesh& A) { if (!A.P.Num()) return; FMCModelMesh& M = Meshes.FindOrAdd(Key); const int32 First = M.P.Num(); M.P.Append(A.P); M.N.Append(A.N); M.UV.Append(A.UV); M.L.Append(A.L); M.C.Append(A.C); for (const int32 I : A.T) M.T.Add(First + I); }; Give(TEXT("mob/beacon/beacon_beam|a"), Shapes); Give(TEXT("mcfont"), Words); }
	void Area(const FVector& Lo, const FVector& Hi) { Stroke(Lo, Hi, Pale); constexpr uint32 Red = 0xFFE56A6A, Green = 0xFF6AE56A, Blue = 0xFF6A6AE5; Line(Lo, FVector(Hi.X, Lo.Y, Lo.Z), Red); Line(Lo, FVector(Lo.X, Hi.Y, Lo.Z), Green); Line(Lo, FVector(Lo.X, Lo.Y, Hi.Z), Blue); } // coloured where the axes start
};
FIntVector Triple(const FNbtTag* T) { FIntVector Out = FIntVector::ZeroValue; if (T) for (int32 I = 0; I < 3; ++I) Out[I] = T->Type == ENbtType::IntArray ? T->IntArray.IsValidIndex(I) ? T->IntArray[I] : 0 : T->List.IsValidIndex(I) && T->List[I] ? T->List[I]->I : 0; return Out; }
}
void MCStructureBoxes::DrawStructure(TMap<FString, FMCModelMesh>& Meshes, const FMCSpecialBlock& B, const FNbtTag* Data, float)
{
	const FString Mode = MCReg_Str(Data, TEXT("mode")); const bool bSaves = Mode == TEXT("SAVE"), bAir = bSaves && MCReg_Num(Data, TEXT("showair"), 0) != 0; if (!bSaves && (Mode != TEXT("LOAD") || MCReg_Num(Data, TEXT("showboundingbox"), 1) == 0)) return; if (!SeesBoxes()) return;
	auto Num = [Data](const TCHAR* K, int32 Else, int32 Least) { return FMath::Clamp((int32)MCReg_Num(Data, K, Else), Least, 48); }; const FIntVector Size(Num(TEXT("sizeX"), 0, 0), Num(TEXT("sizeY"), 0, 0), Num(TEXT("sizeZ"), 0, 0)), Off(Num(TEXT("posX"), 0, -48), Num(TEXT("posY"), 1, -48), Num(TEXT("posZ"), 0, -48)); if (Size.GetMin() < 1) return;
	const FString Turn = MCReg_Str(Data, TEXT("rotation")), Mirror = MCReg_Str(Data, TEXT("mirror")); FIntPoint Way(Mirror == TEXT("FRONT_BACK") ? -Size.X : Size.X, Mirror == TEXT("LEFT_RIGHT") ? -Size.Z : Size.Z); if (Turn == TEXT("CLOCKWISE_90")) Way = FIntPoint(-Way.Y, Way.X); else if (Turn == TEXT("CLOCKWISE_180")) Way = FIntPoint(-Way.X, -Way.Y); else if (Turn == TEXT("COUNTERCLOCKWISE_90")) Way = FIntPoint(Way.Y, -Way.X); // it goes from the start block to this side, and the start block belongs to it
	const FIntVector Lo(B.X + Off.X + (Way.X < 0 ? Way.X + 1 : 0), B.Y + Off.Y, B.Z + Off.Z + (Way.Y < 0 ? Way.Y + 1 : 0)), Hi = Lo + FIntVector(FMath::Abs(Way.X), Size.Y, FMath::Abs(Way.Y)); FBoxes G(Meshes, B); if (!G.bOn) return; G.Area(FVector(Lo), FVector(Hi)); const UMCConnection* C = MCSound_Connection(); if (!bAir || !C) return;
	struct FMark { const TCHAR* Name; uint32 Ink; double Half; }; static const FMark Marks[] = { { TEXT("air"), 0xFF7F7FFF, 0.1 }, { TEXT("structure_void"), 0xFFFFBFBF, 0.05 }, { TEXT("barrier"), 0xFFFF0000, 0.05 }, { TEXT("light"), 0xFFFFFF00, 0.05 } }; // blocks that one does not see
	for (int32 X = Lo.X; X < Hi.X; ++X) for (int32 Y = Lo.Y; Y < Hi.Y; ++Y) for (int32 Z = Lo.Z; Z < Hi.Z; ++Z) { const FMCBlockState* S = GMCBlockRegistry.GetState(C->GetBlockStateAt(X, Y, Z)); if (S) for (const FMark& M : Marks) if (S->Name == M.Name) { const FVector Mid = FVector(X, Y, Z) + FVector(0.5); G.Stroke(Mid - FVector(M.Half), Mid + FVector(M.Half), M.Ink); } }
}
void MCStructureBoxes::DrawTestInstance(TMap<FString, FMCModelMesh>& Meshes, const FMCSpecialBlock& B, const FNbtTag* Data, float Partial)
{
	const FNbtTag* Of = Data ? Data->Find(TEXT("data")) : nullptr; FIntVector Size = Triple(Of ? Of->Find(TEXT("size")) : nullptr); if (MCReg_Str(Of, TEXT("rotation")).EndsWith(TEXT("clockwise_90"))) Swap(Size.X, Size.Z); const FString Status = MCReg_Str(Of, TEXT("status")); const FNbtTag* Wrong = Of ? Of->Find(TEXT("error_message")) : nullptr;
	const uint32 Beam = Status == TEXT("running") ? 0xFF808080 : Status == TEXT("finished") ? Wrong && !MCTextString(MCText_Read(*Wrong)).IsEmpty() ? 0xFFFF0000 : 0xFF00FF00 : 0; FMCBeamLook Look; const double Wide = MCBeam_Width(FIntVector(B.X, B.Y, B.Z)); Look.Core *= Wide; Look.Glow *= Wide; if (Beam) MCBeam_Emit(Meshes.FindOrAdd(TEXT("mob/beacon/beacon_beam|a")), Meshes.FindOrAdd(TEXT("mob/end_portal/end_gateway_beam|a")), FVector(B.X & 15, B.Y, B.Z & 15), 0, MCBeam_Endless, Beam, Look, Partial);
	FBoxes G(Meshes, B); if (!G.bOn) return; if (SeesBoxes() && Size.GetMin() >= 1) { const FVector Lo(B.X, B.Y + 1, B.Z + 1); G.Area(Lo, Lo + FVector(Size)); }
	if (const FNbtTag* All = Data ? Data->Find(TEXT("errors")) : nullptr) for (const TUniquePtr<FNbtTag>& E : All->List) if (E && E->Type == ENbtType::Compound) { const FVector P(Triple(E->Find(TEXT("pos")))); G.Fill(P - FVector(0.02), P + FVector(1.02), 0x5FFF0000); if (const FNbtTag* Says = E->Find(TEXT("text"))) G.Text(MCTextString(MCText_Read(*Says)), P + FVector(0.5, 1.2, 0.5), 0xFFFFFFFF, 0.16f); }
}
