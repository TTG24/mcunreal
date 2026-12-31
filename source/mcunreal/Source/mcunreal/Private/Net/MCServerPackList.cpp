// The packs that servers want: asks, fetches and hands them to the loader in MCServerPacks.cpp.
#include "Net/MCServerPacks.h"
#include "Async/Async.h"
#include "Gui/MCChat.h"
#include "Gui/MCGameScreens.h"
#include "Gui/MCHud.h"
#include "Gui/MCMainMenu.h"
#include "Gui/MCTooltip.h"
#include "HAL/FileManager.h"
#include "Http.h"
#include "MCUnreal.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/SecureHash.h"
#include "Net/MCConnection.h"
#include "Net/MCPackAtlas.h"
#include "Net/MCProtocol.h"

FMCServerPackList GMCServerPacks;
using FPack = FMCServerPack;

// ---- fetching ----

namespace
{
constexpr int64 LargestPack = 250 << 20; constexpr int32 FilesKept = 20;

FString Folder() { return FPaths::ProjectSavedDir() / TEXT("Downloads"); }
FString HashOf(const TArray<uint8>& Data) { return FSHA1::HashBuffer(Data.GetData(), Data.Num()).ToString().ToLower(); }
FString GoodHash(const FString& Hash) { const FString H = Hash.ToLower(); if (H.Len() != 40) return FString(); for (const TCHAR C : H) if (!FChar::IsHexDigit(C)) return FString(); return H; } // some servers send nonsense, which counts as none
FString Fill(const TCHAR* Key, const FString& A, const FString& B = FString()) { FString T = MCLang(Key); for (const FString* W : { &A, &B }) { const int32 At = T.Find(TEXT("%s")); if (At >= 0) T = T.Left(At) + *W + T.Mid(At + 2); } return T.Replace(TEXT("%1$s"), *A).Replace(TEXT("%2$s"), *B).Replace(TEXT("%%"), TEXT("%")); }
FString Size(int64 Bytes) { double V = (double)Bytes; int32 U = 0; for (; V >= 1024 && U < 4; ++U) V /= 1024; static const TCHAR* const Units[] = { TEXT("B"), TEXT("KB"), TEXT("MB"), TEXT("GB"), TEXT("TB") }; return U ? FString::Printf(TEXT("%.1f %s"), V, Units[U]) : FString::Printf(TEXT("%lld B"), Bytes); }

void TidyUp() // the newest file of every pack stays longest: older ones of the same pack go first
{
	struct FOld { FString Path; FDateTime Time; int32 Newer = 0; }; IFileManager& Files = IFileManager::Get(); TArray<FString> Found; Files.FindFilesRecursive(Found, *Folder(), TEXT("*"), true, false); TArray<FOld> All;
	for (const FString& F : Found) if (!FPaths::IsSamePath(FPaths::GetPath(F), Folder())) All.Add({ F, Files.GetTimeStamp(*F) }); if (All.Num() <= FilesKept) return;
	All.Sort([](const FOld& A, const FOld& B) { return A.Time > B.Time; }); TMap<FString, int32> InFolder; for (FOld& F : All) F.Newer = InFolder.FindOrAdd(FPaths::GetPath(F.Path))++;
	All.StableSort([](const FOld& A, const FOld& B) { return A.Newer < B.Newer; }); for (int32 I = FilesKept; I < All.Num(); ++I) if (Files.Delete(*All[I].Path, false, true, true)) Files.DeleteDirectory(*FPaths::GetPath(All[I].Path), false, false); // a folder only goes when it is empty
}

struct FFetch : TSharedFromThis<FFetch> // all packs that are asked for at once, fetched side by side
{
	struct FOne { int32 Serial; FString Url, Hash, Dir; int64 Got = 0, Size = 0; }; TArray<FOne> All; int32 Ready = 0, Failed = 0, Toast = 0; double Shown = 0; FString Name, Id;

