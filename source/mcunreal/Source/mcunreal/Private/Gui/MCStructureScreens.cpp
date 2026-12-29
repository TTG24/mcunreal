// MCStructureScreens.cpp — Q146: StructureBlockEditScreen + JigsawBlockEditScreen and their three serverbound packets.
#include "Gui/MCStructureScreens.h"
#include "Gui/MCTooltip.h"  // MCLang: en_us table for titles/labels/button texts
#include "Gui/MCGuiDraw.h"  // MCGui_Width: font.width for the edit-box Width lambdas
#include "Gui/MCTooltipBox.h"  // MCTooltip_Draw: the jigsaw priority-edit tooltips (JBES:118,123 setTooltip)

namespace {

// BlockPos.asLong (BlockPos.java:45-52,103-108), written by writeBlockPos (FBB:305-307 writeLong(pos.asLong())); same formula as FMCSignScreen::PackBlockPos (MCSignScreen.cpp:269-276).
int64 MCStructPackBlockPos(int32 X, int32 Y, int32 Z)
{
	return ((int64)(X & 0x3FFFFFF) << 38) | (int64)(Y & 0xFFF) | ((int64)(Z & 0x3FFFFFF) << 12);
}

// DecimalFormat("0.0###", DecimalFormatSymbols.getInstance(Locale.ROOT)) (SBES:71): min 1 integer digit, min 1 fraction digit,
// max 3 fraction digits, trailing zeros past the first fraction digit dropped, HALF_EVEN rounding (DecimalFormat default RoundingMode).
FString MCFormatIntegrity(float V)
{
	uint32 Bits; FMemory::Memcpy(&Bits, &V, 4);
	const bool bNeg = (Bits >> 31) != 0; // DecimalFormat prints the sign of -0.0 too
	double A = FMath::Abs((double)V) * 1000.0; // scale to 3 fraction digits
	const double Fl = FMath::FloorToDouble(A);
	const double Frac = A - Fl;
	int64 R = (int64)Fl;
	if (Frac > 0.5) ++R;
	else if (Frac == 0.5 && (R & 1)) ++R; // HALF_EVEN: round to even
	const int64 IntPart = R / 1000, FracPart = R % 1000;
	FString S = FString::Printf(TEXT("%s%d"), bNeg ? TEXT("-") : TEXT(""), (int32)IntPart);
	if (FracPart == 0) S += TEXT(".0");                                    // minimumFractionDigits = 1 ("0.0")
	else if (FracPart % 100 == 0) S += FString::Printf(TEXT(".%d"), (int32)(FracPart / 100));   // trailing zeros dropped
	else if (FracPart % 10 == 0) S += FString::Printf(TEXT(".%02d"), (int32)(FracPart / 10));
	else S += FString::Printf(TEXT(".%03d"), (int32)FracPart);
	return S;
}

// Identifier identifier strings: parse (JBES:66-68) = Identifier.bySeparator (Identifier.java:60-73): split at the first ':';
// no separator, or an empty namespace -> default namespace "minecraft" (withDefaultNamespace :48-50). toString = namespace + ":" + path (:125-127).
FString MCIdentifierToString(const FString& S)
{
	const int32 Sep = S.Find(TEXT(":"));
	if (Sep != INDEX_NONE) return Sep != 0 ? S.Left(Sep) + TEXT(":") + S.Mid(Sep + 1) : TEXT("minecraft:") + S.Mid(1);
	return TEXT("minecraft:") + S;
}

// Identifier.validPathChar (Identifier.java:262-264): _ - a-z 0-9 / .; the empty path is valid (isValidPath loops zero chars, :230-238).
bool MCIdentifierValidPath(const FString& S)
{
	for (int32 I = 0; I < S.Len(); ++I)
	{
		const TCHAR C = S[I];
		if (!(C == TEXT('_') || C == TEXT('-') || (C >= TEXT('a') && C <= TEXT('z')) || (C >= TEXT('0') && C <= TEXT('9')) || C == TEXT('/') || C == TEXT('.'))) return false;
	}
	return true;
}

// Identifier.isValidNamespace (Identifier.java:240-252): not "..", chars _ - a-z 0-9 . (validNamespaceChar :266-268).
bool MCIdentifierValidNamespace(const FString& S)
{
	if (S == TEXT("..")) return false;
	for (int32 I = 0; I < S.Len(); ++I)
	{
		const TCHAR C = S[I];
		if (!(C == TEXT('_') || C == TEXT('-') || (C >= TEXT('a') && C <= TEXT('z')) || (C >= TEXT('0') && C <= TEXT('9')) || C == TEXT('.'))) return false;
	}
	return true;
}

// StructureMode serializedName (StructureMode.java:9-12): wire writeEnum ordinal and NBT LEGACY_CODEC both use the enum order/names.
const TCHAR* MCStructModeNameKey(EMCStructureMode M)
{
	switch (M)
	{
	case EMCStructureMode::Save: return TEXT("structure_block.mode.save");
	case EMCStructureMode::Load: return TEXT("structure_block.mode.load");
	case EMCStructureMode::Corner: return TEXT("structure_block.mode.corner");
	case EMCStructureMode::Data: return TEXT("structure_block.mode.data");
	}
	return TEXT("structure_block.mode.data");
}

// StructureMode.getDisplayName = translatable("structure_block.mode_info." + name) (StructureMode.java:14-16; SBES:456).
const TCHAR* MCStructModeInfoKey(EMCStructureMode M)
{
	switch (M)
	{
	case EMCStructureMode::Save: return TEXT("structure_block.mode_info.save");
	case EMCStructureMode::Load: return TEXT("structure_block.mode_info.load");
	case EMCStructureMode::Corner: return TEXT("structure_block.mode_info.corner");
	case EMCStructureMode::Data: return TEXT("structure_block.mode_info.data");
	}
	return TEXT("structure_block.mode_info.data");
}

// Mirror.symbol = translatable("mirror." + id) (Mirror.java:11-13,24-26; SBES:144 CycleButton.builder(Mirror::symbol, ...)).
const TCHAR* MCStructMirrorKey(EMCStructureMirror M)
{
	switch (M)
	{
	case EMCStructureMirror::None: return TEXT("mirror.none");
	case EMCStructureMirror::LeftRight: return TEXT("mirror.left_right");
	case EMCStructureMirror::FrontBack: return TEXT("mirror.front_back");
	}
	return TEXT("mirror.none");
}

// SBES:175-185 nameEdit charTyped override: reject the char when Screen.isValidCharacterForName(getValue(), codepoint, getCursorPosition())
// is false (Screen.java:543-551). ':' (:546-547) only when no ':' exists yet (colonPos == -1) and no '/' precedes the cursor
// (slashPos == -1 || cursorPos <= slashPos); '/' (:549-550) only after the first ':' (cursorPos > colonPos, colonPos -1 -> always true);
// else '_' 95, '-' 45, 'a'-'z' 97-122 (lowercase only), '0'-'9' 48-57, '.' 46 (:551). P routes typing straight into FMCEditBox::Char
// (MCGameScreens.cpp:642 calls Box(StructFocus)->Char), so there is no per-box charTyped hook: the rule is enforced as a filter over
// NameEdit.Value, run in Box(NameBox) (every keystroke goes through Box first) and in Draw (the char the last keystroke appended is
// stripped before it renders). Deviation from Java: a name loaded from NBT (setValue SBES:184 bypasses charTyped) is filtered here too.
void MCStructNameFilter(FMCEditBox& B)
{
	FString Out;
	int32 FirstColon = INDEX_NONE; // index of the first kept ':' in Out = colonPos = currentName.indexOf(58) (Screen.java:544)
	for (int32 I = 0; I < B.Value.Len(); ++I)
	{
		const TCHAR C = B.Value[I];
		bool bKeep;
		if (C == TEXT(':')) bKeep = FirstColon == INDEX_NONE && !Out.Contains(TEXT("/")); // Screen.java:546-547: a '/' before this point is already in Out = slashPos < cursorPos
		else if (C == TEXT('/')) bKeep = FirstColon == INDEX_NONE || Out.Len() > FirstColon; // Screen.java:549-550: cursorPos > colonPos
		else bKeep = C == TEXT('_') || C == TEXT('-') || (C >= TEXT('a') && C <= TEXT('z')) || (C >= TEXT('0') && C <= TEXT('9')) || C == TEXT('.'); // Screen.java:551
		if (bKeep)
		{
			if (C == TEXT(':')) FirstColon = Out.Len();
			Out.AppendChar(C);
		}
	}
	if (Out.Len() != B.Value.Len())
	{
		B.Value = MoveTemp(Out);
		B.Cursor = FMath::Min(B.Cursor, B.Value.Len()); // keep the caret inside the string, as insertText does (EditBox.java:376-379)
	}
}

} // namespace

