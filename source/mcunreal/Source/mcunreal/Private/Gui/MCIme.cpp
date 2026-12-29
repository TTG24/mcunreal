// MCIme.cpp, see MCIme.h. The context holds only the text being composed; a finished text goes on as typed characters.
#include "Gui/MCIme.h"
#include "Gui/MCWheel.h"
#include "Gui/MCGuiDraw.h"
#include "MCUnreal.h" // LogMCUnreal
#include "Gui/MCChat.h"
#include "Gui/MCDeathScreen.h"
#include "Gui/MCGameScreens.h"
#include "Gui/MCHud.h"
#include "Gui/MCMainMenu.h"
#include "Gui/MCScreen.h"
#include "Net/MCServerPacks.h" // MCPacks_OverlayUp
#include "Widgets/SViewport.h"
#include "Containers/Ticker.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Framework/Application/SlateApplication.h"
#include "GenericPlatform/ITextInputMethodSystem.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "InputCoreTypes.h" // FInputKeyManager
#include "Widgets/SWindow.h"
#if PLATFORM_WINDOWS
#include "Windows/WindowsHWrapper.h" // undefines CopyFile, DrawText and the like again: the files after this one share the unity file
#endif

#if PLATFORM_WINDOWS
static struct { TCHAR C = 0; uint64 Frame = 0; } GMCTyped[256]; static uint32 GMCTypedVk = 0; // the last character of each key, and the key that went down last

static void MCIme_ToScreen(TCHAR C) // KeyboardHandler.charTyped -> the open screen, for the screens that the controller feeds (the menus and the chat have the focus themselves)
{
	if (C < 32 || C == 127 || MCPacks_OverlayUp() || GMCBootState != EMCBootState::Playing || GMCChatOpen || GMCDeathOpen || !GEngine || !GEngine->GameViewport) return;
	const TSharedPtr<SViewport> V = GEngine->GameViewport->GetGameViewportWidget(); if (!V || !V->HasKeyboardFocus()) return;
	if (GMCHud.bBookOpen) GMCHud.BookChar(C); else if (GMCHud.bSignOpen) GMCHud.SignChar(C); else if (GMCGameScreens.Kind != FMCGameScreens::EKind::None) GMCGameScreens.Char(C);
	else if (GMCScr.Kind == MC_SCR_INVENTORY && GMCScr.bCreative) { if (GMCScr.Creative.CapturesInput()) GMCScr.Creative.Char(C); }
	else if (GMCScr.Kind == MC_SCR_ANVIL && GMCScr.AnvilBox.bFocused) { const FString Had = GMCScr.AnvilBox.Value; GMCScr.AnvilBox.Char(C); if (!GMCScr.AnvilBox.Value.Equals(Had, ESearchCase::CaseSensitive)) MCAnvil_NameChanged(); }
	else if (GMCScr.Kind != MC_SCR_CLOSED) GMCScr.Book.Char(C);
}

// The chat has the keyboard focus of its own widget. Should that ever be lost while this window still gets the keys, they go to the chat all the same, with a line in the log that says who had the focus.
static bool MCIme_LostChat()
{
	if (!MCChatTakesInput() || MCPacks_OverlayUp() || !FSlateApplication::IsInitialized()) return false; const TSharedPtr<SWidget> Leaf = MCMenu_KeyLeaf(); if (!Leaf || Leaf->HasKeyboardFocus()) return false;
	static double Said = -10.0; if (const double T = FPlatformTime::Seconds(); T - Said > 5.0) { Said = T; const TSharedPtr<SWidget> Has = FSlateApplication::Get().GetKeyboardFocusedWidget(); UE_LOG(LogMCUnreal, Warning, TEXT("CHAT: open without the keyboard focus (active %d, focus %s), the keys are passed on"), FSlateApplication::Get().IsActive() ? 1 : 0, Has ? *Has->GetTypeAsString() : TEXT("None")); }
	return true;
}

