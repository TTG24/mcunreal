#include "Render/MCGameTestMarkers.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformTime.h"
#include "Render/MCGizmo.h"

struct FMark { FString Text; double Until; }; static TMap<FIntVector, FMark> Marks; static bool bThere = false; // something is still drawn
void MCGameTestMarkers::Show(const FIntVector& At, const FIntVector& InTest) { Marks.Add(At, { FString::Printf(TEXT("%d, %d, %d"), InTest.X, InTest.Y, InTest.Z), FPlatformTime::Seconds() + 10 }); }
void MCGameTestMarkers::Clear() { Marks.Reset(); }
void MCGameTestMarkers::Draw(UWorld* World)
{
	if (!Marks.Num() && !bThere) return; const double Now = FPlatformTime::Seconds(); for (auto It = Marks.CreateIterator(); It; ++It) if (Now > It->Value.Until) It.RemoveCurrent(); FMCGizmoDraw G; if (!World || !G.Begin(World)) return; constexpr double Pad = 0.02;
	for (const auto& M : Marks) { const FVector P(M.Key); G.Fill(P - FVector(Pad), P + FVector(1 + Pad), 0x6000FF00); G.Text(M.Value.Text, P + FVector(0.5, 1.2, 0.5), 0xFFFFFFFF, 0.16f, true); } G.End(World, EMCGizmo::Tests); bThere = Marks.Num() > 0;
}
static FAutoConsoleCommand GMCTestMarker(TEXT("mc.test.marker"), TEXT("mc.test.marker x y z: shows a mark as the server's packet does."), FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& A) { if (A.Num() > 2) MCGameTestMarkers::Show(FIntVector(FCString::Atoi(*A[0]), FCString::Atoi(*A[1]), FCString::Atoi(*A[2])), FIntVector(1, 2, 3)); }));
