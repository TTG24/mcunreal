// MCRealmsUi.h: Screen, AbstractWidget, the layouts and the selection lists of net/minecraft/client/gui as small classes, so that the many screens of
// com/mojang/realmsclient can be written the way Java writes them. Drawing goes through FMCGuiList like everywhere else.
// CEH = ContainerEventHandler, AW = AbstractWidget, ASL = AbstractSelectionList, ASA = AbstractScrollArea.
#pragma once

#include "CoreMinimal.h"
#include "Gui/MCEditBox.h"
#include "Gui/MCGuiOps.h"
#include "Gui/MCNarrator.h"
#include "Gui/MCWidgets.h"
#include "Net/MCRealmsClient.h"
#include "Player/MCOptions.h" // MCOptions_WheelCycles

struct FRlmNode; struct FRlmWidget; struct FRlmScreen; struct FRlmList;
using FRlmPtr = TSharedPtr<FRlmNode>; using FRlmScreenPtr = TSharedPtr<FRlmScreen>;

// ---- texts ----
inline FMCRichText Rlm_Lit(const FString& S) { return MCPlainText(S); }                                                    // Component.literal
inline FMCRichText Rlm_T(const TCHAR* Key, const TArray<FString>& Args = {}) { return MCPlainText(MCRealms_Text(Key, Args)); } // Component.translatable
inline FMCRichText Rlm_Color(FMCRichText T, int32 Rgb) { for (FMCTextRun& R : T) if (!R.bHasColor) { R.bHasColor = true; R.Color = Rgb & 0xFFFFFF; } return T; }
inline FMCRichText Rlm_Bold(FMCRichText T) { for (FMCTextRun& R : T) R.bBold = true; return T; }
inline FMCRichText Rlm_Underline(FMCRichText T) { for (FMCTextRun& R : T) R.bUnderlined = true; return T; }
inline FMCRichText Rlm_Add(FMCRichText A, const FMCRichText& B) { A.Append(B); return A; }
FMCRichText Rlm_Clip(const FMCRichText& T, int32 MaxWidth);   // ComponentRenderUtils.clipText
FString Rlm_Dots(double NowMs);                               // LoadingDotsText.get
void Rlm_Click();                                             // the button sound
struct FRlmLines // MultiLineLabel
{
	TArray<FMCRichText> Lines; int32 Width = 0;
	static FRlmLines Make(const FMCRichText& T, int32 MaxWidth = MAX_int32, int32 MaxLines = MAX_int32);
	int32 Draw(FMCGuiList& L, bool bCenter, int32 X, int32 Y, int32 LineHeight = 9, int32 Color = -1) const; // the y below the last line
};

// ---- input ----
enum class ERlmDir : uint8 { Up, Down, Left, Right };
struct FRlmRect { int32 X = 0, Y = 0, W = 0, H = 0; int32 Bound(ERlmDir D) const { return D == ERlmDir::Up ? Y : D == ERlmDir::Left ? X : D == ERlmDir::Down ? Y + H - 1 : X + W - 1; } FRlmRect Border(ERlmDir D) const; bool Has(int32 Px, int32 Py) const { return Px >= X && Px < X + W && Py >= Y && Py < Y + H; } };
struct FRlmNav { enum class EKind : uint8 { Tab, Arrow, Initial }; EKind Kind = EKind::Tab; bool bForward = true; ERlmDir Dir = ERlmDir::Down; bool bPrev = false; FRlmRect Prev; ERlmDir First() const { return Kind == EKind::Tab ? (bForward ? ERlmDir::Down : ERlmDir::Up) : Kind == EKind::Arrow && (Dir == ERlmDir::Up || Dir == ERlmDir::Down) ? Dir : ERlmDir::Down; } };
using FRlmPath = TArray<FRlmPtr>; // ComponentPath: from the container to the leaf, empty = null
struct FRlmMouse { double X = 0, Y = 0; int32 Button = 0; bool bShift = false; };
struct FRlmKey { int32 Vk = 0; bool bShift = false, bCtrl = false; bool Escape() const { return Vk == 41; } bool Selection() const { return Vk == 40 || Vk == 44 || Vk == 88; } };
bool Rlm_Keyboard(); void Rlm_SetKeyboard(bool b); // Minecraft.getLastInputType().isKeyboard()

struct FRlmG // GuiGraphicsExtractor
{
	FMCGuiList& L; int32 GuiW, GuiH, Mx, My; double Now; bool bNoMouse = false; // extractWithoutMouse
	int32 MouseX() const { return bNoMouse ? MIN_int32 : Mx; } int32 MouseY() const { return bNoMouse ? MIN_int32 : My; }
	bool Over(int32 X, int32 Y, int32 W, int32 H) const; // hovered: inside the rectangle and the scissor, last input the mouse
	enum class ETip : uint8 { Cursor, Menu, Widget }; bool bTip = false; TArray<FMCRichText> TipLines; ETip TipAt = ETip::Cursor; FRlmRect TipRect; int32 TipX = 0, TipY = 0;
	void Tip(const TArray<FMCRichText>& Lines, ETip At = ETip::Cursor, const FRlmRect& Rect = FRlmRect(), bool bReplace = false); // setTooltipForNextFrame
	void Finish(); // extractDeferredElements
	void Outline(int32 X, int32 Y, int32 W, int32 H, int32 Argb);
};

// ---- LayoutElement + GuiEventListener ----
struct FRlmNode : TSharedFromThis<FRlmNode>
{
	int32 X = 0, Y = 0, W = 0, H = 0, TabGroup = 0;
	virtual ~FRlmNode() {}
	virtual int32 GetX() const { return X; } virtual int32 GetY() const { return Y; } virtual int32 GetW() const { return W; } virtual int32 GetH() const { return H; }
	virtual void SetX(int32 V) { X = V; } virtual void SetY(int32 V) { Y = V; } virtual void SetW(int32 V) { W = V; } virtual void SetH(int32 V) { H = V; } void SetPos(int32 NX, int32 NY) { SetX(NX); SetY(NY); } void SetSize(int32 NW, int32 NH) { SetW(NW); SetH(NH); }
	int32 Right() const { return GetX() + GetW(); } int32 Bottom() const { return GetY() + GetH(); } virtual FRlmRect Rect() const { return { GetX(), GetY(), GetW(), GetH() }; }
	virtual void Arrange() {} // Layout.arrangeElements
	virtual void VisitWidgets(TFunctionRef<void(const TSharedRef<FRlmWidget>&)> F) {}

