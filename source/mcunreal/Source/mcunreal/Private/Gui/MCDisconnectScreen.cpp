#include "Gui/MCDisconnectScreen.h"
#include "Gui/MCGuiDraw.h"
#include "Gui/MCNarrator.h" // GMCNarrator.SaySystemNow — ConnectScreen.java:242 narrator.saySystemNow

namespace
{
	// DisconnectedScreen layout: rows title (9 + 20 padding), reason (lines * 9 + 20), button (20 + 4); GridLayout row heights (GL:38-44,62-66), padding from DS:44,47.
	FMCDisconnectLayout MCDisconnectArrange(const FMCDisconnectScreen& S, int32 GuiW, int32 GuiH, const FMCGuiList& L)
	{
		FMCDisconnectLayout R;
		const int32 MaxW = GuiW - 50; // setMaxWidth(this.width - 50) (DisconnectedScreen.java:46)
		// Font.splitIgnoringLanguage splits on spaces and packs words up to maxWidth (MultiLineLabel.java:75); greedy pack.
		MCGui_Split(S.Reason, MaxW, R.ReasonLines); // Font.split keeps styles and line breaks (MultiLineLabel.java:75)
		int32 Widest = 0;
		for (const FMCRichText& Ln : R.ReasonLines) Widest = FMath::Max(Widest, L.WidthOf(Ln));
		const int32 TitleW = L.WidthOf(S.Title);                   // StringWidget width = font.width(message) (StringWidget.java:15)
		R.ReasonW = FMath::Min(MaxW, Widest);                      // getWidth = min(maxWidth, widest line) (MultiLineLabel.java:106)
		const int32 ReasonH = R.ReasonLines.Num() * 9;             // getHeight = lineCount * 9 (MultiLineTextWidget.java:53)
		const int32 AvailW = FMath::Max(TitleW + 20, FMath::Max(R.ReasonW + 20, 204)); // column width: padding 10 per side (DS:44), button 200 + 2 + 2 (DS:47; GridLayout.java:87)
		// Report buttons between reason and back, in details order bugReportLink then report (DS:48-55); each a 200x20 cell with padding 2.
		if (!S.BugReportLink.IsEmpty()) { FMCButton B; B.Id = 1; B.Text = MCPlainText(MCLang(TEXT("gui.report_to_server"))); R.Extras.Add(B); } // REPORT_TO_SERVER_TITLE (DS:16,51)
		if (!S.ReportDir.IsEmpty()) { FMCButton B; B.Id = 2; B.Text = MCPlainText(MCLang(TEXT("gui.open_report_dir"))); R.Extras.Add(B); }     // OPEN_REPORT_DIR_TITLE (DS:17,55)
		const int32 LayoutH = (9 + 20) + (ReasonH + 20) + (R.Extras.Num() + 1) * (20 + 4); // row heights: title, reason, report buttons, back button
		R.LX = (GuiW - AvailW) / 2; R.LY = (GuiH - LayoutH) / 2;   // FrameLayout.centerInRectangle: (int)Mth.lerp(0.5F, 0, len - wid) (FrameLayout.java:94-95,113-115)
		// xAlignment 0.5 (DS:44, kept for the button cell too): offset = (int)Mth.lerp(0.5F, paddingLeft, availW - childW - paddingRight) (AbstractLayout.java:73-77)
		R.TitleX = R.LX + (int32)(10.0f + 0.5f * (float)(AvailW - TitleW - 20));
		R.TitleY = R.LY + 10;                                      // first row offset 0 (GridLayout.java:62) + paddingTop 10 (AbstractLayout.java:80-84)
		R.ReasonX = R.LX + (int32)(10.0f + 0.5f * (float)(AvailW - R.ReasonW - 20));
		R.ReasonY = R.LY + 29 + 10;                                // second row offset = title cell height 9 + 20 (GridLayout.java:64-66)
		int32 BtnY = R.LY + 29 + ReasonH + 20 + 2;                 // third row offset + paddingTop 2 (DS:47)
		for (FMCButton& B : R.Extras)
		{
			B.X = R.LX + (int32)(2.0f + 0.5f * (float)(AvailW - 200 - 4)); B.Y = BtnY; B.W = 200; B.H = 20; // width(200) (DS:51,55), DEFAULT_HEIGHT 20 (Button.java:12-15)
			BtnY += 24;                                            // next cell: height 20 + padding 2 per side (GridLayout.java:62-66)
		}
		R.Back.X = R.LX + (int32)(2.0f + 0.5f * (float)(AvailW - 200 - 4)); // button cell padding 2 (DS:47)
		R.Back.Y = BtnY;                                           // last row: back button (DS:63)
		R.Back.W = 200; R.Back.H = 20;                             // width(200) (DS:58), DEFAULT_HEIGHT 20 (Button.java:12-15)
		R.Back.Text = MCPlainText(MCLang(*S.BackKey));             // buttonText (DisconnectedScreen.java:20,32,39)
		return R;
	}
}

