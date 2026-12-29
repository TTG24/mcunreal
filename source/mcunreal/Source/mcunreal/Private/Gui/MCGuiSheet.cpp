#include "Gui/MCGuiSheet.h"
#include "MCMat.h"
#include "MCUnreal.h"
#include "Dom/JsonObject.h"
#include "Engine/Texture2D.h"
#include "Entity/MCSkins.h"
#include "Framework/Application/SlateApplication.h"
#include "Gui/MCFonts.h"
#include "Gui/MCPackScreen.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Net/MCPackAtlas.h"
#include "Net/MCServerPacks.h"
#include "Render/MCAtlasLayout.h"
#include "Render/MCTextureUtil.h"
#include "Rendering/SlateRenderer.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "World/MCItemModels.h"
#include "World/MCPackItems.h"

namespace
{
using FJson = TSharedPtr<FJsonObject>;
FJson Parse(const FString* Text) { FJson J; return Text && FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(*Text), J) ? J : nullptr; }
FJson In(const FJson& J, const TCHAR* Name) { const FJson* Sub = nullptr; return J && J->TryGetObjectField(Name, Sub) ? *Sub : nullptr; }
FString Below(const TCHAR* What) { return FPaths::ProjectContentDir() / TEXT("MCUnreal") / What; }

// ---- textures and their end
struct FDying { UTexture2D* T; uint64 At; }; TArray<FDying> Dying; TMap<UTexture2D*, TUniquePtr<FSlateBrush>> Brushes;

// ---- the sheet
struct FSheet { TArray<uint8> Px; int32 W = 0, H = 0; UTexture2D* T = nullptr; TMap<FString, FMCSprite> All; uint8* At(int32 X, int32 Y) { return &Px[((int64)Y * W + X) * 4]; } }; FSheet Game, Now; // Game: without packs
struct FBlend { FString Id; int32 Tick = -1; }; TArray<FBlend> Blends; int32 Loaded = -1;
void Copy(FSheet& To, int32 X, int32 Y, const uint8* From, int32 FromW, int32 W, int32 H) { for (int32 Row = 0; Row < H; ++Row) FMemory::Memcpy(To.At(X, Y + Row), From + (int64)Row * FromW * 4, W * 4); }

FString SpriteOf(const FString& Key) // "assets/NS/textures/gui/sprites/a/b.png" -> "a/b" or "NS:a/b"; empty: not for the sheet
{
	FString Ns, Path; if (!Key.EndsWith(TEXT(".png")) || !Key.Mid(7).Split(TEXT("/"), &Ns, &Path)) return FString(); const bool bGame = Ns == TEXT("minecraft"); FString Name = Path.LeftChop(4);
	if (Name.RemoveFromStart(TEXT("textures/gui/sprites/")) || (Name.StartsWith(TEXT("textures/mob_effect/")) && Name.RemoveFromStart(TEXT("textures/")))) return bGame ? Name : Ns + TEXT(":") + Name; return bGame && Game.All.Contains(Path) ? Path : FString();
}
struct FNew { FString Id; const FMCGPackTexture* Pic = nullptr; FMCGPackTexture Mine; const FString* Meta = nullptr; };
TArray<TUniquePtr<FNew>> FromPacks()
{
	TArray<TUniquePtr<FNew>> Out; auto Add = [&Out](const FString& Id) -> FNew& { FNew& N = *Out.Add_GetRef(MakeUnique<FNew>()); N.Id = Id; return N; }; auto TooSoft = [](const FString& Id) { bool bSmooth = false, bClamp; if (Id.StartsWith(TEXT("textures/"))) MCGuiSheet::Look(Id, bSmooth, bClamp); if (bSmooth) Now.All.Remove(Id); return bSmooth; }; // smooth ones need a texture of their own
	for (const auto& P : GMCServerPackTextures) if (const FString Id = SpriteOf(P.Key); !Id.IsEmpty() && P.Value.W > 0 && !TooSoft(Id)) { FNew& N = Add(Id); N.Pic = &P.Value; N.Meta = GMCServerPackMeta.Find(P.Key); }
	for (const auto& M : GMCServerPackMeta) if (const FString Id = SpriteOf(M.Key); !Id.IsEmpty() && !GMCServerPackTextures.Contains(M.Key) && !TooSoft(Id)) { FMCGPackTexture P; if (!MCPackVanilla_Picture(M.Key, P)) continue; FNew& N = Add(Id); N.Mine = MoveTemp(P); N.Pic = &N.Mine; N.Meta = &M.Value; } // a pack that only changes how a picture is used
	Out.Sort([](const TUniquePtr<FNew>& A, const TUniquePtr<FNew>& B) { return A->Pic->H != B->Pic->H ? A->Pic->H > B->Pic->H : A->Id < B->Id; }); return Out;
}
struct FShelves { int32 Wide, X = 0, Y, High = 0; bool bFits = true; FIntPoint Take(int32 W, int32 H) { if (X + W + 1 > Wide) { X = 0; Y += High + 1; High = 0; } const FIntPoint At(X, Y); X += W + 1; High = FMath::Max(High, H); bFits &= W < Wide; return At; } }; // rows under the game's own sheet, the highest pictures first

