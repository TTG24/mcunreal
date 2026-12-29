// Opens and closes the chat, and says whether it takes what is typed.
#pragma once

#include "CoreMinimal.h"

enum class EMCBootState : uint8
{
	Menu,
	ServerStarting,
	Joining,
	Playing,
};

// Current boot state (global; written by MCUnrealPlayerController + menu widget).
extern EMCBootState GMCBootState;
// Transient status line shown under the menu buttons ("Starting bundled server...",
// "Resolving hostname...", "Done (12.341s)! For help, type \"help\""). Empty = hidden.
extern FString GMCBootStatus;

// One rendered chat line. Text carries vanilla legacy § color codes (§0..§f, §l, §r...)
// produced by the component extractor in MCConnection.cpp — the HUD draws them directly.
struct FMCChatLine
{
	FString Text;            // §-coded, newlines already split into separate store entries
	int64 GlobalIndex = -1;  // 0x41 globalIndex; -1 for system/disguised chat (never deletable)
	int32 SigId = -1;
	double ReceivedAtMs = 0.0;
};

struct FMCChatStore
{
	TArray<FMCChatLine> Lines;

	void Add(const FMCChatLine& Line);
	// DELETE_CHAT (0x20): MessageSignature.Packed VarInt id; wire value 1 -> id -1 -> full 256B
	// signature follows and is skipped; the deletion then targets id -1 (no-op). Wire value N+1
	// -> id N. Returns true if a line with that signature id was removed.
	bool DeleteBySigId(int32 SigId);
	void Clear();
};

extern FMCChatStore GMCChatStore;

// F3 debug overlay toggle (PC binds F3; MCHudWidget draws the left column while Playing).
extern bool GMCF3Open;

struct FMCLegacySegment
{
	FString Text;
	FColor Color = FColor::White;
};
void MCChat_SplitLegacy(const FString& In, TArray<FMCLegacySegment>& Out);