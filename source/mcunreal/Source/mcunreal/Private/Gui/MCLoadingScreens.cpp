#include "Gui/MCLoadingScreens.h"
#include "Render/MCPrepareShaders.h"
#include "Gui/MCGuiDraw.h" // MCGui_Split
#include "World/MCBlockFx.h" // Q309: MCBlockFx::MCGui_EndPortal, the END_PORTAL pipeline background

void MCLoading_DrawChunks(FMCGuiList& L, const int32 XCenter, const int32 YCenter, const FMCChunkStatusView& View)
{
	const int32 Width = 2;                                  // size + margin, size 2 margin 0 (LLS:103,129)
	const int32 Diameter = View.Radius * 2 + 1;             // diameter = radius * 2 + 1 (LLS:130)
	const int32 TotalWidth = Diameter * Width;              // totalWidth = diameter * width - margin, margin 0 (LLS:131)
	const int32 XStart = XCenter - TotalWidth / 2;          // :132 int division
	const int32 YStart = YCenter - TotalWidth / 2;          // :133
	// showCenter false (:103): the center fill at :134-137 is skipped.
	for (int32 X = 0; X < Diameter; X++)
	{
		for (int32 Z = 0; Z < Diameter; Z++)
		{
			const int32 CellX = XStart + X * Width;          // xCellStart (LLS:142)
			const int32 CellY = YStart + Z * Width;          // yCellStart (LLS:143)
			// get(x, z) (LLS:141); null cells read as the COLORS default 0 (LLS:37), stored here as -1.
			const int32 StatusId = View.Status.Num() == Diameter * Diameter && View.Diameter == Diameter ? View.Status[X * Diameter + Z] : -1;
			L.Fill(CellX, CellY, CellX + 2, CellY + 2, MCLoading_StatusColor(StatusId)); // fill(..., size, ARGB.opaque(COLORS.getInt(status))) (LLS:144)
		}
	}
}

void FMCLevelLoadingScreen::DrawBackground(FMCGuiList& L, const int32 GuiW, const int32 GuiH) const
{
	switch (Reason)
	{
	case MCLoadingNetherPortal:
		// :152-153 blitSprite(OPAQUE_TEXTURED_BACKGROUND, nether portal sprite, 0, 0, guiWidth, guiHeight): the NETHER_PORTAL block's
		// particle sprite (:169-180), stretched full screen; same texture and stretch as MCScreenOverlays.cpp:94-95 (16x512, animated).
		L.Texture(TEXT("textures/block/nether_portal.png"), 0, 0, 0, 0, GuiW, GuiH, 16, 512, -1);
		break;
	case MCLoadingEndPortal:
		// :155-160 fill(END_PORTAL pipeline, end sky + end portal double texture, 0, 0, width, height) with
		// textures/environment/end_sky.png and textures/entity/end_portal/end_portal.png (AbstractEndPortalRenderer.java:38-39,
		// GuiPipeline.java:26). Q309: the pipeline itself, computed on the CPU and drawn over the whole gui.
		MCBlockFx::MCGui_EndPortal(L, GuiW, GuiH);
		break;
	default:
		// :162-165 extractPanorama + extractBlurredBackground + extractMenuBackground = the not-in-game screen background
		// (MCGuiOps.h:62-63 MenuBackground).
		L.MenuBackground(GuiW, GuiH, false);
		break;
	}
}

void FMCLevelLoadingScreen::Draw(FMCGuiList& L, const int32 GuiW, const int32 GuiH) const
{
	const int32 XCenter = GuiW / 2;                          // xCenter = width / 2, int division (LLS:97)
	const int32 YCenter = GuiH / 2;                          // yCenter = height / 2 (LLS:98)
	int32 TextTop;
	if (bHasStatusView)
	{
		MCLoading_DrawChunks(L, XCenter, YCenter, StatusView); // extractChunksForRendering(..., 2, 0, statusView, false) (LLS:102-103)
		TextTop = YCenter - StatusView.Radius * 2 - 9 * 3;     // textTop = yCenter - radius * 2 - 9 * 3 (LLS:104)
	}
	else
	{
		TextTop = YCenter - 50;                               // :106
	}
	// :109 centeredText(DOWNLOADING_TERRAIN_TEXT, xCenter, textTop, -1); the text is "multiplayer.downloadingTerrain" (:27)
	L.Centered(MCPlainText(MCLang(TEXT("multiplayer.downloadingTerrain"))), XCenter, TextTop, -1);
	if (const FString Prep = MCPrepareShaders_Text(); !Prep.IsEmpty()) L.Centered(MCPlainText(Prep), XCenter, GuiH - 14, 0xFFA0A0A0); // our own, not in Java
	if (bHasProgress)
	{
		// :110-112 drawProgressBar(xCenter - 100, textTop + 9 + 3, 200, 2, smoothedProgress); width 200 = PROGRESS_BAR_WIDTH (:30,111)
		const int32 Left = XCenter - 100;
		const int32 Top = TextTop + 9 + 3;
		L.Fill(Left, Top, Left + 200, Top + 2, -16777216);    // :116 background fill 0xFF000000
		// :117 fill(left, top, left + Math.round(progress * width), top + height, -16711936); Math.round(float) = floor(f + 0.5F), 0xFF010000
		L.Fill(Left, Top, Left + FMath::FloorToInt((SmoothedProgress * 200.0F) + 0.5F), Top + 2, -16711936);
	}
}

