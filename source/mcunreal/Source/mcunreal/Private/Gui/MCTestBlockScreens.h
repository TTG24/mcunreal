// MCTestBlockScreens.h — Q184: TestBlockEditScreen.java (TBES) and TestInstanceBlockEditScreen.java (TIBES),
// c264/net/minecraft/client/gui/screens/inventory/; packets ServerboundSetTestBlockPacket (SSBT),
// ServerboundTestInstanceBlockActionPacket (STIBA) and ClientboundTestInstanceBlockStatus (CTIBS),
// m264/net/minecraft/network/protocol/game/. Block entity data: TestBlockEntity (TBE) and TestInstanceBlockEntity (TIBE),
// m264/net/minecraft/world/level/block/entity/. Style model: MCStructureScreens.h (Q146).
#pragma once

#include "CoreMinimal.h"
#include "Gui/MCGuiOps.h"
#include "Gui/MCWidgets.h"
#include "Gui/MCEditBox.h"
#include "Gui/MCStructureScreens.h" // EMCStructureRotation (Rotation.java:17-20), FMCJigsawBlockScreen::IsValidIdentifier (Identifier.tryParse)
#include "Net/MCBuffer.h"

// Packet ids counted from 0 in GameProtocols.java addPacket order (serverbound list :63-137, clientbound list :141-285).
// Serverbound check: SERVERBOUND_CUSTOM_CLICK_ACTION = 0x44 (GameProtocols.java:137, the 69th entry, 0-based index 68).
inline constexpr int32 MCPacketServerboundSetTestBlock = 0x3D;            // GameProtocols.java:130, 0-based index 61.
inline constexpr int32 MCPacketServerboundTestInstanceBlockAction = 0x41; // GameProtocols.java:134, 0-based index 65.
// Clientbound check: CLIENTBOUND_UPDATE_TAGS = 0x8A (GameProtocols.java:279, 0-based index 138); withBundlePacket(CLIENTBOUND_BUNDLE) at :141 consumes id 0.
inline constexpr int32 MCPacketClientboundTestInstanceBlockStatus = 0x82; // GameProtocols.java:271, 0-based index 130.

// TestBlockMode.java:11-14: id = wire VarInt (STREAM_CODEC = enumCodec(mode.id), :17) and NBT StringRepresentable lowercase name (:31-33).
enum class EMCTestBlockMode : uint8 { Start = 0, Log = 1, Fail = 2, Accept = 3 };
// STIBA.Action (:49-56): explicit ids, wire VarInt via enumCodec (STIBA:58-60).
enum class EMCTestInstanceAction : uint8 { Init = 0, Query = 1, Set = 2, Reset = 3, Save = 4, Export = 5, Run = 6 };

struct FMCTestBlockScreen
{
	int32 BlockX = 0, BlockY = 0, BlockZ = 0; // the pos the packet carries (TBES:29,78).
	EMCTestBlockMode Mode = EMCTestBlockMode::Fail; // TBE.loadAdditional orElse(FAIL) (TBE:41); the ctor takes it from the block (TBES:30).
	int32 ModeIndex = 2; // CycleButton index = MODES.indexOf(mode); MODES = values() (TBES:19,42-43; CycleButton.java:137-138).
	FMCEditBox MessageEdit; // TBES:36-39: MaxLength 128, hint test_block.message, value = message (TBE:42 default "", TBE:20).

