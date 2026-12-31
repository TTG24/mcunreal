// MCSkins.cpp, see MCSkins.h.
#include "Entity/MCSkins.h"
#include "MCUnreal.h"
#include "Async/Async.h"
#include "Dom/JsonObject.h"
#include "Gui/MCHud.h"
#include "Gui/MCLoadingScreens.h" // GMCBootOwnWorld
#include "HttpModule.h"
#include "Interfaces/IHttpRequest.h"
#include "Interfaces/IHttpResponse.h"
#include "Misc/Base64.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/SecureHash.h"
#include "Net/MCAccount.h"
#include "Net/MCBuffer.h"
#include "Net/MCConnection.h"
#include "Render/MCTextureUtil.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

void MCWorldTexture_Set(const FString& Name, int32 W, int32 H, const TArray<FColor>& Px); // Entity/MCModelDraw.cpp
void MCSkin_GuiChanged();                                                                // Gui/MCGuiDraw.cpp: the pictures drawn from skins are made again

namespace
{
	enum EState : uint8 { Loading, Ready, Failed };
	struct FPic { int32 W = 0, H = 0; TArray<uint8> P; };
	TMap<FString, FPic> GPics;                                             // by picture name
	struct FTex { EState State = Loading; }; TMap<FString, FTex> GTex;      // downloads by picture name
	struct FPacked { bool bSecure = false, bChecked = false, bHasSkin = false, bSlim = false; FString Skin, Cape, Elytra; }; TMap<FString, TSharedPtr<FPacked>> GPacked;
	struct FLookup { EState State = Loading; FMCProfile Found; }; TMap<FString, TSharedPtr<FLookup>> GLookups;
	struct FHead { FMCProfile P; FString Shown; }; TMap<FString, FHead> GHeads; // by picture name

	void Fetch(const FString& Url, TFunction<void(int32, const TArray<uint8>&)> Done)
	{
		const TSharedRef<IHttpRequest, ESPMode::ThreadSafe> Q = FHttpModule::Get().CreateRequest(); Q->SetURL(Url); Q->SetVerb(TEXT("GET")); Q->SetTimeout(20.0f);
		Q->OnProcessRequestComplete().BindLambda([Done](FHttpRequestPtr, FHttpResponsePtr R, bool bOk) { const int32 Code = bOk && R ? R->GetResponseCode() : 0; TArray<uint8> B; if (Code == 200) B = R->GetContent(); if (IsInGameThread()) Done(Code, B); else AsyncTask(ENamedThreads::GameThread, [Done, Code, B] { Done(Code, B); }); });
		Q->ProcessRequest();
	}

	bool Legacy(FPic& I)
	{
		if (I.W != 64 || (I.H != 32 && I.H != 64)) return false; const bool bLegacy = I.H == 32; if (bLegacy) { I.P.SetNumZeroed(64 * 64 * 4); I.H = 64; }
		uint32* Px = (uint32*)I.P.GetData(); const auto At = [Px](int32 X, int32 Y) -> uint32& { return Px[Y * 64 + X]; };
		const auto Copy = [&](int32 X, int32 Y, int32 DX, int32 DY, int32 W, int32 H) { for (int32 y = 0; y < H; ++y) for (int32 x = 0; x < W; ++x) At(X + DX + W - 1 - x, Y + DY + y) = At(X + x, Y + y); };
		if (bLegacy) { static const int32 R[12][6] = { { 4, 16, 16, 32, 4, 4 }, { 8, 16, 16, 32, 4, 4 }, { 0, 20, 24, 32, 4, 12 }, { 4, 20, 16, 32, 4, 12 }, { 8, 20, 8, 32, 4, 12 }, { 12, 20, 16, 32, 4, 12 }, { 44, 16, -8, 32, 4, 4 }, { 48, 16, -8, 32, 4, 4 }, { 40, 20, 0, 32, 4, 12 }, { 44, 20, -8, 32, 4, 12 }, { 48, 20, -16, 32, 4, 12 }, { 52, 20, -8, 32, 4, 12 } }; for (const int32* C : R) Copy(C[0], C[1], C[2], C[3], C[4], C[5]); }
		const auto Solid = [&](int32 X0, int32 Y0, int32 X1, int32 Y1) { for (int32 y = Y0; y < Y1; ++y) for (int32 x = X0; x < X1; ++x) At(x, y) |= 0xFF000000u; };
		Solid(0, 0, 32, 16); if (bLegacy) { bool bAny = false; for (int32 y = 0; y < 32; ++y) for (int32 x = 32; x < 64; ++x) bAny |= (At(x, y) >> 24) < 128; if (!bAny) for (int32 y = 0; y < 32; ++y) for (int32 x = 32; x < 64; ++x) At(x, y) &= 0xFFFFFFu; }
		Solid(0, 16, 64, 32); Solid(16, 48, 48, 64); return true;
	}

