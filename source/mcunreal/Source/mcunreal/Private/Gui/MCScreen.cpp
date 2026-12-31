#include "Gui/MCScreen.h"
#include "Net/MCShadow.h"
#include "Gui/MCCreativeStacks.h"
#include "Gui/MCHud.h"
#include "Gui/MCItemDecor.h"
#include "Gui/MCMenuPages.h"
#include "Gui/MCMenuRules.h"
#include "Gui/MCRowList.h"
#include "Gui/MCTooltip.h"
#include "Gui/MCWheel.h"
#include "Gui/MCWidgets.h"
#include "GameFramework/PlayerController.h"
#include "MCUnreal.h"
#include "Net/MCConnection.h"
#include "Player/MCOptions.h"
#include "Player/MCPhysics.h"
#include "Player/MCUnrealPlayerController.h"
#include "Sound/MCSoundManager.h"
#include "World/MCItemModels.h"

FMCScreenState GMCScr;
using FStack = FMCHudState::FSlot;
enum : int32 { DoPick, DoSend, DoSwap, DoCopy, DoThrow, DoShare, DoGather };
static constexpr int32 SlotStep = 18, WideEnough = 379; // the recipe book fits beside the page from this width on

// ---- the slots ----
static void Lay(const FMCMenuKind& K, const TArray<FMCSlotBlock>& Own, int32 InvY, bool bBag = true) // bBag: the player's own slots belong to it
{
	FMCScreenState& S = GMCScr; const bool bOnlyPlayer = S.Kind == MC_SCR_INVENTORY; int32 Kept = 0; S.Places.Reset();
	auto Put = [&](const FMCSlotBlock& B, int32 First) { for (int32 I = 0; I < B.Columns * B.Rows; ++I) S.Places.Add({ B.X + I % B.Columns * SlotStep, B.Y + I / B.Columns * SlotStep, First < 0 ? ~Kept++ : First + I, B.Icon }); };
	for (const FMCSlotBlock& B : Own) Put(B, bOnlyPlayer ? S.Places.Num() : -1); S.Stored = bOnlyPlayer ? -1 : Kept; if (bBag) { Put({ K.InvX, InvY, 9, 3 }, 9); Put({ K.InvX, InvY + 58, 9, 1 }, 36); } for (const FMCSlotBlock& B : K.After) Put(B, bOnlyPlayer ? 45 : -1);
	S.ChestSlots.Reset(); S.ChestSlots.SetNum(Kept); if (const TArray<FStack>* Came = S.Containers.Find(S.ContainerId)) for (int32 I = 0; I < S.Places.Num(); ++I) if (S.Places[I].From < 0 && Came->IsValidIndex(I)) S.ChestSlots[~S.Places[I].From] = (*Came)[I];
}
int32 MCScreen_SlotCount() { return GMCScr.Places.Num(); }
int32 MCScreen_MenuHalfCount() { return GMCScr.Stored; }
FStack* MCScreen_GetSlot(int32 Slot) { if (!GMCScr.Places.IsValidIndex(Slot)) return nullptr; const int32 From = GMCScr.Places[Slot].From; return From >= 0 ? &GMCHudState.Inventory[From] : GMCScr.ChestSlots.IsValidIndex(~From) ? &GMCScr.ChestSlots[~From] : nullptr; }
bool MCScreen_SlotGeom(int32 Slot, int32& X, int32& Y) { if (!GMCScr.Places.IsValidIndex(Slot)) return false; X = GMCScr.Places[Slot].X; Y = GMCScr.Places[Slot].Y; return true; }
static bool Usable(int32 Slot) { return GMCScr.Places.IsValidIndex(Slot) && !(GMCScr.Page && GMCScr.Page->Off(Slot)); }
int32 MCScreen_KeySlot() { const FMCScreenState& S = GMCScr; return S.bKbFocus && !S.AnvilBox.bFocused && !S.Book.SearchBox.bFocused && Usable(S.KbFocusSlot) ? S.KbFocusSlot : -1; }
bool MCScr_IsBundleItem(int32 ItemId) { return MCItemModels::NameOf(ItemId).EndsWith(TEXT("bundle")); }
int32 MCBundle_ShownCount(int32 Items) { return FMath::Min(Items, (Items > 12 ? 11 : 12) - (4 - Items % 4) % 4); } // three rows of four; the first row may be short, and one place says how many more there are
static FStack* BundleAt(int32 Slot) { FStack* S = MCScreen_GetSlot(Slot); return S && S->Count > 0 && MCScr_IsBundleItem(S->ItemId) ? S : nullptr; }
static void PickInBundle(int32 Slot, int32 Which) { FStack* S = BundleAt(Slot); if (!S || !GMCScr.Conn) return; S->Ext.BundleSelected = Which; FMCWriter W; W.WriteVarInt(Slot); W.WriteVarInt(Which); GMCScr.Conn->SendPlayPacket(0x03, W.Data); }

