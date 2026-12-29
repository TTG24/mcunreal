// A cushion to sit on: it looks to one of four sides and has one of sixteen colours.
#pragma once
#include "CoreMinimal.h"
#include "Entity/MCVisualCtx.h"

struct FMCCushionVisual { std::unique_ptr<mcm::Model> Model; static bool Handles(const FString& Type) { return Type == TEXT("cushion"); } void Emit(const FMCVisualCtx& C, FMCItemMeshes& Out); };
