#include "Gui/MCRecipeBookPanel.h"
#include "Player/MCPhysics.h"
#include "Gui/MCGuiDraw.h"
#include "Gui/MCItemDecor.h"
#include "Gui/MCItemTooltip.h"
#include "Gui/MCRowList.h"
#include "Gui/MCScreen.h"
#include "Gui/MCTooltip.h"
#include "Gui/MCWidgets.h"
#include "Net/MCConnection.h"
#include "Net/MCServerPacks.h"
#include "Net/MCTagStore.h"
#include "World/MCItemModels.h"

namespace
{
struct FTab { int32 Id; const TCHAR* A; const TCHAR* B; }; const TArray<FTab>& TabsOf(int32 Book) // the numbers of the tabs as the server knows them; the pictures on them
{
	static const TArray<FTab> All[] = { { { 2, TEXT("iron_axe"), TEXT("golden_sword") }, { 0, TEXT("bricks"), nullptr }, { 3, TEXT("lava_bucket"), TEXT("apple") }, { 1, TEXT("redstone"), nullptr } }, { { 4, TEXT("porkchop"), nullptr }, { 5, TEXT("stone"), nullptr }, { 6, TEXT("lava_bucket"), TEXT("emerald") } }, { { 7, TEXT("redstone_ore"), nullptr }, { 8, TEXT("iron_shovel"), TEXT("golden_leggings") } }, { { 9, TEXT("porkchop"), nullptr } } }; return All[Book];
}
const FString& WordsOf(int32 Item) // all that its tooltip says, to search in
{
	static TMap<int32, FString> Known; static int32 Language = -1; if (Language != GMCServerPackLangVersion) { Known.Reset(); Language = GMCServerPackLangVersion; } if (const FString* W = Known.Find(Item)) return *W; FMCHudState::FSlot S; S.ItemId = Item; S.Count = 1; FString W; for (const FMCRichText& T : MCItemTooltip_Lines(S, false, false)) W += MCTextString(T).ToLower() + TEXT("\n"); return Known.Add(Item, MoveTemp(W));
}
bool Matches(const FMCRecipe& E, const FString& Want) { const int32 Item = E.Result.First(); if (Want.IsEmpty() || Item < 0) return Want.IsEmpty(); FString Space, Path; if (!Want.Split(TEXT(":"), &Space, &Path)) return WordsOf(Item).Contains(Want); Path.TrimStartAndEndInline(); return FString(TEXT("minecraft")).Contains(Space.TrimStartAndEnd()) && (MCItemModels::NameOf(Item).Contains(Path) || WordsOf(Item).Contains(Path)); }
bool Enough(const FMCRecipe& E, const TArray<FMCStackPair>& Have, TMap<FString, TArray<int32>>& Tagged) // is there an item for every need? A need that finds its items taken makes another one look again
{
	TArray<TArray<int32>> Can; for (const FMCChoice& C : E.Costs)
	{
		TArray<int32>& In = Can.AddDefaulted_GetRef(); for (const FMCChoice::FPart& P : C.Parts) { if (P.Tag.IsEmpty()) { for (int32 I = 0; I < Have.Num(); ++I) if (Have[I].Key == P.Item) In.Add(I); continue; } TArray<int32>* T = Tagged.Find(P.Tag); if (!T) { T = &Tagged.Add(P.Tag); const TArray<int32>* Ids = GMCTags.Find(TEXT("minecraft:item"), P.Tag); for (int32 I = 0; Ids && I < Have.Num(); ++I) if (Ids->Contains(Have[I].Key)) T->Add(I); } In.Append(*T); } if (!In.Num()) return false;
	}
	TArray<TArray<int32>> Users; Users.SetNum(Have.Num()); TSet<int32> Tried; TFunction<bool(int32)> Find = [&](int32 Need) { for (const int32 I : Can[Need]) { bool bHad; Tried.Add(I, &bHad); if (bHad) continue; if (Users[I].Num() < Have[I].Value) { Users[I].Add(Need); return true; } for (int32 U = 0; U < Users[I].Num(); ++U) if (Find(Users[I][U])) { Users[I][U] = Need; return true; } } return false; };
	for (int32 N = 0; N < Can.Num(); ++N) { Tried.Reset(); if (!Find(N)) return false; } return Can.Num() > 0;
}
float Wobble(int32 Left) { return 1 + 0.1f * FMath::Sin(Left / 15.0f * UE_PI); } FString Lit(const FString& Sprite, bool bOn) { return bOn ? Sprite + TEXT("_highlighted") : Sprite; }
}
void FMCRecipeBookPanel::Begin(EBook InBook, int32 InW, int32 InH) { *this = FMCRecipeBookPanel(); Book = InBook; GridW = InW; GridH = InH; bOpen = FMCRecipeBook::Setting(Book).bOpen; }
void FMCRecipeBookPanel::Tell(bool bNowOpen, bool bOnly) { FMCRecipeBook::Set(Book, { bNowOpen, bOnly }); if (!GMCScr.Conn) return; FMCWriter W; W.WriteVarInt(Book); W.WriteBool(bNowOpen); W.WriteBool(bOnly); GMCScr.Conn->SendPlayPacket(0x2F, W.Data); }
void FMCRecipeBookPanel::Show(bool bNow) { bOpen = bNow; More.Reset(); Focus = -1; Tell(bNow, Only()); }
bool FMCRecipeBookPanel::Escape() { if (!bOpen || GMCPlayer.bSpectator) return false; if (More.Num()) { More.Reset(); return true; } if (bNarrow) Show(false); return bNarrow; }
bool FMCRecipeBookPanel::Search() { if (!bOpen || SearchBox.bFocused || More.Num()) return false; return SearchBox.bFocused = true; }

