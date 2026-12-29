// MCSubtitles.cpp — Q35: sound subtitles, port of SubtitleOverlay.java.
#include "Gui/MCSubtitles.h"

// Subtitle.java:141-151 getBrightness: looping keeps full brightness 500ms (:21, :142), then clampedLerp fades 255 -> 75.
int32 FMCSubtitles::FSubtitle::GetBrightness(const FPlayedAt& Closest, double NowMs, double DisplayTimeMultiplier) const
{
	const int64 Full = bLooping ? 500 : 0; // :142 displayFullBrightnessTime
	const float Elapsed = (float)FMath::Max<int64>(0, (int64)(NowMs - Closest.Time - Full)); // :145 (float)Math.max(0L, ...)
	const float Factor = Elapsed / (float)((3000 - Full) * DisplayTimeMultiplier); // :145-146 duration * multiplier
	float Result;
	if (Factor < 0.0f) Result = 255.0f;          // Mth.clampedLerp(float factor, min=255, max=75) (Mth.java:108-114)
	else if (Factor > 1.0f) Result = 75.0f;      // factor > 1 -> max
	else Result = 255.0f + Factor * (75.0f - 255.0f); // else lerp(factor, 255, 75) = p0 + factor*(p1-p0) (Mth.java:540-542)
	return FMath::FloorToInt(Result);            // Mth.floor(float) (Mth.java:68-70)
}

// Subtitle.java:157-169: first entry if only one; else among entries closer than range, max by (time, then distance).
const FMCSubtitles::FPlayedAt* FMCSubtitles::FSubtitle::GetBestSubtitleCandidate(const FVector& Position) const
{
	if (PlayedAt.IsEmpty()) return nullptr;                    // :158-159
	if (PlayedAt.Num() == 1) return &PlayedAt[0];              // :161-162
	const FPlayedAt* Best = nullptr;
	double BestDist = 0;
	for (const FPlayedAt& P : PlayedAt)
	{
		const double DSqr = FVector::DistSquared(P.Location, Position);
		if (DSqr >= (double)Range * (double)Range) continue;   // :165 location.closerThan(position, range) (Vec3.java:124-126: distanceToSqr < distance*distance)
		const double Dist = FMath::Sqrt(DSqr);                 // :166 distanceTo in the comparator
		if (!Best || P.Time > Best->Time || (P.Time == Best->Time && Dist > BestDist)) { Best = &P; BestDist = Dist; } // max by time then distance (:166); strict > keeps the earlier on ties like Stream.max
	}
	return Best;
}

// Subtitle.java:171-174 refresh: drop entries at the same location, append the new one.
void FMCSubtitles::FSubtitle::Refresh(const FVector& Location, double NowMs)
{
	TArray<FPlayedAt> Kept;
	for (const FPlayedAt& P : PlayedAt) if (!(P.Location == Location)) Kept.Add(P); // :172 removeIf(location.equals(...))
	FPlayedAt NP; NP.Location = Location; NP.Time = NowMs; // :173
	Kept.Add(NP);
	PlayedAt = MoveTemp(Kept);
}

// Subtitle.java:176-187 isAudibleFrom.
bool FMCSubtitles::FSubtitle::IsAudibleFrom(const FVector& Camera) const
{
	if (!FMath::IsFinite(Range)) return true;                 // :177-179 Float.isInfinite(range)
	if (PlayedAt.IsEmpty()) return false;                      // :181-183
	const FPlayedAt* Closest = GetBestSubtitleCandidate(Camera); // :185
	if (!Closest) return false;                                // :186
	return FVector::DistSquared(Camera, Closest->Location) < (double)Range * (double)Range; // :186 camera.closerThan(closest.location, range) (Vec3.java:124-126)
}

// Subtitle.java:189-192 purgeOldInstances: drop entries older than maxAge.
void FMCSubtitles::FSubtitle::PurgeOldInstances(double MaxAge, double NowMs)
{
	TArray<FPlayedAt> Kept;
	for (const FPlayedAt& P : PlayedAt) if (NowMs - P.Time <= MaxAge) Kept.Add(P); // :191 removeIf(currentTime - time > maxAge)
	PlayedAt = MoveTemp(Kept);
}

// SubtitleOverlay.java:109-123 onPlaySound: refresh an existing subtitle with the same text, else add a new one.
void FMCSubtitles::FMCSubtitles::Play(const FMCRichText& Text, const FVector& Pos, float Range, double NowMs, bool bLooping)
{
	const FString Key = MCTextString(Text); // :114 subtitle.getText().equals(text): compare rendered text
	for (FSubtitle& S : Subtitles)
	{
		if (MCTextString(S.Text) == Key) { S.Refresh(Pos, NowMs); return; } // :115-117
	}
	FSubtitle S; // :121
	S.Text = Text;
	S.Range = Range;
	S.bLooping = bLooping;
	FPlayedAt P; P.Location = Pos; P.Time = NowMs; // Subtitle.java:138 constructor adds SoundPlayedAt(location, Util.getMillis())
	S.PlayedAt.Add(P);
	Subtitles.Add(MoveTemp(S));
}