	virtual bool MouseOver(double Px, double Py) { return false; }
	virtual bool MouseClicked(const FRlmMouse& M, bool bDouble) { return false; } virtual bool MouseReleased(const FRlmMouse& M) { return false; }
	virtual bool MouseDragged(const FRlmMouse& M, double DX, double DY) { return false; } virtual bool MouseScrolled(double Px, double Py, double Amount) { return false; }
	virtual bool KeyPressed(const FRlmKey& K) { return false; } virtual bool CharTyped(TCHAR C) { return false; }
	virtual bool TakesFocus() const { return true; } // shouldTakeFocusAfterInteraction
	virtual void SetFocused(bool b) {} virtual bool IsFocused() const { return false; }
	virtual FRlmRect Border(ERlmDir D) { return Rect().Border(D); } virtual FRlmPath NextFocus(const FRlmNav& N) { return {}; }
	virtual void Update(int32 Mx, int32 My) {} // Updatable
	virtual FString Describe() { return FString(); } virtual TArray<FRlmPtr> Parts() { return Kids(); } virtual bool Clips() const { return false; } // tests (mc.test.realms): what is on the screen and where
	virtual bool CapturesInput() { const FRlmPtr F = Focused; return F && F->CapturesInput(); } // Screen.isInputCaptured: an edit box that takes text has the focus

	// ContainerEventHandler
	FRlmPtr Focused; bool bDragging = false;
	virtual TArray<FRlmPtr> Kids() { return {}; } virtual FRlmPtr KidAt(double Px, double Py); virtual void SetFocusedKid(FRlmPtr N);
	bool C_Clicked(const FRlmMouse& M, bool bDouble); bool C_Released(const FRlmMouse& M); bool C_Dragged(const FRlmMouse& M, double DX, double DY); bool C_Scrolled(double Px, double Py, double Amount);
	bool C_Key(const FRlmKey& K) { const FRlmPtr F = Focused; return F && F->KeyPressed(K); } bool C_Char(TCHAR C) { const FRlmPtr F = Focused; return F && F->CharTyped(C); }
	FRlmRect C_Border(ERlmDir D) { return Focused ? Focused->Border(D) : Rect().Border(D); } FRlmPath C_Next(const FRlmNav& N);
	FRlmPath With(FRlmPath Child) { if (Child.Num()) Child.Insert(AsShared(), 0); return Child; } FRlmPath Leaf() { return { AsShared() }; } // ComponentPath.path, leaf
private:
	FRlmPath C_Arrow(const FRlmNav& N); FRlmPath C_InDirection(const FRlmRect& From, const FRlmPtr& Excluded, const FRlmNav& N);
};
void Rlm_ApplyFocus(const FRlmPath& P, bool bFocused);

// ---- layouts ----
struct FRlmCell // LayoutSettings
{
	int32 L = 0, T = 0, R = 0, B = 0; float XA = 0, YA = 0;
	FRlmCell& Pad(int32 V) { L = T = R = B = V; return *this; } FRlmCell& PadLeft(int32 V) { L = V; return *this; } FRlmCell& PadTop(int32 V) { T = V; return *this; } FRlmCell& PadRight(int32 V) { R = V; return *this; } FRlmCell& PadBottom(int32 V) { B = V; return *this; }
	FRlmCell& PadX(int32 V) { L = R = V; return *this; } FRlmCell& PadY(int32 V) { T = B = V; return *this; } FRlmCell& AlignX(float V) { XA = V; return *this; } FRlmCell& AlignY(float V) { YA = V; return *this; } FRlmCell& Align(float AX, float AY) { XA = AX; YA = AY; return *this; }
	FRlmCell& Center() { XA = 0.5f; return *this; } FRlmCell& Middle() { YA = 0.5f; return *this; } FRlmCell& RightSide() { XA = 1; return *this; } FRlmCell& BottomSide() { YA = 1; return *this; }
};
struct FRlmLayout : FRlmNode // AbstractLayout
{
	struct FChild { FRlmPtr Node; FRlmCell C; int32 Row = 0, Col = 0, Rows = 1, Cols = 1; int32 FullW() const { return Node->GetW() + C.L + C.R; } int32 FullH() const { return Node->GetH() + C.T + C.B; } void PutX(int32 At, int32 Space); void PutY(int32 At, int32 Space); };
	TArray<FChild> Childs; FRlmCell Default;
	FRlmCell Cell() const { return Default; } // newCellSettings
	virtual void SetX(int32 V) override; virtual void SetY(int32 V) override; virtual void Arrange() override; virtual void VisitWidgets(TFunctionRef<void(const TSharedRef<FRlmWidget>&)> F) override; virtual void Clear() { Childs.Reset(); }
	template <class T> TSharedRef<T> Put(TSharedRef<T> N, const FRlmCell& C, int32 Row = 0, int32 Col = 0, int32 Rows = 1, int32 Cols = 1) { FChild E; E.Node = N; E.C = C; E.Row = Row; E.Col = Col; E.Rows = Rows; E.Cols = Cols; Childs.Add(E); return N; }
};
struct FRlmSpacer : FRlmNode { FRlmSpacer(int32 InW, int32 InH) { W = InW; H = InH; } }; // SpacerElement
struct FRlmGrid : FRlmLayout // GridLayout
{
	int32 RowGap = 0, ColGap = 0; virtual void Arrange() override;
	template <class T> TSharedRef<T> Add(TSharedRef<T> N, int32 Row, int32 Col) { return Put(N, Default, Row, Col); }
	template <class T> TSharedRef<T> Add(TSharedRef<T> N, int32 Row, int32 Col, const FRlmCell& C) { return Put(N, C, Row, Col); }
	template <class T> TSharedRef<T> Add(TSharedRef<T> N, int32 Row, int32 Col, int32 Rows, int32 Cols, const FRlmCell& C) { return Put(N, C, Row, Col, Rows, Cols); }
};
struct FRlmRows // GridLayout.RowHelper
{
	TSharedRef<FRlmGrid> Grid; int32 Columns, Index = 0; FRlmRows(TSharedRef<FRlmGrid> G, int32 InColumns) : Grid(G), Columns(InColumns) {}
	template <class T> TSharedRef<T> Add(TSharedRef<T> N, int32 Span, const FRlmCell& C) { int32 Row = Index / Columns, Col = Index % Columns; if (Col + Span > Columns) { ++Row; Col = 0; Index = FMath::DivideAndRoundUp(Index, Columns) * Columns; } Index += Span; return Grid->Add(N, Row, Col, 1, Span, C); }
	template <class T> TSharedRef<T> Add(TSharedRef<T> N, int32 Span = 1) { return Add(N, Span, Grid->Default); }
};
struct FRlmLinear : FRlmGrid // LinearLayout
{
	bool bVertical; int32 Next = 0; FRlmLinear(bool bInVertical, int32 Gap = 0) : bVertical(bInVertical) { Spacing(Gap); } void Spacing(int32 Gap) { if (bVertical) RowGap = Gap; else ColGap = Gap; } virtual void Clear() override { FRlmGrid::Clear(); Next = 0; }
	template <class T> TSharedRef<T> Add(TSharedRef<T> N, const FRlmCell& C) { const int32 i = Next++; return Put(N, C, bVertical ? i : 0, bVertical ? 0 : i); }
	template <class T> TSharedRef<T> Add(TSharedRef<T> N) { return Add(N, Default); }
};
inline TSharedRef<FRlmLinear> Rlm_Column(int32 Gap = 0) { return MakeShared<FRlmLinear>(true, Gap); } inline TSharedRef<FRlmLinear> Rlm_Row(int32 Gap = 0) { return MakeShared<FRlmLinear>(false, Gap); }
struct FRlmFrame : FRlmLayout // FrameLayout
{
	int32 MinW = 0, MinH = 0; FRlmFrame(int32 InW = 0, int32 InH = 0) : MinW(InW), MinH(InH) { Default.Align(0.5f, 0.5f); } virtual void Arrange() override;
	template <class T> TSharedRef<T> Add(TSharedRef<T> N, const FRlmCell& C) { return Put(N, C); } template <class T> TSharedRef<T> Add(TSharedRef<T> N) { return Put(N, Default); }
	static void AlignIn(FRlmNode& N, const FRlmRect& R, float AX, float AY); static void CenterIn(FRlmNode& N, const FRlmRect& R) { AlignIn(N, R, 0.5f, 0.5f); }
};
struct FRlmEqual : FRlmLayout // EqualSpacingLayout, horizontal
{
	FRlmEqual(int32 InW, int32 InH) { W = InW; H = InH; } virtual void Arrange() override; template <class T> TSharedRef<T> Add(TSharedRef<T> N, const FRlmCell& C) { return Put(N, C); } template <class T> TSharedRef<T> Add(TSharedRef<T> N) { return Put(N, Default); }
};
struct FRlmFrameLayout : FRlmLayout // HeaderAndFooterLayout
{
	FRlmScreen* Screen; int32 HeaderH, FooterH, MarginTop = 30; TSharedRef<FRlmFrame> Header = MakeShared<FRlmFrame>(), Contents = MakeShared<FRlmFrame>(), Footer = MakeShared<FRlmFrame>();
	FRlmFrameLayout(FRlmScreen* S, int32 InHeader = 33, int32 InFooter = 33) : Screen(S), HeaderH(InHeader), FooterH(InFooter) {}
	virtual void SetX(int32) override {} virtual void SetY(int32) override {} virtual int32 GetX() const override { return 0; } virtual int32 GetY() const override { return 0; } virtual int32 GetW() const override; virtual int32 GetH() const override; int32 ContentH() const;
	virtual void Arrange() override; virtual void VisitWidgets(TFunctionRef<void(const TSharedRef<FRlmWidget>&)> F) override { Header->VisitWidgets(F); Contents->VisitWidgets(F); Footer->VisitWidgets(F); } virtual void Clear() override { Header->Clear(); Contents->Clear(); Footer->Clear(); }
	void TitleHeader(const FMCRichText& T);
};

