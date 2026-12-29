// See MCHud.h. Line numbers are gone on purpose: every block names the Java method it ports.
#include "Gui/MCHud.h"
#include "Render/MCEnter.h"
#include "Render/MCUltraFx.h"
#include "Gui/MCDebugOptionsScreen.h"
#include "Gui/MCChat.h"
#include "Entity/MCSkins.h"
#include "Net/MCSignedChat.h"
#include "Net/MCServerPacks.h"
#include "World/MCPackItems.h"
#include "World/MCParticles.h"
#include "Entity/MCBabyDims.h" // Q258: MCEntity_IsPickable/PickRadius/WorldBox/Box in the attack-range crosshair pick
#include "Entity/MCEntityStore.h"
#include "Gui/MCEffectIcons.h"
#include "Gui/MCGuiDraw.h"
#include "Gui/MCHudChat.h" // the ChatListener queue (MCHudChat.cpp): chatDelay routes player and disguised chat through it
#include "Gui/MCHudModes.h"
#include "Gui/MCHudState.h"
#include "Gui/MCMainMenu.h"
#include "Gui/MCRichText.h"
#include "Gui/MCScreen.h" // Q135: GMCScr.Containers/ContainerData — the lectern's wire state mirrored by SyncLectern
#include "Gui/MCScreenOverlays.h"
#include "Gui/MCSpectatorGui.h" // Q212: the spectator hotbar menu (Hud.java:546-551)
#include "Gui/MCTooltip.h"
#include "HAL/PlatformApplicationMisc.h"
#include "Net/MCConnection.h"
#include "Net/MCProtocol.h"
#include "Net/MCServerPacks.h" // GMCServerPacks.ServerKey == MCOwnWorldKey() = isLocalServer (Minecraft.java, as MCHudWidget.cpp:52)
#include "Net/MCOwnServer.h"   // isCurrentlySaving
#include "Player/MCBlockInteractor.h" // Q258: MCRaycastBlocks for the attack-range crosshair hit location
#include "Player/MCHand.h"
#include "Player/MCOptions.h" // Q202: GMCOptions.Get("attackIndicator") (MCOptions.cpp:215-217)
#include "Render/MCGlint.h" // Q280: the glint scroll offsets of TextureTransform.java:31-38 on the hotbar's enchanted items
#include "Render/MCWeather.h" // FMCWeaRandom complete type for MCSound_Random().NextLong() at Hud.tick's portal trigger sound
#include "Sound/MCSoundLoops.h" // Q258: MCSound_Connection() — the live connection for the crosshair pick
#include "Gui/MCIme.h"
#include "Sound/MCSoundManager.h"
#include "Player/MCPhysics.h"
#include "World/MCBlockRegistry.h"
#include "World/MCEnvironment.h"
#include "World/MCItemModels.h"
#include "World/MCSpecialBlocks.h"
#include "World/MCWorldManager.h"
#include "Generated/MCItemIcons.generated.h"
#include "Player/MCOwnRide.h"
#include "mcunreal.h"

FMCHud GMCHud;
float GMCHudViewX = 0, GMCHudViewY = 0; // the view of this frame, set by the controller
bool GMCDebug3DCrosshair = false; // DebugScreenEntries.java:46 "3d_crosshair", default off (DebugScreenEntries.java:104 DebugEntryNoop)
static int32 MCHud_NextChatIndex = 0; // ClientPacketListener.nextChatIndex (:382 int), reset to 0 by handleLogin (:504)

namespace
{
	double NowMs() { return FPlatformTime::Seconds() * 1000.0; }

	const FMCLangEffect* Effect(const TCHAR* Name)
	{
		for (const FMCLangEffect& E : GMCLEffects) if (const FMCEffectInfo* I = MCEffect_Info(E.EffectId)) if (FCString::Strcmp(I->Name, Name) == 0) return &E;
		return nullptr;
	}

	TUniquePtr<FNbtTag> Clone(const FNbtTag& T)
	{
		TUniquePtr<FNbtTag> N = MakeUnique<FNbtTag>(); N->Type = T.Type; N->B = T.B; N->S = T.S; N->I = T.I; N->L = T.L; N->F = T.F; N->D = T.D; N->Str = T.Str;
		N->ByteArray = T.ByteArray; N->IntArray = T.IntArray; N->LongArray = T.LongArray; N->ListElementType = T.ListElementType;
		for (const TUniquePtr<FNbtTag>& E : T.List) N->List.Add(Clone(*E));
		for (const TPair<FString, TUniquePtr<FNbtTag>>& E : T.Compound) N->Compound.Add(E.Key, Clone(*E.Value));
		return N;
	}
	TUniquePtr<FNbtTag> StrTag(const FString& S) { TUniquePtr<FNbtTag> N = MakeUnique<FNbtTag>(); N->Type = ENbtType::String; N->Str = S; return N; }

	// Turns GMCHudChatStripColors on while a chat-bound component is parsed: options.chatColors off strips the § codes
	// (ComponentRenderUtils.java:20-22 stripColor, applied in wrapComponents when the chat wraps its lines).
	struct FMCStripChatColors
	{
		FMCStripChatColors() { Prev = GMCHudChatStripColors; GMCHudChatStripColors = true; }
		~FMCStripChatColors() { GMCHudChatStripColors = Prev; }
		bool Prev = false;
	};

	// ---- book and sign screens ----
	FString SignTextOf(const FNbtTag& T) // replica of the sign-line component reader in MCSpecialBlocks.cpp:65-72 (TextOf)
	{
		if (T.Type == ENbtType::String) return T.Str;
		FString S; if (const FNbtTag* X = T.Find(TEXT(""))) S += SignTextOf(*X); if (const FNbtTag* X = T.Find(TEXT("text"))) S += X->Str;
		if (const FNbtTag* X = T.Find(TEXT("extra"))) for (const TUniquePtr<FNbtTag>& E : X->List) S += SignTextOf(*E);
		for (const TUniquePtr<FNbtTag>& E : T.List) S += SignTextOf(*E);
		return S;
	}
	int32 SignDyeOf(const FString& N) // replica of DyeOf (MCSpecialBlocks.cpp:52): DyeColor ordinal, -1 when unknown (DrawText:86 maps that to 0)
	{
		static const TCHAR* C[16] = { TEXT("white"), TEXT("orange"), TEXT("magenta"), TEXT("light_blue"), TEXT("yellow"), TEXT("lime"), TEXT("pink"), TEXT("gray"), TEXT("light_gray"), TEXT("cyan"), TEXT("purple"), TEXT("blue"), TEXT("brown"), TEXT("green"), TEXT("red"), TEXT("black") };
		for (int32 i = 0; i < 16; ++i) if (N == C[i]) return i;
		return -1;
	}

	// ---- chat ----
	struct FDecoration { FString Key; TArray<int32> Params; TUniquePtr<FNbtTag> Style; }; // ChatTypeDecoration; 0 sender, 1 target, 2 content

	FDecoration Builtin(const FString& Id) // ChatType.bootstrap: the server leaves out what the vanilla pack already has
	{
		FDecoration D; const FString N = Id.Replace(TEXT("minecraft:"), TEXT("")); bool bWhisper = false;
		if (N == TEXT("emote_command")) { D.Key = TEXT("chat.type.emote"); D.Params = { 0, 2 }; }
		else if (N == TEXT("msg_command_incoming")) { D.Key = TEXT("commands.message.display.incoming"); D.Params = { 0, 2 }; bWhisper = true; }
		else if (N == TEXT("msg_command_outgoing")) { D.Key = TEXT("commands.message.display.outgoing"); D.Params = { 1, 2 }; bWhisper = true; }
		else if (N == TEXT("say_command")) { D.Key = TEXT("chat.type.announcement"); D.Params = { 0, 2 }; }
		else if (N == TEXT("team_msg_command_incoming")) { D.Key = TEXT("chat.type.team.text"); D.Params = { 1, 0, 2 }; }
		else if (N == TEXT("team_msg_command_outgoing")) { D.Key = TEXT("chat.type.team.sent"); D.Params = { 1, 0, 2 }; }
		else { D.Key = TEXT("chat.type.text"); D.Params = { 0, 2 }; }
		if (bWhisper) { D.Style = MakeUnique<FNbtTag>(); D.Style->Type = ENbtType::Compound; D.Style->Compound.Add(TEXT("color"), StrTag(TEXT("gray"))); TUniquePtr<FNbtTag> I = MakeUnique<FNbtTag>(); I->Type = ENbtType::Byte; I->B = 1; D.Style->Compound.Add(TEXT("italic"), MoveTemp(I)); }
		return D;
	}

	// ChatType.Bound: type holder, sender name, optional target name. Returns the finished line for Content.
	FMCRichText ReadBoundAndDecorate(UMCConnection& C, FMCReader& R, TUniquePtr<FNbtTag> Content)
	{
		FDecoration D; const int32 Holder = R.ReadVarInt();
		if (Holder == 0) for (int32 i = 0; i < 2; ++i) // inline: chat, then narration
		{
			FDecoration X; X.Key = R.ReadUtf(); const int32 N = R.ReadVarInt(); for (int32 p = 0; p < N && R.Remaining() > 0; ++p) X.Params.Add(R.ReadVarInt());
			X.Style = MakeUnique<FNbtTag>(); FMCNbt_ReadTag(R, *X.Style, true); if (i == 0) D = MoveTemp(X);
		}
		else
		{
			const TArray<TPair<FString, FNbtTag>>* Reg = C.Registries.Find(TEXT("minecraft:chat_type")); const bool bOk = Reg && Reg->IsValidIndex(Holder - 1);
			const FNbtTag* Chat = bOk ? (*Reg)[Holder - 1].Value.Find(TEXT("chat")) : nullptr;
			const FNbtTag* Key = Chat ? Chat->Find(TEXT("translation_key")) : nullptr, *Params = Chat ? Chat->Find(TEXT("parameters")) : nullptr;
			if (Key && Params)
			{
				D.Key = Key->Str; for (const TUniquePtr<FNbtTag>& P : Params->List) D.Params.Add(P->Str == TEXT("sender") ? 0 : P->Str == TEXT("target") ? 1 : 2);
				if (const FNbtTag* St = Chat->Find(TEXT("style"))) D.Style = Clone(*St);
			}
			else D = Builtin(bOk ? (*Reg)[Holder - 1].Key : FString());
		}
		TUniquePtr<FNbtTag> Arg[3]; Arg[2] = MoveTemp(Content);
		Arg[0] = MakeUnique<FNbtTag>(); FMCNbt_ReadTag(R, *Arg[0], true);
		if (R.ReadBool()) { Arg[1] = MakeUnique<FNbtTag>(); FMCNbt_ReadTag(R, *Arg[1], true); }
		FNbtTag T; T.Type = ENbtType::Compound; T.Compound.Add(TEXT("translate"), StrTag(D.Key));
		TUniquePtr<FNbtTag> With = MakeUnique<FNbtTag>(); With->Type = ENbtType::List;
		for (const int32 P : D.Params) With->List.Add(P >= 0 && P < 3 && Arg[P] ? Clone(*Arg[P]) : StrTag(FString()));
		T.Compound.Add(TEXT("with"), MoveTemp(With));
		if (D.Style) for (TPair<FString, TUniquePtr<FNbtTag>>& E : D.Style->Compound) if (E.Key != TEXT("translate") && E.Key != TEXT("with")) T.Compound.Add(E.Key, MoveTemp(E.Value));
		return MCHud_Text(T);
	}

	// MessageSignatureCache: 128 entries, the newest first, what they push out moves on behind them.
	TArray<uint8> SigCache[128];
	void PushSignatures(TArray<TArray<uint8>> Queue)
	{
		const TArray<TArray<uint8>> New = Queue;
		for (int32 i = 0; i < 128 && Queue.Num(); ++i)
		{
			TArray<uint8> Old = MoveTemp(SigCache[i]); SigCache[i] = Queue.Pop();
			if (Old.Num() && !New.Contains(Old)) Queue.Insert(MoveTemp(Old), 0);
		}
	}
	TArray<uint8> ReadPackedSignature(FMCReader& R) // id + 1, or 0 and the whole signature
	{
		const int32 V = R.ReadVarInt(); if (V == 0) return R.ReadBytes(256);
		return V >= 1 && V <= 128 ? SigCache[V - 1] : TArray<uint8>();
	}
}

FMCRichText MCHud_Text(const FNbtTag& T)
{
	return MCHudChat_ParseNbt2(T, [](const FString& Key, const FString& Fallback) { const FString S = MCLang(*Key); return S == Key && !Fallback.IsEmpty() ? Fallback : S; });
}

bool FMCHud::ScreenOpen() const { return GMCChatOpen || bBookOpen || bSignOpen || bAdvOpen || GMCGameScreens.Kind != FMCGameScreens::EKind::None; } // the book, sign and game screens also capture input (AbstractSignEditScreen.java:136-139 isInputCaptured)

// Minecraft.isBlocked (Minecraft.java:2484-2486): not the own or the nil id, and muted or blocked on the social screen.
static bool MCHud_IsBlocked(const FGuid& Id)
{
	const FMCSocialScreen& S = GMCGameScreens.Social; return Id.IsValid() && !(GMCGameScreens.Conn && GMCGameScreens.Conn->GetProfileId() == Id) && (S.Hidden.Contains(Id) || S.Blocked.Contains(Id));
}

bool FMCHud::PlayerChat(UMCConnection& C, FMCReader& R)
{
	FMCStripChatColors StripGuard; // chatColors strip covers every parse below (ComponentRenderUtils.java:20-22)
	const int32 ExpectedChatIndex = MCHud_NextChatIndex++; // CPL:971
	const int32 GlobalIndex = R.ReadVarInt(); // ClientboundPlayerChatPacket.java:29-30 VAR_INT globalIndex
	if (GlobalIndex != ExpectedChatIndex) { C.Disconnect(MCLang(TEXT("multiplayer.disconnect.bad_chat_index"))); return true; } // CPL:972-974 mismatch -> disconnect(BAD_CHAT_INDEX) (:355)
	const FGuid Sender = R.ReadUUID(); const int32 Index = R.ReadVarInt(); // sender, index
	TArray<uint8> Sig; if (R.ReadBool()) Sig = R.ReadBytes(256);
	const FString Signed = R.ReadUtf(256); const int64 Time = R.ReadLong(); const int64 Salt = R.ReadLong(); // content, time, salt
	TArray<TArray<uint8>> Seen; const int32 N = R.ReadVarInt(); for (int32 i = 0; i < N && R.Remaining() > 0; ++i) { TArray<uint8> S = ReadPackedSignature(R); if (!S.Num()) { C.Disconnect(MCLang(TEXT("multiplayer.disconnect.invalid_packet"))); return true; } Seen.Add(MoveTemp(S)); } // CPL:976-979 body().unpack empty (packed signature id past the cache end) -> disconnect(INVALID_PACKET) (:353); LastSeenMessages.Packed.unpack (LastSeenMessages.java:49-62) fails the whole body on the first miss
	TUniquePtr<FNbtTag> Content = StrTag(Signed); bool bRestyled = false;
	if (R.ReadBool())
	{
		Content = MakeUnique<FNbtTag>(); FMCNbt_ReadTag(R, *Content, true);
		for (const FMCTextRun& T : MCHud_Text(*Content)) bRestyled |= T.Font != 0;
	}
	const int32 Filter = R.ReadVarInt(); if (Filter == 2) { R.Skip(R.ReadVarInt()); } // BitSet as bytes
	FMCTabList::FEntry* From = Tab.Entries.FindByPredicate([&Sender](const FMCTabList::FEntry& E) { return E.Id == Sender; }); TArray<uint8> Raw = Sig; bool bError = !From; // CPL:990-1008
	if (From && From->Chat.Has()) bError = !GMCSignedChat.Verify(From->Chat, Sender, Index, Salt, Time, Signed, Seen, Sig); else if (From) { bError = GMCSignedChat.bEnforced; Sig.Reset(); } // KeyBased, REJECT_ALL or ACCEPT_UNSIGNED
	if (bError) { Content = StrTag(MCLang(TEXT("chat.validation_error"))); TUniquePtr<FNbtTag> E = MakeUnique<FNbtTag>(); E->Type = ENbtType::Compound; TUniquePtr<FNbtTag> It = MakeUnique<FNbtTag>(); It->Type = ENbtType::Byte; It->B = 1; E->Compound.Add(TEXT("text"), MoveTemp(Content)); E->Compound.Add(TEXT("color"), StrTag(TEXT("red"))); E->Compound.Add(TEXT("italic"), MoveTemp(It)); Content = MoveTemp(E); }
	const FMCRichText Line = ReadBoundAndDecorate(C, R, MoveTemp(Content));
	if (Raw.Num()) Seen.Add(Raw); PushSignatures(MoveTemp(Seen));
	if (bError) { GMCSignedChat.Processed(Raw, false); if (!MCHud_IsBlocked(Sender) && MCMC_CanReceivePlayerChat()) MCHudChat_Enqueue(Line, FMCChat::Error, TArray<uint8>(), FString()); return true; } // handleChatMessageError
	const auto Drop = [&Sig] { GMCSignedChat.Processed(Sig, false); return true; }; if (Filter == 1) return Drop();
	// ChatTrustLevel.evaluate
	const int64 Now = (int64)(FDateTime::UtcNow() - FDateTime::FromUnixTimestamp(0)).GetTotalMilliseconds();
	const uint8 Tag = Sig.Num() == 0 || Now > Time + 7 * 60000 ? FMCChat::NotSecure : !MCTextString(Line).Contains(Signed, ESearchCase::CaseSensitive) || bRestyled ? FMCChat::Modified : FMCChat::None;
	const bool bOwn = Sender == C.GetProfileId() && GMCServerPacks.ServerKey == MCOwnWorldKey(); // isSenderLocalPlayer: always secure in the own world
	if (!bOwn && Tag == FMCChat::NotSecure && GMCOptions.Get(TEXT("onlyShowSecureChat")) > 0.5) return Drop();
	if (MCHud_IsBlocked(Sender)) return Drop(); // ChatListener.java:164: a muted player's message is dropped
	// ChatListener.java:164-170: canReceivePlayerMessages
	// drops the message unless chatVisibility is FULL (Minecraft.java:2508-2509, ChatRestriction.java:25-30, :60-63).
	if (!MCMC_CanReceivePlayerChat()) return Drop(); MCHudChat_Enqueue(Line, bOwn ? (uint8)FMCChat::None : Tag, Sig, !bOwn && Tag == FMCChat::Modified ? Signed : FString()); // handlePlayerChatMessage (ChatListener.java:96-104) via handleMessage (:83-89): the delay queues it, carrying the signed content for the modified tag's tooltip
	return true;
}

