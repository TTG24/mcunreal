// MCSpectatorGui.cpp — Q212: the spectator hotbar menu.
// Citations: SG = c264 client/gui/components/spectator/SpectatorGui.java, SM = c264 client/gui/spectator/SpectatorMenu.java,
// ROOT = RootSpectatorMenuCategory.java, TPP = TeleportToPlayerMenuCategory.java, TTT = TeleportToTeamMenuCategory.java
// (with TeamSelectionItem :70-123), PMI = PlayerMenuItem.java, SP = SpectatorPage.java, PFE = PlayerFaceExtractor.java,
// A = m264 util/ARGB.java, GE = GuiGraphicsExtractor.java, O = Options.java, MC = Minecraft.java, MH = MouseHandler.java.
#include "Gui/MCSpectatorGui.h"
#include "Gui/MCHud.h"
#include "Gui/MCTooltip.h"  // MCLang
#include "Net/MCConnection.h"
#include "Player/MCOptions.h"

extern const int32 MC_TeamColorRgb[16]; // TeamColor RGB table, EXISTS at MCScoreboard.cpp:6-7 (TextColor.java:20-35)

namespace
{
	double MCSP_NowMs() { return FPlatformTime::Seconds() * 1000.0; } // Util.getMillis (SG:32, :122, :127)

	// ARGB helpers, same semantics as MCTitles.cpp:6-58 (unique MCSP_ names for the unity build).
	int32 MCSP_Channel(float V) { return FMath::FloorToInt(V * 255.0F); } // ARGB.as8BitChannel (A:341-343) = Mth.floor(v * 255.0F)
	int32 MCSP_White(float Alpha) { return MCSP_Channel(Alpha) << 24 | 16777215; } // ARGB.white(float) (A:292-294); negative when opaque
	int32 MCSP_Color(int32 A, int32 R, int32 G, int32 B) { return (A & 0xFF) << 24 | (R & 0xFF) << 16 | (G & 0xFF) << 8 | B & 0xFF; } // ARGB.color (A:70-72)
	int32 MCSP_ColorFromFloat(float A, float R, float G, float B) { return MCSP_Color(MCSP_Channel(A), MCSP_Channel(R), MCSP_Channel(G), MCSP_Channel(B)); } // ARGB.colorFromFloat (A:313-315)
	int32 MCSP_ScaleRgb(int32 Color, float Scale) // ARGB.scaleRGB(int, float) (A:142-148): alpha kept, (int)(channel*Scale) truncates, clamp 0..255
	{
		return MCSP_Color((Color >> 24) & 0xFF, FMath::Clamp((int32)(((Color >> 16) & 0xFF) * Scale), 0, 255), FMath::Clamp((int32)(((Color >> 8) & 0xFF) * Scale), 0, 255), FMath::Clamp((int32)((Color & 0xFF) * Scale), 0, 255));
	}
	int32 MCSP_Multiply(int32 Lhs, int32 Rhs) // ARGB.multiply (A:82-88): -1 keeps the other side, else per-channel a*b/255 int division
	{
		if (Lhs == -1) return Rhs;
		if (Rhs == -1) return Lhs;
		return (((Lhs >> 24) & 0xFF) * ((Rhs >> 24) & 0xFF) / 255) << 24
			| (((Lhs >> 16) & 0xFF) * ((Rhs >> 16) & 0xFF) / 255) << 16
			| (((Lhs >> 8) & 0xFF) * ((Rhs >> 8) & 0xFF) / 255) << 8
			| (((Lhs & 0xFF) * (Rhs & 0xFF)) / 255);
	}

