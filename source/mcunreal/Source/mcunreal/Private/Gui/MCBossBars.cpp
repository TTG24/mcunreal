// MCBossBars.cpp — Q08: boss bars. Citations are BossHealthOverlay.java (BH), LerpingBossEvent.java (LB),
// ClientboundBossEventPacket.java (CB), BossEvent.java (BE) under mc264src.
#include "Gui/MCBossBars.h"

// BossHealthOverlay.java:23-31 BAR_BACKGROUND_SPRITES, indexed by BossBarColor ordinal (BE:90-97).
static const TCHAR* MCBarBg[] = {
	TEXT("boss_bar/pink_background"), TEXT("boss_bar/blue_background"), TEXT("boss_bar/red_background"),
	TEXT("boss_bar/green_background"), TEXT("boss_bar/yellow_background"), TEXT("boss_bar/purple_background"),
	TEXT("boss_bar/white_background")
};
// BossHealthOverlay.java:32-40 BAR_PROGRESS_SPRITES.
static const TCHAR* MCBarProgress[] = {
	TEXT("boss_bar/pink_progress"), TEXT("boss_bar/blue_progress"), TEXT("boss_bar/red_progress"),
	TEXT("boss_bar/green_progress"), TEXT("boss_bar/yellow_progress"), TEXT("boss_bar/purple_progress"),
	TEXT("boss_bar/white_progress")
};
// BossHealthOverlay.java:41-46 OVERLAY_BACKGROUND_SPRITES, indexed by BossBarOverlay ordinal - 1 (BE:122-127).
static const TCHAR* MCBarOvlBg[] = {
	TEXT("boss_bar/notched_6_background"), TEXT("boss_bar/notched_10_background"),
	TEXT("boss_bar/notched_12_background"), TEXT("boss_bar/notched_20_background")
};
// BossHealthOverlay.java:47-52 OVERLAY_PROGRESS_SPRITES.
static const TCHAR* MCBarOvlProgress[] = {
	TEXT("boss_bar/notched_6_progress"), TEXT("boss_bar/notched_10_progress"),
	TEXT("boss_bar/notched_12_progress"), TEXT("boss_bar/notched_20_progress")
};

// BossHealthOverlay.extractBar (:96-109): blitSprite(TEXTURED, sprites[color.ordinal()], 182, 5, 0, 0, x, y, width, 5),
// plus the notched overlay sprite when overlay != PROGRESS (:106-107), sprite at overlaySprites[overlay.ordinal() - 1].
static void MCDrawBar(FMCGuiList& L, int32 X, int32 Y, const FMCBossEvent& E, int32 Width, bool bProgress)
{
	const int32 Color = FMath::Clamp(E.Color, 0, 6);    // 7 BossBarColor values (BE:90-97)
	const int32 Overlay = FMath::Clamp(E.Overlay, 0, 4); // 5 BossBarOverlay values (BE:122-127)
	L.SpriteRegion(FString(bProgress ? MCBarProgress[Color] : MCBarBg[Color]), 182, 5, 0, 0, X, Y, Width, 5); // :105
	if (Overlay != 0) // :106 event.getOverlay() != BossBarOverlay.PROGRESS
	{
		L.SpriteRegion(FString(bProgress ? MCBarOvlProgress[Overlay - 1] : MCBarOvlBg[Overlay - 1]), 182, 5, 0, 0, X, Y, Width, 5); // :107
	}
}

