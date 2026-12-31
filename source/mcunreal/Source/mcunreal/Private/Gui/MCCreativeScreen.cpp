#include "Gui/MCCreativeScreen.h"
#include "Net/MCMods.h"
#include "Generated/MCItemIcons.generated.h"
#include "Gui/MCCreativeClicks.h"
#include "Gui/MCCreativeStacks.h"
#include "Gui/MCGuiDraw.h"
#include "Gui/MCHud.h"
#include "Gui/MCItemDecor.h"
#include "Gui/MCItemTooltip.h"
#include "Player/MCKeyNames.h"
#include "Gui/MCScreen.h"
#include "Gui/MCTooltip.h"
#include "Gui/MCWheel.h"
#include "Misc/Paths.h"
#include "Net/MCConnection.h"
#include "Net/MCProtocol.h"
#include "Net/MCTagFile.h"
#include "Net/MCTagStore.h"
#include "Player/MCOptions.h"
#include "World/MCItemModels.h"
#include "World/MCPackItems.h"

int32 MCBundle_ShownCount(int32 NumItems);

namespace MCCreativeUi
{
using FSlot = FMCHudState::FSlot; using FScreen = FMCCreativeScreen; constexpr int32 TabW = 26, TabH = 32, Bar = 36, Lines = 9; // Lines: so many hotbars can be saved
struct FTab { const TCHAR* Title; const TCHAR* Icon; int32 Row, Column; bool bRight; const TCHAR* Back; int32 X() const { return bRight ? 142 + (Column - 5) * 27 : Column * 27; } int32 Y() const { return Row ? 132 : -28; } };
const FTab Tabs[] = {
#define MC_TAB(Name, Title, Icon, Row, Column, Type, Right, Back) { TEXT(Title), TEXT(Icon), Row, Column, Right != 0, TEXT(Back) },
#define MC_ENTRY(Tab, Item)
#include "Generated/MCCreativeTabs.generated.inl"
#undef MC_TAB
#undef MC_ENTRY
};
static_assert(UE_ARRAY_COUNT(Tabs) == FScreen::NUM_TABS);
constexpr int32 OnPage = 10; // so many tabs of mods stand on a page, five above and five below; the four on the right stay
int32 AllTabs() { return FScreen::NUM_TABS + MCCreative_ModTabs().Num(); } int32 Pages() { return 1 + FMath::DivideAndRoundUp(MCCreative_ModTabs().Num(), OnPage); } int32 PageOf(int32 T) { return T < FScreen::NUM_TABS ? 0 : 1 + (T - FScreen::NUM_TABS) / OnPage; }
FTab TabOf(int32 T) { if (T < FScreen::NUM_TABS) return Tabs[T]; const int32 I = (T - FScreen::NUM_TABS) % OnPage; return { TEXT(""), TEXT(""), I / 5, I % 5, false, Tabs[FScreen::BUILDING_BLOCKS].Back }; }
FString TitleOf(int32 T) { return T < FScreen::NUM_TABS ? MCLang(Tabs[T].Title) : MCCreative_ModTabs()[T - FScreen::NUM_TABS].Title; }
bool Shows(int32 T, int32 Page, bool bOps) { return (T != FScreen::OP_BLOCKS || bOps) && (PageOf(T) == Page || (T < FScreen::NUM_TABS && Tabs[T].bRight)); }
int32 ArrowAt(FIntPoint M) { return Pages() < 2 || M.Y < 4 || M.Y >= 15 ? 0 : M.X >= 166 && M.X < 177 ? -1 : M.X >= 178 && M.X < 189 ? 1 : 0; } // to the page before, to the next
FIntPoint Corner(int32 W, int32 H) { return FIntPoint((W - FScreen::Wide) / 2, (H - FScreen::High) / 2); } bool Has(const FSlot& S) { return S.ItemId >= 0 && S.Count > 0; }
bool IsOut(FIntPoint M) { const bool bBars = (M.Y >= -28 && M.Y < -28 + TabH || M.Y >= 132 && M.Y < 132 + TabH) && (M.X >= 0 && M.X < 134 || M.X >= 142 && M.X < FScreen::Wide); return (M.X < 0 || M.Y < 0 || M.X >= FScreen::Wide || M.Y >= FScreen::High) && !bBars; }
bool Over(const FScreen::FPlace& P, FIntPoint M) { return M.X >= P.X - 1 && M.X < P.X + 17 && M.Y >= P.Y - 1 && M.Y < P.Y + 17; }

// The hotbars that were saved, one file for all worlds.
FString File() { return FPaths::ProjectSavedDir() / TEXT("hotbar.nbt"); }
void ToTag(FNbtTag& Out, const FSlot& S)
{
	FMCTagIn T(Out); if (!Has(S)) return; T.Text(TEXT("id"), *MCItemModels::NameOf(S.ItemId)); T.Whole(TEXT("count"), S.Count); if (S.Ext.Patch.Num()) T.Bytes(TEXT("mcunreal_patch"), S.Ext.Patch); if (!S.Damage && !S.MaxDamage && S.CustomName.IsEmpty()) return;
	FMCTagIn C(T.New(TEXT("components"), ENbtType::Compound)); if (S.Damage) C.Whole(TEXT("minecraft:damage"), S.Damage); if (S.MaxDamage) C.Whole(TEXT("minecraft:max_damage"), S.MaxDamage); if (!S.CustomName.IsEmpty()) C.Text(TEXT("minecraft:custom_name"), S.CustomName);
}
FSlot FromTag(const FNbtTag& T)
{
	FSlot S; auto Get = [](const FNbtTag& In, const TCHAR* Key, ENbtType Type) { const FNbtTag* V = In.Type == ENbtType::Compound ? In.Find(Key) : nullptr; return V && V->Type == Type ? V : nullptr; }; const FNbtTag* Id = Get(T, TEXT("id"), ENbtType::String); const int32 Item = Id ? MCItemModels::IdOf(Id->Str) : -1, N = T.Type == ENbtType::Compound ? T.GetInt(TEXT("count"), 1) : 0; if (Item < 0 || N < 1 || N > 99) return S; S.ItemId = Item; S.Count = N;
	if (const FNbtTag* C = Get(T, TEXT("components"), ENbtType::Compound)) { S.Damage = C->GetInt(TEXT("minecraft:damage"), S.Damage); S.MaxDamage = C->GetInt(TEXT("minecraft:max_damage"), S.MaxDamage); if (const FNbtTag* Name = Get(*C, TEXT("minecraft:custom_name"), ENbtType::String)) S.CustomName = Name->Str; } if (const FNbtTag* P = Get(T, TEXT("mcunreal_patch"), ENbtType::ByteArray)) S.Ext.Patch = P->ByteArray; return S;
}
using FBars = TStaticArray<TStaticArray<FSlot, Lines>, Lines>;
FBars& Saved()
{
	static FBars All; static bool bRead = false; if (!bRead) { bRead = true; FNbtTag Root; if (MCTag_Load(File(), Root)) for (int32 B = 0; B < Lines; ++B) if (const FNbtTag* G = Root.Find(*FString::FromInt(B)); G && G->Type == ENbtType::List && G->List.Num() == Lines) for (int32 I = 0; I < Lines; ++I) if (G->List[I]) All[B][I] = FromTag(*G->List[I]); } return All;
}
void Save() { FNbtTag Root; FMCTagIn T(Root); T.Whole(TEXT("DataVersion"), MCWire::World); for (int32 B = 0; B < Lines; ++B) { FNbtTag& G = T.New(*FString::FromInt(B), ENbtType::List); for (const FSlot& S : Saved()[B]) ToTag(*G.List.Add_GetRef(MakeUnique<FNbtTag>()), S); } MCTag_Save(File(), Root); }
bool IsFree(int32 B) { for (const FSlot& S : Saved()[B]) if (Has(S)) return false; return true; }
FString Said(const TCHAR* Key, const TCHAR* With, int32 B) // which keys to press
{
	auto Name = [](const FString& Of) { const FMCKeyMapping* K = GMCOptions.FindKey(*Of); return K ? MCKey_Say(K->Key.IsEmpty() ? K->DefaultKey : K->Key) : FString(); }; return MCLang(Key).Replace(TEXT("%1$s"), *Name(With)).Replace(TEXT("%2$s"), *Name(FString::Printf(TEXT("key.hotbar.%d"), B + 1)));
}

FIntPoint Weight(const FSlot& S) { int64 N = 0, D = 1; if (!MCScr_IsBundleItem(S.ItemId)) return FIntPoint(0, 0); for (const auto& E : S.Ext.BundleItems) MCItemBundleEntryWeight(E, N, D); return FIntPoint((int32)N, (int32)D); }
void Item(FMCGuiList& L, int32 X, int32 Y, const FSlot& S, int32 Count, int32 Seed, bool bHeld)
{
	const auto& E = S.Ext; L.Item(S.ItemId, X, Y, MCPackItem_With(MCItemModels::TintsOf(E.Dye, E.bHasPotion, E.PotionColor, E.FireworkExplosion, E.bFoil, E.BannerPatterns, E.BaseColor), S, false, bHeld), Seed); const FIntPoint W = Weight(S); const FString& Name = MCItemModels::NameOf(S.ItemId);
	const int32 Lasts = S.MaxDamage > 0 ? S.MaxDamage : MCItem_Wear(S.ItemId); MCItemDecor_Draw(L, X, Y, Count, S.Damage, Lasts, GMCHud.Cooldowns.Percent(MCItemCooldownGroup(Name.Contains(TEXT(":")) ? Name : TEXT("minecraft:") + Name, MCItemCooldownPatchGroup(E.Patch)), GScrPartial), FString(), W.X, W.Y);
}
int32 IconOf(int32 T) { static int32 Ids[FScreen::NUM_TABS]; static bool bFound = false; if (!bFound) { bFound = true; for (int32 I = 0; I < FScreen::NUM_TABS; ++I) Ids[I] = MCItemModels::IdOf(Tabs[I].Icon); } return Ids[T]; }
void DrawTab(FMCGuiList& L, FIntPoint At, int32 T, bool bOn) { const FTab B = TabOf(T); const int32 X = At.X + B.X(), Y = At.Y + B.Y(); L.Sprite(FString::Printf(TEXT("container/creative_inventory/tab_%s_%s_%d"), B.Row ? TEXT("bottom") : TEXT("top"), bOn ? TEXT("selected") : TEXT("unselected"), FMath::Clamp(B.Column, 0, 6) + 1), X, Y, TabW, TabH); const int32 Iy = Y + (B.Row ? 7 : 9); if (T >= FScreen::NUM_TABS) { const FSlot& I = MCCreative_ModTabs()[T - FScreen::NUM_TABS].Icon; if (Has(I)) Item(L, X + 5, Iy, I, 1, 0, false); } else if (IconOf(T) >= 0) L.Item(IconOf(T), X + 5, Iy); }
}
using namespace MCCreativeUi;

