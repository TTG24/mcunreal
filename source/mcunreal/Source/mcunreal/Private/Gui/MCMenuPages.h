// MCMenuPages.h: what only one kind of container page has: its flames and arrows, its buttons, its lists. MCScreen asks them, MCScreenWidget draws them.
#pragma once
#include "CoreMinimal.h"
#include "Gui/MCGuiOps.h"
#include "Gui/MCHudState.h"

struct FMCPageDraw // the list to draw into, with places counted from the corner of the page
{
	FMCGuiList& L; int32 X, Y, Mx, My, Scale; float Partial;
	bool On(int32 PX, int32 PY, int32 W, int32 H) const { return Mx >= X + PX && Mx < X + PX + W && My >= Y + PY && My < Y + PY + H; }
	void Sprite(const FString& Name, int32 PX, int32 PY, int32 W, int32 H) const { L.Sprite(TEXT("container/") + Name, X + PX, Y + PY, W, H); }
	void Right(const FString& Name, int32 PX, int32 PY, int32 W, int32 H, int32 Shown, int32 From = 0) const { if (Shown > 0) L.SpriteRegion(TEXT("container/") + Name, W, H, From, 0, X + PX + From, Y + PY, Shown, H); } // a bar that is only partly there: it grows to the right,
	void Down(const FString& Name, int32 PX, int32 PY, int32 W, int32 H, int32 Shown) const { if (Shown > 0) L.SpriteRegion(TEXT("container/") + Name, W, H, 0, 0, X + PX, Y + PY, W, Shown); }                          // down,
	void Up(const FString& Name, int32 PX, int32 PY, int32 W, int32 H, int32 Shown) const { if (Shown > 0) L.SpriteRegion(TEXT("container/") + Name, W, H, 0, H - Shown, X + PX, Y + PY + H - Shown, W, Shown); }          // or up
	void Text(const FMCRichText& T, int32 PX, int32 PY, int32 Color = -12566464) const { L.String(T, X + PX, Y + PY, Color, false); }
	void Tip(const FString& Words, int32 Width = 170) const; void Tip(const FMCHudState::FSlot& Stack) const;
};
struct FMCMenuPage
{
	virtual ~FMCMenuPage() = default;
	virtual void Tick() {}
	virtual void Under(const FMCPageDraw&) {}                          // on the picture, below the items
	virtual void Over(const FMCPageDraw&) {}                           // above all: what it says about its own parts
	virtual int32 At(int32 PX, int32 PY) const { return -1; }          // its button at that place of the page
	virtual void Press(int32 Button) {}
	virtual bool Again() { return false; }                             // the key that repeats the last choice
	virtual void Wheel(int32 PX, int32 PY, int32 Down) {}
	virtual void Clicking(int32 Slot, int32 Button, int32 Input) {}    // before a slot takes the click
	virtual bool Off(int32 Slot) const { return false; }               // it has no such slot just now
	virtual bool Blocked(int32 Slot) const { return false; }           // drawn by the page itself
	virtual FString Empty(int32 Slot) const { return FString(); }      // what an empty slot is for
};
TSharedPtr<FMCMenuPage> MCMenu_PageFor(uint8 Kind); // null: only slots
int32 MCMenu_Data(int32 Id, int32 Unknown = 0);     // a number that the server sent for the open container
bool MCMenu_Filled(int32 Slot);
int32 MCDye_Of(const FString& Name);                // "light_blue" -> 3, -1: no colour
void MCMenu_DrawStack(FMCGuiList& L, const FMCHudState::FSlot& S, int32 X, int32 Y, const FString& Count = FString(), int32 Seed = 0, bool bInUse = false, bool bCarried = false, const struct FMCItemPop* Pop = nullptr); // the item with its number, bar and cooldown; Pop: it jumps
void MCMenu_DrawPlayer(FMCGuiList& L, struct FMCPortrait& Shot, const FIntRect& At, int32 Scale, float Size);
