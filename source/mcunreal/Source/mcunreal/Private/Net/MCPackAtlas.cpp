// MCPackAtlas.cpp, see MCPackAtlas.h. Java: renderer/texture/atlas (SpriteSourceList, sources/*), resources/palette, FallbackResourceManager.
#include "Net/MCPackAtlas.h"
#include "RenderingThread.h"
#include "MCUnreal.h"
#include "Dom/JsonObject.h"
#include "Engine/Texture2D.h"
#include "TextureResource.h" // FTexture2DMipMap
#include "Generated/MCAtlas.generated.h"
#include "Generated/MCBlockModels.generated.h"
#include "Gui/MCGuiDraw.h"
#include "HAL/FileManager.h"
#include "Internationalization/Regex.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Render/MCTextureUtil.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "World/MCItemModels.h"

UTexture2D* MCSkyTexture(); // Render/MCSkyRenderer.cpp

namespace
{
	FString MCPackA_Key(const FString& Id, const TCHAR* Folder, const TCHAR* Ext) { FString Ns, P; if (!Id.Split(TEXT(":"), &Ns, &P)) { Ns = TEXT("minecraft"); P = Id; } if (Ns.IsEmpty()) Ns = TEXT("minecraft"); return TEXT("assets/") + Ns + TEXT("/") + Folder + P + Ext; } // FileToIdConverter.idToFile
	FString MCPackA_Full(const FString& Id) { return Id.StartsWith(TEXT(":")) ? TEXT("minecraft") + Id : Id.Contains(TEXT(":")) ? Id : TEXT("minecraft:") + Id; }
	bool MCPackA_ValidId(const FString& Id) // Identifier: [a-z0-9_.-] : [a-z0-9/._-]
	{
		FString Ns, P; MCPackA_Full(Id).Split(TEXT(":"), &Ns, &P);
		const auto Ok = [](const FString& S, bool bPath) { for (const TCHAR C : S) if (!((C >= 'a' && C <= 'z') || (C >= '0' && C <= '9') || C == '_' || C == '-' || C == '.' || (bPath && C == '/'))) return false; return true; }; return Ok(Ns, false) && Ok(P, true);
	}
	bool MCPackA_Find(const FString& Pattern, const FString& S) { if (Pattern.IsEmpty()) return true; FRegexMatcher M(FRegexPattern(Pattern), S); return M.FindNext(); } // Pattern.asPredicate = find()
	TSharedPtr<FJsonObject> MCPackA_Json(const TArray<uint8>& B) { TSharedPtr<FJsonObject> R; FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(FString::ConstructFromPtrSize((const UTF8CHAR*)B.GetData(), B.Num())), R); return R; }
	TSharedPtr<FJsonObject> MCPackA_Json(const FString& T) { TSharedPtr<FJsonObject> R; FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(T), R); return R; }

	// ---- the game's own pictures
	struct FMCOwnPic { FString File; FIntRect R; }; // below Content/MCUnreal/Textures; an empty rectangle = the whole file
	TMap<FString, FMCOwnPic> GMCOwnPics; bool bMCOwnPics = false; FCriticalSection GMCOwnLock;
	const TCHAR* const MCPackA_Mc = TEXT("assets/minecraft/textures/");

	// textures/palettes of the 26.4 jar, 8 colours each
	struct FMCOwnPalette { const TCHAR* Name; uint32 C[8]; };
	const FMCOwnPalette MCOwnPalettes[] = {
		{ TEXT("trim_base"), { 0xFFE0E0E0, 0xFFC0C0C0, 0xFFA0A0A0, 0xFF808080, 0xFF606060, 0xFF404040, 0xFF202020, 0xFF000000 } },
		{ TEXT("trim/amethyst"), { 0xFFC98FF3, 0xFF9A5CC6, 0xFF6C49AA, 0xFF523687, 0xFF422776, 0xFF361C6A, 0xFF240C53, 0xFF17063B } },
		{ TEXT("trim/copper"), { 0xFFE3826C, 0xFFB4684D, 0xFF9A472C, 0xFF793C28, 0xFF6D3420, 0xFF5F2B18, 0xFF4C2010, 0xFF3D180B } },
		{ TEXT("trim/copper_darker"), { 0xFF7B4135, 0xFF6B3628, 0xFF592A19, 0xFF4C2416, 0xFF401E11, 0xFF36190F, 0xFF29140C, 0xFF1B0E08 } },
		{ TEXT("trim/diamond"), { 0xFFCBFFF5, 0xFF6EECD2, 0xFF2CBAA8, 0xFF1D969A, 0xFF0C788D, 0xFF076578, 0xFF04515F, 0xFF013C47 } },
		{ TEXT("trim/diamond_darker"), { 0xFF15B3A1, 0xFF0A9CA1, 0xFF048185, 0xFF027472, 0xFF065D5B, 0xFF095148, 0xFF034642, 0xFF04403E } },
		{ TEXT("trim/emerald"), { 0xFF82F6AD, 0xFF0EC754, 0xFF11A036, 0xFF107B24, 0xFF0E7222, 0xFF09631B, 0xFF035013, 0xFF023D0E } },
		{ TEXT("trim/gold"), { 0xFFFFFD90, 0xFFECD93F, 0xFFDEB12D, 0xFFB16712, 0xFFA0450A, 0xFF803503, 0xFF712D00, 0xFF572300 } },
		{ TEXT("trim/gold_darker"), { 0xFFC29C2A, 0xFFBA8327, 0xFFA35F14, 0xFF89470C, 0xFF803503, 0xFF712D00, 0xFF572300, 0xFF3E1B03 } },
		{ TEXT("trim/iron"), { 0xFFC5D2D4, 0xFFBFC9C8, 0xFF9DAAAA, 0xFF7B8989, 0xFF717D7D, 0xFF657070, 0xFF576363, 0xFF465151 } },
		{ TEXT("trim/iron_darker"), { 0xFFA2B0B3, 0xFF8A9291, 0xFF6F7676, 0xFF576363, 0xFF3D4949, 0xFF313B3B, 0xFF2B3434, 0xFF1D2828 } },
		{ TEXT("trim/lapis"), { 0xFF416E97, 0xFF1C4D9C, 0xFF21497B, 0xFF123365, 0xFF112E63, 0xFF0C285A, 0xFF091E45, 0xFF051636 } },
		{ TEXT("trim/netherite"), { 0xFF5A575A, 0xFF443A3B, 0xFF312E31, 0xFF2F2727, 0xFF231E1E, 0xFF1A1616, 0xFF100C0C, 0xFF090707 } },
		{ TEXT("trim/netherite_darker"), { 0xFF2E2829, 0xFF282425, 0xFF281D1D, 0xFF241A1A, 0xFF1F1717, 0xFF1D1313, 0xFF140F0F, 0xFF0B0909 } },
		{ TEXT("trim/quartz"), { 0xFFF2EFED, 0xFFF6EADF, 0xFFE3DBC4, 0xFFB6AD96, 0xFF908E80, 0xFF656156, 0xFF45433C, 0xFF2A2822 } },
		{ TEXT("trim/redstone"), { 0xFFE62008, 0xFFBD2008, 0xFF971607, 0xFF781101, 0xFF650B01, 0xFF520D06, 0xFF360803, 0xFF1D0502 } },
		{ TEXT("trim/resin"), { 0xFFFFC354, 0xFFF69F3B, 0xFFF0852A, 0xFFEC7214, 0xFFDB5F10, 0xFFC7490A, 0xFFA53B11, 0xFF802A1A } },
	};
	uint32 MCPackA_Argb(const uint8* P) { return (uint32)P[3] << 24 | (uint32)P[2] << 16 | (uint32)P[1] << 8 | P[0]; }
	void MCPackA_Put(uint8* P, uint32 C) { P[0] = (uint8)C; P[1] = (uint8)(C >> 8); P[2] = (uint8)(C >> 16); P[3] = (uint8)(C >> 24); }

	// PaletteMapping.create + apply; false = "different sizes"
	bool MCPackA_Map(const TArray<uint32>& Base, const TArray<uint32>& Target, TMap<uint32, uint32>& Out) { if (Base.Num() != Target.Num()) return false; for (int32 i = 0; i < Base.Num(); ++i) if (Base[i] >> 24) Out.Add(Base[i] | 0xFF000000u, Target[i]); return true; }
	void MCPackA_Recolour(FMCGPackTexture& T, const TMap<uint32, uint32>& M)
	{
		for (int32 i = 0; i + 3 < T.BGRA.Num(); i += 4)
		{
			const uint32 C = MCPackA_Argb(&T.BGRA[i]), A = C >> 24; if (!A) continue; const uint32 K = C | 0xFF000000u; const uint32* F = M.Find(K); const uint32 To = F ? *F : K; MCPackA_Put(&T.BGRA[i], (A * (To >> 24) / 255) << 24 | (To & 0xFFFFFF));
		}
	}

	const FMCGPackTexture& MCPackA_Sheet(const FString& File) // under GMCOwnLock; kept while the game runs only for the sheets, not for single files
	{
		static TMap<FString, TUniquePtr<FMCGPackTexture>> S; if (const TUniquePtr<FMCGPackTexture>* F = S.Find(File)) return **F;
		TUniquePtr<FMCGPackTexture> N = MakeUnique<FMCGPackTexture>(); TArray<uint8> Png; if (!FFileHelper::LoadFileToArray(Png, *(FPaths::ProjectContentDir() / TEXT("MCUnreal/Textures") / File)) || !MCDecodePngToBGRA(Png, N->W, N->H, N->BGRA)) N->W = N->H = 0; return *S.Add(File, MoveTemp(N));
	}

	struct FMCSheetPart { FString Key; FIntRect R; int32 Frames = 1; }; // R = one frame; the others follow below it
	const TArray<FMCSheetPart>& MCPackA_Particles() // the "S" lines of Data/mcparticles.txt (Tools/build_particles.py)
	{
		static const TArray<FMCSheetPart> P = []
		{
			TArray<FMCSheetPart> O; TArray<FString> L, W; FFileHelper::LoadFileToStringArray(L, *(FPaths::ProjectContentDir() / TEXT("MCUnreal/Data/mcparticles.txt")));
			for (const FString& X : L) { X.ParseIntoArray(W, TEXT(" ")); if (W.Num() != 8 || W[0] != TEXT("S")) continue; const int32 A = FCString::Atoi(*W[2]), B = FCString::Atoi(*W[3]); O.Add({ FString(MCPackA_Mc) + TEXT("particle/") + W[1] + TEXT(".png"), FIntRect(A, B, A + FCString::Atoi(*W[4]), B + FCString::Atoi(*W[5])), FMath::Max(1, FCString::Atoi(*W[6])) }); }
			return O;
		}();
		return P;
	}
	const TArray<FMCSheetPart>& MCPackA_Sky() // Tools/build_sky_env.py
	{
		static const TArray<FMCSheetPart> P = []
		{
			const FString E = FString(MCPackA_Mc) + TEXT("environment/"); TArray<FMCSheetPart> O; O.Add({ E + TEXT("end_sky.png"), FIntRect(0, 0, 128, 128) }); O.Add({ E + TEXT("celestial/end_flash.png"), FIntRect(128, 0, 192, 64) }); O.Add({ E + TEXT("celestial/sun.png"), FIntRect(0, 128, 32, 160) });
			const TCHAR* M[] = { TEXT("full_moon"), TEXT("waning_gibbous"), TEXT("third_quarter"), TEXT("waning_crescent"), TEXT("new_moon"), TEXT("waxing_crescent"), TEXT("first_quarter"), TEXT("waxing_gibbous") };
			for (int32 p = 0; p < 8; ++p) { const int32 X = 32 + 32 * (p % 7), Y = 128 + 32 * (p / 7); O.Add({ E + TEXT("celestial/moon/") + M[p] + TEXT(".png"), FIntRect(X, Y, X + 32, Y + 32) }); } return O;
		}();
		return P;
	}
	const TArray<FMCSheetPart>& MCPackA_Font() // Tools/build_font.py: the pages of the world text
	{
		static const TArray<FMCSheetPart> P = { { FString(MCPackA_Mc) + TEXT("font/accented.png"), FIntRect(0, 0, 144, 900) }, { FString(MCPackA_Mc) + TEXT("font/nonlatin_european.png"), FIntRect(144 + 2, 0, 272 + 2, 536) }, { FString(MCPackA_Mc) + TEXT("font/ascii.png"), FIntRect(272 + 2 * 2, 0, 400 + 2 * 2, 128) } }; return P;
	}
	TArray<FMCSheetPart> MCPackA_Strip(const TCHAR* Path, int32 N, int32 Size) { TArray<FMCSheetPart> O; for (int32 i = 0; i < N; ++i) O.Add({ FString(MCPackA_Mc) + Path + FString::FromInt(i) + TEXT(".png"), FIntRect(i * Size, 0, (i + 1) * Size, Size) }); return O; }

	// A sheet with the packs' pictures in it, made bigger as a whole when they have more pixels, so that places in 0..1 stay the same. False = no pack has any of them.
	bool MCPackA_Compose(const FString& File, const TArray<FMCSheetPart>& Parts, const TMap<FString, FMCGPackTexture>& Tex, int32 MaxK, FMCGPackTexture& Out)
	{
		int32 K = 1; bool bAny = false; TArray<const FMCGPackTexture*> P; P.SetNumZeroed(Parts.Num()); TArray<int32> Fr; Fr.Init(1, Parts.Num());
		for (int32 i = 0; i < Parts.Num(); ++i)
		{
			const FMCGPackTexture* T = Tex.Find(Parts[i].Key); if (!T || T->W < 1 || T->H < 1 || T->BGRA.Num() < T->W * T->H * 4) continue; P[i] = T; bAny = true;
			if (Parts[i].Frames > 1) Fr[i] = FMath::Max(1, T->H / T->W); while (K < MaxK && Parts[i].R.Width() * K < T->W) K *= 2;
		}
		for (int32 k = 1; k <= MaxK; ++k) { bool bFits = true; for (int32 i = 0; i < Parts.Num(); ++i) if (P[i]) bFits &= Parts[i].R.Width() * k % P[i]->W == 0 && Parts[i].R.Height() * k % FMath::Max(1, P[i]->H / Fr[i]) == 0; if (bFits) { K = k; break; } } // the smallest at which every picture keeps whole pixels
		if (!bAny) return false; FMCGPackTexture B; { FScopeLock L(&GMCOwnLock); B = MCPackA_Sheet(File); } if (!B.W) return false; while (K > 1 && FMath::Max(B.W, B.H) * K > 8192) K /= 2;
		Out.W = B.W * K; Out.H = B.H * K; Out.BGRA.SetNumUninitialized((int64)Out.W * Out.H * 4);
		for (int32 y = 0; y < Out.H; ++y) for (int32 x = 0; x < Out.W; ++x) FMemory::Memcpy(&Out.BGRA[((int64)y * Out.W + x) * 4], &B.BGRA[((int64)(y / K) * B.W + x / K) * 4], 4);
		for (int32 i = 0; i < Parts.Num(); ++i) if (const FMCGPackTexture* T = P[i])
		{
			const FIntRect R = Parts[i].R; const int32 W = R.Width() * K, H = R.Height() * K, FH = T->H / Fr[i];
			for (int32 f = 0; f < Parts[i].Frames; ++f) for (int32 y = 0; y < H; ++y) for (int32 x = 0; x < W; ++x)
				FMemory::Memcpy(&Out.BGRA[((int64)((R.Min.Y + f * R.Height()) * K + y) * Out.W + R.Min.X * K + x) * 4], &T->BGRA[((int64)(f % Fr[i] * FH + y * FH / H) * T->W + x * T->W / W) * 4], 4);
		}
		return true;
	}
}

