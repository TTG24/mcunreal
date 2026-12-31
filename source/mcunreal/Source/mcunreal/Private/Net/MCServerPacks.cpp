#include "Net/MCServerPacks.h"
#include "World/MCModModels.h"
#include "Net/MCMods.h"
#include "Algo/AnyOf.h"
#include "Net/MCZipFile.h"
#include "Net/MCPackAtlas.h"
#include "Algo/Reverse.h"
#include "Async/ParallelFor.h"
#include "Containers/Ticker.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Framework/Application/IInputProcessor.h"
#include "Framework/Application/SlateApplication.h"
#include "Gui/MCHud.h"
#include "Gui/MCLoadingOverlay.h"
#include "IImageWrapperModule.h"
#include "Modules/ModuleManager.h"
#include "Render/MCAtlasLayout.h" // MCAtlas
#include "Widgets/SLeafWidget.h"
#include "World/MCModels.h"
#include "Gui/MCTooltip.h"
#include "Internationalization/Regex.h"
#include "Player/MCOptions.h"
#include "MCUnreal.h"
#include "Net/MCConnection.h"
#include "Net/MCProtocol.h"      // MCWire::Protocol = 778 (MCProtocol.h:10), the X-Minecraft-Version-ID header
#include "Gui/MCGameScreens.h"   // GMCGameScreens
#include "Gui/MCMainMenu.h"      // GMCConnectStatusKey (MCMainMenu.h:154)
#include "Gui/MCChat.h"          // GMCBootState / EMCBootState (MCChat.h:25)
#include "Gui/MCTooltip.h"       // MCLang (MCTooltip.h:28)
#include "Http.h"                // FHttpModule::Get().CreateRequest (mcunreal.Build.cs:30 "HTTP")
#include "Misc/Paths.h"          // FPaths::ProjectSavedDir
#include "Misc/FileHelper.h"     // FFileHelper::LoadFileToArray / SaveArrayToFile
#include "Misc/SecureHash.h"     // FSHA1::HashBuffer -> FSHAHash::ToString
#include "HAL/FileManager.h"     // IFileManager::Get().MakeDirectory / FileExists / Delete
#include "Async/Async.h"         // AsyncTask(ENamedThreads::GameThread, ...) off the HTTP thread
#include "Render/MCTextureUtil.h"
#include "Dom/JsonObject.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Gui/MCGuiDraw.h"
#include "Gui/MCItemIcon.h"
#include "World/MCPackItems.h"
#include "World/MCPackModels.h"
#include "zlib.h"

TMap<FString, FString> GMCServerPackMeta; TMap<FString, FMCPackTexture> GMCServerPackTextures; // what the packs give, the highest pack wins (MCPacks_Apply)
TMap<FString, TArray<FMCPackSound>> GMCServerPackSounds; // sounds.json registrations, lowest pack first
TMap<FString, TArray<uint8>> GMCServerPackOgg;               // sounds/*.ogg, key "ns/sounds/x.ogg"
TMap<FString, FString> GMCServerPackLangOwn; TMap<FString, FString> GMCServerPackLang; // the chosen language and en_us.json
static TArray<FString> GMCPacksSkipped; // packs of the options this start leaves out
static void ReadSounds(const TArray<uint8>& Json, const FString& NS, TMap<FString, TArray<FMCPackSound>>& Out); FString MCPack_LangFormat(const FString& S); void MCPacks_Reload();
int32 GMCServerPackLangVersion = 0;                          // counts the reloads; drops the MCLang_ItemName cache
TMap<FString, FString> GMCServerPackModelJson; // assets/<ns>/{items,models,equipment,blockstates}/**.json as text

// ---- one pack: zip or folder

static bool LoadZip(const TArray<uint8>& File, TMap<FString, TArray<uint8>>& Out) // what the client can use of it; no path that leads out of the pack, and not more than 1 GB in all
{
	Out.Empty(); const FMCZipIn Zip(File); int64 Room = 1ll << 30; for (const FMCZipIn::FPart& P : Zip.Parts)
	{
		const FString& N = P.Name; if ((!N.StartsWith(TEXT("assets/")) && !N.Contains(TEXT("/assets/")) && N != TEXT("pack.mcmeta")) || N.Contains(TEXT("..")) || N.Contains(TEXT("\\")) || N.Contains(TEXT(":")) || N.StartsWith(TEXT("/"))) continue;
		if (const int64 Needs = FMath::Max(P.Size, P.Packed); Needs <= Room) if (TArray<uint8> Data; Zip.Take(P, Data)) { Room -= Needs; Out.Add(N, MoveTemp(Data)); }
	}
	return Zip.bZip;
}

