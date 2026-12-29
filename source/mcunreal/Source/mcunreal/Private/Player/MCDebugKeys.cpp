// Q239: F3 debug key combo support — chat feedback (KeyboardHandler.java:149-170), the F3+C debug
// crash countdown tick (:654-687), the F4 game mode switcher (GameModeSwitcherScreen.java) and the
// F3+I copy-recreate command (:373-457).
#include "Player/MCDebugKeys.h"
#include "Engine/Engine.h" // GEngine->GameViewport->GetMousePosition (MCHudWidget.cpp:67-69 pattern)
#include "Engine/GameViewportClient.h"
#include "MCUnreal.h" // LogMCUnreal
#include "Entity/MCEntityPick.h"
#include "Entity/MCBabyDims.h" // MCEntity_IsPickable, MCEntity_PickRadius, MCEntity_WorldBox, MCEntity_Box
#include "Entity/MCEntityStore.h" // FMCEntityRecord
#include "Gui/MCChat.h" // GMCChatStore chat feedback, GMCBootState/EMCBootState (MCChat.h:21-33)
#include "Gui/MCGuiDraw.h" // MCGui_Load/Scale/List/Paint
#include "Gui/MCGuiOps.h" // FMCGuiList ops
#include "Gui/MCHud.h" // GMCHud.Chat
#include "Gui/MCTooltip.h" // MCLang (MCTooltip.h:28)
#include "HAL/PlatformApplicationMisc.h" // FPlatformApplicationMisc::ClipboardCopy (setClipboard :648-652)
#include "Net/MCBuffer.h" // FNbtTag, FMCWriter
#include "Net/MCConnection.h" // UMCConnection::SendPlayPacket/IsInPlay/IsGameMaster
#include "Player/MCBlockInteractor.h" // MCRaycastBlocks, FMCBlockHit
#include "Player/MCOptions.h" // GMCOptions key bindings (debug.crash.message key names)
#include "Player/MCPhysics.h" // GMCPlayer (EyeHeight, AttrBlockRange, AttrEntityRange)
#include "Player/MCUnrealPlayerController.h" // McX/McY/McZ/McYaw/McPitch
#include "World/MCBlockRegistry.h" // GMCBlockRegistry, FMCBlockState
#include "World/MCItemModels.h" // MCItemModels::IdOf (switcher icons)
#include "World/MCSpecialBlocks.h" // MCSpecial::Data (F3+I block entity tag)

FMCMGameModeSwitcher GMCGameModeSwitcher;
double GMCDebugCrashKeyTime = -1.0, GMCDebugCrashKeyReportedTime = -1.0; // KeyboardHandler.java:473-474 (-1 = idle)
int32 GMCDebugCrashKeyReportedCount = 0; // :475
bool GMCDebugUsedAsModifier = false; // :472, :515, :547-548, :573-575
bool GMCChunkBordersOn = false; // :216 toggleStatus(CHUNK_BORDERS), drives MCChunkBorders_Draw (Render/MCChunkBorders.cpp)

double MCDNowMs() { return FPlatformTime::Seconds() * 1000.0; } // Util.getMillis (:473)

// decorateDebugComponent :153-158: YELLOW (:164-166) / RED (:160-162) + BOLD prefix "debug.prefix",
// SPACE, then the message. Same chat line shape as MCHitboxesKey (MCUnrealPlayerController.cpp:1902-1904).
static void MCDDebugChat(const FString& Message, int32 Color)
{
	FMCRichText T = MCPlainText(MCLang(TEXT("debug.prefix")));
	if (T.Num() > 0) { T[0].Color = Color; T[0].bHasColor = true; T[0].bBold = true; }
	T.Append(MCPlainText(TEXT(" ") + Message)); // only the prefix is coloured and bold
	GMCHud.Chat.Add(T, FMCChat::System);
}
void MCDDebugFeedback(const FString& Message) { MCDDebugChat(Message, 0xFFFF55); } // YELLOW
void MCDDebugFeedbackTranslated(const TCHAR* Key) { MCDDebugFeedback(MCLang(Key)); } // :168-170 Component.translatable(pattern)
void MCDDebugWarning(const FString& Message) { MCDDebugChat(Message, 0xFF5555); } // RED