	// GE:329-337 textWithBackdrop with options.getBackgroundColor(0.0F) (O:1539-1541): backgroundForChatOnly
	// (default true, MCOptions.cpp:187) -> opacity 0 -> no fill, else textBackgroundOpacity (default 0.5, MCOptions.cpp:185).
	void MCSP_BackdropText(FMCGuiList& L, const FMCRichText& T, int32 X, int32 Y, int32 W, int32 TextColor)
	{
		const float Opacity = GMCOptions.Get(TEXT("backgroundForChatOnly")) != 0.0 ? 0.0F : (float)GMCOptions.Get(TEXT("textBackgroundOpacity")); // O:1535-1537
		const int32 BackgroundColor = (MCSP_Channel(Opacity) & 0xFF) << 24; // colorFromFloat(opacity, 0, 0, 0) (O:1540) + as8BitChannel (A:341-343)
		if (BackgroundColor != 0) L.Fill(X - 2, Y - 2, X + W + 2, Y + 9 + 2, MCSP_Multiply(BackgroundColor, TextColor)); // GE:331-334
		L.String(T, X, Y, TextColor, true); // GE:336
	}

	// Key message of an options key mapping, duplicated from MCCreativeScreen.cpp:342-366
	// (InputConstants.java:305-321, Component.translatable rules) with unique MCSP_ names.
	FString MCSP_KeyMessage(const FString& KeyName)
	{
		if (KeyName.IsEmpty()) return FString();
		if (KeyName.StartsWith(TEXT("key.mouse.")))
		{
			const FString Value = MCLang(*KeyName);
			if (Value != KeyName) return Value; // Language.getInstance().has(name) (InputConstants.java:320)
			const FString Label = MCLang(TEXT("key.mouse"));
			int32 Dot = INDEX_NONE;
			KeyName.FindLastChar(TEXT('.'), Dot);
			return Dot != INDEX_NONE ? Label.Replace(TEXT("%1$s"), *KeyName.Mid(Dot + 1)) : Label; // translatable("key.mouse", value) (:320)
		}
		if (KeyName == TEXT("key.keyboard.unknown")) return MCLang(TEXT("key.keyboard.unknown")); // InputConstants.java:308-310
		const FString Suffix = KeyName.StartsWith(TEXT("key.keyboard.")) ? KeyName.Mid(13) : FString(); // only names of one character
		if (Suffix.Len() == 1 && (FChar::IsAlpha(Suffix[0]) || FChar::IsDigit(Suffix[0]))) return Suffix.ToUpper(); // single-char SDL name -> literal (:314-315)
		return MCLang(*KeyName); // translatable(keyboardTranslationKey(name)) (:316)
	}

	FString MCSP_OptionKeyMessage(const TCHAR* MappingName) // MCCreativeScreen.cpp:362-366: current binding Key falling back to DefaultKey
	{
		const FMCKeyMapping* KM = GMCOptions.FindKey(MappingName);
		return KM ? MCSP_KeyMessage(!KM->Key.IsEmpty() ? KM->Key : KM->DefaultKey) : FString();
	}

	// The SpectatorMenuItem implementations. An absent entry = EMPTY_SLOT (SM:26-44), carried by bEmpty.
	enum EItemKind : uint8
	{
		MCSP_Close,          // CloseSpectatorItem (SM:115-135)
		MCSP_ScrollLeft,     // SCROLL_LEFT = ScrollMenuItem(-1, true) (SM:19, :137-170)
		MCSP_ScrollRightOn,  // SCROLL_RIGHT_ENABLED = ScrollMenuItem(1, true) (SM:20)
		MCSP_ScrollRightOff, // SCROLL_RIGHT_DISABLED = ScrollMenuItem(1, false) (SM:21)
		MCSP_Player,         // PlayerMenuItem (PMI:12-42)
		MCSP_Team,           // TeamSelectionItem (TTT:70-123)
		MCSP_CategoryPlayer, // TeleportToPlayerMenuCategory as a root menu item (TPP:20-68)
		MCSP_CategoryTeam,   // TeleportToTeamMenuCategory as a root menu item (TTT:25-68)
	};