void MCPackVanilla_Init()
{
	FScopeLock L(&GMCOwnLock); if (bMCOwnPics) return; bMCOwnPics = true; TMap<FString, FMCOwnPic>& M = GMCOwnPics; const FString T = MCPackA_Mc, Dir = FPaths::ProjectContentDir() / TEXT("MCUnreal/Textures");
	TMap<FString, FIntRect> Gui; MCGui_VanillaRects(Gui);
	for (const auto& G : Gui) if (!G.Key.StartsWith(TEXT("#"))) M.Add(G.Key.StartsWith(TEXT("textures/")) ? T + G.Key.Mid(9) : G.Key.StartsWith(TEXT("mob_effect/")) ? T + G.Key + TEXT(".png") : T + TEXT("gui/sprites/") + G.Key + TEXT(".png"), { TEXT("mcguiatlas.png"), G.Value });
	for (const auto& S : MCItemModels::SpriteRects()) if (S.Key.StartsWith(TEXT("item/"))) M.Add(T + S.Key + TEXT(".png"), { TEXT("mcitemsprites.png"), S.Value }); // the first frame of animated ones
	for (int32 i = 0; i < (int32)GMCAtlas::GAtlasNumTextures; ++i) { const GMCAtlas::FCAtlasRect& R = GMCAtlas::GAtlasRects[i]; M.Add(T + UTF8_TO_TCHAR(GMCBlockModels::GCBTextureNames[i]) + TEXT(".png"), { TEXT("mcblocks.png"), FIntRect((int32)R.X, (int32)R.Y, (int32)(R.X + R.W), (int32)(R.Y + R.H)) }); }
	for (const FMCSheetPart& P : MCPackA_Particles()) M.Add(P.Key, { TEXT("mcparticles.png"), FIntRect(P.R.Min.X, P.R.Min.Y, P.R.Max.X, P.R.Min.Y + P.R.Height() * P.Frames) });
	for (const FMCSheetPart& P : MCPackA_Sky()) M.Add(P.Key, { TEXT("mcskyenv.png"), P.R });
	const TCHAR* Dirs[][2] = { { TEXT("mob"), TEXT("entity/") }, { TEXT("painting"), TEXT("painting/") }, { TEXT("map"), TEXT("map/") }, { TEXT("misc"), TEXT("misc/") }, { TEXT("block"), TEXT("block/") } };
	for (const auto& D : Dirs)
	{
		TArray<FString> Fs; IFileManager::Get().FindFilesRecursive(Fs, *(Dir / D[0]), TEXT("*.png"), true, false);
		for (const FString& X : Fs) { FString Rel = X; if (!FPaths::MakePathRelativeTo(Rel, *(Dir / TEXT("")))) continue; Rel.ReplaceInline(TEXT("\\"), TEXT("/")); const FString Sub = Rel.Mid(FCString::Strlen(D[0]) + 1); if (Sub.StartsWith(TEXT("trims/")) || Sub.StartsWith(TEXT("environment/"))) continue; const FString Key = T + D[1] + Sub; if (!M.Contains(Key)) M.Add(Key, { Rel, FIntRect() }); }
	}
	for (const TCHAR* X : { TEXT("credits_vignette"), TEXT("enchanted_glint_armor"), TEXT("enchanted_glint_item"), TEXT("nausea"), TEXT("pumpkinblur"), TEXT("vignette"), TEXT("underwater") }) { const FString K = T + TEXT("misc/") + X + TEXT(".png"); if (!M.Contains(K)) M.Add(K, { FString(TEXT("gui/")) + X + TEXT(".png"), FIntRect() }); }
	for (const TCHAR* X : { TEXT("rain"), TEXT("snow") }) M.Add(T + TEXT("environment/") + X + TEXT(".png"), { FString(TEXT("mcwea_")) + X + TEXT(".png"), FIntRect() });
	for (const TCHAR* X : { TEXT("helmet"), TEXT("chestplate"), TEXT("leggings"), TEXT("boots") }) M.Add(T + TEXT("trims/items/") + X + TEXT("_trim.png"), { FString(TEXT("mob/trims/items/")) + X + TEXT("_trim_quartz.png"), FIntRect(-1, -1, -1, -1) });
	for (const TCHAR* D : { TEXT("humanoid"), TEXT("humanoid_leggings") }) for (const TCHAR* X : { TEXT("bolt"), TEXT("coast"), TEXT("dune"), TEXT("eye"), TEXT("flow"), TEXT("host"), TEXT("raiser"), TEXT("rib"), TEXT("sentry"), TEXT("shaper"), TEXT("silence"), TEXT("snout"), TEXT("spire"), TEXT("tide"), TEXT("vex"), TEXT("ward"), TEXT("wayfinder"), TEXT("wild") })
		M.Add(T + TEXT("trims/entity/") + D + TEXT("/") + X + TEXT(".png"), { FString(TEXT("mob/trims/")) + D + TEXT("/") + X + TEXT("_quartz.png"), FIntRect(-1, -1, -1, -1) });
	for (const FMCOwnPalette& P : MCOwnPalettes) M.Add(T + TEXT("palettes/") + P.Name + TEXT(".png"), { TEXT("#palette"), FIntRect() });
}