// ---- widgets ----
struct FRlmWidget : FRlmNode // AbstractWidget
{
	FMCRichText Msg; bool bActive = true, bVisible = true, bHovered = false, bFocus = false; FMCRichText Tooltip; double TipDelayMs = 0;
	virtual void VisitWidgets(TFunctionRef<void(const TSharedRef<FRlmWidget>&)> F) override { F(StaticCastSharedRef<FRlmWidget>(AsShared())); }
	virtual FString Describe() override { return !bVisible ? FString() : (IsActive() ? TEXT("on ") : TEXT("off ")) + MCTextString(Msg); }
	virtual bool IsActive() const { return bVisible && bActive; } bool Highlighted() const { return Rlm_Keyboard() ? bFocusedNow() : bHovered; } bool Inside(double Px, double Py) const { return Px >= GetX() && Py >= GetY() && Px < Right() && Py < Bottom(); }
	void Render(FRlmG& G); virtual void DrawWidget(FRlmG& G) {} void HandleCursor() const { if (bHovered) MCGui_RequestCursor(IsActive() ? EMCCursor::PointingHand : EMCCursor::NotAllowed); }
	virtual void SetMsg(const FMCRichText& T) { Msg = T; } FMCRichText Label() const { return MCWidgetLabel(Msg, bActive); }
	virtual void OnClick(const FRlmMouse& M, bool bDouble) {} virtual void OnRelease(const FRlmMouse& M) {} virtual void OnDrag(const FRlmMouse& M, double DX, double DY) {} virtual void DownSound() { Rlm_Click(); }
	virtual bool MouseOver(double Px, double Py) override { return IsActive() && Inside(Px, Py) && !Rlm_Keyboard(); }
	virtual bool MouseClicked(const FRlmMouse& M, bool bDouble) override; virtual bool MouseReleased(const FRlmMouse& M) override { if (M.Button) return false; OnRelease(M); return true; } virtual bool MouseDragged(const FRlmMouse& M, double DX, double DY) override { if (M.Button) return false; OnDrag(M, DX, DY); return true; }
	virtual FRlmPath NextFocus(const FRlmNav& N) override { return IsActive() && !IsFocused() ? Leaf() : FRlmPath(); } virtual void SetFocused(bool b) override { bFocus = b; } virtual bool IsFocused() const override { return bFocus; }
	virtual void Narrate(const FMCNarrationOutput& O); virtual bool NarrationActive() const { return IsActive(); } virtual void Narratables(TArray<TSharedPtr<FRlmWidget>>& Out) { Out.Add(StaticCastSharedRef<FRlmWidget>(AsShared())); }
private:
	bool bFocusedNow() const { return IsFocused(); } double TipStart = 0; bool bTipShown = false;
};
struct FRlmButton : FRlmWidget // Button.Plain
{
	TFunction<void()> Press; FString Narration; // createNarration, empty = "gui.narrate.button"
	FRlmButton(const FMCRichText& T, TFunction<void()> InPress, int32 InW = 150, int32 InH = 20, int32 InX = 0, int32 InY = 0) : Press(MoveTemp(InPress)) { Msg = T; W = InW; H = InH; X = InX; Y = InY; }
	virtual void DrawWidget(FRlmG& G) override { Contents(G); HandleCursor(); } virtual void Contents(FRlmG& G); void DefaultSprite(FRlmG& G) const; virtual void OnPress(bool bShift) { if (Press) { const TFunction<void()> P = Press; P(); } }
	virtual void OnClick(const FRlmMouse& M, bool bDouble) override { OnPress(M.bShift); } virtual bool KeyPressed(const FRlmKey& K) override; virtual void Narrate(const FMCNarrationOutput& O) override;
};
inline TSharedRef<FRlmButton> Rlm_Button(const FMCRichText& T, TFunction<void()> Press, int32 W = 150) { return MakeShared<FRlmButton>(T, MoveTemp(Press), W); }
struct FRlmRealmsButton : FRlmButton { using FRlmButton::FRlmButton; virtual void Contents(FRlmG& G) override; }; // components/RealmsButton.java
struct FRlmIconButton : FRlmButton // SpriteIconButton
{
	enum class EShow : uint8 { Icon, Text, TextAndOffsetIcon, TextAndIcon }; EShow Show; FString Sprite; int32 IconW, IconH;
	FRlmIconButton(const FMCRichText& T, TFunction<void()> P, EShow InShow, const FString& InSprite, int32 IW, int32 IH, int32 InW = 150, int32 InH = 20) : FRlmButton(T, MoveTemp(P), InW, InH), Show(InShow), Sprite(InSprite), IconW(IW), IconH(IH) {}
	virtual void Contents(FRlmG& G) override;
};
struct FRlmImageButton : FRlmButton // ImageButton; the sprites of WidgetSprites
{
	FString Enabled, Disabled, EnabledFocused, DisabledFocused; FRlmImageButton(int32 InW, int32 InH, const FString& E, const FString& EF, TFunction<void()> P, const FMCRichText& T = {}) : FRlmButton(T, MoveTemp(P), InW, InH), Enabled(E), Disabled(E), EnabledFocused(EF), DisabledFocused(EF) {} virtual void Contents(FRlmG& G) override;
};
struct FRlmCycle : FRlmButton // CycleButton; the values are the numbers 0 .. Count - 1
{
	FMCRichText Name; int32 Count, Value; TFunction<FMCRichText(int32)> Text; TFunction<void(int32)> Changed; TFunction<FMCRichText(int32)> TipOf; TFunction<FString(int32)> SpriteOf; enum class EShow : uint8 { NameAndValue, Value, Hide }; EShow Show = EShow::NameAndValue;
	FRlmCycle(const FMCRichText& InName, int32 InCount, int32 InValue, TFunction<FMCRichText(int32)> InText, TFunction<void(int32)> InChanged, int32 InW = 150, int32 InH = 20) : FRlmButton({}, nullptr, InW, InH), Name(InName), Count(InCount), Value(InValue), Text(MoveTemp(InText)), Changed(MoveTemp(InChanged)) { SetValue(Value); }
	FMCRichText Full(int32 V) const { return Rlm_T(TEXT("options.generic_value"), { MCTextString(Name), MCTextString(Text(V)) }); } void SetValue(int32 V) { Value = V; Msg = Show == EShow::NameAndValue ? Full(V) : Text(V); Tooltip = TipOf ? TipOf(V) : FMCRichText(); }
	void Cycle(int32 D) { SetValue((Value + D + Count) % Count); if (Changed) Changed(Value); } virtual void OnPress(bool bShift) override { Cycle(bShift ? -1 : 1); } virtual bool MouseScrolled(double, double, double A) override { if (!MCOptions_WheelCycles()) return false; if (A > 0) Cycle(-1); else if (A < 0) Cycle(1); return true; }
	virtual void Contents(FRlmG& G) override; virtual void Narrate(const FMCNarrationOutput& O) override;
};
TSharedRef<FRlmCycle> Rlm_OnOff(const FMCRichText& Name, bool bValue, TFunction<void(bool)> Changed, int32 W = 150); // CycleButton.onOffBuilder: value 0 = on, 1 = off
struct FRlmImage : FRlmWidget // ImageWidget
{
	bool bSprite; FString Id; int32 TexW, TexH; FRlmImage(int32 InW, int32 InH, const FString& InId, bool bInSprite, int32 TW = 0, int32 TH = 0) : bSprite(bInSprite), Id(InId), TexW(TW ? TW : InW), TexH(TH ? TH : InH) { W = InW; H = InH; } virtual bool IsActive() const override { return false; } virtual void DrawWidget(FRlmG& G) override { if (bSprite) G.L.Sprite(Id, X, Y, W, H); else G.L.Texture(Id, X, Y, 0, 0, W, H, TexW, TexH); }
};
struct FRlmString : FRlmWidget // StringWidget
{
	int32 MaxW = 0; bool bScroll = false; FRlmString(const FMCRichText& T); FRlmString(int32 InW, int32 InH, const FMCRichText& T) { Msg = T; W = InW; H = InH; bActive = false; } virtual void SetMsg(const FMCRichText& T) override; virtual int32 GetW() const override; virtual void DrawWidget(FRlmG& G) override; virtual void Narrate(const FMCNarrationOutput&) override {}
};
struct FRlmText : FRlmWidget // MultiLineTextWidget
{
	int32 MaxW = MAX_int32, MaxRows = MAX_int32; bool bCentered = false; FRlmText(const FMCRichText& T, int32 InMaxW = MAX_int32, bool bInCentered = false, int32 InMaxRows = MAX_int32) : MaxW(InMaxW), MaxRows(InMaxRows), bCentered(bInCentered) { Msg = T; bActive = false; }
	virtual void SetMsg(const FMCRichText& T) override { Msg = T; bCached = false; } void SetMaxW(int32 V) { MaxW = V; bCached = false; } const FRlmLines& Lines() const; virtual int32 GetW() const override { return Lines().Width; } virtual int32 GetH() const override { return Lines().Lines.Num() * 9; } virtual void DrawWidget(FRlmG& G) override; virtual void Narrate(const FMCNarrationOutput&) override {}
protected:
	mutable FRlmLines Cache; mutable int32 CacheW = -1; mutable bool bCached = false;
};
struct FRlmFocusText : FRlmText // FocusableTextWidget
{
	int32 Padding, FixedW; bool bAlwaysBorder = true; enum class EFill : uint8 { Always, OnFocus, Never }; EFill Fill = EFill::Always; TFunction<void()> Link; // the click action of the text, if it has one
	FRlmFocusText(const FMCRichText& T, int32 InPadding = 4, int32 InMaxW = -1); void SetMaxWidth(int32 V) { FRlmText::SetMaxW(V - Padding * 2); } void UpdateHeight(); virtual void SetMsg(const FMCRichText& T) override; virtual int32 GetW() const override { return W; } virtual int32 GetH() const override { return H; }
	virtual void DrawWidget(FRlmG& G) override; virtual void DownSound() override {} virtual bool KeyPressed(const FRlmKey& K) override; virtual void OnClick(const FRlmMouse& M, bool bDouble) override; virtual void Narrate(const FMCNarrationOutput& O) override;
};
struct FRlmDots : FRlmWidget { FRlmDots(const FMCRichText& T); virtual bool IsActive() const override { return false; } virtual void DrawWidget(FRlmG& G) override; }; // LoadingDotsWidget
struct FRlmBox : FRlmWidget // EditBox
{
	FMCEditBox B; TFunction<void(const FString&)> Responder; TFunction<FString(const FString&)> Filter; FRlmBox(int32 InW, int32 InH, const FMCRichText& Name); void SetValue(const FString& V); const FString& Value() const { return B.Value; } void SetHint(const FString& S) { B.Hint = S; } void SetMaxLength(int32 V);
	virtual void DownSound() override {} virtual void SetFocused(bool b) override; virtual FRlmPath NextFocus(const FRlmNav& N) override; virtual void OnClick(const FRlmMouse& M, bool bDouble) override; virtual void OnDrag(const FRlmMouse& M, double, double) override; virtual bool KeyPressed(const FRlmKey& K) override; virtual bool CharTyped(TCHAR C) override; virtual void DrawWidget(FRlmG& G) override; virtual void Narrate(const FMCNarrationOutput& O) override;
	virtual FString Describe() override { return (IsActive() && bEditable ? TEXT("on ") : TEXT("off ")) + MCTextString(Msg) + TEXT(" = ") + B.Value; }
	virtual bool CapturesInput() override { return IsActive() && bFocus && bEditable; } // EditBox.canConsumeInput
	void Place() { B.X = GetX(); B.Y = GetY(); B.W = GetW(); B.H = GetH(); B.bEditable = bEditable && bActive; } bool bEditable = true;
private:
	void Changed(const FString& Old) { if (Old != B.Value && Responder) Responder(B.Value); }
};
struct FRlmSlider : FRlmWidget // AbstractSliderButton
{
	FMCSlider S; TFunction<FMCRichText(double)> Text; TFunction<void(double)> Apply, Released; FRlmSlider(int32 InW, int32 InH, double Value, TFunction<FMCRichText(double)> InText, TFunction<void(double)> InApply) : Text(MoveTemp(InText)), Apply(MoveTemp(InApply)) { W = InW; H = InH; S.Value = Value; Msg = Text(Value); }
	void SetValue(double V) { const double Old = S.Value; S.SetValue(V); After(Old); } virtual void SetFocused(bool b) override; virtual void OnClick(const FRlmMouse& M, bool bDouble) override; virtual void OnDrag(const FRlmMouse& M, double, double) override; virtual void OnRelease(const FRlmMouse& M) override; virtual void DownSound() override {} virtual bool KeyPressed(const FRlmKey& K) override; virtual void DrawWidget(FRlmG& G) override; virtual void Narrate(const FMCNarrationOutput& O) override;
private:
	void Sync() { S.X = GetX(); S.Y = GetY(); S.W = GetW(); S.H = GetH(); S.bActive = bActive; S.bKeyboard = Rlm_Keyboard(); S.bFocused = bFocus; } void After(double Old) { if (Old != S.Value && Apply) Apply(S.Value); Msg = Text(S.Value); }
};

