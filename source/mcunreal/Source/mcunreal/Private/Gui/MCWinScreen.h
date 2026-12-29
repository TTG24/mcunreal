// MCWinScreen.h — WinScreen.java (c264/net/minecraft/client/gui/screens/WinScreen.java, 26.4): the post-dragon credits scroll.
// Poem (texts/end.txt) + credits (texts/credits.json) + postcredits (texts/postcredits.txt) scroll upward; space or a control
// key speeds the scroll up, up-arrow reverses it. Drawn into FMCGuiList like every other overlay.
#pragma once

#include "CoreMinimal.h"
#include "Gui/MCGuiOps.h"

struct FMCWinScreen
{
	// Constructor (:61-73): poem -> unmodifiedScrollSpeed 0.5 (:68), else 0.75 (:66); direction 1 (:71), scrollSpeed = unmodified (:72).
	// init() (:131-147): poem file, credits file, postcredits file (paths as parameters, the files live with the other data
	// under Content/MCUnreal/Data like MCEnvironment.cpp:55); totalScrollLength = lines.size() * 12 (:145).
	// PlayerName replaces PLAYERNAME in the poem (:168, minecraft.getUser().getName()).
	bool Open(bool bInPoem, const FString& EndPoemPath, const FString& CreditsPath, const FString& PostCreditsPath, const FString& PlayerName);
	// tick() (:82-89): scroll > totalScrollLength + height + height + 24 -> finished (respawn :126-128 runs onFinished);
	// the scroll itself advances in extractRenderState (:249) scroll = max(0, scroll + partialTicks * scrollSpeed).
	void Tick(double PartialTicks, double Height);
	// extractBackground (:287-297), extractVignette (:282-284), extractRenderState (:246-280), extractMenuBackground (:300-303).
	void Draw(double Width, double Height, FMCGuiList& L);
	// keyPressed (:92-103) on bPressed, keyReleased (:106-119) otherwise. Key codes are Java's InputConstants values:
	// KEY_UP 82 (InputConstants.java:105), KEYCODE_SPACE 32 (:194), KEYCODE_LCONTROL 1073742048 (:192), KEYCODE_RCONTROL 1073742052 (:193).
	void Key(int32 KeyCode, bool bPressed);
	bool bFinished = false; // respawn() (:126-128): set when the scroll passed the end or the screen was closed (:122-124)

public:
	bool IsPauseScreen() const { return !bPoem; } // WinScreen.isPauseScreen
private:
	bool bPoem = false;                  // :47
	float Scroll = 0.0F;                 // :49
	float ScrollSpeed = 0.0F;            // :56
	float UnmodifiedScrollSpeed = 0.5F;  // :57
	int32 Direction = 1;                 // :58, :71
	bool bSpeedupActive = false;         // :54
	TArray<int32> SpeedupModifiers;      // :55 IntSet speedupModifiers
	int32 TotalScrollLength = 0;         // :53, :145
	TArray<FMCRichText> Lines;           // :50
	TArray<bool> Centered;               // :52 centeredLines IntSet, parallel to Lines
	bool bLogoEgg = false;               // LogoRenderer.java:23 showEasterEgg: nextFloat() < 1.0E-4 per instance
	float CalculateScrollSpeed();        // :75-79, SPEEDUP_FACTOR 5.0 (:42), SPEEDUP_FACTOR_FAST 15.0 (:43)
	void AddPoemFile(const FString& Path, const FString& UserName);   // :162-184
	void AddCreditsFile(const FString& Path);                          // :186-221
	void AddLine(const FMCRichText& Line, bool bCentered);             // addCreditsLine (:234-243) without the narration list
	void AddEmptyLine();                                               // :223-226 FormattedCharSequence.EMPTY
	void AddPoemLines(const FString& Line);                            // :228-232 font.split(component, 256)
};