	struct FMCSpItem
	{
		bool bEmpty = true;               // == SpectatorMenu.EMPTY_SLOT (SM:26-44)
		uint8 Kind = MCSP_Close;
		FGuid Id;                         // PMI: profile id (:13-19, :24); TTT: a random member's id for the face icon (:95-96)
		FString Name;                     // PMI: literal(profile.name()) (:14, :18)
		FMCRichText Display;              // TTT: team.getDisplayName() (:105-107)
		FString TeamName;                 // TTT: the team name key into GMCHud.Score.Teams (PlayerTeam.java:20)
		int32 GameMode = 0;               // PMI: gameMode for isEnabled (:39-41); GameType.SPECTATOR = 3 (GameType.java:21)
		TArray<FMCTabList::FEntry> MemberInfos; // TTT: the team's non-spectator PlayerInfos (:73, :82-89), feeds selectCategory (:100-102)
		TArray<FMCSpItem> CategoryItems;  // category kinds: the category's items (TPP:25,31-37; TTT:29,36-38)
		FMCRichText CategoryPrompt;       // category.getPrompt() (TPP:44-47, TTT:46-49, ROOT:23-26)
	};

	// SpectatorMenu (SM:14-171). The current category's items and prompt are snapshotted like Java's category objects.
	struct FMCSpMenu
	{
		TArray<FMCSpItem> Items;   // category.getItems() (SM:60, :64)
		FMCRichText Prompt;        // category.getPrompt() (SG:95)
		int32 SelectedSlot = -1;   // SM:47
		int32 Page = 0;            // SM:48

		// getItem (SM:55-66) with SpectatorPage bounds (SP:18-20): slot 0 past the first page scrolls left,
		// slot 7 the right arrow (enabled only while more items follow), slot 8 close, else the category item.
		FMCSpItem GetItem(int32 Slot) const
		{
			const int32 Index = Slot + Page * 6; // SM:56
			if (Page > 0 && Slot == 0) { FMCSpItem I; I.bEmpty = false; I.Kind = MCSP_ScrollLeft; return I; } // SM:57-58 SCROLL_LEFT
			if (Slot == 7) { FMCSpItem I; I.bEmpty = false; I.Kind = Index < Items.Num() ? MCSP_ScrollRightOn : MCSP_ScrollRightOff; return I; } // SM:59-60
			if (Slot == 8) { FMCSpItem I; I.bEmpty = false; I.Kind = MCSP_Close; return I; } // SM:61-62 CLOSE_ITEM
			return Index >= 0 && Index < Items.Num() ? Items[Index] : FMCSpItem(); // SM:63-65 firstNonNull(items.get(index), EMPTY_SLOT)
		}
	};

	bool MCSP_IsEnabled(const FMCSpItem& I)
	{
		switch (I.Kind)
		{
		case MCSP_Close: return true;                                          // SM:131-134
		case MCSP_ScrollLeft: case MCSP_ScrollRightOn: return true;             // SM:19-20, the enabled field
		case MCSP_ScrollRightOff: return false;                                 // SM:21
		case MCSP_Player: return I.GameMode != 3;                               // PMI:39-41 gameMode != SPECTATOR
		case MCSP_Team: return true;                                            // TTT:119-122
		default: return !I.CategoryItems.IsEmpty();                             // category items: !items.isEmpty (TPP:64-67, TTT:65-68)
		}
	}

	FMCRichText MCSP_GetName(const FMCSpItem& I)
	{
		switch (I.Kind)
		{
		case MCSP_Close: return MCPlainText(MCLang(TEXT("spectatorMenu.close"))); // SM:23, :121-124
		case MCSP_ScrollLeft: return MCPlainText(MCLang(TEXT("spectatorMenu.previous_page"))); // SM:24, :152-153 direction < 0
		case MCSP_ScrollRightOn: case MCSP_ScrollRightOff: return MCPlainText(MCLang(TEXT("spectatorMenu.next_page"))); // SM:25, :153
		case MCSP_Player: return MCPlainText(I.Name);                           // PMI:14, :18, :28-31
		case MCSP_Team: return I.Display;                                       // TTT:105-107 team.getDisplayName()
		default: return MCPlainText(MCLang(I.Kind == MCSP_CategoryPlayer ? TEXT("spectatorMenu.teleport") : TEXT("spectatorMenu.team_teleport"))); // TPP:23,:55-57; TTT:27,:56-58
		}
	}

