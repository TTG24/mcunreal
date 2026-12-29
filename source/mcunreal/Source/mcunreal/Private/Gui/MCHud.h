// The whole in-game HUD: net.minecraft.client.gui.Hud, ChatComponent, ChatListener, the player values they read and the packets that fill them.
#pragma once

#include "CoreMinimal.h"
#include "InputCoreTypes.h"
#include "Templates/Function.h"
#include "Gui/MCAdvancementScreen.h"
#include "Gui/MCAdvancements.h"
#include "Gui/MCBookScreen.h"
#include "Gui/MCBossBars.h"
#include "Gui/MCCommandSuggest.h"
#include "Gui/MCContextBar.h"
#include "Gui/MCEditBox.h"
#include "Gui/MCGameScreens.h"
#include "Gui/MCMultiLineBox.h"
#include "Gui/MCItemDecor.h"
#include "Gui/MCScoreboard.h"
#include "Gui/MCSignScreen.h"
#include "Gui/MCTabList.h"
#include "Gui/MCTitles.h"
#include "Gui/MCToasts.h"
#include "Gui/MCSubtitles.h"
#include "World/MCWorldBorder.h"

class UMCConnection;
class UMCWorldManager;
struct FMCEntityRecord;

// ChatComponent + ChatScreen.
struct FMCChat
{
	enum ETag : uint8 { None, System, NotSecure, Modified, Error }; // GuiMessageTag
	struct FMsg { FMCRichText Text; TArray<uint8> Sig; int32 Added = 0; uint8 Tag = None; };
	struct FRow { FMCRichText Text; int32 Added = 0; uint8 Tag = None; };
	TArray<FMsg> Messages; TArray<FRow> Rows; // newest first, 100 each
	TArray<FString> Recent; int32 HistoryPos = 0; FString HistoryBuffer, Draft; int32 LastH = 240; bool bDraft = false, bDraftIsCommand = false; // bDraftIsCommand: ChatComponent.java:426-428 saveAsDraft, isCommand = text.startsWith("/")
	int32 Scroll = 0; bool bNewSinceScroll = false; TArray<TPair<TArray<uint8>, int32>> Deletes;
	FMCEditBox Box; FMCCommandSuggest Suggest; bool bSuggest = false; int32 AskId = 0; UMCConnection* Conn = nullptr;
	FString SuggestOriginal; // CommandSuggestions.java:469 originalContents: the input value from when the list was made
	bool bParseIsCommand = false, bParseIsMessage = false; // CommandSuggestions.currentParseIsCommand/IsMessage (:80-81), kept by UpdateParseFlags

	void Add(const FMCRichText& Text, uint8 Tag, const TArray<uint8>& Sig = TArray<uint8>());
	void Delete(const TArray<uint8>& Sig);
	void Tick();
	void Reset();
	void ScrollBy(int32 Lines);
	void Draw(FMCGuiList& L, int32 GuiW, int32 GuiH, bool bForeground) const;

	void Open(const FString& Initial); // ChatScreen
	void Close(bool bKeepDraft);
	bool Key(const FKey& K, bool bShift, bool bCtrl, FString& OutSubmit); // true with OutSubmit filled: Enter was pressed
	void Char(TCHAR C);
	void Suggestions(FMCReader& R);         // the server's answer
	void DrawScreen(FMCGuiList& L, int32 GuiW, int32 GuiH, double NowMs);
	int32 SuggestX() const; void Wheel(double ScaledY, bool bShift); void Click(bool bShift); // Q500: MouseHandler.java:168-169 passes the sensitivity-scaled yoffset, ChatScreen.java:180 clamps it
	static FString Normalize(const FString& S);
private:
	void AddRows(const FMsg& M); void Rebuild(); void Edited(); void History(int32 Dir); void SetValue(const FString& V); void ShowSuggestions(bool bImmediateNarration); void Ghost(); bool DeleteNow(const TArray<uint8>& Sig, int32& OutAfter);
	void UpdateParseFlags(); bool HasAllowedInput() const; // CommandSuggestions.updateCommandInfo :223-261 flags / hasAllowedInput :449-451
};