bool FMCHud::Packet(UMCConnection& C, uint8 Id, FMCReader& R)
{
	using namespace MC264;
	// Absent from MCProtocol.h: counted from 0 in the GameProtocols.java clientbound list, id = line - 141 (the bundle delimiter consumes 0x00).
	constexpr uint8 PLAY_CB_SELECT_ADVANCEMENTS_TAB = 0x58; // GameProtocols.java:229, 229 - 141 = 88
	constexpr uint8 PLAY_CB_UPDATE_ADVANCEMENTS = 0x86;     // GameProtocols.java:275, 275 - 141 = 134
	constexpr uint8 PLAY_CB_OPEN_BOOK = 0x3C;               // GameProtocols.java:201, 201 - 141 = 60 (outgoing: PLAY_SB_EDIT_BOOK 0x18, GameProtocols.java:93)
	constexpr uint8 PLAY_CB_OPEN_SIGN_EDITOR = 0x3E;        // GameProtocols.java:203, 203 - 141 = 62 (outgoing: PLAY_SB_SIGN_UPDATE 0x3E, GameProtocols.java:131)
	const auto Text = [](const FNbtTag& T) { return MCHud_Text(T); };
	const auto Component = [&R] { FNbtTag T; FMCNbt_ReadTag(R, T, true); return MCHud_Text(T); };
	switch (Id)
	{
	case PLAY_CB_BOSS_EVENT: Boss.Read(R, NowMs(), Text); return true;
	case PLAY_CB_CLEAR_TITLES: Titles.Clear(R.ReadBool()); return true;
	case PLAY_CB_COOLDOWN: Cooldowns.Read(R); return true;
	case PLAY_CB_COMMAND_SUGGESTIONS: Chat.Suggestions(R); return true;
	case PLAY_CB_INITIALIZE_BORDER: Border.ReadInitialize(R); return true;
	case PLAY_CB_SET_BORDER_CENTER: Border.ReadCenter(R); return true;
	case PLAY_CB_SET_BORDER_LERP_SIZE: Border.ReadLerpSize(R); return true;
	case PLAY_CB_SET_BORDER_SIZE: Border.ReadSize(R); return true;
	case PLAY_CB_SET_BORDER_WARNING_DELAY: Border.ReadWarningDelay(R); return true;
	case PLAY_CB_SET_BORDER_WARNING_DISTANCE: Border.ReadWarningDistance(R); return true;
	case PLAY_CB_PLAYER_INFO_REMOVE: Tab.ReadRemove(R); return true;
	case PLAY_CB_PLAYER_INFO_UPDATE: Tab.ReadUpdate(R, Text); return true;
	case PLAY_CB_TAB_LIST: Tab.ReadHeaderFooter(R, Text); return true;
	case PLAY_CB_RESET_SCORE: Score.ReadResetScore(R); return true;
	case PLAY_CB_SET_DISPLAY_OBJECTIVE: Score.ReadDisplay(R); return true;
	case PLAY_CB_SET_OBJECTIVE: Score.ReadObjective(R, Text); return true;
	case PLAY_CB_SET_PLAYER_TEAM: Score.ReadTeam(R, Text); return true;
	case PLAY_CB_SET_SCORE: Score.ReadScore(R, Text); return true;
	case PLAY_CB_SELECT_ADVANCEMENTS_TAB:
	{
		const FString Sel = R.ReadBool() ? R.ReadUtf() : FString(); // ClientboundSelectAdvancementsTabPacket.java:20-26: optional Identifier
		// ClientPacketListener.java:1585-1594: setSelectedTab(holder or null, false), no packet; ClientAdvancements.java:97-102 keeps the field, AdvancementsScreen.java:292-295 maps it to tabs
		AdvScreen.Selected = -1;
		for (int32 i = 0; i < AdvScreen.Tabs.Num(); ++i) if (AdvScreen.Tabs[i].Root == Sel) { AdvScreen.Selected = i; break; }
		return true;
	}
	case PLAY_CB_UPDATE_ADVANCEMENTS:
	{
		const auto ReadIcon = [&C](FMCReader& Rd, int32& ItemId) -> bool
		{
			ItemId = Rd.ReadVarInt(); Rd.ReadVarInt(); // DisplayInfo.java:65 icon = ItemStackTemplate: Item id (VarInt), count (VAR_INT) (ItemStackTemplate.java:30-34)
			FMCEquipItem It; return MC_ReadItemPatch(Rd, &C.Registries, &It); // ItemStackTemplate.java:36 DataComponentPatch
		};
		Advancements.Read(R, Text, ReadIcon); // ClientAdvancements.java:38-56: tree update, removed set, progress
		for (const FString& ToastId : Advancements.NewToasts) // ClientAdvancements.java:68-71: AdvancementToast per done advancement
			if (const FMCAdvancements::FEntry* Entry = Advancements.All.Find(ToastId))
			{
				FMCToast T; T.Kind = FMCToast::EKind::Advancement; T.Title = Entry->Title; T.ItemId = Entry->IconItem; T.FrameType = Entry->Type; // AdvancementToast.java:20-27: title, display icon, frame type
				Toasts.Add(T);
			}
		Advancements.NewToasts.Reset();
		RebuildAdvTabs(); // ClientPacketListener.java:1580-1583 -> ClientAdvancements listener -> AdvancementsScreen.onAdvancementsUpdated (:242-290)
		return true;
	}
	case PLAY_CB_OPEN_BOOK: OpenBookView(R.ReadVarInt()); return true; // ClientboundOpenBookPacket.java:14-17: InteractionHand enum id (MAIN_HAND 0, OFF_HAND 1; InteractionHand.java:10-13)
	case PLAY_CB_OPEN_SIGN_EDITOR:
	{
		const int64 Pos = R.ReadLong(); int32 PX = 0, PY = 0, PZ = 0; FMCReader::UnpackBlockPos(Pos, PX, PY, PZ); // ClientboundOpenSignEditorPacket.java:14-17: BlockPos long + SignTextSlot VarInt
		OpenSignEditor(C, PX, PY, PZ, R.ReadVarInt());
		return true;
	}
	case PLAY_CB_SET_ACTION_BAR_TEXT: Titles.SetActionBar(Component(), false); return true;
	case PLAY_CB_SET_SUBTITLE_TEXT: Titles.SetSubtitle(Component()); return true;
	case PLAY_CB_SET_TITLE_TEXT: Titles.SetTitle(Component()); return true;
	case PLAY_CB_SET_TITLES_ANIMATION: { const int32 In = R.ReadInt(), Stay = R.ReadInt(), Out = R.ReadInt(); Titles.SetTimes(In, Stay, Out); return true; }
	case PLAY_CB_WAYPOINT: Ways.Read(R); return true;
	case PLAY_CB_SYSTEM_CHAT:
	{
		// the component is read before the action-bar flag as before; the parse moves into each branch so only the chat
		// branch strips § codes (the action bar goes through handleOverlay, ChatListener.java:233-236, which does not)
		TUniquePtr<FNbtTag> T = MakeUnique<FNbtTag>(); FMCNbt_ReadTag(R, *T, true);
		const bool bActionBar = R.ReadBool();
		if (bActionBar) { Titles.SetActionBar(MCHud_Text(*T), false); return true; }
		// handleSystemMessage (ChatListener.java:214-231): with hideMatchedNames on, a line that names a muted player as "<name>" is
		// dropped (guessChatUUID :238-242). canReceiveSystemMessages (:219): HIDDEN removes it (ChatRestriction.java:16-24, :65-68).
		if (GMCOptions.Get(TEXT("hideMatchedNames")) != 0.0)
		{
			const FString Plain = MCTextString(MCHud_Text(*T)); const int32 Lt = Plain.Find(TEXT("<"), ESearchCase::CaseSensitive), Gt = Lt == INDEX_NONE ? INDEX_NONE : Plain.Find(TEXT(">"), ESearchCase::CaseSensitive, ESearchDir::FromStart, Lt + 1);
			if (Gt != INDEX_NONE) { const FString Name = Plain.Mid(Lt + 1, Gt - Lt - 1); for (const FMCTabList::FEntry& E : Tab.Entries) if (E.Name == Name && MCHud_IsBlocked(E.Id)) return true; }
		}
		FMCStripChatColors StripGuard;
		if (MCMC_CanReceiveSystemChat()) MCHudChat_SystemFromServer(MCHud_Text(*T));
		return true;
	}
	case PLAY_CB_DISGUISED_CHAT:
	{
		FMCStripChatColors StripGuard; // the disguised message is player chat for the colors too (ComponentRenderUtils.java:20-22)
		TUniquePtr<FNbtTag> T = MakeUnique<FNbtTag>(); FMCNbt_ReadTag(R, *T, true);
		const FMCRichText Line = ReadBoundAndDecorate(C, R, MoveTemp(T));
		if (MCMC_CanReceivePlayerChat()) MCHudChat_Enqueue(Line, FMCChat::System + 1, TArray<uint8>(), FString()); // handleDisguisedChatMessage (ChatListener.java:133-148): also via handleMessage (:83-89); canReceivePlayerMessages gate at :137; System + 1 marks GuiMessageTag.system()'s tooltip (:139)
		return true;
	}
	case PLAY_CB_PLAYER_CHAT: return PlayerChat(C, R);
	case PLAY_CB_DELETE_CHAT: { const TArray<uint8> S = ReadPackedSignature(R); if (!S.Num()) { C.Disconnect(MCLang(TEXT("multiplayer.disconnect.invalid_packet"))); return true; } Chat.Delete(S); return true; } // CPL:1014-1018 handleDeleteChat: signature unpack empty -> disconnect(INVALID_PACKET)
	case PLAY_CB_SET_ENTITY_LINK: { const int32 Src = R.ReadInt(), Dst = R.ReadInt(); if (Dst == 0) Leash.Remove(Src); else Leash.Add(Src, Dst); if (FMCEntityRecord* E = C.EntityStore.Find(Src)) E->LeashHolder = Dst; return true; }
	case PLAY_CB_SET_PASSENGERS:
	{
		const int32 V = R.ReadVarInt(), N = R.ReadVarInt(); TArray<int32> P; for (int32 i = 0; i < N && R.Remaining() > 0; ++i) P.Add(R.ReadVarInt());
		if (FMCEntityRecord* E = C.EntityStore.Find(V))
		{
			for (const int32 O : E->Passengers) if (FMCEntityRecord* K = O == C.JoinGamePlayerId ? &C.Self : C.EntityStore.Find(O); K && K->Vehicle == V) K->Vehicle = 0;
			for (const int32 O : P) if (FMCEntityRecord* K = O == C.JoinGamePlayerId ? &C.Self : C.EntityStore.Find(O)) K->Vehicle = V;
			E->Passengers = P;
		}
		if (P.Contains(C.JoinGamePlayerId)) Vehicle = V; else if (Vehicle == V) Vehicle = -1;
		if (P.Num()) Passengers.Add(V, MoveTemp(P)); else Passengers.Remove(V);
		return true;
	}
	default: return false;
	}
}

// AdvancementWidget.createWidget (AdvancementWidget.java:79-82) + constructor (:56-77): the widget is only built when the display is present, checked by the caller.
FMCAdvNode FMCHud::MakeAdvNode(const FMCAdvancements::FEntry& E)
{
	FMCAdvNode N;
	N.Id = E.Id; N.Title = E.Title; N.Description = E.Description; N.IconItem = E.IconItem; N.Type = E.Type; // AdvancementWidget.java:57, 60, 66-69, 76, 167
	N.X = (float)FMath::FloorToInt(E.X * 28.0F); N.Y = (float)FMath::FloorToInt(E.Y * 27.0F); // :61-62 Mth.floor(node.x() * 28.0F), Mth.floor(node.y() * 27.0F)
	N.bHidden = E.bHidden; N.bDone = Advancements.IsDone(E); N.Percent = Advancements.Percent(E); // :158-159 hidden flag, progress.isDone(), progress.getPercent()
	if (!E.Done.IsEmpty() && E.Requirements.Num() > 1) // AdvancementProgress.getProgressText (:128-140): null when criteria are empty or there is at most one requirement set
	{
		int32 Complete = 0; // :138, 142-144 countCompletedRequirements: one per requirement set with any criterion done
		for (const TArray<FString>& Set : E.Requirements)
			for (const FString& Name : Set)
				if (const int64* Obtained = E.Done.Find(Name); Obtained && *Obtained != 0) { ++Complete; break; } // isCriterionDone (:113-116)
		N.ProgressText = FString::Printf(TEXT("%d/%d"), Complete, E.Requirements.Num()); // :139 "advancements.progress" component; Q42 convention: plain "n/m", "" = null
	}
	FString Cur = E.Parent; // findFirstVisibleParent (:120-126): step to the parent while it has no display; "" = no parent widget (attachToParent :305-315)
	while (!Cur.IsEmpty())
	{
		const FMCAdvancements::FEntry* P = Advancements.All.Find(Cur);
		if (!P) { Cur.Empty(); break; }
		if (P->bDisplay) break;
		Cur = P->Parent;
	}
	N.Parent = Cur;
	return N;
}

// AdvancementsScreen.onAdvancementsUpdated (AdvancementsScreen.java:242-290), rebuilt from FMCAdvancements::All.
void FMCHud::RebuildAdvTabs()
{
	const TArray<FMCAdvTab> Old = AdvScreen.Tabs; // :243 Map.copyOf(oldTabs)
	const FString OldRoot = AdvScreen.Selected >= 0 && AdvScreen.Selected < Old.Num() ? Old[AdvScreen.Selected].Root : FString(); // :282-284 re-select by the old selected root
	AdvScreen.Tabs.Reset(); // :244
	for (const TPair<FString, FMCAdvancements::FEntry>& KV : Advancements.All) // tree.roots() (:247): roots in tree order; All is the tree (ClientAdvancements.java:28)
	{
		const FMCAdvancements::FEntry& E = KV.Value;
		if (!E.Parent.IsEmpty() || !E.bDisplay || E.Background.IsEmpty()) continue; // AdvancementTab.create (AdvancementTab.java:172-194): null root display or empty background -> no tab
		FMCAdvTab T; T.Root = E.Id; T.Background = E.Background; T.Title = E.Title; T.IconItem = E.IconItem; // AdvancementTab.java:40-59: root widget first, icon = root display icon, title = root display title
		T.Nodes.Add(MakeAdvNode(E)); // AdvancementTab.java:52 addWidget(root); createWidget returns null without a display (:79-82)
		for (const FMCAdvTab& O : Old) if (O.Root == E.Id) { T.ScrollX = O.ScrollX; T.ScrollY = O.ScrollY; T.bCentered = O.bCentered; break; } // :252-255 copyPosition (AdvancementTab.java:61-69); centerIfNeeded runs in Draw (MCAdvancementScreen.cpp)
		AdvScreen.Tabs.Add(MoveTemp(T)); // :257 tabs.put(rootHolder, newTab)
	}
	for (const TPair<FString, FMCAdvancements::FEntry>& KV : Advancements.All) // tree.tasks() (:262-267): non-root nodes in tree order
	{
		const FMCAdvancements::FEntry& E = KV.Value;
		if (E.Parent.IsEmpty() || !E.bDisplay) continue; // roots handled above; createWidget is null without a display (AdvancementWidget.java:79-82)
		FString Root = E.Id; for (const FMCAdvancements::FEntry* Up = Advancements.All.Find(Root); Up && !Up->Parent.IsEmpty(); Up = Advancements.All.Find(Root)) Root = FString(Up->Parent); // AdvancementNode.root() walks the parent chain
		for (FMCAdvTab& T : AdvScreen.Tabs) if (T.Root == Root) { T.Nodes.Add(MakeAdvNode(E)); break; } // :263-266 getTab(task) -> tab.addAdvancement (AdvancementTab.java:214-219); null tab = skipped
	}
	// Progress is already folded into the nodes by MakeAdvNode (AdvancementsScreen.java:273-281 setProgress reads the same ClientAdvancements progress map).
	AdvScreen.Selected = -1;
	for (int32 i = 0; i < AdvScreen.Tabs.Num(); ++i) if (AdvScreen.Tabs[i].Root == OldRoot) { AdvScreen.Selected = i; return; } // :282-284: the old root still has a tab
	if (AdvScreen.Tabs.Num()) { AdvScreen.Selected = 0; if (SendSeen) SendSeen(AdvScreen.Tabs[0].Root, false); } // :286-289: first tab + setSelectedTab(root, true) -> openedTab (ClientAdvancements.java:91-95)
}

// Opening the screen: AdvancementsScreen.init (AdvancementsScreen.java:63-79) clears the tabs and the selection, then setListener fires onAdvancementsUpdated (ClientAdvancements.java:105-111), which lands on the first tab and sends openedTab (:286-289).
bool FMCHud::OpenAdvancements()
{
	AdvScreen.Tabs.Reset(); AdvScreen.Selected = -1; AdvScreen.Fade = 0; AdvScreen.bScrolling = false; AdvScreen.bClosed = false; // :66-67 tabs.clear(), selectedTab = null; fresh screen state
	RebuildAdvTabs(); // setListener (:107-108) -> onAdvancementsUpdated: oldTabs is empty here, so scroll positions reset like vanilla
	return AdvScreen.Tabs.Num() > 0;
}

// AdvancementsScreen.mouseClicked left-button tab loop (AdvancementsScreen.java:118-123) -> ClientAdvancements.setSelectedTab(root, true) (ClientAdvancements.java:91-103).
void FMCHud::SelectTab(int32 Id)
{
	if (Id < 0 || Id >= AdvScreen.Tabs.Num()) return;
	AdvScreen.Selected = Id; // :120 setSelectedTab(tab.getRootAdvancement(), true); onSelectedTabChanged maps it back to the same tab
	if (SendSeen) SendSeen(AdvScreen.Tabs[Id].Root, false); // ClientAdvancements.java:93-95: ServerboundSeenAdvancementsPacket.openedTab(holder), sent even when the tab did not change
}

// EditBox.setValue (:101-109): truncate to maxLength, cursor and highlight to the end, scroll — the END key runs the same
// path as FMCChat::SetValue (MCHudChat.cpp:112-115); the box must be focused for Key to act (:286-288).
static void MCHud_SetBoxValue(FMCEditBox& Box, const FString& V)
{
	Box.Value = V.Left(Box.MaxLength); Box.DisplayPos = 0; Box.Cursor = Box.Highlight = 0;
	FString Clip; Box.Key(1073741901, false, false, Clip); // GLFW_KEY_END (EditBox.java:307-309)
}

// MultilineTextField.setValue (MTF:78-86) via BES:155 updatePageContent: setValue(pages.get(currentPage), true) — the book's
// allowOverflow bypasses the line-limit check; SetValue itself truncates to MaxLength and reflows.
static void MCHud_SetBoxValue(FMCMultiLineBox& Box, const FString& V) { Box.TextColor = Box.CursorColor = -16777216; Box.bShadow = Box.bBackground = false; Box.SetValue(V, true); } // BookEditScreen.java:77-83

// ClientPacketListener.handleOpenBook (ClientPacketListener.java:2029-2036): held item -> BookAccess.fromItem (BookViewScreen.java:303-312);
// non-null -> BookViewScreen. Pages come from FSlot.Ext.Pages, captured by MCConnection.cpp FMC_InvReadBookContent
// (written_book_content Component runs / writable_book_content strings, Filterable raw value).
void FMCHud::OpenBookView(int32 Hand)
{
	const int32 Slot = Hand == 0 ? 36 + FMath::Clamp(GMCHudState.SelectedSlot, 0, 8) : 45; // player.getItemInHand(hand): MAIN_HAND hotbar (slot 36 + selected), OFF_HAND slot 45 (InteractionHand.java:10-13)
	const FMCHudState::FSlot& Held = GMCHudState.Inventory[Slot];
	const FString Name = Held.ItemId > 0 ? MCItemModels::NameOf(Held.ItemId) : FString();
	if (Held.Count <= 0 || (Name != TEXT("written_book") && Name != TEXT("writable_book"))) return; // fromItem returns null for anything else (BookViewScreen.java:303-312)
	Book.Pages = Held.Ext.Pages; Book.Page = 0; Book.bEditable = false; Book.bSigning = false; Book.bLectern = false; // fresh BookViewScreen state, BVS pages = BookAccess (BVS:294-301)
	Book.Title = Held.Ext.BookTitle; Book.Author = Held.Ext.BookAuthor; // written_book title/author (WrittenBookContent.java:55-58); BVS itself shows neither
	BookPages.Reset(); for (const FMCRichText& P : Book.Pages) BookPages.Add(MCTextString(P)); // plain mirror: the draw block rebuilds Book.Pages from BookPages when the counts differ, so both must agree
	bBookOpen = true; bSignOpen = false; // setScreen replaces any open screen
}

// Q135: LecternScreen (LecternScreen.java:30-42) — full-screen book view with bLectern; the book is the
// container's slot 0 (LecternMenu.java:29-35) and the page its data 0 (:36, :95-97). Pages/page arrive with
// 0x13/0x14 AFTER OPEN_SCREEN, so SyncLectern mirrors GMCScr each frame like the screen's listeners (LS:97-104).
void FMCHud::OpenLecternBook(int32 ContainerId)
{
	LecternContainerId = ContainerId;
	Book.Pages.Reset(); Book.Page = 0; Book.bEditable = false; Book.bSigning = false; Book.bLectern = true; // BVS:294-301 fresh view state; take-book is the only edit, gated by mayBuild (LecternMenu.java:58-61)
	Book.Title = Book.Author = FString(); // BVS itself shows neither (OpenBookView parity)
	BookPages.Reset(); BookPages.Add(FString()); Book.Pages.Add(MCPlainText(FString())); // EMPTY_ACCESS = one empty page (BookViewScreen.java:41) until the bookChanged listener fires
	bBookOpen = true; bSignOpen = false; // setScreen replaces any open screen
}