	// PROFILE_ORDER (TPP:22): Comparator.comparing(profile id) = UUID.compareTo: mostSigBits then leastSigBits,
	// both unsigned. FGuid A,B = most significant, C,D = least significant (inverse of FMCReader::ReadUUID, MCBuffer.h:190-200).
	bool MCSP_IdLess(const FGuid& X, const FGuid& Y)
	{
		if (X.A != Y.A) return X.A < Y.A;
		if (X.B != Y.B) return X.B < Y.B;
		if (X.C != Y.C) return X.C < Y.C;
		return X.D < Y.D;
	}

	// connection.getPlayerInfo(name) (TTT:85) = ClientPacketListener.playerInfoMap (MCTabList.h:31): every known player.
	const FMCTabList::FEntry* MCSP_FindPlayerInfo(const FString& Name)
	{
		for (const FMCTabList::FEntry& E : GMCHud.Tab.Entries) if (E.Name == Name) return &E;
		return nullptr;
	}

	FMCSpItem MCSP_MakePlayerItem(const FGuid& Id, const FString& Name, int32 GameMode) // PlayerMenuItem (PMI:12-19)
	{
		FMCSpItem I; I.bEmpty = false; I.Kind = MCSP_Player; I.Id = Id; I.Name = Name; I.GameMode = GameMode; return I;
	}

	// TeleportToPlayerMenuCategory (TPP:20-47): items from the ctor (:27-37: filter gameMode != SPECTATOR :33,
	// sort by profile id :34, map to PlayerMenuItem :35), prompt spectatorMenu.teleport.prompt (:24, :44-47).
	FMCSpMenu MCSP_MakePlayerCategory(const TArray<FMCTabList::FEntry>& Infos)
	{
		FMCSpMenu Cat; Cat.Prompt = MCPlainText(MCLang(TEXT("spectatorMenu.teleport.prompt")));
		for (const FMCTabList::FEntry& E : Infos) if (E.GameMode != 3) Cat.Items.Add(MCSP_MakePlayerItem(E.Id, E.Name, E.GameMode));
		Cat.Items.Sort([](const FMCSpItem& X, const FMCSpItem& Y) { return MCSP_IdLess(X.Id, Y.Id); }); // TPP:34 sorted(PROFILE_ORDER)
		return Cat;
	}

	// TeleportToTeamMenuCategory (TTT:25-49): items = scoreboard.getPlayerTeams() flatMapped TeamSelectionItem.create
	// (:31-38; Scoreboard.java:303-305 getPlayerTeams = teamsByName.values), prompt spectatorMenu.team_teleport.prompt (:28, :46-49).
	FMCSpMenu MCSP_MakeTeamCategory()
	{
		FMCSpMenu Cat; Cat.Prompt = MCPlainText(MCLang(TEXT("spectatorMenu.team_teleport.prompt")));
		for (const TPair<FString, FMCPlayerTeam>& KV : GMCHud.Score.Teams)
		{
			const FMCPlayerTeam& Team = KV.Value;
			FMCSpItem I; I.bEmpty = false; I.Kind = MCSP_Team; I.TeamName = Team.Name; I.Display = Team.DisplayName; // TTT:105-107 getName
			for (const FString& Name : Team.Players) // TTT:84 team.getPlayers()
			{
				const FMCTabList::FEntry* Info = MCSP_FindPlayerInfo(Name); // TTT:85 connection.getPlayerInfo(name), nullable
				if (Info && Info->GameMode != 3) I.MemberInfos.Add(*Info); // TTT:86-88 non-null && gameMode != SPECTATOR
			}
			if (I.MemberInfos.IsEmpty()) continue; // TTT:91-93 Optional.empty() -> the flatMap drops the team (:37)
			I.Id = I.MemberInfos[FMath::RandRange(0, I.MemberInfos.Num() - 1)].Id; // TTT:95-96 iconSkin = RandomSource...nextInt(players.size())
			Cat.Items.Add(MoveTemp(I));
		}
		return Cat;
	}