// ---- FMCStructureBlockScreen ----

FMCStructureBlockScreen FMCStructureBlockScreen::Open(const FNbtTag& Nbt, const FIntVector& Pos)
{
	// StructureBlockEntity.loadAdditional (SBE:104-128); defaults SBE:47-57.
	FMCStructureBlockScreen S;
	S.BlockX = Pos.X; S.BlockY = Pos.Y; S.BlockZ = Pos.Z; // the packet carries the block pos (SBES:355 structure.getBlockPos()).
	const FNbtTag* T = Nbt.Find(TEXT("name"));
	S.NameEdit.Value = T ? T->Str : TEXT(""); // getStringOr("name", "") (SBE:106); null structureName -> "" (SBE:161-163).
	T = Nbt.Find(TEXT("metadata"));
	S.DataEdit.Value = T ? T->Str : TEXT(""); // getStringOr("metadata", "") (SBE:108).
	S.OffsetX = FMath::Clamp(Nbt.GetInt(TEXT("posX"), 0), -48, 48); // DEFAULT_POS (0,1,0) (SBE:47), Math.clamp -48..48 (SBE:109-111).
	S.OffsetY = FMath::Clamp(Nbt.GetInt(TEXT("posY"), 1), -48, 48);
	S.OffsetZ = FMath::Clamp(Nbt.GetInt(TEXT("posZ"), 0), -48, 48);
	S.SizeX = FMath::Clamp(Nbt.GetInt(TEXT("sizeX"), 0), 0, 48); // DEFAULT_SIZE zero (SBE:48), clamp 0..48 (SBE:113-115).
	S.SizeY = FMath::Clamp(Nbt.GetInt(TEXT("sizeY"), 0), 0, 48);
	S.SizeZ = FMath::Clamp(Nbt.GetInt(TEXT("sizeZ"), 0), 0, 48);
	T = Nbt.Find(TEXT("rotation")); // Rotation.LEGACY_CODEC reads the uppercase Enum::toString name (ExtraCodecs.java:639-647); default NONE (SBE:117).
	if (T && T->Type == ENbtType::String)
	{
		if (T->Str == TEXT("CLOCKWISE_90")) S.Rotation = EMCStructureRotation::Clockwise90;
		else if (T->Str == TEXT("CLOCKWISE_180")) S.Rotation = EMCStructureRotation::Clockwise180;
		else if (T->Str == TEXT("COUNTERCLOCKWISE_90")) S.Rotation = EMCStructureRotation::Counterclockwise90;
	}
	T = Nbt.Find(TEXT("mirror")); // Mirror.LEGACY_CODEC; default NONE (SBE:118).
	if (T && T->Type == ENbtType::String)
	{
		if (T->Str == TEXT("LEFT_RIGHT")) S.Mirror = EMCStructureMirror::LeftRight;
		else if (T->Str == TEXT("FRONT_BACK")) S.Mirror = EMCStructureMirror::FrontBack;
	}
	T = Nbt.Find(TEXT("mode")); // StructureMode.LEGACY_CODEC; default DATA (SBE:119).
	if (T && T->Type == ENbtType::String)
	{
		if (T->Str == TEXT("SAVE")) S.Mode = EMCStructureMode::Save;
		else if (T->Str == TEXT("LOAD")) S.Mode = EMCStructureMode::Load;
		else if (T->Str == TEXT("CORNER")) S.Mode = EMCStructureMode::Corner;
	}
	T = Nbt.Find(TEXT("ignoreEntities")); S.bIgnoreEntities = !T || T->B != 0; // getBooleanOr default true (SBE:120).
	T = Nbt.Find(TEXT("strict")); S.bStrict = T && T->B != 0;                   // default false (SBE:121).
	T = Nbt.Find(TEXT("showair")); S.bShowAir = T && T->B != 0;                 // default false (SBE:123).
	T = Nbt.Find(TEXT("showboundingbox")); S.bShowBoundingBox = !T || T->B != 0; // default true (SBE:124).
	T = Nbt.Find(TEXT("integrity")); S.Integrity = T ? T->F : 1.0f;             // getFloatOr default 1.0 (SBE:125).
	T = Nbt.Find(TEXT("seed")); S.Seed = T ? T->L : 0;                          // getLongOr default 0 (SBE:126).
	// init (SBES:96-226): the initial values taken for onCancel (SBES:99-105).
	S.InitialMirror = S.Mirror; S.InitialRotation = S.Rotation; S.InitialMode = S.Mode;
	S.InitialEntityIgnoring = S.bIgnoreEntities; S.InitialStrict = S.bStrict;
	S.InitialShowAir = S.bShowAir; S.InitialShowBoundingBox = S.bShowBoundingBox;
	// CycleButton indices = values.indexOf(initialValue) (CycleButton.java:137-138); DEFAULT_MODES = [SAVE, LOAD, CORNER], DATA -> -1 (SBES:38-40,119-122).
	S.ModeIndex = S.Mode == EMCStructureMode::Save ? 0 : S.Mode == EMCStructureMode::Load ? 1 : S.Mode == EMCStructureMode::Corner ? 2 : -1;
	S.MirrorIndex = (int32)S.Mirror; // Mirror.values() order NONE, LEFT_RIGHT, FRONT_BACK (Mirror.java:11-13; SBES:145).
	S.bIncludeEntities = !S.bIgnoreEntities; // includeEntities onOff initial value = !isIgnoreEntities (SBES:134).
	// EditBox values and MaxLength (SBES:175-223).
	S.NameEdit.MaxLength = 128; // setMaxLength(128) (SBES:183); value from NBT "name" above.
	S.PosXEdit.MaxLength = 15; S.PosXEdit.Value = LexToString(S.OffsetX); // (SBES:188-189 Integer.toString(offset.getX()))
	S.PosYEdit.MaxLength = 15; S.PosYEdit.Value = LexToString(S.OffsetY); // (SBES:192-193)
	S.PosZEdit.MaxLength = 15; S.PosZEdit.Value = LexToString(S.OffsetZ); // (SBES:196-197)
	S.SizeXEdit.MaxLength = 15; S.SizeXEdit.Value = LexToString(S.SizeX); // (SBES:201-202)
	S.SizeYEdit.MaxLength = 15; S.SizeYEdit.Value = LexToString(S.SizeY); // (SBES:205-206)
	S.SizeZEdit.MaxLength = 15; S.SizeZEdit.Value = LexToString(S.SizeZ); // (SBES:209-210)
	S.IntegrityEdit.MaxLength = 15; S.IntegrityEdit.Value = MCFormatIntegrity(S.Integrity); // decimalFormat.format(integrity) (SBES:213-214).
	S.SeedEdit.MaxLength = 31; S.SeedEdit.Value = LexToString(S.Seed); // Long.toString(seed) (SBES:217-218).
	S.DataEdit.MaxLength = 128; // setMaxLength(128) (SBES:221); value from NBT "metadata" above.
	return S;
}

