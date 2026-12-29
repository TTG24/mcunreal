#include "Gui/MCCreateWorldScreen.h"
#include "Gui/MCGuiDraw.h"
#include "Gui/MCWorldRepair.h"
#include "HAL/FileManager.h"
#include "Misc/Paths.h"
#include "Player/MCOptions.h"

namespace
{
const TCHAR* const Hard[] = { TEXT("peaceful"), TEXT("easy"), TEXT("normal"), TEXT("hard") }; FString Say(const FString& Key) { return MCLang(*Key); } FString Pair(const TCHAR* Name, const FString& Value) { return MCLang(TEXT("options.generic_value"), { MCLang(Name), Value }); } FString OnOff(bool b) { return MCLang(b ? TEXT("options.on") : TEXT("options.off")); } constexpr int32 Wide = 210;
}
const TCHAR* FMCNewWorld::ModeName() const { static const TCHAR* const All[] = { TEXT("survival"), TEXT("hardcore"), TEXT("creative"), TEXT("spectator") }; return All[PlayedMode()]; }
const TCHAR* FMCNewWorld::TypeName(int32 T) { static const TCHAR* const All[] = { TEXT("normal"), TEXT("flat"), TEXT("large_biomes"), TEXT("amplified"), TEXT("single_biome_surface"), TEXT("debug_all_block_states") }; return All[FMath::Clamp(T, 0, 5)]; }
FString MCWorld_FreeFolder(const FString& Dir, const FString& Name)
{
	constexpr int32 Longest = 255; IFileManager& Files = IFileManager::Get(); Files.MakeDirectory(*Dir, true); FString Base = Name.TrimStartAndEnd(); if (Base.IsEmpty()) Base = MCLang(TEXT("selectWorld.newWorld")); for (TCHAR& C : Base) if (C < ' ' || FCString::Strchr(TEXT("/\\`?*<>|\":."), C)) C = '_';
	const FString First = Base.ToUpper(); bool bTaken = false; for (const TCHAR* R : { TEXT("CON"), TEXT("PRN"), TEXT("AUX"), TEXT("NUL"), TEXT("COM"), TEXT("CLOCK$") }) bTaken |= First == R; if (First.Len() == 4 && (First.StartsWith(TEXT("COM")) || First.StartsWith(TEXT("LPT")))) bTaken |= First[3] >= '1' && First[3] <= '9'; if (bTaken) Base = TEXT("_") + Base + TEXT("_"); // names that Windows keeps for itself
	int32 Count = 0, At; if (Base.EndsWith(TEXT(")")) && (At = Base.Find(TEXT(" ("), ESearchCase::CaseSensitive, ESearchDir::FromEnd)) >= 0) if (const FString N = Base.Mid(At + 2, Base.Len() - At - 3); N.Len() && N.Len() < 9 && N.IsNumeric()) { Count = FCString::Atoi(*N); Base.LeftInline(At); } // goes on counting where the name stopped
	for (;; ++Count) { const FString End = Count ? FString::Printf(TEXT(" (%d)"), Count) : FString(), Try = Base.Left(Longest - End.Len()) + End; if (!Files.DirectoryExists(*(Dir / Try))) return Try; }
}
void FMCCreateWorldScreen::Open(const FMCNewWorld& Start) { World = Start; if (World.Name.IsEmpty()) World.Name = MCLang(TEXT("selectWorld.newWorld")); bRecreated = false; Tab = 0; Focus = NameBox; bKeys = false; Name.Hint = MCLang(TEXT("selectWorld.enterName")); Seed.Hint = MCLang(TEXT("selectWorld.seedInfo")); Put(Name, World.Name); Put(Seed, World.Seed); TargetFolder = MCWorld_FreeFolder(SavesFolder, World.Name); }
int32 FMCCreateWorldScreen::Switches() const { return FMath::Max3(266, MCGui_Width(MCPlainText(MCLang(TEXT("selectWorld.mapFeatures")))), MCGui_Width(MCPlainText(MCLang(TEXT("selectWorld.bonusItems"))))); } // how far right the two switches stand
bool FMCCreateWorldScreen::Turns(int32 Id) const { return MCOptions_WheelCycles() && (Id == ModeB || Id == HardB || Id == CommandsB || Id == TypeB || Id == StructuresB || Id == ChestB); }
TArray<FMCFormPage::FPart> FMCCreateWorldScreen::Parts()
{
	const FMCNewWorld& O = World; const bool bShows = O.Shows(), bHard = O.IsHardcore(); const int32 X = (GuiW - Wide) / 2, X2 = (GuiW - FMath::Max(310, Switches() + 44)) / 2, Y = 24 + (GuiH - 174) / 6; TArray<FPart> R; if (Tab == 0)
	{
		const FString Mode = FString(TEXT("selectWorld.gameMode.")) + O.ModeName(), How = FString(TEXT("options.difficulty.")) + Hard[O.PlayedDifficulty()]; FPart N = Box(NameBox, Name, X + 1, Y + 13, 208); FMCTextRun Folder; Folder.Text = TargetFolder; Folder.bItalic = true; N.Button.TooltipText = MCRichArgs(TEXT("selectWorld.targetFolder"), { FMCRichText{ Folder } });
		R = { N, Button(ModeB, Pair(TEXT("selectWorld.gameMode"), Say(Mode)), X, Y + 41, Wide, !bShows, Mode + TEXT(".info")), Button(HardB, Pair(TEXT("options.difficulty"), Say(How)), X, Y + 69, Wide, !bHard, How + TEXT(".info")), Button(CommandsB, Pair(TEXT("selectWorld.allowCommands"), OnOff(O.AllowsCommands())), X, Y + 97, Wide, !bShows && !bHard, TEXT("selectWorld.allowCommands.info")) };
	}
	else if (Tab == 1) R = { Button(TypeB, Pair(TEXT("selectWorld.mapType"), Say(FString(TEXT("generator.minecraft.")) + O.TypeName(O.Type))), X2, Y, 150, true, O.Type == O.Amplified ? TEXT("generator.minecraft.amplified.info") : TEXT("")), Button(CustomB, MCLang(TEXT("selectWorld.customizeType")), X2 + 160, Y, 150, O.Type == O.Flat || O.Type == O.OneBiome), Box(SeedBox, Seed, X2, Y + 41, 308), Button(StructuresB, OnOff(O.HasStructures()), X2 + Switches(), Y + 73, 44, !bShows, TEXT("selectWorld.mapFeatures.info")), Button(ChestB, OnOff(O.HasChest()), X2 + Switches(), Y + 97, 44, !bShows && !bHard) };
	else { const int32 Y3 = 24 + (GuiH - 133) / 6; R = { Button(RulesB, MCLang(TEXT("selectWorld.gameRules")), X, Y3, Wide), Button(TriesB, MCLang(TEXT("selectWorld.experiments")), X, Y3 + 28, Wide), Button(PacksB, MCLang(TEXT("selectWorld.dataPacks")), X, Y3 + 56, Wide) }; }
	R.Add(Button(CreateB, MCLang(TEXT("selectWorld.create")), GuiW / 2 - 154, GuiH - 27, 150)); R.Add(Button(CancelB, MCLang(TEXT("gui.cancel")), GuiW / 2 + 4, GuiH - 27, 150)); return R;
}
void FMCCreateWorldScreen::Press(int32 Id, int32 By)
{
	auto Turn = [By](int32 At, int32 N) { return ((At + By) % N + N) % N; }; auto Run = [](const TFunction<void()>& F) { if (F) F(); }; switch (Id)
	{
	case ModeB: World.Mode = Turn(World.Mode, 3); break; case HardB: World.Difficulty = Turn(World.Difficulty, 4); break; case CommandsB: World.Commands = !World.AllowsCommands(); break; case TypeB: World.Type = Turn(World.Type, FMCBoxInput::Alt() ? 6 : 5); break; case StructuresB: World.bStructures = !World.bStructures; break; case ChestB: World.bChest = !World.bChest; break; // Alt also shows the world with every block
	case CustomB: Run(OnCustomise); break; case RulesB: Run(OnGameRules); break; case TriesB: Run(OnExperiments); break; case PacksB: Run(OnDataPacks); break; case CreateB: Run(OnCreate); break; case CancelB: Leave(); break; default: break;
	}
}
void FMCCreateWorldScreen::Typed(int32 Id) { if (Id == SeedBox) World.Seed = Seed.Value; else { World.Name = Name.Value; TargetFolder = MCWorld_FreeFolder(SavesFolder, World.Name); } }
void FMCCreateWorldScreen::Turn(int32 To) { if (To == Tab) return; MCUi_Mark(); Tab = To; Focus = -1; }
void FMCCreateWorldScreen::Draw(FMCGuiList& L, int32 W, int32 H, int32 Mx, int32 My, double NowMs)
{
	GuiW = Bar.GuiW = W; GuiH = H; L.Blur(W, H); L.Texture(TEXT("textures/gui/tab_header_background.png"), 0, 0, 0, 0, W, 24, 16, 16); L.Texture(TEXT("textures/gui/menu_background.png"), 0, 24, 0, 0, W, H, 32, 32); auto Text = [](const TCHAR* Key) { return MCPlainText(MCLang(Key)); }; Bar.Draw(L, { Text(TEXT("createWorld.tab.game.title")), Text(TEXT("createWorld.tab.world.title")), Text(TEXT("createWorld.tab.more.title")) }, Tab, Mx, My, NowMs);
	const int32 Y = 24 + (H - 174) / 6, X = (W - FMath::Max(310, Switches() + 44)) / 2; if (Tab == 0) L.String(Text(TEXT("selectWorld.enterName")), (W - Wide) / 2 + 1, Y, -1); if (Tab == 1) { L.String(Text(TEXT("selectWorld.enterSeed")), X, Y + 28, -1); L.String(Text(TEXT("selectWorld.mapFeatures")), X, Y + 78, -1); L.String(Text(TEXT("selectWorld.bonusItems")), X, Y + 102, -1); } L.Texture(TEXT("textures/gui/footer_separator.png"), 0, H - 35, 0, 0, W, 2, 32, 2); DrawParts(L, Mx, My, NowMs);
}
bool FMCCreateWorldScreen::Click(double Mx, double My, bool bShift) { if (const int32 T = Bar.At(Mx, My); T >= 0) { Turn(T); return true; } return FMCFormPage::Click(Mx, My, bShift); }
bool FMCCreateWorldScreen::Key(int32 Vk, bool bShift, bool bCtrl) { if (bCtrl && MCMenuKey::Tabs(Vk)) { Turn(MCMenuKey::Next(Tab, 3, bShift)); return true; } if (bCtrl && Vk >= '0' && Vk <= '9') { Turn(Vk == '0' ? 2 : FMath::Min(Vk - '1', 2)); return true; } return FMCFormPage::Key(Vk, bShift, bCtrl); }