void FMCDisconnectScreen::Draw(FMCGuiList& L, int32 GuiW, int32 GuiH, int32 Mx, int32 My, double NowMs) const
{
	if (ReconfigSince >= 0) // ServerReconfigScreen.java:32-41: a vertical layout of title and button (150 x 20), padding 10, centred
	{
		Cache = FMCDisconnectLayout(); const int32 TW = L.WidthOf(Title), W = FMath::Max(TW, 150) + 20; Cache.LX = (GuiW - W) / 2; Cache.LY = (GuiH - 69) / 2;
		L.String(Title, Cache.LX + (W - TW) / 2, Cache.LY + 10, -1);
		FMCButton& B = Cache.Back; B.X = Cache.LX + (W - 150) / 2; B.Y = Cache.LY + 39; B.W = 150; B.H = 20; B.Text = MCPlainText(MCLang(TEXT("menu.disconnect"))); B.bActive = NowMs - ReconfigSince >= 30000; // delayTicker 600 (:50-52)
		B.Draw(L, Mx, My, NowMs); return;
	}
	Cache = MCDisconnectArrange(*this, GuiW, GuiH, L);
	L.String(Title, Cache.TitleX, Cache.TitleY, -1); // StringWidget draws its message at (x, y), default colour (StringWidget.java:58-76)
	int32 LineY = Cache.ReasonY;
	// setCentered(true): each line centred at midX = getX() + getWidth() / 2, lineHeight 9 (MultiLineTextWidget.java:61-64)
	const int32 MidX = Cache.ReasonX + Cache.ReasonW / 2;
	for (const FMCRichText& Ln : Cache.ReasonLines) { L.Centered(Ln, MidX, LineY, -1); LineY += 9; }
	for (const FMCButton& B : Cache.Extras) B.Draw(L, Mx, My, NowMs); // report buttons before the back button (DS:48-55,63)
	FMCButton Back = Cache.Back;
	Back.Draw(L, Mx, My, NowMs); // Button.Plain over AbstractButton (Button.java:120-138; AbstractButton.java:16-76), added last (DS:63)
}

bool FMCDisconnectScreen::Click(double Mx, double My) const
{
	return Cache.Back.Hit(Mx, My); // mouseClicked needs isActive && areCoordinatesInRectangle (AbstractWidget.java:122-125); the button is always active here (DS:58)
}

int32 FMCDisconnectScreen::ClickId(double Mx, double My) const
{
	// mouseClicked visits the widgets in add order (Screen.java widget list); the buttons never overlap.
	for (const FMCButton& B : Cache.Extras) if (B.Hit(Mx, My)) return B.Id; // 1 report-to-server (DS:51), 2 report dir (DS:55)
	return Cache.Back.Hit(Mx, My) ? 0 : -1; // back button (DS:58)
}

void MCConnect_Draw(FMCGuiList& L, int32 GuiW, int32 GuiH, const FString& StatusKey, double NowMs)
{
	// ConnectScreen.java:239-243 extractRenderState: every render frame past NARRATION_DELAY_MS 2000 (:38) since lastNarration
	// (-1 on a fresh screen, :48, so the first frame speaks at once), saySystemNow(translatable("narrator.joining"));
	// SaySystemNow itself gates on the narrator status (GameNarrator.java:55-63), so it is silent while the narrator is off.
	static int64 MCConnect_LastNarrationMs = -1; // lastNarration field (:48); a fresh ConnectScreen per connection resets it, and a gap over 2000 ms here means the same
	const int64 Now = (int64)NowMs; // Util.getMillis() (:239), milliseconds like the button delayTicker
	if (Now - MCConnect_LastNarrationMs > 2000)
	{
		MCConnect_LastNarrationMs = Now; // :241 lastNarration = current
		GMCNarrator.SaySystemNow(MCLang(TEXT("narrator.joining"))); // :242 Component.translatable("narrator.joining")
	}
	// graphics.centeredText(this.status, this.width / 2, this.height / 2 - 50, -1) (ConnectScreen.java:245)
	L.Centered(MCPlainText(MCLang(*StatusKey)), GuiW / 2, GuiH / 2 - 50, -1);
	MCConnect_CancelButton(GuiW, GuiH).Draw(L, 0, 0, NowMs); // cancel button (ConnectScreen.java:219-233)
}