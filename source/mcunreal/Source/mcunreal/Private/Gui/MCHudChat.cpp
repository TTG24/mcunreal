// ChatComponent, ChatScreen and the part of CommandSuggestions that drives the list.
#include "Gui/MCHudChat.h"
#include "Net/MCSignedChat.h"
#include "Net/MCServerPacks.h"   // GMCServerPacks.ServerKey, MCOwnWorldKey
#include "Net/MCReport.h"        // the chat log and EMCMessageSource
#include "Gui/MCGameScreens.h"   // GMCGameScreens.Social: muted players; Kind: the pause screen
#include "Gui/MCHudChatShared.h" // Q509: GMCBookEvRing + the MCHC_DispatchClick/MCHC_RealEv/MCHC_RunUnder/MCHC_HoverTip declarations shared with MCBookScreen.cpp
#include "Gui/MCHud.h"
#include "Gui/MCNarrator.h"    // Q364: GMCNarrator — chat/system messages are spoken when the narrator is on (ChatListener.java:140,176,227)
#include "Gui/MCCommandParse.h" // Q286: GMC_ParseCommand / FMCParseResult against GMCCommandTree (Net/MCCommandTree.h comes with it)
#include "Gui/MCArgSuggest.h"   // Q433: GMC_ArgSuggest — client-side argument suggestions (CommandSuggestions.java:238-246 flow)
#include "Gui/MCGuiDraw.h"
#include "Gui/MCHudState.h"
#include "Gui/MCItemTooltip.h"   // MCItemTooltip_Lines: the show_item hover tooltip (HoverEvent.java:126-133)
#include "Gui/MCItemProps.h"     // Q402: MCItem_MaxStack for the bundle weight fraction (BundleContents.java:80)
#include "World/MCItemModels.h"  // Q402: MCItemModels::NameOf for the bundle name check (MCScreenWidget.cpp:1980)
#include "Gui/MCMainMenu.h"
#include "Gui/MCRichText.h"      // MCRichText_FromLegacy in the parser mirror; MCRichText_FromNbt re-declared below
#include "Gui/MCServerNotices.h" // FMCRestrictionsScreen: the GO_TO_RESTRICTIONS_SCREEN custom click (ChatScreen.java:232-236)
#include "Gui/MCTooltip.h"
#include "Gui/MCTooltipBox.h" // MCTooltip_Draw: the tag tooltip box (ChatComponent.java:712-715)
#include "Generated/MCItemIcons.generated.h" // MCItemIcons::GItemNames: the show_item "id" lookup (MCHC_ItemId)
#include "Player/MCOptions.h" // GMCOptions.Get for the chat options (MCOptions.cpp:181-206)
#include "HAL/PlatformApplicationMisc.h"
#include "HAL/PlatformProcess.h" // FPlatformProcess::ExploreFolder: open_file (Screen.java:344-347 Blaze3D.openPath)
#include "Net/MCConnection.h"
#include "Net/MCDialog.h"       // FMCDialog::ParseDialog / WriteCustomClick (show_dialog ClickEvent.java:145, custom :86)
#include "Net/MCProtocol.h"
#include "Engine/Engine.h"                  // GEngine->GetFirstLocalPlayerController for the drag poll (MCCreativeScreen.cpp:16 precedent)
#include "Engine/GameViewportClient.h"      // UGameViewportClient definition for ->GetWorld() (Engine.h only forward-declares it; MCCreativeScreen.cpp:17 precedent)
#include "GameFramework/PlayerController.h" // APlayerController::IsInputKeyDown: the left-button state EditBox.onDrag reads (MCCreativeScreen.cpp:18 precedent)
#include "mcunreal.h"

TArray<FMCChatRunEv> GMCChatRunEvents; // MCHudChat.h's extern: filled by MCHudChat_ParseNbt2, consumed by FMCChat::Add
TArray<TArray<FMCChatRunEv>> GMCBookEvRing; // MCHudChatShared.h's extern: Q509 ring of every parse's events, newest last, capped at 1024
bool GMCHudChatStripColors = false; // MCHudChat.h's extern: options.chatColors off while a chat-bound component is parsed
extern bool GMC_SuggestHovered; // MCCommandSuggest.cpp: the SuggestionsList hovered flag (CommandSuggestions.java:513, :528) for the tooltip (:536-541)
static bool GChatBoxDrag = false; // the left button went down on the input box (ContainerEventHandler: only the clicked widget gets drags)
extern int32 GMC_SuggestLastNarrated; // MCCommandSuggest.cpp: SuggestionsList.lastNarratedEntry (CommandSuggestions.java:461, :470, :654), seeded by ShowSuggestions

namespace
{
	// ChatComponent.getWidth/getHeight/getScale/getLineHeight (:388-398, :400-410, :422-424), values from MCOptions.cpp:181-206.
	double ChatScale() { return GMCOptions.Get(TEXT("chatScale")); }                                                                  // :396-398, default 1.0
	int32 ChatWidthPx() { return FMath::FloorToInt(GMCOptions.Get(TEXT("chatWidth")) * 280.0 + 40.0); }                                 // :400-404 Mth.floor(pct*280+40), default 320
	int32 ChatHeightPx() { const double Pct = GMCChatOpen ? GMCOptions.Get(TEXT("chatHeightFocused")) : GMCOptions.Get(TEXT("chatHeightUnfocused")); return FMath::FloorToInt(Pct * 160.0 + 20.0); } // :392-394, :406-410, defaults 180 / floor(70/160*160+20) = 90
	int32 ChatLineH() { return (int32)(9.0 * (GMCOptions.Get(TEXT("chatLineSpacing")) + 1.0)); }                                       // :422-424 (int) truncates, default 9
	int32 PerPage() { return ChatHeightPx() / ChatLineH(); }                                                                            // getLinesPerPage :418-420, defaults 20 / 10

	// ChatListener state: one per client (the Gui.java:57 chatListener field), so file-static.
	struct FMCChatListenerState { TArray<FMCChatQueueEntry> Queue; int64 DelayMs = 0, PrevMs = 0; };
	FMCChatListenerState GChatListener;
	int64 ChatNowMs() { return (int64)(FPlatformTime::Seconds() * 1000.0); } // Util.getMillis (ChatListener.java:47)
	// ---- Q257 event plumbing: arrays parallel to FMCChat::Messages/Rows (FMsg/FRow in MCHud.h have no room for them) ----
	TArray<TArray<FMCChatRunEv>> GMsgEvents;   // parallel to Messages
	TArray<FMCChatRunEv> GCurMsgEvs;           // the events of the message being added now
	bool bPendingFromQueue = false;            // MCHudChat_Show set GCurMsgEvs from the queue entry
	TArray<EMCMessageSource> GMsgSource;       // GuiMessage.source, parallel to Messages
	EMCMessageSource GCurSource = EMCMessageSource::SystemClient; // of the message being added now
	FString GCurNarration;                     // Bound.decorateNarration of the message being added now, empty = the line itself
	int32 GVisibleFor = -1;                    // the chatVisibility the rows were made with
	double GRescaleFor[6] = { -1 };            // the options whose change runs rescaleChat (Options.java:289-296, :310-317, :368-399)
	bool MCHC_Rescaled()
	{
		static const TCHAR* const Names[6] = { TEXT("chatOpacity"), TEXT("textBackgroundOpacity"), TEXT("chatScale"), TEXT("chatWidth"), TEXT("chatHeightUnfocused"), TEXT("chatHeightFocused") };
		const bool bFirst = GRescaleFor[0] < 0; bool bChanged = false; for (int32 I = 0; I < 6; ++I) { const double V = GMCOptions.Get(Names[I]); bChanged |= V != GRescaleFor[I]; GRescaleFor[I] = V; } return bChanged && !bFirst;
	}
	bool MCHC_Visible(EMCMessageSource S) { return S == EMCMessageSource::SystemClient || (S == EMCMessageSource::Player ? MCMC_CanReceivePlayerChat() : MCMC_CanReceiveSystemChat()); } // ChatAbilities.selectVisibleMessages (:30-43)
	bool MCHC_Muted(const FMCLoggedMessage* L) { const FMCSocialScreen& S = GMCGameScreens.Social; return L && L->bPlayer && L->Sender != S.LocalId && !(GMCGameScreens.Conn && GMCGameScreens.Conn->GetProfileId() == L->Sender) && (S.Hidden.Contains(L->Sender) || S.Blocked.Contains(L->Sender)); } // Minecraft.isBlocked
	TArray<TArray<FMCChatRunEv>> GRowEvents;   // parallel to Rows, per wrapped run
	TArray<bool> GRowEnd;                      // parallel to Rows: true on the message's last displayed line (forceIconRendering, ChatComponent.java:174-180)
	// The handler body of ChatListener.java:96-104, 122-124, 139-142: add the message, remember when it was shown.
	void MCHudChat_Show(const FMCChatQueueEntry& M)
	{
		TArray<uint8> Sig = M.Sig; // the modified tag's tooltip needs the original content (GuiMessageTag.chatModified :36-40); it rides along in Sig after the 256-byte signature
		if (M.Tag == FMCChat::Modified && !M.Original.IsEmpty()) { const FTCHARToUTF8 U(*M.Original); Sig.Append(reinterpret_cast<const uint8*>(U.Get()), U.Length()); }
		GCurMsgEvs = M.Evs; bPendingFromQueue = true; // Add consumes them (FMsg has no room)
		GCurSource = EMCMessageSource::Player; GCurNarration = M.Narration; // addPlayerMessage (ChatComponent.java:244-246), also for a disguised message and a validation error
		GMCHud.Chat.Add(M.Text, M.Tag, Sig); GMCSignedChat.Processed(M.Sig, true); GCurSource = EMCMessageSource::SystemClient; GCurNarration.Reset();
		if (M.Log) MCReport_Context().Log.Push(M.Log); // logPlayerMessage (:183, :199-202); logSystemMessage of a disguised message (:141)
		GChatListener.PrevMs = ChatNowMs(); // previousMessageTime = Util.getMillis() (:124, :142, :186)
	}
	// The conditions a queued message is asked again when its turn comes (ChatListener.java:115-137, :164-170); false = it is not shown.
	bool MCHudChat_Accept(const FMCChatQueueEntry& M)
	{
		if (MCMC_CanReceivePlayerChat() && !MCHC_Muted(M.Log.Get())) { MCHudChat_Show(M); return true; }
		GMCSignedChat.Processed(M.Sig, false); return false; // markMessageAsProcessed(signature, wasShown = false) (:102-104)
	}
	TSharedPtr<FMCLoggedMessage> MCHC_SystemLog(const FMCRichText& T) { const TSharedPtr<FMCLoggedMessage> L = MakeShared<FMCLoggedMessage>(); L->Content = T; L->TimeMs = (int64)(FDateTime::UtcNow() - FDateTime::FromUnixTimestamp(0)).GetTotalMilliseconds(); return L; } // LoggedChatMessage.system
	// The modified tag's original per row, parallel to FMCChat::Rows (FRow has no room for it); filled by AddRows, read by Draw.
	TArray<FString> GRowTagOriginal;

	TArray<FMCRichText> SplitNewlines(const FMCRichText& T)
	{
		TArray<FMCRichText> Out; Out.AddDefaulted();
		for (const FMCTextRun& R : T)
		{
			TArray<FString> Parts; R.Text.ParseIntoArray(Parts, TEXT("\n"), false);
			for (int32 i = 0; i < Parts.Num(); ++i) { if (i) Out.AddDefaulted(); if (Parts[i].IsEmpty()) continue; FMCTextRun N = R; N.Text = Parts[i]; Out.Last().Add(N); }
		}
		return Out;
	}

	int32 LastWord(const FString& S) // CommandSuggestions.getLastWordIndex: after the last run of white space
	{
		int32 i = S.Len(); while (i > 0 && !FChar::IsWhitespace(S[i - 1])) --i; return i;
	}

	// ---- Q286: the CommandSuggestions state of the chat input (FMCChat in MCHud.h:30-59 has no room for it) ----
	FMCParseResult GChatParse;    // CommandSuggestions.java:232-236 currentParse; reset when the input changed (:210-214)
	bool bGChatParseHas = false;  // currentParse != null (:212, :373)
	bool bGChatSubmitted = false; // ChatScreen.java:145-147 a submitted line exits as DONE, an Esc close is INTENTIONAL (:96-99)
	struct FMCUsageState { TArray<FMCRichText> Lines; int32 Width = 0, Pos = 0; }; // commandUsage (:71), recomputeUsageBoxWidth (:362-369), commandUsagePosition (:332)
	FMCUsageState GChatUsage;
	// CommandSuggestions.java:48-56 styles as ARGB ints: UNPARSED_STYLE red (:49), LITERAL_STYLE gray (:50),
	// USAGE_FORMAT gray (:51), ARGUMENT_STYLES aqua/yellow/green/light_purple/gold (:52-56).
	const int32 MCHC_Red = -43691;    // 0xFFFF5555 ChatFormatting.RED
	const int32 MCHC_Gray = -5592406; // 0xFFAAAAAA (:50, the same int MCCommandSuggest.cpp:148 uses)
	const int32 MCHC_ArgColors[5] = { -11141121, -171, -11141291, -51969, -21760 }; // 0xFF55FFFF, 0xFFFFFF55, 0xFF55FF55, 0xFFFF55FF, 0xFFFFAA00

	FString MCHC_LangArgs(const TCHAR* Key, const TArray<FString>& Args) // MCLangArgs mirror, MCCommandParse.cpp:13-23 (static there, unity build)
	{
		FString S = MCLang(Key);
		for (const FString& A : Args)
		{
			const int32 I = S.Find(TEXT("%s"), ESearchCase::CaseSensitive);
			if (I == INDEX_NONE) break;
			S = S.Left(I) + A + S.RightChop(I + 2);
		}
		return S;
	}

	// ChatScreen.java:275-277 the draft formatter: gray italic while the box shows a saved draft, else null.
	FMCRichText MCHC_DraftRuns(const FString& T)
	{
		if (!GMCHud.Chat.bDraft || T.IsEmpty()) return FMCRichText();
		FMCTextRun R; R.Text = T; R.Color = MCHC_Gray; R.bHasColor = true; R.bItalic = true; return { R };
	}

	// CommandSuggestions.java:210-236: the stale-parse reset (:210-214) then one parse of the command. The Java
	// StringReader reads the WHOLE value including '/' (:222-226, skip only moves the cursor) while GMC_ParseCommand
	// takes it without, so every GChatParse position is +1 in full-value coordinates.
	void MCHC_UpdateParse()
	{
		const FString Value = GMCHud.Chat.Box.Value;
		if (!Value.StartsWith(TEXT("/"))) { bGChatParseHas = false; return; } // :228 isCommand = commandsOnly || startsWithSlash; chat is commandsOnly=false (ChatScreen.java:68)
		GMC_ParseCommand(GMCCommandTree, Value.RightChop(1), GChatParse, true);
		bGChatParseHas = true; // :232-236 parse once when currentParse == null
	}

	// CommandSuggestions.java:380-416 formatText: the argument ranges cycle ARGUMENT_STYLES (:386-401), everything
	// else is LITERAL_STYLE gray, the unread tail is UNPARSED_STYLE red (:404-412). Offset = the formatChat position
	// param (:372-373), displayPos for the first half and the cursor for the second (EditBox.java:441, :456).
	FMCRichText MCHC_FormatText(const FString& Text, int32 Offset)
	{
		if (!bGChatParseHas) return FMCRichText(); // :372-374 currentParse == null -> null, the plain forward wins (EditBox.java:509)
		const FString& Value = GMCHud.Chat.Box.Value;
		FMCRichText Parts; int32 UnformattedStart = 0, NextColor = -1; // :381-383
		auto AddLiteral = [&Parts, &Text, &UnformattedStart](int32 A, int32 B)
		{
			if (B > A) { FMCTextRun R; R.Text = Text.Mid(A, B - A); R.Color = MCHC_Gray; R.bHasColor = true; Parts.Add(R); } // :398, :408, :414 LITERAL_STYLE
			UnformattedStart = B;
		};
		for (const FMCParseNode& N : GChatParse.Nodes) // :384-386 the parse context's arguments
		{
			if (N.Kind != 2) continue; // literals are no ParsedArguments; they stay gray
			if (++NextColor >= 5) NextColor = 0; // :387-389 ++nextColor, wrap at ARGUMENT_STYLES.size()
			const int32 Start = FMath::Max(N.Start + 1 - Offset, 0); // :391-394 Math.max(range.start - offset, 0), +1 for the stripped '/'
			if (Start >= Text.Len()) break; // :392-394
			const int32 End = FMath::Min(N.End + 1 - Offset, Text.Len()); // :396 Math.min(range.end - offset, text.length())
			if (End > 0) // :397-401
			{
				AddLiteral(UnformattedStart, Start);
				if (End > Start) { FMCTextRun R; R.Text = Text.Mid(Start, End - Start); R.Color = MCHC_ArgColors[NextColor]; R.bHasColor = true; Parts.Add(R); } // :399
				UnformattedStart = End; // :400
			}
		}
		const int32 ReaderCursor = GChatParse.StopPos + 1; // the StringReader cursor in full-value coordinates (:222-226, :405)
		if (ReaderCursor < Value.Len()) // :404 reader.canRead()
		{
			const int32 Start = FMath::Max(ReaderCursor - Offset, 0); // :405
			if (Start < Text.Len()) // :406
			{
				const int32 End = FMath::Min(Start + (Value.Len() - ReaderCursor), Text.Len()); // :407 start + getRemainingLength, clamped
				AddLiteral(UnformattedStart, Start);
				if (End > Start) { FMCTextRun R; R.Text = Text.Mid(Start, End - Start); R.Color = MCHC_Red; R.bHasColor = true; Parts.Add(R); } // :409 UNPARSED_STYLE red (:49)
				UnformattedStart = End; // :410
			}
		}
		AddLiteral(UnformattedStart, Text.Len()); // :414 the rest stays LITERAL gray
		return Parts;
	}

