// Arrows, thrown things, fireballs, knots, fangs, crystals and experience: what is no creature, vehicle or frame.
#pragma once
#include "CoreMinimal.h"
#include "Entity/MCVisualCtx.h"

struct FMCObjectVisual
{
	static bool Handles(const FString& Type);
	void Tick(const FMCEntityRecord& R); // 20 times a second
	void Event(uint8 Id);
	void Emit(const FMCVisualCtx& Ctx, FMCItemMeshes& Out);
private:
	std::unique_ptr<mcm::Model> Model; int32 Ticks = 0, Shakes = 0, Bites = 0; bool bStuck = false; // Shakes: ticks an arrow still trembles after it struck; Bites: ticks since the fangs began to close, 0 not yet
};
float MCCrystal_Bob(float Age);                                                                                              // how high an end crystal floats
void MCCrystal_Beam(FMCItemMeshes& Out, const FVector& From, const FVector& Way, float Age, const FVector2D& Light); // from two blocks above From
