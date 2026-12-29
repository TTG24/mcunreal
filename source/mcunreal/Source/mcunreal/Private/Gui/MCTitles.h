// MCTitles.h — Q09: titles, subtitles, action bar (overlay message) and selected item name.
// Port of c264/net/minecraft/client/gui/Hud.java title state and methods; packet mapping from
// c264/net/minecraft/client/multiplayer/ClientPacketListener.java:1795-1835 and the packet records
// in m264/net/minecraft/network/protocol/game/. Empty FMCRichText plays the role of Java's null Component.
#pragma once

#include "CoreMinimal.h"
#include "Gui/MCGuiOps.h"

struct FMCTitles
{
	// Hud.java:152-154 action bar / overlay message state
	FMCRichText OverlayMessage;             // :152 @Nullable Component overlayMessageString
	int32 OverlayMessageTime = 0;           // :153
	bool bAnimateOverlayColor = false;      // :154 animateOverlayMessageColor
	// Hud.java:156-157 selected item name state
	int32 ToolHighlightTimer = 0;           // :156
	FMCRichText LastItemName;               // :157 ItemStack lastToolHighlight (hover name + rarity style, empty = ItemStack.EMPTY)
	// Hud.java:163-168 title state
	int32 TitleTime = 0;                    // :163
	FMCRichText Title;                      // :164 @Nullable Component title
	FMCRichText Subtitle;                   // :165 @Nullable Component subtitle
	int32 FadeInTime = 10;                  // :166 titleFadeInTime, resetTitleTimes (:215)
	int32 StayTime = 70;                    // :167 titleStayTime, resetTitleTimes (:216)
	int32 FadeOutTime = 20;                 // :168 titleFadeOutTime, resetTitleTimes (:217)
	// Options behind textWithBackdrop (GuiGraphicsExtractor.java:330) and the item-name timer (Hud.java:1140);
	// synced from GMCOptions every Tick() (MCTitles.cpp), so they are the live options, not frozen defaults;
	// the initialisers are the vanilla defaults so Draw before the first Tick matches a vanilla options file:
	// backgroundForChatOnly=true (Options.java:592), textBackgroundOpacity=0.5 (Options.java:316),
	// notificationDisplayTime=1.0 (Options.java:419).
	bool bBackgroundForChatOnly = true;
	float TextBackgroundOpacity = 0.5F;
	float NotificationDisplayTime = 1.0F;

	void SetTitle(const FMCRichText& T); // Hud.setTitle (:1214-1217), ClientPacketListener.setTitleText (:1822-1825)
	void SetSubtitle(const FMCRichText& S); // Hud.setSubtitle (:1210-1212), ClientPacketListener.setSubtitleText (:1827-1830)
	void SetTimes(int32 In, int32 Stay, int32 Out); // Hud.setTimes (:1192-1208), ClientPacketListener.setTitlesAnimation (:1832-1835)
	void Clear(bool bResetTimes); // ClientPacketListener.handleTitlesClear (:1795-1801): clearTitles + optional resetTitleTimes
	void ResetTitleTimes(); // Hud.resetTitleTimes (:214-218)
	void SetActionBar(const FMCRichText& M, bool bAnimate); // Hud.setOverlayMessage (:1186-1190); action bar packet passes animate=false (ClientPacketListener:1817-1820)
	void ShowItemName(const FMCRichText& Name); // Hud.tick item-switch branch (:1133-1146): called when the selected item changes
	void Tick(); // Hud.tick (:1113-1124, :1141-1143): the title/overlay/item-name timer decrements
	void Draw(FMCGuiList& L, int32 GuiW, int32 GuiH, float Partial, bool bCanHurtPlayer) const; // extractSelectedItemName (:608-631), extractOverlayMessage (:336-364), extractTitle (:366-405), in Hud.extractRenderState order (:238, :247, :248)
};

// Options.getBackgroundColor(defaultOpacity) (Options.java:1535-1541) as a live GMCOptions read: backgroundForChatOnly
// keeps the passed default opacity, else textBackgroundOpacity; black ARGB, as8BitChannel = Mth.floor(v*255) (ARGB.java:341-343).
// Shared by MCTitles.cpp (textWithBackdrop, default 0.0F per GE:330) and MCScoreboard.cpp (0.3F/0.4F per Hud.java:692-693).
int32 MCTextBackgroundArgb(float DefaultOpacity);