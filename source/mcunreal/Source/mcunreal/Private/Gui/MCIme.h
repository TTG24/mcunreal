// MCIme.h: typing with an input method (Chinese, Japanese, Korean ...): IMEPreeditOverlay + TextInputManager of the 26.4 client over Unreal's ITextInputMethodSystem.
#pragma once

#include "CoreMinimal.h"
#include "Gui/MCGuiOps.h"

// A focused text box says where its cursor is, every frame it is drawn. True while a text is being composed: the box hides its cursor.
bool MCIme_At(const FMCGuiList& L, double CursorX, double TextY, int32 Height = 10);
void MCIme_Listen(); // once: the text messages of the window. Characters of keys that the controller binds wait for MCIme_TypedChar, all others go to the open screen at once
TCHAR MCIme_TypedChar(TCHAR Base, TCHAR Shifted, bool bShift); // the character of the key whose plain character is Base, in the keyboard layout of the player and with Shift, Caps Lock and AltGr as held; Base/Shifted when the key is not really down (test commands)
void MCIme_Overlay(FMCGuiList& Out, const FMCGuiList& For, int32 GuiW, int32 GuiH, double WindowPerGui); // the composed text over the finished screen "For"