// The versions that a pack (bPack) or an overlay in it says it fits, as major << 32 | minor. It may say so in the new way (min_format, max_format), in the old one (a range of whole numbers) and, a pack, with one number.
// LastOld: the last version that knew only the old way: what still wants to fit there must say it both ways, and the same. False: it contradicts itself.
bool MCPacks_Range(const FJsonObject& O, const int32 LastOld, const bool bPack, const bool bNeedOld, int64& Lo, int64& Hi, bool* bNone, int32* LowestMajor)
{
	bool bWrong = false; struct FSpan { int32 A, B; }; auto Whole = [&bWrong](const TSharedPtr<FJsonValue>& V) { const bool bIs = V && V->Type == EJson::Number; bWrong |= !bIs; return bIs ? (int32)V->AsNumber() : 0; };
	auto Version = [&](const TCHAR* Key, int32 Minor) -> TOptional<int64> { const TSharedPtr<FJsonValue> V = O.TryGetField(Key); if (!V) return {}; TArray<TSharedPtr<FJsonValue>> L = { V }; if (V->Type == EJson::Array) L = V->AsArray(); const int32 Major = Whole(L.Num() ? L[0] : nullptr); if (L.Num() > 1) Minor = Whole(L[1]); bWrong |= Major < 0 || Minor < 0; return (int64)Major << 32 | (uint32)Minor; };
	const TOptional<int64> First = Version(TEXT("min_format"), 0), Last = Version(TEXT("max_format"), MAX_int32); TOptional<FSpan> Old; TOptional<int32> One; if (const TSharedPtr<FJsonValue> V = O.TryGetField(bPack ? TEXT("supported_formats") : TEXT("formats")))
	{
		TArray<TSharedPtr<FJsonValue>> L = { V, V }; if (V->Type == EJson::Array) L = V->AsArray(); else if (V->Type == EJson::Object) L = { V->AsObject()->TryGetField(TEXT("min_inclusive")), V->AsObject()->TryGetField(TEXT("max_inclusive")) }; if (L.Num() == 2) Old = FSpan{ Whole(L[0]), Whole(L[1]) }; bWrong |= !Old || Old->A > Old->B;
	}
	if (bPack) if (const TSharedPtr<FJsonValue> V = O.TryGetField(TEXT("pack_format"))) One = Whole(V); const int32 A = First ? (int32)(*First >> 32) : 0, B = Last ? (int32)(*Last >> 32) : 0; if (LowestMajor) *LowestMajor = FMath::Min(First ? A : MAX_int32, Old ? Old->A : MAX_int32); if (bNone) *bNone = !First && !Last && !Old;
	if (bWrong || First.IsSet() != Last.IsSet() || (bNeedOld && !Old)) return false; auto OneIn = [&](int32 From, int32 To, bool bMayLack) { return !bPack || (One ? *One >= FMath::Max(From, 15) && *One <= To : bMayLack); }; // the single number must lie in the range
	if (First) { const bool bNewOnly = A > LastOld && !bNeedOld, bSame = Old && Old->A == A && (Old->B == B || Old->B == LastOld); Lo = *First; Hi = *Last; return Lo <= Hi && (bNewOnly ? !Old : bSame) && OneIn(A, B, bNewOnly); }
	if (!Old && One) Old = FSpan{ *One, *One }; else if (!Old || !OneIn(Old->A, Old->B, false)) return false; Lo = (int64)Old->A << 32; Hi = (int64)Old->B << 32; return Old->B <= LastOld;
}

