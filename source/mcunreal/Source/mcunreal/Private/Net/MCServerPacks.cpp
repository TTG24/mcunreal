#include "Net/MCServerPacks.h"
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
#include "Net/MCProtocol.h"      // MC264::ProtocolVersion = 778 (MCProtocol.h:10), the X-Minecraft-Version-ID header
#include "Gui/MCGameScreens.h"   // GMCGameScreens: the RulesDiscard ConfirmScreen stands in for PackConfirmScreen
#include "Gui/MCMainMenu.h"      // GMCConnectStatusKey (MCMainMenu.h:154): the Joining-phase ConnectScreen text
#include "Gui/MCChat.h"          // GMCBootState / EMCBootState (MCChat.h:25)
#include "Gui/MCTooltip.h"       // MCLang (MCTooltip.h:28)
#include "Http.h"                // FHttpModule::Get().CreateRequest (mcunreal.Build.cs:30 "HTTP")
#include "Misc/Paths.h"          // FPaths::ProjectSavedDir
#include "Misc/FileHelper.h"     // FFileHelper::LoadFileToArray / SaveArrayToFile
#include "Misc/SecureHash.h"     // FSHA1::HashBuffer -> FSHAHash::ToString (SecureHash.h:376,243)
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

FMCGMCServerPacks GMCServerPacks;
TMap<FString, FString> GMCServerPackMeta; TMap<FString, FMCGPackTexture> GMCServerPackTextures; // what the packs give, the highest pack wins (MCPacks_Apply)
TMap<FString, TArray<FMCGPackSoundReg>> GMCServerPackSounds; // sounds.json registrations, lowest pack first
TMap<FString, TArray<uint8>> GMCServerPackOgg;               // sounds/*.ogg, key "ns/sounds/x.ogg"
TMap<FString, FString> GMCServerPackLangOwn; TMap<FString, FString> GMCServerPackLang; // the chosen language and en_us.json
static TArray<FString> GMCPacksSkipped; // packs of the options this start leaves out
static void MCGPackParseSoundsJson(const TArray<uint8>& Json, const FString& NS, TMap<FString, TArray<FMCGPackSoundReg>>& Out); FString MCGPackLangFormat(const FString& S); void MCPacks_Reload();
int32 GMCServerPackLangVersion = 0;                          // counts the reloads; drops the MCLang_ItemName cache
TMap<FString, FString> GMCServerPackModelJson; // assets/<ns>/{items,models,equipment,blockstates}/**.json as text

uint8 FMCGMCServerPacks::GetStatus(const FString& Key) const
{
	const uint8* Found = ServerStatus.Find(Key);
	return Found ? *Found : (uint8)EMCServerPackStatus::Prompt;
}

void FMCGMCServerPacks::SetStatus(const FString& Key, const uint8 Status)
{
	ServerStatus.Add(Key, Status);
}

// ---- one pack: zip or folder

static bool MCGMCZip_Load(const TArray<uint8>& File, TMap<FString, TArray<uint8>>& Out) // what the client can use of it; no path that leads out of the pack, and not more than 1 GB in all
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
	constexpr int64 MCPacks_Now = 104ll << 32; // SharedConstants: resource pack format 104.0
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

	TSharedPtr<const FMCPackFiles> MCPacks_OpenFile(const FString& Path, const FString& Name) // any thread
	{
		IFileManager& FM = IFileManager::Get(); const bool bDir = FM.DirectoryExists(*Path); const FDateTime Time = FM.GetTimeStamp(*Path); const int64 Size = FM.FileSize(*Path);
		{ FScopeLock Lock(&GMCPackSeenLock); if (const FMCPackSeen* K = GMCPackSeen.Find(Path); !bDir && K && K->P && K->Time == Time && K->Size == Size) return K->P; }
		TMap<FString, TArray<uint8>> All;
		if (bDir) { TArray<FString> Fs; FM.FindFilesRecursive(Fs, *Path, TEXT("*"), true, false); for (const FString& X : Fs) { FString Rel = X; if (!FPaths::MakePathRelativeTo(Rel, *(Path / TEXT("")))) continue; TArray<uint8> B; if (FM.FileSize(*X) < (64 << 20) && FFileHelper::LoadFileToArray(B, *X)) All.Add(Rel.Replace(TEXT("\\"), TEXT("/")), MoveTemp(B)); } }
		else { TArray<uint8> Zip; if (!FFileHelper::LoadFileToArray(Zip, *Path) || !MCGMCZip_Load(Zip, All)) { UE_LOG(LogMCUnreal, Warning, TEXT("PACK: cannot open %s"), *Name); return nullptr; } }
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
}