	// CommandSuggestions.java:287-341 updateUsageInfo: the gray usage lines and the red error line above the input.
	void MCHC_UpdateUsage()
	{
		FMCChat& Chat = GMCHud.Chat;
		GChatUsage.Lines.Reset(); GChatUsage.Width = 0; GChatUsage.Pos = 0;
		const FString Value = Chat.Box.Value;
		const int32 Slash = Value.StartsWith(TEXT("/")) ? 1 : 0; // GMC parsed the value without the leading '/' (:222-226)
		bool bTrailing = false;
		if (Chat.Box.Cursor == Value.Len()) // :289 cursorPosition == value.length()
		{
			// :290-305 no suggestions and parse exceptions -> their messages; GMC's Error already applies the
			// literalIncorrect -> dispatcherUnknownArgument rule (MCCommandParse.cpp:1181-1197) and the context format (:279-285).
			if (Chat.Suggest.Items.Num() == 0 && bGChatParseHas && GChatParse.bHasError)
			{
				FMCTextRun R; R.Text = GChatParse.Error; R.Color = MCHC_Red; R.bHasColor = true; GChatUsage.Lines.Add({ R });
			}
			else if (bGChatParseHas && GChatParse.StopPos + Slash < Value.Len()) bTrailing = true; // :306-308 reader.canRead -> trailingCharacters
		}
		if (GChatUsage.Lines.Num() == 0 && Slash && bGChatParseHas) // :313-320 commandUsage empty -> fillNodeUsage(suggestionContextAtCursor.parent, USAGE_FORMAT, literals filtered) = GMC's Usage (MCCommandParse.h:74)
		{
			for (const FString& Line : GChatParse.Usage)
			{
				FMCTextRun R; R.Text = Line; R.Color = MCHC_Gray; R.bHasColor = true; GChatUsage.Lines.Add({ R }); // :355 USAGE_FORMAT gray (:51)
			}
			if (GChatParse.Usage.Num() == 0 && bTrailing) // :315-317 Commands.getParseException (Commands.java:409-419): no exceptions here, so an empty context range -> dispatcherUnknownCommand, else dispatcherUnknownArgument
			{
				const FString Msg = GChatParse.Nodes.Num() == 0 ? MCLang(TEXT("command.unknown.command")) : MCLang(TEXT("command.unknown.argument"));
				const int32 Cur = GChatParse.StopPos + Slash;
				const FString Text = GMC_ExceptionText(Msg, Value, Cur); // getExceptionMessage (:279-285)
				FMCTextRun R; R.Text = Text; R.Color = MCHC_Red; R.bHasColor = true; GChatUsage.Lines.Add({ R });
			}
		}
		// :322-328 COMMANDS_NOT_ALLOWED when commands are off (:322-324), MESSAGES_NOT_ALLOWED when messages are off
		// (:326-328; the message branch of updateCommandInfo adds its line at :253-255 instead); both texts are RED
		// (:59-60 withStyle(ChatFormatting.RED), :49). The port's flags are exclusive (UpdateParseFlags, MCHudChat.cpp:1291-1297),
		// so at most one of the two lines can appear.
		if (Chat.bParseIsCommand && !MCMC_CanSendChatCommands()) { FMCTextRun R; R.Text = MCLang(TEXT("chat_screen.commands_not_allowed")); R.Color = MCHC_Red; R.bHasColor = true; GChatUsage.Lines.Add({ R }); }
		if (Chat.bParseIsMessage && !MCMC_CanSendChatMessages()) { FMCTextRun R; R.Text = MCLang(TEXT("chat_screen.messages_not_allowed")); R.Color = MCHC_Red; R.bHasColor = true; GChatUsage.Lines.Add({ R }); }
		for (const FMCRichText& Line : GChatUsage.Lines) GChatUsage.Width = FMath::Max(GChatUsage.Width, MCGui_Width(Line)); // :330, :362-369 recomputeUsageBoxWidth
		if (!GChatUsage.Lines.Num()) return; // :331-334 commandUsagePosition = commandUsage.isEmpty() ? 0 : getScreenX(startPos, width)
		if (Chat.bParseIsMessage) { GChatUsage.Pos = 0; return; } // :257-258 the message branch: recomputeUsageBoxWidth then commandUsagePosition = 0
		const int32 StartPos = LastWord(Value.Left(Chat.Box.Cursor)); // :311, :332 suggestionContextAtCursor.startPos: the word the cursor sits in
		auto ScreenX = [&Chat, &Value](int32 Idx) { return Idx >= Value.Len() ? Chat.Box.X : Chat.Box.X + Chat.Box.Width(Value.Left(Idx)); }; // EditBox.getScreenX (:664-666)
		// :165-167 clamp(getScreenX(startPos), 0, max(getScreenX(0) + innerWidth - maxWidth, 0)); the chat box is unbordered (ChatScreen.java:62) -> innerWidth = width
		GChatUsage.Pos = FMath::Clamp(ScreenX(StartPos), 0, FMath::Max(ScreenX(0) + Chat.Box.W - GChatUsage.Width, 0));
	}

	// CommandSuggestions.java:434-443 extractUsage, chat configuration (ChatScreen.java:68: anchorToBottom, fill -805306368).
	void MCHC_DrawUsage(FMCGuiList& L, int32 H)
	{
		for (int32 I = 0; I < GChatUsage.Lines.Num(); ++I)
		{
			const int32 LineY = H - 27 - 12 * I; // :438 anchorToBottom, USAGE_OFFSET_FROM_BOTTOM = 27 (:58)
			L.Fill(GChatUsage.Pos - 1, LineY, GChatUsage.Pos + GChatUsage.Width + 1, LineY + 12, -805306368); // :439 fillColor (ChatScreen.java:68)
			L.String(GChatUsage.Lines[I], GChatUsage.Pos, LineY + 2, -1); // :440 text(line, pos, lineY + 2, -1)
		}
	}
	int32 MCHudChat_QueueSize() { return GChatListener.Queue.Num(); } // ChatListener.queueSize (:69-71)
	FMCRichText QueueText(int32 Count) // Component.translatable("chat.queue", queueSize) (ChatComponent.java:195)
	{
		FMCTextRun R; R.Text = MCLang(TEXT("chat.queue")).Replace(TEXT("%s"), *LexToString(Count)); return { R };
	}

	// ---- Q257: the component parser mirrored from MCRichText.cpp:6-290 with Style's event keys (Style.java:598-613) ----
	// FMCStyle + the events: applyTo merges them group-wise like the visual fields (Style.java:495-515, click/hover/insertion setters :520-560).
	struct FMCStyle2
	{
		bool bHasColor = false, bHasBold = false, bHasItalic = false, bHasUnderlined = false, bHasStrikethrough = false, bHasObfuscated = false, bHasShadowColor = false;
		int32 Color = 0; int32 Font = -1; int32 ShadowColor = 0; // -1 = inherit
		bool bBold = false, bItalic = false, bUnderlined = false, bStrikethrough = false, bObfuscated = false;
		FMCChatRunEv Ev;
	};

	static FMCStyle2 MCHC_ApplyTo(const FMCStyle2& Parent, const FMCStyle2& Child)
	{
		FMCStyle2 R;
		R.Font = Child.Font >= 0 ? Child.Font : Parent.Font;
		R.bHasColor = Child.bHasColor || Parent.bHasColor; R.Color = Child.bHasColor ? Child.Color : Parent.Color;
		R.bHasBold = Child.bHasBold || Parent.bHasBold; R.bBold = Child.bHasBold ? Child.bBold : Parent.bBold;
		R.bHasItalic = Child.bHasItalic || Parent.bHasItalic; R.bItalic = Child.bHasItalic ? Child.bItalic : Parent.bItalic;
		R.bHasUnderlined = Child.bHasUnderlined || Parent.bHasUnderlined; R.bUnderlined = Child.bUnderlined ? Child.bUnderlined : Parent.bUnderlined;
		R.bHasStrikethrough = Child.bHasStrikethrough || Parent.bHasStrikethrough; R.bStrikethrough = Child.bHasStrikethrough ? Child.bStrikethrough : Parent.bStrikethrough;
		R.bHasObfuscated = Child.bHasObfuscated || Parent.bHasObfuscated; R.bObfuscated = Child.bHasObfuscated ? Child.bObfuscated : Parent.bObfuscated;
		R.bHasShadowColor = Child.bHasShadowColor || Parent.bHasShadowColor; R.ShadowColor = Child.bHasShadowColor ? Child.ShadowColor : Parent.ShadowColor; // Style.applyTo (Style.java:502-503)
		R.Ev = Parent.Ev; // the child's set event groups win, unset keep the parent's (Style.applyTo's event fields)
		if (Child.Ev.Click) { const FMCChatRunEv& C = Child.Ev; R.Ev.Click = C.Click; R.Ev.Command = C.Command; R.Ev.Url = C.Url; R.Ev.FilePath = C.FilePath; R.Ev.Dialog = C.Dialog; R.Ev.bHasDialog = C.bHasDialog; R.Ev.Page = C.Page; R.Ev.Value = C.Value; R.Ev.CustomId = C.CustomId; R.Ev.Payload = C.Payload; R.Ev.bHasPayload = C.bHasPayload; }
		if (Child.Ev.Hover) { const FMCChatRunEv& C = Child.Ev; R.Ev.Hover = C.Hover; R.Ev.HoverText = C.HoverText; R.Ev.ItemId = C.ItemId; R.Ev.ItemCount = C.ItemCount; R.Ev.ItemComponents = C.ItemComponents; R.Ev.EntityId = C.EntityId; R.Ev.EntityUuid = C.EntityUuid; R.Ev.EntityName = C.EntityName; R.Ev.bHasEntityName = C.bHasEntityName; }
		if (Child.Ev.bHasInsertion) { R.Ev.Insertion = Child.Ev.Insertion; R.Ev.bHasInsertion = true; }
		return R;
	}

	// ChatFormatting.java:32,47-49: STRIP_FORMATTING_PATTERN = (?i)§[0-9A-FK-OR], stripFormatting replaces every match with "".
	FString MCHC_StripSectionCodes(const FString& S)
	{
		FString Out; Out.Reserve(S.Len());
		for (int32 i = 0; i < S.Len(); ++i)
		{
			if (S[i] == TEXT('\u00A7') && i + 1 < S.Len())
			{
				const TCHAR C = S[i + 1];
				const bool bCode = (C >= TEXT('0') && C <= TEXT('9')) || (C >= TEXT('A') && C <= TEXT('F')) || (C >= TEXT('a') && C <= TEXT('f')) || (C >= TEXT('K') && C <= TEXT('R')) || (C >= TEXT('k') && C <= TEXT('r'));
				if (bCode) { ++i; continue; }
			}
			Out.AppendChar(S[i]);
		}
		return Out;
	}

	// MC_AddRun (MCRichText.cpp:28-36) with the run's events appended in parallel.
	static void MCHC_AddRun(FMCRichText& Out, TArray<FMCChatRunEv>& Evs, const FMCStyle2& S, const FString& TextIn)
	{
		// ComponentRenderUtils.java:20-22 stripColor: chatColors off removes the § codes from the text contents (NBT styles stay).
		// Java strips at wrap time (wrapComponents :24-36); this port strips at parse time, so toggling mid-game only affects
		// messages parsed afterwards.
		FString Text = GMCHudChatStripColors ? MCHC_StripSectionCodes(TextIn) : TextIn;
		if (Text.IsEmpty()) return;
		FMCTextRun R;
		R.Text = Text; R.Font = (uint8)FMath::Max(0, S.Font);
		R.bHasColor = S.bHasColor; R.Color = S.Color;
		R.bBold = S.bBold; R.bItalic = S.bItalic; R.bUnderlined = S.bUnderlined; R.bStrikethrough = S.bStrikethrough; R.bObfuscated = S.bObfuscated;
		R.bHasShadowColor = S.bHasShadowColor; R.ShadowColor = S.ShadowColor;
		Out.Add(R);
		FMCChatRunEv E = S.Ev; E.RunText = Text; Evs.Add(MoveTemp(E));
	}

	// UUID.toString's format: "%08x-%04x-%04x-%04x-%012x" of (most >> 32, (most >> 16) & 0xFFFF, most & 0xFFFF, (least >> 48) & 0xFFFF, least & 0xFFFFFFFFFFFF) (UUID.java toString).
	static FString MCHC_UuidFmt(int64 M, int64 L)
	{
		return FString::Printf(TEXT("%08llx-%04llx-%04llx-%04llx-%012llx"), (M >> 32) & 0xFFFFFFFFll, (M >> 16) & 0xFFFFll, M & 0xFFFFll, (L >> 48) & 0xFFFFll, L & 0xFFFFFFFFFFFFll);
	}

	// UUIDUtil.LENIENT_CODEC (UUIDUtil.java:42) = withAlternative(CODEC, STRING_CODEC): a 4-int array or a strict dashed string (:28-34).
	static bool MCHC_UuidParse(const FNbtTag& Tag, FString& Out)
	{
		if (Tag.Type == ENbtType::IntArray && Tag.IntArray.Num() == 4)
		{
			// CODEC (:58-60): most = (long)a[0] << 32 | a[1] & 0xFFFFFFFFL, least = (long)a[2] << 32 | a[3] & 0xFFFFFFFFL
			const int64 M = ((int64)Tag.IntArray[0] << 32) | ((int64)Tag.IntArray[1] & 0xFFFFFFFFll);
			const int64 L = ((int64)Tag.IntArray[2] << 32) | ((int64)Tag.IntArray[3] & 0xFFFFFFFFll);
			Out = MCHC_UuidFmt(M, L); return true;
		}
		if (Tag.Type == ENbtType::String && Tag.Str.Len() == 36)
		{
			const FString& S = Tag.Str;
			static const int32 Dashes[] = { 8, 13, 18, 23 };
			for (int32 i : Dashes) if (S[i] != TEXT('-')) return false; // UUID.fromString's strict shape (:28-34)
			int64 M = 0, L = 0; int32 Digits = 0;
			for (int32 i = 0; i < 36; ++i)
			{
				const TCHAR C = S[i];
				if (C == TEXT('-')) continue;
				int32 D;
				if (C >= TEXT('0') && C <= TEXT('9')) D = C - TEXT('0');
				else if (C >= TEXT('a') && C <= TEXT('f')) D = C - TEXT('a') + 10;
				else if (C >= TEXT('A') && C <= TEXT('F')) D = C - TEXT('A') + 10;
				else return false;
				if (Digits < 16) M = (M << 4) | D; else L = (L << 4) | D; // first 16 hex digits = most, last 16 = least
				++Digits;
			}
			Out = MCHC_UuidFmt(M, L); return true;
		}
		return false;
	}

	// ClickEvent.java:20 dispatch("action"), names :25-32, per-action field codecs :66-158. A codec error unsets the whole event.
	static bool MCHC_ReadClick(const FNbtTag& Tag, FMCChatRunEv& E)
	{
		const FNbtTag* A = Tag.Find(TEXT("action"));
		if (!A || A->Type != ENbtType::String) return false;
		const FString& Act = A->Str;
		if (Act == TEXT("run_command") || Act == TEXT("suggest_command"))
		{
			const FNbtTag* C = Tag.Find(TEXT("command"));
			if (!C || C->Type != ENbtType::String) return false; // "command" String (:136, :158)
			E.Click = Act == TEXT("run_command") ? 1 : 2; E.Command = C->Str; return true;
		}
		if (Act == TEXT("open_url"))
		{
			const FNbtTag* U = Tag.Find(TEXT("url"));
			if (!U || U->Type != ENbtType::String) return false; // UNTRUSTED_URI is a plain String on the wire (:125)
			if (!U->Str.StartsWith(TEXT("http://")) && !U->Str.StartsWith(TEXT("https://"))) return false; // ExtraCodecs.UNTRUSTED_URI: only http and https
			E.Click = 3; E.Url = U->Str; return true;
		}
		if (Act == TEXT("open_file"))
		{
			return false; // ClickEvent.Action.OPEN_FILE allowFromServer = false (:26): never from the wire, only the client's own messages
		}
		if (Act == TEXT("show_dialog"))
		{
			const FNbtTag* D = Tag.Find(TEXT("dialog")); // Dialog.CODEC holder: String registry name or inline Compound (:145-154)
			if (!D || (D->Type != ENbtType::String && D->Type != ENbtType::Compound)) return false;
			E.Click = 5; E.Dialog = *D; E.bHasDialog = true; return true;
		}
		if (Act == TEXT("custom"))
		{
			const FNbtTag* Id = Tag.Find(TEXT("id"));
			if (!Id || Id->Type != ENbtType::String) return false; // "id" String required (:86-98)
			E.Click = 6; E.CustomId = Id->Str;
			if (const FNbtTag* P = Tag.Find(TEXT("payload"))) { E.Payload = *P; E.bHasPayload = true; } // optional "payload" NBT
			return true;
		}
		if (Act == TEXT("change_page"))
		{
			const FNbtTag* Pg = Tag.Find(TEXT("page"));
			if (!Pg || Pg->Type != ENbtType::Int || Pg->I <= 0) return false; // POSITIVE_INT (:66)
			E.Click = 7; E.Page = Pg->I; return true; // defaultHandleClickEvent has no ChangePage case -> LOGGER.error (Screen.java:350-352); the value rides along
		}
		if (Act == TEXT("copy_to_clipboard"))
		{
			const FNbtTag* V = Tag.Find(TEXT("value"));
			if (!V || V->Type != ENbtType::String) return false; // "value" (:75-84)
			E.Click = 8; E.Value = V->Str; return true;
		}
		return false; // unknown action = codec error = the whole click event unset
	}

	static void MCHC_ComponentRuns(const FNbtTag& Tag, const FMCStyle2& Parent, FMCRichText& Out, TArray<FMCChatRunEv>& Evs, TFunctionRef<FString(const FString&, const FString&)> Translate, int32 Depth);

	// HoverEvent.java:115-158: show_text "value" Component (:135-144), show_item ItemStackTemplate (:126-133), show_entity EntityTooltipInfo (:115-124).
	static bool MCHC_ReadHover(const FNbtTag& Tag, FMCChatRunEv& E, TFunctionRef<FString(const FString&, const FString&)> Translate, int32 Depth)
	{
		const FNbtTag* A = Tag.Find(TEXT("action"));
		if (!A || A->Type != ENbtType::String) return false;
		if (A->Str == TEXT("show_text"))
		{
			const FNbtTag* V = Tag.Find(TEXT("value"));
			if (!V) return false;
			FMCRichText T; TArray<FMCChatRunEv> TE;
			MCHC_ComponentRuns(*V, FMCStyle2(), T, TE, Translate, Depth + 1); // parsed with Style.EMPTY parent (:135-144)
			if (!T.Num()) return false;
			E.Hover = 1; E.HoverText = MoveTemp(T); return true;
		}
		if (A->Str == TEXT("show_item"))
		{
			// ItemStackTemplate.MAP_CODEC (ItemStackTemplate.java:21-28): "id" required, "count" optional intRange(1,99) default 1, "components" optional
			const FNbtTag* Id = Tag.Find(TEXT("id"));
			if (!Id || Id->Type != ENbtType::String) return false;
			E.Hover = 2; E.ItemId = Id->Str;
			if (const FNbtTag* C = Tag.Find(TEXT("count")))
			{
				if (C->Type != ENbtType::Int || C->I < 1 || C->I > 99) return false; // out of range = codec error = the whole event unset
				E.ItemCount = C->I;
			}
			if (const FNbtTag* C = Tag.Find(TEXT("components"))) E.ItemComponents = *C;
			return true;
		}
		if (A->Str == TEXT("show_entity"))
		{
			// EntityTooltipInfo (:61-68): "id" byNameCodec String required, "uuid" LENIENT_CODEC required, optional "name" Component
			const FNbtTag* Id = Tag.Find(TEXT("id"));
			const FNbtTag* Uu = Tag.Find(TEXT("uuid"));
			if (!Id || Id->Type != ENbtType::String || !Uu) return false;
			FString Uuid;
			if (!MCHC_UuidParse(*Uu, Uuid)) return false;
			E.Hover = 3; E.EntityId = Id->Str; E.EntityUuid = MoveTemp(Uuid);
			if (const FNbtTag* N = Tag.Find(TEXT("name")))
			{
				FMCRichText T; TArray<FMCChatRunEv> TE;
				MCHC_ComponentRuns(*N, FMCStyle2(), T, TE, Translate, Depth + 1);
				E.EntityName = MoveTemp(T); E.bHasEntityName = true; // a present name is added to the tooltip lines even when empty (HoverEvent.java:84-88)
			}
			return true;
		}
		return false;
	}

