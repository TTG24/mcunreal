#include "Gui/MCWorldListScreen.h"
#include "Gui/MCGuiDraw.h"
#include "Gui/MCTooltip.h"
#include "Internationalization/Culture.h"
#include "Net/MCTagFile.h"

#include "Net/MCWorldServer.h"
namespace
{
using FEntry = FMCWorldListScreen::FEntry; using EKind = FMCWorldListScreen::EKind; constexpr int32 Red = 0xFF5555, Grey = 0x808080, NewLayout = 4899, StoredAs = 19133; // from NewLayout on the files of a world lie where they lie today
FMCRichText Say(const TCHAR* Key) { return MCPlainText(MCLang(Key)); } FMCRichText Ink(const FString& S, int32 C, bool bItalic = false) { FMCTextRun R; R.Text = S; R.bHasColor = true; R.Color = C; R.bItalic = bItalic; return { R }; } FString Version(const FEntry& E) { return E.VersionName.IsEmpty() ? MCLang(TEXT("selectWorld.versionUnknown")) : E.VersionName; }
bool OldLayout(const FEntry& E) { return E.Kind == EKind::Normal && E.SavedVersion < NewLayout; } bool Newer(const FEntry& E) { return E.MinecraftVersionId > MC264::DataVersion; }
const TCHAR* Trouble(const FEntry& E) { return E.Kind == EKind::Corrupted ? TEXT("recover_world.warning") : E.Kind == EKind::Symlink ? TEXT("symlink_warning.title") : E.bLocked ? TEXT("selectWorld.locked") : E.DataVersion != StoredAs ? TEXT("selectWorld.conversion") : E.Series != TEXT("main") ? TEXT("selectWorld.incompatible.info") : nullptr; } // why it cannot be played
bool Opens(const FEntry& E) { return E.Kind != EKind::Normal || !Trouble(E); }
FMCRichText About(const FEntry& E)
{
	if (const TCHAR* T = Trouble(E)) return Ink(MCLang(T, { Version(E) }), E.Kind == EKind::Normal ? Red : 0xFF0000); FMCRichText R = E.bHardcore ? Ink(MCLang(TEXT("gameMode.hardcore")), 0xFF0000) : Ink(MCLang(*(TEXT("gameMode.") + E.GameMode.ToLower())), Grey); auto Also = [&R](const TCHAR* Key, int32 C) { R.Append(Ink(TEXT(", "), Grey)); R.Append(Ink(MCLang(Key), C)); }; if (E.bCheats) Also(TEXT("selectWorld.commands"), Grey); if (E.bExperimental) Also(TEXT("selectWorld.experimental"), 0xFFFF55); Also(TEXT("selectWorld.version"), Grey); R.Append(Ink(TEXT(" ") + Version(E), Newer(E) ? Red : Grey, E.MinecraftVersionId < NewLayout)); return R;
}
FString When(const FEntry& E) { if (E.LastPlayedMs < 0) return E.Folder; static const FCulturePtr& Here = *new FCulturePtr(FInternationalization::Get().GetCulture(FPlatformMisc::GetDefaultLocale())); /* never destroyed: the engine is gone before our statics are */ return E.Folder + TEXT(" (") + FText::AsDateTime(FDateTime::FromUnixTimestamp(E.LastPlayedMs / 1000), EDateTimeStyle::Short, EDateTimeStyle::Short, FString(), Here).ToString() + TEXT(")"); }
}
void FMCWorldListScreen::Fit() { Search.X = GuiW / 2 - 100; Search.Y = 21; Search.W = 200; Search.H = 20; Search.Hint = MCLang(TEXT("gui.selectWorld.search")); List.Fit(GuiW, 49, GuiH - 60, 270, 36, Worlds.Num()); }
void FMCWorldListScreen::Refilter() { const FString Was = Worlds.IsValidIndex(Selected) ? Worlds[Selected].Folder : FString(); Worlds = AllWorlds.FilterByPredicate([this](const FEntry& E) { return Search.Value.IsEmpty() || E.Title().Contains(Search.Value) || E.Folder.Contains(Search.Value); }); Selected = Was.IsEmpty() ? -1 : Worlds.IndexOfByPredicate([&Was](const FEntry& E) { return E.Folder == Was; }); Fit(); List.Show(Selected); }
TArray<TPair<FMCWorldListScreen::EAction, FMCButton>> FMCWorldListScreen::Buttons() const
{
	struct FOne { EAction Does; const TCHAR* Key; const TCHAR* Old; int32 X, W; }; static const FOne All[] = { { EAction::Join, TEXT("selectWorld.select"), TEXT("play"), 0, 150 }, { EAction::Create, TEXT("selectWorld.create"), nullptr, 158, 150 }, { EAction::Edit, TEXT("selectWorld.edit"), TEXT("edit"), 0, 71 }, { EAction::Delete, TEXT("selectWorld.delete"), nullptr, 79, 71 }, { EAction::Recreate, TEXT("selectWorld.recreate"), TEXT("recreate"), 158, 71 }, { EAction::Back, TEXT("gui.back"), nullptr, 237, 71 } };
	const FEntry* E = Worlds.IsValidIndex(Selected) ? &Worlds[Selected] : nullptr; TArray<TPair<EAction, FMCButton>> R; for (const FOne& O : All)
	{
		const bool bOld = E && OldLayout(*E); const TCHAR* Key = O.Does != EAction::Join || !E ? O.Key : E->Kind == EKind::Corrupted ? TEXT("recover_world.button") : E->Kind == EKind::Symlink ? TEXT("symlink_warning.more_info") : bOld ? TEXT("selectWorld.upgrade_and_play") : O.Key; FMCButton B; B.X = GuiW / 2 - 154 + O.X; B.Y = GuiH - (O.W > 71 ? 52 : 28); B.W = O.W; B.Text = Say(Key); if (bOld && O.Old) B.TooltipKey = FString(TEXT("selectWorld.requiresFileFixingTooltip.")) + O.Old;
		switch (O.Does) { case EAction::Join: B.bActive = E && Opens(*E); break; case EAction::Edit: case EAction::Recreate: B.bActive = E && !Trouble(*E) && !bOld && !MCMenu_OwnServerRunning(); break; case EAction::Delete: B.bActive = E && !MCMenu_OwnServerRunning(); break; default: break; } R.Emplace(O.Does, B);
	}
	return R;
}