// KeyboardHandler.tick :654-687, called once per 20Hz game tick from TickMcGame.
void MCDTickDebugCrash()
{
	if (GMCDebugCrashKeyTime <= 0.0) return; // :655
	const double Now = MCDNowMs(); // :656
	const double Remaining = 10000.0 - (Now - GMCDebugCrashKeyTime); // :657
	const double Reported = Now - GMCDebugCrashKeyReportedTime; // :658
	if (Remaining < 0.0) // :659
	{
		// :660-662 Blaze3D.youJustLostTheGame() ctrl easter egg — no counterpart in P.
		// :664-668 CrashReport("Manually triggered debug crash") + ReportedException throw.
		UE_LOG(LogMCUnreal, Fatal, TEXT("Manually triggered debug crash"));
		GMCDebugCrashKeyTime = -1.0; // the Java throw unwinds the tick; stop re-arming the countdown
		return;
	}
	if (Reported >= 1000.0) // :671
	{
		if (GMCDebugCrashKeyReportedCount == 0) // :672
		{
			// :673-678 translatable "debug.crash.message" ("%s + %s is held down...") with the
			// modifier/crash key translated names — defaults F3 / C (MCOptions.cpp:297, :306).
			FString Msg = MCLang(TEXT("debug.crash.message"));
			FString ModName = TEXT("F3"), CrashName = TEXT("C");
			if (const FMCKeyMapping* Mod = GMCOptions.FindKey(TEXT("key.debug.modifier"))) ModName = MCLang(*Mod->Key);
			if (const FMCKeyMapping* Cr = GMCOptions.FindKey(TEXT("key.debug.crash"))) CrashName = MCLang(*Cr->Key);
			const int32 S1 = Msg.Find(TEXT("%s"));
			if (S1 >= 0) Msg = Msg.Left(S1) + ModName + Msg.Mid(S1 + 2);
			const int32 S2 = Msg.Find(TEXT("%s"));
			if (S2 >= 0) Msg = Msg.Left(S2) + CrashName + Msg.Mid(S2 + 2);
			MCDDebugFeedback(Msg);
		}
		else
		{
			// :680 debug.crash.warning ("Crashing in %s...") with Mth.ceil((float)remainingTime / 1000.0F).
			FString Msg = MCLang(TEXT("debug.crash.warning"));
			Msg.ReplaceInline(TEXT("%s"), *FString::FromInt(FMath::CeilToInt((float)Remaining / 1000.0f))); // Mth.ceil((float)remainingTime / 1000.0F)
			MCDDebugWarning(Msg);
		}
		GMCDebugCrashKeyReportedTime = Now; // :683
		++GMCDebugCrashKeyReportedCount;    // :684
	}
}

// FMCMGameModeSwitcher::Switch — switchToHoveredGameMode :117-124.
void FMCMGameModeSwitcher::Switch(UMCConnection* Conn, int32 CurrentMode) const
{
	if (!Conn || !Conn->IsInPlay()) return; // canSwitchGameMode :118 (level/player non-null = in play)
	const int32 ToMode = MCDSwitcherIconModes[Hovered]; // :121 toGameMode.mode
	if (ToMode == CurrentMode) return; // :119-120 toGameMode != currentGameMode
	if (!Conn->IsGameMaster()) return; // :120 PERMISSION_CHECK (GameModeCommand.java:19, PermLevel >= 2)
	FMCWriter W;
	W.WriteVarInt(ToMode); // ServerboundChangeGameModePacket payload = VarInt GameType id (:121; GameType.java:25)
	Conn->SendPlayPacket(0x05, W.Data); // serverbound id 0x05 (GameProtocols.java:63-68)
}

