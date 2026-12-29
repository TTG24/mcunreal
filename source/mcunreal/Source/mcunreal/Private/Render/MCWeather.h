// MCWeather.h: rain, snow and lightning as one sees and hears them.
#pragma once
#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "MCWeather.generated.h"

UCLASS()
class UMCWeatherSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()
public:
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void Tick(float Seconds) override;
	virtual TStatId GetStatId() const override { RETURN_QUICK_DECLARE_CYCLE_STAT(UMCWeatherSubsystem, STATGROUP_Tickables); }
	void Strike(const struct FMCEntityRecord& Thing); // something appeared; a bolt of lightning is drawn here
private:
	struct FColumn { int32 X, Z, Low, High; bool bSnow; FVector2D Light; float Speed, Shift; double Ux, Uy; float Vx, Vy; }; // of rain: how fast it falls and where it begins; of snow: where its picture begins and how it drifts
	struct FBolt { FVector At; int64 Shape; int32 Life = 2, Flashes = 1; };
	void Step(); void Splash(float Rain); void Gather(); void DrawColumns(float Partial); void DrawBolts(); bool Ready();
	class UProceduralMeshComponent* Mesh(int32 I) const;

	TArray<FColumn> Columns; TArray<FBolt> Bolts; float Rest = 0; int32 Quiet = 0, Flash = 0; bool bPictures = false; // Quiet: ticks since the last sound of rain
	TWeakObjectPtr<AActor> Home; TWeakObjectPtr<class UMCConnection> Heard;
};