bool MCPackVanilla_Picture(const FString& Key, FMCGPackTexture& Out)
{
	FScopeLock L(&GMCOwnLock); const FMCOwnPic* O = GMCOwnPics.Find(Key); if (!O) return false;
	if (O->File == TEXT("#palette")) { const FString N = Key.Mid(FCString::Strlen(MCPackA_Mc) + 9).LeftChop(4); for (const FMCOwnPalette& P : MCOwnPalettes) if (N == P.Name) { Out.W = 8; Out.H = 1; Out.BGRA.SetNum(32); for (int32 i = 0; i < 8; ++i) MCPackA_Put(&Out.BGRA[i * 4], P.C[i]); return true; } return false; }
	if (O->R.Min.X < 0 || O->R.Area() == 0) // a file of its own
	{
		TArray<uint8> Png; if (!FFileHelper::LoadFileToArray(Png, *(FPaths::ProjectContentDir() / TEXT("MCUnreal/Textures") / O->File)) || !MCDecodePngToBGRA(Png, Out.W, Out.H, Out.BGRA)) return false;
		if (O->R.Min.X < 0) { TArray<uint32> Base, Q; Base.Append(MCOwnPalettes[0].C, 8); for (const FMCOwnPalette& P : MCOwnPalettes) if (!FCString::Strcmp(P.Name, TEXT("trim/quartz"))) Q.Append(P.C, 8); TMap<uint32, uint32> Back; MCPackA_Map(Q, Base, Back); MCPackA_Recolour(Out, Back); } // only the recoloured trims are kept: turned back into the grey ones
		return true;
	}
	const FMCGPackTexture& S = MCPackA_Sheet(O->File); const FIntRect R = O->R; if (R.Max.X > S.W || R.Max.Y > S.H) return false;
	Out.W = R.Width(); Out.H = R.Height(); Out.BGRA.SetNumUninitialized(Out.W * Out.H * 4); for (int32 y = 0; y < Out.H; ++y) FMemory::Memcpy(&Out.BGRA[y * Out.W * 4], &S.BGRA[((R.Min.Y + y) * S.W + R.Min.X) * 4], Out.W * 4); return true;
}

