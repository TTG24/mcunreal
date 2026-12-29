// MCTitles.cpp — Q09: titles, subtitles, action bar, selected item name.
// Citations are c264/net/minecraft/client/gui/Hud.java (H), GuiGraphicsExtractor.java (GE),
// Options.java (O), ClientPacketListener.java (CPL), m264/net/minecraft/util/Mth.java (M), ARGB.java (A).
#include "Gui/MCTitles.h"
#include "Player/MCOptions.h" // GMCOptions.Get: backgroundForChatOnly/textBackgroundOpacity/notificationDisplayTime live reads (O:585-594, :311-318, :413-421)

// ARGB.white(int alpha) (A:296-298): alpha << 24 | 16777215. Result is a negative int when opaque.
static inline int32 MCWhite(int32 Alpha) { return (Alpha << 24) | 16777215; }

// Mth.hsvToArgb (M:459-505): (int)(hue*6) truncates toward zero, %6, channels clamp((int)(c*255),0,255),
// ARGB.color(alpha, r, g, b) = (a&0xFF)<<24 | (r&0xFF)<<16 | (g&0xFF)<<8 | b&0xFF (A:70-72).
static int32 MCHsvToArgb(float Hue, float Saturation, float Value, int32 Alpha)
{
	const int32 H = (int32)(Hue * 6.0F) % 6; // M:460
	const float F = Hue * 6.0F - (float)H;   // M:461
	const float P = Value * (1.0F - Saturation); // M:462
	const float Q = Value * (1.0F - F * Saturation); // M:463
	const float T = Value * (1.0F - (1.0F - F) * Saturation); // M:464
	float R = 0.f, G = 0.f, B = 0.f;
	switch (H) // M:468-497
	{
	case 0: R = Value; G = T; B = P; break;
	case 1: R = Q; G = Value; B = P; break;
	case 2: R = P; G = Value; B = T; break;
	case 3: R = P; G = Q; B = Value; break;
	case 4: R = T; G = P; B = Value; break;
	default: R = Value; G = P; B = Q; break; // case 5 (M:493-496); Java throws on default, unreachable for h in 0..5
	}
	// M:504: ARGB.color(alpha, Math.clamp((int)(red*255), 0, 255), ...)
	return (Alpha & 0xFF) << 24
		| (FMath::Clamp((int32)(R * 255.0F), 0, 255) & 0xFF) << 16
		| (FMath::Clamp((int32)(G * 255.0F), 0, 255) & 0xFF) << 8
		| (FMath::Clamp((int32)(B * 255.0F), 0, 255) & 0xFF);
}

// ARGB.multiply(int, int) (A:82-88): lhs==-1 -> rhs, rhs==-1 -> lhs, else per-channel a*b/255 int division.
static int32 MCMultiplyArgb(int32 Lhs, int32 Rhs)
{
	if (Lhs == -1) return Rhs;
	if (Rhs == -1) return Lhs;
	return (((Lhs >> 24) & 0xFF) * ((Rhs >> 24) & 0xFF) / 255) << 24
		| (((Lhs >> 16) & 0xFF) * ((Rhs >> 16) & 0xFF) / 255) << 16
		| (((Lhs >> 8) & 0xFF) * ((Rhs >> 8) & 0xFF) / 255) << 8
		| (((Lhs & 0xFF) * (Rhs & 0xFF)) / 255);
}

// Options.getBackgroundColor(defaultOpacity) (O:1535-1541), live: O:1535-1537 returns the passed default opacity when
// backgroundForChatOnly, else textBackgroundOpacity; O:1539-1541 = ARGB.colorFromFloat(opacity, 0, 0, 0),
// as8BitChannel = Mth.floor(value*255) (A:341-343). Same read as the tab list's (MCTabList.cpp:332).
int32 MCTextBackgroundArgb(float DefaultOpacity)
{
	const float Opacity = GMCOptions.Get(TEXT("backgroundForChatOnly")) != 0.0 ? DefaultOpacity : (float)GMCOptions.Get(TEXT("textBackgroundOpacity")); // O:1536
	return (FMath::FloorToInt(Opacity * 255.0F) & 0xFF) << 24; // A:313-315 + 341-343, rgb all 0
}

// GE.textWithBackdrop (:329-337): backgroundColor = options.getBackgroundColor(0.0F) (O:1539-1541) read live.
// Non-zero background: fill(textX-2, textY-2, textX+textWidth+2, textY+9+2, ARGB.multiply(backgroundColor, textColor)) (:332-334), then
// graphics.text(font, str, textX, textY, textColor, true) (:336).
static void MCBackdropText(FMCGuiList& L, const FMCRichText& T, int32 X, int32 Y, int32 W, int32 TextColor)
{
	const int32 BackgroundColor = MCTextBackgroundArgb(0.0F); // GE:330 getBackgroundColor(0.0F)
	if (BackgroundColor != 0) L.Fill(X - 2, Y - 2, X + W + 2, Y + 9 + 2, MCMultiplyArgb(BackgroundColor, TextColor)); // GE:331-334
	L.String(T, X, Y, TextColor, true); // GE:336
}