	// SpectatorMenu ctor (SM:50-53) ROOT:13-16
	// categories, prompt spectatorMenu.root.prompt (ROOT:10, :23-26). Listed players = Tab entries with listed set
	// (TPP:28 connection.getListedOnlinePlayers, ClientPacketListener.java:1900-1905; MCTabList.cpp:206 precedent).
	FMCSpMenu MCSP_OpenMenu()
	{
		FMCSpMenu M;
		TArray<FMCTabList::FEntry> Listed;
		for (const FMCTabList::FEntry& E : GMCHud.Tab.Entries) if (E.bListed) Listed.Add(E);
		const FMCSpMenu PlayerCat = MCSP_MakePlayerCategory(Listed);
		const FMCSpMenu TeamCat = MCSP_MakeTeamCategory();
		FMCSpItem PlayerItem; PlayerItem.bEmpty = false; PlayerItem.Kind = MCSP_CategoryPlayer; // the category is itself a menu item (TPP:20)
		PlayerItem.CategoryItems = PlayerCat.Items; PlayerItem.CategoryPrompt = PlayerCat.Prompt;
		FMCSpItem TeamItem; TeamItem.bEmpty = false; TeamItem.Kind = MCSP_CategoryTeam; // TTT:25
		TeamItem.CategoryItems = TeamCat.Items; TeamItem.CategoryPrompt = TeamCat.Prompt;
		M.Items.Add(MoveTemp(PlayerItem)); M.Items.Add(MoveTemp(TeamItem));
		M.Prompt = MCPlainText(MCLang(TEXT("spectatorMenu.root.prompt"))); // ROOT:10, :23-26
		return M;
	}

	// The spectatorGui instance the HUD owns (SG fields :21-25; Hud.java keeps one per HUD): one file-static here.
	struct FMCSpState
	{
		double LastSelectionTime = 0; // SG:24, stamped on every interaction (:32, :122, :127)
		bool bMenu = false;           // SG:25 @Nullable SpectatorMenu menu
		FMCSpMenu Menu;
	} GSp;

	void MCSP_MenuExit() // SG:103-107 onSpectatorMenuClosed: menu = null, lastSelectionTime = 0
	{
		GSp.bMenu = false; GSp.LastSelectionTime = 0;
	}

	float MCSP_GetHotbarAlpha() // SG:40-43 getHotbarAlpha
	{
		const double Delta = GSp.LastSelectionTime - MCSP_NowMs() + 5000.0; // FADE_OUT_DELAY (SG:21)
		return (float)FMath::Clamp(Delta / 2000.0, 0.0, 1.0); // FADE_OUT_TIME (SG:22), Math.clamp(:42)
	}

	// PMI:22-26: if isEnabled
	// m264 ServerboundTeleportToEntityPacket.java:26-28: the write is writeUUID only = writeLong(most) + writeLong(least),
	// big-endian (the inverse of FMCReader::ReadUUID, MCBuffer.h:190-200). Packet id 0x40: GameProtocols.java:133
	// SERVERBOUND_TELEPORT_TO_ENTITY, counted from :63 in addPacket order (the 64th; anchors SET_CARRIED_ITEM :123 = 0x36
	// and USE_ITEM_ON :135 = 0x42 match MCProtocol.h). MCProtocol.h has no entry and is outside this card's WRITE.
	void MCSP_SendTeleport(UMCConnection& C, const FGuid& Id)
	{
		TArray<uint8> Body;
		const uint32 Parts[4] = { Id.A, Id.B, Id.C, Id.D };
		for (uint32 P : Parts) { Body.Add((uint8)(P >> 24)); Body.Add((uint8)(P >> 16)); Body.Add((uint8)(P >> 8)); Body.Add((uint8)P); }
		C.SendPlayPacket(0x40, Body);
	}

	void MCSP_SelectItem(UMCConnection& C, const FMCSpItem& I);

	void MCSP_SelectSlot(UMCConnection& C, int32 Slot) // SM:86-95 selectSlot
	{
		const FMCSpItem Item = GSp.Menu.GetItem(Slot); // SM:87 getItem(slot)
		if (Item.bEmpty) return; // SM:88 item != EMPTY_SLOT
		if (GSp.Menu.SelectedSlot == Slot && MCSP_IsEnabled(Item)) MCSP_SelectItem(C, Item); // SM:89-90 already selected: use it
		else GSp.Menu.SelectedSlot = Slot; // SM:91-93 select it
	}

