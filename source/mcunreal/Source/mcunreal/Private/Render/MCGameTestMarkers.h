// Coloured blocks with their place written over them, which a server shows for ten seconds when one of its game tests fails.
#pragma once
#include "CoreMinimal.h"
namespace MCGameTestMarkers { void Show(const FIntVector& At, const FIntVector& InTest); void Clear(); void Draw(UWorld* World); } // InTest: the place as the test counts it; Draw: once a picture