void FMCProgressScreen::Draw(FMCGuiList& L, const int32 GuiW, const int32 GuiH, const bool bInWorld) const
{
	L.MenuBackground(GuiW, GuiH, bInWorld); // the background stays, also when stopped
	if (bStop) return; // :55-58 stopped: nothing drawn; the caller clears the screen when clearScreenAfterStop (:56-57)
	// :61-63 header != null: centeredText(header, width / 2, 70, -1)
	if (bHasHeader) L.Centered(Header, GuiW / 2, 70, -1);
	if (bHasStage && Progress != 0)
	{
		// :65-67 stage != null && progress != 0: centeredText(Component.empty().append(stage).append(" " + progress + "%"), width / 2, 90, -1)
		FMCRichText Combined = Stage;
		FMCTextRun Percent;
		Percent.Text = FString::Printf(TEXT(" %d%%"), Progress);
		Combined.Add(Percent);
		L.Centered(Combined, GuiW / 2, 90, -1);
	}
}

void FMCGenericMessageScreen::Draw(FMCGuiList& L, const int32 GuiW, const int32 GuiH) const
{
	// :39-43 extractBackground: panorama + blurred + menu background = the not-in-game screen background (MCGuiOps.h:62-63).
	L.MenuBackground(GuiW, GuiH, false);
	const int32 TitleW = L.WidthOf(Title);                    // GMS:17
	// FocusableTextWidget.builder(title, font, 12).textWidth(titleW) (GMS:17): padding 12 (FTW:16,185),
	// maxWidth = textWidth + padding * 2 (FTW:199-201), width = maxWidth (FTW:117-119).
	const int32 Wid = TitleW + 24;
	// The label's maxWidth = maxWidth - padding * 2 = titleW (FTW:99-101,120); height = 9 * split lines + padding * 2 (FTW:126-129).
	TArray<FMCRichText> Lines;
	MCGui_Split(Title, TitleW, Lines);
	if (Lines.Num() == 0) Lines.AddDefaulted();               // an empty title is still one line, as in the disconnect reason (MCDisconnectScreen.cpp:13)
	const int32 Ht = Lines.Num() * 9 + 24;
	// repositionElements (GMS:22-26): setPosition(width / 2 - getWidth() / 2, height / 2 - 9 / 2); getWidth() = titleW + 24 (FTW:104-106).
	const int32 X = GuiW / 2 - Wid / 2;
	const int32 Y = GuiH / 2 - 9 / 2;
	// extractWidgetRenderState (FTW:68-86): backgroundFill ALWAYS (the builder default, FTW:182) ->
	// fill(x + 1, y, right, bottom, ARGB.black(alpha)), alpha 255 (FTW:71-73).
	L.Fill(X + 1, Y, X + Wid, Y + Ht, -16777216);             // ARGB.black(255) = 0xFF000000
	// alwaysShowBorder (FTW:182) and not focused -> borderColor = ARGB.color(alpha, -6250336) = 0xFFA0A0A0 (FTW:69),
	// outline(x, y, w, h) (FTW:81-83) as four 1px fills, precedent MCSocialScreen.cpp:189-192.
	L.Fill(X, Y, X + Wid, Y + 1, -6250336);
	L.Fill(X, Y + Ht - 1, X + Wid, Y + Ht, -6250336);
	L.Fill(X, Y, X + 1, Y + Ht, -6250336);
	L.Fill(X + Wid - 1, Y, X + Wid, Y + Ht, -6250336);
	// MultiLineTextWidget setCentered(true) (FTW:41): lines centred at x + width / 2 (MLTW:62-64), lineHeight 9 (MLTW:61),
	// text y = getY() + padding 12 (FTW:93-96 over MLTW:74-76); default colour -1.
	const int32 MidX = X + Wid / 2;
	int32 LineY = Y + 12;
	for (const FMCRichText& Ln : Lines) { L.Centered(Ln, MidX, LineY, -1); LineY += 9; }
}