#include "Gui/MCPackScreen.h"
#include "Dom/JsonObject.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Framework/Application/SlateApplication.h"
#include "Gui/MCFriendsExtra.h"
#include "Gui/MCGuiDraw.h"
#include "Gui/MCHud.h"
#include "Gui/MCTooltip.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformFileManager.h"
#include "HAL/PlatformProcess.h"
#include "Input/DragAndDrop.h"
#include "MCUnreal.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Net/MCServerPacks.h"
#include "Net/MCServerPinger.h"
#include "Net/MCZipFile.h"
#include "Player/MCOptions.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "Widgets/SLeafWidget.h"
#if PLATFORM_WINDOWS
#include "Windows/WindowsHWrapper.h"
#endif

namespace
{
using FPack = FMCPackScreen::FPack; constexpr int32 Grey = 0xFF808080; FMCRichText Say(const TCHAR* Key) { return MCPlainText(MCLang(Key)); } FMCRichText Ink(FMCRichText T, int32 C) { for (FMCTextRun& R : T) if (!R.bHasColor) { R.bHasColor = true; R.Color = C; } return T; }
FMCRichText From(FMCRichText T, const TCHAR* Key) { T = Ink(MoveTemp(T), 0x808080); T.Append(Ink(MCPlainText(TEXT(" (") + MCLang(Key) + TEXT(")")), 0xAAAAAA)); return T; } // where it comes from, behind what it says
const TCHAR* Trouble(FMCPackScreen::EFit F, bool bAsk) { switch (F) { case FMCPackScreen::Newer: return bAsk ? TEXT("pack.incompatible.confirm.new") : TEXT("pack.incompatible.new"); case FMCPackScreen::Older: return bAsk ? TEXT("pack.incompatible.confirm.old") : TEXT("pack.incompatible.old"); default: return bAsk ? TEXT("pack.incompatible.confirm.unknown") : TEXT("pack.incompatible.unknown"); } }
bool ReadPack(const FString& Name, const FString& Meta, bool bResource, FPack& Out) // what pack.mcmeta says of it
{
	TSharedPtr<FJsonObject> Root; const TSharedPtr<FJsonObject>* In = nullptr; if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Meta), Root) || !Root || !Root->TryGetObjectField(TEXT("pack"), In)) return false; const TSharedPtr<FJsonValue> About = (*In)->TryGetField(TEXT("description")); if (!About) return false;
	FString Json; FJsonSerializer::Serialize(About, FString(), TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Json)); const FMCRichText Said = MCStatus_ComponentFromJson(Json); Out.Id = TEXT("file/") + Name; Out.Title = MCPlainText(Name); Out.Description = bResource ? Ink(Said, 0x808080) : From(Said, TEXT("pack.source.world"));
	const TSharedPtr<FJsonObject>* F = nullptr; const TArray<TSharedPtr<FJsonValue>>* Wants = nullptr; TArray<FString> All; if (Root->TryGetObjectField(TEXT("features"), F) && (*F)->TryGetArrayField(TEXT("enabled"), Wants)) for (const auto& V : *Wants) if (FString Id; V && V->TryGetString(Id)) { Id.RemoveFromStart(TEXT("minecraft:")); if (Id != TEXT("vanilla")) All.AddUnique(Id); } Out.Features = FString::Join(All, TEXT(", "));
	int64 Lo = 0, Hi = 0; const int64 Now = (bResource ? 104ll : 129ll) << 32; Out.Fit = !MCPacks_Range(**In, bResource ? 64 : 81, true, false, Lo, Hi, nullptr, nullptr) ? FMCPackScreen::Unsure : Hi < Now ? FMCPackScreen::Older : Lo > Now ? FMCPackScreen::Newer : FMCPackScreen::Fits; return true;
}
bool HasLink(const FString& Path) // a pack may not point out of its folder
{
#if PLATFORM_WINDOWS
	auto IsLink = [](const TCHAR* P) { const DWORD A = ::GetFileAttributesW(*FPaths::ConvertRelativePathToFull(P)); return A != INVALID_FILE_ATTRIBUTES && (A & FILE_ATTRIBUTE_REPARSE_POINT); }; IPlatformFile& PF = FPlatformFileManager::Get().GetPlatformFile(); if (IsLink(*Path)) return true; if (!PF.FileExists(*(Path / TEXT("pack.mcmeta")))) return false;
	TArray<FString> Todo = { Path }; bool bFound = false; while (Todo.Num() && !bFound) PF.IterateDirectory(*FString(Todo.Pop()), [&](const TCHAR* Name, bool bDir) { bFound = IsLink(Name); if (bDir) Todo.Add(Name); return !bFound; }); return bFound;
#else
	return false;
#endif
}
FString Names(const TArray<FString>& Files) { return FString::JoinBy(Files, TEXT(", "), [](const FString& F) { return FPaths::GetCleanFilename(F); }); }