	static FMCTestBlockScreen Open(const FNbtTag& Nbt, const FIntVector& Pos); // TBE.loadAdditional (:40-44) + TBES.init values (:35-49).
	void Draw(FMCGuiList& L, int32 GuiW, int32 GuiH, int32 Mx, int32 My, double NowMs); // non-const: sets the edit-box geometry from GuiW (TBES:36).
	enum class EHit { None, MessageBox, Mode, Done, Cancel };
	EHit Hit(int32 GuiW, double Mx, double My) const; // children in addRenderableWidget order (TBES:39-48); messageEdit active only outside START (TBES:91-94).
	FMCEditBox* Box(EHit H);
	// Click: returns the packet to send and close for — 1 = ServerboundSetTestBlockPacket (Done, TBES:76-80), -1 when no packet.
	// Done reads MessageEdit.Value as the message (TBES:77); the Mode cycle cycles and hides the edit box in START (TBES:91-94).
	int32 Click(EHit H, int32 Delta = 1); // Delta: the step of the cycle buttons, -1 with shift (AbstractCycleButton.java:59-66)
	FMCKeyHighlight KeyFocus; // the button Tab or an arrow stands on
	static bool Cycles(EHit H); // a cycle button: takes the wheel (AbstractCycleButton.java:81-90)
	// escape (41) closes: Screen.keyPressed -> onClose (TBES:82-85), the caller closes. messageEdit holds the initial focus (TBES:52-58) and gets the other keys.
	bool Key(int32 Vk, bool bShift, bool bCtrl, FString& Clipboard);
	void Char(TCHAR C); // charTyped on the focused edit box (EditBox.java:369-383).
	// ServerboundSetTestBlockPacket.write (SSBT:12-20).
	static void Write(FMCWriter& W, const FIntVector& Pos, EMCTestBlockMode Mode, const FString& Message);
};

struct FMCTestInstanceBlockScreen
{
	int32 BlockX = 0, BlockY = 0, BlockZ = 0; // the pos the packet carries (TIBES:184).
	FMCEditBox IdEdit, SizeXEdit, SizeYEdit, SizeZEdit; // TIBES:55-77: IdEdit MaxLength 128 hint test_instance_block.test_id (:55-56), size edits MaxLength 15 hints structure_block.size.x/y/z (:68-75).
	EMCStructureRotation Rotation = EMCStructureRotation::None; // TIBE default NONE (TIBE:67); the client shows data.rotation, getTestHolder is empty (TIBE:121-123).
	int32 RotationIndex = 0; // CycleButton index over Rotation.values() (TIBES:79-80; CycleButton.java:137-138).
	bool bIncludeEntities = true; // onOff initial value = !ignoreEntities (TIBES:85); ignore_entities default false (TIBE:67).
	bool bIncludeExport = false;  // includeExport = DevUtil.IS_RUNNING_IN_IDE (TIBES:52); false in the built client (DevUtil.java:7-31).
	// infoWidget (FittingMultiLineTextWidget TIBES:64, 316x72 at leftEdge,70): the description and its scroll state.
	FMCRichText Description;          // infoWidget message: invalid-id note (TIBES:163-170) or setStatus (TIBES:188-201).
	bool bHasError = false;           // blockEntity.errorMessage() present (TIBES:190-197); synced with the block entity, the caller sets it.
	FMCRichText Error;                // the errorMessage component, converted by the caller's Text function.
	double Scroll = 0;                // AbstractScrollArea scroll amount; Wheel/Drag below.
	int32 Focus = (int32)EHit::IdBox; // the focused box payload (EHit): a mouse click moves the focus to the clicked box (ContainerEventHandler.java:47-51 setFocused),
	                                  // the initial focus is idEdit, the first child (Screen.java:175-183 setInitialFocus; TIBES:55-63), as MCGameScreens.cpp:367 resets it on open.

