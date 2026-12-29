#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "MCUnrealGameMode.generated.h"

UCLASS()
class AMCUnrealGameMode : public AGameModeBase
{
	GENERATED_BODY()

public:
	AMCUnrealGameMode();

	virtual void InitGame(const FString& MapName, const FString& Options, FString& ErrorMessage) override;
};