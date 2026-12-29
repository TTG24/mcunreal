#include "Gui/MCTitles.h"
#include "Player/MCOptions.h"

static int32 White(float Share) { return FMath::Clamp((int32)(Share * 255), 0, 255) << 24 | 0xFFFFFF; }
int32 MCTextBackgroundArgb(float DefaultOpacity) { return FMath::FloorToInt32((GMCOptions.Get(TEXT("backgroundForChatOnly")) != 0 ? DefaultOpacity : (float)GMCOptions.Get(TEXT("textBackgroundOpacity"))) * 255) << 24; }
void MCText_OnPlate(FMCGuiList& L, const FMCRichText& T, int32 X, int32 Y, int32 Ink) { if (const uint32 Plate = (uint32)MCTextBackgroundArgb(0)) L.Fill(X - 2, Y - 2, X + L.WidthOf(T) + 2, Y + 11, (Plate >> 24) * ((uint32)Ink >> 24) / 255 << 24); L.String(T, X, Y, Ink, true); } // fades with them

void FMCTitles::SetTitle(const FMCRichText& T) { Title = T; TitleTime = FadeInTime + StayTime + FadeOutTime; }
void FMCTitles::SetTimes(int32 In, int32 Stay, int32 Out) { if (In >= 0) FadeInTime = In; if (Stay >= 0) StayTime = Stay; if (Out >= 0) FadeOutTime = Out; if (TitleTime > 0) TitleTime = FadeInTime + StayTime + FadeOutTime; }
void FMCTitles::Clear(bool bResetTimes) { Title.Empty(); Subtitle.Empty(); TitleTime = 0; if (bResetTimes) ResetTitleTimes(); }
void FMCTitles::ShowItemName(const FMCRichText& Name) { LastItemName = Name; ToolHighlightTimer = Name.IsEmpty() ? 0 : (int32)(40 * NotificationDisplayTime); }
void FMCTitles::Tick()
{
	bBackgroundForChatOnly = GMCOptions.Get(TEXT("backgroundForChatOnly")) != 0; TextBackgroundOpacity = (float)GMCOptions.Get(TEXT("textBackgroundOpacity")); NotificationDisplayTime = (float)GMCOptions.Get(TEXT("notificationDisplayTime")); for (int32* T : { &OverlayMessageTime, &ToolHighlightTimer }) *T = FMath::Max(*T - 1, 0); if (TitleTime > 0 && --TitleTime == 0) { Title.Empty(); Subtitle.Empty(); }
}
void FMCTitles::Draw(FMCGuiList& L, int32 GuiW, int32 GuiH, float Partial, bool bCanHurtPlayer) const
{
	const double Ox = L.OX, Oy = L.OY, Scale = L.Scale; auto Centered = [&](const FMCRichText& T, int32 Cy, double Size, int32 Y, int32 Ink) { L.OX = GuiW / 2; L.OY = Cy; L.Scale = Size; MCText_OnPlate(L, T, -L.WidthOf(T) / 2, Y, Ink); L.OX = Ox; L.OY = Oy; L.Scale = Scale; };
	if (ToolHighlightTimer > 0 && !LastItemName.IsEmpty()) MCText_OnPlate(L, LastItemName, (GuiW - L.WidthOf(LastItemName)) / 2, GuiH - (bCanHurtPlayer ? 59 : 45), White(ToolHighlightTimer / 10.0f));
	if (const float T = OverlayMessageTime - Partial; OverlayMessageTime > 0 && T > 0 && !OverlayMessage.IsEmpty()) { int32 Ink = White(T / 20); if (bAnimateOverlayColor) { const FColor C = FLinearColor(FMath::Frac(T / 50) * 360, 0.7f, 0.6f).HSVToLinearRGB().ToFColor(false); Ink = (int32)((Ink & 0xFF000000) | C.R << 16 | C.G << 8 | C.B); } Centered(OverlayMessage, GuiH - 68, 1, -4, Ink); } // a jukebox: through all the colours
	if (TitleTime <= 0 || Title.IsEmpty()) return; const float T = TitleTime - Partial, Share = TitleTime <= FadeOutTime ? T / FadeOutTime : TitleTime > FadeOutTime + StayTime ? (FadeInTime + StayTime + FadeOutTime - T) / FadeInTime : 1; if ((int32)(Share * 255) <= 0) return; Centered(Title, GuiH / 2, 4, -10, White(Share)); if (!Subtitle.IsEmpty()) Centered(Subtitle, GuiH / 2, 2, 5, White(Share));
}