TArray<FString> MCPacks_Selected() // options.resourcePacks, lowest first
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
	struct FMCPackMade // made in the background, taken over by the game thread (PreparableReloadListener prepare / apply)
	{
		FMCPackStack Stack; TMap<FString, FMCGPackTexture> Textures; TMap<FString, FString> Meta, Models, Lang, LangOwn; FString LangCode; TMap<FString, TArray<FMCGPackSoundReg>> Sounds; TMap<FString, TArray<uint8>> Ogg;
	};
	struct FMCPackWant { TArray<TPair<FString, FString>> Packs; FString Lang; }; // (path, name), lowest first

	FMCPackStack GMCPackStack; int32 GMCPackVersion = 0;

	FMCPackWant MCPacks_Want()
	{
		FMCPackWant W; W.Lang = MCLang_Selected(); TArray<FString> Ids = MCPacks_Selected(); const int32 Vanilla = Ids.Find(TEXT("vanilla")); if (Vanilla >= 0) Ids.RemoveAt(0, Vanilla + 1); // what lies below the game's own files is covered by them
		for (const FString& Id : Ids) if (const FString P = MCPacks_PathOf(Id); !P.IsEmpty() && !GMCPacksSkipped.Contains(Id)) W.Packs.Emplace(P, Id);
		for (const FString& P : GMCServerPacks.Source) W.Packs.Emplace(P, TEXT("server")); return W; // DownloadedPackSource: fixed at the top, the newest highest
	}

	void MCPacks_Lang(const TArray<uint8>& B, const FString& Pack, TMap<FString, FString>& Out)
	{
		const TSharedPtr<FJsonObject> Root = MCPacks_Json(B); if (!Root) { UE_LOG(LogMCUnreal, Warning, TEXT("PACK: Failed to load translations from pack %s"), *Pack); return; }
		for (const TPair<FString, TSharedPtr<FJsonValue>>& KV : Root->Values)
		{
			if (KV.Key.StartsWith(TEXT("menu.custom_options")) || KV.Key.StartsWith(TEXT("menu.custom_screen_info"))) { UE_LOG(LogMCUnreal, Warning, TEXT("Rejected language key %s from pack %s - this key cannot be replaced"), *KV.Key, *Pack); continue; }
			FString V; if (KV.Value->Type == EJson::String) V = KV.Value->AsString(); else if (KV.Value->Type == EJson::Number) V = FString::SanitizeFloat(KV.Value->AsNumber(), 0); else if (KV.Value->Type == EJson::Boolean) V = KV.Value->AsBool() ? TEXT("true") : TEXT("false"); else continue;
			Out.Add(FString(KV.Key), MCGPackLangFormat(V));
		}
	}

	void MCPacks_Make(const FMCPackWant& W, FMCPackMade& M, std::atomic<float>& Progress) // any thread
	{
		M.LangCode = W.Lang; for (const auto& P : W.Packs) if (TSharedPtr<const FMCPackFiles> F = MCPacks_OpenFile(P.Key, P.Value); F && F->bMeta) M.Stack.Add(F);
		 Progress = 0.2f; FMCPackStack& R = M.Stack;
		for (int32 i = 1; i < R.Num(); ++i) if (R[i]->Filter.Num()) for (int32 k = 0; k < i; ++k) // ResourceFilterSection: hides files of the packs below
		{
			TSharedRef<FMCPackFiles> C = MakeShared<FMCPackFiles>(*R[k]); const FMCPackStack Only = { R[i] }; for (auto It = C->Files.CreateIterator(); It; ++It) if (MCPackRes_Hidden(Only, It.Key())) It.RemoveCurrent(); R[k] = C;
		}
		TMap<FString, const TArray<uint8>*> Png; // FallbackResourceManager: the highest pack's file, its .mcmeta from the same or a higher pack
		for (const TSharedPtr<const FMCPackFiles>& P : R)
		{
			for (const auto& E : P->Files) if (E.Key.EndsWith(TEXT(".png")) && E.Key.Contains(TEXT("/textures/"))) { M.Meta.Remove(E.Key); Png.Add(E.Key, &E.Value); }
			for (const auto& E : P->Files)
			{
				const FString& Key = E.Key; FString Ns, Rest; if (!Key.Mid(7).Split(TEXT("/"), &Ns, &Rest)) continue; const auto Text = [&E] { return FString::ConstructFromPtrSize((const UTF8CHAR*)E.Value.GetData(), E.Value.Num()); };
				if (Key.EndsWith(TEXT(".png.mcmeta"))) { if (Rest.StartsWith(TEXT("textures/"))) M.Meta.Add(Key.LeftChop(7), Text()); }
				else if (Rest == TEXT("sounds.json")) MCGPackParseSoundsJson(E.Value, Ns, M.Sounds);
				else if (Rest.StartsWith(TEXT("sounds/")) && Rest.EndsWith(TEXT(".ogg"))) M.Ogg.Add(Ns + TEXT("/") + Rest, E.Value); // Sound.SOUND_LISTER
				else if (Rest == TEXT("lang/en_us.json")) MCPacks_Lang(E.Value, P->Name, M.Lang); else if (Rest == TEXT("lang/") + W.Lang + TEXT(".json")) MCPacks_Lang(E.Value, P->Name, M.LangOwn);
				else if (Rest.EndsWith(TEXT(".json"))) for (const auto& D : { MakeTuple(TEXT("models/"), TEXT("")), MakeTuple(TEXT("items/"), TEXT("items|")), MakeTuple(TEXT("equipment/"), TEXT("equipment|")), MakeTuple(TEXT("blockstates/"), TEXT("blockstates|")) })
					if (const int32 N = FCString::Strlen(D.Get<0>()); Rest.StartsWith(D.Get<0>())) M.Models.Add(D.Get<1>() + Ns + TEXT(":") + Rest.Mid(N).LeftChop(5), Text());
			}
		}
		Progress = 0.3f; TArray<TPair<FString, const TArray<uint8>*>> Jobs; for (const auto& P : Png) Jobs.Emplace(P.Key, P.Value); TArray<FMCGPackTexture> Got; Got.SetNum(Jobs.Num()); std::atomic<int32> Done{ 0 };
		ParallelFor(Jobs.Num(), [&](int32 i)
		{
			const TArray<uint8>& B = *Jobs[i].Value; const auto Be = [&B](int32 I) { return (uint32)B[I] << 24 | (uint32)B[I + 1] << 16 | (uint32)B[I + 2] << 8 | B[I + 3]; }; FMCGPackTexture& T = Got[i];
			if (B.Num() < 24 || Be(16) > 8192 || Be(20) > 16384 || (uint64)Be(16) * Be(20) > 16u << 20 || !MCDecodePngToBGRA(B, T.W, T.H, T.BGRA)) T.W = 0; // the size in the header, before anything is decoded: a tiny file can claim a huge picture
			Progress = 0.3f + 0.3f * (float)++Done / Jobs.Num();
		});
		for (int32 i = 0; i < Jobs.Num(); ++i) { if (Got[i].W <= 0 || Got[i].H <= 0) { UE_LOG(LogMCUnreal, Error, TEXT("PACK: Failed to load texture %s"), *Jobs[i].Key); MCPack_MissingPicture(Got[i]); M.Meta.Remove(Jobs[i].Key); } M.Textures.Add(Jobs[i].Key, MoveTemp(Got[i])); }
		MCPackAtlas_Apply(R, M.Textures, M.Meta); Progress = 0.7f;
	}

	constexpr int32 MCPacks_Steps = 6;
	bool MCPacks_Apply(FMCPackMade& M, int32 Step) // game thread, one step a frame; false = the packs cannot be used
	{
		switch (Step)
		{
		case 0:
			GMCPackStack = M.Stack; GMCServerPackTextures = MoveTemp(M.Textures); GMCServerPackMeta = MoveTemp(M.Meta); GMCServerPackModelJson = MoveTemp(M.Models); ++GMCPackVersion;
			MCPackModels_Clear(); MCPackItems_Clear(); FMCModelStore::ApplyPacks(); // block models, then the atlas they need; every chunk is meshed again (levelExtractor.allChanged)
			for (int32 i = 0; i < MCAtlas().Num(); ++i) if (const FMCGPackTexture* T = GMCServerPackTextures.Find(MCAtlas_TexturePath(MCAtlas().Names[i]))) if (T->W != (int32)MCAtlas().Rects[i].W || T->H != (int32)MCAtlas().Rects[i].H) return false; // StitcherException: MCAtlas_Restitch kept the plain atlas
			MCApplyPackAtlasOverrides(); return true;
		case 1: MCGui_ReloadPackTextures(); return true;
		case 2: MCGui_ApplyPackFonts(); return true;
		case 3: MCItemIcon::ReloadPackTextures(); return true;
		case 4: GMCServerPackSounds = MoveTemp(M.Sounds); GMCServerPackOgg = MoveTemp(M.Ogg); GMCServerPackLang = MoveTemp(M.Lang); MCLang_PacksChanged(); GMCServerPackLangOwn.Reset(); if (MCLang_Code() == M.LangCode) GMCServerPackLangOwn = MoveTemp(M.LangOwn); ++GMCServerPackLangVersion; // LanguageManager: only a language that somebody defines is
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
	void MCPacks_NeedTick() { static bool bOnce = false; if (!bOnce) { bOnce = true; FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateStatic(&MCPacks_Tick)); } }

	void MCPacks_Down()
	{
		if (GMCReload.Widget && GEngine && GEngine->GameViewport) GEngine->GameViewport->RemoveViewportWidgetContent(GMCReload.Widget.ToSharedRef()); if (GMCReload.Input && FSlateApplication::IsInitialized()) FSlateApplication::Get().UnregisterInputPreProcessor(GMCReload.Input);
		GMCReload.Widget.Reset(); GMCReload.Input.Reset(); GMCReload.bUp = false;
	}

	void MCPacks_StartReload(bool bRecovery)
	{
		MCPacks_NeedTick(); if (GMCReload.bUp && !bRecovery) { GMCReload.bAgain = true; return; } // pendingReload: once this overlay is gone
		MCPackVanilla_Init(); FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper")); FMCPackReload& R = GMCReload; R.bRecovery = bRecovery; R.bFinished = false; R.Step = 0; R.Start = FPlatformTime::Seconds(); R.Made = MakeShared<FMCPackMade>(); R.Progress = MakeShared<std::atomic<float>>(0.0f);
		if (bRecovery) GMCPacksSkipped.Reset(); R.Job = Async(EAsyncExecution::ThreadPool, [W = MCPacks_Want(), M = R.Made, P = R.Progress] { MCPacks_Make(W, *M, *P); });
		R.Overlay.Start(FPlatformTime::Seconds() * 1000.0, !bRecovery); // reloadResourcePacks(isRecovery) -> fadeIn = !isRecovery
		if (!R.bUp && GEngine && GEngine->GameViewport && FSlateApplication::IsInitialized()) { SAssignNew(R.Widget, SMCPackOverlay); GEngine->GameViewport->AddViewportWidgetContent(R.Widget.ToSharedRef(), 10000); R.Input = MakeShared<FMCPackInput>(); FSlateApplication::Get().RegisterInputPreProcessor(R.Input, 0); } R.bUp = true;
		UE_LOG(LogMCUnreal, Log, TEXT("PACK: Reloading ResourceManager: vanilla%s"), *[] { FString S; for (const auto& P : MCPacks_Want().Packs) S += TEXT(", ") + P.Value; return S; }());
	}

	void MCPacks_FailToast() { GMCHud.Toasts.AddSystemToast(MCToastId::PackLoadFailure, MCPlainText(MCLang(TEXT("resourcePack.load_fail"))), FMCRichText(), -1); } // addResourcePackLoadFailToast(null)

	void MCPacks_Failed() // rollbackResourcePacks
	{
		if (GMCReload.bRecovery || !MCPacks_Want().Packs.Num()) { GMCServerPacks.OnRecoveryFailure(); MCPacks_Down(); if (UMCConnection* C = GMCReload.bRecovery ? GMCServerPacks.Conn : nullptr) { C->Disconnect(MCLang(TEXT("multiplayer.status.quitting"))); GMCGameScreens.Close(); GMCBootState = EMCBootState::Menu; } MCPacks_FailToast(); return; } // abortResourcePackRecovery: to the title; the plain files always load here
		UE_LOG(LogMCUnreal, Log, TEXT("PACK: Caught error loading resourcepacks, removing all selected resourcepacks")); GMCServerPacks.OnRecovery();
		GMCOptions.Strings.Add(TEXT("resourcePacks"), TEXT("[]")); GMCOptions.Strings.Add(TEXT("incompatibleResourcePacks"), TEXT("[]")); GMCOptions.Save(FPaths::ProjectSavedDir() / TEXT("options.txt")); MCPacks_StartReload(true);
	}

	bool MCPacks_Tick(float)
	{
		GMCServerPacks.RunUpdates(); FMCPackReload& R = GMCReload; if (!R.bUp) { if (R.bAgain) { R.bAgain = false; MCPacks_StartReload(false); } return true; }
		const double Ms = (FPlatformTime::Seconds() - R.Start) * 1000.0;
		if (!R.bFinished)
		{
			if (!R.Job.IsReady() || (!R.bRecovery && Ms < 500.0)) return true; // half swapped pictures stay behind the full cover
			if (R.Step < MCPacks_Steps) { if (!MCPacks_Apply(*R.Made, R.Step)) { MCPacks_Failed(); return true; } ++R.Step; *R.Progress = 0.7f + 0.3f * R.Step / MCPacks_Steps; return true; }
			if (!R.bRecovery && Ms < 1000.0) return true;
			R.bFinished = true; const bool bRecovered = R.bRecovery; R.Made.Reset(); { const FMCPackWant W = MCPacks_Want(); FScopeLock Lock(&GMCPackSeenLock); for (auto It = GMCPackSeen.CreateIterator(); It; ++It) if (!W.Packs.ContainsByPredicate([&It](const TPair<FString, FString>& P) { return P.Key == It.Key(); })) It.RemoveCurrent(); } GMCServerPacks.OnReloadSuccess(); // packs out of use leave the memory
			 if (bRecovered) MCPacks_FailToast(); UE_LOG(LogMCUnreal, Log, TEXT("PACK: %d packs in use, %.0f ms"), GMCPackStack.Num(), Ms); return true;
		}
		if (!R.Overlay.Active() || !R.Widget || Ms > 60000.0) MCPacks_Down(); return true; // fadeOutAnim >= 2: setOverlay(null)
	}
}