	void MCSP_SelectItem(UMCConnection& C, const FMCSpItem& I)
	{
		switch (I.Kind)
		{
		case MCSP_Close: MCSP_MenuExit(); break; // SM:117-118 -> SG:103-107
		case MCSP_ScrollLeft: GSp.Menu.Page += -1; break; // SM:147-148 page += direction (-1, SM:19)
		case MCSP_ScrollRightOn: case MCSP_ScrollRightOff: GSp.Menu.Page += 1; break; // SM:147-149 direction 1 (SM:20-21)
		case MCSP_Player: if (MCSP_IsEnabled(I)) MCSP_SendTeleport(C, I.Id); break; // PMI:22-26
		case MCSP_Team: // TTT:100-102 TTT:100-102
		{
			const FMCSpMenu Cat = MCSP_MakePlayerCategory(I.MemberInfos); // the ctor filters (:33) and sorts (:34) again
			GSp.Menu.Items = Cat.Items; GSp.Menu.Prompt = Cat.Prompt;
			GSp.Menu.SelectedSlot = -1; GSp.Menu.Page = 0; // SM:105-109 selectCategory
			break;
		}
		default: // category items: SM:105-109 selectCategory(this) via TPP:50-52 / TTT:51-53
			GSp.Menu.Items = I.CategoryItems; GSp.Menu.Prompt = I.CategoryPrompt;
			GSp.Menu.SelectedSlot = -1; GSp.Menu.Page = 0;
			break;
		}
	}

	// SG:31-38 onHotbarSelected(slot): stamp the time; with a menu open select the slot, else open a new menu.
	void MCSP_OnHotbarSelected(UMCConnection& C, int32 Slot)
	{
		GSp.LastSelectionTime = MCSP_NowMs(); // SG:32
		if (GSp.bMenu) MCSP_SelectSlot(C, Slot); // SG:33-34
		else { GSp.Menu = MCSP_OpenMenu(); GSp.bMenu = true; } // SG:35-37 SG:35-37
	}

	// SG:113-124 onMouseScrolled(wheel): slide the selection over empty and disabled slots, no wrap.
	void MCSP_OnMouseScrolled(UMCConnection& C, int32 Wheel)
	{
		int32 NewSlot = GSp.Menu.SelectedSlot + Wheel; // SG:114
		while (NewSlot >= 0 && NewSlot <= 8) // SG:116
		{
			const FMCSpItem Item = GSp.Menu.GetItem(NewSlot); // SG:117: skip EMPTY_SLOT and disabled items
			if (!Item.bEmpty && MCSP_IsEnabled(Item)) break;
			NewSlot += Wheel; // SG:118
		}
		if (NewSlot >= 0 && NewSlot <= 8) // SG:120-123
		{
			MCSP_SelectSlot(C, NewSlot); // SG:121
			GSp.LastSelectionTime = MCSP_NowMs(); // SG:122
		}
	}

	// SG:126-136 onHotbarActionKeyPressed: stamp the time; with a menu open a second press on the selected
	// slot uses the item, otherwise open a new menu.
	void MCSP_OnHotbarActionKeyPressed(UMCConnection& C)
	{
		GSp.LastSelectionTime = MCSP_NowMs(); // SG:127
		if (GSp.bMenu) // SG:128 isMenuActive() (:109-111 menu != null)
		{
			const int32 Sel = GSp.Menu.SelectedSlot; // SG:129 menu.getSelectedSlot() (SM:101-103)
			if (Sel != -1) MCSP_SelectSlot(C, Sel); // SG:130-132
		}
		else { GSp.Menu = MCSP_OpenMenu(); GSp.bMenu = true; } // SG:133-135
	}

