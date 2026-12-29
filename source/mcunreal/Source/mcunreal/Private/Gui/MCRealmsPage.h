// What most pages of Realms have: a title, something in the middle, buttons below, and words that appear when something was tried.
#pragma once
#include "Gui/MCRealmsScreens.h"
#include "MCUnreal.h"

namespace RlmInk { constexpr int32 Grey = 0xFFA0A0A0, Red = 0xFFFF0000, Dim = 0xFF4C4C4C; }

struct FRlmPage : FRlmScreen
{
	FRlmScreenPtr Back; FRlmFrameLayout Layout; TSharedPtr<FRlmList> Rows; bool bBands = false; // bBands: dark between two lines, as a list has it
	FRlmPage(const FMCRichText& InTitle, FRlmScreenPtr InBack) : FRlmScreen(InTitle), Back(MoveTemp(InBack)), Layout(this) {}
	virtual void Build() = 0; virtual void Head() { Layout.TitleHeader(Title); } virtual void Ready() {} // Ready: all of it has its place
	virtual void Init() override { Layout.Clear(); Rows = nullptr; Head(); Build(); AddAll(Layout); Reposition(); Ready(); } virtual void Reposition() override { Layout.Arrange(); if (Rows) Rows->UpdateSize(W, Layout); } virtual void OnClose() override { Rlm_SetScreen(Back); }
	virtual void Background(FRlmG& G) override { FRlmScreen::Background(G); if (bBands && !Rows) G.L.Texture(TEXT("textures/gui/menu_list_background.png"), 0, Layout.HeaderH, 0, 0, W, Layout.ContentH(), 32, 32); }
	virtual void Render(FRlmG& G) override
	{
		FRlmScreen::Render(G); if (bBands && !Rows) { G.L.Texture(TEXT("textures/gui/header_separator.png"), 0, Layout.HeaderH - 2, 0, 0, W, 2, 32, 2); G.L.Texture(TEXT("textures/gui/footer_separator.png"), 0, H - Layout.FooterH, 0, 0, W, 2, 32, 2); } if (Below && Said.Num()) G.L.Centered(Said, W / 2, Below->Bottom() + 8, -1);
	}

	template <class T> TSharedRef<T> Use(TSharedRef<T> List) { Rows = List; Layout.Contents->Add(TSharedRef<FRlmList>(List)); return List; } // a list that fills the middle
	TSharedRef<FRlmLinear> Foot(int32 Gap = 8) { TSharedRef<FRlmLinear> R = Rlm_Row(Gap); Layout.Footer->Add(R); return R; } TSharedRef<FRlmButton> BackButton(int32 Wide = 150, const TCHAR* Key = TEXT("gui.back")) { return Rlm_Button(Rlm_T(Key), [this] { OnClose(); }, Wide); }
	static TSharedRef<FRlmLinear> Named(const FMCRichText& Name, const TSharedRef<FRlmWidget>& Of) { TSharedRef<FRlmLinear> C = Rlm_Column(4); C->Add(MakeShared<FRlmString>(Name)); C->Add(Of); return C; }
	void Say(const TCHAR* Key, int32 Ink, const TSharedPtr<FRlmWidget>& Under) { Said = Rlm_Color(Rlm_T(Key), Ink); Below = Under; GMCNarrator.SaySystemNow(MCTextString(Said)); } void Hush() { Said.Reset(); }
	bool Failed(const FMCRealmsFail& F, const TCHAR* What, const FRlmScreenPtr& Then) { if (!F) return false; UE_LOG(LogMCUnreal, Error, TEXT("Realms: could not %s"), What); if (Then) Rlm_SetScreen(RlmScr_Error(F, Then)); return true; }
	static bool Blank(const FString& S) { return S.TrimStartAndEnd().IsEmpty(); }
private:
	FMCRichText Said; TSharedPtr<FRlmWidget> Below;
};
