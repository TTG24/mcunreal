#include "Gui/MCWorldRepair.h"
#include "Gui/MCGuiDraw.h"
#include "Gui/MCHud.h"
#include "Gui/MCLoadingScreens.h"
#include "Gui/MCMainMenu.h"
#include "Gui/MCOptimizeWorldScreen.h"
#include "Gui/MCRichText.h"
#include "Gui/MCTooltip.h"
#include "HAL/PlatformFileManager.h"
#include "HAL/PlatformMisc.h"
#include "HAL/PlatformProcess.h"
#include "MCUnreal.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Net/MCProtocol.h"
#include "Sound/MCSoundManager.h"

// ------------------------------------------------------------ the helper: a program of ours that uses the world code of the player's own server file. It gets one line, and answers in lines of "@MC", a word and fields
namespace
{
using FWords = TArray<FString>; using FSaid = TArray<FWords>; // Said: all it has answered
struct FTalk { FProcHandle Proc; void *Hears = nullptr, *Speaks = nullptr; TArray<uint8> Rest; FSaid Said; bool bWhole = false; TFunction<void(const FWords&)> Live; TFunction<void(const FSaid&)> Then; };
TUniquePtr<FTalk> Talk; const TCHAR* const NoHelper = TEXT("NOHELPER");
FString Worlds() { return FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("BundledServer")); }
void Tell(const FString& Line) { if (!Talk || !Talk->Speaks) return; const FTCHARToUTF8 U(*(Line + TEXT("\n"))); FPlatformProcess::WritePipe(Talk->Speaks, (const uint8*)U.Get(), U.Length()); }
bool Begin(FTalk& T, uint32& Pid)
{
	FString Java, Classes; if (MCMenu_OwnServerRunning() || !MCMenu_ServerFiles(Java, Classes)) return false; const FString Dir = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("WorldTool")); FPlatformFileManager::Get().GetPlatformFile().CreateDirectoryTree(*Dir); Classes.ReplaceCharInline('\\', '/');
	void *Out = nullptr, *In = nullptr; if (!FFileHelper::SaveStringToFile(TEXT("-cp \"") + Classes + TEXT("\""), *(Dir / TEXT("cp.args")), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM) || !FPlatformProcess::CreatePipe(T.Hears, Out)) return false;
	if (FPlatformProcess::CreatePipe(In, T.Speaks, true)) T.Proc = FPlatformProcess::CreateProc(*Java, TEXT("-Xmx2G --enable-native-access=ALL-UNNAMED --sun-misc-unsafe-memory-access=allow @cp.args mcunreal.WorldTool"), false, true, true, &Pid, 0, *Dir, Out, In);
	FPlatformProcess::ClosePipe(In, Out); if (T.Proc.IsValid()) return true; FPlatformProcess::ClosePipe(T.Hears, T.Speaks); return false; // it has its own ends of the pipes
}
void Ask(const TCHAR* What, const FString& Folder, const FWords& More, TFunction<void(const FSaid&)> Then, TFunction<void(const FWords&)> Live = nullptr) // Live: with every answer at once
{
	TUniquePtr<FTalk> T = MakeUnique<FTalk>(); uint32 Pid = 0; if (Talk || !Begin(*T, Pid)) return Then({ { NoHelper } }); T->Then = MoveTemp(Then); T->Live = MoveTemp(Live); Talk = MoveTemp(T); FString Line = FString(What) + TEXT("\t") + Worlds() + TEXT("\t") + Folder; for (FString M : More) { M.ReplaceCharInline('\t', ' '); M.ReplaceCharInline('\n', ' '); Line += TEXT("\t") + M; } Tell(Line); UE_LOG(LogMCUnreal, Log, TEXT("WORLD TOOL: %s '%s' (PID %u)"), What, *Folder, Pid);
}
bool Fields(const FString& Line, FWords& Out) // "\t", "\n" and "\\" inside a field are written with a stroke
{
	static const FString Sign = TEXT("@MC\t"); const int32 At = Line.Find(Sign, ESearchCase::CaseSensitive); if (At < 0) return false; Out = { FString() }; for (int32 I = At + Sign.Len(); I < Line.Len(); ++I) { TCHAR C = Line[I]; if (C == '\r') continue; if (C == '\t') { Out.AddDefaulted(); continue; } if (C == '\\' && I + 1 < Line.Len()) { C = Line[++I]; C = C == 't' ? '\t' : C == 'n' ? '\n' : C; } Out.Last().AppendChar(C); } return true;
}
void Listen()
{
	if (!Talk) return; const bool bRuns = FPlatformProcess::IsProcRunning(Talk->Proc); TArray<uint8> New; while (FPlatformProcess::ReadPipeToArray(Talk->Hears, New) && New.Num()) { Talk->Rest.Append(New); New.Reset(); } // asked before the last read, so nothing is lost
	int32 At = 0; for (int32 End; Talk && (End = MakeArrayView(Talk->Rest).RightChop(At).Find('\n')) >= 0; )
	{
		FWords F; const FString Line = FString::ConstructFromPtrSize((const UTF8CHAR*)Talk->Rest.GetData() + At, End); At += End + 1; if (!Fields(Line, F)) continue; if (F[0] == TEXT("END")) { Talk->bWhole = true; continue; } const bool bCounts = F[0] == TEXT("OPT") || F[0] == TEXT("FIX"); if (!bCounts) UE_LOG(LogMCUnreal, Log, TEXT("WORLD TOOL: %s"), *FString::Join(F, TEXT(" | ")).Left(400)); if (const auto Live = Talk->Live) Live(F); if (!bCounts) Talk->Said.Add(MoveTemp(F)); // Counts: how far it is
	}
	Talk->Rest.RemoveAt(0, At); if (bRuns) return; const TUniquePtr<FTalk> T = MoveTemp(Talk); FPlatformProcess::ClosePipe(T->Hears, T->Speaks); FPlatformProcess::CloseProc(T->Proc); if (!T->bWhole) UE_LOG(LogMCUnreal, Warning, TEXT("WORLD TOOL: ended without an answer")); if (T->Then) T->Then(T->Said);
}
const FWords* Heard(const FSaid& All, const TCHAR* Word, int32 Fields = 1) { return All.FindByPredicate([&](const FWords& F) { return F[0] == Word && F.Num() >= Fields; }); }