// Q135: LecternScreen listeners, mirrored per frame from the wire state GMCScr already keeps:
// slotChanged -> bookChanged (LS:97-100): BookAccess.fromItem(menu.getBook()) or EMPTY_ACCESS (BVS:303-312);
// dataChanged id 0 -> pageChanged -> setPage(menu.getPage()) (LS:102-104), clamped by getPageInRange (BVS:81-95).
// Sources: GMCScr.Containers (0x13/0x15 mirror, MCConnection.cpp:3250-3262/3368-3370), ContainerData (0x14, :3310).
void FMCHud::SyncLectern()
{
	const TArray<FMCHudState::FSlot>* Slots = GMCScr.Containers.Find(LecternContainerId);
	if (!Slots || !Slots->IsValidIndex(0)) return; // container state not in yet
	const FMCHudState::FSlot& S = (*Slots)[0];
	const FString Name = S.ItemId > 0 ? MCItemModels::NameOf(S.ItemId) : FString();
	if (S.Count > 0 && (Name == TEXT("written_book") || Name == TEXT("writable_book"))) // BookAccess.fromItem (BVS:303-312)
	{
		TArray<FString> NewPages; for (const FMCRichText& P : S.Ext.Pages) NewPages.Add(MCTextString(P));
		bool bSame = NewPages.Num() == BookPages.Num();
		if (bSame) for (int32 I = 0; I < NewPages.Num(); ++I) if (NewPages[I] != BookPages[I]) { bSame = false; break; }
		if (!bSame) { BookPages = NewPages; Book.Pages = S.Ext.Pages; } // bookChanged: both mirrors replaced, counts kept equal for the Draw-block page-indicator rebuild
	}
	else if (!BookPages.IsEmpty()) { BookPages.Reset(); BookPages.Add(FString()); Book.Pages.Reset(); Book.Pages.Add(MCPlainText(FString())); } // EMPTY_ACCESS when the slot is empty or not a book (BVS:41, 303-312)
	const int32 Page = GMCScr.ContainerData.FindRef(LecternContainerId).FindRef(0); // data 0 = current page (LecternMenu.java:36 addDataSlots, getPage :95-97)
	Book.Page = FMath::Clamp(Page, 0, FMath::Max(BookPages.Num() - 1, 0)); // setPage -> getPageInRange clamp(page, 0, max(pageCount - 1, 0)) (BVS:81-95)
}

// LocalPlayer.openItemGui (LocalPlayer.java:661-666): WritableBookContent !
// Pages come from FSlot.Ext.Pages (MCConnection.cpp FMC_InvReadBookContent); the BES ctor (BookEditScreen.java:58-61)
// takes content.getPages() as strings and adds one blank page when the content is empty.
void FMCHud::OpenBookEdit(int32 Hand)
{
	const int32 Slot = Hand == 0 ? 36 + FMath::Clamp(GMCHudState.SelectedSlot, 0, 8) : 45; // same hand rule (InteractionHand.java:10-13)
	const FMCHudState::FSlot& Held = GMCHudState.Inventory[Slot];
	if (Held.Count <= 0 || MCItemModels::NameOf(Held.ItemId) != TEXT("writable_book")) return; // WritableBookItem.getPages == null otherwise (LocalPlayer.java:661)
	BookHand = Hand; BookPages.Reset(); for (const FMCRichText& P : Held.Ext.Pages) BookPages.Add(MCTextString(P)); // content.getPages(filterEnabled) as strings (BES:58)
	if (BookPages.IsEmpty()) BookPages.Add(FString()); // BES:59-61: pages empty -> add ""
	Book.Pages = Held.Ext.Pages; Book.Page = 0; Book.bEditable = true; Book.bSigning = false; Book.bLectern = false; // counts match BookPages, so the draw-block rebuild keeps these rich pages
	Book.Title = Held.Ext.BookTitle; Book.Author = Held.Ext.BookAuthor; // writable_book carries neither (empty); the sign screen uses titleValue "" (BSS:30) and the owner name (BSS:38)
	BookTitleBox.bFocused = false; BookPageBox.bFocused = true;
	BookPageBox.MaxLength = 1024; BookPageBox.LineLimit = 126 / 9; // init sets the limits before setValue (:84-85)
	MCHud_SetBoxValue(BookPageBox, BookPages[0]); // init setValue(pages.get(0)) (BES:88) + setInitialFocus (BES:117-120) puts the caret at the end
	bBookOpen = true; bSignOpen = false; // setScreen replaces any open screen
}

void FMCHud::SyncBookPage() { if (BookPages.IsValidIndex(Book.Page)) BookPages[Book.Page] = BookPageBox.Value; } // BES:86 setValueListener: pages.set(currentPage, value)

void FMCHud::BookPageBack()
{
	SyncBookPage();
	if (Book.Page > 0) --Book.Page; // pageBack (BookEditScreen.java:131-135)
	MCHud_SetBoxValue(BookPageBox, BookPages.IsValidIndex(Book.Page) ? BookPages[Book.Page] : FString()); // updatePageContent (:154-156): setValue(pages.get(currentPage))
}

void FMCHud::BookPageForward()
{
	SyncBookPage();
	if (Book.Page < BookPages.Num() - 1) ++Book.Page; // pageForward (BookEditScreen.java:141-142)
	else
	{
		if (BookPages.Num() < 100) BookPages.Add(FString()); // appendPageToBook (:183-187): only below MAX_PAGE_COUNT 100
		if (Book.Page < BookPages.Num() - 1) ++Book.Page; // :144-147 then move on if a page was added
	}
	MCHud_SetBoxValue(BookPageBox, BookPages.IsValidIndex(Book.Page) ? BookPages[Book.Page] : FString()); // updatePageContent (:154-156): setValue(pages.get(currentPage))
}

void FMCHud::BookSaveChanges()
{
	SyncBookPage();
	while (BookPages.Num() > 0 && BookPages.Last().IsEmpty()) BookPages.Pop(); // eraseEmptyTrailingPages (BookEditScreen.java:164-170)
	const int32 Slot = BookHand == 0 ? GMCHudState.SelectedSlot : 40; // saveChanges (:175): hand == MAIN_HAND ? getSelectedSlot() : 40
	if (SendEditBook) SendEditBook(Slot, BookPages, false, FString()); // :176 ServerboundEditBookPacket(slot, pages, Optional.empty())
	bBookOpen = false; // :99 Done -> setScreen(null) after saveChanges (:98-101)
}

void FMCHud::BookFinalize()
{
	const int32 Slot = BookHand == 0 ? GMCHudState.SelectedSlot : 40; // BookSignScreen.saveChanges (:69): same hand rule
	if (SendEditBook) SendEditBook(Slot, BookPages, true, BookTitleBox.Value.TrimStartAndEnd()); // :70 Optional.of(getValue().trim()); no eraseEmptyTrailingPages here
	bBookOpen = false; // :44-45 Finalize -> saveChanges + setScreen(null)
}

void FMCHud::BookBoxKey(FMCEditBox& Box, int32 Vk, bool bShift, bool bCtrl)
{
	// EditBox.keyPressed; the clipboard handshake as FMCChat::Key (MCHudChat.cpp:217-219): paste reads first, copy after when the box changed it.
	const FString Before = Box.Value; FString Clip; if (Vk == 118) FPlatformApplicationMisc::ClipboardPaste(Clip); // 'v' shortcut (IWM:74-75)
	const FString Had = Clip; Box.Key(Vk, bShift, bCtrl, Clip);
	if (Vk != 118 && Clip != Had) FPlatformApplicationMisc::ClipboardCopy(*Clip);
	if (Box.Value != Before) Book.Title = Box.Value; // BSS:54 responder keeps the title for the Finalize button
}

void FMCHud::BookBoxKey(FMCMultiLineBox& Box, int32 Vk, bool bShift, bool bCtrl)
{
	// MultilineTextField.keyPressed (MTF:188-290); the clipboard handshake as the FMCEditBox overload above: paste reads first, copy after when the box changed it.
	const FString Before = Box.Value; FString Clip; if (Vk == 118) FPlatformApplicationMisc::ClipboardPaste(Clip); // 'v' shortcut (IWM:74-75)
	const FString Had = Clip; Box.Key(Vk, bShift, bCtrl, Clip);
	if (Vk != 118 && Clip != Had) FPlatformApplicationMisc::ClipboardCopy(*Clip);
	if (Box.Value != Before) SyncBookPage(); // BES:86 BES:86 , BES:204
}

void FMCHud::BookClick(int32 GuiW, int32 GuiH, double X, double Y, bool bShift)
{
	if (Book.bSigning)
	{
		// titleBox is added before the buttons (BookSignScreen.java:48, 56-60); EditBox.onClick only fires while over the box (AW mouseClicked containsXY, AW:122-131).
		const int32 TX = (GuiW - 114) / 2 - 3; // BSS:48 setX((width - 114) / 2 - 3), setY(50), 114x20 (:48)
		if (X >= TX && X < TX + 114 && Y >= 50 && Y < 70) { BookPageBox.bFocused = false; BookTitleBox.bFocused = true; BookTitleBox.Click(X, bShift); return; }
	}
	else if (Book.bEditable)
	{
		const int32 PX = (GuiW - 114) / 2 - 8; // BES:81 setX((width - 114) / 2 - 8), setY(28), build(font, 122, 134) (:82-83)
		if (X >= PX && X < PX + 122 && Y >= 28 && Y < 162) { BookTitleBox.bFocused = false; BookPageBox.bFocused = true; BookPageBox.Click(X, Y, bShift); return; }
	}
	switch (Book.Hit(GuiW, GuiH, X, Y))
	{
	// Q473 gap1: mouse click sounds. AW:122-131 mouseClicked plays playDownSound BEFORE onClick; PageButton
	// overrides it (PB:43-48): playTurnSound -> item.book.page_turn forUI, false -> NOTHING (no else).
	// playTurnSound: plain view TRUE (CPL:2029-2036 openBook -> BVS:60-62 BookAccess ctor), edit TRUE (BES:90-91),
	// lectern FALSE (LS:30-32 no super call -> implicit no-arg BVS:64-66); other buttons are plain Buttons -> ui.button.click (AW:177-183).
	case FMCBookScreen::EHit::Back: if (Book.bEditable || !Book.bLectern) MCSoundManager::PlayUi(TEXT("item.book.page_turn")); BookPageBack(); break; // pageBack (BES:90-91 / BVS:122-128)
	case FMCBookScreen::EHit::Forward: if (Book.bEditable || !Book.bLectern) MCSoundManager::PlayUi(TEXT("item.book.page_turn")); BookPageForward(); break; // pageForward, same playTurnSound rule (BVS:125-126)
	case FMCBookScreen::EHit::Done:
		MCSoundManager::PlayUi(); // plain Button (BVS:118, BES:101, LS:61) -> AW:130 playDownSound ui.button.click before onClick
		if (Book.bEditable) BookSaveChanges(); // BES:98-101: saveChanges + setScreen(null)
		else bBookOpen = false; // BVS:116-120: onClose, no packet
		break;
	case FMCBookScreen::EHit::Sign:
		// BES:92-97 Sign button -> setScreen(signScreen); BSS re-inits with titleBox.setValue(titleValue) (:55), titleValue persists across visits (:30, 58), focus on it (:64-66).
		MCSoundManager::PlayUi(); // plain Button (BES:92-97) -> AW:130 ui.button.click before onClick
		SyncBookPage(); Book.bSigning = true; BookPageBox.bFocused = false; BookTitleBox.bFocused = true;
		MCHud_SetBoxValue(BookTitleBox, Book.Title); // BSS:55 titleBox.setValue(titleValue), setInitialFocus (:64-66); titleValue persists across visits (:30, 58)
		break;
	case FMCBookScreen::EHit::Finalize: MCSoundManager::PlayUi(); BookFinalize(); break; // BSS:43-47; plain Button (BSS:43-56) -> AW:130 ui.button.click (the active gate is in Hit, AW:123)
	case FMCBookScreen::EHit::Cancel:
		// BSS:57-60: titleValue = titleBox.getValue(), setScreen(bookEditScreen) re-inits it: updatePageContent (BES:88) + setInitialFocus (BES:117-120).
		MCSoundManager::PlayUi(); // plain Button (BSS:57-60) -> AW:130 ui.button.click before onClick
		Book.Title = BookTitleBox.Value; Book.bSigning = false; BookTitleBox.bFocused = false; BookPageBox.bFocused = true;
		MCHud_SetBoxValue(BookPageBox, BookPages.IsValidIndex(Book.Page) ? BookPages[Book.Page] : FString()); // BSS:58-60 -> BES re-init: updatePageContent (:88) + setInitialFocus (:117-120)
		break;
	default: break;
	}
}

void FMCHud::BookKey(int32 Vk, bool bShift, bool bCtrl)
{
	if (Book.bSigning)
	{
		// BSS.keyPressed (:79-87): focused title box, non-empty value and isConfirmation (IWM:22-24; VK_RETURN 13 here) -> save and close.
		if (BookTitleBox.bFocused && !BookTitleBox.Value.IsEmpty() && Vk == 13) { BookFinalize(); return; }
		BookBoxKey(BookTitleBox, Vk, bShift, bCtrl); // :85 super.keyPressed -> the focused title box
		return;
	}
	if (Book.bEditable)
	{
		if (Vk == 1073741899) { BookPageBack(); return; } // BES:197-199 KEYCODE_PAGEUP -> backButton.onPress; Q473 gap1 keyboard: onPress runs the lambda directly (Button.java:40-42), no playDownSound -> silent
		if (Vk == 1073741902) { BookPageForward(); return; } // :200-202 KEYCODE_PAGEDOWN -> forwardButton.onPress; silent the same way (BVS:166-169 identical)
		BookBoxKey(BookPageBox, Vk, bShift, bCtrl); // :204 super.keyPressed -> the focused page box
		return;
	}
	if (Book.bLectern) // Q135: the lectern's page buttons send container clicks; the server echoes the new page back via data 0 (LS:68-76)
	{
		if (Vk == 1073741899 && SendLecternButton) SendLecternButton(1); // BVS:162-165 -> pageBack -> sendButtonClick(BUTTON_PREV_PAGE = 1, LecternMenu.java:19); Q473 gap1: onPress direct (Button.java:40-42) -> silent, like the lectern's mouse click (LS:30-32 playTurnSound=false)
		else if (Vk == 1073741902 && SendLecternButton) SendLecternButton(2); // BVS:166-169 -> pageForward -> sendButtonClick(BUTTON_NEXT_PAGE = 2, LecternMenu.java:20); silent the same way
		return;
	}
	// Q473 gap1: the plain view's keyboard arrows are silent (BVS:161-171 calls onPress directly, Button.java:40-42) even though
	// its mouse click plays page_turn — the openBook ctor (CPL:2034 -> BVS:60-62) sets playTurnSound=true, which only affects the mouse (PB:43-48).
	if (Vk == 1073741899 && Book.Page > 0) --Book.Page; // BVS:162-165 -> pageBack (BVS:134-140): plain clamp, no append
	else if (Vk == 1073741902 && Book.Page < Book.Pages.Num() - 1) ++Book.Page; // BVS:166-169 -> pageForward (BVS:142-148)
}

void FMCHud::BookChar(TCHAR C)
{
	if (Book.bSigning) { const FString Before = BookTitleBox.Value; BookTitleBox.Char(C); if (BookTitleBox.Value != Before) Book.Title = BookTitleBox.Value; } // BSS:54 responder keeps the title live
	else if (Book.bEditable) { const FString Before = BookPageBox.Value; BookPageBox.Char(C); if (BookPageBox.Value != Before) SyncBookPage(); } // BES:86 listener
}

// ClientPacketListener.handleOpenSignEditor (ClientPacketListener.java:1378-1386) -> LocalPlayer.openTextEdit (:625-631): hanging sign ->
// HangingSignEditScreen, else SignEditScreen. The sign text lives in the MCSpecial NBT here, not a SignBlockEntity (deviation).
void FMCHud::OpenSignEditor(UMCConnection& C, int32 X, int32 Y, int32 Z, int32 SlotId)
{
	SignX = X; SignY = Y; SignZ = Z; // the position echoed back by ServerboundSignUpdatePacket on close (AbstractSignEditScreen.java:159)
	Sign.bFront = SlotId != 0; // SignTextSlot: BACK 0, FRONT 1 (SignTextSlot.java:8-9)
	bBookOpen = false; bSignOpen = true; // setScreen is exclusive
	const FNbtTag* Nbt = MCSpecial::Data(FIntVector(X, Y, Z));
	const FNbtTag* Side = Nbt ? Nbt->Find(Sign.bFront ? TEXT("front_text") : TEXT("back_text")) : nullptr; // MCSpecialBlocks.cpp:271
	const FNbtTag* Msg = Side ? Side->Find(TEXT("messages")) : nullptr;
	for (int32 i = 0; i < 4; ++i) Sign.Lines[i] = Msg && i < Msg->List.Num() ? SignTextOf(*Msg->List[i]) : FString(); // AS ctor (:53-57): i < size ? getString() : ""
	const FNbtTag* Col = Side ? Side->Find(TEXT("color")) : nullptr; const FNbtTag* Glow = Side ? Side->Find(TEXT("has_glowing_text")) : nullptr;
	Sign.TextColor = FMCSignScreen::SignTextColor(Col ? FMath::Max(0, SignDyeOf(Col->Str)) : 15, Glow && Glow->B != 0); // AS:49-50 pick(color); black default (MCSpecialBlocks.cpp:85-86)
	// Wood type and attachment from the block state (SignEditScreen.java:19, 23-24; PlainSignBlock.java:14-16): wall signs carry "facing" (MCSpecialBlocks.cpp:265 convention).
	const int32 StId = (int32)C.GetBlockStateAt(X, Y, Z); const FMCBlockState* St = GMCBlockRegistry.States.IsValidIndex(StId) ? &GMCBlockRegistry.States[StId] : nullptr;
	FString Name = St ? St->Name : TEXT("oak_sign");
	Sign.bHanging = Name.EndsWith(TEXT("hanging_sign")); // HangingSignBlockEntity check (LocalPlayer.java:626; MCSpecialBlocks.cpp:265)
	Sign.Wood = Name;
	if (Sign.Wood.EndsWith(TEXT("_hanging_sign"))) Sign.Wood.LeftChopInline(13); else if (Sign.Wood.EndsWith(TEXT("_wall_sign"))) Sign.Wood.LeftChopInline(10); else if (Sign.Wood.EndsWith(TEXT("_sign"))) Sign.Wood.LeftChopInline(5);
	Sign.Frame = St && St->Props.Contains(TEXT("facing")) ? 0 : 1; // Attachment.WALL 0 / GROUND 1 (PlainSignBlock.java:14-16)
	Sign.SetInitialFocus(); // AS:83 signLines[0].moveCursorToEnd(true), :104-107 setFocused(signLines[0]); GuiWidth is kept in sync by Draw
}

void FMCHud::SignClick(int32 GuiW, int32 GuiH, double X, double Y)
{
	// Done button (AS:84, footer: GuiH - 26, 150x20 — MCSignScreen.cpp:492-493): onClose -> removed() always sends the update (AS:155-163).
	const int32 BtnX = (int32)(0.5f * (float)(GuiW - 150)); // MCSignScreen.cpp:492 BtnX = (int32)(0.5f * (this.width - 150))
	Sign.GuiWidth = GuiW; if (Sign.Click(X, Y, GuiH)) return; // the lines come first (AS:69-86)
	if (X >= BtnX && X < BtnX + 150 && Y >= GuiH - 26 && Y < GuiH - 6) { MCSoundManager::PlayUi(); CloseSign(); }
}