// ---- opening and closing ----
static void OpenPage(uint8 Kind, int32 Id, int32 Type, const FMCRichText& Title, int32 More = 0) // More: rows of a chest, columns of a pack animal
{
	FMCScreenState& S = GMCScr; const FMCMenuKind& K = *MCMenuKind_Of(Kind); S.Kind = Kind; S.ContainerId = Id; S.MenuTypeId = Type; S.Title = Title; S.Picture = K.Picture; S.Size = FIntPoint(K.W, K.H); S.StateId = S.ContainersStateId.FindRef(Id); S.LastSentStateId = S.LastEchoedStateId = -1; S.Carried = GMCHudState.CarriedItem;
	TArray<FMCSlotBlock> Own = K.Slots; int32 InvY = K.InvY; if (Kind == MC_SCR_CHEST) { Own = { { 8, 18, 9, More } }; S.Size.Y = 114 + More * SlotStep; InvY = S.Size.Y - 83; } else if (Kind == MC_SCR_MOUNT && More > 0) Own.Add({ 80, 18, More, 3 }); Lay(K, Own, InvY);
	S.AnvilBox = FMCEditBox(); S.AnvilBox.bEditable = S.AnvilBox.bBordered = false; S.AnvilRenameText.Reset(); S.bAnvilNamed = S.bKbFocus = false; S.KbFocusSlot = -1; S.MerchantOffers.Reset(); S.MerchantSelected = -1; S.MerchantVillagerLevel = S.MerchantVillagerXp = 0; S.MerchantShowProgress = S.MerchantCanRestock = false;
	S.BeaconPrimary = Kind == MC_SCR_BEACON ? MCMenu_Data(1) : 0; S.BeaconSecondary = Kind == MC_SCR_BEACON ? MCMenu_Data(2) : 0; S.Page = MCMenu_PageFor(Kind); if (K.Book != FMCMenuKind::None) { const int32 Grid = Kind == MC_SCR_INVENTORY ? 2 : Kind == MC_SCR_CRAFTING ? 3 : 0; S.Book.Begin((FMCRecipeBookPanel::EBook)K.Book, Grid, Grid); }
	UE_LOG(LogMCUnreal, Log, TEXT("MCScreen: open kind=%d container=%d type=%d slots=%d"), Kind, Id, Type, S.Places.Num());
}
static bool MayUseOperatorItems(const UMCConnection* Conn) { return Conn && Conn->IsInstabuild() && Conn->IsGameMaster() && GMCOptions.Get(TEXT("operatorItemsTab")) > 0.5; }
static const TArray<FStack>& CreativeTab(int32 Tab)
{
	using C = FMCCreativeScreen; static TArray<FStack> Found; static FString For; static bool bSearched = false; static const TArray<FStack> Nothing; if (Tab == C::INVENTORY_TAB) return Nothing; if (Tab != C::SEARCH) return MCCreative_Items(Tab);
	if (const FString& Words = GMCScr.Creative.Search.Value; !bSearched || Words != For) { bSearched = true; For = Words; Found = MCCreative_Search(Words); } return Found;
}
static void BeginCreative() { FMCCreativeScreen& C = GMCScr.Creative; C.Items = [](int32 Tab) -> const TArray<FStack>& { return CreativeTab(Tab); }; C.bOpTab = MayUseOperatorItems(GMCScr.Conn); C.SelectTab(C.Tab == C.OP_BLOCKS && !C.bOpTab ? C.BUILDING_BLOCKS : C.Tab); }
void MCScreen_CreativeTick(UMCConnection* Conn) // the game mode may change while the inventory is open
{
	FMCScreenState& S = GMCScr; if (!Conn || S.Kind != MC_SCR_INVENTORY) return; S.Creative.bOpTab = MayUseOperatorItems(Conn); if (S.bCreative == Conn->IsInstabuild()) return;
	S.bCreative = !S.bCreative; if (S.bCreative) BeginCreative(); else S.Book.Begin(FMCRecipeBookPanel::Crafting, 2, 2);
}
void MCScreen_OpenInventory()
{
	UMCConnection* Conn = GMCScr.Conn;
	if (const FMCEntityRecord* On = Conn && GMCHud.Vehicle >= 0 ? Conn->EntityStore.Find(GMCHud.Vehicle) : nullptr) // what they ride may have a page of its own: the server opens it
	{
		static const TSet<FString> Packs = { TEXT("horse"), TEXT("donkey"), TEXT("mule"), TEXT("skeleton_horse"), TEXT("zombie_horse"), TEXT("llama"), TEXT("trader_llama"), TEXT("camel"), TEXT("camel_husk"), TEXT("nautilus"), TEXT("zombie_nautilus") };
		FString Type = On->TypeName; Type.RemoveFromStart(TEXT("minecraft:")); if (Packs.Contains(Type) || Type.EndsWith(TEXT("_chest_boat")) || Type.EndsWith(TEXT("_chest_raft"))) { Conn->SendPlayerCommand(UMCConnection::CMD_OPEN_INVENTORY); return; }
	}
	if (MCShadow_TakesPages()) { MCShadow_OpenInventory(); return; } OpenPage(MC_SCR_INVENTORY, 0, -1, MCPlainText(MCLang(TEXT("container.crafting")))); GMCScr.bCreative = Conn && Conn->IsInstabuild(); if (GMCScr.bCreative) BeginCreative(); UE_LOG(LogMCNoise, Log, TEXT("PAGE: inventory opened"));
}
// A page of a mod: we only know how many slots it has. They stand in rows as in a chest; nearly every menu has the player's 36 behind its own.
static bool IsUnknown(int32 Type) { return Type >= 6 && !MCMenuKind_OfType(Type); }
void MCScreen_FitUnknown(int32 Slots)
{
	FMCScreenState& S = GMCScr; if (S.Kind != MC_SCR_CHEST || !IsUnknown(S.MenuTypeId) || Slots == S.Places.Num() || Slots <= 0) return; const bool bBag = Slots >= 36; const int32 Own = bBag ? Slots - 36 : Slots, Rows = FMath::Clamp(FMath::DivideAndRoundUp(Own, 9), 1, 6), Wide = FMath::Max(9, FMath::DivideAndRoundUp(Own, 6));
	TArray<FMCSlotBlock> Blocks; if (Own >= Wide) Blocks.Add({ 8, 18, Wide, Own / Wide }); if (Own % Wide) Blocks.Add({ 8, 18 + Own / Wide * SlotStep, Own % Wide, 1 }); S.Size.Y = 114 + Rows * SlotStep; Lay(*MCMenuKind_Of(MC_SCR_CHEST), Blocks, S.Size.Y - 83, bBag); S.KbFocusSlot = -1;
	UE_LOG(LogMCUnreal, Log, TEXT("MCScreen: an unknown page of type %d has %d slots, %d its own"), S.MenuTypeId, Slots, Own);
}
void MCScreen_OpenMenu(int32 Id, int32 Type, const FMCRichText& Title)
{
	if (MCShadow_TakesPages()) return; constexpr int32 Lectern = 18, Chests = 6; if (const FMCMenuKind* K = MCMenuKind_OfType(Type)) return OpenPage(K->Kind, Id, Type, Title); if (Type != Lectern) { OpenPage(MC_SCR_CHEST, Id, Type, Title, Type >= 0 && Type < Chests ? Type + 1 : 3); if (const TArray<FStack>* Came = GMCScr.Containers.Find(Id)) MCScreen_FitUnknown(Came->Num()); return; }
	FMCScreenState& S = GMCScr; S.Kind = MC_SCR_CLOSED; S.ContainerId = Id; S.MenuTypeId = Type; S.Title = Title; S.Page.Reset(); S.Places.Reset(); S.ChestSlots.Reset(); S.StateId = S.ContainersStateId.FindRef(Id); S.LastSentStateId = S.LastEchoedStateId = -1; S.Carried = GMCHudState.CarriedItem; GMCHud.Book.Drop(); GMCHud.Book.Stand(Id); // a book, not a page with slots
}
void MCScreen_OpenMount(int32 Id, int32 Columns, int32 Entity)
{
	const FMCEntityRecord* On = GMCScr.Conn ? GMCScr.Conn->EntityStore.Find(Entity) : nullptr; const FMCMetaValue* Name = On ? On->Metadata.Find(2) : nullptr; FString Type = On ? On->TypeName : FString(); Type.RemoveFromStart(TEXT("minecraft:")); const bool bSwims = Type.EndsWith(TEXT("nautilus")), bLlama = Type.EndsWith(TEXT("llama"));
	GMCScr.MountEntityId = Entity; GMCScr.InventoryColumns = bSwims ? 0 : FMath::Max(0, Columns); OpenPage(MC_SCR_MOUNT, Id, -1, Name && Name->Rich ? *Name->Rich : MCPlainText(MCLang(*(TEXT("entity.minecraft.") + Type))), GMCScr.InventoryColumns);
	if (bSwims) GMCScr.Picture = TEXT("nautilus"); if (bSwims || bLlama) GMCScr.Places[1].Icon = bSwims ? TEXT("container/slot/nautilus_armor_inventory") : TEXT("container/slot/llama_armor");
}
void MCScreen_Close(bool bSendPacket, UMCConnection* Conn)
{
	FMCScreenState& S = GMCScr; if (S.Kind == MC_SCR_CLOSED) return; UE_LOG(LogMCNoise, Log, TEXT("PAGE: %d closed"), S.ContainerId); if (bSendPacket && Conn) { Conn->SendContainerClose(S.ContainerId); if (S.ContainerId == 0) GMCHudState.CarriedItem = S.Carried; } // the server puts back what is on the mouse
	S.Kind = MC_SCR_CLOSED; S.Carried = FStack(); S.Page.Reset(); S.Places.Reset(); S.Stored = -1; MCScreen_QuickCraftMenuReset();
}

