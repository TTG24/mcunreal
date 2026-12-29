// The page where a new world is made.
#pragma once
#include "CoreMinimal.h"
#include "Gui/MCFormPage.h"

struct FMCNewWorld // what the player chose
{
	enum EMode { Survival, Hardcore, Creative, Watching }; enum EType { Usual, Flat, LargeBiomes, Amplified, OneBiome, EveryBlock }; // EveryBlock: a world that shows each block once; nobody plays there
	FString Name, Seed; int32 Mode = Survival, Difficulty = 2, Type = Usual, Commands = -1; bool bStructures = true, bChest = false; // Commands: -1: as usual for the mode
	bool Shows() const { return Type == EveryBlock; } int32 PlayedMode() const { return Shows() ? Watching : Mode; } bool IsHardcore() const { return PlayedMode() == Hardcore; } int32 PlayedDifficulty() const { return IsHardcore() ? 3 : Difficulty; } bool AllowsCommands() const { return Shows() || (!IsHardcore() && (Commands < 0 ? Mode == Creative : Commands > 0)); } bool HasStructures() const { return bStructures && !Shows(); } bool HasChest() const { return bChest && !Shows() && !IsHardcore(); }
	const TCHAR* ModeName() const; static const TCHAR* TypeName(int32 Type); // TypeName: as in the game's own files, without "minecraft:"
};
struct FMCCreateWorldScreen : FMCFormPage
{
	FMCNewWorld World; FString SavesFolder = TEXT("saves"), TargetFolder; bool bRecreated = false; TFunction<void()> OnCreate, OnCancel, OnGameRules, OnExperiments, OnDataPacks, OnCustomise; // TargetFolder: a free one for this name
	void Open(const FMCNewWorld& Start = FMCNewWorld()); virtual void Draw(FMCGuiList& L, int32 W, int32 H, int32 Mx, int32 My, double NowMs) override; virtual bool Click(double Mx, double My, bool bShift) override; virtual bool Key(int32 Vk, bool bShift, bool bCtrl) override;
private:
	enum { NameBox, ModeB, HardB, CommandsB, TypeB, CustomB, SeedBox, StructuresB, ChestB, RulesB, TriesB, PacksB, CreateB, CancelB }; int32 Tab = 0; FMCEditBox Name, Seed; FMCTabBar Bar; int32 Switches() const; void Turn(int32 To); virtual TArray<FPart> Parts() override; virtual void Press(int32 Id, int32 By) override; virtual void Typed(int32 Id) override; virtual void Leave() override { if (OnCancel) OnCancel(); } virtual void EnterIn(int32) override { if (OnCreate) OnCreate(); } virtual bool Turns(int32 Id) const override;
};
FString MCWorld_FreeFolder(const FString& Dir, const FString& Name); // a name for a folder that is not there yet
