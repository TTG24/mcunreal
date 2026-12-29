// MCStructureScreens.h — Q146: StructureBlockEditScreen.java (SBES) and JigsawBlockEditScreen.java (JBES),
// c264/net/minecraft/client/gui/screens/inventory/; packets ServerboundSetStructureBlockPacket (SSB),
// ServerboundSetJigsawBlockPacket (SJB) and ServerboundJigsawGeneratePacket (SJG), m264/net/minecraft/network/protocol/game/.
// Block entity data: StructureBlockEntity (SBE) and JigsawBlockEntity (JBE), m264/net/minecraft/world/level/block/entity/.
#pragma once

#include "CoreMinimal.h"
#include "Gui/MCGuiOps.h"
#include "Gui/MCWidgets.h"
#include "Gui/MCEditBox.h"
#include "Net/MCBuffer.h"

// StructureMode.java:9-12: order = NBT LEGACY_CODEC (Enum::toString, ExtraCodecs.java:639-647) and wire writeEnum ordinal (FBB:380-382).
enum class EMCStructureMode : uint8 { Save = 0, Load = 1, Corner = 2, Data = 3 };
// SBE.UpdateType (:535-539): wire writeEnum ordinal (FBB:380-382).
enum class EMCStructureUpdate : uint8 { UpdateData = 0, SaveArea = 1, LoadArea = 2, ScanArea = 3 };
// Mirror.java:11-13: NBT LEGACY_CODEC name and wire writeEnum ordinal.
enum class EMCStructureMirror : uint8 { None = 0, LeftRight = 1, FrontBack = 2 };
// Rotation.java:17-20: wire Rotation.STREAM_CODEC writes getIndex as a byte (Rotation.java:23); NBT LEGACY_CODEC uses the uppercase name.
enum class EMCStructureRotation : uint8 { None = 0, Clockwise90 = 1, Clockwise180 = 2, Counterclockwise90 = 3 };
// JBE.JointType (:154-156): NBT store and wire use the lowercase serializedName (:158-168).
enum class EMCJointType : uint8 { Rollable = 0, Aligned = 1 };

struct FMCStructureBlockScreen
{
	int32 BlockX = 0, BlockY = 0, BlockZ = 0; // block pos the packet carries (SBES:355 structure.getBlockPos()).
	EMCStructureMode Mode = EMCStructureMode::Data; // structure.mode; NBT default DATA (SBE:119).
	int32 OffsetX = 0, OffsetY = 1, OffsetZ = 0;    // structurePos: DEFAULT_POS (0,1,0) (SBE:47), clamped -48..48 on load (:109-111).
	int32 SizeX = 0, SizeY = 0, SizeZ = 0;          // structureSize: DEFAULT_SIZE zero (SBE:48), clamped 0..48 on load (:113-115).
	EMCStructureMirror Mirror = EMCStructureMirror::None;       // SBE:118 default NONE.
	EMCStructureRotation Rotation = EMCStructureRotation::None; // SBE:117 default NONE.
	bool bIgnoreEntities = true, bStrict = false, bShowAir = false, bShowBoundingBox = true; // SBE:51-55 defaults, loaded :120-124.
	float Integrity = 1.0f; // SBE:56,125.
	int64 Seed = 0;         // SBE:57,126.
	// Initial values taken in init (SBES:99-105), restored by onCancel (:84-93).
	EMCStructureMirror InitialMirror = EMCStructureMirror::None;
	EMCStructureRotation InitialRotation = EMCStructureRotation::None;
	EMCStructureMode InitialMode = EMCStructureMode::Data;
	bool InitialEntityIgnoring = true, InitialStrict = false, InitialShowAir = false, InitialShowBoundingBox = true;
	// Cycle-button state.
	int32 ModeIndex = -1;   // index of Mode in DEFAULT_MODES [Save, Load, Corner]; DATA is not in the list -> -1 (SBES:38-40,119-122; CycleButton.java:137-138).
	int32 MirrorIndex = 0;  // index of Mirror in Mirror.values() (SBES:143-148; CycleButton.java:137-138).
	bool bIncludeEntities = true; // includeEntities cycle shows !isIgnoreEntities (SBES:134-137).
	// Edit boxes (SBES:175-223); values set in Open, geometry set by Draw (it depends on the screen width); sendToServer parses them (:342-373).
	FMCEditBox NameEdit, PosXEdit, PosYEdit, PosZEdit, SizeXEdit, SizeYEdit, SizeZEdit, IntegrityEdit, SeedEdit, DataEdit;