// ---- where things are ----
bool MCScreen_HasBook(uint8 Kind) { const FMCMenuKind* K = MCMenuKind_Of(Kind); return K && K->Book != FMCMenuKind::None; }
bool MCScreen_BookEscape() { return MCScreen_HasBook(GMCScr.Kind) && GMCScr.Book.Escape(); }
static bool BookShown() { return GMCScr.Book.bOpen && MCScreen_HasBook(GMCScr.Kind); }
bool MCScreen_BookCovers() { return BookShown() && GMCScr.LastGuiW < WideEnough; }
FIntPoint MCScreen_Corner() { const FMCScreenState& S = GMCScr; return FIntPoint(BookShown() && S.LastGuiW >= WideEnough ? 177 + (S.LastGuiW - S.Size.X - 200) / 2 : (S.LastGuiW - S.Size.X) / 2, (S.LastGuiH - S.Size.Y) / 2); }
FIntPoint MCScreen_BookButton() { const FMCMenuKind* K = MCMenuKind_Of(GMCScr.Kind); return FIntPoint(MCScreen_Corner().X + K->BookX, GMCScr.LastGuiH / 2 - K->BookUp); }
int32 MCScreen_HitTestSlot()
{
	const FMCScreenState& S = GMCScr; if (S.Kind == MC_SCR_CLOSED) return MCHitOutside; auto In = [&S](int32 X, int32 Y, int32 W, int32 H) { return S.CursorGuiX >= X && S.CursorGuiX < X + W && S.CursorGuiY >= Y && S.CursorGuiY < Y + H; }; const bool bCovers = MCScreen_BookCovers();
	if (BookShown() && In(S.Book.PanelX - 30, S.Book.PanelY, 177, 166)) return MCHitBook; if (bCovers) return MCHitNothing; if (MCScreen_HasBook(S.Kind)) if (const FIntPoint B = MCScreen_BookButton(); In(B.X, B.Y, 20, 18)) return MCHitBookButton;
	const FIntPoint C = MCScreen_Corner(); if (!In(C.X, C.Y, S.Size.X, S.Size.Y)) return MCHitOutside; if (const int32 Part = S.Page ? S.Page->At((int32)S.CursorGuiX - C.X, (int32)S.CursorGuiY - C.Y) : -1; Part >= 0) return MCHitPart - Part;
	for (int32 I = 0; I < S.Places.Num(); ++I) if (In(C.X + S.Places[I].X - 1, C.Y + S.Places[I].Y - 1, SlotStep, SlotStep) && Usable(I)) return I; return MCHitNothing;
}

