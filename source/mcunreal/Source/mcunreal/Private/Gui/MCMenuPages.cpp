#include "Gui/MCMenuPages.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Entity/MCBabyDims.h"
#include "Entity/MCEntityActor.h"
#include "Entity/MCEntityKeys.generated.h"
#include "Entity/MCEntityRender.h"
#include "Generated/MCItemIcons.generated.h"
#include "Gui/MCEffectIcons.h"
#include "Gui/MCEnchantScreen.h"
#include "Gui/MCGuiDraw.h"
#include "Gui/MCHud.h"
#include "Gui/MCItemDecor.h"
#include "Gui/MCItemProps.h"
#include "Gui/MCItemTooltip.h"
#include "Gui/MCStackFacts.h"
#include "Gui/MCMenuRules.h"
#include "Gui/MCPortrait.h"
#include "Gui/MCRichText.h"
#include "Gui/MCScreen.h"
#include "Gui/MCSmallScreens.h"
#include "Gui/MCTooltip.h"
#include "Gui/MCTooltipBox.h"
#include "Gui/MCWorldRepair.h"
#include "Gui/MCWidgets.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Net/MCConnection.h"
#include "Net/MCPackAtlas.h"
#include "Net/MCRecipeSync.h"
#include "Net/MCRegistryData.h"
#include "Net/MCServerPacks.h"
#include "Player/MCHand.h"
#include "Player/MCOwnBody.h"
#include "Player/MCUnrealPlayerController.h"
#include "Render/MCTextureUtil.h"
#include "Sound/MCSoundManager.h"
#include "World/MCEnvironment.h"
#include "World/MCItemModels.h"
#include "World/MCPackItems.h"

using FStack = FMCHudState::FSlot;
FString MCEntity_RegistryName(const TCHAR* Registry, int32 Id);

int32 MCMenu_Data(int32 Id, int32 Unknown) { const TMap<int32, int16>* All = GMCScr.ContainerData.Find(GMCScr.ContainerId); const int16* V = All ? All->Find(Id) : nullptr; return V ? *V : Unknown; }
bool MCMenu_Filled(int32 Slot) { const FStack* S = MCScreen_GetSlot(Slot); return S && S->Count > 0; }
int32 MCDye_Of(const FString& Name)
{
	static const TCHAR* const Names[] = { TEXT("white"), TEXT("orange"), TEXT("magenta"), TEXT("light_blue"), TEXT("yellow"), TEXT("lime"), TEXT("pink"), TEXT("gray"), TEXT("light_gray"), TEXT("cyan"), TEXT("purple"), TEXT("blue"), TEXT("brown"), TEXT("green"), TEXT("red"), TEXT("black") };
	for (int32 I = 0; I < UE_ARRAY_COUNT(Names); ++I) if (Name == Names[I]) return I; return -1;
}
void MCMenu_DrawStack(FMCGuiList& L, const FStack& S, int32 X, int32 Y, const FString& Count, int32 Seed, bool bInUse, bool bCarried, const FMCItemPop* Pop)
{
	if (S.ItemId < 0) return; const auto& E = S.Ext; const int32 Lasts = S.MaxDamage > 0 ? S.MaxDamage : S.ItemId < (int32)MCItemIcons::GItemCount ? MCItemIcons::GItemMaxDamage[S.ItemId] : 0; FString Name = MCItemModels::NameOf(S.ItemId); Name.RemoveFromStart(TEXT("minecraft:"));
	if (Pop) Pop->Apply(L); if (!MCItemBundle_Draw(L, S, X, Y)) L.Item(MCItemViewId(S, bInUse, GMCHand.UsedTicks()), X, Y, MCPackItem_With(MCItemModels::TintsOf(E.Dye, E.bHasPotion, E.PotionColor, E.FireworkExplosion, E.bFoil, E.BannerPatterns, E.BaseColor), S, bInUse, bCarried), Seed); if (Pop && Pop->bActive) Pop->Restore(L);
	MCItemTrim_Draw(L, S.ItemId, E.TrimMaterial, X, Y); int64 Full = 0, Of = 1; if (MCScr_IsBundleItem(S.ItemId)) for (const FMCHudState::FMCBundleSlotEntry& In : E.BundleItems) MCItemBundleEntryWeight(In, Full, Of);
	MCItemDecor_Draw(L, X, Y, S.Count, S.Damage, Lasts, GMCHud.Cooldowns.Percent(MCItemCooldownGroup(TEXT("minecraft:") + Name, MCItemCooldownPatchGroup(E.Patch)), GScrPartial), Count, (int32)Full, (int32)Of);
}
void FMCPageDraw::Tip(const FString& Words, int32 Width) const { TArray<FMCRichText> Lines; MCGui_Split(MCPlainText(Words), Width, Lines); MCTooltip_Draw(L, GMCScr.LastGuiW, GMCScr.LastGuiH, Mx, My, Lines, FString(), Lines.Num()); }
void FMCPageDraw::Tip(const FStack& Stack) const { TArray<FMCRichText> Lines; const int32 Head = MCItemTooltip_Wrap(Stack, Lines); MCTooltip_Draw(L, GMCScr.LastGuiW, GMCScr.LastGuiH, Mx, My, Lines, FString(), Head); }