const TArray<FMCCreativeScreen::FPlace>& FMCCreativeScreen::Places() const
{
	static const TArray<FPlace> Picker = [] { TArray<FPlace> P; for (int32 I = 0; I < Grid + GridW; ++I) { const bool bOwn = I >= Grid; P.Add({ 9 + I % GridW * 18, bOwn ? 112 : 18 + I / GridW * 18, I, bOwn ? Bar + I - Grid : -1, bOwn ? CK_INV_SLOT : CK_CREATIVE_SLOT }); } return P; }();
	static const TArray<FPlace> Own = [] { TArray<FPlace> P; for (int32 I = 0; I < 4; ++I) P.Add({ 54 + I / 2 * 54, 6 + I % 2 * 27, 5 + I, 5 + I, CK_INV_SLOT }); for (int32 I = 0; I < 36; ++I) P.Add({ 9 + I % GridW * 18, I < 27 ? 54 + I / GridW * 18 : 112, 9 + I, 9 + I, CK_INV_SLOT }); P.Add({ 35, 20, 45, 45, CK_INV_SLOT }); P.Add({ 173, 112, 0, -1, CK_DESTROY_SLOT }); return P; }(); return Tab == INVENTORY_TAB ? Own : Picker;
}
const FMCCreativeScreen::FPlace* FMCCreativeScreen::PlaceOf(int32 Id) const { return Places().FindByPredicate([Id](const FPlace& P) { return P.Id == Id; }); }
const FMCHudState::FSlot* FMCCreativeScreen::StackAt(const FPlace& P) const { const FSlot* S = nullptr; if (P.Inv >= 0) S = &GMCHudState.Inventory[P.Inv]; else if (P.Kind == CK_CREATIVE_SLOT) if (const TArray<FSlot>& All = Shown(); All.IsValidIndex(P.Id + FirstRow() * GridW)) S = &All[P.Id + FirstRow() * GridW]; return S && Has(*S) ? S : nullptr; }
FMCCreativeScreen::FHit FMCCreativeScreen::HitTest(int32 Mx, int32 My, int32 GuiW, int32 GuiH) const
{
	const FIntPoint M = FIntPoint(Mx, My) - Corner(GuiW, GuiH); if (const int32 By = ArrowAt(M)) return { CK_PAGE, By, -1 }; for (int32 T = 0; T < AllTabs(); ++T) if (const FTab B = TabOf(T); Shows(T, Page, bOpTab) && M.X >= B.X() && M.X < B.X() + TabW && M.Y >= B.Y() && M.Y < B.Y() + TabH) return { CK_TAB, T, -1 }; for (const FPlace& P : Places()) if (Over(P, M)) return { P.Kind, -1, P.Id }; return FHit();
}