static TArray<double> GMCWheelXs; // the engine has no key for the wheel that is pushed to the side, so its messages are read here
static LRESULT CALLBACK MCIme_Messages(int Code, WPARAM W, LPARAM Lp)
{
	const MSG* M = reinterpret_cast<const MSG*>(Lp);
	if (Code == HC_ACTION && W == PM_REMOVE && M && M->message == WM_MOUSEHWHEEL && GEngine && GEngine->GameViewport)
	{
		const TSharedPtr<SWindow> Win = GEngine->GameViewport->GetWindow(); const TSharedPtr<FGenericWindow> Native = Win ? Win->GetNativeWindow() : nullptr;
		if (Native && M->hwnd == (HWND)Native->GetOSWindowHandle() && GMCWheelXs.Num() < 256) GMCWheelXs.Add((double)(SHORT)HIWORD(M->wParam) / (double)WHEEL_DELTA); // SDL_MouseWheelEvent.x: positive to the right, as Windows sends it
	}
	if (Code == HC_ACTION && W == PM_REMOVE && M && (M->message == WM_KEYDOWN || M->message == WM_CHAR) && MCIme_LostChat())
	{
		const TSharedPtr<SWidget> Leaf = MCMenu_KeyLeaf(); const bool bShift = (::GetKeyState(VK_SHIFT) & 0x8000) != 0, bCtrl = (::GetKeyState(VK_CONTROL) & 0x8000) != 0, bAlt = (::GetKeyState(VK_MENU) & 0x8000) != 0; const FModifierKeysState Mod(bShift, bShift, bCtrl, bCtrl, bAlt, bAlt, false, false, false);
		if (M->message == WM_CHAR) Leaf->OnKeyChar(FGeometry(), FCharacterEvent((TCHAR)M->wParam, Mod, 0, false));
		else if (const FKey K = FInputKeyManager::Get().GetKeyFromCodes((uint32)M->wParam, ::MapVirtualKeyW((UINT)M->wParam, MAPVK_VK_TO_CHAR)); K.IsValid())
		{
			Leaf->OnKeyDown(FGeometry(), FKeyEvent(K, Mod, 0, (M->lParam & (1 << 30)) != 0, 0, (uint32)M->wParam));
			if (K == EKeys::Escape || K == EKeys::Enter || K == EKeys::Tab || K == EKeys::BackSpace) const_cast<MSG*>(M)->message = WM_NULL; // done: the game below must not take it a second time. Keys with a letter go on, Windows makes the character of them
		}
	}
	if (Code == HC_ACTION && W == PM_REMOVE && M && (M->message == WM_KEYDOWN || M->message == WM_SYSKEYDOWN)) GMCTypedVk = (uint32)M->wParam & 0xFF;
	else if (Code == HC_ACTION && W == PM_REMOVE && M && M->message == WM_CHAR)
	{
		// the keys of ScreenKeys (AMCUnrealPlayerController::SetupInputComponent) are known by their plain character; the number pad is not among them
		const TCHAR C = (TCHAR)M->wParam, Plain = FChar::ToLower((TCHAR)(::MapVirtualKeyW(GMCTypedVk, MAPVK_VK_TO_CHAR) & 0xFFFF)); const bool bPad = GMCTypedVk >= VK_NUMPAD0 && GMCTypedVk <= VK_DIVIDE; int32 At = 0;
		if (!bPad && Plain && FString(TEXT("abcdefghijklmnopqrstuvwxyz0123456789 /.,-=;'\\[]")).FindChar(Plain, At))
		{
			auto& T = GMCTyped[GMCTypedVk]; if (T.C && T.Frame == GFrameCounter) MCIme_ToScreen(T.C); // two in one frame: a repeat, or an accent that found no letter
			T.C = C; T.Frame = GFrameCounter;
		}
		else MCIme_ToScreen(C);
	}
	return ::CallNextHookEx(nullptr, Code, W, Lp);
}
#endif