void FMCStructureBlockScreen::Cancel() // onCancel (SBES:84-93): restore the initial values; the caller closes the screen (:92).
{
	Mirror = InitialMirror;
	Rotation = InitialRotation;
	Mode = InitialMode;
	bIgnoreEntities = InitialEntityIgnoring;
	bStrict = InitialStrict;
	bShowAir = InitialShowAir;
	bShowBoundingBox = InitialShowBoundingBox;
}

int32 FMCStructureBlockScreen::ParseCoordinate(const FString& V)
{
	int32 Out = 0;
	return LexTryParseString(Out, *V) ? Out : 0; // Integer.parseInt, NumberFormatException -> 0 (SBES:391-397).
}

int64 FMCStructureBlockScreen::ParseSeed(const FString& V)
{
	int64 Out = 0;
	return LexTryParseString(Out, *V) ? Out : 0; // Long.valueOf, NumberFormatException -> 0L (SBES:375-381).
}

float FMCStructureBlockScreen::ParseIntegrity(const FString& V)
{
	float Out = 0;
	return LexTryParseString(Out, *V) ? Out : 1.0f; // Float.valueOf, NumberFormatException -> 1.0 (SBES:383-389).
}

void FMCStructureBlockScreen::Write(FMCWriter& W, const FIntVector& Pos, EMCStructureUpdate UpdateType, EMCStructureMode Mode, const FString& Name,
	const FIntVector& Offset, const FIntVector& Size, EMCStructureMirror Mirror, EMCStructureRotation Rotation, const FString& Data,
	bool bIgnoreEntities, bool bStrict, bool bShowAir, bool bShowBoundingBox, float Integrity, int64 Seed)
{
	// ServerboundSetStructureBlockPacket.write (SSB:93-127), fields in the packet order of the SBES:354-370 constructor call.
	W.WriteLong(MCStructPackBlockPos(Pos.X, Pos.Y, Pos.Z)); // writeBlockPos (SSB:94; FBB:305-307).
	W.WriteVarInt((int32)UpdateType); // writeEnum = VarInt of the ordinal (SSB:95; FBB:380-382).
	W.WriteVarInt((int32)Mode);       // writeEnum (:96).
	W.WriteUtf(Name);                 // writeUtf (:97).
	W.WriteByte((int8)Offset.X); W.WriteByte((int8)Offset.Y); W.WriteByte((int8)Offset.Z); // writeByte (:98-100).
	W.WriteByte((int8)Size.X); W.WriteByte((int8)Size.Y); W.WriteByte((int8)Size.Z);       // writeByte (:101-103).
	W.WriteVarInt((int32)Mirror);     // writeEnum (:104).
	W.WriteByte((int8)Rotation);      // Rotation.STREAM_CODEC = ByteBufCodecs.enumCodec(Rotation::getIndex) -> byte index (Rotation.java:23; SSB:105).
	W.WriteUtf(Data);                 // writeUtf (:106).
	W.WriteFloat(Integrity);          // writeFloat (:107).
	W.WriteVarLong(Seed);             // writeVarLong (:108).
	int32 Flags = 0; // flags byte (:109-124).
	if (bIgnoreEntities) Flags |= 1;
	if (bShowAir) Flags |= 2;
	if (bShowBoundingBox) Flags |= 4;
	if (bStrict) Flags |= 8;
	W.WriteByte((int8)Flags); // (:126)
}

