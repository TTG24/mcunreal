// MCChat.cpp — P6M boot-state globals + chat ring buffer implementation.
#include "Gui/MCChat.h"

EMCBootState GMCBootState = EMCBootState::Menu; // JOB 1: default launch lands in MENU
FString GMCBootStatus;
FMCChatStore GMCChatStore;

void FMCChatStore::Add(const FMCChatLine& Line)
{
	Lines.Add(Line);
	// Vanilla keeps MAX_CHAT_HISTORY = 100 (ChatComponent.java:45). The HUD trims display to
	// the mc.chat.spam cvar (default 10); the store itself only drops the oldest past 100.
	while (Lines.Num() > 100)
		Lines.RemoveAt(0);
}

bool FMCChatStore::DeleteBySigId(int32 SigId)
{
	for (int32 i = Lines.Num() - 1; i >= 0; --i)
	{
		if (Lines[i].SigId == SigId)
		{
			Lines.RemoveAt(i);
			return true;
		}
	}
	return false;
}

void FMCChatStore::Clear()
{
	Lines.Empty();
}

bool GMCF3Open = false;

void MCChat_SplitLegacy(const FString& In, TArray<FMCLegacySegment>& Out)
{
	// Vanilla palette (ChatFormatting.java color codes): 0-9/a-f map to the 16 ARGB values;
	// 'r' resets to white. Unknown codes after § are skipped verbatim.
	static const FColor Palette[16] = {
		FColor(0x00, 0x00, 0x00), FColor(0x00, 0x00, 0xAA), FColor(0x00, 0xAA, 0x00), FColor(0x00, 0xAA, 0xAA),
		FColor(0xAA, 0x00, 0x00), FColor(0xAA, 0x00, 0xAA), FColor(0xFF, 0xAA, 0x00), FColor(0xAA, 0xAA, 0xAA),
		FColor(0x55, 0x55, 0x55), FColor(0x55, 0x55, 0xFF), FColor(0x55, 0xFF, 0x55), FColor(0x55, 0xFF, 0xFF),
		FColor(0xFF, 0x55, 0x55), FColor(0xFF, 0x55, 0xFF), FColor(0xFF, 0xFF, 0x55), FColor(0xFF, 0xFF, 0xFF),
	};
	auto HexVal = [](TCHAR C) -> int32
	{
		if (C >= TEXT('0') && C <= TEXT('9')) return C - TEXT('0');
		if (C >= TEXT('a') && C <= TEXT('f')) return C - TEXT('a') + 10;
		if (C >= TEXT('A') && C <= TEXT('F')) return C - TEXT('A') + 10;
		return -1;
	};
	FColor Cur = FColor::White;
	FString CurSeg;
	for (int32 i = 0; i < In.Len(); ++i)
	{
		const TCHAR C = In[i];
		if (C == TEXT('\xA7') && i + 1 < In.Len()) // §
		{
			// Flush the pending segment with the OLD color first: the code applies to the text
			// AFTER it (ChatFormatting.java: codes are state for subsequent chars), so flushing
			// after the Cur update painted every pre-reset segment in the new color (§cRED§r
			// rendered white). Measured GL4_chat: GOLD/BETA (trailing) colored, RED/GREEN/BLUE
			// (pre-reset) white.
			if (!CurSeg.IsEmpty()) { Out.Add({ CurSeg, Cur }); CurSeg.Empty(); }
			const TCHAR Code = In[i + 1];
			const int32 V = HexVal(Code);
			if (Code == TEXT('r') || Code == TEXT('R')) { Cur = FColor::White; }
			else if (V >= 0 && V <= 15) { Cur = Palette[V]; }
			// §l/§o/§n/§m/§k: no variant glyphs in the atlas — ignored (documented).
			i += 1;
			continue;
		}
		CurSeg.AppendChar(C);
	}
	if (!CurSeg.IsEmpty()) Out.Add({ CurSeg, Cur });
	if (Out.Num() == 0) Out.Add({ FString(), FColor::White });
}