FMCPackScreen* DropTo = nullptr; uint64 DropFrame = 0; // the page that is open takes files that are dragged onto the window
class SMCDropArea : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(SMCDropArea) {} SLATE_END_ARGS()
	void Construct(const FArguments&) { SetVisibility(TAttribute<EVisibility>::CreateLambda([] { return Wanted() ? EVisibility::Visible : EVisibility::HitTestInvisible; })); }
	virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D::ZeroVector; } virtual int32 OnPaint(const FPaintArgs&, const FGeometry&, const FSlateRect&, FSlateWindowElementList&, int32 Layer, const FWidgetStyle&, bool) const override { return Layer; }
	virtual FReply OnDragOver(const FGeometry&, const FDragDropEvent&) override { return Wanted() ? FReply::Handled() : FReply::Unhandled(); }
	virtual FReply OnDrop(const FGeometry&, const FDragDropEvent& E) override { const TSharedPtr<FExternalDragOperation> D = E.GetOperationAs<FExternalDragOperation>(); if (!Wanted() || !D) return FReply::Unhandled(); DropTo->DropFiles(D->GetFiles()); return FReply::Handled(); }
private:
	static bool Wanted() { if (!DropTo || GFrameCounter - DropFrame > 5 || !FSlateApplication::IsInitialized()) return false; const TSharedPtr<FDragDropOperation> D = FSlateApplication::Get().GetDragDroppingContent(); return D && D->IsOfType<FExternalDragOperation>() && StaticCastSharedPtr<FExternalDragOperation>(D)->HasFiles(); }
};
void WatchDrops()
{
	static TWeakObjectPtr<UGameViewportClient> In; UGameViewportClient* Now = GEngine ? GEngine->GameViewport.Get() : nullptr; if (!Now || In.Get() == Now) return; In = Now; FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([](float) { if (UGameViewportClient* V = In.Get()) V->AddViewportWidgetContent(SNew(SMCDropArea), 9000); return false; })); // not while the window is being drawn
}
}
FPack MCPack_BuiltIn(const FString& Id, const FMCRichText& Title, const FString& About, bool bFeature) { FPack P; P.Id = Id; P.Title = Title; P.Description = From(MCPlainText(About), bFeature ? TEXT("pack.source.feature") : TEXT("pack.source.builtin")); P.bRequired = P.bBelow = Id == TEXT("vanilla"); return P; }
bool MCPack_Icon(const FString& Path, TArray<uint8>& Png) { if (IFileManager::Get().DirectoryExists(*Path)) return FFileHelper::LoadFileToArray(Png, *(Path / TEXT("pack.png")), FILEREAD_Silent); TArray<uint8> File; return FFileHelper::LoadFileToArray(File, *Path, FILEREAD_Silent) && FMCZipIn(File).Take(TEXT("pack.png"), Png); }
void MCPack_ListDataFolder(const FString& Dir, TArray<FPack>& Out, bool bResource)
{
	IFileManager::Get().IterateDirectoryStat(*Dir, [&](const TCHAR* Path, const FFileStatData& Now)
	{
		struct FKnown { FDateTime Time; int64 Size = -1; FString Meta; }; static TMap<FString, FKnown> Zips; const FString Name = FPaths::GetCleanFilename(Path); FString Meta; if (Now.bIsDirectory) FFileHelper::LoadFileToString(Meta, *(FString(Path) / TEXT("pack.mcmeta")), FFileHelper::EHashOptions::None, FILEREAD_Silent); else if (Name.EndsWith(TEXT(".zip")))
		{
			FKnown& K = Zips.FindOrAdd(Path); if (K.Size != Now.FileSize || K.Time != Now.ModificationTime) { TArray<uint8> File, Text; K.Meta.Reset(); if (!FFileHelper::LoadFileToArray(File, Path, FILEREAD_Silent)) return true; K.Size = Now.FileSize; K.Time = Now.ModificationTime; if (FMCZipIn(File).Take(TEXT("pack.mcmeta"), Text)) FFileHelper::BufferToString(K.Meta, Text.GetData(), Text.Num()); } Meta = K.Meta; // a big file is not read again every second
		}
		if (FPack P; Meta.Len() && ReadPack(Name, Meta, bResource, P)) { if (bResource) P.IconPath = TEXT("pack:") + FString(Path); Out.Add(MoveTemp(P)); } return true;
	});
}
void MCPacks_Want(const FString& Id, bool bOn) { TArray<FString> Ids = MCPacks_Selected(); if (Ids.Contains(Id) == bOn) return; if (!bOn) Ids.Remove(Id); else { if (!Ids.Contains(TEXT("vanilla"))) Ids.Insert(TEXT("vanilla"), 0); Ids.Add(Id); } GMCOptions.Strings.Add(TEXT("resourcePacks"), MCPacks_ListText(Ids)); GMCOptions.Save(FPaths::ProjectSavedDir() / TEXT("options.txt")); }

