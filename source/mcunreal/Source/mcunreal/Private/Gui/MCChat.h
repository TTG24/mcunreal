// MCChat.h — P6M (TASK-P6M): boot-state machine + chat ring buffer.
//
// Boot flow (JOB 1): default launch lands in Menu (no connection). cvar mc.net.autojoin 1
// restores the pre-P6 behavior (BeginPlay immediately connects, boot state skips to Playing
// on join). States:
//   Menu          -> main menu (or server list / direct-connect screen), no socket
//   ServerStarting-> bundled Paper server process spawning, waiting for "Done" in stdout
//   Joining       -> TCP connect + handshake/login/config in flight
//   Playing       -> JoinGame received, world running
//
// Chat store (JOB 4): fed by UMCConnection::HandlePlayCb cases
//   0x7D SYSTEM_CHAT   (GameProtocols.java:266 -> 266-141)
//   0x22 DISGUISED_CHAT (:175)
//   0x41 PLAYER_CHAT   (:208)
//   0x20 DELETE_CHAT   (:173) — removes the signed message by signature id
// Read every frame by UMCHudWidget's bottom-left chat area (ChatComponent.java layout).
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
	int32 SigId = -1;        // 0x41 MessageSignature id (wire value - 1, MessageSignature.java:84-86); -1 = unsigned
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

// Split a legacy §-coded string into colored segments (§0-§f, §r reset; §l/§o/§m/... ignored —
// the font atlas carries no variant fonts, documented TASK-P6M approximation). Shared by the
// server-list MOTD render and the HUD chat lines.
struct FMCLegacySegment
{
	FString Text;
	FColor Color = FColor::White;
};
void MCChat_SplitLegacy(const FString& In, TArray<FMCLegacySegment>& Out);