	static FMCTestInstanceBlockScreen Open(const FNbtTag& Nbt, const FIntVector& Pos, const TFunctionRef<FMCRichText(const FNbtTag&)>& Text); // TIBE.loadAdditional (:159-163) + TIBES.init values (:50-112).
	void Draw(FMCGuiList& L, int32 GuiW, int32 GuiH, int32 Mx, int32 My, double NowMs); // non-const: sets the widget geometry from GuiW (TIBES:51-110).
	enum class EHit { None, IdBox, InfoBox, InfoScroll, SizeXBox, SizeYBox, SizeZBox, Rotation, IncludeEntities, Reset, Save, Export, Run, Done, Cancel };
	EHit Hit(int32 GuiW, double Mx, double My) const; // children in addRenderableWidget order (TIBES:63-110); save/export active per updateSaveState (TIBES:114-120).
	FMCEditBox* Box(EHit H);
	// widgetX/widgetSize/exactWidgetSize (TIBES:138-150), float math with (int) truncation; leftEdge = GuiW/2 - 158 (TIBES:51,139,155).
	static int32 WidgetX(int32 GuiW, int32 Index, int32 Count);
	static int32 WidgetSize(int32 Count);
	static float ExactWidgetSize(int32 Count);
	static int32 ParseSize(const FString& V); // parseSize (TIBES:207-213): clamp(Integer.parseInt, 1, 48), NumberFormatException -> 1.
	bool IdValid() const { return FMCJigsawBlockScreen::IsValidIdentifier(IdEdit.Value); } // Identifier.tryParse != null (TIBES:115,178).
	bool AllowSaving() const { return Rotation == EMCStructureRotation::None && IdValid(); } // updateSaveState (TIBES:114-120): save/export active.
	// updateTestInfo (TIBES:163-170) after the caller has sent INIT/QUERY through WriteAction: the invalid-id note; save state is derived in Draw/Hit.
	void UpdateTestInfo();
	// setStatus (TIBES:188-201): error prefix + "\n\n" when bHasError, then the status; a present size updates the size edits (setSize TIBES:132-136).
	void SetStatus(const FMCRichText& Status, bool bHasSize, int32 SX, int32 SY, int32 SZ);
	// Click: returns the EMCTestInstanceAction to send and close for — Reset/Save/Export/Run (TIBES:90-108) and Done = Set (onDone TIBES:172-175);
	// -1 when no packet (Cancel closes only TIBES:203-205, the cycles and the info widget). The cycles keep Rotation/bIncludeEntities for the next WriteAction.
	int32 Click(EHit H, int32 Delta = 1); // Delta: the step of the cycle buttons, -1 with shift (AbstractCycleButton.java:59-66)
	FMCKeyHighlight KeyFocus; // the button Tab or an arrow stands on
	static bool Cycles(EHit H); // a cycle button: takes the wheel (AbstractCycleButton.java:81-90)
	// escape (41) closes: Screen.keyPressed -> onClose (default, TIBES:203-205), the caller closes. The focused edit box takes the keys
	// (Screen.java:134-165 routes to the focused child; EditBox.java:285-357): idEdit by default, a size box after its click (ContainerEventHandler.java:47-51).
	// idEdit's responder updateTestInfo(false) (TIBES:62) — after a change the caller sends QUERY through WriteAction and calls UpdateTestInfo.
	void SyncFocus(); // the bFocused flags follow Focus (EditBox.java:558-569 via AbstractContainerEventHandler.java:25-37; MCGameRulesScreen.cpp:282-292 precedent).
	bool Key(int32 Vk, bool bShift, bool bCtrl, FString& Clipboard);
	void Char(TCHAR C); // charTyped on the focused edit box (EditBox.java:369-383).
	// The info widget scrolls like AbstractScrollArea (scrollRate 9, as MCServerNotices.cpp:52-63); over the box or its 6px bar.
	bool Wheel(int32 GuiW, double Mx, double My, double ScrollY);
	// ServerboundTestInstanceBlockActionPacket.write (STIBA:19-27): pos, action, Data. The convenience ctor fills Status.CLEARED and an empty error (STIBA:29-38).
	// TestId is written as Identifier.toString() "namespace:path" (Identifier.java:48-50,125-127), normalised here as MCStructureScreens.cpp:558.
	static void WriteAction(FMCWriter& W, const FIntVector& Pos, EMCTestInstanceAction Action, bool bHasTest, const FString& TestId,
		int32 SX, int32 SY, int32 SZ, EMCStructureRotation Rot, bool bIgnoreEntities);
	// ClientboundTestInstanceBlockStatus.read (CTIBS:14-20): status = one named-root NBT tag (ComponentSerialization.STREAM_CODEC, CTIBS:15;
	// the same read as MCBossBars.cpp:51), then optional size. The caller converts StatusTag with its Text function and calls SetStatus.
	static bool ReadStatus(FMCReader& R, FNbtTag& OutStatus, bool& bHasSize, FIntVector& OutSize);
};