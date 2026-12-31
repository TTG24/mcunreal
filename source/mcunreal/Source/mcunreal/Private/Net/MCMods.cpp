#include "Net/MCMods.h"
#include "Dom/JsonObject.h"
#include "Generated/MCItemIcons.generated.h"
#include "Entity/MCModelDraw.h"
#include "Gui/MCHud.h"
#include "Gui/MCMainMenu.h"
#include "Gui/MCScreen.h"
#include "Gui/MCWorldFiles.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformProcess.h"
#include "MCUnreal.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/SecureHash.h"
#include "Net/MCBuffer.h"
#include "Net/MCPackAtlas.h"
#include "Net/MCProtocol.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "World/MCBlockRegistry.h"
#include "World/MCItemModels.h"

static FString Slashes(FString P) { P.ReplaceCharInline('\\', '/'); return P; }
const FMCMods& MCMods()
{
	static const FMCMods Has = []
	{
		FMCMods M; FString Dir, Text; TSharedPtr<FJsonObject> O; if (!FParse::Value(FCommandLine::Get(), TEXT("-mcmods="), Dir)) return M; Dir = Slashes(FPaths::ConvertRelativePathToFull(Dir)); if (!FFileHelper::LoadFileToString(Text, *(Dir / TEXT("loader.json"))) || !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), O) || !O) { UE_LOG(LogMCUnreal, Error, TEXT("MODS: %s/loader.json cannot be read"), *Dir); return M; }
		auto All = [&O](const TCHAR* Key, TArray<FString>& To) { O->TryGetStringArrayField(Key, To); }; All(TEXT("classes"), M.Classes); All(TEXT("java"), M.Java); All(TEXT("mods"), M.Extra); for (FString& E : M.Extra) E = Dir / E; O->TryGetStringField(TEXT("version"), M.Version); O->TryGetStringField(TEXT("main"), M.Main); if (O->TryGetStringField(TEXT("file"), M.File)) M.File = Dir / M.File; for (FString& C : M.Classes) C = Dir / C;
		static const TSet<FString> Known = { TEXT("fabric"), TEXT("neoforge"), TEXT("forge") }; if (FString L; O->TryGetStringField(TEXT("loader"), L) && Known.Contains(L)) M.Loader = L; UE_LOG(LogMCUnreal, Log, TEXT("MODS: %s %s, %d mods"), *M.Loader, *M.Version, MCMods_Jars().Num()); return M;
	}(); return Has;
}
static const FString& Order() { static const FString File = [] { FString F; FParse::Value(FCommandLine::Get(), TEXT("-mcorder="), F); return F.IsEmpty() || !FPaths::FileExists(F) ? FString() : Slashes(FPaths::ConvertRelativePathToFull(F)); }(); return File; } // the list of the server whose numbers are used
FString MCMods_Folder() { return MCWorldFiles::Root() / TEXT("mods"); }
TArray<FString> MCMods_Jars() { TArray<FString> L; static const bool bAny = FString(FCommandLine::Get()).Contains(TEXT("-mcmods=")); if (!bAny) return L; const FString Dir = MCMods_Folder(); IFileManager::Get().FindFiles(L, *(Dir / TEXT("*.jar")), true, false); L.RemoveAll([](const FString& F) { return F.StartsWith(TEXT("mcunreal-")); }); L.Sort(); for (FString& F : L) F = Dir / F; return L; }
FString MCMods_Trouble(const FString& Said)
{
	if (!MCMods().Any()) return FString(); TArray<FString> Lines, Found; Said.ParseIntoArrayLines(Lines); constexpr int32 Most = 5; const auto Clean = [](FString L) { FString R; for (int32 I = 0; I < L.Len(); ++I) if (L[I] == 0xA7 || ((L[I] == '?' || L[I] == 0xFFFD) && I + 1 < L.Len() && FString(TEXT("0123456789abcdefklmnor")).Contains(FString::Chr(L[I + 1])))) ++I; else R.AppendChar(L[I]); return R.Replace(TEXT("\t"), TEXT(" ")).TrimStartAndEnd(); }; // 0xA7: the sign before a colour; on the way through the console it becomes a question mark
	for (const FString& Raw : Lines) { FString L = Clean(Raw); if (!L.RemoveFromStart(TEXT("- "))) continue; for (const TCHAR* Word : { TEXT(" requires "), TEXT("Install "), TEXT("Replace "), TEXT("Remove "), TEXT(" breaks "), TEXT(" conflicts "), TEXT("incompatible"), TEXT("duplicate") }) if (L.Contains(Word)) { Found.AddUnique(L.TrimStartAndEnd()); break; } }
	if (!Found.Num()) for (const FString& Raw : Lines) for (const TCHAR* Mark : { TEXT("provided by '"), TEXT("requires "), TEXT("encountered an error"), TEXT("has failed to load"), TEXT("Mod loading") }) if (const int32 At = Raw.Find(Mark, ESearchCase::CaseSensitive); At >= 0 && !Raw.Contains(TEXT("\tat "))) { if (FString::Printf(TEXT("%s"), Mark) == TEXT("provided by '")) { FString Id = Raw.Mid(At + 13); int32 End; if (Id.FindChar('\'', End)) Found.AddUnique(TEXT("The mod \"") + Id.Left(End) + TEXT("\" has an error.")); } else Found.AddUnique(Clean(Raw).Right(200)); break; }
	if (!Found.Num()) for (int32 I = Lines.Num() - 1; I >= 0; --I) if (Lines[I].StartsWith(TEXT("Caused by: "))) { Found.Add(Clean(Lines[I].Mid(11)).Left(200)); break; }
	if (!Found.Num()) Found.Add(TEXT("What the mod loader has said lies in Saved/BundledServer/bundled_server.log.")); if (Found.Num() > Most) Found.SetNum(Most); return FString::Join(Found, TEXT("\n"));
}
FString MCMods_AddressMark() { return MCMods().Any() && MCMods().Loader == TEXT("forge") ? TEXT("?FORGE=0") : TEXT(""); }
bool MCMods_Command(const FString& Ours, const FString& Game, const FString& Ask, FString& Args)
{
	const FMCMods& M = MCMods(); if (!M.Any()) return false; IFileManager& Files = IFileManager::Get(); Files.MakeDirectory(*MCMods_Folder(), true); TArray<FString> All = M.Java; All.Add(TEXT("-Dmcunreal.loader=") + M.Loader); All.Add(TEXT("-Dfabric.noGui=true")); All.Add(TEXT("-Djava.awt.headless=true")); /* a loader that finds a mistake may open a window of its own and wait for somebody to close it */ if (Order().Len()) All.Add(FString::Printf(TEXT("\"-Dmcunreal.order=%s\""), *Order())); All.Add(FString::Printf(TEXT("\"-Dmcunreal.args=%s\""), *Ask.TrimStartAndEnd()));
	const FString Door = MCMods_Folder() / TEXT("mcunreal-door.jar"); // NeoForge and Forge find our own start among the mods; Fabric is told where it is, and would take an old one from there instead
	if (M.Loader == TEXT("fabric")) { Files.Delete(*Door, false, true, true); All.Add(FString::Printf(TEXT("\"-Dfabric.addMods=%s\""), *(M.Extra.Num() ? Slashes(Ours) + TEXT(";") + FString::Join(M.Extra, TEXT(";")) : Slashes(Ours)))); All.Add(FString::Printf(TEXT("-cp \"%s;%s\""), *FString::Join(M.Classes, TEXT(";")), *Slashes(Game))); All.Add(M.Main); }
	else
	{
		FString Theirs; if (!FFileHelper::LoadFileToString(Theirs, *M.File)) { UE_LOG(LogMCUnreal, Error, TEXT("MODS: %s is missing"), *M.File); return false; } const FString Home = FPaths::GetPath(M.File); int32 Up = Home.Find(TEXT("/libraries/")); const FString Lib = (Up < 0 ? Home : Home.Left(Up)) + TEXT("/libraries"); // its paths begin at the folder it was put into, but it runs in the folder of the worlds
		TArray<FString> Lines; Theirs.ParseIntoArrayLines(Lines); for (FString& L : Lines) { FString New; static const FString Word = TEXT("libraries"); for (int32 I = 0; I < L.Len(); ) { const bool bBegins = !I || FString(TEXT("; =\"")).Contains(FString::Chr(L[I - 1])), bIs = bBegins && L.Mid(I, Word.Len()) == Word && (I + Word.Len() == L.Len() || FString(TEXT("/;")).Contains(FString::Chr(L[I + Word.Len()]))); if (bIs) { New += Lib; I += Word.Len(); } else New.AppendChar(L[I++]); } L = New; if (Lib.Contains(TEXT(" ")) && L.Contains(Lib) && !L.Contains(TEXT("\""))) { int32 Cut; if (L.StartsWith(TEXT("-p ")) || L.StartsWith(TEXT("-cp "))) { L.FindChar(' ', Cut); L = L.Left(Cut + 1) + TEXT("\"") + L.Mid(Cut + 1) + TEXT("\""); } else L = TEXT("\"") + L + TEXT("\""); } }
		Files.Copy(*Door, *Ours, true, true); All.Append(Lines); All.Add(TEXT("--nogui")); // our own start comes in as a mod
	}
	Args = FString::Join(All, TEXT("\n")); return true;
}