// ---- files
TMap<FString, TUniquePtr<FMCPicture>> Files, Given, Linears;
bool Take(FMCPicture& P, const FMCGPackTexture* From) { if (!From || From->W <= 0) return false; P.W = From->W; P.H = From->H; P.Px = From->BGRA; return true; }
bool Take(FMCPicture& P, const FString& Png) { TArray<uint8> B; if (FFileHelper::LoadFileToArray(B, *Png, FILEREAD_Silent) && MCDecodePngToBGRA(B, P.W, P.H, P.Px)) return true; P.W = P.H = 0; return false; }
template<typename F> FMCPicture& Cached(const FString& Key, F Fill) // Fill gives the pixels
{
	if (const TUniquePtr<FMCPicture>* Had = Files.Find(Key)) return **Had; TUniquePtr<FMCPicture> P = MakeUnique<FMCPicture>(); if (!Fill(*P)) { P->W = P->H = 0; UE_LOG(LogMCUnreal, Warning, TEXT("GUI: no picture %s"), *Key); } if (P->W && !P->T) P->T = MCGuiSheet::Make(Key, P->Px, P->W, P->H); return *Files.Add(Key, MoveTemp(P));
}
}
FMCPicture::~FMCPicture() { MCGuiSheet::Drop(T); }

// ------------------------------------------------------------ a sprite
bool FMCSprite::Read(const FString* Meta)
{
	Whole(); const FJson All = Parse(Meta); bool bBlend = false;
	if (const FJson A = In(All, TEXT("animation")))
	{
		int32 Wide = 0, High = 0, Time = 1; const bool bWide = A->TryGetNumberField(TEXT("width"), Wide), bHigh = A->TryGetNumberField(TEXT("height"), High); if (!bWide) Wide = bHigh ? W : FMath::Min(W, H); if (!bHigh) High = bWide ? H : FMath::Min(W, H); if (Wide <= 0 || High <= 0 || W % Wide || H % High) return false;
		OneW = WideAs = Wide; OneH = HighAs = High; A->TryGetNumberField(TEXT("frametime"), Time); A->TryGetBoolField(TEXT("interpolate"), bBlend); const int32 Across = W / Wide, Count = Across * (H / High); const TArray<TSharedPtr<FJsonValue>>* List = nullptr;
		if (!A->TryGetArrayField(TEXT("frames"), List)) for (int32 I = 0; I < Count; ++I) Film.Emplace(I, FMath::Max(1, Time)); else for (const TSharedPtr<FJsonValue>& V : *List) { int32 I = -1, Long = Time; if (const FJson* One; V->TryGetObject(One)) { (*One)->TryGetNumberField(TEXT("index"), I); (*One)->TryGetNumberField(TEXT("time"), Long); } else V->TryGetNumber(I); if (I >= 0 && I < Count && Long > 0) Film.Emplace(I, Long); }
		if (Film.Num() < 2) { const int32 Only = Film.Num() ? Film[0].X : 0; X += Only % Across * Wide; Y += Only / Across * High; W = Wide; H = High; Film.Reset(); bBlend = false; } for (const FIntPoint& F : Film) Ticks += F.Y; // one frame is no film
	}
	if (const FJson S = In(In(All, TEXT("gui")), TEXT("scaling")))
	{
		FString Way; S->TryGetStringField(TEXT("type"), Way); Fill = Way == TEXT("tile") ? Tile : Way == TEXT("nine_slice") ? Frame : Stretch; if (Fill == Stretch) return bBlend; S->TryGetNumberField(TEXT("width"), WideAs); S->TryGetNumberField(TEXT("height"), HighAs); S->TryGetBoolField(TEXT("stretch_inner"), bStretchInner);
		if (const FJson B = In(S, TEXT("border"))) { B->TryGetNumberField(TEXT("left"), Left); B->TryGetNumberField(TEXT("top"), Top); B->TryGetNumberField(TEXT("right"), Right); B->TryGetNumberField(TEXT("bottom"), Bottom); } else { S->TryGetNumberField(TEXT("border"), Left); Top = Right = Bottom = Left; }
	}
	return bBlend;
}
int32 FMCSprite::FrameAt(double NowMs, int32* Next, double* Part) const
{
	double Left_ = FMath::Fmod(NowMs / 50, FMath::Max(1, Ticks)); for (int32 I = 0; I < Film.Num(); ++I) { const FIntPoint& F = Film[I]; if (Left_ < F.Y) { if (Next) *Next = Film[(I + 1) % Film.Num()].X; if (Part) *Part = FMath::FloorToDouble(Left_) / F.Y; return F.X; } Left_ -= F.Y; } return 0;
}
FIntPoint FMCSprite::PlaceAt(double NowMs) const { if (!Film.Num()) return FIntPoint(X, Y); if (Mixed.X >= 0) return Mixed; const int32 I = FrameAt(NowMs), Across = FMath::Max(1, W / OneW); return FIntPoint(X + I % Across * OneW, Y + I / Across * OneH); }