void FMCStructureBlockScreen::Draw(FMCGuiList& L, int32 GuiW, int32 GuiH, int32 Mx, int32 My, double NowMs)
{
	KeyFocus.Mouse(Mx, My);
	L.InGameBackground(GuiW, GuiH); // Screen.extractBackground (SC:446-448): isInGameUi true (SBES:460-462) -> fillGradient (SC:502-504).
	const int32 HW = GuiW / 2;
	// EditBox geometry depends on the screen width (SBES:175-223); Width lambda = font.width, as MCHud.cpp:725.
	NameEdit.X = HW - 152; NameEdit.Y = 40; NameEdit.W = 300; NameEdit.H = 20;
	PosXEdit.X = HW - 152; PosXEdit.Y = 80; PosXEdit.W = 80; PosXEdit.H = 20;
	PosYEdit.X = HW - 72; PosYEdit.Y = 80; PosYEdit.W = 80; PosYEdit.H = 20;
	PosZEdit.X = HW + 8; PosZEdit.Y = 80; PosZEdit.W = 80; PosZEdit.H = 20;
	SizeXEdit.X = HW - 152; SizeXEdit.Y = 120; SizeXEdit.W = 80; SizeXEdit.H = 20;
	SizeYEdit.X = HW - 72; SizeYEdit.Y = 120; SizeYEdit.W = 80; SizeYEdit.H = 20;
	SizeZEdit.X = HW + 8; SizeZEdit.Y = 120; SizeZEdit.W = 80; SizeZEdit.H = 20;
	IntegrityEdit.X = HW - 152; IntegrityEdit.Y = 120; IntegrityEdit.W = 80; IntegrityEdit.H = 20;
	SeedEdit.X = HW - 72; SeedEdit.Y = 120; SeedEdit.W = 80; SeedEdit.H = 20;
	DataEdit.X = HW - 152; DataEdit.Y = 120; DataEdit.W = 240; DataEdit.H = 20;
	NameEdit.Width = PosXEdit.Width = PosYEdit.Width = PosZEdit.Width = SizeXEdit.Width = SizeYEdit.Width = SizeZEdit.Width = IntegrityEdit.Width = SeedEdit.Width = DataEdit.Width =
		[](const FString& S) { return MCGui_Width(MCPlainText(S)); };
	// super.extractRenderState (SBES:418): the renderables in addRenderableWidget order (init :97-174); FMCButton::Draw gates on bVisible and greys inactive labels (MCWidgets.cpp:30-41).
	auto Btn = [&](const FMCRichText& T, int32 X, int32 Y, int32 W2, bool bVisible, bool bActive)
	{
		FMCButton B; B.X = X; B.Y = Y; B.W = W2; B.H = 20; B.Text = T; B.bVisible = bVisible; B.bActive = bActive; KeyFocus.Mark(B); B.Draw(L, Mx, My, NowMs);
	};
	Btn(MCPlainText(MCLang(TEXT("gui.done"))), HW - 4 - 150, 210, 150, true, true); // SBES:97.
	Btn(MCPlainText(MCLang(TEXT("gui.cancel"))), HW + 4, 210, 150, true, true);     // SBES:98.
	const bool bSave = Mode == EMCStructureMode::Save, bLoad = Mode == EMCStructureMode::Load; // updateMode visibility (SBES:278-340).
	Btn(MCPlainText(MCLang(TEXT("structure_block.button.save"))), HW + 4 + 100, 185, 50, bSave, true); // SBES:106-111.
	Btn(MCPlainText(MCLang(TEXT("structure_block.button.load"))), HW + 4 + 100, 185, 50, bLoad, true); // SBES:112-117.
	// Mode cycle, displayOnlyValue: label = translatable("structure_block.mode." + serializedName) (SBES:118-126); never hidden by updateMode.
	Btn(MCPlainText(MCLang(MCStructModeNameKey(Mode))), HW - 4 - 150, 185, 50, true, true);
	Btn(MCPlainText(MCLang(TEXT("structure_block.button.detect_size"))), HW + 4 + 100, 120, 50, bSave, true); // SBES:127-132.
	// onOff cycles, displayOnlyValue: label = options.on/options.off (CycleButton.java:17); visible SAVE||LOAD (SBES:292,312,324).
	Btn(MCPlainText(MCLang(bIncludeEntities ? TEXT("options.on") : TEXT("options.off"))), HW + 4 + 100, 160, 50, bSave || bLoad, true); // includeEntities (SBES:133-137).
	Btn(MCPlainText(MCLang(bStrict ? TEXT("options.on") : TEXT("options.off"))), HW + 4 + 100, 120, 50, bLoad, true);                   // strict (SBES:138-142).
	// mirror cycle, displayOnlyValue: label = Mirror.symbol (SBES:143-148); visible LOAD only (SBES:326).
	Btn(MCPlainText(MCLang(MCStructMirrorKey(Mirror))), HW - 20, 185, 40, bLoad, true);
	Btn(MCPlainText(MCLang(bShowAir ? TEXT("options.on") : TEXT("options.off"))), HW + 4 + 100, 80, 50, bSave, true);           // toggleAir (SBES:149-153).
	Btn(MCPlainText(MCLang(bShowBoundingBox ? TEXT("options.on") : TEXT("options.off"))), HW + 4 + 100, 80, 50, bLoad, true);   // toggleBoundingBox (SBES:154-158).
	// Rotation buttons: visible LOAD only (SBES:327-330); the one matching the current rotation is inactive (updateDirectionButtons SBES:258-276).
	Btn(MCPlainText(TEXT("0")), HW - 1 - 40 - 1 - 40 - 20, 185, 40, bLoad, Rotation != EMCStructureRotation::None);            // SBES:159-162.
	Btn(MCPlainText(TEXT("90")), HW - 1 - 40 - 20, 185, 40, bLoad, Rotation != EMCStructureRotation::Clockwise90);             // SBES:163-166.
	Btn(MCPlainText(TEXT("180")), HW + 1 + 20, 185, 40, bLoad, Rotation != EMCStructureRotation::Clockwise180);                // SBES:167-170.
	Btn(MCPlainText(TEXT("270")), HW + 1 + 40 + 1 + 20, 185, 40, bLoad, Rotation != EMCStructureRotation::Counterclockwise90); // SBES:171-174.
	// extractRenderState body (SBES:417-457), in order.
	L.Centered(MCPlainText(MCLang(TEXT("block.minecraft.structure_block"))), HW, 10, -1); // title (SBES:74) centeredText (SBES:420).
	auto Left = [&](const TCHAR* Key, int32 Y) { const FMCRichText T = MCPlainText(MCLang(Key)); L.String(T, HW - 153, Y, -6250336); };
	auto Right = [&](const TCHAR* Key, int32 Y) { const FMCRichText T = MCPlainText(MCLang(Key)); L.String(T, HW + 154 - L.WidthOf(T), Y, -6250336); };
	if (Mode != EMCStructureMode::Data) { MCStructNameFilter(NameEdit); Left(TEXT("structure_block.structure_name"), 30); NameEdit.Draw(L, NowMs); } // SBES:421-424; the filter strips the char the last keystroke appended (SBES:175-185 gate, MCStructNameFilter above) before it renders.
	if (bSave || bLoad)
	{
		Left(TEXT("structure_block.position"), 70);                       // SBES:427.
		PosXEdit.Draw(L, NowMs); PosYEdit.Draw(L, NowMs); PosZEdit.Draw(L, NowMs); // SBES:428-430.
		Right(TEXT("structure_block.include_entities"), 150);             // SBES:431.
	}
	if (bSave)
	{
		Left(TEXT("structure_block.size"), 110);                          // SBES:435.
		SizeXEdit.Draw(L, NowMs); SizeYEdit.Draw(L, NowMs); SizeZEdit.Draw(L, NowMs); // SBES:436-438.
		Right(TEXT("structure_block.detect_size"), 110);                  // SBES:439.
		Right(TEXT("structure_block.show_air"), 70);                      // SBES:440.
	}
	if (bLoad)
	{
		Left(TEXT("structure_block.integrity"), 110);                     // SBES:444.
		IntegrityEdit.Draw(L, NowMs); SeedEdit.Draw(L, NowMs);            // SBES:445-446.
		Right(TEXT("structure_block.strict"), 110);                       // SBES:447.
		Right(TEXT("structure_block.show_boundingbox"), 70);              // SBES:448.
	}
	if (Mode == EMCStructureMode::Data) { Left(TEXT("structure_block.custom_data"), 110); DataEdit.Draw(L, NowMs); } // SBES:451-454.
	L.String(MCPlainText(MCLang(MCStructModeInfoKey(Mode))), HW - 153, 174, -6250336); // mode.getDisplayName() (StructureMode.java:14-16; SBES:456).
}