// ClientboundBossEventPacket ctor (:43-47): UUID then OperationType enum (readEnum = VarInt ordinal, ordinals per :199-205).
void FMCBossBars::Read(FMCReader& R, double NowMs, TFunctionRef<FMCRichText(const FNbtTag&)> Text)
{
	const FGuid Id = R.ReadUUID(); // :44 input.readUUID()
	const int32 Op = R.ReadVarInt(); // :45 readEnum(OperationType)
	switch (Op)
	{
	case 0: // ADD (:112-160): name NBT tag, float progress, color enum, overlay enum, unsigned byte flags
	{
		FNbtTag NameTag;
		if (!FMCNbt_ReadTag(R, NameTag, true)) return; // :132 ComponentSerialization.TRUSTED_STREAM_CODEC.decode = one NBT tag
		FMCBossEvent E;
		E.Id = Id;
		E.Name = Text(NameTag); // wire Component -> FMCRichText via the caller's converter
		E.TargetPercent = R.ReadFloat(); // :133 input.readFloat()
		E.BaseProgress = E.TargetPercent; // LB:27-28 constructor sets progress = targetPercent
		E.SetTime = NowMs; // LB:29 setTime = Util.getMillis()
		E.Color = FMath::Clamp(R.ReadVarInt(), 0, 6); // :134 readEnum(BossBarColor) = VarInt ordinal
		E.Overlay = FMath::Clamp(R.ReadVarInt(), 0, 4); // :135 readEnum(BossBarOverlay)
		const uint32 Flags = R.ReadUByte(); // :136 readUnsignedByte
		E.bDarkenScreen = (Flags & 1) != 0;  // :137 (flags & 1) > 0, FLAG_DARKEN=1 (:17)
		E.bPlayBossMusic = (Flags & 2) != 0; // :138 (flags & 2) > 0, FLAG_MUSIC=2 (:18)
		E.bCreateWorldFog = (Flags & 4) != 0;// :139 (flags & 4) > 0, FLAG_FOG=4 (:19)
		if (FMCBossEvent* Old = Find(Id)) *Old = E; // BH:124 events.put: replace in place, LinkedHashMap keeps insertion order
		else Events.Add(E); // BH:124
		return;
	}
	case 1: // REMOVE (:22-36): nothing follows the enum (:34-35 write is empty)
		for (int32 i = Events.Num() - 1; i >= 0; --i) if (Events[i].Id == Id) Events.RemoveAt(i); // BH:128 events.remove(id)
		return;
	case 2: // UPDATE_PROGRESS (:235-254)
	{
		const float Progress = R.ReadFloat(); // :237 input.readFloat(), decoded before dispatch
		if (FMCBossEvent* E = Find(Id)) E->SetProgress(Progress, NowMs); // BH:132 events.get(id).setProgress(progress)
		return;
	}
	case 3: // UPDATE_NAME (:214-233)
	{
		FNbtTag NameTag;
		if (!FMCNbt_ReadTag(R, NameTag, true)) return; // :216 TRUSTED_STREAM_CODEC.decode = one NBT tag
		if (FMCBossEvent* E = Find(Id)) E->Name = Text(NameTag); // BH:136 setName(name)
		return;
	}
	case 4: // UPDATE_STYLE (:290-319): both enums decoded before dispatch
	{
		const int32 Color = FMath::Clamp(R.ReadVarInt(), 0, 6);   // :300 readEnum(BossBarColor)
		const int32 Overlay = FMath::Clamp(R.ReadVarInt(), 0, 4); // :301 readEnum(BossBarOverlay)
		if (FMCBossEvent* E = Find(Id)) // BH:139-143 updateStyle
		{
			E->Color = Color;
			E->Overlay = Overlay;
		}
		return;
	}
	case 5: // UPDATE_PROPERTIES (:256-288)
	{
		const uint32 Flags = R.ReadUByte(); // :268 readUnsignedByte, decoded before dispatch
		if (FMCBossEvent* E = Find(Id)) // BH:145-150 updateProperties
		{
			E->bDarkenScreen = (Flags & 1) != 0;  // :269
			E->bPlayBossMusic = (Flags & 2) != 0; // :270
			E->bCreateWorldFog = (Flags & 4) != 0;// :271
		}
		return;
	}
	default:
		break; // ordinal beyond UPDATE_PROPERTIES: FriendlyByteBuf.readEnum throws in Java, nothing to apply here
	}
}

// BossHealthOverlay.extractRenderState (:60-86).
void FMCBossBars::Draw(FMCGuiList& L, int32 GuiW, int32 GuiH, double NowMs) const
{
	if (Events.IsEmpty()) return;
	int32 YOffset = 12; // :67 yOffset = 12
	for (const FMCBossEvent& E : Events) // :69 for (LerpingBossEvent
	{
		const int32 XLeft = GuiW / 2 - 91; // :70 screenWidth / 2 - 91, int division truncates
		const int32 Yo = YOffset; // :71
		MCDrawBar(L, XLeft, Yo, E, 182, false); // :89 extractBar(..., 182, BAR_BACKGROUND_SPRITES, OVERLAY_BACKGROUND_SPRITES)
		const float Progress = E.GetProgress(NowMs); // :90 event.getProgress() (lerped, LB:41-45)
		// Mth.lerpDiscrete(progress, 0, 182) (Mth.java:535-538): p0 + floor(alpha*(delta-1)) + (alpha > 0 ? 1 : 0), delta = 182
		const int32 Width = FMath::FloorToInt(Progress * 181.0f) + (Progress > 0.0f ? 1 : 0);
		if (Width > 0) MCDrawBar(L, XLeft, Yo, E, Width, true); // :91-93 progress bar when width > 0
		const int32 TextWidth = L.WidthOf(E.Name); // :74 font.width(msg)
		const int32 X = GuiW / 2 - TextWidth / 2; // :75 screenWidth / 2 - width / 2
		L.String(E.Name, X, Yo - 9, -1); // :76-77 y = yo - 9; graphics.text(font, msg, x, y, -1)
		YOffset += 10 + 9; // :78 yOffset += 10 + 9
		if (YOffset >= GuiH / 3) break; // :79 break when yOffset >= guiHeight / 3
	}
}

// BossHealthOverlay.shouldDarkenScreen (:171-181): true if any event darkens the screen.
bool FMCBossBars::DarkenScreen() const
{
	for (const FMCBossEvent& E : Events) if (E.bDarkenScreen) return true;
	return false;
}

// BossHealthOverlay.shouldCreateWorldFog (:183-193): true if any event creates world fog.
bool FMCBossBars::WorldFog() const
{
	for (const FMCBossEvent& E : Events) if (E.bCreateWorldFog) return true;
	return false;
}

// BossHealthOverlay.shouldPlayMusic (:159-169): true if any event plays boss music.
bool FMCBossBars::Music() const
{
	for (const FMCBossEvent& E : Events) if (E.bPlayBossMusic) return true;
	return false;
}