#include "Gui/MCFlatWorldScreens.h"
#include "Gui/MCBuffetWorldScreen.h"
#include "Gui/MCGuiDraw.h"
#include "Gui/MCTooltip.h"
#include "MCUnreal.h"
#include "World/MCBlockRegistry.h"
#include "World/MCItemModels.h"

namespace
{
constexpr int32 Tallest = 4064; const TCHAR* const Usual = TEXT("minecraft:bedrock,2*minecraft:dirt,minecraft:grass_block;minecraft:plains"); enum { Remove, ToPresets, Finish, Leave, Use, Back };
struct FPreset { const TCHAR* Name; const TCHAR* Icon; const TCHAR* Code; }; const FPreset All[] = { // the layers; the biome; what is built; lakes; plants - as Minecraft offers them
	{ TEXT("classic_flat"), TEXT("grass_block"), TEXT("bedrock,2*dirt,grass_block;plains;villages;0;0") },
	{ TEXT("tunnelers_dream"), TEXT("stone"), TEXT("bedrock,230*stone,5*dirt,grass_block;windswept_hills;mineshafts,strongholds;0;1") },
	{ TEXT("water_world"), TEXT("water_bucket"), TEXT("bedrock,64*deepslate,5*stone,5*dirt,5*gravel,90*water;deep_ocean;ocean_ruins,shipwrecks,ocean_monuments;0;0") },
	{ TEXT("overworld"), TEXT("short_grass"), TEXT("bedrock,59*stone,3*dirt,grass_block;plains;villages,mineshafts,pillager_outposts,ruined_portals,strongholds;1;1") },
	{ TEXT("snowy_kingdom"), TEXT("snow"), TEXT("bedrock,59*stone,3*dirt,grass_block,snow;snowy_plains;villages,igloos;0;0") },
	{ TEXT("bottomless_pit"), TEXT("feather"), TEXT("2*cobblestone,3*dirt,grass_block;plains;villages;0;0") },
	{ TEXT("desert"), TEXT("sand"), TEXT("bedrock,3*stone,52*sandstone,8*sand;desert;villages,desert_pyramids,mineshafts,strongholds;0;1") },
	{ TEXT("redstone_ready"), TEXT("redstone"), TEXT("bedrock,3*stone,116*sandstone;desert;;0;0") },
	{ TEXT("the_void"), TEXT("barrier"), TEXT("air;the_void;;0;1") } };
FString Full(const FString& Id) { return Id.Contains(TEXT(":")) ? Id : TEXT("minecraft:") + Id; } FString Bare(const FString& Id) { FString S = Id; S.RemoveFromStart(TEXT("minecraft:")); return S; } FMCRichText Say(const FString& Key) { return MCPlainText(MCLang(*Key)); } FMCRichText Lined(const TCHAR* Key) { FMCRichText T = Say(Key); for (FMCTextRun& R : T) R.bUnderlined = true; return T; }
bool IsBlock(const FString& Name) { static TSet<FString> Names; if (!Names.Num()) for (const FMCBlockState& S : GMCBlockRegistry.States) Names.Add(S.Name); return Names.Contains(Name); }
void Picture(FMCGuiList& L, const FString& Item, const FMCRichText& Name, int32 X, int32 Y) { L.Sprite(TEXT("container/slot"), X + 3, Y + 3, 18, 18); if (const int32 I = MCItemModels::IdOf(Item); I > 0) L.Item(I, X + 4, Y + 4); L.String(Name, X + 25, Y + 8, -1); }
}
FMCFlatWorld FMCFlatWorld::Read(const FString& Text, const FMCFlatWorld& Like)
{
	TArray<FString> Parts, Rows; Text.ParseIntoArray(Parts, TEXT(";"), false); if (Parts.Num()) Parts[0].ParseIntoArray(Rows, TEXT(","), false); while (Rows.Num() && Rows.Last().IsEmpty()) Rows.Pop(); FMCFlatWorld R = Like; R.Layers.Reset(); R.Biome = TEXT("minecraft:plains"); int32 Room = Tallest; bool bGood = Rows.Num() > 0;
	for (const FString& One : Rows) { FString Many = TEXT("1"), Name = One; One.Split(TEXT("*"), &Many, &Name); Name = Bare(Name); int32 High = 0; if (!Many.IsNumeric() || !LexTryParseString(High, *Many) || !IsBlock(Name)) { bGood = false; break; } High = FMath::Clamp(High, 0, Room); if (Room > 0) R.Layers.Add({ High, Full(Name) }); Room -= High; }
	if (!bGood) return Text == Usual ? R : Read(Usual); if (Parts.Num() > 1) { if (MCBiome_Exists(Parts[1])) R.Biome = Full(Parts[1]); else UE_LOG(LogMCUnreal, Warning, TEXT("Flat world: no biome %s"), *Parts[1]); } return R;
}
FMCFlatWorld FMCFlatWorld::ReadAgain(const FString& Extra)
{
	TArray<FString> P; Extra.ParseIntoArray(P, TEXT(";"), false); FMCFlatWorld Like; if (P.Num() >= 5) { Like.bAllStructures = P[2] == TEXT("*"); Like.Structures.Reset(); if (!Like.bAllStructures) P[2].ParseIntoArray(Like.Structures, TEXT(",")); for (FString& S : Like.Structures) S = Full(S); Like.bLakes = P[3] == TEXT("1"); Like.bFeatures = P[4] == TEXT("1"); } return Read(Extra, Like);
}
FString FMCFlatWorld::Code() const { return FString::JoinBy(Layers, TEXT(","), [](const FLayer& L) { return (L.Height == 1 ? FString() : LexToString(L.Height) + TEXT("*")) + L.Block; }) + TEXT(";") + Biome; }
FString FMCFlatWorld::ServerLine() const
{
	auto Quoted = [](const FString& S) { return TEXT("\"") + S + TEXT("\""); }; FString R = TEXT("generator-settings={\"layers\":[") + FString::JoinBy(Layers, TEXT(","), [](const FLayer& L) { return FString::Printf(TEXT("{\"height\":%d,\"block\":\"%s\"}"), L.Height, *L.Block); }) + TEXT("],\"biome\":") + Quoted(Biome) + TEXT(",\"lakes\":") + LexToString(bLakes) + TEXT(",\"features\":") + LexToString(bFeatures); if (!bAllStructures) R += TEXT(",\"structure_overrides\":[") + FString::JoinBy(Structures, TEXT(","), Quoted) + TEXT("]"); return R + TEXT("}");
}