// ---- F3+I SNBT + block state serialization ----

// SNBT of a tag (:450 NbtUtils.toPrettyComponent — compact single-line form; /summon parses both).
static void MCDSnbt(const FNbtTag& T, FString& Out)
{
	switch (T.Type)
	{
	case ENbtType::Byte: Out += FString::Printf(TEXT("%db"), T.B); break;
	case ENbtType::Short: Out += FString::Printf(TEXT("%ds"), T.S); break;
	case ENbtType::Int: Out += FString::Printf(TEXT("%d"), T.I); break;
	case ENbtType::Long: Out += FString::Printf(TEXT("%lldL"), T.L); break;
	case ENbtType::Float: Out += FString::Printf(TEXT("%gf"), (double)T.F); break;
	case ENbtType::Double: Out += FString::Printf(TEXT("%g"), T.D); break; // %lg: UE's checked format string rejects 'l'+'g'; MSVC printf ignores 'l' for double, so %g is identical
	case ENbtType::String:
	{
		FString Esc = T.Str;
		Esc.ReplaceInline(TEXT("\\"), TEXT("\\\\"));
		Esc.ReplaceInline(TEXT("\""), TEXT("\\\""));
		Out += FString::Printf(TEXT("\"%s\""), *Esc);
		break;
	}
	case ENbtType::ByteArray:
		Out += TEXT("[B;");
		for (int32 I = 0; I < T.ByteArray.Num(); ++I) { if (I) Out += TEXT(","); Out += FString::Printf(TEXT("%db"), T.ByteArray[I]); }
		Out += TEXT("]");
		break;
	case ENbtType::IntArray:
		Out += TEXT("[I;");
		for (int32 I = 0; I < T.IntArray.Num(); ++I) { if (I) Out += TEXT(","); Out += FString::Printf(TEXT("%d"), T.IntArray[I]); }
		Out += TEXT("]");
		break;
	case ENbtType::LongArray:
		Out += TEXT("[L;");
		for (int32 I = 0; I < T.LongArray.Num(); ++I) { if (I) Out += TEXT(","); Out += FString::Printf(TEXT("%lldL"), T.LongArray[I]); }
		Out += TEXT("]");
		break;
	case ENbtType::List:
		Out += TEXT("[");
		for (int32 I = 0; I < T.List.Num(); ++I) { if (I) Out += TEXT(","); if (T.List[I]) MCDSnbt(*T.List[I], Out); }
		Out += TEXT("]");
		break;
	case ENbtType::Compound:
		Out += TEXT("{");
		{
			bool bFirst = true;
			for (const TPair<FString, TUniquePtr<FNbtTag>>& KV : T.Compound)
			{
				if (!bFirst) Out += TEXT(",");
				bFirst = false;
				Out += KV.Key;
				Out += TEXT(":");
				if (KV.Value) MCDSnbt(*KV.Value, Out);
			}
		}
		Out += TEXT("}");
		break;
	default: Out += TEXT("0"); break; // End
	}
}

// BlockStateParser.serialize: "minecraft:name" + "[prop=value,...]" when the state has properties.
static FString MCDSerializeBlockState(const FMCBlockState& St)
{
	FString S = FString::Printf(TEXT("minecraft:%s"), *St.Name);
	if (!St.Props.IsEmpty())
	{
		S += TEXT("[");
		TArray<FString> Keys;
		St.Props.GetKeys(Keys); // Java orders properties by registry id; sorted keys are the deterministic stand-in
		Keys.Sort([](const FString& A, const FString& B) { return A < B; });
		bool bFirst = true;
		for (const FString& K : Keys)
		{
			if (!bFirst) S += TEXT(",");
			bFirst = false;
			S += K;
			S += TEXT("=");
			S += *St.Props.FindChecked(K);
		}
		S += TEXT("]");
	}
	return S;
}