FMCStructureBlockScreen::EHit FMCStructureBlockScreen::Hit(int32 GuiW, double Mx, double My) const
{
	const int32 HW = GuiW / 2;
	auto In = [&](int32 X, int32 Y, int32 W2) { return Mx >= X && My >= Y && Mx < X + W2 && My < Y + 20; }; // areCoordinatesInRectangle (AW:321-323).
	const bool bSave = Mode == EMCStructureMode::Save, bLoad = Mode == EMCStructureMode::Load;
	// children in init order (SBES:97-223); mouseClicked takes the first active child (SC mouseClicked); isActive = visible && active (AW:232-235).
	if (In(HW - 4 - 150, 210, 150)) return EHit::Done;        // SBES:97.
	if (In(HW + 4, 210, 150)) return EHit::Cancel;            // SBES:98.
	if (bSave && In(HW + 4 + 100, 185, 50)) return EHit::SaveLoad; // SBES:106-111.
	if (bLoad && In(HW + 4 + 100, 185, 50)) return EHit::SaveLoad; // SBES:112-117.
	if (In(HW - 4 - 150, 185, 50)) return EHit::Mode;         // SBES:118-126.
	if (bSave && In(HW + 4 + 100, 120, 50)) return EHit::Detect; // SBES:127-132.
	if ((bSave || bLoad) && In(HW + 4 + 100, 160, 50)) return EHit::IncludeEntities; // SBES:133-137.
	if (bLoad && In(HW + 4 + 100, 120, 50)) return EHit::Strict; // SBES:138-142.
	if (bLoad && In(HW - 20, 185, 40)) return EHit::Mirror;   // SBES:143-148.
	if (bSave && In(HW + 4 + 100, 80, 50)) return EHit::ShowAir; // SBES:149-153.
	if (bLoad && In(HW + 4 + 100, 80, 50)) return EHit::ShowBoundingBox; // SBES:154-158.
	if (bLoad) // rotation buttons: visible LOAD (SBES:327-330), the one matching the current rotation inactive (SBES:258-276).
	{
		if (In(HW - 1 - 40 - 1 - 40 - 20, 185, 40) && Rotation != EMCStructureRotation::None) return EHit::Rot0;
		if (In(HW - 1 - 40 - 20, 185, 40) && Rotation != EMCStructureRotation::Clockwise90) return EHit::Rot90;
		if (In(HW + 1 + 20, 185, 40) && Rotation != EMCStructureRotation::Clockwise180) return EHit::Rot180;
		if (In(HW + 1 + 40 + 1 + 20, 185, 40) && Rotation != EMCStructureRotation::Counterclockwise90) return EHit::Rot270;
	}
	// Edit boxes in init order (SBES:185-223); visibility per updateMode (SBES:278-340).
	if (Mode != EMCStructureMode::Data && In(HW - 152, 40, 300)) return EHit::NameBox;
	if ((bSave || bLoad) && In(HW - 152, 80, 80)) return EHit::PosXBox;
	if ((bSave || bLoad) && In(HW - 72, 80, 80)) return EHit::PosYBox;
	if ((bSave || bLoad) && In(HW + 8, 80, 80)) return EHit::PosZBox;
	if (bSave && In(HW - 152, 120, 80)) return EHit::SizeXBox;
	if (bSave && In(HW - 72, 120, 80)) return EHit::SizeYBox;
	if (bSave && In(HW + 8, 120, 80)) return EHit::SizeZBox;
	if (bLoad && In(HW - 152, 120, 80)) return EHit::IntegrityBox;
	if (bLoad && In(HW - 72, 120, 80)) return EHit::SeedBox;
	if (Mode == EMCStructureMode::Data && In(HW - 152, 120, 240)) return EHit::DataBox;
	return EHit::None;
}

FMCEditBox* FMCStructureBlockScreen::Box(EHit H)
{
	switch (H)
	{
	case EHit::NameBox: MCStructNameFilter(NameEdit); return &NameEdit; // SBES:175-185 char gate: every keystroke reaches the box through Box (MCGameScreens.cpp:642), so filter here before the new char is appended.
	case EHit::PosXBox: return &PosXEdit;
	case EHit::PosYBox: return &PosYEdit;
	case EHit::PosZBox: return &PosZEdit;
	case EHit::SizeXBox: return &SizeXEdit;
	case EHit::SizeYBox: return &SizeYEdit;
	case EHit::SizeZBox: return &SizeZEdit;
	case EHit::IntegrityBox: return &IntegrityEdit;
	case EHit::SeedBox: return &SeedEdit;
	case EHit::DataBox: return &DataEdit;
	default: return nullptr;
	}
}

bool FMCStructureBlockScreen::Cycles(EHit H) { return H == EHit::Mode || H == EHit::IncludeEntities || H == EHit::Strict || H == EHit::Mirror || H == EHit::ShowAir || H == EHit::ShowBoundingBox; }
void FMCStructureBlockScreen::SyncFocus(EHit F) { for (int32 I = (int32)EHit::NameBox; I <= (int32)EHit::DataBox; ++I) if (FMCEditBox* B = Box((EHit)I)) B->bFocused = I == (int32)F; }

int32 FMCStructureBlockScreen::Click(EHit H, int32 Delta)
{
	switch (H)
	{
	case EHit::Done: return (int32)EMCStructureUpdate::UpdateData; // onDone (SBES:78-82): sendToServer(UPDATE_DATA), close.
	case EHit::Cancel: Cancel(); return -1;                        // onCancel (SBES:84-93), then the caller closes.
	case EHit::SaveLoad: // save button (SBES:106-111) / load button (SBES:112-117): mode checked as in Java.
		if (Mode == EMCStructureMode::Save) return (int32)EMCStructureUpdate::SaveArea;
		if (Mode == EMCStructureMode::Load) return (int32)EMCStructureUpdate::LoadArea;
		return -1;
	case EHit::Mode: // cycleValue over DEFAULT_MODES, or ALL_MODES with DATA last while Alt is held (SBES:38-40,118-126; ACB:20,68-74), then setMode/updateMode.
	{
		const int32 Count = FMCBoxInput::Alt() ? 4 : 3; ModeIndex = ((ModeIndex + Delta) % Count + Count) % Count; // Mth.positiveModulo
		Mode = ModeIndex == 0 ? EMCStructureMode::Save : ModeIndex == 1 ? EMCStructureMode::Load : ModeIndex == 2 ? EMCStructureMode::Corner : EMCStructureMode::Data;
		return -1;
	}
	case EHit::Detect: // detect button (SBES:127-132).
		if (Mode == EMCStructureMode::Save) return (int32)EMCStructureUpdate::ScanArea;
		return -1;
	case EHit::IncludeEntities: // onOff setIgnoreEntities(!value) (SBES:133-137): the displayed value is !isIgnoreEntities, so clicking toggles it.
		bIncludeEntities = !bIncludeEntities;
		bIgnoreEntities = !bIncludeEntities;
		return -1;
	case EHit::Strict: bStrict = !bStrict; return -1;                       // onOff setStrict(value) (SBES:138-142).
	case EHit::Mirror: // cycleValue(1) over Mirror.values() (SBES:143-148; ACB:68-74).
		MirrorIndex = (MirrorIndex + Delta + 3) % 3;
		Mirror = MirrorIndex == 0 ? EMCStructureMirror::None : MirrorIndex == 1 ? EMCStructureMirror::LeftRight : EMCStructureMirror::FrontBack;
		return -1;
	case EHit::ShowAir: bShowAir = !bShowAir; return -1;                     // onOff setShowAir(value) (SBES:149-153).
	case EHit::ShowBoundingBox: bShowBoundingBox = !bShowBoundingBox; return -1; // onOff setShowBoundingBox(value) (SBES:154-158).
	case EHit::Rot0: Rotation = EMCStructureRotation::None; return -1;                       // SBES:159-162.
	case EHit::Rot90: Rotation = EMCStructureRotation::Clockwise90; return -1;               // SBES:163-166.
	case EHit::Rot180: Rotation = EMCStructureRotation::Clockwise180; return -1;             // SBES:167-170.
	case EHit::Rot270: Rotation = EMCStructureRotation::Counterclockwise90; return -1;       // SBES:171-174.
	default: return -1;
	}
}