void FMCHud::SignKey(int32 Vk, bool bShift, bool bCtrl)
{
	if (Sign.bOnDone && Vk == 13) { MCSoundManager::PlayUi(); CloseSign(); return; } // the focused Done button (AbstractButton.java:61-71)
	Sign.Key(Vk, bShift, bCtrl);
}

void FMCHud::SignChar(TCHAR C) { if (Sign.bOnDone && C == ' ') { SignKey(13, false, false); return; } Sign.Char(C, [](const FString& S) { return MCGui_Width(MCPlainText(S)); }); } // EB.charTyped (AS boxes): width = font.width(text)

// ---- Q471: ScreenEffectRenderer eye-overlay state kept between SelfData/Tick and Draw; file-statics because MCHud.h is frozen ----

// Entity.isOnFire (Entity.java:2752-2755): !fireImmune && (remainingFireTicks > 0 || isClientSide && getSharedFlag(0));
// the player is never fire-immune and on the client the shared-flags bit 0 (DATA_SHARED_FLAGS_ID, metadata key 0) is what counts.
bool MCHud_EyeBurning = false;
// LivingEntity.deathTime (LivingEntity.java:237), tickDeath (:560-564) increments it while dying; the client keeps counting
// (the >= 20 removal is server-side only). GMCPlayer has bDead but no deathTime, so FMCHud::Tick counts it.
int32 MCHud_DeathTime = 0;
// LevelExtractor.java:445 WaterOverlay brightness = Lightmap.getBrightness(dimensionType, getMaxLocalRawBrightness(eyePos));
// the same value FMCHud::Tick's vignette block already computes at the eye position.
float MCHud_EyeBrightness = 1.0f;

// ARGB.colorFromFloat (ARGB.java:313-315) via ARGB.color(int,int,int,int) (ARGB.java:70-72), dup of
// MCScreenOverlays.cpp:11-14 (file-static there); Mth.floor = (int)Math.floor (Mth.java:68-70) = FMath::FloorToInt.
static int32 MCHud_ColorFromFloat(float A, float R, float G, float B)
{
	return (FMath::FloorToInt(A * 255.0f) & 0xFF) << 24 | (FMath::FloorToInt(R * 255.0f) & 0xFF) << 16 | (FMath::FloorToInt(G * 255.0f) & 0xFF) << 8 | (FMath::FloorToInt(B * 255.0f) & 0xFF);
}

// Camera.modifyFovBasedOnDeathOrFluid (Camera.java:239-253), shared by calculateFov (:232) and calculateHudFov (:235-237).
static double MCHud_ModifyFov(double Fov, bool bDead, bool bInFluid, float Partial, double EffectScale)
{
	if (bDead) // this.entity instanceof LivingEntity && isDeadOrDying (:241-242): health <= 0 || dead (LivingEntity.java:1167-1169)
	{
		const double Duration = FMath::Min((double)MCHud_DeathTime + (double)Partial, 20.0); // Math.min(deathTime + partialTicks, 20.0F) (:242)
		const double DeathZoom = (1.0 - 500.0 / (Duration + 500.0)) * 2.0 + 1.0; // deathZoom (:243)
		Fov /= FMath::Lerp(1.0, DeathZoom, EffectScale); // fov /= Mth.lerp(effectScale, 1.0F, deathZoom) (:244)
	}
	if (bInFluid) // getFogType() == FOG_LAVA || FOG_WATER (:247-250); the port's closest to isEyeInFluid is GMCPlayer.bEyeInWater/bEyeInLava
		Fov *= FMath::Lerp(1.0, 0.85714287, EffectScale); // fov *= Mth.lerp(effectScale, 1.0F, 0.85714287F) (:248-249)
	return Fov;
}

// Q471: LevelExtractor.getViewBlockingState's per-block test (LevelExtractor.java:465-472 + the Blocks.java predicates).
// isViewBlocking registrations: names ending "_stairs" -> NEAR_PLANE_INTERSECTS_OUTLINE (Blocks.java:5561 registerLegacyStair,
// :5567 registerStair), "_slab" -> NEAR_PLANE_INTERSECTS_BOUNDS (:4939 cut_copper_slab, :5572/:5576/:5581 registerSlab), and
// snow / enchanting_table / end_portal_frame / stonecutter -> BOUNDS (:1928, :2517, :2561, :4185); everything else falls to
// the default isSuffocating test (BlockBehaviour.java:1044-1046: CAUSES_SUFFOCATION tag && isCollisionShapeFullBlock, dumped
// as the MCPHYS_SUFFOCATING flag, DumpPhysics.java:80, :106). OUTLINE = any occlusion-shape cell box moved by the block
// position intersects the near-plane box (Blocks.java:62-70); BOUNDS = the shape's union AABB moved and intersected (:71-74).
// getOcclusionShape and getShape are the same call (BlockBehaviour.java:283-285, DumpPhysics.java:78), so both use D.Outline.
// AABB.intersects is strict per axis (AABB.java:241-247). No Block subclass overrides isViewBlocking.
static bool MCHud_ViewBlocking(const FMCPhysicsData& D, uint32 Id, const FMCBlockState& BS, int32 BXP, int32 BYP, int32 BZP, const FVector& Lo, const FVector& Hi)
{
	const FMCPhysState& St = D.State(Id);
	const FMCVoxelShape& Sh = D.Outline(Id);
	FVector Off((double)BXP, (double)BYP, (double)BZP);
	if (St.Has(MCPHYS_OUTLINE_OFFSET)) Off += FMCPhysicsData::ShapeOffset(St, BXP, BZP); // the MCPhys_ClipOutline offset pattern (MCPhysics.cpp:1141-1142)
	if (BS.Name.EndsWith(TEXT("_stairs"))) // NEAR_PLANE_INTERSECTS_OUTLINE (Blocks.java:62-70)
	{
		if (Sh.IsEmpty()) return false; // no toAabbs() entries
		for (int32 cx = 0; cx + 1 < Sh.C[0].Num(); ++cx) for (int32 cy = 0; cy + 1 < Sh.C[1].Num(); ++cy) for (int32 cz = 0; cz + 1 < Sh.C[2].Num(); ++cz)
		{
			if (!Sh.IsFull(cx, cy, cz)) continue;
			const double AX = Sh.C[0][cx] + Off.X, CX2 = Sh.C[0][cx + 1] + Off.X, AY = Sh.C[1][cy] + Off.Y, CY2 = Sh.C[1][cy + 1] + Off.Y, AZ = Sh.C[2][cz] + Off.Z, CZ2 = Sh.C[2][cz + 1] + Off.Z;
			if (AX < Hi.X && CX2 > Lo.X && AY < Hi.Y && CY2 > Lo.Y && AZ < Hi.Z && CZ2 > Lo.Z) return true;
		}
		return false;
	}
	if (BS.Name.EndsWith(TEXT("_slab")) || BS.Name == TEXT("snow") || BS.Name == TEXT("enchanting_table") || BS.Name == TEXT("end_portal_frame") || BS.Name == TEXT("stonecutter")) // NEAR_PLANE_INTERSECTS_BOUNDS (Blocks.java:71-74)
	{
		if (Sh.IsEmpty()) return false;
		double MinX = MAX_dbl, MinY = MAX_dbl, MinZ = MAX_dbl, MaxX = -MAX_dbl, MaxY = -MAX_dbl, MaxZ = -MAX_dbl;
		for (int32 cx = 0; cx + 1 < Sh.C[0].Num(); ++cx) for (int32 cy = 0; cy + 1 < Sh.C[1].Num(); ++cy) for (int32 cz = 0; cz + 1 < Sh.C[2].Num(); ++cz)
		{
			if (!Sh.IsFull(cx, cy, cz)) continue;
			MinX = FMath::Min(MinX, Sh.C[0][cx] + Off.X); MaxX = FMath::Max(MaxX, Sh.C[0][cx + 1] + Off.X);
			MinY = FMath::Min(MinY, Sh.C[1][cy] + Off.Y); MaxY = FMath::Max(MaxY, Sh.C[1][cy + 1] + Off.Y);
			MinZ = FMath::Min(MinZ, Sh.C[2][cz] + Off.Z); MaxZ = FMath::Max(MaxZ, Sh.C[2][cz + 1] + Off.Z);
		}
		if (MinX > MaxX) return false; // no occupied cell: the degenerate bounds never intersect strictly
		return MinX < Hi.X && MaxX > Lo.X && MinY < Hi.Y && MaxY > Lo.Y && MinZ < Hi.Z && MaxZ > Lo.Z;
	}
	return St.Has(MCPHYS_SUFFOCATING); // the default isViewBlocking = isSuffocating (BlockBehaviour.java:1046)
}

void FMCHud::SelfData(const FMCEntityRecord& E)
{
	if (const FMCMetaValue* V = E.Metadata.Find(0)) MCHud_EyeBurning = (V->IntVal & 1) != 0; // Q471: DATA_SHARED_FLAGS_ID bit 0 = on fire (Entity.java:2752-2755 isOnFire, client side)
	if (const FMCMetaValue* V = E.Metadata.Find(1)) Air = V->IntVal;
	if (const FMCMetaValue* V = E.Metadata.Find(7)) Frozen = V->IntVal;
	if (const FMCMetaValue* V = E.Metadata.Find(14)) bSleeping = V->IntVal != 0; // sleeping position present
	if (const FMCMetaValue* V = E.Metadata.Find(15)) MainArm = V->IntVal; // Q202: Hud.java:558 getMainArm; Avatar DATA_PLAYER_MAIN_HAND, 0 LEFT 1 RIGHT (MCEntityKeys.generated.h:21)
	if (const FMCMetaValue* V = E.Metadata.Find(17)) if (V->Floats.Num()) Absorption = V->Floats[0];
}

void FMCHud::SetHealth(float New) // LocalPlayer.hurtTo
{
	const float Old = GMCHudState.Health; GMCHudState.Health = New;
	if (!bHealthKnown) { bHealthKnown = true; return; }
	if (New > Old) DamageCooldown = 10; else if (New < Old) Hurt();
}

void FMCHud::SetSlot(int32 Slot, int32 Old, int32 New) { if (Slot >= 36 && Slot <= 45 && New > 0 && (Old <= 0 || Old < New)) Pop[Slot] = 5; }

void FMCHud::SetXp(float Old, float New) { if (Old != New) XpStart = XpStart == MIN_int32 ? MIN_int32 + 1 : GMCHudState.TickCount; } // Player.setExperienceValues

void FMCHud::Reset(bool bLevelOnly)
{
	Border.Reset(); Passengers.Reset(); MaxHealthOf.Reset(); Leash.Reset(); Vehicle = -1; Portal = PortalO = 0;
	bHealthKnown = false; DamageCooldown = HurtTime = HurtDuration = 0; bSleeping = false; SleepTimer = 0; Frozen = 0; Air = 300; MainArm = 1; // a respawned player starts RIGHT (Avatar.java:14,48)
	bAdvOpen = false; bBookOpen = false; bSignOpen = false; if (!bLevelOnly || GMCGameScreens.Kind != FMCGameScreens::EKind::LevelLoading) GMCGameScreens.Close(); /* the loading screen of a portal has just opened: until 2026-12-27 it was closed again here at once */ GMCGameScreens.bDisconnected = false; GMCGameScreens.Disconnect.ReconfigSince = -1; // the screens close on login/respawn, like vanilla closing them with the level
	LecternContainerId = -1; // Q135: the lectern container went with the closed screens
	if (bLevelOnly) return;
	Boss.Reset(); Titles.Clear(true); Score.Reset(); Tab.Reset(); Ways.Reset(); Cooldowns.Reset(); Toasts.Reset(); if (!bKeepChat) Chat.Reset(); bKeepChat = false; // the chat of before a reconfiguration comes back (chatState, ClientPacketListener.java:876)
	for (TArray<uint8>& S : SigCache) S.Reset();
	MCHud_NextChatIndex = 0; // handleLogin (:504) nextChatIndex = 0 alongside the fresh messageSignatureCache (:506)
	for (int32& P : Pop) P = 0;
	Absorption = 0; Armor = 0; MaxHealth = 20; MaxAbsorption = 0; XpStart = MIN_int32; Nausea = NauseaO = 0; LastItemId = -1; LastItemHover.Empty();
}

FMCRichText FMCHud::ItemName(int32 Slot) const // ItemStack.getStyledHoverName
{
	const FMCHudState::FSlot& S = GMCHudState.Inventory[Slot]; if (S.Count <= 0 || S.ItemId <= 0) return FMCRichText();
	static const int32 Colors[] = { 0xFFFFFF, 0xFFFF55, 0x55FFFF, 0xFF55FF };
	FMCTextRun Base; Base.bHasColor = true; Base.Color = Colors[FMCItemUse::Of(S.ItemId).Rarity()]; Base.bItalic = !S.CustomName.IsEmpty();
	return MCRichText_FromLegacy(S.CustomName.IsEmpty() ? MCLang_ItemName(S.ItemId) : S.CustomName, Base);
}

// ---- Q258 small HUD entries: autosave indicator, demo timer, attack-range crosshair checks ----

// Hud.java:175-176 autosaveIndicatorValue / lastAutosaveIndicatorValue; file-statics because MCHud.h is frozen.
float MCHud_AutosaveValue = 0.0f, MCHud_LastAutosaveValue = 0.0f;

// Component.translatable(key, args): each %s takes the next arg in order (dup of MCStatsScreen.cpp:13-23, not linkable there)
static FString MCHud_LangArgs(const TCHAR* Key, const TArray<FString>& Args)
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

// StringUtil.formatTickDuration (StringUtil.java:14-21): int division truncates like Java, Mth.floor on the float division.
static FString MCHud_FormatTickDuration(int32 Ticks, float TickRate)
{
	int32 Seconds = FMath::FloorToInt((float)Ticks / TickRate); // Mth.floor(ticks / tickrate), :15
	const int32 Minutes0 = Seconds / 60; Seconds %= 60; // :16-17
	const int32 Hours = Minutes0 / 60; const int32 Minutes = Minutes0 % 60; // :18-19
	return Hours > 0 ? FString::Printf(TEXT("%02d:%02d:%02d"), Hours, Minutes, Seconds) : FString::Printf(TEXT("%02d:%02d"), Minutes, Seconds); // :20
}

// ARGB.multiply dup of MCTitles.cpp:36-44 (A:82-88): lhs==-1 -> rhs, rhs==-1 -> lhs, else per-channel a*b/255 int division.
static int32 MCHud_MultiplyArgb(int32 Lhs, int32 Rhs)
{
	if (Lhs == -1) return Rhs;
	if (Rhs == -1) return Lhs;
	return (((Lhs >> 24) & 0xFF) * ((Rhs >> 24) & 0xFF) / 255) << 24
		| (((Lhs >> 16) & 0xFF) * ((Rhs >> 16) & 0xFF) / 255) << 16
		| (((Lhs >> 8) & 0xFF) * ((Rhs >> 8) & 0xFF) / 255) << 8
		| ((Lhs & 0xFF) * (Rhs & 0xFF)) / 255;
}

// GE.textWithBackdrop dup of MCTitles.cpp:52-58 (:329-337): background from the Titles option fields, fill then text.
static void MCHud_BackdropText(FMCGuiList& L, const FMCRichText& T, int32 X, int32 Y, int32 W, int32 TextColor, bool bBackgroundForChatOnly, float TextBackgroundOpacity)
{
	const float Opacity = bBackgroundForChatOnly ? 0.0F : TextBackgroundOpacity; // O:1535-1537
	const int32 BackgroundColor = (FMath::FloorToInt(Opacity * 255.0F) & 0xFF) << 24; // A:341-343, rgb all 0
	if (BackgroundColor != 0) L.Fill(X - 2, Y - 2, X + W + 2, Y + 9 + 2, MCHud_MultiplyArgb(BackgroundColor, TextColor)); // GE:331-334
	L.String(T, X, Y, TextColor, true); // GE:336
}

// ---- attack-range scan of an item's raw DataComponentPatch (Hud.java:446-447) ----
// Layouts dup MCItemValues.cpp:13-372 (statics there are not linkable); Out6 captures the six
// STREAM_CODEC floats (AttackRange.java:39-53) of a TOP-LEVEL attack_range entry only (nested
// ItemStackTemplate patches pass null: ItemStack.get reads the stack's own map, not the template's).
static bool MCHudArSkipPatch(FMCReader& R, float* Out6); // forward: nested patches (ItemStackTemplate.java:35)

static bool MCHudArHolderSet(FMCReader& R) // ByteBufCodecs.java:712-730
{
	const int32 N = R.ReadVarInt(); // the count + 1; 0 = a tag name (ByteBufCodecs.java:718-722)
	if (N == 0) { R.ReadUtf(); return true; }
	for (int32 i = 1; i < N; ++i) R.ReadVarInt();
	return true;
}

static bool MCHudArMobEffect(FMCReader& R) // MobEffectInstance.java:36-38 + Details :426-443, optional() = BOOL flag first
{
	R.ReadVarInt();
	for (;;)
	{
		R.ReadVarInt(); R.ReadVarInt();
		R.ReadBool(); R.ReadBool(); R.ReadBool();
		if (!R.ReadBool()) return true;
	}
}

static bool MCHudArConsumeEffect(FMCReader& R) // ConsumeEffect.java:16-40 registry varint dispatch
{
	const int32 Type = R.ReadVarInt();
	switch (Type)
	{
	case 0: { const int32 N = R.ReadVarInt(); for (int32 i = 0; i < N; ++i) if (!MCHudArMobEffect(R)) return false; R.ReadFloat(); return true; } // apply_effects
	case 1: return MCHudArHolderSet(R); // remove_effects
	case 2: return true; // clear_all_effects: unit
	case 3: R.ReadFloat(); R.ReadBool(); return true; // teleport_randomly
	case 4: R.SkipSound(); return true; // play_sound
	}
	return false;
}

static bool MCHudArBook(FMCReader& R, const FString& Name) // book contents are MC_COMP_NBT_TAGGED but not NBT (MCItemValues.cpp:55-59)
{
	if (Name == TEXT("writable_book_content"))
	{
		const int32 N = FMath::Min(R.ReadVarInt(), 100); // list(100) (WritableBookContent.java:22)
		for (int32 i = 0; i < N; ++i) { R.ReadUtf(); if (R.ReadBool()) R.ReadUtf(); } // Filterable page (Filterable.java:21-23)
		return true;
	}
	R.ReadUtf(); if (R.ReadBool()) R.ReadUtf(); // Filterable title (WrittenBookContent.java:55-56)
	R.ReadUtf(); // author (:57-58)
	R.ReadVarInt(); // generation (:59-60)
	const int32 N = R.ReadVarInt(); // list() of Filterable<Component> (:61-62)
	for (int32 i = 0; i < N; ++i)
	{
		FNbtTag T; if (!FMCNbt_ReadTag(R, T, true)) return false;
		if (R.ReadBool()) { FNbtTag F; if (!FMCNbt_ReadTag(R, F, true)) return false; }
	}
	R.ReadBool(); // resolved (:63-64)
	return true;
}