	// MC_ReadStyle (MCRichText.cpp:39-64) plus Style's event keys: "click_event"/"hover_event" compounds, "insertion" String (Style.java:598-613, :607-609).
	static FMCStyle2 MCHC_ReadStyle(const FNbtTag& Tag, TFunctionRef<FString(const FString&, const FString&)> Translate, int32 Depth)
	{
		FMCStyle2 S;
		if (const FNbtTag* C = Tag.Find(TEXT("color")); C && C->Type == ENbtType::String)
		{
			int32 Rgb = 0;
			if (MCTextColorParse(C->Str, Rgb)) { S.bHasColor = true; S.Color = Rgb; } // parse failure = codec error = field unset
		}
		if (const FNbtTag* Fo = Tag.Find(TEXT("font")); Fo && Fo->Type == ENbtType::String) S.Font = MCGui_PackFontResolve(Fo->Str); // Q381: same as MCRichText.cpp:59 — a pack font id resolves to >= 3, the old illageralt/alt rules stay as the fallback
		if (const FNbtTag* Sc = Tag.Find(TEXT("shadow_color")); Sc && Sc->Type == ENbtType::Int) { S.bHasShadowColor = true; S.ShadowColor = Sc->I; } // Style.java:601, ExtraCodecs.java:140 ARGB_COLOR_CODEC = Codec.INT on the NBT side
		static const TCHAR* Keys[] = { TEXT("bold"), TEXT("italic"), TEXT("underlined"), TEXT("strikethrough"), TEXT("obfuscated") };
		for (int32 i = 0; i < 5; ++i)
		{
			const FNbtTag* B = Tag.Find(Keys[i]);
			if (!B || B->Type != ENbtType::Byte) continue; // Codec.BOOL on the NBT side is TAG_Byte; wrong type = field unset
			const bool V = B->B != 0;
			switch (i)
			{
			case 0: S.bHasBold = true; S.bBold = V; break;
			case 1: S.bHasItalic = true; S.bItalic = V; break;
			case 2: S.bHasUnderlined = true; S.bUnderlined = V; break;
			case 3: S.bHasStrikethrough = true; S.bStrikethrough = V; break;
			default: S.bHasObfuscated = true; S.bObfuscated = V; break;
			}
		}
		if (const FNbtTag* C = Tag.Find(TEXT("click_event")); C && C->Type == ENbtType::Compound) MCHC_ReadClick(*C, S.Ev);
		if (const FNbtTag* H = Tag.Find(TEXT("hover_event")); H && H->Type == ENbtType::Compound) MCHC_ReadHover(*H, S.Ev, Translate, Depth);
		if (const FNbtTag* I = Tag.Find(TEXT("insertion")); I && I->Type == ENbtType::String) { S.Ev.Insertion = I->Str; S.Ev.bHasInsertion = true; }
		return S;
	}

	// MC_TryCollapseToString (MCRichText.cpp:67-82), Component.tryCollapseToString (Component.java:42-44).
	static bool MCHC_TryCollapseToString(const FNbtTag& Tag, TFunctionRef<FString(const FString&, const FString&)> Translate, int32 Depth, FString& Out)
	{
		if (Tag.Type == ENbtType::String) { Out = Tag.Str; return true; }
		if (Tag.Type != ENbtType::Compound) return false;
		const FNbtTag* Contents = Tag.Find(TEXT("contents")); if (!Contents) Contents = &Tag;
		if (Contents->Type == ENbtType::String) { Out = Contents->Str; }
		else
		{
			const FNbtTag* Text = Contents->Find(TEXT("text"));
			if (!Text || Text->Type != ENbtType::String) return false;
			Out = Text->Str;
		}
		if (Tag.Find(TEXT("extra"))) return false; // siblings present
		const FMCStyle2 S = MCHC_ReadStyle(Tag, Translate, Depth);
		return !S.bHasColor && !S.bHasBold && !S.bHasItalic && !S.bHasUnderlined && !S.bHasStrikethrough && !S.bHasObfuscated && !S.bHasShadowColor && S.Font < 0; // Style.isEmpty (Style.java:113-115) is this == EMPTY, and EMPTY carries shadowColor == null (Style.java:16)
	}

	struct MCHC_TransArg { FString Text; const FNbtTag* Comp; }; // MC_TransArg (MCRichText.cpp:87)

	// MC_TranslatableRuns (MCRichText.cpp:90-215) verbatim, with the events threaded through MCHC_AddRun / MCHC_ComponentRuns.
	static void MCHC_TranslatableRuns(const FNbtTag& Contents, const FString& Key, const FString& Fallback, const FMCStyle2& Eff, FMCRichText& Out, TArray<FMCChatRunEv>& Evs,
		TFunctionRef<FString(const FString&, const FString&)> Translate, int32 Depth)
	{
		const FString Pattern = Fallback.IsEmpty() ? Translate(Key, Key) : Translate(Key, Fallback); // decompose():93
		TArray<MCHC_TransArg> Args;
		if (const FNbtTag* With = Contents.Find(TEXT("with")); With && With->Type == ENbtType::List)
		{
			for (const auto& El : With->List)
			{
				if (!El) continue;
				MCHC_TransArg A;
				const FNbtTag& E = *El;
				switch (E.Type) // ARG_CODEC (TranslatableContents.java:36-40)
				{
				case ENbtType::String: A.Text = E.Str; A.Comp = nullptr; break;
				case ENbtType::Byte: A.Text = FString::FromInt(E.B); A.Comp = nullptr; break;
				case ENbtType::Short: A.Text = FString::FromInt(E.S); A.Comp = nullptr; break;
				case ENbtType::Int: A.Text = FString::FromInt(E.I); A.Comp = nullptr; break;
				case ENbtType::Long: A.Text = LexToString(E.L); A.Comp = nullptr; break;
				case ENbtType::Float: case ENbtType::Double:
					A.Text = FString::SanitizeFloat(E.Type == ENbtType::Float ? E.F : (float)E.D);
					if (!A.Text.Contains(TEXT(".")) && !A.Text.Contains(TEXT("e"))) A.Text += TEXT(".0");
					A.Comp = nullptr;
					break;
				default:
					if (MCHC_TryCollapseToString(E, Translate, Depth, A.Text)) A.Comp = nullptr;
					else A.Comp = &E;
					break;
				}
				Args.Add(A);
			}
		}
		auto IsDigit = [](TCHAR C) { return C >= TEXT('0') && C <= TEXT('9'); };
		auto IsAlpha = [](TCHAR C) { return (C >= TEXT('a') && C <= TEXT('z')) || (C >= TEXT('A') && C <= TEXT('Z')); };
		TArray<MCHC_TransArg> Parts;
		bool bFailed = false;
		int32 ReplacementIndex = 0, Current = 0;
		const int32 Len = Pattern.Len();
		while (!bFailed)
		{
			// FORMAT_PATTERN %(?:(\d+)\$)?([A-Za-z%]|$) (TranslatableContents.java:56)
			int32 Start = INDEX_NONE, MatchEnd = -1;
			FString PosIndex;
			TCHAR FormatType = 0;
			bool bPos = false;
			for (int32 i = Current; i < Len; ++i)
			{
				if (Pattern[i] != TEXT('%')) continue;
				int32 J = i + 1;
				const int32 DStart = J;
				while (J < Len && IsDigit(Pattern[J])) ++J;
				int32 K = J;
				if (J > DStart)
				{
					if (K < Len && Pattern[K] == TEXT('$')) { bPos = true; K++; }
					else continue;
				}
				if (K < Len)
				{
					if (!IsAlpha(Pattern[K]) && Pattern[K] != TEXT('%')) continue;
					FormatType = Pattern[K];
					MatchEnd = K + 1;
				}
				else { FormatType = 0; MatchEnd = Len; }
				if (bPos) PosIndex = Pattern.Mid(DStart, J - DStart);
				Start = i;
				break;
			}
			if (Start == INDEX_NONE)
			{
				const FString Tail = Pattern.Mid(Current); // decomposeTemplate():141-148
				if (Tail.Contains(TEXT("%"))) bFailed = true;
				else if (!Tail.IsEmpty()) { MCHC_TransArg P; P.Comp = nullptr; P.Text = Tail; Parts.Add(P); }
				break;
			}
			if (Start > Current)
			{
				const FString Prefix = Pattern.Mid(Current, Start - Current); // decomposeTemplate():115-122
				if (Prefix.Contains(TEXT("%"))) bFailed = true;
				else { MCHC_TransArg P; P.Comp = nullptr; P.Text = Prefix; Parts.Add(P); }
			}
			const FString FormatString = Pattern.Mid(Start, MatchEnd - Start); // substring(start, end), :125
			if (FormatType == TEXT('%') && FormatString == TEXT("%%"))
			{
				MCHC_TransArg P; P.Comp = nullptr; P.Text = TEXT("%"); Parts.Add(P); // TEXT_PERCENT, :126-127
			}
			else if (FormatType != TEXT('s'))
			{
				bFailed = true; // unsupported format -> TranslatableFormatException, :129-131
			}
			else
			{
				int32 Index;
				if (bPos)
				{
					int64 V = 0;
					for (TCHAR C : PosIndex) V = V * 10 + (C - TEXT('0'));
					Index = (int32)V - 1; // Integer.parseInt(group(1)) - 1, :134
				}
				else Index = ReplacementIndex++;
				if (Index < 0 || Index >= Args.Num()) bFailed = true; // getArgument out of range, :157-167
				else Parts.Add(Args[Index]);
			}
			Current = MatchEnd;
		}
		if (bFailed)
		{
			MCHC_TransArg P; P.Comp = nullptr; P.Text = Pattern; Parts.Reset(); Parts.Add(P); // decompose():100
		}
		for (const MCHC_TransArg& P : Parts)
		{
			if (P.Comp) MCHC_ComponentRuns(*P.Comp, Eff, Out, Evs, Translate, Depth + 1); // Component.java:57-62
			else MCHC_AddRun(Out, Evs, Eff, P.Text);
		}
	}

	// MC_ContentsRuns (MCRichText.cpp:218-252) verbatim with the events threaded.
	static void MCHC_ContentsRuns(const FNbtTag& Contents, const FMCStyle2& Eff, FMCRichText& Out, TArray<FMCChatRunEv>& Evs, TFunctionRef<FString(const FString&, const FString&)> Translate, int32 Depth)
	{
		if (Contents.Type != ENbtType::Compound) { if (Contents.Type == ENbtType::String) MCHC_AddRun(Out, Evs, Eff, Contents.Str); return; }
		if (const FNbtTag* T = Contents.Find(TEXT("text")); T && T->Type == ENbtType::String)
		{
			MCHC_AddRun(Out, Evs, Eff, T->Str); // PlainTextContents MAP_CODEC
			return;
		}
		if (const FNbtTag* K = Contents.Find(TEXT("translate")); K && K->Type == ENbtType::String)
		{
			FString Fallback;
			if (const FNbtTag* F = Contents.Find(TEXT("fallback")); F && F->Type == ENbtType::String) Fallback = F->Str;
			MCHC_TranslatableRuns(Contents, K->Str, Fallback, Eff, Out, Evs, Translate, Depth);
			return;
		}
		if (const FNbtTag* Kb = Contents.Find(TEXT("keybind")); Kb && Kb->Type == ENbtType::String)
		{
			// KeybindContents visits the resolved component with the current style (KeybindContents.java:34-41); the resolver shows the bound key's name (KeyMapping.java:153-155,178-180).
			for (const FMCTextRun& KR : MCRichText_Keybind(Kb->Str, Translate)) MCHC_AddRun(Out, Evs, Eff, KR.Text); // the resolved component is a literal, so its runs keep Eff
			return;
		}
		if (const FNbtTag* Sc = Contents.Find(TEXT("score")); Sc && Sc->Type == ENbtType::Compound) return; // ScoreContents has no visitUnbounded override: the ComponentContents.java:8-14 default draws nothing client-side (the server resolves the score before sending, ScoreContents.java:59-86)
		if (const FNbtTag* Sel = Contents.Find(TEXT("selector")); Sel && Sel->Type == ENbtType::String)
		{
			MCHC_AddRun(Out, Evs, Eff, Sel->Str);
			return;
		}
		if (const FNbtTag* Nbt = Contents.Find(TEXT("nbt")); Nbt && Nbt->Type == ENbtType::String) return; // NbtContents has no visit override either: draws nothing client-side
		// ObjectContents, last in bootstrap order (ComponentSerialization.java:122); the contents to run text lives in MCRichText_ObjectContents (MCRichText.cpp), shared with the plain reader. Java's client visit emits one '\uFFFC' placeholder in the object font (ObjectContents.java:19,47-49); the picture rides after the char and MCGuiDraw.cpp's Text op draws it 8x8.
		FString ObjTxt; bool bResolved = false;
		if (MCRichText_ObjectContents(Contents, ObjTxt, bResolved))
		{
			// ObjectContents.java:33-49 resolve(): the validated object emits the placeholder run, a failed one the "fallback" component (ObjectContents.java:22) or defaultFallback. The run's click/hover events stay on Eff like every other run.
			if (bResolved) MCHC_AddRun(Out, Evs, Eff, ObjTxt);
			else if (const FNbtTag* Fb = Contents.Find(TEXT("fallback"))) MCHC_ComponentRuns(*Fb, Eff, Out, Evs, Translate, Depth + 1);
			else if (!ObjTxt.IsEmpty()) MCHC_AddRun(Out, Evs, Eff, ObjTxt);
		}
	}

	// MC_ComponentRuns (MCRichText.cpp:254-280) verbatim with the events threaded.
	static void MCHC_ComponentRuns(const FNbtTag& Tag, const FMCStyle2& Parent, FMCRichText& Out, TArray<FMCChatRunEv>& Evs, TFunctionRef<FString(const FString&, const FString&)> Translate, int32 Depth)
	{
		if (Depth > 16) return; // guard against runaway nesting
		switch (Tag.Type)
		{
		case ENbtType::String:
			MCHC_AddRun(Out, Evs, Parent, Tag.Str);
			break;
		case ENbtType::List:
			for (const auto& El : Tag.List) if (El) MCHC_ComponentRuns(*El, Parent, Out, Evs, Translate, Depth + 1);
			break;
		case ENbtType::Compound:
		{
			const FMCStyle2 Eff = MCHC_ApplyTo(Parent, MCHC_ReadStyle(Tag, Translate, Depth));
			const FNbtTag* Contents = Tag.Find(TEXT("contents")); MCHC_ContentsRuns(Contents ? *Contents : Tag, Eff, Out, Evs, Translate, Depth + 1);
			if (const FNbtTag* Extra = Tag.Find(TEXT("extra")))
			{
				if (Extra->Type == ENbtType::List) { for (const auto& El : Extra->List) if (El) MCHC_ComponentRuns(*El, Eff, Out, Evs, Translate, Depth + 1); }
				else if (Extra->Type == ENbtType::String) MCHC_AddRun(Out, Evs, Eff, Extra->Str);
			}
			break;
		}
		default:
			break;
		}
	}

	// GMCChatRunEvents is consumed only when it belongs to the runs handed over: same count and same per-run text. A direct
	// MCRichText_FromNbt caller (e.g. the recipe book, MCConnection.cpp:1606) leaves the events stale for the next chat add.
	TArray<FMCChatRunEv> MCHC_MatchEvs(const FMCRichText& Text)
	{
		if (GMCChatRunEvents.Num() != Text.Num()) return TArray<FMCChatRunEv>();
		for (int32 i = 0; i < Text.Num(); ++i) if (Text[i].Text != GMCChatRunEvents[i].RunText) return TArray<FMCChatRunEv>();
		return GMCChatRunEvents;
	}

	// Q509: capture every parse into GMCBookEvRing (newest last, capped at 1024). Book pages are parsed by
	// MCConnection.cpp:2341 but only the runs land in Ext.Pages (MCHudState.h:74); MCBookScreen re-matches them from the ring.
	void MCHC_RingEvs() { if (!GMCChatRunEvents.ContainsByPredicate([](const FMCChatRunEv& E) { return E.Click != 0 || E.Hover != 0; })) return; /* plain text needs no entry, so chat and signs do not push books out */ GMCBookEvRing.Add(GMCChatRunEvents); if (GMCBookEvRing.Num() > 1024) GMCBookEvRing.RemoveAt(0); }

	// SplitNewlines (:39-48) with parallel events: every output run inherits its source run's event; Out holds one event array per output line.
	TArray<FMCRichText> MCHC_SplitNewlines(const FMCRichText& T, const TArray<FMCChatRunEv>& In, TArray<TArray<FMCChatRunEv>>& Out)
	{
		TArray<FMCRichText> R; R.AddDefaulted(); Out.AddDefaulted();
		for (int32 i = 0; i < T.Num(); ++i)
		{
			const FMCTextRun& Run = T[i];
			const FMCChatRunEv& E = In.IsValidIndex(i) ? In[i] : FMCChatRunEv();
			TArray<FString> Parts; Run.Text.ParseIntoArray(Parts, TEXT("\n"), false);
			for (int32 p = 0; p < Parts.Num(); ++p)
			{
				if (p) { R.AddDefaulted(); Out.AddDefaulted(); }
				if (Parts[p].IsEmpty()) continue;
				FMCTextRun N = Run; N.Text = Parts[p]; R.Last().Add(N);
				FMCChatRunEv NE = E; NE.RunText = Parts[p]; Out.Last().Add(MoveTemp(NE));
			}
		}
		return R;
	}