// ------------------------------------------------------------ pages: one is open at a time. Its buttons put a number into Answer; what follows runs after the click, so it may open the next one
enum class EPage : uint8 { None, Message, Waiting, Optimize, FileFix, Aborted, Recover, Alert, Confirm, Backup, Link, Notice }; constexpr int32 Grey = 0xAAAAAA, Red = 0xFF5555, Green = 0x55FF55, Dim = 0xFFA0A0A0;
struct FState
{
	EPage Page = EPage::None; int32 W = 427, H = 240, Answer = -1; TFunction<void(int32)> Then; TFunction<void()> Later; double LaterUntil = 0; // Later: waits until nobody uses the world
	FMCGenericMessageScreen Message; FMCGenericWaitingScreen Waiting; FMCAlertScreen Alert; FMCConfirmScreen Confirm; FMCBackupConfirmScreen Backup; FMCConfirmLinkScreen Link; FMCNoticeWithLinkScreen Notice; FMCOptimizeWorldScreen Optimize; FMCFocusNav Nav; bool bKeyboard = false;
	struct { int32 Done = 0, All = 0, PartDone = 0, PartAll = 0, Step = 0, Steps = 0; FString Part; bool bStop = false; } Fix; struct FFile { FMCRichText Time, Text; bool bGood = false, bMissing = false; } Files[2]; FString Folder; // Files: level.dat and the copy of it
} Now;
struct { FString Folder; TFunction<void(bool)> Load; TFunction<void()> Back; bool bLook = false; } Way; // the world that is about to open; Look: its data may be unusual
const TCHAR* const Bugs = MC_PUBLIC ? TEXT("https://mcunreal.sommnas.org/feedback#bug") : TEXT("https://aka.ms/snapshotbugs?ref=game"); const TCHAR* const AboutLinks = TEXT("https://aka.ms/MinecraftSymLinks");

FMCRichText Say(const FString& Key) { return MCPlainText(MCLang(*Key)); } FMCRichText Ink(FMCRichText T, int32 Color) { for (FMCTextRun& R : T) { R.bHasColor = true; R.Color = Color & 0xFFFFFF; } return T; } FMCRichText Count(const TCHAR* Key, int64 N) { return MCRichArgs(Key, { MCPlainText(LexToString(N)) }); }
void Show(EPage P, TFunction<void(int32)> Then = nullptr) { Now.Page = P; Now.Answer = -1; Now.Then = MoveTemp(Then); Now.Nav.Focused = -1; Now.bKeyboard = false; } void Hide() { Show(EPage::None); } void ToTitle() { Hide(); GMCMenuScreen = EMCMenuScreen::Title; } void Reply(int32 N) { Now.Answer = N; } void Reading(const TCHAR* Key) { Now.Message.Title = Say(Key); Show(EPage::Message); }
void Toast(int32 Id, const TCHAR* Key, const FString& Text) { GMCHud.Toasts.AddSystemToast(Id, Say(Key), MCPlainText(Text), -1); }
void Alert(const FMCRichText& Title, const FMCRichText& Text, const TCHAR* Ok, TFunction<void()> Then) { FMCAlertScreen& A = Now.Alert; A.Open(Now.W, Now.H); A.bKeyboardNav = false; A.bShouldCloseOnEsc = true; A.Title = Title; A.Message = Text; A.OkText = Say(Ok); A.Callback = [] { Reply(0); }; A.OnClose = [] { Reply(1); }; Show(EPage::Alert, [Then = MoveTemp(Then)](int32 N) { if (N) return ToTitle(); Hide(); Then(); }); }
void Alert(const FString& Key, const TCHAR* Text, const TCHAR* Ok, TFunction<void()> Then) { Alert(Say(Key + TEXT(".title")), Say(Key + Text), Ok, MoveTemp(Then)); }
void TwoWays(EPage P, const FMCRichText& Title, const FMCRichText& Text, const TCHAR* Yes, const TCHAR* No, TFunction<void(bool)> Then) { FMCConfirmScreen& C = Now.Confirm; C.Open(Now.W, Now.H); C.bKeyboardNav = C.bInWorld = false; C.Title = Title; C.Message = Text; C.YesText = Say(Yes); C.NoText = Say(No); C.Callback = [](bool bYes) { Reply(bYes); }; Show(P, [P, Then = MoveTemp(Then)](int32 N) { if (P == EPage::Confirm) Hide(); Then(N == 1); }); }
void OpenLink(const FString& Url) { const EPage Under = Now.Page; const auto Then = Now.Then; FMCConfirmLinkScreen& C = Now.Link; C.Open(Now.W, Now.H, Url, true); C.bKeyboardNav = false; C.OnOpen = [] { Reply(0); }; C.OnCopy = C.OnNo = [] { Reply(1); }; Show(EPage::Link, [=](int32 N) { if (!N) FPlatformProcess::LaunchURL(*Url, nullptr, nullptr); Show(Under, Then); }); }
void LinksInWorld() { FMCNoticeWithLinkScreen& N = Now.Notice; N.Open(Now.W, Now.H, Say(TEXT("symlink_warning.title.world")), MCRichArgs(TEXT("symlink_warning.message.world"), { MCPlainText(AboutLinks) }), AboutLinks); N.bKeyboardNav = false; N.OnOpen = [] { FPlatformProcess::LaunchURL(AboutLinks, nullptr, nullptr); }; N.OnBack = [] { Reply(0); }; Show(EPage::Notice, [](int32) { ToTitle(); }); }
void WhenFree(TFunction<void()> Do) { if (!Talk && !MCMenu_OwnServerRunning()) return Do(); Now.Later = MoveTemp(Do); Now.LaterUntil = FPlatformTime::Seconds() + 60; } // the last world may still be saving