static bool MCHudArSkipPayload(FMCReader& R, uint8 Kind, const FString& Name, float* Out6)
{
	switch (Kind)
	{
	case MCItemIcons::MC_COMP_UNIT: return true;
	case MCItemIcons::MC_COMP_VARINT: R.ReadVarInt(); return true;
	case MCItemIcons::MC_COMP_BOOL: R.ReadBool(); return true;
	case MCItemIcons::MC_COMP_FLOAT: R.ReadFloat(); return true;
	case MCItemIcons::MC_COMP_INT32: R.ReadInt(); return true;
	case MCItemIcons::MC_COMP_IDENT: R.ReadUtf(); return true;
	case MCItemIcons::MC_COMP_REG_VARINT: R.ReadVarInt(); return true;
	case MCItemIcons::MC_COMP_HOLDER_SET: return MCHudArHolderSet(R);
	case MCItemIcons::MC_COMP_NBT_TAGGED:
		if (Name == TEXT("writable_book_content") || Name == TEXT("written_book_content")) return MCHudArBook(R, Name);
		{ FNbtTag T; return FMCNbt_ReadTag(R, T, true); }
	case MCItemIcons::MC_COMP_NBT_LIST:
	{
		const int32 N = R.ReadVarInt();
		for (int32 i = 0; i < N; ++i) { FNbtTag T; if (!FMCNbt_ReadTag(R, T, true)) return false; }
		return true;
	}
	case MCItemIcons::MC_COMP_ENCH_MAP: // ItemEnchantments.java:38-40
	{
		const int32 N = R.ReadVarInt();
		for (int32 i = 0; i < N; ++i) { R.ReadVarInt(); R.ReadVarInt(); }
		return true;
	}
	case MCItemIcons::MC_COMP_FOOD: R.ReadVarInt(); R.ReadFloat(); R.ReadBool(); return true; // FoodProperties.java:30-37
	case MCItemIcons::MC_COMP_CONSUMABLE: // Consumable.java:49-61
	{
		R.ReadFloat();
		R.ReadVarInt();
		if (R.ReadBool()) R.SkipSound();
		R.ReadBool();
		const int32 N = R.ReadVarInt();
		for (int32 i = 0; i < N; ++i) if (!MCHudArConsumeEffect(R)) return false;
		return true;
	}
	case MCItemIcons::MC_COMP_TOOL: // Tool.java:27-35 + Rule :68-76
	{
		const int32 Rules = R.ReadVarInt();
		for (int32 i = 0; i < Rules; ++i)
		{
			if (!MCHudArHolderSet(R)) return false;
			if (R.ReadBool()) R.ReadFloat();
			if (R.ReadBool()) R.ReadBool();
		}
		R.ReadFloat(); R.ReadVarInt(); R.ReadBool();
		return true;
	}
	case MCItemIcons::MC_COMP_WEAPON: R.ReadVarInt(); R.ReadFloat(); return true; // Weapon.java:19-21
	case MCItemIcons::MC_COMP_ATTRMOD: // ItemAttributeModifiers.java:39-40, Entry :126-135
	{
		const int32 N = R.ReadVarInt();
		for (int32 i = 0; i < N; ++i)
		{
			R.ReadVarInt(); R.ReadUtf(); R.ReadDouble(); R.ReadVarInt(); R.ReadVarInt();
			const int32 Disp = R.ReadVarInt();
			if (Disp == 2) { FNbtTag T; if (!FMCNbt_ReadTag(R, T, true)) return false; }
		}
		return true;
	}
	case MCItemIcons::MC_COMP_EQUIPPABLE: // Equippable.java:63-84
	{
		R.ReadVarInt();
		if (R.ReadBool()) R.SkipSound();
		if (R.ReadBool()) R.ReadUtf();
		if (R.ReadBool()) R.ReadUtf();
		if (R.ReadBool()) if (!MCHudArHolderSet(R)) return false;
		for (int32 i = 0; i < 5; ++i) R.ReadBool();
		if (R.ReadBool()) R.SkipSound();
		return true;
	}
	case MCItemIcons::MC_COMP_SWING: R.ReadVarInt(); R.ReadVarInt(); return true; // SwingAnimation.java:20-22
	case MCItemIcons::MC_COMP_TRIM: R.ReadVarInt(); R.ReadVarInt(); return true;
	case MCItemIcons::MC_COMP_BLOCK_STATE: // BlockItemStateProperties.java:28-33
	{
		const int32 N = R.ReadVarInt();
		for (int32 i = 0; i < N; ++i) { R.ReadUtf(); R.ReadUtf(); }
		return true;
	}
	case MCItemIcons::MC_COMP_LODESTONE: // LodestoneTracker.java:22-24
		if (R.ReadBool()) { R.ReadUtf(); R.ReadLong(); }
		R.ReadBool();
		return true;
	case MCItemIcons::MC_COMP_TYPED_ENTITY:
		R.ReadVarInt();
		{ FNbtTag T; return FMCNbt_ReadTag(R, T, true); }
	case MCItemIcons::MC_COMP_SIGN_TEXT: // SignText.java:39-47: fixedSizeList(4) NBT (no count) + optional(4) + DyeColor + BOOL
	{
		for (int32 i = 0; i < 4; ++i) { FNbtTag T; if (!FMCNbt_ReadTag(R, T, true)) return false; }
		if (R.ReadBool()) for (int32 i = 0; i < 4; ++i) { FNbtTag T; if (!FMCNbt_ReadTag(R, T, true)) return false; }
		R.ReadVarInt(); R.ReadBool();
		return true;
	}
	case MCItemIcons::MC_COMP_FIREWORKS: // Fireworks.java:26-28
	{
		R.ReadVarInt();
		for (int32 N = FMath::Min(R.ReadVarInt(), 256); N > 0; --N)
		{
			R.ReadVarInt();
			for (int32 L = FMath::Min(R.ReadVarInt(), 4096); L > 0; --L) R.ReadInt();
			for (int32 L = FMath::Min(R.ReadVarInt(), 4096); L > 0; --L) R.ReadInt();
			R.ReadBool(); R.ReadBool();
		}
		return true;
	}
	case MCItemIcons::MC_COMP_FIREWORK_EXP: // FireworkExplosion.java:40-47
	{
		R.ReadVarInt();
		const int32 L = R.ReadVarInt(); for (int32 j = 0; j < L; ++j) R.ReadInt();
		const int32 E = R.ReadVarInt(); for (int32 j = 0; j < E; ++j) R.ReadInt();
		R.ReadBool(); R.ReadBool();
		return true;
	}
	case MCItemIcons::MC_COMP_BANNER_PATTERNS: // BannerPatternLayers.java:30-32
	{
		const int32 N = R.ReadVarInt();
		for (int32 i = 0; i < N; ++i) { R.ReadVarInt(); R.ReadVarInt(); }
		return true;
	}
	case MCItemIcons::MC_COMP_POTION: // PotionContents.java:59-67
	{
		if (R.ReadBool()) R.ReadVarInt();
		if (R.ReadBool()) R.ReadInt();
		const int32 N = R.ReadVarInt();
		for (int32 i = 0; i < N; ++i) if (!MCHudArMobEffect(R)) return false;
		if (R.ReadBool()) R.ReadUtf();
		return true;
	}
	case MCItemIcons::MC_COMP_STEW: // SuspiciousStewEffects.java:30-32
	{
		const int32 N = R.ReadVarInt();
		for (int32 i = 0; i < N; ++i) { R.ReadVarInt(); R.ReadVarInt(); }
		return true;
	}
	case MCItemIcons::MC_COMP_BEE_LIST: // list(TYPED_ENTITY varint + NBT + VAR_INT + VAR_INT) (MCConnection.cpp:2000-2012)
	{
		const int32 N = R.ReadVarInt();
		for (int32 i = 0; i < N; ++i)
		{
			R.ReadVarInt();
			FNbtTag T;
			if (!FMCNbt_ReadTag(R, T, true)) return false;
			R.ReadVarInt(); R.ReadVarInt();
		}
		return true;
	}
	case MCItemIcons::MC_COMP_ITEM_TEMPLATE: // ItemStackTemplate.java:30-37
		R.ReadVarInt(); R.ReadVarInt();
		return MCHudArSkipPatch(R, nullptr);
	case MCItemIcons::MC_COMP_ITEM_TEMPLATE_LIST: // MCConnection.cpp:2018-2029
	{
		const int32 N = R.ReadVarInt();
		for (int32 i = 0; i < N; ++i) { R.ReadVarInt(); R.ReadVarInt(); if (!MCHudArSkipPatch(R, nullptr)) return false; }
		return true;
	}
	case MCItemIcons::MC_COMP_ITEM_TEMPLATE_OPT_LIST: // MCConnection.cpp:2030-2040
		if (R.ReadBool())
		{
			const int32 N = R.ReadVarInt();
			for (int32 i = 0; i < N; ++i) { R.ReadVarInt(); R.ReadVarInt(); if (!MCHudArSkipPatch(R, nullptr)) return false; }
		}
		return true;
	case MCItemIcons::MC_COMP_USE_COOLDOWN: // UseCooldown.java:23-25
		R.ReadFloat();
		if (R.ReadBool()) R.ReadUtf();
		return true;
	case MCItemIcons::MC_COMP_USE_EFFECTS: R.ReadBool(); R.ReadBool(); R.ReadFloat(); return true; // UseEffects.java:19-23
	case MCItemIcons::MC_COMP_DEATH_PROT: // DeathProtection.java:22-24
	{
		const int32 N = R.ReadVarInt();
		for (int32 i = 0; i < N; ++i) if (!MCHudArConsumeEffect(R)) return false;
		return true;
	}
	case MCItemIcons::MC_COMP_ATTACK_RANGE: // AttackRange.java:39-53: six floats, captured when asked
		for (int32 i = 0; i < 6; ++i) { const float F = R.ReadFloat(); if (Out6) Out6[i] = F; }
		return true;
	case MCItemIcons::MC_COMP_PIERCING: // PiercingWeapon.java:36-46
		R.ReadBool(); R.ReadBool();
		if (R.ReadBool()) R.SkipSound();
		if (R.ReadBool()) R.SkipSound();
		return true;
	case MCItemIcons::MC_COMP_KINETIC: // KineticWeapon.java:56-75 + Condition
	{
		R.ReadVarInt(); R.ReadVarInt();
		for (int32 i = 0; i < 3; ++i)
			if (R.ReadBool()) { R.ReadVarInt(); R.ReadFloat(); R.ReadFloat(); }
		R.ReadFloat(); R.ReadFloat();
		if (R.ReadBool()) R.SkipSound();
		if (R.ReadBool()) R.SkipSound();
		return true;
	}
	case MCItemIcons::MC_COMP_BLOCKS_ATKS: // BlocksAttacks.java:52-67 + DamageReduction :139-149 + ItemDamageFunction :170-176
	{
		R.ReadFloat(); R.ReadFloat();
		const int32 N = R.ReadVarInt();
		for (int32 i = 0; i < N; ++i)
		{
			R.ReadFloat();
			if (R.ReadBool()) if (!MCHudArHolderSet(R)) return false;
			R.ReadFloat(); R.ReadFloat();
		}
		R.ReadFloat(); R.ReadFloat(); R.ReadFloat();
		if (R.ReadBool()) if (!MCHudArHolderSet(R)) return false;
		if (R.ReadBool()) R.SkipSound();
		if (R.ReadBool()) R.SkipSound();
		return true;
	}
	case MCItemIcons::MC_COMP_TOOLTIP_DISPLAY: // TooltipDisplay.java:26-33
	{
		R.ReadBool(); R.ReadBool();
		const int32 N = R.ReadVarInt();
		for (int32 i = 0; i < N; ++i) R.ReadVarInt();
		return true;
	}
	case MCItemIcons::MC_COMP_CMD: // CustomModelData.java:23-33
	{
		const int32 F = R.ReadVarInt(); for (int32 i = 0; i < F; ++i) R.ReadFloat();
		const int32 B = R.ReadVarInt(); for (int32 i = 0; i < B; ++i) R.ReadBool();
		const int32 S = R.ReadVarInt(); for (int32 i = 0; i < S; ++i) R.ReadUtf();
		const int32 C = R.ReadVarInt(); for (int32 i = 0; i < C; ++i) R.ReadInt();
		return true;
	}
	case MCItemIcons::MC_COMP_PROFILE: // ResolvableProfile.java:36-40 + PlayerSkin.java:49-58
	{
		const int32 Sel = R.ReadVarInt();
		if (Sel == 0) { R.ReadUUID(); R.ReadUtf(); }
		else { if (R.ReadBool()) R.ReadUtf(); if (R.ReadBool()) R.ReadUUID(); }
		const int32 P = R.ReadVarInt();
		for (int32 i = 0; i < P; ++i) { R.ReadUtf(); R.ReadUtf(); if (R.ReadBool()) R.ReadUtf(); }
		if (R.ReadBool()) R.ReadUtf();
		if (R.ReadBool()) R.ReadUtf();
		if (R.ReadBool()) R.ReadUtf();
		if (R.ReadBool()) R.ReadBool();
		return true;
	}
	case MCItemIcons::MC_COMP_POT_DECORATIONS: // PotDecorations.java:35-43: 4 x optional(ItemStackTemplate)
		for (int32 i = 0; i < 4; ++i)
			if (R.ReadBool()) { R.ReadVarInt(); R.ReadVarInt(); if (!MCHudArSkipPatch(R, nullptr)) return false; }
		return true;
	case MCItemIcons::MC_COMP_RESOLVABLE_INT: // either(BOOL | VAR_INT) (MCConnection.cpp:2145-2147)
		if (R.ReadVarInt() == 0) R.ReadBool(); else R.ReadVarInt();
		return true;
	}
	return false; // every MCItemIcons::MC_COMP_* kind 0-43 is handled above
}

// One DataComponentPatch (DataComponentPatch.java:64-93): VarInt positiveCount + negativeCount;
// positive = VarInt type id + payload; negative = type id only.
static bool MCHudArSkipPatch(FMCReader& R, float* Out6)
{
	const int32 PosCount = R.ReadVarInt();
	const int32 NegCount = R.ReadVarInt();
	for (int32 i = 0; i < PosCount; ++i)
	{
		const int32 TypeId = R.ReadVarInt();
		if (TypeId < 0 || TypeId >= (int32)MCItemIcons::GCompTypeCount) return false;
		if (!MCHudArSkipPayload(R, MCItemIcons::GCompTypes[TypeId].Kind, FString(UTF8_TO_TCHAR(MCItemIcons::GCompTypes[TypeId].Name)), Out6)) return false;
	}
	for (int32 i = 0; i < NegCount; ++i) R.ReadVarInt();
	return true;
}

// Scan the slot's raw patch (FSlot.Ext.Patch, captured at MCConnection.cpp:2475-2481) for attack_range.
static bool MCHudArPatchScan(const TArray<uint8>& Patch, float Out6[6])
{
	if (Patch.Num() == 0) return false;
	FMCReader R(Patch.GetData(), Patch.Num());
	float Cap[6] = { -1.0f, -1.0f, -1.0f, -1.0f, -1.0f, -1.0f }; // range-validated floats are never negative (AttackRange.java:30-35)
	if (!MCHudArSkipPatch(R, Cap)) return false;
	if (Cap[0] < 0.0f) return false;
	for (int32 i = 0; i < 6; ++i) Out6[i] = Cap[i];
	return true;
}

struct FMCHudArPick { int32 Eid = -1; FVector Loc = FVector::ZeroVector; FMCBlockHit Block; };

// Dup of MCDCrosshairPick (MCDebugKeys.cpp:212-237): the crosshair hitResult of LocalPlayer.pick (:1260-1279).
static FMCHudArPick MCHudArPick(const UMCConnection& C, const FVector& Eye, const FVector& Dir)
{
	FMCHudArPick R;
	const double BlockRange = GMCPlayer.AttrBlockRange, EntityRange = GMCPlayer.AttrEntityRange;
	R.Loc = Eye + Dir * FMath::Max(BlockRange, EntityRange); // MISS position: ray end at max distance (LocalPlayer.java:1261-1264)
	double Best = MAX_dbl;
	if (MCRaycastBlocks(C, Eye, Dir, (float)BlockRange, R.Block)) Best = FVector::Dist(Eye, FVector(R.Block.PosX + R.Block.CursorX, R.Block.PosY + R.Block.CursorY, R.Block.PosZ + R.Block.CursorZ));
	for (const TPair<int32, FMCEntityRecord>& KV : C.EntityStore.Entities)
	{
		const FMCEntityRecord& E = KV.Value;
		const FString T = E.TypeName.Replace(TEXT("minecraft:"), TEXT(""));
		if (!MCEntity_IsPickable(E, T)) continue; // EntitySelector.CAN_BE_PICKED (LocalPlayer.java:1275)
		const float Rad = MCEntity_PickRadius(T);
		const FVector P = E.GetRenderPos(); FVector Lo, Hi;
		if (MCEntity_WorldBox(E, Lo, Hi)) { Lo -= FVector(Rad, Rad, Rad); Hi += FVector(Rad, Rad, Rad); }
		else { const FVector2f Sz = MCEntity_Box(E); Lo = FVector(P.X - Sz.X * 0.5f - Rad, P.Y - Rad, P.Z - Sz.X * 0.5f - Rad); Hi = FVector(P.X + Sz.X * 0.5f + Rad, P.Y + Sz.Y + Rad, P.Z + Sz.X * 0.5f + Rad); }
		double T0 = 0.0, T1 = EntityRange; bool bIn = true;
		for (int32 A = 0; A < 3 && bIn; ++A)
		{
			if (FMath::Abs(Dir[A]) < 1.0e-9) { bIn = Eye[A] >= Lo[A] && Eye[A] <= Hi[A]; continue; }
			double N = (Lo[A] - Eye[A]) / Dir[A], F = (Hi[A] - Eye[A]) / Dir[A]; if (N > F) Swap(N, F);
			T0 = FMath::Max(T0, N); T1 = FMath::Min(T1, F); bIn = T0 <= T1;
		}
		if (bIn && T0 < Best) { Best = T0; R.Eid = E.Eid; R.Loc = Eye + Dir * T0; }
	}
	return R;
}

// Hud.java:446-447: renderMaxAttackIndicator &= attackRange == null || attackRange.isInRange(player, hitResult.getLocation()).
static bool MCHudArActiveInRange()
{
	UMCConnection* Conn = MCSound_Connection(); if (!Conn) return true;
	const int32 Mode = Conn->JoinGameGameType; // GameType ordinal, SPECTATOR = 3 (MCActions.cpp:359)
	const FMCHudState::FSlot Empty; // spectator -> ItemStack.EMPTY (LivingEntity.java:2247-2248)
	// getActiveItem (LivingEntity.java:2246-2252): using -> use item, else main hand.
	const FMCHudState::FSlot& S = Mode == 3 ? Empty : (GMCHand.bUsing ? MCHandItem(GMCHand.UseHand) : MCHandItem(0));
	if (S.Count <= 0 || S.ItemId <= 0) return true; // empty item: get(ATTACK_RANGE) == null, the check passes (:447)
	float R6[6] = { -1.0f, -1.0f, -1.0f, -1.0f, -1.0f, -1.0f };
	if (!MCHudArPatchScan(S.Ext.Patch, R6))
	{
		if ((FMCItemUse::Of(S.ItemId).Flags & FMCItemUse::AttackRange) == 0) return true; // no component anywhere: passes
		R6[0] = 2.0f; R6[1] = 4.5f; R6[2] = 2.0f; R6[3] = 6.5f; R6[4] = 0.125f; R6[5] = 0.5f; // the item's registered default is not on the wire (PatchedDataComponentMap.asPatch): spear (Item.java:553)
	}
	// AttackRange.isInRange (:104-117): distance = sqrt(distanceToSqr(eyePos, location)); a player gets
	// effectiveMin/Max (:88-102): creative picks the creative fields, no mob factor.
	const FVector Eye(GMCPlayer.Pos.X, GMCPlayer.Pos.Y + GMCPlayer.EyeHeight(), GMCPlayer.Pos.Z);
	const double PR = FMath::DegreesToRadians((double)GMCPlayer.XRot), YR = FMath::DegreesToRadians((double)GMCPlayer.YRot);
	const FVector Dir(-FMath::Sin(YR) * FMath::Cos(PR), -FMath::Sin(PR), FMath::Cos(YR) * FMath::Cos(PR));
	const FMCHudArPick Hit = MCHudArPick(*Conn, Eye, Dir);
	const double Dist = FVector::Dist(Eye, Hit.Loc);
	const double Min = (double)(Mode == 1 ? R6[2] : R6[0]) - R6[4], Max = (double)(Mode == 1 ? R6[3] : R6[1]) + R6[4]; // CREATIVE = 1
	return Dist >= Min && Dist <= Max;
}