// ---- AbstractScrollArea + AbstractContainerWidget ----
struct FRlmArea : FRlmWidget
{
	double Scroll = 0, Rate = 0; bool bScrolling = false, bTabInside = true;
	virtual bool Clips() const override { return true; }
	virtual int32 ContentHeight() const { return GetH(); } int32 MaxScroll() const { return FMath::Max(0, ContentHeight() - GetH()); } bool Scrollable() const { return MaxScroll() > 0; } virtual void SetScroll(double V) { Scroll = FMath::Clamp(V, 0.0, (double)MaxScroll()); } int32 ScrollerH() const { return FMath::Clamp((int32)((float)(GetH() * GetH()) / ContentHeight()), 32, FMath::Max(GetH() - 8, 32)); }
	virtual int32 ScrollBarX() const { return Right() - 6; } int32 ScrollBarY() const { return MaxScroll() == 0 ? GetY() : FMath::Max(GetY(), (int32)Scroll * (GetH() - ScrollerH()) / MaxScroll() + GetY()); } bool OverBar(double Px, double Py) const { return Px >= ScrollBarX() && Px <= ScrollBarX() + 6 && Py >= GetY() && Py < Bottom(); } void DrawBar(FRlmG& G);
	virtual bool MouseClicked(const FRlmMouse& M, bool bDouble) override; virtual bool MouseReleased(const FRlmMouse& M) override; virtual bool MouseDragged(const FRlmMouse& M, double DX, double DY) override; virtual bool MouseScrolled(double Px, double Py, double Amount) override; virtual bool KeyPressed(const FRlmKey& K) override { return C_Key(K); } virtual bool CharTyped(TCHAR C) override { return C_Char(C); }
	virtual FRlmPath NextFocus(const FRlmNav& N) override; virtual FRlmRect Border(ERlmDir D) override { return C_Border(D); } virtual bool IsFocused() const override { return Focused.IsValid(); } virtual void SetFocused(bool b) override { if (!b) SetFocusedKid(nullptr); } virtual void OnRelease(const FRlmMouse&) override { bScrolling = false; }
};
struct FRlmScrollBox : FRlmArea // ScrollableLayout.Container
{
	TSharedRef<FRlmNode> Content; TArray<TSharedPtr<FRlmWidget>> Items; int32 MinW = 0, MinH = 0, MaxH, Spacing = 4; bool bBoth = true; float YA = 0; FRlmScrollBox(TSharedRef<FRlmNode> C, int32 InMaxH) : Content(C), MaxH(InMaxH) { H = InMaxH; Rate = 10; Refresh(); }
	int32 Reserve() const { return Spacing + 6; } int32 Offset() const { return FMath::FloorToInt(YA * (GetH() - ContentHeight()) + 0.5f) - (int32)Scroll; } void Refresh() { Items.Reset(); Content->VisitWidgets([this](const TSharedRef<FRlmWidget>& N) { Items.Add(N); }); }
	virtual int32 ContentHeight() const override { return Content->GetH(); } virtual TArray<FRlmPtr> Kids() override { TArray<FRlmPtr> R; for (const TSharedPtr<FRlmWidget>& I : Items) R.Add(I); return R; } virtual void DrawWidget(FRlmG& G) override; virtual void SetFocusedKid(FRlmPtr N) override; virtual FRlmRect Border(ERlmDir D) override;
	virtual void SetX(int32 V) override { X = V; Content->SetX(V + (bBoth ? Reserve() : 0)); } virtual void SetY(int32 V) override { Y = V; Content->SetY(V + Offset()); } virtual void SetScroll(double V) override { FRlmArea::SetScroll(V); Content->SetY(GetY() + Offset()); } virtual void Narratables(TArray<TSharedPtr<FRlmWidget>>& Out) override { for (const TSharedPtr<FRlmWidget>& I : Items) I->Narratables(Out); }
};
struct FRlmScrollLayout : FRlmLayout // ScrollableLayout
{
	TSharedRef<FRlmScrollBox> Box; FRlmScrollLayout(TSharedRef<FRlmNode> Content, int32 MaxH) : Box(MakeShared<FRlmScrollBox>(Content, MaxH)) {} virtual void VisitWidgets(TFunctionRef<void(const TSharedRef<FRlmWidget>&)> F) override { F(Box); }
	void SetMinW(int32 V) { Box->MinW = V; Box->SetW(FMath::Max(Box->Content->GetW(), V)); } void SetMinH(int32 V) { Box->MinH = V; Box->SetH(FMath::Max(Box->Content->GetH(), V)); } void SetMaxH(int32 V) { Box->MaxH = V; Box->SetH(FMath::Min(Box->Content->GetH(), V)); Box->SetScroll(Box->Scroll); }
	virtual void Arrange() override; virtual void SetX(int32 V) override { Box->SetX(V); } virtual void SetY(int32 V) override { Box->SetY(V); } virtual int32 GetX() const override { return Box->GetX(); } virtual int32 GetY() const override { return Box->GetY(); } virtual int32 GetW() const override { return Box->GetW(); } virtual int32 GetH() const override { return Box->GetH(); }
};

