#include "Gui/MCWorldFiles.h"
#include "Gui/MCMainMenu.h"
#include "HAL/FileManager.h"
#include "MCUnreal.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Net/MCConnection.h"
#include "Net/MCLanShare.h"
#include "Net/MCServerPacks.h"
#include "Net/MCTagFile.h"
#include "Gui/MCWorldRepair.h"
#include "Util/MCPlaces.h"
#include "Windows/AllowWindowsPlatformTypes.h"
#include <windows.h>
#include "Windows/HideWindowsPlatformTypes.h"

namespace
{
const TCHAR* const Level = TEXT("level.dat"); const TCHAR* const OldLevel = TEXT("level.dat_old"); const TCHAR* const NameFile = TEXT("mcunreal_name.txt"); const TCHAR* const CommandsFile = TEXT("mcunreal_allow_commands.txt"); // the last two are ours: the name as it was typed, and 0 or 1
FString Line(const FString& File) { FString S; FFileHelper::LoadFileToString(S, *File, FFileHelper::EHashOptions::None, FILEREAD_Silent); return S.TrimStartAndEnd(); } bool Has(const FString& File) { return FPaths::FileExists(File); }
bool Locked(const FString& Folder) // Minecraft's own programs hold a lock on this file while they have the world open
{
	const HANDLE F = ::CreateFileW(*FPaths::ConvertRelativePathToFull(MCWorldFiles::Dir(Folder) / TEXT("session.lock")), GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr); if (F == INVALID_HANDLE_VALUE) { const DWORD Why = ::GetLastError(); return Why == ERROR_SHARING_VIOLATION || Why == ERROR_ACCESS_DENIED; }
	OVERLAPPED Whole = {}; const bool bGot = ::LockFileEx(F, LOCKFILE_FAIL_IMMEDIATELY | LOCKFILE_EXCLUSIVE_LOCK, 0, MAXDWORD, MAXDWORD, &Whole) != 0; if (bGot) ::UnlockFileEx(F, 0, MAXDWORD, MAXDWORD, &Whole); ::CloseHandle(F); return !bGot;
}
}
FString MCWorldFiles::Root() { return FPaths::ProjectSavedDir() / TEXT("BundledServer"); }
FString MCWorldFiles::Dir(const FString& Folder) { return Root() / Folder; }
bool MCWorldFiles::Read(const FString& Folder, FMCWorldListScreen::FEntry& Out)
{
	Out.Folder = Folder; const FString At = Dir(Folder); TArray<uint8> Raw; const bool bGood = FFileHelper::LoadFileToArray(Raw, *(At / Level), FILEREAD_Silent) && MCWorldList_ReadLevelDat(Raw, Out); if (bGood) Out.bCheats = MCWorld_AllowCommands(At); if (const FString Typed = Line(At / NameFile); Typed.Len()) Out.Name = Typed; return bGood;
}
bool MCWorldFiles::All(TArray<FMCWorldListScreen::FEntry>& Out)
{
	Out.Reset(); IFileManager& Files = IFileManager::Get(); if (!Files.MakeDirectory(*Root(), true)) return false; TArray<FString> Folders; const bool bRead = Files.IterateDirectory(*Root(), [&](const TCHAR* Path, bool bFolder) { if (bFolder && (Has(FString(Path) / Level) || Has(FString(Path) / OldLevel))) Folders.Add(FPaths::GetCleanFilename(Path)); return true; });
	const bool bLook = !MCMenu_OwnServerRunning() && MCLocalPortFree(MCOwnWorldPort()); for (const FString& Folder : Folders) { FMCWorldListScreen::FEntry E; if (!Read(Folder, E)) { E.Kind = FMCWorldListScreen::EKind::Corrupted; if (const FDateTime T = Files.GetTimeStamp(*(Dir(Folder) / Level)); T > FDateTime::MinValue()) E.LastPlayedMs = T.ToUnixTimestamp() * 1000; } E.bLocked = bLook && Locked(Folder); Out.Add(MoveTemp(E)); } // our own server also holds the lock, but the next start waits for it
	Out.Sort([](const FMCWorldListScreen::FEntry& A, const FMCWorldListScreen::FEntry& B) { return A.LastPlayedMs != B.LastPlayedMs ? A.LastPlayedMs > B.LastPlayedMs : A.Folder < B.Folder; }); return bRead;
}
bool MCWorldFiles::InUse(const FString& Folder) { return MCMenu_OwnServerRunning() || MCWorldRepair_Busy() || Locked(Folder); }
bool MCWorldFiles::Rename(const FString& Folder, const FString& NewName) // first a new file, then the old one is kept beside it, so that nothing is lost if this stops in between
{
	if (InUse(Folder)) return false; const FString Name = NewName.TrimStartAndEnd(), At = Dir(Folder), Now = At / Level, New = At / TEXT("level.dat_new"), Old = At / OldLevel; TArray<uint8> Raw; FNbtTag Root; bool bSame = false; if (!FFileHelper::LoadFileToArray(Raw, *Now) || !MCTag_Load(Raw, Root, &bSame)) return false; if (!bSame) { UE_LOG(LogMCUnreal, Warning, TEXT("WORLDS: %s holds something that would be lost, not renamed"), *Folder); return false; }
	TUniquePtr<FNbtTag>* Data = Root.Compound.Find(TEXT("Data")); if (!Data || (*Data)->Type != ENbtType::Compound) return false; TUniquePtr<FNbtTag> Tag = MakeUnique<FNbtTag>(); Tag->Type = ENbtType::String; Tag->Str = Name; (*Data)->Compound.Add(TEXT("LevelName"), MoveTemp(Tag)); IFileManager& Files = IFileManager::Get(); if (!MCTag_Save(New, Root)) return false;
	if (Files.Copy(*Old, *Now, true, true) != COPY_OK) { Files.Delete(*New); return false; } const bool bMoved = Files.Move(*Now, *New, true, true); if (!bMoved && !Has(Now)) Files.Copy(*Now, *Old); if (bMoved) FFileHelper::SaveStringToFile(Name, *(At / NameFile)); UE_LOG(LogMCUnreal, Log, TEXT("WORLDS: %s is now called '%s': %d"), *Folder, *Name, bMoved); return bMoved;
}
bool MCWorldFiles::Delete(const FString& Folder)
{
	const bool bPlain = Folder.Len() && !Folder.StartsWith(TEXT(".")) && !Folder.Contains(TEXT("/")) && !Folder.Contains(TEXT("\\")) && !Folder.Contains(TEXT(":")); const FString At = Dir(Folder); if (!bPlain || InUse(Folder) || !(Has(At / Level) || Has(At / OldLevel))) { UE_LOG(LogMCUnreal, Warning, TEXT("WORLDS: '%s' is not deleted: in use, or no world"), *Folder); return false; } const bool bGone = IFileManager::Get().DeleteDirectory(*At, true, true); UE_LOG(LogMCUnreal, Log, TEXT("WORLDS: deleted %s: %d"), *Folder, bGone); return bGone;
}
void MCWorldFiles::CopyInto(const FString& From, const FString& To) { IPlatformFile& Disk = IPlatformFile::GetPlatformPhysical(); if (Disk.DirectoryExists(*From)) { Disk.CreateDirectoryTree(*To); Disk.CopyDirectoryTree(*To, *From, true); } }

bool MCWorld_AllowCommands(const FString& Dir) { if (const FString Said = Line(Dir / CommandsFile); Said.Len()) return Said == TEXT("1"); TArray<uint8> Raw; FMCWorldListScreen::FEntry E; return !FFileHelper::LoadFileToArray(Raw, *(Dir / Level), FILEREAD_Silent) || !MCWorldList_ReadLevelDat(Raw, E) || E.bCheats; }
void MCWorld_SetAllowCommands(const FString& Dir, bool bAllowed) { IFileManager::Get().MakeDirectory(*Dir, true); FFileHelper::SaveStringToFile(bAllowed ? TEXT("1\n") : TEXT("0\n"), *(Dir / CommandsFile)); }