const FMCPackStack& MCPacks_Open() { return GMCPackStack; }
int32 MCPacks_Version() { return GMCPackVersion; }
bool MCPacks_OverlayUp() { return GMCReload.bUp; }
void MCPacks_Reload() { MCPacks_StartReload(false); }

void MCPacks_LoadNow() // the start of the game: behind the overlay of the title page, in one go
{
	MCPackVanilla_Init(); FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper")); MCPacks_LoadSelected(); std::atomic<float> P{ 0 };
	for (int32 Try = 0; Try < 2; ++Try)
	{
		FMCPackMade M; const FMCPackWant W = MCPacks_Want(); MCPacks_Make(W, M, P); bool bOk = true; for (int32 i = 0; bOk && i < MCPacks_Steps; ++i) bOk = MCPacks_Apply(M, i); if (bOk) return;
		GMCOptions.Strings.Add(TEXT("resourcePacks"), TEXT("[]")); GMCOptions.Strings.Add(TEXT("incompatibleResourcePacks"), TEXT("[]")); GMCOptions.Save(FPaths::ProjectSavedDir() / TEXT("options.txt")); MCPacks_FailToast(); // clearResourcePacksOnError
	}
}

TArray<FMCPackLanguage> MCPacks_Languages() { TArray<FMCPackLanguage> R; for (const auto& P : GMCPackStack) for (const FMCPackLanguage& L : P->Languages) if (!R.ContainsByPredicate([&L](const FMCPackLanguage& O) { return O.Code == L.Code; })) R.Add(L); return R; }

