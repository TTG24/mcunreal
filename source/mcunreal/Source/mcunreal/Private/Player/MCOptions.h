#pragma once
#include "CoreMinimal.h"
#include "Templates/Function.h"
#include "InputCoreTypes.h" // Q365b: FKey / EKeys for MCBoundKey

// Q138: game options ported from CL/Options.java (S/c264/net/minecraft/client/Options.java).
// Option values that already existed in P before this card (left as they are; GMCOptions is the new store):
//   fov             cvar mc.fov default 70 (Player/MCUnrealPlayerController.cpp:103, used :1657, :1683)
//   sensitivity     cvar mc.sensitivity default 0.5 (Player/MCUnrealPlayerController.cpp:104, used :1634)
//   render distance cvar mc.renderdistance default 12, clamp 2..32 (Net/MCConnection.cpp:1111-1112)
//   gui scale       cvar mc.gui.scale default 0 = auto (Player/MCUnrealPlayerController.cpp:262-265, Gui/MCGuiDraw.cpp:346)
//   view bobbing    cvar mc.bobview read at Player/MCActions.cpp:419-420 (Java key options.viewBobbing, Options.java:616)
//   sounds          no volume sliders existed in P before this card (sound events only, no soundCategory_ handling)
//   blur            no menu background blur existed in P before this card (no menu_background_blurriness handling)
struct FMCOption {
	FString Key;     // options.txt process name, e.g. "mouseSensitivity" (Options.java:1616)
	FString Caption; // OptionInstance caption key, e.g. "options.sensitivity" (Options.java:102); "" for plain fields
	enum EType { Bool, Int, Float, Enum, String };
	EType Type = Bool; // storage kind used by Load/Save (the card struct lists the enum; a member is needed to carry it)
	double Value = 0.0;    // current value as stored in options.txt: Bool 0/1, Enum = index, String index into EnumKeys
	double Default = 0.0;
	double Min = 0.0, Max = 0.0; // stored (file) range; IntRange/Codec bounds of the Java option
	TArray<FString> EnumKeys;   // stored names for Enum/String ("" for Int-stored LEGACY_CODEC enums: caption keys live here)
	TFunction<FString(double)> Text; // value label exactly as the OptionInstance caption functions build it
};
struct FMCKeyMapping { FString Name, Category, DefaultKey, Key; }; // Name = KeyMapping.getName ("key.forward", Options.java:656); line "key_<Name>" (:1670); DefaultKey/Key = InputConstants key names

struct FMCOptions {
	TArray<FMCOption> List;     // options.txt order: processDumpedOptions then processOptions (Options.java:1592-1593), soundCategory_ and modelPart_ appended (:1681-1691)
	TArray<FMCKeyMapping> Keys; // keyMappings array in Java order (Options.java:762-802), written as key_<name> lines (:1668-1679)
	TMap<FString, FString> Strings; // String-typed option values (lang, lastServer, soundDevice, resourcePacks, tutorialStep)
	int32 KeysLineAfter = 0;    // List items [0, KeysLineAfter) are written before the key_ lines, the rest (soundCategory_, modelPart_) after
	bool bApplyingGraphicsPreset = false; // Options.java:165 isApplyingGraphicsPreset: true while the graphicsPreset onSet (Options.java:1063-1067) writes the table, suppressing setGraphicsPresetToCustom (:1433-1440)
	FMCOption* Find(const FString& Key);
	FMCKeyMapping* FindKey(const FString& Name);
	double Get(const FString& Key) const; // 0.0 when the key is unknown
	void Set(const FString& Key, double V); // clamped to Min..Max like the Java codec ranges
	void Load(const FString& File);
	void Save(const FString& File) const;
	FMCOptions();
};
extern FMCOptions GMCOptions;
// Q365b: the reverse of MCMCInputNameForKey (MCUnrealPlayerController.cpp) — the Unreal key the named
// binding currently holds (GMCOptions.FindKey(OptionName)->Key); EKeys::Invalid for key.keyboard.unknown
// (KeyMapping.isDown never matches unknown, KeyMapping.java:118-120) and for unregistered names.
FKey MCBoundKey(const TCHAR* OptionName);
FIntVector MCOptions_FullscreenMode(); // options.txt fullscreenResolution: width, height, refresh rate; zero = none
bool MCBoundKeyKnown(const FString& KeyName); // InputConstants.getKey finds this name
// OR of the enabled modelPart_* masks (Options.buildPlayerInformation :1910-1915, PlayerModelPart.java:8-14); default all shown = 127 (:358).
bool MCOptions_WheelCycles(); // Scroll to Change Settings: the wheel turns the cycle button under the mouse as in Java; off, it only scrolls
int32 MCModelPartsMask();
bool MCOptions_WheelCycles(); // Scroll to Change Settings: the wheel turns the cycle button under the mouse as Java does it; off, it only scrolls
bool MCOptions_Potato(); // the preset Potato is chosen: do without what costs memory or time