// SubtitleOverlay.java:33-106 extractRenderState. Options are the vanilla defaults: notificationDisplayTime 1.0 (Options.java:420),
// text background: backgroundForChatOnly default true (Options.java:591) so getBackgroundColor(0.8F) uses defaultOpacity 0.8 (Options.java:1535-1541),
// ARGB.colorFromFloat(0.8,0,0,0) with as8BitChannel(0.8) = Mth.floor(204.0) = 204 (ARGB.java:313-315, 341-342).
void FMCSubtitles::Draw(FMCGuiList& L, int32 GuiW, int32 GuiH, double NowMs, const FVector& Listener, const FVector& Forward, const FVector& Up)
{
	const double DisplayTimeMultiplier = 1.0; // Options.java:420 notificationDisplayTime default
	const FVector Right = FVector::CrossProduct(Forward, Up); // ListenerTransform.java:8-10 right() = forward.cross(up)
	TArray<const FSubtitle*> Audible; // :26 audibleSubtitles
	int32 Width = 0; // :50
	for (FSubtitle& S : Subtitles) // :52
	{
		if (!S.PlayedAt.IsEmpty()) S.PurgeOldInstances(3000.0 * DisplayTimeMultiplier, NowMs); // :53-55 purgeOldInstances(3000.0 * multiplier), DISPLAY_TIME 3000 (:22)
		if (S.IsAudibleFrom(Listener) && S.IsStillActive()) // :57
		{
			Audible.Add(&S); // :58
			Width = FMath::Max(Width, L.WidthOf(S.Text)); // :59 width = max(width, font.width(text))
		}
	}
	if (Audible.IsEmpty()) return; // :63
	Width += L.WidthOf(MCPlainText("<")) + L.WidthOf(MCPlainText(" ")) + L.WidthOf(MCPlainText(">")) + L.WidthOf(MCPlainText(" ")); // :64 bracket padding widths
	// :66 graphics.nextStratum(): no FMCGuiList equivalent.

	int32 Row = 0; // :69
	for (const FSubtitle* SPtr : Audible) // :71
	{
		const FSubtitle& S = *SPtr;
		// :72
		const FPlayedAt* Closest = S.GetBestSubtitleCandidate(Listener); // :74
		if (!Closest) continue; // :75 if (closestRecentLocation != null)
		FVector Delta = Closest->Location - Listener; // :76 delta = location.subtract(position)
		const double Dist = Delta.Size();
		Delta = Dist < 1.0E-5 ? FVector::ZeroVector : Delta / Dist; // :76 .normalize() (Vec3.java:87-90: dist < 1e-5 -> ZERO)
		const double Rightness = FVector::DotProduct(Right, Delta);   // :77 right.dot(delta)
		const bool bInView = FVector::DotProduct(Forward, Delta) > 0.5; // :78-79 inView = forwardness > 0.5
		const int32 HalfWidth = Width / 2;                  // :80 int division
		const int32 Height = 9;                             // :81
		const int32 HalfHeight = Height / 2;                // :82 = 4
		// :83, :88
		const int32 TextWidth = L.WidthOf(S.Text);          // :84
		const int32 Brightness = S.GetBrightness(*Closest, NowMs, DisplayTimeMultiplier); // :85
		const double SavedOX = L.OX, SavedOY = L.OY, SavedScale = L.Scale; // :86 pose().pushMatrix()
		L.OX = GuiW - HalfWidth * 1.0f - 2.0f;              // :87 translate x: guiWidth() - halfWidth*1.0F - 2.0F (float math)
		L.OY = GuiH - 35 - Row * (Height + 1) * 1.0f;       // :87 translate y: guiHeight() - 35 - row*(height+1)*1.0F
		L.Scale = 1.0;                                      // :88
		const int32 Bg = 204 << 24;                         // :89 getBackgroundColor(0.8F): alpha floor(0.8*255)=204, rgb 0 (Options.java:1539-1541, ARGB.java:313-315, 341-342)
		L.Fill(-HalfWidth - 1, -HalfHeight - 1, HalfWidth + 1, HalfHeight + 1, Bg); // :89 fill(-hw-1, -hh-1, hw+1, hh+1, colour)
		const int32 TextColor = (255 << 24) | (Brightness << 16) | (Brightness << 8) | Brightness; // :90 ARGB.color(255, brightness, brightness, brightness) (ARGB.java:70-72), opaque -> negative int
		if (!bInView) // :91
		{
			if (Rightness > 0.0) L.String(MCPlainText(">"), HalfWidth - L.WidthOf(MCPlainText(">")), -HalfHeight, TextColor); // :92-93
			else if (Rightness < 0.0) L.String(MCPlainText("<"), -HalfWidth, -HalfHeight, TextColor); // :94-95
		}
		L.String(S.Text, -TextWidth / 2, -HalfHeight, TextColor); // :99 text at (-textWidth/2, -halfHeight); int division truncates toward zero
		L.OX = SavedOX; L.OY = SavedOY; L.Scale = SavedScale; // :100 pose().popMatrix()
		Row++; // :101
	}
}