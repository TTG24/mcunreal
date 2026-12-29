#include "Gui/MCFonts.h"
#include "MCMem.h"
#include "MCUnreal.h"
#include "Dom/JsonObject.h"
#include "Engine/Texture2D.h"
#include "Entity/MCModelDraw.h"
#include "Gui/MCGuiDraw.h"
#include "Gui/MCGuiSheet.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Net/MCPackAtlas.h"
#include "Net/MCServerPacks.h"
#include "Net/MCZipFile.h"
#include "Player/MCOptions.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "ft2build.h"
#include FT_FREETYPE_H

namespace
{
using FJson = TSharedPtr<FJsonObject>; using FValues = TArray<TSharedPtr<FJsonValue>>;
bool On(const TCHAR* Option) { return GMCOptions.Get(Option) != 0; }
TArray<uint32> Codes(const FString& S) { TArray<uint32> Out; MCFonts::Each(S, [&](int32 At, int32 Len, uint32 C) { if (C != MCFonts::Picture) Out.Add(C); else for (int32 I = 0; I < Len; ++I) Out.Add((uint16)S[At + I]); return true; }); return Out; }
bool Split(const FString& Id, FString& Ns, FString& Path) { Ns = TEXT("minecraft"); Path = Id.ToLower(); if (const int32 I = Path.Find(TEXT(":")); I >= 0) { if (I) Ns = Path.Left(I); Path.MidInline(I + 1); } return !Path.IsEmpty(); }

// ---- where drawn letters are kept
constexpr int32 PageSize = 1024;
struct FPage { UTexture2D* T = nullptr; TArray<uint8> Px; int32 X = 0, Y = 0, High = 0; bool bFull = false, bWorld = false; }; TArray<FPage> Pages; // Full: a picture of a pack, no room for others; World: the world has a copy
FString WorldName(int32 Page) { return FString::Printf(TEXT("unifont%d"), Page); }
bool Print(FMCGlyph& G, TFunctionRef<uint8(int32 X, int32 Y)> Ink) // G has its size; finds room for it on a page
{
	if (G.W <= 0 || G.H <= 0 || G.W > PageSize || G.H > PageSize) return false; auto Room = [&G](FPage& P) { if (P.bFull) return false; if (P.X + G.W > PageSize) { P.X = 0; P.Y += P.High; P.High = 0; } return P.Y + G.H <= PageSize; };
	int32 I = 0; while (I < Pages.Num() && !Room(Pages[I])) ++I; if (I == Pages.Num()) { FPage New; New.Px.SetNumZeroed(PageSize * PageSize * 4); New.T = MCGuiSheet::Make(WorldName(I), New.Px, PageSize, PageSize); if (!New.T) return false; Pages.Add(MoveTemp(New)); }
	FPage& P = Pages[I]; G.Sheet = I; G.X = P.X; G.Y = P.Y; P.X += G.W; P.High = FMath::Max(P.High, G.H); TArray<uint8> Mine; Mine.SetNumUninitialized(G.W * G.H * 4);
	for (int32 Y = 0; Y < G.H; ++Y) { for (int32 X = 0; X < G.W; ++X) { uint8* D = &Mine[(Y * G.W + X) * 4]; D[0] = D[1] = D[2] = 255; D[3] = Ink(X, Y); } FMemory::Memcpy(&P.Px[((G.Y + Y) * PageSize + G.X) * 4], &Mine[Y * G.W * 4], G.W * 4); }
	MCGuiSheet::Send(P.T, G.X, G.Y, G.W, G.H, Mine.GetData()); if (P.bWorld) MCWorldTexture_Patch(WorldName(I), G.X, G.Y, G.W, G.H, Mine.GetData()); return true;
}

// ---- where letters come from
struct FSource { virtual ~FSource() = default; virtual bool Has(uint32 C) const = 0; virtual bool Make(uint32 C, FMCGlyph& Out) = 0; virtual void All(TFunctionRef<void(uint32 C)> Do) const = 0; };
struct FBlanks final : FSource // letters that are only room
{
	TMap<uint32, float> Wide; virtual bool Has(uint32 C) const override { return Wide.Contains(C); } virtual bool Make(uint32 C, FMCGlyph& Out) override { Out.Advance = Wide[C]; return true; } virtual void All(TFunctionRef<void(uint32)> Do) const override { for (const auto& W : Wide) Do(W.Key); }
};
float WideOf(int32 Pixels, float Scale) { return FMath::TruncToInt(0.5f + Pixels * Scale) + 1.0f; } // of drawn pixels, with the gap behind
TMap<uint32, FMCGlyph> OwnLetters[3];
struct FOwn final : FSource // on the sheet of the menus; a pack may have changed the pictures they are cut from
{
	const TMap<uint32, FMCGlyph>& Letters; explicit FOwn(int32 Which) : Letters(OwnLetters[Which]) {}
	virtual bool Has(uint32 C) const override { return C != 0x20 && C != 0x200C && Letters.Contains(C); } virtual void All(TFunctionRef<void(uint32)> Do) const override { for (const auto& L : Letters) if (Has(L.Key)) Do(L.Key); }
	virtual bool Make(uint32 C, FMCGlyph& Out) override
	{
		Out = Letters[C]; for (const TCHAR* Name : { TEXT("ascii"), TEXT("accented"), TEXT("nonlatin_european"), TEXT("ascii_sga"), TEXT("asciillager") })
		{
			const FString Id = FString::Printf(TEXT("textures/font/%s.png"), Name); const FMCSprite *Was = MCGuiSheet::Own(Id), *Is = MCGuiSheet::Find(Id); if (!Was || !Is || Out.X < Was->X || Out.Y < Was->Y || Out.X >= Was->X + Was->W || Out.Y >= Was->Y + Was->H) continue; if (Is->X == Was->X && Is->Y == Was->Y) break;
			const int32 Column = (Out.X - Was->X) / Out.W, Row = (Out.Y - Was->Y) / Out.H; const float High = Out.H * Out.Scale; Out.W = Is->W / (Was->W / Out.W); Out.H = Is->H / (Was->H / Out.H); if (Out.W <= 0 || Out.H <= 0) return false; Out.X = Is->X + Column * Out.W; Out.Y = Is->Y + Row * Out.H; Out.Scale = High / Out.H;
			int32 Wide = Out.W; auto Empty = [&Out](int32 X) { for (int32 Y = 0; Y < Out.H; ++Y) if (MCGuiSheet::Alpha(Out.X + X, Out.Y + Y)) return false; return true; }; while (Wide > 0 && Empty(Wide - 1)) --Wide; Out.Advance = WideOf(Wide, Out.Scale); break;
		}
		return true;
	}
};
struct FGrid final : FSource // a picture of a pack with rows of letters
{
	FString File; int32 High = 8, Ascent = 0; TArray<TArray<uint32>> Rows; TMap<uint32, FIntPoint> Where; FMCGPackTexture Pic; int32 Page = -1; // Where: column, row
	bool Open()
	{
		FString Ns, Path; Split(File, Ns, Path); const FString Key = TEXT("assets/") + Ns + TEXT("/textures/") + Path; if (const FMCGPackTexture* P = GMCServerPackTextures.Find(Key)) Pic = *P; else if (!MCPackVanilla_Picture(Key, Pic)) return false; if (Pic.W < Rows[0].Num() || Pic.H < Rows.Num()) return false;
		for (int32 Y = 0; Y < Rows.Num(); ++Y) for (int32 X = 0; X < Rows[Y].Num(); ++X) if (Rows[Y][X] && !Where.Contains(Rows[Y][X])) Where.Add(Rows[Y][X], FIntPoint(X, Y)); return true;
	}
	virtual bool Has(uint32 C) const override { return Where.Contains(C); } virtual void All(TFunctionRef<void(uint32)> Do) const override { for (const auto& W : Where) Do(W.Key); }
	virtual bool Make(uint32 C, FMCGlyph& Out) override
	{
		if (Page < 0) { FPage P; P.bFull = true; P.T = MCGuiSheet::Make(TEXT("packfont"), Pic.BGRA, Pic.W, Pic.H); if (!P.T) return false; Page = Pages.Add(MoveTemp(P)); } const FIntPoint At = Where[C]; Out.W = Pic.W / Rows[0].Num(); Out.H = Pic.H / Rows.Num(); Out.X = At.X * Out.W; Out.Y = At.Y * Out.H; Out.Scale = (float)High / Out.H; Out.Ascent = Ascent; Out.Sheet = Page;
		int32 Wide = Out.W; auto Empty = [&](int32 X) { for (int32 Y = 0; Y < Out.H; ++Y) if (Pic.BGRA[(((int64)Out.Y + Y) * Pic.W + Out.X + X) * 4 + 3]) return false; return true; }; while (Wide > 0 && Empty(Wide - 1)) --Wide; Out.Advance = WideOf(Wide, Out.Scale); return true;
	}
};
struct FBits { uint32 Row[16] = {}; int32 Left = 0, Wide = 0; }; using FBitFont = TMap<uint32, FBits>; // 16 rows of up to 32 dots, the first one in the highest bit; what is seen starts at Left
struct FDots final : FSource
{
	TSharedPtr<const FBitFont> Letters, Before; // Before: letters that come before the others
	const FBits* Of(uint32 C) const { const FBits* B = Before ? Before->Find(C) : nullptr; if (!B) B = Letters->Find(C); return B && B->Wide > 0 ? B : nullptr; } virtual bool Has(uint32 C) const override { return Of(C) != nullptr; } virtual void All(TFunctionRef<void(uint32)> Do) const override { for (const auto& L : *Letters) if (Has(L.Key)) Do(L.Key); }
	virtual bool Make(uint32 C, FMCGlyph& Out) override { const FBits& B = *Of(C); Out.W = B.Wide; Out.H = 16; Out.Scale = Out.Bold = Out.Shadow = 0.5f; Out.Ascent = 7; Out.Advance = B.Wide / 2 + 1; return Print(Out, [&B](int32 X, int32 Y) { const int32 Bit = 31 - B.Left - X; return (uint8)(Bit >= 0 && Bit < 32 && B.Row[Y] >> Bit & 1 ? 255 : 0); }); }
};
struct FCurves final : FSource // TrueType
{
	FString File; float Size = 11, Finer = 1, ShiftX = 0, ShiftY = 0; TSet<uint32> Skip; TArray<uint8> Bytes; FT_Face Face = nullptr; virtual ~FCurves() override { if (Face) FT_Done_Face(Face); }
	static FT_Library Engine() { static FT_Library L = nullptr; if (!L && FT_Init_FreeType(&L)) L = nullptr; return L; }
	bool Open()
	{
		if (!MCPackRes_Get(File, Bytes) || !Engine() || FT_New_Memory_Face(Engine(), Bytes.GetData(), (FT_Long)Bytes.Num(), 0, &Face) || FT_Select_Charmap(Face, FT_ENCODING_UNICODE)) return false; auto Whole = [](float V) { return FMath::FloorToInt32(V + 0.5f); };
		const FT_UInt Px = (FT_UInt)Whole(Size * Finer); FT_Set_Pixel_Sizes(Face, Px, Px); FT_Vector By; By.x = Whole(ShiftX * Finer * 64); By.y = Whole(-ShiftY * Finer * 64); FT_Set_Transform(Face, nullptr, &By); return true;
	}
	virtual bool Has(uint32 C) const override { return !Skip.Contains(C) && FT_Get_Char_Index(Face, C); } virtual void All(TFunctionRef<void(uint32)> Do) const override { FT_UInt I = 0; for (FT_ULong C = FT_Get_First_Char(Face, &I); I; C = FT_Get_Next_Char(Face, C, &I)) if (!Skip.Contains((uint32)C)) Do((uint32)C); }
	virtual bool Make(uint32 C, FMCGlyph& Out) override
	{
		if (FT_Load_Char(Face, C, FT_LOAD_RENDER | FT_LOAD_NO_BITMAP)) return false; const FT_GlyphSlot S = Face->glyph; const FT_Bitmap& B = S->bitmap; Out.Advance = S->advance.x / 64.0f / Finer; if (!B.width || !B.rows || B.pixel_mode != FT_PIXEL_MODE_GRAY) return true;
		Out.W = (int32)B.width; Out.H = (int32)B.rows; Out.Scale = 1 / Finer; Out.Ascent = S->bitmap_top / Finer; Out.Left = S->bitmap_left / Finer; if (!Print(Out, [&B](int32 X, int32 Y) { return B.buffer[Y * B.pitch + X]; })) Out.W = 0; return true;
	}
};

// ---- the files with dots
TSharedPtr<const FBitFont> BigFont[2]; // the font for all languages; its Japanese shapes
const TSharedPtr<const FBitFont>& Big(bool bJapanese)
{
	if (BigFont[0]) return BigFont[bJapanese]; TSharedRef<FBitFont> Set[2] = { MakeShared<FBitFont>(), MakeShared<FBitFont>() }; BigFont[0] = Set[0]; BigFont[1] = Set[1]; TArray<uint8> B;
	if (!FFileHelper::LoadFileToArray(B, *(FPaths::ProjectContentDir() / TEXT("MCUnreal/Data/unifont.bin"))) || B.Num() < 8 || FMemory::Memcmp(B.GetData(), "UNIF", 4)) { UE_LOG(LogMCUnreal, Warning, TEXT("GUI: cannot load unifont.bin (run Tools/build_unifont.py)")); return BigFont[bJapanese]; }
	int32 At = 8; while (At + 5 <= B.Num()) { uint32 C; FMemory::Memcpy(&C, &B[At], 4); const uint8 Which = B[At + 4]; At += 5; for (int32 I = 0; I < 2; ++I) if (Which >> I & 1) { if (At + 67 > B.Num()) return BigFont[bJapanese]; FBits& L = Set[I]->Add(C); L.Left = B[At]; L.Wide = B[At + 2]; FMemory::Memcpy(L.Row, &B[At + 3], 64); At += 67; } } return BigFont[bJapanese];
}
bool ReadDots(const TArray<uint8>& File, FBitFont& Out) // lines of "code:dots" in hexadecimal numbers
{
	auto Hex = [&File](int32 From, int32 To, TFunctionRef<void(int32 I, uint32 Digit)> Do) { for (int32 I = From; I < To; ++I) { const uint8 C = File[I]; if (C >= '0' && C <= '9') Do(I - From, C - '0'); else if (C >= 'A' && C <= 'F') Do(I - From, C - 'A' + 10); else return false; } return true; };
	for (int32 At = 0; At < File.Num(); )
	{
		int32 End = At; while (End < File.Num() && File[End] != '\n') ++End; int32 Colon = At; while (Colon < End && File[Colon] != ':') ++Colon; const int32 Long = Colon - At, Digits = End - Colon - 1, PerRow = Digits / 16; if (Colon == End || Long < 4 || Long > 6 || (PerRow != 2 && PerRow != 4 && PerRow != 6 && PerRow != 8) || Digits % 16) return false;
		uint32 C = 0, Any = 0; FBits L; if (!Hex(At, Colon, [&C](int32, uint32 D) { C = C << 4 | D; }) || !Hex(Colon + 1, End, [&](int32 I, uint32 D) { L.Row[I / PerRow] |= D << (28 - I % PerRow * 4); })) return false;
		for (const uint32 R : L.Row) Any |= R; L.Left = Any ? FMath::CountLeadingZeros(Any) : 0; L.Wide = Any ? 32 - FMath::CountTrailingZeros(Any) - L.Left : PerRow * 4 + 1; Out.Add(C, L); At = End + 1;
	}
	return true;
}

// ---- font files: a list of sources, or of other fonts. Later packs come first
struct FUse { TSharedPtr<FSource> Of; FString Font; int32 Even = -1, Japanese = -1; }; // Even, Japanese: only while that option is so; -1: always
TMap<FString, TArray<FUse>> Known; // "ns/name"
struct FReader // one entry of "providers"
{
	const FJson& J; bool bOk = true; FString Str(const TCHAR* K) { FString S; if (!J->TryGetStringField(K, S)) bOk = false; return S; } template<typename T> T Num(const TCHAR* K, T Def) { double V = Def; const TSharedPtr<FJsonValue> F = J->TryGetField(K); if (F && !(F->Type == EJson::Number && F->TryGetNumber(V))) bOk = false; return (T)V; }
	const FValues& List(const TCHAR* K, bool bNeeded) { static const FValues None; const FValues* L = nullptr; if (!J->TryGetArrayField(K, L)) { bOk &= !bNeeded; return None; } return *L; } uint32 One(const FString& S) { const TArray<uint32> C = Codes(S); bOk &= C.Num() == 1; return C.Num() ? C[0] : 0; }