	// ---- MCEditBox.cpp duplicates (the file's helpers are file-local there; unity build would collide) ----
	int32 MCHC_InnerWidth(const FMCEditBox& B) { return B.bBordered ? B.W - 8 : B.W; } // EditBox.java:627-629 (MCEditBox.cpp:14)
	int32 MCHC_Width(const FMCEditBox& B, const FString& S) { return B.Width ? B.Width(S) : MCGui_Width(MCPlainText(S)); } // MCEditBox.cpp:22
	bool MCHC_IsAllowedChar(TCHAR C) { return C != 167 && C >= 32 && C != 127; } // StringUtil.java:62-64 (MCEditBox.cpp:25)
	FString MCHC_FilterText(const FString& In) // StringUtil.filterText, multiline = false (MCEditBox.cpp:28-33)
	{
		FString Out;
		for (int32 i = 0; i < In.Len(); ++i) if (MCHC_IsAllowedChar(In[i])) Out.AppendChar(In[i]);
		return Out;
	}
	bool MCHC_IsHigh(TCHAR C) { return C >= 0xD800 && C <= 0xDBFF; } // MCEditBox.cpp:36
	bool MCHC_IsLow(TCHAR C) { return C >= 0xDC00 && C <= 0xDFFF; }  // MCEditBox.cpp:37
	int32 MCHC_HeadIndex(const FMCEditBox& B, const FString& S, int32 MaxWidth) // StringSplitter.java:59-67 (MCEditBox.cpp:41-53)
	{
		float W = (float)MaxWidth;
		int32 Pos = 0;
		for (int32 i = 0; i < S.Len();)
		{
			const int32 Count = (MCHC_IsHigh(S[i]) && i + 1 < S.Len() && MCHC_IsLow(S[i + 1])) ? 2 : 1;
			W -= (float)MCHC_Width(B, S.Mid(i, Count));
			if (W >= 0.0F) { Pos = i + Count; i += Count; }
			else break;
		}
		return Pos;
	}
	FString MCHC_HeadByWidth(const FMCEditBox& B, const FString& S, int32 MaxWidth) { return S.Left(MCHC_HeadIndex(B, S, MaxWidth)); } // MCEditBox.cpp:56
	FString MCHC_TailByWidth(const FMCEditBox& B, const FString& S, int32 MaxWidth) // StringSplitter.java:69-82 (MCEditBox.cpp:60-74)
	{
		float Cur = 0.0F;
		int32 Result = S.Len();
		for (int32 i = S.Len(); i > 0;)
		{
			int32 Start = i - 1;
			if (Start > 0 && MCHC_IsLow(S[Start]) && MCHC_IsHigh(S[Start - 1])) --Start;
			Cur += (float)MCHC_Width(B, S.Mid(Start, i - Start));
			if (Cur > (float)MaxWidth) break;
			Result = Start;
			i = Start;
		}
		return S.Mid(Result);
	}
	void MCHC_ScrollTo(FMCEditBox& B, int32 Pos) // EditBox.java:636-654 (MCEditBox.cpp:77-87)
	{
		B.DisplayPos = FMath::Min(B.DisplayPos, B.Value.Len());
		const int32 InnerWidth = MCHC_InnerWidth(B);
		const FString Displayed = MCHC_HeadByWidth(B, B.Value.Mid(B.DisplayPos), InnerWidth);
		const int32 LastPos = Displayed.Len() + B.DisplayPos;
		if (Pos == B.DisplayPos) B.DisplayPos -= MCHC_TailByWidth(B, B.Value, InnerWidth).Len();
		if (Pos > LastPos) B.DisplayPos += Pos - LastPos;
		else if (Pos <= B.DisplayPos) B.DisplayPos = B.DisplayPos - (B.DisplayPos - Pos);
		B.DisplayPos = FMath::Clamp(B.DisplayPos, 0, B.Value.Len());
	}
	void MCHC_SetCursorPosition(FMCEditBox& B, int32 Pos) // EditBox.java:271-274 (MCEditBox.cpp:90-94)
	{
		B.Cursor = FMath::Clamp(Pos, 0, B.Value.Len());
		MCHC_ScrollTo(B, B.Cursor);
	}
	void MCHC_SetHighlightPos(FMCEditBox& B, int32 Pos) // EditBox.java:631-634 (MCEditBox.cpp:97-101)
	{
		B.Highlight = FMath::Clamp(Pos, 0, B.Value.Len());
		MCHC_ScrollTo(B, B.Highlight);
	}
	// EditBox.insertText (EditBox.java:143-167, MCEditBox.cpp:177-198): the shift-click insertion path (ChatScreen.insertText :246-253 replace = false).
	void MCHC_InsertBoxText(FMCEditBox& B, const FString& Input)
	{
		const int32 Start = FMath::Min(B.Cursor, B.Highlight); // :144
		const int32 End = FMath::Max(B.Cursor, B.Highlight);   // :145
		int32 MaxInsertionLength = B.MaxLength - B.Value.Len() - (Start - End); // :146
		if (MaxInsertionLength <= 0) return; // :147
		FString Text = MCHC_FilterText(Input); // :148
		int32 InsertionLength = Text.Len(); // :149
		if (MaxInsertionLength < InsertionLength) // :150
		{
			if (MCHC_IsHigh(Text[MaxInsertionLength - 1])) --MaxInsertionLength; // :151-153
			Text = Text.Left(MaxInsertionLength); // :155
			InsertionLength = MaxInsertionLength; // :156
		}
		B.Value = B.Value.Left(Start) + Text + B.Value.Mid(End); // :159-161
		MCHC_SetCursorPosition(B, Start + InsertionLength); // :162
		MCHC_SetHighlightPos(B, B.Cursor); // :163
	}

	// MCDItemId (MCDialogLayout.cpp:26-31): the show_item "id" to the wire id via MCItemIcons::GItemNames.
	int32 MCHC_ItemId(const FString& Name)
	{
		const FString Path = Name.StartsWith(TEXT("minecraft:")) ? Name.Mid(10) : Name;
		for (int32 i = 0; i < (int32)UE_ARRAY_COUNT(MCItemIcons::GItemNames); ++i) if (FString(MCItemIcons::GItemNames[i]) == Path) return i;
		return -1;
	}

	// Q402: bundle picture for the show_item hover (GuiGraphicsExtractor passes getTooltipImage, BundleItem.java:242-247).
	// Weight fraction helpers, duplicates of MCScreenWidget.cpp:296-322 (unique names for the unity build).
	void MCHCHBundleAddFraction(int64& AN, int64& AD, int64 BN, int64 BD)
	{
		AN *= BD; BN *= AD; AN += BN; AD *= BD;
		int64 A = AN < 0 ? -AN : AN, B = AD < 0 ? -AD : AD;
		while (B != 0) { const int64 T = A % B; A = B; B = T; }
		if (A > 1) { AN /= A; AD /= A; } // Fraction.add reduces by gcd (:89-96)
	}
	// BundleContents.getWeight (:73-81) + computeContentWeight (:54-71): nested bundle = nested weight + 1/16 (:74-77)
	// times count; plain stack = Count * 1/maxStackSize (bees weighs ONE, :79-80), times count (:64).
	void MCHCHBundleEntryWeight(const FMCHudState::FMCBundleSlotEntry& E, int64& Num, int64& Den)
	{
		if (MCItemModels::NameOf(E.ItemId).EndsWith(TEXT("bundle")))
		{
			int64 NN = 0, ND = 1;
			for (const FMCHudState::FMCBundleSlotEntry& NE : E.Nested) MCHCHBundleEntryWeight(NE, NN, ND);
			MCHCHBundleAddFraction(NN, ND, 1, 16); // :76 nestedWeight.add(BUNDLE_IN_BUNDLE_WEIGHT)
			MCHCHBundleAddFraction(Num, Den, NN * E.Count, ND); // :64
		}
		else
		{
			const int64 Denom = E.bBees ? 1 : FMath::Max(1, MCItem_MaxStack(E.ItemId)); // :79-80
			MCHCHBundleAddFraction(Num, Den, E.Count, Denom); // :64
		}
	}
	// The hover template's components compound -> bundle_contents entries. Wire NBT keys carry or omit the
	// namespace depending on the sender, so both spellings are tried. Entry = ItemStackTemplate shape
	// (ItemStackTemplate.java:21-28): "id" String required, "count" optional Int default 1, "components" optional.
	void MCHCHBundleReadEntries(const FNbtTag& Comps, TArray<FMCHudState::FMCBundleSlotEntry>& Out)
	{
		if (Comps.Type != ENbtType::Compound) return;
		const FNbtTag* List = Comps.Find(TEXT("minecraft:bundle_contents"));
		if (!List) List = Comps.Find(TEXT("bundle_contents"));
		if (!List || List->Type != ENbtType::List) return;
		for (const TUniquePtr<FNbtTag>& P : List->List)
		{
			if (!P || P->Type != ENbtType::Compound) continue;
			const FNbtTag* Id = P->Find(TEXT("id"));
			if (!Id || Id->Type != ENbtType::String) continue;
			const int32 ItemId = MCHC_ItemId(Id->Str);
			if (ItemId < 0) continue; // unknown template id = the entry cannot be drawn or weighed
			FMCHudState::FMCBundleSlotEntry E;
			E.ItemId = ItemId;
			const FNbtTag* Cnt = P->Find(TEXT("count"));
			E.Count = (Cnt && Cnt->Type == ENbtType::Int) ? Cnt->I : 1; // count optional, default 1 (ItemStackTemplate.java:24-25)
			if (const FNbtTag* Sub = P->Find(TEXT("components")))
			{
				const FNbtTag* Bees = Sub->Find(TEXT("minecraft:bees"));
				if (!Bees) Bees = Sub->Find(TEXT("bees"));
				E.bBees = Bees != nullptr; // non-empty bees component -> weight ONE (BundleContents.java:79-80)
				MCHCHBundleReadEntries(*Sub, E.Nested); // bundle-in-bundle (:74-77)
			}
			Out.Add(E);
		}
	}

	// MCDScreenHolder (MCGameScreens.cpp:25-39): the show_dialog holder — String = minecraft:dialog registry name (bare gets
	// the prefix), Compound = inline dialog (Dialog.java:20-22; ClickEvent.java:145-154).
	bool MCHC_ScreenHolder(const FNbtTag& Tag, FMCMCServerDialog& Out, UMCConnection* Conn)
	{
		const FMCRecipeBook::FRegistries* Regs = Conn ? &Conn->Registries : nullptr;
		if (Tag.Type == ENbtType::String)
		{
			if (!Conn) return false;
			const FString Name = Tag.Str.Contains(TEXT(":")) ? Tag.Str : TEXT("minecraft:") + Tag.Str;
			const TArray<TPair<FString, FNbtTag>>* Reg = Conn->Registries.Find(TEXT("minecraft:dialog"));
			if (!Reg) return false;
			for (const TPair<FString, FNbtTag>& KV : *Reg)
				if (KV.Key == Name) return FMCDialog::ParseDialog(KV.Value, Out, Regs, MCHud_Text);
			return false;
		}
		return FMCDialog::ParseDialog(Tag, Out, Regs, MCHud_Text);
	}

	// MCDTrimPrefix (MCDialogActions.cpp:10): Commands.trimOptionalPrefix strips one leading "/" (Commands.java:283-285).
	FString MCHC_TrimSlash(const FString& Cmd) { return Cmd.StartsWith(TEXT("/")) ? Cmd.Right(Cmd.Len() - 1) : Cmd; }

	// MCTextString with the object payloads folded away: Java's Component.getString on an object emits the '\uFFFC' char alone (ObjectContents.java:48), the picture payload after it is this port's encoding (MCRichText.cpp), so the log shows one char, not the words.
	FString MCHC_CollapseObjects(const FMCRichText& T)
	{
		FString S;
		for (const FMCTextRun& R : T)
		{
			int32 At = 0;
			while (At < R.Text.Len())
			{
				if (R.Text[At] == (TCHAR)0xFFFC) { S.AppendChar((TCHAR)0xFFFC); ++At; while (At < R.Text.Len() && R.Text[At] != (TCHAR)0xFFFC) ++At; } // the payload runs to the next placeholder or the run end, as EachObjChar (MCGuiDraw.cpp:256) reads it
				else { S.AppendChar(R.Text[At]); ++At; }
			}
		}
		return S;
	}

	// ---- the restrictions screen (ChatScreen.java:232-236 GO_TO_RESTRICTIONS_SCREEN) ----
	FMCRestrictionsScreen GRestrictions;
	bool bRestrictionsOpen = false;
	void MCHC_OpenRestrictions()
	{
		GRestrictions = FMCRestrictionsScreen();
		const int32 Vis = (int32)GMCOptions.Get(TEXT("chatVisibility")); // FULL 0, SYSTEM 1, HIDDEN 2: computeChatAbilities (Minecraft.java:2503-2510)
		GRestrictions.Rows.Reset();
		if (Vis != 0)                                                                                                     // the option restriction is added for SYSTEM and HIDDEN (Minecraft.java:2505-2508)
		{
			FMCRestrictionsScreen::FRow R;                                                                                  // one restrictions() entry (RS:46-62)
			R.Display = MCPlainText(MCLang(Vis == 2 ? TEXT("chat_restriction.chat_and_commands_disabled_by_options") : TEXT("chat_restriction.chat_disabled_by_options"))); // the display (ChatRestriction.java:17, :25)
			if (R.Display.Num()) { R.Display[0].bBold = true; R.Display[0].bHasColor = true; R.Display[0].Color = MCHC_Red; } // mergeStyles(BOLD, RED) applied at build (RS:51)
			R.ActionTitle = MCPlainText(MCLang(TEXT("chat_restriction.chat_disabled_by_options.action")));                  // GO_TO_CHAT_SETTINGS title (ChatRestriction.java:77-79)
			R.bHasAction = true;                                                                                            // Optional.of(action) (ChatRestriction.java:17, :25); DISABLED_BY_LAUNCHER/PROFILE are account-based and not computed here
			GRestrictions.Rows.Add(MoveTemp(R));
		}
		GRestrictions.bHasAnyRestrictions = Vis != 0;   // hasAnyRestrictions(): the restriction set is non-empty (ChatAbilities.java:45-47) -> the 10x10 spacer (RS:64-66)
		// joinLines of the four statuses (RS:68-73). disablePlayerMessages drops SEND_MESSAGES + RECEIVE_PLAYER_MESSAGES (ChatRestriction.java:60-63),
		// disableCommands drops SEND_COMMANDS + RECEIVE_SYSTEM_MESSAGES (:65-68); HIDDEN runs both (ChatRestriction.java:20-23).
		// GREEN 0x55FF55 = 5635925, RED MCHC_Red 0xFF5555 (:90); allowChatOnlyWithFriend is account-based and false here (RS:100-109).
		static const TCHAR* Keys[] = { TEXT("restrictions_screen.permission.send_messages"), TEXT("restrictions_screen.permission.send_commands"), TEXT("restrictions_screen.permission.receive_system_messages"), TEXT("restrictions_screen.permission.receive_player_messages") };
		const bool bAllowed[4] = { Vis == 0, Vis != 2, Vis != 2, Vis == 0 }; // canSendMessages/canReceivePlayerMessages == FULL, canSendCommands/canReceiveSystemMessages != HIDDEN (MCMC_* helpers, MCHudChat.h:17-20)
		FMCRichText Perm;
		for (int32 i = 0; i < 4; ++i)
		{
			FMCTextRun R; R.Text = MCLang(*(FString::Printf(TEXT("%s.%s"), Keys[i], bAllowed[i] ? TEXT("allowed") : TEXT("denied")))) + (i < 3 ? FString(TEXT("\n")) : FString()); // createPermissionStatus (RS:93-98)
			R.bHasColor = true; R.Color = bAllowed[i] ? 5635925 : MCHC_Red; Perm.Add(R);
		}
		GRestrictions.PermissionStatus = MoveTemp(Perm);
		GRestrictions.Back = []() { bRestrictionsOpen = false; }; // onClose -> setScreen(previousScreen) (RS:88, :112-114)
		GRestrictions.OpenSettings = []() { GMCGameScreens.OpenLinkConfirm(TEXT("https://aka.ms/MinecraftJavaXboxPrivacyAndSafety")); }; // PrivacyConfirmLinkScreen.confirmLinkNow (RS:86; CommonLinks.java:25)
		GRestrictions.RunRowAction = [](int32) // ChatRestriction.java:77-80
		{
			bRestrictionsOpen = false;          // this screen is replaced like the chat screen behind it
			MCMenu_CloseChat();                 // the chat screen goes with it (MCMainMenu.cpp:2262)
			GMCGameScreens.Close(); GMCGameScreens.Open(FMCGameScreens::EKind::Options);
			GMCGameScreens.Options.Open(FMCOptionsScreens::EPage::Chat); // the chat options page directly (MCGameScreens.cpp:138 opens Main, Open re-pages)
		};
		GRestrictions.Open(GMCGameScreens.OptGuiW, GMCGameScreens.OptGuiH); // a Screen's width/height are the gui size (Screen.java:711-713; OptGuiW/H stored at MCGameScreens.cpp:407)
		bRestrictionsOpen = true;
	}

	FString GChatInitial; // ChatScreen.initial (:35): synced from the input after a handled click (:207); Close saves Box.Value, which :104 keeps identical anyway

	// ComponentRenderUtils.clipText (ComponentRenderUtils.java:38-41) as MCWidgets.cpp:198-227 does it: the widest run prefix that fits
	// maxWidth - font.width(ELLIPSIS), then "..."; the restricted prompt uses it when the line is wider than maxWidth (ChatComponent.java:201-202).
	FMCRichText MCHC_ClipPrompt(const FMCRichText& T, const FMCGuiList& L, int32 MaxWidth)
	{
		const int32 Target = MaxWidth - L.WidthOf(MCPlainText(TEXT("..."))); // substrByWidth budget (CRU:39)
		FMCRichText Out; int32 Used = 0;
		for (const FMCTextRun& Run : T)
		{
			if (Used >= Target) break;
			FMCRichText OneRun{ Run };
			const int32 RunWidth = L.WidthOf(OneRun);
			if (Used + RunWidth <= Target) { Out.Add(Run); Used += RunWidth; continue; } // the whole run fits
			FMCRichText Part{ Run }; FString Kept;                                       // cut inside the run: the longest character prefix that fits (font.substrByWidth)
			for (int32 i = 1; i <= Run.Text.Len(); ++i)
			{
				FMCRichText Probe{ Run }; Probe[0].Text = Run.Text.Left(i);
				if (Used + L.WidthOf(Probe) > Target) break;
				Kept = Run.Text.Left(i);
			}
			Part[0].Text = Kept; Out.Append(Part); break;
		}
		Out.Append(MCPlainText(TEXT("..."))); // composite(clippedText, ELLIPSIS) (CRU:40)
		return Out;
	}
}

// Q509: the four functions below moved out of the anonymous namespace so MCBookScreen.cpp can share them
// (MCHudChatShared.h declares them; the anon-namespace helpers they call stay visible here past the namespace's close).

// Re-align source events to MCGui_Split's output runs: each output run inherits the event of the source run holding its
// first character (MCGui_Split cuts runs at width boundaries, MCGuiDraw.cpp:342-360).
void MCHC_RealEv(const FMCRichText& Dst, const TArray<FMCChatRunEv>& Src, TArray<FMCChatRunEv>& Out, int32 C) // C: where Dst starts in the source's whole text
{
	int32 SrcStart = 0, R = 0;
	for (const FMCTextRun& T : Dst)
	{
		while (R < Src.Num() && SrcStart + Src[R].RunText.Len() <= C) { SrcStart += Src[R].RunText.Len(); ++R; }
		FMCChatRunEv E = R < Src.Num() ? Src[R] : FMCChatRunEv();
		E.RunText = T.Text;
		Out.Add(MoveTemp(E));
		C += T.Text.Len();
	}
}