void MCPack_MissingPicture(FMCGPackTexture& T)
{
	T.W = T.H = 16; T.BGRA.SetNumUninitialized(1024); for (int32 i = 0; i < 256; ++i) MCPackA_Put(&T.BGRA[i * 4], (i % 16 < 8) != (i / 16 < 8) ? 0xFFF800F8u : 0xFF000000u);
}

bool MCPackRes_Hidden(const FMCPackStack& Stack, const FString& Key)
{
	FString Ns, P; for (const auto& S : Stack) if (S->Filter.Num() && (Ns.Len() || Key.Mid(7).Split(TEXT("/"), &Ns, &P))) for (const auto& F : S->Filter) if (MCPackA_Find(F.Key, Ns) && MCPackA_Find(F.Value, P)) return true; return false;
}

// ---- SpriteSourceList

namespace
{
	enum class EMCSpr : uint8 { File, Region, Palette };
	struct FMCSpr { EMCSpr Kind = EMCSpr::File; FString Key; double X = 0, Y = 0, W = 0, H = 0, DX = 1, DY = 1; FString Base, Target; }; // where a sprite's picture comes from
	using FMCSprMap = TMap<FString, FMCSpr>; // full sprite id -> source

	struct FMCSrc { FString Type; TSharedPtr<FJsonObject> O; };

	const TCHAR* const MCPackA_OwnAtlases[][2] = { // assets/minecraft/atlases/*.json of the 26.4 jar
		{ TEXT("banner_patterns"), TEXT("{\"sources\":[{\"type\":\"directory\",\"prefix\":\"entity/banner/\",\"source\":\"entity/banner\"}]}") },
		{ TEXT("blocks"), TEXT("{\"sources\":[{\"type\":\"directory\",\"prefix\":\"block/\",\"source\":\"block\"},{\"type\":\"directory\",\"prefix\":\"entity/conduit/\",\"source\":\"entity/conduit\"},{\"type\":\"single\",\"resource\":\"entity/bell/bell_body\"},{\"type\":\"single\",\"resource\":\"entity/enchantment/enchanting_table_book\"}]}") },
		{ TEXT("celestials"), TEXT("{\"sources\":[{\"type\":\"directory\",\"prefix\":\"\",\"source\":\"environment/celestial\"}]}") },
		{ TEXT("chests"), TEXT("{\"sources\":[{\"type\":\"directory\",\"prefix\":\"entity/chest/\",\"source\":\"entity/chest\"}]}") },
		{ TEXT("decorated_pot"), TEXT("{\"sources\":[{\"type\":\"directory\",\"prefix\":\"entity/decorated_pot/\",\"source\":\"entity/decorated_pot\"}]}") },
		{ TEXT("gui"), TEXT("{\"sources\":[{\"type\":\"directory\",\"prefix\":\"\",\"source\":\"gui/sprites\"},{\"type\":\"directory\",\"prefix\":\"mob_effect/\",\"source\":\"mob_effect\"}]}") },
		{ TEXT("items"), TEXT("{\"sources\":[{\"type\":\"directory\",\"prefix\":\"item/\",\"source\":\"item\"},{\"type\":\"paletted_permutations\",\"palette_key\":\"trim_base\",\"permutations\":{\"amethyst\":\"trim/amethyst\",\"copper\":\"trim/copper\",\"copper_darker\":\"trim/copper_darker\",\"diamond\":\"trim/diamond\",\"diamond_darker\":\"trim/diamond_darker\",\"emerald\":\"trim/emerald\",\"gold\":\"trim/gold\",\"gold_darker\":\"trim/gold_darker\",\"iron\":\"trim/iron\",\"iron_darker\":\"trim/iron_darker\",\"lapis\":\"trim/lapis\",\"netherite\":\"trim/netherite\",\"netherite_darker\":\"trim/netherite_darker\",\"quartz\":\"trim/quartz\",\"redstone\":\"trim/redstone\",\"resin\":\"trim/resin\"},\"textures\":[\"trims/items/helmet_trim\",\"trims/items/chestplate_trim\",\"trims/items/leggings_trim\",\"trims/items/boots_trim\"]}]}") },
		{ TEXT("map_decorations"), TEXT("{\"sources\":[{\"type\":\"directory\",\"prefix\":\"\",\"source\":\"map/decorations\"}]}") },
		{ TEXT("paintings"), TEXT("{\"sources\":[{\"type\":\"directory\",\"prefix\":\"\",\"source\":\"painting\"}]}") },
		{ TEXT("particles"), TEXT("{\"sources\":[{\"type\":\"directory\",\"prefix\":\"\",\"source\":\"particle\"}]}") },
		{ TEXT("shield_patterns"), TEXT("{\"sources\":[{\"type\":\"directory\",\"prefix\":\"entity/shield/\",\"source\":\"entity/shield\"}]}") },
		{ TEXT("shulker_boxes"), TEXT("{\"sources\":[{\"type\":\"directory\",\"prefix\":\"entity/shulker/\",\"source\":\"entity/shulker\"}]}") },
	};