struct FMCHud
{
	FMCBossBars Boss; FMCTitles Titles; FMCScoreboard Score; FMCTabList Tab; FMCWorldBorder Border; FMCWaypoints Ways; FMCItemCooldowns Cooldowns; FMCToasts Toasts; FMCChat Chat; FMCSubtitles Subs; mutable int32 LastBubble = 0;
	FMCAdvancements Advancements; FMCAdvancementScreen AdvScreen;              // ClientAdvancements + AdvancementsScreen (Q62); AdvScreen.Selected is both selectedTab fields (ClientAdvancements.java:31, AdvancementsScreen.java:50)
	TFunction<void(const FString& Tab, bool bClosed)> SendSeen;                // ServerboundSeenAdvancementsPacket: openedTab(holder) / closedScreen (ClientAdvancements.java:91-103, AdvancementsScreen.java:93-100)
	FMCBookScreen Book; FMCSignScreen Sign; bool bBookOpen = false, bSignOpen = false, bAdvOpen = false; // BookViewScreen/BookEditScreen/BookSignScreen + SignEditScreen; setScreen is exclusive
	TArray<FString> BookPages; int32 BookHand = 0; FMCMultiLineBox BookPageBox; FMCEditBox BookTitleBox; // BES pages (:46), InteractionHand, page box MultiLineEditBox (BES:75-86), title box (BSS:48-55)
	int32 LecternContainerId = -1; TFunction<void(int32)> SendLecternButton; // Q135: lectern container id (LS:88-90 handleInventoryButtonClick) + ServerboundContainerButtonClickPacket hook (LM.java:19-20 button ids)
	int32 SignX = 0, SignY = 0, SignZ = 0;                 // sign position echoed back on close (AbstractSignEditScreen.java:159)
	TFunction<void(int32, const TArray<FString>&, bool, const FString&)> SendEditBook; // ServerboundEditBookPacket: slot, pages, optional title (ServerboundEditBookPacket.java:11-20)
	TFunction<void(int32, int32, int32, bool)> SendSignUpdate;                   // ServerboundSignUpdatePacket: pos, messages, slot (ServerboundSignUpdatePacket.java:12-22)
	int32 Pop[46] = {};                                 // ItemStack.popTime by inventory slot
	bool bHidden = false, bTab = false, bHardcore = false, bOnline = false, bReducedDebug = false; // F1, Tab held, login packet
	// The local player's values that only the HUD and the camera read.
	bool bPaused = false; // the own world stands still: the HUD ticks on, the player does not
	int32 DamageCooldown = 0, HurtTime = 0, HurtDuration = 0; float HurtDir = 0; bool bHealthKnown = false;
	float MaxHealth = 20, Absorption = 0, MaxAbsorption = 0; int32 Armor = 0, Air = 300, Frozen = 0;
	bool bSleeping = false; int32 SleepTimer = 0; int32 XpStart = MIN_int32, BubblePopped = 0;
	float Portal = 0, PortalO = 0, Nausea = 0, NauseaO = 0, Vignette = 1, Scope = 0.5f; bool bInPortal = false;
	int32 Vehicle = -1; int32 TargetEid = -1; double MouseX = -1, MouseY = -1; bool bLivingTarget = false;
	int32 MainArm = 1; // getMainArm (Hud.java:558): 0 LEFT, 1 RIGHT, default RIGHT (Avatar.java:14,48); set by SelfData from metadata key 15
	TMap<int32, TArray<int32>> Passengers; TMap<int32, float> MaxHealthOf; TMap<int32, int32> Leash;