void FMCPackScreen::Reset() { Over.Reset(); Search.Value.Reset(); Search.Cursor = Search.Highlight = Search.DisplayPos = 0; Seen.Reset(); NextLook = 0; Side = 1; On = -1; for (FMCRowList& R : Lists) R.At = 0; }
void FMCPackScreen::Open(const TArray<FPack>& In, const TArray<FPack>& InUse) { Reset(); bResource = false; Title = Say(TEXT("dataPack.title")); Available = In; Selected = InUse; }
void FMCPackScreen::Open()
{
	Reset(); bResource = true; Title = Say(TEXT("resourcePack.title")); PackDir = FPaths::ProjectSavedDir() / TEXT("resourcepacks"); IFileManager::Get().MakeDirectory(*PackDir, true); Selected = { MCPack_BuiltIn(TEXT("vanilla"), Say(TEXT("resourcePack.vanilla.name")), MCLang(TEXT("resourcePack.vanilla.description"))) };
	Available = { MCPack_BuiltIn(TEXT("programmer_art"), Say(TEXT("resourcePack.programmer_art.name")), TEXT("The classic look of Minecraft")), MCPack_BuiltIn(TEXT("high_contrast"), Say(TEXT("resourcePack.high_contrast.name")), TEXT("Enhances the UI contrast of Minecraft")) }; for (FPack& P : Available) P.IconPath = TEXT("pack:") + FPaths::ProjectContentDir() / TEXT("MCUnreal/ResourcePacks") / P.Id + TEXT(".zip");
	TArray<FPack> Found; MCPack_ListDataFolder(PackDir, Found, true); Found.Sort([](const FPack& A, const FPack& B) { return A.Id < B.Id; }); Available.Append(MoveTemp(Found));
}
void FMCPackScreen::Refresh(TArray<FPack> All)
{
	const FString Was = Packs(Side).IsValidIndex(On) ? Packs(Side)[On].Id : FString(); TArray<FPack> Use; for (const FPack& P : Selected) if (const int32 I = All.IndexOfByPredicate([&P](const FPack& Q) { return Q.Id == P.Id; }); I >= 0) { Use.Add(All[I]); All.RemoveAt(I); } Selected = MoveTemp(Use); Available = MoveTemp(All); On = Packs(Side).IndexOfByPredicate([&Was](const FPack& P) { return P.Id == Was; });
}
TArray<FString> FMCPackScreen::Chosen() const { TArray<FString> Ids; for (const FPack& P : Selected) Ids.Add(P.Id); return Ids; }
void FMCPackScreen::Choose(const TArray<FString>& Ids) { for (const FString& Id : Ids) if (const int32 I = Available.IndexOfByPredicate([&Id](const FPack& P) { return P.Id == Id; }); I >= 0) { Selected.Insert(Available[I], 0); Available.RemoveAt(I); } }
void FMCPackScreen::Look(double NowMs) // once a second: has something changed in the folder?
{
	DropTo = this; DropFrame = GFrameCounter; WatchDrops(); if (!bResource || NowMs < NextLook) return; NextLook = NowMs + 1000; FString Now(TEXT(".")); IFileManager::Get().IterateDirectoryStat(*PackDir, [&Now](const TCHAR* Name, const FFileStatData& S) { Now += FString::Printf(TEXT("%s|%lld|%lld\n"), Name, S.FileSize, S.ModificationTime.GetTicks()); return true; });
	const bool bNew = Seen.Len() && Seen != Now; Seen = MoveTemp(Now); if (bNew) { FMCPackScreen Fresh; Fresh.Open(); TArray<FPack> All = MoveTemp(Fresh.Selected); All.Append(MoveTemp(Fresh.Available)); Refresh(MoveTemp(All)); }
}
template <typename T> T& FMCPackScreen::Ask(const TCHAR* Key) { const TSharedRef<T> N = MakeShared<T>(); N->FMCNotice::Open(GuiW, GuiH); N->Title = Say(Key); Over = N; return *N; }
bool FMCPackScreen::Escape() { const bool bWas = Over.IsValid(); Over.Reset(); return bWas; }