namespace
{
	constexpr int64 MCPacks_Now = 104ll << 32; // resource pack format 104.0
	TSharedPtr<FJsonObject> MCPacks_Json(const TArray<uint8>& B) { TSharedPtr<FJsonObject> R; FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(FString::ConstructFromPtrSize((const UTF8CHAR*)B.GetData(), B.Num())), R); return R; }
	bool MCPacks_ValidPath(const FString& S) { for (const TCHAR C : S) if (!((C >= 'a' && C <= 'z') || (C >= '0' && C <= '9') || C == '_' || C == '-' || C == '.' || C == '/')) return false; return true; }

	bool MCPacks_Overlays(const TSharedPtr<FJsonObject>& Root, TArray<FString>& Out)
	{
		const TSharedPtr<FJsonObject>* Sec = nullptr; const TArray<TSharedPtr<FJsonValue>>* L = nullptr; if (!Root->TryGetObjectField(TEXT("overlays"), Sec)) return true; if (!(*Sec)->TryGetArrayField(TEXT("entries"), L)) return false;
		int32 Lowest = MAX_int32; for (const auto& V : *L) { const TSharedPtr<FJsonObject>* O = nullptr; if (!V->TryGetObject(O)) return false; int64 A, B; int32 M = MAX_int32; MCPacks_Range(**O, 64, false, false, A, B, nullptr, &M); Lowest = FMath::Min(Lowest, M); }
		for (const auto& V : *L)
		{
			const TSharedPtr<FJsonObject> O = V->AsObject(); FString D; if (!O->TryGetStringField(TEXT("directory"), D) || D.IsEmpty()) return false; for (const TCHAR C : D) if (!FChar::IsAlnum(C) && C != '-' && C != '_' && C != '.') return false;
			int64 A = 0, B = 0; bool bNone = false; if (!MCPacks_Range(*O, 64, false, Lowest <= 64, A, B, &bNone, nullptr)) { if (bNone) { UE_LOG(LogMCUnreal, Warning, TEXT("PACK: Unknown or broken overlay entry %s"), *D); continue; } return false; }
			if (A <= MCPacks_Now && MCPacks_Now <= B) Out.Add(D + TEXT("/"));
		}
		return true;
	}

	struct FMCPackSeen { FDateTime Time; int64 Size = -1; TSharedPtr<const FMCPackFiles> P; }; TMap<FString, FMCPackSeen> GMCPackSeen; FCriticalSection GMCPackSeenLock; // zip files that have not changed are not read again

}
TSharedPtr<const FMCPackFiles> MCPacks_OpenFile(const FString& Path, const FString& Name) // any thread
	{
		IFileManager& FM = IFileManager::Get(); const bool bDir = FM.DirectoryExists(*Path); const FDateTime Time = FM.GetTimeStamp(*Path); const int64 Size = FM.FileSize(*Path);
		{ FScopeLock Lock(&GMCPackSeenLock); if (const FMCPackSeen* K = GMCPackSeen.Find(Path); !bDir && K && K->P && K->Time == Time && K->Size == Size) return K->P; }
		TMap<FString, TArray<uint8>> All;
		if (bDir) { TArray<FString> Fs; FM.FindFilesRecursive(Fs, *Path, TEXT("*"), true, false); for (const FString& X : Fs) { FString Rel = X; if (!FPaths::MakePathRelativeTo(Rel, *(Path / TEXT("")))) continue; TArray<uint8> B; if (FM.FileSize(*X) < (64 << 20) && FFileHelper::LoadFileToArray(B, *X)) All.Add(Rel.Replace(TEXT("\\"), TEXT("/")), MoveTemp(B)); } }
		else { TArray<uint8> Zip; if (!FFileHelper::LoadFileToArray(Zip, *Path) || !LoadZip(Zip, All)) { UE_LOG(LogMCUnreal, Warning, TEXT("PACK: cannot open %s"), *Name); return nullptr; } }
		TSharedRef<FMCPackFiles> R = MakeShared<FMCPackFiles>(); R->Name = Name; TArray<FString> Overlays; TSharedPtr<FJsonObject> Root; const TSharedPtr<FJsonObject>* Sec = nullptr; const TArray<TSharedPtr<FJsonValue>>* L = nullptr;
		if (const TArray<uint8>* M = All.Find(TEXT("pack.mcmeta"))) Root = MCPacks_Json(*M);
		if (Root)
		{
			R->bMeta = Root->TryGetObjectField(TEXT("pack"), Sec) && (*Sec)->HasField(TEXT("description")); R->bMeta &= MCPacks_Overlays(Root, Overlays); int64 A = 0, B = 0; R->bFits = R->bMeta && MCPacks_Range(**Sec, 64, true, false, A, B, nullptr, nullptr) && A <= MCPacks_Now && MCPacks_Now <= B;
			if (Root->TryGetObjectField(TEXT("filter"), Sec) && (*Sec)->TryGetArrayField(TEXT("block"), L)) for (const auto& V : *L) { const TSharedPtr<FJsonObject>* O = nullptr; if (!V->TryGetObject(O)) continue; FString N, P; (*O)->TryGetStringField(TEXT("namespace"), N); (*O)->TryGetStringField(TEXT("path"), P); R->Filter.Emplace(N, P); }
			if (Root->TryGetObjectField(TEXT("language"), Sec)) for (const auto& V : (*Sec)->Values) { const TSharedPtr<FJsonObject>* O = nullptr; FMCPackLanguage G; G.Code = FString(V.Key); if (!V.Value->TryGetObject(O) || G.Code.Len() > 16 || !(*O)->TryGetStringField(TEXT("name"), G.Name) || !(*O)->TryGetStringField(TEXT("region"), G.Region) || G.Name.IsEmpty() || G.Region.IsEmpty()) continue; (*O)->TryGetBoolField(TEXT("bidirectional"), G.bRightToLeft); R->Languages.Add(G); }
		}
		for (int32 Pass = -1; Pass < Overlays.Num(); ++Pass) for (const auto& E : All)
		{
			FString Key = E.Key; if (Pass >= 0 && !Key.RemoveFromStart(Overlays[Pass], ESearchCase::CaseSensitive)) continue; if (!Key.StartsWith(TEXT("assets/"), ESearchCase::CaseSensitive)) continue;
			if (!MCPacks_ValidPath(Key)) { UE_LOG(LogMCUnreal, Warning, TEXT("PACK: Invalid path in pack: %s, ignoring"), *Key); continue; } R->Files.Add(Key, E.Value);
		}
		if (!bDir) { FScopeLock Lock(&GMCPackSeenLock); FMCPackSeen& K = GMCPackSeen.FindOrAdd(Path); K.Time = Time; K.Size = Size; K.P = R; } return R;
	}

TArray<FString> MCPacks_Selected()
{
	TArray<FString> R; TSharedPtr<FJsonValue> V; if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(GMCOptions.Strings.FindRef(TEXT("resourcePacks"))), V) || !V || V->Type != EJson::Array) return R;
	for (const auto& E : V->AsArray()) { FString S; if (E->TryGetString(S)) R.AddUnique(S); } return R;
}

FString MCPacks_ListText(const TArray<FString>& Ids) { FString J; for (const FString& S : Ids) J += (J.IsEmpty() ? TEXT("\"") : TEXT(",\"")) + S.ReplaceCharWithEscapedChar() + TEXT("\""); return TEXT("[") + J + TEXT("]"); }

static FString MCPacks_PathOf(const FString& Id) // the repository: the built-in packs and the resourcepacks folder; empty = no such pack
{
	if (Id == TEXT("programmer_art") || Id == TEXT("high_contrast")) return FPaths::ProjectContentDir() / TEXT("MCUnreal/ResourcePacks") / Id + TEXT(".zip");
	if (!Id.StartsWith(TEXT("file/")) || Id.Contains(TEXT("..")) || Id.Mid(5).Contains(TEXT("/")) || Id.Contains(TEXT("\\")) || Id.Contains(TEXT(":"))) return FString(); const FString P = FPaths::ProjectSavedDir() / TEXT("resourcepacks") / Id.Mid(5); return FPaths::FileExists(P) || FPaths::DirectoryExists(P) ? P : FString();
}