	// PFE:33-35 skin overload -> the full version with hat = TRUE (:34): head u=8 v=8 (:49), hat u=40 v=8 (:50-52, :60),
	// 8x8 source scaled to size on a 64x64 texture (:12-21). Project face textures "head:<uuid>"/"hat:<uuid>"
	// as in MCTabList.cpp:336-338.
	void MCSP_ExtractFace(FMCGuiList& L, const FGuid& Id, double X, double Y, int32 Size, int32 Color)
	{
		const FString Head = FString::Printf(TEXT("head:%s"), *Id.ToString()), Hat = FString::Printf(TEXT("hat:%s"), *Id.ToString());
		L.Texture(Head, X, Y, 8, 8, Size, Size, 64, 64, Color); // PFE:49 SKIN_HEAD_U/V (:12-13), texture 64x64 (:20-21)
		L.Texture(Hat, X, Y, 40, 8, Size, Size, 64, 64, Color); // PFE:60 HAT_U=40, HAT_V=8 (:16-17)
	}

	void MCSP_ExtractIcon(FMCGuiList& L, const FMCSpItem& I, double X, double Y, float Brightness, float Alpha)
	{
		// SG:79-83 pose().translate(x, y) then item.extractIcon(graphics, brightness, alpha): icon coords are relative.
		const int32 Grey = MCSP_ColorFromFloat(Alpha, Brightness, Brightness, Brightness); // SM:129, :157-161; TPP:61; TTT:116
		switch (I.Kind)
		{
		case MCSP_Close: L.Sprite(TEXT("spectator/close"), X, Y, 16, 16, Grey); break; // SM:126-129 CLOSE_SPRITE (:16)
		case MCSP_ScrollLeft: L.Sprite(TEXT("spectator/scroll_left"), X, Y, 16, 16, Grey); break; // SM:17, :158-159 direction < 0
		case MCSP_ScrollRightOn: case MCSP_ScrollRightOff: L.Sprite(TEXT("spectator/scroll_right"), X, Y, 16, 16, Grey); break; // SM:17, :160-162 direction >= 0
		case MCSP_CategoryPlayer: L.Sprite(TEXT("spectator/teleport_to_player"), X, Y, 16, 16, Grey); break; // TPP:21, :59-62
		case MCSP_CategoryTeam: L.Sprite(TEXT("spectator/teleport_to_team"), X, Y, 16, 16, Grey); break; // TTT:26, :60-63
		case MCSP_Player: MCSP_ExtractFace(L, I.Id, X + 2, Y + 2, 12, MCSP_White(Alpha)); break; // PMI:33-36 extractRenderState(graphics, skin, 2, 2, 12, ARGB.white(alpha))
		case MCSP_Team:
			if (const FMCPlayerTeam* Team = GMCHud.Score.Teams.Find(I.TeamName)) if (Team->ColorId >= 0) // TTT:111-112 team colour present
				L.Fill(X + 1, Y + 1, X + 15, Y + 15, MCSP_ScaleRgb(MC_TeamColorRgb[Team->ColorId & 15], Brightness)); // TTT:113 fill(1,1,15,15, ARGB.scaleRGB(rgb, brightness))
			MCSP_ExtractFace(L, I.Id, X + 2, Y + 2, 12, Grey); // TTT:114-116 the face with colorFromFloat(alpha, brightness, brightness, brightness)
			break;
		}
	}