// Hud.java:465-479 canRenderCrosshairForSpectator(hitResult): null -> false; EntityHitResult -> the entity instanceof
// MenuProvider; BlockHitResult -> showAsInteractableInSpectatorMode; anything else -> false (:478).
static bool MCHudSpectatorCrosshair(const UMCConnection& C, const FMCHudArPick& Pick)
{
	if (Pick.Eid >= 0)
	{
		const FMCEntityRecord* E = C.EntityStore.Find(Pick.Eid); if (!E) return false;
		const FString T = E->TypeName.Replace(TEXT("minecraft:"), TEXT(""));
		// MenuProvider entities are ContainerEntity (ContainerEntity.java:32): AbstractChestBoat (ChestBoat.java:9,
		// ChestRaft.java:9) and AbstractMinecartContainer (MinecartChest.java:24, MinecartHopper.java:23). Player is
		// ContainerUser, NOT MenuProvider (Player.java:130), so a looked-at player shows no spectator crosshair.
		return T.EndsWith(TEXT("_chest_boat")) || T == TEXT("chest_minecart") || T == TEXT("hopper_minecart");
	}
	if (!Pick.Block.bHit) return false;
	const uint32 S = C.GetBlockStateAt(Pick.Block.PosX, Pick.Block.PosY, Pick.Block.PosZ);
	const FMCBlockState* BS = GMCBlockRegistry.States.IsValidIndex(S) ? &GMCBlockRegistry.States[S] : nullptr; // States[] pattern at MCHud.cpp Tick (:1140)
	if (!BS) return false;
	// getMenuProvider != null (BaseEntityBlock.java:26-28) — the same block list as the spectator outline (MCBlockFx.cpp:348).
	static const TCHAR* Menus[] = { TEXT("chest"), TEXT("barrel"), TEXT("shulker_box"), TEXT("furnace"), TEXT("smoker"), TEXT("hopper"), TEXT("dispenser"), TEXT("dropper"), TEXT("brewing_stand"), TEXT("crafting_table"), TEXT("crafter"), TEXT("beacon"), TEXT("enchanting_table"), TEXT("anvil"), TEXT("grindstone"), TEXT("stonecutter"), TEXT("loom"), TEXT("cartography_table"), TEXT("smithing_table"), TEXT("end_portal"), TEXT("end_gateway"), TEXT("nether_portal") };
	for (const TCHAR* M : Menus) if (BS->Name == M || BS->Name.EndsWith(FString(TEXT("_")) + M)) return true;
	if (BS->Name == TEXT("lectern")) { const FString* HB = BS->Props.Find(TEXT("has_book")); return HB && *HB == TEXT("true"); } // LecternBlock.java:237-238: the menu provider is null unless HAS_BOOK
	return false; // no explicit getMenuProvider override and not instanceof Portal (BlockBehaviour.java:211-213)
}

void FMCHud::Tick(UMCConnection& C, UMCWorldManager* WM)
{
	GMCSignedChat.Tick(C); MCSkin_Tick();
	// Hud.tick(pause) (:1106-1111): tickAutosaveIndicator runs first.
	const bool bIsAutosaving = MCOwnServer::Saving(); // server != null && server.isCurrentlySaving() (:1174-1175)
	MCHud_LastAutosaveValue = MCHud_AutosaveValue;
	MCHud_AutosaveValue += 0.2f * ((bIsAutosaving ? 1.0f : 0.0f) - MCHud_AutosaveValue); // Mth.lerp(0.2F, value, isAutosaving ? 1.0F : 0.0F) (Mth.java:540-542)
	Chat.Conn = &C;
	GMCGameScreens.Conn = &C; GMCGameScreens.InBed.Conn = &C; // the screens send through the connection (StatsScreen.java:95, InBedChatScreen.java:31)
	// Gui.tick (:105-113): the in-bed chat screen opens while the own player sleeps (bSleeping = metadata key 14, MCHud.cpp SelfData) and closes on waking
	if (bSleeping) { if (GMCGameScreens.Kind == FMCGameScreens::EKind::None) GMCGameScreens.Open(FMCGameScreens::EKind::InBed); }
	else if (GMCGameScreens.Kind == FMCGameScreens::EKind::InBed)
	{
		FString Woke; const bool bReopen = GMCGameScreens.InBed.PlayerWokeUp(Woke); // onPlayerWokeUp (InBedChatScreen.java:35-44)
		GMCGameScreens.Close();
		if (bReopen) MCMenu_OpenChat(Woke); // IB:38-39: reopen ChatScreen with the draft text
	}
	// Player / LivingEntity
	if (DamageCooldown > 0 && !bPaused) --DamageCooldown;
	if (HurtTime > 0 && !bPaused) --HurtTime;
	for (int32& P : Pop) if (P > 0) --P;
	if (bSleeping) SleepTimer = FMath::Min(SleepTimer + 1, 100); else if (SleepTimer > 0 && ++SleepTimer >= 110) SleepTimer = 0;
	PortalO = Portal; NauseaO = Nausea;
	if (GMCPlayer.bDead) ++MCHud_DeathTime; else MCHud_DeathTime = 0; // Q471: LivingEntity.tickDeath (LivingEntity.java:560-564) counts deathTime (:237) while dying; the client never stops counting
	{
		bInPortal = false; const FBox3d B = GMCPlayer.Bounds();
		for (int32 X = FMath::FloorToInt32(B.Min.X); X <= FMath::FloorToInt32(B.Max.X); ++X) for (int32 Y = FMath::FloorToInt32(B.Min.Y); Y <= FMath::FloorToInt32(B.Max.Y); ++Y) for (int32 Z = FMath::FloorToInt32(B.Min.Z); Z <= FMath::FloorToInt32(B.Max.Z); ++Z)
		{ const int32 S = (int32)C.GetBlockStateAt(X, Y, Z); bInPortal |= GMCBlockRegistry.States.IsValidIndex(S) && GMCBlockRegistry.States[S].Name == TEXT("nether_portal"); }
		if (bInPortal && C.PortalCooldown > 0) { C.PortalCooldown = 10; bInPortal = false; } // Entity.setAsInsidePortal (Entity.java:2689-2691), Player.getDimensionChangingDelay = 10
		if (C.PortalCooldown > 0) --C.PortalCooldown; // processPortalCooldown (LocalPlayer.java:770)
		if (bInPortal && Portal == 0.0f) { const FMCSoundRef S = MakeShared<FMCSoundInstance>(TEXT("block.portal.trigger"), EMCSoundSource::Ambient, 0.25f, MCSoundManager::Rand() * 0.4f + 0.8f, MCSound_Random().NextLong()); S->bRelative = true; S->bLinear = false; FMCSoundEngine::Get().Play(S); } // LocalPlayer.handlePortalTransitionEffect: portal trigger sound when the effect starts, before the step (LocalPlayer.java:950-954,960); SimpleSoundInstance.forLocalAmbience(PORTAL_TRIGGER, random.nextFloat() * 0.4F + 0.8F, 0.25F), attenuation NONE (SimpleSoundInstance.java:67-71)
		Portal = FMath::Clamp(bInPortal ? Portal + 0.0125f : Portal - 0.05f, 0.0f, 1.0f);
		const FMCLangEffect* N = Effect(TEXT("nausea")); // MobEffect blend: 150 in, 20 out, starting 60 before the end
		Nausea = FMath::Clamp(N && (N->Duration < 0 || N->Duration > 60) ? Nausea + 1.0f / 150.0f : Nausea - 1.0f / 20.0f, 0.0f, 1.0f);
	}
	Cooldowns.Tick(); if (GMC264TickRateManager.RunsNormally()) Border.Tick(); MCLang_TickEffects(); // ClientLevel.tick:307 getWorldBorder().tick() is inside the :306 runsNormally gate

	// Hud.tick
	Titles.Tick(); MCHudTick20Hz(DamageCooldown > 0); Chat.Tick(); MCHudChat_Tick(); // ChatListener.tick (ChatListener.java:35-54): the delayed-message queue releases one per tick
	if (WM) // updateVignetteBrightness
	{
		const FMCEnvironment& Env = FMCEnvironment::Get(); const FVector Eye(GMCPlayer.Pos.X, GMCPlayer.Pos.Y + GMCPlayer.EyeHeight(), GMCPlayer.Pos.Z);
		const int32 X = FMath::FloorToInt32(Eye.X), Y = FMath::FloorToInt32(Eye.Y), Z = FMath::FloorToInt32(Eye.Z), Dark = (int32)(15.0f - Env.Float(TEXT("minecraft:gameplay/sky_light_level"))); // skyDarken = 15 - SKY_LIGHT_LEVEL (Level.java:733)
		// LevelReader.java:159-161 getMaxLocalRawBrightness: X/Z outside [-30000000, 30000000) read as full brightness 15.
		const int32 Raw = (X < -30000000 || X >= 30000000 || Z < -30000000 || Z >= 30000000) ? 15 : FMath::Max((int32)WM->GetBlockLight(X, Y, Z), (int32)WM->GetSkyLight(X, Y, Z) - Dark); // LevelLightEngine.java:146-150: max(blockLight, skyLight - skyDampen)
		const float F = Raw / 15.0f, Ambient = FMCEnvironment::Get().AmbientLight(); // DimensionType.ambientLight (DimensionType.java:38); vanilla values: overworld 0, nether 0.1, end 0.25
		const float Level = Ambient + (1.0f - Ambient) * (F / (4.0f - 3.0f * F)); // Lightmap.getBrightness (Lightmap.java:92-96): lerp(ambientLight, curved, 1) = ambient + (1 - ambient) * curved
		MCHud_EyeBrightness = Level; // Q471: LevelExtractor.java:445 WaterOverlay brightness = Lightmap.getBrightness(dimensionType, getMaxLocalRawBrightness(eyePos)) — the same eye position and formula as above
		Vignette += (FMath::Clamp(1.0f - Level, 0.0f, 1.0f) - Vignette) * 0.01f;
	}
	const int32 Slot = 36 + FMath::Clamp(GMCHudState.SelectedSlot, 0, 8); const FMCHudState::FSlot& S = GMCHudState.Inventory[Slot]; const int32 ItemId = S.Count > 0 ? S.ItemId : -1;
	if (ItemId != LastItemId || S.CustomName != LastItemHover) { Titles.ShowItemName(ItemId > 0 ? ItemName(Slot) : FMCRichText()); LastItemId = ItemId; LastItemHover = S.CustomName; }

	if (const FMCEntityRecord* V = C.EntityStore.Find(Vehicle)) if (V->IsLiving())
	{
		float& M = MaxHealthOf.FindOrAdd(Vehicle); const double* Max = V->Attr.Find(23); M = Max ? (float)*Max : FMath::Max(M, V->Health()); // getMaxHealth (Hud.java:729): the synched max_health (Attributes.java order); the guess only before it has come
	}
}

// DebugCrosshairRenderer.java: the three axes from the middle of the screen, 0.01 * gui scale long one block ahead, under the hud projection;
// first a black line 4 pixels wide each, then red X, green Y and blue Z with 2 pixels, the far one first.
static void MCHud_Crosshair3D(FMCGuiList& L, int32 W, int32 H, double XRot, double YRot, double HudFov)
{
	const double Gui = FMath::Max(MCGui_ScaleNow(), 1), S = 0.01 * Gui, XR = FMath::DegreesToRadians(XRot), YR = FMath::DegreesToRadians(YRot), F = H * 0.5 / FMath::Tan(FMath::DegreesToRadians(HudFov) * 0.5);
	const FVector Axes[3] = { FVector(-S, 0, 0), FVector(0, S, 0), FVector(0, 0, -S) }; const int32 Colors[3] = { -65536, -16711936, -8421377 };
	FVector End[3];
	for (int32 i = 0; i < 3; ++i)
	{
		const FVector A = Axes[i], B(A.X * FMath::Cos(YR) + A.Z * FMath::Sin(YR), A.Y, -A.X * FMath::Sin(YR) + A.Z * FMath::Cos(YR));
		const double PY = B.Y * FMath::Cos(XR) - B.Z * FMath::Sin(XR), PZ = B.Y * FMath::Sin(XR) + B.Z * FMath::Cos(XR) - 1.0;
		End[i] = FVector(B.X / -PZ * F, -PY / -PZ * F, PZ);
	}
	int32 Order[3] = { 0, 1, 2 }; Algo::Sort(Order, [&End](int32 A, int32 B) { return End[A].Z < End[B].Z; });
	for (int32 Pass = 0; Pass < 2; ++Pass) for (int32 i : Order)
	{
		const double Half = (Pass ? 1.0 : 2.0) / Gui; const int32 Steps = FMath::Max(1, FMath::CeilToInt32(FVector2D(End[i].X, End[i].Y).Size() * Gui));
		for (int32 k = 0; k <= Steps; ++k) { const double X = W * 0.5 + End[i].X * k / Steps, Y = H * 0.5 + End[i].Y * k / Steps; L.Fill(X - Half, Y - Half, X + Half, Y + Half, Pass ? Colors[i] : -16777216); }
	}
}

void FMCHud::Crosshair(FMCGuiList& L, int32 W, int32 H) const
{
	if (GMCDebug3DCrosshair) return; // Hud.java:436-460: the sprite, the size-15 stratum blit (:437-439) and the whole attack indicator are inside !isCurrentlyEnabled(THREE_DIMENSIONAL_CROSSHAIR); MCHud_Crosshair3D draws the axes
	L.Sprite(TEXT("hud/crosshair"), (W - 15) / 2, (H - 15) / 2, 15, 15);
	if (GMCOptions.Get(TEXT("attackIndicator")) != 1.0) return; // Q202: Hud.java:440 attackIndicator()==CROSSHAIR, OFF=0/CROSSHAIR=1/HOTBAR=2 (MCOptions.cpp:215-217)
	const float Scale = GMCHand.AttackStrength(0.0f), Delay = (float)(1.0 / GMCPlayer.AttrAttackSpeed * 20.0); const int32 X = W / 2 - 8, Y = H / 2 - 7 + 16; // Delay > 5.0F: Hud.java:444 getCurrentItemAttackStrengthDelay (Player.java:1798-1800)
	// Q258: bLivingTarget = crosshairPickEntity.isAlive() (Hud.java:445; set in MCActions.cpp:608);
	// MCHudArActiveInRange = the ATTACK_RANGE isInRange check (Hud.java:446-447).
	if (bLivingTarget && Scale >= 1.0f && Delay > 5.0f && MCHudArActiveInRange()) L.Sprite(TEXT("hud/crosshair_attack_indicator_full"), X, Y, 16, 16);
	else if (Scale < 1.0f) { L.Sprite(TEXT("hud/crosshair_attack_indicator_background"), X, Y, 16, 4); const int32 P = (int32)(Scale * 17.0f); if (P > 0) L.SpriteRegion(TEXT("hud/crosshair_attack_indicator_progress"), 16, 4, 0, 0, X, Y, P, 4); }
}

void FMCHud::Hotbar(FMCGuiList& L, int32 W, int32 H, float Partial) const
{
	const int32 C = W / 2, Sel = FMath::Clamp(GMCHudState.SelectedSlot, 0, 8);
	const auto Slot = [&](int32 X, int32 Y, int32 Index, int32 Seed) // Seed: Hud.java:574-587, seed starts at 1 and seed++ per slot, the offhand takes the next one (10)
	{
		const FMCHudState::FSlot& S = GMCHudState.Inventory[Index]; if (S.Count <= 0 || S.ItemId <= 0) return;
		const bool bUse = GMCHand.bUsing && Index == (GMCHand.UseHand ? 45 : 36 + Sel);
		FMCItemPop P; P.PopTime = Pop[Index]; P.Update(X, Y, Partial); P.Apply(L); // the stack's dye/potion/firework colors tint the icon (Dye.java:19, Potion.java:25-26, Firework.java:26-48)
		const FMCItemTints ST = MCPackItem_With(MCItemModels::TintsOf(S.Ext.Dye, S.Ext.bHasPotion, S.Ext.PotionColor, S.Ext.FireworkExplosion, S.Ext.bFoil, S.Ext.BannerPatterns, S.Ext.BaseColor), S, bUse); // Q337: the slot stack's own banner layers + base colour
		if (!MCItemBundle_Draw(L, S, X, Y)) L.Item(MCItemViewId(S, bUse, GMCHand.UsedTicks()), X, Y, ST, Seed);
		if (P.bActive) P.Restore(L);
		int64 SlotWNum = 0, SlotWDen = 1; // Q423: bundle contents weight for the bar (BundleContents.java:73-81); non-bundles keep 0/1
		if (MCScr_IsBundleItem(S.ItemId))
			for (const FMCHudState::FMCBundleSlotEntry& BE : S.Ext.BundleItems) MCItemBundleEntryWeight(BE, SlotWNum, SlotWDen);
		MCItemDecor_Draw(L, X, Y, S.Count, S.Damage, S.MaxDamage > 0 ? S.MaxDamage : S.ItemId >= 0 && S.ItemId < UE_ARRAY_COUNT(MCItemIcons::GItemMaxDamage) ? MCItemIcons::GItemMaxDamage[S.ItemId] : 0, Cooldowns.Percent(MCItemCooldownGroup(TEXT("minecraft:") + MCItemModels::NameOf(S.ItemId).Replace(TEXT("minecraft:"), TEXT("")), MCItemCooldownPatchGroup(S.Ext.Patch)), Partial), FString(), (int32)SlotWNum, (int32)SlotWDen); // Q423: cooldown group of the USE_COOLDOWN component (ItemCooldowns.java:47-51), same capture as MCActions.cpp:400-404
	};
	L.Sprite(TEXT("hud/hotbar"), C - 91, H - 22, 182, 22); L.Sprite(TEXT("hud/hotbar_selection"), C - 92 + Sel * 20, H - 23, 24, 23);
	const bool bOff = GMCHudState.Inventory[45].Count > 0; const bool bOffRight = MainArm == 0; // Q202: Hud.java:558 offhandArm = getMainArm().getOpposite(); MainArm 0 LEFT -> offhand right
	if (bOff) L.Sprite(bOffRight ? TEXT("hud/hotbar_offhand_right") : TEXT("hud/hotbar_offhand_left"), bOffRight ? C + 91 : C - 120, H - 23, 29, 24); // Hud.java:566-572: screenCenter+91 / screenCenter-91-29
	for (int32 i = 0; i < 9; ++i) Slot(C - 90 + i * 20 + 2, H - 19, 36 + i, 1 + i); // Hud.java:574-579: seed = 1, seed++ per slot
	if (bOff) Slot(bOffRight ? C + 101 : C - 117, H - 19, 45, 10); // Hud.java:582-589: screenCenter+91+10 / screenCenter-91-26; seed++ after the loop = 10 in either arm branch
	if (GMCOptions.Get(TEXT("attackIndicator")) == 2.0) // Q202: Hud.java:591 attackIndicator()==HOTBAR
	{
		const float Scale = GMCHand.AttackStrength(0.0f); // :592 getAttackStrengthScale(0.0F)
		if (Scale < 1.0f)
		{
			const int32 Y = H - 20, X = bOffRight ? C - 91 - 22 : C + 91 + 6; // :594-598: offhandArm==RIGHT -> left side; offhandArm==LEFT -> right side
			const int32 P = (int32)(Scale * 19.0f); // :600 (int)(scale*19.0F)
			L.Sprite(TEXT("hud/hotbar_attack_indicator_background"), X, Y, 18, 18); // :601
			L.SpriteRegion(TEXT("hud/hotbar_attack_indicator_progress"), 18, 18, 0, 18 - P, X, Y + 18 - P, 18, P); // :602 sprite (18,18, 0, 18-progress)
		}
	}
}