namespace
{
FString NameIn(int32 Slot) { return MCMenu_Filled(Slot) ? MCItemModels::NameOf(MCScreen_GetSlot(Slot)->ItemId) : FString(); }
void Hand(bool bWorks) { MCGui_RequestCursor(bWorks ? EMCCursor::PointingHand : EMCCursor::NotAllowed); }

struct FList // rows that scroll inside a page, with a bar beside them
{
	FString Knob; int32 X, Y, W, H, Row, BarX, BarW, BarH, Rows = 0; double At = 0;
	int32 Most() const { return FMath::Max(0, Rows * Row - H); }
	int32 RowY(int32 I) const { return Y + I * Row - (int32)At; }
	bool Has(int32 PX, int32 PY) const { return PX >= X && PX < X + W && PY >= Y && PY < Y + H; }
	int32 RowAt(int32 PX, int32 PY) const { return Has(PX, PY) ? (PY - Y + (int32)At) / Row : -1; }
	void Fit(int32 InRows) { Rows = InRows; At = FMath::Clamp(At, 0.0, (double)Most()); }
	void Wheel(int32 PX, int32 PY, int32 Down) { if (PX >= X && PX < BarX + BarW && PY >= Y && PY < Y + H) At = FMath::Clamp(At + Down * Row, 0.0, (double)Most()); }
	void Begin(const FMCPageDraw& P) const { P.L.Clip(P.X + X, P.Y + Y, P.X + X + W, P.Y + Y + H); }
	void End(const FMCPageDraw& P)
	{
		P.L.Unclip(); const int32 Far = Most(); const bool bHeld = FMCBoxInput::PressedIn(P.X + BarX, P.Y + Y, P.X + BarX + BarW + 1, P.Y + Y + H); if (Far) FMCBoxInput::Bar(this, At, P.X + BarX, P.Y + Y, H, Far, BarH, BarW);
		P.Sprite(Knob + (Far ? TEXT("/scroller") : TEXT("/scroller_disabled")), BarX, Y + (Far ? (int32)At * (H - BarH) / Far : 0), BarW, BarH); if (P.On(BarX, Y, BarW + 1, H)) MCGui_RequestCursor(!Far ? EMCCursor::NotAllowed : bHeld ? EMCCursor::ResizeNS : EMCCursor::PointingHand);
	}
};

// ---- furnaces, brewing, crafter, grindstone, map table ----
struct FOven : FMCMenuPage
{
	FString Set; explicit FOven(const TCHAR* Name) : Set(Name) {}
	virtual void Under(const FMCPageDraw& P) override
	{
		const float Fire = MCMenu_Data(0), FireOf = MCMenu_Data(1) ? MCMenu_Data(1) : 200, Done = MCMenu_Data(2), DoneOf = MCMenu_Data(3);
		if (Fire > 0) P.Up(Set + TEXT("/lit_progress"), 56, 36, 14, 14, 1 + FMath::CeilToInt32(13 * FMath::Min(1.0f, Fire / FireOf))); if (DoneOf) P.Right(Set + TEXT("/burn_progress"), 79, 34, 24, 16, FMath::CeilToInt32(24 * FMath::Clamp(Done / DoneOf, 0.0f, 1.0f)));
	}
};
struct FBrewing : FMCMenuPage
{
	virtual void Under(const FMCPageDraw& P) override
	{
		const int32 Left = MCMenu_Data(0), Fuel = MCMenu_Data(1), Of = MCMenu_Data(2), FuelOf = MCMenu_Data(3); if (FuelOf > 0) P.Right(TEXT("brewing_stand/fuel_length"), 60, 44, 18, 4, FMath::Clamp(FMath::DivideAndRoundUp(18 * Fuel, FuelOf), 0, 18)); if (Left <= 0 || Of <= 0) return;
		static const int32 Rise[] = { 29, 24, 20, 16, 11, 6, 0 }; P.Down(TEXT("brewing_stand/brew_progress"), 97, 16, 9, 28, (int32)(28 * (1 - (float)Left / Of))); P.Up(TEXT("brewing_stand/bubbles"), 63, 14, 12, 29, Rise[Left / 2 % UE_ARRAY_COUNT(Rise)]);
	}
};
struct FCrafter : FMCMenuPage
{
	virtual bool Blocked(int32 Slot) const override { return Slot < 9 && MCMenu_Data(Slot) == 1; }
	virtual FString Empty(int32 Slot) const override { return Slot < 9 && !Blocked(Slot) && GMCScr.Carried.Count <= 0 ? MCLang(TEXT("gui.togglable_slot")) : FString(); }
	virtual void Under(const FMCPageDraw& P) override
	{
		for (int32 I = 0; I < 9; ++I) if (Blocked(I)) P.Sprite(TEXT("crafter/disabled_slot"), 25 + I % 3 * 18, 16 + I / 3 * 18, 18, 18); P.Sprite(MCMenu_Data(9) == 1 ? TEXT("crafter/powered_redstone") : TEXT("crafter/unpowered_redstone"), 97, 35, 16, 16);
	}
	virtual void Clicking(int32 Slot, int32 Button, int32 Input) override // an empty slot goes off with a click of the empty hand, and on again with a click or an item
	{
		if (Slot < 0 || Slot >= 9 || MCMenu_Filled(Slot) || (Input != 0 && Input != 2)) return; const bool bOff = Blocked(Slot); const int32 From = Button == 40 ? 45 : Button >= 0 && Button < 9 ? 36 + Button : -1;
		if (Input == 2 ? !bOff || From < 0 || GMCHudState.Inventory[From].Count <= 0 : !bOff && GMCScr.Carried.Count > 0) return;
		GMCScr.ContainerData.FindOrAdd(GMCScr.ContainerId).Add(Slot, bOff ? 0 : 1); GMCScr.Conn->SendContainerSlotStateChanged(Slot, GMCScr.ContainerId, bOff); MCSoundManager::PlayPlayer(TEXT("ui.button.click"), 0.4f, bOff ? 1.0f : 0.75f);
	}
};
struct FGrindstone : FMCMenuPage { virtual void Under(const FMCPageDraw& P) override { if ((MCMenu_Filled(0) || MCMenu_Filled(1)) && !MCMenu_Filled(2)) P.Sprite(TEXT("grindstone/error"), 92, 31, 28, 21); } };
struct FMapTable : FMCMenuPage
{
	virtual void Under(const FMCPageDraw& P) override
	{
		const FString Map = NameIn(0), With = NameIn(1); const EMCMapWork Work = With.EndsWith(TEXT("paper")) ? EMCMapWork::Grow : With.EndsWith(TEXT("glass_pane")) ? EMCMapWork::Lock : With.EndsWith(TEXT("map")) ? EMCMapWork::Copy : EMCMapWork::None;
		MCCartography_Draw(P.L, P.X, P.Y, Map.IsEmpty() ? -1 : MCScreen_GetSlot(0)->Ext.MapId, Map.EndsWith(TEXT("filled_map")), Work);
	}
};

// ---- the anvil ----
struct FAnvil : FMCMenuPage
{
	static constexpr int32 TooDear = 40; FString Seen;
	virtual int32 At(int32 PX, int32 PY) const override { return MCMenu_Filled(0) && PX >= 59 && PX < 169 && PY >= 20 && PY < 36 ? 0 : -1; }
	virtual void Press(int32) override { FMCEditBox& B = GMCScr.AnvilBox; if (!B.bEditable) return; B.bFocused = true; B.Click(GMCScr.CursorGuiX, false); }
	virtual void Tick() override // another item in the first slot: its name goes into the box
	{
		GMCHud.XpStart = GMCHudState.TickCount; const bool bHas = MCMenu_Filled(0); const FStack None, &In = bHas ? *MCScreen_GetSlot(0) : None; const FString Now = FString::Printf(TEXT("%d %d %d %s"), In.ItemId, In.Count, In.Damage, *In.CustomName); if (Now == Seen) return; Seen = Now;
		FMCEditBox& B = GMCScr.AnvilBox; B.MaxLength = 50; B.bBordered = false; B.bEditable = bHas; B.bFocused = bHas && (B.bFocused || !GMCScr.bKbFocus); B.Value = !bHas ? FString() : In.CustomName.IsEmpty() ? MCLang_ItemName(In.ItemId) : MCTextString(MCRichText_FromLegacy(In.CustomName, FMCTextRun())); B.Cursor = B.Highlight = B.Value.Len(); B.DisplayPos = 0; MCAnvil_NameChanged();
	}
	virtual void Under(const FMCPageDraw& P) override
	{
		const bool bLeft = MCMenu_Filled(0), bMade = MCMenu_Filled(2); if ((bLeft || MCMenu_Filled(1)) && !bMade) P.Sprite(TEXT("anvil/error"), 99, 45, 28, 21); P.Sprite(bLeft ? TEXT("anvil/text_field") : TEXT("anvil/text_field_disabled"), 59, 20, 110, 16);
		FMCEditBox& B = GMCScr.AnvilBox; B.X = P.X + 62; B.Y = P.Y + 24; B.W = 103; B.H = 12; B.Width = [](const FString& T) { return MCGui_Width(MCPlainText(T)); }; B.Draw(P.L, FPlatformTime::Seconds() * 1000); if (P.On(62, 24, B.W, B.H)) MCGui_RequestCursor(B.bEditable ? EMCCursor::IBeam : EMCCursor::NotAllowed);
		const int32 Cost = MCMenu_Data(0); const bool bFree = GMCScr.Conn && GMCScr.Conn->IsInstabuild(), bDear = Cost >= TooDear && !bFree; if (Cost <= 0 || (!bDear && !bMade)) return;
		const FMCRichText Line = MCPlainText(bDear ? MCLang(TEXT("container.repair.expensive")) : MCLang(TEXT("container.repair.cost"), { FString::FromInt(Cost) })); const int32 X = 166 - P.L.WidthOf(Line); P.L.Fill(P.X + X - 2, P.Y + 67, P.X + 168, P.Y + 79, 0x4F000000); P.L.String(Line, P.X + X, P.Y + 69, bDear || (!bFree && GMCHudState.XpLevel < Cost) ? (int32)0xFFFF6060 : (int32)0xFF80FF20);
	}
};

// ---- the enchanting table ----
struct FEnchanting : FMCMenuPage
{
	FMCEnchantScreen E;
	void Read() { for (int32 I = 0; I < 3; ++I) { E.Costs[I] = MCMenu_Data(I); E.Clue[I] = MCMenu_Data(4 + I, -1); E.ClueLevel[I] = MCMenu_Data(7 + I, -1); } E.Seed = MCMenu_Data(3); E.Lapis = MCMenu_Filled(1) ? MCScreen_GetSlot(1)->Count : 0; E.PlayerLevel = GMCHudState.XpLevel; E.bCreative = GMCScr.Conn && GMCScr.Conn->IsInstabuild(); }
	static FString Named(int32 Id, int32 Level)
	{
		const FString Name = GMCScr.Conn ? GMCScr.Conn->EntityStore.ResolveRegistryName(TEXT("minecraft:enchantment"), Id) : FString(); if (Name.IsEmpty()) return Name; if (MCReg_Find(TEXT("enchantment"), Name)) return MCTextString(MCReg_EnchantName(Id, Level));
		FString Key = TEXT("enchantment.") + (Name.Contains(TEXT(":")) ? Name : TEXT("minecraft:") + Name); Key.ReplaceInline(TEXT(":"), TEXT(".")); Key.ReplaceInline(TEXT("/"), TEXT(".")); return MCLang(*Key) + (Level == 1 && MCReg_EnchantMax(Name) == 1 ? FString() : TEXT(" ") + MCLang(*FString::Printf(TEXT("enchantment.level.%d"), Level)));
	}
	virtual int32 At(int32 PX, int32 PY) const override { return E.ButtonAt(0, 0, PX, PY); }
	virtual void Press(int32 I) override { Read(); if (MCMenu_Filled(0) && E.CanPress(I)) GMCScr.Conn->SendContainerButtonClick(GMCScr.ContainerId, I); }
	virtual void Tick() override { Read(); GMCHud.XpStart = GMCHudState.TickCount; const FStack* In = MCMenu_Filled(0) ? MCScreen_GetSlot(0) : nullptr; E.Tick(In != nullptr, In ? HashCombine(In->ItemId, HashCombine(In->Count, In->Damage)) : 0); }
	virtual void Under(const FMCPageDraw& P) override { Read(); E.Draw(P.L, P.X, P.Y, P.Mx, P.My); E.DrawBook(P.L, P.X, P.Y, P.Scale, P.Partial); if (const int32 I = E.ButtonAt(P.X, P.Y, P.Mx, P.My); I >= 0) Hand(E.CanPress(I)); }
	virtual void Over(const FMCPageDraw& P) override
	{
		const int32 I = E.ButtonAt(P.X, P.Y, P.Mx, P.My); if (I < 0) return; TArray<FMCRichText> Said, Lines; E.Tooltip(I, Named, Said); for (const FMCRichText& S : Said) { TArray<FMCRichText> Part; MCGui_SplitLine(S, 170, Part); Lines.Append(Part); }
		if (Lines.Num()) MCTooltip_Draw(P.L, GMCScr.LastGuiW, GMCScr.LastGuiH, P.Mx, P.My, Lines);
	}
};

// ---- stonecutter and loom: a grid to choose from ----
struct FChoices : FMCMenuPage
{
	static constexpr int32 Across = 4; FList List; int32 Cell, Count = 0; FString Sound;
	FChoices(FList InList, int32 InCell, const TCHAR* InSound) : List(MoveTemp(InList)), Cell(InCell), Sound(InSound) {}
	virtual void Refresh() = 0; virtual void Choice(const FMCPageDraw& P, int32 I, int32 X, int32 Y, bool bChosen, bool bOver) = 0;
	int32 Find(int32 PX, int32 PY) const { const int32 Row = List.RowAt(PX, PY), I = Row < 0 ? -1 : Row * Across + (PX - List.X) / Cell; return I < Count ? I : -1; }
	int32 Here(const FMCPageDraw& P) const { return Find(P.Mx - P.X, P.My - P.Y); }
	virtual int32 At(int32 PX, int32 PY) const override { const int32 I = Find(PX, PY); return I == MCMenu_Data(0, -1) ? -1 : I; }
	virtual void Press(int32 I) override { if (I < 0 || I >= Count) return; GMCScr.ContainerData.FindOrAdd(GMCScr.ContainerId).Add(0, I); MCMenu_ButtonResult(); MCSoundManager::PlayUi(Sound); GMCScr.Conn->SendContainerButtonClick(GMCScr.ContainerId, I); }
	virtual void Wheel(int32 PX, int32 PY, int32 Down) override { List.Wheel(PX, PY, Down); }
	virtual void Under(const FMCPageDraw& P) override
	{
		Refresh(); List.Fit(FMath::DivideAndRoundUp(Count, Across)); const int32 On = Here(P), Chosen = MCMenu_Data(0, -1); if (On >= 0) Hand(true); List.Begin(P);
		for (int32 I = (int32)List.At / List.Row * Across; I < Count && List.RowY(I / Across) < List.Y + List.H; ++I) Choice(P, I, List.X + I % Across * Cell, List.RowY(I / Across), I == Chosen, I == On); List.End(P);
	}
};
struct FStonecutter : FChoices
{
	TArray<int32> Makes; int32 Of = -2, Known = -1; FStonecutter() : FChoices({ TEXT("stonecutter"), 52, 15, 64, 54, 18, 119, 12, 15 }, 16, TEXT("ui.stonecutter.select_recipe")) {}
	virtual void Refresh() override { const int32 In = MCMenu_Filled(0) ? MCScreen_GetSlot(0)->ItemId : -1, Now = FMCRecipeSync::SyncGeneration(); if (In == Of && Now == Known) return; Of = In; Known = Now; Makes.Reset(); for (const FMCStonecutterEntry* E : FMCRecipeSync::StonecutterFor(In)) Makes.Add(E->ResultItemId); Count = Makes.Num(); List.At = 0; }
	virtual void Choice(const FMCPageDraw& P, int32 I, int32 X, int32 Y, bool bChosen, bool bOver) override { P.Sprite(bChosen ? TEXT("stonecutter/recipe_selected") : bOver ? TEXT("stonecutter/recipe_highlighted") : TEXT("stonecutter/recipe"), X, Y, 16, 18); P.L.Item(Makes[I], P.X + X, P.Y + Y + 1); }
	virtual void Over(const FMCPageDraw& P) override { if (const int32 I = Here(P); I >= 0) { FStack S; S.ItemId = Makes[I]; S.Count = 1; P.Tip(S); } }
	virtual void Press(int32 I) override { Refresh(); FChoices::Press(I); }
};
struct FLoom : FChoices
{
	static constexpr int32 MostLayers = 6; TArray<FString> Patterns; uint32 Known = 0; FMCPortrait Flag{ TEXT("mcloomflag") }; TUniquePtr<mcm::ModelPart> Cloth;
	FLoom() : FChoices({ TEXT("loom"), 60, 13, 56, 56, 14, 119, 12, 15 }, 14, TEXT("ui.loom.select_pattern")) {}
	virtual void Refresh() override
	{
		const FStack* By = MCMenu_Filled(2) ? MCScreen_GetSlot(2) : nullptr; const bool bReady = MCMenu_Filled(0) && MCMenu_Filled(1); const uint32 Now = HashCombine(GetTypeHash(By ? By->ItemId : -1), HashCombine(By ? FCrc::MemCrc32(By->Ext.Patch.GetData(), By->Ext.Patch.Num()) : 0, FMCRecipeSync::SyncGeneration() * 2 + bReady)) | 1;
		if (Now == Known) return; Known = Now; Patterns.Reset(); if (bReady) Patterns = FMCRecipeSync::LoomPatternsFor(By ? By->ItemId : -1, By ? &By->Ext.Patch : nullptr); Count = Patterns.Num();
	}
	virtual void Press(int32 I) override { Refresh(); FChoices::Press(I); }
	static FString Icon(const FString& Pattern) // the picture of a pattern as a texture of its own
	{
		static TMap<FString, FString> Made; static int32 For = -1; if (const int32 Now = MCReg_Version() * 1000 + MCPacks_Version(); For != Now) { For = Now; Made.Reset(); } if (const FString* Had = Made.Find(Pattern)) return *Had;
		FString& Name = Made.Add(Pattern); const FString File = MCReg_PatternTexture(Pattern, TEXT("banner")); TArray<uint8> Png, Bgra; int32 W = 0, H = 0; if (const FMCGPackTexture* Own = MCPackWorldTexture(TEXT("mob/") + File)) { W = Own->W; H = Own->H; Bgra = Own->BGRA; }
		else if (!FFileHelper::LoadFileToArray(Png, *(FPaths::ProjectContentDir() / TEXT("MCUnreal/Textures/mob") / File + TEXT(".png"))) || !MCDecodePngToBGRA(Png, W, H, Bgra)) return Name;
		TArray<FColor> Pixels; Pixels.SetNumUninitialized(W * H); FMemory::Memcpy(Pixels.GetData(), Bgra.GetData(), (SIZE_T)W * H * sizeof(FColor)); Name = TEXT("mcloomicon_") + Pattern.Replace(TEXT(":"), TEXT("_")).Replace(TEXT("/"), TEXT("_")); MCGui_SetPicture(Name, W, H, Pixels); return Name;
	}
	virtual void Choice(const FMCPageDraw& P, int32 I, int32 X, int32 Y, bool bChosen, bool bOver) override
	{
		P.Sprite(bChosen ? TEXT("loom/pattern_selected") : bOver ? TEXT("loom/pattern_highlighted") : TEXT("loom/pattern"), X, Y, 14, 14); const int32 BX = P.X + X + 4, BY = P.Y + Y + 2; P.L.Fill(BX, BY, BX + 5, BY + 10, (int32)0xFF474F52);
		if (const FString Pic = Icon(Patterns[I]); !Pic.IsEmpty()) { P.L.Texture(Pic, BX, BY, 0, 1, 5, 10, 64, 64); FMCGuiOp& Op = P.L.Ops.Last(); Op.UW = 21; Op.VH = 40; }
	}
	static TArray<TPair<int32, int32>> Layers(int32 Slot) { return MCStackFacts_Of(*MCScreen_GetSlot(Slot)).Banner; }
	virtual void Under(const FMCPageDraw& P) override
	{
		FChoices::Under(P); if (MCMenu_Filled(0) && Layers(0).Num() >= MostLayers) { P.Sprite(TEXT("loom/error"), 138, 52, 26, 26); return; } if (!MCMenu_Filled(3)) return;
		if (!Cloth && MCModels_Load()) if (auto It = mcm::Layers().find("standing_banner#flag"); It != mcm::Layers().end()) Cloth = MakeUnique<mcm::ModelPart>(It->second); if (!Cloth) return;
		const TArray<TPair<int32, int32>> On = Layers(3); FString Base = MCItemModels::NameOf(MCScreen_GetSlot(3)->ItemId); Base.RemoveFromStart(TEXT("minecraft:")); Base.RemoveFromEnd(TEXT("_banner")); const int32 Dye = FMath::Max(0, MCDye_Of(Base)); uint32 Stamp = Dye + 1; for (const auto& L : On) Stamp = HashCombine(Stamp, L.Key * 16 + L.Value);
		Flag.Stand(P.L, FIntRect(P.X + 141, P.Y + 8, P.X + 161, P.Y + 48), P.Scale, 16, 1.25f, 0, 0, Stamp, FVector3f::ZeroVector, [&](const FMCPose& Outer, const float*, FMCItemMeshes& Out)
		{
			FMCPose Hung = Outer; Hung.Translate(0, 0.25, 0); Cloth->resetPose(); for (auto& C : Cloth->Children) C->resetPose(); Cloth->getChild("flag")->xRot = -0.0025f * UE_PI; MCModel_Emit(*Cloth, Hung, FColor::White, 255, 0, Out.FindOrAdd(TEXT("mob/banner/banner_base"))); int32 Layer = 0;
			auto Dyed = [&](const FString& File, int32 Color) { MCModel_Emit(*Cloth, Hung, GMCDye[FMath::Clamp(Color, 0, 15)], 255, 0.0015 * ++Layer, Out.FindOrAdd(File)); }; Dyed(TEXT("mob/banner/base"), Dye);
			for (const auto& One : On) { const FString Name = MCEntity_RegistryName(TEXT("minecraft:banner_pattern"), One.Key), File = MCReg_PatternTexture(Name, TEXT("banner")); if (Layer <= 16 && !Name.IsEmpty() && MCReg_HasTexture(File)) Dyed(TEXT("mob/") + File + (Name.Contains(TEXT("gradient")) ? TEXT("|t") : TEXT("")), One.Value); } return true;
		});
	}
	virtual void Over(const FMCPageDraw& P) override { if (const int32 I = Here(P); I >= 0) { FString Dye = NameIn(1); Dye.RemoveFromStart(TEXT("minecraft:")); if (!Dye.RemoveFromEnd(TEXT("_dye"))) Dye = TEXT("white"); P.Tip(MCLang(*(MCReg_PatternKey(Patterns[I]) + TEXT(".") + Dye))); } }
};

// ---- the smithing table ----
struct FSmithing : FMCMenuPage
{
	FMCSmithingScreen Hints; TUniquePtr<FMCLivingVisual> Stand; FMCPortrait Shot{ TEXT("mcsmithstand") }; bool Wrong() const { return MCMenu_Data(0) != 0; }
	virtual void Tick() override { Hints.Tick(NameIn(0)); }
	virtual FString Empty(int32 Slot) const override
	{
		if (Slot == 0) return MCLang(TEXT("container.upgrade.missing_template_tooltip")); const FString Template = NameIn(0); if (Slot > 2 || Template.IsEmpty()) return FString();
		return MCLang(*FString::Printf(TEXT("item.minecraft.smithing_template.%s.%s_slot_description"), Template.EndsWith(TEXT("netherite_upgrade_smithing_template")) ? TEXT("netherite_upgrade") : TEXT("armor_trim"), Slot == 1 ? TEXT("base") : TEXT("additions")));
	}
	virtual void Under(const FMCPageDraw& P) override
	{
		if (Wrong()) P.Sprite(TEXT("smithing/error"), 65, 46, 28, 21); const bool Filled[] = { MCMenu_Filled(0), MCMenu_Filled(1), MCMenu_Filled(2) }; Hints.Draw(P.L, P.X, P.Y, Filled, P.Partial); if (!Stand) Stand = FMCLivingVisual::Create(TEXT("minecraft:armor_stand")); if (!Stand) return;
		FMCEntityRecord Figure; FMCMetaValue Arms; Arms.IntVal = 12; Figure.Metadata.Add(MCKey::ArmorStand::DATA_CLIENT_FLAGS, Arms); const FStack* Made = MCMenu_Filled(3) ? MCScreen_GetSlot(3) : nullptr; if (Made) { auto& On = Figure.Equip[FMCSmithingScreen::WornAt(Made->ItemId)]; On.ItemId = Made->ItemId; On.Count = Made->Count; } Stand->Tick(Figure);
		Shot.Stand(P.L, FIntRect(P.X + 121, P.Y + 20, P.X + 161, P.Y + 80), P.Scale, 25, 1, 180, 25, Made ? Made->ItemId * 131 + Made->Count : 0, FVector3f(210, 0, 25), [this](const FMCPose& Outer, const float* Turn, FMCItemMeshes& Out) { return Stand->EmitTo(Outer, 1, FVector2D(240, 240), Out, Turn); });
	}
	virtual void Over(const FMCPageDraw& P) override { if (Wrong() && P.On(64, 45, 30, 23)) P.Tip(MCLang(TEXT("container.upgrade.error_tooltip")), 115); }
};

// ---- the beacon ----
struct FBeacon : FMCMenuPage
{
	enum EPart { Second = 5, Double = 6, Yes = 7, No = 8, Parts = 9 }; struct FPart { int32 X, Y, Effect, Level; }; // Effect: its number on the wire; Level: how high the pyramid has to be
	static const FPart& Part(int32 I) { static const FPart All[Parts] = { { 53, 22, 0, 1 }, { 77, 22, 2, 1 }, { 53, 47, 10, 2 }, { 77, 47, 7, 2 }, { 65, 72, 4, 3 }, { 144, 47, 9, 4 }, { 168, 47, -1, 4 }, { 164, 107, -1, 0 }, { 190, 107, -1, 0 } }; return All[I]; }
	static int32 First() { return GMCScr.BeaconPrimary - 1; } static int32 Other() { return GMCScr.BeaconSecondary - 1; } static int32 EffectOf(int32 I) { return I == Double ? First() : Part(I).Effect; }
	static bool There(int32 I) { return I != Double || First() >= 0; } static bool Works(int32 I) { return There(I) && MCMenu_Data(0) >= Part(I).Level && (I != Yes || (First() >= 0 && MCMenu_Filled(0))); } static bool Chosen(int32 I) { return I < Yes && EffectOf(I) == (I < Second ? First() : Other()); }
	static int32 On(int32 PX, int32 PY) { for (int32 I = 0; I < Parts; ++I) if (const FPart& P = Part(I); There(I) && PX >= P.X && PX < P.X + 22 && PY >= P.Y && PY < P.Y + 22) return I; return -1; }
	virtual int32 At(int32 PX, int32 PY) const override { const int32 I = On(PX, PY); return I >= 0 && Works(I) ? I : -1; }
	virtual void Press(int32 I) override
	{
		if (!Works(I)) return; MCSoundManager::PlayUi(); if (I >= Yes) { if (I == Yes) GMCScr.Conn->SendSetBeacon(GMCScr.BeaconPrimary, GMCScr.BeaconSecondary); MCScreen_Close(true, GMCScr.Conn); return; }
		if (Chosen(I)) return; const int32 Code = EffectOf(I) + 1; if (I >= Second) GMCScr.BeaconSecondary = Code; else { GMCScr.BeaconPrimary = Code; if (GMCScr.BeaconSecondary != Code) GMCScr.BeaconSecondary = 0; }
	}
	static FString Said(int32 I) { if (I == Yes) return MCLang(TEXT("gui.done")); if (I == No) return MCLang(TEXT("gui.cancel")); const FMCEffectInfo* E = MCEffect_Info(EffectOf(I)); return E ? MCLang(*FString::Printf(TEXT("effect.minecraft.%s"), E->Name)) + (I == Double ? TEXT(" II") : TEXT("")) : FString(); }
	virtual void Under(const FMCPageDraw& P) override
	{
		static const TPair<const TCHAR*, int32> Pays[] = { { TEXT("netherite_ingot"), 20 }, { TEXT("emerald"), 41 }, { TEXT("diamond"), 63 }, { TEXT("gold_ingot"), 86 }, { TEXT("iron_ingot"), 108 } }; for (const auto& Pay : Pays) P.L.Item(MCItemModels::IdOf(Pay.Key), P.X + Pay.Value, P.Y + 109); const int32 Here = On(P.Mx - P.X, P.My - P.Y); if (Here >= 0) Hand(Works(Here));
		for (int32 I = 0; I < Parts; ++I)
		{
			if (!There(I)) continue; const FPart& Q = Part(I); P.Sprite(!Works(I) ? TEXT("beacon/button_disabled") : Chosen(I) ? TEXT("beacon/button_selected") : I == Here ? TEXT("beacon/button_highlighted") : TEXT("beacon/button"), Q.X, Q.Y, 22, 22);
			const FMCEffectInfo* E = I < Yes ? MCEffect_Info(EffectOf(I)) : nullptr; if (I >= Yes) P.Sprite(I == Yes ? TEXT("beacon/confirm") : TEXT("beacon/cancel"), Q.X + 2, Q.Y + 2, 18, 18); else if (E) P.L.Sprite(FString(TEXT("mob_effect/")) + E->Name, P.X + Q.X + 2, P.Y + Q.Y + 2, 18, 18);
		}
		P.L.Centered(MCPlainText(MCLang(TEXT("block.minecraft.beacon.primary"))), P.X + 62, P.Y + 10, -2039584); P.L.Centered(MCPlainText(MCLang(TEXT("block.minecraft.beacon.secondary"))), P.X + 169, P.Y + 10, -2039584);
	}
	virtual void Over(const FMCPageDraw& P) override { const int32 I = On(P.Mx - P.X, P.My - P.Y); if (I < 0) return; const FIntPoint Mouse(P.Mx, P.My); MCTooltip_For(P.L, GMCScr.LastGuiW, GMCScr.LastGuiH, { P.X + Part(I).X, P.Y + Part(I).Y, 22, 22 }, &Mouse, { MCPlainText(Said(I)) }); }
};

// ---- trading ----
struct FTrading : FMCMenuPage
{
	FList List{ TEXT("villager"), 5, 18, 88, 139, 20, 94, 6, 27 };
	static const FMCScrMerchantOffer* Now() { const int32 I = FMath::Max(0, GMCScr.MerchantSelected); return GMCScr.MerchantOffers.IsValidIndex(I) ? &GMCScr.MerchantOffers[I] : nullptr; }
	virtual int32 At(int32 PX, int32 PY) const override { const int32 I = List.RowAt(PX, PY); return I < GMCScr.MerchantOffers.Num() ? I : -1; }
	virtual void Wheel(int32 PX, int32 PY, int32 Down) override { List.Wheel(PX, PY, Down); }
	virtual bool Again() override { if (GMCScr.MerchantSelected < 0) return false; Press(GMCScr.MerchantSelected); return true; }
	virtual void Press(int32 I) override // what lies there goes back, then the price comes out of the inventory
	{
		if (!GMCScr.MerchantOffers.IsValidIndex(I)) return; GMCScr.MerchantSelected = I; MCSoundManager::PlayUi(); bool bRoom = true;
		for (int32 S = 0; S < 2 && bRoom; ++S) if (MCMenu_Filled(S)) { FStack& From = *MCScreen_GetSlot(S); FStack Rest = From; bRoom = MCMenu_MoveItemStackTo(Rest, 3, 39, true); if (bRoom) From = Rest.Count > 0 ? Rest : FStack(); }
		if (bRoom && !MCMenu_Filled(0) && !MCMenu_Filled(1)) { const FMCScrMerchantOffer& O = GMCScr.MerchantOffers[I]; Pay(0, O.CostA); if (O.bHasCostB) Pay(1, O.CostB); } MCMenu_SlotsChanged(); GMCScr.Conn->SendSelectTrade(I);
	}
	static void Pay(int32 Slot, const FStack& Cost)
	{
		FStack& To = *MCScreen_GetSlot(Slot);
		for (int32 I = 3; I < 39; ++I)
		{
			FStack& From = *MCScreen_GetSlot(I); if (From.Count <= 0 || !MCMenu_CostTest(Cost, From) || (To.Count > 0 && !MCMenu_SameItem(From, To))) continue; const int32 Most = MCMenu_MaxStack(From), Had = FMath::Max(0, To.Count), Take = FMath::Min(Most - Had, From.Count);
			To = From; To.Count = Had + Take; From.Count -= Take; if (From.Count <= 0) From = FStack(); if (To.Count >= Most) return;
		}
	}
	virtual void Under(const FMCPageDraw& P) override
	{
		const TArray<FMCScrMerchantOffer>& All = GMCScr.MerchantOffers; const FMCScrMerchantOffer* Mine = Now(); if (Mine && Mine->bOutOfStock) P.Sprite(TEXT("villager/out_of_stock"), 182, 35, 28, 21); List.Fit(All.Num()); const int32 Here = At(P.Mx - P.X, P.My - P.Y); if (Here >= 0) Hand(true); List.Begin(P);
		for (int32 I = (int32)List.At / List.Row; I < All.Num() && List.RowY(I) < List.Y + List.H; ++I)
		{
			const FMCScrMerchantOffer& O = All[I]; const int32 Y = List.RowY(I), Up = P.Y + Y + 1; P.L.Sprite(I == Here ? TEXT("widget/button_highlighted") : TEXT("widget/button"), P.X + 5, P.Y + Y, 88, 20); auto Put = [&](const FStack& S, int32 X, bool bOne = false) { MCMenu_DrawStack(P.L, S, P.X + X, Up, bOne && S.Count == 1 ? TEXT("1") : TEXT("")); };
			const int32 Price = MCMenu_Price(O); const bool bCut = Price != O.CostA.Count; Put(O.CostA, 10, bCut); if (bCut) { MCItemDecor_Draw(P.L, P.X + 24, Up, Price, 0, 0, 0, Price == 1 ? TEXT("1") : TEXT("")); P.Sprite(TEXT("villager/discount_strikethrough"), 17, Y + 13, 9, 2); }
			if (O.bHasCostB) Put(O.CostB, 40); P.Sprite(O.bOutOfStock ? TEXT("villager/trade_arrow_out_of_stock") : TEXT("villager/trade_arrow"), 60, Y + 4, 10, 9); Put(O.Result, 73);
		}
		List.End(P); Words(P); if (All.Num()) Skill(P, Mine);
	}
	static void Words(const FMCPageDraw& P)
	{
		const int32 Level = GMCScr.MerchantVillagerLevel; const FMCRichText Title = Level > 0 && Level <= 5 && GMCScr.MerchantShowProgress ? MCRichArgs(TEXT("merchant.title"), { GMCScr.Title, MCPlainText(MCLang(*FString::Printf(TEXT("merchant.level.%d"), Level))) }) : GMCScr.Title, Trades = MCPlainText(MCLang(TEXT("merchant.trades")));
		P.Text(Title, 187 - P.L.WidthOf(Title) / 2, 6); P.Text(Trades, 53 - P.L.WidthOf(Trades) / 2, 6);
	}
	static void Skill(const FMCPageDraw& P, const FMCScrMerchantOffer* Mine) // how far the villager is to its next level, and how far this trade would bring it
	{
		static const int32 Needs[] = { 0, 10, 70, 150, 250 }; constexpr int32 Wide = 102; const int32 Level = GMCScr.MerchantVillagerLevel, Xp = GMCScr.MerchantVillagerXp; if (!GMCScr.MerchantShowProgress || Level >= UE_ARRAY_COUNT(Needs)) return; P.Sprite(TEXT("villager/experience_bar_background"), 136, 16, Wide, 5);
		if (Level < 1 || Xp < Needs[Level - 1]) return; const float Each = (float)Wide / (Needs[Level] - Needs[Level - 1]); const int32 Full = FMath::Min((int32)(Each * (Xp - Needs[Level - 1])), Wide), More = Mine && !Mine->bOutOfStock && (MCMenu_Filled(0) || MCMenu_Filled(1)) ? Mine->Xp : 0;
		P.Right(TEXT("villager/experience_bar_current"), 136, 16, Wide, 5, Full); P.Right(TEXT("villager/experience_bar_result"), 136, 16, Wide, 5, FMath::Min((int32)(More * Each), Wide - Full), Full);
	}
	virtual void Over(const FMCPageDraw& P) override
	{
		if (const FMCScrMerchantOffer* Mine = Now(); Mine && Mine->bOutOfStock && GMCScr.MerchantCanRestock && P.On(185, 34, 24, 23)) P.Tip(MCLang(TEXT("merchant.deprecated"))); const int32 I = At(P.Mx - P.X, P.My - P.Y), X = P.Mx - P.X - 5; if (I < 0) return;
		const FMCScrMerchantOffer& O = GMCScr.MerchantOffers[I]; if (X < 20) { FStack S = O.CostA; S.Count = MCMenu_Price(O); P.Tip(S); } else if (X > 30 && X < 50 && O.bHasCostB) P.Tip(O.CostB); else if (X > 65) P.Tip(O.Result);
	}
};

// ---- the player and what they ride ----
struct FOwn : FMCMenuPage
{
	FMCPortrait Shot{ TEXT("mcinvport") };
	virtual void Under(const FMCPageDraw& P) override { MCMenu_DrawPlayer(P.L, Shot, FIntRect(P.X + 26, P.Y + 8, P.X + 75, P.Y + 78), P.Scale, 30); }
};
struct FMount : FMCMenuPage
{
	FMCPortrait Shot{ TEXT("mcmountport") }; const FMCEntityRecord* Animal() const { return GMCScr.Conn ? GMCScr.Conn->EntityStore.Find(GMCScr.MountEntityId) : nullptr; }
	virtual bool Off(int32 Slot) const override
	{
		if (Slot > 1) return false; const FMCEntityRecord* A = Animal(); if (!A) return true; FString Type = A->TypeName; Type.RemoveFromStart(TEXT("minecraft:")); auto Bit = [A](int32 Key, int32 Mask) { const FMCMetaValue* V = A->Metadata.Find(Key); return V && (V->IntVal & Mask) != 0; };
		const bool bGrown = A->Health() > 0 && !MCEntity_IsBaby(*A, Type), bLlama = Type.EndsWith(TEXT("llama")), bHorse = Type.EndsWith(TEXT("horse")); if (Type.EndsWith(TEXT("nautilus"))) return !bGrown || !Bit(MCKey::TamableAnimal::DATA_FLAGS_ID, 4); if (Slot == 1) return !bLlama && Type != TEXT("horse") && Type != TEXT("zombie_horse"); // the armour
		return bLlama || !(bHorse || (bGrown && (Type.StartsWith(TEXT("camel")) || Bit(MCKey::AbstractHorse::DATA_ID_FLAGS, 2))));                                                                                                                                                                                                                       // the saddle
	}
	virtual void Under(const FMCPageDraw& P) override
	{
		if (GMCScr.InventoryColumns > 0) P.L.SpriteRegion(TEXT("container/horse/chest_slots"), 90, 54, 0, 0, P.X + 79, P.Y + 17, GMCScr.InventoryColumns * 18, 54); for (int32 I = 0; I < 2; ++I) if (!Off(I)) P.Sprite(TEXT("slot"), 7, 17 + I * 18, 18, 18);
		const FMCEntityRecord* A = Animal(); const AMCUnrealPlayerController* Player = GEngine && GEngine->GameViewport && GEngine->GameViewport->GetWorld() ? Cast<AMCUnrealPlayerController>(GEngine->GameViewport->GetWorld()->GetFirstPlayerController()) : nullptr; AMCEntityActor* Body = A && Player ? Player->FindEntityActor(GMCScr.MountEntityId) : nullptr; FMCLivingVisual* Look = Body ? Body->GetVisual() : nullptr; if (!Look) return;
		const FMCMetaValue* Pose = A->Metadata.Find(MCKey::Entity::DATA_POSE); const float High = MCEntity_Box(*A).Y / A->Scale(); Shot.Watch(P.L, FIntRect(P.X + 26, P.Y + 18, P.X + 78, P.Y + 70), P.Scale, 17, 0.25f, FVector2D(GMCScr.CursorGuiX, GMCScr.CursorGuiY), High, High * 0.85f, (uint32)FMCEnvironment::Get().GetGameTime(), Pose && Pose->IntVal == 1, [Look](const FMCPose& Outer, const float* Turn, FMCItemMeshes& Out) { return Look->EmitTo(Outer, 1, FVector2D(240, 240), Out, Turn); });
	}
};
}