// copyCreateBlockCommand :435-443: serialized state + the tag SNBT appended, "/setblock x y z desc".
static void MCDCopyCreateBlockCommand(const FMCBlockState& St, int32 X, int32 Y, int32 Z, const FNbtTag* Tag)
{
	FString Desc = MCDSerializeBlockState(St); // :436
	if (Tag) MCDSnbt(*Tag, Desc);              // :437-439 description.append(entityTag) — CompoundTag SNBT "{...}"
	FPlatformApplicationMisc::ClipboardCopy(*FString::Printf(TEXT("/setblock %d %d %d %s"), X, Y, Z, *Desc)); // :441-442
}

// copyCreateEntityCommand :445-457: "/summon id x y z" + the tag SNBT (UUID/Pos removed :448-449).
static void MCDCopyCreateEntityCommand(const FString& Id, double X, double Y, double Z, const FNbtTag* Tag)
{
	if (Tag)
	{
		FNbtTag Copy = *Tag; // :448-449 entityTag.remove("UUID"/"Pos") — Java mutates the tag in place
		Copy.Compound.Remove(TEXT("UUID"));
		Copy.Compound.Remove(TEXT("Pos"));
		FString Snbt;
		MCDSnbt(Copy, Snbt); // :450
		FPlatformApplicationMisc::ClipboardCopy(*FString::Printf(TEXT("/summon %s %.2f %.2f %.2f %s"), *Id, X, Y, Z, *Snbt)); // :451
	}
	else FPlatformApplicationMisc::ClipboardCopy(*FString::Printf(TEXT("/summon %s %.2f %.2f %.2f"), *Id, X, Y, Z)); // :453
}

// ---- F3+I crosshair pick (LocalPlayer.pick duplication) ----

struct FMCDPick { int32 Eid = -1; FString Type; FVector Loc = FVector::ZeroVector, EntityPos = FVector::ZeroVector; FMCBlockHit Block; };

// Duplicated from MCActions.cpp:107-135 (anonymous namespace there — not linkable): nearest of the
// block (block range) and an entity box (entity range), the F3+I crosshair target.
static FMCDPick MCDCrosshairPick(const UMCConnection& C, const FVector& Eye, const FVector& Dir)
{
	FMCDPick R;
	const double BlockRange = GMCPlayer.AttrBlockRange, EntityRange = GMCPlayer.AttrEntityRange;
	double Max = FMath::Max(BlockRange, EntityRange); const bool bBlock = MCRaycastBlocks(C, Eye, Dir, (float)Max, R.Block);
	if (bBlock) { Max = FVector::Dist(Eye, FVector(R.Block.PosX + R.Block.CursorX, R.Block.PosY + R.Block.CursorY, R.Block.PosZ + R.Block.CursorZ)); if (Max >= BlockRange) R.Block = FMCBlockHit(); }
	MCEntityPick::FHit H; if (!MCEntityPick::Look(C.EntityStore, Eye, Dir, Max, H)) return R;
	if (H.DistSqr >= EntityRange * EntityRange) { R.Block = FMCBlockHit(); return R; }
	const FMCEntityRecord* E = C.EntityStore.Find(H.Owner); R.Eid = H.Eid; R.Type = E ? E->TypeName : FString(); R.EntityPos = H.Pos; R.Loc = H.Loc;
	return R;
}