// ---- selection lists ----
struct FRlmEntry : FRlmNode // AbstractSelectionList.Entry; bContainer: ContainerObjectSelectionList.Entry, else ObjectSelectionList.Entry
{
	FRlmList* List = nullptr; bool bContainer = false; int32 CX() const { return X + 2; } int32 CY() const { return Y + 2; } int32 CW() const { return W - 4; } int32 CH() const { return H - 4; } int32 CRight() const { return CX() + CW(); } int32 CBottom() const { return CY() + CH(); } int32 CXMid() const { return CX() + CW() / 2; } int32 CYMid() const { return CY() + CH() / 2; }
	virtual FString Describe() override { return TEXT("row ") + Narration(); }
	virtual void Draw(FRlmG& G, bool bHovered) {} virtual FString Narration() { return FString(); } virtual void Narrate(const FMCNarrationOutput& O); // getNarration, updateNarration
	virtual bool MouseOver(double Px, double Py) override { return Rect().Has((int32)Px, (int32)Py); } virtual bool IsFocused() const override; virtual void SetFocused(bool b) override { if (bContainer && !b) SetFocusedKid(nullptr); }
	virtual bool MouseClicked(const FRlmMouse& M, bool bDouble) override { return bContainer ? C_Clicked(M, bDouble) : M.Button == 0; } virtual bool MouseReleased(const FRlmMouse& M) override { return bContainer && C_Released(M); } virtual bool MouseDragged(const FRlmMouse& M, double DX, double DY) override { return bContainer && C_Dragged(M, DX, DY); } virtual bool MouseScrolled(double Px, double Py, double A) override { return bContainer && C_Scrolled(Px, Py, A); }
	virtual bool KeyPressed(const FRlmKey& K) override { return bContainer && C_Key(K); } virtual bool CharTyped(TCHAR C) override { return bContainer && C_Char(C); } virtual FRlmPath NextFocus(const FRlmNav& N) override; FRlmPath FocusAt(const FRlmNav& N, int32 Index); virtual FRlmRect Border(ERlmDir D) override { return bContainer ? C_Border(D) : Rect().Border(D); }
};
using FRlmEntryPtr = TSharedPtr<FRlmEntry>;
struct FRlmList : FRlmArea
{
	int32 ItemH; bool bObjects; TArray<FRlmEntryPtr> Items; FRlmEntryPtr Selected, Hovered; // bObjects: ObjectSelectionList, else ContainerObjectSelectionList
	FRlmList(bool bInObjects, int32 InW, int32 InH, int32 InY, int32 InItemH) : ItemH(InItemH), bObjects(bInObjects) { W = InW; H = InH; Y = InY; Rate = InItemH / 2; }
	virtual int32 RowW() const { return 220; } virtual int32 RowLeft() const { return GetX() + W / 2 - RowW() / 2; } int32 RowRight() const { return RowLeft() + RowW(); } virtual int32 ScrollBarX() const override { return RowRight() + 6 + 2; } virtual int32 ContentHeight() const override { int32 T = 4; for (const FRlmEntryPtr& E : Items) T += E->H; return T; }
	virtual void SetSelected(FRlmEntryPtr E); void ClearEntries() { Items.Reset(); Selected = nullptr; } void AddEntry(FRlmEntryPtr E, int32 InH = -1); void RemoveEntry(const FRlmEntryPtr& E); void Reposition(); void UpdateSize(int32 InW, const FRlmFrameLayout& F) { UpdateSize(InW, F.ContentH(), 0, F.HeaderH); } void UpdateSize(int32 InW, int32 InH, int32 InX, int32 InY); void ScrollTo(const FRlmEntry& E);
	virtual void SetScroll(double V) override { FRlmArea::SetScroll(V); Reposition(); } FRlmEntryPtr At(double Px, double Py) const; FRlmEntryPtr NextEntry(ERlmDir D, TFunctionRef<bool(FRlmEntry&)> Can, const FRlmEntryPtr& From) const; virtual void Update(int32 Mx, int32 My) override { Hovered = MouseOver(Mx, My) ? At(Mx, My) : nullptr; }
	virtual TArray<FRlmPtr> Kids() override { TArray<FRlmPtr> R; for (const FRlmEntryPtr& E : Items) R.Add(E); return R; } virtual FRlmPtr KidAt(double Px, double Py) override { return At(Px, Py); } virtual void SetFocusedKid(FRlmPtr N) override; virtual FRlmPath NextFocus(const FRlmNav& N) override;
	virtual void DrawWidget(FRlmG& G) override; virtual void DrawBackground(FRlmG& G); virtual void DrawSeparators(FRlmG& G); virtual void Narrate(const FMCNarrationOutput& O) override;
};