// getTexture of a path "textures/x.png" (the minecraft namespace) or "ns:textures/x.png"
const FMCGPackTexture* MCGMCPackTextureFind(const FString& RelPath) { if (!GMCServerPackTextures.Num()) return nullptr; FString Ns = TEXT("minecraft"), P = RelPath; RelPath.Split(TEXT(":"), &Ns, &P); return GMCServerPackTextures.Find(TEXT("assets/") + Ns + TEXT("/") + P); }
const FMCGPackTexture* MCPackWorldTexture(const FString& Name) { bool bMob = Name.StartsWith(TEXT("mob/")); FString Ns, P = bMob ? Name.Mid(4) : Name; if (bMob && P.RemoveFromStart(TEXT("@"))) bMob = false; /* a mob's picture that is not below textures/entity */ const FString Rest = P; if (Rest.Split(TEXT(":"), &Ns, &P)) Ns += TEXT(":"); else Ns.Reset(); return MCGMCPackTextureFind(Ns + (bMob ? TEXT("textures/entity/") : TEXT("textures/")) + P + TEXT(".png")); }

// ---- lang and sounds.json files

static bool MCGPackParseIdentifier(const FString& In, FString& OutNs, FString& OutPath)
{
	const int32 Colon = In.Find(TEXT(":"));
	if (Colon >= 0) { OutPath = In.Mid(Colon + 1); OutNs = Colon == 0 ? TEXT("minecraft") : In.Left(Colon); }
	else { OutNs = TEXT("minecraft"); OutPath = In; }
	OutNs = OutNs.ToLower(); OutPath = OutPath.ToLower();
	return !OutPath.IsEmpty();
}

FString MCGPackLangFormat(const FString& S)
{
	FString Out;
	const int32 Len = S.Len();
	for (int32 i = 0; i < Len; ++i)
	{
		if (S[i] != TEXT('%')) { Out.AppendChar(S[i]); continue; }
		int32 J = i + 1;
		const int32 DStart = J;
		while (J < Len && FChar::IsDigit(S[J])) ++J;
		FString Positional;
		if (J > DStart && J < Len && S[J] == TEXT('$')) { Positional = S.Mid(DStart, J - DStart + 1); ++J; }
		else J = DStart;
		while (J < Len && (S[J] == TEXT('.') || FChar::IsDigit(S[J]))) ++J;
		if (J < Len && (S[J] == TEXT('d') || S[J] == TEXT('f'))) { Out += FString::Printf(TEXT("%%%ss"), *Positional); i = J; }
		else Out.AppendChar(S[i]);
	}
	return Out;
}

static void MCGPackParseSoundsJson(const TArray<uint8>& Json, const FString& NS, TMap<FString, TArray<FMCGPackSoundReg>>& Out)
{
	const FString Text = FString::ConstructFromPtrSize((const UTF8CHAR*)Json.GetData(), Json.Num());
	TSharedPtr<FJsonObject> Root;
	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Text);
	if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid()) return;
	TArray<TPair<FString, FMCGPackSoundReg>> Parsed;
	for (const TPair<FString, TSharedPtr<FJsonValue>>& KV : Root->Values)
	{
		if (KV.Value->Type != EJson::Object) return;
		const TSharedPtr<FJsonObject>& Obj = KV.Value->AsObject();
		FMCGPackSoundReg Reg;
		bool bReplace = false;
		Obj->TryGetBoolField(TEXT("replace"), bReplace);
		Reg.bReplace = bReplace;
		Obj->TryGetStringField(TEXT("subtitle"), Reg.Subtitle);
		const TArray<TSharedPtr<FJsonValue>>* Arr = nullptr;
		if (Obj->TryGetArrayField(TEXT("sounds"), Arr))
		{
			for (const TSharedPtr<FJsonValue>& V : *Arr)
			{
				FMCSoundFile F;
				F.Volume = 1.0f; F.Pitch = 1.0f; F.Weight = 1; F.Attenuation = 16;
				F.bStream = false; F.bPreload = false;
				if (V->Type == EJson::String)
				{
					FString NSPart, Path;
					if (!MCGPackParseIdentifier(V->AsString(), NSPart, Path)) return;
					F.Path = NSPart + TEXT("/sounds/") + Path + TEXT(".ogg");
				}
				else
				{
					if (V->Type != EJson::Object) return;
					const TSharedPtr<FJsonObject>& SO = V->AsObject();
					FString Name;
					if (!SO->TryGetStringField(TEXT("name"), Name)) return;
					FString NSPart, Path;
					if (!MCGPackParseIdentifier(Name, NSPart, Path)) return;
					FString Type;
					if (SO->TryGetStringField(TEXT("type"), Type))
					{
						if (Type == TEXT("event")) F.bEvent = true;
						else if (Type != TEXT("file")) return;
					}
					if (!F.bEvent) F.Path = NSPart + TEXT("/sounds/") + Path + TEXT(".ogg");
					else F.Path = NSPart + TEXT("/") + Path;
					double D = 0;
					if (SO->TryGetNumberField(TEXT("volume"), D)) F.Volume = (float)D;
					if (SO->TryGetNumberField(TEXT("pitch"), D)) F.Pitch = (float)D;
					if (SO->TryGetNumberField(TEXT("weight"), D)) F.Weight = FMath::TruncToInt(D);
					bool bB = false;
					if (SO->TryGetBoolField(TEXT("preload"), bB)) F.bPreload = bB;
					if (SO->TryGetBoolField(TEXT("stream"), bB)) F.bStream = bB;
					if (SO->TryGetNumberField(TEXT("attenuation_distance"), D)) F.Attenuation = FMath::TruncToInt(D);
					if (F.Volume <= 0.0f || F.Pitch <= 0.0f || F.Weight <= 0) return;
				}
				Reg.Sounds.Add(F);
			}
		}
		Parsed.Add(TPair<FString, FMCGPackSoundReg>(KV.Key.ToLower(), MoveTemp(Reg)));
	}
	for (const TPair<FString, FMCGPackSoundReg>& P : Parsed)
		Out.FindOrAdd(NS.ToLower() + TEXT("/") + P.Key).Add(P.Value);
}