// Q510: isValidCommand (SuggestionBox.java:149-151): no parse exceptions, the reader is fully consumed (trailing
// spaces skipped, as CommandDispatcher.parse's loop does) and the last parsed node is a real command — the packet's
// FLAG_EXECUTABLE (MCCommandTree.h:9) stands in for getLastChild().getCommand() != null.
namespace
{
	bool MCHC_IsValidCommand(const FMCCommandTree& Tree, const FMCParseResult& R, const FString& Cmd)
	{
		if (R.bHasError || R.Nodes.IsEmpty()) return false; // getExceptions().isEmpty(): an unknown word alone leaves none but StopPos short of the end (MCCommandParse.cpp:1119-1131)
		for (int32 i = R.StopPos; i < Cmd.Len(); ++i) if (Cmd[i] != TEXT(' ')) return false; // !getReader().canRead() after the spaces (SuggestionBox.java:150)
		const FMCParseNode& Last = R.Nodes.Last();
		return Tree.Nodes.IsValidIndex(Last.NodeIndex) && (Tree.Nodes[Last.NodeIndex].Flags & 4) != 0; // FLAG_EXECUTABLE (MCCommandTree.h:9)
	}
}

// Q510: ClientPacketListener.sendUnattendedCommand (:2502-2517), reached from the run_command click of the chat and
// the book (Screen.java:380-381 clickCommandAction) and the dialog run_command action (CPL:2622-2630): the command is
// verified against the tree first (SuggestionBox.verifyCommand :135-147), PARSE_ERRORS / PERMISSIONS_REQUIRED /
// SIGNATURE_REQUIRED open the ConfirmScreen (CPL:2508-2515), NO_ISSUES sends ServerboundChatCommandPacket straight
// (:2504-2506). The Java setScreen(screenAfterCommand) is a no-op here: the clicked screen is the open one and stays so.
void MCHC_SendUnattended(const FString& Command, UMCConnection* Conn)
{
	FMCParseResult Normal;
	GMC_ParseCommand(GMCCommandTree, Command, Normal, false); // normalContext = the player's permissions union ALLOW_RESTRICTED_COMMANDS (CPL:415)
	if (!MCHC_IsValidCommand(GMCCommandTree, Normal, Command))
	{
		GMCGameScreens.OpenCommandConfirm(Command, TEXT("multiplayer.confirm_command.parse_errors"), false, false, Conn); // CPL:2508-2509
		return;
	}
	bool bSigned = false;
	for (const FMCParseNode& N : Normal.Nodes)
		if (N.Kind == 2 && N.ArgTypeId == 33) { bSigned = true; break; } // SignableCommand.requiresSignature (SignableCommand.java:15-21): "message" (type id 33, SerializableArgumentTypes.java:64) is the only SignedArgument
	if (bSigned)
	{
		// screenAfterCommand is null only for a book click (BookViewScreen.java:277); the chat click passes the chat
		// screen (Screen.java:283) and the dialog the active screen (CPL:2622-2630). GMCChatOpen / the open Kind say which.
		const bool bCanOpenChat = !GMCChatOpen && GMCGameScreens.Kind != FMCGameScreens::EKind::Dialog && MCMC_CanSendChatCommands(); // canOpenChatScreen (CPL:2548): player.chatAbilities().canSendCommands()
		GMCGameScreens.OpenCommandConfirm(Command, TEXT("multiplayer.confirm_command.signature_required"), true, bCanOpenChat, Conn); // CPL:2514-2515
		return;
	}
	// restrictedSuggestionsProvider = PermissionSet.NO_PERMISSIONS (CPL:416): the tree copy drops every restricted
	// child (FLAG_RESTRICTED, MCCommandTree.h:10) where Java's canUse would fail on it.
	FMCCommandTree Pruned = GMCCommandTree;
	for (FMCCommandNode& N : Pruned.Nodes)
		N.Children.RemoveAll([&Pruned](int32 Id) { return Pruned.Nodes.IsValidIndex(Id) && (Pruned.Nodes[Id].Flags & 32) != 0; });
	FMCParseResult Restricted;
	GMC_ParseCommand(Pruned, Command, Restricted, false);
	if (!MCHC_IsValidCommand(Pruned, Restricted, Command))
	{
		GMCGameScreens.OpenCommandConfirm(Command, TEXT("multiplayer.confirm_command.permissions_required"), false, false, Conn); // CPL:2511-2512
		return;
	}
	if (GMCHud.bBookOpen) GMCHud.CloseBook(); // a book click passes screenAfterCommand null (BookViewScreen.java:277)
	if (Conn) Conn->SendChatCommand(Command, true); // NO_ISSUES (:2504-2506)
}

// Screen.defaultHandleGameClickEvent (Screen.java:269-297) + defaultHandleClickEvent (:299-358) + clickUrlAction (:360-378),
// reached from ChatScreen.java:236-237 and BookViewScreen.java:279-281 (BVS.handleClickEvent's default case) for every
// event that is not one of the two internal custom ids.
void MCHC_DispatchClick(const FMCChatRunEv& E, FMCEditBox& Box, UMCConnection* Conn)
{
	switch (E.Click)
	{
	case 1: MCHC_SendUnattended(MCHC_TrimSlash(E.Command), Conn); break; // RunCommand -> clickCommandAction -> sendUnattendedCommand(Commands.trimOptionalPrefix(command)) (Screen.java:272-284, :380-381; ClientPacketListener.java:2502-2517)
	case 2: // SuggestCommand (:319-335): insertText(command, true) -> ChatScreen.insertText replace (:246-253) -> input.setValue
		Box.Value = E.Command.Left(Box.MaxLength); Box.DisplayPos = 0; Box.Cursor = Box.Highlight = 0;
		{ FString Clip; Box.Key(1073741901, false, false, Clip); } // the end key, as FMCChat::SetValue does
		break;
	case 3: GMCGameScreens.OpenLinkConfirm(E.Url); break; // OpenUrl -> clickUrlAction (:301-314): chatLinks off does nothing, prompt on -> ConfirmLinkScreen, else openUri straight
	case 4: FPlatformProcess::ExploreFolder(*E.FilePath); break; // OpenFile -> Blaze3D.openPath (:315-318)
	case 5: { FMCMCServerDialog Sub; if (E.bHasDialog && Conn && MCHC_ScreenHolder(E.Dialog, Sub, Conn)) GMCGameScreens.ShowDialog(MoveTemp(Sub)); } break; // ShowDialog -> connection.showDialog(dialog.dialog(), activeScreen) (:285-287)
	case 6: if (Conn) { FMCWriter W; FMCDialog::WriteCustomClick(W, E.CustomId, E.bHasPayload ? &E.Payload : nullptr); Conn->SendPlayPacket(Conn->IsInPlay() ? 0x44 : MC264::CFG_SB_CUSTOM_CLICK_ACTION, W.Data); } break; // Custom -> ServerboundCustomClickActionPacket(id, payload) (:288-293); the setScreen(activeScreen) there is a no-op, this screen is already active
	default: UE_LOG(LogMCUnreal, Error, TEXT("Don't know how to handle chat click event %d (change_page included: defaultHandleClickEvent has no case for it)"), (int32)E.Click); break; // default -> LOGGER.error (:350-352)
	}
}

// Q509: the run under the mouse on one drawn line. Walks the runs from BaseX accumulating MCGui_WidthF per run measured
// on its own (like font.width(run.text())); when MY sits in the half-open band [BaseY, BaseY + H) and MX in a run's rect,
// returns the run index and stores Evs[ri] in OutEv, else -1. A clickable run asks the pointing hand
// (ActiveTextCollector.accept sets clickableTextStyle, GuiGraphicsExtractor.java:1431-1433; extractDeferredElements
// requests POINTING_HAND for it :1292-1294). Was FMCChat::Draw's scan loop (:1192-1217), shared with the book screen.
int32 MCHC_RunUnder(double MX, double MY, double BaseX, double BaseY, int32 H, const FMCRichText& Line, const TArray<FMCChatRunEv>& Evs, FMCChatRunEv& OutEv)
{
	if (MY < BaseY || MY >= BaseY + (double)H) return -1; // ActiveTextCollector.isPointInRectangle, half-open (:685-687)
	double X = BaseX;
	for (int32 ri = 0; ri < Line.Num(); ++ri)
	{
		const FMCRichText OneRun = { Line[ri] }; // WidthF takes a component; the run measured on its own, like font.width(run.text())
		const double Wd = (double)MCGui_WidthF(OneRun);
		if (MX >= X && MX < X + Wd)
		{
			if (Evs.IsValidIndex(ri)) OutEv = Evs[ri];
			if (Evs.IsValidIndex(ri) && Evs[ri].Click != 0) MCGui_RequestCursor(EMCCursor::PointingHand); // Q455: clickable text asks the hand (GuiGraphicsExtractor.java:1292-1294)
			return ri;
		}
		X += Wd;
	}
	return -1;
}

// Q509: the show_text/show_item/show_entity hover tooltip of a hovered run (GuiGraphicsExtractor.componentHoverEffect
// :1308-1355). Was FMCChat::Draw's tip block (:1247-1296), shared with the book screen. Returns whether a tip was built;
// bBundle marks the show_item bundle picture for MCTooltip_DrawBundle (BundleItem.java:242-247).
bool MCHC_HoverTip(const FMCChatRunEv& HoverEv, int32 GuiW, TArray<FMCRichText>& Tip, int32& TipTitleLines, FMCBundleView& BundleView, bool& bBundle)
{
	if (HoverEv.Hover == 1)                                                                        // ShowText (:1339-1350)
	{
		MCGui_Split(HoverEv.HoverText, FMath::Max(GuiW / 2, 200), Tip);                             // font.split(text, Math.max(guiWidth() / 2, 200)) (:1350)
		return true;
	}
	if (HoverEv.Hover == 2 && MCHC_ItemId(HoverEv.ItemId) >= 0)                                     // ShowItem (:1313-1337): the item tooltip of the template's stack
	{
		const bool bAdvanced = GMCOptions.Get(TEXT("advancedItemTooltips")) != 0.0;                 // Options.java advancedItemTooltips
		auto RegName = [](const TCHAR* Registry, int32 Id) -> FString
		{
			return GMCHud.Chat.Conn ? GMCHud.Chat.Conn->EntityStore.ResolveRegistryName(Registry, Id) : FString(); // MCEntityStore.h:143
		};
		FMCHudState::FSlot S; S.Count = HoverEv.ItemCount; S.ItemId = MCHC_ItemId(HoverEv.ItemId);  // ItemStackTemplate -> the tooltip's stack
		// Q402: bundle picture — Java passes getTooltipImage for every bundle (BundleItem.java:242-247); the
		// entries come from the hover's own components, Selected stays NO_SELECTED_ITEM_INDEX (-1, BundleContents.java:38).
		bBundle = MCItemModels::NameOf(S.ItemId).EndsWith(TEXT("bundle"));
		if (bBundle)
		{
			TArray<FMCHudState::FMCBundleSlotEntry> Entries;
			MCHCHBundleReadEntries(HoverEv.ItemComponents, Entries);
			for (const FMCHudState::FMCBundleSlotEntry& BE : Entries) BundleView.Items.Add(TPair<int32, int32>(BE.ItemId, BE.Count));
			int64 BundleWNum = 0, BundleWDen = 1;
			for (const FMCHudState::FMCBundleSlotEntry& BE : Entries) MCHCHBundleEntryWeight(BE, BundleWNum, BundleWDen);
			BundleView.WeightNum = (int32)BundleWNum; BundleView.WeightDen = (int32)BundleWDen;
		}
		const TArray<FMCRichText> RawLines = MCItemTooltip_Lines(S, bAdvanced, false, RegName);    // getTooltipFromItem lines
		TArray<FMCRichText> Out;
		for (const FMCRichText& RawLine : RawLines)
		{
			TArray<FMCRichText> W;
			MCGui_SplitLine(RawLine, 170, W);                                                           // Tooltip.splitTooltip (:148-150)
			if (!TipTitleLines) TipTitleLines = W.Num();                                            // linesBeforeExtraSpace = wrapped title lines (Tooltip.java:81,:92-99)
			Out.Append(MoveTemp(W));
		}
		if (Out.Num()) { Tip = MoveTemp(Out); return true; }
		return false;
	}
	if (HoverEv.Hover == 3 && GMCOptions.Get(TEXT("advancedItemTooltips")) != 0.0)                  // ShowEntity only with advanced tooltips (:1341-1344)
	{
		Tip.Reset();
		if (HoverEv.bHasEntityName) Tip.Add(HoverEv.EntityName);                                      // HoverEv is const: copy instead of move                          // getTooltipLines (HoverEvent.java:84-93): name, type, uuid
		FMCTextRun TR;
		const FString Path = HoverEv.EntityId.StartsWith(TEXT("minecraft:")) ? HoverEv.EntityId.Mid(10) : HoverEv.EntityId;
		TR.Text = MCLang(TEXT("gui.entity_tooltip.type")).Replace(TEXT("%s"), *MCLang(*FString::Printf(TEXT("entity.minecraft.%s"), *Path))); // translatable("gui.entity_tooltip.type", type description) (:89-91)
		Tip.Add(FMCRichText{ TR });                                                                 // getTooltipLines is List<Component>: one component (one run) per line
		FMCTextRun UR; UR.Text = HoverEv.EntityUuid; Tip.Add(FMCRichText{ UR });                    // literal(uuid.toString()) (:92)
		return true;                                                                                // no split: setComponentTooltipForNextFrame (:1343)
	}
	return false;
}

// MCRichText_FromNbt (MCRichText.cpp:282-290) with the Style event keys: GMCChatRunEvents ends up parallel to the returned runs.
FMCRichText MCHudChat_ParseNbt2(const FNbtTag& Tag, TFunctionRef<FString(const FString& Key, const FString& Fallback)> Translate)
{
	FMCRichText Out; TArray<FMCChatRunEv> Evs;
	MCHC_ComponentRuns(Tag, FMCStyle2(), Out, Evs, Translate, 0); // top-level parent style is Style.EMPTY (Style.java:16)
	// Font and StringSplitter read every piece through StringDecomposer.iterateFormatted: section-sign codes style their own piece.
	bool bCodes = false; for (const FMCTextRun& R : Out) bCodes |= R.Text.Contains(TEXT("\u00A7")); if (!bCodes) { GMCChatRunEvents = MoveTemp(Evs); MCHC_RingEvs(); return Out; } // Q509: ring captured before GMCChatRunEvents is reused by the next parse
	FMCRichText Styled; TArray<FMCChatRunEv> SEvs;
	for (int32 i = 0; i < Out.Num(); ++i)
	{
		const FMCTextRun& R = Out[i];
		FMCRichText Part = MCRichText_FromLegacy(R.Text, R);
		for (FMCTextRun& Q : Part)
		{
			FMCTextRun Full = R; Full.Text = MoveTemp(Q.Text); Full.bHasColor = Q.bHasColor; Full.Color = Q.Color; Full.bBold = Q.bBold; Full.bItalic = Q.bItalic; Full.bUnderlined = Q.bUnderlined; Full.bStrikethrough = Q.bStrikethrough; Full.bObfuscated = Q.bObfuscated;
			Styled.Add(MoveTemp(Full));
			FMCChatRunEv E = Evs[i]; E.RunText = Full.Text; SEvs.Add(MoveTemp(E)); // the legacy pieces keep the run's events
		}
	}
	GMCChatRunEvents = MoveTemp(SEvs);
	MCHC_RingEvs(); // Q509: ring captured before GMCChatRunEvents is reused by the next parse
	return Styled;
}

void MCHudChat_Enqueue(const FMCRichText& Text, uint8 Tag, const TArray<uint8>& Sig, const FString& Original, TSharedPtr<FMCLoggedMessage> Log, const FString& Narration)
{
	// ChatListener.handleMessage (:83-89): queue while options.chat.delay > 0 (setMessageDelay, Gui.java:90), else show at once
	FMCChatQueueEntry M; M.Text = Text; M.Sig = Sig; M.Tag = Tag; M.Original = Original; M.Evs = MCHC_MatchEvs(Text); // capture the parsed events while GMCChatRunEvents is still this component's
	if (!Log && Tag == FMCChat::System + 1) Log = MCHC_SystemLog(Text); // handleDisguisedChatMessage (:141)
	if (!Log && Sig.Num() && GMCSignedChat.Checked && GMCSignedChat.Checked->Sig == Sig) // the packet handler gave no log entry: the message that was verified just now, with its signed text
	{
		Log = GMCSignedChat.Checked; Log->Trust = Tag == FMCChat::Modified ? 1 : Tag == FMCChat::NotSecure ? 2 : 0; if (!Log->Content.Num()) Log->Content = MCPlainText(Log->Signed);
		if (Log->Name.IsEmpty()) if (const FMCTabList::FEntry* E = GMCHud.Tab.Find(Log->Sender)) Log->Name = E->Name;
	}
	M.Log = Log; M.Narration = Narration;
	if ((int64)(GMCOptions.Get(TEXT("chatDelay")) * 1000.0) > 0) GChatListener.Queue.Add(MoveTemp(M));
	else MCHudChat_Show(M);
}

void MCHudChat_Tick()
{
	// setMessageDelay (ChatListener.java:56-63): dropping to 0 flushes; reading the option every tick matches Gui.java:90 + Options.java:410.
	// tick's isPaused branch (:36-39): with the pause menu of the own world open the queue waits, previousMessageTime += 50 a tick.
	const int64 Delay = (int64)(GMCOptions.Get(TEXT("chatDelay")) * 1000.0);
	if (Delay == 0 && GChatListener.DelayMs > 0) MCHudChat_Flush(); // dropping to 0 flushes whatever is queued
	GChatListener.DelayMs = Delay;
	// EditBox.java:415-418 onDrag: mouseDragged with the left button (MouseHandler.java:303, AbstractWidget.java:154-161)
	// -> moveCursorTo(findClickedPositionInText(event), true) = FMCEditBox::Drag; the per-frame poll stands in for the drag events, which have no port equivalent.
	if (MCChatTakesInput())
	{
		UWorld* GameW = (GEngine && GEngine->GameViewport) ? GEngine->GameViewport->GetWorld() : nullptr; // MCWorldManager.cpp:1242 precedent
		APlayerController* PC = GEngine ? GEngine->GetFirstLocalPlayerController(GameW) : nullptr;
		if (!PC || !PC->IsInputKeyDown(EKeys::LeftMouseButton)) GChatBoxDrag = false; // the box itself follows the held mouse (FMCBoxInput::Dragged), only when it moves
	}
	if (Delay == 0) return;
	if (GMCGameScreens.Kind == FMCGameScreens::EKind::Pause && GMCServerPacks.ServerKey == MCOwnWorldKey()) { GChatListener.PrevMs += 50; return; }
	if (ChatNowMs() >= GChatListener.PrevMs + Delay && GChatListener.Queue.Num()) // :47
	{
		// :48-51 do/poll/accept: poll past entries whose handler rejects. Both queued kinds re-check canReceivePlayerMessages at accept
		// time (ChatListener.java:170 player, :137 disguised), so toggling chatVisibility during the delay drops them; :50 shows one accepted per tick
		while (GChatListener.Queue.Num())
		{
			const FMCChatQueueEntry M = GChatListener.Queue[0]; GChatListener.Queue.RemoveAt(0);
			if (MCHudChat_Accept(M)) break;
		}
	}
}