// ---- clicks ----
void MCScreen_Click(int32 Hit, int32 Button, int32 Input, UMCConnection* Conn)
{
	FMCScreenState& S = GMCScr; if (S.Kind == MC_SCR_CLOSED || !Conn) return; if (Input != DoSwap && Input != DoThrow) S.AnvilBox.bFocused = false;
	if (MCScreen_HasBook(S.Kind))
	{
		S.Book.SearchBox.bFocused = false; if (Hit == MCHitBookButton) { S.Book.Show(!S.Book.bOpen); MCSoundManager::PlayUi(); return; } if (Hit == MCHitBook) { if (!GMCPlayer.bSpectator) S.Book.Click((int32)S.CursorGuiX, (int32)S.CursorGuiY, Button == 1, Input == DoSend); return; }
		if (Hit >= 0 && Hit < (S.Stored < 0 ? 5 : S.Stored)) S.Book.Forget(); // a real item takes the place of the ghosts
	}
	const TSharedPtr<FMCMenuPage> Page = S.Page; if (Hit <= MCHitPart) { if (Page) Page->Press(MCHitPart - Hit); return; } if (Input == DoSend || Input == DoSwap) PickInBundle(Hit, -1); if (Page) Page->Clicking(Hit, Button, Input);
	const int32 N = S.Places.Num(); TArray<FStack> Before; for (int32 I = 0; I < N; ++I) Before.Add(*MCScreen_GetSlot(I)); if (Input == DoSend && Hit >= 0) S.LastQuickMoved = Before.IsValidIndex(Hit) ? Before[Hit] : FStack(); MCMenu_DoClick(Hit, Button, Input, Conn);
	TArray<TPair<int32, FStack>> Changed; for (int32 I = 0; I < N; ++I) if (const FStack& Now = *MCScreen_GetSlot(I); !MCMenu_Matches(Before[I], Now)) Changed.Emplace(I, Now); S.LastSentStateId = S.StateId; Conn->SendContainerClick(S.ContainerId, S.StateId, Hit, (int8)Button, Input, Changed, S.Carried); // the server compares it with what it did itself
	UE_LOG(LogMCUnreal, Verbose, TEXT("MCScreen: click container=%d slot=%d button=%d input=%d changed=%d"), S.ContainerId, Hit, Button, Input, Changed.Num());
}
bool MCScreen_HandleDoublePress(int32 Slot, bool bDouble, bool bShift, int32 Button, UMCConnection* Conn) // gathers all of the kind; with Shift everything like the last one goes over
{
	if (Slot < 0 || !bDouble || Button != 0 || !MCMenu_CanTakeForPickAll(Slot)) return false; if (!bShift) { MCScreen_Click(Slot, 0, DoGather, Conn); return true; }
	const int32 Edge = GMCScr.Stored; if (GMCScr.LastQuickMoved.Count > 0) for (int32 I = 0; I < GMCScr.Places.Num(); ++I) if (const FStack* On = MCScreen_GetSlot(I); On && On->Count > 0 && (Edge < 0 || (I < Edge) == (Slot < Edge)) && MCScreen_CanItemQuickReplace(I, GMCScr.LastQuickMoved, true)) MCScreen_Click(I, 0, DoSend, Conn); return true;
}