// ---- ServerPackManager

static bool MCGMCServerPack_HashValid(const FString& Hash)
{
	if (Hash.Len() != 40) return false;
	for (const TCHAR C : Hash)
	{
		if (!((C >= TEXT('a') && C <= TEXT('f')) || (C >= TEXT('A') && C <= TEXT('F')) || (C >= TEXT('0') && C <= TEXT('9')))) return false;
	}
	return true;
}

namespace
{
	enum { MCPk_DownloadFailed = 0, MCPk_ActivationFailed = 1, MCPk_Declined = 2, MCPk_Discarded = 3, MCPk_ServerRemoved = 4, MCPk_ServerReplaced = 5 }; // RemovalReason
	void MCPk_Remove(FMCGMCServerPack& P, int32 Why) { if (P.Removal < 0) P.Removal = Why; } // setRemovalReasonIfNotSet
	int32 GMCPackToast = 1000; // new SystemToastId per batch
	FString MCPk_Human(int64 B) { if (B < 1024) return FString::Printf(TEXT("%lld B"), B); const int32 E = (int32)(FMath::Loge((double)B) / FMath::Loge(1024.0)); return FString::Printf(TEXT("%.1f %cB"), (double)B / FMath::Pow(1024.0, (double)E), TEXT("KMGTPE")[E - 1]); }
	FString MCPk_Fill(const TCHAR* Key, const TArray<FString>& A) { FString T = MCLang(Key); for (int32 i = 0; i < A.Num(); ++i) { const FString N = FString::Printf(TEXT("%%%d$s"), i + 1); if (T.Contains(N)) T.ReplaceInline(*N, *A[i]); else if (const int32 At = T.Find(TEXT("%s")); At >= 0) T = T.Left(At) + A[i] + T.Mid(At + 2); } return T.Replace(TEXT("%%"), TEXT("%")); }
	FString MCPk_Uuid(const TArray<uint8>& Id) { FString H = BytesToHex(Id.GetData(), Id.Num()).ToLower(); return H.Len() == 32 ? H.Left(8) + TEXT("-") + H.Mid(8, 4) + TEXT("-") + H.Mid(12, 4) + TEXT("-") + H.Mid(16, 4) + TEXT("-") + H.Mid(20) : H; }
	FString MCPk_Sha1(const TArray<uint8>& B) { return FSHA1::HashBuffer(B.GetData(), B.Num()).ToString().ToLower(); }

	void MCPk_Vacuum(const FString& Dir)
	{
		struct FOld { FString Path, In; FDateTime Time; int32 Prio = 0; }; TArray<FOld> F; TArray<FString> L; IFileManager& FM = IFileManager::Get(); FM.FindFilesRecursive(L, *Dir, TEXT("*"), true, false);
		for (const FString& X : L) { const FString In = FPaths::GetPath(X); if (!FPaths::IsSamePath(In, Dir)) F.Add({ X, In, FM.GetTimeStamp(*X) }); } const int32 Over = F.Num() - 20; if (Over <= 0) return;
		F.StableSort([](const FOld& A, const FOld& B) { return A.Time > B.Time; }); TMap<FString, int32> Seen; for (FOld& X : F) X.Prio = Seen.FindOrAdd(X.In)++; // prioritizeFilesInDirs: a pack's older downloads go before anybody's newest
		Algo::Reverse(F); F.StableSort([](const FOld& A, const FOld& B) { return A.Prio > B.Prio; });
		for (int32 i = 0; i < Over; ++i) if (FM.Delete(*F[i].Path, false, true, true) && !F[i].Prio) FM.DeleteDirectory(*F[i].In, false, false); // only an empty folder goes
	}