	void Show(const FString& Title, const FString& Below, double Ms = -1) { GMCHud.Toasts.AddSystemToast(Toast, MCPlainText(Title), Below.IsEmpty() ? FMCRichText() : MCPlainText(Below), Ms); }
	void Progress()
	{
		const double Now = FPlatformTime::Seconds(); if (Now - Shown < 0.05) return; Shown = Now; int64 Got = 0, Whole = 0; bool bKnown = true; for (const FOne& O : All) { Got += O.Got; Whole += O.Size; bKnown &= O.Size > 0; }
		Show(Fill(TEXT("download.pack.title"), FString::FromInt(FMath::Min(Ready + 1, All.Num())), FString::FromInt(All.Num())), !Got ? FString() : bKnown ? Fill(TEXT("download.pack.progress.percent"), LexToString(Got * 100 / Whole)) : Fill(TEXT("download.pack.progress.bytes"), Size(Got)));
	}
	void Start()
	{
		static bool bTidied = false; const bool bTidy = !bTidied; bTidied = true; Progress();
		for (int32 I = 0; I < All.Num(); ++I) Async(EAsyncExecution::ThreadPool, [Me = AsShared(), I, bTidy]
		{
			if (bTidy && I == 0) TidyUp(); const FOne& O = Me->All[I]; const FString File = O.Dir / O.Hash; TArray<uint8> Data; // the one from last time?
			if (!O.Hash.IsEmpty() && FFileHelper::LoadFileToArray(Data, *File, FILEREAD_Silent) && HashOf(Data) == O.Hash) { IFileManager::Get().SetTimeStamp(*File, FDateTime::UtcNow()); Me->Done(I, File); return; }
			AsyncTask(ENamedThreads::GameThread, [Me, I] { Me->Ask(I); });
		});
	}
	void Ask(int32 I)
	{
		const TSharedRef<IHttpRequest> H = FHttpModule::Get().CreateRequest(); H->SetURL(All[I].Url); H->SetVerb(TEXT("GET")); // the first lines are what pack hosts look at
		H->SetHeader(TEXT("X-Minecraft-Username"), Name); H->SetHeader(TEXT("X-Minecraft-UUID"), Id); H->SetHeader(TEXT("X-Minecraft-Version"), TEXT("26.4")); H->SetHeader(TEXT("X-Minecraft-Version-ID"), TEXT("26.4")); H->SetHeader(TEXT("X-Minecraft-Pack-Format"), TEXT("104.0"));
		H->SetHeader(TEXT("User-Agent"), TEXT("MCUnreal (like Minecraft Java/") MC_VERSION_NAME TEXT(")"));
		H->OnRequestProgress64().BindLambda([Weak = AsWeak(), I](FHttpRequestPtr Q, uint64, uint64 Got)
		{
			const FHttpResponsePtr A = Q ? Q->GetResponse() : nullptr; const int64 Whole = A ? A->GetContentLength() : 0; if ((int64)Got > LargestPack || Whole > LargestPack) { Q->CancelRequest(); return; }
			AsyncTask(ENamedThreads::GameThread, [Weak, I, Got, Whole] { if (const TSharedPtr<FFetch> Me = Weak.Pin()) { Me->All[I].Got = Got; Me->All[I].Size = Whole; Me->Progress(); } });
		});
		H->OnProcessRequestComplete().BindLambda([Me = AsShared(), I](FHttpRequestPtr, FHttpResponsePtr A, bool bOk)
		{
			Async(EAsyncExecution::ThreadPool, [Me, I, A, bOk]
			{
				const FOne& O = Me->All[I]; if (!bOk || !A || !EHttpResponseCodes::IsOk(A->GetResponseCode()) || A->GetContent().Num() > LargestPack) { Me->Done(I, FString()); return; }
				const FString Hash = HashOf(A->GetContent()), File = O.Dir / Hash; if (!O.Hash.IsEmpty() && Hash != O.Hash) { UE_LOG(LogMCUnreal, Error, TEXT("PACK: Hash of downloaded file (%s) did not match requested (%s)"), *Hash, *O.Hash); Me->Done(I, FString()); return; }
				Me->Done(I, FFileHelper::SaveArrayToFile(A->GetContent(), *File) ? File : FString());
			});
		});
		H->ProcessRequest();
	}
	void Done(int32 I, const FString& File) // not on the game thread: the pack is opened here, so that the game need not wait for it
	{
		if (!File.IsEmpty()) MCPacks_OpenFile(File, TEXT("server"));
		AsyncTask(ENamedThreads::GameThread, [Me = AsShared(), I, File]
		{
			if (File.IsEmpty()) { ++Me->Failed; UE_LOG(LogMCUnreal, Log, TEXT("PACK: Pack %d failed to download"), I + 1); }
			if (++Me->Ready < Me->All.Num()) { Me->Shown = 0; Me->Progress(); } else if (Me->Failed) Me->Show(Fill(TEXT("download.pack.failed"), FString::FromInt(Me->Failed), FString::FromInt(Me->All.Num())), FString()); else GMCHud.Toasts.ForceHideSystemToast(Me->Toast);
			GMCServerPacks.Fetched(Me->All[I].Serial, File);
		});
	}
};
}