	void SetPicture(const FString& Name, const FPic& I) { GPics.Add(Name, I); TArray<FColor> Px; Px.SetNumUninitialized(I.W * I.H); FMemory::Memcpy(Px.GetData(), I.P.GetData(), (SIZE_T)I.W * I.H * 4); MCWorldTexture_Set(Name, I.W, I.H, Px); }

	void Arrived(const FString& Name, bool bSkin, const TArray<uint8>& Png)
	{
		FPic I; const bool b = MCDecodePngToBGRA(Png, I.W, I.H, I.P) && I.W > 0 && I.H > 0 && I.W <= 4096 && I.H <= 4096 && I.P.Num() >= I.W * I.H * 4 && (!bSkin || Legacy(I)); GTex.FindOrAdd(Name).State = b ? Ready : Failed;
		if (!b) { UE_LOG(LogMCUnreal, Warning, TEXT("SKIN: unusable picture %s (%dx%d)"), *Name, I.W, I.H); return; } SetPicture(Name, I); UE_LOG(LogMCUnreal, Log, TEXT("SKIN: %s ready, %dx%d"), *Name, I.W, I.H); MCSkin_GuiChanged();
	}

	EState Texture(const FString& Url, const TCHAR* Kind, FString& OutName)
	{
		FString Id; if (!Url.Split(TEXT("textures.minecraft.net/texture/"), &OutName, &Id) || (OutName != TEXT("https://") && OutName != TEXT("http://")) || Id.IsEmpty() || Id.Len() > 128) { OutName.Reset(); return Failed; } for (const TCHAR C : Id) if (!FChar::IsAlnum(C) && C != TEXT('_') && C != TEXT('-')) { OutName.Reset(); return Failed; }
		const FString Hash = FSHA1::HashBuffer(TCHAR_TO_ANSI(*Id), Id.Len()).ToString().ToLower(); OutName = FString::Printf(TEXT("mob/skins/%s/%s"), Kind, *Hash); if (const FTex* T = GTex.Find(OutName)) return T->State;
		GTex.Add(OutName); const FString File = FPaths::ProjectSavedDir() / TEXT("assets/skins") / Kind / Hash.Left(2) / Hash, Name = OutName; const bool bSkin = FCString::Strcmp(Kind, TEXT("skin")) == 0; TArray<uint8> Png;
		if (FFileHelper::LoadFileToArray(Png, *File, FILEREAD_Silent)) { Arrived(Name, bSkin, Png); return GTex[Name].State; }
		FString Host; if (!FParse::Value(FCommandLine::Get(), TEXT("-mctexturehost="), Host) || !Host.StartsWith(TEXT("http://127.0.0.1:"))) Host = TEXT("https://textures.minecraft.net");
		Fetch(Host + TEXT("/texture/") + Id, [Name, File, bSkin](int32 Code, const TArray<uint8>& B) { if (Code != 200) { GTex.FindOrAdd(Name).State = Failed; UE_LOG(LogMCUnreal, Warning, TEXT("SKIN: %s answer %d"), *Name, Code); return; } FFileHelper::SaveArrayToFile(B, *File); Arrived(Name, bSkin, B); });
		return Loading;
	}