void FMCWorldListScreen::Row(FMCGuiList& L, int32 I, FIntPoint M, double NowMs)
{
	const FEntry& E = Worlds[I]; const int32 X = List.X() + 2, Y = List.Y(I) + 2, Tx = X + 35, Room = 231; const bool bOver = List.RowAt(M.X, M.Y) == I; const FMCRichText Said[] = { MCPlainText(E.Title()), Ink(When(E), Grey), About(E) }; const int32 Ys[] = { 1, 12, 21 }; for (int32 N = 0; N < 3; ++N) { FMCTextLine T; T.X = Tx; T.Y = Y + Ys[N]; T.W = T.MaxWidth = Room; T.Text = Said[N]; T.Draw(L, NowMs); if (bOver && M.X >= Tx && M.X < Tx + Room && M.Y >= T.Y && M.Y < T.Y + 9 && L.WidthOf(Said[N]) > Room) Tooltip = { Said[N] }; }
	L.Texture(E.IconKey.IsEmpty() ? FString(TEXT("textures/misc/unknown_server.png")) : E.IconKey, X, Y, 0, 0, 32, 32, 32, 32); if (!bOver) return; const bool bOn = M.X >= X && M.X < X + 32 && M.Y >= Y && M.Y < Y + 32, bStuck = Trouble(E) != nullptr, bNewer = !bStuck && Newer(E); auto Sign = [&](const TCHAR* Name) { L.Sprite(FString(TEXT("world_list/")) + Name + (bOn ? TEXT("_highlighted") : TEXT("")), X, Y, 32, 32); };
	L.Fill(X, Y, X + 32, Y + 32, 0xA0909090); if (bStuck || bNewer) Sign(TEXT("error")); if (E.Kind != EKind::Normal || bNewer || (!bStuck && E.MinecraftVersionId < NewLayout)) Sign(TEXT("marked_join")); else if (!bStuck) Sign(TEXT("join")); if (!bOn) return;
	if (bNewer) Tooltip = { Ink(MCLang(TEXT("selectWorld.tooltip.fromNewerVersion1")), Red), Ink(MCLang(TEXT("selectWorld.tooltip.fromNewerVersion2")), Red) }; else if (bStuck && E.Kind == EKind::Normal) { Tooltip.Reset(); MCGui_Split(Ink(MCLang(E.bLocked ? TEXT("selectWorld.locked") : E.DataVersion != StoredAs ? TEXT("selectWorld.conversion.tooltip") : TEXT("selectWorld.incompatible.tooltip")), Red), 175, Tooltip); }
}
void FMCWorldListScreen::Draw(FMCGuiList& L, int32 Mx, int32 My, double NowMs)
{
	Fit(); Tooltip.Reset(); L.Centered(Say(TEXT("selectWorld.title")), GuiW / 2, 8, -1); Search.bFocused = bTyping; Search.Draw(L, NowMs); List.Begin(L); if (bLoading) { static const TCHAR* const Dots[] = { TEXT("O o o"), TEXT("o O o"), TEXT("o o O"), TEXT("o O o") }; L.Centered(Say(TEXT("selectWorld.loading_list")), GuiW / 2, 64, -1); L.Centered(MCPlainText(Dots[(int64)NowMs / 300 % 4]), GuiW / 2, 73, 0xFF808080); }
	const int32 Over = List.RowAt(Mx, My); for (int32 I = 0; I < Worlds.Num(); ++I) if (List.Sees(I)) { if (I == Selected || I == Over) List.Mark(L, I, I == Selected && !bTyping); Row(L, I, FIntPoint(Mx, My), NowMs); } List.End(L); for (const auto& B : Buttons()) B.Value.Draw(L, Mx, My, NowMs);
}
FMCWorldListScreen::EAction FMCWorldListScreen::Click(int32 Mx, int32 My, bool bDouble)
{
	Fit(); if (List.Press(Mx, My)) return EAction::None; if (Mx >= Search.X && Mx < Search.X + Search.W && My >= Search.Y && My < Search.Y + Search.H) { bTyping = true; Search.Click(Mx, false); return EAction::None; } const int32 I = List.RowAt(Mx, My); if (I < 0) { for (const auto& B : Buttons()) if (B.Value.Hit(Mx, My)) return B.Key; return EAction::None; }
	bTyping = false; Selected = I; const int32 In = Mx - List.X() - 2, Down = My - List.Y(I) - 2; if (!Opens(Worlds[I]) || !(bDouble || (In >= 0 && In < 32 && Down >= 0 && Down < 32))) return EAction::None; MCUi_Mark(); return EAction::Join;
}
FMCWorldListScreen::EAction FMCWorldListScreen::Key(int32 Vk, bool bShift, bool bCtrl)
{
	if (Vk == MCMenuKey::Esc) return EAction::Close; const int32 By = MCMenuKey::Way(Vk); if (bTyping) { if (By > 0 || MCMenuKey::Tabs(Vk)) { if (!Worlds.Num()) return EAction::None; bTyping = false; Selected = FMath::Max(Selected, 0); List.Show(Selected); return EAction::SelectDown; } const FString Was = Search.Value; Search.KeyClip(Vk, bShift, bCtrl); if (Search.Value != Was) Refilter(); return EAction::None; }
	if (MCMenuKey::Presses(Vk)) return Worlds.IsValidIndex(Selected) && Opens(Worlds[Selected]) ? EAction::Join : EAction::None; if (!By) return EAction::None; Selected = List.Step(Selected, By); bTyping = Selected < 0 && By < 0; List.Show(Selected); return By > 0 ? EAction::SelectDown : EAction::SelectUp;
}
void FMCWorldListScreen::Char(TCHAR C) { const FString Was = Search.Value; Search.Char(C); if (Search.Value != Was) { bTyping = true; Refilter(); } }

