// MCTabList.h — Q12: player list (Tab key).
// Store: m264 ClientboundPlayerInfoUpdatePacket / ClientboundPlayerInfoRemovePacket / ClientboundTabListPacket +
// c264 client/multiplayer/PlayerInfo.java and ClientPacketListener.java (packet application).
// Drawing: c264 client/gui/components/PlayerTabOverlay.java extractRenderState + PlayerFaceExtractor.java.
#pragma once

#include "CoreMinimal.h"
#include "Net/MCSignedChat.h"
#include "Templates/Function.h"
#include "Gui/MCGuiOps.h"
#include "Gui/MCScoreboard.h"
#include "Gui/MCTabScore.h"
#include "Net/MCBuffer.h"

int32 MCJava_Compare(const FString& A, const FString& B);           // String.compareTo
int32 MCJava_CompareIgnoreCase(const FString& A, const FString& B); // String.compareToIgnoreCase = String.CASE_INSENSITIVE_ORDER

struct FMCTabList
{
	// ClientboundPlayerInfoUpdatePacket.Entry (Entry record :164-174) merged with client PlayerInfo (PlayerInfo.java:16-24).
	struct FEntry
	{
		FGuid Id;                 // Entry.profileId (:165) = packet readUUID (:62)
		FString Name;             // GameProfile.name, ADD_PLAYER PLAYER_NAME (:116-118)
		FString SkinTexture;      // GameProfile property "textures" value, base64 undecoded (card; GAME_PROFILE_PROPERTIES :117)
		int32 GameMode = 0;       // Entry.gameMode (:169), GameType id: SURVIVAL=0..SPECTATOR=3 (GameType.java:18-21)
		int32 Latency = 0;        // Entry.latency (:168), ping in ms
		int32 ListOrder = 0;      // Entry.listOrder (:172), PLAYER_COMPARATOR sort key (PlayerTabOverlay.java:55)
		bool bListed = false;     // Entry.listed (:167) -> listedPlayers set (ClientPacketListener.java:1900-1905)
		bool bShowHat = true;     // PlayerInfo.showHat defaults true (PlayerInfo.java:21)
		FMCRichText Display;      // Entry.displayName (:170), nullable Component
		FMCChatKey Chat; FString SkinSignature; // PlayerInfo.chatSession; the signature of the textures property
		bool bHasDisplay = false; // displayName != null (PlayerInfo.java:99-101)
	};

	TMap<FGuid, FEntry> Seen;      // ClientPacketListener.seenPlayers: every player whose entity was in view during this connection (:540-543)
	const FEntry* Known(const FGuid& Id) const { const FEntry* E = Find(Id); return E ? E : Seen.Find(Id); } // for a player that stands there: his name and skin stay when he is taken out of the list, as plugins do with their figures right after placing them
	TMap<FString, FGuid> Discovered; // PlayerSocialManager.discoveredNamesToUUID (:34, :130-132): every name of a player list since the game started
	void SeeEntity(const FGuid& Id) { if (const FEntry* E = Find(Id)) Seen.Add(Id, *E); } // handleAddEntity (ClientPacketListener.java:538-544): a player entity was added
	TArray<FEntry> Entries;        // ClientPacketListener.playerInfoMap (:1855, :1867, :1873); insertion order kept like the Java map
	FMCRichText Header;            // PlayerTabOverlay.header (:63), setHeader (:342-344)
	FMCRichText Footer;            // PlayerTabOverlay.footer (:62), setFooter (:338-340)
	bool bHasHeader = false;       // header != null; empty-string components become null (ClientPacketListener.java:1839)
	bool bHasFooter = false;       // ClientPacketListener.java:1840

	// ClientboundPlayerInfoUpdatePacket ctor (:78-81): readEnumSet(8 actions = 1 bitset byte) + list of entries.
	void ReadUpdate(FMCReader& R, TFunctionRef<FMCRichText(const FNbtTag&)> Text);
	// ClientboundPlayerInfoRemovePacket (:13-15): list of UUIDs.
	void ReadRemove(FMCReader& R);
	// ClientboundTabListPacket (:11-17): header and footer Component NBT tags.
	void ReadHeaderFooter(FMCReader& R, TFunctionRef<FMCRichText(const FNbtTag&)> Text);
	mutable TMap<FGuid, FMCTabHealth> HealthStates; // PlayerTabOverlay.healthStates (:65), keyed by profile UUID; mutable: Draw is const
	bool bVisible = false;       // PlayerTabOverlay.visible (:64), defaults false; set only through SetVisible
	void Reset(); // PlayerTabOverlay.reset (:346-349) + the store this struct owns
	const FEntry* Find(const FGuid& Id) const;
	// PlayerTabOverlay.setVisible (:82-91): at every change clear healthStates (:84); when the list shows, narrate
	// multiplayer.player.list.narration (:88) with getPlayerInfos (:93-95) joined by ", " through getNameForDisplay (:72-80).
	void SetVisible(bool bNow, TFunctionRef<FString(const FString&)> TeamName, TFunctionRef<FMCRichText(const FEntry&)> Decorate);
	// PlayerTabOverlay.extractRenderState/extractContents (:98-249). bShowHeads = connection.onlineMode() (:160).
	// Board = the scoreboard; ListObjectiveName = getDisplayObjective(DisplaySlot.LIST)'s name (:99-100), null = no LIST objective.
	// GuiTicks = hud.getGuiTicks() (Hud.java:1233-1235).
	// TeamName = PlayerTeam.formatNameForTeam's team name (PLAYER_COMPARATOR :57); Decorate = getNameForDisplay/decorateName (:72-80), applies spectator italic.
	void Draw(FMCGuiList& L, int32 GuiW, int32 GuiH, bool bShowHeads, const FMCScoreboard& Board, const FString* ListObjectiveName, int32 GuiTicks, TFunctionRef<FString(const FString& Name)> TeamName, TFunctionRef<FMCRichText(const FEntry&)> Decorate) const;
};