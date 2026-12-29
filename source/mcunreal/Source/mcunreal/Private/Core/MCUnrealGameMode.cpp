#include "MCUnrealGameMode.h"
#include "MCUnreal.h"
#include "Player/MCUnrealPlayerController.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerStart.h"
#include "GameFramework/Character.h"
#include "GameFramework/WorldSettings.h"
#include "World/MCBlockRegistry.h"
#include "Misc/Paths.h"

static TAutoConsoleVariable<FString> CVarMCDataDirGM(
	TEXT("mc.data.dir"), TEXT("G:/minecraftunreal/mc264-data"),
	TEXT("Directory with blockstatedump.tsv / model_db.bin / block_atlas.png."));

AMCUnrealGameMode::AMCUnrealGameMode()
{
	// MC-style: our own controller + a bare character pawn for now.
	// Spawn position is dictated by the Minecraft server (PlayerPosition packet) after JoinGame,
	// so we spawn the player at the origin regardless of PlayerStarts.
	PlayerControllerClass = AMCUnrealPlayerController::StaticClass();
	DefaultPawnClass = ACharacter::StaticClass();
}

void AMCUnrealGameMode::InitGame(const FString& MapName, const FString& Options, FString& ErrorMessage)
{
	Super::InitGame(MapName, Options, ErrorMessage);

	{
		const FString ContentDir = FPaths::ProjectContentDir();
		const FString MatPath = ContentDir / TEXT("MC/M_ChopBlock.uasset");
		UE_LOG(LogMCUnreal, Log, TEXT("ProjectContentDir=%s matExists=%d (uproject=%s)"),
			*ContentDir, FPaths::FileExists(MatPath) ? 1 : 0, *FPaths::ProjectDir());
	}

	// Load the block registry + baked model database once per game.
	if (!GMCBlockRegistry.bLoaded)
	{
		const FString DataDir = CVarMCDataDirGM.GetValueOnGameThread();
		const bool bOk = GMCBlockRegistry.Load(DataDir);
		UE_LOG(LogMCUnreal, Log, TEXT("Block registry %s (%d states, %d models, %d tiles)"),
			bOk ? TEXT("loaded") : TEXT("FAILED"), GMCBlockRegistry.States.Num(), GMCBlockRegistry.Models.Num(), GMCBlockRegistry.Tiles.Num());
	}

	UWorld* World = GetWorld();
	if (!World) return;
	if (AWorldSettings* Settings = World->GetWorldSettings()) Settings->bEnableWorldBoundsChecks = false; // the engine deletes actors below its KillZ: the pawn was gone after 4 1/2 minutes on the title page, and the next world stayed black

	// Spawn player immediately — no PlayerStart required (MC worlds don't use them)
	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn;
	APawn* Pawn = World->SpawnActor<ACharacter>(DefaultPawnClass, FVector::ZeroVector, FRotator::ZeroRotator, SpawnParams);
	if (Pawn)
	{
		APlayerController* Controller = World->SpawnActor<APlayerController>(PlayerControllerClass, Pawn->GetActorLocation(), FRotator::ZeroRotator, SpawnParams);
		if (Controller)
		{
			Controller->Possess(Pawn);
		}
		UE_LOG(LogMCUnreal, Log, TEXT("Spawned MC player at origin (pawn=%s)"), *Pawn->GetName());
	}

}