bool FMCPackScreen::Can(int32 S, int32 I, EPart P) const { if (S == 0) return P == Take; return P == Drop ? !Selected[I].bRequired : P == Up ? I > 0 : P == Down && I + 1 < Selected.Num(); }
FMCPackScreen::EPart FMCPackScreen::PartAt(int32 S, FIntPoint In) { return In.X < 0 || In.Y < 0 || In.X >= 32 || In.Y >= 32 ? None : S == 0 ? Take : In.X < 16 ? Drop : In.Y < 16 ? Up : Down; }
void FMCPackScreen::Do(int32 S, int32 I, EPart P)
{
	if (!Packs(S).IsValidIndex(I) || !Can(S, I, P)) return; if (P == Up || P == Down) { const int32 To = I + (P == Up ? -1 : 1); Selected.Swap(I, To); On = To; return; }
	const FString Id = Packs(S)[I].Id; auto Move = [this, S, Id] { TArray<FPack>& Out = Packs(S); const int32 At = Out.IndexOfByPredicate([&Id](const FPack& Q) { return Q.Id == Id; }); if (At < 0) return; const FPack One = Out[At]; Out.RemoveAt(At); TArray<FPack>& To = Packs(1 - S); To.Insert(One, One.bBelow ? To.Num() : 0); On = -1; }; if (P == Drop || Packs(S)[I].Fit == Fits) { Move(); return; }
	FMCConfirmScreen& C = Ask<FMCConfirmScreen>(TEXT("pack.incompatible.confirm.title")); C.Message = Say(Trouble(Packs(S)[I].Fit, true)); C.Callback = [this, Move](bool bYes) { Over.Reset(); if (bYes) Move(); };
}
void FMCPackScreen::DropFiles(const TArray<FString>& Files) { if (Over || !Files.Num() || PackDir.IsEmpty()) return; FMCConfirmScreen& C = Ask<FMCConfirmScreen>(TEXT("pack.dropConfirm")); C.Message = MCPlainText(Names(Files)); C.Callback = [this, Files](bool bYes) { Over.Reset(); if (bYes) Copy(Files); }; }
void FMCPackScreen::Copy(const TArray<FString>& Files)
{
	IPlatformFile& PF = FPlatformFileManager::Get().GetPlatformFile(); TArray<FString> Good, Bad; for (FString F : Files)
	{
		FPaths::NormalizeDirectoryName(F); if (HasLink(F)) { FMCNoticeWithLinkScreen& N = Ask<FMCNoticeWithLinkScreen>(TEXT("symlink_warning.title.pack")); for (FMCTextRun& R : N.Title) R.bBold = true; N.Message = MCPlainText(MCLang(TEXT("symlink_warning.message.pack"), { MCLinks::SymlinkHelp })); N.Uri = MCLinks::SymlinkHelp; N.OnOpen = [] { FPlatformProcess::LaunchURL(MCLinks::SymlinkHelp, nullptr, nullptr); }; N.OnBack = [this] { Over.Reset(); }; return; }
		(PF.DirectoryExists(*F) ? PF.FileExists(*(F / TEXT("pack.mcmeta"))) : PF.FileExists(*F) && F.EndsWith(TEXT(".zip"), ESearchCase::CaseSensitive)) ? Good.Add(F) : Bad.Add(F);
	}
	PF.CreateDirectoryTree(*PackDir); bool bFailed = false; for (const FString& F : Good) { const FString To = PackDir / FPaths::GetCleanFilename(F); const bool bDir = PF.DirectoryExists(*F), bInside = bDir && FPaths::IsUnderDirectory(FPaths::ConvertRelativePathToFull(To), FPaths::ConvertRelativePathToFull(F)); if (bInside || PF.FileExists(*To) || PF.DirectoryExists(*To) || !(bDir ? PF.CopyDirectoryTree(*To, *F, false) : PF.CopyFile(*To, *F))) { bFailed = true; UE_LOG(LogMCUnreal, Warning, TEXT("The pack %s could not be copied"), *F); } }
	if (bFailed) GMCHud.Toasts.AddSystemToast(MCToastId::PackCopyFailure, Say(TEXT("pack.copyFailure")), MCPlainText(PackDir), -1.0); NextLook = 0; if (Bad.Num()) { FMCAlertScreen& A = Ask<FMCAlertScreen>(TEXT("pack.dropRejected.title")); A.Message = MCPlainText(MCLang(TEXT("pack.dropRejected.message"), { Names(Bad) })); A.Callback = A.OnClose = [this] { Over.Reset(); }; }
}