#if PLATFORM_WINDOWS
// mc.test.winkeys WORD: takes the keyboard focus away and gives the hook what Windows would send for the word and Enter (small letters only). Nothing goes to another program or to the real keyboard.
static FAutoConsoleCommand MCTestWinKeys(TEXT("mc.test.winkeys"), TEXT("mc.test.winkeys WORD - types into the open chat by window messages while no widget has the keyboard focus"), FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& A)
{
	if (A.Num() < 1 || !FSlateApplication::IsInitialized()) return; FSlateApplication::Get().ClearKeyboardFocus(EFocusCause::SetDirectly);
	const auto Send = [](UINT Msg, WPARAM W) { MSG M = {}; M.message = Msg; M.wParam = W; MCIme_Messages(HC_ACTION, PM_REMOVE, reinterpret_cast<LPARAM>(&M)); };
	for (const TCHAR C : A[0]) { Send(WM_KEYDOWN, (WPARAM)FChar::ToUpper(C)); Send(WM_CHAR, (WPARAM)C); } Send(WM_KEYDOWN, VK_RETURN);
}));
// mc.test.hwheel DELTA [other]: gives the hook the message Windows sends when the wheel is pushed to the side (120 = one notch to the right); "other": as if it were for another window
static FAutoConsoleCommand MCTestHWheel(TEXT("mc.test.hwheel"), TEXT("mc.test.hwheel DELTA [other] - the message of a horizontal wheel, 120 = one notch to the right"), FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& A)
{
	const TSharedPtr<SWindow> Win = A.Num() && GEngine && GEngine->GameViewport ? GEngine->GameViewport->GetWindow() : nullptr; const TSharedPtr<FGenericWindow> Native = Win ? Win->GetNativeWindow() : nullptr;
	MSG M = {}; M.hwnd = A.Num() > 1 ? (HWND)(PTRINT)1 : Native ? (HWND)Native->GetOSWindowHandle() : nullptr; M.message = WM_MOUSEHWHEEL; M.wParam = MAKEWPARAM(0, (WORD)(SHORT)(A.Num() ? FCString::Atoi(*A[0]) : 0)); MCIme_Messages(HC_ACTION, PM_REMOVE, reinterpret_cast<LPARAM>(&M));
}));
#endif

double GMCContainerWheelX = 0.0;
TArray<double> MCWheel_TakeX()
{
#if PLATFORM_WINDOWS
	return MoveTemp(GMCWheelXs);
#else
	return TArray<double>();
#endif
}

void MCIme_Listen()
{
#if PLATFORM_WINDOWS
	static bool bOnce = false; if (bOnce) return; bOnce = true; if (IsRunningCommandlet()) return;
	if (FParse::Param(FCommandLine::Get(), TEXT("mcnoinput"))) return; // mc.test.winkeys calls the function above itself
	::SetWindowsHookExW(WH_GETMESSAGE, &MCIme_Messages, nullptr, ::GetCurrentThreadId()); // only the messages of this thread; Windows removes it with the thread
#endif
}

TCHAR MCIme_TypedChar(TCHAR Base, TCHAR Shifted, bool bShift)
{
#if PLATFORM_WINDOWS
	const HKL Layout = ::GetKeyboardLayout(0); const SHORT Scan = ::VkKeyScanExW(Base, Layout); const UINT Vk = Scan & 0xFF;
	if (Scan != -1 && Vk < 256 && GMCTyped[Vk].C && GFrameCounter - GMCTyped[Vk].Frame <= 1) { const TCHAR C = GMCTyped[Vk].C; GMCTyped[Vk].C = 0; return C; } // what Windows made of it, accents included
	if (Scan != -1 && (::GetAsyncKeyState(Vk) & 0x8001))
	{
		BYTE Down[256] = {}; for (const int32 M : { VK_SHIFT, VK_CONTROL, VK_MENU }) if (::GetAsyncKeyState(M) & 0x8000) Down[M] = 0x80;
		if (::GetKeyState(VK_CAPITAL) & 1) Down[VK_CAPITAL] = 1;
		WCHAR Out[8] = {}; const int32 N = ::ToUnicodeEx(Vk, ::MapVirtualKeyExW(Vk, MAPVK_VK_TO_VSC, Layout), Down, Out, 7, 4, Layout); // 4: leave the dead key state alone
		return N == 1 ? Out[0] : 0; // 0: no text on this key with these modifiers
	}
#endif
	return bShift ? Shifted : Base;
}