	static FMCStructureBlockScreen Open(const FNbtTag& Nbt, const FIntVector& Pos); // SBE.loadAdditional (:104-128) + SBES.init values (:96-226).
	void Draw(FMCGuiList& L, int32 GuiW, int32 GuiH, int32 Mx, int32 My, double NowMs); // non-const: sets the edit-box geometry from GuiW (SBES:175-223).
	enum class EHit { None, Done, Cancel, SaveLoad, Mode, Detect, Strict, IncludeEntities, Mirror, ShowAir, ShowBoundingBox, Rot0, Rot90, Rot180, Rot270, NameBox, PosXBox, PosYBox, PosZBox, SizeXBox, SizeYBox, SizeZBox, IntegrityBox, SeedBox, DataBox };
	EHit Hit(int32 GuiW, double Mx, double My) const; // children in init order (SBES:97-223); isActive = visible && active (AW:232-235).
	FMCEditBox* Box(EHit H); // the edit box behind a box hit, null otherwise; the caller forwards FMCEditBox::Click/Char/Key to it.
	// sendToServer parsers (SBES:375-397).
	static int32 ParseCoordinate(const FString& V); // Integer.parseInt, else 0 (SBES:391-397).
	static int64 ParseSeed(const FString& V);       // Long.valueOf, else 0 (SBES:375-381).
	static float ParseIntegrity(const FString& V);  // Float.valueOf, else 1.0 (SBES:383-389).
	// Click on a widget: returns the EMCStructureUpdate to send and close for (Done/Save/Load/Detect), -1 when no packet (SBES:78-82,106-174).
	int32 Click(EHit H, int32 Delta = 1); // Delta: the step of the cycle buttons, -1 with shift (AbstractCycleButton.java:59-66)
	FMCKeyHighlight KeyFocus; // the button Tab or an arrow stands on
	static bool Cycles(EHit H); // a cycle button: takes the wheel (AbstractCycleButton.java:81-90)
	void SyncFocus(EHit F); // setFocused on the edit boxes: only the focused one is (ContainerEventHandler.java:47-51)
	void Cancel(); // onCancel (SBES:84-93): restore the initial values, then the caller closes.
	int32 Confirm() const { return (int32)EMCStructureUpdate::UpdateData; } // keyPressed confirmation (SBES:404-414) -> onDone sends UPDATE_DATA.
	// ServerboundSetStructureBlockPacket.write (SSB:93-127).
	static void Write(FMCWriter& W, const FIntVector& Pos, EMCStructureUpdate UpdateType, EMCStructureMode Mode, const FString& Name,
		const FIntVector& Offset, const FIntVector& Size, EMCStructureMirror Mirror, EMCStructureRotation Rotation, const FString& Data,
		bool bIgnoreEntities, bool bStrict, bool bShowAir, bool bShowBoundingBox, float Integrity, int64 Seed);
};