void FMCFlatScreen::Fit() { Layers.Fit(GuiW, 33, GuiH - 64, 220, 24, World.Layers.Num(), 13); Presets.Fit(GuiW, 80, GuiH - 37, 220, 24, UE_ARRAY_COUNT(All)); Code.X = 50; Code.Y = 40; Code.W = GuiW - 100; Code.H = 20; }
TArray<FMCButton> FMCFlatScreen::Buttons() const
{
	TArray<FMCButton> R; auto Add = [&](int32 Id, const TCHAR* Key, int32 X, int32 Up, bool bActive = true) { FMCButton B; B.Id = Id; B.Text = Say(Key); B.X = GuiW / 2 + X; B.Y = GuiH - Up; B.W = 150; B.bActive = bActive; R.Add(B); };
	if (bPresets) { Add(Use, TEXT("createWorld.customize.presets.select"), -155, 28, Preset >= 0 || Code.Value.Len() > 1); Add(Back, TEXT("gui.cancel"), 5, 28); } else { Add(Remove, TEXT("createWorld.customize.flat.removeLayer"), -154, 54, Row >= 0); Add(ToPresets, TEXT("createWorld.customize.presets"), 4, 54); Add(Finish, TEXT("gui.done"), -154, 30); Add(Leave, TEXT("gui.cancel"), 4, 30); } return R;
}
void FMCFlatScreen::Press(int32 I)
{
	switch (I)
	{
	case Remove: World.Layers.RemoveAt(World.Layers.Num() - 1 - Row); Row = FMath::Min(Row, World.Layers.Num() - 1); break;
	case ToPresets: bPresets = true; bTyping = false; Preset = -1; Presets.At = 0; Like = World; Code = FMCEditBox(); Code.MaxLength = 1230; Code.Hint = MCLang(TEXT("createWorld.customize.presets.share")); Code.Value = World.Code().Left(Code.MaxLength); Fit(); Code.bFocused = true; Code.Press(EKeys::End, false, false); break;
	case Use: World = FMCFlatWorld::Read(Code.Value, Like); Row = FMath::Min(Row, World.Layers.Num() - 1); bPresets = false; break; case Back: bPresets = false; break;
	case Finish: bOpen = false; if (OnDone) OnDone(World); break; case Leave: bOpen = false; break; default: break;
	}
	Fit();
}
void FMCFlatScreen::Take(int32 I) { if (I < 0 || I >= UE_ARRAY_COUNT(All)) return; Preset = I; Like = FMCFlatWorld::ReadAgain(All[I].Code); Code.Value = Like.Code().Left(Code.MaxLength); Code.Cursor = Code.Highlight = Code.DisplayPos = 0; }