namespace
{
	struct FMCImeState { FString Text; int32 Caret = 0; double SinceMs = 0; bool bComposing = false; } GMCIme;
	uint64 GMCImeFrame = 0; const FMCGuiList* GMCImeList = nullptr; double GMCImeX = 0, GMCImeY = 0; int32 GMCImeH = 10; FVector2D GMCImePos = FVector2D::ZeroVector, GMCImeSize = FVector2D(1, 20);
	bool GMCImeFlush = false; // a finished text waits for the next tick: the system must not be called back from inside its own call

	class FMCImeContext : public ITextInputMethodContext
	{
	public:
		virtual bool IsComposing() override { return GMCIme.bComposing; }
		virtual bool IsReadOnly() override { return false; }
		virtual uint32 GetTextLength() override { return GMCIme.Text.Len(); }
		virtual void GetSelectionRange(uint32& B, uint32& N, ECaretPosition& C) override { B = FMath::Clamp(GMCIme.Caret, 0, GMCIme.Text.Len()); N = 0; C = ECaretPosition::Ending; }
		virtual void SetSelectionRange(const uint32 B, const uint32 N, const ECaretPosition C) override { GMCIme.Caret = FMath::Clamp((int32)(C == ECaretPosition::Ending ? B + N : B), 0, GMCIme.Text.Len()); }
		virtual void GetTextInRange(const uint32 B, const uint32 N, FString& Out) override { Out = GMCIme.Text.Mid(B, N); }
		virtual void SetTextInRange(const uint32 B, const uint32 N, const FString& In) override
		{
			const int32 At = FMath::Min((int32)B, GMCIme.Text.Len()); GMCIme.Text = GMCIme.Text.Left(At) + In + GMCIme.Text.Mid(At + N); GMCIme.Caret = At + In.Len(); GMCIme.SinceMs = FPlatformTime::Seconds() * 1000.0;
			if (!GMCIme.bComposing) GMCImeFlush = true; // handwriting, the emoji window: finished at once
		}
		virtual int32 GetCharacterIndexFromPoint(const FVector2D&) override { return INDEX_NONE; }
		virtual bool GetTextBounds(const uint32, const uint32, FVector2D& P, FVector2D& S) override { P = GMCImePos; S = GMCImeSize; return false; } // false = not clipped
		virtual void GetScreenBounds(FVector2D& P, FVector2D& S) override { P = GMCImePos; S = GMCImeSize; }
		virtual TSharedPtr<FGenericWindow> GetWindow() override { const TSharedPtr<SWindow> W = GEngine && GEngine->GameViewport ? GEngine->GameViewport->GetWindow() : nullptr; return W ? W->GetNativeWindow() : nullptr; }
		virtual void BeginComposition() override { GMCIme.bComposing = true; GMCIme.SinceMs = FPlatformTime::Seconds() * 1000.0; }
		virtual void UpdateCompositionRange(const int32, const uint32) override {}
		virtual void EndComposition() override { GMCIme.bComposing = false; GMCImeFlush = true; }
	};
	TSharedPtr<FMCImeContext> GMCImeCtx; TSharedPtr<ITextInputMethodChangeNotifier> GMCImeNote; bool GMCImeOn = false;

	bool MCIme_Tick(float)
	{
		if (!FSlateApplication::IsInitialized()) return true; ITextInputMethodSystem* Sys = FSlateApplication::Get().GetTextInputMethodSystem(); if (!Sys || !GMCImeCtx) return true;
		const bool bWant = GMCImeFrame + 2 >= GFrameCounter && FSlateApplication::Get().IsActive();
		if (GMCImeFlush)
		{
			GMCImeFlush = false; const FString T = GMCIme.Text; GMCIme = FMCImeState(); if (GMCImeNote && T.Len()) { GMCImeNote->NotifyTextChanged(0, T.Len(), 0); GMCImeNote->NotifySelectionChanged(); }
			if (bWant && !MCPacks_OverlayUp()) for (const TCHAR C : T) // KeyboardHandler.textInput -> charTyped: a text that is finished while the packs reload is lost, as in Java
				 FSlateApplication::Get().ProcessKeyCharEvent(FCharacterEvent(C, FModifierKeysState(), 0, false));
		}
		if (bWant == GMCImeOn) return true; GMCImeOn = bWant;
		if (bWant) { if (!GMCImeNote) GMCImeNote = Sys->RegisterContext(GMCImeCtx.ToSharedRef()); Sys->ActivateContext(GMCImeCtx.ToSharedRef()); }
		else { if (GMCImeNote && GMCIme.bComposing) GMCImeNote->CancelComposition(); Sys->DeactivateContext(GMCImeCtx.ToSharedRef()); GMCIme = FMCImeState(); GMCImeFlush = false; }
		return true;
	}
}