// copyRecreateCommand :373-433. addNbt = COMMANDS_GAMEMASTER permission, pullFromServer = !shift (:230).
// The pullFromServer branches (:382-386, :402-406) ask the server via DebugQueryHandler; the callback
// (filled when the 0x7F answer arrives) copies the command and shows the "debug.inspect.server.*" message.
void MCCopyRecreateCommand(UMCConnection& Conn, bool bAddNbt, bool bPullFromServer, const AMCUnrealPlayerController* PC)
{
	// Crosshair target
	// MCPickBlockOrEntity (MCActions.cpp:146-148).
	const FVector Eye(PC->McX, PC->McY + (double)GMCPlayer.EyeHeight(), PC->McZ);
	const double PR = FMath::DegreesToRadians((double)PC->McPitch), YR = FMath::DegreesToRadians((double)PC->McYaw);
	const FVector Dir(-FMath::Sin(YR) * FMath::Cos(PR), -FMath::Sin(PR), FMath::Cos(YR) * FMath::Cos(PR));
	const FMCDPick Hit = MCDCrosshairPick(Conn, Eye, Dir);
	if (Hit.Eid >= 0) // ENTITY (:398-430)
	{
		const FMCEntityRecord* E = Conn.EntityStore.Entities.Find(Hit.Eid);
		if (!E) return;
		const int32 Eid = Hit.Eid;
		const FString Id = E->TypeName; // id = ENTITY_TYPE registry key (:400) — E.TypeName is already "minecraft:x"
		if (bAddNbt && bPullFromServer) // :402-406 queryEntityTag(entity.getId()
		{
			const FVector QPos = E->Pos; // entity.position() (:404) is read when the answer arrives; this is the fallback if the entity is gone
			Conn.QueryEntityTag(Eid, [&Conn, Id, QPos, Eid](const FNbtTag* Tag)
			{
				double PX = QPos.X, PY = QPos.Y, PZ = QPos.Z;
				if (const FMCEntityRecord* QE = Conn.EntityStore.Entities.Find(Eid)) { PX = QE->Pos.X; PY = QE->Pos.Y; PZ = QE->Pos.Z; } // :404 entity.position() at answer time
				MCDCopyCreateEntityCommand(Id, PX, PY, PZ, Tag); // :404 copyCreateEntityCommand(id, entity.position(), tagx)
				MCDDebugFeedbackTranslated(TEXT("debug.inspect.server.entity")); // :405 debugFeedbackTranslated
			});
			return; // :402-406: no client copy, no client message
		}
		FNbtTag Tag;
		const FNbtTag* TagPtr = nullptr;
		if (bAddNbt)
		{
			// entity.saveWithoutId (:412): FMCEntityRecord carries no full NBT — minimal tag with the
			// synced fields. UUID/Pos are removed by copyCreateEntityCommand (:448-449) anyway; the
			// minimal tag has neither. Rotation = [yaw, pitch] floats, Health for living entities.
			Tag.Type = ENbtType::Compound;
			TUniquePtr<FNbtTag> Rot = MakeUnique<FNbtTag>();
			Rot->Type = ENbtType::List;
			Rot->ListElementType.Add(ENbtType::Float);
			TUniquePtr<FNbtTag> YawT = MakeUnique<FNbtTag>(); YawT->Type = ENbtType::Float; YawT->F = E->Yaw;
			TUniquePtr<FNbtTag> PitchT = MakeUnique<FNbtTag>(); PitchT->Type = ENbtType::Float; PitchT->F = E->Pitch;
			Rot->List.Add(MoveTemp(YawT));
			Rot->List.Add(MoveTemp(PitchT));
			Tag.Compound.Add(TEXT("Rotation"), MoveTemp(Rot));
			if (E->IsLiving())
			{
				TUniquePtr<FNbtTag> H = MakeUnique<FNbtTag>(); H->Type = ENbtType::Float; H->F = E->Health();
				Tag.Compound.Add(TEXT("Health"), MoveTemp(H));
			}
			TagPtr = &Tag;
		}
		// :413/:428 copyCreateEntityCommand(id, entity.position(), tag) — E.Pos is the server-synced position.
		MCDCopyCreateEntityCommand(Id, E->Pos.X, E->Pos.Y, E->Pos.Z, TagPtr);
		MCDDebugFeedbackTranslated(TEXT("debug.inspect.client.entity")); // :425 addNbt client / :429 no nbt
	}
	else if (Hit.Block.bHit) // BLOCK (:377-397)
	{
		const int32 BX = Hit.Block.PosX, BY = Hit.Block.PosY, BZ = Hit.Block.PosZ;
		const uint32 StateId = Conn.GetBlockStateAt(BX, BY, BZ); // level.getBlockState (:380) — the client state, captured at query time
		if (bAddNbt && bPullFromServer) // :382-386 queryBlockEntityTag(blockPos
		{
			Conn.QueryBlockEntityTag(BX, BY, BZ, [&Conn, BX, BY, BZ, StateId](const FNbtTag* Tag)
			{
				const FMCBlockState* St = GMCBlockRegistry.GetState(StateId);
				if (!St) return; // the state is gone when the answer arrives
				MCDCopyCreateBlockCommand(*St, BX, BY, BZ, Tag); // :384 copyCreateBlockCommand(state, blockPos, tagx)
				MCDDebugFeedbackTranslated(TEXT("debug.inspect.server.block")); // :385 debugFeedbackTranslated
			});
			return; // :382-386: no client copy, no client message
		}
		const FMCBlockState* St = GMCBlockRegistry.GetState(StateId);
		if (!St) return;
		// :388-389 blockEntity.saveWithoutMetadata — MCSpecial::Data holds the client BE tag when one
		// exists, null otherwise; :394 no nbt -> null.
		const FNbtTag* Tag = bAddNbt ? MCSpecial::Data(FIntVector(BX, BY, BZ)) : nullptr;
		MCDCopyCreateBlockCommand(*St, BX, BY, BZ, Tag); // :435-443
		MCDDebugFeedbackTranslated(TEXT("debug.inspect.client.block")); // :391 addNbt client / :395 no nbt
	}
	// MISS (:375): nothing copied, no message.
}

