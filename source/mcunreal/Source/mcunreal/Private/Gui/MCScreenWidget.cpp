#include "Gui/MCScreenWidget.h"
#include "Framework/Application/SlateApplication.h"
#include "Gui/MCEffectIcons.h"
#include "Gui/MCGuiDraw.h"
#include "Gui/MCHud.h"
#include "Gui/MCItemDecor.h"
#include "Gui/MCItemTooltip.h"
#include "Gui/MCMenuPages.h"
#include "Gui/MCMenuRules.h"
#include "Gui/MCPortrait.h"
#include "Gui/MCScreen.h"
#include "Gui/MCTooltip.h"
#include "Gui/MCTooltipBox.h"
#include "Net/MCConnection.h"
#include "Player/MCHand.h"
#include "World/MCItemModels.h"
#include "World/MCPackItems.h"

using FStack = FMCHudState::FSlot;
namespace
{
constexpr int32 Grey = -12566464; // the words on a page

void PutPicture(FMCGuiList& L, FIntPoint C)
{
	const FMCScreenState& S = GMCScr; const FString File = TEXT("textures/gui/container/") + S.Picture + TEXT(".png"); if (S.Kind != MC_SCR_CHEST) { L.Texture(File, C.X, C.Y, 0, 0, S.Size.X, S.Size.Y, S.Size.X > 256 ? 512 : 256, 256); return; }
	constexpr int32 Below = 96, From = 126; const int32 Above = S.Size.Y - Below - 1; L.Texture(File, C.X, C.Y, 0, 0, S.Size.X, Above); L.Texture(File, C.X, C.Y + Above, 0, From, S.Size.X, Below); // the picture has six rows: the upper part is cut to fit
}
void PutWords(FMCGuiList& L, FIntPoint C)
{
	const FMCScreenState& S = GMCScr; const FMCMenuKind& K = *MCMenuKind_Of(S.Kind); if (K.TitleX != FMCMenuKind::None) L.String(S.Title, C.X + (K.TitleX == FMCMenuKind::Middle ? (S.Size.X - L.WidthOf(S.Title)) / 2 : K.TitleX), C.Y + K.TitleY, Grey, false);
	if (K.LabelX != FMCMenuKind::None) L.String(MCPlainText(MCLang(TEXT("container.inventory"))), C.X + K.LabelX, C.Y + S.Size.Y - 94, Grey, false);
}
void PutSlots(FMCGuiList& L, FIntPoint C, int32 Hover)
{
	const FMCScreenState& S = GMCScr; const int32 Keys = MCScreen_KeySlot(), InUse = !GMCHand.bUsing ? -1 : GMCHand.UseHand ? 45 : 36 + FMath::Clamp(GMCHudState.SelectedSlot, 0, 8); const bool bShares = S.bQuickCrafting && S.QuickCraftSlots.Num() > 1 && S.Carried.Count > 0;
	for (int32 I = 0; I < S.Places.Num(); ++I)
	{
		const FStack* Has = MCScreen_GetSlot(I); if (!Has || (S.Page && S.Page->Off(I))) continue; const FMCSlotPlace& P = S.Places[I]; const int32 X = C.X + P.X, Y = C.Y + P.Y; const bool bLit = I == Hover || I == Keys; auto Light = [&](const TCHAR* Which) { if (bLit) L.Sprite(Which, X - 4, Y - 4, 24, 24); }; Light(TEXT("container/slot_highlight_back"));
		if (!(S.Page && S.Page->Blocked(I)))
		{
			FStack Show = *Has; FString Count; const bool bGets = bShares && S.QuickCraftSlots.Contains(I) && MCScreen_CanItemQuickReplace(I, S.Carried, true);
			if (bGets) { const int32 Most = MCMenu_SlotMax(I, S.Carried), All = MCScreen_QuickCraftPlaceCount(S.QuickCraftSlots.Num(), S.QuickCraftingType, S.Carried) + FMath::Max(0, Has->Count); Show = S.Carried; Show.Count = FMath::Min(All, Most); if (All > Most) Count = FString::Printf(TEXT("\u00a7e%d"), Most); L.Fill(X, Y, X + 16, Y + 16, -2130706433); }
			if (Show.Count > 0) MCMenu_DrawStack(L, Show, X, Y, Count, P.X + P.Y * S.Size.X, P.From == InUse); else if (P.Icon) L.Sprite(P.Icon, X, Y, 16, 16);
		}
		Light(TEXT("container/slot_highlight_front"));
	}
}
void PutCarried(FMCGuiList& L, FIntPoint C) // on the mouse, or gliding after the slot that the keyboard is on
{
	static FVector2D Glide; static double Then = -1; const FMCScreenState& S = GMCScr; if (S.Carried.Count <= 0) { Then = -1; return; } FStack Show = S.Carried; if (S.bQuickCrafting && S.QuickCraftSlots.Num() > 1) Show.Count = S.QuickCraftRemaining; FIntPoint At((int32)S.CursorGuiX - 8, (int32)S.CursorGuiY - 8);
	if (const int32 Keys = MCScreen_KeySlot(); Keys >= 0) { const FVector2D To(C.X + S.Places[Keys].X + 1, C.Y + S.Places[Keys].Y - 3); const double Now = FPlatformTime::Seconds(); Glide = Then < 0 ? To : FMath::Lerp(To, Glide, FMath::Exp((Then - Now) * 20)); Then = Now; At = FIntPoint(FMath::RoundToInt32(Glide.X), FMath::RoundToInt32(Glide.Y)); } else Then = -1;
	MCMenu_DrawStack(L, Show, At.X, At.Y, FString(), 0, false, true);
}
int32 NextDisc(int32 Playing) // the music disc that a row of them plays after this one
{
	constexpr int32 N = 27; for (int32 I = 1; I <= N; ++I) { const int32 At = (Playing + I + N) % N; if (const FStack* D = MCScreen_GetSlot(At); D && D->Count > 0 && MCItemModels::NameOf(D->ItemId).Contains(TEXT("music_disc_"))) return At; } return -1;
}
void PutTooltip(FMCGuiList& L, const FMCPageDraw& P, int32 Slot, FIntPoint At)
{
	constexpr int32 DiscPlayer = 8; const FMCScreenState& S = GMCScr; const FStack* Has = MCScreen_GetSlot(Slot); if (!Has || (S.Page && S.Page->Blocked(Slot))) return;
	if (Has->Count <= 0) { if (const FString Said = S.Page ? S.Page->Empty(Slot) : FString(); !Said.IsEmpty()) P.Tip(Said); else if (const int32 Ghost = S.Book.GhostAt(S.Places[Slot].X, S.Places[Slot].Y); Ghost >= 0 && MCScreen_HasBook(S.Kind)) { FStack G; G.ItemId = Ghost; G.Count = 1; P.Tip(G); } return; }
	const bool bBundle = MCScr_IsBundleItem(Has->ItemId); if (S.Carried.Count > 0 && !bBundle) return; TArray<FMCRichText> Lines; const int32 Head = MCItemTooltip_Wrap(*Has, Lines); const FString Style = Has->Ext.Pack ? Has->Ext.Pack->TooltipStyle : FString();
	if (S.MenuTypeId == DiscPlayer && Slot < S.Stored && Slot == NextDisc(FMath::Clamp(MCMenu_Data(0), -1, S.Stored))) Lines.Add(MCPlainText(MCLang(TEXT("record.playingNext")))); if (!bBundle) { MCTooltip_Draw(L, S.LastGuiW, S.LastGuiH, At.X, At.Y, Lines, Style, Head); return; }
	FMCBundleView In; int64 Full = 0, Of = 1; for (const FMCHudState::FMCBundleSlotEntry& E : Has->Ext.BundleItems) { In.Items.Emplace(E.ItemId, E.Count); MCItemBundleEntryWeight(E, Full, Of); } In.Selected = Has->Ext.BundleSelected; In.WeightNum = (int32)Full; In.WeightDen = (int32)Of; MCTooltip_DrawBundle(L, S.LastGuiW, S.LastGuiH, At.X, At.Y, Lines, In, Style, Head);
}
void PutEffects(FMCGuiList& L, int32 Right, int32 Top) // beside the inventory, where there is room
{
	const FMCScreenState& S = GMCScr; S.bSeesEffects = S.LastGuiW - Right - 2 >= 32; TArray<FMCEffectView> All; for (const FMCLangEffect& E : GMCLEffects) All.Add({ E.EffectId, E.Duration, E.Amplifier, (E.Flags & 1) != 0, (E.Flags & 4) != 0 }); MCEffects_DrawInventory(L, All, Right + 2, Top, S.LastGuiW, S.LastGuiH, (int32)S.CursorGuiX, (int32)S.CursorGuiY);
}
void CreativePage(FMCGuiList& L, int32 Scale)
{
	FMCScreenState& S = GMCScr; FMCCreativeScreen& Page = S.Creative; const int32 W = S.LastGuiW, H = S.LastGuiH, Mx = (int32)S.CursorGuiX, My = (int32)S.CursorGuiY; const FIntPoint C((W - Page.Wide) / 2, (H - Page.High) / 2); const FStack& Held = GMCHudState.CarriedItem;
	if (S.bMouseValid && (FMCBoxInput::Held() || (FSlateApplication::IsInitialized() && FSlateApplication::Get().GetPressedMouseButtons().Num()))) Page.Drag(Mx, My, W, H); Page.Draw(L, W, H, Mx, My, FPlatformTime::Seconds() * 1000);
	if (Page.Tab == Page.INVENTORY_TAB) { static FMCPortrait Shot(TEXT("mccreateport")); MCMenu_DrawPlayer(L, Shot, FIntRect(C.X + 73, C.Y + 6, C.X + 105, C.Y + 49), Scale, 20); }
	const bool bShares = Page.bQuickCrafting && Page.QuickCraftSlots.Num() > 1 && Held.Count > 0; for (const FMCCreativeScreen::FPlace& P : Page.Places()) if (const FStack* In = bShares && P.Inv >= 0 && Page.QuickCraftSlots.Contains(P.Id) ? &Held : Page.StackAt(P)) MCItemTrim_Draw(L, In->ItemId, In->Ext.TrimMaterial, C.X + P.X, C.Y + P.Y);
	if (Held.Count > 0 && Held.ItemId >= 0) MCItemTrim_Draw(L, Held.ItemId, Held.Ext.TrimMaterial, Mx - 8, My - 8); PutEffects(L, C.X + Page.Wide, C.Y); Page.DrawTooltip(L, W, H, Mx, My);
}
void ContainerPage(FMCGuiList& L, int32 Scale)
{
	FMCScreenState& S = GMCScr; const FIntPoint C = MCScreen_Corner(), Mouse((int32)S.CursorGuiX, (int32)S.CursorGuiY); const bool bBook = MCScreen_HasBook(S.Kind), bOwn = S.Kind == MC_SCR_INVENTORY; const double Now = FPlatformTime::Seconds() * 1000; const FMCPageDraw P{ L, C.X, C.Y, Mouse.X, Mouse.Y, Scale, GScrPartial }; PutPicture(L, C);
	if (MCScreen_BookCovers()) { S.Book.Draw(L, S.LastGuiW, S.LastGuiH, Mouse.X, Mouse.Y, Now); PutCarried(L, C); S.Book.DrawTooltip(L, S.LastGuiW, S.LastGuiH, Mouse.X, Mouse.Y); return; }
	const int32 Hit = MCScreen_HitTestSlot(), Keys = MCScreen_KeySlot(); if (S.Page) S.Page->Under(P); PutWords(L, C); if (bOwn) PutEffects(L, C.X + S.Size.X, C.Y); PutSlots(L, C, Hit); if (bBook) S.Book.DrawGhosts(L, C.X, C.Y, !bOwn);
	if (bBook) { const FIntPoint B = MCScreen_BookButton(); const bool bOver = Hit == MCHitBookButton; L.Sprite(bOver ? TEXT("recipe_book/button_highlighted") : TEXT("recipe_book/button"), B.X, B.Y, 20, 18); if (bOver) MCGui_RequestCursor(EMCCursor::PointingHand); S.Book.Draw(L, S.LastGuiW, S.LastGuiH, Mouse.X, Mouse.Y, Now); }
	PutCarried(L, C); if (S.Page) S.Page->Over(P); if (Hit == MCHitBookButton) P.Tip(MCLang(TEXT("gui.recipebook.tooltip"))); if (Keys >= 0) PutTooltip(L, P, Keys, C + FIntPoint(S.Places[Keys].X, S.Places[Keys].Y)); else if (Hit >= 0) PutTooltip(L, P, Hit, Mouse); if (bBook) S.Book.DrawTooltip(L, S.LastGuiW, S.LastGuiH, Mouse.X, Mouse.Y);
}
}