	// SpriteSources.FILE_CODEC: all sources of a file or, with one broken entry, none (getOrThrow)
	bool MCPackA_ParseSources(const TSharedPtr<FJsonObject>& Root, TArray<FMCSrc>& Out)
	{
		const TArray<TSharedPtr<FJsonValue>>* L = nullptr; if (!Root || !Root->TryGetArrayField(TEXT("sources"), L)) return false; TArray<FMCSrc> R;
		for (const auto& V : *L)
		{
			const TSharedPtr<FJsonObject>* O = nullptr; if (!V->TryGetObject(O)) return false; FMCSrc S; S.O = *O; if (!(*O)->TryGetStringField(TEXT("type"), S.Type)) return false; S.Type.RemoveFromStart(TEXT("minecraft:"));
			const auto Id = [O](const TCHAR* K) { FString T; return (*O)->TryGetStringField(K, T) && MCPackA_ValidId(T); }; FString T; double D; const TArray<TSharedPtr<FJsonValue>>* A = nullptr; const TSharedPtr<FJsonObject>* Q = nullptr;
			if (S.Type == TEXT("single")) { if (!Id(TEXT("resource")) || ((*O)->HasField(TEXT("sprite")) && !Id(TEXT("sprite")))) return false; }
			else if (S.Type == TEXT("directory")) { if (!(*O)->TryGetStringField(TEXT("source"), T) || !(*O)->TryGetStringField(TEXT("prefix"), T)) return false; }
			else if (S.Type == TEXT("filter")) { if (!(*O)->TryGetObjectField(TEXT("pattern"), Q)) return false; }
			else if (S.Type == TEXT("unstitch"))
			{
				if (!Id(TEXT("resource")) || !(*O)->TryGetArrayField(TEXT("regions"), A) || !A->Num()) return false;
				for (const auto& E : *A) { if (!E->TryGetObject(Q) || !(*Q)->TryGetStringField(TEXT("sprite"), T) || !MCPackA_ValidId(T)) return false; for (const TCHAR* K : { TEXT("x"), TEXT("y"), TEXT("width"), TEXT("height") }) if (!(*Q)->TryGetNumberField(K, D)) return false; }
			}
			else if (S.Type == TEXT("paletted_permutations"))
			{
				if (!Id(TEXT("palette_key")) || !(*O)->TryGetArrayField(TEXT("textures"), A) || !(*O)->TryGetObjectField(TEXT("permutations"), Q)) return false;
				for (const auto& E : *A) if (!E->TryGetString(T) || !MCPackA_ValidId(T)) return false; for (const auto& E : (*Q)->Values) if (!E.Value->TryGetString(T) || !MCPackA_ValidId(T)) return false;
			}
			else return false; // no such source type
			R.Add(MoveTemp(S));
		}
		Out.Append(MoveTemp(R)); return true;
	}

	void MCPackA_Run(const FMCSrc& S, const TSet<FString>& Files, FMCSprMap& M)
	{
		const TSharedPtr<FJsonObject>& O = S.O; const auto Str = [&O](const TCHAR* K) { FString T; O->TryGetStringField(K, T); return T; };
		if (S.Type == TEXT("single"))
		{
			const FString R = Str(TEXT("resource")), K = MCPackA_Key(R, TEXT("textures/"), TEXT(".png")), Sp = Str(TEXT("sprite")); if (!Files.Contains(K)) { UE_LOG(LogMCUnreal, Warning, TEXT("PACK: Missing sprite: %s"), *K); return; }
			FMCSpr N; N.Key = K; M.Add(MCPackA_Full(Sp.IsEmpty() ? R : Sp), N);
		}
		else if (S.Type == TEXT("directory"))
		{
			const FString Dir = TEXT("/textures/") + Str(TEXT("source")) + TEXT("/"), Prefix = Str(TEXT("prefix"));
			for (const FString& K : Files) { const int32 At = K.Find(TEXT("/"), ESearchCase::CaseSensitive, ESearchDir::FromStart, 7); if (At < 0 || !FStringView(K).Mid(At).StartsWith(Dir)) continue; FMCSpr N; N.Key = K; M.Add(K.Mid(7, At - 7) + TEXT(":") + Prefix + K.Mid(At + Dir.Len()).LeftChop(4), N); }
		}
		else if (S.Type == TEXT("filter"))
		{
			const TSharedPtr<FJsonObject> P = O->GetObjectField(TEXT("pattern")); FString Ns, Pa; P->TryGetStringField(TEXT("namespace"), Ns); P->TryGetStringField(TEXT("path"), Pa); const bool bNs = P->HasField(TEXT("namespace")), bPa = P->HasField(TEXT("path"));
			for (auto It = M.CreateIterator(); It; ++It) { FString A, B; It.Key().Split(TEXT(":"), &A, &B); if ((!bNs || MCPackA_Find(Ns, A)) && (!bPa || MCPackA_Find(Pa, B))) It.RemoveCurrent(); }
		}
		else if (S.Type == TEXT("unstitch"))
		{
			const FString K = MCPackA_Key(Str(TEXT("resource")), TEXT("textures/"), TEXT(".png")); if (!Files.Contains(K)) { UE_LOG(LogMCUnreal, Warning, TEXT("PACK: Missing sprite: %s"), *K); return; }
			double DX = 1, DY = 1; O->TryGetNumberField(TEXT("divisor_x"), DX); O->TryGetNumberField(TEXT("divisor_y"), DY);
			for (const auto& V : O->GetArrayField(TEXT("regions"))) { const TSharedPtr<FJsonObject> R = V->AsObject(); FMCSpr N; N.Kind = EMCSpr::Region; N.Key = K; N.DX = DX; N.DY = DY; N.X = R->GetNumberField(TEXT("x")); N.Y = R->GetNumberField(TEXT("y")); N.W = R->GetNumberField(TEXT("width")); N.H = R->GetNumberField(TEXT("height")); M.Add(MCPackA_Full(R->GetStringField(TEXT("sprite"))), N); }
		}
		else // paletted_permutations
		{
			FString Sep = TEXT("_"); O->TryGetStringField(TEXT("separator"), Sep);
			for (const auto& V : O->GetArrayField(TEXT("textures")))
			{
				const FString T = V->AsString(), K = MCPackA_Key(T, TEXT("textures/"), TEXT(".png")); if (!Files.Contains(K)) { UE_LOG(LogMCUnreal, Warning, TEXT("PACK: Unable to find texture %s"), *K); continue; }
				for (const auto& P : O->GetObjectField(TEXT("permutations"))->Values) { FMCSpr N; N.Kind = EMCSpr::Palette; N.Key = K; N.Base = Str(TEXT("palette_key")); N.Target = P.Value->AsString(); M.Add(MCPackA_Full(T) + Sep + FString(P.Key), N); }
			}
		}
	}
}

