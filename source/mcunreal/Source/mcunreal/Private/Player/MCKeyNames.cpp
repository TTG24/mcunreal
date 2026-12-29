#include "Player/MCKeyNames.h"
#include "Gui/MCTooltip.h"
#include "Player/MCOptions.h"

namespace
{
const FString Board(TEXT("key.keyboard.")), Mouse(TEXT("key.mouse.")), None(TEXT("key.keyboard.unknown"));
const TArray<TPair<FKey, FString>>& Names()
{
	static const TArray<TPair<FKey, FString>> All = []
	{
		TArray<TPair<FKey, FString>> R; auto Add = [&R](const FKey& K, const FString& N) { R.Emplace(K, Board + N); }; for (TCHAR C = 'a'; C <= 'z'; ++C) Add(FKey(*FString::Chr(FChar::ToUpper(C))), FString::Chr(C)); for (int32 I = 1; I <= 12; ++I) Add(FKey(*FString::Printf(TEXT("F%d"), I)), FString::Printf(TEXT("f%d"), I));
		const FKey Row[] = { EKeys::Zero, EKeys::One, EKeys::Two, EKeys::Three, EKeys::Four, EKeys::Five, EKeys::Six, EKeys::Seven, EKeys::Eight, EKeys::Nine }, Pad[] = { EKeys::NumPadZero, EKeys::NumPadOne, EKeys::NumPadTwo, EKeys::NumPadThree, EKeys::NumPadFour, EKeys::NumPadFive, EKeys::NumPadSix, EKeys::NumPadSeven, EKeys::NumPadEight, EKeys::NumPadNine }; for (int32 I = 0; I < 10; ++I) { Add(Row[I], LexToString(I)); Add(Pad[I], TEXT("keypad.") + LexToString(I)); }
		const TPair<FKey, const TCHAR*> Rest[] = { { EKeys::SpaceBar, TEXT("space") }, { EKeys::Enter, TEXT("enter") }, { EKeys::Escape, TEXT("escape") }, { EKeys::Tab, TEXT("tab") }, { EKeys::BackSpace, TEXT("backspace") }, { EKeys::Insert, TEXT("insert") }, { EKeys::Delete, TEXT("delete") }, { EKeys::Home, TEXT("home") }, { EKeys::End, TEXT("end") }, { EKeys::PageUp, TEXT("page.up") }, { EKeys::PageDown, TEXT("page.down") }, { EKeys::Left, TEXT("left") }, { EKeys::Right, TEXT("right") }, { EKeys::Up, TEXT("up") }, { EKeys::Down, TEXT("down") },
			{ EKeys::LeftShift, TEXT("left.shift") }, { EKeys::RightShift, TEXT("right.shift") }, { EKeys::LeftControl, TEXT("left.control") }, { EKeys::RightControl, TEXT("right.control") }, { EKeys::LeftAlt, TEXT("left.alt") }, { EKeys::RightAlt, TEXT("right.alt") }, { EKeys::LeftCommand, TEXT("left.win") }, { EKeys::RightCommand, TEXT("right.win") }, { EKeys::CapsLock, TEXT("caps.lock") }, { EKeys::NumLock, TEXT("num.lock") }, { EKeys::ScrollLock, TEXT("scroll.lock") }, { EKeys::Pause, TEXT("pause") }, { FKey(TEXT("PrintScreen")), TEXT("print.screen") },
			{ EKeys::Hyphen, TEXT("minus") }, { EKeys::Equals, TEXT("equal") }, { EKeys::LeftBracket, TEXT("left.bracket") }, { EKeys::RightBracket, TEXT("right.bracket") }, { EKeys::Backslash, TEXT("backslash") }, { EKeys::Semicolon, TEXT("semicolon") }, { EKeys::Apostrophe, TEXT("apostrophe") }, { EKeys::Tilde, TEXT("grave.accent") }, { EKeys::Comma, TEXT("comma") }, { EKeys::Period, TEXT("period") }, { EKeys::Slash, TEXT("slash") }, { EKeys::Divide, TEXT("keypad.divide") }, { EKeys::Multiply, TEXT("keypad.multiply") }, { EKeys::Subtract, TEXT("keypad.subtract") }, { EKeys::Add, TEXT("keypad.add") }, { EKeys::Decimal, TEXT("keypad.period") } }; for (const auto& K : Rest) Add(K.Key, K.Value);
		const TPair<FKey, const TCHAR*> Buttons[] = { { EKeys::LeftMouseButton, TEXT("left") }, { EKeys::RightMouseButton, TEXT("right") }, { EKeys::MiddleMouseButton, TEXT("middle") }, { EKeys::ThumbMouseButton, TEXT("4") }, { EKeys::ThumbMouseButton2, TEXT("5") } }; for (const auto& K : Buttons) R.Emplace(K.Key, Mouse + K.Value); return R;
	}(); return All;
}
}
FString MCKey_Name(const FKey& Key) { for (const auto& K : Names()) if (K.Key == Key) return K.Value; return FString(); }
FKey MCKey_Named(const FString& Name) { static const TMap<FString, FKey> By = [] { TMap<FString, FKey> R; for (const auto& K : Names()) R.Add(K.Value, K.Key); return R; }(); const FKey* K = By.Find(Name); return K ? *K : FKey(EKeys::Invalid); }
bool MCKey_Valid(const FString& Name) { int32 At = Name.StartsWith(Board, ESearchCase::CaseSensitive) ? Board.Len() : Name.StartsWith(Mouse, ESearchCase::CaseSensitive) ? Mouse.Len() : Name.Len(); if (At >= Name.Len()) return false; for (; At < Name.Len(); ++At) if (!FChar::IsAlnum(Name[At]) && Name[At] != '.') return false; return true; }
FString MCKey_Say(const FString& Name) { if (Name.StartsWith(Board) && Name.Len() == Board.Len() + 1 && FChar::IsAlnum(Name[Board.Len()])) return Name.Right(1).ToUpper(); return Name.StartsWith(Mouse) && !MCLang_Has(*Name) ? MCLang(TEXT("key.mouse"), { Name.Mid(Mouse.Len()) }) : MCLang(*Name); }
FKey MCBoundKey(const TCHAR* Action) { const FMCKeyMapping* K = GMCOptions.FindKey(Action); return K ? MCKey_Named(K->Key) : FKey(EKeys::Invalid); }
bool MCKey_Is(const FKey& Key, const TCHAR* Action) { return Key.IsValid() && Key == MCBoundKey(Action); }