void FMCCreativeScreen::SelectTab(int32 T)
{
	if (T >= AllTabs()) T = BUILDING_BLOCKS; Tab = T; if (T >= NUM_TABS || !Tabs[T].bRight) Page = PageOf(T); QuickCraftSlots.Reset(); Search.Value.Empty(); Search.Cursor = Search.Highlight = Search.DisplayPos = 0; Search.bFocused = T == SEARCH; ScrollOffs = 0; FocusedCreativeSlot = -1; bTabAnimPending = true; if (T != HOTBAR) return; HotbarMenuItems.Reset();
	for (int32 B = 0; B < Lines; ++B) { const bool bFree = IsFree(B); for (int32 I = 0; I < Lines; ++I) { FSlot S = Saved()[B][I]; if (bFree && I == B) { S = FSlot(); S.ItemId = MCItemModels::IdOf(TEXT("paper")); S.Count = 1; S.CustomName = Said(TEXT("inventory.hotbarInfo"), TEXT("key.saveToolbarActivator"), B); } HotbarMenuItems.Add(S); } } // a paper says how to fill an empty one
}

void FMCCreativeScreen::Draw(FMCGuiList& L, int32 GuiW, int32 GuiH, int32 Mx, int32 My, double NowMs)
{
	if (bTabAnimPending) { TabAnimMs = NowMs; bTabAnimPending = false; } const FIntPoint At = Corner(GuiW, GuiH), M = FIntPoint(Mx, My) - At; L.Gradient(0, 0, GuiW, GuiH, 0xC0101010, 0xD0101010); for (int32 T = 0; T < AllTabs(); ++T) if (T != Tab && Shows(T, Page, bOpTab)) DrawTab(L, At, T, false); if (const FHit H = HitTest(Mx, My, GuiW, GuiH); ((H.Kind == CK_TAB && H.Tab != Tab) || H.Kind == CK_PAGE) && !GMCursorHidden) MCGui_RequestCursor(EMCCursor::PointingHand);
	const FTab Here = TabOf(Tab); L.Texture(Here.Back, At.X, At.Y, 0, 0, Wide, High); if (Tab != INVENTORY_TAB) L.Sprite(CanScroll() ? TEXT("container/creative_inventory/scroller") : TEXT("container/creative_inventory/scroller_disabled"), At.X + 175, At.Y + 18 + (int32)(95 * ScrollOffs), 12, 15); if (OnBar(M.X, M.Y)) MCGui_RequestCursor(!CanScroll() ? EMCCursor::NotAllowed : bScrolling ? EMCCursor::ResizeNS : EMCCursor::PointingHand);
	constexpr double Bounce = 750; const double Since = NowMs - TabAnimMs; const bool bBounce = Since >= 0 && Since < Bounce; if (bBounce) L.Pivot(At.X + Here.X() + TabW / 2, At.Y + Here.Y() + TabH / 2, 1, 1 + 0.1 * FMath::Sin(Since / Bounce * UE_DOUBLE_PI)); if (Shows(Tab, Page, bOpTab)) DrawTab(L, At, Tab, true); if (bBounce) L.Restore(); // a tab stretches a little when it opens
	if (Tab == SEARCH) { Search.X = At.X + 82; Search.Y = At.Y + 6; Search.W = 80; Search.H = 9; Search.MaxLength = 50; Search.bBordered = false; Search.Width = [](const FString& S) { return MCGui_Width(MCPlainText(S)); }; Search.Draw(L, NowMs); if (!GMCursorHidden && M.X >= 82 && M.X < 162 && M.Y >= 6 && M.Y < 15) MCGui_RequestCursor(Search.bEditable ? EMCCursor::IBeam : EMCCursor::NotAllowed); }
	if (Tab != INVENTORY_TAB) L.String(MCPlainText(TitleOf(Tab)), At.X + 8, At.Y + 6, 0xFF404040, false);
	if (Pages() > 1) for (const int32 By : { -1, 1 }) { const bool bCan = Page + By >= 0 && Page + By < Pages(); L.String(MCPlainText(By < 0 ? TEXT("<") : TEXT(">")), At.X + (By < 0 ? 169 : 181), At.Y + 6, !bCan ? 0xFFA0A0A0 : ArrowAt(M) == By ? 0xFF2020C0 : 0xFF404040, false); }

	const FSlot& Hand = GMCHudState.CarriedItem; const bool bShare = bQuickCrafting && QuickCraftSlots.Num() > 1 && Has(Hand); int32 Left = Hand.Count; for (const FPlace& P : Places())
	{
		const int32 X = At.X + P.X, Y = At.Y + P.Y; const bool bOn = Over(P, M) || (bKeyboardFocus && P.Id == FocusedCreativeSlot); const FSlot* S = StackAt(P); if (bOn) L.Sprite(TEXT("container/slot_highlight_back"), X - 4, Y - 4, 24, 24);
		if (bShare && P.Inv >= 0 && QuickCraftSlots.Contains(P.Id)) { const int32 Had = S ? S->Count : 0, Now = FMath::Min(Had + MCCreative_Share(QuickCraftType, Hand, QuickCraftSlots.Num()), MCCreative_Room(P.Inv, Hand)); if (QuickCraftType != 2) Left -= Now - Had; L.Fill(X, Y, X + 16, Y + 16, 0x80FFFFFF); Item(L, X, Y, Hand, Now, P.X + P.Y * Wide, false); }
		else if (S) Item(L, X, Y, *S, S->Count, P.X + P.Y * Wide, false); else if (Tab == INVENTORY_TAB && (P.Id == 45 || (P.Id >= 5 && P.Id <= 8))) { static const TCHAR* const Kinds[] = { TEXT("helmet"), TEXT("chestplate"), TEXT("leggings"), TEXT("boots"), TEXT("shield") }; L.Sprite(FString(TEXT("container/slot/")) + Kinds[FMath::Min(P.Id - 5, 4)], X, Y, 16, 16); }
		if (bOn) L.Sprite(TEXT("container/slot_highlight_front"), X - 4, Y - 4, 24, 24);
	}
	if (Has(Hand)) Item(L, Mx - 8, My - 8, Hand, Left, 0, true);
}