static bool MakeTables(const FString& Dir) // takes some seconds, and happens again only when the mods have changed
{
	FString Java, Classpath, Ours, Game, Args, Said, Wrong; if (!MCMenu_ServerFiles(Java, Classpath) || !Classpath.Split(TEXT(";"), &Ours, &Game) || !MCMods_Command(Ours, Game, FString(), Args)) return false; const double Start = FPlatformTime::Seconds(); const FString File = FPaths::ConvertRelativePathToFull(Dir + TEXT(".args")); int32 Code = -1;
	Args = FString::Printf(TEXT("--enable-native-access=ALL-UNNAMED --sun-misc-unsafe-memory-access=allow \"-Dmcunreal.tables=%s\"\n"), *Slashes(FPaths::ConvertRelativePathToFull(Dir))) + Args; IFileManager::Get().MakeDirectory(*FPaths::GetPath(File), true); FFileHelper::SaveStringToFile(Args, *File, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM); const FString Root = FPaths::ConvertRelativePathToFull(MCWorldFiles::Root());
	FPlatformProcess::ExecProcess(*Java, *FString::Printf(TEXT("\"@%s\""), *File), &Code, &Said, &Wrong, *Root); FFileHelper::SaveStringToFile(Said + TEXT("\n") + Wrong, *(Dir + TEXT(".log")), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM); const bool bOk = FPaths::FileExists(Dir / TEXT("ready.txt")); TArray<FString> Left; IFileManager::Get().FindFiles(Left, *(Dir / TEXT("world*")), false, true); for (const FString& W : Left) IFileManager::Get().DeleteDirectory(*(Dir / W), false, true); UE_LOG(LogMCUnreal, Log, TEXT("MODS: tables for %d mods in %.1f s: %s"), MCMods_Jars().Num(), FPlatformTime::Seconds() - Start, bOk ? TEXT("ready") : TEXT("FAILED")); return bOk;
}
FString MCMods_Table(const TCHAR* File)
{
	static const FString Own = []() -> FString
	{
		const FMCMods& M = MCMods(); const TArray<FString> Jars = M.Any() ? MCMods_Jars() : TArray<FString>(); if (!Jars.Num()) return FString(); FString All = M.Loader + M.Version + TEXT("|3|") MC_VERSION_NAME; for (const FString& E : M.Extra) All += FString::Printf(TEXT("|%lld %lld"), IFileManager::Get().FileSize(*E), IFileManager::Get().GetTimeStamp(*E).ToUnixTimestamp()); if (Order().Len()) All += TEXT("|") + FPaths::GetBaseFilename(Order()); for (const FString& J : Jars) All += FString::Printf(TEXT("|%s %lld %lld"), *FPaths::GetCleanFilename(J), IFileManager::Get().FileSize(*J), IFileManager::Get().GetTimeStamp(*J).ToUnixTimestamp());
		const FString Dir = FPaths::ProjectSavedDir() / TEXT("ModTables") / FMD5::HashAnsiString(*All); return FPaths::FileExists(Dir / TEXT("ready.txt")) || MakeTables(Dir) ? Dir : FString();
	}(); if (Own.Len()) if (const FString P = Own / File; FPaths::FileExists(P)) return P; return FPaths::ProjectContentDir() / TEXT("MCUnreal/Data") / File;
}
const TMap<int32, FMCModItem>& MCMods_Items()
{
	static const TMap<int32, FMCModItem> All = [] { TMap<int32, FMCModItem> M; const FString File = MCMods_Table(TEXT("mcmoditems.txt")); TArray<FString> Lines; if (MCMods().Any() && FPaths::FileExists(File)) FFileHelper::LoadFileToStringArray(Lines, *File); for (const FString& L : Lines) { TArray<FString> P; L.ParseIntoArray(P, TEXT("\t"), false); if (P.Num() < 5) continue; FMCModItem I; I.Name = P[1]; LexFromString(I.Stack, *P[2]); LexFromString(I.Wear, *P[3]); LexFromString(I.Rarity, *P[4]); M.Add(FCString::Atoi(*P[0]), I); } return M; }(); return All;
}
int32 MCItem_Count() { static const int32 N = [] { int32 Most = MCItemIcons::GItemCount; for (const auto& I : MCMods_Items()) Most = FMath::Max(Most, I.Key + 1); return Most; }(); return N; }
int32 MCItem_Wear(int32 Item) { if (Item >= 0 && Item < (int32)MCItemIcons::GItemCount) return MCItemIcons::GItemMaxDamage[Item]; const FMCModItem* I = MCMods_Items().Find(Item); return I ? I->Wear : 0; }