// ---- F4 switcher widget ----

// GameModeSwitcherScreen paint: extractBackground :107-111, extractRenderState :74-92, slot render
// :217-224. Same gates/paint pattern as UMCHudWidget::NativePaint (MCHudWidget.cpp:62-73).
int32 UMCMGameModeSwitcherWidget::NativePaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry,
	const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements, int32 LayerId,
	const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const
{
	UMCConnection* C = Connection.Get();
	if (!C || !C->IsInPlay() || GMCBootState != EMCBootState::Playing || !MCGui_Load()) return LayerId;
	if (!GMCGameModeSwitcher.bOpen) return LayerId; // the widget stays in the viewport; only the open screen paints
	const FMCGuiScale S = MCGui_Scale(FVector2D(MCGui_WindowSize(OutDrawElements)), FVector2D(MCGui_WindowSize(OutDrawElements))); // MCHudWidget.cpp:67
	FVector2D Mouse = FVector2D::ZeroVector;
	const bool bHasMouse = GEngine && GEngine->GameViewport && GEngine->GameViewport->GetMousePosition(Mouse);
	if (bHasMouse) Mouse /= S.PerPx;
	const int32 GW = S.GuiW, GH = S.GuiH;
	FMCGuiList L = MCGui_List();
	// extractBackground :107-111: blit at (w/2 - 62, h/2 - 31 - 27) = (w/2 - 62, h/2 - 58), 125x75
	// from (0,0) of the 128x128 sheet (:30-32).
	L.Texture(TEXT("textures/gui/container/gamemode_switcher.png"), GW / 2.0 - 62, GH / 2.0 - 58, 0, 0, 125, 75, 128, 128);
	// :75 centeredText(currentlyHovered.name, w/2, h/2 - 31 - 20, -1); icons :165-168 name keys.
	static const TCHAR* NameKeys[4] = { TEXT("gameMode.creative"), TEXT("gameMode.survival"), TEXT("gameMode.adventure"), TEXT("gameMode.spectator") };
	L.Centered(MCPlainText(MCLang(NameKeys[GMCGameModeSwitcher.Hovered])), GW / 2.0, GH / 2.0 - 51, -1);
	// :76 + getSelectNextHint :94-98: "debug.gamemodes.select_next" ("%s Next") with the switchGameMode
	// key name in AQUA (:96). MCLang keeps the %s placeholder — split it into two runs.
	const FString Hint = MCLang(TEXT("debug.gamemodes.select_next"));
	FMCRichText HintRuns;
	const int32 Sp = Hint.Find(TEXT("%s"));
	FString KeyName = TEXT("F4"); // fallback: key.keyboard.f4 default (MCOptions.cpp:311)
	if (const FMCKeyMapping* Map = GMCOptions.FindKey(TEXT("key.debug.switchGameMode")))
		if (Map->Key != TEXT("key.keyboard.unknown")) KeyName = MCLang(*Map->Key);
	if (Sp >= 0)
	{
		FMCTextRun Aqua; Aqua.Text = KeyName; Aqua.bHasColor = true; Aqua.Color = 0x55FFFF; // ChatFormatting.AQUA
		HintRuns.Add(Aqua);
		FMCTextRun Rest; Rest.Text = Hint.Mid(Sp + 2);
		HintRuns.Add(Rest);
	}
	else HintRuns = MCPlainText(Hint);
	L.Centered(HintRuns, GW / 2.0, GH / 2.0 + 5, -1); // :76 (h/2 + HELP_TIPS_OFFSET_Y 5, :36)
	// init :67-70: slots at (w/2 - ALL_SLOTS_WIDTH/2 + i*31, h/2 - 31), 26x26 (ALL_SLOTS_WIDTH = 4*31 - 5 = 119, :37).
	const int32 SX = GW / 2 - 119 / 2, SY = GH / 2 - 31;
	// :77-81: capture the first mouse pos on the first paint.
	if (bHasMouse && !GMCGameModeSwitcher.bSetFirstMousePos)
	{
		GMCGameModeSwitcher.FirstMouseX = (int32)Mouse.X;
		GMCGameModeSwitcher.FirstMouseY = (int32)Mouse.Y;
		GMCGameModeSwitcher.bSetFirstMousePos = true;
	}
	const bool bMouseMoved = bHasMouse && (GMCGameModeSwitcher.FirstMouseX != (int32)Mouse.X || GMCGameModeSwitcher.FirstMouseY != (int32)Mouse.Y);
	for (int32 I = 0; I < 4; ++I)
	{
		const int32 X = SX + I * 31, Y = SY; // SLOT_AREA_PADDED 31 (:35)
		L.Sprite(TEXT("gamemode_switcher/slot"), X, Y, 26, 26); // extractSlot :239-241
		if (GMCGameModeSwitcher.Hovered == I) L.Sprite(TEXT("gamemode_switcher/selection"), X, Y, 26, 26); // :87 setSelected + extractSelection :243-245
		// icons :165-168: Blocks.GRASS_BLOCK, Items.IRON_SWORD, Items.BURIED_TREASURE_MAP ("map"), Items.ENDER_EYE.
		const int32 ItemId = MCItemModels::IdOf(I == 0 ? TEXT("grass_block") : I == 1 ? TEXT("iron_sword") : I == 2 ? TEXT("map") : TEXT("ender_eye"));
		if (ItemId >= 0) L.Item(ItemId, X + 5, Y + 5); // extractIcon :183-185 at getX()+5, getY()+5 (:223, ICON_TOP_LEFT :172)
		// :88-90: hover update when the mouse moved since the capture and is within the slot; last match wins.
		if (bMouseMoved && Mouse.X >= X && Mouse.X < X + 26 && Mouse.Y >= Y && Mouse.Y < Y + 26) GMCGameModeSwitcher.Hovered = I;
	}
	return MCGui_Paint(L, S, OutDrawElements, LayerId);
}