void MCHudChat_Flush()
{
	for (const FMCChatQueueEntry& M : GChatListener.Queue) MCHudChat_Accept(M); // flushQueue (:73-77): forEach accept; the handler re-checks canReceivePlayerMessages (ChatListener.java:170, :137)
	GChatListener.Queue.Reset(); GChatListener.PrevMs = 0;
}

void MCHudChat_ExpandNext()
{
	if (GChatListener.Queue.Num()) { const FMCChatQueueEntry M = GChatListener.Queue[0]; GChatListener.Queue.RemoveAt(0); MCHudChat_Accept(M); } // acceptNextDelayedMessage (:65-67): remove().accept(); the handler re-checks canReceivePlayerMessages (ChatListener.java:170, :137)
}

void MCHudChat_SystemFromServer(const FMCRichText& Text) // the caller has asked hideMatchedNames and canReceiveSystemMessages (ChatListener.java:214-231)
{
	GCurSource = EMCMessageSource::SystemServer; GMCHud.Chat.Add(Text, FMCChat::System); GCurSource = EMCMessageSource::SystemClient; // addServerSystemMessage (ChatComponent.java:240-242)
	MCReport_Context().Log.Push(MCHC_SystemLog(Text)); // logSystemMessage (:224)
}

void FMCChat::AddRows(const FMsg& M)
{
	// GuiMessage.splitLines (GuiMessage.java:14-20) with maxWidth = floor(getWidth()/getScale()) (ChatComponent.java:268): the modified tag's 9px icon + 4 + 2 leaves the text narrower
	const int32 Max = FMath::FloorToInt(ChatWidthPx() / ChatScale()) - (M.Tag == Modified ? 15 : 0);
	// the modified tag's original content rides in Sig after the 256-byte signature (MCHudChat_Show); keep it per row for the tooltip
	FString Original; if (M.Sig.Num() > 256) { const int32 N = M.Sig.Num() - 256; Original = FString(FUTF8ToTCHAR(reinterpret_cast<const ANSICHAR*>(M.Sig.GetData()) + 256, N)); }
	const TArray<FMCChatRunEv>& MEvs = GCurMsgEvs; // this message's parsed events, parallel to its runs
	TArray<TArray<FMCChatRunEv>> PartEvs;           // per newline-split line
	const TArray<FMCRichText> Parts = MCHC_SplitNewlines(M.Text, MEvs, PartEvs);
	TArray<FMCRichText> Lines;
	TArray<TArray<FMCChatRunEv>> LineEvs; // parallel to Lines, per wrapped run
	for (int32 pi = 0; pi < Parts.Num(); ++pi)
	{
		TArray<FMCRichText> W; MCGui_Split(Parts[pi], Max, W); if (W.Num() == 0) W.AddDefaulted();
		TArray<TArray<FMCChatRunEv>> WE; // one event array per wrapped line, parallel to W
		FString Whole; for (const FMCChatRunEv& Ev : PartEvs[pi]) Whole += Ev.RunText;
		int32 At = 0; // the split drops the space it breaks at, so each line is looked up in the whole text
		for (int32 i = 0; i < W.Num(); ++i)
		{
			TArray<FMCChatRunEv> PE; FString Line; for (const FMCTextRun& Q : W[i]) Line += Q.Text;
			if (const int32 Found = Line.IsEmpty() ? INDEX_NONE : Whole.Find(Line, ESearchCase::CaseSensitive, ESearchDir::FromStart, At); Found != INDEX_NONE) At = Found;
			MCHC_RealEv(W[i], PartEvs[pi], PE, At); At += Line.Len(); // realign to MCGui_Split's substrings
			if (i) { FMCTextRun Ind; Ind.Text = TEXT(" "); W[i].Insert(Ind, 0); PE.Insert(FMCChatRunEv(), 0); } // wrapComponents prepends INDENT = codepoint(32, Style.EMPTY) to every wrapped line (ComponentRenderUtils.java:18, :33)
			WE.Add(MoveTemp(PE));
		}
		Lines.Append(MoveTemp(W)); LineEvs.Append(MoveTemp(WE));
	}
	for (int32 li = 0; li < Lines.Num(); ++li)
	{
		if (GMCChatOpen && Scroll > 0) { bNewSinceScroll = true; ScrollBy(1); }
		FRow R; R.Text = MoveTemp(Lines[li]); R.Added = M.Added; R.Tag = M.Tag; Rows.Insert(MoveTemp(R), 0);
		GRowTagOriginal.Insert(Original, 0); GRowEvents.Insert(LineEvs[li], 0); GRowEnd.Insert(li == Lines.Num() - 1, 0); // parallel to Rows
	}
	if (Rows.Num() > 100) { Rows.SetNum(100); GRowTagOriginal.SetNum(100); GRowEvents.SetNum(100); GRowEnd.SetNum(100); } // addMessageToDisplayQueue :283-285
}

void FMCChat::Add(const FMCRichText& Text, uint8 Tag, const TArray<uint8>& Sig)
{
	FMsg M; M.Text = Text; M.Sig = Sig; M.Added = GMCHudState.TickCount; M.Tag = Tag;
	UE_LOG(LogMCUnreal, Log, TEXT("CHATADD tag=%d %s"), Tag, *MCTextString(Text).Left(300)); // as Java's log does with [CHAT]
	if (bPendingFromQueue) bPendingFromQueue = false; // MCHudChat_Show already set GCurMsgEvs from the queue entry
	else GCurMsgEvs = MCHC_MatchEvs(Text); // direct Add callers (the packet handlers) parse via MCHudChat_ParseNbt2
	const FString Plain = MCHC_CollapseObjects(Text); // the message string Java narrates (ChatListener.java:44 message.getString())
	UE_LOG(LogMCUnreal, Log, TEXT("[CHAT] %s"), *Plain.Replace(TEXT("\n"), TEXT("\\n"))); // the object runs show as their '\uFFFC' char, the payload words are this port's encoding
	// Q364 narration: system (:227) and validation-error (:123) messages -> saySystemChatQueued; player chat
	// (:176,:181 via narrateChatMessage :196-198) and disguised chat (:140) -> sayChatQueued, in the words of the chat
	// type's narration decoration (GCurNarration). showDebugChat (Minecraft.java:3147) uses saySystemQueued in Java but
	// arrives here with the System tag, so it takes the saySystemChatQueued branch (they differ only while the status is CHAT).
	const FString& Spoken = GCurNarration.IsEmpty() ? Plain : GCurNarration;
	if (Tag == FMCChat::System || Tag == FMCChat::Error) GMCNarrator.SaySystemChatQueued(Spoken);
	else GMCNarrator.SayChatQueued(Spoken);
	AddRows(M); GMsgEvents.Insert(GCurMsgEvs, 0); GMsgSource.Insert(GCurSource, 0); Messages.Insert(MoveTemp(M), 0); // parallel to Messages
	if (Messages.Num() > 100) Messages.SetNum(100); if (GMsgEvents.Num() > 100) GMsgEvents.SetNum(100); if (GMsgSource.Num() > 100) GMsgSource.SetNum(100);
}

void FMCChat::Rebuild() { Rows.Reset(); GRowTagOriginal.Reset(); GRowEvents.Reset(); GRowEnd.Reset(); for (int32 i = Messages.Num() - 1; i >= 0; --i) { if (GMsgSource.IsValidIndex(i) && !MCHC_Visible(GMsgSource[i])) continue; GCurMsgEvs = GMsgEvents.IsValidIndex(i) ? GMsgEvents[i] : TArray<FMCChatRunEv>(); AddRows(Messages[i]); } }

bool FMCChat::DeleteNow(const TArray<uint8>& Sig, int32& OutAfter) // deleteMessageOrDelay; false: try again at OutAfter
{
	for (int32 mi = 0; mi < Messages.Num(); ++mi)
	{
		FMsg& M = Messages[mi];
		if (M.Sig.Num() >= 256 && FMemory::Memcmp(M.Sig.GetData(), Sig.GetData(), 256) == 0) // signature equality (ChatComponent.java:314); a modified message's Sig carries the original after the signature
		{
			OutAfter = M.Added + 60; if (GMCHudState.TickCount < OutAfter) return false;
			FMCTextRun R; R.Text = MCLang(TEXT("chat.deleted_marker")); R.bHasColor = true; R.Color = 0xAAAAAA; R.bItalic = true;
			M.Text = { R }; M.Sig.Reset(); M.Tag = System + 1; if (GMsgSource.IsValidIndex(mi)) GMsgSource[mi] = EMCMessageSource::SystemServer; if (GMsgEvents.IsValidIndex(mi)) GMsgEvents[mi].Reset(); Rebuild(); return true; // the marker has no events; System + 1 is GuiMessageTag.system() (ChatComponent.java:330, GuiMessageTag.java:12, :19, :24-26), the tooltip maps it at :1156
		}
	}
	return true;
}
void FMCChat::Delete(const TArray<uint8>& Sig) { int32 After = 0; if (!DeleteNow(Sig, After)) Deletes.Emplace(Sig, After); }
void FMCChat::Tick() { if (const int32 V = (int32)GMCOptions.Get(TEXT("chatVisibility")); V != GVisibleFor) { if (GVisibleFor >= 0) Rebuild(); GVisibleFor = V; } /* setVisibleMessageFilter -> refreshTrimmedMessages */ if (MCHC_Rescaled()) { Scroll = 0; bNewSinceScroll = false; Rebuild(); } /* rescaleChat (ChatComponent.java:333-336): resetChatScroll + refreshTrimmedMessages */ for (int32 i = Deletes.Num() - 1; i >= 0; --i) { int32 After = 0; if (GMCHudState.TickCount >= Deletes[i].Value && DeleteNow(Deletes[i].Key, After)) Deletes.RemoveAt(i); } }
void FMCChat::Reset() { GChatListener.Queue.Reset(); GChatListener.PrevMs = 0; Messages.Reset(); Rows.Reset(); GRowTagOriginal.Reset(); GMsgEvents.Reset(); GMsgSource.Reset(); GRowEvents.Reset(); GRowEnd.Reset(); GCurMsgEvs.Reset(); bPendingFromQueue = false; Deletes.Reset(); Scroll = 0; bNewSinceScroll = false; bSuggest = false; } // clearMessages (ChatComponent.java:225-234): flushQueue (:226) drains the listener queue — its messages are wiped by the clears that follow (:227-229), so draining here matches

void FMCChat::ScrollBy(int32 N)
{
	Scroll = FMath::Min(Scroll + N, Rows.Num() - PerPage());
	if (Scroll <= 0) { Scroll = 0; bNewSinceScroll = false; }
}

void FMCChat::Draw(FMCGuiList& L, int32 GuiW, int32 GuiH, bool bFore) const
{
	// ChatScreen.java:71-73: hasAnyRestrictions() (ChatAbilities.java:45-47) -> FOREGROUND_RESTRICTED (:569-571), whose prompt is
	// drawn on the chat screen only; the option restrictions (Minecraft.java:2505-2508) are the only ones this port computes.
	const bool bRestricted = bFore && (int32)GMCOptions.Get(TEXT("chatVisibility")) != 0;
	const int32 Total = Rows.Num(); if (Total == 0 && !bRestricted) return; // :131 total != 0 || restrictedPrompt != null: the prompt draws even with no messages
	const double Scale = ChatScale();                                                    // getScale (:396-398)
	const int32 MaxW = FMath::CeilToInt((float)(ChatWidthPx() / Scale));                 // maxWidth (:134-135) Mth.ceil(getWidth() / getScale())
	const int32 Bottom = FMath::FloorToInt((GuiH - 40) / Scale);                         // chatBottom (:136) Mth.floor((screenHeight - 40) / getScale())
	const float TextOpacity = (float)GMCOptions.Get(TEXT("chatOpacity")) * 0.9f + 0.1f;  // textOpacity (:137)
	const float Back = (float)GMCOptions.Get(TEXT("textBackgroundOpacity"));             // backgroundOpacity (:138), default 0.5
	const int32 MsgH = 9;                                                                // messageHeight (:139)
	const double Spacing = GMCOptions.Get(TEXT("chatLineSpacing"));
	const int32 EntryH = (int32)(9.0 * (Spacing + 1.0));                                 // entryHeight (:142) (int) truncates
	const int32 EntryToY = FMath::RoundToInt(8.0 * (Spacing + 1.0) - 4.0 * Spacing);     // entryBottomToMessageY (:143) Math.round
	const int32 Queued = MCHudChat_QueueSize();                                          // :144 queueSize
	auto Alpha = [bFore](const FRow& R) { if (bFore) return 1.0f; const double T = FMath::Clamp((1.0 - (GMCHudState.TickCount - R.Added) / 200.0) * 10.0, 0.0, 1.0); return (float)(T * T); }; // AlphaCalculator (:471-488)
	const double OX = L.OX, S0 = L.Scale;
	L.Scale = (float)(S0 * Scale); L.OX = OX + L.Scale * 4.0;                            // :146-149 pose().scale(getScale()) then translate(4, 0)
	const double LX = (GMCHud.MouseX - L.OX) / L.Scale, LY = (GMCHud.MouseY - L.OY) / L.Scale; // the pose inverted, for the hover tests (:654-656)
	auto Over = [LX, LY](int32 X0, int32 Y0, int32 X1, int32 Y1) { return LX >= X0 && LX < X1 && LY >= Y0 && LY < Y1; }; // ActiveTextCollector.isPointInRectangle (:685-687), half-open
	// Q455: insertionClickMode (ChatScreen.java:215-217 -> Minecraft.java:777-779 hasShiftDown = GLFW keys 225/229); the HUD background
	// pass passes false (Hud.java:410), so only the chat screen polls. The per-frame poll stands in for the key state, like the drag poll at :1029-1035.
	bool bQ455Shift = false;
	if (bFore)
	{
		UWorld* Q455GameW = (GEngine && GEngine->GameViewport) ? GEngine->GameViewport->GetWorld() : nullptr;
		APlayerController* Q455PC = GEngine ? GEngine->GetFirstLocalPlayerController(Q455GameW) : nullptr;
		bQ455Shift = Q455PC && (Q455PC->IsInputKeyDown(EKeys::LeftShift) || Q455PC->IsInputKeyDown(EKeys::RightShift));
	}
	int32 Count = 0;
	for (int32 i = FMath::Min(Total - Scroll, PerPage()) - 1; i >= 0; --i)               // the background pass (:150-154)
	{
		const FRow& R = Rows[i + Scroll]; const float A = Alpha(R); if (A <= 1.0e-5f) continue; ++Count;
		const int32 EntryBottom = Bottom - i * EntryH;
		L.Fill(-4, EntryBottom - EntryH, MaxW + 8, EntryBottom, MCArgbColorFromFloat(A * Back, 0, 0, 0)); // maxWidth + 4 + 4 (:153)
	}
	const int32 LineAboveY = Bottom - (Count + 1) * EntryH;                                 // lineAboveMessagesY (:155)
	// :156-162 the queue line's backdrop, then the restricted prompt's own backdrop above the messages
	if (Queued > 0) L.Fill(-2, Bottom, MaxW + 4, Bottom + MsgH, MCArgbColorFromFloat(Back, 0, 0, 0)); // :157 maxWidth + 4
	if (bRestricted) L.Fill(-2, LineAboveY, MaxW + 8, LineAboveY + EntryH, MCArgbColorFromFloat(Back, 0, 0, 0)); // :160-162 maxWidth + 4 + 4, ARGB.black(backgroundOpacity)
	TArray<FMCRichText> Tip; bool bTip = false;                                          // the hovered tag's text (:712-715), drawn after the pose is restored
	bool bAccum = false; FMCChatRunEv HoverEv; bool bHasHoverEv = false; int32 TipTitleLines = 0; // Q257: forceIconRendering accumulator (ChatComponent.java:164-180) and the component hover (GuiGraphicsExtractor.java:1308-1355)
	FMCBundleView ChatBundleView; bool bChatBundle = false;                                      // Q402: the show_item bundle picture (BundleItem.java:242-247)
	for (int32 i = FMath::Min(Total - Scroll, PerPage()) - 1; i >= 0; --i)               // the text pass (:164-192)
	{
		const FRow& R = Rows[i + Scroll]; const float Fade = Alpha(R); if (Fade <= 1.0e-5f) continue;
		const uint8 Tag = R.Tag; const float A = Fade * TextOpacity;
		const int32 EntryBottom = Bottom - i * EntryH, EntryTop = EntryBottom - EntryH, TextTop = EntryBottom - EntryToY; // :169-171
		L.String(R.Text, 0, TextTop, MCArgbColorFromFloat(A, 1, 1, 1));                  // handleMessage (:675-683)
		// Q509: the shared run-under-mouse scan (MCHC_RunUnder) replaces this loop's inline walk; the clickable hand is asked
		// inside it (ActiveTextCollector.accept sets clickableTextStyle, GuiGraphicsExtractor.java:1431-1433; extractDeferredElements
		// requests POINTING_HAND :1292-1294). Screen.java:123 runs the deferred pass after every widget, but the chat text band
		// (ends at H - 40) and the box band (H - 12..H) never share a pixel, so asking here keeps the same last-request order.
		const TArray<FMCChatRunEv> NoRowEvs;
		const TArray<FMCChatRunEv>& RowEvs = GRowEvents.IsValidIndex(i + Scroll) ? GRowEvents[i + Scroll] : NoRowEvs;
		FMCChatRunEv RowRunEv;
		const int32 Ri = bFore ? MCHC_RunUnder(LX, LY, 0.0, (double)TextTop, MsgH, R.Text, RowEvs, RowRunEv) : -1;
		const bool bLineHit = Ri >= 0;                                                                                 // handleMessage returns hoveredStyle != null (:675-683): the mouse sits inside one of the line's run rects
		if (Ri >= 0)
		{
			if (RowEvs.IsValidIndex(Ri) && RowEvs[Ri].Hover != 0) { HoverEv = RowEvs[Ri]; bHasHoverEv = true; } // the run under the mouse drives the deferred hover effect (GuiGraphicsExtractor.java:1308-1355)
			// Q455: an insertion asks the hand while Shift is down: ChatComponent.java:678-679 hoveredStyle.getInsertion() != null with
			// changeCursorOnInsertions (set from ChatScreen.java:282 insertionClickMode, :215-217); Hud.java:410 passes false (bFore gates it).
			if (bQ455Shift && RowEvs.IsValidIndex(Ri) && RowEvs[Ri].bHasInsertion) MCGui_RequestCursor(EMCCursor::PointingHand);
		}
		bAccum |= bLineHit;
		bool bForce = false;
		if (GRowEnd.IsValidIndex(i + Scroll) && GRowEnd[i + Scroll]) { bForce = bAccum; bAccum = false; } // forceIconRendering: endOfEntry lines take the accumulated hover and reset it (ChatComponent.java:174-180); the loop runs top-down so a message's own lines all precede its endOfEntry line
		if (Tag == None) continue;
		const int32 IndColor = Tag == Error ? 16733525 : Tag == Modified ? 6316128 : 13684944; // GuiMessageTag.java:17-22; both system kinds are 0xD0D0D0
		L.Fill(-4, EntryTop, -2, EntryBottom, (MCArgbColorFromFloat(A, 0, 0, 0) & (int32)0xFF000000) | IndColor); // handleTag (:690-692)
		bool bHover = bFore && Over(-4, EntryTop, -2, EntryBottom);                      // :693-695
		if (Tag == Modified)                                                              // the only tag with an icon (GuiMessageTag.java:39, :46-47)
		{
			const int32 IconLeft = L.WidthOf(R.Text) + 4, IconTop = TextTop + MsgH - 9 - 1; // getTagIconLeft (GuiMessage.java:23-25), handleTagIcon (:699-701) top = bottom - height - 1
			const bool bIconHover = bFore && Over(IconLeft, IconTop, IconLeft + 9, TextTop + MsgH); // :702-709 isMouseOver(left, top, left + width, textBottom)
			if (bFore && (bForce || bIconHover)) L.Sprite(TEXT("icon/chat_modified"), IconLeft, IconTop, 9, 9); // forceIconRendering keeps it up while the message is hovered
			if (bIconHover) bHover = true;                                                // the tag tooltip needs the mouse over the icon (:703-708)
		}
		if (bHover && !bTip)                                                              // setTooltipForNextFrame is first-set-wins (GuiGraphicsExtractor.java:1228)
		{
			// showTooltip (:712-715) with the tag text, split at width 210 (:714)
			FMCRichText T; FMCTextRun Run;
			if (Tag == System) { Run.Text = MCLang(TEXT("chat.tag.system_single_player")); T.Add(Run); }                                    // system chat packets use systemSinglePlayer (ChatComponent.java:236-242)
			else if (Tag == System + 1) { Run.Text = MCLang(TEXT("chat.tag.system")); T.Add(Run); }                                       // disguised chat uses GuiMessageTag.system() (ChatListener.java:139); hidden tag value past the enum, same indicator colour
			else if (Tag == NotSecure) { Run.Text = MCLang(TEXT("chat.tag.not_secure")); T.Add(Run); }
			else if (Tag == Error) { Run.Text = MCLang(TEXT("chat.tag.error")); T.Add(Run); }
			else { FMCTextRun Orig; Orig.Text = GRowTagOriginal.IsValidIndex(i + Scroll) ? GRowTagOriginal[i + Scroll] : FString(); Orig.bHasColor = true; Orig.Color = 0xAAAAAA; // GuiMessageTag.chatModified (:36-40): text + NEW_LINE + the grey original content
			       Run.Text = MCLang(TEXT("chat.tag.modified")) + TEXT("\n"); T.Add(Run); T.Add(Orig); } // the newline ends the first run so SplitNewlines starts the grey content on its own line
			Tip.Reset();                                                                  // font.split(tag.text(), 210) (:714), newlines split as in AddRows
			for (const FMCRichText& Part : SplitNewlines(T)) { TArray<FMCRichText> W; MCGui_SplitLine(Part, 210, W); Tip.Append(MoveTemp(W)); }
			bTip = true;
		}
	}
	// GuiGraphicsExtractor.componentHoverEffect (:1308-1355), deferred: a tag tooltip set during render wins (:1228).
	// Q509: the body moved to MCHC_HoverTip (shared with the book screen). bChatBundle is set even when no tooltip lines
	// come out of an empty bundle, so the draw guard below stays `bChatBundle && bTip`.
	if (bFore && bHasHoverEv && !bTip) bTip = MCHC_HoverTip(HoverEv, GuiW, Tip, TipTitleLines, ChatBundleView, bChatBundle);
	if (Queued > 0)                                                                                     // :193-197: y = queueLineBottom - 8, opacity 0.5 * textOpacity
	{
		const FMCRichText QLine = QueueText(Queued);
		L.String(QLine, 0, Bottom + MsgH - 8, MCArgbColorFromFloat(0.5f * TextOpacity, 1, 1, 1));
		if (bFore && !bTip && LX >= 0 && LX < (double)MCGui_Width(QLine) && LY >= Bottom + MsgH - 8 && LY < Bottom + MsgH + 1) // the queue line's own collector rect
		{
			MCGui_Split(MCPlainText(MCLang(TEXT("chat.queue.tooltip"))), FMath::Max(GuiW / 2, 200), Tip); // its ShowText hover, split like componentHoverEffect (:1350)
			bTip = true;
		}
	}
	if (bRestricted)                                                                                     // :199-205 the restricted prompt itself
	{
		FMCRichText PLine; FMCTextRun PR; PR.Text = MCLang(TEXT("chat_screen.restricted")); PR.bHasColor = true; PR.Color = MCHC_Red; PR.bUnderlined = true; PLine.Add(PR); // RestrictedPrompt (:724-730): RED underlined, Custom(GO_TO_RESTRICTIONS_SCREEN) click, ShowText(message) hover
		const int32 PW = MCGui_Width(PLine);                                                             // font.width(restrictedPrompt.message) (:200)
		const int32 PY = LineAboveY + EntryH - EntryToY - 1;                                             // :204 the text y, entryBottomToMessageY below the entry top
		L.String(PW > MaxW ? MCHC_ClipPrompt(PLine, L, MaxW) : PLine, 0, PY, MCArgbColorFromFloat(TextOpacity, 1, 1, 1)); // :201-204 clipText(messageWithHover, font, maxWidth) when too wide, handleMessage at textOpacity
		if (bFore && !bTip && LX >= 0 && LX < (double)PW && LY >= (double)PY && LY < (double)(PY + MsgH)) // the prompt's ShowText(message) hover (:730) over its own collector rect, height messageHeight
		{
			MCGui_Split(MCPlainText(MCLang(TEXT("chat_screen.restricted"))), FMath::Max(GuiW / 2, 200), Tip); // messageWithHover's hover text, split like componentHoverEffect (GuiGraphicsExtractor.java:1350)
			bTip = true;
		}
	}
	if (bFore && Total > 0)
	{
		const int32 ChatH = Count * EntryH, Virtual = Total * EntryH, Y = Scroll * ChatH / Total - Bottom, H = ChatH * ChatH / Virtual; // :207-211 total > 0 && isForeground
		if (Virtual != ChatH)
		{
			const int32 A = (Y > 0 ? 170 : 96) << 24, X = MaxW + 4; // :213-215 scrollBarStartX = maxWidth + 4
			L.Fill(X, -Y - H, X + 2, -Y, A | (bNewSinceScroll ? 13382451 : 3355562)); L.Fill(X + 1, -Y - H, X + 2, -Y, A | 13421772); // :216-217
		}
	}
	L.OX = OX; L.Scale = (float)S0;
	if (bChatBundle && bTip) MCTooltip_DrawBundle(L, GuiW, GuiH, FMath::FloorToInt32(GMCHud.MouseX), FMath::FloorToInt32(GMCHud.MouseY), Tip, ChatBundleView, FString(), TipTitleLines); // Q402: bundle picture tooltip (GuiGraphicsExtractor.java:1264-1271)
	else if (bTip) MCTooltip_Draw(L, GuiW, GuiH, FMath::FloorToInt32(GMCHud.MouseX), FMath::FloorToInt32(GMCHud.MouseY), Tip, FString(), TipTitleLines); // the deferred tooltip lands at the mouse (:714)
}