static void MCPacks_LoadSelected()
{
	TArray<FString> Ids = MCPacks_Selected(), Keep, Bad, Skip; TSharedPtr<FJsonValue> V; if (FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(GMCOptions.Strings.FindRef(TEXT("incompatibleResourcePacks"))), V) && V && V->Type == EJson::Array) for (const auto& E : V->AsArray()) { FString S; if (E->TryGetString(S)) Bad.Add(S); }
	for (const FString& Id : Ids)
	{
		if (Id == TEXT("vanilla")) { Keep.Add(Id); continue; } FString Real = Id, Path = MCPacks_PathOf(Id); if (Path.IsEmpty() && !Id.StartsWith(TEXT("file/"))) { Real = TEXT("file/") + Id; Path = MCPacks_PathOf(Real); }
		const TSharedPtr<const FMCPackFiles> P = Path.IsEmpty() ? nullptr : MCPacks_OpenFile(Path, Real); if (!P || !P->bMeta) { UE_LOG(LogMCUnreal, Warning, TEXT("PACK: Removed resource pack %s from options because it doesn't seem to exist anymore"), *Id); continue; }
		const bool bFits = P->bFits || !Real.StartsWith(TEXT("file/")); if (!bFits && !Bad.Contains(Id)) { UE_LOG(LogMCUnreal, Warning, TEXT("PACK: Removed resource pack %s from options because it is no longer compatible"), *Id); continue; }
		Keep.Add(Real); if (bFits && Bad.Contains(Id)) { UE_LOG(LogMCUnreal, Log, TEXT("PACK: Removed resource pack %s from incompatibility list because it's now compatible"), *Id); Bad.Remove(Id); Skip.Add(Real); } // Java leaves it out of this start's selection
	}
	if (Keep != Ids) GMCOptions.Strings.Add(TEXT("resourcePacks"), MCPacks_ListText(Keep)); if (Skip.Num()) GMCOptions.Strings.Add(TEXT("incompatibleResourcePacks"), MCPacks_ListText(Bad)); GMCPacksSkipped = Skip;
}

namespace
{
	struct FMCPackMade // made in the background, taken over by the game thread
	{
		FMCPackStack Stack; TMap<FString, FMCPackTexture> Textures; TMap<FString, FString> Meta, Models, Lang, LangOwn; FString LangCode; TMap<FString, TArray<FMCPackSound>> Sounds; TMap<FString, TArray<uint8>> Ogg;
	};
	const TCHAR* const MCPacks_OfMod = TEXT("mod/");
	struct FMCPackWant { TArray<TPair<FString, FString>> Packs; FString Lang; }; // (path, name), lowest first

	FMCPackStack GMCPackStack; int32 GMCPackVersion = 0;

	FMCPackWant MCPacks_Want()
	{
		FMCPackWant W; W.Lang = MCLang_Selected(); TArray<FString> Ids = MCPacks_Selected(); const int32 Vanilla = Ids.Find(TEXT("vanilla")); if (Vanilla >= 0) Ids.RemoveAt(0, Vanilla + 1); // what lies below the game's own files is covered by them
		if (MCMods().Any()) for (const FString& J : MCMods_Jars()) W.Packs.Emplace(J, FString(MCPacks_OfMod) + FPaths::GetCleanFilename(J)); // below all others: a pack may give a mod another look
		for (const FString& Id : Ids) if (const FString P = MCPacks_PathOf(Id); !P.IsEmpty() && !GMCPacksSkipped.Contains(Id)) W.Packs.Emplace(P, Id);
		for (const FString& P : GMCServerPacks.Source) W.Packs.Emplace(P, TEXT("server")); return W; // fixed at the top, the newest highest
	}