void FMCCreativeScreen::DrawTooltip(FMCGuiList& L, int32 GuiW, int32 GuiH, int32 Mx, int32 My)
{
	auto Show = [&](const TArray<FMCRichText>& Text, const FMCBundleView* In = nullptr) { TArray<FMCRichText> All; int32 Head = 0; for (const FMCRichText& T : Text) { TArray<FMCRichText> R; MCGui_SplitLine(T, 170, R); if (!Head) Head = R.Num(); All.Append(R); } if (!All.Num()) return; if (In) MCTooltip_DrawBundle(L, GuiW, GuiH, Mx, My, All, *In, FString(), Head); else MCTooltip_Draw(L, GuiW, GuiH, Mx, My, All, FString(), Head); };
	const FHit H = HitTest(Mx, My, GuiW, GuiH); if (H.Kind == CK_TAB) { Show({ MCPlainText(TitleOf(H.Tab)) }); return; } if (H.Kind == CK_PAGE) { Show({ MCPlainText(FString::Printf(TEXT("%d / %d"), Page + 1, Pages())) }); return; } if (H.Kind == CK_DESTROY_SLOT) { Show({ MCPlainText(MCLang(TEXT("inventory.binSlot"))) }); return; } const FPlace* P = H.IsSlot() ? PlaceOf(H.Slot) : nullptr; const FSlot* S = P ? StackAt(*P) : nullptr; if (!S || Has(GMCHudState.CarriedItem)) return;
	const bool bGrid = P->Inv < 0, bMixed = Tab == HOTBAR || Tab == SEARCH || Tab == INVENTORY_TAB; TArray<FMCRichText> Text = MCItemTooltip_Lines(*S, GMCOptions.Get(TEXT("advancedItemTooltips")) != 0, bGrid);
	if (Text.Num() && (bMixed || !bGrid)) // which tabs it is in, and which tags were searched for
	{
		auto Add = [&Text](const FString& Line, int32 Ink, int32 At) { FMCRichText T = MCPlainText(Line); for (FMCTextRun& R : T) { R.bHasColor = true; R.Color = Ink; } Text.Insert(T, At); }; if (Tab == SEARCH && bGrid) for (const FString& Tag : MCCreative_VisibleTags(Search.Value)) if (GMCTags.Has(TEXT("minecraft:item"), Tag, S->ItemId)) Add(TEXT("#") + Tag, 0xAA00AA, 1);
		int32 At = 1; for (int32 T = 0; T < AllTabs(); ++T) if (T != SEARCH && T != HOTBAR && T != INVENTORY_TAB && (T != OP_BLOCKS || bOpTab) && MCCreative_Holds(T, *S)) Add(TitleOf(T), 0x5555FF, At++);
	}
	if (!MCScr_IsBundleItem(S->ItemId)) { Show(Text); return; } FMCBundleView V; for (const auto& E : S->Ext.BundleItems) V.Items.Emplace(E.ItemId, E.Count); V.Selected = S->Ext.BundleSelected; const FIntPoint W = Weight(*S); V.WeightNum = W.X; V.WeightDen = W.Y; Show(Text, &V);
}