// ---- ChatScreen ----
void FMCChat::SetValue(const FString& V)
{
	Box.Value = V.Left(Box.MaxLength); Box.DisplayPos = 0; Box.Cursor = Box.Highlight = 0; FString Clip; Box.Key(1073741901, false, false, Clip); // end
}

void FMCChat::Open(const FString& Initial)
{
	Box = FMCEditBox(); Box.MaxLength = 256; Box.bBordered = false; Box.bFocused = true; Box.X = 4; Box.H = 12; Box.FocusedMs = FPlatformTime::Seconds() * 1000.0;
	Box.Width = [](const FString& S) { return MCGui_Width(MCPlainText(S)); };
	// ChatScreen.java:65 adds the draft formatter, the CommandSuggestions ctor (:107) the parse formatter; the first non-empty wins (EditBox.java:501-508)
	Box.Formatters.Add([](const FString& T, int32) { return MCHC_DraftRuns(T); });
	Box.Formatters.Add([](const FString& T, int32 Offset) { return MCHC_FormatText(T, Offset); });
	Box.W = 1 << 20; // the real width comes with the first picture
	HistoryPos = Recent.Num(); HistoryBuffer.Empty(); bSuggest = false; Suggest.Items.Reset(); Suggest.Tips.Reset();
	bGChatSubmitted = false; // a new screen session starts without an exit reason (ChatScreen.java:96-99, :145-147)
	// ChatComponent.java:435-439 createScreen: the draft is restored only when chatMethod.isDraftRestorable — MESSAGE
	// (:503-507) always, COMMAND (prefix "/", :509-513) only for a command draft (saveAsDraft :426-428).
	const bool bCommandScreen = Initial.StartsWith(TEXT("/"));
	const bool bRestore = !Draft.IsEmpty() && (!bCommandScreen || bDraftIsCommand);
	SetValue(bRestore ? Draft : Initial); bDraft = bRestore; Draft.Empty(); bDraftIsCommand = false;
	GChatInitial = Box.Value; // ChatScreen.java:48 initial = initial; :63 input.setValue(initial)
	UpdateParseFlags(); // ChatScreen.java:81 updateCommandInfo runs in the ctor, also for an empty input
	MCHC_UpdateParse(); MCHC_UpdateUsage(); // CommandSuggestions.java:232-236, :287-341 of that ctor run
	if (!Initial.IsEmpty()) Edited();
}

// ChatScreen.java:101-115 removed/shouldDiscardDraft: a submitted line exits as DONE (MCMainMenu.cpp:1845), an Esc
// close is INTENTIONAL (:1858) and keeps the draft only while options.saveChatDrafts is on (MCOptions.cpp:241);
// bKeepDraft stands for INTERRUPTED, which never discards.
void FMCChat::Close(bool bKeepDraft)
{
	const bool bDiscard = !bKeepDraft && (!bGChatSubmitted || GMCOptions.Get(TEXT("saveChatDrafts")) == 0.0);
	bGChatSubmitted = false;
	if (bDiscard) Draft.Empty();                                                        // :103-104 discardDraft
	else if (!Box.Value.TrimStartAndEnd().IsEmpty() && !bDraft) { Draft = Box.Value; bDraftIsCommand = Box.Value.StartsWith(TEXT("/")); } // :105-108 saveAsDraft; ChatComponent.java:426-428 the draft remembers its method; blank or already-a-draft input leaves it
	Scroll = 0; bNewSinceScroll = false; bSuggest = false; Box.Value.Empty();
}

FString FMCChat::Normalize(const FString& S) // StringUtils.normalizeSpace(trim), then 256 characters
{
	FString O; bool bSpace = false;
	for (const TCHAR C : S.TrimStartAndEnd()) { if (FChar::IsWhitespace(C)) { bSpace = true; continue; } if (bSpace) O.AppendChar(TEXT(' ')); bSpace = false; O.AppendChar(C); }
	return O.Left(256);
}

// CommandSuggestions.updateCommandInfo (:223-261) reduced to the two flags hasAllowedInput reads (ChatScreen passes
// commandsOnly=false, ChatScreen.java:68/:90-101): a "/" input is a command (:223-234), any other non-blank input is
// a message (:247-248), blank leaves the flags (:259-261) after the stale-parse reset (:210-214) clears them when a
// parse had run — currentParse != null there means the port's bParseIsCommand. hasMessageArguments (:235) needs the
// local brigadier parse this port lacks (it runs server-side), so a command input counts as a command only.
void FMCChat::UpdateParseFlags()
{
	const FString Value = Box.Value;
	if (Value.StartsWith(TEXT("/"))) { bParseIsCommand = true; bParseIsMessage = false; }
	else if (!Value.TrimStartAndEnd().IsEmpty()) { bParseIsCommand = false; bParseIsMessage = true; }
	else if (bParseIsCommand) { bParseIsCommand = false; bParseIsMessage = false; }
}

// CommandSuggestions.java:449-451 hasAllowedInput; messagesAllowed/commandsAllowed come from ChatScreen.java:80
// setRestrictions(chatAbilities.canSendMessages(), canSendCommands()) with computeChatAbilities (Minecraft.java:2503-2510).
bool FMCChat::HasAllowedInput() const
{
	if (bParseIsMessage && !MCMC_CanSendChatMessages()) return false;
	return !bParseIsCommand || MCMC_CanSendChatCommands();
}

void FMCChat::Edited()
{
	bDraft = false; bSuggest = false; Box.Suggestion.Empty(); Suggest.Items.Reset(); Suggest.Tips.Reset();
	UpdateParseFlags(); // ChatScreen.java:117-119 onEdited -> updateCommandInfo
	MCHC_UpdateParse(); // CommandSuggestions.java:210-236: stale-parse reset, then one parse of the command
	const FString Part = Box.Value.Left(Box.Cursor);
	if (Box.Value.StartsWith(TEXT("/")))
	{
		// CommandDispatcher.getCompletionSuggestions: every child of the node before the cursor makes its suggestions here in the client;
		// the server is asked only for arguments that say so (ask_server) or that this client can not work out. Its answer replaces the list.
		// The client side part is MCSugg_Local (MCArgSuggest.cpp), shared with the command block screen; the chat parseStart is 1
		// (CommandSuggestions.java:238, onlyShowIfCursorPastError false for the chat).
		++AskId; bool bAsk = Box.Cursor >= 1; // parseStart = 1: nothing is asked with the cursor before the slash
		if (Box.Cursor >= 1 && bGChatParseHas) bAsk = MCSugg_Local(Part, Box.Cursor, GChatParse, Suggest);
		if (bAsk && Conn && Conn->IsInPlay()) { TArray<uint8> Body; Suggest.Id = AskId; Suggest.Ask(Part, Body); Conn->SendPlayPacket(MC264::PLAY_SB_COMMAND_SUGGESTION, Body); }
		else if (GMCOptions.Get(TEXT("autoSuggestions")) != 0.0) ShowSuggestions(false); // CommandSuggestions.java:241-245, :338-339
	}
	else if (!Box.Value.TrimStartAndEnd().IsEmpty()) // names of players, shown only when Tab is pressed
	{
		const int32 W = LastWord(Part); const FString Word = Part.RightChop(W).ToLower();
		for (const FMCTabList::FEntry& E : GMCHud.Tab.Entries) if (GMC_SuggMatchesSubStr(Word, E.Name.ToLower())) { Suggest.Items.Add(E.Name); Suggest.Tips.AddDefaulted(); }
		// ClientSuggestionContext.java:71-79 customTabSuggestions: onlinePlayerNames plus the server's custom completions
		// (UMCConnection::CustomChatCompletions, MCConnection.h:277) in a HashSet (:76-77), so duplicates drop — the Contains guard;
		// an empty custom set leaves names only (:72-73), which this loop pair reproduces.
		if (Conn) for (const FString& C : Conn->CustomChatCompletions) if (GMC_SuggMatchesSubStr(Word, C.ToLower()) && !Suggest.Items.Contains(C)) { Suggest.Items.Add(C); Suggest.Tips.AddDefaulted(); }
		Suggest.Items.Sort(); Suggest.Start = W; Suggest.Length = Part.Len() - W;
	}
	MCHC_UpdateUsage(); // CommandSuggestions.java:241-245 thenAccept -> updateUsageInfo (:287-341)
}

void FMCChat::Suggestions(FMCReader& R)
{
	FMCCommandSuggest N; N.Read(R, [](const FNbtTag& T) { return MCHud_Text(T); });
	if (N.Id != AskId || !GMCChatOpen || !Box.Value.StartsWith(TEXT("/"))) return;
	Suggest = MoveTemp(N);
	// CommandSuggestions.java:338: showSuggestions only when allowSuggestions && options.autoSuggestions().get();
	// allowSuggestions is true here (onEdited :117-118 ran before the ask, and History's setAllowSuggestions(false)
	// at :269 bumps AskId, so a post-history answer never reaches this line).
	if (GMCOptions.Get(TEXT("autoSuggestions")) != 0.0) ShowSuggestions(false); // :338-339 showSuggestions(false) on the auto path
}

void FMCChat::ShowSuggestions(bool bImmediateNarration) // CommandSuggestions.java:148-163 showSuggestions
{
	if (Suggest.Items.Num() == 0) return;
	// sortSuggestions: what starts with the typed word (with or without its namespace) first
	const FString Part = Box.Value.Left(Box.Cursor), Word = Part.RightChop(LastWord(Part)).ToLower();
	TArray<FString> A; TArray<FMCRichText> T;
	for (int32 Pass = 0; Pass < 2; ++Pass) for (int32 i = 0; i < Suggest.Items.Num(); ++i)
	{
		const bool bFirst = Suggest.Items[i].StartsWith(Word, ESearchCase::CaseSensitive) || Suggest.Items[i].StartsWith(TEXT("minecraft:") + Word, ESearchCase::CaseSensitive);
		if (bFirst == (Pass == 0)) { A.Add(Suggest.Items[i]); T.Add(Suggest.Tips.IsValidIndex(i) ? Suggest.Tips[i] : FMCRichText()); }
	}
	Suggest.Items = MoveTemp(A); Suggest.Tips = MoveTemp(T); Suggest.Offset = 0; Suggest.bTabCycles = false; bSuggest = true;
	// SuggestionsList ctor (:463-473): originalContents (:469), lastNarratedEntry = immediateNarration ? -1 : 0 (:470),
	// then select(0) (:472), which narrates the first entry only when immediateNarration (:636-638 against lastNarratedEntry -1)
	// and sets the ghost suffix through the caller's Ghost below (:634-635).
	UE_LOG(LogMCUnreal, Log, TEXT("SUGGEST start %d n %d: %s"), Suggest.Start, Suggest.Items.Num(), *FString::Join(TArrayView<const FString>(Suggest.Items.GetData(), FMath::Min(6, Suggest.Items.Num())), TEXT("|")));
	SuggestOriginal = Box.Value;
	GMC_SuggestLastNarrated = bImmediateNarration ? -1 : 0;
	Suggest.Select(0);
	Ghost();
}

void FMCChat::Ghost() // SuggestionsList.select -> input.setSuggestion(calculateSuggestionSuffix) (:634-635, :376-378)
{
	int32 C = 0; const FString V = Suggest.Apply(SuggestOriginal, C); // :635 suggestion.apply(originalContents): the contents from when the list was made (:469)
	Box.Suggestion = V.StartsWith(Box.Value, ESearchCase::CaseSensitive) ? V.RightChop(Box.Value.Len()) : FString();
}

void FMCChat::History(int32 Dir)
{
	const int32 New = FMath::Clamp(HistoryPos + Dir, 0, Recent.Num()); if (New == HistoryPos) return;
	if (New == Recent.Num()) { HistoryPos = New; SetValue(HistoryBuffer); }
	else { if (HistoryPos == Recent.Num()) HistoryBuffer = Box.Value; SetValue(Recent[New]); HistoryPos = New; }
	Edited(); bSuggest = false; ++AskId; Box.Suggestion.Empty(); // setAllowSuggestions(false)
}