	void MCPk_Log(const TArray<uint8>& Id, const FString& Url, const FString& Hash, const FString& File) // DownloadQueue.LogEntry through JsonEventLog: one line of Gson's compact JSON per download
	{
		const auto Str = [](const FString& S)
		{
			FString O = TEXT("\""); for (const TCHAR C : S) if (C == '"' || C == '\\') { O += TEXT("\\"); O += C; } else if (C == '\n') O += TEXT("\\n"); else if (C == '\r') O += TEXT("\\r"); else if (C == '\t') O += TEXT("\\t"); else if (C == '\b') O += TEXT("\\b"); else if (C == '\f') O += TEXT("\\f");
			else if (C < 32 || C == '<' || C == '>' || C == '&' || C == '=' || C == '\'' || C == 0x2028 || C == 0x2029) O += FString::Printf(TEXT("\\u%04x"), (int32)C); else O += C; return O + TEXT("\"");
		};
		const FDateTime T = FDateTime::UtcNow(); const int32 F = (int32)(T.GetTicks() % 10000000); const FString Frac = F == 0 ? FString() : F % 10000 == 0 ? FString::Printf(TEXT(".%03d"), F / 10000) : F % 10 == 0 ? FString::Printf(TEXT(".%06d"), F / 10) : FString::Printf(TEXT(".%09d"), F * 100); // ISO_INSTANT: 0, 3, 6 or 9 digits
		FString L = TEXT("{\"id\":") + Str(MCPk_Uuid(Id)) + TEXT(",\"url\":") + Str(Url) + TEXT(",\"time\":") + Str(T.ToString(TEXT("%Y-%m-%dT%H:%M:%S")) + Frac + TEXT("Z")); if (MCGMCServerPack_HashValid(Hash)) L += TEXT(",\"hash\":") + Str(Hash.ToLower());
		const int64 Size = File.IsEmpty() ? -1 : IFileManager::Get().FileSize(*File); if (File.IsEmpty()) L += TEXT(",\"error\":\"download_failed\"}\n"); else if (Size < 0) L += TEXT(",\"error\":\"no_access\"}\n");
		else L += TEXT(",\"file\":{\"name\":") + Str(MCPk_Uuid(Id) + TEXT("\\") + FPaths::GetCleanFilename(File)) + FString::Printf(TEXT(",\"size\":%lld}}\n"), Size);
		FFileHelper::SaveStringToFile(L, *(FPaths::ProjectSavedDir() / TEXT("Downloads/log.json")), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM, &IFileManager::Get(), FILEWRITE_Append);
	}

	struct FMCPackBatch; TArray<TSharedPtr<FMCPackBatch>> GMCPackBatches; // ConsecutiveExecutor "download-queue": the first one runs
	struct FMCPackBatch : TSharedFromThis<FMCPackBatch>
	{
		struct FReq : FMCGMCServerPacks::FGot { FString Url, Hash; }; TArray<FReq> R; TWeakObjectPtr<UMCConnection> Conn; int32 At = 0, Failed = 0, Toast = 0; FString Title; double LastToast = 0;
		void Show(const FString& Msg, double ShownMs = -1) { GMCHud.Toasts.AddSystemToast(Toast, MCPlainText(Title), Msg.IsEmpty() ? FMCRichText() : MCPlainText(Msg), ShownMs); }
		void Next()
		{
			if (At >= R.Num())
			{
				const TSharedRef<FMCPackBatch> Self = AsShared(); TArray<FMCGMCServerPacks::FGot> G; for (const FReq& Q : R) G.Add(Q); GMCPackBatches.Remove(Self); if (GMCPackBatches.Num()) GMCPackBatches[0]->Next(); GMCServerPacks.OnDownload(G); return;
			}
			FReq& Q = R[At]; Title = MCPk_Fill(TEXT("download.pack.title"), { FString::FromInt(At + 1), FString::FromInt(R.Num()) }); Show(FString()); // requestStart
			const FString Dir = FPaths::ProjectSavedDir() / TEXT("Downloads") / MCPk_Uuid(Q.Id); const bool bHash = MCGMCServerPack_HashValid(Q.Hash); if (!bHash) { Fetch(Dir, false); return; }
			Async(EAsyncExecution::ThreadPool, [Keep = AsShared(), Dir, Target = Dir / Q.Hash.ToLower(), Want = Q.Hash.ToLower()] // checkExistingFile
			{
				bool bHave = false; { TArray<uint8> B; bHave = FPaths::FileExists(Target) && FFileHelper::LoadFileToArray(B, *Target) && MCPk_Sha1(B) == Want; }
				if (bHave) { IFileManager::Get().SetTimeStamp(*Target, FDateTime::UtcNow()); MCPacks_OpenFile(Target, TEXT("server")); } else IFileManager::Get().Delete(*Target, false, true, true); // opened here, so that the game thread finds it read
				AsyncTask(ENamedThreads::GameThread, [Keep, Dir, Target, bHave] { if (bHave) { Keep->R[Keep->At].Path = Target; Keep->Finish(true); } else Keep->Fetch(Dir, true); });
			});
		}
		void Fetch(const FString& Dir, const bool bHash)
		{
			FReq& Q = R[At];
			TSharedRef<IHttpRequest> H = FHttpModule::Get().CreateRequest(); H->SetURL(Q.Url); H->SetVerb(TEXT("GET")); UMCConnection* C = Conn.Get();
			H->SetHeader(TEXT("X-Minecraft-Username"), C ? C->GetUsername() : FString()); H->SetHeader(TEXT("X-Minecraft-UUID"), C ? C->GetProfileId().ToString(EGuidFormats::Digits).ToLower() : FString()); H->SetHeader(TEXT("X-Minecraft-Version"), TEXT("26.4")); H->SetHeader(TEXT("X-Minecraft-Version-ID"), TEXT("26.4"));
			H->SetHeader(TEXT("X-Minecraft-Pack-Format"), TEXT("104.0")); H->SetHeader(TEXT("User-Agent"), TEXT("Minecraft Java/") MC_VERSION_NAME); TWeakPtr<FMCPackBatch> Weak = AsShared();
			H->OnRequestProgress64().BindLambda([Weak](FHttpRequestPtr Rq, uint64, uint64 Got)
			{
				const int64 Size = Rq && Rq->GetResponse() ? Rq->GetResponse()->GetContentLength() : 0; if (Got > 262144000 || Size > 262144000) { Rq->CancelRequest(); return; } // MAX_PACK_SIZE_BYTES
				AsyncTask(ENamedThreads::GameThread, [Weak, Got, Size] { const TSharedPtr<FMCPackBatch> B = Weak.Pin(); if (!B || FPlatformTime::Seconds() - B->LastToast < 0.05) return; B->LastToast = FPlatformTime::Seconds(); B->Show(Size > 0 ? MCPk_Fill(TEXT("download.pack.progress.percent"), { LexToString(Got * 100 / Size) }) : MCPk_Fill(TEXT("download.pack.progress.bytes"), { MCPk_Human(Got) })); });
			});
			H->OnProcessRequestComplete().BindLambda([Keep = AsShared(), Dir, Want = bHash ? Q.Hash.ToLower() : FString()](FHttpRequestPtr, FHttpResponsePtr Resp, const bool bOk)
			{
				Async(EAsyncExecution::ThreadPool, [Keep, Dir, Want, Resp, bOk]
				{
					bool bGood = bOk && Resp && EHttpResponseCodes::IsOk(Resp->GetResponseCode()) && Resp->GetContent().Num() <= 262144000; FString To;
					if (bGood) { const TArray<uint8>& B = Resp->GetContent(); const FString Hash = MCPk_Sha1(B); if (!Want.IsEmpty() && Hash != Want) { bGood = false; UE_LOG(LogMCUnreal, Error, TEXT("PACK: Hash of downloaded file (%s) did not match requested (%s)"), *Hash, *Want); } else { To = Dir / Hash; bGood = FFileHelper::SaveArrayToFile(B, *To); } }
					if (bGood) MCPacks_OpenFile(To, TEXT("server")); AsyncTask(ENamedThreads::GameThread, [Keep, To, bGood] { Keep->R[Keep->At].Path = To; Keep->Finish(bGood); });
				});
			});
			H->ProcessRequest();
		}
		void Finish(bool bOk) // requestFinished
		{
			R[At].bFailed = !bOk; MCPk_Log(R[At].Id, R[At].Url, R[At].Hash, bOk ? R[At].Path : FString()); if (!bOk) { ++Failed; UE_LOG(LogMCUnreal, Log, TEXT("PACK: Pack %d failed to download"), At + 1); } ++At;
			if (At == R.Num()) { if (Failed) { Title = MCPk_Fill(TEXT("download.pack.failed"), { FString::FromInt(Failed), FString::FromInt(R.Num()) }); Show(FString()); } else GMCHud.Toasts.ForceHideSystemToast(Toast); } Next(); // forceHide
		}
	};
}