	TSharedPtr<FSource> Blanks() { TSharedRef<FBlanks> B = MakeShared<FBlanks>(); const FJson* All = nullptr; if (!J->TryGetObjectField(TEXT("advances"), All)) { bOk = false; return B; } for (const auto& E : (*All)->Values) { double V = 0; bOk &= E.Value->TryGetNumber(V); B->Wide.Add(One(FString(E.Key)), (float)V); } return B; }
	TSharedPtr<FSource> Grid()
	{
		TSharedRef<FGrid> G = MakeShared<FGrid>(); G->File = Str(TEXT("file")); G->High = Num(TEXT("height"), 8); bOk &= J->HasField(TEXT("ascent")); G->Ascent = Num(TEXT("ascent"), 0); for (const auto& V : List(TEXT("chars"), true)) { G->Rows.Add(Codes(V->AsString())); bOk &= G->Rows.Last().Num() == G->Rows[0].Num(); }
		bOk = bOk && G->Rows.Num() && G->Rows[0].Num() && G->Ascent <= G->High; if (bOk) G->Open(); return G; // without its picture the font only lacks these letters
	}
	TSharedPtr<FSource> Curves()
	{
		TSharedRef<FCurves> F = MakeShared<FCurves>(); FString Ns, Path; bOk &= Split(Str(TEXT("file")), Ns, Path); F->File = Ns + TEXT(":font/") + Path; F->Size = Num(TEXT("size"), 11.0f); F->Finer = Num(TEXT("oversample"), 1.0f); if (const FValues& By = List(TEXT("shift"), false); By.Num()) { if (By.Num() != 2) bOk = false; else { F->ShiftX = (float)By[0]->AsNumber(); F->ShiftY = (float)By[1]->AsNumber(); bOk &= FMath::Abs(F->ShiftX) <= 512 && FMath::Abs(F->ShiftY) <= 512; } }
		if (const TSharedPtr<FJsonValue> S = J->TryGetField(TEXT("skip"))) { if (S->Type == EJson::Array) { for (const auto& V : S->AsArray()) F->Skip.Append(Codes(V->AsString())); } else F->Skip.Append(Codes(S->AsString())); } bOk = bOk && F->Open(); return F;
	}
	TSharedPtr<FSource> Dots()
	{
		TSharedRef<FDots> D = MakeShared<FDots>(); TSharedRef<FBitFont> All = MakeShared<FBitFont>(); D->Letters = All; TArray<uint8> File; bOk = bOk && MCPackRes_Get(Str(TEXT("hex_file")), File); if (!bOk) return D; const FMCZipIn Zip(File); for (const FMCZipIn::FPart& P : Zip.Parts) if (TArray<uint8> Text; P.Name.EndsWith(TEXT(".hex")) && Zip.Take(P, Text)) bOk = bOk && ReadDots(Text, *All);
		for (const auto& V : List(TEXT("size_overrides"), false)) { const FJson* E = nullptr; const FJson* Size = nullptr; if (!V->TryGetObject(E)) { bOk = false; break; } FReader R{ *E }; const uint32 From = R.One(R.Str(TEXT("from"))), To = R.One(R.Str(TEXT("to"))); if (!R.bOk || From >= To || !(*E)->TryGetObjectField(TEXT("dimensions"), Size)) { bOk = false; break; } FReader S{ *Size }; const int32 Left = S.Num(TEXT("left"), 0), Right = S.Num(TEXT("right"), 0); bOk &= S.bOk; for (uint32 C = From; C <= To; ++C) if (FBits* B = All->Find(C)) { B->Left = Left; B->Wide = Right - Left + 1; } }
		return D;
	}
	bool Read(FUse& Out)
	{
		if (const FJson* Only = nullptr; J->TryGetObjectField(TEXT("filter"), Only)) { bool b; if ((*Only)->TryGetBoolField(TEXT("uniform"), b)) Out.Even = b; if ((*Only)->TryGetBoolField(TEXT("jp"), b)) Out.Japanese = b; } const FString Type = Str(TEXT("type"));
		if (Type == TEXT("reference")) { FString Ns, Path; bOk &= Split(Str(TEXT("id")), Ns, Path); Out.Font = Ns + TEXT("/") + Path; } else if (Type == TEXT("space")) Out.Of = Blanks(); else if (Type == TEXT("bitmap")) Out.Of = Grid(); else if (Type == TEXT("ttf")) Out.Of = Curves(); else if (Type == TEXT("unihex")) Out.Of = Dots(); else bOk = false; return bOk;
	}
};
bool ReadFont(const TArray<uint8>& File, TArray<FUse>& Out)
{
	FJson Root; const FString Text = FString::ConstructFromPtrSize((const UTF8CHAR*)File.GetData(), File.Num()); const FValues* All = nullptr; if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Root) || !Root || !Root->TryGetArrayField(TEXT("providers"), All)) return false;
	for (const auto& V : *All) { const FJson* J = nullptr; if (!V->TryGetObject(J)) return false; FReader R{ *J }; if (!R.Read(Out.AddDefaulted_GetRef())) return false; } return true;
}
void KnowOwn(const FMCPackStack& Packs)
{
	auto Ref = [](const TCHAR* Font, int32 Even = -1) { FUse U; U.Font = FString(TEXT("minecraft/")) + Font; U.Even = Even; return U; }; auto Of = [](TSharedPtr<FSource> S) { FUse U; U.Of = S; return U; }; auto Own = [&Packs](const TCHAR* Name, TArray<FUse> List) { if (!MCPackRes_Hidden(Packs, FString::Printf(TEXT("assets/minecraft/font/%s.json"), Name))) Known.Add(FString(TEXT("minecraft/")) + Name, MoveTemp(List)); };
	const FUse Space = Ref(TEXT("include/space")), Rest = Ref(TEXT("include/unifont")); TSharedRef<FBlanks> Blank = MakeShared<FBlanks>(); Blank->Wide = { { 0x20u, 4.0f }, { 0x200Cu, 0.0f } }; TSharedRef<FDots> Dots = MakeShared<FDots>(); Dots->Letters = Big(false); if (On(TEXT("japaneseGlyphVariants"))) Dots->Before = Big(true);
	Own(TEXT("default"), { Space, Ref(TEXT("include/default"), 0), Rest }); Own(TEXT("uniform"), { Space, Rest }); Own(TEXT("alt"), { Space, Of(MakeShared<FOwn>(1)) }); Own(TEXT("illageralt"), { Space, Of(MakeShared<FOwn>(2)) }); Own(TEXT("include/space"), { Of(Blank) }); Own(TEXT("include/default"), { Of(MakeShared<FOwn>(0)) }); Own(TEXT("include/unifont"), { Of(Dots) });
}