	void ReadWords(const TArray<uint8>& File, const FString& Pack, TMap<FString, FString>& Out) // a language file
	{
		static const FString Ours[] = { TEXT("menu.custom_options"), TEXT("menu.custom_screen_info") }; const TSharedPtr<FJsonObject> All = MCPacks_Json(File); if (!All) { UE_LOG(LogMCUnreal, Warning, TEXT("PACK: the words of pack %s cannot be read"), *Pack); return; } // Ours: warnings about what a server shows; no pack may change them
		for (const auto& W : All->Values) { const FString Key(W.Key); FString Text; if (Algo::AnyOf(Ours, [&Key](const FString& No) { return Key.StartsWith(No); })) { UE_LOG(LogMCUnreal, Warning, TEXT("PACK: %s must not change %s"), *Pack, *Key); } else if (W.Value->Type == EJson::Number) Out.Add(Key, FString::SanitizeFloat(W.Value->AsNumber(), 0)); else if (W.Value->TryGetString(Text)) Out.Add(Key, MCPack_LangFormat(Text)); }
	}
	struct FPackSorter // puts every file of the packs where the game looks for it. A later pack lies over the ones before it
	{
		FMCPackMade& M; const FString OwnWords; TMap<FString, const TArray<uint8>*> Pictures; explicit FPackSorter(FMCPackMade& Made) : M(Made), OwnWords(TEXT("lang/") + Made.LangCode + TEXT(".json")) {}
		static FString Text(const TArray<uint8>& B) { return FString::ConstructFromPtrSize((const UTF8CHAR*)B.GetData(), B.Num()); }
		bool Model(const FString& Space, const FString& Name, const TArray<uint8>& B) // in one list, with the kind before the name
		{
			static const TPair<FString, FString> Kinds[] = { { TEXT("models/"), FString() }, { TEXT("items/"), TEXT("items|") }, { TEXT("equipment/"), TEXT("equipment|") }, { TEXT("blockstates/"), TEXT("blockstates|") } }; for (const auto& K : Kinds) if (Name.StartsWith(K.Key)) { M.Models.Add(K.Value + Space + TEXT(":") + Name.Mid(K.Key.Len()).LeftChop(5), Text(B)); return true; } return false;
		}
		void Take(const FMCPackFiles& Pack)
		{
			for (const auto& F : Pack.Files) if (F.Key.EndsWith(TEXT(".png")) && F.Key.Contains(TEXT("/textures/"))) { Pictures.Add(F.Key, &F.Value); M.Meta.Remove(F.Key); } // the notes on a picture come from the same pack or a later one, so all pictures go first
			for (const auto& F : Pack.Files)
			{
				const FStringView Path = FStringView(F.Key).RightChop(7); int32 Cut; if (!Path.FindChar('/', Cut)) continue; const FString Space(Path.Left(Cut)), Name(Path.RightChop(Cut + 1)); // "assets/" space "/" name
				if (Name.EndsWith(TEXT(".png.mcmeta"))) { if (Name.StartsWith(TEXT("textures/"))) M.Meta.Add(F.Key.LeftChop(7), Text(F.Value)); } else if (Name.EndsWith(TEXT(".ogg"))) { if (Name.StartsWith(TEXT("sounds/"))) M.Ogg.Add(FString(Path), F.Value); }
				else if (!Name.EndsWith(TEXT(".json")) || Model(Space, Name, F.Value)) continue; else if (Name == TEXT("sounds.json")) ReadSounds(F.Value, Space, M.Sounds); else if (Name == TEXT("lang/en_us.json")) ReadWords(F.Value, Pack.Name, M.Lang); else if (Name == OwnWords) ReadWords(F.Value, Pack.Name, M.LangOwn);
			}
		}
		static bool Fits(const TArray<uint8>& B) // looks at the size it claims to have before anything is unpacked: a tiny file can claim a huge picture
		{
			auto At = [&B](int32 I) { uint64 N = 0; for (int32 K = 0; K < 4; ++K) N = N << 8 | B[I + K]; return N; }; if (B.Num() < 24) return false; const uint64 W = At(16), H = At(20); return W <= 8192 && H <= 16384 && W * H <= 16 << 20;
		}
		void Unpack(std::atomic<float>& Progress) // on all threads
		{
			struct FWork { const FString* Key; const TArray<uint8>* File; FMCPackTexture Out; }; TArray<FWork> Work; for (const auto& P : Pictures) Work.Add({ &P.Key, P.Value }); std::atomic<int32> Done{ 0 }; ParallelFor(Work.Num(), [&](int32 I) { FWork& W = Work[I]; if (!Fits(*W.File) || !MCDecodePngToBGRA(*W.File, W.Out.W, W.Out.H, W.Out.BGRA)) W.Out.W = 0; Progress = 0.3f + 0.3f * ++Done / Work.Num(); });
			M.Textures.Reserve(Work.Num()); for (FWork& W : Work) { if (W.Out.W <= 0 || W.Out.H <= 0) { UE_LOG(LogMCUnreal, Error, TEXT("PACK: Failed to load texture %s"), **W.Key); MCPack_MissingPicture(W.Out); M.Meta.Remove(*W.Key); } M.Textures.Add(*W.Key, MoveTemp(W.Out)); }
		}
	};
	void HideFiles(FMCPackStack& Stack) // a pack may say that files of the packs below it do not count
	{
		for (int32 I = 1; I < Stack.Num(); ++I) if (Stack[I]->Filter.Num()) { const FMCPackStack By = { Stack[I] }; for (int32 Below = 0; Below < I; ++Below) { const TSharedRef<FMCPackFiles> Left = MakeShared<FMCPackFiles>(*Stack[Below]); for (auto It = Left->Files.CreateIterator(); It; ++It) if (MCPackRes_Hidden(By, It.Key())) It.RemoveCurrent(); Stack[Below] = Left; } }
	}
	void MCPacks_Make(const FMCPackWant& W, FMCPackMade& M, std::atomic<float>& Progress) // any thread
	{
		M.LangCode = W.Lang; for (const auto& P : W.Packs) if (const TSharedPtr<const FMCPackFiles> F = MCPacks_OpenFile(P.Key, P.Value); F && (F->bMeta || P.Value.StartsWith(MCPacks_OfMod))) M.Stack.Add(F); Progress = 0.2f; HideFiles(M.Stack); FPackSorter Sort(M); for (const auto& P : M.Stack) Sort.Take(*P); Progress = 0.3f; Sort.Unpack(Progress); MCPackAtlas_Apply(M.Stack, M.Textures, M.Meta); Progress = 0.7f;
	}