void FMCFlatScreen::Draw(FMCGuiList& L, int32 W, int32 H, int32 Mx, int32 My, double NowMs)
{
	GuiW = W; GuiH = H; Fit(); L.MenuBackground(W, H, false); FMCRowList& R = List(); const int32 Over = R.RowAt(Mx, My), On = bPresets ? Preset : Row, X = R.X(); R.Begin(L); for (int32 I = 0; I < R.Rows; ++I) if (R.Sees(I))
	{
		const int32 Y = R.Y(I); if (I == On || I == Over) R.Mark(L, I, I == On && !bTyping); if (bPresets) { Picture(L, All[I].Icon, Say(FString(TEXT("flat_world_preset.minecraft.")) + All[I].Name), X, Y); continue; }
		const FMCFlatWorld::FLayer& One = World.Layers.Last(I); FString Item = Bare(One.Block); if (Item == TEXT("water") || Item == TEXT("lava")) Item += TEXT("_bucket"); Picture(L, Item, MCPlainText(MCLang_ItemName(MCItemModels::IdOf(Item))), X, Y); const FMCRichText High = MCPlainText(MCLang(I == 0 ? TEXT("createWorld.customize.flat.layer.top") : I == R.Rows - 1 ? TEXT("createWorld.customize.flat.layer.bottom") : TEXT("createWorld.customize.flat.layer"), { LexToString(One.Height) })); L.String(High, X + 218 - L.WidthOf(High), Y + 8, -1);
	}
	if (!bPresets) { const FMCRichText High = Lined(TEXT("createWorld.customize.flat.height")); L.String(Lined(TEXT("createWorld.customize.flat.tile")), X + 2, R.HeadY() + 2, -1); L.String(High, X + 218 - L.WidthOf(High), R.HeadY() + 2, -1); } R.End(L);
	L.Centered(Say(bPresets ? TEXT("createWorld.customize.presets.title") : TEXT("createWorld.customize.flat.title")), W / 2, bPresets ? 8 : 12, -1); if (bPresets) { L.String(Say(TEXT("createWorld.customize.presets.share")), 51, 30, 0xFFA0A0A0); L.String(Say(TEXT("createWorld.customize.presets.list")), 51, 68, 0xFFA0A0A0); Code.bFocused = bTyping; Code.Draw(L, NowMs); } for (const FMCButton& B : Buttons()) B.Draw(L, Mx, My, NowMs);
}
void FMCFlatScreen::Click(int32 Mx, int32 My)
{
	Fit(); FMCRowList& R = List(); if (R.Press(Mx, My)) return; bTyping = bPresets && Mx >= Code.X && Mx < Code.X + Code.W && My >= Code.Y && My < Code.Y + Code.H; if (bTyping) { Code.Click(Mx, false); return; } if (const int32 I = R.RowAt(Mx, My); I >= 0) { if (bPresets) Take(I); else Row = I; R.Show(I); return; } for (const FMCButton& B : Buttons()) if (B.Hit(Mx, My)) { Press(B.Id); return; }
}
void FMCFlatScreen::Key(int32 Vk, bool bShift, bool bCtrl)
{
	if (Vk == MCMenuKey::Esc) { Press(bPresets ? Back : Leave); return; } if (bPresets && MCMenuKey::Tabs(Vk)) { bTyping = !bTyping; return; } if (bTyping) { Code.KeyClip(Vk, bShift, bCtrl); return; } if (bPresets && MCMenuKey::Presses(Vk)) { Take(Preset); return; } if (const int32 By = MCMenuKey::Way(Vk)) { int32& On = bPresets ? Preset : Row; On = List().Step(On, By); List().Show(On); }
}