void FMCGMCServerPacks::Respond(const TArray<uint8>& Id, const int32 Action) { if (Conn && bFeedback) Conn->SendResourcePackAction(Id, Action); } // createPackResponseSender; LOG_ONLY_FEEDBACK otherwise

void FMCGMCServerPacks::Accept(FMCGMCServerPack& P) { Respond(P.Id, GMCServerPackAction::ACCEPTED); P.bPromptAccepted = true; }

void FMCGMCServerPacks::BeginConnection(UMCConnection* InConn, const FString& Key, const uint8 Status)
{
	EndConnection(); Conn = InConn; ServerKey = Key; bFeedback = true; PromptRequests.Empty(); bPromptRequired = false;
	if (Status == (uint8)EMCServerPackStatus::Enabled) Allow(InConn); else if (Status == (uint8)EMCServerPackStatus::Disabled) Reject(); else PromptStatus = EMCServerPackPrompt::Pending; // resetPromptStatus
	if (Key != MCOwnWorldKey()) return; const FString Zip = FPaths::ProjectSavedDir() / TEXT("BundledServer") / (GMCMenuJoinFolder.IsEmpty() ? FString(TEXT("world")) : GMCMenuJoinFolder) / TEXT("resourcepacks/resources.zip"); if (!FPaths::FileExists(Zip)) return;
	bFeedback = false; Allow(InConn); FMCGMCServerPack P; P.Id.Init(0, 16); P.Path = Zip; P.DownloadStatus = 2; PushNew(MoveTemp(P)); // configureForLocalWorld, pushLocalPack
}

void FMCGMCServerPacks::EndConnection() { if (Packs.Num()) Pop(nullptr); bFeedback = false; Conn = nullptr; PromptStatus = EMCServerPackPrompt::Pending; } // cleanupAfterDisconnect

void FMCGMCServerPacks::AddPromptRequest(const TArray<uint8>& Id, const FString& Url, const FString& Hash, const bool bRequired)
{
	FMCGMCServerPackRequest Req; Req.Id = Id; Req.Url = Url; Req.Hash = Hash; PromptRequests.Add(Req); bPromptRequired = bRequired; // the newest push decides the screen's required flavour (CCPLI:403,494)
}

void FMCGMCServerPacks::ResolvePrompt(const bool bYes)
{
	GMCGameScreens.Close(); // gui.setScreen(parentScreen) (CCPLI:446)
	if (GMCBootState == EMCBootState::Joining) { GMCGameScreens.Kind = FMCGameScreens::EKind::Connect; GMCConnectStatusKey = TEXT("connect.connecting"); } // back to the ConnectScreen, its Cancel button works again
	if (bYes) { SetStatus(ServerKey, (uint8)EMCServerPackStatus::Enabled); Allow(Conn); } // CCPLI:449-453
	else { Reject(); if (!bPromptRequired) SetStatus(ServerKey, (uint8)EMCServerPackStatus::Disabled); else if (Conn) Conn->Disconnect(MCLang(TEXT("multiplayer.requiredTexturePrompt.disconnect"))); } // CCPLI:455-460
	const TArray<FMCGMCServerPackRequest> All = MoveTemp(PromptRequests); PromptRequests.Empty(); for (const FMCGMCServerPackRequest& Req : All) Push(Conn, Req.Id, Req.Url, Req.Hash); // CCPLI:463-465
}

void FMCGMCServerPacks::Push(UMCConnection* InConn, const TArray<uint8>& Id, const FString& Url, const FString& Hash)
{
	if (PromptStatus == EMCServerPackPrompt::Declined) { Respond(Id, GMCServerPackAction::DECLINED); return; } FMCGMCServerPack P; P.Id = Id; P.Url = Url; P.Hash = Hash; PushNew(MoveTemp(P));
}

void FMCGMCServerPacks::PushNew(FMCGMCServerPack&& In) // pushNewPack
{
	static int32 Serial = 0; In.Serial = ++Serial; for (FMCGMCServerPack& P : Packs) if (P.Id == In.Id) MCPk_Remove(P, MCPk_ServerReplaced); Packs.Add(MoveTemp(In)); if (PromptStatus == EMCServerPackPrompt::Allowed) Accept(Packs.Last()); NeedUpdate();
}

void FMCGMCServerPacks::Pop(const TArray<uint8>* Id) { for (FMCGMCServerPack& P : Packs) if (P.Removal < 0 && (!Id || P.Id == *Id)) { MCPk_Remove(P, MCPk_ServerRemoved); if (Id) break; } NeedUpdate(); } // popPack, popAll

void FMCGMCServerPacks::Allow(UMCConnection*) { PromptStatus = EMCServerPackPrompt::Allowed; for (FMCGMCServerPack& P : Packs) if (!P.bPromptAccepted && P.Removal < 0) Accept(P); NeedUpdate(); }