void UMCScreenWidget::NativeTick(const FGeometry& Geometry, float Seconds) { Super::NativeTick(Geometry, Seconds); GMCScr.Conn = Connection.Get(); MCScreen_Tick(GetOwningPlayer(), Seconds); }
int32 UMCScreenWidget::NativePaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& Culling, FSlateWindowElementList& Out, int32 Layer, const FWidgetStyle& Style, bool bParentEnabled) const
{
	FMCScreenState& S = GMCScr; if (S.Kind == MC_SCR_CLOSED) return Layer; GMCursorFrame = EMCCursor::Default; const FVector2D Window = MCGui_WindowSize(Out); const FMCGuiScale Scale = MCGui_Scale(Window, Window); S.LastGuiW = Scale.GuiW; S.LastGuiH = Scale.GuiH;
	if (!S.bCursorGuiOverride && S.bMouseValid && Window.X > 0) { S.CursorGuiX = S.MouseWinX * Scale.GuiW / Window.X; S.CursorGuiY = S.MouseWinY * Scale.GuiH / Window.Y; }
	FMCGuiList L = MCGui_List(); L.InGameBackground(Scale.GuiW, Scale.GuiH); if (S.Kind == MC_SCR_INVENTORY && S.bCreative) CreativePage(L, Scale.S); else ContainerPage(L, Scale.S); Layer = MCGui_Paint(L, Scale, Out, Layer + 1); GMCursorApplied = GMCursorFrame; return Layer;
}
FCursorReply UMCScreenWidget::NativeOnCursorQuery(const FGeometry& Geometry, const FPointerEvent& Event) { return MCGui_CursorReply(); }