// ---- tabs ----
struct FRlmTab : TSharedFromThis<FRlmTab> { FMCRichText Title; virtual ~FRlmTab() {} virtual void VisitChildren(TFunctionRef<void(const TSharedRef<FRlmWidget>&)> F) = 0; virtual void DoLayout(const FRlmRect& R) = 0; virtual FString ExtraNarration() { return FString(); } };
struct FRlmGridTab : FRlmTab { TSharedRef<FRlmGrid> Layout = MakeShared<FRlmGrid>(); virtual void VisitChildren(TFunctionRef<void(const TSharedRef<FRlmWidget>&)> F) override { Layout->VisitWidgets(F); } virtual void DoLayout(const FRlmRect& R) override { Layout->Arrange(); FRlmFrame::AlignIn(*Layout, R, 0.5f, 0.16666667f); } };
struct FRlmLoadingTab : FRlmTab { TSharedRef<FRlmLinear> Layout = Rlm_Column(); FMCRichText Loading; FRlmLoadingTab(const FMCRichText& InTitle, const FMCRichText& InLoading); virtual FString ExtraNarration() override { return MCTextString(Loading); } virtual void VisitChildren(TFunctionRef<void(const TSharedRef<FRlmWidget>&)> F) override { Layout->VisitWidgets(F); } virtual void DoLayout(const FRlmRect& R) override { Layout->Arrange(); FRlmFrame::CenterIn(*Layout, R); } };
using FRlmTabPtr = TSharedPtr<FRlmTab>;
struct FRlmTabManager { TFunction<void(const TSharedRef<FRlmWidget>&)> AddWidget, RemoveWidget; TFunction<void(FRlmTabPtr)> OnSelected, OnDeselected; FRlmTabPtr Current; bool bArea = false; FRlmRect Area; void SetArea(const FRlmRect& R) { Area = R; bArea = true; if (Current) Current->DoLayout(R); } void Set(FRlmTabPtr T, bool bSound); };
struct FRlmTabButton : FRlmWidget { FRlmTabManager* M; FRlmTabPtr Tab; FRlmTabButton(FRlmTabManager* InM, FRlmTabPtr T) : M(InM), Tab(T) { Msg = T->Title; H = 24; } bool IsSelected() const { return M->Current == Tab; } virtual void DownSound() override {} virtual void DrawWidget(FRlmG& G) override; virtual void Narrate(const FMCNarrationOutput& O) override; };
struct FRlmTabBar : FRlmArea // MenuTabBar
{
	FRlmTabManager* M; TArray<TSharedPtr<FRlmTabButton>> Buttons; int32 BarX = 0, BarW = 0; FRlmTabBar(FRlmTabManager* InM, int32 InW, const TArray<FRlmTabPtr>& Tabs) : M(InM) { W = InW; H = 24; for (const FRlmTabPtr& T : Tabs) Buttons.Add(MakeShared<FRlmTabButton>(InM, T)); } void ArrangeBar(int32 InW); virtual FRlmRect Rect() const override { return { BarX, 0, BarW, 24 }; }
	virtual TArray<FRlmPtr> Kids() override { TArray<FRlmPtr> R; for (const TSharedPtr<FRlmTabButton>& B : Buttons) R.Add(B); return R; } virtual bool MouseOver(double Px, double Py) override { return Rect().Has((int32)Px, (int32)Py); } virtual void SetFocusedKid(FRlmPtr N) override; virtual FRlmPath NextFocus(const FRlmNav& N) override; virtual void DrawWidget(FRlmG& G) override; virtual bool KeyPressed(const FRlmKey& K) override; void Select(int32 i, bool bSound); int32 CurrentIndex() const; virtual void Narrate(const FMCNarrationOutput& O) override;
};