// ---- the list ----

void FMCServerPackList::Answer(const FPack& P, int32 What) { if (Conn && bAnswers) Conn->SendResourcePackAction(P.Id, What); }

void FMCServerPackList::BeginConnection(UMCConnection* C, const FString& Key, uint8 Said)
{
	EndConnection(); Conn = C; ServerKey = Key; Waiting.Reset(); Says = Said == (uint8)EMCServerPackStatus::Enabled ? ESays::Yes : Said == (uint8)EMCServerPackStatus::Disabled ? ESays::No : ESays::Nothing; bAnswers = Key != MCOwnWorldKey(); if (bAnswers) return;
	const FString Zip = FPaths::ProjectSavedDir() / TEXT("BundledServer") / (GMCMenuJoinFolder.IsEmpty() ? FString(TEXT("world")) : GMCMenuJoinFolder) / TEXT("resourcepacks/resources.zip"); if (!FPaths::FileExists(Zip)) return;
	Says = ESays::Yes; FPack P; P.Id.Init(0, 16); P.Path = Zip; Add(MoveTemp(P)); // a world can bring its own pack
}
void FMCServerPackList::EndConnection() { Pop(nullptr); Conn = nullptr; bAnswers = false; Says = ESays::Nothing; }

void FMCServerPackList::Add(FPack&& P)
{
	static int32 Counted = 0; P.Serial = ++Counted; Packs.RemoveAll([&P](const FPack& O) { return O.Id == P.Id; }); P.bAgreed = Says == ESays::Yes; if (P.bAgreed) Answer(P, MCPackSays::Accepted); Packs.Add(MoveTemp(P)); bDirty = true; MCPacks_NeedTick();
}
void FMCServerPackList::Push(UMCConnection*, const TArray<uint8>& Id, const FString& Url, const FString& Hash) { FPack P; P.Id = Id; P.Url = Url; P.Hash = GoodHash(Hash); if (Says == ESays::No) Answer(P, MCPackSays::Declined); else Add(MoveTemp(P)); }
void FMCServerPackList::Pop(const TArray<uint8>* Id) { if (Packs.RemoveAll([Id](const FPack& P) { return !Id || P.Id == *Id; })) { bDirty = true; MCPacks_NeedTick(); } }

// ---- the player's word ----

void FMCServerPackList::AddPromptRequest(const TArray<uint8>& Id, const FString& Url, const FString& Hash, bool bHasTo) { FPack& P = Waiting.AddDefaulted_GetRef(); P.Id = Id; P.Url = Url; P.Hash = Hash; bMust = bHasTo; }
void FMCServerPackList::Allow(UMCConnection*) { Says = ESays::Yes; for (FPack& P : Packs) if (!P.bAgreed) { P.bAgreed = true; Answer(P, MCPackSays::Accepted); } bDirty = true; MCPacks_NeedTick(); }
void FMCServerPackList::ResolvePrompt(bool bYes)
{
	GMCGameScreens.Close(); if (GMCBootState == EMCBootState::Joining) { GMCGameScreens.Kind = FMCGameScreens::EKind::Connect; GMCConnectStatusKey = TEXT("connect.connecting"); } // back to the page of joining, with its way out
	if (bYes || !bMust) SetStatus(ServerKey, (uint8)(bYes ? EMCServerPackStatus::Enabled : EMCServerPackStatus::Disabled));
	if (bYes) Allow(); else { Says = ESays::No; Packs.RemoveAll([this](const FPack& P) { if (!P.bAgreed) Answer(P, MCPackSays::Declined); return !P.bAgreed; }); }
	for (const FPack& P : MoveTemp(Waiting)) Push(Conn, P.Id, P.Url, P.Hash); Waiting.Reset(); if (!bYes && bMust && Conn) Conn->Leave(MCPlainText(MCLang(TEXT("multiplayer.requiredTexturePrompt.disconnect"))));
}