void FMCRecipeBookPanel::Count() // which recipes the things at hand are enough for
{
	TMap<int32, int32> Now; auto Take = [&Now](const FMCHudState::FSlot* S) { if (S && S->Count > 0 && S->ItemId >= 0 && !S->Damage && S->CustomName.IsEmpty()) Now.FindOrAdd(S->ItemId) += S->Count; }; for (int32 I = 9; I < 46; ++I) Take(&GMCHudState.Inventory[I]); for (int32 I = GridW ? 1 : 0; I <= (GridW ? GridW * GridH : 2); ++I) Take(MCScreen_GetSlot(I));
	if (KnownVersion == FMCRecipeBook::Version() && Now.OrderIndependentCompareEqual(Had)) return; const bool bNews = KnownVersion != FMCRecipeBook::Version(); KnownVersion = FMCRecipeBook::Version(); Had = Now; Doable.Reset(); TArray<FMCStackPair> Have; for (const auto& S : Now) Have.Emplace(S.Key, S.Value); TMap<FString, TArray<int32>> Tagged; TSet<int32> Used; Used.Add(-1);
	for (const FMCRecipe& E : FMCRecipeBook::All()) if (E.Fits(GridW, GridH)) { Used.Add(E.Tab); if (Enough(E, Have, Tagged)) Doable.Add(E.Id); } Tabs = { -1 }; for (const FTab& T : TabsOf(Book)) if (Used.Contains(T.Id)) Tabs.Add(T.Id); if (!Tabs.Contains(Tab)) Tab = -1; if (bNews) for (const FMCRecipe& E : FMCRecipeBook::All()) if (FMCRecipeBook::IsNew(E.Id) && E.Fits(GridW, GridH) && (!Only() || Doable.Contains(E.Id))) TabBounce.Add(E.Tab, Bounce);
}
void FMCRecipeBookPanel::Fill()
{
	Cells.Reset(); const FString Want = SearchBox.Value.ToLower(); TArray<int32> From; if (Tab >= 0) From = { Tab }; else for (const FTab& T : TabsOf(Book)) From.Add(T.Id);
	for (const int32 In : From) for (const FMCRecipeBook::FGroup& G : FMCRecipeBook::Groups()) if (G.Tab == In)
	{
		FCell C; bool bFound = Want.IsEmpty(); for (const int32 Id : G.Ids) { const FMCRecipe* E = FMCRecipeBook::Find(Id); if (!E) continue; const bool bCan = Doable.Contains(Id); C.bDoable |= bCan; bFound = bFound || Matches(*E, Want); if (E->Fits(GridW, GridH) && (bCan || !Only())) C.Ids.Add(Id); } if (bFound && C.Ids.Num()) Cells.Add(MoveTemp(C));
	}
	if (Page >= Pages()) Page = 0; if (Focus >= OnPage()) Focus = -1;
}
void FMCRecipeBookPanel::Tick(bool bCtrl)
{
	bOpen = FMCRecipeBook::Setting(Book).bOpen; if (!bOpen) { More.Reset(); KnownVersion = -1; return; } if (!bCtrl) ++Time; for (int32& B : CellBounce) B = FMath::Max(0, B - 1); for (auto& T : TabBounce) T.Value = FMath::Max(0, T.Value - 1); Count(); Fill();
	for (int32 I = 0; I < OnPage(); ++I) for (const int32 Id : Cell(I).Ids) if (FMCRecipeBook::IsNew(Id)) { FMCRecipeBook::Seen(Id); CellBounce[I] = Bounce; if (GMCScr.Conn) { FMCWriter W; W.WriteVarInt(Id); GMCScr.Conn->SendPlayPacket(0x30, W.Data); } }
}
int32 FMCRecipeBookPanel::Shown(const FCell& C, int32& Item) const // the recipe and the item that the button shows just now
{
	const int32 N = C.Ids.Num(), Id = C.Ids[Turn() % N]; const FMCRecipe* E = FMCRecipeBook::Find(Id); const TArray<FMCStackPair> S = E ? E->Result.Stacks() : TArray<FMCStackPair>(); Item = S.Num() ? S[Turn() / N % S.Num()].Key : -1; return Id;
}
FMCRecipeBookPanel::FHit FMCRecipeBookPanel::At(int32 Mx, int32 My) const
{
	const FIntPoint M(Mx - PanelX, My - PanelY); auto In = [&M](int32 X, int32 Y, int32 W, int32 H) { return M.X >= X && M.X < X + W && M.Y >= Y && M.Y < Y + H; }; FHit H; H.bBox = In(25, 13, 81, 14); H.bFilter = In(110, 12, 26, 16); H.bBack = Page > 0 && In(38, 137, 12, 17); H.bNext = Page + 1 < Pages() && In(93, 137, 12, 17); if (M.X >= -30 && M.X < 5 && M.Y >= 3 && (M.Y - 3) / 27 < Tabs.Num()) H.Tab = (M.Y - 3) / 27; if (In(11, 31, 125, 100)) if (const int32 I = (M.Y - 31) / 25 * 5 + (M.X - 11) / 25; I < OnPage()) H.Cell = I; return H;
}
FIntPoint FMCRecipeBookPanel::MoreAt(int32 I) const { const int32 Wide = More.Num() <= 16 ? 4 : 5; return FIntPoint(MoreBox.Min.X + 4 + I % Wide * 25, MoreBox.Min.Y + 5 + I / Wide * 25); }