bool MCWorldList_ReadLevelDat(const TArray<uint8>& Zipped, FMCWorldListScreen::FEntry& Out)
{
	FNbtTag Root; if (!MCTag_Load(Zipped, Root)) return false; auto In = [](const FNbtTag* T, const TCHAR* Key, ENbtType Type) { const FNbtTag* V = T ? T->Find(Key) : nullptr; return V && V->Type == Type ? V : nullptr; }; auto Whole = [&](const FNbtTag* T, const TCHAR* Key, int32 Else) { const FNbtTag* V = In(T, Key, ENbtType::Int); return V ? V->I : Else; }; auto Text = [&](const FNbtTag* T, const TCHAR* Key, const FString& Else) { const FNbtTag* V = In(T, Key, ENbtType::String); return V ? V->Str : Else; }; auto Yes = [&](const FNbtTag* T, const TCHAR* Key, bool bElse) { const FNbtTag* V = In(T, Key, ENbtType::Byte); return V ? V->B != 0 : bElse; };
	const FNbtTag* D = In(&Root, TEXT("Data"), ENbtType::Compound); Out.DataVersion = Whole(D, TEXT("version"), Out.DataVersion); if (!D || (Out.DataVersion != StoredAs && Out.DataVersion != StoredAs - 1)) return false; Out.SavedVersion = Whole(D, TEXT("DataVersion"), -1); Out.Name = Text(D, TEXT("LevelName"), Out.Name); const FNbtTag* Last = In(D, TEXT("LastPlayed"), ENbtType::Long); Out.LastPlayedMs = Last ? Last->L : 0;
	if (const FNbtTag* V = In(D, TEXT("Version"), ENbtType::Compound)) { Out.VersionName = Text(V, TEXT("Name"), MC_VERSION_NAME); Out.MinecraftVersionId = Whole(V, TEXT("Id"), Out.MinecraftVersionId); Out.Series = Text(V, TEXT("Series"), Out.Series); } else Out.MinecraftVersionId = 0; static const TCHAR* const Modes[] = { TEXT("survival"), TEXT("creative"), TEXT("adventure"), TEXT("spectator") }; const int32 Mode = Whole(D, TEXT("GameType"), 0); Out.GameMode = Modes[Mode >= 0 && Mode < 4 ? Mode : 0]; Out.bCheats = Yes(D, TEXT("allowCommands"), Mode == 1);
	if (const FNbtTag* S = In(D, TEXT("difficulty_settings"), ENbtType::Compound)) { Out.bHardcore = Yes(S, TEXT("hardcore"), false); Out.Difficulty = Text(S, TEXT("difficulty"), Out.Difficulty); } else { static const TCHAR* const Hard[] = { TEXT("peaceful"), TEXT("easy"), TEXT("normal"), TEXT("hard") }; const FNbtTag* Small = In(D, TEXT("Difficulty"), ENbtType::Byte); Out.Difficulty = Hard[FMath::Clamp(Small ? (int32)Small->B : Whole(D, TEXT("Difficulty"), 2), 0, 3)]; Out.bHardcore = Yes(D, TEXT("hardcore"), Out.bHardcore); }
	if (const FNbtTag* F = In(D, TEXT("enabled_features"), ENbtType::List)) for (const TUniquePtr<FNbtTag>& T : F->List) if (T && T->Type == ENbtType::String) { FString Id = T->Str; Id.RemoveFromStart(TEXT("minecraft:")); Out.bExperimental |= Id == TEXT("trade_rebalance") || Id == TEXT("redstone_experiments") || Id == TEXT("minecart_improvements"); } return true;
}