// ---- from what is wanted to what is in use ----

void FMCServerPackList::Fetched(int32 Serial, const FString& Path)
{
	const int32 At = Packs.IndexOfByPredicate([Serial](const FPack& P) { return P.Serial == Serial; }); if (At < 0) return; bDirty = true; // it may have been taken back meanwhile
	if (!Path.IsEmpty()) { Packs[At].Path = Path; Packs[At].Stage = FPack::Here; Answer(Packs[At], MCPackSays::Downloaded); return; }
	Answer(Packs[At], MCPackSays::NoDownload); Packs.RemoveAt(At); Packs.RemoveAll([this](const FPack& P) { if (P.Stage != FPack::InUse) Answer(P, MCPackSays::Dropped); return P.Stage != FPack::InUse; }); // one is missing: none of the new ones is used
}

void FMCServerPackList::Settle()
{
	if (!bDirty || !IsInGameThread()) return; bDirty = false; TSharedPtr<FFetch> Job; static int32 Toasts = 1000;
	for (FPack& P : Packs)
	{
		if (P.Stage != FPack::Asked || !P.bAgreed) continue; if (!P.Path.IsEmpty()) { P.Stage = FPack::Here; continue; }
		if (!Job) { Job = MakeShared<FFetch>(); Job->Toast = ++Toasts; if (Conn) { Job->Name = Conn->GetUsername(); Job->Id = Conn->GetProfileId().ToString(EGuidFormats::DigitsLower); } }
		P.Stage = FPack::Fetching; Job->All.Add({ P.Serial, P.Url, P.Hash, Folder() / BytesToHexLower(P.Id.GetData(), P.Id.Num()) });
	}
	if (Job) Job->Start(); if (Fetching() || bLoading) return; // Fetched and Reloaded come back here

	const auto Drop = [this] { Packs.RemoveAll([this](const FPack& P) { if (P.Stage == FPack::Here) Answer(P, MCPackSays::NoReload); return P.Stage == FPack::Here; }); };
	const auto Want = [this] { TArray<FString> W; for (const FPack& P : Packs) if (P.Stage >= FPack::Here) W.Add(P.Path); return W; };
	for (const FPack& P : Packs) if (P.Stage == FPack::Here) if (const auto F = MCPacks_OpenFile(P.Path, TEXT("server")); !F || !F->bMeta) { UE_LOG(LogMCUnreal, Warning, TEXT("PACK: Invalid pack metadata in %s, ignoring all"), *P.Path); Drop(); break; }
	bLoading = true; const TArray<FString> New = Want(); if (New == Source) { Reloaded(true); return; } Source = New; MCPacks_Reload(); // the same files as before need not be loaded again
}

void FMCServerPackList::Reloaded(bool bGood)
{
	if (!bLoading) return;
	if (bGood) { bLoading = false; bDirty = true; for (FPack& P : Packs) if (P.Stage == FPack::Here && Source.Contains(P.Path)) { P.Stage = FPack::InUse; Answer(P, MCPackSays::Loaded); } return; }
	Packs.RemoveAll([this](const FPack& P) { if (P.Stage == FPack::Here) Answer(P, MCPackSays::NoReload); return P.Stage == FPack::Here; }); Source.Reset(); for (const FPack& P : Packs) if (P.Stage == FPack::InUse) Source.Add(P.Path); // the loader tries once more with what worked before
}

void FMCServerPackList::ApplyPackTextures() { MCPacks_Reload(); }
void FMCServerPackList::ApplyPackSounds() { MCPacks_Reload(); }