void FMCRecipeBookPanel::Draw(FMCGuiList& L, int32 GuiW, int32 GuiH, int32 Mx, int32 My, double NowMs)
{
	if (!bOpen) return; bNarrow = GuiW < 379; PanelX = (GuiW - 147) / 2 - (bNarrow ? 0 : 86); PanelY = (GuiH - 166) / 2; const FHit On = At(Mx, My); const FString Kind = GridW ? TEXT("") : TEXT("furnace_"), Set = TEXT("recipe_book/"); auto Hand = [](bool b) { if (b) MCGui_RequestCursor(EMCCursor::PointingHand); }; L.Texture(TEXT("textures/gui/recipe_book.png"), PanelX, PanelY, 1, 1, 147, 166);
	for (int32 I = 0; I < Tabs.Num(); ++I)
	{
		const bool bNow = Tabs[I] == Tab; const int32 X = PanelX - (bNow ? 32 : 30), Y = PanelY + 3 + 27 * I, Left = TabBounce.FindRef(Tabs[I]); static const FTab Compass = { -1, TEXT("compass"), nullptr }; const FTab* T = TabsOf(Book).FindByPredicate([&](const FTab& Q) { return Q.Id == Tabs[I]; }); if (!T) T = &Compass; if (Left) L.Pivot(PanelX - 12.5, Y + 13.5, 1, Wobble(Left));
		L.Sprite(Set + (bNow ? TEXT("tab_selected") : TEXT("tab")), X, Y, 35, 27); L.Item(MCItemModels::IdOf(T->A), X + (T->B ? 3 : 9), Y + 5); if (T->B) L.Item(MCItemModels::IdOf(T->B), X + 14, Y + 5); if (Left) L.Restore(); Hand(On.Tab == I && !bNow);
	}
	SearchBox.X = PanelX + 25; SearchBox.Y = PanelY + 13; SearchBox.W = 81; SearchBox.H = 14; SearchBox.MaxLength = 50; SearchBox.Hint = MCLang(TEXT("gui.recipebook.search_hint")); SearchBox.Draw(L, NowMs); if (On.bBox) MCGui_RequestCursor(EMCCursor::IBeam); L.Sprite(Lit(Set + Kind + (Only() ? TEXT("filter_enabled") : TEXT("filter_disabled")), On.bFilter), PanelX + 110, PanelY + 12, 26, 16); Hand(On.bFilter); OnScreen = On.Cell >= 0 ? On.Cell : Focus;
	for (int32 I = 0; I < OnPage(); ++I)
	{
		const FCell& C = Cell(I); const FIntPoint P = CellAt(I); const bool bMany = C.Ids.Num() > 1, bOn = On.Cell == I || Focus == I; int32 Item = -1; Shown(C, Item); bool bSame = bMany; TSet<int32> Kinds; if (bMany) for (const int32 Id : C.Ids) if (const FMCRecipe* E = FMCRecipeBook::Find(Id)) for (const FMCStackPair& S : E->Result.Stacks()) Kinds.Add(S.Key); bSame &= Kinds.Num() == 1; if (CellBounce[I]) { const float S = Wobble(CellBounce[I]); L.Pivot(P.X + 8, P.Y + 12, S, S); }
		L.Sprite(Set + (bMany ? TEXT("slot_many_") : TEXT("slot_")) + (C.bDoable ? TEXT("craftable") : TEXT("uncraftable")), P.X, P.Y, 25, 25); if (bOn) L.Sprite(Set + TEXT("slot_highlight_back"), P.X, P.Y, 25, 25); if (Item >= 0) { if (bSame) L.Item(Item, P.X + 5, P.Y + 5); const int32 In = bSame ? 3 : 4; L.Item(Item, P.X + In, P.Y + In); } if (bOn) L.Sprite(Set + TEXT("slot_highlight_front"), P.X, P.Y, 25, 25); if (CellBounce[I]) L.Restore(); Hand(On.Cell == I); // two of one thing behind each other: several ways to make it
	}
	if (Pages() > 1) L.Centered(MCPlainText(MCLang(TEXT("gui.recipebook.page"), { LexToString(Page + 1), LexToString(Pages()) })), PanelX + 73, PanelY + 141, -1); if (Page > 0) L.Sprite(Lit(Set + TEXT("page_backward"), On.bBack), PanelX + 38, PanelY + 137, 12, 17); if (Page + 1 < Pages()) L.Sprite(Lit(Set + TEXT("page_forward"), On.bNext), PanelX + 93, PanelY + 137, 12, 17); Hand(On.bBack || On.bNext); if (!More.Num()) return;
	const FString Look = Set + (GridW ? TEXT("crafting_overlay") : TEXT("furnace_overlay")); L.Sprite(Look, MoreBox.Min.X, MoreBox.Min.Y, MoreBox.Width(), MoreBox.Height()); for (int32 I = 0; I < More.Num(); ++I) { const FIntPoint P = MoreAt(I); const bool bOn = Mx >= P.X && Mx < P.X + 24 && My >= P.Y && My < P.Y + 24; Hand(bOn); L.Sprite(Lit(More[I].bDoable ? Look : Look + TEXT("_disabled"), bOn), P.X, P.Y, 24, 24); for (const FMini& N : More[I].Items) { L.OX = P.X + 2 + N.X; L.OY = P.Y + 2 + N.Y; L.Scale = L.ScaleY = 0.375; L.Item(N.Items[Turn() % N.Items.Num()].Key, 0, 0); L.Restore(); } }
}
void FMCRecipeBookPanel::DrawTooltip(FMCGuiList& L, int32 GuiW, int32 GuiH, int32 Mx, int32 My) const
{
	if (!bOpen || More.Num()) return; const FHit On = At(Mx, My); TArray<FMCRichText> Tip; int32 Head = 0; const TCHAR* Say = nullptr; static const TCHAR* const OnlyText[] = { TEXT("gui.recipebook.toggleRecipes.craftable"), TEXT("gui.recipebook.toggleRecipes.smeltable"), TEXT("gui.recipebook.toggleRecipes.blastable"), TEXT("gui.recipebook.toggleRecipes.smokable") };
	if (OnScreen >= 0 && OnScreen < OnPage()) { const FCell& C = Cell(OnScreen); FMCHudState::FSlot S; S.Count = 1; Shown(C, S.ItemId); if (S.ItemId < 0) return; Head = MCItemTooltip_Wrap(S, Tip); if (C.Ids.Num() > 1) Say = On.Cell == OnScreen ? TEXT("gui.recipebook.moreRecipes") : TEXT("gui.recipebook.moreRecipes.keyboard"); } else if (On.bFilter) Say = Only() ? OnlyText[Book] : TEXT("gui.recipebook.toggleRecipes.all"); else if (On.bBack) Say = TEXT("gui.recipebook.previous_page"); else if (On.bNext) Say = TEXT("gui.recipebook.next_page");
	if (Say) { TArray<FMCRichText> Out; MCGui_Split(MCPlainText(MCLang(Say)), 170, Out); if (!Head) Head = Out.Num(); Tip.Append(Out); } if (Tip.Num()) MCTooltip_Draw(L, GuiW, GuiH, Mx, My, Tip, FString(), Head);
}