FString MCPackAtlas_Key(const FString& Atlas, const FString& Sprite)
{
	FString Ns, P; MCPackA_Full(Sprite).Split(TEXT(":"), &Ns, &P); const TCHAR* Dir = TEXT("");
	if (Atlas == TEXT("gui")) Dir = P.StartsWith(TEXT("mob_effect/")) ? TEXT("") : TEXT("gui/sprites/"); else if (Atlas == TEXT("celestials")) Dir = TEXT("environment/celestial/"); else if (Atlas == TEXT("map_decorations")) Dir = TEXT("map/decorations/");
	else if (Atlas == TEXT("paintings")) Dir = TEXT("painting/"); else if (Atlas == TEXT("particles")) Dir = TEXT("particle/"); else if (Atlas == TEXT("items") && P.StartsWith(TEXT("trims/"))) Dir = TEXT("entity/"); // the recoloured trims lie in Textures/mob/trims
	return TEXT("assets/") + Ns + TEXT("/textures/") + Dir + P + TEXT(".png");
}

void MCPackAtlas_Apply(const FMCPackStack& Stack, TMap<FString, FMCGPackTexture>& Tex, TMap<FString, FString>& Meta)
{
	if (!Stack.Num()) return; bool bFilter = false, bTrims = false; for (const auto& P : Stack) bFilter |= P->Filter.Num() > 0;
	TSet<FString> Files, Hidden; { FScopeLock L(&GMCOwnLock); for (const auto& O : GMCOwnPics) if (bFilter && MCPackRes_Hidden(Stack, O.Key)) Hidden.Add(O.Key); else Files.Add(O.Key); }
	for (const auto& T : Tex) { Files.Add(T.Key); bTrims |= T.Key.Contains(TEXT("/textures/trims/")) || T.Key.Contains(TEXT("/textures/palettes/")); }
	TMap<FString, FMCGPackTexture> New; TMap<FString, FString> NewMeta; TSet<FString> NoMeta; // written at the end: every source reads the files, not another atlas's result
	const auto Read = [&Tex, &Hidden](const FString& Key, FMCGPackTexture& O) { if (const FMCGPackTexture* T = Tex.Find(Key)) { O = *T; return true; } return !Hidden.Contains(Key) && MCPackVanilla_Picture(Key, O); };
	const auto Palette = [&Read](const FString& Id, TArray<uint32>& C) { FMCGPackTexture T; if (!Read(MCPackA_Key(Id, TEXT("textures/palettes/"), TEXT(".png")), T)) return false; for (int32 i = 0; i + 3 < T.BGRA.Num(); i += 4) C.Add(MCPackA_Argb(&T.BGRA[i])); return true; };

	// atlases the packs or their filters change (AtlasManager loads all of them; the others come out as the baked ones)
	for (const auto& Def : MCPackA_OwnAtlases)
	{
		const FString File = FString(TEXT("assets/minecraft/atlases/")) + Def[0] + TEXT(".json"); bool bOwn = !bFilter || !MCPackRes_Hidden(Stack, File), bPack = false; TArray<FMCSrc> Src; TArray<FMCSrc> Vanilla; MCPackA_ParseSources(MCPackA_Json(FString(Def[1])), Vanilla);
		if (bOwn) Src = Vanilla;
		for (const auto& P : Stack) if (const TArray<uint8>* B = P->Files.Find(File)) { bPack = true; if (!MCPackA_ParseSources(MCPackA_Json(*B), Src)) UE_LOG(LogMCUnreal, Error, TEXT("PACK: Failed to parse atlas definition %s in pack %s"), *File, *P->Name); }
		const bool bItems = !FCString::Strcmp(Def[0], TEXT("items")); if (!bPack && bOwn && !bFilter && !(bItems && bTrims)) continue;
		FMCSprMap M; for (const FMCSrc& S : Src) MCPackA_Run(S, Files, M);
		TSet<FString> Before; { TSet<FString> All = Files; All.Append(Hidden); FMCSprMap V; for (const FMCSrc& S : Vanilla) MCPackA_Run(S, All, V); for (const auto& E : V) Before.Add(E.Key); } // what the plain rules give: a sprite missing now shows the missing picture
		int32 Changed = 0;
		for (const auto& E : M)
		{
			const FString Key = MCPackAtlas_Key(Def[0], E.Key); const FMCSpr& S = E.Value; if (S.Kind == EMCSpr::File && S.Key == Key) continue; FMCGPackTexture T; bool bOk = false;
			if (S.Kind == EMCSpr::File) { bOk = Read(S.Key, T); if (const FString* Mt = Meta.Find(S.Key)) NewMeta.Add(Key, *Mt); else NoMeta.Add(Key); }
			else if (S.Kind == EMCSpr::Region)
			{
				NoMeta.Add(Key); FMCGPackTexture F; const bool bRead = Read(S.Key, F); const double KX = F.W / S.DX, KY = F.H / S.DY; const int32 X = FMath::FloorToInt32(S.X * KX), Y = FMath::FloorToInt32(S.Y * KY), W = FMath::FloorToInt32(S.W * KX), H = FMath::FloorToInt32(S.H * KY);
				if (bRead && W > 0 && H > 0 && X >= 0 && Y >= 0 && X + W <= F.W && Y + H <= F.H) { T.W = W; T.H = H; T.BGRA.SetNumUninitialized(W * H * 4); for (int32 y = 0; y < H; ++y) FMemory::Memcpy(&T.BGRA[y * W * 4], &F.BGRA[((Y + y) * F.W + X) * 4], W * 4); bOk = true; }
				else UE_LOG(LogMCUnreal, Error, TEXT("PACK: Failed to unstitch region %s"), *E.Key);
			}
			else
			{
				const bool bBaked = !Tex.Contains(S.Key) && !Tex.Contains(MCPackA_Key(S.Base, TEXT("textures/palettes/"), TEXT(".png"))) && !Tex.Contains(MCPackA_Key(S.Target, TEXT("textures/palettes/"), TEXT(".png"))) && Before.Contains(E.Key); if (bBaked) continue; // the shipped recoloured picture
				NoMeta.Add(Key); TArray<uint32> A, B; TMap<uint32, uint32> Map; bOk = Read(S.Key, T) && Palette(S.Base, A) && Palette(S.Target, B) && MCPackA_Map(A, B, Map); if (bOk) MCPackA_Recolour(T, Map); else UE_LOG(LogMCUnreal, Error, TEXT("PACK: unable to apply palette to %s"), *E.Key);
			}
			if (!bOk) MCPack_MissingPicture(T); New.Add(Key, MoveTemp(T)); ++Changed;
		}
		for (const FString& Id : Before) if (!M.Contains(Id)) { FMCGPackTexture T; MCPack_MissingPicture(T); const FString Key = MCPackAtlas_Key(Def[0], Id); New.Add(Key, MoveTemp(T)); NoMeta.Add(Key); ++Changed; }
		UE_LOG(LogMCUnreal, Log, TEXT("PACK: atlas %s: %d sprites, %d from another place"), Def[0], M.Num(), Changed);
	}

	// the game's own pictures a "filter" hides: whoever asks for the file gets the missing picture (TextureContents.createMissing)
	for (const FString& K : Hidden) if (!Tex.Contains(K) && !New.Contains(K)) { FMCGPackTexture T; MCPack_MissingPicture(T); New.Add(K, MoveTemp(T)); }

	// PalettedTextureManager for worn trims: textures/trims/entity/<layer>/<pattern>.png with every palette of textures/palettes/trim
	if (bTrims || bFilter)
	{
		TSet<FString> Pals; for (const FString& K : Files) { FString N = K; if (N.RemoveFromStart(TEXT("assets/minecraft/textures/palettes/trim/"))) Pals.Add(N.LeftChop(4)); }
		for (const FString& K : Files)
		{
			FString Rel = K; if (!Rel.RemoveFromStart(TEXT("assets/minecraft/textures/trims/entity/"))) continue; Rel.LeftChopInline(4); FString Base = TEXT("trim_base"); const bool bOwnPic = !Tex.Contains(K);
			if (!bOwnPic || Meta.Contains(K)) { Base.Reset(); if (const FString* Mt = Meta.Find(K)) if (const TSharedPtr<FJsonObject> R = MCPackA_Json(*Mt)) { const TSharedPtr<FJsonObject>* S = nullptr; if (R->TryGetObjectField(TEXT("palette"), S)) (*S)->TryGetStringField(TEXT("base_palette"), Base); } } // no section: the picture stays as it is
			TArray<uint32> A; const bool bBase = !Base.IsEmpty() && Palette(Base, A);
			for (const FString& P : Pals)
			{
				if (bOwnPic && Base == TEXT("trim_base") && !Tex.Contains(TEXT("assets/minecraft/textures/palettes/trim_base.png")) && !Tex.Contains(TEXT("assets/minecraft/textures/palettes/trim/") + P + TEXT(".png"))) continue;
				FMCGPackTexture T; if (!Read(K, T)) continue; TArray<uint32> B; TMap<uint32, uint32> Map; if (bBase && Palette(TEXT("trim/") + P, B) && MCPackA_Map(A, B, Map)) MCPackA_Recolour(T, Map); New.Add(FString(MCPackA_Mc) + TEXT("entity/trims/") + Rel + TEXT("_") + P + TEXT(".png"), MoveTemp(T));
			}
		}
	}
	for (auto& N : New) Tex.Add(N.Key, MoveTemp(N.Value)); for (const FString& K : NoMeta) if (!NewMeta.Contains(K)) Meta.Remove(K); for (const auto& N : NewMeta) Meta.Add(N.Key, N.Value);

	// SpriteResourceLoader: broken .mcmeta or a picture that is no multiple of its frame: "Using missing texture"
	for (auto It = Meta.CreateIterator(); It; ++It)
	{
		FMCGPackTexture* T = Tex.Find(It.Key()); const bool bAtlas = It.Key().Contains(TEXT("/textures/block/")) || It.Key().Contains(TEXT("/textures/item/")) || It.Key().Contains(TEXT("/textures/gui/sprites/")) || It.Key().Contains(TEXT("/textures/particle/")) || It.Key().Contains(TEXT("/textures/painting/")) || It.Key().Contains(TEXT("/textures/mob_effect/")); if (!T || !bAtlas) continue;
		const TSharedPtr<FJsonObject> R = MCPackA_Json(It.Value()); const TSharedPtr<FJsonObject>* A = nullptr; bool bBad = !R;
		if (R && R->TryGetObjectField(TEXT("animation"), A)) { int32 W = 0, H = 0; const bool bW = (*A)->TryGetNumberField(TEXT("width"), W), bH = (*A)->TryGetNumberField(TEXT("height"), H); if (bW && !bH) H = T->H; else if (bH && !bW) W = T->W; else if (!bW) W = H = FMath::Min(T->W, T->H); bBad = W <= 0 || H <= 0 || T->W % W || T->H % H; }
		if (bBad) { UE_LOG(LogMCUnreal, Error, TEXT("PACK: Using missing texture, unable to load %s"), *It.Key()); MCPack_MissingPicture(*T); It.RemoveCurrent(); }
	}

	// the sheets that world textures show by name: MCModelDraw finds them as "textures/<name>.png"
	FMCGPackTexture S; if (MCPackA_Compose(TEXT("mcparticles.png"), MCPackA_Particles(), Tex, 16, S)) Tex.Add(FString(MCPackA_Mc) + TEXT("mcparticles.png"), MoveTemp(S));
	FMCGPackTexture F; if (MCPackA_Compose(TEXT("mcfont.png"), MCPackA_Font(), Tex, 16, F)) Tex.Add(FString(MCPackA_Mc) + TEXT("mcfont.png"), MoveTemp(F));
}