// ---- sharing out what is on the mouse ----
int32 MCScreen_QuickCraftPlaceCount(int32 Slots, int32 Type, const FStack& Item) { return Type == 0 ? Item.Count / FMath::Max(1, Slots) : Type == 1 ? 1 : Type == 2 ? MCMenu_MaxStack(Item) : Item.Count; }
bool MCScreen_CanItemQuickReplace(int32 Slot, const FStack& Item, bool bIgnoreSize) { const FStack* On = MCScreen_GetSlot(Slot); return !On || On->Count <= 0 || (MCMenu_SameItem(Item, *On) && On->Count + (bIgnoreSize ? 0 : Item.Count) <= MCMenu_MaxStack(Item)); }
void MCScreen_QuickCraftMenuReset() { GMCScr.QuickCraftMenuStatus = 0; GMCScr.QuickCraftMenuSlots.Reset(); }
void MCScreen_QuickCraftSetup(bool bEven, bool bOneEach, bool bFull, int32 Button) { FMCScreenState& S = GMCScr; S.bQuickCrafting = true; S.QuickCraftingButton = Button; S.QuickCraftSlots.Reset(); S.QuickCraftingType = bOneEach ? 1 : bFull ? 2 : bEven ? 0 : S.QuickCraftingType; }
bool MCScreen_QuickCraftDragAdd(int32 Slot)
{
	FMCScreenState& S = GMCScr; const FStack& Item = S.Carried; const bool bFull = S.QuickCraftingType == 2; if (!S.bQuickCrafting || Item.Count <= 0 || S.QuickCraftSlots.Contains(Slot) || (!bFull && Item.Count <= S.QuickCraftSlots.Num()) || !MCScreen_CanItemQuickReplace(Slot, Item, true) || !MCMenu_MayPlace(Slot, Item)) return false;
	S.QuickCraftSlots.Add(Slot); S.QuickCraftRemaining = bFull ? MCMenu_MaxStack(Item) : Item.Count; if (bFull) return true; const int32 Each = MCScreen_QuickCraftPlaceCount(S.QuickCraftSlots.Num(), S.QuickCraftingType, Item);
	for (const int32 I : S.QuickCraftSlots) { const int32 Had = FMath::Max(0, MCScreen_GetSlot(I)->Count); S.QuickCraftRemaining -= FMath::Min(Each + Had, MCMenu_SlotMax(I, Item)) - Had; } return true;
}
void MCScreen_QuickCraftToSlots(UMCConnection* Conn) // told as a beginning, every slot and an end
{
	const TArray<int32> Over = MoveTemp(GMCScr.QuickCraftSlots); const int32 Type = (GMCScr.QuickCraftingType & 3) << 2; GMCScr.QuickCraftSlots.Reset(); MCScreen_Click(MCHitNothing, Type, DoShare, Conn); for (const int32 I : Over) MCScreen_Click(I, Type | 1, DoShare, Conn); MCScreen_Click(MCHitNothing, Type | 2, DoShare, Conn);
}