void FMCCreativeScreen::Do(int32 SlotId, int32 Button, EClickInput Input, bool bOut)
{
	const FPlace* P = PlaceOf(SlotId); if (Tab == HOTBAR && P && P->Kind == CK_CREATIVE_SLOT) if (const int32 I = SlotId + FirstRow() * GridW; I / GridW < Lines && I / GridW == I % GridW && IsFree(I / GridW)) return; // the paper stays
	if (Input == CI_QUICK_MOVE) { const FSlot* S = P ? StackAt(*P) : nullptr; LastQuickMovedItem = S ? S->ItemId : -1; } FCall& C = Calls.AddDefaulted_GetRef(); C.SlotId = SlotId; C.Button = Button; C.Input = Input; C.bOutside = bOut; if (Input == CI_SPREAD) C.Over = QuickCraftSlots;
}
FMCCreativeScreen::EClickKind FMCCreativeScreen::Click(int32 Mx, int32 My, int32 Button, bool bShift, bool bCtrl, bool bDouble, int32 GuiW, int32 GuiH) // bCtrl: the button that copies
{
	const FIntPoint M = FIntPoint(Mx, My) - Corner(GuiW, GuiH); if (Button == 0 && !bCtrl && OnBar(M.X, M.Y)) { bScrolling = CanScroll(); return CK_SCROLLER; } const FHit H = HitTest(Mx, My, GuiW, GuiH); const int32 Id = H.IsSlot() ? H.Slot : -1; bDoubleClick = bDouble && Id >= 0 && Id == LastClickSlot; LastClickSlot = Id; bSkipNextRelease = false; if (H.Kind == CK_TAB) { SelectTab(H.Tab); return CK_TAB; } if (H.Kind == CK_PAGE) { if (const int32 To = Page + H.Tab; To >= 0 && To < Pages()) SelectTab(To ? NUM_TABS + (To - 1) * OnPage : 0); return CK_TAB; }
	if (Tab == SEARCH && M.X >= 82 && M.X < 162 && M.Y >= 6 && M.Y < 15) { Search.bFocused = true; Search.Click(Mx, bShift); return CK_NONE; } bKeyboardFocus = Search.bFocused = false; if (H.Kind == CK_CREATIVE_SLOT) FocusedCreativeSlot = Id; const bool bOut = IsOut(M); if (bQuickCrafting || (Id < 0 && !bOut)) return CK_NONE;
	const int32 With = bCtrl ? 1 : Button; if (Has(GMCHudState.CarriedItem)) { bQuickCrafting = true; QuickCraftButton = With; QuickCraftSlots.Reset(); QuickCraftType = bCtrl ? 2 : Button == 1 ? 1 : 0; return CK_NONE; } bSkipNextRelease = true; Do(bOut ? Outside : Id, With, bCtrl ? CI_CLONE : bOut ? CI_THROW : bShift ? CI_QUICK_MOVE : CI_PICKUP, bOut); return bOut ? CK_OUTSIDE : H.Kind;
}
FMCCreativeScreen::EClickKind FMCCreativeScreen::Release(int32 Mx, int32 My, int32 Button, bool bShift, bool bCtrl, int32 GuiW, int32 GuiH)
{
	const bool bOut = IsOut(FIntPoint(Mx, My) - Corner(GuiW, GuiH)); const FHit H = HitTest(Mx, My, GuiW, GuiH); const int32 With = bCtrl ? 1 : Button, Id = bOut ? Outside : H.IsSlot() ? H.Slot : -1; const EClickKind Kind = bOut ? CK_OUTSIDE : H.Kind; if (Button == 0) { bScrolling = false; if (!bOut && Tab == SEARCH) Search.bFocused = true; }
	if (bDoubleClick && With == 0 && H.Kind == CK_INV_SLOT) { bDoubleClick = bQuickCrafting = false; if (!bShift) Do(Id, 0, CI_PICKUP_ALL); else if (const int32 Item = LastQuickMovedItem; Item >= 0) for (const FPlace& P : Places()) if (const FSlot* S = P.Inv >= 0 ? StackAt(P) : nullptr; S && S->ItemId == Item) Do(P.Id, 0, CI_QUICK_MOVE); return Kind; } // twice with Shift: all of that kind
	if (bQuickCrafting && QuickCraftButton != With) { bQuickCrafting = false; QuickCraftSlots.Reset(); bSkipNextRelease = true; return CK_NONE; } if (bSkipNextRelease) { bSkipNextRelease = false; return CK_NONE; } // another button breaks a drag off
	if (bQuickCrafting && QuickCraftSlots.Num()) { Do(Outside, QuickCraftType, CI_SPREAD); QuickCraftSlots.Reset(); } else if (Has(GMCHudState.CarriedItem)) Do(Id, With, bCtrl ? CI_CLONE : bShift && !bOut ? CI_QUICK_MOVE : CI_PICKUP, bOut); bQuickCrafting = false; return Kind;
}
void FMCCreativeScreen::Drag(int32 Mx, int32 My, int32 GuiW, int32 GuiH)
{
	if (bScrolling) { ScrollOffs = FMath::Clamp((My - Corner(GuiW, GuiH).Y - 18 - 7.5f) / 97, 0.0f, 1.0f); return; } const FSlot& Hand = GMCHudState.CarriedItem; if (!bQuickCrafting || bDoubleClick || !Has(Hand) || (QuickCraftType != 2 && Hand.Count <= QuickCraftSlots.Num())) return; const FHit H = HitTest(Mx, My, GuiW, GuiH); if (H.Kind != CK_INV_SLOT) return;
	const FPlace* P = PlaceOf(H.Slot); const FSlot* S = StackAt(*P); if (MCCreative_MayLie(P->Inv, Hand) && (!S || (S->ItemId == Hand.ItemId && S->Ext.Patch == Hand.Ext.Patch))) QuickCraftSlots.AddUnique(H.Slot);
}

