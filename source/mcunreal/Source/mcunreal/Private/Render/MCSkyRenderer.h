// Vanilla sky, sun, moon, stars and clouds around the camera; see MCSkyRenderer.cpp.
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "MCSkyRenderer.generated.h"

class UProceduralMeshComponent;
class UMaterialInterface;

class UTexture2D;
void MCSky_Prepare(); // makes the materials of sky and clouds ahead (Render/MCPrepareShaders.cpp)
const TCHAR* MCSkyHlsl();
const TCHAR* MCCloudFogHlsl(); // after it: the clouds behind the land over SkyC (needs CloudDir and From)
UTexture2D* MCSkyTexture();

UCLASS()
class AMCSkyActor : public AActor
{
	GENERATED_BODY()

public:
	AMCSkyActor();
	virtual void Tick(float DeltaSeconds) override;

	UPROPERTY(VisibleAnywhere, Category = "MCUnreal")
	TObjectPtr<UProceduralMeshComponent> SkyPMC;
	UPROPERTY(VisibleAnywhere, Category = "MCUnreal")
	TObjectPtr<UProceduralMeshComponent> StarPMC;
	UPROPERTY(VisibleAnywhere, Category = "MCUnreal")
	TObjectPtr<UProceduralMeshComponent> CloudPMC;
	UPROPERTY()
	TArray<TObjectPtr<UMaterialInterface>> SkyMatRefs;

	// Set by the player controller at 20 Hz: what surrounds the camera.
	static inline int32 EyeSkyLight = 15;
	static inline bool bEyeInPowderSnow = false;

private:
	void BuildMeshes();
	bool bBuilt = false;
	void MoveClouds(const FVector& Eye, bool bThick); using FCloudsAre = TTuple<int32, int32, int32, bool, int32>; FCloudsAre CloudsAre{ MIN_int32, 0, 0, false, 0 }; // the cell overhead, whether they are above or below, thick or flat, how far
};

namespace MCSkyRenderer
{
	void SpawnForWorld(UWorld* World); // once, from MCWorldManager::TickWorld
}