// ---- the fonts as they are used
struct FFont { TArray<TSharedPtr<FSource>> From; TMap<uint32, TUniquePtr<FMCGlyph>> Made; TMap<int32, TArray<uint32>> Alike; bool bSorted = false; }; TArray<FFont> Fonts; TMap<FString, int32> Numbers; FFont Everywhere; bool bWasEven = false, bWasJapanese = false;
bool Gather(const FString& Name, int32 Even, int32 Japanese, TArray<FString>& Path, TArray<TSharedPtr<FSource>>& Out) // false: it names a font that is not there, or itself
{
	const TArray<FUse>* Uses = Known.Find(Name); if (!Uses || Path.Contains(Name)) return false; Path.Add(Name); auto Fits = [](int32 Only, bool bIs) { return Only < 0 || (Only != 0) == bIs; };
	for (const FUse& U : *Uses) { const int32 E = Even >= 0 ? Even : U.Even, J = Japanese >= 0 ? Japanese : U.Japanese; if (!U.Font.IsEmpty()) { if (!Gather(U.Font, E, J, Path, Out)) return false; } else if (Fits(E, bWasEven) && Fits(J, bWasJapanese)) Out.Add(U.Of); } Path.Pop(); return true;
}
const FMCGlyph* Get(FFont& F, uint32 C)
{
	if (const TUniquePtr<FMCGlyph>* Had = F.Made.Find(C)) return Had->Get(); TUniquePtr<FMCGlyph> G; for (const TSharedPtr<FSource>& S : F.From) if (S->Has(C)) { G = MakeUnique<FMCGlyph>(); if (!S->Make(C, *G)) G.Reset(); break; } return F.Made.Add(C, MoveTemp(G)).Get();
}
}