	constexpr int32 MCPacks_Steps = 6;
	bool MCPacks_Apply(FMCPackMade& M, int32 Step) // game thread, one step a frame; false = the packs cannot be used
	{
		switch (Step)
		{
		case 0:
			GMCPackStack = M.Stack; GMCServerPackTextures = MoveTemp(M.Textures); GMCServerPackMeta = MoveTemp(M.Meta); GMCServerPackModelJson = MoveTemp(M.Models); MCModModels::AddPictures(); ++GMCPackVersion;
			MCPackModels_Clear(); MCPackItems_Clear(); FMCModelStore::ApplyPacks(); // block models, then the atlas they need; every chunk is meshed again
			for (int32 i = 0; i < MCAtlas().Num(); ++i) if (const FMCPackTexture* T = GMCServerPackTextures.Find(MCAtlas_TexturePath(MCAtlas().Names[i]))) if (T->W != (int32)MCAtlas().Rects[i].W || T->H != (int32)MCAtlas().Rects[i].H) return false; // MCAtlas_Restitch kept the plain atlas
			MCRebuildBlockAtlas(); return true;
		case 1: MCGui_ReloadPackTextures(); return true;
		case 2: MCGui_ApplyPackFonts(); return true;
		case 3: MCItemIcon::ReloadPackTextures(); return true;
		case 4: GMCServerPackSounds = MoveTemp(M.Sounds); GMCServerPackOgg = MoveTemp(M.Ogg); GMCServerPackLang = MoveTemp(M.Lang); MCLang_PacksChanged(); GMCServerPackLangOwn.Reset(); if (MCLang_Code() == M.LangCode) GMCServerPackLangOwn = MoveTemp(M.LangOwn); ++GMCServerPackLangVersion; // only a language that somebody defines is
		default: MCPackSheets_Refill(); MCPackModels_Clear(); MCPackItems_Clear(); return true;
		}
	}

	struct FMCPackReload
	{
		bool bUp = false, bRecovery = false, bAgain = false, bFinished = false; int32 Step = 0; double Start = 0; FMCLoadingOverlay Overlay; TSharedPtr<FMCPackMade> Made; TFuture<void> Job; TSharedPtr<std::atomic<float>> Progress; TSharedPtr<SWidget> Widget; TSharedPtr<IInputProcessor> Input;
	} GMCReload;