// ------------------------------------------------------------ copies and upgrades
bool Copied(const FString& Folder, const FSaid& All) // says whether there is a copy now
{
	if (const FWords* F = Heard(All, TEXT("BACKUP"), 2)) { GMCHud.Toasts.AddSystemToast(MCToastId::WorldBackup, MCRichArgs(TEXT("selectWorld.edit.backupCreated"), { MCPlainText(Folder) }), Count(TEXT("selectWorld.edit.backupSize"), (int64)FMath::CeilToDouble(FCString::Atod(*(*F)[1]) / (1 << 20))), -1); return true; }
	const FWords* F = Heard(All, TEXT("BACKUPFAILED"), 2); Toast(MCToastId::WorldBackup, TEXT("selectWorld.edit.backupFailed"), F ? (*F)[1] : Folder); return false;
}
void Upgrade(const FString& Folder, const FString& Name, bool bErase, TFunction<void()> Done)
{
	FMCOptimizeWorldScreen& O = Now.Optimize; O.State = {}; O.State.Title = MCRichArgs(TEXT("optimizeWorld.title"), { MCPlainText(Name) }); O.State.Status = Say(TEXT("optimizeWorld.stage.counting")); O.Open(Now.W, Now.H); O.OnCancel = [](bool) { Reply(0); }; Show(EPage::Optimize, [Done](int32) { Now.Later = nullptr; if (Talk) { Tell(TEXT("cancel")); Talk->Live = nullptr; Talk->Then = nullptr; } Hide(); Done(); });
	Ask(TEXT("optimize"), Folder, { bErase ? TEXT("1") : TEXT("0") }, [Folder, Done](const FSaid& All)
	{
		const bool bOut = Heard(All, NoHelper) || Heard(All, TEXT("ACCESS")) || Heard(All, TEXT("SYMLINK")), bNoCopy = Heard(All, TEXT("CONVERTFAILED")) != nullptr; if (bOut) MCWorldRepair_AccessFailure(Folder); if (bNoCopy) Copied(Folder, {}); if (!bOut && !bNoCopy && !Heard(All, TEXT("OPTIMIZED"))) return ToTitle(); Hide(); Done();
	}, [Folder](const FWords& F)
	{
		if (F[0] == TEXT("BACKUP")) Copied(Folder, { F }); if (F[0] != TEXT("OPT") || F.Num() < 6) return; FMCOptimizeWorldState& S = Now.Optimize.State; S.Status = Say(F[1]); LexFromString(S.TotalChunks, *F[2]); LexFromString(S.Converted, *F[3]); LexFromString(S.Skipped, *F[4]); LexFromString(S.TotalProgress, *F[5]); S.Dimensions.Reset(); for (int32 I = 6; I + 1 < F.Num(); I += 2) S.Dimensions.Add({ F[I], FCString::Atof(*F[I + 1]) });
	});
}