	TSharedPtr<FPacked> Unpack(const FString& Value, const FString& Signature)
	{
		const FString Key = Value + TEXT("|") + Signature; if (const TSharedPtr<FPacked>* P = GPacked.Find(Key)) return *P; const TSharedPtr<FPacked> P = MakeShared<FPacked>(); if (GPacked.Num() > 2000) GPacked.Empty(); GPacked.Add(Key, P);
		TArray<uint8> Raw; TSharedPtr<FJsonObject> J; const TSharedPtr<FJsonObject>*T = nullptr, *O = nullptr, *M = nullptr;
		if (FBase64::Decode(Value, Raw) && FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(FString::ConstructFromPtrSize((const UTF8CHAR*)Raw.GetData(), Raw.Num())), J) && J && J->TryGetObjectField(TEXT("textures"), T))
		{
			if ((*T)->TryGetObjectField(TEXT("SKIN"), O)) { (*O)->TryGetStringField(TEXT("url"), P->Skin); P->bHasSkin = true; FString Model; if ((*O)->TryGetObjectField(TEXT("metadata"), M)) (*M)->TryGetStringField(TEXT("model"), Model); P->bSlim = Model == TEXT("slim"); }
			if ((*T)->TryGetObjectField(TEXT("CAPE"), O)) (*O)->TryGetStringField(TEXT("url"), P->Cape); if ((*T)->TryGetObjectField(TEXT("ELYTRA"), O)) (*O)->TryGetStringField(TEXT("url"), P->Elytra);
		}
		if (Signature.IsEmpty()) P->bChecked = true; else MCAccount_FetchServiceKeys([P, Value, Signature] { TArray<uint8> D, S; const FTCHARToUTF8 U(*Value); D.Append((const uint8*)U.Get(), U.Length()); P->bSecure = FBase64::Decode(Signature, S) && MCAccount_CheckService(false, D, S); P->bChecked = true; if (!P->bSecure) UE_LOG(LogMCUnreal, Warning, TEXT("SKIN: a profile's textures property has no valid signature")); });
		return P;
	}

	bool Real(const FGuid& Id, const FString& Value, const FString& Signature, bool bRequireSecure, FMCSkin& Out)
	{
		if (Value.IsEmpty()) return false; const TSharedPtr<FPacked> P = Unpack(Value, Signature); if (!P->bChecked || (bRequireSecure && !P->bSecure)) return false;
		FMCSkin S; bool bReady = true; const auto Need = [&bReady](const FString& Url, const TCHAR* Kind, FString& Name) { if (!Url.IsEmpty()) bReady &= Texture(Url, Kind, Name) == Ready; };
		if (P->bHasSkin) { S.bSlim = P->bSlim; if (P->Skin.IsEmpty()) return false; Need(P->Skin, TEXT("skin"), S.Body); } else { S.Body = TEXT("mob/") + MCEntity_DefaultSkin(Id); S.bSlim = S.Body.Contains(TEXT("/slim/")); }
		Need(P->Cape, TEXT("cape"), S.Cape); Need(P->Elytra, TEXT("elytra"), S.Elytra); if (!bReady) return false; Out = S; return true;
	}
	FMCSkin Default(const FGuid& Id) { FMCSkin S; S.Body = TEXT("mob/") + MCEntity_DefaultSkin(Id); S.bSlim = S.Body.Contains(TEXT("/slim/")); return S; }

	FGuid Offline(const FString& Name) // UUIDUtil.createOfflinePlayerUUID
	{
		FMD5 M; const FTCHARToUTF8 U(*(TEXT("OfflinePlayer:") + Name)); M.Update((const uint8*)U.Get(), U.Length()); uint8 D[16]; M.Final(D); D[6] = (D[6] & 0x0F) | 0x30; D[8] = (D[8] & 0x3F) | 0x80; const auto W = [&D](int32 i) { return (uint32)D[i] << 24 | (uint32)D[i + 1] << 16 | (uint32)D[i + 2] << 8 | D[i + 3]; }; return FGuid(W(0), W(4), W(8), W(12));
	}

	TSharedPtr<FLookup> Resolve(const FMCProfile& P)
	{
		const FString Key = P.bName ? P.Name.ToLower() : P.Id.ToString(EGuidFormats::Digits).ToLower(); if (const TSharedPtr<FLookup>* L = GLookups.Find(Key)) return *L; const TSharedPtr<FLookup> L = MakeShared<FLookup>(); GLookups.Add(Key, L);
		bool bGood = !P.bName || (P.Name.Len() > 0 && P.Name.Len() <= 16); if (P.bName) for (const TCHAR C : P.Name) bGood &= FChar::IsAlnum(C) || C == TEXT('_'); if (!bGood || GLookups.Num() > 500) { L->State = Failed; return L; }
		const auto ById = [L](const FString& Id) { Fetch(MCAccount_SessionHost() + TEXT("/session/minecraft/profile/") + Id + TEXT("?unsigned=false"), [L](int32 Code, const TArray<uint8>& B)
		{
			TSharedPtr<FJsonObject> J; FString Id; const TArray<TSharedPtr<FJsonValue>>* A = nullptr; L->State = Failed; if (Code != 200 || !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(FString::ConstructFromPtrSize((const UTF8CHAR*)B.GetData(), B.Num())), J) || !J || !J->TryGetStringField(TEXT("id"), Id) || !FGuid::Parse(Id, L->Found.Id)) return;
			L->Found.bFull = L->Found.bId = L->Found.bName = true; J->TryGetStringField(TEXT("name"), L->Found.Name); if (J->TryGetArrayField(TEXT("properties"), A)) for (const TSharedPtr<FJsonValue>& V : *A) { const TSharedPtr<FJsonObject>* O = nullptr; FString N; if (V && V->TryGetObject(O) && (*O)->TryGetStringField(TEXT("name"), N) && N == TEXT("textures")) { (*O)->TryGetStringField(TEXT("value"), L->Found.Textures); (*O)->TryGetStringField(TEXT("signature"), L->Found.Signature); } } L->State = Ready;
		}); };
		if (!P.bName) ById(Key); else Fetch(MCAccount_NamesHost() + TEXT("/users/profiles/minecraft/") + P.Name, [L, ById](int32 Code, const TArray<uint8>& B) { TSharedPtr<FJsonObject> J; FString Id; FGuid G; if (Code == 200 && FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(FString::ConstructFromPtrSize((const UTF8CHAR*)B.GetData(), B.Num())), J) && J && J->TryGetStringField(TEXT("id"), Id) && FGuid::Parse(Id, G)) ById(G.ToString(EGuidFormats::Digits).ToLower()); else L->State = Failed; });
		return L;
	}

	FString PatchName(const FString& Id) { if (Id.IsEmpty()) return FString(); FString N, P; if (!Id.Split(TEXT(":"), &N, &P)) { N = TEXT("minecraft"); P = Id; } return N == TEXT("minecraft") && P.StartsWith(TEXT("entity/")) ? TEXT("mob/") + P.Mid(7) : TEXT("pk/") + N + TEXT("/") + P; } // textures/<path>.png
}