	class SMCPackOverlay : public SLeafWidget
	{
	public:
		SLATE_BEGIN_ARGS(SMCPackOverlay) {} SLATE_END_ARGS()
		void Construct(const FArguments&) { SetCanTick(false); SetVisibility(EVisibility::HitTestInvisible); }
		virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D::ZeroVector; }
		virtual int32 OnPaint(const FPaintArgs&, const FGeometry& G, const FSlateRect&, FSlateWindowElementList& Out, int32 Layer, const FWidgetStyle&, bool) const override
		{
			if (!GMCReload.bUp) return Layer; const FVector2D Win(MCGui_WindowSize(Out)); const FMCGuiScale S = MCGui_Scale(Win, Win); /* as every page: with 125 or 150 % text size in Windows the logo stood too large and too far right, and clicks landed beside the buttons */ FMCGuiList L = MCGui_List();
			const float Real = GMCReload.Progress ? GMCReload.Progress->load() : 1.0f; GMCReload.Overlay.Draw(L, S.GuiW, S.GuiH, FPlatformTime::Seconds() * 1000.0, GMCReload.bFinished ? 1.0f : FMath::Min(Real, 0.9999f), GMCOptions.Get(TEXT("darkMojangStudiosBackground")) > 0.0);
			return MCGui_Paint(L, S, Out, Layer);
		}
	};

	class FMCPackInput : public IInputProcessor
	{
	public:
		virtual void Tick(const float, FSlateApplication&, TSharedRef<ICursor>) override {}
		virtual bool HandleMouseButtonDownEvent(FSlateApplication&, const FPointerEvent&) override { return GMCReload.bUp; }
		virtual bool HandleMouseButtonDoubleClickEvent(FSlateApplication&, const FPointerEvent&) override { return GMCReload.bUp; }
		virtual bool HandleMouseWheelOrGestureEvent(FSlateApplication&, const FPointerEvent&, const FPointerEvent*) override { return GMCReload.bUp; }
	};

	bool MCPacks_Tick(float);

	void MCPacks_Down()
	{
		if (GMCReload.Widget && GEngine && GEngine->GameViewport) GEngine->GameViewport->RemoveViewportWidgetContent(GMCReload.Widget.ToSharedRef()); if (GMCReload.Input && FSlateApplication::IsInitialized()) FSlateApplication::Get().UnregisterInputPreProcessor(GMCReload.Input);
		GMCReload.Widget.Reset(); GMCReload.Input.Reset(); GMCReload.bUp = false;
	}

	void MCPacks_StartReload(bool bRecovery)
	{
		MCPacks_NeedTick(); if (GMCReload.bUp && !bRecovery) { GMCReload.bAgain = true; return; } // once this overlay is gone
		MCPackVanilla_Init(); FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper")); FMCPackReload& R = GMCReload; R.bRecovery = bRecovery; R.bFinished = false; R.Step = 0; R.Start = FPlatformTime::Seconds(); R.Made = MakeShared<FMCPackMade>(); R.Progress = MakeShared<std::atomic<float>>(0.0f);
		if (bRecovery) GMCPacksSkipped.Reset(); R.Job = Async(EAsyncExecution::ThreadPool, [W = MCPacks_Want(), M = R.Made, P = R.Progress] { MCPacks_Make(W, *M, *P); });
		R.Overlay.Start(FPlatformTime::Seconds() * 1000.0, !bRecovery);
		if (!R.bUp && GEngine && GEngine->GameViewport && FSlateApplication::IsInitialized()) { SAssignNew(R.Widget, SMCPackOverlay); GEngine->GameViewport->AddViewportWidgetContent(R.Widget.ToSharedRef(), 10000); R.Input = MakeShared<FMCPackInput>(); FSlateApplication::Get().RegisterInputPreProcessor(R.Input, 0); } R.bUp = true;
		UE_LOG(LogMCUnreal, Log, TEXT("PACK: Reloading ResourceManager: vanilla%s"), *[] { FString S; for (const auto& P : MCPacks_Want().Packs) S += TEXT(", ") + P.Value; return S; }());
	}

	void MCPacks_FailToast() { GMCHud.Toasts.AddSystemToast(MCToastId::PackLoadFailure, MCPlainText(MCLang(TEXT("resourcePack.load_fail"))), FMCRichText(), -1); }

	void MCPacks_Failed()
	{
		if (GMCReload.bRecovery || !MCPacks_Want().Packs.Num()) { GMCServerPacks.Reloaded(false); GMCServerPacks.Source.Reset(); MCPacks_Down(); if (UMCConnection* C = GMCReload.bRecovery ? GMCServerPacks.Conn : nullptr) { C->Disconnect(MCLang(TEXT("multiplayer.status.quitting"))); GMCGameScreens.Close(); GMCBootState = EMCBootState::Menu; } MCPacks_FailToast(); return; } // to the title; the plain files always load here
		UE_LOG(LogMCUnreal, Log, TEXT("PACK: Caught error loading resourcepacks, removing all selected resourcepacks")); GMCServerPacks.Reloaded(false);
		GMCOptions.Strings.Add(TEXT("resourcePacks"), TEXT("[]")); GMCOptions.Strings.Add(TEXT("incompatibleResourcePacks"), TEXT("[]")); GMCOptions.Save(FPaths::ProjectSavedDir() / TEXT("options.txt")); MCPacks_StartReload(true);
	}

	bool MCPacks_Tick(float)
	{
		GMCServerPacks.Settle(); FMCPackReload& R = GMCReload; if (!R.bUp) { if (R.bAgain) { R.bAgain = false; MCPacks_StartReload(false); } return true; }
		const double Ms = (FPlatformTime::Seconds() - R.Start) * 1000.0;
		if (!R.bFinished)
		{
			if (!R.Job.IsReady() || (!R.bRecovery && Ms < 500.0)) return true; // half swapped pictures stay behind the full cover
			if (R.Step < MCPacks_Steps) { if (!MCPacks_Apply(*R.Made, R.Step)) { MCPacks_Failed(); return true; } ++R.Step; *R.Progress = 0.7f + 0.3f * R.Step / MCPacks_Steps; return true; }
			if (!R.bRecovery && Ms < 1000.0) return true;
			R.bFinished = true; const bool bRecovered = R.bRecovery; R.Made.Reset(); { const FMCPackWant W = MCPacks_Want(); FScopeLock Lock(&GMCPackSeenLock); for (auto It = GMCPackSeen.CreateIterator(); It; ++It) if (!W.Packs.ContainsByPredicate([&It](const TPair<FString, FString>& P) { return P.Key == It.Key(); })) It.RemoveCurrent(); } if (!R.bAgain) GMCServerPacks.Reloaded(true); // packs out of use leave the memory
			 if (bRecovered) MCPacks_FailToast(); UE_LOG(LogMCUnreal, Log, TEXT("PACK: %d packs in use, %.0f ms"), GMCPackStack.Num(), Ms); return true;
		}
		if (!R.Overlay.Active() || !R.Widget || Ms > 60000.0) MCPacks_Down(); return true;
	}
}

const FMCPackStack& MCPacks_Open() { return GMCPackStack; }
int32 MCPacks_Version() { return GMCPackVersion; }
bool MCPacks_OverlayUp() { return GMCReload.bUp; }
void MCPacks_Reload() { MCPacks_StartReload(false); }
void MCPacks_NeedTick() { static bool bOnce = false; if (!bOnce) { bOnce = true; FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateStatic(&MCPacks_Tick)); } }

void MCPacks_LoadNow() // the start of the game: behind the overlay of the title page, in one go
{
	MCPackVanilla_Init(); FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper")); MCPacks_LoadSelected(); std::atomic<float> P{ 0 };
	for (int32 Try = 0; Try < 2; ++Try)
	{
		FMCPackMade M; const FMCPackWant W = MCPacks_Want(); MCPacks_Make(W, M, P); bool bOk = true; for (int32 i = 0; bOk && i < MCPacks_Steps; ++i) bOk = MCPacks_Apply(M, i); if (bOk) return;
		GMCOptions.Strings.Add(TEXT("resourcePacks"), TEXT("[]")); GMCOptions.Strings.Add(TEXT("incompatibleResourcePacks"), TEXT("[]")); GMCOptions.Save(FPaths::ProjectSavedDir() / TEXT("options.txt")); MCPacks_FailToast();
	}
}