bool MCIme_At(const FMCGuiList& L, double CursorX, double TextY, int32 Height)
{
	static const bool bOff = FParse::Param(FCommandLine::Get(), TEXT("mcnoinput")); if (bOff) return false; // test runs never touch the user's keyboard
	if (!GMCImeCtx) { GMCImeCtx = MakeShared<FMCImeContext>(); FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateStatic(&MCIme_Tick)); FCoreDelegates::OnEnginePreExit.AddLambda([] { if (GMCImeNote && FSlateApplication::IsInitialized()) if (ITextInputMethodSystem* Sys = FSlateApplication::Get().GetTextInputMethodSystem()) { if (GMCImeOn) Sys->DeactivateContext(GMCImeCtx.ToSharedRef()); Sys->UnregisterContext(GMCImeCtx.ToSharedRef()); } GMCImeNote.Reset(); GMCImeCtx.Reset(); }); }
	GMCImeFrame = GFrameCounter; GMCImeList = &L; GMCImeX = L.OX + CursorX * L.Scale; GMCImeY = L.OY + TextY * (L.ScaleY != 0 ? L.ScaleY : L.Scale); GMCImeH = Height; return !GMCIme.Text.IsEmpty();
}

void MCIme_Overlay(FMCGuiList& Out, const FMCGuiList& For, int32 GuiW, int32 GuiH, double WindowPerGui)
{
	(void)For; if (!GMCImeList || GMCImeFrame != GFrameCounter) return; GMCImeList = nullptr; // the list painted right after the box was drawn
	FMCTextRun R; R.Text = GMCIme.Text; R.bUnderlined = true; R.bHasColor = true; R.Color = -16777216; FMCRichText T; T.Add(R); const int32 TW = R.Text.IsEmpty() ? 1 : MCGui_Width(T);
	int32 Left = (int32)GMCImeX; if (Left + TW > GuiW) Left = GuiW - TW; // IMEPreeditOverlay.extractRenderState
	int32 Bottom = (int32)GMCImeY + GMCImeH + 4 + 9; if (Bottom > GuiH) Bottom = (int32)GMCImeY - 4 - 9; int32 Top = Bottom - 9;
	const bool bText = !R.Text.IsEmpty(); if (!bText) { Top = (int32)GMCImeY; Bottom = Top + GMCImeH; }
	if (const TSharedPtr<SWindow> W = GEngine && GEngine->GameViewport ? GEngine->GameViewport->GetWindow() : nullptr) // setTextInputArea: where the system opens its list
	{
		const FVector2D P = FVector2D(W->GetClientRectInScreen().GetTopLeft()) + FVector2D(Left, Top) * WindowPerGui, S = FVector2D(TW, Bottom - Top) * WindowPerGui;
		if (!P.Equals(GMCImePos, 0.5) || !S.Equals(GMCImeSize, 0.5)) { GMCImePos = P; GMCImeSize = S; if (GMCImeNote) GMCImeNote->NotifyLayoutChanged(ITextInputMethodChangeNotifier::ELayoutChangeType::Changed); }
	}
	if (!bText) return;
	Out.Sprite(TEXT("widget/preedit"), Left - 5, Top - 5, TW + 10, Bottom - Top + 10); Out.String(T, Left, Top, -16777216, false);
	if ((int64)(FPlatformTime::Seconds() * 1000.0 - GMCIme.SinceMs) / 300 % 2 == 0) // TextCursorUtils.isCursorVisible
	{
		const FMCRichText B = MCPlainText(GMCIme.Text.Left(GMCIme.Caret)); const int32 CX = Left + MCGui_Width(B); Out.Fill(CX, Top - 1, CX + 1, Top + 10, -16777216);
	}
}