FGuid FMCProfile::ProfileId() const { return bId ? Id : bName ? Offline(Name) : FGuid(); }

void FMCProfile::Read(FMCReader& R)
{
	bFull = R.ReadBool(); if (bFull) { Id = R.ReadUUID(); Name = R.ReadUtf(); bId = bName = true; } else { bName = R.ReadBool(); if (bName) Name = R.ReadUtf(); bId = R.ReadBool(); if (bId) Id = R.ReadUUID(); }
	const int32 N = R.ReadVarInt(); bProperties = N > 0; for (int32 i = 0; i < N && R.Remaining() > 0; ++i) { const FString K = R.ReadUtf(), V = R.ReadUtf(); const FString S = R.ReadBool() ? R.ReadUtf() : FString(); if (K == TEXT("textures")) { Textures = V; Signature = S; } }
	if (R.ReadBool()) Body = R.ReadUtf(); if (R.ReadBool()) Cape = R.ReadUtf(); if (R.ReadBool()) Elytra = R.ReadUtf(); if (R.ReadBool()) Model = R.ReadBool() ? 1 : 0;
}

bool FMCProfile::Read(const FNbtTag& T)
{
	if (T.Type == ENbtType::String) { Name = T.Str; bName = true; return true; } if (T.Type != ENbtType::Compound) return false; const auto Str = [&T](const TCHAR* K) { const FNbtTag* V = T.Find(K); return V && V->Type == ENbtType::String ? V->Str : FString(); };
	if (const FNbtTag* V = T.Find(TEXT("name")); V && V->Type == ENbtType::String) { Name = V->Str; bName = true; } if (const FNbtTag* V = T.Find(TEXT("id")); V && V->Type == ENbtType::IntArray && V->IntArray.Num() >= 4) { Id = FGuid(V->IntArray[0], V->IntArray[1], V->IntArray[2], V->IntArray[3]); bId = true; } bFull = bName && bId; // STORED_GAME_PROFILE
	if (const FNbtTag* V = T.Find(TEXT("properties")))
	{
		if (V->Type == ENbtType::List) for (const TUniquePtr<FNbtTag>& E : V->List) { bProperties = true; const FNbtTag *K = E->Find(TEXT("name")), *X = E->Find(TEXT("value")), *S = E->Find(TEXT("signature")); if (K && X && K->Str == TEXT("textures")) { Textures = X->Str; Signature = S ? S->Str : FString(); } } // PROPERTY_MAP: a list of properties, or name -> values
		else if (V->Type == ENbtType::Compound) for (const TPair<FString, TUniquePtr<FNbtTag>>& E : V->Compound) { bProperties = true; if (E.Key == TEXT("textures") && E.Value->List.Num()) Textures = E.Value->List.Last()->Str; }
	}
	Body = Str(TEXT("texture")); Cape = Str(TEXT("cape")); Elytra = Str(TEXT("elytra")); const FString M = Str(TEXT("model")); Model = M == TEXT("slim") ? 1 : M == TEXT("wide") ? 0 : -1; return true;
}