// ------------------------------------------------------------ the way into a world: read it, ask what has to be asked, make its files new, look at its data, look at the room on the disk
void Read(); void GiveUp() { Hide(); if (const auto Back = Way.Back) Back(); } void NotReached() { MCWorldRepair_AccessFailure(Way.Folder); ToTitle(); }
void Enter(bool bSafe)
{
	constexpr uint64 Little = 64 << 20; uint64 All = 0, Free = 0; auto Go = [bSafe] { Hide(); if (const auto Load = Way.Load) Load(bSafe); }; if (!FPlatformMisc::GetDiskTotalAndFreeSpace(Worlds(), All, Free) || Free >= Little) return Go();
	MCWorldRepair_Confirm(Ink(Say(TEXT("selectWorld.warning.lowDiskSpace.title")), Red), Say(TEXT("selectWorld.warning.lowDiskSpace.description")), TEXT("gui.continue"), TEXT("gui.back"), [Go](bool bYes) { if (bYes) Go(); else GiveUp(); });
}
void CopyFirst(const FMCRichText& Title, const FMCRichText& Text, TFunction<void()> Go) // with a copy, without one, or not at all
{
	enum { Never, With, Without }; FMCBackupConfirmScreen& B = Now.Backup; B.Open(Now.W, Now.H, Title, Text, Say(TEXT("selectWorld.backupJoinConfirmButton")), false); B.CancelAction = [] { Reply(Never); }; B.ProceedAction = [](bool bCopy, bool) { Reply(bCopy ? With : Without); }; Show(EPage::Backup, [Go = MoveTemp(Go)](int32 N) { Hide(); if (N == Never) GiveUp(); else if (N == Without) Go(); else MCWorldRepair_Backup(Way.Folder, [Go](bool bOk) { if (bOk) Go(); else GiveUp(); }); });
}
void LookAtData(bool bSafe) // only where the server could find something: data packs of the player, or right after an upgrade. Everything else it reads itself
{
	if (!Way.bLook) return Enter(bSafe); Reading(TEXT("selectWorld.resource_load")); Ask(TEXT("stem"), Way.Folder, { bSafe ? TEXT("1") : TEXT("0") }, [bSafe](const FSaid& All)
	{
		if (Heard(All, NoHelper)) return Enter(bSafe); if (Heard(All, TEXT("ACCESS"))) return NotReached(); if (Heard(All, TEXT("SYMLINK"))) return LinksInWorld();
		if (const FWords* F = Heard(All, TEXT("STEM"), 3)) { const bool bOwn = (*F)[1] == TEXT("1"), bNew = (*F)[2] == TEXT("1"); if (!bOwn && !bNew) return Enter(bSafe); const FString Kind = bOwn ? TEXT("customized") : TEXT("experimental"); return CopyFirst(Say(TEXT("selectWorld.backupQuestion.") + Kind), Say(TEXT("selectWorld.backupWarning.") + Kind), [bSafe] { Enter(bSafe); }); }
		if (bSafe) return Alert(TEXT("datapackFailure.safeMode.failed"), TEXT(".description"), TEXT("gui.back"), GiveUp); Hide(); auto& P = GMCMenuDatapackFailure; P.bInWorld = false; P.OnCancel = [] { GMCMenuDatapackFailureOpen = false; GiveUp(); }; P.OnSafeMode = [] { GMCMenuDatapackFailureOpen = false; LookAtData(true); }; GMCMenuDatapackFailureOpen = true;
	});
}
void MakeNew(bool bFiles) // Files: they have to move to the places of this version first
{
	Way.bLook = true; if (!bFiles) return LookAtData(false); Now.Fix = {}; Show(EPage::FileFix, [](int32) { Now.Fix.bStop = true; Now.Then = nullptr; Tell(TEXT("cancel")); });
	Ask(TEXT("filefix"), Way.Folder, {}, [](const FSaid& All)
	{
		if (Heard(All, TEXT("FIXED"))) return MCWorldRepair_Confirm(Say(TEXT("upgradeWorld.done")), Say(TEXT("upgradeWorld.joinNow")), TEXT("gui.yes"), TEXT("gui.no"), [](bool bYes) { if (bYes) LookAtData(false); else GiveUp(); }); if (Heard(All, TEXT("CANCELED"))) return Alert(TEXT("upgradeWorld.canceled"), TEXT(".message"), TEXT("gui.ok"), GiveUp);
		const FWords *Stopped = Heard(All, TEXT("ABORTED"), 2), *Left = Heard(All, TEXT("CLEANUP"), 2); if (Heard(All, TEXT("ACCESS")) || Heard(All, NoHelper)) return NotReached(); if (Left) return Alert(Say(TEXT("upgradeWorld.failed_cleanup.title")), MCRichArgs(TEXT("upgradeWorld.failed_cleanup.message"), { Ink(MCPlainText((*Left)[1]), 0x808080) }), TEXT("gui.back"), GiveUp);
		const FString Why = Stopped ? (*Stopped)[1] : FString(); if (Why == TEXT("symlink")) return Alert(TEXT("upgradeWorld.symlink"), TEXT(".message"), TEXT("gui.back"), GiveUp); // whatever else went wrong: the old files are still in place
		TwoWays(EPage::Aborted, Say(TEXT("upgradeWorld.aborted.title")), Say(Why == TEXT("exists") ? TEXT("upgradeWorld.aborted.file_already_exists") : TEXT("upgradeWorld.aborted.message")), TEXT("gui.back"), TEXT("upgradeWorld.aborted.reportBug"), [](bool bBack) { if (bBack) GiveUp(); else OpenLink(Bugs); });
	}, [](const FWords& F) { if (F[0] != TEXT("FIX") || F.Num() < 7) return; int32* N[] = { &Now.Fix.Done, &Now.Fix.All, &Now.Fix.PartDone, &Now.Fix.PartAll, &Now.Fix.Step, &Now.Fix.Steps }; for (int32 I = 0; I < 6; ++I) LexFromString(*N[I], *F[I + 1]); Now.Fix.Part = F.Num() > 7 ? F[7] : FString(); });
}
void Judge(const FWords& F) // which version it is of, and what that means
{
	enum { Fits = 1, Copy, Severe, Kind, Version, Files, Ours }; auto Is = [&F](int32 N) { return F[N] == TEXT("1"); }; const FMCRichText Of = F[Version].IsEmpty() ? Say(TEXT("selectWorld.versionUnknown")) : MCPlainText(F[Version]); const bool bFiles = Is(Files); if (!Is(Fits)) return Alert(Ink(Say(TEXT("selectWorld.incompatible.title")), 0xFF0000), MCRichArgs(TEXT("selectWorld.incompatible.description"), { Of }), TEXT("gui.back"), GiveUp); if (!Is(Copy)) return MakeNew(bFiles);
	FMCRichText Title = Say(TEXT("selectWorld.backupQuestion.") + F[Kind]); if (Is(Severe)) Title = Ink(Title, 0xDF5050); CopyFirst(Title, MCRichArgs(*(TEXT("selectWorld.backupWarning.") + F[Kind]), { Of, MCPlainText(F[Ours]) }), [bFiles] { MakeNew(bFiles); });
}
void Recovered(bool bOk) { if (bOk) MCWorldRepair_Confirm(Say(TEXT("recover_world.done.title")), Say(TEXT("recover_world.done.success")), TEXT("gui.continue"), TEXT("gui.back"), [](bool bYes) { if (bYes) Read(); else GiveUp(); }); else Alert(TEXT("recover_world.done"), TEXT(".failed"), TEXT("gui.back"), GiveUp); }
void Broken(int32 N) // what to do with a world whose data cannot be read
{
	enum { Report, Restore, Back }; if (N == Report) return OpenLink(Bugs); if (N != Restore) return GiveUp(); Reading(TEXT("recover_world.restoring")); Ask(TEXT("restore"), Way.Folder, {}, [](const FSaid& All) { if (Heard(All, TEXT("BACKUP")) || Heard(All, TEXT("BACKUPFAILED"))) Copied(Way.Folder, All); const FWords* F = Heard(All, TEXT("RESTORED"), 2); Recovered(F && (*F)[1] == TEXT("1")); });
}
void Read()
{
	Reading(TEXT("selectWorld.data_read")); Ask(TEXT("inspect"), Way.Folder, {}, [](const FSaid& All)
	{
		if (const FWords* F = Heard(All, TEXT("SUMMARY"), 8)) return Judge(*F); if (Heard(All, TEXT("SYMLINK"))) return LinksInWorld(); if (!Heard(All, TEXT("BROKEN"))) return NotReached();
		for (const FWords& F : All) if (F[0] == TEXT("ISSUE") && F.Num() >= 5) { auto& X = Now.Files[F[1] == TEXT("1")]; X.bGood = F[2] == TEXT("none"); X.bMissing = F[2] == TEXT("missing"); X.Time = Ink(F[4].IsEmpty() ? Say(TEXT("recover_world.state_entry.unknown")) : MCPlainText(F[4]), Grey); X.Text = Ink(X.bGood ? Say(TEXT("recover_world.issue.none")) : X.bMissing ? Say(TEXT("recover_world.issue.missing_file")) : MCPlainText(F[3]), X.bGood ? Green : Red); }
		Now.Folder = Way.Folder; Show(EPage::Recover, Broken);
	});
}