static TArray<TArray<FString>> Lines(const TCHAR* File, int32 Least) // a table of mods as rows of words
{
	TArray<TArray<FString>> Out; TArray<FString> All, W; const FString Path = MCMods().Any() ? MCMods_Table(File) : FString(); if (FPaths::FileExists(Path)) FFileHelper::LoadFileToStringArray(All, *Path); for (const FString& L : All) { L.ParseIntoArray(W, TEXT("\t"), false); if (W.Num() >= Least) Out.Add(W); } return Out;
}
static const TMap<FString, TMap<FString, int32>>& Numbers() { static const auto All = [] { TMap<FString, TMap<FString, int32>> M; for (const auto& L : Lines(TEXT("mcmodnames.txt"), 3)) M.FindOrAdd(L[0]).Add(L[2], FCString::Atoi(*L[1])); return M; }(); return All; }
int32 MCMods_Number(const TCHAR* List, const FString& Name) { const TMap<FString, int32>* L = Numbers().Find(List); const int32* N = L ? L->Find(Name) : nullptr; return N ? *N : -1; }
const TMap<int32, FMCModPart>& MCMods_Parts(const TCHAR* List)
{
	static const TMap<FString, TMap<int32, FMCModPart>> All = [] { TMap<FString, TMap<int32, FMCModPart>> M; for (const auto& L : Lines(TEXT("mcmodshapes.txt"), 4)) M.FindOrAdd(L[0]).Add(FCString::Atoi(*L[1]), { L[2], L[3] }); return M; }(); static const TMap<int32, FMCModPart> None; const auto* L = All.Find(List); return L ? *L : None;
}
const FMCModCreature* MCMods_Creature(int32 Type)
{
	static const TMap<int32, FMCModCreature> All = [] { TMap<int32, FMCModCreature> M; for (const auto& L : Lines(TEXT("mcmodcreatures.txt"), 7)) { FMCModCreature C; C.Name = L[1]; C.Like = L[2]; C.Same = FCString::Atoi(*L[3]); C.Tall = FMath::Clamp(FCString::Atof(*L[4]), 0.05f, 20.0f); C.Wide = FCString::Atof(*L[5]); C.High = FCString::Atof(*L[6]); M.Add(FCString::Atoi(*L[0]), C); } return M; }(); return All.Find(Type);
}
FString MCMods_Skin(const FMCModCreature& C, const FString& Usual, bool bBaby)
{
	if (const int32 Now = MCPacks_Version(); C.LookedAt != Now) // pictures have no fixed place in a mod: the one named like the creature, the shortest path first. It must have the shape of the usual one, or the parts would lie elsewhere
	{
		C.LookedAt = Now; C.Skin.Reset(); FString Mod, Name; C.Name.Split(TEXT(":"), &Mod, &Name); const FString Home = TEXT("assets/") + Mod + TEXT("/textures/entity/"); TArray<FString> Fit; for (const auto& P : MCPacks_Open()) for (const auto& F : P->Files) if (F.Key.StartsWith(Home) && F.Key.EndsWith(TEXT(".png")) && FPaths::GetBaseFilename(F.Key).Contains(Name)) Fit.Add(F.Key.Mid(Home.Len()).LeftChop(4));
		Fit.Sort([&Name](const FString& A, const FString& B) { const bool Ea = FPaths::GetCleanFilename(A) == Name, Eb = FPaths::GetCleanFilename(B) == Name; return Ea != Eb ? Ea : A.Len() != B.Len() ? A.Len() < B.Len() : A < B; }); int32 W = 0, H = 0, Pw, Ph; TArray<uint8> Px; if (MCWorldTexture_Pixels(TEXT("mob/") + Usual, W, H, Px)) for (const FString& F : Fit) if (MCWorldTexture_Pixels(TEXT("mob/") + Mod + TEXT(":") + F, Pw, Ph, Px) && Pw * H == Ph * W) { C.Skin = Mod + TEXT(":") + F; break; }
		UE_LOG(LogMCUnreal, Log, TEXT("MODS: %s looks like %s%s%s"), *C.Name, *C.Like, C.Skin.IsEmpty() ? TEXT("") : TEXT(" with the picture "), *C.Skin);
	}
	return C.Skin.IsEmpty() || bBaby ? Usual : C.Skin;
}

