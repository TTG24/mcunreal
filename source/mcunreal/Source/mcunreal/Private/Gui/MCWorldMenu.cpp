#include "Gui/MCWorldMenu.h"
#include "Gui/MCErrorScreens.h"
#include "Gui/MCMainMenu.h"
#include "Gui/MCRealms.h"
#include "Gui/MCWorldFiles.h"
#include "Gui/MCWorldRepair.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformProcess.h"
#include "MCUnreal.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Net/MCWorldServer.h"

FMCWorldListScreen GMCMenuWorldScreen; TMap<FString, FString> GMCMenuGameRulesApplied; FMCNewWorldPages GMCNewWorld;
namespace
{
const FString Vanilla = TEXT("vanilla"), Prefix = TEXT("minecraft:"); FMCRichText Say(const TCHAR* Key) { return MCPlainText(MCLang(Key)); } FString Flag(bool b) { return b ? TEXT("1") : TEXT("0"); }
struct FDraft // what belongs to the new world besides its first page
{
	TMap<FString, FString> Rules; FMCFlatWorld Flat; FString Biome, PackDir; TArray<FMCExpPack> Tries; TArray<FString> On = { TEXT("vanilla") }, Off; TFunction<void(const FMCRealmsNewWorld&)> ForRealm; TFunction<void()> RealmBack; double LookAt = 0; // PackDir: data packs wait here until the world exists; ForRealm: the world is made for Realms
	const FMCFlatWorld& FlatOrUsual() { if (!Flat.Layers.Num()) Flat = FMCFlatWorld::Read(FString()); return Flat; } FString FullBiome() const { return Biome.IsEmpty() ? FString(TEXT("minecraft:plains")) : Biome.Contains(TEXT(":")) ? Biome : Prefix + Biome; } const FString& Dir() { if (PackDir.IsEmpty()) { PackDir = FString(FPlatformProcess::UserTempDir()) / TEXT("mcworld-") + FGuid::NewGuid().ToString(EGuidFormats::Digits); IFileManager::Get().MakeDirectory(*PackDir, true); } return PackDir; } void Drop() { if (PackDir.Len()) IFileManager::Get().DeleteDirectory(*PackDir, true, true); PackDir.Empty(); }
} Draft;
void FillTries() { if (Draft.Tries.Num()) return; for (const TCHAR* Id : { TEXT("trade_rebalance"), TEXT("redstone_experiments"), TEXT("minecart_improvements") }) { FMCExpPack P; P.Id = P.Title = P.MissingFlags = Id; P.Description = MCLang(*FString::Printf(TEXT("dataPack.%s.description"), Id)); Draft.Tries.Add(MoveTemp(P)); } }
TArray<FMCPackScreen::FPack> AllPacks() { TArray<FMCPackScreen::FPack> R = { MCPack_BuiltIn(Vanilla, Say(TEXT("dataPack.vanilla.name")), MCLang(TEXT("dataPack.vanilla.description"))) }; for (const FMCExpPack& P : Draft.Tries) R.Add(MCPack_BuiltIn(P.Id, MCPlainText(P.Title), P.Description, true)); if (Draft.PackDir.Len()) MCPack_ListDataFolder(Draft.PackDir, R); R.Sort([](const auto& A, const auto& B) { return A.Id < B.Id; }); return R; }
void Use(const TArray<FString>& Ids) { Draft.On = Ids; Draft.Off.Reset(); for (const FMCPackScreen::FPack& P : AllPacks()) if (!Ids.Contains(P.Id)) Draft.Off.Add(P.Id); for (FMCExpPack& P : Draft.Tries) P.bSelected = Ids.Contains(P.Id); GMCNewWorld.Page = FMCNewWorldPages::Main; }
void OpenPacks()
{
	FMCPackScreen& P = GMCNewWorld.PacksPage; P.PackDir = Draft.Dir(); FillTries(); TArray<FMCPackScreen::FPack> Free = AllPacks(), Used; for (const FString& Id : Draft.On) if (const int32 I = Free.IndexOfByPredicate([&](const auto& One) { return One.Id == Id; }); I >= 0) { Used.Add(Free[I]); Free.RemoveAt(I); } P.Open(Free, Used); P.OnOpenFolder = [] { FPlatformProcess::ExploreFolder(*Draft.PackDir); }; P.OnDone = [](const TArray<FString>&) { GMCNewWorld.LeavePacks(); }; GMCNewWorld.Page = FMCNewWorldPages::Packs; Draft.LookAt = 0;
}
void Try(const TArray<FString>& Ids, bool bAsk) // bAsk: warns when one of them is still being tried out
{
	if (Ids == Draft.On) { Use(Ids); return; } auto Go = [Ids] { MCMenu_Wait(TEXT("dataPack.validation.working"), [Ids] { Use(Ids); }); }; TArray<FMCExpPack> New; bool bNew = false; for (const FMCPackScreen::FPack& P : AllPacks()) if (Ids.Contains(P.Id)) { FMCExpPack N; N.Id = P.Id; N.Title = MCTextString(P.Title); N.bSelected = true; N.MissingFlags = Draft.Tries.ContainsByPredicate([&](const FMCExpPack& E) { return E.Id == P.Id; }) ? P.Id : P.Features; bNew |= N.MissingFlags.Len() > 0; New.Add(MoveTemp(N)); } if (!bAsk || !bNew) { Go(); return; }
	FMCNewWorldPages& W = GMCNewWorld; W.WarningPage.Open(New); W.WarningMorePage.Open(New); W.Page = W.Warning; W.WarningPage.OnDetails = [] { GMCNewWorld.Page = FMCNewWorldPages::WarningMore; }; W.WarningMorePage.OnBack = [] { GMCNewWorld.Page = FMCNewWorldPages::Warning; }; W.WarningPage.OnResult = [Go](bool bYes) { if (bYes) { GMCNewWorld.Page = FMCNewWorldPages::Main; Go(); } else OpenPacks(); };
}
TArray<FString> ForHelper(const FMCNewWorld& N, const FMCWorldStart& S) { const bool bHard = N.IsHardcore(); return { S.Name.IsEmpty() ? S.Folder : S.Name, bHard ? FString(TEXT("survival")) : S.Mode, S.Difficulty, Flag(bHard), Flag(N.AllowsCommands()), S.Seed, Flag(N.HasStructures()), Flag(S.bChest), S.Type, N.Type == N.OneBiome ? Draft.FullBiome() : FString(), FString::Join(S.PacksOn, TEXT(",")), FString::Join(S.PacksOff, TEXT(",")) }; } // as MCWorldRepair_Create takes them
void Make()
{
	const FMCNewWorld N = GMCNewWorld.Create.World; FMCWorldStart S; S.Folder = GMCNewWorld.Create.TargetFolder; S.Name = N.Name.TrimStartAndEnd(); S.Seed = N.Seed.TrimStartAndEnd(); S.Mode = N.ModeName(); S.Difficulty = LexToString(N.Shows() ? 0 : N.PlayedDifficulty()); S.Hardcore = N.IsHardcore(); S.Structures = N.HasStructures(); S.bChest = N.HasChest(); S.Type = Prefix + N.TypeName(N.Type); if (N.Type == N.Flat) S.Generator = Draft.FlatOrUsual().ServerLine(); if (N.Shows()) { S.Rules.Add(TEXT("advance_time"), TEXT("false")); S.PacksOn = { Vanilla }; } else { S.Rules = Draft.Rules; S.PacksOn = Draft.On; S.PacksOff = Draft.Off; }
	if (Draft.ForRealm) { FMCRealmsNewWorld R; R.Values = ForHelper(N, S); if (S.Generator.Len()) R.Values.Add(S.Generator.RightChop(FString(TEXT("generator-settings=")).Len())); R.Rules = S.Rules; R.CopyPacks = [Dir = Draft.PackDir](const FString& To) { if (Dir.Len()) { MCWorldFiles::CopyInto(Dir, To); IFileManager::Get().DeleteDirectory(*Dir, true, true); } }; const TFunction<void(const FMCRealmsNewWorld&)> Give = Draft.ForRealm; Draft = FDraft(); GMCMenuScreen = EMCMenuScreen::Title; Give(R); return; }
	const FString Dir = MCWorldFiles::Dir(S.Folder); IFileManager::Get().MakeDirectory(*Dir, true); if (S.Name.Len()) FFileHelper::SaveStringToFile(S.Name, *(Dir / TEXT("mcunreal_name.txt"))); MCWorld_SetAllowCommands(Dir, N.AllowsCommands()); if (Draft.PackDir.Len()) { MCWorldFiles::CopyInto(Draft.PackDir, Dir / TEXT("datapacks")); Draft.Drop(); } GMCMenuJoinFolder = S.Folder; auto Go = [S] { GMCMenuScreen = EMCMenuScreen::Title; MCWorldServer_Start(S); };
	if (N.Type != N.OneBiome || Draft.FullBiome() == TEXT("minecraft:plains")) MCMenu_Wait(TEXT("createWorld.preparing"), Go); else MCWorldRepair_Create(S.Folder, ForHelper(N, S), [Go](bool bOk) { if (bOk) Go(); else UE_LOG(LogMCUnreal, Error, TEXT("WORLDS: the new world could not be written")); }); // the server has no line for a single biome
}
void OpenNew(const FMCNewWorld& Start = FMCNewWorld())
{
	Draft.Drop(); Draft = FDraft(); FMCNewWorldPages& W = GMCNewWorld; W.Page = W.Main; W.Create.SavesFolder = MCWorldFiles::Root(); W.Create.Open(Start); GMCMenuScreen = EMCMenuScreen::CreateWorld; auto Back = [] { GMCNewWorld.Page = FMCNewWorldPages::Main; };
	W.Create.OnCreate = [] { const bool bNew = Draft.Tries.ContainsByPredicate([](const FMCExpPack& P) { return Draft.On.Contains(P.Id); }); if (!GMCNewWorld.Create.bRecreated || !bNew || GMCNewWorld.Create.World.Shows()) Make(); else MCWorldRepair_Confirm(Say(TEXT("selectWorld.warning.experimental.title")), Say(TEXT("selectWorld.warning.experimental.question")), TEXT("gui.yes"), TEXT("gui.no"), [](bool bYes) { if (bYes) Make(); }); };
	W.Create.OnCancel = [] { const TFunction<void()> To = Draft.RealmBack; Draft.Drop(); Draft = FDraft(); GMCMenuScreen = !To && GMCMenuWorldScreen.AllWorlds.Num() ? EMCMenuScreen::WorldList : EMCMenuScreen::Title; if (To) To(); };
	W.Create.OnGameRules = [Back] { FMCGameRulesScreen& P = GMCNewWorld.RulesPage; P.Open(false); P.Preset(Draft.Rules); P.OnDone = [Back](const TMap<FString, FString>& Now) { Draft.Rules = Now; Back(); }; P.OnCancel = Back; GMCNewWorld.Page = FMCNewWorldPages::Rules; };
	W.Create.OnCustomise = [Back] { FMCNewWorldPages& P = GMCNewWorld; if (P.Create.World.Type == FMCNewWorld::Flat) { P.FlatPage.OnDone = [](const FMCFlatWorld& F) { Draft.Flat = F; }; P.FlatPage.Open(Draft.FlatOrUsual()); P.Page = P.Flat; return; } P.BiomePage.Open(Draft.Biome); P.BiomePage.OnDone = [Back](const FString& B) { Draft.Biome = B; Back(); }; P.BiomePage.OnCancel = Back; P.Page = P.Biome; };
	W.Create.OnExperiments = [Back] { FillTries(); FMCExperimentsScreen& P = GMCNewWorld.TriesPage; P.Open(Draft.Tries); P.OnDone = [](const TArray<FMCExpPack>& On) { TArray<FString> Ids; if (Draft.On.Contains(Vanilla)) Ids.Add(Vanilla); for (const FMCExpPack& E : On) Ids.Add(E.Id); GMCNewWorld.Page = FMCNewWorldPages::Main; Try(Ids, false); }; P.OnCancel = Back; GMCNewWorld.Page = FMCNewWorldPages::Tries; }; W.Create.OnDataPacks = [] { OpenPacks(); };
}
void Again(const FString& Folder, const FMCRecreateData& Old) // a new world like an old one
{
	FMCNewWorld N; N.Name = Old.Name.IsEmpty() ? Folder : Old.Name; N.Seed = Old.Seed; N.Difficulty = FMath::Clamp(Old.Difficulty, 0, 3); N.bStructures = Old.bStructures; N.bChest = Old.bBonusChest; N.Commands = Old.bAllowCommands; N.Mode = Old.bHardcore ? N.Hardcore : Old.GameMode == TEXT("creative") ? N.Creative : N.Survival; for (int32 T = 0; T < 6; ++T) if (Old.LevelType == Prefix + N.TypeName(T)) N.Type = T; OpenNew(N); GMCNewWorld.Create.bRecreated = true; if (N.Type == N.Flat) Draft.Flat = FMCFlatWorld::ReadAgain(Old.Extra); if (N.Type == N.OneBiome) Draft.Biome = Old.Extra;
	for (const auto& R : Old.GameRules) { FString Id = R.Key; Id.RemoveFromStart(Prefix); Draft.Rules.Add(Id, R.Value); } IPlatformFile& Disk = IPlatformFile::GetPlatformPhysical(); const FString From = MCWorldFiles::Dir(Folder) / TEXT("datapacks"); TArray<FString> Names; Disk.IterateDirectory(*From, [&](const TCHAR* P, bool) { if (const FString One = FPaths::GetCleanFilename(P); One != TEXT("bukkit")) Names.Add(One); return true; }); for (const FString& One : Names) if (Disk.DirectoryExists(*(From / One))) Disk.CopyDirectoryTree(*(Draft.Dir() / One), *(From / One), true); else Disk.CopyFile(*(Draft.Dir() / One), *(From / One)); // "bukkit": the test server's own
	FillTries(); const TArray<FMCPackScreen::FPack> All = AllPacks(); const TArray<FString> On = Old.EnabledPacks.FilterByPredicate([&](const FString& Id) { return All.ContainsByPredicate([&](const auto& P) { return P.Id == Id; }); }); if (On.Num()) Use(On);
}
const FMCWorldListScreen::FEntry* Chosen() { const FMCWorldListScreen& S = GMCMenuWorldScreen; return S.Worlds.IsValidIndex(S.Selected) ? &S.Worlds[S.Selected] : nullptr; }
void Change(const FMCWorldListScreen::FEntry& E) // the page that changes a world
{
	if (MCWorldFiles::InUse(E.Folder)) { MCWorldRepair_AccessFailure(E.Folder); MCMenu_FillWorldList(); return; } FMCEditWorldScreen& P = GMCNewWorld.Edit; const FString Folder = E.Folder, Name = E.Title(), Dir = MCWorldFiles::Dir(Folder), Icon = Dir / TEXT("icon.png"); GMCNewWorld.bBackup = false; P.HasIcon = [Icon] { return FPaths::FileExists(Icon); }; P.Open(Folder, Name); P.ResetIconAction = [Icon] { IFileManager::Get().Delete(*Icon, false, true, true); }; P.OpenFolderAction = [Dir] { FPlatformProcess::ExploreFolder(*Dir); }; P.CancelAction = [] { MCMenu_EnterWorldList(); };
	P.BackupAction = [Folder] { MCWorldRepair_Backup(Folder, [](bool) { MCMenu_EnterWorldList(); }); }; P.OpenBackupFolderAction = [] { const FString At = MCWorldFiles::Dir(TEXT("backups")); IFileManager::Get().MakeDirectory(*At, true); FPlatformProcess::ExploreFolder(*At); }; P.SaveAction = [Folder](const FString& New) { if (!MCWorldFiles::Rename(Folder, New)) UE_LOG(LogMCUnreal, Warning, TEXT("WORLDS: %s could not be renamed"), *Folder); MCMenu_EnterWorldList(); };
	P.OptimizeAction = [Folder, Name] { FMCBackupConfirmScreen& B = GMCNewWorld.Backup; B.Open(GMCNewWorld.Edit.GuiW, GMCNewWorld.Edit.GuiH, Say(TEXT("optimizeWorld.confirm.title")), Say(TEXT("optimizeWorld.confirm.description")), Say(TEXT("optimizeWorld.confirm.proceed")), true); B.CancelAction = [] { GMCNewWorld.bBackup = false; }; B.ProceedAction = [Folder, Name](bool bBackup, bool bErase) { GMCNewWorld.bBackup = false; MCWorldRepair_Optimize(Folder, Name, bBackup, bErase, [] { MCMenu_EnterWorldList(); }); }; GMCNewWorld.bBackup = true; }; GMCMenuScreen = EMCMenuScreen::EditWorld;
}
const bool bForRealms = (MCRealms_CreatePage() = [](TFunction<void(const FMCRealmsNewWorld&)> Create, TFunction<void()> Cancel) { MCMenu_Wait(TEXT("createWorld.preparing"), [Create, Cancel] { OpenNew(); Draft.ForRealm = Create; Draft.RealmBack = Cancel; }); }, true);
}
void FMCNewWorldPages::LeavePacks() { if (!PacksPage.Escape()) Try(PacksPage.Chosen(), true); }
void MCMenu_FillWorldList() { FMCWorldListScreen& S = GMCMenuWorldScreen; if (!MCWorldFiles::All(S.AllWorlds)) { GMCMenuError.Title = Say(TEXT("selectWorld.unable_to_load")); GMCMenuError.Message = Say(TEXT("selectWorld.load_folder_access")); GMCMenuError.OnCancel = [] { GMCMenuErrorOpen = false; }; GMCMenuErrorOpen = true; } S.bLoading = false; S.Refilter(); }
void MCMenu_EnterWorldList() { MCMenu_FillWorldList(); GMCMenuScreen = EMCMenuScreen::WorldList; }
void MCWorldMenu_New() { MCMenu_Wait(TEXT("createWorld.preparing"), [] { OpenNew(); }); }
void MCWorldMenu_Tick() { if (GMCMenuScreen == EMCMenuScreen::CreateWorld && GMCNewWorld.Page == FMCNewWorldPages::Packs) if (const double Now = FPlatformTime::Seconds(); Now >= Draft.LookAt) { if (Draft.LookAt > 0) GMCNewWorld.PacksPage.Refresh(AllPacks()); Draft.LookAt = Now + 1; } if (GMCNewWorld.Page == FMCNewWorldPages::Flat && !GMCNewWorld.FlatPage.bOpen) GMCNewWorld.Page = FMCNewWorldPages::Main; } // packs that were put into the folder show up
void MCMenu_OpenWorld(const FString& Folder, TFunction<void()> OnCancel) { MCWorldRepair_OpenWorld(Folder, [Folder](bool bSafe) { FMCWorldStart S; S.Folder = GMCMenuJoinFolder = Folder; S.bSafe = bSafe; FMCWorldListScreen::FEntry E; if (MCWorldFiles::Read(Folder, E)) { S.Mode = E.GameMode; S.Difficulty = E.Difficulty; S.Hardcore = E.bHardcore; } S.Name = E.Title(); GMCMenuScreen = EMCMenuScreen::Title; MCWorldServer_Start(S); }, MoveTemp(OnCancel)); }
void MCWorldMenu_Do(FMCWorldListScreen::EAction What)
{
	using A = FMCWorldListScreen::EAction; const FMCWorldListScreen::FEntry* Is = Chosen(); const FMCWorldListScreen::FEntry E = Is ? *Is : FMCWorldListScreen::FEntry(); if (What == A::Back || What == A::Close) GMCMenuScreen = EMCMenuScreen::Title; else if (What == A::Create) MCWorldMenu_New(); if (!Is) return; switch (What)
	{
	case A::Join: MCMenu_OpenWorld(E.Folder, [] { MCMenu_EnterWorldList(); }); break; case A::Edit: Change(E); break;
	case A::Delete: MCWorldRepair_Confirm(Say(TEXT("selectWorld.deleteQuestion")), MCPlainText(MCLang(TEXT("selectWorld.deleteWarning"), { E.Title() })), TEXT("selectWorld.deleteButton"), TEXT("gui.cancel"), [Folder = E.Folder](bool bYes) { if (bYes && !MCWorldFiles::Delete(Folder)) MCWorldRepair_DeleteFailure(Folder); MCMenu_EnterWorldList(); }); break;
	case A::Recreate: MCWorldRepair_Recreate(E.Folder, [Folder = E.Folder](const FMCRecreateData* Old) { if (!Old) MCWorldRepair_Notice(Say(TEXT("selectWorld.recreate.error.title")), Say(TEXT("selectWorld.recreate.error.text")), TEXT("gui.back"), [] {}); else if (!Old->bOldCustomized) Again(Folder, *Old); else MCWorldRepair_Confirm(Say(TEXT("selectWorld.recreate.customized.title")), Say(TEXT("selectWorld.recreate.customized.text")), TEXT("gui.proceed"), TEXT("gui.cancel"), [Folder, Data = *Old](bool bYes) { if (bYes) Again(Folder, Data); }); }); break; default: break;
	}
}