struct FMCJigsawBlockScreen
{
	int32 BlockX = 0, BlockY = 0, BlockZ = 0;
	FString Pool = TEXT("minecraft:empty");     // pool identifier string; Pools.EMPTY (JBE:44,127).
	FString Name = TEXT("minecraft:empty");     // JBE:42,125 EMPTY_ID.
	FString Target = TEXT("minecraft:empty");   // JBE:43,126.
	FString FinalState = TEXT("minecraft:air"); // DEFAULT_FINAL_STATE (JBE:41,46,128).
	EMCJointType Joint = EMCJointType::Rollable; // field default ROLLABLE (JBE:45).
	int32 SelectionPriority = 0, PlacementPriority = 0; // JBE:47-48,130-131 default 0.
	int32 JointIndex = 0;   // index of Joint in JointType.values() (JBES:126-131; CycleButton.java:137-138).
	int32 KeepIndex = 0;    // index of bKeepJigsaws in [true, false] (JBES:150-153; CycleButton.java:17,137-138).
	int32 Levels = 0;       // slider state (JBES:39).
	bool bKeepJigsaws = true; // JBES:40.
	bool bJointVertical = true; // JigsawBlock.getFrontFacing(state).getAxis().isVertical() (JBES:132,234); the caller derives it from the block state, which Open does not receive.
	FMCEditBox PoolEdit, NameEdit, TargetEdit, FinalStateEdit, SelectionPriorityEdit, PlacementPriorityEdit; // values in Open, geometry in Draw (JBES:96-124).
	FMCSlider LevelsSlider; // AbstractSliderButton (JBES:135-149), message "Levels: %s" set by Draw.

	static FMCJigsawBlockScreen Open(const FNbtTag& Nbt, const FIntVector& Pos, bool bFrontFacingVertical); // JBE.loadAdditional (:123-132) + JBES.init values (:95-163).
	void Draw(FMCGuiList& L, int32 GuiW, int32 GuiH, int32 Mx, int32 My, double NowMs); // non-const: sets the edit-box geometry from GuiW (JBES:96-124).
	enum class EHit { None, Done, Cancel, Joint, Slider, KeepJigsaws, Generate, PoolBox, NameBox, TargetBox, FinalStateBox, SelectionBox, PlacementBox };
	EHit Hit(int32 GuiW, double Mx, double My) const; // children in init order (JBES:96-161).
	FMCEditBox* Box(EHit H);
	FMCSlider* Slider() { return &LevelsSlider; }
	// Click: returns a bitmask of packets to send — 1 = ServerboundSetJigsawBlockPacket, 2 = ServerboundJigsawGeneratePacket.
	// Done = 1 (onDone JBES:51-54), Generate = 3 (onDone() then sendGenerate(), JBES:154-157), others 0.
	int32 Click(EHit H, int32 Delta = 1); // Delta: the step of the cycle buttons, -1 with shift (AbstractCycleButton.java:59-66)
	FMCKeyHighlight KeyFocus; // the button Tab or an arrow stands on
	static bool Cycles(EHit H); // a cycle button: takes the wheel (AbstractCycleButton.java:81-90)
	void SyncFocus(EHit F); // setFocused on the edit boxes: only the focused one is (ContainerEventHandler.java:47-51)
	void ApplySlider(); // applyValue (JBES:146-148): levels = Mth.floor(Mth.clampedLerp(value, 0.0, 20.0)); the caller calls it after Slider Click/Drag.
	int32 Confirm() const; // keyPressed confirmation (JBES:207-217): onDone only while the done button is active.
	static bool IsValidIdentifier(const FString& S); // isValidIdentifier (JBES:170-172) = Identifier.tryBySeparator != null (Identifier.java:75-90).
	// ServerboundSetJigsawBlockPacket.write (SJB:55-64). Identifiers written as Identifier.toString() "namespace:path" (Identifier.java:125-127), parsed as in sendToServer (JBES:66-68).
	static void WriteSet(FMCWriter& W, const FIntVector& Pos, const FString& Name, const FString& Target, const FString& Pool, const FString& FinalState,
		EMCJointType Joint, int32 SelectionPriority, int32 PlacementPriority);
	// ServerboundJigsawGeneratePacket.write (SJG:29-33).
	static void WriteGenerate(FMCWriter& W, const FIntVector& Pos, int32 Levels, bool bKeepJigsaws);
};