void FMCPackScreen::Layout(int32 W, int32 H)
{
	GuiW = W; GuiH = H; Search.X = W / 2 - 100; Search.Y = 30; Search.W = 200; Search.H = 15; Search.Hint = MCLang(TEXT("gui.packSelection.search")); for (int32 S = 0; S < 2; ++S) { Shown[S].Reset(); const TArray<FPack>& All = Packs(S); for (int32 I = 0; I < All.Num(); ++I) if (Search.Value.IsEmpty() || All[I].Id.Contains(Search.Value) || MCTextString(All[I].Title).Contains(Search.Value) || MCTextString(All[I].Description).Contains(Search.Value)) Shown[S].Add(I); FMCRowList& R = Lists[S]; R.PaneW = 200; R.Left = W / 2 + (S ? 15 : -215); R.Fit(W, 49, H - 33, 196, 36, Shown[S].Num(), 13); }
}
TArray<FMCButton> FMCPackScreen::Buttons() const { FMCButton A, B; A.X = GuiW / 2 - 154; B.X = GuiW / 2 + 4; A.Y = B.Y = GuiH - 27; A.W = B.W = 150; A.Text = Say(TEXT("pack.openFolder")); A.TooltipKey = TEXT("pack.folderInfo"); B.Text = Say(TEXT("gui.done")); B.bActive = Selected.Num() > 0; return { A, B }; }
void FMCPackScreen::Row(FMCGuiList& L, int32 S, int32 I, int32 RowY, FIntPoint M)
{
	const FPack& P = Packs(S)[I]; const int32 Bar = Lists[S].Most() ? 6 : 0, X = Lists[S].X() + 2, Y = RowY + 2, End = X + 196 - Bar; const bool bMark = (Side == S && On == I) || (M.X >= X && M.X < End && M.Y >= Y && M.Y < Y + 36), bWrong = P.Fit != Fits; if (bWrong) L.Fill(X - 1, Y - 1, End + 1, Y + 33, 0xFF770000); L.Texture(P.IconPath.IsEmpty() ? FString(TEXT("textures/misc/unknown_pack.png")) : P.IconPath, X, Y, 0, 0, 32, 32, 32, 32);
	if (bMark) { const EPart In = PartAt(S, M - FIntPoint(X, Y)); static const TPair<EPart, const TCHAR*> Signs[] = { { Take, TEXT("select") }, { Drop, TEXT("unselect") }, { Up, TEXT("move_up") }, { Down, TEXT("move_down") } }; L.Fill(X, Y, X + 32, Y + 32, 0xA0909090); for (const auto& Sign : Signs) if (Can(S, I, Sign.Key)) L.Sprite(FString(TEXT("transferable_list/")) + Sign.Value + (In == Sign.Key ? TEXT("_highlighted") : TEXT("")), X, Y, 32, 32); }
	L.String(bMark && bWrong ? Say(TEXT("pack.incompatible")) : P.Title, X + 34, Y + 1, -1); TArray<FMCRichText> Lines; MCGui_Split(bMark && bWrong ? Say(Trouble(P.Fit, false)) : P.Description, 157 - Bar, Lines); for (int32 N = 0; N < FMath::Min(2, Lines.Num()); ++N) L.String(Lines[N], X + 34, Y + 12 + 10 * N, Grey);
}
void FMCPackScreen::Draw(FMCGuiList& L, int32 Mx, int32 My, double NowMs)
{
	Look(NowMs); if (const TSharedPtr<FMCNotice> N = Over) { N->GuiW = GuiW; N->GuiH = GuiH; N->DrawParts(L, Mx, My, NowMs); return; } Layout(GuiW, GuiH); L.Centered(Title, GuiW / 2, 4, -1); L.Centered(Ink(Say(TEXT("pack.dropInfo")), 0xAAAAAA), GuiW / 2, 17, -1); Search.bFocused = true; Search.Draw(L, NowMs);
	for (int32 S = 0; S < 2; ++S) { const FMCRowList& R = Lists[S]; FMCRichText Head = Say(S ? TEXT("pack.selected.title") : TEXT("pack.available.title")); for (FMCTextRun& T : Head) T.bBold = T.bUnderlined = true; R.Begin(L); L.Centered(Head, R.X() + 2 + (R.Most() ? 95 : 98), R.HeadY() + 4, -1); const bool bIn = My >= R.Top && My < R.Bottom; for (int32 N = 0; N < Shown[S].Num(); ++N) if (R.Sees(N)) Row(L, S, Shown[S][N], R.Y(N), bIn ? FIntPoint(Mx, My) : FIntPoint(-1000, -1000)); R.End(L); }
	for (const FMCButton& B : Buttons()) B.Draw(L, Mx, My, NowMs);
}
FMCPackScreen::EAction FMCPackScreen::Click(int32 Mx, int32 My)
{
	if (const TSharedPtr<FMCNotice> N = Over) { if (N->Click(Mx, My)) MCUi_Click(); return EAction::None; } for (FMCRowList& R : Lists) if (R.Press(Mx, My)) return EAction::None; if (Mx >= Search.X && Mx < Search.X + Search.W && My >= Search.Y && My < Search.Y + Search.H) { Search.Click(Mx, false); return EAction::None; }
	for (int32 S = 0; S < 2; ++S) if (const int32 N = Lists[S].RowAt(Mx, My); N >= 0) { Side = S; On = Shown[S][N]; Do(S, On, PartAt(S, FIntPoint(Mx - Lists[S].X() - 2, My - Lists[S].Y(N) - 2))); return EAction::None; } const TArray<FMCButton> B = Buttons(); if (B[0].Hit(Mx, My)) { if (OnOpenFolder) OnOpenFolder(); return EAction::OpenFolder; } if (!B[1].Hit(Mx, My)) return EAction::None; if (OnDone) OnDone(Chosen()); return EAction::Done;
}
void FMCPackScreen::Wheel(double By) { if (!Over) for (FMCRowList& R : Lists) R.Wheel(By); }
void FMCPackScreen::Char(TCHAR C) { if (!Over) Search.Char(C); }
void FMCPackScreen::Key(int32 Vk, bool bShift, bool bCtrl)
{
	const int32 By = MCMenuKey::Way(Vk); if (const TSharedPtr<FMCNotice> N = Over) { if (Vk == MCMenuKey::Esc) Escape(); else N->Key(By > 0 ? MCMenuKey::Down : By < 0 ? MCMenuKey::Up : Vk, bShift); return; } if (MCMenuKey::Tabs(Vk)) { Side = 1 - Side; On = -1; return; } if (Vk == MCMenuKey::Enter) { Do(Side, On, Side ? Drop : Take); return; } if (!By) { Search.KeyClip(Vk, bShift, bCtrl); return; }
	if (bShift) { Do(Side, On, By < 0 ? Up : Down); return; } const TArray<int32>& All = Shown[Side]; if (!All.Num()) return; const int32 At = FMath::Clamp(All.Find(On) + By, 0, All.Num() - 1); On = All[At]; Lists[Side].Show(At);
}