// ------------------------------------------------------------ the two pages that are only here
FMCButton Press(int32 Id, int32 X, int32 Y, int32 W, const TCHAR* Key) { FMCButton B; B.Id = 7300 + Id; B.X = X; B.Y = Y; B.W = W; B.Text = Say(Key); B.bKeyboard = Now.bKeyboard; B.bFocused = B.bKeyboard && Now.Nav.Focused == Id; return B; }
TArray<FMCButton, TInlineAllocator<3>> Recover(FMCGuiList* L) // its buttons; draws the words when there is a list
{
	constexpr int32 Gap = 8, Wide = 120, Line = 9; const int32 Room = Now.W - 50; FMCTextRun Bold; Bold.bBold = true; TArray<FMCRichText> Rows[3]; Rows[0].Add(MCRichArgs(TEXT("recover_world.title"), {}, Bold)); MCGui_Split(MCRichArgs(TEXT("recover_world.message"), { Ink(MCPlainText(Now.Folder), Grey) }), Room, Rows[1]); FMCRichText About; for (const auto& F : Now.Files) { const bool bSecond = &F != Now.Files; if (bSecond && F.bMissing) continue; if (bSecond) About.Append(MCPlainText(TEXT("\n"))); About.Append(MCRichArgs(TEXT("recover_world.state_entry"), { F.Time })); About.Append(F.Text); } MCGui_Split(About, Room, Rows[2]);
	int32 High = 2 * 20 + Gap, All = 2 * Wide + 5, Of[3]; for (int32 I = 0; I < 3; ++I) { Of[I] = 0; for (const FMCRichText& T : Rows[I]) Of[I] = FMath::Max(Of[I], MCGui_Width(T)); All = FMath::Max(All, Of[I]); High += Rows[I].Num() * Line + Gap; } const int32 Left = (Now.W - All) / 2; int32 Y = (Now.H - High) / 2; auto Mid = [&](int32 W) { return Left + (All - W) / 2; };
	for (int32 I = 0; I < 3; ++I) { for (const FMCRichText& T : Rows[I]) { if (L) { if (I == 1) L->Centered(T, Mid(Of[I]) + Of[I] / 2, Y, -1); else L->String(T, Mid(Of[I]), Y, -1); } Y += Line; } Y += Gap; }
	const int32 X = Mid(2 * Wide + 5); TArray<FMCButton, TInlineAllocator<3>> B = { Press(0, X, Y, Wide, TEXT("recover_world.bug_tracker")), Press(1, X + Wide + 5, Y, Wide, TEXT("recover_world.restore")), Press(2, Mid(Wide), Y + 20 + Gap, Wide, TEXT("gui.back")) }; B[1].bActive = !Now.Files[0].bGood && Now.Files[1].bGood; if (!B[1].bActive) B[1].TooltipKey = TEXT("recover_world.no_fallback"); return B;
}
TArray<FMCButton, TInlineAllocator<3>> FixPage(FMCGuiList* L)
{
	const auto& F = Now.Fix; const int32 Mid = Now.W / 2; TArray<FMCButton, TInlineAllocator<3>> B = { Press(0, Mid - 100, Now.H / 2 + 100, 200, TEXT("gui.cancel")) }; B[0].bActive = !F.bStop; if (!L) return B; int32 Y = Now.H / 2 - 50; L->Centered(Say(TEXT("upgradeWorld.title")), Mid, Y, -1); Y += 12; auto Words = [&](const FMCRichText& T, int32 Down) { L->Centered(T, Mid, Y, Dim); Y += Down; }; auto Bar = [&](int32 Done, int32 Of) { const float At = Of ? FMath::Clamp((float)Done / Of, 0.0f, 1.0f) : 0; L->Fill(Mid - 100, Y, Mid + 100, Y + 2, 0xFF000000); L->Fill(Mid - 100, Y, Mid - 100 + FMath::RoundToInt32(At * 200), Y + 2, 0xFF00FF00); Y += 7; return FMath::FloorToInt32(At * 100); };
	if (F.All <= 0) { Words(Say(TEXT("upgradeWorld.info.scanning")), 0); return B; } Bar(F.Step, F.Steps); Words(Count(TEXT("upgradeWorld.info.converted"), F.Done), 12); Words(Count(TEXT("upgradeWorld.info.total"), F.All), 12); Words(MCRichArgs(TEXT("upgradeWorld.info.file_fix_stage"), { MCPlainText(LexToString(F.Step)), MCPlainText(LexToString(F.Steps)) }), 34); if (F.Part.IsEmpty()) return B; Words(Say(TEXT("upgradeWorld.progress.type.") + F.Part), 12); const int32 Of = Bar(F.PartDone, F.PartAll); Words(Count(TEXT("upgradeWorld.progress.percentage"), Of), 0); return B;
}
template<typename F> void Common(F Do) // the pages that other menus have too
{
	switch (Now.Page) { case EPage::Aborted: case EPage::Confirm: Do(Now.Confirm); break; case EPage::Alert: Do(Now.Alert); break; case EPage::Backup: Do(Now.Backup); break; case EPage::Link: Do(Now.Link); break; case EPage::Notice: Do(Now.Notice); break; default: break; }
}
bool IsOwn() { return Now.Page == EPage::Recover || Now.Page == EPage::FileFix; } auto OwnPage(FMCGuiList* L) { return Now.Page == EPage::Recover ? Recover(L) : FixPage(L); } void Next() { if (Now.Answer < 0) return; const int32 N = Now.Answer; Now.Answer = -1; if (const auto Then = Now.Then) Then(N); }
}

