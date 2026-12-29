#include "Gui/MCSmallScreens.h"
#include "Gui/MCGuiDraw.h"
#include "Gui/MCHud.h"
#include "Gui/MCScreen.h"
#include "Gui/MCTooltip.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Render/MCTextureUtil.h"
#include "World/MCItemModels.h"
#include "World/MCMapStore.h"

static constexpr int32 Every = 30, Fades = 4; // ticks
void FMCSlotHint::Tick(const TArray<FString>& New) { if (Icons != New) { Icons = New; At = 0; } if (Icons.Num() && ++Ticks % Every == 0) At = (At + 1) % Icons.Num(); }
void FMCSlotHint::Draw(FMCGuiList& L, int32 X, int32 Y, float Partial) const { const int32 N = Icons.Num(); if (!N) return; const float In = N > 1 && Ticks >= Every ? FMath::Min((Ticks % Every + Partial) / Fades, 1.0f) : 1; auto Show = [&](int32 I, float A) { L.Sprite(Icons[I], X, Y, 16, 16, (int32)((uint32)(A * 255) << 24 | 0xFFFFFF)); }; if (In < 1) Show((At + N - 1) % N, 1 - In); Show(At, In); }

void FMCSmithingScreen::Tick(const FString& Template)
{
	auto Of = [](std::initializer_list<const TCHAR*> Names) { TArray<FString> R; for (const TCHAR* N : Names) R.Add(FString(TEXT("container/slot/")) + N); return R; }; static const TArray<FString> First = Of({ TEXT("smithing_template_armor_trim"), TEXT("smithing_template_netherite_upgrade") }), None, Tools = Of({ TEXT("helmet"), TEXT("sword"), TEXT("chestplate"), TEXT("pickaxe"), TEXT("leggings"), TEXT("axe"), TEXT("boots"), TEXT("hoe"), TEXT("shovel"), TEXT("nautilus_armor"), TEXT("spear") }), Ingot = Of({ TEXT("ingot") }), Armor = Of({ TEXT("helmet"), TEXT("chestplate"), TEXT("leggings"), TEXT("boots") }), Gems = Of({ TEXT("ingot"), TEXT("redstone_dust"), TEXT("lapis_lazuli"), TEXT("quartz"), TEXT("diamond"), TEXT("emerald"), TEXT("amethyst_shard") });
	const bool bUpgrade = Template.EndsWith(TEXT("netherite_upgrade_smithing_template")), bTrim = Template.Contains(TEXT("armor_trim_smithing_template")); Hints[0].Tick(First); Hints[1].Tick(bUpgrade ? Tools : bTrim ? Armor : None); Hints[2].Tick(bUpgrade ? Ingot : bTrim ? Gems : None);
}
int32 FMCSmithingScreen::WornAt(int32 Item)
{
	static const TPair<const TCHAR*, int32> Ends[] = { { TEXT("_helmet"), 5 }, { TEXT("_skull"), 5 }, { TEXT("_head"), 5 }, { TEXT("carved_pumpkin"), 5 }, { TEXT("_chestplate"), 4 }, { TEXT("elytra"), 4 }, { TEXT("_leggings"), 3 }, { TEXT("_boots"), 2 } }; if (Item > 0) for (const auto& E : Ends) if (MCItemModels::NameOf(Item).EndsWith(E.Key)) return E.Value; return 1;
}
void FMCSmithingScreen::Draw(FMCGuiList& L, int32 Left, int32 Top, const bool (&Filled)[3], float Partial) const { for (int32 I = 0; I < 3; ++I) if (!Filled[I]) Hints[I].Draw(L, Left + 8 + 18 * I, Top + 48, Partial); }