bool FMCRecipeBookPanel::Place(int32 Id, bool bAll)
{
	if (Id == LastPlaced && !Doable.Contains(Id)) return true; LastPlaced = Id; Ghosts.Reset(); if (GMCScr.Conn) { FMCWriter W; W.WriteVarInt(GMCScr.ContainerId); W.WriteVarInt(Id); W.WriteBool(bAll); GMCScr.Conn->SendPlayPacket(0x27, W.Data); } if (bNarrow) Show(false); return true; // what cannot be made is only shown, once
}
bool FMCRecipeBookPanel::Repeat(bool bAll) { if (!bOpen || SearchBox.bFocused || LastPlaced < 0) return false; MCUi_Click(); return Place(LastPlaced, bAll); }
void FMCRecipeBookPanel::OpenMore(int32 I)
{
	More.Reset(); TArray<int32> Ids; for (const bool bCan : { true, false }) for (const int32 Id : Cell(I).Ids) if (Doable.Contains(Id) == bCan) Ids.Add(Id); for (const int32 Id : Ids) { const FMCRecipe* E = FMCRecipeBook::Find(Id); if (!E) continue; FMore& M = More.Add_GetRef({ Id, Doable.Contains(Id), {} }); for (int32 N = 0; N < E->Needs.Num(); ++N) { TArray<FMCStackPair> S = E->Needs[N].Stacks(); const int32 P = GridW ? E->Place(N, 3, 3) : 4; if (S.Num()) M.Items.Add({ P % 3 * 7, P / 3 * 7, MoveTemp(S) }); } }
	const int32 Wide = More.Num() <= 16 ? 4 : 5, W = FMath::Min(More.Num(), Wide) * 25, H = FMath::DivideAndRoundUp(More.Num(), Wide) * 25, Right = PanelX + 123, Bottom = PanelY + 144, Top = PanelY - 6; FIntPoint P = CellAt(I); P.X -= FMath::Max(0, P.X + W - Right) / 25 * 25; P.Y -= FMath::DivideAndRoundUp(FMath::Max(0, P.Y + H - Bottom), 25) * 25; P.Y += FMath::Max(0, Top - P.Y) / 25 * 25; MoreBox = FIntRect(P, P + FIntPoint(W + 8, H + 8)); // moved by whole buttons until it lies over the book
}
bool FMCRecipeBookPanel::Click(int32 Mx, int32 My, bool bRight, bool bAll)
{
	if (!bOpen) return false; if (More.Num()) { for (int32 I = 0; !bRight && I < More.Num(); ++I) if (const FIntPoint P = MoreAt(I); Mx >= P.X && Mx < P.X + 24 && My >= P.Y && My < P.Y + 24) { MCUi_Click(); return Place(More[I].Id, bAll); } More.Reset(); return true; }
	const FHit On = At(Mx, My); if (On.Cell >= 0) { MCUi_Click(); if (bRight && Cell(On.Cell).Ids.Num() > 1) { OpenMore(On.Cell); return true; } int32 Item; return Place(Shown(Cell(On.Cell), Item), bAll); } if (bRight) return false; if (On.bBox || (Mx >= PanelX + 8 && Mx < PanelX + 25 && My >= PanelY + 13 && My < PanelY + 27)) { SearchBox.bFocused = true; if (On.bBox) SearchBox.Click(Mx, false); return true; }
	if (On.Tab >= 0) { if (Tabs[On.Tab] != Tab) Page = 0; Tab = Tabs[On.Tab]; } else if (On.bFilter) Tell(true, !Only()); else if (On.bBack) --Page; else if (On.bNext) ++Page; else return false; MCUi_Click(); Fill(); return true;
}
bool FMCRecipeBookPanel::Key(int32 Vk, bool bShift, bool bCtrl)
{
	using namespace MCMenuKey; if (!bOpen) return false; const bool bGo = Presses(Vk) || Vk == 13; if (!SearchBox.bFocused && !More.Num()) { if (bGo && bCtrl && OnScreen >= 0 && OnScreen < OnPage() && Cell(OnScreen).Ids.Num() > 1) { MCUi_Click(); OpenMore(OnScreen); return true; } if (bGo && Focus >= 0 && Focus < OnPage()) { int32 Item; MCUi_Click(); return Place(Shown(Cell(Focus), Item), bShift); } const int32 By = Vk == Right ? 1 : Vk == Left ? -1 : Vk == Down ? 5 : Vk == Up ? -5 : 0; if (By && OnPage()) { Focus = Focus < 0 ? 0 : FMath::Clamp(Focus + By, 0, OnPage() - 1); return true; } }
	if (!SearchBox.bFocused) return false; SearchBox.KeyClip(Vk, bShift, bCtrl); return true;
}
bool FMCRecipeBookPanel::Char(TCHAR C) { if (!bOpen || !SearchBox.bFocused || GMCPlayer.bSpectator) return false; SearchBox.Char(C); return true; }