	// SG:51-63 extractHotbar: the page slides up from the bottom as alpha fades, items and key messages over it.
	void MCSP_ExtractHotbar(FMCGuiList& L, int32 W, int32 H)
	{
		if (!GSp.bMenu) return; // SG:52 menu != null
		const float Alpha = MCSP_GetHotbarAlpha(); // SG:53
		if (Alpha <= 0.0F) { MCSP_MenuExit(); return; } // SG:54-55 alpha <= 0.0F -> menu.exit() (SM:97-99)
		const int32 ScreenCenter = W / 2; // SG:57 graphics.guiWidth() / 2
		const int32 Y = FMath::FloorToInt(H - 22.0F * Alpha); // SG:58 Mth.floor(guiHeight - 22.0F * alpha)
		const int32 Color = MCSP_White(Alpha); // extractPage SG:66 ARGB.white(alpha)
		L.Sprite(TEXT("hud/hotbar"), ScreenCenter - 91, Y, 182, 22, Color); // SG:67 HOTBAR_SPRITE (:19): blit (C-91, y, 182, 22)
		if (GSp.Menu.SelectedSlot >= 0) L.Sprite(TEXT("hud/hotbar_selection"), ScreenCenter - 91 - 1 + GSp.Menu.SelectedSlot * 20, Y - 1, 24, 23, Color); // SG:68-70 (C-92+sel*20, y-1, 24, 23)
		for (int32 Slot = 0; Slot < 9; ++Slot) // SG:72-74: every slot of the current page (SM:111-113 getCurrentPage -> SP)
		{
			const FMCSpItem Item = GSp.Menu.GetItem(Slot); // SP:18-20 getItem, bounds-checked
			if (Item.bEmpty) continue; // SG:78 item != EMPTY_SLOT
			const int32 X = W / 2 - 90 + Slot * 20 + 2; // SG:73 guiWidth()/2 - 90 + slot*20 + 2
			const double YI = Y + 3.0; // SG:73 y + 3
			const float Brightness = MCSP_IsEnabled(Item) ? 1.0F : 0.25F; // SG:81 isEnabled ? 1.0F : 0.25F
			MCSP_ExtractIcon(L, Item, X, YI, Brightness, Alpha); // SG:79-83 translate(x, y) + item.extractIcon(graphics, brightness, alpha)
			if (Alpha > 0.0F && MCSP_IsEnabled(Item)) // SG:84
			{
				const FString Key = MCSP_OptionKeyMessage(*FString::Printf(TEXT("key.hotbar.%d"), Slot + 1)); // SG:85 options.keyHotbarSlots[slot].getTranslatedKeyMessage(); key.hotbar.1..9 (Options.java:689-697, MCOptions.cpp:300)
				const FMCRichText KeyText = MCPlainText(Key);
				L.String(KeyText, X + 19 - 2 - L.WidthOf(KeyText), FMath::FloorToInt(YI) + 6 + 3, Color); // SG:86 text at (x+19-2-width, (int)y+6+3) in ARGB.white(alpha)
			}
		}
	}

	// SG:91-101 extractAction: the selected item's name, or the category prompt when nothing is selected,
	// over its backdrop near the bottom.
	void MCSP_ExtractAction(FMCGuiList& L, int32 W, int32 H)
	{
		const float Alpha = MCSP_GetHotbarAlpha(); // SG:92
		if (Alpha <= 0.0F || !GSp.bMenu) return; // SG:93 alpha > 0.0F && menu != null
		const FMCSpItem Item = GSp.Menu.GetItem(GSp.Menu.SelectedSlot); // SG:94 getSelectedItem (SM:78-80); SelectedSlot -1 -> EMPTY_SLOT on page 0
		const FMCRichText Action = Item.bEmpty ? GSp.Menu.Prompt : MCSP_GetName(Item); // SG:95 getSelectedCategory().getPrompt() (SM:82-84) : item.getName()
		const int32 StrWidth = L.WidthOf(Action); // SG:96 font.width(action)
		const int32 X = (W - StrWidth) / 2; // SG:97 (guiWidth - strWidth) / 2
		const int32 Y = H - 35; // SG:98 guiHeight - 35
		MCSP_BackdropText(L, Action, X, Y, StrWidth, MCSP_White(Alpha)); // SG:99 textWithBackdrop(..., ARGB.white(alpha)); GE:329-337
	}
}

// The controller's key handlers call these when no screen is open and the player is a spectator.
void MCSpectatorGui_Slot(UMCConnection& C, int32 Slot) { MCSP_OnHotbarSelected(C, Slot); } // MC:2031-2043
void MCSpectatorGui_Action(UMCConnection& C) { MCSP_OnHotbarActionKeyPressed(C); }          // MC:2101-2105 key.spectatorHotbar
bool MCSpectatorGui_Wheel(UMCConnection& C, int32 Wheel) // MH:182-185: false = no menu, the wheel changes the flying speed
{
	if (!GSp.bMenu) return false;
	MCSP_OnMouseScrolled(C, -Wheel);
	return true;
}

void MCSpectatorGui_Draw(FMCGuiList& L, int32 W, int32 H, UMCConnection& C)
{
	MCSP_ExtractHotbar(L, W, H); // SG:46-49 extractRenderState = extractHotbar (:51-63) + extractAction (:91-101)
	MCSP_ExtractAction(L, W, H);
}