static FString GMyTextures, GMySignature;
void MCSkin_SetMine(const FString& Textures, const FString& Signature) { GMyTextures = Textures; GMySignature = Signature; UE_LOG(LogMCUnreal, Log, TEXT("SKIN: the own profile is here%s"), Textures.IsEmpty() ? TEXT(", without a skin") : TEXT("")); MCSkin_GuiChanged(); }
bool MCSkin_Mine(FString& Textures, FString& Signature) { Textures = GMyTextures; Signature = GMySignature; return !Textures.IsEmpty(); }

FMCSkin MCSkin_OfPlayer(const FGuid& Id)
{
	FMCSkin S; const FMCTabList::FEntry* E = GMCHud.Tab.Find(Id); if (!E) E = GMCHud.Tab.Seen.Find(Id); if (E && !E->SkinTexture.IsEmpty() && Real(Id, E->SkinTexture, E->SkinSignature, !(GMCGameScreens.Conn && GMCGameScreens.Conn->GetProfileId() == Id), S)) return S;
	if (!GMyTextures.IsEmpty() && (!E || E->SkinTexture.IsEmpty())) // me: on pages outside of a world, and in my own world when it was opened before the profile was here. A server that names me without a skin is right
	{
		const bool bInOwn = GMCBootOwnWorld && GMCGameScreens.Conn && GMCGameScreens.Conn->GetProfileId() == Id, bAccount = !E && MCAccount().IsValid() && MCAccount().Id == Id; if ((bInOwn || bAccount) && Real(Id, GMyTextures, GMySignature, false, S)) return S;
	}
	return Default(Id);
}

FMCSkin MCSkin_OfProfile(const FMCProfile& P)
{
	const FMCProfile* U = &P; TSharedPtr<FLookup> L; if (P.Dynamic()) { L = Resolve(P); if (L->State == Ready) U = &L->Found; }
	FMCSkin S; if (!Real(U->ProfileId(), U->Textures, U->Signature, false, S)) S = Default(P.ProfileId());
	if (!P.Body.IsEmpty()) S.Body = PatchName(P.Body); if (!P.Cape.IsEmpty()) S.Cape = PatchName(P.Cape); if (!P.Elytra.IsEmpty()) S.Elytra = PatchName(P.Elytra); if (P.Model >= 0) S.bSlim = P.Model == 1; return S;
}

FString MCSkin_ProfileName(const FMCProfile& P) { if (P.Dynamic()) { const TSharedPtr<FLookup> L = Resolve(P); if (L->State == Ready) return L->Found.Name; } return P.Name; }

FString MCSkin_Head(const FMCProfile& P)
{
	if (!IsInGameThread()) return TEXT("mob/") + MCEntity_DefaultSkin(P.ProfileId()); const FString Now = MCSkin_OfProfile(P).Body; if (P.Textures.IsEmpty() && !P.Dynamic()) return Now; // nothing more will come
	const FString Name = TEXT("mob/skins/head/") + FMD5::HashAnsiString(*(P.Name + TEXT("|") + (P.bId ? P.Id.ToString() : FString()) + TEXT("|") + P.Textures + TEXT("|") + P.Body)); FHead& H = GHeads.FindOrAdd(Name); if (H.Shown.IsEmpty()) H.P = P;
	if (H.Shown != Now) { FPic I; if (!MCSkin_Picture(Now, I.W, I.H, I.P)) { TArray<uint8> Png; if (!FFileHelper::LoadFileToArray(Png, *(FPaths::ProjectContentDir() / TEXT("MCUnreal/Textures") / Now + TEXT(".png")), FILEREAD_Silent) || !MCDecodePngToBGRA(Png, I.W, I.H, I.P)) return Now; } const bool bFirst = H.Shown.IsEmpty(); H.Shown = Now; SetPicture(Name, I); if (!bFirst) MCSkin_GuiChanged(); }
	return Name;
}

bool MCSkin_Picture(const FString& Name, int32& W, int32& H, TArray<uint8>& BGRA) { if (!Name.StartsWith(TEXT("mob/skins/"))) return false; const FPic* I = GPics.Find(Name); if (!I) return false; W = I->W; H = I->H; BGRA = I->P; return true; }

void MCSkin_Tick() // heads whose skin has arrived since: once a second
{
	static double Next = 0; const double T = FPlatformTime::Seconds(); if (T < Next) return; Next = T + 1.0; TArray<FMCProfile> Ps; for (const TPair<FString, FHead>& H : GHeads) if (!H.Value.Shown.StartsWith(TEXT("mob/skins/"))) Ps.Add(H.Value.P); for (const FMCProfile& P : Ps) MCSkin_Head(P);
}