namespace MCGuiSheet
{
// ------------------------------------------------------------ textures
UTexture2D* Make(const FString& Name, const TArray<uint8>& Bgra, int32 W, int32 H, bool bLinear, bool bSmooth)
{
	UTexture2D* T = MCCreateTextureFromBGRA(*Name, EMCVecTexPath::A_ManualMipFill, Bgra.GetData(), W, H, false); if (!T) return nullptr; if (bLinear) T->SRGB = 0; if (bSmooth) { T->Filter = TF_Bilinear; T->AddressX = T->AddressY = TA_Clamp; } if (bLinear || bSmooth) T->UpdateResource(); MCMat::Drop(T); return T; // no material draws it: Slate does
}
void Send(UTexture2D* T, int32 X, int32 Y, int32 W, int32 H, const uint8* Bgra)
{
	uint8* Mine = new uint8[(int64)W * H * 4]; FMemory::Memcpy(Mine, Bgra, (int64)W * H * 4); T->UpdateTextureRegions(0, 1, new FUpdateTextureRegion2D(X, Y, 0, 0, W, H), W * 4, 4, Mine, [](uint8* Data, const FUpdateTextureRegion2D* Region) { delete[] Data; delete Region; });
}
void Drop(UTexture2D* T) { if (T && T != Game.T) Dying.Add({ T, GFrameCounter + 8 }); }
FSlateResourceHandle Handle(UTexture2D* T)
{
	TUniquePtr<FSlateBrush>& B = Brushes.FindOrAdd(T); if (!B) { B = MakeUnique<FSlateBrush>(); B->SetResourceObject(T); B->ImageSize = FVector2f(T->GetSizeX(), T->GetSizeY()); } return FSlateApplication::Get().GetRenderer()->GetResourceHandle(*B);
}

// ------------------------------------------------------------ the sheet
UTexture2D* Texture() { return Now.T; } const FMCSprite* Find(const FString& Id) { return Now.All.Find(Id); } const FMCSprite* Own(const FString& Id) { return Game.All.Find(Id); } const TMap<FString, FMCSprite>& AllOwn() { return Game.All; } uint8 Alpha(int32 X, int32 Y) { return Now.At(X, Y)[3]; }
void Repack()
{
	if (Loaded != 1) return; if (Now.T != Game.T) Drop(Now.T); Now = Game; Blends.Reset(); const TArray<TUniquePtr<FNew>> New = FromPacks(); if (!New.Num()) return; constexpr int32 Most = 16384;
	for (int32 Wide = Game.W; ; Wide *= 2)
	{
		FShelves Row{ Wide }; Row.Y = Game.H + 1; TMap<FString, FMCSprite> Put; TArray<FBlend> Mix; for (const TUniquePtr<FNew>& N : New) { FMCSprite S; S.W = N->Pic->W; S.H = N->Pic->H; const FIntPoint At = Row.Take(S.W, S.H); S.X = At.X; S.Y = At.Y; if (S.Read(N->Meta)) { S.Mixed = Row.Take(S.OneW, S.OneH); Mix.Add({ N->Id }); } Put.Add(N->Id, S); }
		const int32 High = Row.Y + Row.High; if ((!Row.bFits || High > Wide * 2) && Wide < Most) continue; if (!Row.bFits || High > Most) { UE_LOG(LogMCUnreal, Error, TEXT("PACK: the menu pictures of the packs do not fit on one sheet; the game's own stay")); return; }
		Now.W = Wide; Now.H = (int32)FMath::RoundUpToPowerOfTwo((uint32)High); Now.Px.Reset(); Now.Px.SetNumZeroed((int64)Now.W * Now.H * 4); Copy(Now, 0, 0, Game.Px.GetData(), Game.W, Game.W, Game.H);
		FShelves Again{ Wide }; Again.Y = Game.H + 1; for (const TUniquePtr<FNew>& N : New) { const FIntPoint At = Again.Take(N->Pic->W, N->Pic->H); Copy(Now, At.X, At.Y, N->Pic->BGRA.GetData(), N->Pic->W, N->Pic->W, N->Pic->H); if (const FMCSprite& S = Put[N->Id]; S.Mixed.X >= 0) Again.Take(S.OneW, S.OneH); } // the same places as above
		Now.T = Make(TEXT("mcguiatlas_packs"), Now.Px, Now.W, Now.H); if (!Now.T) { Now = Game; return; } Now.All.Append(Put); Blends = Mix; UE_LOG(LogMCUnreal, Log, TEXT("PACK: menu sheet %dx%d, %d pictures"), Now.W, Now.H, New.Num()); return;
	}
}
void Tick(double NowMs)
{
	for (int32 I = Dying.Num() - 1; I >= 0; --I) if (Dying[I].At < GFrameCounter) { UTexture2D* T = Dying[I].T; Brushes.Remove(T); if (T->IsRooted()) T->RemoveFromRoot(); Dying.RemoveAtSwap(I); }
	const int32 Beat = (int32)(FMath::FloorToInt64(NowMs / 50) & MAX_int32); for (FBlend& B : Blends)
	{
		const FMCSprite* S = B.Tick == Beat ? nullptr : Now.All.Find(B.Id); if (!S) continue; B.Tick = Beat; int32 Next = 0; double Part = 0; const int32 This = S->FrameAt(NowMs, &Next, &Part), Across = FMath::Max(1, S->W / S->OneW); TArray<uint8> Out; Out.SetNumUninitialized(S->OneW * S->OneH * 4);
		for (int32 Y = 0; Y < S->OneH; ++Y) { auto Row = [&](int32 F) { return Now.At(S->X + F % Across * S->OneW, S->Y + F / Across * S->OneH + Y); }; const uint8 *P = Row(This), *Q = Row(Next); uint8* O = &Out[Y * S->OneW * 4]; for (int32 I = 0; I < S->OneW * 4; ++I) O[I] = (uint8)FMath::RoundToInt32(FMath::Lerp((double)P[I], (double)Q[I], Part)); } Send(Now.T, S->Mixed.X, S->Mixed.Y, S->OneW, S->OneH, Out.GetData());
	}
}
bool Load() // the sheet and the letters on it, as our tool packed them
{
	if (Loaded >= 0) return Loaded == 1; Loaded = 0; TArray<uint8> B, Png; int32 W = 0, H = 0;
	if (!FFileHelper::LoadFileToArray(B, *Below(TEXT("Data/mcguiatlas.bin"))) || B.Num() < 16 || FMemory::Memcmp(B.GetData(), "MCG1", 4) || !FFileHelper::LoadFileToArray(Png, *Below(TEXT("Textures/mcguiatlas.png"))) || !MCDecodePngToBGRA(Png, W, H, Game.Px)) { UE_LOG(LogMCUnreal, Error, TEXT("GUI: cannot load the menu sheet (run Tools/build_gui_atlas.py)")); return false; }
	int32 At = 4; auto Get = [&B, &At](auto& V) { FMemory::Memcpy(&V, &B[At], sizeof V); At += sizeof V; }; auto Int = [&] { uint32 V; Get(V); return (int32)V; }; auto Short = [&] { uint16 V; Get(V); return (int32)V; }; auto Real = [&] { float V; Get(V); return V; }; auto Name = [&] { const int32 N = B[At++]; const FString S(FUTF8ToTCHAR((const ANSICHAR*)&B[At], N)); At += N; return S; };
	Game.W = Int(); Game.H = Int(); check(Game.W == W && Game.H == H);
	for (int32 N = Int(); N > 0; --N) { const FString Id = Name(); FMCSprite& S = Game.All.Add(Id); for (int32* V : { &S.X, &S.Y, &S.W, &S.H }) *V = Short(); S.Whole(); S.Fill = (FMCSprite::EFill)B[At++]; for (int32* V : { &S.WideAs, &S.HighAs, &S.Left, &S.Top, &S.Right, &S.Bottom }) *V = Short(); if (!S.WideAs || !S.HighAs) { S.WideAs = S.W; S.HighAs = S.H; } S.bStretchInner = Short() != 0; if (const int32 Frames = Short()) { S.OneW = Short(); S.OneH = Short(); for (int32 I = 0; I < Frames; ++I) { const int32 Which = Short(), Long = Short(); S.Film.Emplace(Which, Long); S.Ticks += Long; } } }
	const int32 Fonts = Int(); for (int32 F = 0; F < Fonts; ++F) { Name(); TMap<uint32, FMCGlyph> All; for (int32 N = Int(); N > 0; --N) { const uint32 C = (uint32)Int(); FMCGlyph& G = All.Add(C); for (int32* V : { &G.X, &G.Y, &G.W, &G.H }) *V = Short(); G.Scale = Real(); G.Ascent = Real(); G.Advance = Real(); } MCFonts::GiveOwn(F, MoveTemp(All)); }
	Game.T = Make(TEXT("mcguiatlas"), Game.Px, W, H); Now = Game; if (!Game.T) return false; Loaded = 1; Repack(); MCFonts::Rebuild(); UE_LOG(LogMCUnreal, Log, TEXT("GUI: %d sprites"), Now.All.Num()); return true;
}

// ------------------------------------------------------------ files
void Look(const FString& Path, bool& bSmooth, bool& bClamp)
{
	const FString Name = FPaths::GetBaseFilename(Path); bSmooth = bClamp = Name == TEXT("mojangstudios") || (Name.StartsWith(TEXT("panorama_")) && Name != TEXT("panorama_overlay")); if (bSmooth) return;
	FString Ns = TEXT("minecraft"), Rest = Path; Path.Split(TEXT(":"), &Ns, &Rest); const FString Key = TEXT("assets/") + Ns + TEXT("/") + Rest; const FString* Meta = GMCServerPackMeta.Find(Key);
	if (!Meta && !GMCServerPackTextures.Contains(Key)) { static const TSet<FString> Soft = { TEXT("credits_vignette"), TEXT("nausea"), TEXT("pumpkinblur"), TEXT("vignette") }; bSmooth = Soft.Contains(Name) || Name.StartsWith(TEXT("enchanted_glint_")); bClamp = Name == TEXT("shadow"); return; }
	if (const FJson T = In(Parse(Meta), TEXT("texture"))) { T->TryGetBoolField(TEXT("blur"), bSmooth); T->TryGetBoolField(TEXT("clamp"), bClamp); }
}
FMCPicture& File(const FString& Path)
{
	const FString Name = FPaths::GetBaseFilename(Path); if (const TUniquePtr<FMCPicture>* G = Given.Find(Name)) return **G;
	if (Path.StartsWith(TEXT("pack:"))) { FMCPicture& Icon = Cached(Path, [&Path](FMCPicture& P) { TArray<uint8> Png; return MCPack_Icon(Path.Mid(5), Png) && MCDecodePngToBGRA(Png, P.W, P.H, P.Px); }); return Icon.T ? Icon : File(TEXT("textures/misc/unknown_pack.png")); }
	return Cached(Path, [&](FMCPicture& P)
	{
		FMCGPackTexture Game_; if (!Take(P, MCGMCPackTextureFind(Path)) && !Take(P, Below(TEXT("Textures/gui")) / Name + TEXT(".png")) && !(MCPackVanilla_Picture(TEXT("assets/minecraft/") + Path, Game_) && Take(P, &Game_))) return false; bool bSmooth, bClamp; Look(Path, bSmooth, bClamp);
		if (!Name.EndsWith(TEXT("vignette"))) { P.T = Make(Name, P.Px, P.W, P.H, false, bSmooth); return true; } TArray<uint8> Dark = P.Px; for (int32 I = 0; I < Dark.Num(); I += 4) { Dark[I + 3] = Dark[I + 2]; Dark[I] = Dark[I + 1] = Dark[I + 2] = 0; } P.T = Make(Name, Dark, P.W, P.H, false, bSmooth); return true; // it darkens as much as it is red
	});
}
FMCPicture& Skin(const FString& Id)
{
	FString Of = Id.Mid(Id.Find(TEXT(":")) + 1); if (!Of.Contains(TEXT("/"))) { FGuid Who; FGuid::Parse(Of, Who); Of = MCSkin_OfPlayer(Who).Body; } return Cached(TEXT("skin:") + Of, [&Of](FMCPicture& P)
	{
		if (MCSkin_Picture(Of, P.W, P.H, P.Px)) return true; FString Pack = Of; if (Pack.RemoveFromStart(TEXT("pk/"))) { if (const int32 I = Pack.Find(TEXT("/")); I >= 0) Pack[I] = ':'; if (MCPackItem_Picture(Pack, P.W, P.H, P.Px)) return true; } return Take(P, MCGMCPackTextureFind(TEXT("textures/entity/") + Of.Mid(4) + TEXT(".png"))) || Take(P, Below(TEXT("Textures")) / Of + TEXT(".png"));
	});
}
FMCPicture& Loose(const FString& Id)
{
	if (Id.StartsWith(TEXT("textures/"))) return File(Id); return Cached(TEXT("loose:") + Id, [&Id](FMCPicture& P) { FString Name = Id; const bool bStrip = Name.RemoveFromStart(TEXT("strip:")); return Take(P, MCGMCPackTextureFind(TEXT("textures/") + Name + TEXT(".png"))) || (!bStrip && MCItemModels::SpritePicture(Name, P.W, P.H, P.Px)) || Take(P, Below(TEXT("Textures")) / Name + TEXT(".png")); });
}
FMCPicture& InText(const FString& Atlas, const FString& Sprite)
{
	FString At = Atlas; At.RemoveFromStart(TEXT("minecraft:")); return Cached(TEXT("text:") + At + TEXT("|") + Sprite, [&](FMCPicture& P)
	{
		static const TPair<const TCHAR*, const TCHAR*> Holds[] = { { TEXT("blocks"), TEXT("block/ entity/conduit/ entity/bell/bell_body entity/enchantment/enchanting_table_book") }, { TEXT("items"), TEXT("item/ trims/items/") }, { TEXT("banner_patterns"), TEXT("entity/banner/") }, { TEXT("chests"), TEXT("entity/chest/") }, { TEXT("decorated_pot"), TEXT("entity/decorated_pot/") }, { TEXT("shield_patterns"), TEXT("entity/shield/") }, { TEXT("shulker_boxes"), TEXT("entity/shulker/") },
			{ TEXT("gui"), TEXT("") }, { TEXT("celestials"), TEXT("") }, { TEXT("map_decorations"), TEXT("") }, { TEXT("paintings"), TEXT("") }, { TEXT("particles"), TEXT("") } }; // which pictures an atlas has
		FString Ns = TEXT("minecraft"), Name = Sprite; Sprite.Split(TEXT(":"), &Ns, &Name); bool bHeld = false; for (const auto& H : Holds) if (At == H.Key) { TArray<FString> Starts; FString(H.Value).ParseIntoArray(Starts, TEXT(" ")); bHeld = !Starts.Num() || Starts.ContainsByPredicate([&Name](const FString& S) { return Name.StartsWith(S); }); }
		if (const int32 Tile = bHeld && At == TEXT("blocks") ? MCAtlas().Find(Ns == TEXT("minecraft") ? Name : Ns + TEXT(":") + Name) : INDEX_NONE; Tile >= 0)
		{
			const auto& R = MCAtlas().Rects[Tile]; const auto& A = MCAtlas().Anims[Tile]; P.W = R.W; P.H = R.H; P.Px.SetNumUninitialized(P.W * P.H * 4); for (int32 Y = 0; Y < P.H; ++Y) FMemory::Memcpy(&P.Px[Y * P.W * 4], &MCAtlasPixels()[(((int64)R.Y + Y) * MCAtlas().W + R.X) * 4], P.W * 4);
			P.Film.W = P.W; P.Film.H = P.H; P.Film.Whole(); if (A.FrameCount > 1) { P.Film.OneW = A.FrameW; P.Film.OneH = A.FrameH; for (int32 I = 0; I < A.FrameCount; ++I) { const auto& F = MCAtlas().Frames[A.FramesStart + I]; const int32 Long = FMath::Max<int32>(1, F.TimeOverride ? F.TimeOverride : A.FrameTime); P.Film.Film.Emplace(F.StripIndex, Long); P.Film.Ticks += Long; } } return true;
		}
		const FString Path = MCPackAtlas_Key(At, Sprite); const FMCGPackTexture* Pack = GMCServerPackTextures.Find(Path); FMCGPackTexture Mine; if (!Take(P, Pack)) { if (!bHeld || !MCPackVanilla_Picture(Path, Mine)) MCPack_MissingPicture(Mine); if (!Take(P, &Mine)) return false; }
		P.Film.W = P.W; P.Film.H = P.H; P.Film.Whole(); if (const FString* Meta = GMCServerPackMeta.Find(Path)) P.Film.Read(Meta); else if (!Pack) { if (const FMCSprite* S = At == TEXT("gui") ? Own(Name) : nullptr) { P.Film.OneW = S->OneW; P.Film.OneH = S->OneH; P.Film.Film = S->Film; P.Film.Ticks = S->Ticks; } if (At == TEXT("particles") && P.H > P.W) P.Film.OneH = P.W; } return true;
	});
}
const FMCPicture& Linear(const FString& Id)
{
	if (const TUniquePtr<FMCPicture>* Had = Linears.Find(Id)) return **Had; TUniquePtr<FMCPicture> P = MakeUnique<FMCPicture>(); const FMCSprite* S = Find(Id);
	if (S) { P->W = S->W; P->H = S->H; P->Px.SetNumUninitialized(S->W * S->H * 4); for (int32 Y = 0; Y < S->H; ++Y) FMemory::Memcpy(&P->Px[Y * S->W * 4], Now.At(S->X, S->Y + Y), S->W * 4); } else { const FMCPicture& F = File(Id); P->W = F.W; P->H = F.H; P->Px = F.Px; } if (P->W) P->T = Make(TEXT("linear"), P->Px, P->W, P->H, true, !S); return *Linears.Add(Id, MoveTemp(P));
}
void Set(const FString& Name, int32 W, int32 H, const TArray<FColor>& Px)
{
	if (W <= 0 || Px.Num() < W * H) return; TUniquePtr<FMCPicture>& P = Given.FindOrAdd(FPaths::GetBaseFilename(Name)); const uint8* From = (const uint8*)Px.GetData(); if (P && P->T && P->W == W && P->H == H) return Send(P->T, 0, 0, W, H, From);
	P = MakeUnique<FMCPicture>(); P->W = W; P->H = H; P->Px = TArray<uint8>(From, W * H * 4); P->T = Make(Name, P->Px, W, H);
}
void ForgetFiles(const TCHAR* Start) { for (auto It = Files.CreateIterator(); It; ++It) if (!*Start || It.Key().StartsWith(Start)) It.RemoveCurrent(); if (!*Start) Linears.Empty(); }
}