// ---- textures of the project that hold several files of the game

namespace
{
	TMap<FString, TWeakObjectPtr<UTexture2D>> GMCPackSheetTex; TSet<FString> GMCPackSheetPacked; bool bMCPackSkyPacked = false;

	bool MCPackA_SheetFor(const FString& Tag, FString& File, TArray<FMCSheetPart>& Parts)
	{
		File = Tag + TEXT(".png"); const FString E = FString(MCPackA_Mc) + TEXT("environment/");
		if (Tag == TEXT("mcdestroy") || Tag == TEXT("mcbecracks")) { File = TEXT("mcdestroy.png"); Parts = MCPackA_Strip(TEXT("block/destroy_stage_"), 10, 16); }
		else if (Tag == TEXT("mcwea_splash")) Parts = MCPackA_Strip(TEXT("particle/splash_"), 4, 8); else if (Tag == TEXT("mcwea_generic")) Parts = MCPackA_Strip(TEXT("particle/generic_"), 8, 8);
		else if (Tag == TEXT("mcwea_rain")) Parts.Add({ E + TEXT("rain.png"), FIntRect(0, 0, 64, 256) }); else if (Tag == TEXT("mcwea_snow")) Parts.Add({ E + TEXT("snow.png"), FIntRect(0, 0, 64, 256) }); else return false; return true;
	}
	void MCPackA_Upload(UTexture2D* T, const FMCGPackTexture& P, bool bFlip) // the texture object stays, so its materials do
	{
		FTexturePlatformData* D = T->GetPlatformData(); if (!D || !D->Mips.Num() || P.BGRA.Num() < P.W * P.H * 4) return; FlushRenderingCommands(); T->ReleaseResource(); D->SizeX = P.W; D->SizeY = P.H; FTexture2DMipMap& M = D->Mips[0]; M.SizeX = P.W; M.SizeY = P.H;
		M.BulkData.Lock(LOCK_READ_WRITE); if (uint8* B = (uint8*)M.BulkData.Realloc((int64)P.W * P.H * 4)) for (int32 y = 0; y < P.H; ++y) FMemory::Memcpy(B + (SIZE_T)(bFlip ? P.H - 1 - y : y) * P.W * 4, &P.BGRA[(int64)y * P.W * 4], (SIZE_T)P.W * 4); M.BulkData.Unlock(); T->UpdateResource();
	}
	void MCPackA_Refill(const FString& Tag, UTexture2D* T)
	{
		FString File; TArray<FMCSheetPart> Parts; if (!T || !MCPackA_SheetFor(Tag, File, Parts)) return; FMCGPackTexture P; const bool bPack = MCPackA_Compose(File, Parts, GMCServerPackTextures, 16, P); if (!bPack && !GMCPackSheetPacked.Contains(Tag)) return;
		if (bPack) GMCPackSheetPacked.Add(Tag); else { GMCPackSheetPacked.Remove(Tag); FScopeLock L(&GMCOwnLock); P = MCPackA_Sheet(File); } MCPackA_Upload(T, P, true);
	}
}