// ------------------------------------------------------------ what others call
FMCRichText MCRichArgs(const TCHAR* Key, const TArray<FMCRichText>& Args, const FMCTextRun& Style) { return MCText_Fill(MCLang(Key), Args, Style); }
void MCWorldRepair_AccessFailure(const FString& Folder) { Toast(MCToastId::WorldAccessFailure, TEXT("selectWorld.access_failure"), Folder); }
void MCWorldRepair_DeleteFailure(const FString& Folder) { Toast(MCToastId::WorldAccessFailure, TEXT("selectWorld.delete_failure"), Folder); }
void MCWorldRepair_Confirm(const FMCRichText& Title, const FMCRichText& Text, const TCHAR* Yes, const TCHAR* No, TFunction<void(bool)> Then) { TwoWays(EPage::Confirm, Title, Text, Yes, No, MoveTemp(Then)); }
void MCWorldRepair_Notice(const FMCRichText& Title, const FMCRichText& Text, const TCHAR* Ok, TFunction<void()> Then) { Alert(Title, Text, Ok, MoveTemp(Then)); }
bool MCWorldRepair_IsOpen() { return Now.Page != EPage::None; }
bool MCWorldRepair_Busy() { return Talk.IsValid(); }
void MCWorldRepair_Shutdown() { if (!Talk || !Talk->Speaks) return; FPlatformProcess::ClosePipe(nullptr, Talk->Speaks); Talk->Speaks = nullptr; for (int32 Tries = 150; Tries > 0 && FPlatformProcess::IsProcRunning(Talk->Proc); --Tries) FPlatformProcess::Sleep(0.1f); } // it stops when nobody speaks to it any more, and leaves the world whole: that needs a moment
void MCWorldRepair_Backup(const FString& Folder, TFunction<void(bool)> Then)
{
	Now.Waiting = FMCGenericWaitingScreen::CreateWaitingWithoutButton(Say(TEXT("selectWorld.waitingForBackup.title")), Ink(Say(TEXT("selectWorld.waitingForBackup.message")), Grey)); Now.Waiting.Open(Now.W, Now.H); Show(EPage::Waiting); WhenFree([=] { Ask(TEXT("backup"), Folder, {}, [=](const FSaid& All) { const bool bOk = Copied(Folder, All); Hide(); Then(bOk); }); });
}
void MCWorldRepair_Optimize(const FString& Folder, const FString& Name, bool bBackup, bool bErase, TFunction<void()> Done) // whoever wants a copy and gets none keeps the world as it is
{
	auto Go = [=] { Upgrade(Folder, Name, bErase, Done); }; if (bBackup) return MCWorldRepair_Backup(Folder, [=](bool bOk) { if (bOk) Go(); else Done(); }); Reading(TEXT("selectWorld.data_read")); WhenFree(Go);
}
void MCWorldRepair_OpenWorld(const FString& Folder, TFunction<void(bool)> Load, TFunction<void()> Back)
{
	Way = { Folder, MoveTemp(Load), MoveTemp(Back), false }; const FString Dir = Worlds() / Folder; TArray<uint8> Zipped; FMCWorldListScreen::FEntry E; const bool bOurs = FFileHelper::LoadFileToArray(Zipped, *(Dir / TEXT("level.dat")), FILEREAD_Silent) && MCWorldList_ReadLevelDat(Zipped, E) && E.SavedVersion == MCWire::World && E.MinecraftVersionId == 5136 && E.Series == TEXT("main"); // saved last by this very version: nothing to ask
	bool bPacks = false; FPlatformFileManager::Get().GetPlatformFile().IterateDirectory(*(Dir / TEXT("datapacks")), [&bPacks](const TCHAR*, bool) { bPacks = true; return false; }); if (bOurs && !bPacks) return LookAtData(false); Reading(TEXT("selectWorld.data_read")); WhenFree([bOurs] { if (bOurs) MakeNew(false); else Read(); });
}
void MCWorldRepair_Recreate(const FString& Folder, TFunction<void(const FMCRecreateData*)> Then)
{
	Reading(TEXT("selectWorld.data_read")); WhenFree([=] { Ask(TEXT("recreate"), Folder, {}, [Then](const FSaid& All)
	{
		if (Heard(All, TEXT("SYMLINK"))) return LinksInWorld(); Hide(); const FWords* F = Heard(All, TEXT("RECREATE"), 14); if (!F) return Then(nullptr); auto Is = [F](int32 N) { return (*F)[N] == TEXT("1"); }; FMCRecreateData D; for (const TPair<int32, FString*>& P : { TPair<int32, FString*>(1, &D.Name), { 2, &D.Seed }, { 8, &D.GameMode }, { 10, &D.LevelType }, { 11, &D.Extra } }) *P.Value = (*F)[P.Key];
		D.bStructures = Is(3); D.bBonusChest = Is(4); D.bAllowCommands = Is(5); LexFromString(D.Difficulty, *(*F)[6]); D.bHardcore = Is(7); D.bOldCustomized = Is(9); (*F)[12].ParseIntoArray(D.EnabledPacks, TEXT(",")); (*F)[13].ParseIntoArray(D.DisabledPacks, TEXT(",")); for (const FWords& R : All) if (R[0] == TEXT("RULE") && R.Num() > 2) D.GameRules.Add(R[1], R[2]); Then(&D);
	}); });
}
void MCWorldRepair_Create(const FString& Folder, const TArray<FString>& Values, TFunction<void(bool)> Then) { Reading(TEXT("createWorld.preparing")); WhenFree([=] { Ask(TEXT("create"), Folder, Values, [Then](const FSaid& All) { Hide(); Then(Heard(All, TEXT("CREATED")) != nullptr); }); }); }