void MCMenu_DrawPlayer(FMCGuiList& L, FMCPortrait& Shot, const FIntRect& At, int32 Scale, float Size)
{
	const int32 Pose = MCOwnBody_Pose(); const bool bCrouch = Pose == 5, bFlat = Pose == 1 || Pose == 3; Shot.Watch(L, At, Scale, Size, 0.0625f, FVector2D(GMCScr.CursorGuiX, GMCScr.CursorGuiY), bCrouch ? 1.5f : bFlat ? 0.6f : 1.8f, bCrouch ? 1.27f : bFlat ? 0.4f : 1.62f, MCOwnBody_TickCount(), Pose == 1, [](const FMCPose& Outer, const float* Turn, FMCItemMeshes& Out) { return MCOwnBody_Portrait(Outer, Turn, Out); });
}
TSharedPtr<FMCMenuPage> MCMenu_PageFor(uint8 Kind)
{
	switch (Kind)
	{
	case MC_SCR_INVENTORY: return MakeShared<FOwn>();
	case MC_SCR_MOUNT: return MakeShared<FMount>();
	case MC_SCR_FURNACE: return MakeShared<FOven>(TEXT("furnace"));
	case MC_SCR_BLAST_FURNACE: return MakeShared<FOven>(TEXT("blast_furnace"));
	case MC_SCR_SMOKER: return MakeShared<FOven>(TEXT("smoker"));
	case MC_SCR_BREWING: return MakeShared<FBrewing>();
	case MC_SCR_CRAFTER: return MakeShared<FCrafter>();
	case MC_SCR_GRINDSTONE: return MakeShared<FGrindstone>();
	case MC_SCR_CARTOGRAPHY: return MakeShared<FMapTable>();
	case MC_SCR_ANVIL: return MakeShared<FAnvil>();
	case MC_SCR_ENCHANT: return MakeShared<FEnchanting>();
	case MC_SCR_STONECUTTER: return MakeShared<FStonecutter>();
	case MC_SCR_LOOM: return MakeShared<FLoom>();
	case MC_SCR_SMITHING: return MakeShared<FSmithing>();
	case MC_SCR_BEACON: return MakeShared<FBeacon>();
	case MC_SCR_MERCHANT: return MakeShared<FTrading>();
	default: return nullptr;
	}
}
