// Text components to styled runs: NBT chat components (CM/network/chat) and legacy §-coded strings (StringDecomposer) become FMCRichText runs.
#pragma once

#include "CoreMinimal.h"
#include "Gui/MCGuiOps.h"

struct FNbtTag;

// TextColor.parseColor (TextColor.java:118-132): named colour (TextColor.java:20-35) or "#rrggbb" hex in [0, 16777215]; false = invalid (codec error, field stays unset). Out = RGB, alpha-free.
bool MCTextColorParse(const FString& Color, int32& OutRgb);

// A Component NBT tag (ComponentSerialization.java:93-113 wire shape) to runs. Translate resolves a key through the lang table, falling back to Fallback (TranslatableContents.decompose():93 getOrDefault).
FMCRichText MCRichText_FromNbt(const FNbtTag& Tag, TFunctionRef<FString(const FString& Key, const FString& Fallback)> Translate);

// Legacy section-sign string to runs, styled as StringDecomposer.iterateFormatted (StringDecomposer.java:83-125) with Base as both current and reset style.
FMCRichText MCRichText_FromLegacy(const FString& S, const FMCTextRun& Base);

// ObjectContents.java:33-49: the object contents to the text the client shows. False when Contents carries no object fields
// (no "object" discriminator string, no "player", no "sprite"). Otherwise Out holds the run text and bResolved says which:
// true = the object validated, Out = the '\uFFFC' placeholder run "\uFFFCA|<atlas>|<sprite>" (AtlasSprite.java:11-16, atlas
// optional default minecraft:blocks) or "\uFFFCP|<uuid hex>|<hat>" (PlayerSprite.java:10-13, hat optional default true);
// false = validation failed, Out = the defaultFallback text (AtlasSprite.java:33-36, PlayerSprite.java:21-23), empty for an
// unknown discriminator. A present "fallback" component (ObjectContents.java:22) is the caller's to visit instead when !bResolved.
bool MCRichText_ObjectContents(const FNbtTag& Contents, FString& Out, bool& bResolved);

// KeybindContents.getNestedComponent (KeybindContents.java:25-31) through the resolver set at Minecraft.java:447: a known key mapping shows its bound key's display name (KeyMapping.java:153-155,178-180), an unknown name Component.translatable(name) (KeyMapping.java:155).
FMCRichText MCRichText_Keybind(const FString& Name, TFunctionRef<FString(const FString&, const FString&)> Translate);

// FormattedBidiReorder.reorder: Fn(code point, index of its style in the written text) for every character of a line in the order it is drawn, Arabic letters joined. Only needed when MCText_NeedsBidi.
bool MCText_NeedsBidi(const FString& S);
void MCText_VisualOrder(const FString& Logical, TFunctionRef<void(uint32, int32)> Fn);
FMCRichText MCText_Visual(const FMCRichText& T); // one line as it is drawn, for text in the world; T itself without right-to-left characters