// Hud.setTitle (:1214-1217): title = text; titleTime = fadeIn + stay + fadeOut.
void FMCTitles::SetTitle(const FMCRichText& T)
{
	Title = T;
	TitleTime = FadeInTime + StayTime + FadeOutTime; // H:1216
}

// Hud.setSubtitle (:1210-1212): subtitle = text (no timer change).
void FMCTitles::SetSubtitle(const FMCRichText& S)
{
	Subtitle = S; // H:1211
}

// Hud.setTimes (:1192-1208): each time only when >= 0; a running title restarts at the new total.
void FMCTitles::SetTimes(int32 In, int32 Stay, int32 Out)
{
	if (In >= 0) FadeInTime = In;   // H:1193-1195
	if (Stay >= 0) StayTime = Stay; // H:1197-1199
	if (Out >= 0) FadeOutTime = Out; // H:1201-1203
	if (TitleTime > 0) TitleTime = FadeInTime + StayTime + FadeOutTime; // H:1205-1207
}

// ClientPacketListener.handleTitlesClear (:1795-1801): hud.clearTitles(), then resetTitleTimes() when
// the packet's resetTimes is set. Hud.clearTitles (:1219-1223): title/subtitle null, titleTime 0.
void FMCTitles::Clear(bool bResetTimes)
{
	Title.Empty();    // H:1220
	Subtitle.Empty(); // H:1221
	TitleTime = 0;    // H:1222
	if (bResetTimes) ResetTitleTimes(); // CPL:1798-1800
}

// Hud.resetTitleTimes (:214-218).
void FMCTitles::ResetTitleTimes()
{
	FadeInTime = 10;  // H:215
	StayTime = 70;    // H:216
	FadeOutTime = 20; // H:217
}

// Hud.setOverlayMessage (:1186-1190): message, time = 60, animate flag. SetActionBarText passes
// animate=false (CPL:1817-1820); setNowPlaying passes true (H:1180-1184).
void FMCTitles::SetActionBar(const FMCRichText& M, bool bAnimate)
{
	OverlayMessage = M;          // H:1187
	OverlayMessageTime = 60;     // H:1188
	bAnimateOverlayColor = bAnimate; // H:1189
}

// Hud.tick selected-item branch (:1133-1146), item-change half: empty selection zeroes the timer
// (:1135-1136), a different item sets it to (int)(40.0 * notificationDisplayTime) (:1137-1140,
// default 1.0 -> 40); lastToolHighlight = selected (:1145). The unchanged-item decrement lives in Tick.
void FMCTitles::ShowItemName(const FMCRichText& Name)
{
	if (Name.IsEmpty()) ToolHighlightTimer = 0;                          // H:1136 selected.isEmpty()
	else ToolHighlightTimer = (int32)(40.0 * (double)NotificationDisplayTime); // H:1140 (int)(40.0 * Double), truncating cast
	LastItemName = Name; // H:1145
}

// Hud.tick (:1113-1124, :1141-1143): overlayMessageTime-- while > 0; titleTime-- while > 0, and at 0
// title/subtitle go null; toolHighlightTimer-- while > 0 (unchanged-item branch). tickCount++ (:1126)
// belongs to the whole HUD, not to these timers.
void FMCTitles::Tick()
{
	// Live options read (Java reads them at each use): backgroundForChatOnly (O:1536, used by textWithBackdrop via
	// MCTextBackgroundArgb), textBackgroundOpacity (O:1536), notificationDisplayTime (H:1140 (int)(40.0 * multiplier)).
	bBackgroundForChatOnly = GMCOptions.Get(TEXT("backgroundForChatOnly")) != 0.0;
	TextBackgroundOpacity = (float)GMCOptions.Get(TEXT("textBackgroundOpacity"));
	NotificationDisplayTime = (float)GMCOptions.Get(TEXT("notificationDisplayTime"));
	if (OverlayMessageTime > 0) OverlayMessageTime--; // H:1114-1116
	if (TitleTime > 0) // H:1118
	{
		TitleTime--; // H:1119
		if (TitleTime <= 0) // H:1120
		{
			Title.Empty();    // H:1121 title = null
			Subtitle.Empty(); // H:1122 subtitle = null
		}
	}
	if (ToolHighlightTimer > 0) ToolHighlightTimer--; // H:1141-1143
}