static TMap<FString, int32> OwnNumbers(const FString& List) // name -> number: all blocks and items, of the other lists what mods have added
{
	TMap<FString, int32> N; auto Full = [](const FString& Name) { return Name.Contains(TEXT(":")) ? Name : TEXT("minecraft:") + Name; }; if (List == TEXT("minecraft:item")) for (int32 I = 0; I < MCItem_Count(); ++I) N.Add(Full(MCItemModels::NameOf(I)), I); else if (List == TEXT("minecraft:block")) { for (const FMCBlockState& S : GMCBlockRegistry.States) if (!S.Name.IsEmpty()) N.FindOrAdd(Full(S.Name), S.BlockIdx); } else if (const auto* M = Numbers().Find(List)) N = *M; return N;
}
struct FLists { TArray<FString> Missing; int32 Moved = 0; }; // name spaces that nothing here has; things with other numbers
static FLists Compare(FMCReader& R) // lists by their name space; in each the entries by theirs, in runs of numbers that follow each other
{
	FLists Out; auto Space = [&R] { const FString S = R.ReadUtf(); return S.IsEmpty() ? FString(TEXT("minecraft")) : S; };
	for (int32 Spaces = R.ReadVarInt(); Spaces > 0 && !R.Eof(); --Spaces)
	{
		const FString Home = Space(); for (int32 N = R.ReadVarInt(); N > 0 && !R.Eof(); --N)
		{
			const FString List = Home + TEXT(":") + R.ReadUtf(); const bool bMayLack = R.ReadUByte() & 1, bAll = List == TEXT("minecraft:item") || List == TEXT("minecraft:block"); const TMap<FString, int32> Own = OwnNumbers(List); int32 Last = 0; for (int32 Groups = R.ReadVarInt(); Groups > 0 && !R.Eof(); --Groups)
			{
				const FString Of = Space(); const bool bGame = Of == TEXT("minecraft") && !bAll; for (int32 Runs = R.ReadVarInt(); Runs > 0 && !R.Eof(); --Runs) { int32 Id = Last + R.ReadVarInt(); for (int32 Left = R.ReadVarInt(); Left > 0 && !R.Eof(); --Left, ++Id) { const FString Name = Of + TEXT(":") + R.ReadUtf(); Last = Id; if (bGame) continue; const int32* Mine = Own.Find(Name); if (Mine) Out.Moved += *Mine != Id; else if (!bMayLack) Out.Missing.AddUnique(Of); } }
			}
		}
	}
	return Out;
}