void MCGui_TitleBackground(FMCGuiList& L, int32 From) { static const FString Game = TEXT("textures/gui/inworld_menu_background.png"), Menu = TEXT("textures/gui/menu_background.png"); for (FMCGuiOp& Op : MakeArrayView(L.Ops).RightChop(From)) if (Op.Id == Game) Op.Id = Menu; }
void MCWorldRepair_Draw(FMCGuiList& L, int32 W, int32 H, int32 Mx, int32 My, double Ms)
{
	Now.W = W; Now.H = H; const int32 From = L.Ops.Num(); Common([&](auto& P) { P.GuiW = W; P.GuiH = H; P.Draw(L, Mx, My, Ms); }); if (Now.Page == EPage::Message || IsOwn()) L.MenuBackground(W, H, false); if (Now.Page == EPage::Message) Now.Message.Draw(L, W, H); if (Now.Page == EPage::Waiting) { Now.Waiting.GuiW = W; Now.Waiting.GuiH = H; Now.Waiting.Draw(L, Mx, My, Ms); } if (Now.Page == EPage::Optimize) { Now.Optimize.Open(W, H); Now.Optimize.Draw(L, Mx, My, Ms); }
	if (IsOwn()) { const auto All = OwnPage(&L); for (const FMCButton& B : All) B.Draw(L, Mx, My, Ms); for (const FMCButton& B : All) if (!B.TooltipKey.IsEmpty()) MCWidgetTooltip(L, B, Mx, My, Ms, W, H); } MCGui_TitleBackground(L, From);
}
bool MCWorldRepair_Click(int32 Mx, int32 My)
{
	if (Now.Page == EPage::None) return false; Now.bKeyboard = false; const bool bErase = Now.Backup.bEraseSelected; bool bHit = false; Common([&](auto& P) { bHit = P.Click(Mx, My); }); bHit |= bErase != Now.Backup.bEraseSelected; if (Now.Page == EPage::Optimize) bHit = Now.Optimize.Click(Mx, My); if (IsOwn()) { const auto All = OwnPage(nullptr); for (int32 I = 0; I < All.Num(); ++I) if (All[I].Hit(Mx, My)) { bHit = true; Reply(I); } } if (bHit) MCUi_Click(); Next(); return true;
}
void MCWorldRepair_Key(int32 Vk, bool bShift, bool bCtrl)
{
	enum { Enter = 40, Escape, Tab = 9, Space = 44, PadEnter = 88, Right = 1073741903, Up = 1073741906 }; const bool bPress = Vk == Enter || Vk == Space || Vk == PadEnter; bool bHit = false; if (IsOwn() || Now.Page == EPage::Optimize)
	{
		const bool bRecover = Now.Page == EPage::Recover; if (Vk == Escape) { if (bRecover) Reply(2); } else if (!IsOwn()) { bool& bOn = Now.Optimize.bOnCancel; bHit = bPress && bOn; if (bHit) Reply(0); bOn |= Vk == Tab; }
		else { FMCFocusNav& N = Now.Nav; Now.bKeyboard = true; N.ScreenW = Now.W; N.ScreenH = Now.H; N.Items.Reset(); for (const FMCButton& B : OwnPage(nullptr)) N.Items.Add({ B.X, B.Y, B.W, B.H, B.bActive, B.Id - 7300 }); if (Vk == Tab) N.Tab(!bShift); else if (Vk >= Right && Vk <= Up) N.Arrow(Up - Vk); else if (bPress) { const int32 I = N.PressSelection(); bHit = I >= 0; if (bHit) Reply(I); } }
	}
	else if (Now.Page == EPage::Aborted && Vk == Escape) Reply(1); else Common([&](auto& P) { if constexpr (std::is_same_v<std::decay_t<decltype(P)>, FMCBackupConfirmScreen>) bHit = P.Key(Vk, bShift, bCtrl); else bHit = P.Key(Vk, bShift); }); if (bHit && bPress) MCSoundManager::PlayUi(); Next();
}
void MCWorldRepair_Tick()
{
	Listen(); if (!Now.Later) return; if (!Talk && !MCMenu_OwnServerRunning()) { const auto Do = MoveTemp(Now.Later); Now.Later = nullptr; Do(); } else if (FPlatformTime::Seconds() > Now.LaterUntil) { Now.Later = nullptr; UE_LOG(LogMCUnreal, Warning, TEXT("WORLD TOOL: the world is still in use")); ToTitle(); }
}