void FMCGMCServerPacks::Reject() { PromptStatus = EMCServerPackPrompt::Declined; for (FMCGMCServerPack& P : Packs) if (!P.bPromptAccepted) MCPk_Remove(P, MCPk_Declined); NeedUpdate(); }

void FMCGMCServerPacks::NeedUpdate() { bHasUpdates = true; MCPacks_NeedTick(); } // registerForUpdate: runs with the next tasks of the main thread

void FMCGMCServerPacks::TickDownloads(UMCConnection*) { RunUpdates(); }

void FMCGMCServerPacks::RunUpdates()
{
	while (bHasUpdates)
	{
		bHasUpdates = false; if (!UpdateDownloads()) TriggerReload();
		for (int32 i = 0; i < Packs.Num(); ++i) if (Packs[i].Active == 0 && Packs[i].Removal >= 0) // cleanupRemovedPacks
		{
			const FMCGMCServerPack P = MoveTemp(Packs[i]); Packs.RemoveAt(i--); const int32 Say[] = { GMCServerPackAction::FAILED_DOWNLOAD, GMCServerPackAction::FAILED_RELOAD, GMCServerPackAction::DECLINED, GMCServerPackAction::DISCARDED, -1, -1 }; if (Say[P.Removal] >= 0) Respond(P.Id, Say[P.Removal]);
		}
	}
}

bool FMCGMCServerPacks::UpdateDownloads()
{
	bool bBusy = false; TSharedPtr<FMCPackBatch> B;
	for (FMCGMCServerPack& P : Packs)
	{
		if (P.Removal >= 0 || !P.bPromptAccepted) continue; bBusy |= P.DownloadStatus != 2; if (P.DownloadStatus != 0) continue; P.DownloadStatus = 1; P.bDownloading = true;
		if (!B) { B = MakeShared<FMCPackBatch>(); B->Conn = Conn; B->Toast = ++GMCPackToast; } FMCPackBatch::FReq Q; Q.Id = P.Id; Q.Serial = P.Serial; Q.Url = P.Url; Q.Hash = P.Hash; if (FMCPackBatch::FReq* Same = B->R.FindByPredicate([&P](const FMCPackBatch::FReq& O) { return O.Id == P.Id; })) *Same = Q; else B->R.Add(Q); // a map by id
	}
	if (B) { static bool bOnce = false; if (!bOnce) { bOnce = true; MCPk_Vacuum(FPaths::ProjectSavedDir() / TEXT("Downloads")); } GMCPackBatches.Add(B); if (GMCPackBatches.Num() == 1) B->Next(); } return bBusy;
}

void FMCGMCServerPacks::OnDownload(const TArray<FGot>& Got)
{
	TArray<TArray<uint8>> Bad; for (const FGot& G : Got) if (G.bFailed) Bad.Add(G.Id);
	if (Bad.Num()) for (FMCGMCServerPack& P : Packs) if (P.Active != 2) MCPk_Remove(P, Bad.Contains(P.Id) ? MCPk_DownloadFailed : MCPk_Discarded);
	for (const FGot& G : Got) for (FMCGMCServerPack& P : Packs) if (P.Serial == G.Serial) { P.bDownloading = false; if (G.bFailed) continue; P.DownloadStatus = 2; P.Path = G.Path; if (P.Removal < 0) Respond(P.Id, GMCServerPackAction::DOWNLOADED); }
	NeedUpdate();
}

bool FMCGMCServerPacks::UseLoading() // loadRequestedPacks: false = a pack without readable pack.mcmeta
{
	TArray<FString> S; for (const FMCGMCServerPack& P : Packs) if (P.bToLoad) { const TSharedPtr<const FMCPackFiles> F = MCPacks_OpenFile(P.Path, TEXT("server")); if (!F || !F->bMeta) { UE_LOG(LogMCUnreal, Warning, TEXT("PACK: Invalid pack metadata in %s, ignoring all"), *P.Path); return false; } S.Add(P.Path); } Source = S; return true;
}

void FMCGMCServerPacks::TriggerReload() // triggerReloadIfNeeded
{
	bool bNeed = false; for (const FMCGMCServerPack& P : Packs) if (P.Active == 1) return;
	for (FMCGMCServerPack& P : Packs) { const bool bShould = P.bPromptAccepted && P.DownloadStatus == 2 && P.Removal < 0; P.bToLoad = bShould; P.bToUnload = P.Active == 2 && !bShould; bNeed |= P.bToUnload || (bShould && P.Active == 0); }
	if (!bNeed) return; for (FMCGMCServerPack& P : Packs) if (P.bToUnload || (P.bToLoad && P.Active != 2)) P.Active = 1;
	bPending = true; if (!UseLoading()) { OnFailure(false); if (!UseLoading()) { UE_LOG(LogMCUnreal, Warning, TEXT("PACK: Double failure in loading server packs")); Source.Reset(); } } MCPacks_Reload(); // startReload
}

void FMCGMCServerPacks::OnFailure(const bool bRecovery)
{
	for (FMCGMCServerPack& P : Packs)
	{
		if (bRecovery) { if (P.Active == 1) P.Active = 0; continue; }
		P.bToLoad = P.Active == 2; if (P.Active == 0) MCPk_Remove(P, MCPk_Discarded); else if (P.Active == 1) { P.Active = 0; MCPk_Remove(P, MCPk_ActivationFailed); }
	}
	if (!bRecovery) NeedUpdate();
}

void FMCGMCServerPacks::OnReloadSuccess()
{
	if (!bPending) return; bPending = false; for (FMCGMCServerPack& P : Packs) if (P.bToLoad) { P.Active = 2; P.bToLoad = false; if (P.Removal < 0) Respond(P.Id, GMCServerPackAction::SUCCESSFULLY_LOADED); } else if (P.bToUnload) { P.Active = 0; P.bToUnload = false; } NeedUpdate();
}

void FMCGMCServerPacks::OnRecovery() { if (!bPending) return; OnFailure(false); if (!UseLoading()) Source.Reset(); }
void FMCGMCServerPacks::OnRecoveryFailure() { if (!bPending) return; OnFailure(true); bPending = false; Source.Reset(); }

void FMCGMCServerPacks::ApplyPackTextures() { MCPacks_Reload(); }
void FMCGMCServerPacks::ApplyPackSounds() { MCPacks_Reload(); }
