// MCAdvancementScreen.h — Q42: advancement screen drawing. Port of c264/net/minecraft/client/gui/screens/advancements/
// (AdvancementsScreen.java, AdvancementTab.java, AdvancementTabType.java, AdvancementWidget.java, AdvancementWidgetType.java).
// Cites in MCAdvancementScreen.cpp.
#pragma once

#include "CoreMinimal.h"
#include "Gui/MCGuiOps.h"

struct FMCAdvNode
{
	FString Id, Parent;                 // advancement id / first visible parent id, "" = absent (AdvancementWidget.java:325-327, 120-126, 305-315)
	FMCRichText Title, Description;     // DisplayInfo title/description components (AdvancementWidget.java:60, 66-69)
	int32 IconItem = 0;                 // DisplayInfo icon (AdvancementWidget.java:76)
	int32 Type = 0;                     // AdvancementType id: 0 task, 1 challenge, 2 goal (AdvancementWidget.java:167; AdvancementType.java:14-16)
	float X = 0, Y = 0;                 // Mth.floor(node.x() * 28.0F), Mth.floor(node.y() * 27.0F) (AdvancementWidget.java:61-62)
	bool bDone = false, bHidden = false; // progress.isDone() / display.hidden() (AdvancementWidget.java:158, 294)
	float Percent = 0;                  // progress.getPercent(), 0 when progress null (AdvancementWidget.java:159)
	FString ProgressText;               // progress.getProgressText() "n/m", "" = null (AdvancementWidget.java:198; AdvancementProgress.java:128-140)
};

struct FMCAdvTab
{
	FString Root, Background;           // root advancement id (AdvancementTab.java:79-81); background texture path (AdvancementTab.java:183; ClientAsset.java:26-28)
	FMCRichText Title;                  // tab title component (AdvancementTab.java:27, 83-85)
	int32 IconItem = 0;                 // root display icon (AdvancementTab.java:55, 125-127)
	TArray<FMCAdvNode> Nodes;           // widgets in insertion order (AdvancementTab.java:29, 58, 214-219)
	double ScrollX = 0, ScrollY = 0;    // scrollX/scrollY (AdvancementTab.java:30-31)
	bool bCentered = false;             // centered flag (AdvancementTab.java:37, 129-135)
};

struct FMCAdvancementScreen
{
	TArray<FMCAdvTab> Tabs;             // LinkedHashMap<holder, tab> in tree order (AdvancementsScreen.java:49, 247-260)
	int32 Selected = -1;                // selectedTab index into Tabs, -1 = null (AdvancementsScreen.java:50, 293-295)
	float Fade = 0;                     // hover fade, AdvancementTab.fade updated per frame here in place of tick() (AdvancementTab.java:36, 87-110)
	int32 Hovered = -1;                 // this.hovered widget index into the selected tab's Nodes, -1 = null (AdvancementTab.java:38, 96, 107)
	bool bScrolling = false;            // isScrolling: first mouseDragged event only marks the drag start (AdvancementsScreen.java:51, 171-175); no release hook in the card API, so it is never reset
	bool bClosed = false;               // footer Done button clicked (AdvancementsScreen.java:76 -> onClose :89-91), set by HitTab on the controller's click path (MCUnrealPlayerController.cpp:1668); consumed by FMCHud::Draw (MCHud.cpp)

	void Draw(FMCGuiList& L, int32 GuiW, int32 GuiH, int32 MouseX, int32 MouseY); // extractRenderState (AdvancementsScreen.java:145-162)
	void Tick(int32 GuiW, int32 GuiH, int32 MouseX, int32 MouseY); // tick() -> selectedTab.tick (AdvancementsScreen.java:103-110, AdvancementTab.java:87-110)
	int32 HitTab(int32 GuiW, int32 GuiH, int32 MouseX, int32 MouseY);             // mouseClicked: footer Done hit flags bClosed, then the left-button tab loop (AdvancementsScreen.java:113-127); -1 = no tab
	void Drag(double DX, double DY);    // mouseDragged -> selectedTab.scroll (AdvancementsScreen.java:165-178)
	void Wheel(double ScrollX, double ScrollY); // mouseScrolled -> selectedTab.scroll(-scrollX * 16, scrollY * 16) (AdvancementsScreen.java:187-194)
};