bool FMCCreativeScreen::WheelBundle(int32 Mx, int32 My, double X, double Y, int32 GuiW, int32 GuiH) // chooses what comes out of a bundle first
{
	const FHit H = HitTest(Mx, My, GuiW, GuiH); const FPlace* P = H.IsSlot() ? PlaceOf(H.Slot) : nullptr; FSlot* S = P ? const_cast<FSlot*>(StackAt(*P)) : nullptr; const int32 N = S && MCScr_IsBundleItem(S->ItemId) ? MCBundle_ShownCount(S->Ext.BundleItems.Num()) : 0; if (N <= 0) return false; static FMCScrollWheel Hand; const int32 By = FMCScrollWheel::Turn(Hand.Add(X, Y)); if (!By) return true;
	int32& Now = S->Ext.BundleSelected; const int32 Had = Now; Now = ((FMath::Max(-1, Had - FMath::Sign(By)) % N) + N) % N; if (Now != Had && P->Inv >= 0 && GMCScr.Conn) { constexpr int32 SelectInBundle = 3; FMCWriter W; W.WriteVarInt(P->Inv); W.WriteVarInt(Now); GMCScr.Conn->SendPlayPacket(SelectInBundle, W.Data); } return true;
}
void FMCCreativeScreen::Scroll(int32, int32, double ScrollY, int32, int32) { if (CanScroll()) Wheel(ScrollY); }