// Draw order follows Hud.extractRenderState: extractSelectedItemName runs inside extractHotbarAndDecorations
// (H:238 -> :550), then extractOverlayMessage (H:247), then extractTitle (H:248).
void FMCTitles::Draw(FMCGuiList& L, int32 GuiW, int32 GuiH, float Partial, bool bCanHurtPlayer) const
{
	// extractSelectedItemName (H:608-631).
	if (ToolHighlightTimer > 0 && !LastItemName.IsEmpty()) // H:609 timer > 0 && !lastToolHighlight.isEmpty()
	{
		const int32 StrWidth = L.WidthOf(LastItemName); // H:615 font.width(str)
		int32 X = (GuiW - StrWidth) / 2; // H:616 int division truncates
		int32 Y = GuiH - 59;             // H:617
		if (!bCanHurtPlayer) Y += 14;    // H:618-620 !gameMode.canHurtPlayer()
		int32 Alpha = (int32)(ToolHighlightTimer * 256.0F / 10.0F); // H:622 note 256.0F, truncating cast
		if (Alpha > 255) Alpha = 255;    // H:623-625
		if (Alpha > 0) MCBackdropText(L, LastItemName, X, Y, StrWidth, MCWhite(Alpha)); // H:627-629 ARGB.white(alpha)
	}

	// extractOverlayMessage (H:336-364).
	if (!OverlayMessage.IsEmpty() && OverlayMessageTime > 0) // H:338
	{
		const float T = OverlayMessageTime - Partial; // H:340 overlayMessageTime - partialTick
		int32 Alpha = (int32)(T * 255.0F / 20.0F);    // H:341 truncating cast
		if (Alpha > 255) Alpha = 255;                 // H:342-344
		if (Alpha > 0) // H:346
		{
			const double SaveOX = L.OX, SaveOY = L.OY; const double SaveScale = L.Scale;
			L.OX = GuiW / 2; L.OY = GuiH - 68; // H:349 pose().translate(guiWidth/2, guiHeight-68), int division
			const int32 Color = bAnimateOverlayColor ? MCHsvToArgb(T / 50.0F, 0.7F, 0.6F, Alpha) : MCWhite(Alpha); // H:350-355 Mth.hsvToArgb(t/50, 0.7, 0.6, alpha) / ARGB.white(alpha)
			const int32 Width = L.WidthOf(OverlayMessage); // H:357 font.width
			MCBackdropText(L, OverlayMessage, -Width / 2, -4, Width, Color); // H:358 textWithBackdrop(font, msg, -width/2, -4, width, color)
			L.OX = SaveOX; L.OY = SaveOY; L.Scale = SaveScale; // H:359 popMatrix
		}
	}

	// extractTitle (H:366-405).
	if (!Title.IsEmpty() && TitleTime > 0) // H:367
	{
		const float T = TitleTime - Partial; // H:370 titleTime - partialTick
		int32 Alpha = 255; // H:371
		if (TitleTime > FadeOutTime + StayTime) // H:372 fade-in phase
		{
			const float Time = FadeInTime + StayTime + FadeOutTime - T; // H:373
			Alpha = (int32)(Time * 255.0F / FadeInTime); // H:374 truncating cast
		}
		if (TitleTime <= FadeOutTime) Alpha = (int32)(T * 255.0F / FadeOutTime); // H:377-379 fade-out phase
		Alpha = FMath::Clamp(Alpha, 0, 255); // H:381 Math.clamp(alpha, 0, 255)
		if (Alpha > 0) // H:382
		{
			const double SaveOX = L.OX, SaveOY = L.OY; const double SaveScale = L.Scale;
			L.OX = GuiW / 2; L.OY = GuiH / 2; // H:385 pose().translate(guiWidth/2, guiHeight/2), int division
			L.Scale = 4.0; // H:387 pose().scale(4.0F, 4.0F)
			const int32 TitleWidth = L.WidthOf(Title); // H:388 font.width(title)
			const int32 TextColor = MCWhite(Alpha);    // H:389 ARGB.white(alpha)
			MCBackdropText(L, Title, -TitleWidth / 2, -10, TitleWidth, TextColor); // H:390 textWithBackdrop(font, title, -titleWidth/2, -10, titleWidth, textColor)
			L.Scale = 1.0; // H:391 popMatrix: back to the translate pose
			if (!Subtitle.IsEmpty()) // H:392 subtitle != null
			{
				L.Scale = 2.0; // H:394 pose().scale(2.0F, 2.0F)
				const int32 SubtitleWidth = L.WidthOf(Subtitle); // H:395 font.width(subtitle)
				MCBackdropText(L, Subtitle, -SubtitleWidth / 2, 5, SubtitleWidth, TextColor); // H:396 textWithBackdrop(font, subtitle, -subtitleWidth/2, 5, subtitleWidth, textColor)
				L.Scale = 1.0; // H:397 popMatrix
			}
			L.OX = SaveOX; L.OY = SaveOY; L.Scale = SaveScale; // H:400 popMatrix
		}
	}
}