static FString Picture(int32 Id, const FMCMap& M)
{
	constexpr int32 Size = 128, Mark = 8; const FString Name = FString::Printf(TEXT("mccartomap_%d"), Id); static int32 HadId = -1, HadAt = -1; if (HadId == Id && HadAt == M.Revision) return Name; HadId = Id; HadAt = M.Revision; struct FMark { int32 W = 0, H = 0; TArray<uint8> Bgra; }; static TMap<FString, FMark> Marks; TArray<FColor> Px; MCMap_Pixels(M, Px);
	for (const FMCMapDecoration& D : M.Decorations)
	{
		if (!D.bRenderOnFrame) continue; FMark* K = Marks.Find(D.Sprite); if (!K) { K = &Marks.Add(D.Sprite); TArray<uint8> Png; if (!FFileHelper::LoadFileToArray(Png, *(FPaths::ProjectContentDir() / TEXT("MCUnreal/Textures/map/decorations") / D.Sprite + TEXT(".png"))) || !MCDecodePngToBGRA(Png, K->W, K->H, K->Bgra)) K->W = 0; } if (!K->W) continue;
		const FVector2D C(D.X / 2.0 + Size / 2, D.Y / 2.0 + Size / 2); double Sin, Cos; FMath::SinCos(&Sin, &Cos, D.Rot * UE_DOUBLE_TWO_PI / 16); for (int32 Y = FMath::Max(0, (int32)C.Y - Mark); Y < FMath::Min(Size, (int32)C.Y + Mark); ++Y) for (int32 X = FMath::Max(0, (int32)C.X - Mark); X < FMath::Min(Size, (int32)C.X + Mark); ++X) // each point looks up what of the mark lies there
		{
			const FVector2D P = FVector2D(X + 0.5, Y + 0.5) - C; const int32 U = FMath::FloorToInt32((P.X * Cos + P.Y * Sin + 0.5 + Mark / 2) * K->W / Mark), V = FMath::FloorToInt32((P.Y * Cos - P.X * Sin - 0.5 + Mark / 2) * K->H / Mark); if (U < 0 || V < 0 || U >= K->W || V >= K->H) continue; const uint8* S = &K->Bgra[(V * K->W + U) * 4]; FColor& O = Px[Y * Size + X]; const float A = S[3] / 255.0f; O = FColor((uint8)FMath::Lerp((float)O.R, S[2], A), (uint8)FMath::Lerp((float)O.G, S[1], A), (uint8)FMath::Lerp((float)O.B, S[0], A));
		}
	}
	MCGui_SetPicture(Name, Size, Size, Px); return Name;
}
void MCCartography_Draw(FMCGuiList& L, int32 Left, int32 Top, int32 MapId, bool bFilledMap, EMCMapWork Work)
{
	constexpr int32 LargestScale = 4; const FMCMap* M = MapId >= 0 ? MCMap_Find(MapId) : nullptr; const bool bGrow = Work == EMCMapWork::Grow, bLock = Work == EMCMapWork::Lock, bCopy = Work == EMCMapWork::Copy, bNo = M && ((M->bLocked && (bGrow || bLock)) || (bGrow && (!bFilledMap || M->Scale >= LargestScale))); auto Part = [&](const TCHAR* Name, int32 X, int32 Y, int32 W, int32 H) { L.Sprite(FString(TEXT("container/cartography_table/")) + Name, Left + X, Top + Y, W, H); };
	if (bNo) Part(TEXT("error"), 35, 31, 28, 21); struct FAt { int32 X, Y; float Scale; }; TArray<FAt> Shows; if (bGrow && !bNo) { Part(TEXT("scaled_map"), 67, 13, 66, 66); Shows = { { 85, 31, 0.226f } }; } else if (bCopy) { Part(TEXT("duplicated_map"), 83, 13, 50, 66); Part(TEXT("duplicated_map"), 67, 29, 50, 66); Shows = { { 86, 16, 0.34f }, { 70, 32, 0.34f } }; } else { Part(TEXT("map"), 67, 13, 66, 66); Shows = { { 71, 17, 0.45f } }; }
	if (M) for (int32 I = 0; I < Shows.Num(); ++I)
	{
		const FAt& A = Shows[I]; if (I) Part(TEXT("duplicated_map"), 67, 29, 50, 66); L.Texture(Picture(MapId, *M), Left + A.X, Top + A.Y, 0, 0, 128 * A.Scale, 128 * A.Scale, 128, 128); FMCGuiOp& O = L.Ops.Last(); O.UW = O.VH = 128; L.OX = Left + A.X; L.OY = Top + A.Y; L.Scale = A.Scale; L.ScaleY = 0;
		for (const FMCMapDecoration& D : M->Decorations) if (D.bRenderOnFrame && D.bHasName) { const FMCRichText T = MCHud_Text(D.Name); const float W = L.WidthOf(T), S = W > 0 ? FMath::Min(25 / W, 6.0f / 9) : 6.0f / 9; L.String(T, D.X / 2.0 + 64 - W * S / 2, D.Y / 2.0 + 68, -1, false); } L.Restore();
	}
	if (bLock) Part(TEXT("locked"), 118, 60, 10, 14);
}