namespace MCFonts
{
void GiveOwn(int32 Which, TMap<uint32, FMCGlyph>&& Letters) { if (Which < 3) OwnLetters[Which] = MoveTemp(Letters); }
bool Stale() { return On(TEXT("forceUnicodeFont")) != bWasEven || On(TEXT("japaneseGlyphVariants")) != bWasJapanese; }
UTexture2D* Sheet(int32 I) { return Pages[I].T; }
void Rebuild()
{
	MC_MEM("Gui"); for (FPage& P : Pages) MCGuiSheet::Drop(P.T); Pages.Reset(); Fonts.Reset(); Numbers.Reset(); Known.Reset(); Everywhere = FFont(); bWasEven = On(TEXT("forceUnicodeFont")); bWasJapanese = On(TEXT("japaneseGlyphVariants")); const FMCPackStack& Packs = MCPacks_Open(); KnowOwn(Packs); TSet<FString> Broken;
	for (const auto& Pack : Packs) for (const auto& F : Pack->Files)
	{
		FString Ns, Path; if (!F.Key.EndsWith(TEXT(".json")) || !F.Key.Mid(7).Split(TEXT("/"), &Ns, &Path) || !Path.RemoveFromStart(TEXT("font/"))) continue; const FString Name = Ns + TEXT("/") + Path.LeftChop(5); TArray<FUse> Uses;
		if (ReadFont(F.Value, Uses)) Known.FindOrAdd(Name).Insert(MoveTemp(Uses), 0); else UE_LOG(LogMCUnreal, Warning, TEXT("GUI: the font %s of the pack %s cannot be read"), *Name, *Pack->Name);
	}
	TArray<FString> Names = { TEXT("minecraft/default"), TEXT("minecraft/alt"), TEXT("minecraft/illageralt") }, More; Known.GetKeys(More); More.Sort(); for (const FString& N : More) if (Names.Num() < 254) Names.AddUnique(N); // the first three have fixed numbers
	Fonts.SetNum(Names.Num()); for (int32 I = 0; I < Names.Num(); ++I) { TArray<FString> Path; if (Known.Contains(Names[I])) Numbers.Add(Names[I], I); if (!Gather(Names[I], -1, -1, Path, Fonts[I].From)) Fonts[I].From.Reset(); }
	TSharedRef<FDots> Dots = MakeShared<FDots>(); Dots->Letters = Big(false); if (bWasJapanese) Dots->Before = Big(true); Everywhere.From.Add(Dots);
}
int32 Find(const FString& Name) { MC_MEM("Gui"); MCGuiSheet::Load(); FString Ns, Path; Split(Name, Ns, Path); const int32* I = Numbers.Find(Ns + TEXT("/") + Path); return I ? *I : 255; }
const FMCGlyph* Letter(uint8 Font, uint32 C) { return Fonts.IsValidIndex(Font) ? Get(Fonts[Font], C) : nullptr; }
const FMCGlyph* AnyLike(uint8 Font, uint32 C)
{
	const FMCGlyph* Like = Letter(Font, C); if (!Fonts.IsValidIndex(Font)) return Like; FFont& F = Fonts[Font]; auto Width = [](float Advance) { return FMath::CeilToInt32(Advance); };
	if (!F.bSorted) // the letters of the small fonts, and as many of the big ones as are needed for a mess
	{
		F.bSorted = true; TSet<uint32> Seen; for (const TSharedPtr<FSource>& S : F.From) { int32 Left = 2048; S->All([&](uint32 O) { bool bHad; Seen.Add(O, &bHad); if (bHad || --Left < 0) return; if (const FMCGlyph* G = Get(F, O)) F.Alike.FindOrAdd(Width(G->Advance)).Add(O); }); }
	}
	const TArray<uint32>* Same = F.Alike.Find(Width(Like ? Like->Advance : MissingWide)); return Same ? Get(F, (*Same)[FMath::RandHelper(Same->Num())]) : nullptr;
}
const FMCGlyph* World(uint32 C, FString& Texture)
{
	MCGuiSheet::Load(); const FMCGlyph* G = Get(Everywhere, C); if (!G || G->Sheet < 0) return nullptr; FPage& P = Pages[G->Sheet]; Texture = WorldName(G->Sheet); if (!P.bWorld) { P.bWorld = true; MCWorldTexture_Set(Texture, PageSize, PageSize, TArray<FColor>((const FColor*)P.Px.GetData(), PageSize * PageSize)); } return G;
}
void Each(const FString& S, TFunctionRef<bool(int32, int32, uint32)> Do)
{
	const int32 N = S.Len(); for (int32 At = 0, Len; At < N; At += Len)
	{
		uint32 C = (uint16)S[At]; Len = 1; if (C == Picture) { while (At + Len < N && (uint16)S[At + Len] != Picture) ++Len; } else if ((C & 0xFC00) == 0xD800 && At + 1 < N && ((uint16)S[At + 1] & 0xFC00) == 0xDC00) { C = 0x10000 + ((C & 0x3FF) << 10) + ((uint16)S[At + 1] & 0x3FF); Len = 2; } if (!Do(At, Len, C)) return;
	}
}
}