static FString NewOrder; bool MCMods_WantsAgain() { return NewOrder.Len() > 0; }
void MCMods_StartAgain(const FString& Server)
{
	const FString File = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("again.txt")); FFileHelper::SaveStringToFile(FString::Printf(TEXT("-mcorder=\"%s\" -quickPlayMultiplayer=\"%s\""), *NewOrder, *Server), *File, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM); NewOrder.Reset(); constexpr uint8 Again = 77; // the launcher knows this number
	UE_LOG(LogMCUnreal, Log, TEXT("MODS: starting again with the numbers of %s"), *Server); FPlatformMisc::RequestExitWithStatus(false, Again);
}

bool MCMods_Hears(const FString& Channel, FMCReader& R, bool bPlaying, TFunctionRef<void(const TCHAR*, const TArray<uint8>&)> Answer, TFunctionRef<void(FMCReader&)> Joined, FString& Problem)
{
	static const TCHAR* const Setup[] = { TEXT("fabric:registry/sync"), TEXT("c:version"), TEXT("c:register"), TEXT("fabric:split"), TEXT("fabric:mod_protocol/request/v1") }; static const TCHAR* const Play[] = { TEXT("fabric-menu-api-v1:open_screen"), TEXT("fabric:split") }; constexpr int32 Common = 1;
	if (bPlaying && Channel == Play[0]) // a page of a mod with something of its own at the end, which only the mod's own screen could read
	{
		const FString Kind = R.ReadUtf(); const int32 Id = R.ReadUByte(); FNbtTag Title; FMCNbt_ReadTag(R, Title); constexpr int32 Strange = 1 << 20; const int32 Type = MCMods_Number(TEXT("minecraft:menu"), Kind); MCScreen_OpenMenu(Id, Type < 0 ? Strange : Type, MCHud_Text(Title)); UE_LOG(LogMCUnreal, Log, TEXT("MODS: the server opens page %d of the kind %s"), Id, *Kind); return true;
	}
	if (Channel == TEXT("fabric:split")) // the first part says how long the whole packet is
	{
		static TArray<uint8> Whole; static int32 Long = 0; if (!Long) { Long = R.ReadVarInt(); constexpr int32 Most = 64 << 20; if (Long <= 0 || Long > Most) { Long = 0; return true; } Whole.Reset(Long); } const int32 Now = FMath::Min(R.Remaining(), Long - Whole.Num()); Whole.Append(R.Here(), Now); R.Skip(Now); if (Whole.Num() < Long) return true; Long = 0; const TArray<uint8> All = MoveTemp(Whole); FMCReader In(All); In.ReadVarInt(); Joined(In); return true; // the number of the packet comes first
	}
	if (bPlaying) return false;
	if (Channel == TEXT("minecraft:register")) // names with a zero after each: what the server can take. We say which of it we understand
	{
		FString All; while (!R.Eof()) { const uint8 C = R.ReadUByte(); All.AppendChar(C ? (TCHAR)C : TEXT(' ')); } if (!All.Contains(TEXT("fabric:")) && !All.Contains(TEXT("c:version"))) return true;
		TArray<uint8> Ours; for (const TCHAR* Name : Setup) { const FTCHARToUTF8 U(Name); if (Ours.Num()) Ours.Add(0); Ours.Append((const uint8*)U.Get(), U.Length()); } Answer(TEXT("minecraft:register"), Ours); return true;
	}
	FMCWriter W; if (Channel == TEXT("c:version")) { W.WriteVarInt(1); W.WriteVarInt(Common); Answer(TEXT("c:version"), W.Data); return true; } // which versions of the talk we know
	if (Channel == TEXT("c:register")) { W.WriteVarInt(Common); W.WriteUtf(TEXT("play")); W.WriteVarInt(UE_ARRAY_COUNT(Play)); for (const TCHAR* Name : Play) W.WriteUtf(Name); Answer(TEXT("c:register"), W.Data); return true; } // what may be sent to us in the world
	if (Channel == TEXT("fabric:mod_protocol/request/v1")) // the versions of what mods say to each other: those that the server names and mods here have too
	{
		TMap<FString, FString> Own; for (const auto& L : Lines(TEXT("mcmodversions.txt"), 2)) Own.Add(L[0], L[1]); TArray<FString> Both; for (int32 N = R.ReadVarInt(); N > 0 && !R.Eof(); --N) { const FString Id = R.ReadUtf(); R.SkipUtf(); R.SkipUtf(); R.SkipUtf(); if (Own.Contains(Id)) Both.Add(Id); }
		W.WriteVarInt(Both.Num()); for (const FString& Id : Both) { W.WriteUtf(Id); W.WriteUtf(Own[Id]); } W.WriteVarInt(0); Answer(TEXT("fabric:mod_protocol/response/v1"), W.Data); return true;
	}
	if (Channel != Setup[0]) return false; TArray<uint8> Sent(R.Here(), R.Remaining()); const FLists L = Compare(R); UE_LOG(LogMCUnreal, Log, TEXT("MODS: the server's lists: %d name spaces missing here, %d numbers are others"), L.Missing.Num(), L.Moved);
	if (L.Missing.Num()) { Problem = TEXT("This server has mods that you do not have: ") + FString::Join(L.Missing, TEXT(", ")).Left(200) + TEXT(". Put the same mods into your mods folder (launcher, Settings)."); return true; } if (!L.Moved) { Answer(TEXT("fabric:registry/sync/complete"), {}); return true; }
	const FString File = Slashes(FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("ModTables") / FMD5::HashBytes(Sent.GetData(), Sent.Num()) + TEXT(".order"))); const bool bTried = Order() == File; // the same order did not help: other versions of the mods
	if (bTried || !FParse::Param(FCommandLine::Get(), TEXT("mcagain")) || !FFileHelper::SaveArrayToFile(Sent, *File)) Problem = TEXT("This server has other mods, or other versions of them, than your mods folder."); else { NewOrder = File; Problem = TEXT("This server counts the things of its mods in another order. MCUnreal starts again for it."); } return true;
}