	bool Packet(UMCConnection& C, uint8 Id, FMCReader& R);                // true when the packet belongs to the HUD and was read
	bool OpenAdvancements();                                              // opens the AdvancementsScreen: rebuild tabs from Advancements (AdvancementsScreen.java:63-79, 242-290)
	void SelectTab(int32 Id);                                              // select tab index and tell the server (AdvancementsScreen.java:118-122)
	void OpenBookView(int32 Hand);                                          // ClientPacketListener.handleOpenBook (:2029-2036): held book -> BookViewScreen
	void OpenLecternBook(int32 ContainerId);                                // Q135: LecternScreen (menu type 18): full-screen book view over the container's slot 0 (LS:30-42)
	void OpenBookEdit(int32 Hand);                                          // LocalPlayer.openItemGui (:661-666): writable book -> BookEditScreen
	void OpenSignEditor(UMCConnection& C, int32 X, int32 Y, int32 Z, int32 SlotId); // ClientPacketListener.handleOpenSignEditor (:1378-1386) -> openTextEdit (LocalPlayer.java:625-631)
	void CloseBook() { bBookOpen = false; }                                 // setScreen(null); neither book screen sends a packet on close
	void CloseSign() { bSignOpen = false; if (SendSignUpdate) SendSignUpdate(SignX, SignY, SignZ, Sign.bFront); } // AbstractSignEditScreen.removed (:155-163) always sends
	void BookClick(int32 GuiW, int32 GuiH, double X, double Y, bool bShift); // widget mouseClicked order: the focused box first, then FMCBookScreen::Hit
	void BookKey(int32 Vk, bool bShift, bool bCtrl);                        // BookEditScreen.keyPressed (:194-206) / BookSignScreen (:78-87) / BookViewScreen (:155-172)
	void BookChar(TCHAR C);                                                 // charTyped into the focused page or title box
	void SignClick(int32 GuiW, int32 GuiH, double X, double Y);             // the Done button rect (AbstractSignEditScreen.java:84); close sends the update (:155-163)
	void SignKey(int32 Vk, bool bShift, bool bCtrl); // AS.keyPressed (:120-134) + EditBox.keyPressed, Windows VK
	void SignChar(TCHAR C);                                                 // EB.charTyped via FMCSignScreen::Char
	void SelfData(const FMCEntityRecord& E);            // SET_ENTITY_DATA of the local player
	void SetHealth(float New);                          // LocalPlayer.hurtTo
	void Hurt() { DamageCooldown = 20; if (HurtTime < 9) HurtTime = HurtDuration = 10; } // LivingEntity.handleDamageEvent, LocalPlayer.hurtTo, animateHurt: up to three packets tell of one hit. Java reads them in one go; one that comes a tick later must not start the tilt again
	void SetSlot(int32 Slot, int32 OldCount, int32 NewCount); // ClientPacketListener.handleContainerSetSlot: the pop
	void SetXp(float OldProgress, float NewProgress);
	void EntityRemoved(int32 Eid) { Passengers.Remove(Eid); MaxHealthOf.Remove(Eid); Leash.Remove(Eid); if (Vehicle == Eid) Vehicle = -1; }
	bool bKeepChat = false;                             // set by the start of a reconfiguration, cleared by "reset chat": the next login keeps the chat
	void Reset(bool bNewLevelOnly);                     // login, or respawn into another dimension
	void Tick(UMCConnection& C, UMCWorldManager* WM);   // 20 Hz
	void Draw(FMCGuiList& L, int32 W, int32 H, UMCConnection& C, float Partial, float DeltaTicks);
	bool ScreenOpen() const;
	FMCRichText ItemName(int32 Slot) const;             // hover name with its rarity colour
private:
	void Crosshair(FMCGuiList& L, int32 W, int32 H) const;
	void Hotbar(FMCGuiList& L, int32 W, int32 H, float Partial) const;
	void Player(FMCGuiList& L, int32 W, int32 H, int32 VehicleHearts) const; // extractPlayerHealth
	bool PlayerChat(UMCConnection& C, FMCReader& R);
	void RebuildAdvTabs();                                                 // AdvancementsScreen.onAdvancementsUpdated (AdvancementsScreen.java:242-290)
	FMCAdvNode MakeAdvNode(const FMCAdvancements::FEntry& E);              // AdvancementWidget.createWidget (AdvancementWidget.java:56-82)
	void SyncBookPage();                                                   // BES:86 valueListener pages.set(currentPage, value)
	void SyncLectern();                                                     // Q135: LecternScreen listeners (LS:97-104): slot 0 -> bookChanged, data 0 -> setPage, mirrored from GMCScr each frame
	void BookPageBack(); void BookPageForward(); void BookSaveChanges(); void BookFinalize(); // BES:131-152, 172-177; BSS:68-71
	void BookBoxKey(FMCEditBox& Box, int32 Vk, bool bShift, bool bCtrl);   // EditBox.keyPressed with the clipboard, as FMCChat::Key (MCHudChat.cpp:217-219)
	void BookBoxKey(FMCMultiLineBox& Box, int32 Vk, bool bShift, bool bCtrl); // MultilineTextField.keyPressed with the same clipboard handshake; the page box only (BES:204)
	int32 LastItemId = -1; FString LastItemHover; bool bNauseaOn = false;
};
extern FMCHud GMCHud;
extern float GMCTickPartial; // how far the picture is between the last game tick and the next one, 0 to 1 (DeltaTracker); stands still while the game is paused
extern float GMCHudViewX, GMCHudViewY; // camera pitch and yaw of this frame (cameraState.xRot, yRot)
extern bool GMCDebug3DCrosshair; // DebugScreenEntries.THREE_DIMENSIONAL_CROSSHAIR "3d_crosshair" (DebugScreenEntries.java:46); vanilla toggles it from DebugOptionsScreen (F6, not ported), so the GMCRenderHitboxes-style bool stands in