void FMCHud::Player(FMCGuiList& L, int32 W, int32 H, int32 VehicleHearts) const
{
	const FMCHudState& S = GMCHudState; const int32 Health = FMath::CeilToInt(S.Health), Old = S.DisplayHealth, XL = W / 2 - 91, XR = W / 2 + 91, Y0 = H - 39; const bool bBlink = MCHudIsBlinking();
	FMCHudJRandom Rnd; Rnd.SetSeed((int32)((uint32)S.TickCount * 312871u));
	const float Max = FMath::Max(MaxHealth, (float)FMath::Max(Old, Health)); const int32 Absorb = FMath::CeilToInt(Absorption);
	const int32 Rows = FMath::CeilToInt((Max + Absorb) / 2.0f / 10.0f), RowH = FMath::Max(10 - (Rows - 2), 3); int32 YAir = Y0 - 10;
	const int32 Regen = Effect(TEXT("regeneration")) ? S.TickCount % FMath::CeilToInt(Max + 5.0f) : -1;

	if (Armor > 0) for (int32 i = 0; i < 10; ++i)
		L.Sprite(i * 2 + 1 < Armor ? TEXT("hud/armor_full") : i * 2 + 1 == Armor ? TEXT("hud/armor_half") : TEXT("hud/armor_empty"), XL + i * 8, Y0 - (Rows - 1) * RowH - 10, 9, 9);

	const TCHAR* Type = Effect(TEXT("poison")) ? TEXT("poisoned_") : Effect(TEXT("wither")) ? TEXT("withered_") : Frozen >= 140 ? TEXT("frozen_") : TEXT("");
	const auto Heart = [&](const TCHAR* T, int32 X, int32 Y, bool bB, bool bHalf) { L.Sprite(FString::Printf(TEXT("hud/heart/%s%s%s%s"), T, bHardcore ? TEXT("hardcore_") : TEXT(""), bHalf ? TEXT("half") : TEXT("full"), bB ? TEXT("_blinking") : TEXT("")), X, Y, 9, 9); };
	const int32 Own = FMath::CeilToInt(Max / 2.0), Extra = FMath::CeilToInt(Absorb / 2.0);
	for (int32 i = Own + Extra - 1; i >= 0; --i)
	{
		const int32 X = XL + i % 10 * 8, Half = i * 2; int32 Y = Y0 - i / 10 * RowH;
		if (Health + Absorb <= 4) Y += Rnd.NextInt(2);
		if (i < Own && i == Regen) Y -= 2;
		L.Sprite(FString::Printf(TEXT("hud/heart/container%s%s"), bHardcore ? TEXT("_hardcore") : TEXT(""), bBlink ? TEXT("_blinking") : TEXT("")), X, Y, 9, 9);
		if (i >= Own) { const int32 A = Half - Own * 2; if (A < Absorb) Heart(FCString::Strcmp(Type, TEXT("withered_")) == 0 ? Type : TEXT("absorbing_"), X, Y, false, A + 1 == Absorb); }
		if (bBlink && Half < Old) Heart(Type, X, Y, true, Half + 1 == Old);
		if (Half < Health) Heart(Type, X, Y, false, Half + 1 == Health);
	}

	if (VehicleHearts == 0) // extractFood
	{
		const TCHAR* Hunger = Effect(TEXT("hunger")) ? TEXT("_hunger") : TEXT("");
		for (int32 i = 0; i < 10; ++i)
		{
			const int32 X = XR - i * 8 - 9; int32 Y = Y0; if (S.Saturation <= 0.0f && S.TickCount % (S.Food * 3 + 1) == 0) Y += Rnd.NextInt(3) - 1;
			L.Sprite(FString(TEXT("hud/food_empty")) + Hunger, X, Y, 9, 9);
			if (i * 2 + 1 < S.Food) L.Sprite(FString(TEXT("hud/food_full")) + Hunger, X, Y, 9, 9); else if (i * 2 + 1 == S.Food) L.Sprite(FString(TEXT("hud/food_half")) + Hunger, X, Y, 9, 9);
		}
		YAir -= 10;
	}

	const int32 MaxAir = 300, A = FMath::Clamp(Air, 0, MaxAir); const bool bWater = GMCPlayer.bEyeInWater; // extractAirBubbles (Hud.java:868-896): maxAirSupplyTicks = player.getMaxAirSupply(), the camera player (Hud.java:707-709, :778); Entity.getMaxAirSupply is a hardcoded 300 (Entity.java:2891-2893) and Player never overrides it — only Axolotl/Dolphin/Nautilus do, and no attribute exists
	if (!bWater && A >= MaxAir) return;
	if (!bWater) LastBubble = 0;
	const auto Bubble = [A, MaxAir](int32 Off) { return FMath::CeilToInt((float)((A + Off) * 10) / MaxAir); };
	const int32 Full = Bubble(-2), Popping = Bubble(0), Empty = 10 - Bubble(A != 0 && bWater ? 1 : 0), Y = YAir - (MCGetVisibleVehicleHeartRows(VehicleHearts) - 1) * 10;
	for (int32 b = 1; b <= 10; ++b)
	{
		const int32 X = XR - (b - 1) * 8 - 9;
		if (b <= Full) L.Sprite(TEXT("hud/air"), X, Y, 9, 9);
		else if (Full != Popping && b == Popping && bWater) { L.Sprite(TEXT("hud/air_bursting"), X, Y, 9, 9); if (LastBubble != b) { LastBubble = b; MCSoundManager::PlayPlayer(TEXT("ui.hud.bubble_pop"), 0.5f + 0.1f * FMath::Max(0, Empty - 3 + 1), 1.0f + 0.1f * FMath::Max(0, Empty - 5 + 1)); } }
		else if (b > 10 - Empty) L.Sprite(TEXT("hud/air_empty"), X, Y + (Empty == 10 && S.TickCount % 2 == 0 ? Rnd.NextInt(2) : 0), 9, 9);
	}
}