// ---- Screen ----
struct FRlmScreen : FRlmNode
{
	FMCRichText Title; TArray<FRlmPtr> Children; TArray<TSharedPtr<FRlmWidget>> Renderables; bool bInit = false; double OpenedMs = 0;
	explicit FRlmScreen(const FMCRichText& InTitle) : Title(InTitle) {}
	virtual void Init() {} virtual void Reposition() { Rebuild(); } virtual void Tick() {} virtual void Added() {} virtual void Removed() {} virtual bool CloseOnEsc() { return true; } virtual void OnClose(); virtual void SetInitialFocus(); void InitialFocus(const FRlmPtr& N); virtual FString Narration() { return MCTextString(Title); } virtual bool NarrateNavigation() { return true; }
	virtual void Render(FRlmG& G) { const TArray<TSharedPtr<FRlmWidget>> A = Renderables; for (const TSharedPtr<FRlmWidget>& R : A) R->Render(G); } virtual void Background(FRlmG& G); void DrawAll(FRlmG& G); virtual void Update(int32 Mx, int32 My) override { const TArray<FRlmPtr> A = Children; for (const FRlmPtr& C : A) C->Update(Mx, My); }
	void Open(int32 InW, int32 InH); void Resize(int32 InW, int32 InH) { W = InW; H = InH; Reposition(); } void Rebuild() { ClearWidgets(); ClearFocus(); Init(); SetInitialFocus(); } void ClearWidgets() { Renderables.Reset(); Children.Reset(); } void ClearFocus(); void ChangeFocus(const FRlmPath& P) { ClearFocus(); Rlm_ApplyFocus(P, true); }
	template <class T> TSharedRef<T> Add(TSharedRef<T> N) { Renderables.Add(N); Children.Add(N); return N; } void AddAll(FRlmNode& Layout) { Layout.VisitWidgets([this](const TSharedRef<FRlmWidget>& N) { Add(N); }); } void Remove(const FRlmPtr& N);
	virtual TArray<FRlmPtr> Kids() override { return Children; } virtual bool MouseOver(double, double) override { return true; }
	virtual bool MouseClicked(const FRlmMouse& M, bool bDouble) override { return C_Clicked(M, bDouble); } virtual bool MouseReleased(const FRlmMouse& M) override { return C_Released(M); } virtual bool MouseDragged(const FRlmMouse& M, double DX, double DY) override { return C_Dragged(M, DX, DY); } virtual bool MouseScrolled(double Px, double Py, double A) override { return C_Scrolled(Px, Py, A); }
	virtual bool KeyPressed(const FRlmKey& K) override; virtual bool CharTyped(TCHAR C) override { return C_Char(C); } virtual FRlmPath NextFocus(const FRlmNav& N) override { return C_Next(N); } virtual FRlmRect Border(ERlmDir D) override { return C_Border(D); }
	FRlmScreenPtr Self() { return StaticCastSharedRef<FRlmScreen>(AsShared()); }
	template <class T> void Ask(TFunction<T(FMCRealmsClient&, FMCRealmsFail&)> Work, TFunction<void(T&, FMCRealmsFail&)> Done) { MCRealms_Call<T>(MoveTemp(Work), [S = TWeakPtr<FRlmNode>(AsShared()), Done = MoveTemp(Done)](T& V, FMCRealmsFail& F) { const TSharedPtr<FRlmNode> Keep = S.Pin(); if (Rlm_IsCurrent(S)) Done(V, F); }); } // the answer only while this is the open screen (screenExecutor)
	void AskVoid(TFunction<void(FMCRealmsClient&, FMCRealmsFail&)> Work, TFunction<void(FMCRealmsFail&)> Done) { MCRealms_CallVoid(MoveTemp(Work), [S = TWeakPtr<FRlmNode>(AsShared()), Done = MoveTemp(Done)](FMCRealmsFail& F) { const TSharedPtr<FRlmNode> Keep = S.Pin(); if (Rlm_IsCurrent(S)) Done(F); }); } // Keep: Done may open another screen and still use this one
	static bool Rlm_IsCurrent(const TWeakPtr<FRlmNode>& S);
};
FRlmScreenPtr Rlm_Screen(); void Rlm_SetScreen(FRlmScreenPtr S); // Gui.screen, Gui.setScreen; null = the title page
void Rlm_Size(int32& W, int32& H);

