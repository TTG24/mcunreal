// ChatListener (c264/net/minecraft/client/multiplayer/chat/ChatListener.java): the delayed-message queue
// behind options.chat.delay (MCOptions.cpp:197), plus the entry points MCHud.cpp's packet handlers use.
#pragma once

#include "Gui/MCHud.h"
#include "Net/MCBuffer.h" // FNbtTag rides by value in the events (show_dialog's holder, custom's payload, show_item's components)
#include "Player/MCOptions.h" // GMCOptions — the chatVisibility helpers below

// options.chatColors off: § codes in chat-bound component text are stripped while parsing (ComponentRenderUtils.java:20-22
// stripColor applied in wrapComponents; ChatFormatting.java:32,47-49). MCHud.cpp sets it around the chat packet parses.
extern bool GMCHudChatStripColors;

// computeChatAbilities (Minecraft.java:2503-2510) for the chatVisibility option alone (FULL 0, SYSTEM 1, HIDDEN 2):
// SYSTEM drops player messages (ChatRestriction.java:25-30 -> disablePlayerMessages :60-63), HIDDEN drops commands and
// system messages too (CHAT_AND_COMMANDS_DISABLED_BY_OPTIONS :16-24 -> disableCommands :65-68). Launcher/profile
// restrictions (Minecraft.java:2512-2520) have no counterpart in this port.
inline bool MCMC_CanReceivePlayerChat() { return (int32)GMCOptions.Get(TEXT("chatVisibility")) == 0; }
inline bool MCMC_CanReceiveSystemChat() { return (int32)GMCOptions.Get(TEXT("chatVisibility")) != 2; }
inline bool MCMC_CanSendChatMessages() { return (int32)GMCOptions.Get(TEXT("chatVisibility")) == 0; }
inline bool MCMC_CanSendChatCommands() { return (int32)GMCOptions.Get(TEXT("chatVisibility")) != 2; }

// One run's click/hover/insertion data, parsed from the component style keys "click_event"/"hover_event"/"insertion"
// (Style.Serializer.MAP_CODEC, Style.java:598-613, insertion at :607-609). Parallel to each FMCRichText run.
struct FMCChatRunEv
{
	FString RunText;                                       // the run text this event belongs to; re-aligns the events after wrapping (MCHC_RealEv)
	// ClickEvent.java:20 dispatch("action"); names :25-32; field codecs :66-158.
	uint8 Click = 0;                                       // 0 none; 1 run_command (:136), 2 suggest_command (:158), 3 open_url (:125), 4 open_file (:100), 5 show_dialog (:145), 6 custom (:86), 7 change_page (:66), 8 copy_to_clipboard (:75)
	FString Command;                                       // "command" String (run_command :136, suggest_command :158)
	FString Url;                                           // "url" String (open_url :125; UNTRUSTED_URI is a plain String on the wire)
	FString FilePath;                                      // "path" String (open_file :100-121)
	FNbtTag Dialog; bool bHasDialog = false;               // "dialog" Dialog.CODEC holder (:145-154): String registry name or inline Compound
	int32 Page = 0;                                        // "page" POSITIVE_INT (:66), > 0
	FString Value;                                         // "value" String (copy_to_clipboard :75-84)
	FString CustomId;                                      // "id" String (custom :86-98)
	FNbtTag Payload; bool bHasPayload = false;             // optional "payload" NBT (custom :88-98)
	// HoverEvent.java:115-158.
	uint8 Hover = 0;                                       // 0 none; 1 show_text (:135-144), 2 show_item (:126-133), 3 show_entity (:115-124)
	FMCRichText HoverText;                                 // show_text "value" Component, parsed with Style.EMPTY parent (:135-144)
	FString ItemId; int32 ItemCount = 1; FNbtTag ItemComponents; // show_item ItemStackTemplate.MAP_CODEC (ItemStackTemplate.java:21-28): "id" required, "count" optional intRange(1,99) default 1, "components" optional
	FString EntityId, EntityUuid;                          // show_entity EntityTooltipInfo (HoverEvent.java:61-68): "id" byNameCodec String required, "uuid" UUIDUtil.LENIENT_CODEC required
	FMCRichText EntityName; bool bHasEntityName = false;   // optional "name" Component (:64-66)
	FString Insertion; bool bHasInsertion = false;         // Style "insertion" String (Style.java:607-609); a shift click inserts it (ChatScreen.java:220-224)
};
extern TArray<FMCChatRunEv> GMCChatRunEvents; // events of the component being parsed: MCHudChat_ParseNbt2 fills it, FMCChat::Add consumes it (parallel to the runs it returns)

// One queued message: ChatListener.Message (:253-257) plus the GuiMessage fields ChatComponent.addMessage (:248-255) needs.
// Original = the signed content of a modified message, shown grey under the tag's tooltip line (GuiMessageTag.chatModified :36-40).
struct FMCLoggedMessage; // Net/MCReport.h
struct FMCChatQueueEntry { FMCRichText Text; TArray<uint8> Sig; uint8 Tag = 0; FString Original; TArray<FMCChatRunEv> Evs; TSharedPtr<FMCLoggedMessage> Log; FString Narration; }; // Evs: the parsed component's click/hover/insertion events, parallel to Text
void MCHudChat_Enqueue(const FMCRichText& Text, uint8 Tag, const TArray<uint8>& Sig, const FString& Original, TSharedPtr<FMCLoggedMessage> Log = nullptr, const FString& Narration = FString()); // ChatListener.handleMessage (:83-89): queue while options.chat.delay > 0, else show at once
// Log: the message for the chat log (logPlayerMessage :199-202); without it a signed message comes from GMCSignedChat.Checked and a disguised one from Text.
// Narration: Bound.decorateNarration's text (:140, :176, :181, :123); empty = the line as it is shown.
void MCHudChat_SystemFromServer(const FMCRichText& Text); // handleSystemMessage(message, remote = true) (:214-231): the chat, the log and the narrator
void MCHudChat_Tick();       // ChatListener.tick (:35-54); also setMessageDelay (Gui.java:90 on init, Options.java:410 on change)
void MCHudChat_Flush();      // flushQueue (:73-77), from ChatComponent.clearMessages (:226)
void MCHudChat_ExpandNext(); // acceptNextDelayedMessage (:65-67) on a click of the "chat.queue" line (ChatScreen.java:227-231)

// MCRichText.h:13's function with the Style event keys parsed: same runs plus GMCChatRunEvents parallel to them.
FMCRichText MCHudChat_ParseNbt2(const FNbtTag& Tag, TFunctionRef<FString(const FString& Key, const FString& Fallback)> Translate);