extern int32 GMCameraType; // MCUnrealPlayerController.cpp: 0 = first person
void FMCHud::Draw(FMCGuiList& L, int32 W, int32 H, UMCConnection& C, float Partial, float DeltaTicks)
{
	const int32 HudFrom = L.Ops.Num(); TGuardValue<bool> Arriving(bHidden, bHidden || MCEnter_Hud() < 0.01f); // nothing over the arrival in a world, then it comes in softly
	MCIme_Listen();
	const int32 Mode = C.JoinGameGameType; const double Now = NowMs(); const FMCEnvironment& Env = FMCEnvironment::Get();
	// Demo world: Minecraft.isDemo() reads gameConfig.game.demo (Minecraft.java:324, :2525-2527); the port has no game
	// config, so an mc.demo cvar stands in, following the mc.showSubtitles pattern below.
	static IConsoleVariable* DemoCVar = IConsoleManager::Get().RegisterConsoleVariable(TEXT("mc.demo"), 0, TEXT("Hud: demo world (demo timer, Hud.java:633-653)"));
	const bool bDemo = DemoCVar->GetInt() != 0;
	const FMCEntityRecord* V = C.EntityStore.Find(Vehicle); if (V && !V->IsLiving()) V = nullptr;
	// Hud.java:435: in spectator the crosshair only shows when canRenderCrosshairForSpectator(the crosshair hitResult)
	// (:465-479); the pick is this frame's, same eye/dir as MCHudArActiveInRange (:1082-1084).
	bool bSpecMenu = false;
	if (Mode == 3) // SPECTATOR (MCActions.cpp:359)
	{
		const FVector PickEye(GMCPlayer.Pos.X, GMCPlayer.Pos.Y + GMCPlayer.EyeHeight(), GMCPlayer.Pos.Z);
		const double PickPR = FMath::DegreesToRadians((double)GMCPlayer.XRot), PickYR = FMath::DegreesToRadians((double)GMCPlayer.YRot);
		const FVector PickDir(-FMath::Sin(PickYR) * FMath::Cos(PickPR), -FMath::Sin(PickPR), FMath::Cos(PickYR) * FMath::Cos(PickPR));
		bSpecMenu = MCHudSpectatorCrosshair(C, MCHudArPick(C, PickEye, PickDir));
	}
	const FMCHudVisibility Vis = MCHud_VisibleParts(Mode, V != nullptr, false, bHidden, GMCameraType == 0, bSpecMenu);
	const bool bSurvival = Mode == 0 || Mode == 2; const FVector Feet = FMath::Lerp(GMCPlayer.PrevPos, GMCPlayer.Pos, (double)Partial), Eye = GMCPlayer.CameraPos(Partial);

	// Q280: Hud.java:283 options.vignette() gates extractVignette; default true (MCOptions.cpp:127) = previous hardcoded true.
	FMCOverlayInput In; In.bVignetteOption = GMCOptions.Get(TEXT("vignette")) != 0.0; In.bHasCamera = true; In.DistToBorder = Border.DistanceTo(Feet.X, Feet.Z); In.BorderLerpSpeed = Border.LerpSpeed(); In.BorderWarningTime = Border.WarningTime; In.BorderLerpTarget = Border.LerpTarget();
	In.BorderSize = Border.Size; In.BorderWarningBlocks = Border.WarningBlocks; In.VignetteBrightness = Vignette; In.bFirstPerson = GMCameraType == 0;
	In.bScoping = GMCHand.bUsing && FMCItemUse::Of(GMCHand.UseItemId).Use == FMCItemUse::Spyglass; Scope = In.bScoping ? FMath::Lerp(Scope, 1.125f, FMath::Min(0.5f * DeltaTicks, 1.0f)) : 0.5f; In.ScopeScale = Scope;
	static const int32 Pumpkin = MCItemModels::IdOf(TEXT("carved_pumpkin")); if (GMCHudState.Inventory[5].Count > 0 && GMCHudState.Inventory[5].ItemId == Pumpkin) In.CameraOverlayPath = TEXT("misc/pumpkinblur");
	if (const FMCPackComps* HC = GMCHudState.Inventory[5].Count > 0 ? GMCHudState.Inventory[5].Ext.Pack.Get() : nullptr; HC && (HC->bEquip || HC->Gone.Contains(TEXT("equippable")))) { FString O = HC->EquipSlot == 4 ? HC->Overlay : FString(); int32 C = INDEX_NONE; if (O.FindChar(TEXT(':'), C)) O = O.Mid(C + 1); O.RemoveFromStart(TEXT("textures/")); O.RemoveFromEnd(TEXT(".png")); In.CameraOverlayPath = O; } // the helmet's own EQUIPPABLE.camera_overlay
	In.TicksFrozen = Frozen; In.PercentFrozen = FMath::Min(Frozen, 140) / 140.0f; MCUltraFx_Frozen(In.PercentFrozen); In.PartialTicks = Partial; In.OPortalEffectIntensity = PortalO; In.PortalEffectIntensity = Portal; In.NauseaIntensity = FMath::Lerp(NauseaO, Nausea, Partial); In.ScreenEffectScale = (float)GMCOptions.Get(TEXT("screenEffectScale")); // Q280: Hud.java:312 screenEffectScale option; default 1.0 = field default (MCScreenOverlays.h:49)
	In.SleepTimer = (float)SleepTimer; In.bHasVehicle = In.bVehicleShowHealth = V != nullptr; if (V) { In.VehicleMaxHealth = MaxHealthOf.FindRef(Vehicle); In.VehicleHealth = V->Health(); }

	// Q471: ScreenEffectRenderer.submit's inputs, resolved the way LevelExtractor.extractPlayerState does it
	// (LevelExtractor.java:410-456); the quads themselves are projected and emitted by MCOverlays_DrawEyeQuads below.
	In.bAvatarIsSleeping = GMCPlayer.bSleeping; // cameraRenderState.entityRenderState.isSleeping (ScreenEffectRenderer.java:39)
	In.bHasPlayer = In.bHasAvatar = true;       // playerRenderState.hasPlayer && avatarRenderState != null (:39): the local player is always both here
	In.bIsSpectator = Mode == 3;                // avatarRenderState.isSpectator (:53)
	In.bRenderFirstPerson = GMCameraType == 0;  // cameraRenderState.isFirstPerson (:53)
	In.bOnFire = MCHud_EyeBurning;              // playerRenderState.isOnFire (:58) <- player.isOnFire() (LevelExtractor.java:442), shared-flags bit 0 (Entity.java:2752-2755)
	if (GMCameraType == 0 && Mode != 3)         // water and fire only in first person and not spectator (:53; LevelExtractor.java:440)
	{
		if (GMCPlayer.bEyeInWater)              // player.isEyeInFluid(FluidTags.WATER) (LevelExtractor.java:441)
		{
			In.bHasWaterOverlay = true;                 // waterOverlay != null (:446-448)
			In.WaterUOffset = -GMCPlayer.YRot / 64.0f;  // -player.getYRot() / 64.0F (:447)
			In.WaterVOffset = GMCPlayer.XRot / 64.0f;   // player.getXRot() / 64.0F (:448)
			In.WaterColor = MCHud_ColorFromFloat(0.1f, MCHud_EyeBrightness, MCHud_EyeBrightness, MCHud_EyeBrightness); // ARGB.colorFromFloat(0.1F, brightness, brightness, brightness) (:446); brightness = LevelExtractor.java:445, computed in Tick's vignette block
		}
		if (MCHud_EyeBurning)                   // player.isOnFire() (:442)
		{
			// FIRE_1 (ModelBakery.FIRE_1, ScreenEffectRenderer.java:59-60) is a 32-frame strip; the frame clock, the 0..31
			// order and V = Frame/32 .. (Frame+1)/32 are MCEntityFlames.cpp:34-41.
			const int32 FireFrame = (int32)(Env.GetGameTime() % 100000);
			In.FireU0 = 0.0f; In.FireV0 = 0.0f; In.FireU1 = 1.0f; In.FireV1 = 1.0f; In.FireFrame = FireFrame; // one frame of the strip
		}
	}
	// The fovs the block scan and the hud projection need: Camera.calculateFov (:226-233), calculateHudFov (:235-237),
	// createCullFrustum's fovForCulling (:200), options.fov() as the stored slider (Options.java:808-822, MCOptions.cpp:42-48).
	const double OptFov = (double)(int32)(GMCOptions.Get(TEXT("fov")) * 40.0 + 70.0);
	const double FovEffectScale = GMCOptions.Get(TEXT("fovEffectScale")); // options.fovEffectScale().get().floatValue() (Camera.java:240)
	const bool bEyeInFluid = GMCPlayer.bEyeInWater || GMCPlayer.bEyeInLava; // getFogType() FOG_WATER/FOG_LAVA (Camera.java:247-250), the port's closest to isEyeInFluid
	double FovCalc = OptFov * FMath::Lerp((double)GMCPlayer.PrevFovMod, (double)GMCPlayer.FovMod, (double)Partial); // fov = optionsFov * Mth.lerp(partialTicks, oldFovModifier, fovModifier) (:231); no panoramic camera in the port (:227-229)
	FovCalc = MCHud_ModifyFov(FovCalc, GMCPlayer.bDead, bEyeInFluid, Partial, FovEffectScale); // (:232)
	const double HudFov = MCHud_ModifyFov(70.0, GMCPlayer.bDead, bEyeInFluid, Partial, FovEffectScale); // calculateHudFov = modifyFovBasedOnDeathOrFluid(partialTicks, 70.0F) (:235-237), no fovModifier
	// LevelExtractor.getViewBlockingState (:458-474): player.noPhysics (spectator, Player.java:244) -> null (:459-461);
	// otherwise the first block around the camera's near-plane AABB whose isViewBlocking passes wins (forEachUntil ABORT, :465-472).
	if (!GMCPlayer.bSpectator)
	{
		// Frustum.getNearPlaneBounds (Frustum.java:128-136): the four near-plane clip corners through the rotation-only
		// inverse (Camera.java:199-208), i.e. Eye + Fwd*0.05 +- Up*tan(fovForCulling/2)*0.05 +- Right*tan(...)*aspect, the
		// same port as MCCameraFx.cpp:137-141; moved by the camera position at LevelExtractor.java:463 (Frustum.prepare :72-76).
		const double FovCull = FMath::Max(FovCalc, OptFov); // createCullFrustum (:200): Math.max(this.fov, options.fov().get().intValue())
		const double YR2 = FMath::DegreesToRadians((double)GMCPlayer.YRot), PR2 = FMath::DegreesToRadians((double)GMCPlayer.XRot);
		const FVector Fwd(-FMath::Sin(YR2) * FMath::Cos(PR2), -FMath::Sin(PR2), FMath::Cos(YR2) * FMath::Cos(PR2)); // the MCHud.cpp:1090 basis
		const FVector Right(-FMath::Cos(YR2), 0.0, -FMath::Sin(YR2));
		const FVector Up = Right.Cross(Fwd);
		const double ZNear = 0.05; // the cull frustum's near (Camera.java:201-208)
		const double PlaneHeight = FMath::Tan(FovCull * UE_DOUBLE_PI / 360.0) * ZNear; // tan(fovForCulling/2) * near
		const double PlaneWidth = PlaneHeight * ((double)W / (double)H); // perspective aspect = winW / winH (:202)
		const FVector Near = Eye + Fwd * ZNear;
		const FVector NearExt = Up.GetAbs() * PlaneHeight + Right.GetAbs() * PlaneWidth; const FVector NearLo = Near - NearExt, NearHi = Near + NearExt; // the box around the four corners
		const FMCPhysicsData& Phys = FMCPhysicsData::Get();
		auto ScanNearPlane = [&In, &C, &Phys, NearLo, NearHi]() -> bool
		{
			for (int32 ScanX = FMath::FloorToInt32(NearLo.X), ScanXE = FMath::FloorToInt32(NearHi.X); ScanX <= ScanXE; ++ScanX)
				for (int32 ScanY = FMath::FloorToInt32(NearLo.Y), ScanYE = FMath::FloorToInt32(NearHi.Y); ScanY <= ScanYE; ++ScanY)
					for (int32 ScanZ = FMath::FloorToInt32(NearLo.Z), ScanZE = FMath::FloorToInt32(NearHi.Z); ScanZ <= ScanZE; ++ScanZ)
					{
						const uint32 SId = C.GetBlockStateAt(ScanX, ScanY, ScanZ);
						const FMCBlockState* BS = GMCBlockRegistry.States.IsValidIndex(SId) ? &GMCBlockRegistry.States[SId] : nullptr; // the :1112 pattern
						if (!BS || (BS->Flags & GMCBlockModels::MCOF_INVISIBLE)) continue; // filterState(renderShape != INVISIBLE) (LevelExtractor.java:465-468)
						if (!Phys.IsLoaded() || !MCHud_ViewBlocking(Phys, SId, *BS, ScanX, ScanY, ScanZ, NearLo, NearHi)) continue;
						// BlockOverlay(sprite.atlasLocation(), u0, v0, u1, v1) (:436-437): the state's particle sprite, a
						// standalone non-animated picture, so its UVs span the full 0..1.
						In.bHasBlockOverlay = true;
						In.BlockOverlayPath = MCParticles::SpriteName(SId); // getParticleMaterial(state).sprite(): grass shows dirt
						In.BlockU0 = 0.0f; In.BlockV0 = 0.0f; In.BlockU1 = 1.0f; In.BlockV1 = 1.0f;
						return true; // forEachUntil Continuation.ABORT (:466-468): the first view-blocking state wins
					}
			return false;
		};
		ScanNearPlane();
	}
	// Drawn first and outside if (!bHidden): ScreenEffectRenderer's eye quads ignore F1 (hideGui only gates the item
	// activation animation, ScreenEffectRenderer.java:65-67) and sit behind the whole HUD list; the hand is drawn by
	// the world renderer outside the GUI list, so these quads are in front of it.
	MCOverlays_DrawEyeQuads(L, W, H, In, (float)HudFov);

	if (!bHidden)
	{
		MCOverlays_CameraOverlays(L, W, H, In);
		GMCDebug3DCrosshair = GMCDebugEntries.IsEnabledByStatus(TEXT("3d_crosshair")); // Hud.java:436, LevelExtractor.java:224
		if (Vis.bCrosshair) Crosshair(L, W, H);
		if (GMCDebug3DCrosshair && GMCameraType == 0) MCHud_Crosshair3D(L, W, H, GMCHudViewX, GMCHudViewY, HudFov); // GameRenderer.java:702-705
		if (bSurvival) Player(L, W, H, MCGetVehicleMaxHearts(V != nullptr, In.VehicleMaxHealth));
		MCOverlays_VehicleHealth(L, W, H, In);
		FMCContextInput X; X.bHasExperience = bSurvival; X.XpProgress = GMCHudState.XpProgress; X.bRidingJumpable = GMCOwnRideHud.bJumpable; X.JumpRidingScale = GMCOwnRideHud.JumpScale; X.JumpCooldown = GMCOwnRideHud.Cooldown; X.XpLevel = GMCHudState.XpLevel; X.XpDisplayStartTick = XpStart; X.TickCount = GMCHudState.TickCount;
		X.bHasCameraEntity = true; X.CameraUuid = C.GetProfileId(); X.CamX = Feet.X; X.CamY = Feet.Y; X.CamZ = Feet.Z; X.ViewX = Eye.X; X.ViewY = Eye.Y; X.ViewZ = Eye.Z; X.CamYaw = GMCPlayer.YRot; X.CamPitch = GMCPlayer.XRot; X.Fov = 70.0f; X.DepthFar = FMath::Max(Env.RenderDistance * 64.0f, 2048.0f);
		for (const FMCWaypoint& P : Ways.Waypoints) if (P.bIsUuid) for (const TPair<int32, FMCEntityRecord>& KV : C.EntityStore.Entities) if (KV.Value.Uuid == P.Id)
		{ const FVector Q = KV.Value.GetRenderPos(); X.Entities.Add({ P.Id, Q.X, Q.Y + 1.62, Q.Z, FMath::FloorToInt32(Q.X), FMath::FloorToInt32(Q.Y), FMath::FloorToInt32(Q.Z) }); }
		MCContextBar_Draw(L, W, H, X, Ways);
		if (Vis.bHotbar) Hotbar(L, W, H, Partial); // Q202: Hud.java:549 extractItemHotbar draws after the contextual bar (:540-545), before effects (:239)
		else MCSpectatorGui_Draw(L, W, H, C); // Q212: Hud.java:546-551 spectator -> spectatorGui.extractRenderState (Vis.bHotbar = !bSpectator, MCHudModes.cpp:74-77)
		// Hud.java:238 -> :550 extractSelectedItemName runs inside extractHotbarAndDecorations right after the hotbar
		// (:549), before effects (:239), boss (:240), the sidebar (:246) and the title (:248); Titles.Draw's copy of
		// it is suppressed by zeroing its timer at the call below.
		if (Titles.ToolHighlightTimer > 0 && !Titles.LastItemName.IsEmpty()) // H:609
		{
			const int32 ItemW = L.WidthOf(Titles.LastItemName); // H:615 font.width(str)
			int32 ItemY = H - 59;                                 // H:617
			if (!bSurvival) ItemY += 14;                          // H:618-620 !gameMode.canHurtPlayer()
			int32 ItemAlpha = (int32)(Titles.ToolHighlightTimer * 256.0F / 10.0F); if (ItemAlpha > 255) ItemAlpha = 255; // H:622-625 truncating cast, note 256.0F
			if (ItemAlpha > 0) MCHud_BackdropText(L, Titles.LastItemName, (W - ItemW) / 2, ItemY, ItemW, (ItemAlpha << 24) | 0xFFFFFF, Titles.bBackgroundForChatOnly, Titles.TextBackgroundOpacity); // H:616 centered x, :627-629 ARGB.white(alpha)
		}
		TArray<FMCEffectView> Fx; for (const FMCLangEffect& E : GMCLEffects) Fx.Add({ E.EffectId, E.Duration, E.Amplifier, (E.Flags & 1) != 0, (E.Flags & 4) != 0 });
		if (GMCScr.Kind != MC_SCR_INVENTORY || !GMCScr.bSeesEffects) MCEffects_Draw(L, Fx, W, bDemo); // Hud.java:483: the inventory lists them itself when it has the room; bDemo shifts the icons down 15 (Hud.java:492-494)
		Boss.Draw(L, W, H, Now);
	}
	MCOverlays_Sleep(L, W, H, In);
	if (!bHidden)
	{
		if (bDemo) // Q258: Hud.java:633-653 extractDemoOverlay, before the scoreboard (:245-246); nextStratum has no FMCGuiList counterpart (MCScoreboard.cpp:262)
		{
			const int64 GameTime = Env.GetGameTime();
			const FMCRichText Msg = MCPlainText(GameTime >= 120500 ? MCLang(TEXT("demo.demoExpired")) : MCHud_LangArgs(TEXT("demo.remainingTime"), { MCHud_FormatTickDuration((int32)(120500 - GameTime), GMC264TickRateManager.TickRate) })); // Hud.java:643 tickRateManager().tickrate(), the replica MCProtocol.h:386-388, not a fixed 20
			const int32 DemoW = MCGui_Width(Msg);
			MCHud_BackdropText(L, Msg, W - DemoW - 10, 5, DemoW, -1, Titles.bBackgroundForChatOnly, Titles.TextBackgroundOpacity); // :647-650
		}
		Score.DrawSidebar(L, W, H, C.GetUsername()); // Hud.java:246 extractScoreboardSidebar; the held item name drew before it (H:238 -> :550, above after the hotbar)
		const int32 ItemTimerSave = Titles.ToolHighlightTimer; Titles.ToolHighlightTimer = 0; // suppress Titles.Draw's item-name part: it already drew after the hotbar (H:238 -> :550)
		Titles.Draw(L, W, H, Partial, bSurvival); // :247 extractOverlayMessage, :248 extractTitle, both after the sidebar (:246)
		Titles.ToolHighlightTimer = ItemTimerSave;
		if (!GMCChatOpen && GMCGameScreens.Kind != FMCGameScreens::EKind::InBed) Chat.Draw(L, W, H, false);
		// PlayerTabOverlay.extractRenderState (:101-103): with the key held the list still stays hidden in the own world
		// (Minecraft.isLocalServer(), MCHudWidget.cpp:52) while at most one player is listed and there is no LIST objective.
		const FString* ListObjName = Score.DisplayObjectives.Find(0); // :99-100 getDisplayObjective(DisplaySlot.LIST), LIST = id 0 (DisplaySlot.java:8)
		int32 ListedCount = 0; for (const FMCTabList::FEntry& E : Tab.Entries) if (E.bListed) ++ListedCount; // :102 getListedOnlinePlayers().size() (CPL:2401-2403)
		const auto TabTeam = [this](const FString& N) { const FMCPlayerTeam* T = Score.TeamOf(N); return T ? T->Name : FString(); };
		const auto TabDecorate = [this](const FMCTabList::FEntry& E) { FMCRichText T = E.bHasDisplay ? E.Display : Score.NameWithTeam(E.Name, MCPlainText(E.Name)); if (E.GameMode == 3) for (FMCTextRun& R : T) R.bItalic = true; return T; };
		Tab.SetVisible(bTab && !(GMCServerPacks.ServerKey == MCOwnWorldKey() && ListedCount <= 1 && ListObjName == nullptr), TabTeam, TabDecorate); // setVisible (:82-91, :103, :105)
		if (Tab.bVisible) Tab.Draw(L, W, H, bOnline, Score, ListObjName, GMCHudState.TickCount, TabTeam, TabDecorate); // :106-107 nextStratum has no FMCGuiList counterpart + extractContents
	}
	if (GMCChatOpen) Chat.DrawScreen(L, W, H, Now);
	if (bBookOpen)
	{
		if (Book.bLectern) SyncLectern(); // Q135: mirror the lectern container like the screen's listeners (LS:97-104) before the page-indicator count check below
		L.InGameBackground(W, H); // BookEditScreen / BookViewScreen.extractBackground -> Screen's
		// BookEditScreen/BookSignScreen geometry, set per frame like Chat.DrawScreen's box (MCHudChat.cpp:226).
		BookPageBox.Width = BookTitleBox.Width = [](const FString& S) { return MCGui_Width(MCPlainText(S)); }; // font.width, as FMCChat::Open (MCHudChat.cpp:120)
		if (Book.bSigning) Book.Author = C.GetUsername(); // BSS:38 "book.byAuthor" owner.getName()
		if (Book.Pages.Num() != BookPages.Num()) { Book.Pages.Reset(); for (const FString& P : BookPages) Book.Pages.Add(MCPlainText(P)); } // the edit-screen page indicator reads Pages.Num() (MCBookScreen.cpp)
		const bool bEditPage = Book.bEditable && !Book.bSigning; // the signing screen only has the title box (BookSignScreen.java:48-55)
		if (bEditPage) { BookPageBox.X = (W - 114) / 2 - 8; BookPageBox.Y = 28; BookPageBox.W = 122; BookPageBox.H = 134; BookPageBox.MaxLength = 1024; BookPageBox.LineLimit = 126 / 9; } // BES:75-85: geometry, setCharacterLimit(1024) (:84), setLineLimit(126 / 9) (:85); MultiLineEditBox has no decorations or background (BES:76, 79)
		if (Book.bSigning) { BookTitleBox.X = (W - 114) / 2 - 3; BookTitleBox.Y = 50; BookTitleBox.W = 114; BookTitleBox.H = 20; BookTitleBox.MaxLength = 15; BookTitleBox.bBordered = false; } // BSS:48-50
		Book.Draw(L, W, H, FMath::FloorToInt32(MouseX), FMath::FloorToInt32(MouseY),
			[](const FMCRichText& T, int32 SplitWidth, TArray<FMCRichText>& Lines) { MCGui_Split(T, SplitWidth, Lines); }, // BVS:183 font.split
			[](const FString& Key) { return MCLang(*Key); });
		if (bEditPage) BookPageBox.Draw(L, Now);
		if (Book.bSigning) BookTitleBox.Draw(L, Now);
		// handleCursor (AB:34, AW:77-81) for the book-screen widgets; geometry mirrors MCBookScreen.cpp (BVS/BES/BSS/LS).
		// Widget order kept so the last request wins like Java's widget list: signing = titleBox, finalize, cancel (BSS:48,56-60);
		// edit = back, forward, sign, Done (BES:90-101); lectern = Done, Take Book, forward, back (LS init -> BVS:102-105);
		// view = Done, forward, back (BVS:116-128). PageButton extends Button and all menu Buttons are active -> hand when hovered.
		{
			const int32 BLeft = (W - 192) / 2, BTop = 2, BMenuTop = BTop + 192 + 2; // backgroundLeft/Top + menuControlsTop (BVS:208-218)
			const int32 BBackX = BLeft + 43, BFwdX = BLeft + 116, BPageY = BTop + 157; // BVS:48-50,125-126
			const int32 BMx = FMath::FloorToInt32(MouseX), BMy = FMath::FloorToInt32(MouseY);
			const bool bBBackVisible = Book.Page > 0;                                     // BVS:152; BES:160
			const bool bBFwdVisible = Book.bEditable ? Book.Page < 99 : Book.Page < Book.Pages.Num() - 1; // BES:161 vs BVS:151
			auto BHover = [&](int32 X, int32 Y, int32 Wd, int32 Ht) { return BMx >= X && BMx < X + Wd && BMy >= Y && BMy < Y + Ht; };
			if (Book.bSigning)
			{
				if (BHover((W - 114) / 2 - 3, 50, 114, 20)) MCGui_RequestCursor(BookTitleBox.bEditable ? EMCCursor::IBeam : EMCCursor::NotAllowed); // titleBox is an EditBox (BSS:48-53); EditBox.java:486-487
				if (BHover(W / 2 - 100, 196, 98, 20)) MCGui_RequestCursor(!(Book.Title.IsEmpty() || Book.Title.TrimStartAndEnd().IsEmpty()) ? EMCCursor::PointingHand : EMCCursor::NotAllowed); // finalize active only while the title is not blank (BSS:47,54)
				if (BHover(W / 2 + 2, 196, 98, 20)) MCGui_RequestCursor(EMCCursor::PointingHand); // GUI_CANCEL stays active (BSS:57-60)
			}
			else
			{
				if (Book.bEditable)
				{
					if (bBBackVisible && BHover(BBackX, BPageY, 23, 13)) MCGui_RequestCursor(EMCCursor::PointingHand); // back PageButton (BES:90)
					if (bBFwdVisible && BHover(BFwdX, BPageY, 23, 13)) MCGui_RequestCursor(EMCCursor::PointingHand);   // forward PageButton (BES:91)
					if (BHover(W / 2 - 98 - 2, BMenuTop, 98, 20)) MCGui_RequestCursor(EMCCursor::PointingHand);        // SIGN_BOOK_LABEL (BES:93-97)
					if (BHover(W / 2 + 2, BMenuTop, 98, 20)) MCGui_RequestCursor(EMCCursor::PointingHand);             // GUI_DONE (BES:98-101)
				}
				else if (Book.bLectern)
				{
					if (BHover(W / 2 - 98 - 2, BMenuTop, 98, 20)) MCGui_RequestCursor(EMCCursor::PointingHand);        // GUI_DONE (LS:61)
					if (BHover(W / 2 + 2, BMenuTop, 98, 20)) MCGui_RequestCursor(EMCCursor::PointingHand);             // TAKE_BOOK_LABEL (LS:62)
					if (bBFwdVisible && BHover(BFwdX, BPageY, 23, 13)) MCGui_RequestCursor(EMCCursor::PointingHand);   // forward PageButton (BVS:125)
					if (bBBackVisible && BHover(BBackX, BPageY, 23, 13)) MCGui_RequestCursor(EMCCursor::PointingHand);  // back PageButton (BVS:126)
				}
				else
				{
					if (BHover((W - 200) / 2, BMenuTop, 200, 20)) MCGui_RequestCursor(EMCCursor::PointingHand);        // GUI_DONE (BVS:118)
					if (bBFwdVisible && BHover(BFwdX, BPageY, 23, 13)) MCGui_RequestCursor(EMCCursor::PointingHand);   // forward PageButton (BVS:125)
					if (bBBackVisible && BHover(BBackX, BPageY, 23, 13)) MCGui_RequestCursor(EMCCursor::PointingHand);  // back PageButton (BVS:126)
				}
			}
		}
	}
	if (bSignOpen)
	{
		Sign.GuiWidth = W; // AS:101
		if (double Dx = 0, Dy = 0; FMCBoxInput::Dragged(&Sign, L, Dx, Dy) && !Sign.bOnDone) Sign.MoveCursorTo(Sign.PosAt(Dx, H), true); // EditBox.onDrag (EB:416-418)
		Sign.Draw(L, W, H, [](const FString& Key) { return MCLang(*Key); });
	}
	// Footer Done button click (AdvancementsScreen.java:76 -> onClose :89-91): FMCAdvancementScreen::HitTab flagged it
	// on the controller's click path (MCUnrealPlayerController.cpp:1666-1669); close with the same sequence as the
	// controller's Escape path (:1543-1548).
	if (bAdvOpen && AdvScreen.bClosed)
	{
		AdvScreen.bClosed = false;
		bAdvOpen = false;
		if (SendSeen) SendSeen(FString(), true); // removed() (AS:94-100): ServerboundSeenAdvancementsPacket.closedScreen
		if (GMCGameScreens.bAdvFromPause) { GMCGameScreens.bAdvFromPause = false; GMCGameScreens.Open(FMCGameScreens::EKind::Pause); } // onClose -> setScreen(lastScreen)
	}
	if (bAdvOpen) L.MenuBackground(W, H);
	if (bAdvOpen) AdvScreen.Draw(L, W, H, FMath::FloorToInt32(MouseX), FMath::FloorToInt32(MouseY));
	MCEnter_Fade(L, HudFrom, MCEnter_Hud()); GMCGameScreens.Draw(L, W, H, MouseX, MouseY); // Q132: pause / stats / in-bed screens, or the DisconnectedScreen (Gui.java screen stack)
	// Q258: Hud.extractSavingIndicator (:1271-1286) at Gui.java:216-218 — after the screens, before the toasts,
	// NOT gated on F1 (isHudHidden only gates Hud.extractRenderState, Hud.java:232-234). nextStratum (:1282) has no
	// FMCGuiList counterpart. SAVING_TEXT = translatable("menu.savingLevel") (Hud.java:123).
	if (GMCOptions.Get(TEXT("showAutosaveIndicator")) == 1.0 && (MCHud_AutosaveValue > 0.0f || MCHud_LastAutosaveValue > 0.0f))
	{
		const int32 Alpha = FMath::FloorToInt32(255.0f * FMath::Clamp(MCHud_LastAutosaveValue + DeltaTicks * (MCHud_AutosaveValue - MCHud_LastAutosaveValue), 0.0f, 1.0f)); // Mth.lerp(realtimeDeltaTicks, last, value) (:1273-1275)
		if (Alpha > 0)
		{
			const FMCRichText Saving = MCPlainText(MCLang(TEXT("menu.savingLevel")));
			const int32 SavingW = MCGui_Width(Saving), Color = (Alpha << 24) | 0xFFFFFF; // ARGB.color(alpha, -1) (:1279)
			MCHud_BackdropText(L, Saving, W - SavingW - 5, H - 9 - 5, SavingW, Color, Titles.bBackgroundForChatOnly, Titles.TextBackgroundOpacity); // :1280-1283
		}
	}
	{ TArray<FString> Heard; Toasts.Tick(Now, Heard); for (const FString& S : Heard) MCSoundManager::PlayUi(S, 1.0f, 1.0f); }
	static IConsoleVariable* ShowSubs = IConsoleManager::Get().RegisterConsoleVariable(TEXT("mc.showSubtitles"), 0, TEXT("Options: Show Subtitles"));
	// SubtitleOverlay.java:35-41: isListening follows options.showSubtitles() in extractRenderState, and onPlaySound
	// (:109-123) only records while listening — so the option gates the recording here. Turning it off clears nothing
	// else (:52-55 purgeOldInstances only ages existing entries per frame). ShowSubs has static storage, so the
	// lambda uses it without capturing.
	if (!FMCSoundEngine::Get().OnPlay) FMCSoundEngine::Get().OnPlay = [](const FMCSoundInstance& S, const FString& Key, float Range) { if (!Key.IsEmpty() && ShowSubs->GetInt()) GMCHud.Subs.Play(MCPlainText(MCLang(*Key)), S.Pos, Range, NowMs(), S.bLooping); };
	// Q258 subtitles vs F1 (Hud.java:251-254): with the HUD visible the subtitles draw when no screen is open or the
	// open screen is an in-game UI; hidden, only for in-game UI screens. isInGameUi overrides: AbstractContainerScreen:674
	// (every non-CLOSED GMCScr.Kind), AbstractSignEditScreen:171, BookEditScreen:190, BookSignScreen:74, BookViewScreen:290,
	// AbstractCommandBlockEditScreen:124, JigsawBlockEditScreen:181, StructureBlockEditScreen:460, TestBlockEditScreen:72,
	// TestInstanceBlockEditScreen:216; Screen.java:525-527 default false (chat, advancements, pause...).
	const bool bInGameUi = GMCScr.Kind != MC_SCR_CLOSED || bSignOpen || bBookOpen
		|| GMCGameScreens.Kind == FMCGameScreens::EKind::CommandBlock || GMCGameScreens.Kind == FMCGameScreens::EKind::Structure
		|| GMCGameScreens.Kind == FMCGameScreens::EKind::Jigsaw || GMCGameScreens.Kind == FMCGameScreens::EKind::TestBlock
		|| GMCGameScreens.Kind == FMCGameScreens::EKind::TestInstance;
	const bool bAnyScreen = bInGameUi || bAdvOpen || GMCChatOpen || GMCGameScreens.Kind != FMCGameScreens::EKind::None;
	if (ShowSubs->GetInt() && (bInGameUi || (!bHidden && !bAnyScreen))) { const double Y = FMath::DegreesToRadians((double)GMCPlayer.YRot), P = FMath::DegreesToRadians((double)GMCPlayer.XRot); Subs.Draw(L, W, H, Now, Eye, FVector(-FMath::Sin(Y) * FMath::Cos(P), -FMath::Sin(P), FMath::Cos(Y) * FMath::Cos(P)), FVector(-FMath::Sin(Y) * FMath::Sin(P), FMath::Cos(P), FMath::Cos(Y) * FMath::Sin(P))); }
}