// ---- keyboard and wheel ----
static void Walk(const FKey& Key, bool bBack) // Tab goes from slot to slot, an arrow to the nearest one on that side
{
	FMCScreenState& S = GMCScr; const int32 N = S.Places.Num(); S.bKbFocus = true; if (!N) return;
	if (Key == EKeys::Tab || !Usable(S.KbFocusSlot)) { for (int32 Tries = 0; Tries < N; ++Tries) { S.KbFocusSlot = MCMenuKey::Next(S.KbFocusSlot < N ? S.KbFocusSlot : -1, N, bBack); if (Usable(S.KbFocusSlot)) return; } S.KbFocusSlot = -1; return; }
	const FIntPoint To(Key == EKeys::Right ? 1 : Key == EKeys::Left ? -1 : 0, Key == EKeys::Down ? 1 : Key == EKeys::Up ? -1 : 0); const FMCSlotPlace From = S.Places[S.KbFocusSlot]; int32 Best = MAX_int32;
	for (int32 I = 0; I < N; ++I) { const int32 DX = S.Places[I].X - From.X, DY = S.Places[I].Y - From.Y, Along = DX * To.X + DY * To.Y, Aside = FMath::Abs(DX * To.Y) + FMath::Abs(DY * To.X); if (Along > 0 && Along + 3 * Aside < Best && Usable(I)) { Best = Along + 3 * Aside; S.KbFocusSlot = I; } }
}
bool MCScreen_Key(const FKey& Key, int32 Vk, TCHAR Letter, bool bShift, bool bCtrl, bool bFirst)
{
	FMCScreenState& S = GMCScr; const bool bTypes = Letter && (!bCtrl || FMCBoxInput::Alt()); auto Is = [&Key](const TCHAR* Option) { return Key == MCBoundKey(Option); };
	if (S.Kind == MC_SCR_ANVIL && S.AnvilBox.bFocused) { const FString Had = S.AnvilBox.Value; if (Vk >= 0) S.AnvilBox.KeyClip(Vk, bShift, bCtrl); else if (bTypes) S.AnvilBox.Char(Letter); if (!S.AnvilBox.Value.Equals(Had, ESearchCase::CaseSensitive)) MCAnvil_NameChanged(); return true; }
	if (BookShown() && !GMCPlayer.bSpectator)
	{
		if (S.Book.SearchBox.bFocused) { if (Vk >= 0) S.Book.Key(Vk, bShift, bCtrl); else if (bTypes) S.Book.Char(Letter); return true; }
		if (Is(TEXT("key.chat")) && S.Book.Search()) return true; if (Vk >= 0 && S.Book.Key(Vk, bShift, bCtrl)) return true; if (bFirst && Is(TEXT("key.repeatRecipeOrTrade")) && S.Book.Repeat(bShift)) return true;
	}
	const int32 Keys = MCScreen_KeySlot(), Slot = Keys >= 0 ? Keys : MCScreen_HitTestSlot(); int32 With = Is(TEXT("key.swapOffhand")) ? 40 : -1; for (int32 I = 0; I < 9 && With < 0; ++I) if (Is(*FString::Printf(TEXT("key.hotbar.%d"), I + 1))) With = I; // what a slot changes places with
	if (With >= 0) { if (Slot >= 0 && S.Carried.Count <= 0) MCScreen_Click(Slot, With, DoSwap, S.Conn); return true; } if (Is(TEXT("key.drop")) || Is(TEXT("key.pickItem"))) { const bool bThrow = Is(TEXT("key.drop")); if (Slot >= 0) MCScreen_Click(Slot, bThrow && bCtrl, bThrow ? DoThrow : DoCopy, S.Conn); return true; }
	if (bFirst && Is(TEXT("key.repeatRecipeOrTrade")) && S.Page && S.Page->Again()) return true; if (Key != EKeys::Tab && Key != EKeys::Up && Key != EKeys::Down && Key != EKeys::Left && Key != EKeys::Right) return false; Walk(Key, bShift); return true;
}
void MCScreen_Wheel(double Right, int32 Down)
{
	const int32 Slot = MCScreen_HitTestSlot(); FStack* Bundle = BundleAt(Slot);
	if (const int32 N = Bundle ? MCBundle_ShownCount(Bundle->Ext.BundleItems.Num()) : 0; N > 0) { static FMCScrollWheel Wheel; const int32 Had = Bundle->Ext.BundleSelected; if (const int32 By = FMCScrollWheel::Turn(Wheel.Add(Right, -Down))) PickInBundle(Slot, By < 0 ? (Had + 1) % N : Had > 0 ? Had - 1 : N - 1); return; }
	if (GMCScr.Page && Down) { const FIntPoint C = MCScreen_Corner(); GMCScr.Page->Wheel((int32)GMCScr.CursorGuiX - C.X, (int32)GMCScr.CursorGuiY - C.Y, Down); }
}
static void KeyPress(bool bTwice, bool bShift, bool bCtrl, bool bAlt) // Enter or Space on a slot is a click, and may begin a drag that Tab goes on with
{
	FMCScreenState& S = GMCScr; S.bSkipNextRelease = false; const int32 Slot = MCScreen_KeySlot(); if (Slot < 0) return; const bool bCopy = bAlt && S.Conn->IsInstabuild();
	if (!S.bQuickCrafting) { if (S.Carried.Count <= 0) { MCScreen_Click(Slot, bCtrl, bCopy ? DoCopy : bShift ? DoSend : DoPick, S.Conn); S.bSkipNextRelease = true; } else MCScreen_QuickCraftSetup(!bCtrl, bCtrl, bCopy, bCtrl); } if (!bTwice) MCScreen_QuickCraftDragAdd(Slot);
}
static void KeyRelease(bool bTwice, bool bShift, bool bCtrl)
{
	FMCScreenState& S = GMCScr; const int32 Slot = MCScreen_KeySlot(); if (!MCScreen_HandleDoublePress(Slot, bTwice, bShift, bCtrl, S.Conn)) { if (S.bSkipNextRelease) { S.bSkipNextRelease = false; return; } if (S.bQuickCrafting && S.QuickCraftSlots.Num()) MCScreen_QuickCraftToSlots(S.Conn); else if (Slot >= 0 && S.Carried.Count > 0) MCScreen_Click(Slot, bCtrl, bShift ? DoSend : DoPick, S.Conn); }
	S.bQuickCrafting = false;
}
static void KeyboardTick(const APlayerController& Player)
{
	FMCScreenState& S = GMCScr; static bool bMouse = false, bKey = false, bTwice = false; static double LastMs = 0; static int32 LastSlot = -1; auto Down = [&Player](std::initializer_list<FKey> Keys) { for (const FKey& K : Keys) if (Player.IsInputKeyDown(K)) return true; return false; };
	const bool bNowMouse = Down({ EKeys::LeftMouseButton, EKeys::RightMouseButton, EKeys::MiddleMouseButton }), bNowKey = Down({ EKeys::SpaceBar, EKeys::Enter }), bShift = Down({ EKeys::LeftShift, EKeys::RightShift }), bCtrl = Down({ EKeys::LeftControl, EKeys::RightControl }); if (bNowMouse && !bMouse) { S.bKbFocus = false; S.KbFocusSlot = S.LastClickSlot; }
	if (bNowKey && !bKey && !S.AnvilBox.bFocused && !S.Book.SearchBox.bFocused) { const double Ms = FPlatformTime::Seconds() * 1000; S.bKbFocus = true; const int32 Slot = MCScreen_KeySlot(); bTwice = Slot >= 0 && Slot == LastSlot && Ms - LastMs < 250; LastMs = Ms; LastSlot = Slot; KeyPress(bTwice, bShift, bCtrl, Down({ EKeys::LeftAlt, EKeys::RightAlt })); }
	else if (!bNowKey && bKey) { KeyRelease(bTwice, bShift, bCtrl); bTwice = false; } else if (bNowKey && S.bQuickCrafting) MCScreen_QuickCraftDragAdd(MCScreen_KeySlot()); bMouse = bNowMouse; bKey = bNowKey;
}
void MCScreen_Tick(APlayerController* Player, float Seconds)
{
	FMCScreenState& S = GMCScr; constexpr float Tick = 0.05f; GScrTickAcc = FMath::Min(GScrTickAcc + Seconds, 0.5f); for (; GScrTickAcc >= Tick; GScrTickAcc -= Tick) if (S.Page && S.Conn) S.Page->Tick(); GScrPartial = FMath::Clamp(GScrTickAcc / Tick, 0.0f, 1.0f); MCScreen_CreativeTick(S.Conn); if (S.Kind == MC_SCR_CLOSED || !S.Conn || S.bCreative) return;
	static int32 Over = -1; const int32 Hit = MCScreen_HitTestSlot(), Now = BundleAt(Hit) ? Hit : -1; if (Over != Now) { PickInBundle(Over, -1); Over = Now; } // the mouse left a bundle: nothing in it is chosen any more
	if (Player) KeyboardTick(*Player); if (MCScreen_HasBook(S.Kind)) S.Book.Tick(Player && (Player->IsInputKeyDown(EKeys::LeftControl) || Player->IsInputKeyDown(EKeys::RightControl)));
}
void MCAnvil_NameChanged() // the server gets the name that the box now has, empty when it is the item's own
{
	FMCScreenState& S = GMCScr; const FStack* In = MCScreen_GetSlot(0); if (!In || In->Count <= 0 || !S.Conn) return; FString Name = S.AnvilBox.Value; if (In->CustomName.IsEmpty() && Name == MCLang_ItemName(In->ItemId)) Name.Reset(); if (Name.Len() > 50 || (S.bAnvilNamed && Name.Equals(S.AnvilRenameText, ESearchCase::CaseSensitive))) return;
	S.AnvilRenameText = Name; S.bAnvilNamed = true; MCMenu_AnvilNamed(); S.Conn->SendRenameItem(Name);
}