void FMCRecipeBookPanel::ShowGhost() // the server says what a recipe needs that could not be laid
{
	Ghosts.Reset(); const FMCRecipe* E = FMCRecipeBook::Ghost(GMCScr.ContainerId); if (!E || !E->Fits(GridW, GridH)) return; auto Add = [this](const FMCChoice& C, int32 Slot, bool bResult) { FGhost G; G.Items = C.Stacks(); G.bResult = bResult; if (G.Items.Num() && MCScreen_SlotGeom(Slot, G.X, G.Y)) Ghosts.Add(MoveTemp(G)); }; Add(E->Result, GridW ? 0 : 2, true); if (GridW) { for (int32 I = 0; I < E->Needs.Num(); ++I) Add(E->Needs[I], 1 + E->Place(I, GridW, GridH), false); return; }
	Add(E->Needs[0], 0, false); if (const FMCHudState::FSlot* S = MCScreen_GetSlot(1); !S || S->Count <= 0) Add(E->Fuel, 1, false);
}
void FMCRecipeBookPanel::DrawGhosts(FMCGuiList& L, int32 X0, int32 Y0, bool bBig) const { for (const FGhost& G : Ghosts) { const int32 X = X0 + G.X, Y = Y0 + G.Y, Edge = G.bResult && bBig ? 4 : 0; const FMCStackPair& S = G.Items[Turn() % G.Items.Num()]; L.Fill(X - Edge, Y - Edge, X + 16 + Edge, Y + 16 + Edge, 0x30FF0000); L.Item(S.Key, X, Y); L.Fill(X, Y, X + 16, Y + 16, 0x30FFFFFF); if (G.bResult) MCItemDecor_Draw(L, X, Y, S.Value, 0, 0, 0); } }
int32 FMCRecipeBookPanel::GhostAt(int32 X, int32 Y) const { for (const FGhost& G : Ghosts) if (G.X == X && G.Y == Y) return G.Items[Turn() % G.Items.Num()].Key; return -1; }
