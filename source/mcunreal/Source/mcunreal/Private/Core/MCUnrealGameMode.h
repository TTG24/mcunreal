// The rules of Unreal's side: which player controller and pawn the game starts with.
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