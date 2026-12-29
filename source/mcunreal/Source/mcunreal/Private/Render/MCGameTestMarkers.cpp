#include "Render/MCGameTestMarkers.h"
#include "HAL/IConsoleManager.h"
#include "Net/MCDebugValues.h"
#include "Render/MCGizmo.h"

void MCGameTestMarkers_Draw(UWorld* W)
{
	static bool bDrawn = false; const TMap<FIntVector, FMCGameTestMarker>& All = GMCGameTestHighlights.Markers; if (!W || (!All.Num() && !bDrawn)) return;
	GMCGameTestHighlights.Purge(); FMCGizmoDraw G; if (!G.Begin(W)) return;
	for (const TPair<FIntVector, FMCGameTestMarker>& M : All) { const FVector P(M.Key.X, M.Key.Y, M.Key.Z); G.Fill(P - FVector((double)0.02f), P + FVector(1.0 + (double)0.02f), M.Value.Color); G.Text(M.Value.Text, P + FVector(0.5, 1.2, 0.5), 0xFFFFFFFFu, 0.16f, true); }
	G.End(W, EMCGizmo::Tests); bDrawn = All.Num() > 0;
}

static FAutoConsoleCommand GMCGameTestMarkerCmd(TEXT("mc.test.marker"), TEXT("mc.test.marker x y z: shows a game test marker as the server's highlight packet does."), FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& A)
{
	if (A.Num() < 3) return; const FIntVector P(FCString::Atoi(*A[0]), FCString::Atoi(*A[1]), FCString::Atoi(*A[2])); GMCGameTestHighlights.Highlight(P, FIntVector(1, 2, 3));
}));