struct FRlmPopup : FRlmScreen // PopupScreen
{
	struct FButton { FMCRichText Text; TFunction<void(FRlmPopup&)> Action; }; FRlmScreenPtr Behind; int32 Width = 250; FString Image; TArray<FMCRichText> Messages; TArray<FButton> Buttons; TFunction<void()> Closed; TSharedRef<FRlmLinear> Layout = Rlm_Column(12);
	FRlmPopup(FRlmScreenPtr InBehind, const FMCRichText& InTitle) : FRlmScreen(InTitle), Behind(InBehind) {} FRlmPopup& Message(const FMCRichText& T) { Messages.Add(T); return *this; } FRlmPopup& Button(const FMCRichText& T, TFunction<void(FRlmPopup&)> A) { Buttons.Add({ T, MoveTemp(A) }); return *this; }
	virtual void Added() override { if (Behind) Behind->ClearFocus(); } virtual void Init() override; virtual void Reposition() override; virtual void Update(int32 Mx, int32 My) override { if (Behind) Behind->Update(Mx, My); FRlmScreen::Update(Mx, My); } virtual void Background(FRlmG& G) override; virtual void OnClose() override { if (Closed) Closed(); Rlm_SetScreen(Behind); } virtual FString Narration() override;
};
struct FRlmConfirm : FRlmScreen // ConfirmScreen
{
	FMCRichText Message, Yes, No; TFunction<void(bool)> Callback; int32 Delay = 0; TSharedPtr<FRlmButton> YesB, NoB; TSharedRef<FRlmLinear> Layout = Rlm_Column(8);
	FRlmConfirm(TFunction<void(bool)> C, const FMCRichText& T, const FMCRichText& M, const FMCRichText& Y = Rlm_T(TEXT("gui.yes")), const FMCRichText& N = Rlm_T(TEXT("gui.no"))) : FRlmScreen(T), Message(M), Yes(Y), No(N), Callback(MoveTemp(C)) {}
	virtual void Init() override; virtual void Reposition() override { Layout->Arrange(); FRlmFrame::CenterIn(*Layout, { 0, 0, W, H }); } virtual void Extra() {} virtual void AddButtons(FRlmLinear& Row); virtual void Tick() override { if (--Delay == 0) { YesB->bActive = NoB->bActive = true; } } virtual bool CloseOnEsc() override { return false; } virtual bool KeyPressed(const FRlmKey& K) override; virtual FString Narration() override;
};
struct FRlmConfirmLink : FRlmConfirm // ConfirmLinkScreen
{
	FString Url; bool bTrusted; FRlmConfirmLink(TFunction<void(bool)> C, const FString& InUrl, bool bInTrusted); virtual void Extra() override; virtual void AddButtons(FRlmLinear& Row) override; static void Now(FRlmScreenPtr Parent, const FString& Url); // confirmLinkNow
};
void Rlm_OpenUri(const FString& Url); // Blaze3D.openUri, web addresses only
void Rlm_Copy(const FString& S);
struct FRlmAlert : FRlmScreen { FMCRichText Message, Ok; TFunction<void()> Callback; bool bEsc; FRlmLines Lines; FRlmAlert(TFunction<void()> C, const FMCRichText& T, const FMCRichText& M, const FMCRichText& InOk = Rlm_T(TEXT("gui.back")), bool bInEsc = true) : FRlmScreen(T), Message(M), Ok(InOk), Callback(MoveTemp(C)), bEsc(bInEsc) {} virtual void Init() override; virtual void Render(FRlmG& G) override; virtual bool CloseOnEsc() override { return bEsc; } virtual FString Narration() override { return MCTextString(Title) + TEXT(". ") + MCTextString(Message); } }; // AlertScreen
struct FRlmMessage : FRlmScreen { TSharedPtr<FRlmFocusText> Text; using FRlmScreen::FRlmScreen; virtual void Init() override; virtual void Reposition() override { if (Text) Text->SetPos(W / 2 - Text->GetW() / 2, H / 2 - 4); } virtual bool CloseOnEsc() override { return false; } virtual bool NarrateNavigation() override { return false; } }; // GenericMessageScreen