#if !UE_BUILD_SHIPPING
static FAutoConsoleCommand ShowCmd(TEXT("mc.test.worldscreen"), TEXT("mc.test.worldscreen <message|waiting|optimize|filefix|aborted|recover|recover2|alert|confirm|backup|link|symlink|toast|close>: a page with made up numbers; no world is touched."), FConsoleCommandWithArgsDelegate::CreateStatic([](const TArray<FString>& Args)
{
	const FString P = Args.Num() ? Args[0] : FString(), World = TEXT("Test World"); Way = {}; Way.Folder = Now.Folder = World; Hide(); auto File = [](const FString& When, const FMCRichText& T, bool bGood, bool bMissing) { FState::FFile F; F.Time = Ink(MCPlainText(When), Grey); F.Text = Ink(T, bGood ? Green : Red); F.bGood = bGood; F.bMissing = bMissing; return F; };
	const TMap<FString, TFunction<void()>> Pages = { { TEXT("message"), [] { Reading(TEXT("selectWorld.data_read")); } }, { TEXT("waiting"), [] { Now.Waiting = FMCGenericWaitingScreen::CreateWaitingWithoutButton(Say(TEXT("selectWorld.waitingForBackup.title")), Ink(Say(TEXT("selectWorld.waitingForBackup.message")), Grey)); Show(EPage::Waiting); } },
		{ TEXT("optimize"), [&] { FMCOptimizeWorldScreen& O = Now.Optimize; O.Open(Now.W, Now.H); O.OnCancel = [](bool) { Reply(0); }; O.State = { MCRichArgs(TEXT("optimizeWorld.title"), { MCPlainText(World) }), Say(TEXT("optimizeWorld.stage.upgrading.chunks")), 1000, 420, 80, 0.5f, { { TEXT("minecraft:overworld"), 0.3f }, { TEXT("minecraft:the_nether"), 0.15f }, { TEXT("minecraft:the_end"), 0.05f } } }; Show(EPage::Optimize, [](int32) { Hide(); }); } },
		{ TEXT("filefix"), [] { Now.Fix = { 13, 37, 5, 10, 3, 8, TEXT("regions"), false }; Show(EPage::FileFix, [](int32) { Hide(); }); } }, { TEXT("aborted"), [] { TwoWays(EPage::Aborted, Say(TEXT("upgradeWorld.aborted.title")), Say(TEXT("upgradeWorld.aborted.message")), TEXT("gui.back"), TEXT("upgradeWorld.aborted.reportBug"), [](bool bBack) { if (bBack) Hide(); else OpenLink(Bugs); }); } },
		{ TEXT("alert"), [] { Alert(TEXT("upgradeWorld.canceled"), TEXT(".message"), TEXT("gui.ok"), [] {}); } }, { TEXT("confirm"), [] { MCWorldRepair_Confirm(Say(TEXT("upgradeWorld.done")), Say(TEXT("upgradeWorld.joinNow")), TEXT("gui.yes"), TEXT("gui.no"), [](bool) {}); } }, { TEXT("backup"), [] { CopyFirst(Say(TEXT("selectWorld.backupQuestion.file_fixing_required")), Say(TEXT("selectWorld.backupWarning.file_fixing_required")), [] {}); } },
		{ TEXT("link"), [] { OpenLink(Bugs); } }, { TEXT("symlink"), LinksInWorld }, { TEXT("toast"), [&] { Copied(World, { { TEXT("BACKUP"), TEXT("5000000") } }); } } };
	if (P.StartsWith(TEXT("recover"))) { const bool bGood = P == TEXT("recover"); Now.Files[0] = File(TEXT("12/24/26, 10:13 PM"), MCPlainText(TEXT("java.util.zip.ZipException: Not in GZIP format")), false, false); Now.Files[1] = File(TEXT("12/24/26, 10:10 PM"), Say(TEXT("recover_world.issue.none")), bGood, !bGood); Show(EPage::Recover, [](int32 N) { if (N) Hide(); else OpenLink(Bugs); }); } else if (const auto* Open = Pages.Find(P)) (*Open)(); UE_LOG(LogMCUnreal, Log, TEXT("mc.test.worldscreen %s"), *P);
}));
#endif
