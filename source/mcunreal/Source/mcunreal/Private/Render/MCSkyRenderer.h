// Vanilla sky, sun, moon, stars and clouds around the camera; see MCSkyRenderer.cpp.
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "MCSkyRenderer.generated.h"

class UProceduralMeshComponent;
class UMaterialInterface;

class UTexture2D;
void MCSky_Prepare(); // makes the materials of sky and clouds ahead (Render/MCPrepareShaders.cpp)
const TCHAR* MCSkyHlsl();   // HLSL: the sky colour C in the direction D (needs EnvTex, SkyTex and a float3 Star); LevelRenderer.getImprovedFogTextures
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
	TObjectPtr<UProceduralMeshComponent> CloudPMC; // one camera-centred mesh, rebuilt like CloudRenderer.java:166-181
	UPROPERTY()
	TArray<TObjectPtr<UMaterialInterface>> SkyMatRefs;

	// Set by the player controller at 20 Hz: what surrounds the camera.
	static inline int32 EyeSkyLight = 15;
	static inline bool bEyeInPowderSnow = false;

private:
	void BuildMeshes();
	bool bBuilt = false;
	// CloudRenderer.java:45-49,166-175: mesh rebuild triggers (cell, camera-vs-cloud-layer, status).
	int32 PrevCloudCellX = TNumericLimits<int32>::Min(), PrevCloudCellZ = TNumericLimits<int32>::Min();
	int32 PrevCloudRelPos = -1, PrevCloudRadiusCells = -1;
	bool bPrevCloudExtrude = false;
};

namespace MCSkyRenderer
{
	void SpawnForWorld(UWorld* World); // once, from MCWorldManager::TickWorld
}
