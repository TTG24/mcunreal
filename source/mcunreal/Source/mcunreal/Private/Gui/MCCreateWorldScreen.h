// MCCreateWorldScreen.h — Q166: create world screen. Port of c264/net/minecraft/client/gui/screens/worldselection/CreateWorldScreen.java
// with WorldCreationUiState.java and SwitchGrid.java; GridLayoutTab.java, CommonLayouts.java, AbstractCycleButton.java,
// CycleButton.java, PresetEditor.java, FileUtil.java, WorldOptions.java as cited. Line cites are in MCCreateWorldScreen.cpp.
#pragma once

#include "CoreMinimal.h"
#include "Gui/MCGuiOps.h"
#include "Gui/MCWidgets.h"
#include "Gui/MCEditBox.h"

struct FMCCreateWorldScreen
{
	// WorldCreationUiState fields (WorldCreationUiState.java:31-57); defaults set in Open()
	FString Name;                        // :33 DEFAULT_WORLD_NAME.getString() = MCLang("selectWorld.newWorld")
	FString SavesFolder = TEXT("saves"); // :40 savesFolder; findResultFolder (:94-114) creates it if missing
	FString TargetFolder;                // :41 targetFolder; setName (:88-92) recomputes it
	int32 GameMode = 0;                  // :34 SURVIVAL; 0 SURVIVAL, 1 HARDCORE, 2 CREATIVE, 3 DEBUG (:292-296)
	int32 Difficulty = 2;                // :35 NORMAL; 0 peaceful, 1 easy, 2 normal, 3 hard (Difficulty.java:11-14)
	bool bAllowCommandsSet = false;      // :36 @Nullable Boolean, null until the first setAllowCommands (:146-149)
	bool bAllowCommandsValue = false;
	FString Seed;                        // :55 "" (openFresh: WorldOptions.defaultWithRandomSeed, WorldOptions.java:32-34)
	int64 ParsedSeed = 0;                // WorldOptions.parseSeed result (WorldOptions.java:75-86) via SetSeed
	bool bSeedParsed = false;            // false = OptionalLong.empty (seed text trims to empty)
	bool bGenerateStructures = true;     // :56 settings.options().generateStructures(); defaultWithRandomSeed -> true
	bool bBonusChest = false;            // :57 defaultWithRandomSeed -> false
	int32 WorldType = 0;                 // index into the EXTENDED preset list = the five of NORMAL and DEBUG (5), WorldPresetTagsProvider.java:18-24; default WorldPresets.NORMAL (CreateWorldScreen.java:138)
	bool bDebug = false;                 // :222-224 selectedDimensions().isDebug(); follows WorldType (SetWorldType)
	bool bRecreated = false;             // CreateWorldScreen.recreated: made by createFromExisting, so experimental settings are asked about
	bool bClosed = false;                // popScreen (:383-386)
	int32 Tab = 0;                       // TabManager current tab; selectTab(0, false) (CreateWorldScreen.java:268)
	int32 FocusIdx = -1;                 // focused edit box: -1 none (setInitialFocus empty, :273-275), 0 name, 1 seed
	FMCEditBox NameEdit, SeedEdit;       // :638, :767-775
	// Sub screens returned as actions (card): create (:262), cancel/popScreen (:263,383-386), game rules (:705,720-731),
	// experiments (:706-712), data packs (:713-717), preset editor (:765,788-793)
	TFunction<void()> OnCreate, OnCancel, OnGameRules, OnExperiments, OnDataPacks, OnCustomise;
	// Layout cache from ComputeLayout, for Click/Wheel which take no size in the card API (precedent MCStatsScreen.h:24)
	int32 LastGuiW = 0, LastGuiH = 0;
	int32 NameLabelW = 0, SeedLabelW = 0, StructLabelW = 0, BonusLabelW = 0; // label widths via font.width
	int32 GameTabX = 0, GameTabY = 0, GameTabW = 210;     // GameTab grid rect (:636-652)
	int32 WorldCol0 = 150, WorldCol1 = 150;               // WorldTab column widths (GridLayout.java:46-51)
	int32 WorldTabX = 0, WorldTabY = 0, WorldTabW = 310;  // WorldTab grid rect (:747-784)
	int32 MoreTabX = 0, MoreTabY = 0;                     // MoreTab grid rect (:704-717)

	void Open(); // init (CreateWorldScreen.java:253-271) + uiState defaults (WorldCreationUiState.java:31-57)
	// WorldCreationUiState getters (:129-187)
	int32 GetGameMode() const { return bDebug ? 3 : GameMode; }           // :129-131
	bool IsHardcore() const { return GetGameMode() == 1; }                // :142-144
	int32 GetDifficulty() const { return IsHardcore() ? 3 : Difficulty; } // :138-140
	bool IsAllowCommands() const;                                         // :151-159
	bool IsGenerateStructures() const { return bDebug ? false : bGenerateStructures; } // :176-178
	bool IsBonusChest() const { return !bDebug && !IsHardcore() ? bBonusChest : false; } // :185-187
	void SetWorldType(int32 I) { WorldType = I; bDebug = I == 5; } // :226-232
	void CycleWorldType(int32 Delta); // AbstractCycleButton.cycleValue over the list of the moment: with Alt the debug type is in it (createWorldTypeValueSupplier :795-809)
	void SetName(const FString& N);   // :88-92 (+ findResultFolder :94-114)
	void SetSeed(const FString& S);   // :161-165 (+ WorldOptions.parseSeed :75-86)
	void ComputeLayout(int32 GuiW, int32 GuiH); // grid geometry shared by Draw/Click/Wheel
	void DrawGameTab(FMCGuiList& L, TArray<FMCButton>& Tips, int32 Mx, int32 My, double NowMs);  // :630-696
	void DrawWorldTab(FMCGuiList& L, TArray<FMCButton>& Tips, int32 Mx, int32 My, double NowMs); // :734-810
	void DrawMoreTab(FMCGuiList& L, int32 Mx, int32 My, double NowMs); // :698-732
	void Draw(FMCGuiList& L, int32 GuiW, int32 GuiH, int32 Mx, int32 My, double NowMs);
	bool Click(double Mx, double My, bool bShift);       // mouseClicked: tab bar, footer, tab widgets
	bool Key(int32 Vk, bool bShift, bool bCtrl, FString& Clipboard); // keyPressed (:364-376)
	void Char(TCHAR C);                                 // charTyped -> focused edit box
	void Wheel(double Mx, double My, double ScrollY);   // AbstractCycleButton.mouseScrolled (:81-90)
};

// WorldCreationUiState.SelectedGameMode names (WorldCreationUiState.java:292-311): 0 survival, 1 hardcore, 2 creative, 3 spectator (debug).
FString MCCreateWorld_GameModeName(int32 I);