void MCPackSheets_Created(const TCHAR* Tag, UTexture2D* Tex) { FString F; TArray<FMCSheetPart> P; if (!Tag || !MCPackA_SheetFor(Tag, F, P)) return; GMCPackSheetTex.Add(Tag, Tex); GMCPackSheetPacked.Remove(Tag); if (GMCServerPackTextures.Num()) MCPackA_Refill(Tag, Tex); }

void MCPackSheets_Refill()
{
	for (const auto& S : GMCPackSheetTex) MCPackA_Refill(S.Key, S.Value.Get());
	FMCGPackTexture P; const bool bSky = MCPackA_Compose(TEXT("mcskyenv.png"), MCPackA_Sky(), GMCServerPackTextures, 32, P); if (!bSky && !bMCPackSkyPacked) return;
	if (!bSky) { FScopeLock L(&GMCOwnLock); P = MCPackA_Sheet(TEXT("mcskyenv.png")); } bMCPackSkyPacked = bSky; if (UTexture2D* T = MCSkyTexture()) MCPackA_Upload(T, P, false);
}

bool MCPackRes_ColorMaps(TArray<uint8>& Maps)
{
	const TCHAR* N[] = { TEXT("grass"), TEXT("foliage"), TEXT("dry_foliage") }; bool bAny = false; if (Maps.Num() < 3 * 65536 * 3) return false;
	for (int32 m = 0; m < 3; ++m) if (const FMCGPackTexture* T = GMCServerPackTextures.Find(FString(MCPackA_Mc) + TEXT("colormap/") + N[m] + TEXT(".png"))) // GrassColor.get: the pixel at the index, whatever the size; beyond the end -65281
	{
		bAny = true; for (int32 i = 0; i < 65536; ++i) { uint8* D = &Maps[(m * 65536 + i) * 3]; const bool bIn = i < T->W * T->H; D[0] = bIn ? T->BGRA[i * 4 + 2] : 255; D[1] = bIn ? T->BGRA[i * 4 + 1] : 0; D[2] = bIn ? T->BGRA[i * 4] : 255; }
	}
	return bAny;
}

bool MCPackRes_Clouds(int32& W, int32& H, TArray<bool>& Cells)
{
	const FMCGPackTexture* T = GMCServerPackTextures.Find(FString(MCPackA_Mc) + TEXT("environment/clouds.png")); if (!T) return false; W = T->W; H = T->H; Cells.SetNum(W * H); for (int32 i = 0; i < W * H; ++i) Cells[i] = T->BGRA[i * 4 + 3] >= 10; return true; // CloudRenderer.isCellEmpty
}

// ---- files

bool MCPackRes_Get(const FString& Id, TArray<uint8>& Out) { const FString K = MCPackA_Key(Id, TEXT(""), TEXT("")); const FMCPackStack& S = MCPacks_Open(); for (int32 i = S.Num() - 1; i >= 0; --i) if (const TArray<uint8>* B = S[i]->Files.Find(K)) { Out = *B; return true; } return false; }

TArray<TArray<uint8>> MCPackRes_Stack(const FString& Id) { const FString K = MCPackA_Key(Id, TEXT(""), TEXT("")); TArray<TArray<uint8>> R; for (const auto& P : MCPacks_Open()) if (const TArray<uint8>* B = P->Files.Find(K)) R.Add(*B); return R; }

FString MCPackRes_File(const FString& Id, const FString& Own)
{
	TArray<uint8> B; if (!MCPackRes_Get(Id, B)) return Own; const FString To = FPaths::ProjectSavedDir() / TEXT("PackFiles") / Id.Replace(TEXT(":"), TEXT("/")); return FFileHelper::SaveArrayToFile(B, *To) ? To : Own;
}