// ---- FMCJigsawBlockScreen ----

FMCJigsawBlockScreen FMCJigsawBlockScreen::Open(const FNbtTag& Nbt, const FIntVector& Pos, bool bFrontFacingVertical)
{
	// JigsawBlockEntity.loadAdditional (JBE:123-132); defaults JBE:41-48.
	FMCJigsawBlockScreen S;
	S.BlockX = Pos.X; S.BlockY = Pos.Y; S.BlockZ = Pos.Z;
	S.bJointVertical = bFrontFacingVertical; // JBES:132,234: JigsawBlock.getFrontFacing(state).getAxis().isVertical(); the block state is not in the NBT, the caller derives it.
	const FNbtTag* T = Nbt.Find(TEXT("name"));
	S.NameEdit.Value = T ? T->Str : TEXT("minecraft:empty"); // Identifier.CODEC stores the string; orElse EMPTY_ID (JBE:42,125).
	T = Nbt.Find(TEXT("target"));
	S.TargetEdit.Value = T ? T->Str : TEXT("minecraft:empty"); // (:126).
	T = Nbt.Find(TEXT("pool"));
	S.PoolEdit.Value = T ? T->Str : TEXT("minecraft:empty");   // POOL_CODEC; orElse Pools.EMPTY whose identifier is minecraft:empty (JBE:44,127).
	T = Nbt.Find(TEXT("final_state"));
	S.FinalStateEdit.Value = T ? T->Str : TEXT("minecraft:air"); // getStringOr default DEFAULT_FINAL_STATE (JBE:46,128).
	T = Nbt.Find(TEXT("joint")); // JointType.CODEC = StringRepresentable: the lowercase serializedName "rollable"/"aligned" (JBE:158-168); field default ROLLABLE (JBE:45,129).
	if (T && T->Type == ENbtType::String && T->Str == TEXT("aligned")) { S.Joint = EMCJointType::Aligned; S.JointIndex = 1; }
	S.SelectionPriority = Nbt.GetInt(TEXT("selection_priority"), 0); // getIntOr default 0 (JBE:131).
	S.PlacementPriority = Nbt.GetInt(TEXT("placement_priority"), 0); // getIntOr default 0 (JBE:130).
	S.KeepIndex = S.bKeepJigsaws ? 0 : 1; // onOff index = values.indexOf(initial), values [TRUE, FALSE] (CycleButton.java:17; JBES:151).
	// init (JBES:95-163): edit-box values and MaxLength.
	S.PoolEdit.MaxLength = 128; // setMaxLength(128) (JBES:97); value = pool.identifier().toString() (JBES:98), from NBT above.
	S.NameEdit.MaxLength = 128; // (JBES:102); value = getName().toString() (JBES:103).
	S.TargetEdit.MaxLength = 128; // (JBES:107); value = getTarget().toString() (JBES:108).
	S.FinalStateEdit.MaxLength = 256; // (JBES:112); value = getFinalState() (JBES:113).
	S.SelectionPriorityEdit.MaxLength = 3; S.SelectionPriorityEdit.Value = LexToString(S.SelectionPriority); // Integer.toString (JBES:116-117).
	S.PlacementPriorityEdit.MaxLength = 3; S.PlacementPriorityEdit.Value = LexToString(S.PlacementPriority); // (JBES:121-122).
	S.LevelsSlider.Value = 0.0; // AbstractSliderButton initial value 0.0 (JBES:135); the message is set by Draw (updateMessage JBES:137,141-143).
	return S;
}

bool FMCJigsawBlockScreen::IsValidIdentifier(const FString& S)
{
	// isValidIdentifier (JBES:170-172) = Identifier.tryParse != null = tryBySeparator (Identifier.java:75-90).
	const int32 Sep = S.Find(TEXT(":"));
	if (Sep != INDEX_NONE)
	{
		if (!MCIdentifierValidPath(S.Mid(Sep + 1))) return false; // isValidPath on the path (:78-80).
		if (Sep != 0) return MCIdentifierValidNamespace(S.Left(Sep)); // isValidNamespace on the namespace (:81-83).
		return true; // :84-86
	}
	return MCIdentifierValidPath(S); // no separator (:87-89).
}

void FMCJigsawBlockScreen::ApplySlider()
{
	// applyValue (JBES:146-148): levels = Mth.floor(Mth.clampedLerp(value, 0.0, 20.0)).
	// Mth.clampedLerp (Mth.java:100-106): factor < 0 -> min, > 1 -> max, else min + (max - min) * factor; Mth.floor truncates toward -inf.
	const double F = LevelsSlider.Value;
	const double Lerped = F < 0.0 ? 0.0 : F > 1.0 ? 20.0 : 0.0 + (20.0 - 0.0) * F;
	Levels = (int32)FMath::FloorToDouble(Lerped);
}

int32 FMCJigsawBlockScreen::Confirm() const
{
	// keyPressed (JBES:208-217): confirmation only while the done button is active; active = updateValidity (JBES:174-178).
	return (IsValidIdentifier(NameEdit.Value) && IsValidIdentifier(TargetEdit.Value) && IsValidIdentifier(PoolEdit.Value)) ? 1 : 0;
}

bool FMCJigsawBlockScreen::Cycles(EHit H) { return H == EHit::Joint || H == EHit::KeepJigsaws; }
void FMCJigsawBlockScreen::SyncFocus(EHit F) { for (int32 I = (int32)EHit::PoolBox; I <= (int32)EHit::PlacementBox; ++I) if (FMCEditBox* B = Box((EHit)I)) B->bFocused = I == (int32)F; }