// Q362: CommandHistory (CL/CommandHistory.java) — command_history.txt in the game directory, max 50 persisted
// lines, saved after every add. P's game directory is the Saved folder (our options.txt lives there too).
#include "Misc/FileHelper.h" // FFileHelper::LoadFileToString / SaveStringArrayToFile
#include "Misc/Paths.h" // FPaths::ProjectSavedDir
struct FMCCmdHistory
{
	TArray<FString> Lines; bool bLoaded = false;
	FString Path() const { return FPaths::ProjectSavedDir() / TEXT("command_history.txt"); } // gameFolder.resolve("command_history.txt") (:17, :22)
	void EnsureLoaded() { // constructor reads the file once (:23-29); a read failure leaves the history empty (:26-28)
		if (bLoaded) return;
		bLoaded = true;
		FString Text;
		if (FFileHelper::LoadFileToString(Text, *Path())) Text.ParseIntoArray(Lines, TEXT("\n"), false); // reader.lines().toList() (:25)
	}
	void Add(const FString& Cmd) { // addCommand (:32-41)
		EnsureLoaded();
		if (Lines.Num() > 0 && Lines.Last() == Cmd) return; // !command.equals(lastCommands.peekLast()) (:33); empty deque -> peekLast null -> add
		if (Lines.Num() >= 50) Lines.RemoveAt(0); // MAX_PERSISTED_COMMAND_HISTORY = 50 (:16); removeFirst (:34-35)
		Lines.Add(Cmd); // addLast (:38)
		Save(); // save on every add (:39)
	}
	const TArray<FString>& History() const { return Lines; } // history() (:54-56)
	void Save() { // (:43-52): every line followed by a newline, rewritten on each add
		FFileHelper::SaveStringArrayToFile(Lines, *Path());
	}
};
inline FMCCmdHistory GMCCmdHistory; // constructed with ChatComponent (ChatComponent.java:72)

// Q362: ChatComponent.addRecentChat (:352-363). Java seeds recentChat from the command history at construction
// (:72-73) and re-seeds on clearMessages(true) (:230-233); P's FMCChat has no constructor, so the seed is lazy
// on first use — the history lines land at the front of Recent exactly as they would after the constructor.
inline void MCMCChatAddRecent(const FString& Msg)
{
	FMCChat& Chat = GMCHud.Chat;
	static bool bSeeded = false;
	if (!bSeeded)
	{
		bSeeded = true;
		GMCCmdHistory.EnsureLoaded();
		for (const FString& L : GMCCmdHistory.History()) Chat.Recent.Add(L); // :73
	}
	if (Chat.Recent.Num() == 0 || !Chat.Recent.Last().Equals(Msg, ESearchCase::CaseSensitive)) // (:353)
	{
		if (Chat.Recent.Num() >= 100) Chat.Recent.RemoveAt(0); // drop the oldest at 100 (:354-355)
		Chat.Recent.Add(Msg); // recentChat.addLast (:358)
	}
	if (Msg.StartsWith(TEXT("/"))) GMCCmdHistory.Add(Msg); // commandHistory.addCommand(message) WITH the leading slash (:361-363)
}

FMCRichText MCHud_Text(const FNbtTag& T);               // component on the wire -> runs, with the client's language