void FMCChat::Char(TCHAR C)
{
	if (C < 32 || C == 127) return;
	const FString Before = Box.Value; Box.Char(C); if (Box.Value != Before) Edited();
}

bool FMCChat::Key(const FKey& K, bool bShift, bool bCtrl, FString& Out)
{
	if (bRestrictionsOpen) // the restrictions screen is on top: its keys go to it, the input box gets none (Screen.java:134-165 via RS:622-688)
	{
		int32 RVk = 0;
		if (K == EKeys::Escape) RVk = 41; else if (K == EKeys::Tab) RVk = 9; else if (K == EKeys::Enter) RVk = 40;
		else if (K == EKeys::SpaceBar) RVk = 44; // numpad Enter (Java Vk 88) arrives as EKeys::Enter: UE 5.9 has no NumPadEnter member (InputCoreTypes.h:422-431 stops at NumPadNine; MCCommandBlockScreen.cpp:224)
		else if (K == EKeys::Right) RVk = 1073741903; else if (K == EKeys::Left) RVk = 1073741904;
		else if (K == EKeys::Down) RVk = 1073741905; else if (K == EKeys::Up) RVk = 1073741906;
		if (RVk) GRestrictions.Key(RVk, bShift);
		return false;
	}
	const bool bUp = K == EKeys::Up, bDown = K == EKeys::Down, bTab = K == EKeys::Tab;
	if (bSuggest)
	{
		if (bUp || bDown) { Suggest.Cycle(bUp ? -1 : 1); Suggest.bTabCycles = false; Ghost(); return false; }
		if (bTab)
		{
			if (Suggest.bTabCycles) Suggest.Cycle(bShift ? -1 : 1); // SuggestionsList.keyPressed (:592-595)
			// useSuggestion (:641-651): setValue(suggestion.apply(originalContents)) (:644) — the contents from when the list
			// was made (:469) — cursor and highlight at range start + text length (:645-647), select(current) (:648),
			// tabCycles = true (:650). The ghost suffix of the new value is "" (calculateSuggestionSuffix of two equal
			// strings, :376-378), so Box.Suggestion.Empty() covers :634-635; select(current) narrates only when the entry
			// changed, which the cycles and the ghost updates above already did.
			int32 Cur = 0; const FString V = Suggest.Apply(SuggestOriginal, Cur);
			SetValue(V); Box.Cursor = Box.Highlight = FMath::Clamp(Cur, 0, Box.Value.Len()); Suggest.bTabCycles = true; Box.Suggestion.Empty(); bDraft = false;
			Suggest.Select(Suggest.Current); // :648
			return false;
		}
		if (K == EKeys::Escape) { bSuggest = false; Box.Suggestion.Empty(); return false; }
	}
	else if (bTab) { ShowSuggestions(true); return false; } // keyPressed (:126-137): the key path shows with immediateNarration true (:136)
	if (bDraft && K == EKeys::BackSpace) { SetValue(FString()); Edited(); return true; } // ChatScreen.java:129-133: setValue("") fires onEdited (:117-121), which clears isDraft; consumed
	// ChatScreen.java:139-142: Enter is always consumed, but the input is only submitted when hasAllowedInput holds.
	if (K == EKeys::Enter) { if (!HasAllowedInput()) return true; Out = Normalize(Box.Value); bGChatSubmitted = true; return true; } // :145-147 a submitted line exits as DONE
	if (bUp || bDown) { History(bUp ? -1 : 1); return false; }
	if (K == EKeys::PageUp || K == EKeys::PageDown) { ScrollBy((K == EKeys::PageUp ? 1 : -1) * (PerPage() - 1)); return false; }
	int32 Vk = 0;
	if (K == EKeys::BackSpace) Vk = 8; else if (K == EKeys::Delete) Vk = 127; else if (K == EKeys::Home) Vk = 1073741898; else if (K == EKeys::End) Vk = 1073741901;
	else if (K == EKeys::Right) Vk = 1073741903; else if (K == EKeys::Left) Vk = 1073741904;
	else if (bCtrl) { if (K == EKeys::A) Vk = 97; else if (K == EKeys::C) Vk = 99; else if (K == EKeys::V) Vk = 118; else if (K == EKeys::X) Vk = 120; }
	if (!Vk) return false;
	const FString Before = Box.Value; FString Clip; if (Vk == 118) FPlatformApplicationMisc::ClipboardPaste(Clip);
	const FString Had = Clip; Box.Key(Vk, bShift, bCtrl, Clip);
	if (Vk != 118 && Clip != Had) FPlatformApplicationMisc::ClipboardCopy(*Clip);
	if (Box.Value != Before) Edited();
	return false;
}

void FMCChat::DrawScreen(FMCGuiList& L, int32 W, int32 H, double NowMs)
{
	LastH = H; // the screen height the click and wheel hit tests use (ChatScreen.mouseClicked :201 getWindow().getGuiScaledHeight())
	if (bRestrictionsOpen) { GRestrictions.GuiW = W; GRestrictions.GuiH = H; GRestrictions.Draw(L, FMath::FloorToInt32(GMCHud.MouseX), FMath::FloorToInt32(GMCHud.MouseY), NowMs); return; } // the screen opened over the chat (ChatScreen.java:232-236) draws instead of it
	Box.X = 4; Box.Y = H - 12; Box.W = W - 4;
	Draw(L, W, H, true);
	// ChatScreen.java:281 fill(2, h - 14, w - 2, h - 2, options.getBackgroundColor(Integer.MIN_VALUE)); Options.java:1543-1545:
	// backgroundForChatOnly keeps the passed default (Integer.MIN_VALUE = 0x80000000), else textBackgroundOpacity black
	// (ARGB.colorFromFloat); the option-read pattern is MCSpectatorGui.cpp:41-42.
	const int32 Backdrop = GMCOptions.Get(TEXT("backgroundForChatOnly")) != 0.0 ? (int32)0x80000000 : MCArgbColorFromFloat((float)GMCOptions.Get(TEXT("textBackgroundOpacity")), 0, 0, 0);
	L.Fill(2, H - 14, W - 2, H - 2, Backdrop);
	Box.Draw(L, NowMs);
	// Q455: the hovered box asks IBEAM, or NOT_ALLOWED when not editable (EditBox.java:486-488). Hovered needs the mouse as the last input
	// (AbstractWidget.java:61-63; GMCursorHidden mirrors InputType, InputType.java:5-15) and the box rect (ChatScreen.java:55: 4, h - 12, w - 4, 12).
	// Box.Draw takes no mouse, so the hit test lives here; the box band and the chat text band never overlap.
	if (!GMCursorHidden)
	{
		const int32 Q455MX = FMath::FloorToInt32(GMCHud.MouseX), Q455MY = FMath::FloorToInt32(GMCHud.MouseY);
		if (Q455MX >= Box.X && Q455MX < Box.X + Box.W && Q455MY >= Box.Y && Q455MY < Box.Y + Box.H)
			MCGui_RequestCursor(Box.bEditable ? EMCCursor::IBeam : EMCCursor::NotAllowed);
	}
	// CommandSuggestions.java:418-423 extractRenderState: the list replaces the usage lines while it is shown.
	GMC_SuggestHovered = false; // :513 hovered is a local of one extractRenderState call
	if (bSuggest && Suggest.Items.Num() > 0)
	{
		const int32 MX = FMath::FloorToInt32(GMCHud.MouseX), MY = FMath::FloorToInt32(GMCHud.MouseY);
		Suggest.Draw(L, SuggestX(), H, MX, MY);
		// :536-541 the hovered entry's tooltip at the mouse (:539 setTooltipForNextFrame; an empty Tips entry is Java's null);
		// Q455: the whole list rect asks the hand (CommandSuggestions.java:543-545 rect.contains -> POINTING_HAND). The rect (:463-468):
		// listX = getScreenX - 1 (the box is unbordered, ChatScreen.java:62 -> SuggestX()), listY = (H - 12) - 3 - limit * 12
		// (:159 anchorToBottom, :465-466), width + 1 and height min(size, limit) * 12 (:468). Rect2i.contains is half-open.
		const int32 Q455Limit = FMath::Min(Suggest.Items.Num(), Suggest.LineLimit);
		const int32 Q455SX = SuggestX(), Q455SY = H - 12 - 3 - Q455Limit * Suggest.LineHeight;
		if (MX >= Q455SX && MX < Q455SX + Suggest.RectW && MY >= Q455SY && MY < Q455SY + Q455Limit * Suggest.LineHeight)
			MCGui_RequestCursor(EMCCursor::PointingHand);
		if (GMC_SuggestHovered && Suggest.Tips.IsValidIndex(Suggest.Current) && !Suggest.Tips[Suggest.Current].IsEmpty())
			MCTooltip_Draw(L, W, H, MX, MY, TArray<FMCRichText>{ Suggest.Tips[Suggest.Current] }, FString(), 0);
	}
	else MCHC_DrawUsage(L, H); // :421-422 extractUsage
}

int32 FMCChat::SuggestX() const
{
	int32 Widest = 0; for (const FString& S : Suggest.Items) Widest = FMath::Max(Widest, Box.Width(S));
	const int32 At = Suggest.Start > Box.Value.Len() ? Box.X : Box.X + Box.Width(Box.Value.Left(Suggest.Start));
	// CommandSuggestions.java:464 listX = x - (input.isBordered() ? 0 : 1); the chat box is unbordered (ChatScreen.java:62)
	// -> the list sits 1 px further left; the rect is 1 px wider (:468 width + 1), which Draw already does (MCCommandSuggest.cpp:121).
	return FMath::Clamp(At, 0, FMath::Max(Box.X + Box.W - Widest, 0)) - 1;
}

void FMCChat::Wheel(double ScaledY, bool bShift) // ChatScreen.mouseScrolled (ChatScreen.java:180-192); ScaledY = MouseHandler.java:168-169 (discrete ? Math.signum : offset) * mouseWheelSensitivity (:167)
{
	const int32 MX = FMath::FloorToInt32(GMCHud.MouseX), MY = FMath::FloorToInt32(GMCHud.MouseY);
	const double ScrollY = FMath::Clamp(ScaledY, -1.0, 1.0); // ChatScreen.java:181 Math.clamp(scrollY, -1.0, 1.0), first thing mouseScrolled does
	if (bRestrictionsOpen) { GRestrictions.Wheel(MX, MY, ScrollY); return; } // the scrollable layout takes the wheel (RS:82, AbstractScrollArea.java:28-35)
	if (bSuggest) { const int32 X = SuggestX(), N = FMath::Min(Suggest.Items.Num(), 10) * 12; if (MX >= X && MX <= X + Suggest.RectW && MY <= LastH - 12 && MY >= LastH - 15 - N) { Suggest.Scroll(X, MX, MY, LastH, ScrollY); return; } } // commandSuggestions.mouseScrolled(scrollY) first, ChatScreen.java:182-184
	const double Multiplied = bShift ? ScrollY : ScrollY * 7.0; // ChatScreen.java:186-188 !hasShiftDown -> scrollY *= 7.0
	ScrollBy((int32)Multiplied); // ChatScreen.java:190 scrollChat((int)scrollY), Java (int) truncates toward zero
}

void FMCChat::Click(bool bShift)
{
	const int32 MX = FMath::FloorToInt32(GMCHud.MouseX), MY = FMath::FloorToInt32(GMCHud.MouseY);
	if (bRestrictionsOpen) { GRestrictions.Click(MX, MY); return; } // the restrictions screen is on top (ChatScreen.java:232-236 opened it over the chat)
	if (bSuggest) { int32 Cur = -1; const FString V = Suggest.Click(SuggestOriginal, SuggestX(), MX, MY, LastH, Cur); if (V != Box.Value) { SetValue(V); Box.Cursor = Box.Highlight = FMath::Clamp(Cur, 0, Box.Value.Len()); Box.Suggestion.Empty(); return; } } // :196-198 commandSuggestions first; :561-562 select(line) + useSuggestion, which applies the entry to originalContents (:644)
	// :200-209 captureClickableText over the displayed rows, then handleComponentClicked on the captured style; the box (:212) only takes what no component handled
	const int32 Queued = MCHudChat_QueueSize();
	const int32 Total = Rows.Num();
	const double S = ChatScale(); const int32 Bottom = FMath::FloorToInt((LastH - 40) / S); // chatBottom in screen pixels (ChatComponent.java:136); LastH is the height the last DrawScreen used
	const double Spacing = GMCOptions.Get(TEXT("chatLineSpacing"));
	const int32 EntryH = (int32)(9.0 * (Spacing + 1.0));                                     // entryHeight (:142), as Draw
	const int32 EntryToY = FMath::RoundToInt(8.0 * (Spacing + 1.0) - 4.0 * Spacing);         // entryBottomToMessageY (:143)
	FMCChatRunEv Hit, QueueEv; bool bHasHit = false, bHasQueue = false;
	const TArray<FMCChatRunEv> NoEvs;
	for (int32 i = FMath::Min(Total - Scroll, PerPage()) - 1; i >= 0; --i)                   // the displayed rows, bottom-up like Draw's text pass (:164-192)
	{
		const FRow& R = Rows[i + Scroll];
		const int32 TextTop = Bottom - i * EntryH - EntryToY;
		const TArray<FMCChatRunEv>& RowEvs = GRowEvents.IsValidIndex(i + Scroll) ? GRowEvents[i + Scroll] : NoEvs;
		double X = 0;
		for (int32 ri = 0; ri < R.Text.Num(); ++ri)
		{
			const FMCRichText OneRun = { R.Text[ri] }; // WidthF takes a component; the run measured on its own, like font.width(run.text())
			const double Wd = (double)MCGui_WidthF(OneRun);
			// the run's rect in screen pixels: pose x from 0 plus the +4 local translate (ChatComponent.java:146-149), height 9 (messageHeight)
			const int32 X0 = (int32)(4.0 * S + X * S), X1 = (int32)(4.0 * S + (X + Wd) * S), Y0 = (int32)(S * (double)TextTop), Y1 = (int32)(S * (double)(TextTop + 9));
			if (MX >= X0 && MX < X1 && MY >= Y0 && MY < Y1 && RowEvs.IsValidIndex(ri))
			{
				const FMCChatRunEv& E = RowEvs[ri];
				if (E.Click || (bShift && E.bHasInsertion)) { Hit = E; bHasHit = true; } // the last containing run wins (ActiveTextCollector.java:127-131)
			}
			X += Wd;
		}
	}
	if (Queued > 0) // the queue line is its own clickable component (ChatComponent.java:54-56, :193-197)
	{
		const int32 QW = MCGui_Width(QueueText(Queued));
		if (MX >= (int32)(4.0 * S) && MX < (int32)(4.0 * S) + (int32)(S * QW) && MY >= (int32)(S * (Bottom + 1)) && MY < (int32)(S * (Bottom + 10))) // the line spans x 4..4+width, y queueLineBottom-8..+1 (:193-197), half-open rects
		{
			QueueEv.Click = 6; QueueEv.CustomId = TEXT("minecraft:internal/expand_chat_queue"); // QUEUE_EXPAND_ID (ChatComponent.java:53, :55)
			QueueEv.Hover = 1; QueueEv.HoverText = MCPlainText(MCLang(TEXT("chat.queue.tooltip"))); // QUEUE_EXPAND_TEXT_STYLE's ShowText (:56)
			bHasQueue = true;
		}
	}
	FMCChatRunEv PromptEv; bool bHasPrompt = false;
	if ((int32)GMCOptions.Get(TEXT("chatVisibility")) != 0)                                                                 // the FOREGROUND_RESTRICTED prompt (ChatScreen.java:71-73), the chat screen's only click state here
	{
		const int32 Count = FMath::Min(Total - Scroll, PerPage());                                                           // the displayed rows, as Draw's Count
		const int32 LineAboveY = Bottom - (Count + 1) * EntryH;                                                             // lineAboveMessagesY (ChatComponent.java:155)
		const int32 MaxW = FMath::CeilToInt((float)(ChatWidthPx() / S));                                                    // maxWidth (:135)
		FMCRichText PLine; FMCTextRun PR; PR.Text = MCLang(TEXT("chat_screen.restricted")); PR.bHasColor = true; PR.Color = MCHC_Red; PR.bUnderlined = true; PLine.Add(PR); // the same RestrictedPrompt component (:724-730)
		const int32 PWd = MCGui_Width(PLine), PY = LineAboveY + EntryH - EntryToY - 1;                                      // :200, :204; the clipped line fills maxWidth (CRU:38-41), so the rect uses it
		const int32 RectW = PWd > MaxW ? MaxW : PWd;
		if (MX >= (int32)(4.0 * S) && MX < (int32)(4.0 * S) + (int32)(S * RectW) && MY >= (int32)(S * (double)PY) && MY < (int32)(S * (double)(PY + 9))) // the prompt's collector rect, height messageHeight like the rows (:1549)
		{
			PromptEv.Click = 6; PromptEv.CustomId = TEXT("minecraft:internal/go_to_restrictions_screen");                    // Custom(GO_TO_RESTRICTIONS_SCREEN) (ChatComponent.java:57, :728)
			PromptEv.Hover = 1; PromptEv.HoverText = MCPlainText(MCLang(TEXT("chat_screen.restricted")));                   // messageWithHover's ShowText(message) (RestrictedPrompt :730)
			bHasPrompt = true;
		}
	}
	if (bHasQueue || bHasPrompt || bHasHit) // handleComponentClicked (ChatScreen.java:219-244)
	{
		FMCChatRunEv& Clicked = bHasPrompt ? PromptEv : (bHasQueue ? QueueEv : Hit); // the last registered style containing the point wins (ActiveTextCollector.java:127-131); registration order is rows (:164-192), queue (:193-197), prompt (:199-205)
		if (bShift) { if (Clicked.bHasInsertion) MCHC_InsertBoxText(Box, Clicked.Insertion); } // :221-224 insertText(insertion, false); returns false (:243), the box still takes the click
		else if (Clicked.Click)
		{
			if (Clicked.Click == 6 && Clicked.CustomId == TEXT("minecraft:internal/expand_chat_queue")) { if (MCHudChat_QueueSize() != 0) MCHudChat_ExpandNext(); } // :227-232
			else if (Clicked.Click == 6 && Clicked.CustomId == TEXT("minecraft:internal/go_to_restrictions_screen")) MCHC_OpenRestrictions(); // :233-235
			else MCHC_DispatchClick(Clicked, Box, Conn); // default (:236-237) -> Screen.defaultHandleGameClickEvent (:269-297)
			GChatInitial = Box.Value; // :207 initial = input.getValue()
			return; // :240 the click was handled; :206-209 skips super.mouseClicked
		}
	}
	if (MY >= Box.Y && MY < Box.Y + Box.H) { Box.Click(MX, bShift); GChatBoxDrag = true; } // :212 super.mouseClicked
}