int32 FMCJigsawBlockScreen::Click(EHit H, int32) // two values each: a step back is the same as one forward
{
	switch (H)
	{
	case EHit::Done: return 1; // onDone (JBES:51-54): sendToServer (ServerboundSetJigsawBlockPacket) + close.
	case EHit::Cancel: return 0; // onCancel (JBES:56-58): close only.
	case EHit::Joint: // cycleValue(1) over JointType.values() (JBES:126-131; ACB:68-74): index = Mth.positiveModulo(index + 1, 2).
		JointIndex = (JointIndex + 1) % 2;
		Joint = JointIndex == 0 ? EMCJointType::Rollable : EMCJointType::Aligned;
		return 0;
	case EHit::KeepJigsaws: // onOff (JBES:150-153): values [TRUE, FALSE] (CycleButton.java:17).
		KeepIndex = (KeepIndex + 1) % 2;
		bKeepJigsaws = KeepIndex == 0;
		return 0;
	case EHit::Generate: return 3; // generate button (JBES:154-157): onDone() then sendGenerate() — both packets.
	default: return 0;
	}
}

void FMCJigsawBlockScreen::Draw(FMCGuiList& L, int32 GuiW, int32 GuiH, int32 Mx, int32 My, double NowMs)
{
	KeyFocus.Mouse(Mx, My);
	L.InGameBackground(GuiW, GuiH); // Screen.extractBackground (SC:446-448): isInGameUi true (JBES:181-183) -> fillGradient (SC:502-504). No title: GameNarrator.NO_TITLE (JBES:47).
	const int32 HW = GuiW / 2;
	const bool bValid = IsValidIdentifier(NameEdit.Value) && IsValidIdentifier(TargetEdit.Value) && IsValidIdentifier(PoolEdit.Value); // updateValidity (JBES:174-178): done/generate active.
	// EditBox geometry (JBES:96-124); Width lambda = font.width, as MCHud.cpp:725.
	PoolEdit.X = HW - 153; PoolEdit.Y = 20; PoolEdit.W = 300; PoolEdit.H = 20;
	NameEdit.X = HW - 153; NameEdit.Y = 55; NameEdit.W = 300; NameEdit.H = 20;
	TargetEdit.X = HW - 153; TargetEdit.Y = 90; TargetEdit.W = 300; TargetEdit.H = 20;
	FinalStateEdit.X = HW - 153; FinalStateEdit.Y = 125; FinalStateEdit.W = 300; FinalStateEdit.H = 20;
	SelectionPriorityEdit.X = HW - 153; SelectionPriorityEdit.Y = 160; SelectionPriorityEdit.W = 98; SelectionPriorityEdit.H = 20;
	PlacementPriorityEdit.X = HW - 50; PlacementPriorityEdit.Y = 160; PlacementPriorityEdit.W = 98; PlacementPriorityEdit.H = 20;
	PoolEdit.Width = NameEdit.Width = TargetEdit.Width = FinalStateEdit.Width = SelectionPriorityEdit.Width = PlacementPriorityEdit.Width =
		[](const FString& S) { return MCGui_Width(MCPlainText(S)); };
	// super.extractRenderState (JBES:221): the renderables in addRenderableWidget order (init :126-161).
	FMCButton JointBtn; JointBtn.X = HW + 54; JointBtn.Y = 160; JointBtn.W = 100; JointBtn.H = 20;
	JointBtn.Text = MCPlainText(MCLang(Joint == EMCJointType::Aligned ? TEXT("jigsaw_block.joint.aligned") : TEXT("jigsaw_block.joint.rollable"))); // displayOnlyValue label = JointType::getTranslatedName = translatable("jigsaw_block.joint." + serializedName) (JBES:127; JBE:160-163).
	JointBtn.bActive = JointBtn.bVisible = bJointVertical; // JBES:133-134.
	KeyFocus.Mark(JointBtn); JointBtn.Draw(L, Mx, My, NowMs);
	LevelsSlider.X = HW - 154; LevelsSlider.Y = 185; LevelsSlider.W = 100; LevelsSlider.H = 20;
	FString LevelsMsg = MCLang(TEXT("jigsaw_block.levels")); // updateMessage (JBES:141-143): translatable("jigsaw_block.levels", levels) = "Levels: %s".
	const int32 Ph = LevelsMsg.Find(TEXT("%s"), ESearchCase::CaseSensitive);
	if (Ph != INDEX_NONE) LevelsMsg = LevelsMsg.Left(Ph) + LexToString(Levels) + LevelsMsg.Mid(Ph + 2);
	LevelsSlider.Text = MCPlainText(LevelsMsg);
	LevelsSlider.bKeyboard = KeyFocus.bOn; LevelsSlider.Draw(L, Mx, My, NowMs);
	FMCButton KeepBtn; KeepBtn.X = HW - 50; KeepBtn.Y = 185; KeepBtn.W = 100; KeepBtn.H = 20;
	// onOff without displayOnlyValue (JBES:150-153): label = translatable("options.generic_value", name, value) = "%s: %s" (AbstractCycleButton.java:122-124; CommonComponents.java:62-64).
	FString KeepMsg = MCLang(TEXT("options.generic_value"));
	const int32 P1 = KeepMsg.Find(TEXT("%s"), ESearchCase::CaseSensitive);
	if (P1 != INDEX_NONE) KeepMsg = KeepMsg.Left(P1) + MCLang(TEXT("jigsaw_block.keep_jigsaws")) + KeepMsg.Mid(P1 + 2);
	const int32 P2 = KeepMsg.Find(TEXT("%s"), ESearchCase::CaseSensitive);
	if (P2 != INDEX_NONE) KeepMsg = KeepMsg.Left(P2) + MCLang(bKeepJigsaws ? TEXT("options.on") : TEXT("options.off")) + KeepMsg.Mid(P2 + 2);
	KeepBtn.Text = MCPlainText(KeepMsg);
	KeyFocus.Mark(KeepBtn); KeepBtn.Draw(L, Mx, My, NowMs);
	FMCButton GenBtn; GenBtn.X = HW + 54; GenBtn.Y = 185; GenBtn.W = 100; GenBtn.H = 20; GenBtn.Text = MCPlainText(MCLang(TEXT("jigsaw_block.generate"))); GenBtn.bActive = bValid; // JBES:154-157,177.
	KeyFocus.Mark(GenBtn); GenBtn.Draw(L, Mx, My, NowMs);
	FMCButton DoneBtn; DoneBtn.X = HW - 4 - 150; DoneBtn.Y = 210; DoneBtn.W = 150; DoneBtn.H = 20; DoneBtn.Text = MCPlainText(MCLang(TEXT("gui.done"))); DoneBtn.bActive = bValid; // JBES:158-160,176.
	KeyFocus.Mark(DoneBtn); DoneBtn.Draw(L, Mx, My, NowMs);
	FMCButton CancelBtn; CancelBtn.X = HW + 4; CancelBtn.Y = 210; CancelBtn.W = 150; CancelBtn.H = 20; CancelBtn.Text = MCPlainText(MCLang(TEXT("gui.cancel"))); // JBES:161.
	KeyFocus.Mark(CancelBtn); CancelBtn.Draw(L, Mx, My, NowMs);
	// extractRenderState body (JBES:220-237). Note the vanilla swap at :230-233: the SELECTION label sits above placementPriorityEdit and the PLACEMENT label above selectionPriorityEdit.
	auto Label = [&](const TCHAR* Key, int32 X, int32 Y) { L.String(MCPlainText(MCLang(Key)), X, Y, -6250336); };
	Label(TEXT("jigsaw_block.pool"), HW - 153, 10); PoolEdit.Draw(L, NowMs); // JBES:222-223.
	Label(TEXT("jigsaw_block.name"), HW - 153, 45); NameEdit.Draw(L, NowMs); // JBES:224-225.
	Label(TEXT("jigsaw_block.target"), HW - 153, 80); TargetEdit.Draw(L, NowMs); // JBES:226-227.
	Label(TEXT("jigsaw_block.final_state"), HW - 153, 115); FinalStateEdit.Draw(L, NowMs); // JBES:228-229.
	Label(TEXT("jigsaw_block.selection_priority"), HW - 153, 150); PlacementPriorityEdit.Draw(L, NowMs); // JBES:230-231 (vanilla swap).
	Label(TEXT("jigsaw_block.placement_priority"), HW - 50, 150); SelectionPriorityEdit.Draw(L, NowMs); // JBES:232-233 (vanilla swap).
	// Priority-edit tooltips while hovered (JBES:118 setTooltip(SELECTION_PRIORITY_TOOLTIP) = translatable("jigsaw_block.selection_priority.tooltip") (:31);
	// JBES:123 setTooltip(PLACEMENT_PRIORITY_TOOLTIP) = translatable("jigsaw_block.placement_priority.tooltip") (:29)). The tooltip belongs to the widget, not the
	// swapped label: the LEFT box (HW-153, JBES:115) is selectionPriorityEdit, the right one (HW-50, JBES:120) is placementPriorityEdit. Inline pattern as MCStatsScreen.cpp:235.
	if (Mx >= HW - 153 && My >= 160 && Mx < HW - 55 && My < 180) MCTooltip_Draw(L, GuiW, GuiH, Mx, My, TArray<FMCRichText>{ MCPlainText(MCLang(TEXT("jigsaw_block.selection_priority.tooltip"))) }, FString(), 0);
	else if (Mx >= HW - 50 && My >= 160 && Mx < HW + 48 && My < 180) MCTooltip_Draw(L, GuiW, GuiH, Mx, My, TArray<FMCRichText>{ MCPlainText(MCLang(TEXT("jigsaw_block.placement_priority.tooltip"))) }, FString(), 0);
	if (bJointVertical) Label(TEXT("jigsaw_block.joint_label"), HW + 53, 150); // JBES:234-236.
}