TArray<FMCPackLanguage> MCPacks_Languages() { TArray<FMCPackLanguage> R; for (const auto& P : GMCPackStack) for (const FMCPackLanguage& L : P->Languages) if (!R.ContainsByPredicate([&L](const FMCPackLanguage& O) { return O.Code == L.Code; })) R.Add(L); return R; }

// (the minecraft namespace) or "ns:textures/x.png"
const FMCPackTexture* MCPack_Texture(const FString& RelPath) { if (!GMCServerPackTextures.Num()) return nullptr; FString Ns = TEXT("minecraft"), P = RelPath; RelPath.Split(TEXT(":"), &Ns, &P); return GMCServerPackTextures.Find(TEXT("assets/") + Ns + TEXT("/") + P); }
const FMCPackTexture* MCPackWorldTexture(const FString& Name) { bool bMob = Name.StartsWith(TEXT("mob/")); FString Ns, P = bMob ? Name.Mid(4) : Name; if (bMob && P.RemoveFromStart(TEXT("@"))) bMob = false; /* a mob's picture that is not below textures/entity */ const FString Rest = P; if (Rest.Split(TEXT(":"), &Ns, &P)) Ns += TEXT(":"); else Ns.Reset(); return MCPack_Texture(Ns + (bMob ? TEXT("textures/entity/") : TEXT("textures/")) + P + TEXT(".png")); }

// ---- files of languages and sounds in a pack ----

FString MCPack_LangFormat(const FString& S) // "%d", "%.2f" and "%2$d" all mean: a text comes here
{
	FString Out; Out.Reserve(S.Len());
	for (int32 I = 0; I < S.Len(); ++I)
	{
		if (S[I] == '%')
		{
			int32 E = I + 1; while (E < S.Len() && FChar::IsDigit(S[E])) ++E; int32 Which = 0; if (E > I + 1 && E < S.Len() && S[E] == '$') Which = ++E; else E = I + 1; // up to here it says which one
			int32 K = E; while (K < S.Len() && (FChar::IsDigit(S[K]) || S[K] == '.')) ++K; if (K < S.Len() && (S[K] == 'd' || S[K] == 'f')) { Out += S.Mid(I, Which ? Which - I : 1) + TEXT("s"); I = K; continue; }
		}
		Out += S[I];
	}
	return Out;
}

static bool SplitName(const FString& Name, FString& Space, FString& Path) { if (!Name.ToLower().Split(TEXT(":"), &Space, &Path)) { Space.Reset(); Path = Name.ToLower(); } if (Space.IsEmpty()) Space = TEXT("minecraft"); return !Path.IsEmpty(); }

static bool ReadSound(const FJsonValue& V, FMCSoundFile& F) // a name, or an object with a name and how it sounds
{
	F.Volume = F.Pitch = 1; F.Weight = 1; F.Attenuation = 16; F.bStream = F.bPreload = F.bEvent = false; FString Name, Space, Path, Kind; const TSharedPtr<FJsonObject>* O = nullptr;
	if (V.Type == EJson::String) Name = V.AsString(); else if (!V.TryGetObject(O) || !(*O)->TryGetStringField(TEXT("name"), Name)) return false; if (!SplitName(Name, Space, Path)) return false;
	if (O)
	{
		if ((*O)->TryGetStringField(TEXT("type"), Kind)) { F.bEvent = Kind == TEXT("event"); if (!F.bEvent && Kind != TEXT("file")) return false; }
		(*O)->TryGetNumberField(TEXT("volume"), F.Volume); (*O)->TryGetNumberField(TEXT("pitch"), F.Pitch); (*O)->TryGetNumberField(TEXT("weight"), F.Weight); (*O)->TryGetNumberField(TEXT("attenuation_distance"), F.Attenuation); (*O)->TryGetBoolField(TEXT("preload"), F.bPreload); (*O)->TryGetBoolField(TEXT("stream"), F.bStream);
	}
	F.Path = F.bEvent ? Space / Path : Space / TEXT("sounds") / Path + TEXT(".ogg"); return F.Volume > 0 && F.Pitch > 0 && F.Weight > 0;
}

static void ReadSounds(const TArray<uint8>& Json, const FString& Space, TMap<FString, TArray<FMCPackSound>>& Out) // one mistake and the whole file does not count
{
	const TSharedPtr<FJsonObject> Root = MCPacks_Json(Json); if (!Root) return; TArray<TPair<FString, FMCPackSound>> All;
	for (const auto& Event : Root->Values)
	{
		const TSharedPtr<FJsonObject>* O = nullptr; const TArray<TSharedPtr<FJsonValue>>* Files = nullptr; if (!Event.Value->TryGetObject(O)) return; FMCPackSound& Reg = All.Emplace_GetRef(Space.ToLower() / FString(Event.Key).ToLower(), FMCPackSound()).Value;
		(*O)->TryGetBoolField(TEXT("replace"), Reg.bReplace); (*O)->TryGetStringField(TEXT("subtitle"), Reg.Subtitle); if ((*O)->TryGetArrayField(TEXT("sounds"), Files)) for (const auto& V : *Files) if (!ReadSound(*V, Reg.Sounds.AddDefaulted_GetRef())) return;
	}
	for (auto& One : All) Out.FindOrAdd(One.Key).Add(MoveTemp(One.Value));
}
