// The player's own worlds in the menu: choosing one, changing it, and making a new one.
#pragma once
#include "CoreMinimal.h"
#include "Gui/MCBuffetWorldScreen.h"
#include "Gui/MCCreateWorldScreen.h"
#include "Gui/MCEditWorldScreen.h"
#include "Gui/MCExperimentsScreen.h"
#include "Gui/MCFlatWorldScreens.h"
#include "Gui/MCGameRulesScreen.h"
#include "Gui/MCPackScreen.h"
#include "Gui/MCWorldListScreen.h"

extern FMCWorldListScreen GMCMenuWorldScreen; extern TMap<FString, FString> GMCMenuGameRulesApplied; // the second only for the test server: rules to send once the world is joined
void MCMenu_FillWorldList(); void MCMenu_EnterWorldList(); void MCMenu_OpenWorld(const FString& Folder, TFunction<void()> OnCancel); void MCWorldMenu_Do(FMCWorldListScreen::EAction A); void MCWorldMenu_New(); void MCWorldMenu_Tick();
struct FMCNewWorldPages // the page for a new world and those behind it
{
	enum EPage { Main, Rules, Flat, Biome, Tries, Packs, Warning, WarningMore }; EPage Page = Main; FMCCreateWorldScreen Create; FMCGameRulesScreen RulesPage; FMCFlatScreen FlatPage; FMCBuffetWorldScreen BiomePage; FMCExperimentsScreen TriesPage; FMCPackScreen PacksPage; FMCConfirmExperimentsScreen WarningPage; FMCConfirmDetailsScreen WarningMorePage; FMCEditWorldScreen Edit; FMCBackupConfirmScreen Backup; bool bBackup = false; void LeavePacks();
};
extern FMCNewWorldPages GMCNewWorld;