// ------------------------------------------------------------ widths and lines
namespace
{
struct FLetter { uint32 C; int32 Run, At, Len; float Wide; };
float Wide(const FMCTextRun& R, uint32 C) { if (C == MCFonts::Picture) return MCFonts::PictureWide + R.bBold; const FMCGlyph* G = MCFonts::Letter(R.Font, C); return (G ? G->Advance : MCFonts::MissingWide) + (R.bBold ? G ? G->Bold : 1 : 0); }
TArray<FLetter> Letters(const FMCRichText& T) { TArray<FLetter> Out; for (int32 I = 0; I < T.Num(); ++I) MCFonts::Each(T[I].Text, [&](int32 At, int32 Len, uint32 C) { Out.Add({ C, I, At, Len, Wide(T[I], C) }); return true; }); return Out; }
FMCRichText Cut(const FMCRichText& T, const TArray<FLetter>& All, int32 From, int32 To) { FMCRichText Out; int32 Run = -1; for (int32 I = From; I < To; ++I) { const FLetter& L = All[I]; if (L.Run != Run) { Run = L.Run; FMCTextRun R = T[Run]; R.Text.Reset(); Out.Add(MoveTemp(R)); } Out.Last().Text += T[Run].Text.Mid(L.At, L.Len); } return Out; }
int32 LineEnd(const TArray<FLetter>& All, int32 From, float Room, int32& Next) // where the line stops, and where the next one starts
{
	float Sum = 0; int32 Gap = -1; bool bAny = false; for (int32 I = From; I < All.Num(); ++I) { const FLetter& L = All[I]; if (L.C == '\n') { Next = I + 1; return I; } if (L.C == ' ') Gap = I; Sum += L.Wide; if (bAny && Sum > Room) { Next = Gap < 0 ? I : Gap + 1; return Gap < 0 ? I : Gap; } bAny |= L.Wide != 0; } return Next = All.Num();
}
}
float MCGui_WidthF(const FMCRichText& T) { float Sum = 0; for (const FMCTextRun& R : T) MCFonts::Each(R.Text, [&](int32, int32, uint32 C) { Sum += Wide(R, C); return true; }); return Sum; }
int32 MCGui_Width(const FMCRichText& T) { return FMath::CeilToInt32(MCGui_WidthF(T)); }
FMCRichText MCGui_Head(const FMCRichText& T, int32 MaxWidth) { const TArray<FLetter> All = Letters(T); float Sum = 0; int32 N = 0; while (N < All.Num() && (Sum += All[N].Wide) <= MaxWidth) ++N; return Cut(T, All, 0, N); }
void MCGui_Split(const FMCRichText& T, int32 MaxWidth, TArray<FMCRichText>& Lines)
{
	const TArray<FLetter> All = Letters(T); for (int32 From = 0, Next; From < All.Num(); From = Next) { const int32 End = LineEnd(All, From, FMath::Max(MaxWidth, 1), Next); Lines.Add(Cut(T, All, From, End)); } if (All.Num() && All.Last().C == '\n') Lines.AddDefaulted();
}
void MCGui_SplitLine(const FMCRichText& Line, int32 MaxWidth, TArray<FMCRichText>& Lines) { MCGui_Split(Line, MaxWidth, Lines); if (!Lines.Num()) Lines.AddDefaulted(); }
bool MCGui_WorldGlyph(uint32 C, FMCWorldGlyph& Out)
{
	const FMCGlyph* G = MCFonts::World(C, Out.Tex); if (!G) return false; constexpr float Size = PageSize; Out.U0 = G->X / Size; Out.V0 = G->Y / Size; Out.U1 = (G->X + G->W) / Size; Out.V1 = (G->Y + G->H) / Size; Out.Left = G->Left; Out.Scale = G->Scale; Out.Ascent = G->Ascent; Out.Advance = G->Advance; Out.Bold = G->Bold; Out.Shadow = G->Shadow; Out.W = (uint32)G->W; Out.H = (uint32)G->H; return true;
}