FMCJigsawBlockScreen::EHit FMCJigsawBlockScreen::Hit(int32 GuiW, double Mx, double My) const
{
	const int32 HW = GuiW / 2;
	auto In = [&](int32 X, int32 Y, int32 W2) { return Mx >= X && My >= Y && Mx < X + W2 && My < Y + 20; }; // areCoordinatesInRectangle (AW:321-323).
	const bool bValid = IsValidIdentifier(NameEdit.Value) && IsValidIdentifier(TargetEdit.Value) && IsValidIdentifier(PoolEdit.Value); // updateValidity (JBES:174-178).
	// children in init order (JBES:96-161): the edit boxes are added first (:100-124), then the renderables (:126-161); isActive = visible && active (AW:232-235).
	if (In(HW - 153, 20, 300)) return EHit::PoolBox;      // JBES:96-100.
	if (In(HW - 153, 55, 300)) return EHit::NameBox;      // JBES:101-105.
	if (In(HW - 153, 90, 300)) return EHit::TargetBox;    // JBES:106-110.
	if (In(HW - 153, 125, 300)) return EHit::FinalStateBox; // JBES:111-114.
	if (In(HW - 153, 160, 98)) return EHit::SelectionBox; // JBES:115-119.
	if (In(HW - 50, 160, 98)) return EHit::PlacementBox;  // JBES:120-124.
	if (bJointVertical && In(HW + 54, 160, 100)) return EHit::Joint; // JBES:126-134: active and visible only when vertical.
	if (In(HW - 154, 185, 100)) return EHit::Slider;      // JBES:135-149.
	if (In(HW - 50, 185, 100)) return EHit::KeepJigsaws;  // JBES:150-153.
	if (bValid && In(HW + 54, 185, 100)) return EHit::Generate; // JBES:154-157,177.
	if (bValid && In(HW - 4 - 150, 210, 150)) return EHit::Done; // JBES:158-160,176.
	if (In(HW + 4, 210, 150)) return EHit::Cancel;        // JBES:161.
	return EHit::None;
}

FMCEditBox* FMCJigsawBlockScreen::Box(EHit H)
{
	switch (H)
	{
	case EHit::PoolBox: return &PoolEdit;
	case EHit::NameBox: return &NameEdit;
	case EHit::TargetBox: return &TargetEdit;
	case EHit::FinalStateBox: return &FinalStateEdit;
	case EHit::SelectionBox: return &SelectionPriorityEdit;
	case EHit::PlacementBox: return &PlacementPriorityEdit;
	default: return nullptr;
	}
}

void FMCJigsawBlockScreen::WriteSet(FMCWriter& W, const FIntVector& Pos, const FString& Name, const FString& Target, const FString& Pool, const FString& FinalState,
	EMCJointType Joint, int32 SelectionPriority, int32 PlacementPriority)
{
	// ServerboundSetJigsawBlockPacket.write (SJB:55-64); the identifiers come from Identifier.parse of the edit values (JBES:66-68).
	W.WriteLong(MCStructPackBlockPos(Pos.X, Pos.Y, Pos.Z)); // writeBlockPos (SJB:56; FBB:305-307).
	W.WriteUtf(MCIdentifierToString(Name));   // writeIdentifier = writeUtf(identifier.toString()) (SJB:57; FBB:494-497; Identifier.java:125-127).
	W.WriteUtf(MCIdentifierToString(Target)); // (:58).
	W.WriteUtf(MCIdentifierToString(Pool));   // (:59).
	W.WriteUtf(FinalState);                   // writeUtf (:60).
	W.WriteUtf(Joint == EMCJointType::Aligned ? TEXT("aligned") : TEXT("rollable")); // joint.getSerializedName() (SJB:61; JBE:154-168).
	W.WriteVarInt(SelectionPriority);         // (:62).
	W.WriteVarInt(PlacementPriority);         // (:63).
}

void FMCJigsawBlockScreen::WriteGenerate(FMCWriter& W, const FIntVector& Pos, int32 Levels, bool bKeepJigsaws)
{
	// ServerboundJigsawGeneratePacket.write (SJG:29-33); sendGenerate (JBES:85-87).
	W.WriteLong(MCStructPackBlockPos(Pos.X, Pos.Y, Pos.Z)); // writeBlockPos (SJG:30).
	W.WriteVarInt(Levels);                                  // writeVarInt (:31).
	W.WriteBool(bKeepJigsaws);                              // writeBoolean (:32).
}