bool FMCCreativeScreen::Swap(int32 With, const FHit& At) { const int32 Id = At.IsSlot() ? At.Slot : bKeyboardFocus ? FocusedCreativeSlot : -1; if (Id < 0 || Has(GMCHudState.CarriedItem)) return false; Do(Id, With, CI_SWAP); return true; }
bool FMCCreativeScreen::Key(int32 Key, bool bCtrl, int32 Mx, int32 My, int32 GuiW, int32 GuiH)
{
	bIgnoreTextInput = false; const FHit H = HitTest(Mx, My, GuiW, GuiH); const FPlace* P = H.IsSlot() ? PlaceOf(H.Slot) : nullptr; const bool bHere = P && StackAt(*P); const int32 With = Key >= EK_DIGIT_1 && Key <= EK_DIGIT_9 ? Key - EK_DIGIT_1 : Key == EK_OFFHAND ? Offhand : -1;
	if (Tab == SEARCH) { if (With >= 0 && (bHere || H.Kind != CK_CREATIVE_SLOT) && Swap(With, H)) return bIgnoreTextInput = true; } else if (Key == EK_CHAT) { SelectTab(SEARCH); return bIgnoreTextInput = true; } if (bCtrl && With >= 0 && With != Offhand) { SelectTab(FMath::Min(With, 6)); return true; } if (CapturesInput()) return true;
	if ((Key == EK_UP || Key == EK_DOWN) && Tab != INVENTORY_TAB) // rows roll by before the edge is reached
	{
		bKeyboardFocus = true; int32& F = FocusedCreativeSlot; if (F < 0) { F = 0; return true; } const int32 Row = F / GridW, By = Key == EK_DOWN ? 1 : -1; const float Had = ScrollOffs; if (CanScroll() && Row < GridH && (By > 0 ? Row >= 3 : Row < 2)) Wheel(-By); if (ScrollOffs == Had && Row + By >= 0 && Row + By <= GridH) F += By * GridW; return true;
	}
	if (With >= 0) { Swap(With, H); return true; } const int32 Id = bHere ? H.Slot : bKeyboardFocus ? FocusedCreativeSlot : -1; if (Id < 0 || (Key != EK_PICK && Key != EK_DROP)) return false; if (Key == EK_PICK) Do(Id, 0, CI_CLONE); else Do(Id, bCtrl, CI_THROW); return true;
}
bool FMCCreativeScreen::Char(uint16 C) { if (bIgnoreTextInput || !CapturesInput()) return false; const FString Had = Search.Value; Search.Char((TCHAR)C); if (Search.Value != Had) ScrollOffs = 0; return true; }

void FMCCreativeScreen::HotbarLoadOrSave(int32 B, bool bLoad, bool bSave)
{
	if (B < 0 || B >= Lines) return; if (bLoad) { for (int32 I = 0; I < Lines; ++I) { GMCHudState.Inventory[Bar + I] = Saved()[B][I]; if (GMCScr.Conn) GMCScr.Conn->SendSetCreativeModeSlot((int16)(Bar + I), Saved()[B][I]); } return; }
	if (!bSave) return; for (int32 I = 0; I < Lines; ++I) Saved()[B][I] = GMCHudState.Inventory[Bar + I]; Save(); GMCHud.Titles.SetActionBar(MCPlainText(Said(TEXT("inventory.hotbarSaved"), TEXT("key.loadToolbarActivator"), B)), false);
}
